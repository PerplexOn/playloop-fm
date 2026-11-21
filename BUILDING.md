# PlayLoop FM bauen

## Was gebraucht wird

- Linux x86-64 (auf macOS laufen die Werkzeuge automatisch in einem `linux/amd64`-Docker-Container,
  oder erzwingen mit `JIELI_DOCKER=1`)
- Python 3.9+; für die USB-Installation zusätzlich `pip install mido python-rtmidi`
- die JieLi-Toolchain (clang 4.0.1 für pi32v2): `tools/get_toolchain.sh` lädt sie nach `~/.jieli/toolchain`
- das JieLi AC79 SDK (AC79NN_SDK_V1.2.1). Daraus kommen drei Dateien ins Paket: `uboot.boot`,
  `cfg_tool.bin`, `cfg/eq_cfg_hw.bin`. `firmware/bsp/tools/get_sdk.sh` holt es und prüft die Hashes.

## Bauen

```sh
export JIELI_TOOLCHAIN=~/.jieli/toolchain
export AC79_SDK=/pfad/zum/AC79NN_SDK_V1.2.1
./build.sh                 # oder: python3 tools/build.py --release 1.0
```

Ergebnis in `build/`: `playloop.bin` (App), `loader/ota.bin` (Update-Loader aus Felucca) und
`playloop.fwsc` (installierbares Paket, Kennung `FM-1_PLAYLOOP`).

Der Build prüft selbst: keine offenen Symbole (keine libm/compiler-rt), RAM- und Pool-Reserve,
keine direkten Registerzugriffe im `app/`-Code. Compiler-Flags wie bei Felucca: `-mcpu=r3 -mfprev1
-ffp-contract=off`, nur einfache Genauigkeit.

## Installieren

FM-1 per USB anschließen, dann:

```sh
python3 tools/fm1_install.py build/playloop.fwsc
```

Zurück zur Originalfirmware: `python3 tools/fm1_install.py FM-1.fwsc` mit der offiziellen V15/V16-Datei
von M-VAVE. Wenn gar nichts mehr startet: `firmware/bsp/tools/fm1_rescue.sh`.

## Ohne Gerät testen

```sh
cd host && ./build.sh              # baut ./sim (clang, strenge Warnungen)
./sim t_pages.txt                  # Screenshots aller Seiten nach out/
./sim t_func.txt                   # Funktionstest: Steps, Undo, Pattern kopieren, Speichern
cd ../web && ./build.sh            # WebAssembly-Kern für den Browser-Emulator
```

Simulator-Skripte: `wait MS`, `down/up/tap NAME`, `turn ENC N`, `pot 0..1023`, `shot NAME`,
`wav NAME|off`, `flash save NAME`, `steps`, `stat`, `echo TEXT`.

## Erste Tests auf dem Gerät

Dieser Stand wurde im Simulator und im Browser vollständig durchgespielt, aber noch nicht auf echter
Hardware kompiliert. Beim ersten Flashen bitte prüfen:

1. Intro läuft, Display-Farben stimmen (sonst unter GLO → Setup die Palette/Invertierung wechseln)
2. Tasten und LEDs liegen richtig: weiße Taste 1 = Step 1, schwarze Taste ganz links = K
3. Ton auf dem Kopfhörer und am USB-Audio, keine Aussetzer bei laufendem Hall und Echo
4. Speichern (SAVE, SAVE) und nach dem Aus-/Einschalten wieder laden
5. Encoder-Richtung von SELECT, ALGORITHM, PRESETS und KNOB 1–4
