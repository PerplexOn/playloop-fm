// node test-cells.mjs: index.html's cell decoder against Tapform FM's encoder (test-cells-frame.bin: 4 messages of 64
// cells and the mark, written by tapform-fm's host/mirror_test; test-cells.bin: the 256 cells, 16-bit little-endian)
import { readFileSync } from "node:fs";
const html = readFileSync(new URL("../../docs/index.html", import.meta.url), "utf8");
const code = html.split("DECODER BEGIN")[1].split("// ------")[0].replace(/^.*\n/, "");
const { applyCells, renderCells, splitter, SIZE, LIFT } = new Function(code + "; return { applyCells, renderCells, splitter, SIZE, LIFT };")();
const bytes = readFileSync(new URL("test-cells-frame.bin", import.meta.url));
const raw = readFileSync(new URL("test-cells.bin", import.meta.url));
let fails = 0;
const check = (c, what) => { if (!c) { console.log("FAIL", what); fails++; } };
const cs = new Uint16Array(256), seen = [];
const feed = splitter((m) => seen.push(applyCells(cs, m)));
for (let i = 0; i < bytes.length; ) { const k = 1 + (i * 7919) % 61; feed([...bytes.subarray(i, i + k), 0xF8]); i += k; }
check(seen.join() === "cells,cells,cells,cells,frame", "messages: " + seen.join(","));
let same = true;
for (let i = 0; i < 256; i++) if (cs[i] !== (raw[2 * i] | raw[2 * i + 1] << 8)) same = false;
check(same, "the cells");
const px = new Uint32Array(SIZE * SIZE);
renderCells(px, cs);
const at = (x, y) => px[y * SIZE + x];
check(at(0, 0) === 0xFF171414, "the ground");
check(at(1, 1) === 0xFF171414, "a cut corner");
check(at(7, 7) === 0xFF272222, "cell 0 is dark");
const c = cs[1], want = (0xFF000000 | LIFT[c & 31] << 16 | LIFT[(c >> 5) & 31] << 8 | LIFT[(c >> 10) & 31]) >>> 0;
check(at(22, 7) === want, "cell 1's colour, lifted");
console.log(fails ? fails + " failed" : "cell viewer: ok");
process.exit(fails ? 1 : 0);
