import test from 'node:test';
import assert from 'node:assert/strict';
import { nextChange, parseTime, periodAt } from '../extension/lib/schedule.js';

const at = (hh, mm, day = 9) => new Date(2026, 11, day, hh, mm, 0);

test('parses HH:MM', () => {
  assert.equal(parseTime('07:30'), 450);
  assert.equal(parseTime('0:00'), 0);
  assert.equal(parseTime('24:00'), null);
  assert.equal(parseTime('7.30'), null);
  assert.equal(parseTime(undefined), null);
});

test('day window inside one calendar day', () => {
  const s = { dayStart: '07:00', nightStart: '19:00' };
  assert.equal(periodAt(at(6, 59), s), 'night');
  assert.equal(periodAt(at(7, 0), s), 'day');
  assert.equal(periodAt(at(18, 59), s), 'day');
  assert.equal(periodAt(at(19, 0), s), 'night');
  assert.equal(periodAt(at(0, 30), s), 'night');
});

test('day window that wraps past midnight', () => {
  const s = { dayStart: '20:00', nightStart: '04:00' }; // night-shift worker
  assert.equal(periodAt(at(22, 0), s), 'day');
  assert.equal(periodAt(at(3, 59), s), 'day');
  assert.equal(periodAt(at(4, 0), s), 'night');
  assert.equal(periodAt(at(12, 0), s), 'night');
});

test('falls back to defaults for invalid times and equal bounds', () => {
  assert.equal(periodAt(at(12, 0), { dayStart: 'x', nightStart: 'y' }), 'day');
  assert.equal(periodAt(at(23, 0), {}), 'night');
  assert.equal(periodAt(at(23, 0), { dayStart: '08:00', nightStart: '08:00' }), 'day');
});

test('computes the next switch time', () => {
  const s = { dayStart: '07:00', nightStart: '19:00' };
  assert.deepEqual(nextChange(at(12, 0), s), at(19, 0));
  assert.deepEqual(nextChange(at(20, 0), s), at(7, 0, 10));
  assert.deepEqual(nextChange(at(5, 0), s), at(7, 0));
});
