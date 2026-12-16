// Run on a laptop joined to RepSense. Leave the phone dashboard open.
const base = 'http://192.168.4.1';
const seconds = Number(process.argv[2] || 60);
if (!Number.isInteger(seconds) || seconds < 1 || seconds > 600)
  throw Error('Use 1–600 seconds');
async function snapshot(method) {
  const r = await fetch(base + '/timing', {method, signal: AbortSignal.timeout(5000)});
  if (!r.ok) throw Error('Timing endpoint unavailable');
  return r.json();
}
await snapshot('POST');
let ok = 0, failed = 0, seq = 1;
const until = Date.now() + seconds * 1000;
async function client() {
  while (Date.now() < until) {
    const id = seq++;
    try {
      const r = await fetch(base + '/api', {
        method: 'POST', headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({id, op:'status', after:0, accelAfter:0}),
        signal: AbortSignal.timeout(2000)
      });
      const reply = await r.json();
      if (!r.ok || reply.id !== id || !reply.online) throw Error();
      ok++;
    } catch { failed++; }
  }
}
await Promise.all([client(), client()]);
const timing = await snapshot('GET');
console.log(JSON.stringify({ok, failed, timing}, null, 2));
if (!ok || failed || timing.hz < 95 || timing.hz > 105 ||
    timing.min_us < 8000 || timing.max_us > 12000 || timing.complete_us >= 10000 ||
    timing.overrun || timing.missed || timing.late || timing.i2c_errors || timing.outages)
  process.exitCode = 1;
