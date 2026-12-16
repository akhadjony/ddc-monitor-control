import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';

const host = 'com.ddc_monitor_control.host';
const browsers = ['Google\\Chrome', 'Chromium', 'Microsoft\\Edge', 'BraveSoftware\\Brave-Browser', 'Vivaldi'];
const keys = browsers.map(browser => `HKCU\\Software\\${browser}\\NativeMessagingHosts\\${host}`);
const flags = ['-NoProfile', '-ExecutionPolicy', 'Bypass'];

function registered(key) {
  // A failed reg query alone cannot distinguish a missing key from access denied.
  const result = execFileSync('powershell', [...flags, '-Command',
    `Test-Path -LiteralPath 'Registry::${key.replace('HKCU', 'HKEY_CURRENT_USER')}' -ErrorAction Stop`],
    { encoding: 'utf8' }).trim();
  assert.match(result, /^(True|False)$/);
  return result === 'True';
}

test('Windows installer registers the helper and uninstall removes it', {
  skip: process.platform !== 'win32',
}, () => {
  const tmp = mkdtempSync(join(tmpdir(), 'ddc install-'));
  const dir = join(tmp, 'DDCMonitorControl');
  const env = { ...process.env, LOCALAPPDATA: tmp };
  function run(script, ...args) {
    const result = spawnSync('powershell', [...flags, '-File', `scripts/${script}.ps1`, ...args],
      { env, encoding: 'utf8' });
    assert.equal(result.status, 0, result.error?.message || result.stderr || result.stdout);
  }

  const backups = new Map();
  let started = false;
  try {
    for (const [i, key] of keys.entries()) {
      if (!registered(key)) continue;
      const backup = join(tmp, `browser-${i}.reg`);
      execFileSync('reg', ['export', key, backup, '/y']);
      backups.set(key, backup);
    }
    started = true;
    run('install', '-HostExe', 'native/build/ddc-host.exe');
    const manifestPath = join(dir, host + '.json');
    for (const key of keys) {
      const query = execFileSync('reg', ['query', key, '/ve'], { encoding: 'utf8' });
      assert.equal(query.match(/REG_SZ\s+(.+)/)?.[1].trim(), manifestPath);
    }
    const manifest = JSON.parse(readFileSync(manifestPath, 'utf8'));
    assert.equal(manifest.name, host);
    assert.equal(manifest.type, 'stdio');
    assert.deepEqual(manifest.allowed_origins, ['chrome-extension://eglcnfgfmammkfcckcfndnhkephakjmf/']);
    assert.equal(manifest.path, join(dir, 'ddc-host.exe'));
    assert.ok(existsSync(manifest.path));
    const detected = execFileSync(manifest.path, ['--mock', '--cli', 'detect'], { encoding: 'utf8' });
    assert.equal(JSON.parse(detected).result.displays[0].name, 'DELL U3425WE');
    run('uninstall');
    for (const key of keys) assert.equal(registered(key), false);
    assert.equal(existsSync(dir), false);
  } finally {
    const errors = [];
    if (started) {
      for (const key of keys) {
        try {
          if (backups.has(key)) {
            // Import merges values. Clear the test default even if the old key had none.
            spawnSync('reg', ['delete', key, '/ve', '/f']);
            execFileSync('reg', ['import', backups.get(key)]);
          } else if (registered(key)) {
            execFileSync('reg', ['delete', key, '/f']);
          }
        } catch (error) {
          errors.push(error);
        }
      }
    }
    if (errors.length) throw new AggregateError(errors, `Registry restore failed. Backups kept in ${tmp}`);
    rmSync(tmp, { recursive: true, force: true });
  }
});
