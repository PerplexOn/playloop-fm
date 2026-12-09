// The viewer page's WAV (2.0.2): the song the FM-1 sends, played by playloop.wasm as the page does it.
// A pattern: its second loop, exactly a loop long, and it loops (the third sounds as the second). The song: once
// through from its first step, then it stops and rings out for 5 s.
// node test-wav.mjs ../../docs/playloop.wasm /tmp/wav_song.bin
import fs from "fs";
const [wasmPath, songPath] = process.argv.slice(2);
const wasm = fs.readFileSync(wasmPath), song = fs.readFileSync(songPath), SR = 44100;
let fails = 0;
const check = (ok, what) => { if (!ok) { fails++; console.log("FAIL " + what); } };
async function eng() {
  const { instance } = await WebAssembly.instantiate(wasm, {});
  const W = instance.exports;
  W.emu_flash_blank(); W.emu_init(SR, 0);
  new Uint8Array(W.memory.buffer, W.emu_export_buf(), song.length).set(song);
  return W;
}
function render(W, total) {
  const L = new Float32Array(total);
  for (let at = 0; at < total;) { const k = Math.min(4096, total - at); W.emu_export_audio(k); L.set(new Float32Array(W.memory.buffer, W.emu_left(), k), at); at += k; }
  return L;
}
const rms = (L, a, b) => { let s = 0; for (let i = a; i < b; i++) s += L[i] ** 2; return Math.sqrt(s / (b - a)); };
const env = (L, a, n) => { const o = []; for (let k = 0; k + 441 <= n; k += 441) o.push(rms(L, a + k, a + k + 441)); return o; };
function corr(x, y) {
  const mx = x.reduce((a, v) => a + v) / x.length, my = y.reduce((a, v) => a + v) / y.length;
  let n = 0, a = 0, b = 0; for (let i = 0; i < x.length; i++) { n += (x[i] - mx) * (y[i] - my); a += (x[i] - mx) ** 2; b += (y[i] - my) ** 2; }
  return n / Math.sqrt(a * b);
}
{
  const W = await eng();
  check(W.emu_export_info(song.length) > 0, "the song has a chain");
  check((W.emu_export_used() & 1) === 1, "pattern 1 is in use");
}
{ // a pattern loop
  const W = await eng(), ticks = W.emu_export_start(song.length, 0, 0, 0), lead = W.emu_export_lead();
  const loop = Math.round(ticks * W.emu_export_step()), L = render(W, lead + 3 * loop);
  check(ticks > 0 && ticks % 16 === 0, "a pattern loop is whole bars: " + ticks);
  check(loop === Math.round(ticks * 15 / W.emu_export_bpm() * SR), "a loop is its bars long, to the sample");
  check(rms(L, lead + loop, lead + 2 * loop) > 0.02, "the loop is not silent");
  check(corr(env(L, lead + loop, loop), env(L, lead + 2 * loop, loop)) > 0.99, "the next loop sounds as this one (it loops)");
}
{ // the song, then 5 s
  const W = await eng(), ticks = W.emu_export_start(song.length, 1, 0, 0), lead = W.emu_export_lead();
  const loop = Math.round(ticks * W.emu_export_step()), L = render(W, lead + loop + 5 * SR), end = lead + loop;
  check(rms(L, lead, end) > 0.02, "the song is not silent");
  check(rms(L, end + 2 * SR, end + 5 * SR) < 0.01, "after the song it only rings out");
  check(rms(L, lead, lead + 2000) > 0.05, "the song starts on its first step");
}
console.log(fails ? "wav: " + fails + " failed" : "wav: ok");
process.exit(fails ? 1 : 0);
