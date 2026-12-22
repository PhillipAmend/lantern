/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN: a cozy-cyberpunk groovebox for the M-VAVE FM-1.
 * Shared types and state. Two threads touch this:
 *   audio()  (the I2S interrupt): transport, sequencer, live playing + recording, voices, effects
 *   loop()   (the main loop):     screen and editing
 * The audio thread owns everything that sounds; loop() only writes parameters and pattern bytes,
 * single words at a time, so no locks are needed. */
#pragma once
#include <stdint.h>
#include "fm1.h"

#ifndef LT_HOST
void *memset(void *d, int c, unsigned n);
void *memcpy(void *d, const void *s, unsigned n);
#else
#include <string.h>
#endif

#ifndef CLAMP
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#endif

/* ------------------------------------------------------------------ sizes */
#define NTRK 6         /* track 0 = drums, 1..5 = instruments */
#define NMEL 5
#define NSEC 8         /* sections A..H */
#define NSTEP 64       /* 4 bars of 16ths */
#define NCHAIN 16      /* song entries */
#define NVOICE 14      /* instrument voices (shared by the 5 instrument tracks) */
#define NDRUM 8        /* drum lanes */
#define SUB 32         /* control-rate sub-block, frames */
#define KS_LEN 1024    /* pluck delay line per voice */

/* ------------------------------------------------------------------ steps */
typedef struct {
  uint8_t note[4];     /* MIDI notes, 0 = none */
  uint8_t vel;         /* 1..127 */
  uint8_t len;         /* gate in steps, 1..64; 0 = empty step */
} mstep_t;

/* drum step: 2 bits per lane: 0 off, 1 ghost, 2 hit, 3 accent */
typedef uint16_t dstep_t;
#define DGET(s, l) (((s) >> ((l) * 2)) & 3u)
#define DSET(s, l, v) ((dstep_t)(((s) & ~(3u << ((l) * 2))) | ((uint32_t)(v) << ((l) * 2))))

typedef struct {
  uint8_t bars;            /* 1, 2 or 4 */
  uint8_t used;            /* 1 once anything was written (for the song / UI) */
  dstep_t drum[NSTEP];
  mstep_t mel[NMEL][NSTEP];
} section_t;

typedef struct {
  uint8_t sec;   /* 0..7 */
  uint8_t reps;  /* 1..8 */
} chain_t;

/* ------------------------------------------------------------------ sounds */
enum { ENG_VA, ENG_FM, ENG_KS };
enum { W_SAW, W_SQR, W_TRI, W_SIN, W_PUL, W_NOISE };
enum { F_LP, F_BP, F_HP };
enum { CAT_KEYS, CAT_PAD, CAT_LEAD, CAT_BASS, CAT_STR, CAT_PLUCK, CAT_BELL, NCAT };

typedef struct {
  char name[12];
  uint8_t cat, eng;
  /* VA */
  uint8_t w1, w2;          /* W_* */
  int8_t semi2;            /* osc2 transpose, semitones */
  uint8_t detune;          /* osc2 detune, 1/256 semitone steps (0..127) */
  uint8_t mix;             /* osc2 level 0..127 (osc1 = 127 - mix/2) */
  uint8_t sub;             /* sub sine one octave down 0..127 */
  uint8_t noise;           /* 0..127 */
  uint8_t pw;              /* pulse width 0..127 (64 = square) */
  /* FM (2-op + feedback), and KS uses ratio/index slots for excitation */
  uint8_t ratio;           /* modulator ratio x4 (4 = 1:1) */
  uint8_t index;           /* modulation depth 0..127 */
  uint8_t idecay;          /* index envelope decay time 0..127 */
  uint8_t fb;              /* feedback 0..127 */
  /* filter */
  uint8_t ftype;           /* F_* */
  uint8_t cutoff;          /* semitone note 0..127 */
  uint8_t reso;            /* 0..127 */
  int8_t fenv;             /* env amount, semitones (-64..63) */
  uint8_t ktrack;          /* 0..127 = 0..100 % */
  uint8_t drive;           /* 0..127 */
  /* envelopes: amp, filter (time params 0..127, sustain 0..127) */
  uint8_t aa, ad, as, ar;
  uint8_t fa, fd, fs, fr;
  /* motion */
  uint8_t lrate;           /* lfo rate 0..127 */
  uint8_t vib;             /* pitch lfo depth (cents/2) */
  uint8_t wob;             /* cutoff lfo depth (semitones/4) */
  uint8_t trem;            /* amp lfo depth */
  uint8_t vdelay;          /* vibrato fade-in time */
  uint8_t glide;           /* 0 = off, else time */
  uint8_t mono;            /* 1 = mono/legato */
  uint8_t level;           /* 0..127 */
  /* sends defaults */
  uint8_t chorus, space, echo;
} patch_t;

/* ------------------------------------------------------------------ drums */
enum { DM_KICK, DM_SNARE, DM_CLAP, DM_HAT, DM_TOM, DM_RIM, DM_BELL, DM_SHAKE, DM_ZAP };
typedef struct {
  uint8_t model;           /* DM_* */
  uint8_t tune;            /* 0..127 (64 = model default) */
  uint8_t decay;           /* 0..127 */
  uint8_t tone;            /* 0..127 */
  uint8_t snap;            /* model-specific: click / snappy / spread */
  uint8_t level;           /* 0..127 */
  int8_t pan;              /* -32..32 */
} dvoice_t;

typedef struct {
  char name[12];
  dvoice_t v[NDRUM];
  uint8_t crush;           /* 0 = clean .. 127 = 6-bit + rate reduction */
  uint8_t drive;           /* drum bus saturation */
  uint8_t space;           /* reverb send */
} kit_t;

/* ------------------------------------------------------------------ project */
typedef struct {
  uint8_t preset;          /* index in the library (kit index for track 0) */
  uint8_t vol;             /* 0..127 */
  int8_t pan;              /* -32..32 */
  uint8_t space, echo;     /* reverb / delay sends 0..127 */
  uint8_t duck;            /* sidechain from the kick 0..127 */
  uint8_t mute;
  int8_t tone;             /* macro: cutoff offset -64..63 */
  int8_t decay;            /* macro: envelope scale -64..63 */
} track_t;

typedef struct {
  uint8_t size, damp, predelay, rlevel;   /* reverb */
  uint8_t dtime, dfb, dtone, dlevel;      /* delay: dtime = sync index */
  uint8_t drive, glue, pump, width;       /* master */
} fxset_t;

typedef struct {
  uint32_t magic;
  uint16_t version, _r;
  uint16_t bpm10;          /* BPM x 10 */
  uint8_t swing;           /* 0..100 */
  uint8_t key;             /* 0 = C .. 11 = B */
  uint8_t scale;
  uint8_t chain_len;
  track_t trk[NTRK];
  patch_t pat[NMEL];       /* each instrument track's own copy of its sound (edits live here) */
  kit_t kit;               /* the drum track's own kit copy */
  fxset_t fx;
  chain_t chain[NCHAIN];
  section_t sec[NSEC];
} project_t;

extern project_t P;

/* ------------------------------------------------------------------ live state (audio thread mostly) */
enum { KM_NOTE, KM_TRIAD, KM_SEVEN, KM_ARP, NKM };
typedef struct {
  volatile uint8_t playing, rec, song_mode;
  volatile uint8_t cur_sec, next_sec;      /* next_sec != cur_sec: queued for the section's end */
  volatile uint8_t chain_pos, chain_rep;
  volatile uint8_t step;                   /* 0..63, the step now playing */
  volatile uint8_t sel;                    /* selected track */
  volatile uint8_t kmode;                  /* KM_* for instrument tracks */
  volatile int8_t oct;                     /* keyboard octave -3..3 */
  volatile uint8_t keys_live;              /* 1: audio() plays the keys (play pages); 0: the UI owns them */
  volatile uint8_t drum_lane;              /* step-edit lane on the drum track */
  volatile uint8_t act[NTRK];              /* activity 0..255 per track, decays in loop() (lanterns) */
  volatile uint8_t beat_pulse;             /* bumps on every beat */
  volatile uint32_t frames;                /* audio frames since boot */
  volatile uint32_t load_us, load_peak;    /* audio() cost per block */
  volatile int16_t meter_l, meter_r;
  volatile uint8_t brush_n;                /* step-edit brush: the last notes played */
  volatile uint8_t brush[4];
  volatile uint8_t brush_vel;
  volatile uint8_t pump_env;               /* kick sidechain envelope (for the scene) */
  volatile uint8_t countin;
  volatile uint8_t hush, hush_blocks;      /* silence the output (flash writes stall the chip: no buzz) */                /* steps of count-in left before recording starts */
} live_t;
extern live_t L;
extern volatile uint8_t lt_ready; /* setup() is done: audio() may touch the engines */

/* ------------------------------------------------------------------ library */
extern const patch_t LIB[];
extern const int LIB_N;
extern const kit_t KITS[];
extern const int KITS_N;
extern const char *const CAT_NAMES[NCAT];
extern const char *const SEC_NAMES[NSEC];
extern const char *const NOTE_NAMES[12];
#define NSCALE 8
extern const char *const SCALE_NAMES[NSCALE];
extern const uint8_t SCALES[NSCALE][7];

/* ------------------------------------------------------------------ engine API (audio thread) */
void synth_init(void);
void synth_note_on(int trk, int note, int vel);
void synth_note_off(int trk, int note);
void synth_all_off(int trk);
void synth_render(int32_t *dry, int32_t *rev, int32_t *dly, int32_t *cho, uint32_t n, const int32_t *trk_gain_q15);
void synth_patch_changed(int trk);

void drums_init(void);
void drums_hit(int lane, int vel);
void drums_render(int32_t *dry, int32_t *rev, int32_t *dly, uint32_t n, int32_t gain_q15);
extern volatile uint16_t kick_trig;     /* bumps on each kick (sidechain) */

void fx_init(void);
void fx_process(int32_t *out, int32_t *dry, int32_t *rev, int32_t *dly, int32_t *cho, uint32_t n);

void seq_init(void);
void seq_block(uint32_t n);               /* advance the transport by n frames, fire events */
void seq_start(void);
void seq_stop(void);
void seq_live_keys(void);                  /* poll the keys from audio() */
void seq_clear_track(int sec, int trk);
void seq_copy_section(int from, int to);
int seq_chord(int note, int mode, uint8_t out[4]);
void seq_preview(int trk, int note, int vel, int on);
void seq_midi(int note, int vel, int on);   /* a note from a MIDI keyboard: plays and records the selected track */
void project_sanitize(void);

void demo_load(void);
int store_save(void);
int store_load(void);
void project_reset(void);
void track_set_preset(int trk, int preset);

/* ------------------------------------------------------------------ UI */
void ui_init(void);
void ui_loop(void);
