// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// synth.h -- the 16 sounds on the console's SN76489: three square-wave
// tones and a noise channel, the chip's 10 bytes made 500 times a second.
//
// Each channel plays one sound at a time. A sound takes a channel of its
// kind (README, "Voices"):
//   - a sound that is already playing takes its own channel again;
//   - else a free one (a tone sound leaves tone 3 for last, which the hiss
//     pad wants);
//   - else the channel whose sound has played longest gives way;
//   - and if every channel of its kind started on this same step, the
//     sound doesn't play: sounds 1 to 16 start in order, so lower numbers
//     win.
// The snare also wants a tone for its body, which it takes by the rules
// above if it can. The hiss pad wants tone 3 to set its noise's pitch, and
// takes it only when it is free; without it the pad's noise has a fixed pitch.
//
// Plain C: the Mac tests build it as it is.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SYNTH_TICK_US 2000      // the chip's bytes are worked out this often
#define VOL_DEFAULT   14

typedef struct {
    const char *name;           // 3 characters
    int8_t n;
    int8_t semis[4];
} chord_t;
extern const chord_t CHORDS[16];

enum { ROLE_MAIN, ROLE_BODY, ROLE_CLOCK };

typedef struct {
    int8_t snd;                 // -1: free
    uint8_t role;               // ROLE_*
    uint8_t a, b;
    int16_t note;               // MIDI note (melodic sounds)
    uint32_t serial;            // when it started: smaller is older
    uint32_t batch;             // the step (or live hit) that started it
    uint32_t age;               // ticks since it started
    uint32_t step_ticks;        // a step's length at its start, in ticks
    int32_t v0, v1;             // the sound's own state
    bool clock;                 // the hiss pad: it has tone 3 for its pitch
} chan_t;

typedef struct {
    chan_t ch[4];               // tones 0-2, then the noise
    uint32_t serial;
    uint8_t bytes[10];          // the chip's: tone low, tone high, volume for tones 0-2, the noise's volume
    uint8_t nctl;               // the noise's kind and rate (0xE0 | white << 2 | rate)
    bool nctl_new;              // write nctl (it restarts the noise): synth_take_nctl()
    // what the effects do to the sound (seq.c sets them)
    int8_t octave;              // melodic sounds: +1 or -1 octave
    bool chop_shut;             // the chop's gate is shut
    bool mute_drums, mute_tunes;
    uint16_t brake;             // 256 = normal speed, 0 = stopped
    uint8_t volume;             // 0-15, 15 = loudest
    uint16_t busy;              // sounds playing now, a bit each (for the screen)
} synth_t;

void synth_init(synth_t *sy);
// start sound snd; false: no channel for it (the rules above)
bool synth_trigger(synth_t *sy, int snd, int a, int b, int note, uint32_t batch, uint32_t step_us);
void synth_stop_all(synth_t *sy);
void synth_stop_kind(synth_t *sy, bool drums);  // the drums, or the melodic sounds
// one tick: the bytes for now
void synth_tick(synth_t *sy);
// the noise's control byte, if it is to be written now (true once)
bool synth_take_nctl(synth_t *sy, uint8_t *nctl);

// a pitch in 16ths of a semitone (MIDI note * 16) -> the chip's tone period, 1-1023
unsigned synth_period(int p16);
