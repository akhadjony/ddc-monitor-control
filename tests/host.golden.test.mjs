import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { CLI, SESSION, profiles } from '../scripts/record-golden.mjs';
import { HOST_BIN, hostSession } from './helpers/host-port.mjs';

const read = name => readFileSync(new URL(`golden/${name}`, import.meta.url), 'utf8');
for (const [name, arg] of Object.entries(profiles)) {
  test(`host session matches original: ${name}`, async t => {
    const records = JSON.parse(read(`host-session-${name}.json`));
    assert.deepEqual(records.map(r => r.request), SESSION);
    const session = hostSession([arg]);
    t.after(() => session.close());
    for (const [i, request] of SESSION.entries()) {
      assert.deepEqual(await session.send(request), records[i].response);
    }
  });
}

const codes = JSON.parse(read('cli-exit-codes.json'));
for (const [name, args] of Object.entries(CLI)) {
  test(`CLI matches original: ${name}`, () => {
    const run = spawnSync(HOST_BIN, args);
    assert.equal(run.status, codes[name]);
    assert.equal(run.stdout.toString('hex'), Buffer.from(read(`cli-${name}.txt`)).toString('hex'));
  });
}
