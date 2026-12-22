# Building PlayLoop FM

## Requirements

- Linux x86-64 (on macOS the tools run automatically in a `linux/amd64` Docker container,
  or force it with `JIELI_DOCKER=1`)
- Python 3.9+; for USB installation also `pip install mido python-rtmidi`
- the JieLi toolchain (clang 4.0.1 for pi32v2): `tools/get_toolchain.sh` downloads it to `~/.jieli/toolchain`
- the JieLi AC79 SDK (AC79NN_SDK_V1.2.1). Three files from it go into the package: `uboot.boot`,
  `cfg_tool.bin`, `cfg/eq_cfg_hw.bin`. `tools/ci_fetch_sdk.sh ~/.jieli/ac79-sdk` fetches just these three
  (JieLi's GitHub repository is gone, so it tries a list of mirrors) and checks their SHA-256; the CI uses it too.
  `firmware/bsp/tools/get_sdk.sh` fetches the larger SDK subset from gitee (set `SDK_URL` for another mirror).

## Build

```sh
export JIELI_TOOLCHAIN=~/.jieli/toolchain
export AC79_SDK=/path/to/AC79NN_SDK_V1.2.1
./build.sh                 # or: python3 tools/build.py --release 1.0
```

Output in `build/`: `playloop.bin` (app), `loader/ota.bin` (update loader from Felucca) and
`playloop.fwsc` (installable package, ID `FM-1_970`; with `--release X.Y.Z` the ID carries the version, e.g. `FM-1_97010200`).

The build checks itself: no unresolved symbols (no libm/compiler-rt), RAM and pool headroom,
no direct register access in the `app/` code. Compiler flags as in Felucca: `-mcpu=r3 -mfprev1
-ffp-contract=off`, single precision only.

### The Link build (in progress)

`python3 tools/build.py --link` builds `build/playloop-link.fwsc`: Ableton Link over Wi-Fi (tempo, beat,
start / stop; no Link Audio). SETUP > Sync gets LINK AP (the FM-1 is the access point; its network name and
password show under the knob) and LINK WIFI (joins a network kept before). The radio, Wi-Fi and Link are
fm1-base's own stacks, copied into `firmware/radio` (see its `NOTICE.md`; the firmware with them is GPL-3.0-only).
In this build the tape stop / reverse buffer is 0.77 s and the echo 0.6 s (`PL_LINK`), and RAM / pool split
80 / 352 KB (`firmware/app_link.ld`); the normal build is unchanged. Host test: `host/sim_link t_link.txt`.

## Install

Connect the FM-1 via USB, then:

```sh
python3 tools/fm1_install.py build/playloop.fwsc
```

Back to the original firmware: `python3 tools/fm1_install.py FM-1.fwsc` with the official V15/V16 file
from M-VAVE. If nothing starts at all: `firmware/bsp/tools/fm1_rescue.sh`.

## Test without the device

```sh
cd host && ./build.sh              # builds ./sim (clang, strict warnings)
./sim t_pages.txt                  # screenshots of all pages to out/
./sim t_func.txt                   # functional test: steps, undo, copy pattern, save
cd ../web && ./build.sh            # WebAssembly core for the browser emulator
```

Simulator script commands: `wait MS`, `down/up/tap NAME`, `turn ENC N`, `pot 0..1023`, `shot NAME`,
`wav NAME|off`, `flash save NAME`, `steps`, `stat`, `echo TEXT`.

## First tests on the device

This version was played through completely in the simulator and in the browser, but has not yet been
compiled for real hardware. When flashing it for the first time, please check:

1. The intro runs and the display colours are right (otherwise switch the palette/inversion under GLO → Setup)
2. Keys and LEDs are in the right place: white key 1 = step 1, leftmost black key = K
3. Sound on the headphones and over USB audio, no dropouts with reverb and echo running
4. Saving (SAVE, SAVE) and loading again after power-cycling
5. Encoder direction of SELECT, ALGORITHM, PRESETS and KNOB 1–4
