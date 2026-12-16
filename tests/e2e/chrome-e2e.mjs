#!/usr/bin/env node
// Chrome end-to-end test. Chrome for Testing loads the real unpacked extension, which talks to
// the real helper over native messaging. The helper runs with --mock (a simulated Dell U3425WE),
// so no real monitor changes. The test runs the in-Chrome self-test (extension/dev/selftest.html)
// and then checks that the popup shows the monitor.
//
//   node tests/e2e/chrome-e2e.mjs      (or: make e2e, which builds the helper first)
//
// E2E_CHROME_BIN picks the browser (not CHROME_BIN: CI images set that to branded Chrome,
// which cannot load the extension). Otherwise Chrome for Testing (stable) is downloaded once into
// .cache/cft/<version>/. Branded Google Chrome 137+ ignores --load-extension, so use Chrome for
// Testing or Chromium. On Windows, E2E_NM_KEYS="Chrome for Testing" (comma-separated; also
// "Chrome", "Chromium") registers the host under only those registry keys, to find the one used.
// Node 22 or later; no npm packages (it uses the global fetch and WebSocket).

import { execFileSync, spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createWriteStream, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { Readable } from 'node:stream';
import { pipeline } from 'node:stream/promises';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(fileURLToPath(new URL('../..', import.meta.url)));
const EXT_DIR = join(ROOT, 'extension');
const EXT_ID = 'eglcnfgfmammkfcckcfndnhkephakjmf';
const EXT_ORIGIN = `chrome-extension://${EXT_ID}`;
const HOST_NAME = 'com.ddc_monitor_control.host';
const IS_WIN = process.platform === 'win32';
const HOST_BIN = join(ROOT, 'native', 'build', IS_WIN ? 'ddc-host.exe' : 'ddc-host');
const CFT_JSON = 'https://googlechromelabs.github.io/chrome-for-testing/last-known-good-versions-with-downloads.json';
const CFT_BIN = {
  'mac-arm64': 'chrome-mac-arm64/Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing',
  'mac-x64': 'chrome-mac-x64/Google Chrome for Testing.app/Contents/MacOS/Google Chrome for Testing',
  linux64: 'chrome-linux64/chrome',
  win64: 'chrome-win64/chrome.exe',
};
const WIN_REG_BASES = {
  'Chrome for Testing': 'HKCU\\Software\\Google\\Chrome for Testing',
  Chrome: 'HKCU\\Software\\Google\\Chrome',
  Chromium: 'HKCU\\Software\\Chromium',
};
const SELFTEST_TIMEOUT_MS = 180_000;
const POPUP_TIMEOUT_MS = 30_000;

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const log = (msg) => console.log(`e2e: ${msg}`);

class E2EError extends Error {}

/* ---------------- Chrome binary ---------------- */

function cftPlatform() {
  if (process.platform === 'darwin') return process.arch === 'arm64' ? 'mac-arm64' : 'mac-x64';
  if (process.platform === 'linux' && process.arch === 'x64') return 'linux64';
  if (IS_WIN) return 'win64';
  throw new E2EError(`Chrome for Testing has no build for ${process.platform}-${process.arch}. Set E2E_CHROME_BIN.`);
}

function compareVersions(a, b) {
  const pa = a.split('.').map(Number);
  const pb = b.split('.').map(Number);
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) if ((pa[i] ?? 0) !== (pb[i] ?? 0)) return (pa[i] ?? 0) - (pb[i] ?? 0);
  return 0;
}

function newestCached(cacheRoot, platform) {
  if (!existsSync(cacheRoot)) return null;
  const versions = readdirSync(cacheRoot)
    .filter((v) => /^\d+(\.\d+)+$/.test(v) && existsSync(join(cacheRoot, v, CFT_BIN[platform])))
    .sort(compareVersions);
  return versions.length ? join(cacheRoot, versions.at(-1), CFT_BIN[platform]) : null;
}

function unzip(zip, dir) {
  if (IS_WIN) {
    // Windows' own bsdtar reads zip files; an MSYS2/Git tar earlier on PATH does not.
    const systemTar = join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'tar.exe');
    execFileSync(existsSync(systemTar) ? systemTar : 'tar', ['-xf', zip, '-C', dir], { stdio: 'inherit' });
  } else {
    execFileSync('unzip', ['-q', zip, '-d', dir], { stdio: 'inherit' });
  }
}

async function chromeBinary() {
  if (process.env.E2E_CHROME_BIN) {
    if (!existsSync(process.env.E2E_CHROME_BIN)) throw new E2EError(`E2E_CHROME_BIN does not exist: ${process.env.E2E_CHROME_BIN}`);
    return process.env.E2E_CHROME_BIN;
  }
  const platform = cftPlatform();
  const cacheRoot = join(ROOT, '.cache', 'cft');
  let version;
  let url;
  try {
    const res = await fetch(CFT_JSON, { signal: AbortSignal.timeout(30_000) });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const stable = (await res.json()).channels.Stable;
    version = stable.version;
    url = stable.downloads.chrome.find((d) => d.platform === platform)?.url;
    if (!url) throw new Error(`no ${platform} download for ${version}`);
  } catch (e) {
    const cached = newestCached(cacheRoot, platform);
    if (!cached) throw new E2EError(`Could not look up Chrome for Testing: ${e.message}`);
    log(`could not look up the latest Chrome for Testing (${e.message}); using the cached copy`);
    return cached;
  }
  const dir = join(cacheRoot, version);
  const bin = join(dir, CFT_BIN[platform]);
  if (existsSync(bin)) return bin;

  mkdirSync(cacheRoot, { recursive: true });
  const partial = mkdtempSync(join(cacheRoot, `${version}.partial-`));
  try {
    log(`downloading Chrome for Testing ${version} (${platform})…`);
    const res = await fetch(url, { signal: AbortSignal.timeout(600_000) });
    if (!res.ok || !res.body) throw new E2EError(`Chrome for Testing download failed: HTTP ${res.status}`);
    const zip = join(partial, 'chrome.zip');
    await pipeline(Readable.fromWeb(res.body), createWriteStream(zip));
    unzip(zip, partial);
    rmSync(zip);
    if (!existsSync(join(partial, CFT_BIN[platform]))) throw new E2EError(`The download has no ${CFT_BIN[platform]}`);
    rmSync(dir, { recursive: true, force: true });
    renameSync(partial, dir);
  } finally {
    rmSync(partial, { recursive: true, force: true });
  }
  return bin;
}

/* ---------------- native-messaging host ---------------- */

function extensionIdFromManifest() {
  const { key } = JSON.parse(readFileSync(join(EXT_DIR, 'manifest.json'), 'utf8'));
  const hash = createHash('sha256').update(Buffer.from(key, 'base64')).digest('hex');
  return [...hash.slice(0, 32)].map((c) => String.fromCharCode(97 + parseInt(c, 16))).join('');
}

function writeHostWrapper(dir) {
  if (IS_WIN) {
    if (/["%]/.test(HOST_BIN)) throw new E2EError(`The helper path cannot contain " or %: ${HOST_BIN}`);
    const file = join(dir, 'ddc-host-mock.bat');
    writeFileSync(file, `@echo off\r\n"${HOST_BIN}" --mock %*\r\n`);
    return file;
  }
  if (/["$`\\]/.test(HOST_BIN)) throw new E2EError(`The helper path cannot contain " $ \` or \\: ${HOST_BIN}`);
  const file = join(dir, 'ddc-host-mock');
  writeFileSync(file, `#!/bin/sh\nexec "${HOST_BIN}" --mock "$@"\n`, { mode: 0o755 });
  return file;
}

function hostManifest(wrapper) {
  return `${JSON.stringify(
    {
      name: HOST_NAME,
      description: 'DDC Monitor Control helper with a simulated monitor (end-to-end test)',
      path: wrapper,
      type: 'stdio',
      allowed_origins: [`${EXT_ORIGIN}/`],
    },
    null,
    2,
  )}\n`;
}

const reg = (...args) => spawnSync('reg', args, { encoding: 'utf8', windowsHide: true });

/** Registers the manifest under HKCU and returns a function that undoes exactly what it did. */
function registerWindowsHost(manifestPath, tmp) {
  const names = (process.env.E2E_NM_KEYS ?? Object.keys(WIN_REG_BASES).join(','))
    .split(',')
    .map((s) => s.trim())
    .filter(Boolean);
  const undo = [];
  const cleanup = () => {
    for (const step of undo.reverse()) {
      try {
        step();
      } catch (e) {
        console.error(`e2e: registry cleanup failed: ${e.message}`);
      }
    }
    undo.length = 0;
  };
  try {
    for (const [i, name] of names.entries()) {
      if (!WIN_REG_BASES[name]) throw new E2EError(`Unknown E2E_NM_KEYS entry "${name}"`);
      const key = `${WIN_REG_BASES[name]}\\NativeMessagingHosts\\${HOST_NAME}`;
      if (reg('query', key).status === 0) {
        // Someone's real install: keep a copy and put it back afterwards.
        const backup = join(tmp, `reg-backup-${i}.reg`);
        const out = reg('export', key, backup, '/y');
        if (out.status !== 0) throw new E2EError(`reg export ${key} failed: ${out.stderr || out.stdout}`);
        undo.push(() => reg('import', backup));
      } else {
        undo.push(() => reg('delete', key, '/f'));
      }
      const out = reg('add', key, '/ve', '/t', 'REG_SZ', '/d', manifestPath, '/f');
      if (out.status !== 0) throw new E2EError(`reg add ${key} failed: ${out.stderr || out.stdout}`);
      log(`native-messaging host registered at ${key}`);
    }
  } catch (e) {
    cleanup();
    throw e;
  }
  return cleanup;
}

/* ---------------- Chrome DevTools Protocol ---------------- */

class Cdp {
  static async connect(url) {
    if (typeof WebSocket !== 'function') throw new E2EError('This Node has no global WebSocket. Use Node 22 or later.');
    const cdp = new Cdp();
    cdp.ws = new WebSocket(url);
    await new Promise((resolveOpen, rejectOpen) => {
      cdp.ws.addEventListener('open', resolveOpen, { once: true });
      cdp.ws.addEventListener('error', () => rejectOpen(new E2EError(`Could not open ${url}`)), { once: true });
    });
    cdp.ws.addEventListener('message', (ev) => cdp.#onMessage(ev));
    cdp.ws.addEventListener('close', () => {
      for (const { reject, timer } of cdp.pending.values()) {
        clearTimeout(timer);
        reject(new E2EError('The DevTools connection closed'));
      }
      cdp.pending.clear();
    });
    return cdp;
  }

  next = 1;
  pending = new Map();

  #onMessage(ev) {
    let msg;
    try {
      msg = JSON.parse(typeof ev.data === 'string' ? ev.data : Buffer.from(ev.data).toString('utf8'));
    } catch {
      return;
    }
    const p = msg.id != null && this.pending.get(msg.id);
    if (!p) return; // events are not used
    this.pending.delete(msg.id);
    clearTimeout(p.timer);
    if (msg.error) p.reject(new E2EError(`${p.method}: ${msg.error.message}`));
    else p.resolve(msg.result);
  }

  send(method, params = {}, sessionId, timeout = 30_000) {
    const id = this.next++;
    return new Promise((resolveSend, rejectSend) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        rejectSend(new E2EError(`${method} timed out`));
      }, timeout);
      this.pending.set(id, { resolve: resolveSend, reject: rejectSend, timer, method });
      try {
        this.ws.send(JSON.stringify({ id, method, params, ...(sessionId ? { sessionId } : {}) }));
      } catch (e) {
        clearTimeout(timer);
        this.pending.delete(id);
        rejectSend(new E2EError(`${method}: ${e.message}`));
      }
    });
  }

  close() {
    try {
      this.ws.close();
    } catch {
      /* already closed */
    }
  }
}

async function evaluate(cdp, sessionId, expression) {
  const r = await cdp.send('Runtime.evaluate', { expression, returnByValue: true }, sessionId);
  if (r.exceptionDetails) throw new E2EError(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
  return r.result.value;
}

async function openPage(cdp, url) {
  const { targetId } = await cdp.send('Target.createTarget', { url });
  const { sessionId } = await cdp.send('Target.attachToTarget', { targetId, flatten: true });
  return { targetId, sessionId };
}

const BODY_TEXT = "document.body ? document.body.innerText : ''";

/** Polls the page's body text until accept(text) is true or reject(text) returns a reason. */
async function waitForText(cdp, sessionId, { accept, reject = () => null, timeout, what }) {
  const deadline = Date.now() + timeout;
  let text = '';
  for (;;) {
    try {
      text = (await evaluate(cdp, sessionId, BODY_TEXT)) ?? '';
    } catch {
      text = ''; // page still loading
    }
    if (accept(text)) return text;
    const why = reject(text);
    if (why) throw new E2EError(`${why}\n--- page text ---\n${text}`);
    if (Date.now() > deadline) throw new E2EError(`timed out after ${timeout / 1000} s waiting for ${what}\n--- page text ---\n${text}`);
    await sleep(500);
  }
}

/* ---------------- test steps ---------------- */

async function waitForExtension(cdp) {
  const deadline = Date.now() + 30_000;
  let targets = [];
  while (Date.now() < deadline) {
    ({ targetInfos: targets } = await cdp.send('Target.getTargets'));
    if (targets.some((t) => t.url.startsWith(`${EXT_ORIGIN}/`))) return;
    await sleep(250);
  }
  const seen = targets.map((t) => `${t.type} ${t.url}`).join('\n  ');
  throw new E2EError(`The extension did not load (does this Chrome support --load-extension?). Targets:\n  ${seen}`);
}

/** Safety and setup check: the popup must show the simulated monitor before the self-test,
 * which changes picture settings, may run. */
async function checkSimulatedMonitor(cdp) {
  const page = await openPage(cdp, `${EXT_ORIGIN}/popup.html`);
  try {
    await waitForText(cdp, page.sessionId, {
      accept: (t) => t.includes('DELL U3425WE') && t.includes('Simulated'),
      reject: (t) =>
        t.includes('Helper app missing')
          ? 'Chrome did not find the native-messaging host (the popup says the helper app is missing)'
          : t.includes('DDC/CI connected') && !t.includes('Simulated')
            ? 'The popup shows a monitor that is not the simulated one; stopping before the self-test changes it'
            : null,
      timeout: POPUP_TIMEOUT_MS,
      what: 'the popup to show the simulated monitor',
    });
  } finally {
    await cdp.send('Target.closeTarget', { targetId: page.targetId }).catch(() => {});
  }
}

async function runSelftest(cdp) {
  const { targetId } = await cdp.send('Target.createTarget', { url: `${EXT_ORIGIN}/dev/selftest.html` });
  const deadline = Date.now() + SELFTEST_TIMEOUT_MS;
  let title = '';
  while (Date.now() < deadline) {
    const { targetInfos } = await cdp.send('Target.getTargets');
    title = targetInfos.find((t) => t.targetId === targetId)?.title ?? '';
    if (title.startsWith('SELFTEST PASS') || title.startsWith('SELFTEST FAIL')) break;
    await sleep(1000);
  }
  let report = '';
  try {
    const { sessionId } = await cdp.send('Target.attachToTarget', { targetId, flatten: true });
    report = await evaluate(
      cdp,
      sessionId,
      "[document.getElementById('summary').innerText, document.getElementById('steps').innerText].join('\\n')",
    );
  } catch (e) {
    report = `(could not read the self-test page: ${e.message})`;
  }
  const pass = /^SELFTEST PASS (\d+)\/(\d+)$/.exec(title);
  if (!pass || pass[1] !== pass[2]) {
    console.log(report);
    throw new E2EError(title.startsWith('SELFTEST') ? `self-test failed: ${title}` : `self-test did not finish within ${SELFTEST_TIMEOUT_MS / 1000} s`);
  }
  console.log(report);
  return Number(pass[1]);
}

async function checkPopup(cdp) {
  const page = await openPage(cdp, `${EXT_ORIGIN}/popup.html`);
  await waitForText(cdp, page.sessionId, {
    accept: (t) => t.includes('DELL U3425WE') && t.includes('DDC/CI connected'),
    timeout: POPUP_TIMEOUT_MS,
    what: 'the popup to show "DELL U3425WE" and "DDC/CI connected"',
  });
}

/* ---------------- main ---------------- */

async function readDevToolsPort(profile, chrome) {
  const file = join(profile, 'DevToolsActivePort');
  const deadline = Date.now() + 30_000;
  while (Date.now() < deadline) {
    if (chrome.exitCode !== null || chrome.signalCode !== null) throw new E2EError(`Chrome exited early (${chrome.exitCode ?? chrome.signalCode})`);
    try {
      const [port, path] = readFileSync(file, 'utf8').split('\n');
      if (/^\d+$/.test(port) && path) return Number(port);
    } catch {
      /* not written yet */
    }
    await sleep(100);
  }
  throw new E2EError('Chrome did not write DevToolsActivePort within 30 s');
}

function waitForExit(proc, ms) {
  if (proc.exitCode !== null || proc.signalCode !== null) return Promise.resolve(true);
  return new Promise((done) => {
    const timer = setTimeout(() => done(false), ms);
    proc.once('exit', () => {
      clearTimeout(timer);
      done(true);
    });
  });
}

function killTree(proc) {
  if (proc.exitCode !== null || proc.signalCode !== null) return;
  if (IS_WIN) spawnSync('taskkill', ['/pid', String(proc.pid), '/T', '/F'], { windowsHide: true });
  else proc.kill('SIGKILL');
}

async function main() {
  const [major] = process.versions.node.split('.').map(Number);
  if (major < 22) throw new E2EError(`Node 22 or later is needed (this is ${process.version})`);
  if (!existsSync(HOST_BIN)) throw new E2EError(`Build the helper first: make all (missing ${HOST_BIN})`);
  const id = extensionIdFromManifest();
  if (id !== EXT_ID) throw new E2EError(`The manifest key gives extension ID ${id}, not ${EXT_ID}`);

  const bin = await chromeBinary();
  log(`browser: ${bin}`);

  const tmp = mkdtempSync(join(tmpdir(), 'ddc-e2e-'));
  const profile = join(tmp, 'profile');
  mkdirSync(profile);
  let chrome = null;
  let cdp = null;
  let undoRegistry = () => {};
  const output = [];

  const cleanup = () => {
    if (chrome) killTree(chrome);
    undoRegistry();
    undoRegistry = () => {};
    rmSync(tmp, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 });
  };
  const onSignal = (sig) => {
    console.error(`e2e: stopped by ${sig}`);
    cleanup();
    process.exit(130);
  };
  process.once('SIGINT', onSignal);
  process.once('SIGTERM', onSignal);

  try {
    const wrapper = writeHostWrapper(tmp);
    if (IS_WIN) {
      const manifestPath = join(tmp, `${HOST_NAME}.json`);
      writeFileSync(manifestPath, hostManifest(wrapper));
      undoRegistry = registerWindowsHost(manifestPath, tmp);
    } else {
      const dir = join(profile, 'NativeMessagingHosts');
      mkdirSync(dir);
      writeFileSync(join(dir, `${HOST_NAME}.json`), hostManifest(wrapper));
      log(`native-messaging host manifest: <user-data-dir>/NativeMessagingHosts/${HOST_NAME}.json`);
    }

    const args = [
      '--headless=new',
      `--user-data-dir=${profile}`,
      `--load-extension=${EXT_DIR}`,
      `--disable-extensions-except=${EXT_DIR}`,
      '--remote-debugging-port=0',
      '--no-first-run',
      '--no-default-browser-check',
      '--disable-gpu',
    ];
    if (process.platform === 'darwin') args.push('--use-mock-keychain'); // never ask for the login keychain
    args.push('about:blank');
    chrome = spawn(bin, args, { stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true });
    const keep = (chunk) => {
      output.push(...chunk.toString().split('\n').filter(Boolean));
      if (output.length > 200) output.splice(0, output.length - 200);
    };
    chrome.stdout.on('data', keep);
    chrome.stderr.on('data', keep);
    chrome.on('error', (e) => output.push(`spawn error: ${e.message}`));

    const port = await readDevToolsPort(profile, chrome);
    const version = await (await fetch(`http://127.0.0.1:${port}/json/version`, { signal: AbortSignal.timeout(10_000) })).json();
    log(`${version.Browser} on DevTools port ${port}`);
    cdp = await Cdp.connect(version.webSocketDebuggerUrl);

    await waitForExtension(cdp);
    log('extension loaded');
    await checkSimulatedMonitor(cdp);
    log('popup shows the simulated monitor; running the self-test');
    const steps = await runSelftest(cdp);
    await checkPopup(cdp);
    log('popup shows DELL U3425WE · DDC/CI connected');
    return steps;
  } catch (e) {
    if (output.length) console.error(`--- last Chrome output ---\n${output.slice(-40).join('\n')}\n---`);
    throw e;
  } finally {
    if (cdp) {
      await cdp.send('Browser.close', {}, undefined, 5000).catch(() => {});
      cdp.close();
    }
    if (chrome && !(await waitForExit(chrome, 10_000))) killTree(chrome);
    if (chrome) await waitForExit(chrome, 5000);
    cleanup();
    process.removeListener('SIGINT', onSignal);
    process.removeListener('SIGTERM', onSignal);
  }
}

main().then(
  (steps) => {
    console.log(`E2E PASS (${steps} steps)`);
    process.exit(0);
  },
  (e) => {
    console.error(`E2E FAIL: ${e instanceof E2EError ? e.message : e.stack}`);
    process.exit(1);
  },
);
