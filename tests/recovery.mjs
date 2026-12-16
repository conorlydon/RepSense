// Explicit bench test. Changes calibration and stops data-ready on an idle board.
import assert from 'node:assert/strict';
import {setTimeout as wait} from 'node:timers/promises';
const url = 'http://192.168.4.1/api';
let id = 0;
async function send(body) {
  return fetch(url, {method: 'POST', headers: {'Content-Type': 'application/json'},
    body, signal: AbortSignal.timeout(3000)});
}
async function command(op) {
  const response = await send(JSON.stringify({op, id: ++id, after: 0}));
  assert.equal(response.status, 200);
  const state = await response.json();
  assert.equal(state.id, id);
  return state;
}
const before = await command('status');
assert.ok(before.online && !before.active && !before.cal, 'Stop the set and finish calibration first');
for (const body of ['{}', '{"op":"status","id":1,"after":0}extra',
  '{"op":"start","id":1,"kg":-1}', '{"op":"start","id":1,"kg":10,"exercise":"invalid"}']) {
  const response = await send(body);
  await response.text();
  assert.equal(response.status, 400);
}
assert.equal((await command('testInterrupt')).error, '');
const start = Date.now();
let observedOffline = false;
while (Date.now() - start < 8000) {
  const state = await command('status');
  assert.equal(state.boot, before.boot);
  assert.equal(state.set, before.set);
  assert.equal(state.count, before.count);
  if (!state.online) observedOffline = true;
  if (state.online && state.outages === before.outages + 1) {
    assert.ok(!state.active && !state.ready);
    console.log({observedOffline, recoveredMs: Date.now() - start, count: state.count});
    console.log('PASS interrupt timeout and restart. Calibrate again before the next set.');
    process.exit(0);
  }
  await wait(50);
}
throw Error('No recovery within eight seconds');
