// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// synth.c -- the 16 sounds, made on the SN76489 (synth.h). Every sound is
// worked out here, tick by tick (2 ms): its pitch, its volume and, for the
// noise, its kind. There are no samples.
//
// Volumes are the chip's attenuation, 2 dB a step (0 loudest, 15 off), kept
// in 256ths of a step so that fades are smooth. Pitches are in 16ths of a
// semitone (MIDI note * 16), turned into the chip's tone period by a table.
#include <string.h>

#include "psgt.h"
#include "synth.h"

#define PSG_CLOCK 3579545
#define FLOOR16   719           // the lowest tone, period 1023 (109 Hz), in 16ths of a semitone
#define MS(x)     ((x) / 2)     // milliseconds to ticks
#define Q         256           // a volume step

enum { S_KICK, S_SNARE, S_HAT, S_OHAT, S_CLAP, S_LTOM, S_HTOM, S_BLIP,
       S_BASS, S_LEAD, S_PLUCK, S_ARPMAJ, S_ARPMIN, S_CHORD, S_SWEEP, S_PAD };

const chord_t CHORDS[16] = {
    {"MAJ", 3, {0, 4, 7}},     {"MIN", 3, {0, 3, 7}},     {"7", 4, {0, 4, 7, 10}},  {"MA7", 4, {0, 4, 7, 11}},
    {"MI7", 4, {0, 3, 7, 10}}, {"SU2", 3, {0, 2, 7}},     {"SU4", 3, {0, 5, 7}},    {"DIM", 3, {0, 3, 6}},
    {"AUG", 3, {0, 4, 8}},     {"6", 4, {0, 4, 7, 9}},    {"MI6", 4, {0, 3, 7, 9}}, {"AD9", 4, {0, 4, 7, 14}},
    {"9", 4, {0, 4, 10, 14}},  {"5TH", 3, {0, 7, 12}},    {"OCT", 2, {0, 12}},      {"OPN", 3, {0, 7, 16}},
};

// ---- pitch -------------------------------------------------------------------------
// The tone period (in 16ths) of each 16th of a semitone in the octave from
// MIDI note 33 (55 Hz); other octaves are a shift.
static uint16_t period_q4[192];

static void periods_init(void) {
    float f = 55.0f;
    const float step = 1.00361666f;         // 2^(1/192)
    for (int i = 0; i < 192; i++) {
        period_q4[i] = (uint16_t)((float)PSG_CLOCK * 16.0f / (32.0f * f) + 0.5f);
        f *= step;
    }
}

unsigned synth_period(int p16) {
    int rel = p16 - 33 * 16;
    if (rel < 0) return 1023;
    const int oct = rel / 192, idx = rel % 192;
    if (oct > 12) return 1;
    unsigned p = (period_q4[idx] + (8u << oct)) >> (oct + 4);
    if (p < 1) p = 1;
    if (p > 1023) p = 1023;
    return p;
}

// ---- helpers -------------------------------------------------------------------------
// a volume (Q steps) along a line from a0 at tick t0 to a1 at t1
static int ramp(int t, int t0, int t1, int a0, int a1) {
    if (t <= t0) return a0 * Q;
    if (t >= t1) return a1 * Q;
    return a0 * Q + (a1 - a0) * Q * (t - t0) / (t1 - t0);
}

static const int8_t SINE[32] = {0,  12,  24,  36,  45,  53,  59,  63,  64,  63,  59,  53,  45,  36,  24,  12,
                                0, -12, -24, -36, -45, -53, -59, -63, -64, -63, -59, -53, -45, -36, -24, -12};

static uint8_t noise_kind(int a) {          // a hat's or snare's TONE: white high, white lower, metallic
    return a <= 5 ? 0xE4 : a <= 10 ? 0xE5 : 0xE0;
}

// ---- the sounds, one channel each tick ---------------------------------------------
// p16: the pitch (tones), vol: the volume (Q steps). False: it has finished.
static bool render(synth_t *sy, chan_t *c, int *p16, int *vol) {
    const int t = (int)c->age, a = c->a, b = c->b, n = c->note;
    switch (c->snd) {
    case S_KICK: {                          // a falling tone
        const int len = MS(50 + b * 10);
        *p16 = FLOOR16 + c->v0;
        c->v0 = c->v0 * 216 / 256;
        *vol = ramp(t, MS(14), len, 0, 15);
        return t < len;
    }
    case S_SNARE:
        if (c->role == ROLE_BODY) {         // the snare's tone
            *p16 = (52 + a) * 16 + c->v0;
            c->v0 = c->v0 * 200 / 256;
            *vol = ramp(t, 0, MS(70), 1, 15);
            return t < MS(70);
        } else {                            // its noise
            const int len = MS(60 + b * 16);
            *vol = ramp(t, MS(6), len, 0, 15);
            return t < len;
        }
    case S_HAT: {
        const int len = MS(16 + b * 6);
        *vol = ramp(t, 0, len, 2, 15);
        return t < len;
    }
    case S_OHAT: {
        const int len = MS(100 + b * 30);
        *vol = ramp(t, MS(4), len, 2, 15);
        return t < len;
    }
    case S_CLAP: {                          // three bursts of noise, then its tail
        const int ms = t * 2, gap = 3 + a, burst = 4, tail = 2 * (burst + gap), len = 60 + b * 20;
        if (ms < tail) *vol = (ms % (burst + gap)) < burst ? 0 : 15 * Q;
        else *vol = ramp(ms, tail, tail + len, 1, 15);
        return ms < tail + len;
    }
    case S_LTOM:
    case S_HTOM: {
        const int len = MS(100 + b * 25);
        *p16 = (c->snd == S_LTOM ? 48 * 16 : 57 * 16) + a * 8 + c->v0;
        c->v0 = c->v0 * 243 / 256;
        *vol = ramp(t, MS(4), len, 0, 15);
        return t < len;
    }
    case S_BLIP: {                          // a short square that jumps an octave
        const int len = MS(10 + b * 6);
        *p16 = (72 + a) * 16 + (t < MS(6) ? 0 : 192);
        *vol = ramp(t, 0, len, 2, 6);
        return t < len;
    }
    case S_BASS: {                          // a held note that starts a little sharp
        const int len = MS(30 + a * 15);
        *p16 = n * 16 + c->v0;
        c->v0 = c->v0 * 180 / 256;
        *vol = t < len ? ramp(t, 0, len, 0, 2) : ramp(t, len, len + MS(24), 2, 15);
        return t < len + MS(24);
    }
    case S_LEAD: {                          // a held note with vibrato
        const int len = MS(40 + a * 30);
        int v = ramp(t < len ? t : len, 0, MS(200), 1, 3);
        if (t >= len) v = ramp(t, len, len + MS(60), v / Q, 15);
        *vol = v;
        *p16 = n * 16;
        if (t > MS(120)) *p16 += SINE[(t * 32 / MS(84)) & 31] * b * 2 / 64;
        return t < len + MS(60);
    }
    case S_PLUCK: {                         // a fading pluck, and echoes three steps apart
        const int len = MS(40 + a * 20), echoes = b / 4;
        int d = (int)c->step_ticks * 3;
        if (d < 1) d = 1;
        int k = t / d;
        if (k > echoes) k = echoes;
        const int tl = t - k * d;
        *p16 = n * 16 + (tl < MS(4) ? 192 : 0);
        *vol = ramp(tl, 0, len, 3 * k, 15);
        return k < echoes || tl < len;
    }
    case S_ARPMAJ:
    case S_ARPMIN:
    case S_CHORD: {                         // a note's chord, a note at a time
        static const int8_t MAJ[4] = {0, 4, 7, 12}, MIN[4] = {0, 3, 7, 12};
        const int len = MS(60 + b * 30);
        int k, semi;
        if (c->snd == S_CHORD) {
            const chord_t *ch = &CHORDS[a & 15];
            k = (t / MS(14)) % ch->n;
            semi = ch->semis[k];
        } else {
            int each = MS(90 - a * 5);
            if (each < 1) each = 1;
            k = (t / each) % 4;
            semi = c->snd == S_ARPMAJ ? MAJ[k] : MIN[k];
        }
        *p16 = (n + semi) * 16;
        *vol = t < len ? 1 * Q : ramp(t, len, len + MS(40), 1, 15);
        return t < len + MS(40);
    }
    case S_SWEEP: {                         // a slide up or down from the note
        const int len = MS(40 + b * 40), semis = (a - 16) * 2;
        *p16 = n * 16 + semis * 16 * (t < len ? t : len) / len;
        *vol = ramp(t, 0, len, 1, 15);
        return t < len;
    }
    case S_PAD: {
        if (c->role == ROLE_CLOCK) {        // tone 3, silent: its pitch sets the noise's
            const chan_t *m = &sy->ch[3];
            *p16 = (n + 36) * 16;
            *vol = 15 * Q;
            return m->snd == S_PAD && m->serial == c->serial;
        }
        const chan_t *k = &sy->ch[2];
        if (c->clock && !(k->snd == S_PAD && k->role == ROLE_CLOCK && k->serial == c->serial)) {
            c->clock = false;               // tone 3 went to another sound: a plain noise from now on
            sy->nctl = 0xE5;
            sy->nctl_new = true;
        }
        const int att = MS(a * 100), rel = MS(100 + b * 100);
        *vol = t < att ? ramp(t, 0, att, 15, 3) : ramp(t, att, att + rel, 3, 15);
        return t < att + rel;
    }
    }
    return false;
}

// ---- channels ------------------------------------------------------------------------
static bool takeable(const synth_t *sy, int c, int snd, uint32_t batch) {
    const chan_t *ch = &sy->ch[c];
    return ch->snd < 0 || ch->snd == snd || ch->batch != batch;
}

// a tone channel for snd: its own, a free one (tone 3 last), or the oldest from an earlier step
static int pick_tone(const synth_t *sy, int snd, uint32_t batch) {
    for (int c = 0; c < 3; c++)
        if (sy->ch[c].snd == snd && sy->ch[c].role != ROLE_CLOCK) return c;
    for (int c = 0; c < 3; c++)
        if (sy->ch[c].snd < 0) return c;
    int best = -1;
    for (int c = 0; c < 3; c++)
        if (takeable(sy, c, snd, batch) && (best < 0 || sy->ch[c].serial < sy->ch[best].serial)) best = c;
    return best;
}

static void start(synth_t *sy, int c, int snd, int role, int a, int b, int note, uint32_t batch,
                  uint32_t step_us, uint32_t serial) {
    chan_t *ch = &sy->ch[c];
    memset(ch, 0, sizeof *ch);
    ch->snd = (int8_t)snd;
    ch->role = (uint8_t)role;
    ch->a = (uint8_t)a;
    ch->b = (uint8_t)b;
    ch->note = (int16_t)note;
    ch->batch = batch;
    ch->serial = serial;
    ch->step_ticks = step_us / SYNTH_TICK_US;
    switch (snd) {
    case S_KICK: ch->v0 = (64 + a) * 16 - FLOOR16; break;
    case S_SNARE: ch->v0 = role == ROLE_BODY ? 5 * 16 : 0; break;
    case S_LTOM:
    case S_HTOM: ch->v0 = 7 * 16; break;
    case S_BASS: ch->v0 = b * 8; break;
    }
}

bool synth_trigger(synth_t *sy, int snd, int a, int b, int note, uint32_t batch, uint32_t step_us) {
    const sound_def_t *d = &SOUNDS[snd];
    const uint32_t serial = ++sy->serial;
    if (d->need == NEED_NOISE) {
        if (!takeable(sy, 3, snd, batch)) return false;
        const chan_t *old = &sy->ch[3];
        if (old->snd == S_PAD && sy->ch[2].snd == S_PAD && sy->ch[2].role == ROLE_CLOCK &&
            sy->ch[2].serial == old->serial)
            sy->ch[2].snd = -1;             // the pad that had the noise lets its tone 3 go
        start(sy, 3, snd, ROLE_MAIN, a, b, note, batch, step_us, serial);
        switch (snd) {
        case S_SNARE: sy->nctl = (uint8_t)(a < 8 ? 0xE4 : 0xE5); break;
        case S_HAT:
        case S_OHAT: sy->nctl = noise_kind(a); break;
        case S_CLAP: sy->nctl = 0xE4; break;
        case S_PAD:
            if (sy->ch[2].snd < 0 || (sy->ch[2].snd == S_PAD && sy->ch[2].role == ROLE_CLOCK)) {
                start(sy, 2, snd, ROLE_CLOCK, a, b, note, batch, step_us, serial);
                sy->ch[3].clock = true;
                sy->nctl = 0xE7;            // white noise at tone 3's rate
            } else {
                sy->nctl = 0xE5;
            }
            break;
        }
        sy->nctl_new = true;
        if (snd == S_SNARE) {               // and a tone for its body, if there is one
            const int c = pick_tone(sy, snd, batch);
            if (c >= 0) start(sy, c, snd, ROLE_BODY, a, b, note, batch, step_us, serial);
        }
        return true;
    }
    const int c = pick_tone(sy, snd, batch);
    if (c < 0) return false;
    start(sy, c, snd, ROLE_MAIN, a, b, note, batch, step_us, serial);
    return true;
}

void synth_stop_all(synth_t *sy) {
    for (int c = 0; c < 4; c++) sy->ch[c].snd = -1;
}

void synth_stop_kind(synth_t *sy, bool drums) {
    for (int c = 0; c < 4; c++)
        if (sy->ch[c].snd >= 0 && (sy->ch[c].snd < NDRUM) == drums) sy->ch[c].snd = -1;
}

void synth_init(synth_t *sy) {
    memset(sy, 0, sizeof *sy);
    periods_init();
    synth_stop_all(sy);
    sy->brake = 256;
    sy->volume = VOL_DEFAULT;
    sy->nctl = 0xE4;
    synth_tick(sy);
}

void synth_tick(synth_t *sy) {
    uint16_t busy = 0;
    for (int c = 0; c < 4; c++) {
        chan_t *ch = &sy->ch[c];
        int p16 = FLOOR16, vol = 15 * Q;
        if (ch->snd >= 0) {
            if (!render(sy, ch, &p16, &vol)) {
                ch->snd = -1;
                vol = 15 * Q;
            } else {
                ch->age++;
                if (ch->role == ROLE_MAIN) busy |= (uint16_t)(1u << ch->snd);
            }
        }
        const bool melodic = ch->snd >= NDRUM;
        if (ch->snd >= 0 && melodic && sy->octave) {        // the octave effects, kept inside the chip's range
            p16 += sy->octave * 192;
            while (p16 < FLOOR16) p16 += 192;
        }
        int att = (vol + Q / 2) / Q;
        unsigned per = synth_period(p16);
        if (sy->brake < 256) {                              // the brake: everything slows and drops
            if (c < 3) {
                const unsigned slow = sy->brake ? per * 256u / sy->brake : 2000u;
                if (slow > 1023) att = 15;
                else per = slow;
            } else {
                att += (256 - sy->brake) / 16;
            }
        }
        if (ch->snd >= 0 && ((ch->snd < NDRUM && sy->mute_drums) || (melodic && sy->mute_tunes))) att = 15;
        if (sy->chop_shut) att = 15;
        att += 15 - (sy->volume > 15 ? 15 : sy->volume);
        if (att > 15) att = 15;
        if (att < 0) att = 0;
        if (c < 3) {
            sy->bytes[3 * c + 0] = (uint8_t)(0x80 | c << 5 | (per & 15));
            sy->bytes[3 * c + 1] = (uint8_t)((per >> 4) & 0x3F);
            sy->bytes[3 * c + 2] = (uint8_t)(0x90 | c << 5 | att);
        } else {
            sy->bytes[9] = (uint8_t)(0xF0 | att);
        }
    }
    sy->busy = busy;
}

bool synth_take_nctl(synth_t *sy, uint8_t *nctl) {
    if (!sy->nctl_new) return false;
    sy->nctl_new = false;
    *nctl = sy->nctl;
    return true;
}
