import * as fs from 'fs';
import * as path from 'path';
import * as vscode from 'vscode';
import { LanguageClient, LanguageClientOptions, ServerOptions, TransportKind } from 'vscode-languageclient/node';

const BUILD_DIRS = ['Release', 'RelWithDebInfo', 'Debug', ''];
const EXE_EXT = process.platform === 'win32' ? '.exe' : '';
const EXE_NAME = `loom${EXE_EXT}`;
const RESTART_DEBOUNCE_MS = 2000;
// build 폴더를 찾을 때 작업 영역 폴더에서 내려가는 깊이. 서브모듈(External/Loom/build)까지 닿는다.
const BUILD_SEARCH_DEPTH = 3;
// build 폴더를 찾으며 들어가지 않는 폴더(점 폴더, 패키지, Unreal 산출물·애셋).
const SKIP_DIRS = new Set(['node_modules', 'dist', 'Binaries', 'Intermediate', 'Saved', 'DerivedDataCache', 'Content']);

let client: LanguageClient | undefined;
let context: vscode.ExtensionContext;
let fileWatcher: vscode.FileSystemWatcher | undefined;
let sourceWatcher: fs.FSWatcher | undefined;
let restartTimer: NodeJS.Timeout | undefined;
let warned = false;
let warnedConfigured = false;
// 시작·재시작이 겹치지 않게 직렬화하는 체인이다.
let chain: Promise<void> = Promise.resolve();
let disposed = false;

function mtimeOf(file: string): number | undefined {
  try {
    const st = fs.statSync(file);
    return st.isFile() ? st.mtimeMs : undefined;
  } catch {
    return undefined;
  }
}

// 설정값(loom.exe 경로나 그 폴더)을 exe 경로로 푼다. 상대 경로는 첫 작업 영역 폴더 기준이다.
function resolveConfigured(configured: string, folders: readonly vscode.WorkspaceFolder[]): string {
  const abs = path.isAbsolute(configured)
    ? configured
    : path.join(folders.length > 0 ? folders[0].uri.fsPath : process.cwd(), configured);
  try {
    if (fs.statSync(abs).isDirectory()) return path.join(abs, EXE_NAME);
  } catch {
    // 없는 경로는 그대로 돌려줘서 경고에 보인다.
  }
  return abs;
}

interface ServerChoice {
  exe?: string;
  missingConfigured?: string;  // 설정했지만 loom.exe 가 없던 경로
}

// 설정 경로 우선. 거기 없거나 설정이 비면 작업 영역과 그 아래(서브모듈 등)의 build 폴더에서 수정 시각이 가장 최근인 loom.exe 를 고른다.
function findServer(): ServerChoice {
  const folders = vscode.workspace.workspaceFolders ?? [];
  const configured = vscode.workspace.getConfiguration('loom').get<string>('server.path', '').trim();
  if (configured) {
    const exe = resolveConfigured(configured, folders);
    if (mtimeOf(exe) !== undefined) return { exe };
    return { exe: findInBuild(folders), missingConfigured: exe };
  }
  return { exe: findInBuild(folders) };
}

function findInBuild(folders: readonly vscode.WorkspaceFolder[]): string | undefined {
  let best: string | undefined;
  let bestTime = -1;
  const visit = (root: string, depth: number): void => {
    for (const dir of BUILD_DIRS) {
      const candidate = path.join(root, 'build', dir, EXE_NAME);
      const t = mtimeOf(candidate);
      if (t !== undefined && t > bestTime) {
        best = candidate;
        bestTime = t;
      }
    }
    if (depth <= 0) return;
    let entries: fs.Dirent[];
    try {
      entries = fs.readdirSync(root, { withFileTypes: true });
    } catch {
      return;
    }
    for (const e of entries) {
      if (!e.isDirectory() || e.name.startsWith('.') || e.name.startsWith('build') || SKIP_DIRS.has(e.name)) continue;
      visit(path.join(root, e.name), depth - 1);
    }
  };
  for (const folder of folders) visit(folder.uri.fsPath, BUILD_SEARCH_DEPTH);
  return best;
}

// loom.exe 를 빌드한 Loom 저장소의 뿌리. exe 폴더에서 위로 올라가며 Include/Loom 과 Source/Loom 이 함께 있는 폴더를 찾는다.
function findLoomRoot(exe: string): string | undefined {
  let dir = path.dirname(exe);
  for (let i = 0; i < 6; i++) {
    try {
      if (fs.statSync(path.join(dir, 'Include', 'Loom')).isDirectory() &&
          fs.statSync(path.join(dir, 'Source', 'Loom')).isDirectory()) {
        return dir;
      }
    } catch {
      // 없으면 한 단계 위로 간다.
    }
    const parent = path.dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return undefined;
}

// 원본 exe 가 잠기지 않도록 저장소 밖 폴더에 사본을 만들고 옛 사본은 지운다.
function copyServer(original: string): string {
  const dir = path.join(context.globalStorageUri.fsPath, 'server');
  fs.mkdirSync(dir, { recursive: true });
  const name = `loom-${Math.floor(fs.statSync(original).mtimeMs)}${EXE_EXT}`;
  const target = path.join(dir, name);
  for (const entry of fs.readdirSync(dir)) {
    if (entry === name) continue;
    try {
      fs.unlinkSync(path.join(dir, entry));
    } catch {
      // 다른 VS Code 창이 쓰는 중일 수 있어 무시한다.
    }
  }
  if (!fs.existsSync(target)) {
    fs.copyFileSync(original, target);
  }
  return target;
}

// 설정한 폴더와, 서버를 빌드한 Loom 저장소의 표준 함수 소스(Source/Loom). 표준 함수는 프로젝트 구조와 상관없이 정의로 간다.
function resolveHostSourceDirs(serverExe: string): string[] {
  const dirs = vscode.workspace.getConfiguration('loom').get<string[]>('hostSourceDirs', []);
  const result: string[] = [];
  for (const folder of vscode.workspace.workspaceFolders ?? []) {
    for (const d of dirs) {
      const abs = path.isAbsolute(d) ? d : path.join(folder.uri.fsPath, d);
      try {
        if (fs.statSync(abs).isDirectory() && !result.includes(abs)) result.push(abs);
      } catch {
        // 없는 폴더는 건너뛴다.
      }
    }
  }
  const loomRoot = findLoomRoot(serverExe);
  if (loomRoot) {
    const std = path.join(loomRoot, 'Source', 'Loom');
    if (!result.includes(std)) result.push(std);
  }
  return result;
}

async function stopClient(): Promise<void> {
  const c = client;
  client = undefined;
  if (c) {
    try {
      await c.stop();
    } catch {
      // 이미 멈춘 클라이언트는 무시한다.
    }
  }
}

function watchOriginal(original: string): void {
  sourceWatcher?.close();
  sourceWatcher = undefined;
  try {
    sourceWatcher = fs.watch(path.dirname(original), (_event, file) => {
      if (file && file.toLowerCase() !== path.basename(original).toLowerCase()) return;
      scheduleRestart();
    });
    sourceWatcher.on('error', () => undefined);
  } catch {
    // 감시할 수 없으면 수동 재시작 명령을 쓰면 된다.
  }
}

function scheduleRestart(): void {
  if (restartTimer) clearTimeout(restartTimer);
  restartTimer = setTimeout(() => {
    restartTimer = undefined;
    void restart();
  }, RESTART_DEBOUNCE_MS);
}

// 경고는 기다리지 않는다(누를 때까지 시작·재시작 체인이 멈추지 않게).
function warnWithSettings(message: string): void {
  void vscode.window.showWarningMessage(message, '설정 열기').then(pick => {
    if (pick === '설정 열기') {
      void vscode.commands.executeCommand('workbench.action.openSettings', 'loom.server.path');
    }
  });
}

async function startOnce(): Promise<void> {
  if (disposed) return;
  await stopClient();
  if (disposed) return;
  const { exe: original, missingConfigured } = findServer();
  if (missingConfigured && !warnedConfigured) {
    warnedConfigured = true;
    warnWithSettings(original
      ? `loom.server.path 에 loom.exe 가 없습니다(${missingConfigured}). 대신 build 폴더의 서버를 씁니다: ${original}`
      : `loom.server.path 에 loom.exe 가 없습니다(${missingConfigured}). build.bat 으로 빌드하거나 경로를 고치세요.`);
  }
  if (!original) {
    if (!warned && !missingConfigured) {
      warned = true;
      warnWithSettings('loom.exe 를 찾지 못했습니다. build.bat 으로 빌드하거나 loom.server.path 를 설정하세요.');
    }
    return;
  }
  warned = false;
  watchOriginal(original);

  let copy: string;
  try {
    copy = copyServer(original);
  } catch (e) {
    void vscode.window.showErrorMessage(`loom.exe 사본을 만들지 못했습니다. ${e instanceof Error ? e.message : String(e)}`);
    return;
  }

  const serverOptions: ServerOptions = { command: copy, args: ['lsp'], transport: TransportKind.stdio };
  const clientOptions: LanguageClientOptions = {
    documentSelector: [{ scheme: 'file', language: 'loom' }],
    synchronize: {
      fileEvents: fileWatcher
    },
    initializationOptions: { hostSourceDirs: resolveHostSourceDirs(original) },
    outputChannelName: 'Loom'
  };
  const next = new LanguageClient('loom', 'Loom', serverOptions, clientOptions);
  client = next;
  try {
    await next.start();
    if (disposed) {
      await next.stop();
    }
  } catch (e) {
    if (!disposed) {
      void vscode.window.showErrorMessage(`Loom 언어 서버를 시작하지 못했습니다. ${e instanceof Error ? e.message : String(e)}`);
    }
  }
}

function restart(): Promise<void> {
  chain = chain.then(startOnce, startOnce);
  return chain;
}

export function activate(ctx: vscode.ExtensionContext): void {
  disposed = false;
  context = ctx;
  fileWatcher = vscode.workspace.createFileSystemWatcher('**/{*.loom,host_manifest.json}');
  ctx.subscriptions.push(
    fileWatcher,
    vscode.commands.registerCommand('loom.restartServer', () => restart()),
    vscode.workspace.onDidChangeConfiguration(e => {
      if (e.affectsConfiguration('loom.server.path') || e.affectsConfiguration('loom.hostSourceDirs')) {
        warned = false;
        warnedConfigured = false;
        void restart();
      }
    }),
    { dispose: () => { if (restartTimer) clearTimeout(restartTimer); sourceWatcher?.close(); } }
  );
  void restart();
}

export async function deactivate(): Promise<void> {
  disposed = true;
  if (restartTimer) clearTimeout(restartTimer);
  sourceWatcher?.close();
  chain = chain.then(stopClient, stopClient);
  await chain;
}
