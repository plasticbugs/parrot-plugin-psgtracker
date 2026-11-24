// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// songs.h -- what an empty slot starts with: slot 1 the beat (sounds.c),
// slots 2 and 3 a song each (songs.c, which tools/songs.py writes), the
// rest nothing. A project saved in a slot takes its place.
#pragma once
#include "psgt.h"

typedef struct {
    uint8_t pat, step, snd;     // from 0
    uint8_t flags, a, b;        // as cell_t
    int8_t note;
    uint8_t fx;
} song_cell_t;

typedef struct {
    const char *name;           // for the screen
    uint8_t slot;               // 0-15
    uint8_t bpm, swing, volume, chain_len;
    uint8_t a[NSOUND], b[NSOUND];
    uint8_t chain[CHAIN_MAX];
    uint16_t ncells;
    const song_cell_t *cells;   // the cells that aren't empty
    uint32_t sum;               // tools/songs.py's project_sum(), for the test
} song_t;

#define NSONG 2
extern const song_t SONGS[NSONG];

// *p: what slot (0-15) starts with. Its name ("A BEAT", a song's), or NULL
// for an empty project.
const char *project_for_slot(project_t *p, int slot);
// a sum of the project's settings, chain and patterns (tools/songs.py's)
uint32_t project_sum(const project_t *p);
