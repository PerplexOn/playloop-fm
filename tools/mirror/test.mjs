// node test.mjs: the viewer's decoder against messages from PlayLoop FM's encoder (test-frame.bin, a whole screen)
import { readFileSync } from "node:fs";
const html = readFileSync(new URL("../../docs/index.html", import.meta.url), "utf8");
const code = html.split("DECODER BEGIN")[1].split("// ------")[0].replace(/^.*\n/, "");
const { apply, splitter, rgba, SIZE, touchMsg } = new Function(code + "; return { apply, splitter, rgba, SIZE, touchMsg };")();
const bytes = readFileSync(new URL("test-frame.bin", import.meta.url));
let fails = 0;
const check = (c, what) => { if (!c) { console.log("FAIL", what); fails++; } };

const a = new Uint32Array(SIZE * SIZE), b = new Uint32Array(SIZE * SIZE);
let na = 0, nb = 0;
splitter((m) => { if (apply(a, m) === "row") na++; })(bytes);           // all at once
const feed = splitter((m) => { if (apply(b, m) === "row") nb++; });     // in odd pieces, a clock byte inside
for (let i = 0; i < bytes.length; ) { const k = 1 + (i * 7919) % 61; feed([...bytes.subarray(i, i + k), 0xF8]); i += k; }
check(na === SIZE && nb === SIZE, "240 rows each way: " + na + " " + nb);
check(a.every((v, i) => v === b[i]), "pieces = whole");
const ink = rgba(0xF81F), paper = rgba(0x07E0);
check(a.every((v) => v === ink || v === paper), "only the two colours");
for (let x = 0; x < SIZE; x++) check(a[80 * SIZE + x] === (x & 1 ? ink : paper), "row 80 (0x55) x=" + x);
check(rgba(0xFFFF) === 0xFFFFFFFF && rgba(0) === 0xFF000000, "white, black");
const info = apply(a, Uint8Array.from([0xF0, 0x7D, 0x46, 0x4C, 1, ...Buffer.from("PLAYLOOP FM 1.1"), 0, 0xF7]));
check(info && info.info === "PLAYLOOP FM 1.1", "firmware name");
check(touchMsg([[7, 90, 180], [9, 239, 3]]).join() === [0xF0, 0x7D, 0x46, 0x54, 2, 7, 90, 0, 0x34, 1, 9, 0x6F, 1, 3, 0, 0xF7].join(),
      "touch message (as the FM-1's test)");
check(touchMsg([]).join() === [0xF0, 0x7D, 0x46, 0x54, 0, 0xF7].join(), "no fingers");
console.log(fails ? fails + " failed" : "viewer: ok");
process.exit(fails ? 1 : 0);
