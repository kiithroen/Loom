import * as fs from 'fs';
import * as path from 'path';
import * as vscode from 'vscode';
import { LanguageClient, LanguageClientOptions, ServerOptions, TransportKind } from 'vscode-languageclient/node';

const EXE_EXT = process.platform === 'win32' ? '.exe' : '';
const EXE_NAME = `loom${EXE_EXT}`;
const RESTART_DEBOUNCE_MS = 2000;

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

// 설정 경로 우선. 거기 없거나 설정이 비면 작업 영역 전체에서 수정 시각이 가장 최근인 loom.exe 를 고른다.
async function findServer(): Promise<ServerChoice> {
  const folders = vscode.workspace.workspaceFolders ?? [];
  const configured = vscode.workspace.getConfiguration('loom').get<string>('server.path', '').trim();
  if (configured) {
    const exe = resolveConfigured(configured, folders);
    if (mtimeOf(exe) !== undefined) return { exe };
    return { exe: await findInWorkspace(), missingConfigured: exe };
  }
  return { exe: await findInWorkspace() };
}

// 사용자의 files.exclude·search.exclude 에서 켠 패턴을 findFiles 의 제외 글롭 하나로 묶는다.
function excludeGlob(): string | undefined {
  const patterns = new Set<string>();
  for (const section of ['files', 'search']) {
    const table = vscode.workspace.getConfiguration(section).get<Record<string, unknown>>('exclude', {});
    for (const [pattern, on] of Object.entries(table)) {
      if (on === true) patterns.add(pattern);
    }
  }
  return patterns.size > 0 ? `{${[...patterns].join(',')}}` : undefined;
}

// 작업 영역의 loom.exe 를 폴더 구조와 상관없이 찾는다(빌드 폴더 이름·깊이를 가정하지 않는다). 여럿이면 가장 최근 것이다.
async function findInWorkspace(): Promise<string | undefined> {
  let uris: vscode.Uri[];
  try {
    uris = await vscode.workspace.findFiles(`**/${EXE_NAME}`, excludeGlob());
  } catch {
    return undefined;
  }
  let best: string | undefined;
  let bestTime = -1;
  for (const uri of uris) {
    const t = mtimeOf(uri.fsPath);
    if (t !== undefined && t > bestTime) {
      best = uri.fsPath;
      bestTime = t;
    }
  }
  return best;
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

// source 가 없는 매니페스트(예전 형식)에서 호스트 함수 정의를 찾을 폴더. 작업 영역 폴더 기준 상대 경로를 푼다.
function resolveHostSourceDirs(): string[] {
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
  const { exe: original, missingConfigured } = await findServer();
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
    initializationOptions: { hostSourceDirs: resolveHostSourceDirs() },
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
