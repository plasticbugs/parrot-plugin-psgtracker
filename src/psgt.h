// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// psgt.h -- PSG Tracker's model: the project (16 sounds, 16 patterns of 16
// steps, a chain), the sound table and the effects. Plain C with no Pico or
// SDK headers, so the Mac tests (test/seq_test.c) build it as it is.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NSOUND    16
#define NSTEP     16
#define NPAT      16
#define NFX       16
#define CHAIN_MAX 64
#define NSLOT     16
#define NDRUM     8             // sounds 0-7 are drums, 8-15 melodic

#define BPM_MIN   40
#define BPM_MAX   240
#define SWING_MAX 50            // percent of a step, for every second step
#define VOL_MAX   15

// one sound on one step
enum { CELL_ON = 1, CELL_LOCK_A = 2, CELL_LOCK_B = 4 };
typedef struct {
    uint8_t flags;              // CELL_*
    uint8_t a, b;               // the step's own A and B (with CELL_LOCK_A, CELL_LOCK_B)
    int8_t note;                // melodic sounds: semitones from the sound's root
    uint8_t fx;                 // an effect recorded here (FX_*), 0 none
} cell_t;

typedef struct {
    cell_t c[NSTEP][NSOUND];
} pattern_t;

typedef struct {
    uint8_t a[NSOUND], b[NSOUND];   // each sound's A and B
    uint8_t bpm, swing, volume;
    uint8_t chain_len;              // 1 to CHAIN_MAX
    uint8_t chain[CHAIN_MAX];       // pattern numbers, 0-15
    pattern_t pat[NPAT];
} project_t;

// the effects, as the 16 cells of the effect mode (cell i is effect i + 1)
enum {
    FX_NONE,
    FX_ROLL,        // the step repeats very fast (4 a step)
    FX_REP1,        // the step repeats every sixteenth
    FX_REP2,        // every eighth
    FX_REP4,        // every quarter
    FX_LOOP4,       // the last 4 steps over and over
    FX_LOOP2,       // the last 2
    FX_REVERSE,     // backwards
    FX_RANDOM,      // steps in a random order
    FX_DOUBLE,      // twice as fast
    FX_HALF,        // half as fast
    FX_OCT_UP,      // melodic sounds an octave up
    FX_OCT_DOWN,    // and down
    FX_CHOP,        // a fast volume gate
    FX_BRAKE,       // slows to a stop over a beat (SLOW STOP)
    FX_NO_DRUMS,    // the drums muted
    FX_NO_TUNES,    // the melodic sounds muted
};
extern const char *const FX_NAME[NFX + 1];  // for the screen, 12 characters at most
extern const char *const FX_CODE[NFX + 1];  // 2 characters, for a cell

// ---- the sounds -----------------------------------------------------------------
enum { NEED_TONE, NEED_NOISE };             // the channel a sound plays on
typedef struct {
    const char *name;           // 8 characters at most
    const char *code;           // 2, for a cell
    uint8_t need;               // NEED_*
    const char *a_name, *b_name;    // 5 characters at most
    uint8_t a_max, b_max;       // 15 or 31
    uint8_t a_def, b_def;
    uint8_t root;               // melodic: the MIDI note a step plays by default
    int8_t lo, hi;              // melodic: the notes a step can have, from the root
    uint8_t midi_note;          // drums: the note on MIDI channel 10
} sound_def_t;
extern const sound_def_t SOUNDS[NSOUND];

static inline bool snd_melodic(int s) { return s >= NDRUM; }

// "C#4" for a MIDI note (4 bytes with the 0)
void note_name(int midi, char out[5]);
// A's or B's value for the screen: a number, or a chord's name (3 characters at most)
void param_text(int snd, int which, int v, char out[4]);

// a new project: the sounds' defaults, empty patterns, 120 BPM; demo: with a beat
void project_init(project_t *p, bool demo);
bool pattern_empty(const pattern_t *pt);
