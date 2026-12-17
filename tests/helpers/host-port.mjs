// Test helper: runs the real ddc-host binary and exposes it as a Chrome Port-like object.
import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

export const HOST_BIN = fileURLToPath(new URL('../../native/build/ddc-host' + (process.platform === 'win32' ? '.exe' : ''), import.meta.url));
export const REAL_CAPS =
  '(prot(monitor)type(LCD)model(U3425WE)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(01 04 05 06 08 09 0B 0C) 16 18 1A 52 60(19 0F 11 ) 62 66(00F2) 67 68 87 AC AE B2 B6 C6 C8 C9 CA CC(02 0A 03 04 08 09 0D 06 ) D6(01 04 05) DC(00 03 05 ) DF E0 E1 E2(00 02 04 0C 0D 0F 10 11 13 0B 1A 1B 3D 14 ) E4(00 01) E5 E7(02 03) E8 E9(00 01 02 21 22 24 2B 2C ) EA(FC F8 ) F0(09 0A A1 ) EE EF(00 01 0F) F1 F2 FD)mswhql(1)asset_eep(40)mccs_ver(2.1))';

const live = new Set();

export function requireHost() {
  if (!existsSync(HOST_BIN)) throw new Error(`Build the helper first: make -C native (missing ${HOST_BIN})`);
}

export function frame(obj) {
  const body = Buffer.from(typeof obj === 'string' ? obj : JSON.stringify(obj));
  const head = Buffer.alloc(4);
  head.writeUInt32LE(body.length);
  return Buffer.concat([head, body]);
}

/** Spawns ddc-host and returns a Port-like object (postMessage / onMessage / onDisconnect). */
export function hostPort(args = ['--mock']) {
  requireHost();
  const proc = spawn(HOST_BIN, args, { stdio: ['pipe', 'pipe', 'pipe'] });
  live.add(proc);
  const onMessage = [];
  const onDisconnect = [];
  let buf = Buffer.alloc(0);
  proc.stdout.on('data', (chunk) => {
    buf = Buffer.concat([buf, chunk]);
    while (buf.length >= 4) {
      const len = buf.readUInt32LE(0);
      if (buf.length < 4 + len) break;
      const msg = JSON.parse(buf.subarray(4, 4 + len).toString('utf8'));
      buf = buf.subarray(4 + len);
      onMessage.forEach((f) => f(msg));
    }
  });
  proc.on('exit', () => {
    live.delete(proc);
    onDisconnect.forEach((f) => f());
  });
  return {
    proc,
    postMessage: (m) => proc.stdin.write(frame(m)),
    writeRaw: (bytes) => proc.stdin.write(bytes),
    onMessage: { addListener: (f) => onMessage.push(f) },
    onDisconnect: { addListener: (f) => onDisconnect.push(f) },
    disconnect: () => proc.kill(),
  };
}

/** Simple request/response wrapper for direct host tests. */
export function hostSession(args) {
  const port = hostPort(args);
  const waiting = [];
  port.onMessage.addListener((m) => waiting.shift()?.(m));
  let id = 0;
  return {
    port,
    send(msg) {
      return new Promise((resolve) => {
        waiting.push(resolve);
        port.postMessage({ id: ++id, ...msg });
      });
    },
    raw(bytes) {
      return new Promise((resolve) => {
        waiting.push(resolve);
        port.writeRaw(bytes);
      });
    },
    close: () => port.disconnect(),
  };
}

export function killAllHosts() {
  for (const p of live) p.kill();
}
