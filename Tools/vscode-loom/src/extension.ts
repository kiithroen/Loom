import * as fs from 'fs';
import * as path from 'path';
import * as vscode from 'vscode';
import { LanguageClient, LanguageClientOptions, ServerOptions, TransportKind } from 'vscode-languageclient/node';

const BUILD_DIRS = ['Release', 'RelWithDebInfo', 'Debug'];
const RESTART_DEBOUNCE_MS = 2000;

let client: LanguageClient | undefined;
let context: vscode.ExtensionContext;
let sourceWatcher: fs.FSWatcher | undefined;
let restartTimer: NodeJS.Timeout | undefined;
let warned = false;
// 시작·재시작이 겹치지 않게 직렬화하는 체인이다.
let chain: Promise<void> = Promise.resolve();

function mtimeOf(file: string): number | undefined {
  try {
    const st = fs.statSync(file);
    return st.isFile() ? st.mtimeMs : undefined;
  } catch {
    return undefined;
  }
}

// 설정 경로 우선, 없으면 작업 영역 build 폴더에서 수정 시각이 가장 최근인 loom.exe 를 고른다.
function findServer(): string | undefined {
  const folders = vscode.workspace.workspaceFolders ?? [];
  const configured = vscode.workspace.getConfiguration('loom').get<string>('server.path', '').trim();
  if (configured) {
    const abs = path.isAbsolute(configured)
      ? configured
      : folders.length > 0 ? path.join(folders[0].uri.fsPath, configured) : undefined;
    return abs && mtimeOf(abs) !== undefined ? abs : undefined;
  }
  let best: string | undefined;
  let bestTime = -1;
  for (const folder of folders) {
    for (const dir of BUILD_DIRS) {
      const candidate = path.join(folder.uri.fsPath, 'build', dir, 'loom.exe');
      const t = mtimeOf(candidate);
      if (t !== undefined && t > bestTime) {
        best = candidate;
        bestTime = t;
      }
    }
  }
  return best;
}

// 원본 exe 가 잠기지 않도록 저장소 밖 폴더에 사본을 만들고 옛 사본은 지운다.
function copyServer(original: string): string {
  const dir = path.join(context.globalStorageUri.fsPath, 'server');
  fs.mkdirSync(dir, { recursive: true });
  const name = `loom-${Math.floor(fs.statSync(original).mtimeMs)}.exe`;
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

async function startOnce(): Promise<void> {
  await stopClient();
  const original = findServer();
  if (!original) {
    if (!warned) {
      warned = true;
      const pick = await vscode.window.showWarningMessage(
        'loom.exe 를 찾지 못했습니다. build.bat 으로 빌드하거나 loom.server.path 를 설정하세요.',
        '설정 열기');
      if (pick === '설정 열기') {
        await vscode.commands.executeCommand('workbench.action.openSettings', 'loom.server.path');
      }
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
      fileEvents: vscode.workspace.createFileSystemWatcher('**/{*.loom,host_manifest.json}')
    },
    initializationOptions: { hostSourceDirs: resolveHostSourceDirs() },
    outputChannelName: 'Loom'
  };
  const next = new LanguageClient('loom', 'Loom', serverOptions, clientOptions);
  client = next;
  try {
    await next.start();
  } catch (e) {
    void vscode.window.showErrorMessage(`Loom 언어 서버를 시작하지 못했습니다. ${e instanceof Error ? e.message : String(e)}`);
  }
}

function restart(): Promise<void> {
  chain = chain.then(startOnce, startOnce);
  return chain;
}

export function activate(ctx: vscode.ExtensionContext): void {
  context = ctx;
  ctx.subscriptions.push(
    vscode.commands.registerCommand('loom.restartServer', () => restart()),
    vscode.workspace.onDidChangeConfiguration(e => {
      if (e.affectsConfiguration('loom.server.path') || e.affectsConfiguration('loom.hostSourceDirs')) {
        void restart();
      }
    }),
    { dispose: () => { if (restartTimer) clearTimeout(restartTimer); sourceWatcher?.close(); } }
  );
  void restart();
}

export async function deactivate(): Promise<void> {
  if (restartTimer) clearTimeout(restartTimer);
  sourceWatcher?.close();
  await stopClient();
}
