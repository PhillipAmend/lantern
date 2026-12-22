/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN factory sounds and drum kits: numbers into the engines of synth.c and drums.c.
 * Times are envelope indices (0 = 0.6 ms .. 60 = 90 ms .. 80 = 0.5 s .. 100 = 2.5 s .. 127 = 24 s). */
#include "lt.h"

#define VA(nm, c) .name = nm, .cat = c, .eng = ENG_VA
#define FM(nm, c) .name = nm, .cat = c, .eng = ENG_FM
#define KS(nm, c) .name = nm, .cat = c, .eng = ENG_KS

const patch_t LIB[] = {
    /* ---- keys */
    {FM("TINE EP", CAT_KEYS), .ratio = 4, .index = 58, .semi2 = 14, .mix = 50, .idecay = 64, .fb = 12, .cutoff = 120, .reso = 10, .ktrack = 64, .aa = 2, .ad = 92, .as = 38, .ar = 64, .lrate = 80, .trem = 20, .level = 110, .chorus = 50, .space = 40, .echo = 22},
    {FM("DUSTY EP", CAT_KEYS), .ratio = 4, .index = 78, .semi2 = 11, .mix = 30, .idecay = 56, .fb = 34, .drive = 34, .cutoff = 106, .reso = 22, .ktrack = 64, .aa = 1, .ad = 86, .as = 30, .ar = 56, .lrate = 86, .trem = 30, .level = 104, .chorus = 34, .space = 46, .echo = 20},
    {VA("FELT KEYS", CAT_KEYS), .w1 = W_TRI, .w2 = W_SIN, .semi2 = 12, .mix = 34, .cutoff = 80, .reso = 10, .fenv = 20, .fd = 62, .ktrack = 90, .aa = 3, .ad = 88, .as = 0, .ar = 66, .level = 114, .chorus = 24, .space = 56, .echo = 16},
    {KS("OLD PIANO", CAT_KEYS), .cutoff = 110, .mix = 64, .fb = 112, .ftype = F_LP, .reso = 6, .aa = 0, .ad = 94, .as = 0, .ar = 70, .level = 118, .chorus = 30, .space = 50, .echo = 10},
    {VA("ORGAN 9", CAT_KEYS), .w1 = W_SIN, .w2 = W_SIN, .semi2 = 12, .mix = 90, .sub = 70, .drive = 22, .cutoff = 127, .aa = 4, .ad = 60, .as = 127, .ar = 40, .lrate = 98, .vib = 8, .trem = 10, .level = 96, .chorus = 64, .space = 40, .echo = 10},
    /* ---- pads */
    {VA("NEON HAZE", CAT_PAD), .w1 = W_SAW, .w2 = W_SAW, .detune = 14, .mix = 110, .cutoff = 74, .reso = 30, .fenv = 14, .fa = 94, .fd = 100, .fs = 60, .fr = 100, .ktrack = 40, .aa = 88, .ad = 100, .as = 110, .ar = 98, .lrate = 40, .wob = 6, .vib = 4, .level = 98, .chorus = 110, .space = 92, .echo = 30},
    {VA("RAIN GLASS", CAT_PAD), .w1 = W_TRI, .w2 = W_PUL, .pw = 30, .semi2 = 12, .detune = 10, .mix = 80, .cutoff = 96, .reso = 50, .ktrack = 50, .aa = 92, .ad = 100, .as = 100, .ar = 104, .lrate = 30, .wob = 12, .level = 102, .chorus = 92, .space = 112, .echo = 60},
    {VA("WARM ANALOG", CAT_PAD), .w1 = W_SAW, .w2 = W_SQR, .detune = 9, .mix = 70, .sub = 40, .cutoff = 70, .reso = 20, .fenv = 10, .fa = 80, .fd = 90, .fs = 80, .fr = 90, .aa = 80, .ad = 90, .as = 120, .ar = 92, .lrate = 50, .wob = 3, .level = 100, .chorus = 80, .space = 72, .echo = 20},
    {VA("CHOIR MIST", CAT_PAD), .w1 = W_SAW, .w2 = W_SAW, .detune = 22, .mix = 110, .noise = 10, .ftype = F_BP, .cutoff = 86, .reso = 70, .ktrack = 30, .aa = 90, .ad = 100, .as = 120, .ar = 100, .lrate = 70, .vib = 10, .vdelay = 80, .wob = 4, .level = 112, .chorus = 120, .space = 112, .echo = 30},
    /* ---- strings */
    {VA("STRINGS", CAT_STR), .w1 = W_SAW, .w2 = W_SAW, .detune = 12, .mix = 100, .cutoff = 90, .reso = 6, .ktrack = 80, .fenv = 6, .fa = 70, .fd = 90, .fs = 100, .fr = 84, .aa = 76, .ad = 90, .as = 115, .ar = 84, .lrate = 82, .vib = 14, .vdelay = 86, .level = 100, .chorus = 100, .space = 76, .echo = 16},
    {VA("CELLO LOW", CAT_STR), .w1 = W_SAW, .w2 = W_PUL, .pw = 50, .detune = 6, .mix = 60, .cutoff = 74, .reso = 16, .ktrack = 60, .aa = 70, .ad = 90, .as = 120, .ar = 76, .lrate = 80, .vib = 16, .vdelay = 80, .level = 108, .chorus = 40, .space = 60, .echo = 10},
    {KS("PIZZ", CAT_STR), .cutoff = 90, .mix = 34, .fb = 70, .ftype = F_LP, .reso = 0, .aa = 0, .ad = 78, .as = 0, .ar = 50, .level = 127, .chorus = 20, .space = 54, .echo = 20},
    /* ---- leads */
    {VA("NEON LEAD", CAT_LEAD), .w1 = W_SAW, .w2 = W_SQR, .detune = 10, .mix = 70, .cutoff = 98, .reso = 40, .fenv = 20, .fd = 70, .fs = 60, .fr = 70, .ktrack = 64, .drive = 26, .aa = 6, .ad = 80, .as = 110, .ar = 64, .lrate = 88, .vib = 16, .vdelay = 70, .glide = 45, .mono = 1, .level = 127, .chorus = 20, .space = 42, .echo = 62},
    {VA("CHIP LEAD", CAT_LEAD), .w1 = W_PUL, .w2 = W_PUL, .pw = 16, .semi2 = 12, .mix = 22, .cutoff = 127, .aa = 0, .ad = 60, .as = 100, .ar = 40, .lrate = 92, .vib = 20, .vdelay = 60, .glide = 30, .mono = 1, .level = 127, .space = 30, .echo = 52},
    {VA("SOFT FLUTE", CAT_LEAD), .w1 = W_TRI, .w2 = W_SIN, .semi2 = 12, .mix = 20, .noise = 18, .cutoff = 100, .reso = 20, .ktrack = 100, .aa = 40, .ad = 70, .as = 110, .ar = 60, .lrate = 86, .vib = 18, .vdelay = 76, .glide = 25, .mono = 1, .level = 122, .chorus = 30, .space = 72, .echo = 42},
    {VA("SYNC SCREAM", CAT_LEAD), .w1 = W_SAW, .w2 = W_SAW, .semi2 = 7, .detune = 30, .mix = 80, .cutoff = 104, .reso = 70, .fenv = 30, .fd = 66, .fs = 40, .ktrack = 50, .drive = 70, .aa = 2, .ad = 80, .as = 100, .ar = 60, .lrate = 90, .vib = 12, .vdelay = 60, .glide = 40, .mono = 1, .level = 122, .space = 40, .echo = 54},
    /* ---- basses */
    {VA("SUB 808", CAT_BASS), .w1 = W_SIN, .w2 = W_TRI, .mix = 18, .cutoff = 92, .drive = 50, .aa = 1, .ad = 96, .as = 64, .ar = 66, .glide = 50, .mono = 1, .level = 127},
    {VA("ROUND BASS", CAT_BASS), .w1 = W_SAW, .w2 = W_SQR, .mix = 60, .sub = 80, .cutoff = 62, .reso = 30, .fenv = 28, .fd = 66, .fs = 20, .fr = 60, .ktrack = 50, .drive = 20, .aa = 1, .ad = 80, .as = 90, .ar = 50, .mono = 1, .level = 126},
    {VA("ACID", CAT_BASS), .w1 = W_SAW, .w2 = W_SAW, .mix = 0, .cutoff = 58, .reso = 106, .fenv = 40, .fd = 62, .fs = 0, .fr = 60, .ktrack = 40, .drive = 60, .aa = 0, .ad = 76, .as = 100, .ar = 40, .glide = 40, .mono = 1, .level = 116, .space = 10, .echo = 30},
    {FM("FM BASS", CAT_BASS), .ratio = 4, .index = 70, .idecay = 58, .fb = 40, .cutoff = 100, .ktrack = 30, .aa = 0, .ad = 86, .as = 50, .ar = 50, .mono = 1, .level = 124},
    {KS("PLUCK BASS", CAT_BASS), .cutoff = 70, .mix = 80, .fb = 40, .ftype = F_LP, .reso = 20, .aa = 0, .ad = 90, .as = 0, .ar = 60, .level = 124},
    /* ---- plucks */
    {KS("KOTO", CAT_PLUCK), .cutoff = 106, .mix = 10, .fb = 90, .ftype = F_LP, .aa = 0, .ad = 92, .as = 0, .ar = 80, .level = 127, .space = 62, .echo = 42},
    {KS("HARP", CAT_PLUCK), .cutoff = 98, .mix = 30, .fb = 102, .ftype = F_LP, .aa = 0, .ad = 98, .as = 0, .ar = 90, .level = 127, .chorus = 30, .space = 82, .echo = 30},
    {FM("KALIMBA", CAT_PLUCK), .ratio = 20, .index = 32, .idecay = 46, .cutoff = 124, .aa = 0, .ad = 82, .as = 0, .ar = 70, .level = 122, .space = 70, .echo = 50},
    {KS("NYLON", CAT_PLUCK), .cutoff = 86, .mix = 50, .fb = 76, .ftype = F_LP, .reso = 0, .aa = 0, .ad = 92, .as = 0, .ar = 70, .level = 127, .chorus = 20, .space = 50, .echo = 20},
    {VA("SYNTH PLUCK", CAT_PLUCK), .w1 = W_SAW, .w2 = W_SAW, .detune = 10, .mix = 100, .cutoff = 68, .reso = 50, .fenv = 40, .fd = 56, .fs = 0, .fr = 56, .ktrack = 60, .aa = 0, .ad = 70, .as = 0, .ar = 60, .level = 122, .chorus = 50, .space = 60, .echo = 70},
    /* ---- bells */
    {FM("STAR BELL", CAT_BELL), .ratio = 14, .index = 60, .idecay = 80, .cutoff = 127, .aa = 0, .ad = 104, .as = 0, .ar = 100, .level = 110, .space = 92, .echo = 70},
    {FM("MUSIC BOX", CAT_BELL), .ratio = 16, .index = 36, .idecay = 60, .cutoff = 127, .aa = 0, .ad = 90, .as = 0, .ar = 86, .level = 110, .space = 82, .echo = 40},
    {FM("VIBES", CAT_BELL), .ratio = 16, .index = 20, .idecay = 70, .cutoff = 124, .aa = 0, .ad = 100, .as = 0, .ar = 92, .lrate = 90, .trem = 40, .level = 116, .chorus = 40, .space = 70, .echo = 30},
    {FM("GLASS BELL", CAT_BELL), .ratio = 14, .index = 50, .idecay = 76, .cutoff = 127, .aa = 0, .ad = 100, .as = 0, .ar = 90, .level = 108, .space = 72, .echo = 42},
    {FM("TOY PIANO", CAT_BELL), .ratio = 28, .index = 40, .idecay = 52, .cutoff = 124, .aa = 0, .ad = 72, .as = 0, .ar = 62, .level = 112, .space = 50, .echo = 26},
};
const int LIB_N = sizeof LIB / sizeof LIB[0];

#define DV(m, t, d, tn, sn, l, p) {m, t, d, tn, sn, l, p}
const kit_t KITS[] = {
    {"808 CLASSIC", {DV(DM_KICK, 60, 88, 64, 40, 122, 0), DV(DM_SNARE, 70, 50, 70, 70, 100, 0), DV(DM_CLAP, 64, 60, 64, 0, 96, -6), DV(DM_HAT, 64, 34, 64, 20, 84, 8),
                     DV(DM_HAT, 64, 76, 64, 20, 80, 10), DV(DM_TOM, 52, 74, 64, 20, 96, -12), DV(DM_RIM, 64, 30, 64, 0, 86, 6), DV(DM_BELL, 64, 62, 64, 0, 76, 12)},
     0, 10, 20},
    {"909 PUNCH", {DV(DM_KICK, 72, 70, 100, 100, 122, 0), DV(DM_SNARE, 76, 58, 100, 110, 104, 0), DV(DM_CLAP, 70, 66, 80, 0, 100, -4), DV(DM_HAT, 76, 30, 100, 60, 82, 8),
                   DV(DM_HAT, 76, 72, 100, 60, 80, 10), DV(DM_TOM, 60, 64, 64, 60, 94, -10), DV(DM_RIM, 70, 24, 90, 0, 84, 6), DV(DM_SHAKE, 64, 46, 80, 0, 72, -14)},
     0, 40, 16},
    {"NEON TRAP", {DV(DM_KICK, 52, 106, 50, 50, 124, 0), DV(DM_SNARE, 84, 46, 110, 120, 100, 0), DV(DM_CLAP, 74, 58, 90, 0, 104, 0), DV(DM_HAT, 80, 22, 110, 40, 80, 6),
                   DV(DM_HAT, 80, 66, 100, 40, 76, -6), DV(DM_ZAP, 64, 50, 64, 0, 80, -10), DV(DM_RIM, 76, 22, 90, 0, 80, 10), DV(DM_SHAKE, 70, 40, 100, 0, 70, 14)},
     0, 30, 18},
    {"DUSTY LOFI", {DV(DM_KICK, 66, 66, 40, 60, 120, 0), DV(DM_SNARE, 60, 62, 40, 80, 102, 0), DV(DM_CLAP, 60, 70, 40, 0, 90, -6), DV(DM_HAT, 56, 30, 30, 30, 80, 8),
                    DV(DM_HAT, 56, 70, 30, 30, 74, 10), DV(DM_SHAKE, 60, 44, 60, 0, 72, -12), DV(DM_RIM, 58, 26, 50, 0, 88, 6), DV(DM_TOM, 70, 60, 64, 30, 88, -8)},
     64, 50, 34},
    {"CHIP 8BIT", {DV(DM_ZAP, 40, 50, 60, 0, 118, 0), DV(DM_SNARE, 80, 40, 120, 127, 96, 0), DV(DM_CLAP, 80, 44, 100, 0, 90, 0), DV(DM_HAT, 90, 20, 120, 127, 76, 0),
                   DV(DM_HAT, 90, 60, 120, 127, 70, 0), DV(DM_ZAP, 72, 44, 40, 0, 90, -10), DV(DM_BELL, 90, 30, 64, 0, 76, 10), DV(DM_ZAP, 100, 30, 20, 0, 80, 12)},
     110, 20, 10},
    {"STEEL TECH", {DV(DM_KICK, 66, 80, 90, 90, 124, 0), DV(DM_RIM, 60, 30, 100, 0, 90, 0), DV(DM_CLAP, 64, 80, 70, 0, 104, 0), DV(DM_HAT, 70, 26, 120, 80, 82, 10),
                    DV(DM_HAT, 70, 70, 120, 80, 80, -10), DV(DM_TOM, 40, 70, 64, 40, 96, -14), DV(DM_BELL, 50, 50, 100, 0, 70, 14), DV(DM_SHAKE, 80, 36, 110, 0, 70, -6)},
     0, 60, 24},
    {"HAND PERC", {DV(DM_KICK, 74, 50, 30, 20, 110, 0), DV(DM_TOM, 70, 52, 64, 60, 100, -10), DV(DM_TOM, 82, 46, 64, 60, 96, 10), DV(DM_SHAKE, 64, 36, 90, 0, 80, 6),
                   DV(DM_SHAKE, 60, 60, 70, 0, 76, -6), DV(DM_TOM, 96, 36, 64, 80, 94, 14), DV(DM_RIM, 90, 20, 100, 0, 90, -14), DV(DM_BELL, 64, 60, 80, 0, 80, 18)},
     0, 20, 40},
    {"BOOM BAP", {DV(DM_KICK, 70, 62, 70, 70, 122, 0), DV(DM_SNARE, 56, 70, 50, 100, 108, 0), DV(DM_CLAP, 58, 64, 50, 0, 92, -4), DV(DM_HAT, 60, 32, 60, 40, 80, 8),
                  DV(DM_HAT, 60, 74, 60, 40, 76, 10), DV(DM_TOM, 56, 62, 64, 40, 92, -12), DV(DM_RIM, 60, 28, 64, 0, 88, 6), DV(DM_SHAKE, 64, 42, 80, 0, 70, -8)},
     40, 45, 30},
};
const int KITS_N = sizeof KITS / sizeof KITS[0];

const char *const CAT_NAMES[NCAT] = {"KEYS", "PAD", "LEAD", "BASS", "STRINGS", "PLUCK", "BELL"};
const char *const SEC_NAMES[NSEC] = {"INTRO", "VERSE", "HOOK", "DROP", "BREAK", "BRIDGE", "OUTRO", "EXTRA"};
const char *const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char *const SCALE_NAMES[NSCALE] = {"MAJOR", "MINOR", "DORIAN", "MIXOLYD", "LYDIAN", "PHRYGIAN", "HARM MIN", "MEL MIN"};
const uint8_t SCALES[NSCALE][7] = {
    {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10},
    {0, 2, 4, 6, 7, 9, 11}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11}, {0, 2, 3, 5, 7, 9, 11},
};
