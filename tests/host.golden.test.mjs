import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { CLI, SESSION, profiles } from '../scripts/record-golden.mjs';
import { HOST_BIN, hostSession } from './helpers/host-port.mjs';

const platform = { darwin: 'macos', linux: 'linux', win32: 'windows' }[process.platform];
const read = name => readFileSync(new URL(`golden/${name}`, import.meta.url), 'utf8');
for (const [name, arg] of Object.entries(profiles)) {
  test(`host session matches original: ${name}`, async t => {
    const records = JSON.parse(read(`host-session-${name}.json`));
    assert.deepEqual(records.map(r => r.request), SESSION);
    const session = hostSession([arg]);
    t.after(() => session.close());
    for (const [i, request] of SESSION.entries()) {
      const expected = records[i].response;
      if (expected.result?.platform === 'macos') expected.result.platform = platform;
      assert.deepEqual(await session.send(request), expected);
    }
  });
}

const codes = JSON.parse(read('cli-exit-codes.json'));
for (const [name, args] of Object.entries(CLI)) {
  test(`CLI matches original: ${name}`, () => {
    const run = spawnSync(HOST_BIN, args);
    assert.equal(run.status, codes[name]);
    const expected = read(`cli-${name}.txt`).replace('"platform" : "macos"', `"platform" : "${platform}"`);
    assert.equal(run.stdout.toString('hex'), Buffer.from(expected).toString('hex'));
  });
}
