// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// ui.h -- PSG Tracker's controls and screen. Every way in (the console's
// controller, a USB pad, a USB keyboard) comes to the same small set of
// inputs: a stick, the fire button, the shift (the right fire button) and
// the keypad's 12 keys. main.c turns each device into those; README.md
// has the layout as the player sees it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvscreen.h"
#include "proj.h"
#include "psgt.h"
#include "seq.h"
#include "synth.h"

enum { MODE_STEP, MODE_SOUND, MODE_PATTERN, MODE_EFFECT, NMODE };

// the inputs held (as cvinput.h's CVIN_*), and the keys
enum { IN_UP = 1, IN_RIGHT = 2, IN_DOWN = 4, IN_LEFT = 8, IN_FIRE = 16, IN_SHIFT = 32 };
enum { K_STAR = 10, K_HASH = 11 };

typedef struct {
    project_t p;
    seq_t sq;
    synth_t sy;
    settings_t set;
    int slot;                   // the project's slot, 0-15
    bool dirty;                 // changed since it was saved
    uint32_t dirty_ms;          // when it last changed
    bool set_dirty;             // the settings changed
    int load_slot;              // a load asked for (-1 none): once the save before it is done
    bool save_now;              // save at once (the menu's SAVE, or leaving)
    bool card;                  // the card is there to save on
    char usb[29];               // the USB line, from main.c
    bool usb_asking;            // a computer is asking its user: the menu offers the hub
    bool use_hub;               // the menu's USE A HUB was picked (main.c does it)
} app_t;

extern app_t app;

void ui_init(void);
// every couple of milliseconds: the inputs as they are now. late_us: how
// long ago a fire press happened, for recording it on the right step.
void ui_input(uint8_t held, int key, uint32_t ms, uint32_t late_us);
// a keyboard's cell key (1234 QWER ASDF ZXCV): the cursor there and the fire
void ui_cell(int cell, bool down, uint32_t ms);
uint8_t ui_cell_fire(void);     // IN_FIRE while a cell key is down
void ui_next_mode(void);
void ui_help(void);
// a note that came in over MIDI
void ui_midi_note(int ch, int note, int vel, uint32_t ms);
void ui_changed(uint32_t ms);   // the project changed
void ui_msg(const char *s, uint32_t ms);
void ui_draw(canvas_t *c, uint32_t ms);
void ui_loaded(void);           // a project was loaded: the sequencer and the screen start over on it
