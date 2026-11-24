// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// seq_test.c -- PSG Tracker's sequencer and synth on the Mac, by themselves:
// step timing, swing, chains, locks, every effect, recording, the MIDI it
// sends and the outside clock it follows, and how the synth shares out the
// chip's four channels.
//
//   test/seq.sh            builds it with the sanitizers and runs it
//
// The sequencer is driven 100 microseconds at a time, as a fast loop on the
// cart would drive it, and each sound it starts and MIDI byte it sends is
// noted with its time.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psgt.h"
#include "seq.h"
#include "songs.h"
#include "synth.h"

static int fails, checks;
#define CHECK(cond, ...)                                                                \
    do {                                                                                \
        checks++;                                                                       \
        if (!(cond)) {                                                                  \
            fails++;                                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                 \
            printf(__VA_ARGS__);                                                        \
            printf("\n");                                                               \
        }                                                                               \
    } while (0)

// ---- what the sequencer did ----------------------------------------------------------
typedef struct { uint64_t t; int snd, a, b, note; uint32_t batch; } hit_t;
typedef struct { uint64_t t; uint8_t m[3]; int n; } msg_t;
static hit_t hits[20000];
static int nhits;
static msg_t msgs[40000];
static int nmsgs;
static uint64_t now;
static synth_t *use_synth;      // when set, triggers go to the synth too

static bool on_trigger(void *ctx, int snd, int a, int b, int note, uint32_t batch, uint32_t step_us) {
    (void)ctx;
    if (nhits < (int)(sizeof hits / sizeof hits[0])) hits[nhits++] = (hit_t){now, snd, a, b, note, batch};
    return use_synth ? synth_trigger(use_synth, snd, a, b, note, batch, step_us) : true;
}

static void on_midi(void *ctx, const uint8_t *m, int n) {
    (void)ctx;
    if (nmsgs < (int)(sizeof msgs / sizeof msgs[0])) {
        msg_t *x = &msgs[nmsgs++];
        x->t = now;
        x->n = n;
        memcpy(x->m, m, (size_t)n);
    }
}

static const seq_io_t IO = {on_trigger, on_midi};
static project_t proj;
static seq_t sq;

static void reset(int bpm, int swing) {
    project_init(&proj, false);
    proj.bpm = (uint8_t)bpm;
    proj.swing = (uint8_t)swing;
    seq_init(&sq, &proj, &IO, NULL);
    nhits = nmsgs = 0;
    now = 0;
    use_synth = NULL;
}

static void run_us(uint64_t us) {
    for (uint64_t t = 0; t < us; t += 100) {
        now += 100;
        seq_run(&sq, 100);
    }
}

static void on(int pat, int step, int snd, int note) {
    proj.pat[pat].c[step][snd].flags |= CELL_ON;
    proj.pat[pat].c[step][snd].note = (int8_t)note;
}

static int hits_of(int snd, hit_t *out, int max) {
    int n = 0;
    for (int i = 0; i < nhits && n < max; i++)
        if (hits[i].snd == snd) out[n++] = hits[i];
    return n;
}

static long labs_(long v) { return v < 0 ? -v : v; }

// ---- step timing ---------------------------------------------------------------------
static void test_timing(void) {
    static const int BPMS[] = {40, 80, 97, 120, 160, 240};
    for (unsigned i = 0; i < sizeof BPMS / sizeof BPMS[0]; i++) {
        const int bpm = BPMS[i];
        reset(bpm, 0);
        for (int st = 0; st < NSTEP; st++) on(0, st, 0, 0);
        seq_play(&sq);
        const uint64_t step = 15000000ull / (uint64_t)bpm;
        run_us(step * 40);
        hit_t h[64];
        const int n = hits_of(0, h, 64);
        CHECK(n >= 40, "%d BPM: %d kicks in 40 steps", bpm, n);
        long worst = 0;
        for (int k = 0; k < n; k++) {
            const long err = labs_((long)h[k].t - (long)(step * (uint64_t)k));
            if (err > worst) worst = err;
        }
        CHECK(worst <= 200, "%d BPM: a step %ld us off its time", bpm, worst);
        // 24 clocks a quarter note: 6 a step
        int clocks = 0;
        for (int k = 0; k < nmsgs; k++)
            if (msgs[k].m[0] == 0xF8 && msgs[k].t < step * 16) clocks++;
        CHECK(clocks == 96, "%d BPM: %d clocks in a bar (96)", bpm, clocks);
    }
}

// ---- swing -------------------------------------------------------------------------------
static void test_swing(void) {
    static const int SW[] = {0, 10, 25, 33, 50};
    for (unsigned i = 0; i < sizeof SW / sizeof SW[0]; i++) {
        reset(120, SW[i]);
        for (int st = 0; st < NSTEP; st++) on(0, st, 0, 0);
        seq_play(&sq);
        run_us(2100000);
        hit_t h[40];
        const int n = hits_of(0, h, 40);
        CHECK(n >= 16, "swing %d: %d kicks", SW[i], n);
        for (int k = 0; k < n && k < 16; k++) {
            const long want = 125000L * k + (k & 1 ? 125000L * (SW[i] * SEQ_SUB / 100) / SEQ_SUB : 0);
            CHECK(labs_((long)h[k].t - want) <= 200, "swing %d: step %d at %ld us, not %ld", SW[i], k + 1,
                  (long)h[k].t, want);
        }
    }
    // the MIDI clock doesn't swing: still evenly 6 a step
    reset(120, 50);
    on(0, 1, 0, 0);
    seq_play(&sq);
    run_us(500000);
    uint64_t last = 0;
    int clocks = 0, uneven = 0;
    for (int k = 0; k < nmsgs; k++)
        if (msgs[k].m[0] == 0xF8) {
            if (clocks && labs_((long)(msgs[k].t - last) - 20833) > 150) uneven++;
            last = msgs[k].t;
            clocks++;
        }
    CHECK(clocks >= 23 && uneven == 0, "swing: %d clocks, %d uneven", clocks, uneven);
}

// ---- chains, patterns picked while playing -----------------------------------------------
static void test_chain(void) {
    reset(120, 0);
    for (int p = 0; p < 4; p++) on(p, 0, 9, p);         // each pattern's step 1: the lead, its note the pattern
    const uint8_t chain[] = {2, 0, 3, 0, 1};
    seq_chain(&sq, chain, 5);
    seq_play(&sq);
    run_us(2000000ull * 11 + 1000);                     // 11 bars
    hit_t h[32];
    const int n = hits_of(9, h, 32);
    CHECK(n == 12, "chain: %d pattern starts in 11 bars (12)", n);
    for (int k = 0; k < n; k++)
        CHECK(h[k].note - SOUNDS[9].root == chain[k % 5], "chain: bar %d played pattern %d, not %d", k + 1,
              h[k].note - SOUNDS[9].root + 1, chain[k % 5] + 1);
    // a pattern picked while playing starts when the one playing ends
    reset(120, 0);
    for (int p = 0; p < 4; p++)
        for (int st = 0; st < NSTEP; st++) on(p, st, 9, p);
    seq_play(&sq);
    run_us(1000000);                                    // half way through pattern 1
    seq_pick(&sq, 3);
    CHECK(sq.pat == 0, "pick: pattern changed at once");
    run_us(1000000 + 500);
    CHECK(sq.pat == 3 && sq.step == 0, "pick: pattern %d step %d at the bar's end", sq.pat + 1, sq.step + 1);
    hit_t g[64];
    const int m = hits_of(9, g, 64);
    CHECK(m == 17 && g[15].note - SOUNDS[9].root == 0 && g[16].note - SOUNDS[9].root == 3,
          "pick: the bar played out, then pattern 4 (%d hits)", m);
    CHECK(proj.chain_len == 1 && proj.chain[0] == 3, "pick: the chain is now pattern 4 alone");
    // stop, play: step 1 of the chain's start
    reset(120, 0);
    const uint8_t two[] = {1, 2};
    seq_chain(&sq, two, 2);
    seq_play(&sq);
    run_us(3000000);
    seq_stop(&sq);
    seq_play(&sq);
    CHECK(sq.pat == 1 && sq.chain_pos == 0 && sq.step == 0, "play again: the chain's start");
}

// ---- locks ---------------------------------------------------------------------------------
static void test_locks(void) {
    reset(120, 0);
    proj.a[0] = 9;
    proj.b[0] = 4;
    on(0, 0, 0, 0);
    on(0, 4, 0, 0);
    on(0, 8, 0, 0);
    cell_t *c = &proj.pat[0].c[4][0];
    c->flags |= CELL_LOCK_A;
    c->a = 30;
    c = &proj.pat[0].c[8][0];
    c->flags |= CELL_LOCK_B;
    c->b = 1;
    seq_play(&sq);
    run_us(1100000);
    hit_t h[8];
    const int n = hits_of(0, h, 8);
    CHECK(n == 3, "locks: %d kicks", n);
    CHECK(h[0].a == 9 && h[0].b == 4, "locks: step 1 is the sound's own (%d %d)", h[0].a, h[0].b);
    CHECK(h[1].a == 30 && h[1].b == 4, "locks: step 5 has its own A (%d %d)", h[1].a, h[1].b);
    CHECK(h[2].a == 9 && h[2].b == 1, "locks: step 9 has its own B (%d %d)", h[2].a, h[2].b);
}

// ---- effects --------------------------------------------------------------------------------
// The lead on every step, its note the step: a hit's note says which step played.
static void fx_setup(void) {
    reset(120, 0);
    for (int st = 0; st < NSTEP; st++) on(0, st, 9, st);
    seq_play(&sq);
}

// the steps played from hit i on, as a string of 1-16 (". " for a step that played none)
static int played(int from, int *out, int max) {
    int n = 0;
    for (int i = from; i < nhits && n < max; i++)
        if (hits[i].snd == 9) out[n++] = hits[i].note - SOUNDS[9].root;
    return n;
}

static void fx_case(int fx, const int *want, int nwant, const char *name, int steps_held) {
    fx_setup();
    run_us(125000 * 4 + 60000);         // in step 5, after its slot (steps 1-5 played)
    const int from = nhits;
    seq_hold_fx(&sq, fx);
    run_us(125000ull * (uint64_t)steps_held - 60000 + 1000);
    int got[64];
    const int n = played(from, got, 64);
    int ok = n == nwant;
    for (int i = 0; ok && i < n; i++) ok = got[i] == want[i];
    char g[256] = "", w[256] = "";
    for (int i = 0; i < n; i++) snprintf(g + strlen(g), sizeof g - strlen(g), "%d ", got[i] + 1);
    for (int i = 0; i < nwant; i++) snprintf(w + strlen(w), sizeof w - strlen(w), "%d ", want[i] + 1);
    CHECK(ok, "%s: played %s, not %s", name, g, w);
    // let go: back on the playhead's steps
    seq_hold_fx(&sq, 0);
    const int from2 = nhits;
    run_us(125000 * 2);
    int after[4];
    const int m = played(from2, after, 4);
    const int expect = (4 + steps_held + 1) % NSTEP;
    CHECK(m >= 1 && after[0] == expect, "%s, let go: step %d, not %d", name, m ? after[0] + 1 : 0, expect + 1);
}

static void test_effects(void) {
    // held from the middle of step 5 (index 4) for 8 steps: slots of steps 6-13
    {
        int w[64], n = 0;                               // ROLL: step 5, at 60 and 90 of step 5, 4 a step
        for (int k = 0; k < 31; k++) w[n++] = 4;        // through steps 6-12, and at the start of step 13
        fx_case(FX_ROLL, w, 31, "roll", 8);
    }
    {
        const int w[] = {4, 4, 4, 4, 4, 4, 4, 4};
        fx_case(FX_REP1, w, 8, "repeat 1", 8);
    }
    {
        const int w[] = {4, 4, 4, 4};
        fx_case(FX_REP2, w, 4, "repeat 2", 8);
    }
    {
        const int w[] = {4, 4};
        fx_case(FX_REP4, w, 2, "repeat 4", 8);
    }
    {
        const int w[] = {1, 2, 3, 4, 1, 2, 3, 4};
        fx_case(FX_LOOP4, w, 8, "loop 4", 8);
    }
    {
        const int w[] = {3, 4, 3, 4, 3, 4, 3, 4};
        fx_case(FX_LOOP2, w, 8, "loop 2", 8);
    }
    {
        const int w[] = {3, 2, 1, 0, 15, 14, 13, 12};
        fx_case(FX_REVERSE, w, 8, "reverse", 8);
    }
    {
        const int w[] = {5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4};
        fx_case(FX_DOUBLE, w, 16, "double", 8);
    }
    {
        const int w[] = {5, 6, 7, 8};
        fx_case(FX_HALF, w, 4, "half", 8);
    }
    // roll: 4 hits a step, 30 subticks apart, at the step's own times
    fx_setup();
    run_us(125000 * 4 + 60000);
    int from = nhits;
    seq_hold_fx(&sq, FX_ROLL);
    run_us(125000 * 2);
    seq_hold_fx(&sq, 0);
    {
        int bad = 0, n = 0;
        uint64_t last = 0;
        for (int i = from; i < nhits; i++)
            if (hits[i].snd == 9) {
                if (n && labs_((long)(hits[i].t - last) - 31250) > 200) bad++;
                last = hits[i].t;
                n++;
            }
        CHECK(n == 8 && bad == 0, "roll: %d hits in 2 steps (8), %d not a 64th apart", n, bad);
    }
    // scramble: random steps, every one of the 16 in time
    fx_setup();
    run_us(125000 * 4 + 60000);
    from = nhits;
    seq_hold_fx(&sq, FX_RANDOM);
    run_us(125000 * 64);
    seq_hold_fx(&sq, 0);
    {
        int got[80], seen = 0, inorder = 0;
        const int n = played(from, got, 80);
        for (int s = 0; s < NSTEP; s++)
            for (int i = 0; i < n; i++)
                if (got[i] == s) {
                    seen++;
                    break;
                }
        for (int i = 1; i < n; i++) inorder += got[i] == (got[i - 1] + 1) % NSTEP;
        CHECK(n == 64 && seen >= 14 && inorder < 16, "scramble: %d steps, %d different, %d in order", n, seen, inorder);
    }
    // brake: slower and slower, then nothing, the pitch falling to a stop
    fx_setup();
    run_us(125000 * 4 + 60000);
    from = nhits;
    seq_hold_fx(&sq, FX_BRAKE);
    run_us(30000);
    const unsigned r1 = sq.mod_brake;
    run_us(125000 * 2);
    const unsigned r2 = sq.mod_brake;
    run_us(125000 * 4);
    const unsigned r3 = sq.mod_brake;
    {
        int got[16];
        const int n = played(from, got, 16);
        CHECK(n >= 1 && n <= 3 && got[0] == 5, "brake: %d steps after it, first %d", n, n ? got[0] + 1 : 0);
        CHECK(r1 > 230 && r2 > 60 && r2 < 200 && r3 == 0, "brake: speed %u, %u, %u (of 256)", r1, r2, r3);
    }
    seq_hold_fx(&sq, 0);
    CHECK(sq.mod_brake == 256, "brake let go: speed %u", sq.mod_brake);
    // octave up: melodic notes and their MIDI an octave up; drums as they were
    fx_setup();
    on(0, 6, 0, 0);
    run_us(125000 * 4 + 60000);
    seq_hold_fx(&sq, FX_OCT_UP);
    CHECK(sq.mod_octave == 1, "octave +: the synth's octave is %d", sq.mod_octave);
    nmsgs = 0;
    run_us(125000);
    int on_lead = -1, on_kick = -1;
    for (int k = 0; k < nmsgs; k++) {
        if (msgs[k].m[0] == 0x91) on_lead = msgs[k].m[1];
        if (msgs[k].m[0] == 0x99) on_kick = msgs[k].m[1];
    }
    CHECK(on_lead == SOUNDS[9].root + 5 + 12, "octave +: the lead's MIDI note %d", on_lead);
    seq_hold_fx(&sq, FX_OCT_DOWN);
    CHECK(sq.mod_octave == -1, "octave -: %d", sq.mod_octave);
    (void)on_kick;
    // chop: the gate shuts for half of every eighth of a beat
    fx_setup();
    seq_hold_fx(&sq, FX_CHOP);
    int shut = 0, open = 0;
    for (int i = 0; i < 1250; i++) {
        run_us(100);
        if (sq.mod_chop) shut++;
        else open++;
    }
    CHECK(shut > 550 && open > 550, "chop: shut %d, open %d of 1250", shut, open);
    // no drums / no tunes: those sounds don't start
    reset(120, 0);
    for (int st = 0; st < NSTEP; st++) {
        on(0, st, 0, 0);
        on(0, st, 9, 0);
    }
    seq_play(&sq);
    seq_hold_fx(&sq, FX_NO_DRUMS);
    run_us(1000000);
    hit_t h[64];
    CHECK(hits_of(0, h, 64) == 1 && hits_of(9, h, 64) == 9, "no drums: kicks %d, leads %d", hits_of(0, h, 64),
          hits_of(9, h, 64));
    seq_hold_fx(&sq, FX_NO_TUNES);
    nhits = 0;
    run_us(1000000);
    CHECK(hits_of(0, h, 64) == 8 && hits_of(9, h, 64) == 0, "no tunes: kicks %d, leads %d", hits_of(0, h, 64),
          hits_of(9, h, 64));
}

// an effect held while writing is recorded, and plays back the same
static void test_fx_record(void) {
    fx_setup();
    sq.writing = true;
    sq.cur_snd = 9;
    run_us(125000 * 4 + 60000);
    seq_hold_fx(&sq, FX_LOOP4);
    run_us(125000 * 4);
    seq_hold_fx(&sq, 0);
    sq.writing = false;
    int got_live[8];
    int k = 0;
    for (int st = 0; st < NSTEP; st++)
        if (proj.pat[0].c[st][9].fx == FX_LOOP4) got_live[k++ < 8 ? k - 1 : 7] = st;
    CHECK(k == 4 && got_live[0] == 5 && got_live[3] == 8, "fx recorded on %d steps, from %d", k, k ? got_live[0] + 1 : 0);
    run_us(125000 * 7 + 500);                           // to the end of the bar
    const int from = nhits;
    run_us(2000000);                                    // the next bar
    int got[20];
    const int n = played(from, got, 20);
    const int want[] = {0, 1, 2, 3, 4, 1, 2, 3, 4, 9, 10, 11, 12, 13, 14, 15};
    int ok = n == 16;
    for (int i = 0; ok && i < 16; i++) ok = got[i] == want[i];
    CHECK(ok, "recorded loop: played back as held (%d steps)", n);
}

// ---- writing while it plays ---------------------------------------------------------------
static void test_record(void) {
    reset(120, 0);
    seq_play(&sq);
    sq.writing = true;
    run_us(125000 * 2 + 20000);                         // just after step 3's start
    CHECK(seq_record(&sq, 1, 0, 0) == 2, "record: a hit just after step 3 goes on step 3");
    run_us(80000);                                      // 100 ms in: nearer step 4
    CHECK(seq_record(&sq, 2, 0, 0) == 3, "record: a hit late in step 3 goes on step 4");
    CHECK(sq.skip[3] & (1u << 2), "record: step 4 won't start it again");
    nhits = 0;
    run_us(30000);                                      // step 4: the hat isn't played twice
    hit_t h[4];
    CHECK(hits_of(2, h, 4) == 0, "record: step 4 skipped the hat once");
    run_us(2000000);
    CHECK(hits_of(2, h, 4) == 1, "record: the next bar plays it");
    // a hit that reaches the cart late: counted from when it was made
    reset(120, 0);
    seq_play(&sq);
    run_us(125000 * 5 + 70000);                         // 70 ms into step 6
    CHECK(seq_record(&sq, 0, 0, 0) == 6, "record: 70 ms into step 6 is nearer step 7");
    CHECK(seq_record(&sq, 0, 0, 40000) == 5, "record: made 40 ms before, it is nearer step 6");
    // with swing, the nearer of the swung slots (step 2's is 62.5 ms late)
    reset(120, 50);
    seq_play(&sq);
    run_us(80000);
    CHECK(seq_record(&sq, 0, 0, 0) == 0, "record: at 80 ms, step 1 (step 2's slot is at 187.5)");
    run_us(130000);
    CHECK(seq_record(&sq, 0, 0, 0) == 1, "record: at 210 ms, step 2's swung slot");
    reset(120, 0);
    seq_play(&sq);
    run_us(80000);
    CHECK(seq_record(&sq, 0, 0, 0) == 1, "record: no swing, at 80 ms, step 2");
}

// ---- MIDI ---------------------------------------------------------------------------------
static int find_msg(int from, uint8_t status) {
    for (int k = from; k < nmsgs; k++)
        if (msgs[k].m[0] == status) return k;
    return -1;
}

static void test_midi(void) {
    reset(120, 0);
    on(0, 0, 0, 0);     // kick
    on(0, 1, 1, 0);     // snare
    on(0, 2, 4, 0);     // clap
    on(0, 3, 2, 0);     // hat
    on(0, 4, 5, 0);     // low tom
    on(0, 5, 3, 0);     // open hat
    on(0, 6, 6, 0);     // high tom
    on(0, 7, 7, 0);     // blip
    on(0, 8, 8, 2);     // bass, D3
    on(0, 9, 15, -1);   // the pad, B3
    seq_play(&sq);
    CHECK(nmsgs >= 3 && msgs[0].m[0] == 0xFA && msgs[1].m[0] == 0xF8, "midi: Start, then a clock with step 1");
    CHECK(msgs[2].m[0] == 0x99 && msgs[2].m[1] == 36 && msgs[2].m[2] == 100, "midi: the kick on channel 10, note 36");
    run_us(1300000);
    static const uint8_t DRUMS[8] = {36, 38, 39, 42, 45, 46, 50, 56};
    int k = 0, ok = 1;
    for (int i = 0; i < nmsgs; i++)
        if (msgs[i].m[0] == 0x99) ok &= k < 8 && msgs[i].m[1] == DRUMS[k++];
    CHECK(ok && k == 8, "midi: the drum notes 36 38 39 42 45 46 50 56 (%d)", k);
    int b = find_msg(0, 0x90), p = find_msg(0, 0x97);
    CHECK(b >= 0 && msgs[b].m[1] == 50, "midi: the bass on channel 1, D3 (50)");
    CHECK(p >= 0 && msgs[p].m[1] == 59, "midi: the pad on channel 8, B3 (59)");
    // each note off a step after its note on
    int pairs = 0, late = 0;
    for (int i = 0; i < nmsgs; i++) {
        if ((msgs[i].m[0] & 0xF0) != 0x90) continue;
        for (int j = i + 1; j < nmsgs; j++)
            if (msgs[j].m[0] == (0x80 | (msgs[i].m[0] & 15)) && msgs[j].m[1] == msgs[i].m[1]) {
                pairs++;
                if (labs_((long)(msgs[j].t - msgs[i].t) - 125000) > 1200) late++;
                break;
            }
    }
    CHECK(pairs == 10 && late == 0, "midi: %d note offs (10), %d not a step after", pairs, late);
    // pause: Stop; again: song position and Continue, from the next step
    seq_pause(&sq);
    int st = find_msg(0, 0xFC);
    CHECK(st >= 0, "midi: pause sends Stop");
    const int at = nmsgs;
    seq_pause(&sq);
    CHECK(nmsgs >= at + 2 && msgs[at].m[0] == 0xF2 && msgs[at + 1].m[0] == 0xFB, "midi: song position, Continue");
    const unsigned sp = msgs[at].m[1] | (unsigned)msgs[at].m[2] << 7;
    CHECK(sp == 11, "midi: song position %u (step 12 is next: 11)", sp);
    seq_stop(&sq);
    CHECK(msgs[nmsgs - 1].m[0] == 0xFC, "midi: Stop at the stop");
    // the settings: no notes, no clock
    reset(120, 0);
    sq.midi_notes = false;
    sq.midi_clock = false;
    on(0, 0, 0, 0);
    seq_play(&sq);
    run_us(500000);
    seq_stop(&sq);
    CHECK(nmsgs == 0, "midi: with notes and clock off, %d messages", nmsgs);
}

// ---- following an outside clock -----------------------------------------------------------
static void clock_in(int n, uint32_t iv) {
    for (int i = 0; i < n; i++) {
        const uint8_t c = 0xF8;
        seq_midi_in(&sq, &c, 1);
        run_us(iv);
    }
}

static void test_follow(void) {
    reset(120, 0);
    for (int st = 0; st < NSTEP; st++) on(0, st, 0, 0);
    const uint8_t start = 0xFA, stop = 0xFC, cont = 0xFB;
    clock_in(12, 25000);                                // 100 BPM, before the start: tempo only
    CHECK(nhits == 0 && sq.state == SEQ_STOP, "follow: clocks alone don't start it");
    seq_midi_in(&sq, &start, 1);
    CHECK(sq.state == SEQ_PLAY && sq.ext && nhits == 0, "follow: Start waits for the first clock");
    const uint64_t t0 = now;
    clock_in(96, 25000);                                // a bar at 100 BPM
    hit_t h[32];
    int n = hits_of(0, h, 32);
    CHECK(n == 16, "follow: %d steps in a bar of clocks", n);
    int bad = 0;
    for (int k = 0; k < n; k++)
        if (labs_((long)(h[k].t - t0) - 150000L * k) > 300) bad++;
    CHECK(bad == 0, "follow: %d steps off the clock's time", bad);
    CHECK(seq_bpm(&sq) == 100, "follow: shows %d BPM", seq_bpm(&sq));
    CHECK(find_msg(0, 0xF8) < 0 && find_msg(0, 0xFA) < 0, "follow: it sends no clock of its own");
    // the clock speeds up: so does it
    nhits = 0;
    const uint64_t t1 = now;
    clock_in(48, 15600);                                // about 160 BPM (run_us steps 100 us)
    n = hits_of(0, h, 32);
    CHECK(n == 8, "follow: %d steps in half a bar at 160", n);
    CHECK(n >= 8 && labs_((long)(h[7].t - t1) - 93600L * 7) < 300, "follow: step 8 at %ld us",
          n >= 8 ? (long)(h[7].t - t1) : 0L);
    seq_midi_in(&sq, &stop, 1);
    CHECK(sq.state == SEQ_STOP && !sq.ext, "follow: Stop stops it");
    // continue from a song position
    const uint8_t spp[3] = {0xF2, 4, 0};
    seq_midi_in(&sq, spp, 3);
    seq_midi_in(&sq, &cont, 1);
    nhits = 0;
    clock_in(1, 15600);
    CHECK(nhits == 1 && sq.step == 4, "follow: song position 4, Continue: step 5 (at %d)", sq.step + 1);
    // following off: ignored
    reset(120, 0);
    sq.follow = false;
    seq_midi_in(&sq, &start, 1);
    clock_in(24, 20833);
    CHECK(sq.state == SEQ_STOP, "follow off: Start ignored");
    // the clock stops coming: it stops after 2 s
    reset(120, 0);
    seq_midi_in(&sq, &start, 1);
    clock_in(24, 20833);
    run_us(2100000);
    CHECK(sq.state == SEQ_STOP, "follow: no clock for 2 s, stopped");
}

// ---- the synth's channels -----------------------------------------------------------------
static void test_voices(void) {
    synth_t sy;
    synth_init(&sy);
    // four tone sounds on one step: three play, the fourth (the highest number) doesn't
    CHECK(synth_trigger(&sy, 0, 12, 12, 0, 1, 125000), "voices: kick");
    CHECK(synth_trigger(&sy, 8, 10, 6, 48, 1, 125000), "voices: bass");
    CHECK(synth_trigger(&sy, 9, 12, 5, 72, 1, 125000), "voices: lead");
    CHECK(!synth_trigger(&sy, 13, 0, 8, 60, 1, 125000), "voices: the chord has no channel on the same step");
    // the next step: the one playing longest (the kick) gives way
    for (int i = 0; i < 10; i++) synth_tick(&sy);
    CHECK(synth_trigger(&sy, 13, 0, 8, 60, 2, 125000), "voices: the chord, a step later");
    int kicks = 0, chords = 0;
    for (int c = 0; c < 3; c++) {
        kicks += sy.ch[c].snd == 0;
        chords += sy.ch[c].snd == 13;
    }
    CHECK(kicks == 0 && chords == 1, "voices: it took the kick's channel");
    // a sound that is playing takes its own channel again
    const int lead_ch = sy.ch[0].snd == 9 ? 0 : sy.ch[1].snd == 9 ? 1 : 2;
    CHECK(synth_trigger(&sy, 9, 12, 5, 74, 3, 125000) && sy.ch[lead_ch].snd == 9, "voices: the lead again, same channel");
    // the noise: snare and hat on one step, the snare (lower number) keeps it
    synth_init(&sy);
    CHECK(synth_trigger(&sy, 1, 6, 7, 0, 5, 125000), "voices: snare");
    CHECK(!synth_trigger(&sy, 2, 3, 5, 0, 5, 125000), "voices: the hat on the snare's step doesn't play");
    CHECK(synth_trigger(&sy, 2, 3, 5, 0, 6, 125000) && sy.ch[3].snd == 2, "voices: the next step's hat takes the noise");
    int bodies = 0;
    for (int c = 0; c < 3; c++) bodies += sy.ch[c].snd == 1 && sy.ch[c].role == ROLE_BODY;
    CHECK(bodies == 1, "voices: the snare's tone rings on (%d)", bodies);
    // the pad takes tone 3 for its noise's pitch only when it is free
    synth_init(&sy);
    CHECK(synth_trigger(&sy, 15, 6, 8, 60, 7, 125000) && sy.ch[2].snd == 15 && sy.ch[2].role == ROLE_CLOCK,
          "voices: the pad with tone 3");
    uint8_t nctl = 0;
    CHECK(synth_take_nctl(&sy, &nctl) && nctl == 0xE7, "voices: the pad's noise at tone 3's rate (%02X)", nctl);
    synth_init(&sy);
    synth_trigger(&sy, 8, 10, 6, 48, 8, 125000);
    synth_trigger(&sy, 9, 10, 6, 60, 8, 125000);
    synth_trigger(&sy, 10, 10, 6, 60, 8, 125000);
    CHECK(synth_trigger(&sy, 15, 6, 8, 60, 9, 125000) && sy.ch[2].snd == 10, "voices: tone 3 busy, the pad plays without it");
    CHECK(synth_take_nctl(&sy, &nctl) && nctl == 0xE5, "voices: a plain noise then (%02X)", nctl);
    // silence when it's all done; every byte is the chip's
    synth_init(&sy);
    synth_trigger(&sy, 0, 12, 12, 0, 1, 125000);
    for (int i = 0; i < 400; i++) synth_tick(&sy);
    CHECK((sy.bytes[2] & 15) == 15 && (sy.bytes[5] & 15) == 15 && (sy.bytes[8] & 15) == 15 && (sy.bytes[9] & 15) == 15,
          "voices: silent after the kick");
    CHECK(sy.ch[0].snd < 0, "voices: the channel is free again");
}

// ---- every sound makes a sound, in tune ---------------------------------------------------
static void test_sounds(void) {
    synth_t sy;
    for (int s = 0; s < NSOUND; s++) {
        synth_init(&sy);
        sy.volume = 15;
        CHECK(synth_trigger(&sy, s, SOUNDS[s].a_def, SOUNDS[s].b_def, SOUNDS[s].root, 1, 125000), "%s starts", SOUNDS[s].name);
        int loud = 15, ticks = 0;
        for (int i = 0; i < 2000; i++) {
            synth_tick(&sy);
            int a = 15;
            for (int c = 0; c < 3; c++) a = a < (sy.bytes[3 * c + 2] & 15) ? a : sy.bytes[3 * c + 2] & 15;
            a = a < (sy.bytes[9] & 15) ? a : sy.bytes[9] & 15;
            if (a < 15) ticks = i + 1;
            if (a < loud) loud = a;
        }
        CHECK(loud <= 3, "%s: loudest attenuation %d", SOUNDS[s].name, loud);
        CHECK(ticks > 3 && ticks < 1600, "%s: lasts %d ms", SOUNDS[s].name, ticks * 2);
    }
    // the period table: A4 is 440 Hz, A2 the chip's floor
    const unsigned a4 = synth_period(69 * 16);
    CHECK(a4 == 254, "pitch: A4 period %u (254: 440.4 Hz)", a4);
    CHECK(synth_period(45 * 16) == 1017, "pitch: A2 period %u (1017)", synth_period(45 * 16));
    CHECK(synth_period(10) == 1023, "pitch: below the floor, 1023");
}

// the songs in slots 2 and 3 are what tools/songs.py wrote, and the other
// slots start as they should
static void test_slots(void) {
    static project_t p;
    CHECK(project_for_slot(&p, 0) && p.bpm == 112 && p.chain_len == 4, "slot 1: the beat");
    for (int i = 0; i < NSONG; i++) {
        const song_t *sg = &SONGS[i];
        const char *name = project_for_slot(&p, sg->slot);
        CHECK(name && !strcmp(name, sg->name), "slot %d: %s", sg->slot + 1, sg->name);
        CHECK(project_sum(&p) == sg->sum, "%s: the sum %08X, tools/songs.py's %08X", sg->name,
              (unsigned)project_sum(&p), (unsigned)sg->sum);
        CHECK(p.chain_len >= 30 && !pattern_empty(&p.pat[p.chain[0]]), "%s: a song", sg->name);
    }
    CHECK(!project_for_slot(&p, 3) && pattern_empty(&p.pat[0]) && p.bpm == 120, "slot 4: empty");
}

int main(void) {
    test_timing();
    test_swing();
    test_chain();
    test_locks();
    test_effects();
    test_fx_record();
    test_record();
    test_midi();
    test_follow();
    test_voices();
    test_sounds();
    test_slots();
    printf("seq_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
