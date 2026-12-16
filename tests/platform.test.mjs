// Per-OS help text in the popup: install steps, notes, DDC/CI tips and host issue messages.
import test from 'node:test';
import assert from 'node:assert/strict';
import { HELP, helpFor, issueText, SUPPORTED } from '../extension/lib/platform.js';
import { INSTALL_URLS, REPO_URL } from '../extension/lib/links.js';

test('macOS, Linux and Windows each get full help', () => {
  assert.deepEqual(SUPPORTED, ['mac', 'linux', 'win']);
  for (const os of ['mac', 'linux', 'win']) {
    const help = helpFor(os);
    assert.ok(help, os);
    assert.equal(help.installSteps.length, 2, `${os} install steps`);
    assert.equal(typeof help.note, 'string', `${os} note`);
    assert.ok(help.note.length > 0, `${os} note`);
    assert.ok(help.where.length > 0 && help.noDisplay.length > 0, `${os} where / noDisplay`);
    assert.equal(help.noDdcTips.length, 3, `${os} DDC/CI tips`);
    assert.equal(help.installUrl, INSTALL_URLS[os], `${os} install URL`);
  }
});

test('ChromeOS and other systems get no help', () => {
  assert.equal(helpFor('cros'), null);
  assert.equal(helpFor('openbsd'), null);
  assert.equal(helpFor(undefined), null);
});

test('install steps name the right installer', () => {
  assert.deepEqual(helpFor('mac').installSteps[1][1], { code: './scripts/install.sh' });
  assert.deepEqual(helpFor('linux').installSteps[1][1], { code: './scripts/install.sh' });
  assert.deepEqual(helpFor('win').installSteps[1][1], { code: 'scripts\\install-windows.cmd' });
});

test('host issue codes have messages; unknown codes do not', () => {
  assert.ok(issueText('I2C_PERMISSION').some((p) => p?.code === './scripts/install.sh --setup-i2c'));
  for (const code of ['I2C_DEV_MISSING', 'I2C_PERMISSION', 'I2C_BUSY', 'NO_I2C_BUS', 'NO_PHYSICAL_MONITOR']) {
    const parts = issueText(code);
    assert.ok(Array.isArray(parts) && parts.length > 0, code);
  }
  assert.equal(issueText(''), null);
  assert.equal(issueText('X'), null);
  assert.equal(issueText(undefined), null);
  assert.equal(issueText('toString'), null, 'no inherited object keys');
});

test('Linux and Windows help never mentions a Mac', () => {
  const strings = (v) =>
    typeof v === 'string' ? [v] : Array.isArray(v) ? v.flatMap(strings) : v && typeof v === 'object' ? Object.values(v).flatMap(strings) : [];
  for (const os of ['linux', 'win']) {
    const all = strings(HELP[os]);
    assert.ok(all.length > 5, `${os} has text`);
    for (const s of all) assert.ok(!s.includes('Mac'), `${os}: "${s}"`);
  }
});

test('install URLs live in the repository', () => {
  assert.deepEqual(Object.keys(INSTALL_URLS).sort(), ['linux', 'mac', 'win']);
  for (const url of Object.values(INSTALL_URLS)) assert.ok(url.startsWith(REPO_URL), url);
  assert.equal(INSTALL_URLS.mac, `${REPO_URL}#install-on-macos`);
  assert.equal(INSTALL_URLS.linux, `${REPO_URL}#install-on-linux`);
  assert.equal(INSTALL_URLS.win, `${REPO_URL}#install-on-windows`);
});
