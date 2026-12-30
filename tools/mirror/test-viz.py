#!/usr/bin/env python3
# The viewer page's visuals against the real sequencer: PlayLoop (docs/playloop.wasm) behind a pretended MIDI port.
# usage: python3 test-viz.py [chrome] [folder for pictures]   (needs playwright; not in the CI)
import sys, threading, http.server, functools, os
from playwright.sync_api import sync_playwright
DOCS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../docs')
class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), functools.partial(Quiet, directory=DOCS))
threading.Thread(target=srv.serve_forever, daemon=True).start()
FAKE = r"""
window.FM = { old: false, W: null, viz: 0, knob: 6, asked: 0, sent: 0, pic: 0 };
const inp = { id: 'i', name: 'PLAYLOOP FM', onmidimessage: null }, say = (b) => inp.onmidimessage && inp.onmidimessage({ data: Uint8Array.from(b) });
const out = { id: 'o', name: 'PLAYLOOP FM', send(m) {
  if (m[3] === 0x4C) say([0xF0, 0x7D, 0x46, 0x4C, 1, ...[...(FM.old ? 'PLAYLOOP FM 2.8.1' : 'PLAYLOOP FM 2.9.0')].map((c) => c.charCodeAt(0)), 0, 0xF7]);
  if (m[3] === 0x53 && (m[4] === 0x10 || m[4] === 0x11)) { FM.pic++; say([0xF0, 0x7D, 0x46, 0x53, 0x14, 0x46, 0x7F, 3, 0, 0, 0, 0xF7]); say([0xF0, 0x7D, 0x46, 0x53, 0x13, 0xF7]); }
  if (m[3] === 0x56 && !FM.old) { FM.asked++; FM.viz = performance.now(); } } };
FM.say = say; navigator.requestMIDIAccess = async () => ({ inputs: new Map([['i', inp]]), outputs: new Map([['o', out]]) });
FM.start = async () => {
  const { instance } = await WebAssembly.instantiate(await (await fetch('playloop.wasm')).arrayBuffer(), {}); const W = FM.W = instance.exports;
  W.emu_flash_blank(); W.emu_init(44100, 0); let ms = 0, last = '';
  const run = (n) => { for (let i = 0; i < n; i++) { ms += 16; W.emu_frame(ms); W.emu_audio(706); } };
  const tap = (b, k, n) => { W.emu_input(b, k, 800); run(n); W.emu_input(0, 0, 800); run(4); };
  run(300); tap(1 << 8, 0, 4); tap(1 << 8, 0, 90); tap(1 << 10, 0, 4);
  FM.held = 0; setInterval(() => { W.emu_input(FM.held ? 1 : 0, FM.held, 800); run(1);
    const r = [...new Uint8Array(W.memory.buffer, W.emu_viz(), 58)], m = r.slice(0, r.indexOf(0xF7) + 1), s = m.join();
    if (FM.viz && performance.now() - FM.viz < 3000 && s !== last) { last = s; FM.sent++; say(m); } }, 16); };
"""
bad = 0
def ok(what, x):
    global bad
    print(('ok   ' if x else 'FAIL ') + what); bad += not x
with sync_playwright() as p:
    b = p.chromium.launch(executable_path=sys.argv[1] if len(sys.argv) > 1 else None, args=['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'])
    pg = b.new_page(viewport={'width': 1100, 'height': 700}); errs = []
    pg.on('pageerror', lambda e: errs.append(str(e))); pg.add_init_script(FAKE)
    pg.goto(f'http://127.0.0.1:{srv.server_port}/index.html'); pg.evaluate('FM.start()'); pg.wait_for_timeout(500)
    if not pg.evaluate("document.body.classList.contains('live')"): pg.click('#connect')
    pg.wait_for_timeout(1500); pic = lambda n: pg.screenshot(path=f'{sys.argv[2]}/{n}.png') if len(sys.argv) > 2 else None
    pic('p0'); ok('the button is there', pg.is_visible('#vis')); pg.click('#vis'); pg.wait_for_timeout(1500)
    ok('the FM-1 is asked and answers', pg.evaluate('FM.asked') > 0 and pg.evaluate('FM.sent') > 5)
    ok('notes arrive', pg.evaluate('viz.visuals.count.reduce((a, c) => a + c)') > 2); ok('it plays', pg.evaluate('viz.visuals.playing')); pic('p1')
    n = pg.evaluate('FM.pic'); pg.wait_for_timeout(2500); ok('the picture rests meanwhile', pg.evaluate('FM.pic') == n)
    ok('still live', pg.evaluate("document.body.classList.contains('live')"))
    pg.evaluate('FM.held = 1 << 16'); pg.wait_for_timeout(500); ok('a held punch-in shows', pg.evaluate('viz.visuals.fxTo.reduce((a, c) => a + c)') == 1); pic('p2')
    a = pg.evaluate('viz.visuals.amt[9]'); pg.evaluate('FM.W.emu_turn(FM.knob, 2)'); pg.wait_for_timeout(400); c = pg.evaluate('viz.visuals.amt[9]'); ok(f'its knob shows ({a:.2f} to {c:.2f})', c > a + .03); pg.evaluate('FM.held = 0')
    pg.click('#vscene'); pg.wait_for_timeout(700); ok('the next scene', pg.evaluate('viz.visuals.scene') == 1); pic('p3')
    pg.set_viewport_size({'width': 390, 'height': 780}); pg.wait_for_timeout(500); pic('p4'); pg.set_viewport_size({'width': 1100, 'height': 700})
    pg.click('#menuno'); pg.wait_for_timeout(1300); ok('back to the screen', pg.is_visible('#screen') and pg.evaluate('FM.pic') > n); pic('p5')
    pg.evaluate('FM.old = true'); pg.click('#vis'); pg.evaluate('FM.viz = 0'); pg.wait_for_timeout(8000); pic('p6')
    c = pg.evaluate('viz.visuals.count[0]'); pg.evaluate('FM.say([0x90, 60, 100])'); pg.wait_for_timeout(100); ok('an older FM-1: notes out play them', pg.evaluate('viz.visuals.count[0]') == c + 1)
    ok('no errors: ' + '; '.join(errs)[:400], not errs); b.close()
sys.exit(bad)
