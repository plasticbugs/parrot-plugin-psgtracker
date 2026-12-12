// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// proj.h -- the projects on the card, in /PSGTrack/ (or /PSGTRACK/: names
// match in any case):
//
//   PROJ01.PST ... PROJ16.PST   a project each, 41 sectors, twice over: a
//                               save writes the older copy, its header last,
//                               so a write cut short (RESET, the power)
//                               leaves the copy before it whole
//   SETTINGS.DAT                the slot last used and the MIDI settings
//
// A copy's header (sector 0): "PSGTRAK1", its generation (the newer copy
// has the bigger one), a checksum of the rest, then the tempo, swing,
// volume, the chain and the sounds' A and B. Sectors 1-40: the 16
// patterns, each step's 16 cells of 5 bytes (cell_t, psgt.h).
//
// A save copies the project at once and writes it a sector at a time
// (proj_task(), one call a pass), so the loop never stops for long.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "psgt.h"

#define PROJ_FOLDER "/PSGTrack"

typedef struct {
    uint8_t slot;               // 0-15
    bool midi_notes, midi_clock, follow;
} settings_t;

// The card, once at the start: false if there's none (proj_why() says why);
// the folder is made if it isn't there.
bool proj_start(void);
bool proj_ready(void);
const char *proj_why(void);

// slot's project into *p: false if there is none there, or it won't read
// (then *p is as it was)
bool proj_load(int slot, project_t *p);
// begin saving p in slot (false: the card isn't there, or a save is going)
bool proj_save(int slot, const project_t *p);
// a save going on: write its next sector. True while there is more to do.
bool proj_task(void);
bool proj_busy(void);
int proj_saved_slot(void);      // the slot the last finished save went to, -1 none
bool proj_failed(void);         // the last save didn't write

bool proj_load_settings(settings_t *s);
void proj_save_settings(const settings_t *s);   // at once (one sector); not while a save is going
