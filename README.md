# PlayLoop FM

PlayLoop, die Drum Machine für das Playdate, als eigenständige Firmware für den **M-VAVE FM-1** – gebaut auf
der Basis von [Felucca](https://github.com/hugelton/Felucca) (Boot, Treiber, Flash, USB, OTA-Update-Einstieg).
Vier Spuren × 16 Steps, 48 Factory-Sounds plus eigener Synth, 16 Punch-in-Effekte, Patterns, Song-Modus,
Zufallsgenerator und eine Bibliothek mit 16 Songs im internen Flash.

Grafik: 1-Bit wie auf dem Playdate, neu gesetzt für das 240 × 240-Display des FM-1, mit wählbarer Farbpalette
(Playdate, Paper, Night, Amber, Mint, Blueprint). Beim Einschalten läuft ein animiertes Intro: 16 Würfel fallen
ins Raster, die Tasten-LEDs leuchten mit, der Playhead spielt die Melodie und die Sequenz startet von selbst.

## Bedienung

Das Display ist so aufgeteilt, dass jede Spalte genau über ihrer Taste liegt: Die 16 Steps einer Spur stehen
über den 16 weißen Tasten, die Knopf-Leiste unten zeigt, was KNOB 1–4 gerade tun.

| Bedienelement | Funktion |
|---|---|
| Weiße Tasten | die 16 Steps: tippen = Note an/aus, halten + KNOB 1–4 = Lautstärke, Ratchet, Chance, Loops … bearbeiten |
| Schwarze Tasten K S H P | Spur wählen und anhören; mit REC live einspielen (landet auf dem nächsten Step, eine Aufnahme = ein Undo) |
| Schwarze Tasten 1 2 3 4 | Sound der Spur wählen (bei gehaltenen Steps: nur diesen Steps zuweisen) |
| M (leuchtet schwach) | tippen: spielt → stumm → solo → spielt (M + Spurtaste: diese Spur stumm); leuchtet voll bei stumm oder solo |
| C (leuchtet voll) | halten: aktuelle Seite löschen (Spur, Pattern, Effekt-Spur …); blinkt beim Löschen |
| U (atmet) | Undo, halten = Redo |
| SELECT | Tempo |
| ALGORITHM | alle Sounds in Richtung ihrer Morph-Ziele überblenden |
| PRESETS | durch die Sound-Bank blättern (Factory, dann eigene) |
| OCT− / OCT+ | Seite zurück / vor; beide zusammen: Hilfe (4 Seiten) |
| HOME halten | Seitenübersicht (4×4): SELECT wählt, HOME loslassen springt hin (oder eine weiße Taste) |
| PLAY / REC | Start/Stop, Aufnahme |
| FX gedrückt halten | weiße Tasten werden zu 16 Effekten – auf jeder Seite; KNOB 4 regelt die Stärke des gehaltenen Effekts |

**Seiten:** HOME Steps (Lautstärke, Ratchet, Chance, Loops; nochmal HOME: Tracks – alle vier Spuren als Übersicht, KNOB 1–4 = Länge von K/S/H/P, weiße Taste = Ende der gewählten Spur, K/S/H/P halten + Knob = Tempo-Teiler) · SCL Tonhöhe · LFO Groove (Verzögerung, Pan,
Notenlänge, Swing für den ganzen Song) · ENV Sound (nochmal ENV: würfeln – erst sanft,
dann stärker) · EDIT Synth-Parameter (nochmal: nächste Spalte) · ARP Zufall (Stile: four, break, euclid, electro, hip hop, glitch, idm, trap, clicks, dnb, dub, garage, footwork, ambient; tippen: Spur neu würfeln,
halten: alles inklusive Kit) · FX Punch-in-Effekte · GLO Mix (nochmal: Setup: COLORS 7 Paletten (NIGHT, AMBER und je eine zu den FM-1-Gehäusefarben: TEAL, BLUE, LILAC, FLAME, BONE), je normal und invertiert · USB BOTH/ONLY/STEMS/GRID/DRUM (GRID: Pad-Controller spielt die Punch-ins; DRUM: die vier mittleren Pads spielen die Tracks K S / H P, mit Velocity; beide unteren Eck-Pads zusammen drücken wechselt live); monome grid (FTDI- und CDC-Modelle, 64 oder 128) direkt am FM-1-Port: GRID einstellen, es ist das linke 8×8 wie beim Launchpad, beim 128er in der rechten Hälfte Morph (Spalte 9) sowie Play und REC (oben) · LEDS · SYNC OFF/PULSE/PHONES: Pocket-Operator-Takt links, PHONES = nur mit Kopfhörer; MIDI IN, BT OUT, BT IN: siehe „Synchronisieren“) · SEQ Patterns (eins halten,
anderes antippen = kopieren; nochmal: Song mit Pattern und Wiederholungen pro Position; auf der Song-Seite SEQ halten: Song füllen, SEQ = Patterns mit Noten, SAVE = alle 16) · SAVE Bibliothek (nochmal SAVE: speichern, Taste halten: laden).

**Effekte (FX + weiße Taste):** REP, ROLL, HALF, SKIP · REV, TAPE, ECHO, SPEW · FILTER, SWEEP, CRUSH, FUZZ ·
RING, FM, PITCH, MORPH. Die Knöpfe verbiegen dabei die Effekte live; mit REC werden sie in die Effekt-Spur
aufgenommen.

Jedes Pattern hat sein eigenes Kit: Würfelt man ein neues Pattern, bleiben die anderen, wie sie sind. Ein leeres
Pattern übernimmt beim ersten Aufruf das Kit, das gerade spielt. Songs aus Version 1.0 werden beim Laden
umgestellt (jedes Pattern bekommt eine Kopie des alten Kits).

Gespeichert wird automatisch: 4 Sekunden nach der letzten Änderung landet der aktuelle Song im Autosave und
wird beim nächsten Einschalten wieder geladen. Das gilt auch während der Song läuft: Dann schreibt der FM-1
in kleinen Stücken zwischen zwei Audio-Blöcken und löscht nichts, der Ton läuft ungestört weiter (ein Song
braucht dafür bis zu 1 Sekunde). Den Platz dafür bereitet er vor, während alles steht und 4 Sekunden lang
nichts gedrückt wurde. Ist der vorbereitete Platz verbraucht, speichert er beim nächsten Stopp. Solange ein
Rechner per USB-Audio aufnimmt, wartet das Speichern ebenfalls auf den Stopp.

USB: Der FM-1 meldet sich als USB-Audio- und MIDI-Gerät an, am Mac und an iPhone / iPad (Kamera-Adapter oder
USB-C). Die Bausteine stehen in der Reihenfolge, die auch Felucca 1.8 und die Originalfirmware nutzen: erst
Audio, MIDI zuletzt.

## Synchronisieren (neu in 1.2)

PlayLoop FM sendet jetzt **MIDI-Clock** (24 ppqn) mit Start/Stopp über USB, und kann einer fremden Clock folgen.
Einstellung: GLO zweimal (Setup), KNOB 4 **SYNC**:

| SYNC | was passiert |
| --- | --- |
| OFF / PULSE / PHONES | wie bisher (Pocket-Operator-Takt); MIDI-Clock geht über USB raus |
| **MIDI IN** | folgt einer Clock über USB: Start, Stopp und Tempo kommen von außen |
| **BT OUT** | (Bluetooth-Build) verbindet sich mit dem anderen FM-1 und schickt ihm die Clock: PlayLoop führt |
| **BT IN** | (Bluetooth-Build) verbindet sich mit dem anderen FM-1 und folgt seiner Clock |

- Bei MIDI IN / BT IN wird nur die Lage der Steps nachgeführt, der Klang nie gedehnt. Das Tempo misst PlayLoop
  über etwa einen Schlag (wie FOMAJAMs `clock.c`), ein kleiner Regelkreis hält die Steps auf der fremden Clock;
  so stört das stoßweise Eintreffen über Bluetooth nicht. Kommt 1 s keine Clock, läuft er im letzten Tempo weiter.
  Kopfzeile und Setup zeigen dann das fremde Tempo. Continue startet von vorn.
- Bei MIDI IN / BT IN sendet PlayLoop selbst keine Clock (keine Schleifen).
- Mit **FM-OS** (ab 0.13): FM-OS bleibt das Bluetooth-MIDI-Gerät, PlayLoop verbindet sich von selbst mit dem
  nächsten Gerät namens „FM-OS…“ (oder „FOMAJAM…“) und verbindet sich nach einem Abbruch neu. PlayLoop führt:
  PlayLoop BT OUT, FM-OS SYNC EXT (HOME + weiß 14). FM-OS führt: PlayLoop BT IN, FM-OS SYNC INT.
  Bluetooth an FM-OS muss an sein (HOME + weiß 16). Solange PlayLoop verbunden ist, belegt es den Bluetooth-Platz
  von FM-OS (ein iPad kann dann nicht gleichzeitig verbinden).
- Per USB-Kabel: FM-OS im Hub-Modus (GRID hub) mit PlayLoop als MIDI-Gerät am Hub, PlayLoop auf MIDI IN.

**Bluetooth-Build** (`playloop-bt.fwsc`): alles wie im normalen Build, kein Klang und keine Funktion fehlt. Der
Bluetooth-Teil (`firmware/ble/`) ist Hortators BLE-MIDI von **DEADACTIVE** ([Hortator](https://github.com/DeadActive/hortator)),
wie [ORBIT](https://github.com/dspaudio/orbit) 0.10.B (dspaudio) ihn portiert hat und FM-OS ihn nutzt, hier mit
Hortators Central-Rolle (PlayLoop verbindet sich selbst). Sein Speicher liegt dort, wo PlayLoop keinen braucht
(`firmware/app_ble.ld`: hinter dem RAM-Code und im NOINIT-Bereich); RAM und Pool sind gleich groß wie im normalen
Build. Die Funk-Kalibrierung sucht er bei jedem Start im Flash, sonst nimmt er Ersatzwerte. Bauen:
`tools/ci_fetch_bt_sdk.sh ~/.jieli/ac79-bt-sdk`, `export AC79_BT_SDK=~/.jieli/ac79-bt-sdk`, `python3 tools/build.py --ble`.

Simulator: `xclock BPM [bt]`, `xstart`, `xstop`, `xcheck`, `midiclk`, `bt 1`; Test `t_sync.txt`.

## Neu in 1.1 (aus PlayLoop 1.1 für das Playdate)

- **Spew** ersetzt Gate: ein kurzes Feedback-Delay im Stil von Dedalus, jeder Schlag würfelt eine neue
  Schleifenlänge (5–15 ms); der Knopf stellt das Feedback (0–125 %)
- **Ratchets** pro Step (1, 2, 3, 4 oder 6 Schläge), **Swing** für den ganzen Groove (50–75 %)
- **Solo**, **Wiederholungen** pro Song-Position (bis 8), **Kit pro Pattern**
- neuer Zufalls-Stil **Clicks** (Clicks & Cuts), Ratchets in Break, Glitch, IDM, Trap und Clicks; Kick-Ausklang
  passt in Hip-Hop, Trap und Clicks in die Lücke bis zum nächsten Kick
- Sicherheitsnetz in der Engine: ungültige Werte (NaN) setzen den Klang in einem Block zurück statt ihn stumm
  zu lassen
- Oberfläche überarbeitet: Beschriftungen in normaler Schreibweise, Werte passen in ihre Felder, keine Texte
  mehr übereinander (z. B. im Morph-Fenster), Tempo-Fenster zeigt den Swing

## Klang – was gegenüber dem Playdate besser ist

- alle Stimmen laufen mit voller Abtastrate (44,1 kHz), Sägezahn bandbegrenzt (PolyBLEP), weiche 3-ms-Übergänge
  beim Neuanschlag statt Klicks
- neuer Stereo-Hall: 4-Linien-FDN mit Diffusion und Low-Cut, dichter und ohne metallisches Flattern
- Echo als Ping-Pong aus einer Delay-Line, Tape-Effekt mit Hermite-Interpolation (kein Zipper)
- Stereo-Capture für REP/ROLL/REV, Rauschpegel an die volle Rate angeglichen
- Ausgabe 24 Bit über I²S, zusätzlich als USB-Audio-Interface (UAC) am Rechner; Setup > USB ONLY schaltet
  Lautsprecher und Kopfhörer stumm, solange der Rechner über USB aufnimmt

## Browser-Emulator

`web/` enthält denselben App-Code als WebAssembly mit nachgebautem FM-1-Panel (Maus, Touch, Tastatur,
LEDs, Web Audio, Speicher im Browser). Starten:

```sh
cd web && python3 -m http.server 8000
# dann http://localhost:8000 öffnen und auf „Einschalten“ klicken
```

Tastatur: `1`–`8` und `Q`–`I` Steps, `A S D F` Spuren, `G H J K` Sounds, `L` Mute, `Ö` Clear, `Ä` Undo,
Leertaste PLAY, Enter REC, Shift = FX, `Y X C V B N M , .` Seiten, `9`/`0` OCT−/OCT+, Pfeile KNOB 1 / SELECT.

## Firmware bauen und installieren

Siehe [BUILDING.md](BUILDING.md). Kurzfassung:

```sh
tools/get_toolchain.sh                  # JieLi-Toolchain nach ~/.jieli
export JIELI_TOOLCHAIN=~/.jieli/toolchain
export AC79_SDK=/pfad/zum/AC79NN_SDK_V1.2.1
./build.sh                              # → build/playloop.fwsc
python3 tools/fm1_install.py build/playloop.fwsc
```

Zurück zur Original-Firmware: das offizielle `FM-1.fwsc` (V15/V16) von M-VAVE mit demselben Installer
oder über den Felucca-Web-Installer aufspielen. Notfall: OCT− und OCT+ beim Einschalten 5 Sekunden halten
startet den Update-Modus (UBOOT); nach zwei fehlgeschlagenen Starts geht das Gerät dort von selbst hin.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `app/` | plattformunabhängiger C-Code: Audio-Engine, Sequencer, UI, Grafik, Speicher, Intro |
| `firmware/playloop/` | FM-1-Plattform: Audio-/Timer-Interrupts, Display-Treiber, LEDs, Tasten, Flash, OTA |
| `firmware/bsp/`, `firmware/loader/` | aus Felucca/felucca-bsp übernommen |
| `host/` | Simulator für den Rechner (Skripte, Screenshots, WAV-Ausgabe), Engine-Vergleich mit dem Original |
| `web/` | Browser-Emulator (WebAssembly) |
| `tools/` | Build, Paketierung, USB-Installer, Font-Generator |

## Lizenz und Credits

GPL-3.0-only (siehe `LICENSE`).

- PlayLoop für Playdate: Perplex On – Original-Sounds, Sequencer-Konzept und Gestaltung
- Felucca und felucca-bsp: Leo Kuroshita (@kurogedelic), Hügelton Instruments – Boot, Treiber, Build- und
  Installationswerkzeuge; Lizenzhinweise in `firmware/bsp/LICENSING.md` und `NOTICE`
- Schrift Roobert (Playdate-Version): Panic Inc., CC BY 4.0
