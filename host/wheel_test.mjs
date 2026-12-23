// the viewer page's colour wheel (docs/index.html paintWheel) against the FM-1's (app/pl_color.h, wheel_test.c)
import { readFileSync } from "node:fs";
const h = readFileSync(new URL("../docs/index.html", import.meta.url), "utf8");
const src = h.slice(h.indexOf("function paintWheel"), h.indexOf("// st: { bits", h.indexOf("function paintWheel")));
const paintWheel = new Function("SIZE", src + "; return paintWheel;")(240);
const c = readFileSync(process.argv[2]);
let k = 0, worst = 0, n = 0;
for (let l = 0; l <= 20; l += 5) {
  const st = { bits: new Uint8Array(7200), px: new Uint32Array(57600), wheel: l + 1 };
  paintWheel(st);
  for (let i = 0; i < 57600; i++, k += 3) {
    if (!!c[k] !== !!st.px[i]) { console.log("shape differs at", i % 240, i / 240 | 0); process.exit(1); }
    if (!c[k]) continue;
    const v = c[k + 1] | c[k + 2] << 8, a = [(v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31];
    const b = [st.px[i] & 255, st.px[i] >> 8 & 255, st.px[i] >> 16 & 255];
    for (let j = 0; j < 3; j++) worst = Math.max(worst, Math.abs(a[j] - b[j]));
    n++;
  }
}
console.log("wheel:", n, "pixels, worst channel off by", worst.toFixed(1), "of 255");
process.exit(worst < 12 ? 0 : 1);
