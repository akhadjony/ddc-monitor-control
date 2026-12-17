import { spawnSync } from 'node:child_process';
import { mkdirSync, writeFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
import { HOST_BIN, hostSession } from '../tests/helpers/host-port.mjs';

export const SESSION = [
  { cmd: 'ping' },
  { cmd: 'detect' },
  { cmd: 'capabilities' },
  { cmd: 'capabilities' },                       // cached: true
  { cmd: 'capabilities', refresh: true },
  { cmd: 'get', code: 0x10 },
  { cmd: 'get', code: 0x99 },                    // UNSUPPORTED
  { cmd: 'get', code: 300 },                     // BAD_ARGUMENT
  { cmd: 'get', code: 16.5 },                    // record whatever the original does
  { cmd: 'getMany', codes: [0x10, 0x12, 0x14, 0x60, 0x99, 0xdc] },
  { cmd: 'getMany', codes: 'x' },
  { cmd: 'getMany', codes: [1, 'a'] },
  { cmd: 'set', code: 0x10, value: 42 },
  { cmd: 'set', code: 0x10, value: 43, verify: true },
  { cmd: 'set', code: 0xdf, value: 1, verify: true },
  { cmd: 'set', code: 0xdc, value: 5, verify: true },
  { cmd: 'getMany', codes: [0x14, 0xdc] },       // Dell linked presets
  { cmd: 'set', code: 0x10, value: -1 },
  { cmd: 'set', code: 0x10, value: 70000 },
  { cmd: 'get', code: 0x10, display: 0 },
  { cmd: 'get', code: 0x10, display: 'MOCK-DEL-41537' },
  { cmd: 'get', code: 0x10, display: 'NOPE' },
  { cmd: 'get', code: 0x10, display: 5 },
  { cmd: 'launch' },
  {},
  { cmd: 'ping', id: 'string-id' },
];
export const CLI = {
  'detect': ['--mock', '--cli', 'detect'],
  'detect-none': ['--mock=none', '--cli', 'detect'],
  'detect-noddc': ['--mock=noddc', '--cli', 'detect'],
  'caps': ['--mock', '--cli', 'caps'],
  'get': ['--mock', '--cli', 'get', '10', '12', '99'],
  'set-verify': ['--mock', '--cli', 'set', '10', '50', '--verify'],
  'set-hex-value': ['--mock', '--cli', 'set', 'dc', '0x05'],
  'bad-code': ['--mock', '--cli', 'get', 'zz'],
  'unknown': ['--mock', '--cli', 'frobnicate'],
  'usage': ['--mock', '--cli'],
};

export const profiles = { u3425we: '--mock', noddc: '--mock=noddc', none: '--mock=none' };

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
  const dir = new URL('../tests/golden/', import.meta.url);
  mkdirSync(dir, { recursive: true });
  const save = (name, data) => writeFileSync(new URL(name, dir), JSON.stringify(data, null, 2) + '\n');
  for (const [name, arg] of Object.entries(profiles)) {
    const session = hostSession([arg]);
    const records = [];
    try {
      for (const request of SESSION) records.push({ request, response: await session.send(request) });
      save(`host-session-${name}.json`, records);
    } finally {
      session.close();
    }
  }
  const codes = {};
  for (const [name, args] of Object.entries(CLI)) {
    const run = spawnSync(HOST_BIN, args);
    if (run.status === null) throw run.error ?? new Error(run.signal);
    writeFileSync(new URL(`cli-${name}.txt`, dir), run.stdout);
    codes[name] = run.status;
  }
  save('cli-exit-codes.json', codes);
}
