# Changelog

Newest first.

## 2.9.0 (in work)

- **Fills:** a step can wait for its moment. On the Step page KNOB 4 has two new places to the left: FILL (plays only in a
  fill) and NO FILL (quiet in one). Hold OCT+ while it plays for a fill, a tap still turns the page; or on PATTERNS KNOB 3,
  Auto fill: the last of every 2, 4, 8 or 16 bars. Also the fifth top button of a Launchpad and note 70 or CC 108 of the
  MIDI map. A waiting step shows its outline and turns solid in its turn. Older firmware plays all these steps.
- **See which sound plays:** while the pattern runs, the keys 1-4 flash with the selected track: the sound you hear lights
  up, the one you picked glows half. On the Step page a step's square shows its sound: whole for 1, split into two, three or four for the others.
- **LFOs per pattern:** the LFOs are still the song's, but each pattern can leave some out. On the LFO page hold MUTE and
  tap 1-4: that LFO of the tab pauses in this pattern, again: it runs. Saved with the song, kept by a copy of the pattern.
  Songs from before sound the same; older firmware plays all LFOs everywhere.
- **Visuals on the viewer page:** VISUALS in the bar, twelve scenes in the FM-1's own two colors, solid bodies in dithered
  light: MASS, TOWERS, CHROME, DUNES, KNOT, ABYSS, CELLS, CUBES, HORIZON, FLOORS, PIPE, WAVES. K, S, H and P each move a
  part of their own. The camera cuts every four bars, on the
  one; two bars without a kick are a break, the kick that ends it is the drop. AUTO gives each pattern a scene.
- **The punch-ins on the picture:** nineteen video effects with half a second of memory, each the twin of its sound: SPEW a
  kaleidoscope, ROLL the picture in the picture, PITCH an endless spiral, REPEAT a sheet of film, ECHO and REVERSE feedback,
  TAPE melts, SKIP jumps in time, HALF a wet floor, FM a relief of lines, CRUSH blocks, FUZZ burnt outlines, FILTER print
  dots, SWEEP a glass rod, RING ripples, GATE a blind, CLIMB stairs, MUTE the tube goes off, MORPH half the next scene.
  KNOB 4 turns the picture along with the sound, and recorded moves and LFOs show too.
- **Room for more:** steps and undo take less memory (6.7 KB back). Songs, sounds and the song format are the same.

## 2.8.1

- **Chords (#12):** a fifth synth machine, CHORD: one note plays a whole chord, up to six saws through one filter.
  COLOR becomes CHORD (21, from a plain fifth over 7ths, 9ths and 11ths to 13ths), SUB becomes VOICING (close, three
  inversions, open, wide, root an octave lower). A step's note moves the chord, an LFO on COLOR changes it with each
  note. Three sounds to start from: T13 dub chord, T14 jazz keys, T15 warm pad. Older firmware plays them as BITS.
- **Punch-ins, any effect on any key (#11):** hold an effect's key and turn PRESETS: another effect sits on it. Saved
  with the song; the same effect can be on several keys, each with its own amount. The recorded lane, LFOs, ALGORITHM,
  the Launchpad and the MIDI map follow the key. Nothing changes until you turn it. Older firmware plays the old effect.
- **Three new effects:** MUTE (everything silent, tails too; KNOB 4 a fade), GATE (chops in time, 1/8 to 1/32 and
  triplets), CLIMB (the last eighth loops and its pitch climbs or falls, KNOB 4 in semitones a beat). They are on no key at first.
- **Reverb page (#11):** FX a second time (or OCT+ after PUNCH-IN). KNOB 1 the reverb as on MIX, KNOB 2 the pre-delay
  (SPACE 0 to 94 ms, ROOM 0 to 47; the top is what it always was), KNOB 3 the low cut, KNOB 4 the tone, dark to bright.
  Saved with the song; hold CLEAR for the old sound. Songs from before sound the same.
- **Battery meter (for #17):** on the Mix page, beside the DSP load: three bars, or a flash while a computer powers the
  FM-1 over USB. When it is nearly empty, a small empty battery blinks in the title bar of every page. A plain USB
  charger shows no flash, only the bars. There is no percentage: the FM-1 measures its battery too roughly for that.
- **Fix, crash with Ableton Link (for #15):** with Wi-Fi on, the FM-1 could misread its memory and restart, two FM-1s linked
  directly within seconds. PlayLoop now sets the power supplies at start as the original firmware does.
- **Fix, loud spike when USB OUT is switched (#16):** leaving ONLY or STEMS while playing, speaker and headphones were
  at full level for a moment, whatever MASTER said. The level now stays where it is.
- **Launchpad Mini MK1 and Launchpad S (for #18):** they play as the newer ones, lit in red, green and amber. Setup no
  longer asks for a powered hub once a controller is connected.
- **Less of a click at power-on:** the sound opens half a second after the start, once the converter has settled.
- **Fix, SWEEP:** the filter stood nearly still at one spot while playing; it now swings over its whole length.
- **Fix, VOICE keeps your edits (#9):** turning VOICE from a drum's wave to SYNTH and back brought a factory sound and
  lost the edits. Now each comes back as it was, for the last two sounds switched; attack, decay, drive, EQ and level go along.
- **Ableton Link:** a broken message could bring in a tempo that makes no sense; it is kept to 20 to 999 BPM now.

## 2.6.2

- **Your own colors:** a page with a color wheel, GLO a fourth time (Mix, Setup, MIDI, Colors). KNOB 1 picks TEXT or
  BACK, KNOB 2 hue, KNOB 3 strength, KNOB 4 light; the screen changes as you turn. If the two get too close to read,
  the text is shown black or white. Hold CLEAR: start again. Kept with the settings, CUSTOM at the end of Setup's Colors. On the
  viewer page the wheel follows a finger.
- **Fix, BONE looked like NIGHT:** it was NIGHT. The FM-1's screen driver only knew the first six palettes and showed
  the seventh in black and white; BONE is now what it was meant to be, dark brown on sand.
- **Setup, Sync:** LINK WIFI sits at the right edge like the other values, and LINK AP no longer touches the line
  under it.

## 2.6.1

- **Ableton Link is in the official version:** one file for everybody, `playloop-2.6.1.fwsc`; the separate Link
  build of 2.6.0 is gone. Setup, Sync: LINK AP (the FM-1 opens its own Wi-Fi, name and password on the screen) or
  LINK WIFI (your network: on the viewer page connect, WIFI, SCAN, JOIN, once). Tempo, bar, start and stop, both
  ways. The radio is off until you pick one of the two. Nothing is lost for it: tape effects, echo, USB audio,
  MIDI and the mirror are as before. No Link Audio.
- Everything else is as in 2.6.0: the MIDI page and MIDI map, and Launchpads on more USB hubs.

## 2.6.0

- **Ableton Link over Wi-Fi (beta):** a build of its own, in `playloop-link-2.6.0.zip` below: unpack it and install
  the .fwsc inside like any update (songs and settings stay). Setup, Sync: LINK AP (the FM-1 opens its
  own Wi-Fi, name and password on the screen) or LINK WIFI (your network, set up once on the viewer page). Tempo,
  bar and start / stop, both ways. The tape effects and the echo are as long as in the normal build. There
  is no Bluetooth sync in it, and no Link Audio. The normal build is without the radio, as before.
- **Launchpad and controllers, more hubs:** the sockets behind a hub's second chip work (many hubs are two hub
  chips in one case; what was plugged in behind the second one was never found). A hub or controller that is slow
  to answer is asked again with longer pauses. With "nothing on port" Setup now points to a powered OTG adapter
  (some USB-C hubs keep their data side shut for the FM-1); the manual says what each line means.
- **Link build, Wi-Fi from a list:** the viewer page's WIFI panel has SCAN and a list of the networks the FM-1
  hears (strongest first, with their signal); Other network... for a hidden one. Asking sets Sync to LINK WIFI.
- **MIDI map:** what the Launchpad does, from any controller, a DAW or the MIDI IN jack, on a channel of its own
  (the MIDI page, KNOB 3; off by default). Notes 0-15 steps, 16-19 pick track, 20-23 mute, 24-27 play the tracks,
  32-47 punch-ins (held), 48-63 patterns, 64-69 play, REC, undo, redo, kit and pattern dice; CC 1 ALGORITHM, CC 2
  the punch-in's amount, CC 20-23 track lengths, CC 102-107 the buttons. Kept in the settings.
- **MIDI page:** GLO a third time (Mix, Setup, MIDI): KNOB 1 notes in, KNOB 2 notes out, KNOB 3 the MIDI map, and
  the last note that came in. It replaces the hidden settings in Setup with a track key held.
- **Fix, factory sounds:** a factory sound's name carried leftover bytes after its end into the kit (saved and
  compared as bytes). Harmless to the sound, but it made a CI test fail at random.

## 2.5.5

- **Fix, USB recording and MASTER (#14):** in USB ONLY and STEMS, MASTER turns only the speaker and headphones;
  the computer records the full mix (the mix channels 5-6 in STEMS) whatever the knob says. BOTH as before.
- **STEMS, documented:** the four track channels are taken before the mix bus, so they carry the note effects
  (PITCH, HALF, FM, morph) but not the bus effects and reverb; those are in the mix channels.
- **CI:** every check counts now, each on its own line (a failing one early in a chain hid the rest).

## 2.5.4

- **Punch-in lane, length and clock:** FX page, KNOB 2 sets the recorded lane's length (1-16 steps), KNOB 3 its
  clock (1/16 to 1/2). At 1/4 it spans four bars over the loop. Saved with the song (older firmware plays it as
  16 sixteenths).
- **MIDI notes out over USB:** Setup, hold K, KNOB 3: CH 1-4 (a channel per track, with its pitch) or GM drums on
  channel 10. Velocity from the step's volume, length from its decay. The notes go before the mirror's picture in
  the USB queue and take a few hundred bytes a second at most: the mirror keeps its frame rate. A note on that
  finds the queue three quarters full is left out (offs and the clock always fit).
- **Launchpad, punch-in amount:** the amount slider (right column, a punch-in held) now stays where it was let
  go, as KNOB 4 does. Before, it went back.
- **Fix, clock after DRONE:** a drum genre rolled after DRONE (a quarter note a step) sets its tracks back to
  16ths. Before, they stayed four times slower.
- **OCT- / OCT+ in the page map's order (#13):** back and on now follow the page map (STEP, TRACKS, PITCH, GROOVE,
  SOUND, SYNTH, RANDOM, LFO, FX, MIX, SETUP, PATTERNS, SONG, LIBRARY). Before, they went by an internal list, with
  LFO last, so "back" could jump.
- **Swing on the tempo card (#13):** while the tempo card shows (turn SELECT), KNOB 4 sets the swing.
- **Patterns at once (#13):** PATTERNS page, KNOB 2: a pattern picked while playing takes over at the bar line
  (as before) or at once, on the next step, the tracks running on where they are. Kept in the settings.
- **BONE further from NIGHT (#13):** dark brown on sand, so it no longer looks like inverted NIGHT.

## 2.5.3

- **Fix, punch-in knobs (#7):** with an effect held, KNOB 1 no longer moves the pick to another effect (KNOB 4
  then turned that one and the held effect seemed stuck). PITCH now goes in semitones (+7, a fifth, works).
- **Fix, octave on a held step (#8):** KNOB 2 on PITCH stops at the top or bottom octave and keeps the note.
  Before, the note was clamped at the top (a C became D#) and stayed wrong on the way down.
- **LFO page, CLEAR (#10):** holding CLEAR there clears the tab's four LFOs (UNDO brings them back), not the
  track's steps.
- **LFO per hit, every Nth (#10):** KNOB 3 on a per-hit LFO picks a new value every hit, or every 2nd, 3rd or
  4th hit of each track, held in between. Per-hit LFOs saved with older firmware stay at every hit.
- **ALGORITHM, free to choose:** hold FX and turn ALGORITHM to put a punch-in on the knob instead of the morph
  (MORPH is still the first choice and the default). Let go of FX to keep it; the FX page marks it with a small
  knob, and the choice is kept in the settings. The knob then works like a DJ mixer's effect knob: off at the
  left end, on and deeper as it turns (REPEAT shorter, HALF lower, FILTER closing, PITCH up), and it stays put.
  A key held for the same effect wins; with REC on, the knob goes into the effect lane beside what is there.
- **Fix, settings kept:** what SETUP changes (colours, USB out, LEDs, sync, notes in) is saved now once the
  sequencer stands and nothing is touched for 2 s. Before, it was only saved with a library save or a stored
  sound, and otherwise lost at power-off.
- **Fix, FX light:** on the FX page the FX button is lit now, however the page was reached (OCT- / OCT+, the
  HOME page map). Before, it lit only while held.

## 2.5.2

- **Fix, PRESETS (issue #5):** turning past T05 jumped to P08 and the T sounds could not be reached again.
  P08 and T06 are both called "bell", and the list found a sound by its name only. It now tells them apart.
- **SEL, not SCL:** the button beside FX is called by its printed name SEL in the manual, the help and the
  page captions.

## 2.5.1

- **Mirror page, colours:** the page behind the picture now takes the FM-1's paper colour, so the mirror and the
  screen look alike with every colour scheme (it follows a change at once), also at the edges of the view (before, the yellow of the page showed there).
- **Mirror page, iPad:** when the MIDI app names the FM-1's ports its own way (and lists network or Bluetooth
  sessions beside it), the page now says hello to every device but those sessions and listens to every input,
  taking only the FM-1's own messages. Before, it heard nothing and waited for the picture for good. With no
  answer after 5 s it says what to check and lists the ports.
- **Mirror page, FULLSCREEN:** where the browser has no full screen or refuses it (the iPad's MIDI apps), the
  page makes its own: the bar goes away, a tap beside the picture brings it back, FULLSCREEN again ends it (a tap beside the picture did nothing on the iPad before).
- **Touch on every page:** on the iPad's mirrored screen the LFO page takes touch (a row picks that LFO, a tab its
  track, ALL the tab shown tapped again), the keyboard plays the key under the finger (before: the step grid's
  keys, not the piano drawn), TRACKS picks a track by its quarter and sets its length on its small steps (before:
  a 4x4 grid that matched nothing drawn), MIX's rail holds a track, the page map picks a page and a finger closes
  help.

## 2.5.0

- **Step input:** REC while it stands (on a step page or the keyboard) records step by step: each note goes into the
  write position and moves it on, the sequencer waits; past the track's end it goes back to step 1. Keyboard: a
  strip under the keys shows the steps, KNOB 2 moves the position. Step pages: 1–4 write that sound, C a rest, U
  one back, a white key moves the position there. A pad controller and notes in write their track; hits within
  60 ms share a step. The steps follow the track's clock (1/8 for an arp in eighths).
- **Four LFOs a track:** the LFO page has tabs now, ALL K S H P on the rail, each with four LFOs (twenty in all,
  before five). K S H P pick the tab (again: ALL), the black keys 1–4 the row; each tab keeps its row, and four
  pips on each tab show its LFOs at work. A row is taller: its number, the wave, the target, a depth bar. LFOs on
  the same target add up; on an effect the strongest wins. Saved with the song; older firmware loads each tab's
  first LFO and ignores the rest.
- **SPACE reverb:** the Reverb knob on MIX now turns both ways from OFF in the middle: right is ROOM as before,
  left is SPACE, a big dark hall of 3 to 25 seconds. Its delay lines run at a quarter of the rate, so they are
  twice as long (a hall, not a room); a denser start, the lines wobbling slowly so nothing rings metallic, and
  a low cut at 400 Hz, 12 dB an octave, so no bass and little low mid reach the hall (no mud). Turned up, the wash comes up and the dry sound steps back (6 dB at full): the notes sink into
  it. No extra memory, and half the work of ROOM; the track sends feed both. Older firmware plays a SPACE song
  with ROOM at full.
- **Patterns leave the song:** picking a pattern on PATTERNS (or on the Launchpad) now ends song mode instead of
  saying "song mode is on". Playing, the song's pattern plays to its bar end and the picked one follows ("song
  off, next 05"); stopped, PLAY then plays the picked one. The song chain stays; on SONG its start slot twice
  turns it on again.
- **Clearer mix with COMP, DRIVE and reverb:** the reverb now comes after drive and compressor, as a return on
  a desk: its tail is no longer crushed by the drive and pumped by the compressor. TAPE and REVERSE come last,
  after it, so they still take the hall's tail along. DRIVE takes the bass in 8 dB
  lower and puts it back after, so kick and bass keep their weight without intermodulating with everything
  above them. COMP's make-up is now what its curve takes from a full-scale peak (plus 1 dB); before it gave up
  to 4 dB more and pushed the mix into the output's soft clip. Its detector no longer hears below ~90 Hz, so a
  sub does not pump the mix. Drums alone sound as before within a dB; a synth pattern with DRIVE up keeps about
  twice the dynamics (crest factor 3 to 6 dB).
- **Fewer dropouts with synths:** the voices' code (the oscillators, filters and envelopes of all four tracks)
  now runs from RAM instead of through the flash cache, so the screen's code can no longer push it out in the
  middle of a render; with four synths that was where the load peaks came from. (The Bluetooth build has no room
  for it and runs as before.)
- **Saving while playing:** a save now fits each of its small flash writes into the gap after a render, as the
  background autosave does, instead of writing straight through; with heavy voices a write could make the next
  half late (a click). The settings are only written when they changed, and their next sector is erased ahead
  while the device rests, so a library save no longer stops the audio for an erase (about 20 ms of silence).
- **Three synth styles in the dice:** MELODY, MINIMAL and DRONE (after AMBIENT) roll four synths in one key and
  mode, no drums. MELODY, IDM after Aphex Twin, Orbital and Squarepusher: a dark
  mode (dorian, aeolian, phrygian, lydian, harmonic minor) over a pedal; a sparse acid, FM or reese bass with the
  odd octave and ratchet; a slow pad led through four chords over four bars; an arp of the mode's colours in
  eighths and 5 to 9 steps, turning against the bar, with room between its notes; now and then a sad falling
  line above. No glide anywhere. MINIMAL, after Steve Reich's phase pieces: a cell of marimba-like notes on S, the same cell
  a step longer on H (they drift a step a loop and meet again), a pulse on K, a second cell in 5, 7, 9 or 11 on P.
  DRONE: a root, a fifth and colours held for many seconds, slow attacks, glide; tracks a quarter note a
  step in 16, 15, 13 and 11 steps, most notes only every second or fourth round (S turns between the fifth and a
  third or sixth, H sings four colours one a round), so the whole only comes back after hours. A roll of one track keeps the key, so the new line fits.
- **LFOs on synth values:** with a synth on the track (or any track, for the LFO for all tracks) the targets go on
  past the punch-ins: MACHINE, COLOR, SUB, NOISE, GLIDE, RESO, F.ENV, DRIVE, each with its picture, set for each
  note. (Older firmware reads them as MORPH.)
- **Fix:** the synth dice picked the drum BELL instead of the synth BELL (bell lines in euclid, hip hop, glitch,
  idm, trap, ambient played as percussion).
- **Keyboard on the FM-1:** holding SEL on any page (or SEL again on Pitch) turns the 27 keys into a keyboard
  for the selected track. The screen shows a piano under a KEYBOARD banner, the title reads KEYS and the SEL
  light blinks slowly: chromatic, the C key its own note, OCT- / OCT+ an octave, KNOB 1 the track,
  KNOB 2 the octave (±3). A step now holds notes up to +39 semitones (older firmware plays them at +24). With REC on and playing, notes land on the nearest step with their pitch: synth lines played
  in. FX held still fires the punch-ins; SEL again or another page gives the steps back.
- **New Launchpad layout:** the 16 patterns sit bottom right as a 4 x 4 (orange, playing bright, the next one
  blinking white, used ones dim), always there beside the yellow punch-ins; the Session switch is gone. The four
  drum pads moved up beside the track pads (K S over H P). The amount slider in column 8 only takes over while a
  punch-in is held.
- **Pattern dice on the Launchpad:** Keys (orange, next to the red Drums) rolls the whole pattern with a new kit,
  as holding ARP on RANDOM (one undo step). On a monome 128: the third pad of the right half.
- **Undo and redo on the Launchpad:** the left and right arrows (blue, flashing white when pressed), the same
  steps as the FM-1's UNDO. On a monome 128: the fifth and sixth pads of the right half.
- **Kit dice on the Launchpad:** the red Drums button rolls the whole kit of the pattern wide, as holding ENV
  on SOUND (the notes stay; UNDO brings the old kit back). It flashes white when it rolls. On a monome 128: the
  fourth pad of the right half.
- **Bus COMP and DRIVE with synths:** the compressor now listens to the drums' share of the mix, so a held
  bass or pad no longer pins it down (it pumped about a third less) and its make-up no longer pushes the synths
  into the output clip (it was hard-clipping up to 13 % of the time with COMP and DRIVE up). Drums alone
  compress exactly as before. DRIVE folds far fewer overtones back (antiderivative anti-aliasing, the top end
  kept within half a dB to 12 kHz): less digital grit on bright synths, the same warmth on drums.
- **Morph on synths:** a synth whose morph target is a drum now morphs to its own open take (filter opened,
  more colour, drive and filter envelope) instead of jumping at half way. A sound turned into a synth (PRESETS
  or VOICE) points its morph at another synth of the track when there is one.
- **Synths in the dice:** a roll of everything (hold ARP on RANDOM) now and then puts a synth on P, written for
  the style: house off-beat basses, stabs and acid lines; kick-locked basses for hip hop, dub, garage and footwork;
  reese in dnb; e.piano and brass stabs, bell melodies, arps in odd lengths for idm and glitch, pads for ambient
  and trap. One key per pattern, real scales (minor, dorian, phrygian, harmonic minor, pentatonic), lines written
  against the kick just rolled, gates that fit the tempo, accents on the filter, basses mixed under the kick.
  Slot 2 is a brighter take of the synth (MORPH opens it); slots 3 and 4 stay percussion. Most rolls still give
  plain drums. A roll of P alone writes a new line in the same key.
- **Synth voices:** any sound slot can be a synth that plays notes. Four machines, each with its own COLOR:
  DUAL (two saws, detuned up to 30 cents, then a sync voice sweeping in), PULSE (two pulses breathing on their
  own PWM), TONE (phase-modulated sines: electric piano, brass, bells) and BITS (a chip from a 4-bit triangle to
  crumbled pulses). They drift a little like analogue oscillators and run warm into a low/band/high pass filter
  with resonance and its own envelope, which also moves the machine's timbre. A sub, noise, glide, drive, eq.
  12 presets after the percussion (T01 rubber, acid, sync, reese, brass, bell, fm bass, e.piano, pad, stab,
  chip, grit), or VOICE on the Synth page turned up to SYNTH. The steps' Note and Octave play the melody; on a
  synth, Bend and Rate become the filter accent per step. Tone, morph, LFOs, FM, PITCH and the dice work on it
  (the dice and humanize keep the notes). No new page, the same knobs.
  Songs with synth sounds need 2.2.

## 2.1.1

- **ROLL and REPEAT punch-ins fixed:** they roll what sounds where they start (the tracks with a note
  there; on an empty step, the last moment that sounded). Since 2.0 every track went back to its own last note,
  so the kick rolled under almost every roll. A track's own LFO on ROLL or REPEAT works as before.

## 2.1.0

- **A kit to every pattern** (as on the Perkons): on PATTERNS, hold a pattern and press ENV; ENV again gives its
  kit to all 16 patterns. The notes stay. Any other key keeps the kits (no undo for this one, hence the question).
- **WAV on the mirror page:** WAV in the bar renders the song in the browser with PlayLoop's own engine (no
  cable, faster than real time). PATTERNS: each pattern in use as its own seamless loop (tails of the loop
  before at its start; several as a zip). SONG: the chain once through, then 5 s to ring out. 24-bit, 44.1 kHz.
- **Songs on the mirror page:** LIBRARY > SAVE SONG saves the song in work as a .plsong file, LOAD SONG sends one back (the
  FM-1 asks first: ENV loads it). BACKUP > BACKUP ALL: all 16 library songs and the user sounds as one zip; RESTORE puts a
  backup back (asks once on the FM-1, then the whole library is the backup's).
- **Mirror bar:** FULLSCREEN, LIBRARY (kits and songs), WAV and BACKUP; the last three open their choices in the bar. PIXEL and RESET are gone (the picture is always
  sharp; the page finds the FM-1 again by itself when it is plugged back in).
- **Kits on the mirror page:** SAVE KIT saves the kit of the pattern on screen as a file, LOAD KIT puts one into
  it (notes kept; UNDO brings the old kit back). Kit files can be shared.
- **Kit dice:** on SOUND, hold ENV: the whole kit of the pattern is rolled, wide: each of the 16 sounds takes
  its own recipe (a preset pushed hard, two crossed, or all new, a little past the usual), perc, hats and snares
  now and then cross with another family, and tune, decay, tone and morph target roll over most of their range.
  Kicks stay kicks. The notes stay; UNDO brings the old kit back. A tap on ENV still rolls one sound
  (now on release).
- **LFO on MORPH:** where the wave is at its low end, the morph is now 0. It jumped to the MORPH knob's value
  there (the knob up: a square on MORPH seemed to stay on).
- **Intro:** the new logo: a small raised FM after PLAYLOOP, the two lines under it spaced to its width. The
  grid no longer flashes on the downbeat. The version number stands small at the bottom, so you see which one runs. The finished logo now stands for a second before the
  steps come (any key still skips).
- **Sound browser (PRESETS):** the name keeps one size while you turn (it jumped from size to size to fit one
  line); above it the place in the list (K10), under it the family's 12 sounds with this one filled.
- **LFO knobs:** the target is now on KNOB 1 (it decides the most), then shape, rate, depth.
- **Header:** the page pips no longer run into the LFO and evolve marks.

## 2.0.1

- **Notes in:** a drum pad (Roland SPD, a drum module) on the MIDI IN jack, or a computer over USB, plays K S H P
  with velocity, and with REC on records the hits. Channel in SETUP: hold K and turn KNOB 4 (OFF, 1-16; default 10).
  General MIDI drum notes go to their track and sound (36 kick, 38 snare, 42 hat, toms on P ...), any other note
  to note mod 16. A Launchpad or grid on the USB port works as before.
- **No more clicks when turning:** a track's pan and level on the MIX page now glide (about 6 ms) instead of
  jumping. The echo time changes without a pop: a new time fades in, and the small moves of a followed clock
  go a sample at a time. The filter no longer clicks when a sweep or an LFO passes the middle, and an LFO on
  FUZZ glides too.
- **Echo, long times:** above 3/16 (at 120 BPM; the line has no room for the right-hand repeat) the echo
  repeats on both sides. That was about 5 dB louder than the ping-pong below it; now about the same.
- **Clock follow:** an outside clock whose first ticks came with the same time stamp no longer leaves the tempo
  stuck (PR #3 by zentreq, for Bluetooth; now for MIDI IN too).

## 2.0.0

- **LFO page:** press LFO twice, or pick LFO in the page map (after Random; the pages after it move one on).
  Five LFOs: one for all tracks and one per track (tap K S H P to pick, tap again for all tracks). Shape
  (sine, triangle, ramp, square, S+H, drift, per hit), rate (1/16 to 8 bars, on the tempo, also on an outside
  clock), target and depth. Targets: level, pitch, pan, delay, decay, tone, chance, and the punch-in effects
  (shown with their pictures). A track's own LFO works on that track only: the notes, REPEAT, ROLL and SKIP on
  its steps, FM, PITCH and MORPH on its notes. The LFO for all tracks also reaches the effects on the whole mix.
  Each row shows its wave and where the music is; a small wave in the top bar shows that an LFO is at work.
  Saved with the song; older versions load the song without them.
- **REPEAT and ROLL never go silent:** started where a track has no note, they hold on to its last note.
- **Humanize dice:** hold a track key (K S H P) and press ARP, on any page. Every note of that track gets a little
  of its own volume, pitch, delay and pan; the notes stay where they are. Press again right away for more (nudge,
  mix, wild): each press starts from the track as it was, and one undo brings it all back.

## 1.4.4

- **MIDI IN:** the tempo no longer drifts. A clock tick lost on the way put every step after it one tick late, for
  good, so PlayLoop slid away from the leader (often heard around pattern switches). Lost ticks are now counted from
  the gap, and the jack reports what it got every 8 bytes instead of only with its ring full, so a busy cable (notes
  and CCs next to the clock) no longer overwrites ticks.
- **MIDI IN:** a song loaded from the library while the clock runs stays in sync: it starts on the leader's next
  bar line (before, it started at once and slid away from the leader for seconds).

## 1.4.3

- **MIDI IN jack:** the clock no longer runs too fast (twice or more). The jack read old bytes again between
  receive events; it now reads only on an event, as Felucca does since its fix (fm1_uart.h by Leo Kuroshita).
- **Bluetooth build:** the FM-1 can be a BLE central and a peripheral (one link each), so a BLE-MIDI controller such as
  the Donner Starrypad Mini can connect (#1, by zentreq).

## 1.4.2

- **Sync:** OFF is first again: OFF, MIDI IN, PULSE, BT OUT, BT IN. The line under SYNC reads "Midi In, PO, Volca".

## 1.4.1

- **Sync:** the order is now OFF, MIDI IN, PULSE, BT OUT, BT IN. PHONES is gone: PULSE does what PHONES did (the
  Pocket Operator / Volca clock on the left channel, only while headphones are in). Saved PHONES settings load as PULSE.
- **Mirror page:** the YELLOW button is gone; the page shows the picture exactly as the FM-1 shows it, in its own colours.

## 1.4.0

- **Clock per track:** hold K, S, H or P on the Tracks page and turn the knob: x2 (1/32), x1 (1/16), /2 (1/8), /4 (1/4).
  The clock shows under each track's length and in the band. Tracks at 1/16 sound exactly as before; older firmware
  loads a 1/32 track as 1/16.
- **Launchpad and monome grid:** hold a track pad and tap a step to set the track's length.
- **Black keys:** K S H P and 1 2 3 4 only play their preview sound while the sequencer is stopped.
- **MIDI IN jack:** Setup > SYNC > MIDI IN follows a clock on the 3.5 mm MIDI IN jack as well as over USB
  (tested on the FM-1).

## 1.3.1

- **M key:** tap mutes and unmutes, hold solos. The old mute, solo, play cycle is gone.

## 1.3.0

- **Track mixer** on the MIX page: level, pan, drive and reverb send for each of K S H P, saved with the song.
  Hold a track key and the four knobs become that track's controls.
- The track tabs on MIX pulse with their hits.
- Power-on opens the song saved or loaded last; saving or loading in the library makes it the autosave.
- Song mode (on or off) is saved with the song.

## 1.2.1

- The sequence no longer starts by itself after the intro; it waits for Play.

## 1.2.0

- MIDI clock out over USB, and a clock in (Setup > SYNC), plus a Bluetooth build that links to another FM-1.
