// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// seq.h -- the sequencer: the transport, swing, the chain, the effects, and
// the MIDI it sends and follows. Plain C: the Mac tests drive it by itself
// (test/seq_test.c).
//
// Time is counted in subticks, 120 a step (a sixteenth note), so 480 a
// quarter note. A MIDI clock goes out every 20 (24 a quarter note). On its
// own clock a subtick lasts 125000 / BPM microseconds; following a MIDI
// clock, a twentieth of the time between clocks, held to the clocks.
//
// Each step's sounds start at its slot: the step's start, or for every
// second step (2, 4, ...) the swing later, up to half a step. An effect
// changes which step's sounds a slot plays, and when (seq.c, "Effects"),
// but never where the playhead is, so the pattern carries on in time when
// the effect stops.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "psgt.h"

#define SEQ_SUB       120       // subticks a step
#define SEQ_CLOCK_SUB 20        // subticks a MIDI clock

enum { SEQ_STOP, SEQ_PLAY, SEQ_PAUSE };

typedef struct {
    // start sound snd now, with a and b as the step has them; note: its MIDI
    // note (melodic sounds); batch: the same for every sound of one slot
    bool (*trigger)(void *ctx, int snd, int a, int b, int note, uint32_t batch, uint32_t step_us);
    void (*midi)(void *ctx, const uint8_t *m, int n);       // MIDI out
} seq_io_t;

typedef struct {
    int8_t note;                // the note on, -1 none
    uint8_t ch;
    bool by_pos;                // off at off_pos (playing) or at off_us
    uint32_t off_pos;
    uint64_t off_us;
} seq_note_t;

typedef struct {
    project_t *p;
    const seq_io_t *io;
    void *ctx;
    // settings (the menu's)
    bool midi_notes, midi_clock, follow;
    // the transport
    uint8_t state;              // SEQ_*
    bool ext;                   // following an outside MIDI clock
    uint8_t pat, chain_pos;     // the pattern playing, and where in the chain
    uint8_t step, sub;          // the playhead
    uint32_t pos;               // subticks since the start
    uint32_t acc;
    uint32_t m;                 // steps begun since the start
    bool slot_done;             // this step's slot has passed
    bool started;               // a step has begun since the start
    // a pattern or chain waiting for the pattern's end
    bool pend;
    uint8_t pend_len, pend_chain[CHAIN_MAX];
    // effects
    uint8_t held_fx;            // held now (FX_*), 0 none
    uint8_t fx;                 // in force: the held one, or the one recorded on this step
    uint32_t fx_n;              // slots since it began
    uint8_t fx_anchor;          // the step the last slot before it played
    uint32_t fx_t;              // subticks since it began
    uint32_t brake_ph, brake_k;
    uint8_t last_src;           // the step the last slot played (the screen lights it)
    uint32_t rnd;
    uint16_t skip[NSTEP];       // sounds just recorded ahead of the playhead: not started again there
    uint32_t batch;
    bool dirty;                 // it changed the project (recording, a new chain)
    // writing (set by the controls)
    bool writing;
    uint8_t cur_snd;
    // what the effects do to the sound, for the synth
    int8_t mod_octave;
    bool mod_chop, mod_mute_drums, mod_mute_tunes;
    uint16_t mod_brake;
    // time, the notes sent, the outside clock
    uint64_t now;
    seq_note_t mnote[NSOUND];
    uint32_t ext_clocks;        // clocks since its start or continue
    uint32_t ext_iv;            // microseconds between clocks, averaged
    uint64_t ext_last;          // when the last came
    uint32_t sent;              // MIDI messages sent
} seq_t;

void seq_init(seq_t *s, project_t *p, const seq_io_t *io, void *ctx);
void seq_run(seq_t *s, uint32_t dt_us);         // time passes
void seq_play(seq_t *s);        // from step 1 of the pattern, or the chain's start
void seq_stop(seq_t *s);
void seq_pause(seq_t *s);       // stop where it is, or carry on from there
void seq_midi_in(seq_t *s, const uint8_t *m, int n);   // clock, start, stop, continue, song position
void seq_hold_fx(seq_t *s, int fx);             // 0: let go
void seq_pick(seq_t *s, int pat);               // that pattern next, on its own
void seq_chain(seq_t *s, const uint8_t *list, int n);   // that chain next
// writing while it plays: snd on the step nearest to late_us ago; the step,
// or -1 (not playing)
int seq_record(seq_t *s, int snd, int note_ofs, uint32_t late_us);
// play snd now (a pad, a key, a note): note is its MIDI note; send: its
// MIDI note out too (not for a note that came in over MIDI)
bool seq_live(seq_t *s, int snd, int a, int b, int note, bool send);
// play a step of the pattern now, as the sequencer would (its sounds on one step)
void seq_audition(seq_t *s, int step);
void seq_notes_off(seq_t *s);
uint32_t seq_step_us(const seq_t *s);
int seq_bpm(const seq_t *s);    // the tempo it plays at (an outside clock's when following)
int seq_slot_sub(const seq_t *s, int step);     // where step's slot falls, 0 or the swing
// the MIDI note a step plays for melodic sound snd
static inline int seq_note(int snd, int ofs) { return SOUNDS[snd].root + ofs; }
