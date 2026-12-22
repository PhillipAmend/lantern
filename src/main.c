/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN: a cozy-cyberpunk groovebox for the M-VAVE FM-1. */
#include "lt.h"

project_t P;
live_t L;
volatile uint8_t lt_ready;

void setup(void) {
  project_reset();
  if (store_load() != 0)
    demo_load();
  synth_init();
  drums_init();
  fx_init();
  seq_init();
  L.next_sec = L.cur_sec = 0;
  L.sel = 2;
  L.kmode = KM_NOTE;
  L.keys_live = 1;
  ui_init();
  lt_ready = 1;
}

void loop(void) { ui_loop(); }
