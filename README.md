# LANTERN

A cozy-cyberpunk groovebox firmware for the M-VAVE FM-1: six tracks (drums + five instruments),
eight sections A–H (INTRO … OUTRO), a song chain, live recording, step painting, chords and an arp.
Everything — sequencer, synth engines, drum synthesis, effects, pixel art — is written from scratch;
only the hardware platform underneath (boot, USB, updater, flash, screen DMA) is [Felucca](https://github.com/hugelton/Felucca)'s, via [foma](https://github.com/konsumer/foma) (GPL-3.0).

## Try it
- Browser: `tools/web/build.sh`, then open `build/emu/index.html` (or serve `build/emu/`).
- Host harness (native, scripted, WAV + PNG out): `tools/host/build.sh`, then `build/host/lantern SCRIPT OUTDIR`.
- Tests (17, stdlib only): `tools/host/build.sh && python3 tools/host/tests/run_tests.py` — recording, count-in, drum guard, timing/swing (frame-exact), save/load/corruption, MIDI in + clock out, song order, every preset and kit, stress, filter stability, reverb tail.
- Manual: `python3 docs/manual/build.py` → `build/manual/lantern-manual.html`.

## Controls
| | |
|---|---|
| SELECT | track (DRUMS, BASS, KEYS, LEAD, PAD, BELL) |
| PRESETS | sound / drum kit of the track |
| ALGORITHM | section A–H (switches at the section's end while playing) |
| K1–K4 | the page's four knobs |
| PLAY / REC | play-stop / record (overdub, quantized, one-bar count-in from a stop, metronome) |
| HOME | the alley + macros (tone, decay, space, echo) |
| SEQ | steps: lower keys = 16 steps (tap to paint the last played note/chord), black keys pick lane/bar |
| EDIT | sound pages (press again for the next page) |
| FX | reverb / tape echo / master (press again) |
| ENV | mixer (keys 1–6 mute) |
| GLO | song chain (PLAY here plays the whole song) |
| LFO | groove: tempo, swing, key, scale |
| ARP | notes → chords → 7th chords → arp (chords follow key + scale, voice-led) |
| SAVE | save project (stopped) |
| hold SEL | keys 1–6 track, 9–16 section; +REC clear track; +SAVE copy section to next; +HOME twice = new empty project |

## MIDI
USB MIDI in plays/records the selected track (drums: GM notes). MIDI clock + start/stop out while playing. No clock in yet.

## Layout
- `src/` the firmware: `synth.c` (VA / FM / string voices), `drums.c`, `fx.c`, `seq.c`, `ui.c`, `scene.c`, `gfx.c`, `patches.c`, `demo.c`, `store.c`
- `tools/gen/` table and pixel-art generators (`gen_tables.py`, `gen_art.py` → `src/lt_*.h`)
- `tools/host/`, `tools/web/` the two emulators
- `platform/` foma/Felucca platform (+ `keys_now`, `screen_buffer`, `screen_dirty`)

## Device build
`./fm1 build` (Docker; JieLi toolchain from the `coralflower-jieli` volume) produces `build/lantern-0.1.fwsc`; `./fm1 flash` installs it over USB.
Builds clean (app at -O2; ~132 of 567 KiB code, 73 of 96 KiB RAM). Boots and updates on a real FM-1; CPU load under a full song is not measured yet (HOME shows CPU %); audio() lowers the voice cap automatically if a block takes > 80 % of its time.
