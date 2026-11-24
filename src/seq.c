// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// seq.c -- the sequencer (seq.h).
//
// Effects. While one is in force, the slots play other steps than the
// playhead's, or at other times. When it begins it notes the step the last
// slot before it played (fx_anchor). Then, at the slot j after it (j from 0):
//   ROLL         the anchor step, 4 times a step (every 30 subticks), no swing
//   REPEAT 1/n   the anchor step, every 1, 2 or 4 steps from the anchor's slot
//   LOOP n       the n steps up to the anchor, over and over
//   REVERSE      the steps before the anchor, backwards
//   RANDOM       a random step
//   DOUBLE TIME  the steps after the anchor, two a step (at 0 and 60), no swing
//   HALF TIME    the steps after the anchor, one every second slot
//   SLOW STOP    the steps after the anchor, slowing to a stop over 4 steps
//                (a beat), the sound's pitch with them (mod_brake)
// and the rest play the playhead's step and change the sound: OCTAVE UP and
// DOWN, CHOP (shut for 30 subticks of every 60), NO DRUMS and NO TUNES
// (those sounds aren't started).
//
// An effect held while writing is recorded on each step that begins while
// it is held, in the current sound's lane. A step with an effect recorded
// plays as if that effect were held over it (the lowest sound's, if more
// than one has one there).
#include <string.h>

#include "seq.h"

static void midi(seq_t *s, uint8_t a, uint8_t b, uint8_t c, int n) {
    const uint8_t m[3] = {a, b, c};
    s->io->midi(s->ctx, m, n);
    s->sent++;
}

static void note_off(seq_t *s, int snd) {
    seq_note_t *mn = &s->mnote[snd];
    if (mn->note < 0) return;
    midi(s, (uint8_t)(0x80 | mn->ch), (uint8_t)mn->note, 0, 3);
    mn->note = -1;
}

void seq_notes_off(seq_t *s) {
    for (int i = 0; i < NSOUND; i++) note_off(s, i);
}

uint32_t seq_step_us(const seq_t *s) {
    if (s->ext && s->ext_iv) return s->ext_iv * 6;
    return 15000000u / s->p->bpm;
}

int seq_bpm(const seq_t *s) {
    if (s->ext && s->ext_iv) return (int)((2500000u + s->ext_iv / 2) / s->ext_iv);   // 60e6 / (24 * iv)
    return s->p->bpm;
}

int seq_slot_sub(const seq_t *s, int step) {
    if (!(step & 1)) return 0;
    const int fx = s->fx;
    if (fx == FX_ROLL || fx == FX_DOUBLE || fx == FX_BRAKE) return 0;
    return s->p->swing * SEQ_SUB / 100;
}

static uint32_t rnd(seq_t *s) {     // xorshift: the same order each time, for the tests
    uint32_t x = s->rnd;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return s->rnd = x;
}

static int wrap16(int v) { return ((v % NSTEP) + NSTEP) % NSTEP; }

// ---- starting sounds ----------------------------------------------------------------
static bool muted(const seq_t *s, int snd) {
    return snd < NDRUM ? s->fx == FX_NO_DRUMS : s->fx == FX_NO_TUNES;
}

static bool start(seq_t *s, int snd, int a, int b, int note, uint32_t batch, int gate_sub, bool send) {
    const bool ok = s->io->trigger(s->ctx, snd, a, b, note, batch, seq_step_us(s));
    if (send && s->midi_notes) {
        note_off(s, snd);
        seq_note_t *mn = &s->mnote[snd];
        int n = snd < NDRUM ? SOUNDS[snd].midi_note : note + 12 * s->mod_octave;
        if (n < 0) n = 0;
        if (n > 127) n = 127;
        mn->ch = (uint8_t)(snd < NDRUM ? 9 : snd - NDRUM);
        mn->note = (int8_t)n;
        midi(s, (uint8_t)(0x90 | mn->ch), (uint8_t)n, 100, 3);
        if (s->state == SEQ_PLAY) {
            mn->by_pos = true;
            mn->off_pos = s->pos + (uint32_t)gate_sub;
        } else {
            mn->by_pos = false;
            mn->off_us = s->now + seq_step_us(s);
        }
    }
    return ok;
}

// a slot: the sounds that are on at step src of the pattern playing
static void fire(seq_t *s, int src, int gate_sub) {
    src = wrap16(src);
    s->last_src = (uint8_t)src;
    const uint32_t batch = ++s->batch;
    const project_t *p = s->p;
    for (int snd = 0; snd < NSOUND; snd++) {
        const cell_t *c = &p->pat[s->pat].c[src][snd];
        if (!(c->flags & CELL_ON)) continue;
        if (s->skip[src] & (1u << snd)) {
            s->skip[src] &= (uint16_t)~(1u << snd);
            continue;
        }
        if (muted(s, snd)) continue;
        const int a = c->flags & CELL_LOCK_A ? c->a : p->a[snd];
        const int b = c->flags & CELL_LOCK_B ? c->b : p->b[snd];
        start(s, snd, a, b, snd_melodic(snd) ? seq_note(snd, c->note) : 0, batch, gate_sub, true);
    }
}

void seq_audition(seq_t *s, int step) {
    const uint32_t batch = ++s->batch;
    const project_t *p = s->p;
    for (int snd = 0; snd < NSOUND; snd++) {
        const cell_t *c = &p->pat[s->pat].c[step][snd];
        if (!(c->flags & CELL_ON) || muted(s, snd)) continue;
        const int a = c->flags & CELL_LOCK_A ? c->a : p->a[snd];
        const int b = c->flags & CELL_LOCK_B ? c->b : p->b[snd];
        start(s, snd, a, b, snd_melodic(snd) ? seq_note(snd, c->note) : 0, batch, SEQ_SUB, true);
    }
}

bool seq_live(seq_t *s, int snd, int a, int b, int note, bool send) {
    if (muted(s, snd)) return false;
    return start(s, snd, a, b, note, ++s->batch, SEQ_SUB, send);
}

// ---- effects -------------------------------------------------------------------------
static int fx_recorded(const seq_t *s) {
    const cell_t *row = s->p->pat[s->pat].c[s->step];
    for (int snd = 0; snd < NSOUND; snd++)
        if (row[snd].fx) return row[snd].fx;
    return 0;
}

static void fx_update(seq_t *s) {
    const int want = s->held_fx ? s->held_fx : s->state == SEQ_PLAY ? fx_recorded(s) : 0;
    if (want == s->fx) return;
    s->fx = (uint8_t)want;
    s->fx_n = 0;
    s->fx_anchor = s->last_src;
    s->fx_t = 0;
    s->brake_ph = (s->slot_done ? s->sub : 0) * 256u;
    s->brake_k = 0;
}

static void mods(seq_t *s) {
    const int fx = s->fx;
    s->mod_octave = (int8_t)(fx == FX_OCT_UP ? 1 : fx == FX_OCT_DOWN ? -1 : 0);
    s->mod_mute_drums = fx == FX_NO_DRUMS;
    s->mod_mute_tunes = fx == FX_NO_TUNES;
    s->mod_chop = false;
    if (fx == FX_CHOP) {
        if (s->state == SEQ_PLAY) {
            s->mod_chop = s->sub % 60 >= 30;
        } else {
            const uint32_t half = seq_step_us(s) / 2;
            s->mod_chop = half && (s->now / half) % 2 == 1;
        }
    }
    s->mod_brake = 256;
    if (fx == FX_BRAKE && s->state == SEQ_PLAY)
        s->mod_brake = (uint16_t)(s->fx_t >= 4 * SEQ_SUB ? 0 : 256 - s->fx_t * 256 / (4 * SEQ_SUB));
}

// ---- the playhead ----------------------------------------------------------------------
static void next_pattern(seq_t *s) {
    project_t *p = s->p;
    if (s->pend) {
        memcpy(p->chain, s->pend_chain, s->pend_len);
        p->chain_len = s->pend_len;
        s->pend = false;
        s->chain_pos = 0;
        s->dirty = true;
    } else {
        s->chain_pos = (uint8_t)((s->chain_pos + 1) % p->chain_len);
    }
    s->pat = p->chain[s->chain_pos];
}

static void begin_step(seq_t *s) {
    if (s->started && s->step == 0) next_pattern(s);
    s->started = true;
    s->m++;
    s->slot_done = false;
    fx_update(s);
    if (s->held_fx && s->writing) {         // the held effect, recorded on this step
        s->p->pat[s->pat].c[s->step][s->cur_snd].fx = s->held_fx;
        s->dirty = true;
    }
}

static void slots(seq_t *s) {
    const int fx = s->fx, sub = s->sub, anchor = s->fx_anchor;
    const uint32_t j = s->fx_n;             // slots since the effect began
    if (fx == FX_ROLL) {
        if (sub % 30 == 0) fire(s, anchor, 30);
        if (sub == 0) s->slot_done = true;
    } else if (fx == FX_DOUBLE) {
        if (sub == 0 || sub == 60) fire(s, anchor + 1 + (int)(s->fx_n++ % NSTEP), 60);
        if (sub == 0) s->slot_done = true;
    } else if (fx == FX_BRAKE) {
        const uint32_t r = s->fx_t >= 4 * SEQ_SUB ? 0 : 256 - s->fx_t * 256 / (4 * SEQ_SUB);
        s->brake_ph += r;
        const uint32_t k = s->brake_ph / (SEQ_SUB * 256);
        if (k > s->brake_k) {
            s->brake_k = k;
            fire(s, anchor + (int)(k % NSTEP), SEQ_SUB);
        }
        if (sub == 0) s->slot_done = true;
    } else if (sub == seq_slot_sub(s, s->step)) {
        s->slot_done = true;
        int src = s->step;
        switch (fx) {
        case FX_REP1: src = anchor; break;
        case FX_REP2: src = (j + 1) % 2 == 0 ? anchor : -100; break;
        case FX_REP4: src = (j + 1) % 4 == 0 ? anchor : -100; break;
        case FX_LOOP4: src = anchor - 3 + (int)(j % 4); break;
        case FX_LOOP2: src = anchor - 1 + (int)(j % 2); break;
        case FX_REVERSE: src = anchor - 1 - (int)(j % NSTEP); break;
        case FX_RANDOM: src = (int)(rnd(s) % NSTEP); break;
        case FX_HALF: src = j % 2 == 0 ? anchor + 1 + (int)((j / 2) % NSTEP) : -100; break;
        }
        if (src > -100) fire(s, src, fx == FX_HALF ? 2 * SEQ_SUB : SEQ_SUB);
        s->fx_n++;
    }
    if (sub == seq_slot_sub(s, s->step)) s->skip[s->step] = 0;
}

static void subtick(seq_t *s) {
    for (int i = 0; i < NSOUND; i++)        // notes whose step has ended
        if (s->mnote[i].note >= 0 && s->mnote[i].by_pos && (int32_t)(s->pos - s->mnote[i].off_pos) >= 0) note_off(s, i);
    if (s->sub == 0) begin_step(s);
    if (!s->ext && s->midi_clock && s->sub % SEQ_CLOCK_SUB == 0) midi(s, 0xF8, 0, 0, 1);
    slots(s);
    mods(s);
    s->pos++;
    s->fx_t++;
    if (++s->sub == SEQ_SUB) {
        s->sub = 0;
        s->step = (uint8_t)((s->step + 1) % NSTEP);
    }
}

// ---- the transport ---------------------------------------------------------------------
void seq_init(seq_t *s, project_t *p, const seq_io_t *io, void *ctx) {
    memset(s, 0, sizeof *s);
    s->p = p;
    s->io = io;
    s->ctx = ctx;
    s->midi_notes = s->midi_clock = s->follow = true;
    s->pat = p->chain[0];
    s->last_src = NSTEP - 1;
    s->rnd = 0x2545F491u;
    s->mod_brake = 256;
    for (int i = 0; i < NSOUND; i++) s->mnote[i].note = -1;
}

static void rewind(seq_t *s) {
    project_t *p = s->p;
    if (s->pend) {
        memcpy(p->chain, s->pend_chain, s->pend_len);
        p->chain_len = s->pend_len;
        s->pend = false;
        s->dirty = true;
    }
    s->chain_pos = 0;
    s->pat = p->chain[0];
    s->step = s->sub = 0;
    s->pos = s->acc = s->m = 0;
    s->started = s->slot_done = false;
    s->last_src = NSTEP - 1;
    s->fx = 0;
    memset(s->skip, 0, sizeof s->skip);
}

void seq_play(seq_t *s) {
    seq_notes_off(s);
    rewind(s);
    s->state = SEQ_PLAY;
    s->ext = false;
    if (s->midi_clock) midi(s, 0xFA, 0, 0, 1);      // Start, then the first clock with the first step
    subtick(s);
}

void seq_stop(seq_t *s) {
    seq_notes_off(s);
    if (s->state != SEQ_STOP && s->midi_clock && !s->ext) midi(s, 0xFC, 0, 0, 1);
    s->state = SEQ_STOP;
    s->ext = false;
    rewind(s);                  // what plays next: the chain's start
    fx_update(s);
    mods(s);
}

// paused, it carries on from the start of the next step
static void snap_to_next_step(seq_t *s) {
    s->acc = 0;
    if (s->sub == 0) return;                // the next subtick starts a step already
    s->pos += SEQ_SUB - s->sub;
    s->sub = 0;
    s->step = (uint8_t)((s->step + 1) % NSTEP);
}

static uint32_t song_pos(const seq_t *s) {      // in sixteenths, for MIDI's song position
    int cp = s->chain_pos;
    if (s->step == 0 && s->started) cp = (cp + 1) % s->p->chain_len;
    return (uint32_t)cp * NSTEP + s->step;
}

void seq_pause(seq_t *s) {
    if (s->state == SEQ_PLAY) {
        seq_notes_off(s);
        if (s->midi_clock && !s->ext) midi(s, 0xFC, 0, 0, 1);
        s->state = SEQ_PAUSE;
        s->ext = false;
        snap_to_next_step(s);
        mods(s);
    } else if (s->state == SEQ_PAUSE) {
        const uint32_t sp = song_pos(s);
        if (s->midi_clock) {
            midi(s, 0xF2, (uint8_t)(sp & 0x7F), (uint8_t)(sp >> 7 & 0x7F), 3);
            midi(s, 0xFB, 0, 0, 1);
        }
        s->state = SEQ_PLAY;
        subtick(s);
    } else {
        seq_play(s);
    }
}

void seq_run(seq_t *s, uint32_t dt) {
    s->now += dt;
    for (int i = 0; i < NSOUND; i++)        // notes played while stopped: off after a step
        if (s->mnote[i].note >= 0 && !s->mnote[i].by_pos && s->now >= s->mnote[i].off_us) note_off(s, i);
    if (s->state == SEQ_PLAY) {
        if (s->ext) {
            if (s->now - s->ext_last > 2000000) {   // the outside clock stopped coming
                seq_stop(s);
            } else if (s->ext_clocks && s->ext_iv) {
                const uint32_t limit = s->ext_clocks * SEQ_CLOCK_SUB;
                s->acc += dt * SEQ_CLOCK_SUB;
                while (s->acc >= s->ext_iv) {
                    if (s->pos >= limit) {
                        s->acc = 0;
                        break;
                    }
                    s->acc -= s->ext_iv;
                    subtick(s);
                }
            }
        } else {
            s->acc += dt * s->p->bpm;
            while (s->acc >= 125000u) {             // 60e6 / 480: a subtick at 1 BPM
                s->acc -= 125000u;
                subtick(s);
            }
        }
    }
    mods(s);
}

void seq_midi_in(seq_t *s, const uint8_t *m, int n) {
    if (n < 1) return;
    switch (m[0]) {
    case 0xF8: {                                    // clock
        const uint64_t iv = s->now - s->ext_last;
        if (s->ext_last && iv > 0 && iv < 250000) s->ext_iv = s->ext_iv ? (uint32_t)((s->ext_iv * 3u + iv) / 4) : (uint32_t)iv;
        s->ext_last = s->now;
        if (s->state == SEQ_PLAY && s->ext) {
            s->ext_clocks++;
            const uint32_t want = (s->ext_clocks - 1) * SEQ_CLOCK_SUB;
            while (s->pos <= want) subtick(s);
            s->acc = 0;
        }
        break;
    }
    case 0xFA:                                      // start
        if (!s->follow) break;
        seq_notes_off(s);
        rewind(s);
        s->state = SEQ_PLAY;
        s->ext = true;
        s->ext_clocks = 0;
        s->ext_last = s->now;
        break;
    case 0xFB:                                      // continue
        if (!s->follow || s->state == SEQ_PLAY) break;
        if (s->state == SEQ_STOP) rewind(s);
        s->state = SEQ_PLAY;
        s->ext = true;
        s->ext_clocks = s->pos / SEQ_CLOCK_SUB;
        s->ext_last = s->now;
        break;
    case 0xFC:                                      // stop
        if (s->ext) seq_stop(s);
        break;
    case 0xF2: {                                    // song position, in sixteenths
        if (!s->follow || n < 3 || s->state == SEQ_PLAY) break;
        const uint32_t sp = (uint32_t)m[1] | (uint32_t)m[2] << 7;
        rewind(s);
        s->chain_pos = (uint8_t)((sp / NSTEP) % s->p->chain_len);
        s->pat = s->p->chain[s->chain_pos];
        s->step = (uint8_t)(sp % NSTEP);
        s->pos = sp * SEQ_SUB;
        s->state = SEQ_PAUSE;
        break;
    }
    }
}

void seq_hold_fx(seq_t *s, int fx) {
    s->held_fx = (uint8_t)fx;
    fx_update(s);
    mods(s);
}

void seq_pick(seq_t *s, int pat) {
    const uint8_t one = (uint8_t)pat;
    seq_chain(s, &one, 1);
}

void seq_chain(seq_t *s, const uint8_t *list, int n) {
    if (n < 1) return;
    if (n > CHAIN_MAX) n = CHAIN_MAX;
    if (s->state == SEQ_PLAY) {
        memcpy(s->pend_chain, list, (size_t)n);
        s->pend_len = (uint8_t)n;
        s->pend = true;
        return;
    }
    memcpy(s->p->chain, list, (size_t)n);
    s->p->chain_len = (uint8_t)n;
    s->chain_pos = 0;
    s->pat = list[0];
    s->pend = false;
    s->dirty = true;
}

int seq_record(seq_t *s, int snd, int note_ofs, uint32_t late_us) {
    if (s->state != SEQ_PLAY) return -1;
    const uint32_t sub_us = seq_step_us(s) / SEQ_SUB;
    const int back = sub_us ? (int)(late_us / sub_us) : 0;
    const int cur = s->step * SEQ_SUB + s->sub;     // where the playhead is, in this pattern
    const int at = cur - (back > SEQ_SUB ? SEQ_SUB : back);
    // the slots either side of `at`
    int k = (int)((at + NSTEP * SEQ_SUB) / SEQ_SUB) - NSTEP;      // the step `at` is in (may be -1)
    int prev = k * SEQ_SUB + seq_slot_sub(s, wrap16(k));
    if (prev > at) {
        k--;
        prev = k * SEQ_SUB + seq_slot_sub(s, wrap16(k));
    }
    const int next = (k + 1) * SEQ_SUB + seq_slot_sub(s, wrap16(k + 1));
    const bool ahead = next - at < at - prev;
    const int step = wrap16(ahead ? k + 1 : k);
    cell_t *c = &s->p->pat[s->pat].c[step][snd];
    c->flags |= CELL_ON;
    c->note = (int8_t)note_ofs;
    s->dirty = true;
    if (ahead && next > cur) s->skip[step] |= (uint16_t)(1u << snd);    // it played just now: not again there
    return step;
}
