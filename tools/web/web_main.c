/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN in the browser: the fm1.h API over a simulated FM-1, compiled with the firmware's src/ to
 * WebAssembly. The page calls render(n): n frames of sound, loop() once per millisecond and
 * audio() every 256 frames, as on the FM-1. */
#include "fm1.h"
#include "lt.h"

#define EXPORT(n) __attribute__((export_name(#n)))

void *memset(void *d, int c, unsigned n) {
  uint8_t *p = d;
  while (n--) *p++ = (uint8_t)c;
  return d;
}
void *memcpy(void *d, const void *s, unsigned n) {
  uint8_t *p = d;
  const uint8_t *q = s;
  while (n--) *p++ = *q++;
  return d;
}

static uint16_t fb[SCREEN_W * SCREEN_H];
static uint32_t fb_gen;
static uint32_t w_keys, w_btn, taps_k, taps_kl, taps_b, prev_k, prev_b, kp, kr, bp, br;   /* taps_k: for audio(), taps_kl: for loop() */
static int32_t enc_pend[ENC_COUNT], enc_now[ENC_COUNT];
static uint32_t now_ms, frames_total, master_v = 820, acc_ms;
static int16_t outbuf[2 * 8192];
static uint8_t settings[SETTINGS_MAX];
static uint32_t settings_n, settings_gen;
static uint32_t led_k, led_b;

uint32_t millis(void) { return now_ms; }
uint32_t micros(void) { return (uint32_t)(((uint64_t)frames_total * 1000000u) / SAMPLE_RATE); }
uint32_t keys(void) { return w_keys; }
uint32_t keys_now(void) { return w_keys | taps_k; }
int key_held(int k) { return (unsigned)k < KEY_COUNT && (w_keys >> k & 1u); }
int key_pressed(int k) { return (unsigned)k < KEY_COUNT && (kp >> k & 1u); }
int key_released(int k) { return (unsigned)k < KEY_COUNT && (kr >> k & 1u); }
uint32_t buttons(void) { return w_btn; }
int button_held(int b) { return (unsigned)b < BTN_COUNT && (w_btn >> b & 1u); }
int button_pressed(int b) { return (unsigned)b < BTN_COUNT && (bp >> b & 1u); }
int button_released(int b) { return (unsigned)b < BTN_COUNT && (br >> b & 1u); }
int32_t encoder(int e) { return (unsigned)e < ENC_COUNT ? enc_now[e] : 0; }
uint32_t master_knob(void) { return master_v; }
void led_key(int k, int on) { if (on) led_k |= 1u << k; else led_k &= ~(1u << k); }
void led_button(int b, int on) { if (on) led_b |= 1u << b; else led_b &= ~(1u << b); }
void led_backlight(int l) { (void)l; }
uint16_t *screen_buffer(void) { return fb; }
void screen_dirty(int y0, int y1) { (void)y0, (void)y1; fb_gen++; }
void clear(uint16_t c) { (void)c; }
void pixel(int x, int y, uint16_t c) { (void)x, (void)y, (void)c; }
void rect(int x, int y, int w, int h, uint16_t c) { (void)x, (void)y, (void)w, (void)h, (void)c; }
void frame(int x, int y, int w, int h, uint16_t c) { (void)x, (void)y, (void)w, (void)h, (void)c; }
void line(int a, int b, int c, int d, uint16_t e) { (void)a, (void)b, (void)c, (void)d, (void)e; }
int text(int x, int y, const char *s, uint16_t c, int f) { (void)y, (void)s, (void)c, (void)f; return x; }
int text_width(const char *s, int f) { (void)s, (void)f; return 0; }
int text_height(int f) { return f ? 32 : 16; }
int midi_read(uint8_t *s, uint8_t *a, uint8_t *b) { (void)s, (void)a, (void)b; return 0; }
void midi_send(uint8_t s, uint8_t a, uint8_t b) { (void)s, (void)a, (void)b; }
void midi_frame(uint32_t at) { (void)at; }
const int32_t *audio_in(void) { return 0; }
int settings_load(void *p, uint32_t n) {
  if (n != settings_n || !n) return -1;
  memcpy(p, settings, n);
  return 0;
}
int settings_save(const void *p, uint32_t n) {
  if (n > SETTINGS_MAX) return -1;
  memcpy(settings, p, n);
  settings_n = n;
  settings_gen++;
  return 0;
}
int32_t sine(uint32_t ph) { (void)ph; return 0; }
uint32_t note_inc(int n) { (void)n; return 0; }
static uint32_t rs = 0x1234567u;
uint32_t random32(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
void format_int(char *b, int32_t v) { (void)v; b[0] = 0; }
void print(const char *s) { (void)s; }

EXPORT(init) void w_init(void) { setup(); }
EXPORT(set_keys) void w_set_keys(uint32_t m) { taps_k |= m & ~w_keys; taps_kl |= m & ~w_keys; w_keys = m; }
EXPORT(set_buttons) void w_set_buttons(uint32_t m) { taps_b |= m & ~w_btn; w_btn = m; }
EXPORT(turn) void w_turn(int e, int d) { if ((unsigned)e < ENC_COUNT) enc_pend[e] += d; }
EXPORT(set_master) void w_set_master(uint32_t v) { master_v = v > 1023 ? 1023 : v; }
EXPORT(fb_ptr) uint16_t *w_fb(void) { return fb; }
EXPORT(fb_gen) uint32_t w_fb_gen(void) { return fb_gen; }
EXPORT(leds_keys) uint32_t w_led_k(void) { return led_k; }
EXPORT(leds_buttons) uint32_t w_led_b(void) { return led_b; }
EXPORT(settings_ptr) uint8_t *w_settings(void) { return settings; }
EXPORT(settings_len) uint32_t w_settings_len(void) { return settings_n; }
EXPORT(settings_set_len) void w_settings_set(uint32_t n) { settings_n = n; }
EXPORT(settings_gen) uint32_t w_settings_gen(void) { return settings_gen; }
EXPORT(out_ptr) int16_t *w_out(void) { return outbuf; }
EXPORT(load) uint32_t w_load(void) { return L.load_us; }

static void one_loop(void) {
  kp = taps_kl | (w_keys & ~prev_k);
  taps_kl = 0;
  kr = prev_k & ~w_keys;
  prev_k = w_keys;
  bp = taps_b | (w_btn & ~prev_b);
  br = prev_b & ~w_btn;
  prev_b = w_btn;
  taps_b = 0;
  for (int e = 0; e < ENC_COUNT; e++) enc_now[e] = enc_pend[e], enc_pend[e] = 0;
  loop();
  now_ms++;
}

/* n frames (a multiple of 256, at most 8192) into outbuf, L R L R int16 */
EXPORT(render) int w_render(int n) {
  if (n > 8192) n = 8192;
  int done = 0;
  while (done + 256 <= n) {
    acc_ms += 256u * 1000u;
    while (acc_ms >= SAMPLE_RATE) {
      acc_ms -= SAMPLE_RATE;
      one_loop();
    }
    int32_t o[512];
    for (int i = 0; i < 512; i++) o[i] = 0;
    audio(o, 256);
    taps_k = 0;
    for (int i = 0; i < 512; i++) {
      int32_t v = (o[i] * (int32_t)(master_v * 4)) >> 12;
      outbuf[2 * done + i] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
    frames_total += 256;
    done += 256;
  }
  return done;
}
