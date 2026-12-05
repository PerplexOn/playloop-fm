# SPDX-License-Identifier: GPL-3.0-only
# FM-1 mirror check: says hello to the FM-1 and counts what comes back.
# Run (like the installer): python3 tools/mirror/mirror_check.py
import time, mido
ins, outs = mido.get_input_names(), mido.get_output_names()
print("MIDI inputs:", ins)
print("MIDI outputs:", outs)
pick = lambda names: next((n for n in names if any(k in n.lower() for k in ("playloop", "fm-1", "fm1", "frasil", "felucca"))), None)
i, o = pick(ins), pick(outs)
if not i or not o:
    raise SystemExit("No FM-1 found. Check the cable, switch the FM-1 on.")
print("Using:", i, "/", o)
rows = other = 0; info = None
with mido.open_input(i) as inp, mido.open_output(o) as out:
    out.send(mido.Message("sysex", data=[0x7D, 0x46, 0x4C, 1]))          # which firmware?
    t0 = time.time(); last = 0
    while time.time() - t0 < 4:
        if time.time() - last > 1:
            out.send(mido.Message("sysex", data=[0x7D, 0x46, 0x53, 1])); last = time.time()   # hello, whole picture
        for m in inp.iter_pending():
            if m.type == "sysex" and m.data[:4] == (0x7D, 0x46, 0x53, 1): rows += 1
            elif m.type == "sysex" and m.data[:4] == (0x7D, 0x46, 0x4C, 1): info = bytes(m.data[4:]).split(b"\0")[0].decode(errors="replace")
            else: other += 1
        time.sleep(0.005)
print("Firmware reports as:", info or "(no answer)")
print("Picture rows received:", rows, "(good: 240 or more)")
print("Other messages:", other)
