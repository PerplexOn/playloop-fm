#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hugelton Instruments (Felucca's tools/build.py, the base)
# PlayLoop FM changes: the app's units, the FPU flags, its own checks (2.0: the Bluetooth build).
"""Build PlayLoop FM for the M-VAVE FM-1: the app, the update loader and an installable .fwsc package.

  tools/build.py [--release X.Y] [--sdk PATH]

Outputs in build/: playloop.bin (app), loader/ota.bin (update loader), playloop.fwsc (package).
The JieLi toolchain (clang 4.0.1 for pi32v2) is Linux x86-64 only: JIELI_TOOLCHAIN points at it; on
macOS (or with JIELI_DOCKER=1) each tool runs in a linux/amd64 container. AC79_SDK (or --sdk): the JieLi
AC79 SDK checkout the package takes three files from (see BUILDING.md).
"""
import argparse
import hashlib
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
FW = SRC / "firmware"
APP = SRC / "app"
OUT = SRC / "build"
LDR = OUT / "loader"
sys.path.insert(0, str(SRC / "tools"))
import fm1pkg_make  # noqa: E402
import lz4blk  # noqa: E402

APP_XIP = 0x02000120                # app.bin offset 0 in the XIP map; the SPL jumps here
APP_SLOT = fm1pkg_make.APP_SLOT
LOADER_LOAD = 0x01C0A800
LOADER_NAME = b"usb_hid_ota.bin"    # the file name the SPL looks for
DOCKER_IMAGE = os.environ.get("JIELI_DOCKER_IMAGE", "debian:bookworm-slim")
CFLAGS = ["-Os", "-ffunction-sections", "-fno-builtin", "-Wall", "-Wno-unused-function"]
# the AC79's single-precision FPU, as fm1-base builds its float DSP: no fused multiply-add
FPU = ["-mcpu=r3", "-mfprev1", "-ffp-contract=off"]
LINE = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*\t(.*)$")
SDK_SHA256 = {
    "uboot.boot": "4e3b4c220dc96641cb5a723f41e68ce41d5261ae9434bb33fbd7f2c59976ded4",
    "cfg_tool.bin": "276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b",
    "cfg/eq_cfg_hw.bin": "41167491bffed4651750719c973d2758adeb9021a5670d02d6a53c85ed80ea7d",
}
PRODUCT = "FM-1_970"                # package identity, MODEL_NUMBER as the updaters parse it (== playloop.c FELUCCA_ID)
VERSION = None
DIAG = False                         # --diag: start-up stages drawn on the screen
BLE = False                          # --ble: the Bluetooth MIDI build (firmware/ble, the JieLi BT libraries)
MEASURE = False                      # --ble --measure: link with room to spare, report the sizes, no package
LINK = False                         # --link: Ableton Link over Wi-Fi (firmware/radio: fm1-base's own radio, no JieLi library)
NO_POWER = False
AIRTEST = False                      # --link --airtest: the Wi-Fi's send test (fm1_radio.c PL_AIRTEST), its own package
# the app's units: the sound engine at -O2 (the audio interrupt), everything else -Os
APP_UNITS = ["pl_engine.c", "pl_gfx.c", "pl_data.c", "pl_rand.c", "pl_seq.c", "pl_lab.c", "pl_undo.c",
             "pl_store.c", "pl_ui.c", "pl_draw.c", "pl_splash.c", "pl_grid.c", "pl_main.c"]
FAST_UNITS = {"pl_engine.c"}
HAL_DIRS = (FW / "bsp" / "chip", FW / "bsp" / "boards" / "fm1")
HAL_INC = [f"-I{d.relative_to(SRC)}" for d in HAL_DIRS]


def toolchain():
    tc = os.environ.get("JIELI_TOOLCHAIN")
    if not tc or not (Path(tc) / "pi32v2" / "bin" / "clang").exists():
        raise SystemExit("JIELI_TOOLCHAIN must point at the JieLi Linux toolchain "
                         "(the directory with pi32v2/ and common/; see tools/get_toolchain.sh)")
    return Path(tc).resolve()


def bt_sdk():
    """the AC79 SDK copy with the BT libraries (tools/ble_libs.py: AC79_BT_SDK)"""
    import ble_libs
    return ble_libs.SDK.resolve()


def use_docker():
    native = platform.system() == "Linux" and platform.machine() in ("x86_64", "AMD64")
    return os.environ.get("JIELI_DOCKER", "0" if native else "1") == "1"


def tc(tool, *args):
    """run a toolchain binary (pi32v2/bin/..., common/bin/...) with cwd SRC; paths relative to SRC"""
    rel = [str(Path(a).resolve().relative_to(SRC)) if isinstance(a, Path) else a for a in args]
    if tool == "cc":                # the toolchain's cc wrapper needs python3; call clang directly
        tool, rel = "pi32v2/bin/clang", ["-target", "pi32v2", *rel]
    if use_docker():
        mount = ["-v", f"{bt_sdk()}:/sdk:ro"] if BLE else []
        cmd = ["docker", "run", "--rm", "--platform", "linux/amd64", "-v", f"{SRC}:/work",
               "-v", f"{toolchain()}:/opt/jieli:ro", *mount, "-w", "/work", DOCKER_IMAGE, f"/opt/jieli/{tool}", *rel]
    else:                           # natively: the BT SDK's /sdk paths (ble_libs.SDK_CFLAGS) point at the real copy
        rel = [a.replace("/sdk/", f"{bt_sdk()}/").replace("/opt/jieli/", f"{toolchain()}/")
               if BLE and isinstance(a, str) else a for a in rel]
        cmd = [str(toolchain() / tool), *rel]
    r = subprocess.run(cmd, cwd=SRC, capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit(f"build: {tool} failed")
    if r.stderr.strip():
        sys.stderr.write(r.stderr)
    return r.stdout


def tc_all(*cmds):
    with ThreadPoolExecutor(len(cmds)) as ex:
        return list(ex.map(lambda c: tc(*c), cmds))


# ---- update loader

def crc16(d, c=0):
    for b in d:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) if c & 0x8000 else c << 1
        c &= 0xFFFF
    return c


def ldr_head(dcrc, a, b, attr, name):
    body = struct.pack("<HIIBBH16s", dcrc, a, b, attr, 0, 0, name)
    return struct.pack("<H", crc16(body)) + body


def ldr_wrap(image):
    """ota.bin = outer JLFS head (32 B) + inner head (32 B, load address) +
    blocks [clen u32][dlen u32][LZ4 block], dlen 4096 except the last"""
    blocks = bytearray()
    for i in range(0, len(image), 4096):
        raw = image[i:i + 4096]
        c = lz4blk.compress(raw)
        if len(c) > 4096 or lz4blk.decompress(c) != raw:
            raise SystemExit(f"loader: block {i // 4096} does not compress below 4096 B")
        blocks += struct.pack("<II", len(c), len(raw)) + c
    inner = ldr_head(crc16(image), len(image), LOADER_LOAD, 0, LOADER_NAME)
    body = inner + bytes(blocks)
    return ldr_head(crc16(body), 0x20, len(body), 0x41, LOADER_NAME) + body


# The hardware layer: firmware/hal (Felucca's own, while it moves) first, then felucca-bsp (the submodule
# firmware/bsp, MPL-2.0): its chip layer and the FM-1's board code. A file in hal/ wins over the BSP's.
HAL_DIRS = (FW / "hal", FW / "bsp" / "chip", FW / "bsp" / "boards" / "fm1")
HAL_INC = [f"-I{d.relative_to(SRC)}" for d in HAL_DIRS]


def hal_file(name):
    return next(d / name for d in HAL_DIRS if (d / name).exists())


def build_loader():
    LDR.mkdir(parents=True, exist_ok=True)
    src = FW / "loader"
    flags = [*CFLAGS, *HAL_INC, "-Ifirmware/src"]
    tc_all(("cc", "-c", src / "crt0_ldr.S", "-o", LDR / "crt0_ldr.o"),
           ("cc", *flags, "-c", src / "loader.c", "-o", LDR / "loader.o"))
    elf = LDR / "loader.elf"
    tc("pi32v2/bin/ld", "--gc-sections", "-e", "_start", "-T", src / "loader.ld",
       LDR / "crt0_ldr.o", LDR / "loader.o", "-o", elf)
    _, dis, hdr, syms = tc_all(("common/bin/objcopy", "-O", "binary", "-j", ".text", elf, LDR / "loader.bin"),
                               ("common/bin/objdump", "-d", elf),
                               ("common/bin/objdump", "-h", elf),
                               ("common/bin/objdump", "-t", elf))
    (LDR / "loader.dis").write_text(dis)
    for ln in hdr.splitlines():     # the loader rewrites the flash: nothing may run from XIP
        p = ln.split()
        if len(p) > 4 and p[1].startswith(".") and int(p[3], 16) >= 0x02000000 and int(p[2], 16):
            raise SystemExit(f"loader: section {p[1]} at {p[3]} is outside RAM")
    image = (LDR / "loader.bin").read_bytes()
    if not image or len(image) > 0x14000:
        raise SystemExit("loader: image empty or too big")
    ota = ldr_wrap(image)
    (LDR / "ota.bin").write_bytes(ota)
    bss = [int(ln.split()[0], 16) for ln in syms.splitlines() if ln.rstrip().endswith("_bss_end")]
    print(f"loader: image {len(image)} B at {LOADER_LOAD:#x}" + (f", bss end {bss[0]:#x}" if bss else ""))
    print(f"loader: ota.bin {len(ota)} B")
    return ota




def hal_file(name):
    return next(d / name for d in HAL_DIRS if (d / name).exists())


def ld_script():
    """the linker script: app.ld, app_link.ld for --link, or app_ble.ld for --ble (--measure: its POOL widened, never packaged)"""
    if LINK:
        return FW / "app_link.ld"
    if not BLE:
        return FW / "app.ld"
    ld = FW / "app_ble.ld"
    if MEASURE:
        txt, n = re.subn(r"(POOL\s+\(rw\)\s*:\s*ORIGIN = )\w+, LENGTH = \w+", r"\g<1>0x01D00000, LENGTH = 0x80000",
                         ld.read_text())       # (a place of its own, far off: only the sizes count)
        txt, k = re.subn(r"(RAM\s+\(rwx\)\s*:\s*ORIGIN = 0x01C08000, LENGTH = )\w+", r"\g<1>192K", txt)
        if n != 1 or k != 1:
            raise SystemExit("build: --measure: the RAM / POOL lines of app_ble.ld were not found")
        ld = OUT / "app_ble_measure.ld"
        ld.write_text(txt)
    return ld


def ld_regions():
    """the linker script's MEMORY regions: name -> (origin, length)"""
    regs = {}
    for m in re.finditer(r"^\s*(\w+)\s*\([rwx]+\)\s*:\s*ORIGIN\s*=\s*(\w+),\s*LENGTH\s*=\s*(\w+)",
                         ld_script().read_text(), re.M):
        n = m.group(3)
        regs[m.group(1)] = (int(m.group(2), 0), int(n[:-1], 0) * 1024 if n.endswith("K") else int(n, 0))
    return regs



def build_ble(flags):
    """the Bluetooth unit (firmware/ble: Hortator's BLE MIDI by DEADACTIVE, as ORBIT 0.10.B ports it) and the JieLi
    BT libraries (pinned, tools/ble_libs.py); the SDK's BT config sources as bitcode, so LTO folds them in"""
    import ble_libs
    libdir, cfgdir = OUT / "blelibs", OUT / "blecfg"
    libdir.mkdir(exist_ok=True)
    cfgdir.mkdir(exist_ok=True)
    libs = ble_libs.libs()
    for p in libs:
        shutil.copy(p, libdir / p.name)
    objs = ble_libs.members(libdir)
    cmds = [("cc", "-c", FW / "ble" / "fm1_ctx.S", "-o", OUT / "fm1_ctx.o")]
    objs.append(OUT / "fm1_ctx.o")
    for source in ble_libs.SDK_CONFIG_SOURCES:
        obj = cfgdir / (Path(source).stem + ".o")
        cmds.append(("cc", *ble_libs.SDK_CFLAGS, "-c", f"/sdk/{source}", "-o", obj))
        objs.append(obj)
    obj = cfgdir / "ble_lto_stubs.o"
    cmds.append(("cc", "-mcpu=r3", "-Os", "-flto", "-Wall", "-c", SRC / ble_libs.LTO_STUBS, "-o", obj))
    objs.append(obj)
    bflags = [x for x in flags if x not in FPU] + ["-mcpu=r3"]
    cmds.append(("cc", *bflags, "-c", FW / "ble" / "ble.c", "-o", OUT / "ble.o"))
    tc_all(*cmds)
    objs.append(OUT / "ble.o")
    ldflags = ["--plugin", "/opt/jieli/pi32v2/bin/LLVMgold.so", "--plugin-opt=mcpu=r3",
               "--plugin-opt=-pi32v2-large-program=true", "--plugin-opt=-pi32v2-always-use-itblock=false",
               "--plugin-opt=-dont-used-symbol-list=" + ",".join(ble_libs.LOG_FUNCS),
               "--orphan-handling=error", "-Map", str((OUT / "playloop.map").relative_to(SRC)), "--wrap=memcpy"]
    return [*objs, "--start-group", *[libdir / p.name for p in libs], "--end-group"], ldflags


def build_app():
    flags = [*CFLAGS, *FPU, *HAL_INC, "-Iapp", "-Ifirmware/playloop", "-DPL_FM1=1", f'-DFELUCCA_ID="{PRODUCT}"']
    if BLE:                         # (large program: every unit may call the RAM-resident memcpy, --wrap=memcpy)
        flags += ["-Ifirmware", "-Ifirmware/ble", "-DPLAYLOOP_BLE=1", "-mllvm", "-pi32v2-large-program=true"]
    if LINK:                        # the app's Link-build trims (PL_LINK) and the radio's units (firmware/radio)
        flags += ["-DPL_LINK=1"]
    radio = []
    if LINK:                        # (the radio's include paths for the platform unit only: the app stays portable)
        gen = OUT / "gen"
        gen.mkdir(parents=True, exist_ok=True)
        tables = (FW / "radio" / "chip" / "ble_rf_tables_v15.h").read_bytes()   # fm1_ble_rf.h includes it by this name
        if not (gen / "ble_rf_tables.h").exists() or (gen / "ble_rf_tables.h").read_bytes() != tables:
            (gen / "ble_rf_tables.h").write_bytes(tables)
        r = "firmware/radio"
        radio = (["-DPL_AIRTEST=1"] if AIRTEST else []) + (["-DPL_NO_POWER=1"] if NO_POWER else []) + ["-DPLAYLOOP_LINK=1", f"-I{gen.relative_to(SRC)}", f"-I{r}/chip", f"-I{r}/device", f"-I{r}/bt/ble",
                 f"-I{r}/wifi", f"-I{r}/link"]
    if VERSION:
        flags.append(f'-DPL_VERSION="{VERSION}"')
    if DIAG:
        flags.append("-DPL_DIAG=1")
    units = [("cc", "-c", hal_file("crt0.S"), "-o", OUT / "crt0.o"),
             ("cc", "-c", hal_file("fm1_vec.S"), "-o", OUT / "fm1_vec.o"),
             ("cc", "-c", hal_file("fm1_isr.S"), "-o", OUT / "fm1_isr.o"),
             ("cc", *flags, *radio, "-c", FW / "playloop" / "playloop.c", "-o", OUT / "playloop.o")]
    objs = [OUT / "crt0.o", OUT / "fm1_vec.o", OUT / "fm1_isr.o", OUT / "playloop.o"]
    for u in APP_UNITS:
        f = [("-O2" if x == "-Os" else x) for x in flags] if u in FAST_UNITS else flags
        units.append(("cc", *f, "-c", APP / u, "-o", OUT / (u[:-2] + ".o")))
        objs.append(OUT / (u[:-2] + ".o"))
    tc_all(*units)
    elf = OUT / "playloop.elf"
    extra, ldflags = build_ble(flags) if BLE else ([], [])
    tc("pi32v2/bin/ld", "--gc-sections", "-e", "_start", *ldflags, "-T", ld_script(), *objs, *extra, "-o", elf)
    if BLE and not LINK:            # every *ram_code* input really in RAM, not swallowed by the XIP *_code wildcard
        ram_code = re.findall(r"^\s*(\.\S*ram_code\S*)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)",
                              (OUT / "playloop.map").read_text(), re.M)
        bad = [n for n, a, size in ram_code if int(size, 16) and 0x02000000 <= int(a, 16) < 0x02100000]
        if bad:
            raise SystemExit(f"build: RAM-code sections in XIP: {sorted(set(bad))}")
    for sect in ("text.bin", "data.bin", "ramtext.bin"):
        (OUT / sect).unlink(missing_ok=True)
    *_, syms, dis, rt = tc_all(("common/bin/objcopy", "-O", "binary", "-j", ".text", elf, OUT / "text.bin"),
                               ("common/bin/objcopy", "-O", "binary", "-j", ".data", elf, OUT / "data.bin"),
                               ("common/bin/objcopy", "-O", "binary", "-j", ".ram_text", elf, OUT / "ramtext.bin"),
                               ("common/bin/objdump", "-t", elf),
                               ("common/bin/objdump", "-d", elf),
                               ("common/bin/objdump", "-d", "-j", ".ram_text", elf))
    (OUT / "playloop.dis").write_text(dis)

    def symv(name):
        return int(re.search(r"^([0-9a-f]+) .*\s" + name + r"$", syms, re.M).group(1), 16)
    img = bytearray((OUT / "text.bin").read_bytes())
    for sect, lname in (("ramtext.bin", "_rt_load"), ("data.bin", "_data_load")):
        load = symv(lname)
        if load % 4:
            raise SystemExit(f"{lname} {load:#x} is not word aligned")
        blob = (OUT / sect).read_bytes() if (OUT / sect).exists() else b""
        if blob:
            if load - APP_XIP < len(img):
                raise SystemExit(f"{lname} overlaps the image")
            img += b"\xff" * (load - APP_XIP - len(img))
            img += blob
    img += b"\xff" * (-len(img) % 4)
    (OUT / "playloop.bin").write_bytes(img)
    return bytes(img), syms, dis, rt


def symv_in(syms, name):
    m = re.search(r"^([0-9a-f]+) .*\s" + name + r"$", syms, re.M)
    return int(m.group(1), 16) if m else 0



def ram_dsp_far_refs():
    """every relocation in a .ram_dsp section of the app objects: anything but an absolute data address
    (type 5, MOV_ABS32, to an object or section that is not code) is a reach into the flash"""
    import struct
    bad = []
    for o in sorted(OUT.glob("*.o")):
        e = o.read_bytes()
        if e[:4] != b"\x7fELF" or e[4] != 1:
            continue
        shoff, = struct.unpack_from("<I", e, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from("<HHH", e, 0x2E)
        sh = [struct.unpack_from("<IIIIIIIIII", e, shoff + i * shentsize) for i in range(shnum)]
        def name(off, tab):
            end = e.index(b"\0", sh[tab][4] + off)
            return e[sh[tab][4] + off:end].decode()
        names = [name(x[0], shstrndx) for x in sh]
        for i, x in enumerate(sh):
            if x[1] != 4 or names[x[7]] != ".ram_dsp":    # SHT_RELA for .ram_dsp
                continue
            symtab = sh[x[6]]
            for k in range(x[5] // 12):
                _, info, _ = struct.unpack_from("<IIi", e, x[4] + k * 12)
                st = struct.unpack_from("<IIIBBH", e, symtab[4] + (info >> 8) * 16)
                sname = name(st[0], symtab[6]) if st[0] else names[st[5]] if st[5] < shnum else "?"
                target = names[st[5]] if 0 < st[5] < shnum else ""
                if (info & 255) != 5 or (st[3] & 15) == 2 or (target.startswith(".text") and target != ".ram_dsp"):
                    bad.append(f"{o.name}: {sname} (type {info & 255})")
    return bad


def check(img, syms, dis, rt):
    errors, notes = [], []
    m = re.search(r"^([0-9a-f]+) .*\s_start$", syms, re.M)
    if not m or int(m.group(1), 16) != APP_XIP:
        errors.append(f"_start is not at {APP_XIP:#x}")
    if img[:4] != bytes.fromhex("04818000"):
        errors.append(f"image starts with {img[:4].hex()}, not the entry stub")
    rd0, rd1 = symv_in(syms, "_rd_start"), symv_in(syms, "_rd_end")
    if rd1 > rd0:                   # the voices in RAM (pl_port.h PL_HOT): only data references, never a jump to flash
        rt = "\n".join(ln for ln in rt.splitlines()     # (their FPU code confuses objdump: judged by relocations)
                        if not (LINE.match(ln) and rd0 <= int(LINE.match(ln).group(1), 16) < rd1))
        far = ram_dsp_far_refs()
        if far:
            errors.append(f".ram_dsp refers to code outside RAM: {far[:3]}")
        else:
            notes.append(f".ram_dsp: {rd1 - rd0} B of voice code in RAM, data references only")
    rt_calls = [ln.strip() for ln in rt.splitlines() if LINE.match(ln) and re.search(r"\bcall\b", ln)]
    if BLE or LINK:                 # the radio calibration calls within RAM: nothing indirect, nothing in XIP
        bad = []
        for ln in rt.splitlines():
            if not LINE.match(ln):
                continue
            if re.search(r"\b(call|goto)\s+r\d+\b", ln):
                bad.append(ln.strip())
            for a in re.findall(r"<[^>]*:\s*([0-9a-f]+)\s*>", ln):
                val = int(a, 16)
                if 0x02000000 <= val < 0x02100000 or (
                        re.search(r"\b(call|goto)\b", ln) and not 0x01C00000 <= val < 0x01C06000):
                    bad.append(ln.strip())
        if bad:
            errors.append(f".ram_text reaches outside RAM: {bad[:3]}")
        else:
            notes.append(f".ram_text: {len(rt_calls)} calls, all inside RAM")
    elif rt_calls:                  # RAM code runs with the flash off: no calls into XIP
        errors.append(f".ram_text contains calls: {rt_calls[:3]}")
    else:
        notes.append(".ram_text: no calls")
    undef = re.findall(r"^\s+\*UND\*\s+\S+\s+(\S+)$", syms, re.M)
    if undef:
        errors.append(f"undefined symbols: {undef[:8]}")
    for ln in dis.splitlines():     # nothing may call or load an address in the chip ROM
        mm = LINE.match(ln)
        if not mm:
            continue
        for v in re.findall(r"= (-?\d+) <|call -?\d+ <[^:>]*: ([0-9a-f]+) >", mm.group(3)):
            val = (int(v[0]) & 0xFFFFFFFF) if v[0] else int(v[1], 16) & 0xFFFFFFFF
            if 0xFFC00000 <= val < 0xFFD00000:
                errors.append(f"reference to ROM address {val:#010x}")
    if len(img) > APP_SLOT:
        errors.append(f"image {len(img)} B exceeds the app slot")
    if LINK:                        # the Wi-Fi's DMA buffers below 0x01C20000 (felucca-bsp fm1_wifi.h FM1_WIFI_DMA_TOP)
        for name in ("wifi_txb", "wifi_rxb"):
            mm = re.search(r"^([0-9a-f]+) .*\s([0-9a-f]{8})\s+" + name + r"$", syms, re.M)
            if not mm:
                errors.append(f"{name}: not in the image")
            elif int(mm.group(1), 16) + int(mm.group(2), 16) > 0x01C20000:
                errors.append(f"{name} at {int(mm.group(1), 16):#x} reaches past 0x01C20000 (the Wi-Fi's DMA)")
            else:
                notes.append(f"{name} at {int(mm.group(1), 16):#x}, below the Wi-Fi's DMA limit")
    region = ld_regions()
    ram_org, ram_len = region["RAM"]
    pool_len = region["POOL"][1]
    bss = symv_in(syms, "_bss_end") - ram_org
    pool = symv_in(syms, "_pool_end") - symv_in(syms, "_pool_start")
    rt_len = symv_in(syms, "_rt_end") - symv_in(syms, "_rt_start")
    notes.append(f"image {len(img)} B; RAM .data+.bss {bss} B of {ram_len}; pool {pool} B of {pool_len}; "
                 f"RAM code {rt_len} B of {region['RAMTEXT'][1]}")
    ram_min = 1024 if AIRTEST else 4096     # (the air test's bigger packets, a measuring tool: never released)
    if ram_len - bss < ram_min:
        (notes if MEASURE else errors).append(f"RAM headroom {ram_len - bss} B < {ram_min} B")
    pool_min = 4096 if LINK else 8192   # (room for later work, nothing at run time uses it; the Link build is full)
    if pool_len - pool < pool_min:
        (notes if MEASURE else errors).append(f"pool headroom {pool_len - pool} B < {pool_min} B")
    if region["RAM"][0] + ram_len > region["POOL"][0] or region["POOL"][0] + pool_len > 0x01C74000:
        (notes if MEASURE else errors).append("RAM and POOL overlap or reach the stacks (0x01C74000)")
    if MEASURE:
        notes.append(f"measure: RAM + pool need {bss + pool} B of {0x01C74000 - region['RAM'][0]}")
    return errors, notes


MMIO_LIT = re.compile(r"\b0x0*(1[0-3][0-9a-f]{3}|4[0-3][0-9a-f]{3}|5[01][0-9a-f]{3}|1ee[0-9a-f]{4}|"
                      r"1c7f[0-9a-f]{3}|20[0-9a-f]{5})u?l?\b", re.I)
MMIO_CAST = re.compile(r"\(\s*(?:const\s+)?volatile\b[^()]*\*\s*\)(?!\s*&)")
MMIO_ASM = re.compile(r"\b(?:__asm__|asm)\b(?!\s+volatile\s*\(\s*\"\"\s*:::\s*\"memory\"\s*\))")


def mmio_check():
    """the portable app (app/) touches no hardware: every register access is in firmware/playloop + the BSP"""
    def strip(s):
        s = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), s, flags=re.S)
        return re.sub(r"//[^\n]*", "", s)
    errors = []
    for f in sorted(APP.glob("*.[ch]")):
        for no, ln in enumerate(strip(f.read_text()).splitlines(), 1):
            for rx, what in ((MMIO_LIT, "register/window address"), (MMIO_CAST, "volatile pointer cast"),
                             (MMIO_ASM, "inline asm")):
                m = rx.search(ln)
                if m:
                    errors.append(f"{f.relative_to(SRC)}:{no}: {what} in the portable app ({m.group(0).strip()})")
    return errors


def main():
    global PRODUCT, VERSION, DIAG, BLE, MEASURE, LINK, AIRTEST, NO_POWER, OUT, LDR
    ap = argparse.ArgumentParser()
    ap.add_argument("--release", metavar="X.Y", help="release build: version string vX.Y in the package name")
    ap.add_argument("--sdk", type=Path, help="JieLi AC79 SDK checkout (default: $AC79_SDK)")
    ap.add_argument("--diag", action="store_true", help="diagnostic build: each start-up stage drawn on the screen")
    ap.add_argument("--ble", action="store_true", help="the Bluetooth MIDI build: build/playloop-bt.fwsc")
    ap.add_argument("--measure", action="store_true", help="(--ble) report the memory use only, no package")
    ap.add_argument("--link", action="store_true", help="the Ableton Link build (Wi-Fi): build/playloop-link.fwsc")
    ap.add_argument("--airtest", action="store_true", help="(--link) the Wi-Fi send test: build/playloop-link-airtest.fwsc")
    ap.add_argument("--no-power", action="store_true", help="(--airtest) without the supplies' setup at start, to compare")
    a = ap.parse_args()
    DIAG = a.diag
    BLE, MEASURE = a.ble or os.environ.get("PLAYLOOP_BLE") == "1", a.measure
    LINK = a.link or os.environ.get("PLAYLOOP_LINK") == "1"
    AIRTEST = LINK and a.airtest
    NO_POWER = AIRTEST and a.no_power
    if LINK and BLE:
        raise SystemExit("--link and --ble: one radio build at a time (the Link build has Bluetooth of its own)")
    name = "playloop-diag.fwsc" if a.diag else "playloop.fwsc"
    pkg_dir = OUT
    if BLE:
        import ble_libs
        ble_libs.libs()             # pinned libraries first: a wrong SDK stops before anything is built
        name = name.replace("playloop", "playloop-bt")
        OUT = SRC / "build" / "bt"  # its own objects: the plain build's stay as they are
        LDR = OUT / "loader"
    if LINK:
        name = name.replace("playloop", "playloop-link-airtest" if AIRTEST else "playloop-link")
        if NO_POWER:
            name = name.replace(".fwsc", "-nopower.fwsc")
        OUT = SRC / "build" / (("link-air-np" if NO_POWER else "link-air") if AIRTEST else "link")
        LDR = OUT / "loader"
    if a.release:
        if not re.fullmatch(r"\d+\.\d+(\.\d+)?(-[A-Za-z0-9]+)?", a.release):
            raise SystemExit(f"--release {a.release}: use X.Y or X.Y.Z")
        VERSION = a.release
        # release identity carries the version (the hub and the players update in place): 1.2.0 -> FM-1_97010200
        _v = [int(x) for x in re.match(r"\d+(\.\d+)?(\.\d+)?", a.release).group(0).split(".")] + [0, 0]
        PRODUCT = f"FM-1_970{_v[0]}{_v[1]:02d}{_v[2]:02d}"
        name = f"playloop{'-bt' if BLE else '' if LINK else '-nolink'}-{a.release}.fwsc"   # (2.6.1: the Link build is the official one)
    if not (FW / "bsp" / "chip" / "fm1_cc.h").exists():
        raise SystemExit("firmware/bsp is empty (felucca-bsp)")
    fm1pkg_make.SDK = a.sdk
    for rel, sha in SDK_SHA256.items():
        if hashlib.sha256(fm1pkg_make.sdk_file(rel)).hexdigest() != sha:
            print(f"warning: SDK {rel} differs from AC79NN_SDK_V1.2.1; the package will not match the reference")
    if not re.fullmatch(r"FM-1_\d+", PRODUCT):
        raise SystemExit(f"identity {PRODUCT!r}: the updaters need FM-1_<number>")
    OUT.mkdir(parents=True, exist_ok=True)
    ota = build_loader()
    img, syms, dis, rt = build_app()
    errors, notes = check(img, syms, dis, rt)
    errors += mmio_check()
    for n in notes:
        print("  ok   ", n)
    for e in errors:
        print("  FAIL ", e)
    if errors:
        raise SystemExit("build: checks failed")
    if MEASURE:
        print("measure: no package (the linker script was widened)")
        return 0
    pkg = fm1pkg_make.ufw(fm1pkg_make.flash_image(img, fm1pkg_make.KEY), ota, PRODUCT)
    (pkg_dir / name).write_bytes(pkg)
    print(f"app      {OUT / 'playloop.bin'}  {len(img)} B")
    print(f"loader   {LDR / 'ota.bin'}  {len(ota)} B")
    print(f"package  {pkg_dir / name}  {len(pkg)} B, identity {PRODUCT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
