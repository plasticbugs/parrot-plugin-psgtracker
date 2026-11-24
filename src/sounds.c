// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// sounds.c -- the 16 sounds' table, the effects' names, and a new project.
// How each sound is made is in synth.c.
#include <stdio.h>
#include <string.h>

#include "psgt.h"
#include "songs.h"
#include "synth.h"

//   name        code need        A        B        max     defaults  root lo  hi  drum note
const sound_def_t SOUNDS[NSOUND] = {
    {"KICK",     "KK", NEED_TONE,  "PITCH", "DECAY", 31, 31, 12, 12, 0, 0, 0, 36},
    {"SNARE",    "SN", NEED_NOISE, "TONE",  "SNAP",  15, 15, 6, 7, 0, 0, 0, 38},
    {"HAT",      "HH", NEED_NOISE, "TONE",  "DECAY", 15, 15, 3, 5, 0, 0, 0, 42},
    {"OPEN HAT", "OH", NEED_NOISE, "TONE",  "DECAY", 15, 15, 3, 6, 0, 0, 0, 46},
    {"CLAP",     "CP", NEED_NOISE, "SPRD",  "DECAY", 15, 15, 6, 6, 0, 0, 0, 39},
    {"LOW TOM",  "LT", NEED_TONE,  "PITCH", "DECAY", 31, 15, 10, 8, 0, 0, 0, 45},
    {"HIGH TOM", "HT", NEED_TONE,  "PITCH", "DECAY", 31, 15, 10, 8, 0, 0, 0, 50},
    {"BLIP",     "BL", NEED_TONE,  "PITCH", "LEN",   31, 15, 16, 4, 0, 0, 0, 56},
    {"BASS",     "BS", NEED_TONE,  "LEN",   "PUNCH", 31, 15, 10, 6, 48, -3, 24, 0},
    {"LEAD",     "LD", NEED_TONE,  "LEN",   "VIB",   31, 15, 12, 5, 72, -12, 12, 0},
    {"PLUCK",    "PL", NEED_TONE,  "DECAY", "ECHO",  31, 15, 12, 6, 72, -12, 12, 0},
    {"ARP MAJ",  "MJ", NEED_TONE,  "SPEED", "LEN",   15, 31, 8, 10, 60, -12, 12, 0},
    {"ARP MIN",  "MN", NEED_TONE,  "SPEED", "LEN",   15, 31, 8, 10, 60, -12, 12, 0},
    {"CHORD",    "CH", NEED_TONE,  "KIND",  "LEN",     15, 31, 0, 8, 60, -12, 12, 0},
    {"SWEEP",    "SW", NEED_TONE,  "AMT",   "TIME",  31, 15, 24, 6, 60, -12, 12, 0},
    {"HISS PAD", "PD", NEED_NOISE, "ATK",   "REL",   15, 15, 6, 8, 60, -12, 12, 0},
};

const char *const FX_NAME[NFX + 1] = {
    "NONE",        "ROLL",      "REPEAT 1/16", "REPEAT 1/8", "REPEAT 1/4", "LOOP 4",    "LOOP 2",
    "REVERSE",     "RANDOM",    "DOUBLE TIME", "HALF TIME",  "OCTAVE UP",  "OCTAVE DOWN", "CHOP",
    "SLOW STOP",   "NO DRUMS",  "NO TUNES",
};
const char *const FX_CODE[NFX + 1] = {
    "  ", "RL", "R1", "R2", "R4", "L4", "L2", "RV", "SC", "X2", "/2", "O+", "O-", "CH", "BR", "ND", "NT",
};

void note_name(int midi, char out[5]) {
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (midi < 0) midi = 0;
    if (midi > 127) midi = 127;
    snprintf(out, 5, "%s%d", N[midi % 12], midi / 12 - 1);
}

void param_text(int snd, int which, int v, char out[4]) {
    if (snd == 13 && which == 0) {      // CHORD's A is the kind of chord
        snprintf(out, 4, "%s", CHORDS[v & 15].name);
        return;
    }
    snprintf(out, 4, "%2d", v);
}

bool pattern_empty(const pattern_t *pt) {
    for (int st = 0; st < NSTEP; st++)
        for (int s = 0; s < NSOUND; s++)
            if (pt->c[st][s].flags || pt->c[st][s].fx) return false;
    return true;
}

static void on(project_t *p, int pat, int snd, int step, int note) {
    cell_t *c = &p->pat[pat].c[step][snd];
    c->flags |= CELL_ON;
    c->note = (int8_t)note;
}

void project_init(project_t *p, bool demo) {
    memset(p, 0, sizeof *p);
    for (int s = 0; s < NSOUND; s++) {
        p->a[s] = SOUNDS[s].a_def;
        p->b[s] = SOUNDS[s].b_def;
    }
    p->bpm = 120;
    p->swing = 0;
    p->volume = VOL_DEFAULT;
    p->chain_len = 1;
    p->chain[0] = 0;
    if (!demo) return;

    // a beat to start with: pattern 1 the groove, 2 with chords, 3 a fill
    p->bpm = 112;
    p->swing = 10;
    static const int8_t bass[NSTEP] = {0, 99, 99, 0, 99, 99, 12, 99, 3, 99, 5, 99, 99, 7, 99, 99};
    for (int pat = 0; pat < 3; pat++) {
        for (int st = 0; st < NSTEP; st++) {
            if (st % 4 == 0 || st == 14) on(p, pat, 0, st, 0);                   // kick
            if (st == 4 || st == 12) on(p, pat, 1, st, 0);                      // snare
            if (st % 2 == 0 && st != 14) on(p, pat, 2, st, 0);                  // hat
            if (st == 14) on(p, pat, 3, st, 0);                                 // open hat
            if (bass[st] != 99) on(p, pat, 8, st, bass[st]);                    // bass
        }
    }
    on(p, 1, 13, 0, 0);                 // chords on pattern 2: C minor, then A flat
    on(p, 1, 13, 8, -4);
    p->pat[1].c[0][13].flags |= CELL_LOCK_A;
    p->pat[1].c[0][13].a = 1;
    p->pat[1].c[8][13].flags |= CELL_LOCK_A;
    p->pat[1].c[8][13].a = 0;
    for (int st = 12; st < NSTEP; st++) {               // pattern 3 ends in a tom fill
        p->pat[2].c[st][1].flags = 0;                   // (no snare: the clap has the noise)
        p->pat[2].c[st][2].flags = 0;
        p->pat[2].c[st][3].flags = 0;
        p->pat[2].c[st][0].flags = 0;
        on(p, 2, st < 14 ? 6 : 5, st, 0);
    }
    on(p, 2, 4, 12, 0);                 // and a clap
    p->chain_len = 4;
    p->chain[0] = 0;
    p->chain[1] = 1;
    p->chain[2] = 0;
    p->chain[3] = 2;
}

// ---- what an empty slot starts with (songs.h) ---------------------------------------
const char *project_for_slot(project_t *p, int slot) {
    project_init(p, slot == 0);
    if (slot == 0) return "A BEAT";
    for (int i = 0; i < NSONG; i++) {
        const song_t *sg = &SONGS[i];
        if (sg->slot != slot) continue;
        memcpy(p->a, sg->a, NSOUND);
        memcpy(p->b, sg->b, NSOUND);
        p->bpm = sg->bpm;
        p->swing = sg->swing;
        p->volume = sg->volume;
        p->chain_len = sg->chain_len;
        memcpy(p->chain, sg->chain, CHAIN_MAX);
        for (int k = 0; k < sg->ncells; k++) {
            const song_cell_t *c = &sg->cells[k];
            p->pat[c->pat].c[c->step][c->snd] = (cell_t){c->flags, c->a, c->b, c->note, c->fx};
        }
        return sg->name;
    }
    return NULL;
}

static uint32_t fnv(uint32_t h, const uint8_t *d, size_t n) {
    while (n--) h = (h ^ *d++) * 16777619u;
    return h;
}

uint32_t project_sum(const project_t *p) {
    uint8_t head[4 + 2 * NSOUND + CHAIN_MAX] = {p->bpm, p->swing, p->volume, p->chain_len};
    memcpy(head + 4, p->a, NSOUND);
    memcpy(head + 4 + NSOUND, p->b, NSOUND);
    memcpy(head + 4 + 2 * NSOUND, p->chain, CHAIN_MAX);
    uint32_t h = fnv(2166136261u, head, sizeof head);
    for (int pt = 0; pt < NPAT; pt++)
        for (int st = 0; st < NSTEP; st++)
            for (int s = 0; s < NSOUND; s++) {
                const cell_t *c = &p->pat[pt].c[st][s];
                const uint8_t b[5] = {c->flags, c->a, c->b, (uint8_t)c->note, c->fx};
                h = fnv(h, b, 5);
            }
    return h;
}
