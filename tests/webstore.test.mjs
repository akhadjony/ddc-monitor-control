import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { REPO_URL, INSTALL_HELPER_URL, PRIVACY_URL } from '../extension/lib/links.js';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const manifest = JSON.parse(readFileSync(new URL('../extension/manifest.json', import.meta.url), 'utf8'));

test('store package leaves out the manifest key and the self-test pages', () => {
  const out = execFileSync('./scripts/package-webstore.sh', { cwd: ROOT }).toString();
  const zip = /Built (.+\.zip)/.exec(out)[1];
  const files = execFileSync('unzip', ['-Z1', zip]).toString().trim().split('\n');
  assert.ok(files.includes('manifest.json'), 'manifest at the zip root');
  assert.ok(files.includes('popup.html') && files.includes('background.js'));
  assert.ok(!files.some((f) => f.startsWith('dev/')), 'no self-test pages');
  const packed = JSON.parse(execFileSync('unzip', ['-p', zip, 'manifest.json']).toString());
  assert.equal(packed.key, undefined, 'the store refuses a key on first upload');
  assert.equal(packed.version, manifest.version);
  assert.ok(zip.endsWith(`ddc-monitor-control-${manifest.version}.zip`));
});

test('public links agree with each other', () => {
  assert.equal(manifest.homepage_url, REPO_URL);
  assert.ok(INSTALL_HELPER_URL.startsWith(REPO_URL) && PRIVACY_URL.startsWith(REPO_URL));
  const listing = readFileSync(new URL('../docs/webstore/LISTING.md', import.meta.url), 'utf8');
  assert.ok(listing.includes(PRIVACY_URL), 'listing has the privacy policy URL');
  assert.ok(listing.includes(INSTALL_HELPER_URL), 'listing has the install guide URL');
});

test('store listing texts fit the store limits', () => {
  assert.ok(manifest.name.length <= 75);
  assert.ok(manifest.description.length <= 132);
  const listing = readFileSync(new URL('../docs/webstore/LISTING.md', import.meta.url), 'utf8');
  assert.ok(listing.includes(manifest.description), 'summary in LISTING.md matches the manifest');
});
