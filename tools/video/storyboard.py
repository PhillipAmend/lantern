#!/usr/bin/env python3
"""LANTERN demo video: the storyboard. Writes a harness script that builds a song from an empty project
on camera, on an exact beat grid (90 BPM: a 16th is 166.67 ms), renders it with build/video/lantern-video
and muxes the sound in.

  tools/video/build.sh && python3 tools/video/storyboard.py [OUTDIR]
Output: OUTDIR/lantern-demo.mp4 (default build/video). Standard library only."""
import re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/video"
BPM = 90
STEP = 60000 / BPM / 4
BAR = STEP * 16

CHAPTERS = ["NEW PROJECT", "GROOVE", "CHORDS", "BASS", "DRUMS", "STEPS", "SECTIONS", "MELODY", "ARP", "SOUND", "SONG"]
# keys: index into the 27 (F3 = 0). White: F0 G2 A4 B6 C7 D9 E11 F12 G14 A16 B18 C19 D21 E23 F24 G26
A3, B3, C4, D4, E4, F4, G4, A4, B4, C5, D5, E5, F5, G5 = 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26
F3, G3 = 0, 2
CHORD_KEYS = [A3, F3, C4, G3]                 # Am F C G, one per bar
# drum pads: white 1..8 = lanes, white 9..16 = the same, soft; upper keys pick lanes on the steps page
KICK, SNARE, CHAT = 0, 2, 6
CHAT_SOFT = 19
UP_SNARE, UP_OHAT = 3, 10                     # upper keys 2 and 5
STEP_KEY = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26]   # lower key of step 1..16


class Board:
    def __init__(self):
        self.ev = []
        self.t = 0.0

    def at(self, t, cmd):
        self.ev.append((t, len(self.ev), cmd))

    def wait(self, ms):
        self.t += ms

    def until(self, t):
        assert t >= self.t - 1, f"timeline went backwards: {t} < {self.t}"
        self.t = max(self.t, t)

    def btn(self, name, hold=120, gap=280):
        self.at(self.t, f"btn {name} down")
        self.at(self.t + hold, f"btn {name} up")
        self.t += hold + gap

    def turn(self, enc, n, gap=110):
        s = 1 if n > 0 else -1
        for _ in range(abs(n)):
            self.at(self.t, f"enc {enc} {s}")
            self.t += gap
        self.t += 200

    def key(self, k, t, dur):
        self.at(t, f"key {k} down")
        self.at(t + dur, f"key {k} up")

    def cap(self, n, title, body):
        self.at(self.t, f"cap {n}|{title}|{body}")

    def script(self):
        out, cur = [], 0
        for t, _, cmd in sorted(self.ev):
            ti = int(round(t))
            if ti > cur:
                out.append(f"wait {ti - cur}")
                cur = ti
            out.append(cmd)
        return "\n".join(out) + "\n"


def main():
    b = Board()
    # ---- before the camera rolls: the demo song's hook, playing
    b.at(0, "wait 300")
    b.t = 300
    b.at(b.t, "chapters " + "|".join(CHAPTERS))
    b.turn("ALGO", 2, gap=40)
    b.btn("PLAY")
    b.wait(2400)
    vid = OUT / "video_only.mp4"
    b.at(b.t, f"video {vid}")
    b.at(b.t, "wav demo_audio")
    v0 = b.t

    # ---- 0: the demo
    b.wait(300)
    b.at(b.t, "card LANTERN|A COZY CYBERPUNK GROOVEBOX FOR THE FM-1")
    b.cap(0, "RAIN ON NEON", "The demo song, its hook. Each lantern in the alley is a track: it glows when that track plays.")
    b.wait(5200)
    b.at(b.t, "card off")
    b.wait(5000)

    # ---- 1: new project
    b.cap(1, "NEW PROJECT", "Let's make a song from nothing. Hold [SEL] and tap [HOME] twice.")
    b.wait(2400)
    b.at(b.t, "btn SEL down")
    b.wait(900)
    b.btn("HOME", gap=500)
    b.btn("HOME", gap=500)
    b.at(b.t, "btn SEL up")
    b.wait(1800)

    # ---- 2: groove
    b.cap(2, "GROOVE", "[LFO] opens the groove page. K3 sets the key: A minor, so every white key fits. K2 adds swing.")
    b.wait(1500)
    b.btn("LFO", gap=700)
    b.turn("K3", 4, gap=300)
    b.wait(400)
    b.turn("K2", 5, gap=200)
    b.wait(1600)

    # ---- 3: chords
    b.btn("HOME", gap=400)
    b.cap(3, "CHORDS", "Track 3 is the keys. [PRESETS] changes its sound: Dusty EP.")
    b.wait(1600)
    b.turn("PRESETS", 1)
    b.wait(1400)
    b.cap(3, "CHORDS", "Press [ARP] for chord mode. Now every key plays a full chord that fits the song.")
    b.wait(1800)
    b.btn("ARP", gap=900)
    for k in CHORD_KEYS:
        b.key(k, b.t, 820)
        b.wait(950)
    b.wait(600)
    b.cap(3, "RECORD", "[REC], then [PLAY]. One bar of count-in clicks, then one chord per bar.")
    b.wait(2600)
    b.btn("REC", gap=500)
    t_play = b.t
    b.btn("PLAY", gap=0)
    t0 = t_play + 3 + BAR            # step 1 of the first loop, after the count-in
    bar = lambda n: t0 + n * BAR
    for i, k in enumerate(CHORD_KEYS):
        b.key(k, bar(i) + 4, STEP * 15)
    b.until(bar(4))

    # ---- 4: bass
    b.cap(4, "BASS", "The loop keeps going and REC stays on. [SELECT] the bass, then [ARP] back to single notes.")
    b.wait(700)
    b.turn("SELECT", -1)
    b.btn("ARP", gap=250)
    b.btn("ARP", gap=250)
    b.btn("ARP", gap=250)
    b.until(bar(5))
    ROOT_ = {A3: (A3, A4), F3: (F3, F4), C4: (C4, C5), G3: (G3, G4)}
    for n in range(5, 9):
        root, up = ROOT_[CHORD_KEYS[n % 4]]
        for st, ln, k in ((0, 3, root), (6, 2, root), (10, 2, root), (14, 1.5, up)):
            b.key(k, bar(n) + st * STEP + 4, ln * STEP - 25)
    b.until(bar(9))

    # ---- 5: drums
    b.cap(5, "DRUMS", "[SELECT] track 1: the keys turn into eight drum pads. [PRESETS] picks a kit.")
    b.wait(600)
    b.turn("SELECT", -1)
    b.wait(500)
    b.turn("PRESETS", 4, gap=420)
    b.until(bar(11) - 1400)
    b.cap(5, "DRUMS", "Kick and snare first. Drums always add, so build the beat in passes.")
    b.until(bar(11))
    for n in range(11, 15):
        for st in (0, 7, 10):
            b.key(KICK, bar(n) + st * STEP + 4, 90)
        for st in (4, 12):
            b.key(SNARE, bar(n) + st * STEP + 4, 90)
    b.until(bar(15) - 600)
    b.cap(5, "DRUMS", "Then hats. The right half of the keys plays the same drums, soft.")
    for n in range(15, 19):
        for st in range(0, 16, 2):
            b.key(CHAT if st % 4 == 0 else CHAT_SOFT, bar(n) + st * STEP + 4, 70)
    b.until(bar(19))

    # ---- 6: steps
    b.cap(6, "STEPS", "[SEQ] turns the 16 lower keys into the steps of a bar. Upper keys pick the drum: open hat.")
    b.wait(500)
    b.btn("SEQ", gap=900)
    b.key(UP_OHAT, b.t, 120)
    b.wait(800)
    for i in range(4):
        b.key(STEP_KEY[14], b.t, 120)
        b.wait(600)
        if i < 3:
            b.turn("K1", 1)
            b.wait(300)
    b.wait(500)
    b.cap(6, "STEPS", "Hold a step and turn K3: ghost, hit or accent. A soft snare at the end of the bar.")
    b.wait(1500)
    b.key(UP_SNARE, b.t, 120)
    b.wait(600)
    b.turn("K1", 1)
    b.wait(300)
    b.at(b.t, f"key {STEP_KEY[15]} down")
    b.wait(600)
    b.turn("K3", -1)
    b.wait(900)
    b.at(b.t, f"key {STEP_KEY[15]} up")
    b.wait(900)
    b.btn("HOME", gap=300)

    # ---- 7: sections
    n_loop = int((b.t - t0) // (4 * BAR)) + 1          # the next loop boundary with time to explain
    while bar(4 * n_loop) - 4200 < b.t:
        n_loop += 1
    b.until(bar(4 * n_loop) - 4200)
    b.cap(7, "SECTIONS", "Hold [SEL], tap [SAVE]: A is copied into B. B takes over when the loop comes round.")
    b.wait(1600)
    b.at(b.t, "btn SEL down")
    b.wait(500)
    b.btn("SAVE", gap=300)
    b.at(b.t, "btn SEL up")
    b_start = 4 * n_loop                                # B begins here (bars counted from A's first)
    b.until(bar(b_start) + 300)

    # ---- 8: melody, on B
    b.cap(8, "MELODY", "On B, [SELECT] the lead and play a melody. Notes snap to the nearest 16th.")
    b.wait(600)
    b.turn("SELECT", 3)
    MEL = [  # per bar of the section: (step, length in steps, key)
        [(0, 3, E5), (3, 1, D5), (4, 2, C5), (6, 2, A4), (8, 2, C5), (10, 4, E5), (14, 2, D5)],
        [(0, 4, C5), (4, 2, A4), (6, 2, F4), (8, 2, A4), (10, 2, C5), (12, 4, D5)],
        [(0, 3, E5), (3, 3, G5), (6, 2, E5), (8, 2, D5), (10, 4, C5), (14, 2, B4)],
        [(0, 6, D5), (6, 2, B4), (8, 4, G4), (12, 4, A4)],
    ]
    m0 = b_start + 2
    for n in range(m0, m0 + 4):
        for st, ln, k in MEL[n % 4]:
            b.key(k, bar(n) + st * STEP + 4, ln * STEP - 30)
    b.until(bar(m0 + 4))

    # ---- 9: arp
    b.cap(9, "ARP", "[SELECT] the bells. [ARP] three times for arp: hold a key and its chord plays note by note.")
    b.wait(600)
    b.turn("SELECT", 2)
    b.btn("ARP", gap=300)
    b.btn("ARP", gap=300)
    b.btn("ARP", gap=300)
    a0 = m0 + 5
    b.until(bar(a0))
    for n in range(a0, a0 + 4):
        b.key(CHORD_KEYS[n % 4], bar(n) - 40, BAR - 20)   # down before the bar, so the arp's first 16th sounds
    b.until(bar(a0 + 4) + 200)
    b.btn("REC", gap=400)

    # ---- 10: sound
    b.cap(10, "SOUND", "[EDIT] opens the sound. K1 is the filter: sweep the lead darker, then back.")
    b.wait(600)
    b.turn("SELECT", -2)
    b.btn("EDIT", gap=900)
    b.turn("K1", -36, gap=55)
    b.wait(500)
    b.turn("K1", 36, gap=55)
    b.wait(800)
    b.cap(10, "EFFECTS", "[FX] opens the effects: plate reverb, tape echo, master. More reverb.")
    b.wait(1300)
    b.btn("FX", gap=800)
    b.turn("K4", 12, gap=90)
    b.wait(1200)
    b.cap(10, "MIXER", "[ENV] is the mixer. The lower keys mute tracks, live: drop the drums and bass for a bar.")
    b.wait(1400)
    b.btn("ENV", gap=600)
    nb = int((b.t - t0) // BAR) + 1
    b.until(bar(nb) - 30)
    b.key(KICK, b.t, 100)
    b.key(G3, b.t + 40, 100)
    b.until(bar(nb + 1) - 30)
    b.key(KICK, b.t, 100)
    b.key(G3, b.t + 40, 100)
    b.wait(1600)

    # ---- 11: the song
    b.cap(11, "SONG", "[GLO] is the song page. Tiles chain the sections: A once, then B twice.")
    b.wait(1500)
    b.btn("GLO", gap=700)
    b.turn("K4", 1, gap=300)
    b.wait(300)
    b.turn("K1", 1, gap=300)
    b.wait(300)
    b.turn("K2", 1, gap=300)
    b.wait(300)
    b.turn("K3", 1, gap=300)
    b.wait(900)
    b.cap(11, "SONG", "[PLAY] on the song page plays the whole song from the top.")
    b.wait(1800)
    b.btn("PLAY", gap=700)
    t_song = b.t
    b.btn("PLAY", gap=0)
    b.wait(3500)
    b.btn("HOME", gap=0)
    b.cap(11, "YOUR SONG", "Six tracks, two sections, made on the FM-1 in under three minutes.")
    b.until(t_song + 3 + 12 * BAR - 200)
    b.wait(300)
    b.btn("PLAY", gap=900)
    b.cap(11, "SAVE", "Stop, then [SAVE]. It's still there at the next power-on.")
    b.wait(1600)
    b.btn("SAVE", gap=1200)
    b.at(b.t, "card LANTERN|6 TRACKS  31 SOUNDS  8 KITS  8 SECTIONS")
    b.wait(4500)
    b.at(b.t, "videostop")
    b.at(b.t, "wavstop")
    b.at(b.t, "dump 0")
    b.at(b.t, "dump 1")

    OUT.mkdir(parents=True, exist_ok=True)
    sp = OUT / "storyboard.txt"
    sp.write_text(b.script())
    print(f"script: {sp}  ({(b.t - v0) / 1000:.1f} s of video)")
    # a project saved by an earlier render would load instead of the demo song: start from a clean FM-1
    (OUT / "settings.bin").unlink(missing_ok=True)
    r = subprocess.run([str(ROOT / "build/video/lantern-video"), str(sp), str(OUT)], capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr[-2000:])
    (OUT / "render.log").write_text(r.stderr)
    vid_v = vid.with_name(vid.stem + "_v.mp4")      # the renderer writes the 9:16 cut beside it
    for src, final in ((vid, OUT / "lantern-demo.mp4"), (vid_v, OUT / "lantern-demo-vertical.mp4")):
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(src), "-i", str(OUT / "demo_audio.wav"),
                        "-af", "afade=t=in:st=0:d=4:curve=squ",   # ease the song in: it starts mid-hook
                        "-c:v", "copy", "-c:a", "aac", "-b:a", "256k", "-shortest", "-movflags", "+faststart",
                        str(final)], check=True)
        src.unlink()
    final = OUT / "lantern-demo.mp4"
    print(f"video: {final}")
    print(r.stderr[-1500:])


if __name__ == "__main__":
    main()
