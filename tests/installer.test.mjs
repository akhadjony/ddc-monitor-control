// Runs the real installer and uninstaller into a temporary HOME. DDC_INSTALL_TEST=1 makes the
// installer reuse native/build/ddc-host, never use sudo, and check the installed helper against
// its simulated monitor, so no real monitor is touched.
import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import {
  accessSync, chmodSync, constants, existsSync, mkdirSync, mkdtempSync, readdirSync,
  readFileSync, rmSync, writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative } from 'node:path';
import { fileURLToPath } from 'node:url';
import { requireHost } from './helpers/host-port.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const HOST_NAME = 'com.ddc_monitor_control.host';
const EXT_ID = 'eglcnfgfmammkfcckcfndnhkephakjmf';
const LINUX = process.platform === 'linux';
const MAC = process.platform === 'darwin';

// Every browser config dir the installer knows, relative to its config root.
const LINUX_BROWSERS = [
  'google-chrome', 'google-chrome-beta', 'google-chrome-unstable', 'chromium',
  'BraveSoftware/Brave-Browser', 'microsoft-edge', 'microsoft-edge-beta', 'microsoft-edge-dev', 'vivaldi',
];
const MAC_BROWSERS = [
  'Google/Chrome', 'Google/Chrome Beta', 'Google/Chrome Dev', 'Google/Chrome Canary', 'Chromium',
  'BraveSoftware/Brave-Browser', 'Microsoft Edge',
];

const skipUnix = !(LINUX || MAC) && 'the Windows installer has its own tests';
const skipLinux = !LINUX && 'Linux only';

/** A temporary HOME plus a PATH whose `sudo` only records that it was called. */
function sandbox() {
  const dir = mkdtempSync(join(tmpdir(), 'ddc-installer-'));
  const home = join(dir, 'home');
  const bin = join(dir, 'bin');
  mkdirSync(home);
  mkdirSync(bin);
  const sudoLog = join(dir, 'sudo.log');
  writeFileSync(join(bin, 'sudo'), `#!/bin/sh\necho "$*" >> '${sudoLog}'\nexit 1\n`);
  chmodSync(join(bin, 'sudo'), 0o755);
  const env = { ...process.env, HOME: home, PATH: `${bin}:${process.env.PATH}`, DDC_INSTALL_TEST: '1' };
  delete env.XDG_CONFIG_HOME;
  delete env.XDG_DATA_HOME;
  delete env.INCLUDE_DEV;
  return {
    dir, home, env,
    run: (script, args = [], extraEnv = {}) =>
      spawnSync('bash', [join(ROOT, 'scripts', script), ...args], {
        cwd: ROOT, env: { ...env, ...extraEnv }, encoding: 'utf8', timeout: 120_000,
      }),
    sudoCalls: () => (existsSync(sudoLog) ? readFileSync(sudoLog, 'utf8') : ''),
    cleanup: () => rmSync(dir, { recursive: true, force: true }),
  };
}

function files(dir) {
  return readdirSync(dir, { recursive: true, withFileTypes: true })
    .filter((e) => !e.isDirectory())
    .map((e) => relative(dir, join(e.parentPath, e.name)))
    .sort();
}

function checkManifest(file, dest) {
  const m = JSON.parse(readFileSync(file, 'utf8'));
  assert.equal(m.name, HOST_NAME);
  assert.equal(m.type, 'stdio');
  assert.deepEqual(m.allowed_origins, [`chrome-extension://${EXT_ID}/`]);
  assert.equal(m.path, join(dest, 'ddc-host'));
  accessSync(m.path, constants.X_OK);
  const detect = spawnSync(m.path, ['--mock', '--cli', 'detect'], { encoding: 'utf8' });
  assert.equal(detect.status, 0, detect.stderr);
  assert.equal(JSON.parse(detect.stdout).result.displays[0].name, 'DELL U3425WE');
  return m;
}

function checkInstallOutput(r) {
  const out = r.stdout + r.stderr;
  assert.equal(r.status, 0, out);
  assert.match(r.stdout, /simulated monitor/, 'test mode checks the helper with --mock');
  assert.match(r.stdout, /^ +name: "DELL U3425WE"$/m);
  assert.match(r.stdout, /^ +ddc: true$/m, 'the summary has no trailing JSON commas');
  assert.match(r.stdout, /Extension ID: eglcnfgfmammkfcckcfndnhkephakjmf/);
}

test('installs into a temporary HOME, then uninstalls everything', { skip: skipUnix }, () => {
  requireHost();
  const s = sandbox();
  try {
    const configRoot = LINUX ? join(s.home, '.config') : join(s.home, 'Library', 'Application Support');
    const browser = LINUX ? 'google-chrome' : 'Google/Chrome';
    const dest = LINUX
      ? join(s.home, '.local', 'share', 'DDCMonitorControl')
      : join(configRoot, 'DDCMonitorControl');
    mkdirSync(join(configRoot, browser), { recursive: true });

    const r = s.run('install.sh');
    checkInstallOutput(r);
    const manifestFile = join(configRoot, browser, 'NativeMessagingHosts', `${HOST_NAME}.json`);
    checkManifest(manifestFile, dest);

    // The extension copy leaves out the self-test pages unless INCLUDE_DEV=1.
    assert.ok(existsSync(join(dest, 'extension', 'manifest.json')));
    assert.ok(!existsSync(join(dest, 'extension', 'dev')), 'no extension/dev');

    // Only the one manifest; no browser dir that did not exist was created.
    for (const b of LINUX ? LINUX_BROWSERS : MAC_BROWSERS) {
      if (b !== browser) assert.ok(!existsSync(join(configRoot, b)), `nothing written for ${b}`);
    }
    const written = files(s.home).filter((f) => !f.startsWith(relative(s.home, dest)));
    assert.deepEqual(written, [relative(s.home, manifestFile)]);
    const buses = LINUX ? readdirSync('/dev').filter((n) => /^i2c-\d+$/.test(n)) : [];
    if (LINUX && buses.length === 0) assert.match(r.stdout, /--setup-i2c/, 'I2C hint');

    const u = s.run('uninstall.sh');
    assert.equal(u.status, 0, u.stdout + u.stderr);
    assert.ok(!existsSync(manifestFile), 'manifest removed');
    assert.ok(!existsSync(dest), 'install dir removed');
    assert.equal(s.sudoCalls(), '', 'sudo is never called');
  } finally {
    s.cleanup();
  }
});

test('Linux: follows XDG dirs and registers every browser that is there', { skip: skipLinux }, () => {
  requireHost();
  const s = sandbox();
  try {
    const config = join(s.dir, 'xdg-config');
    // Quotes, a backslash and a space must survive into the manifest's JSON path.
    const data = join(s.dir, 'xdg "data" \\ dir');
    const present = ['chromium', 'BraveSoftware/Brave-Browser', 'vivaldi'];
    for (const b of present) mkdirSync(join(config, b), { recursive: true });
    const env = { XDG_CONFIG_HOME: config, XDG_DATA_HOME: data, INCLUDE_DEV: '1' };

    const r = s.run('install.sh', [], env);
    checkInstallOutput(r);
    const dest = join(data, 'DDCMonitorControl');
    for (const b of LINUX_BROWSERS) {
      const f = join(config, b, 'NativeMessagingHosts', `${HOST_NAME}.json`);
      if (present.includes(b)) checkManifest(f, dest);
      else assert.ok(!existsSync(join(config, b)), `nothing written for ${b}`);
    }
    assert.ok(existsSync(join(dest, 'extension', 'dev')), 'INCLUDE_DEV=1 keeps extension/dev');
    assert.deepEqual(readdirSync(s.home), [], 'nothing written to HOME');

    const u = s.run('uninstall.sh', [], env);
    assert.equal(u.status, 0, u.stdout + u.stderr);
    for (const b of present) assert.ok(!existsSync(join(config, b, 'NativeMessagingHosts', `${HOST_NAME}.json`)));
    assert.ok(!existsSync(dest));
    assert.equal(s.sudoCalls(), '');
  } finally {
    s.cleanup();
  }
});

test('stops with a clear message when no browser is installed', { skip: skipUnix }, () => {
  requireHost();
  const s = sandbox();
  try {
    const r = s.run('install.sh');
    assert.equal(r.status, 1);
    assert.match(r.stderr, /No Chromium-based browser profile found/);
    assert.ok(!files(s.home).some((f) => f.endsWith(`${HOST_NAME}.json`)), 'no manifest anywhere');
    assert.equal(s.sudoCalls(), '');
  } finally {
    s.cleanup();
  }
});

test('Linux: warns that Flatpak and Snap browsers cannot start the helper', { skip: skipLinux }, () => {
  requireHost();
  const s = sandbox();
  try {
    mkdirSync(join(s.home, '.config', 'google-chrome'), { recursive: true });
    mkdirSync(join(s.home, 'snap', 'chromium'), { recursive: true });
    const r = s.run('install.sh');
    checkInstallOutput(r);
    assert.match(r.stderr, /Flatpak or Snap/);
  } finally {
    s.cleanup();
  }
});

test('Linux: --setup-i2c in test mode never calls sudo', { skip: skipLinux }, () => {
  requireHost();
  const s = sandbox();
  try {
    mkdirSync(join(s.home, '.config', 'google-chrome'), { recursive: true });
    const r = s.run('install.sh', ['--setup-i2c']);
    // Test mode refuses every system command, as a denied sudo would: the setup must say it
    // is incomplete and fail, not advise a restart that cannot help.
    assert.notEqual(r.status, 0, r.stdout + r.stderr);
    assert.match(r.stderr, /test mode/);
    assert.match(r.stderr, /I²C setup is incomplete/);
    assert.doesNotMatch(r.stdout, /Restart the computer/);
    assert.equal(s.sudoCalls(), '', 'sudo is never called');
    for (const kind of ['modules', 'udev']) {
      assert.ok(!existsSync(join(s.home, '.local', 'share', `.ddc-monitor-control-i2c.${kind}`)), kind);
    }
  } finally {
    s.cleanup();
  }
});

test('Linux: --remove-i2c-setup keeps its records when removal is refused', { skip: skipLinux }, () => {
  requireHost();
  const s = sandbox();
  try {
    mkdirSync(join(s.home, '.config', 'google-chrome'), { recursive: true });
    assert.equal(s.run('install.sh').status, 0);
    // Records as a successful --setup-i2c leaves them; they live outside the helper folder.
    const share = join(s.home, '.local', 'share');
    const stamps = ['modules', 'udev'].map((k) => join(share, `.ddc-monitor-control-i2c.${k}`));
    for (const f of stamps) writeFileSync(f, '');

    const plain = s.run('uninstall.sh');
    assert.equal(plain.status, 0, plain.stdout + plain.stderr);
    assert.match(plain.stdout, /--remove-i2c-setup/, 'a plain uninstall says the I²C setup is still there');
    for (const f of stamps) assert.ok(existsSync(f), 'a plain uninstall keeps the records');

    const r = s.run('uninstall.sh', ['--remove-i2c-setup']);
    assert.notEqual(r.status, 0, r.stdout + r.stderr);
    assert.match(r.stderr, /again/);
    assert.equal(s.sudoCalls(), '', 'sudo is never called');
    for (const f of stamps) assert.ok(existsSync(f), 'records stay until their file is removed');
  } finally {
    s.cleanup();
  }
});
