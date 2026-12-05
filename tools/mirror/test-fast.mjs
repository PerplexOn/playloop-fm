// node test-fast.mjs: index.html's fast decoder against PlayLoop FM's fast encoder (test-fast-frame.bin: colours, all
// rows, the mark; test-fast-canvas.bin: the 1-bit picture they carry)
import { readFileSync } from "node:fs";
const html = readFileSync(new URL("../../docs/index.html", import.meta.url), "utf8");
const code = html.split("DECODER BEGIN")[1].split("// ------")[0].replace(/^.*\n/, "");
const { applyFast, splitter, rgba, SIZE } = new Function(code + "; return { applyFast, splitter, rgba, SIZE };")();
const bytes = readFileSync(new URL("test-fast-frame.bin", import.meta.url));
const canvas = readFileSync(new URL("test-fast-canvas.bin", import.meta.url));
let fails = 0;
const check = (c, what) => { if (!c) { console.log("FAIL", what); fails++; } };
const st = { bits: new Uint8Array(30 * SIZE), px: new Uint32Array(SIZE * SIZE), ink: 0, paper: 0 };
const seen = [];
const feed = splitter((m) => seen.push(applyFast(st, m)));
for (let i = 0; i < bytes.length; ) { const k = 1 + (i * 7919) % 61; feed([...bytes.subarray(i, i + k), 0xF8]); i += k; }
check(seen[0] === "colours" && seen.at(-1) === "frame" && seen.filter((r) => r === "rows").length === 30, "messages: " + seen.join(","));
check(st.bits.every((b, i) => b === canvas[i]), "the picture's bits");
const ink = rgba(0xF81F), paper = rgba(0x07E0);
let px = true;
for (let i = 0; i < SIZE * SIZE; i++) if (st.px[i] !== ((canvas[(i / SIZE | 0) * 30 + ((i % SIZE) >> 3)] >> (7 - (i & 7))) & 1 ? ink : paper)) px = false;
check(px, "the pixels");
console.log(fails ? fails + " failed" : "fast viewer: ok");
process.exit(fails ? 1 : 0);
