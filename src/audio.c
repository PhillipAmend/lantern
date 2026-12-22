/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN audio(): the keys, the sequencer, the voices and drums per SUB frames into the buses,
 * then the effects and the master over the whole block. */
#include "lt.h"
#include "lt_dsp.h"

static int32_t bus_dry[2 * 512], bus_rev[512], bus_dly[512], bus_cho[512];
static int32_t pump, gsm[NTRK];
static uint16_t kick_seen;
static uint32_t metro_ph, metro_env;
static uint8_t metro_beat;
volatile uint32_t lt_sub_frames;   /* the frame the current sub-block starts at (tests, timing) */

void audio(int32_t *out, uint32_t frames) {
  uint32_t t0 = micros();
  if (frames > 512)
    frames = 512;
  if (!lt_ready) /* the FM-1's audio interrupt starts before setup(): the effect lines are still NULL */
    return;
  if (L.hush) {            /* both DMA halves go silent before a flash write stops this interrupt */
    if (L.hush_blocks < 255)
      L.hush_blocks++;
    return;
  }
  memset(bus_dry, 0, frames * 2 * sizeof(int32_t));
  memset(bus_rev, 0, frames * sizeof(int32_t));
  memset(bus_dly, 0, frames * sizeof(int32_t));
  memset(bus_cho, 0, frames * sizeof(int32_t));
  seq_live_keys();
  for (uint32_t s0 = 0; s0 + SUB <= frames; s0 += SUB) {
    lt_sub_frames = L.frames + s0;
    seq_block(SUB);
    /* the kick's sidechain: instant duck, released over ~60..400 ms (P.fx.pump) */
    if (kick_trig != kick_seen) {
      kick_seen = kick_trig;
      pump = 32767;
    } else {
      pump -= mul16(pump, LT_ENV_COEF[CLAMP(60 + P.fx.pump / 3, 0, 127)]);
    }
    L.pump_env = (uint8_t)(pump >> 7);
    int32_t g[NTRK];
    for (int t = 0; t < NTRK; t++) {
      const track_t *tr = &P.trk[t];
      int32_t want = tr->mute ? 0 : LT_LEVEL[tr->vol];
      if (t && tr->duck)
        want = mul15(want, 32767 - mul15(pump, tr->duck * 230));   /* up to ~90 % down: 127 x 230 stays inside Q15 */
      gsm[t] += (want - gsm[t]) >> 1;
      g[t] = gsm[t];
    }
    synth_render(bus_dry + 2 * s0, bus_rev + s0, bus_dly + s0, bus_cho + s0, SUB, g);
    drums_render(bus_dry + 2 * s0, bus_rev + s0, bus_dly + s0, SUB, g[0]);
    /* a soft click on the beat while recording */
    if (L.rec && L.playing) {
      int accent = L.countin ? L.countin >= 16 : (L.step & 15) == 0;
      if (metro_beat != L.beat_pulse) {
        metro_beat = L.beat_pulse;
        metro_env = 9000;
        metro_ph = 0;
      }
      for (uint32_t i = s0; i < s0 + SUB && metro_env; i++) {
        int32_t c = mul15(sin_q(metro_ph), (int32_t)metro_env);
        metro_ph += accent ? 120000000u : 80000000u;
        metro_env -= (metro_env >> 7) + 1;   /* the +1: below 128, env >> 7 is 0 and the click would ring forever */
        bus_dry[2 * i] += c;
        bus_dry[2 * i + 1] += c;
      }
    }
  }
  fx_process(out, bus_dry, bus_rev, bus_dly, bus_cho, frames);
  L.frames += frames;
  uint32_t dt = micros() - t0;
  L.load_us = dt;
  if (dt > L.load_peak)
    L.load_peak = dt;
  /* the chip's safety valve: if a block takes more than 80 % of its time, allow fewer voices; give them back
   * slowly once there is room again (a dropout is worse than a stolen note) */
  {
    extern volatile uint8_t voice_cap;
    static uint16_t calm;
    uint32_t budget = frames * 1000000u / SAMPLE_RATE;
    if (dt * 5u > budget * 4u) {
      if (voice_cap > 4) voice_cap--;
      calm = 0;
    } else if (dt * 20u < budget * 11u) {
      if (++calm > 200 && voice_cap < NVOICE) {
        voice_cap++;
        calm = 0;
      }
    }
  }
}
