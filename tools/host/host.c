/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN host harness: the fm1.h API on a simulated FM-1, natively. Runs a script of panel
 * actions; writes WAV audio and PNG screenshots. Timing like the device: loop() once per
 * millisecond, audio() every 256 frames.
 *
 *   host SCRIPT [OUTDIR]
 * script lines:
 *   wait MS | key K down|up|tap | btn NAME down|up|tap | enc NAME N | master V
 *   shot NAME | wav NAME | wavstop | load      (# comments) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "fm1.h"
#include "lt.h"
extern volatile uint8_t seq_cmd;

static uint32_t now_frames, now_ms;
static uint32_t h_keys, h_keys_prev_loop, h_kp, h_kr, h_btn, h_btn_prev, h_bp, h_br, taps_k, taps_b;
static int32_t h_enc[ENC_COUNT], h_enc_pend[ENC_COUNT];
static uint32_t h_master = 800;
static uint16_t fb[SCREEN_W * SCREEN_H];
static uint32_t led_k, led_b;
static char outdir[512] = ".";

uint32_t millis(void) { return now_ms; }
static uint32_t fake_load_us, micros_calls;
uint32_t micros(void) {   /* audio() reads it at its start and end: "fakeload N" makes every block look N us long */
  uint32_t t = (uint32_t)((uint64_t)now_frames * 1000000u / SAMPLE_RATE);
  return (micros_calls++ & 1u) ? t + fake_load_us : t;
}
uint32_t keys(void) { return h_keys; }
uint32_t keys_now(void) { return h_keys | taps_k; }
int key_held(int k) { return (unsigned)k < KEY_COUNT && (h_keys >> k & 1u); }
int key_pressed(int k) { return (unsigned)k < KEY_COUNT && (h_kp >> k & 1u); }
int key_released(int k) { return (unsigned)k < KEY_COUNT && (h_kr >> k & 1u); }
uint32_t buttons(void) { return h_btn; }
int button_held(int b) { return (unsigned)b < BTN_COUNT && (h_btn >> b & 1u); }
int button_pressed(int b) { return (unsigned)b < BTN_COUNT && (h_bp >> b & 1u); }
int button_released(int b) { return (unsigned)b < BTN_COUNT && (h_br >> b & 1u); }
int32_t encoder(int e) { return (unsigned)e < ENC_COUNT ? h_enc[e] : 0; }
uint32_t master_knob(void) { return h_master; }
void led_key(int k, int on) {
  if (on) led_k |= 1u << k; else led_k &= ~(1u << k);
}
void led_button(int b, int on) {
  if (on) led_b |= 1u << b; else led_b &= ~(1u << b);
}
void led_backlight(int level) { (void)level; }
uint16_t *screen_buffer(void) { return fb; }
void screen_dirty(int y0, int y1) { (void)y0, (void)y1; }
void clear(uint16_t c) { for (int i = 0; i < SCREEN_W * SCREEN_H; i++) fb[i] = (uint16_t)(c >> 8 | c << 8); }
void pixel(int x, int y, uint16_t c) { if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H) fb[y * SCREEN_W + x] = (uint16_t)(c >> 8 | c << 8); }
void rect(int x, int y, int w, int h, uint16_t c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) pixel(i, j, c); }
void frame(int x, int y, int w, int h, uint16_t c) { rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c); }
void line(int x0, int y0, int x1, int y1, uint16_t c) { (void)x0, (void)y0, (void)x1, (void)y1, (void)c; }
int text(int x, int y, const char *s, uint16_t c, int f) { (void)y, (void)s, (void)c, (void)f; return x; }
int text_width(const char *s, int f) { (void)s, (void)f; return 0; }
int text_height(int f) { return f ? 32 : 16; }
uint32_t dbg_hits[NDRUM];
static uint32_t hitlog[512][2];
static int nhitlog;
void dbg_hit_log(int lane, int vel) {
  extern volatile uint32_t lt_sub_frames;
  if (nhitlog < 512) hitlog[nhitlog][0] = lt_sub_frames, hitlog[nhitlog][1] = (uint32_t)(lane | vel << 8), nhitlog++;
}
static uint8_t min_q[64][3];
static int min_r, min_w;
static uint32_t mout[256];
int midi_read(uint8_t *s, uint8_t *a, uint8_t *b) {
  if (min_r == min_w) return 0;
  *s = min_q[min_r][0], *a = min_q[min_r][1], *b = min_q[min_r][2];
  min_r = (min_r + 1) & 63;
  return 1;
}
void midi_send(uint8_t s, uint8_t a, uint8_t b) { (void)a, (void)b; mout[s]++; }
void midi_frame(uint32_t at) { (void)at; }
const int32_t *audio_in(void) { return 0; }
int settings_load(void *p, uint32_t n) {
  char path[600];
  snprintf(path, sizeof path, "%s/settings.bin", outdir);
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  size_t r = fread(p, 1, n, f);
  fclose(f);
  return r == n ? 0 : -1;
}
int settings_save(const void *p, uint32_t n) {
  char path[600];
  snprintf(path, sizeof path, "%s/settings.bin", outdir);
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  fwrite(p, 1, n, f);
  fclose(f);
  return 0;
}
int32_t sine(uint32_t ph) { return 0; (void)ph; }
uint32_t note_inc(int n) { (void)n; return 0; }
static uint32_t rs = 0x1234567u;
uint32_t random32(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
void format_int(char *b, int32_t v) { sprintf(b, "%d", v); }
void print(const char *s) { fprintf(stderr, "%s\n", s); }

/* ---- output */
static FILE *wavf;
static uint32_t wav_n;
static int32_t peak;
static double sumsq;
static uint64_t nsamp;
static void wav_open(const char *name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s.wav", outdir, name);
  wavf = fopen(path, "wb");
  uint8_t h[44] = {0};
  fwrite(h, 1, 44, wavf);
  wav_n = 0;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void wav_close(void) {
  if (!wavf) return;
  uint8_t h[44];
  memcpy(h, "RIFF", 4); put32(h + 4, 36 + wav_n * 4); memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
  h[20] = 1; h[21] = 0; h[22] = 2; h[23] = 0; put32(h + 24, SAMPLE_RATE); put32(h + 28, SAMPLE_RATE * 4);
  h[32] = 4; h[33] = 0; h[34] = 16; h[35] = 0; memcpy(h + 36, "data", 4); put32(h + 40, wav_n * 4);
  fseek(wavf, 0, SEEK_SET);
  fwrite(h, 1, 44, wavf);
  fclose(wavf);
  wavf = 0;
}
static void png_write(const char *name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s.png", outdir, name);
  int W = SCREEN_W, H = SCREEN_H;
  uint8_t *raw = malloc((size_t)(W * 3 + 1) * H);
  for (int y = 0; y < H; y++) {
    uint8_t *r = raw + (size_t)y * (W * 3 + 1);
    r[0] = 0;
    for (int x = 0; x < W; x++) {
      uint16_t c = fb[y * W + x];
      c = (uint16_t)(c >> 8 | c << 8);
      r[1 + 3 * x] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
      r[2 + 3 * x] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
      r[3 + 3 * x] = (uint8_t)((c & 31) * 255 / 31);
    }
  }
  uLongf zn = compressBound((uLong)(W * 3 + 1) * H);
  uint8_t *z = malloc(zn);
  compress2(z, &zn, raw, (uLong)(W * 3 + 1) * H, 9);
  FILE *f = fopen(path, "wb");
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  uint8_t ih[13];
  put32(ih, 0); ih[0] = W >> 24; ih[1] = W >> 16; ih[2] = W >> 8; ih[3] = W;
  ih[4] = H >> 24; ih[5] = H >> 16; ih[6] = H >> 8; ih[7] = H; ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
#define CHUNK(t, d, n) do { uint8_t l[4] = {(uint8_t)((n) >> 24), (uint8_t)((n) >> 16), (uint8_t)((n) >> 8), (uint8_t)(n)}; fwrite(l, 1, 4, f); \
    uLong c = crc32(0, (const Bytef *)t, 4); c = crc32(c, d, n); fwrite(t, 1, 4, f); fwrite(d, 1, n, f); \
    uint8_t cc[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(cc, 1, 4, f); } while (0)
  CHUNK("IHDR", ih, 13);
  CHUNK("IDAT", z, (uint32_t)zn);
  CHUNK("IEND", ih, 0);
  fclose(f);
  free(raw);
  free(z);
}

static const char *BTN_N[BTN_COUNT] = {"OCT-", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"};
static const char *ENC_N[ENC_COUNT] = {"SELECT", "ALGO", "K1", "K2", "K3", "K4", "PRESETS"};
#ifdef LT_VIDEO
#include "../video/video.c"
#endif

/* ---- running */
static uint32_t audio_acc;
static void run_ms(uint32_t ms) {
  for (uint32_t m = 0; m < ms; m++) {
    /* the panel as one pass of loop() sees it */
    h_kp = taps_k | (h_keys & ~h_keys_prev_loop);
    h_kr = h_keys_prev_loop & ~h_keys;
    h_keys_prev_loop = h_keys;
    h_bp = taps_b | (h_btn & ~h_btn_prev);
    h_br = h_btn_prev & ~h_btn;
    h_btn_prev = h_btn;
    for (int e = 0; e < ENC_COUNT; e++) h_enc[e] = h_enc_pend[e], h_enc_pend[e] = 0;
    loop();
    taps_k = taps_b = 0;
    audio_acc += SAMPLE_RATE;
    while (audio_acc >= 1000u * 256u) {
      audio_acc -= 1000u * 256u;
      int32_t o[512];
      memset(o, 0, sizeof o);
      audio(o, 256);
      for (int i = 0; i < 512; i++) {
        int32_t v = (o[i] * (int32_t)(h_master * 4)) >> 12;   /* the MASTER knob, as fm1.c does */
        v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
        int32_t a = v < 0 ? -v : v;
        if (a > peak) peak = a;
        sumsq += (double)v * v;
        nsamp++;
        if (wavf) { int16_t s = (int16_t)v; fwrite(&s, 2, 1, wavf); }
      }
      if (wavf) wav_n += 256;
      now_frames += 256;
    }
    now_ms++;
#ifdef LT_VIDEO
    vid_ms();
#endif
  }
}


int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "host SCRIPT [OUTDIR]\n"); return 2; }
  if (argc > 2) snprintf(outdir, sizeof outdir, "%s", argv[2]);
  FILE *f = fopen(argv[1], "r");
  if (!f) { perror(argv[1]); return 1; }
  { int32_t o[512] = {0}; audio(o, 256); }   /* on the FM-1 the audio interrupt runs before setup() returns */
  setup();
  char ln[256];
  while (fgets(ln, sizeof ln, f)) {
    char a[64] = "", b[64] = "", c[64] = "";
    if (ln[0] == '#' || sscanf(ln, "%63s %63s %63s", a, b, c) < 1) continue;
    if (!strcmp(a, "wait")) run_ms((uint32_t)atoi(b));
    else if (!strcmp(a, "key")) {
      int k = atoi(b);
      if (!strcmp(c, "down")) h_keys |= 1u << k;
      else if (!strcmp(c, "up")) h_keys &= ~(1u << k);
      else { h_keys |= 1u << k; run_ms(60); h_keys &= ~(1u << k); }
    } else if (!strcmp(a, "btn")) {
      int i;
      for (i = 0; i < BTN_COUNT && strcmp(BTN_N[i], b); i++) {}
      if (i == BTN_COUNT) { fprintf(stderr, "no button %s\n", b); continue; }
      if (!strcmp(c, "down")) h_btn |= 1u << i;
      else if (!strcmp(c, "up")) h_btn &= ~(1u << i);
      else { h_btn |= 1u << i; run_ms(30); h_btn &= ~(1u << i); }
    } else if (!strcmp(a, "enc")) {
      int i;
      for (i = 0; i < ENC_COUNT && strcmp(ENC_N[i], b); i++) {}
      if (i < ENC_COUNT) h_enc_pend[i] += atoi(c);
#ifdef LT_VIDEO
      if (i < ENC_COUNT) vid_enc(i, atoi(c));
#endif
    } else if (!strcmp(a, "master")) h_master = (uint32_t)atoi(b);
    else if (!strcmp(a, "shot")) png_write(b);
#ifdef LT_VIDEO
    else if (!strcmp(a, "video")) { trim_nl(ln + 6); vid_open(ln + 6); }
    else if (!strcmp(a, "videostop")) vid_close();
    else if (!strcmp(a, "cap")) vid_cap(ln + 4);
    else if (!strcmp(a, "card")) vid_card(ln + 5);
    else if (!strcmp(a, "chapters")) vid_chapters(ln + 9);
#endif
    else if (!strcmp(a, "dump")) { /* dump SEC: what each track holds */
      int sc = atoi(b);
      section_t *S = &P.sec[sc];
      int nd = 0; for (int i = 0; i < NSTEP; i++) nd += S->drum[i] != 0;
      fprintf(stderr, "sec %d bars %d used %d  drum steps %d\n", sc, S->bars, S->used, nd);
      for (int t = 0; t < NMEL; t++) {
        int n = 0; for (int i = 0; i < NSTEP; i++) n += S->mel[t][i].len != 0;
        if (!n) continue;
        fprintf(stderr, "  trk %d: %d steps:", t + 1, n);
        for (int i = 0; i < NSTEP; i++) if (S->mel[t][i].len) {
          mstep_t *m = &S->mel[t][i];
          fprintf(stderr, " [%d: %d %d %d %d v%d l%d]", i, m->note[0], m->note[1], m->note[2], m->note[3], m->vel, m->len);
        }
        fprintf(stderr, "\n");
      }
      if (nd) { fprintf(stderr, "  drums:"); for (int i = 0; i < NSTEP; i++) if (S->drum[i]) fprintf(stderr, " %d:%04x", i, S->drum[i]); fprintf(stderr, "\n"); }
    }
    else if (!strcmp(a, "sweep")) { /* every preset on track 2, alone: low, mid, high note, then a chord */
      for (int t = 0; t < NTRK; t++) P.trk[t].mute = (uint8_t)(t != 2);
      for (int pi = 0; pi < LIB_N; pi++) {
        track_set_preset(2, pi);
        P.trk[2].space = 0; P.trk[2].echo = 0; P.pat[1].chorus = 0;
        char nm[64]; snprintf(nm, sizeof nm, "p%02d", pi); wav_open(nm);
        static const int NOTES[3] = {45, 57, 69};
        for (int k = 0; k < 3; k++) { synth_note_on(2, NOTES[k], 100); run_ms(900); synth_note_off(2, NOTES[k]); run_ms(500); }
        synth_note_on(2, 60, 100); synth_note_on(2, 63, 100); synth_note_on(2, 67, 100); synth_note_on(2, 70, 100);
        run_ms(1200); synth_all_off(2); run_ms(1400);
        wav_close();
        fprintf(stderr, "%02d %s\n", pi, LIB[pi].name);
      }
    }
    else if (!strcmp(a, "kits")) { /* every lane of every kit, dry */
      for (int t = 0; t < NTRK; t++) P.trk[t].mute = (uint8_t)(t != 0);
      P.trk[0].space = 0; P.trk[0].echo = 0;
      for (int ki = 0; ki < KITS_N; ki++) {
        track_set_preset(0, ki);
        char nm[64]; snprintf(nm, sizeof nm, "k%d", ki); wav_open(nm);
        for (int l = 0; l < NDRUM; l++) { drums_hit(l, 100); run_ms(700); }
        wav_close();
        fprintf(stderr, "kit %d %s\n", ki, KITS[ki].name);
      }
    }
    else if (!strcmp(a, "reset")) { project_reset(); }
    else if (!strcmp(a, "midi")) { /* midi STATUS D1 D2 (decimal or 0x) */
      char d[64] = ""; sscanf(ln, "%*s %*s %*s %63s", d);
      min_q[min_w][0] = (uint8_t)strtol(b, 0, 0); min_q[min_w][1] = (uint8_t)strtol(c, 0, 0); min_q[min_w][2] = (uint8_t)strtol(d, 0, 0);
      min_w = (min_w + 1) & 63;
    }
    else if (!strcmp(a, "midiout")) { fprintf(stderr, "midiout F8 %u FA %u FC %u\n", mout[0xF8], mout[0xFA], mout[0xFC]); memset(mout, 0, sizeof mout); }
    else if (!strcmp(a, "hits")) { fprintf(stderr, "hits"); for (int l = 0; l < NDRUM; l++) fprintf(stderr, " %u", dbg_hits[l]); fprintf(stderr, "\n"); memset(dbg_hits, 0, sizeof dbg_hits); }
    else if (!strcmp(a, "where")) fprintf(stderr, "where sec %d chain %d step %d playing %d countin %d sel %d preset %d bpm %d swing %d kmode %d\n", L.cur_sec, L.chain_pos, L.step, L.playing, L.countin, L.sel, P.trk[L.sel].preset, P.bpm10, P.swing, L.kmode);
    else if (!strcmp(a, "corrupt")) { /* flip bytes of the saved project after its header */
      char path[600]; snprintf(path, sizeof path, "%s/settings.bin", outdir);
      FILE *g = fopen(path, "r+b"); if (g) { for (int i = 0; i < 400; i++) { long at = 8 + (long)(random32() % 3000); fseek(g, at, SEEK_SET); fputc((int)(random32() & 255), g); } fclose(g); }
    }
    else if (!strcmp(a, "hitlog")) { fprintf(stderr, "hitlog %d\n", nhitlog); for (int i = 0; i < nhitlog; i++) fprintf(stderr, "hit %u %u %u\n", hitlog[i][0], hitlog[i][1] & 255, hitlog[i][1] >> 8); nhitlog = 0; }
    else if (!strcmp(a, "fakeload")) { fake_load_us = (uint32_t)atoi(b); }
    else if (!strcmp(a, "active")) { extern int synth_active(void); fprintf(stderr, "active %d\n", synth_active()); }
    else if (!strcmp(a, "voices")) { extern volatile uint8_t voice_cap; fprintf(stderr, "voicecap %d\n", voice_cap); }
    else if (!strcmp(a, "mute")) { int m = (int)strtol(b, 0, 0); for (int t = 0; t < NTRK; t++) P.trk[t].mute = (uint8_t)(m >> t & 1); }
    else if (!strcmp(a, "sec")) { L.song_mode = 0; L.next_sec = (uint8_t)atoi(b); }
    else if (!strcmp(a, "song")) { L.song_mode = 1; }
    else if (!strcmp(a, "play")) seq_cmd = 1;
    else if (!strcmp(a, "stop")) seq_cmd = 2;
    else if (!strcmp(a, "fx")) { P.fx.rlevel = (uint8_t)atoi(b); P.fx.dlevel = (uint8_t)atoi(c); }
    else if (!strcmp(a, "wav")) wav_open(b);
    else if (!strcmp(a, "wavstop")) wav_close();
    else if (!strcmp(a, "stats")) {
      fprintf(stderr, "peak %d  rms %.1f dBFS\n", peak, nsamp ? 10 * __builtin_log10(sumsq / nsamp / (32767.0 * 32767.0)) : -999);
      peak = 0; sumsq = 0; nsamp = 0;
    }
  }
  wav_close();
#ifdef LT_VIDEO
  if (vpipe) vid_close();
#endif
  return 0;
}
