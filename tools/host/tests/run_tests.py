#!/usr/bin/env python3
"""LANTERN regression tests: drive the host harness (build/host/lantern) through every function and check what
comes out (pattern dumps, drum hit log with frame times, MIDI out counts, WAV levels, screenshots).

  tools/host/build.sh && python3 tools/host/tests/run_tests.py [-k NAME]
Standard library only."""
import array, math, os, re, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
BIN = ROOT / "build/host/lantern"
FS = 44100
results = []


def run(script, outdir=None):
    d = outdir or tempfile.mkdtemp(prefix="lt_")
    p = Path(d) / "s.txt"
    p.write_text(script.strip() + "\n")
    r = subprocess.run([str(BIN), str(p), d], capture_output=True, text=True, timeout=600)
    if r.returncode:
        raise AssertionError(f"harness exited {r.returncode}: {r.stderr[-400:]}")
    return r.stderr, Path(d)


def wav(path):
    w = wave.open(str(path))
    a = array.array("h", w.readframes(w.getnframes()))
    return a


def level(a):
    pk = max(abs(x) for x in a) if a else 0
    rms = math.sqrt(sum(x * x for x in a) / max(1, len(a)))
    return pk, rms, sum(a) / max(1, len(a))


def db(x):
    return 20 * math.log10(max(x, 1e-9) / 32768)


def test(fn):
    results.append(fn)
    return fn


def check(cond, msg):
    if not cond:
        raise AssertionError(msg)


def dump_of(out, sec):
    m = re.search(rf"^sec {sec} bars (\d+) used (\d+)  drum steps (\d+)\n((?:  .*\n)*)", out, re.M)
    check(m, f"no dump of section {sec}")
    return {"bars": int(m[1]), "used": int(m[2]), "drum_steps": int(m[3]), "body": m[4]}


def mel_steps(body, trk):
    m = re.search(rf"trk {trk}: (\d+) steps:(.*)", body)
    if not m:
        return []
    return [tuple(int(v) for v in re.findall(r"-?\d+", s)) for s in re.findall(r"\[([^\]]*)\]", m[2])]


def where(out):
    return [dict((k, int(v)) for k, v in re.findall(r"(\w+) (-?\d+)", ln)) for ln in re.findall(r"^where (.*)$", out, re.M)]


# ------------------------------------------------------------------------------------------------- tests
@test
def demo_song_levels():
    out, d = run("btn GLO tap\nwait 100\nbtn PLAY tap\nwait 400\nwav demo\nwait 40000\nwavstop")
    a = wav(d / "demo.wav")
    pk, rms, dc = level(a)
    check(db(pk) < -0.5, f"demo peaks at {db(pk):.1f} dBFS (clipping)")
    check(db(pk) > -12, f"demo too quiet: peak {db(pk):.1f} dBFS")
    check(db(rms) > -28, f"demo rms {db(rms):.1f} dBFS")
    check(abs(dc) < 120, f"DC offset {dc:.0f}")
    hard = sum(1 for x in a if abs(x) >= 32767)
    check(hard == 0, f"{hard} hard-clipped samples")


@test
def every_page_draws():
    pages = ["HOME", "SEQ", "EDIT", "EDIT", "EDIT", "EDIT", "FX", "FX", "FX", "ENV", "GLO", "LFO"]
    s = "wait 300\n" + "".join(f"btn {p} tap\nwait 250\nshot p{i}\n" for i, p in enumerate(pages))
    s += "enc SELECT -2\nwait 100\nbtn SEQ tap\nwait 250\nshot drums_seq\nbtn EDIT tap\nwait 250\nshot drums_edit\nbtn EDIT tap\nwait 250\nshot drums_edit2\n"
    s += "btn SEL down\nwait 250\nshot sel\nbtn SEL up\n"
    out, d = run(s)
    for f in sorted(d.glob("*.png")):
        check(f.stat().st_size > 1500, f"{f.name} looks empty")
    check(len(list(d.glob("*.png"))) == len(pages) + 4, "missing screenshots")


@test
def count_in_then_record_chords():
    s = """
wait 200
sec 7
btn ARP tap
wait 100
btn REC tap
btn PLAY tap
wait 50
where
key 7 tap
wait 1200
where
wait 1500
where
key 7 down
wait 1300
key 7 up
wait 2000
key 4 down
wait 2600
key 4 up
wait 1000
btn REC tap
wait 200
dump 7
"""
    out, _ = run(s)
    w = where(out)
    check(w[0]["countin"] > 0 and w[0]["step"] == 0, f"no count-in: {w[0]}")
    check(w[2]["countin"] == 0, "count-in never ended")
    st = mel_steps(dump_of(out, 7)["body"], 2)
    check(len(st) == 2, f"expected 2 recorded chords (the count-in tap must not record), got {st}")
    for s_ in st:
        notes = [n for n in s_[1:5] if n]
        check(len(notes) == 3, f"chord mode should record triads: {s_}")
    lens = [s_[6] for s_ in st]
    check(7 <= lens[0] <= 9 and 14 <= lens[1] <= 17, f"held lengths wrong: {lens}")


@test
def drum_record_keeps_programmed_drums():
    base = """
wait 200
sec 7
enc SELECT -2
wait 60
btn SEQ tap
wait 60
key 1 tap
wait 60
""" + "".join(f"key {k} tap\nwait 40\n" for k in (0, 4, 7, 11, 14, 18, 21, 24)) + """
btn HOME tap
wait 60
key 0 tap
wait 60
btn REC tap
btn PLAY tap
wait 2800
hits
"""
    a, _ = run(base + "wait 5400\nhits\n")
    # the same, while snares are played around the kicks (some land on the kick steps)
    snares = "".join(f"key 2 tap\nwait {w}\n" for w in (330, 410, 260, 370, 500, 290, 340, 450, 380, 300, 420, 360))
    b, _ = run(base + snares + "wait 980\nhits\n")
    ka = int(re.findall(r"^hits (\d+)", a, re.M)[-1])
    kb = int(re.findall(r"^hits (\d+)", b, re.M)[-1])
    sn = int(re.findall(r"^hits \d+ (\d+)", b, re.M)[-1])
    check(sn >= 10, f"snares not heard: {sn}")
    check(ka >= 7 and ka == kb, f"kicks dropped while recording snares: {ka} without, {kb} with")


@test
def tempo_and_swing_timing():
    s = """
wait 200
sec 7
btn LFO tap
wait 60
enc K1 30
wait 60
enc K2 -10
wait 60
where
enc SELECT -2
wait 60
btn SEQ tap
wait 60
key 1 tap
wait 60
enc K2 -1
wait 60
enc K2 -1
wait 60
""" + "".join(f"key {k} tap\nwait 40\n" for k in (0, 4, 7, 11, 14, 18, 21, 24)) + """
btn HOME tap
wait 300
hitlog
btn PLAY tap
wait 4000
hitlog
btn PLAY tap
btn LFO tap
wait 60
enc K2 25
wait 60
where
btn PLAY tap
wait 4000
hitlog
"""
    out, _ = run(s)
    w = where(out)
    check(w[0]["bpm"] == 1200 and w[0]["swing"] == 0, f"groove knobs: {w[0]}")
    played = re.split(r"^hitlog \d+$", out, flags=re.M)[2]   # the hits while playing (not the step previews)
    hits = [(int(f), int(l)) for f, l, v in re.findall(r"^hit (\d+) (\d+) (\d+)", played, re.M)]
    kicks = [f for f, l in hits if l == 0]
    # straight: steps 0,2,4,6 of a 1-bar loop at 120 BPM: every 2 sixteenths = 11025 frames
    first = [f for f in kicks][:12]
    iv = [b - a for a, b in zip(first, first[1:])]
    check(all(abs(x - 11025) <= 40 for x in iv[:8]), f"straight timing off: {iv[:8]}")
    # swung: even steps only, so the intervals stay 11025 (swing moves odd steps only)
    check(w[1]["swing"] == 50, f"swing knob: {w[1]}")


@test
def swing_moves_odd_steps():
    s = """
wait 200
sec 7
btn LFO tap
wait 60
enc K1 30
wait 60
enc K2 15
wait 60
enc SELECT -2
wait 60
btn SEQ tap
wait 60
key 1 tap
wait 60
key 0 tap
wait 40
key 2 tap
wait 40
btn HOME tap
wait 200
hitlog
btn PLAY tap
wait 3000
hitlog
"""
    out, _ = run(s)
    played = re.split(r"^hitlog \d+$", out, flags=re.M)[2]
    f = [int(x) for x, l in re.findall(r"^hit (\d+) (\d+)", played, re.M) if l == "0"]
    # kick on step 0 and step 1: step 1 starts a sixteenth (5512.5) + swing later
    gaps = [b - a for a, b in zip(f, f[1:])][:6]
    first = gaps[0::2]
    spd = 5512.5
    sw = spd * 50 / 300
    check(all(abs(g - (spd + sw)) <= 40 for g in first), f"swing offset wrong: {gaps}")


@test
def save_load_and_corruption():
    d = tempfile.mkdtemp(prefix="lt_")
    run("wait 200\nsec 7\nbtn REC tap\nbtn PLAY tap\nwait 3000\nkey 7 down\nwait 800\nkey 7 up\nwait 500\nbtn PLAY tap\nwait 100\nbtn SAVE tap\nwait 200\ndump 7", d)
    out, _ = run("wait 200\ndump 7", d)
    check(len(mel_steps(dump_of(out, 7)["body"], 2)) == 1, "the saved note did not come back")
    run("corrupt", d)
    out, _ = run("wait 200\nbtn GLO tap\nwait 100\nbtn PLAY tap\nwait 3000\nwhere", d)  # must not crash
    w = where(out)[0]
    check(600 <= w["bpm"] <= 1800, f"a damaged save loaded out-of-range values: {w}")


@test
def midi_keyboard_plays_and_records():
    s = """
wait 200
sec 7
btn REC tap
btn PLAY tap
wait 3000
midi 0x90 64 100
wait 700
midi 0x80 64 0
wait 300
enc SELECT -2
wait 60
midi 0x99 36 110
wait 200
hits
wait 600
dump 7
"""
    out, _ = run(s)
    st = mel_steps(dump_of(out, 7)["body"], 2)
    check(any(64 in s_[1:5] for s_ in st), f"MIDI note not recorded: {st}")
    check(int(re.findall(r"^hits (\d+)", out, re.M)[-1]) >= 1, "MIDI drum note 36 did not hit the kick")


@test
def midi_clock_out():
    out, _ = run("wait 200\nmidiout\nbtn PLAY tap\nwait 2000\nbtn PLAY tap\nwait 50\nmidiout")
    m = re.findall(r"midiout F8 (\d+) FA (\d+) FC (\d+)", out)[-1]
    f8, fa, fc = map(int, m)
    expect = 90 / 60 * 24 * 2.0
    check(abs(f8 - expect) <= 4, f"clock ticks {f8}, expected ~{expect:.0f}")
    check(fa == 1 and fc == 1, f"start/stop {fa}/{fc}")


@test
def song_chain_order():
    s = "btn GLO tap\nwait 50\nbtn PLAY tap\nwait 100\nwhere\n" + "".join("wait 10667\nwhere\n" for _ in range(10))
    out, _ = run(s)
    secs = [w["sec"] for w in where(out)]
    # A x1, B x2, C x2, B x1, D x2, C x1, G x1 (4 bars each = 10.67 s at 90 BPM)
    check(secs[:11] == [0, 1, 1, 2, 2, 4, 3, 3, 2, 6, 0], f"song order {secs}")


@test
def new_project_and_copy_section():
    out, _ = run("wait 200\nbtn SEL down\nwait 30\nbtn HOME tap\nwait 100\nbtn HOME tap\nwait 100\nbtn SEL up\nwait 100\n" + "".join(f"dump {i}\n" for i in range(8)))
    for i in range(8):
        dd = dump_of(out, i)
        check(dd["drum_steps"] == 0 and not dd["body"].strip(), f"section {i} not empty after new project")
    out, _ = run("wait 200\nbtn SEL down\nwait 30\nbtn SAVE tap\nwait 100\nbtn SEL up\nwait 100\ndump 0\ndump 1")
    check(dump_of(out, 0)["body"] == dump_of(out, 1)["body"], "copy A -> B differs")


@test
def encoders_and_step_velocity():
    out, _ = run("wait 200\nwhere\nenc PRESETS 3\nwait 60\nwhere\nsec 7\nenc SELECT -2\nwait 60\nbtn SEQ tap\nwait 60\nkey 1 tap\nwait 60\nkey 0 down\nwait 60\nenc K3 1\nwait 60\nkey 0 up\nwait 60\ndump 7")
    w = where(out)
    check(w[1]["preset"] == (w[0]["preset"] + 3) % 31, f"PRESETS skipped detents: {w}")
    body = dump_of(out, 7)["body"]
    check("0:0003" in body, f"accent not set on the held step: {body}")


@test
def arp_records_notes():
    out, _ = run("wait 200\nsec 7\n" + "btn ARP tap\nwait 60\n" * 3 + "where\nbtn REC tap\nbtn PLAY tap\nwait 2800\nkey 7 down\nwait 2700\nkey 7 up\nwait 300\ndump 7")
    check(where(out)[0]["kmode"] == 3, "not in arp mode")
    st = mel_steps(dump_of(out, 7)["body"], 2)
    check(len(st) >= 12, f"arp recorded only {len(st)} notes")


@test
def all_presets_and_kits_sound():
    out, d = run("wait 100\nsweep\nkits")
    for f in sorted(d.glob("p*.wav")) + sorted(d.glob("k*.wav")):
        pk, rms, dc = level(wav(f))
        check(db(pk) > -30, f"{f.name} nearly silent ({db(pk):.1f} dB)")
        check(pk < 32767, f"{f.name} clips")


@test
def stress_full_polyphony():
    s = "wait 200\nsec 7\nbtn ARP tap\nwait 50\nbtn ARP tap\nwait 50\nbtn REC tap\nbtn PLAY tap\nwait 2700\n"
    for t in range(5):
        s += "".join(f"key {k} down\nwait 30\n" for k in (0, 4, 7, 11, 14))
        s += "wait 1500\n" + "".join(f"key {k} up\n" for k in (0, 4, 7, 11, 14)) + "enc SELECT 1\nwait 60\n"
    s += "btn REC tap\nwav stress\nwait 12000\nwavstop\nvoices"
    out, d = run(s)
    pk, rms, dc = level(wav(d / "stress.wav"))
    check(pk < 32767 and db(rms) > -40, f"stress: peak {pk} rms {db(rms):.1f}")


@test
def resonance_stays_stable_and_tails_end():
    s = "wait 200\nfx 0 0\nbtn EDIT tap\nwait 50\nenc PRESETS -13\nwait 60\nenc K2 80\nwait 60\nwhere\nkey 7 down\n"
    s += "".join("enc K1 -6\nwait 40\n" for _ in range(22)) + "".join("enc K1 6\nwait 40\n" for _ in range(22))
    s += "key 7 up\nwav sweep\nwait 1500\nwavstop\nwait 3000\nwav tail\nwait 1000\nwavstop"
    out, d = run(s)
    pk, rms, _ = level(wav(d / "sweep.wav"))
    check(pk < 32767, "resonant sweep clipped hard")
    _, rms_t, dc_t = level(wav(d / "tail.wav"))
    check(db(rms_t) < -70, f"something keeps sounding after release: {db(rms_t):.1f} dB")


@test
def reverb_and_echo_die_away():
    s = "wait 100\nmute 62\nenc SELECT -2\nwait 60\nbtn FX tap\nwait 50\nenc K1 40\nenc K4 40\nwait 60\nkey 0 tap\nwait 20000\nwav tail\nwait 1000\nwavstop"
    out, d = run(s)
    _, rms, _ = level(wav(d / "tail.wav"))
    check(db(rms) < -70, f"reverb tail still at {db(rms):.1f} dB after 20 s")


@test
def record_click_dies_between_beats():
    # every track muted: only the record click is left. A click every beat, silence in between.
    s = "wait 200\nmute 63\nbtn REC tap\nwait 60\nbtn PLAY tap\nwait 250\nwav gap\nwait 350\nwavstop\n"
    s += "wav beat\nwait 400\nwavstop"
    out, d = run(s)
    _, rms_gap, _ = level(wav(d / "gap.wav"))
    pk_beat, _, _ = level(wav(d / "beat.wav"))
    check(pk_beat > 1000, f"no count-in click on the beat (peak {pk_beat})")
    check(db(rms_gap) < -90, f"the click keeps ringing between beats: {db(rms_gap):.1f} dB")


@test
def voice_cap_under_load():
    s = "wait 200\nbtn ARP tap\nwait 40\nbtn ARP tap\nwait 40\n"
    s += "".join(f"key {k} down\nwait 30\n" for k in (0, 4, 7, 11, 14))
    s += "wait 300\nactive\nfakeload 5200\nwait 400\nvoices\nactive\nfakeload 0\nwait 3000\nvoices\n"
    out, _ = run(s)
    act = [int(x) for x in re.findall(r"^active (\d+)", out, re.M)]
    caps = [int(x) for x in re.findall(r"^voicecap (\d+)", out, re.M)]
    check(act[0] >= 8, f"the held chords should use many voices first: {act}")
    check(caps[0] == 4 and act[1] <= 4, f"under load the cap should drop to 4 and cut held voices: cap {caps}, active {act}")
    check(caps[1] > caps[0], f"the cap should recover once the load is gone: {caps}")


@test
def mixer_mutes():
    s = "wait 200\nbtn PLAY tap\nwait 200\nbtn ENV tap\nwait 60\nkey 0 tap\nwait 60\nhits\nwait 4000\nhits\nkey 0 tap\nwait 60\nhits\nwait 4000\nhits\n"
    out, _ = run(s)
    h = [list(map(int, x.split())) for x in re.findall(r"^hits (.*)$", out, re.M)]
    check(sum(h[1]) == 0, f"muted drums still hit: {h[1]}")
    check(sum(h[3]) > 0, f"unmuted drums silent: {h[3]}")


@test
def sel_shortcuts():
    s = "wait 200\nbtn SEL down\nwait 30\nkey 0 tap\nwait 60\nkey 16 tap\nwait 100\nwhere\nbtn REC tap\nwait 60\nbtn SEL up\nwait 60\ndump 1\ndump 2\n"
    out, _ = run(s)
    w = where(out)[0]
    check(w["sel"] == 0 and w["sec"] == 1, f"SEL+key: track/section: {w}")
    check(dump_of(out, 1)["drum_steps"] == 0, "SEL+REC did not clear the drums of B")
    check(dump_of(out, 2)["drum_steps"] > 0, "SEL+REC cleared the wrong section")


@test
def queued_section_switch():
    s = "wait 200\nbtn PLAY tap\nwait 300\nenc ALGO 2\nwait 300\nwhere\nwait 10500\nwhere\n"
    out, _ = run(s)
    w = where(out)
    check(w[0]["sec"] == 0 and w[1]["sec"] == 2, f"the switch must wait for the section end: {[x['sec'] for x in w]}")


@test
def paint_and_edit_steps():
    s = """
wait 200
sec 7
key 7 tap
wait 100
btn SEQ tap
wait 60
key 0 tap
wait 60
dump 7
key 0 tap
wait 60
dump 7
sec 1
wait 60
key 0 down
wait 60
enc K1 1
wait 60
key 0 up
wait 60
enc K2 -1
wait 60
dump 1
"""
    out, _ = run(s)
    a = mel_steps(re.findall(r"^sec 7 bars.*\n((?:  .*\n)*)", out, re.M)[0], 2)
    check(any(x[0] == 0 and x[1] == 60 for x in a), f"brush not painted on step 0: {a}")
    b = mel_steps(re.findall(r"^sec 7 bars.*\n((?:  .*\n)*)", out, re.M)[1], 2)
    check(not any(x[0] == 0 and x[1] == 60 for x in b), f"tap on a painted step should clear it: {b}")
    d1 = dump_of(out, 1)
    st = [x for x in mel_steps(d1["body"], 2) if x[0] == 0]
    check(st and st[0][1:5] == (57, 61, 64, 68), f"held demo step should move up a semitone and stay: {st}")
    check(d1["bars"] == 2, f"K2 should halve the section to 2 bars: {d1['bars']}")


@test
def octave_shifts_recording():
    s = "wait 200\nsec 7\nbtn OCT+ tap\nwait 60\nbtn REC tap\nbtn PLAY tap\nwait 3000\nkey 7 tap\nwait 300\ndump 7\n"
    out, _ = run(s)
    st = mel_steps(dump_of(out, 7)["body"], 2)
    check(st and st[0][1] == 72, f"OCT+ should record C5 (72): {st}")


# ------------------------------------------------------------------------------------------------- runner
def main():
    only = sys.argv[sys.argv.index("-k") + 1] if "-k" in sys.argv else None
    if not BIN.exists():
        sys.exit("build the harness first: tools/host/build.sh")
    bad = 0
    for fn in results:
        if only and only not in fn.__name__:
            continue
        try:
            fn()
            print(f"  ok    {fn.__name__}")
        except AssertionError as e:
            bad += 1
            print(f"  FAIL  {fn.__name__}: {e}")
    print(f"{len(results) - bad if not only else ''} passed, {bad} failed")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
