// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// ui.c -- PSG Tracker's controls and screen (ui.h).
//
// The screen (256x192, two colours in any 8x1 run of pixels):
//
//   y   8  the parrot, the name, the slot
//   y  28  the 4x4 grid of cells, 32x28 each, 8 pixels apart across (so a
//          cell's edge is a run's edge) and 4 down; the cursor is a frame
//          in the gaps around its cell
//   x 176  the panel: the mode, the sound and its A and B, the note, the
//          pattern and the chain, the tempo, the swing, writing, playing
//   y 160  a message, or what the fire button does now
//   y 172  the USB port
//
// The menu and the help pages take the grid's and the panel's place.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"

app_t app;

#define P  (app.p)
#define SQ (app.sq)

static const char *const MODE_NAME[NMODE] = {"STEPS", "SOUNDS", "PATTERNS", "EFFECTS"};
static const uint8_t MODE_INK[NMODE] = {C_LYELLOW, C_LGREEN, C_CYAN, C_MAGENTA};
static const char *const SND_CELL[NSOUND] = {"KICK", "SNAR", "HAT",  "OHAT", "CLAP", "LTOM", "HTOM", "BLIP",
                                             "BASS", "LEAD", "PLUK", "MAJ",  "MIN",  "CHRD", "SWP",  "HISS"};
static const char *const FX_CELL[NFX][2] = {
    {"ROLL", ""},    {"REP", "1/16"}, {"REP", "1/8"}, {"REP", "1/4"},  {"LOOP", "4"},  {"LOOP", "2"},
    {"REV", ""},     {"RAND", ""},    {"DBL", "TIME"}, {"HALF", "TIME"}, {"OCT", "UP"}, {"OCT", "DOWN"},
    {"CHOP", ""},    {"SLOW", "STOP"}, {"NO", "DRUM"}, {"NO", "TUNE"},
};

static uint8_t mode = MODE_STEP;
static uint8_t cur[NMODE];          // the cursor in each mode, 0-15
static bool shift;
static uint8_t prev_held;
static int prev_key = -1;
static uint32_t key_rep;            // when a held 5 6 8 9 next repeats
static bool key_used;               // 7 or # held, and the stick used with it
static uint32_t dir_rep[4];
static uint8_t chain_buf[CHAIN_MAX];
static int chain_n;
static bool chaining;
static uint8_t fx_held;             // the effect the fire button holds (FX_*), 0 none
static int8_t last_note[NSOUND];
static bool menu_open;
static int menu_item, menu_slot, menu_copy;
static int confirm_item = -1;
static uint32_t confirm_ms;
static int help_page = -1;
static char msg[29];
static uint32_t msg_until;
static uint8_t cell_fire;
static int cell_key = -1;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void ui_msg(const char *s, uint32_t ms) {
    snprintf(msg, sizeof msg, "%.28s", s);
    msg_until = ms + 2500;
}

static void __attribute__((format(printf, 2, 3))) msgf(uint32_t ms, const char *fmt, ...) {
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    ui_msg(s, ms);
}

void ui_changed(uint32_t ms) {
    app.dirty = true;
    app.dirty_ms = ms;
}

static cell_t *cellp(int step) { return &P.pat[SQ.pat].c[step][SQ.cur_snd]; }

void ui_init(void) {
    for (int s = 0; s < NSOUND; s++) last_note[s] = 0;
    for (int m = 0; m < NMODE; m++) cur[m] = 0;
    mode = MODE_STEP;
    app.load_slot = -1;
}

void ui_loaded(void) {
    seq_stop(&SQ);
    SQ.pend = false;
    SQ.chain_pos = 0;
    SQ.pat = P.chain[0];
    menu_slot = app.slot;
}

uint8_t ui_cell_fire(void) { return cell_fire; }

// ---- playing a sound now ------------------------------------------------------------------
static int note_of(int snd, int ofs) { return snd_melodic(snd) ? seq_note(snd, ofs) : 0; }

// the sound picked (SOUNDS mode, a key or a pad): played, and recorded when writing
static void play_now(int snd, uint32_t ms, uint32_t late) {
    seq_live(&SQ, snd, P.a[snd], P.b[snd], note_of(snd, last_note[snd]), true);
    if (SQ.writing && SQ.state == SEQ_PLAY && seq_record(&SQ, snd, last_note[snd], late) >= 0) ui_changed(ms);
}

// a cell's sound with its own values, to hear an edit while stopped
static void hear_cell(int step) {
    if (SQ.state == SEQ_PLAY) return;
    const int snd = SQ.cur_snd;
    const cell_t *c = cellp(step);
    seq_live(&SQ, snd, c->flags & CELL_LOCK_A ? c->a : P.a[snd], c->flags & CELL_LOCK_B ? c->b : P.b[snd],
             note_of(snd, c->flags & CELL_ON ? c->note : last_note[snd]), true);
}

// ---- modes, the transport -----------------------------------------------------------------
static void let_go_fx(void) {
    if (!fx_held) return;
    fx_held = 0;
    seq_hold_fx(&SQ, 0);
}

static void enter(int m) {
    if (mode == MODE_EFFECT && m != MODE_EFFECT) let_go_fx();
    mode = (uint8_t)m;
    chaining = false;
    if (m == MODE_SOUND) cur[m] = SQ.cur_snd;
    if (m == MODE_PATTERN) cur[m] = SQ.pat;
}

static void set_mode(int m) { enter(mode == m ? MODE_STEP : m); }
void ui_next_mode(void) { enter((mode + 1) % NMODE); }

void ui_help(void) {
    menu_open = false;
    help_page = help_page < 0 ? 0 : -1;
}

static void transport(uint32_t ms) {
    if (shift) {
        seq_pause(&SQ);
        ui_msg(SQ.state == SEQ_PAUSE ? "PAUSED: SHIFT+0 CARRIES ON" : "CARRYING ON", ms);
    } else if (SQ.state == SEQ_STOP) {
        seq_play(&SQ);
    } else {
        seq_stop(&SQ);
    }
}

// ---- A and B, notes, tempo, swing ----------------------------------------------------------
static void param(int which, int d, uint32_t ms) {
    const int snd = SQ.cur_snd;
    const int max = which ? SOUNDS[snd].b_max : SOUNDS[snd].a_max;
    if (shift && mode == MODE_STEP) {               // the step's own value
        const int step = cur[MODE_STEP];
        cell_t *c = cellp(step);
        if (!(c->flags & CELL_ON)) {
            ui_msg("THE SOUND ISN'T ON THIS STEP", ms);
            return;
        }
        const uint8_t flag = which ? CELL_LOCK_B : CELL_LOCK_A;
        uint8_t *v = which ? &c->b : &c->a;
        if (!(c->flags & flag)) {
            *v = which ? P.b[snd] : P.a[snd];
            c->flags |= flag;
        }
        *v = (uint8_t)clampi(*v + d, 0, max);
        hear_cell(step);
    } else {
        uint8_t *v = which ? &P.b[snd] : &P.a[snd];
        *v = (uint8_t)clampi(*v + d, 0, max);
        if (SQ.state != SEQ_PLAY) seq_live(&SQ, snd, P.a[snd], P.b[snd], note_of(snd, last_note[snd]), true);
    }
    ui_changed(ms);
}

static void note_edit(int d, uint32_t ms) {
    const int snd = SQ.cur_snd;
    if (!snd_melodic(snd)) {
        ui_msg("A DRUM HAS NO NOTES", ms);
        return;
    }
    const int step = cur[MODE_STEP];
    cell_t *c = cellp(step);
    if (!(c->flags & CELL_ON)) {
        if (!SQ.writing) {
            ui_msg("THE SOUND ISN'T ON THIS STEP", ms);
            return;
        }
        c->flags = CELL_ON;
        c->note = last_note[snd];
    }
    c->note = (int8_t)clampi(c->note + d, SOUNDS[snd].lo, SOUNDS[snd].hi);
    last_note[snd] = c->note;
    hear_cell(step);
    ui_changed(ms);
}

static void tempo(int d, uint32_t ms) {
    key_used = true;
    if (SQ.ext) {
        ui_msg("THE TEMPO IS THE CLOCK'S", ms);
        return;
    }
    P.bpm = (uint8_t)clampi(P.bpm + d, BPM_MIN, BPM_MAX);
    ui_changed(ms);
}

static void tempo_preset(uint32_t ms) {
    static const uint8_t PRESET[] = {80, 100, 120, 140, 160};
    if (SQ.ext) {
        ui_msg("THE TEMPO IS THE CLOCK'S", ms);
        return;
    }
    unsigned i = 0;
    while (i < sizeof PRESET && PRESET[i] <= P.bpm) i++;
    P.bpm = i < sizeof PRESET ? PRESET[i] : PRESET[0];
    ui_changed(ms);
}

static void swing(int d, uint32_t ms) {
    key_used = true;
    P.swing = (uint8_t)clampi(P.swing + d, 0, SWING_MAX);
    ui_changed(ms);
}

static void swing_preset(uint32_t ms) {
    P.swing = (uint8_t)(P.swing >= SWING_MAX ? 0 : (P.swing / 10 + 1) * 10);
    ui_changed(ms);
}

// ---- the menu -------------------------------------------------------------------------------
enum { MI_SAVE, MI_LOAD, MI_COPY, MI_CLEAR_PAT, MI_CLEAR_SND, MI_VOLUME, MI_NOTES, MI_CLOCK, MI_FOLLOW,
       MI_NEW, MI_HUB, MI_HELP, MI_BACK, MI_N };

static bool item_shown(int i) { return i != MI_HUB || app.usb_asking; }

static void item_text(int i, char *s, size_t n) {
    switch (i) {
    case MI_SAVE: snprintf(s, n, "SAVE TO SLOT %d%s", menu_slot + 1, menu_slot == app.slot ? " (THIS ONE)" : ""); break;
    case MI_LOAD: snprintf(s, n, "LOAD SLOT %d", menu_slot + 1); break;
    case MI_COPY: snprintf(s, n, "COPY PATTERN %d TO %d", SQ.pat + 1, menu_copy + 1); break;
    case MI_CLEAR_PAT: snprintf(s, n, "CLEAR PATTERN %d", SQ.pat + 1); break;
    case MI_CLEAR_SND: snprintf(s, n, "CLEAR %s FROM PATTERN %d", SND_CELL[SQ.cur_snd], SQ.pat + 1); break;
    case MI_VOLUME: snprintf(s, n, "VOLUME %d", P.volume); break;
    case MI_NOTES: snprintf(s, n, "MIDI NOTES OUT: %s", SQ.midi_notes ? "ON" : "OFF"); break;
    case MI_CLOCK: snprintf(s, n, "MIDI CLOCK OUT: %s", SQ.midi_clock ? "ON" : "OFF"); break;
    case MI_FOLLOW: snprintf(s, n, "FOLLOW A MIDI CLOCK: %s", SQ.follow ? "ON" : "OFF"); break;
    case MI_NEW: snprintf(s, n, "NEW PROJECT IN SLOT %d", app.slot + 1); break;
    case MI_HUB: snprintf(s, n, "USE A USB HUB"); break;
    case MI_HELP: snprintf(s, n, "HELP"); break;
    default: snprintf(s, n, "BACK"); break;
    }
}

static void menu_move(int d) {
    do menu_item = (menu_item + d + MI_N) % MI_N;
    while (!item_shown(menu_item));
    confirm_item = -1;
}

static void settings_changed(void) {
    app.set.midi_notes = SQ.midi_notes;
    app.set.midi_clock = SQ.midi_clock;
    app.set.follow = SQ.follow;
    app.set_dirty = true;
}

static void menu_value(int d, uint32_t ms) {
    switch (menu_item) {
    case MI_SAVE:
    case MI_LOAD: menu_slot = (menu_slot + d + NSLOT) % NSLOT; break;
    case MI_COPY: menu_copy = (menu_copy + d + NPAT) % NPAT; break;
    case MI_VOLUME:
        P.volume = (uint8_t)clampi(P.volume + d, 0, VOL_MAX);
        ui_changed(ms);
        break;
    case MI_NOTES:
        seq_notes_off(&SQ);
        SQ.midi_notes = !SQ.midi_notes;
        settings_changed();
        break;
    case MI_CLOCK:
        SQ.midi_clock = !SQ.midi_clock;
        settings_changed();
        break;
    case MI_FOLLOW:
        SQ.follow = !SQ.follow;
        settings_changed();
        break;
    }
}

// a second press within 3 s, for what can't be undone
static bool confirmed(const char *what, uint32_t ms) {
    if (confirm_item == menu_item && ms - confirm_ms < 3000) {
        confirm_item = -1;
        return true;
    }
    confirm_item = menu_item;
    confirm_ms = ms;
    msgf(ms, "FIRE AGAIN TO %s", what);
    return false;
}

static void menu_fire(uint32_t ms) {
    pattern_t *pt = &P.pat[SQ.pat];
    switch (menu_item) {
    case MI_SAVE:
        if (!app.card) {
            ui_msg("NO CARD: NOTHING IS SAVED", ms);
            break;
        }
        if (menu_slot != app.slot) {
            app.slot = menu_slot;
            app.set.slot = (uint8_t)app.slot;
            app.set_dirty = true;
        }
        app.dirty = true;
        app.save_now = true;
        msgf(ms, "SAVING TO SLOT %d", app.slot + 1);
        menu_open = false;
        break;
    case MI_LOAD:
        if (!app.card) {
            ui_msg("NO CARD: NOTHING TO LOAD", ms);
            break;
        }
        app.load_slot = menu_slot;
        msgf(ms, "LOADING SLOT %d", menu_slot + 1);
        menu_open = false;
        break;
    case MI_COPY:
        if (menu_copy == SQ.pat) {
            ui_msg("PICK ANOTHER PATTERN", ms);
        } else if (pattern_empty(&P.pat[menu_copy]) || confirmed("COPY OVER IT", ms)) {
            P.pat[menu_copy] = *pt;
            ui_changed(ms);
            msgf(ms, "PATTERN %d COPIED TO %d", SQ.pat + 1, menu_copy + 1);
        }
        break;
    case MI_CLEAR_PAT:
        if (confirmed("CLEAR IT", ms)) {
            memset(pt, 0, sizeof *pt);
            ui_changed(ms);
            msgf(ms, "PATTERN %d CLEARED", SQ.pat + 1);
        }
        break;
    case MI_CLEAR_SND:
        if (confirmed("CLEAR IT", ms)) {
            for (int st = 0; st < NSTEP; st++) memset(&pt->c[st][SQ.cur_snd], 0, sizeof(cell_t));
            ui_changed(ms);
            msgf(ms, "%s CLEARED", SOUNDS[SQ.cur_snd].name);
        }
        break;
    case MI_NOTES:
    case MI_CLOCK:
    case MI_FOLLOW: menu_value(1, ms); break;
    case MI_NEW:
        if (confirmed("START AGAIN", ms)) {
            project_init(&P, false);
            ui_loaded();
            ui_changed(ms);
            ui_msg("A NEW PROJECT", ms);
            menu_open = false;
        }
        break;
    case MI_HUB:
        app.use_hub = true;
        menu_open = false;
        break;
    case MI_HELP:
        menu_open = false;
        help_page = 0;
        break;
    case MI_BACK: menu_open = false; break;
    }
}

static void open_menu(void) {
    let_go_fx();
    menu_open = true;
    menu_item = MI_SAVE;
    menu_slot = app.slot;
    menu_copy = (SQ.pat + 1) % NPAT;
    confirm_item = -1;
}

// ---- the inputs -------------------------------------------------------------------------------
static void stick(uint8_t dir, uint32_t ms) {
    const int dx = dir == IN_RIGHT ? 1 : dir == IN_LEFT ? -1 : 0;
    const int dy = dir == IN_DOWN ? 1 : dir == IN_UP ? -1 : 0;
    if (help_page >= 0) {
        if (dx) help_page = !help_page;
        return;
    }
    if (menu_open) {
        if (dy) menu_move(dy);
        if (dx) menu_value(dx, ms);
        return;
    }
    if (prev_key == K_HASH) {
        tempo(dx ? dx : -10 * dy, ms);
        return;
    }
    if (prev_key == 7) {
        swing(dx ? dx : -5 * dy, ms);
        return;
    }
    if (shift && mode == MODE_STEP) {
        note_edit(dx ? 12 * dx : -dy, ms);
        return;
    }
    const int c = cur[mode];
    cur[mode] = (uint8_t)(((c / 4 + dy + 4) % 4) * 4 + (c % 4 + dx + 4) % 4);
    if (mode == MODE_EFFECT && fx_held) {
        fx_held = (uint8_t)(cur[mode] + 1);
        seq_hold_fx(&SQ, fx_held);
    }
}

static void fire_press(uint32_t ms, uint32_t late) {
    if (help_page >= 0) {
        help_page = help_page ? -1 : 1;
        return;
    }
    if (menu_open) {
        menu_fire(ms);
        return;
    }
    const int c = cur[mode];
    switch (mode) {
    case MODE_STEP: {
        cell_t *x = cellp(c);
        if (shift) {
            if (x->flags & (CELL_LOCK_A | CELL_LOCK_B) || x->fx) {
                x->flags &= CELL_ON;
                x->fx = 0;
                ui_changed(ms);
                ui_msg("THE STEP'S OWN CLEARED", ms);
            }
        } else if (SQ.writing) {
            if (x->flags & CELL_ON) {
                memset(x, 0, sizeof *x);
            } else {
                x->flags = CELL_ON;
                x->note = last_note[SQ.cur_snd];
                hear_cell(c);
            }
            ui_changed(ms);
        } else {
            seq_audition(&SQ, c);
        }
        break;
    }
    case MODE_SOUND:
        SQ.cur_snd = (uint8_t)c;
        if (!shift) play_now(c, ms, late);
        break;
    case MODE_PATTERN:
        if (shift) {
            if (chain_n < CHAIN_MAX) chain_buf[chain_n++] = (uint8_t)c;
        } else {
            seq_pick(&SQ, c);
            if (SQ.state == SEQ_PLAY) msgf(ms, "PATTERN %d NEXT", c + 1);
            ui_changed(ms);
        }
        break;
    case MODE_EFFECT:
        fx_held = (uint8_t)(c + 1);
        seq_hold_fx(&SQ, fx_held);
        break;
    }
}

static void fire_release(void) {
    if (mode == MODE_EFFECT) let_go_fx();
}

static void key_down(int k, uint32_t ms) {
    if (help_page >= 0) {
        help_page = -1;
        return;
    }
    if (menu_open) {
        if (k == K_STAR) menu_open = false;
        if (k == 0) transport(ms);
        return;
    }
    switch (k) {
    case 0: transport(ms); break;
    case 1: set_mode(MODE_SOUND); break;
    case 2: set_mode(MODE_PATTERN); break;
    case 4: set_mode(MODE_EFFECT); break;
    case 3:
        SQ.writing = !SQ.writing;
        ui_msg(SQ.writing ? "WRITING ON" : "WRITING OFF", ms);
        break;
    case 5: param(0, -1, ms); break;
    case 6: param(0, 1, ms); break;
    case 8: param(1, -1, ms); break;
    case 9: param(1, 1, ms); break;
    case 7:
    case K_HASH: key_used = false; break;
    case K_STAR: open_menu(); break;
    }
    key_rep = ms + 400;
}

static void key_hold(int k, uint32_t ms) {
    if (menu_open || help_page >= 0 || (int32_t)(ms - key_rep) < 0) return;
    key_rep = ms + 70;
    switch (k) {
    case 5: param(0, -1, ms); break;
    case 6: param(0, 1, ms); break;
    case 8: param(1, -1, ms); break;
    case 9: param(1, 1, ms); break;
    }
}

static void key_up(int k, uint32_t ms) {
    if (menu_open || help_page >= 0) return;
    if (k == 7 && !key_used) swing_preset(ms);
    if (k == K_HASH && !key_used) tempo_preset(ms);
}

void ui_input(uint8_t held, int key, uint32_t ms, uint32_t late) {
    held |= cell_fire;
    const uint8_t down = held & ~prev_held, up = prev_held & ~held;
    shift = held & IN_SHIFT;
    if ((down & IN_SHIFT) && mode == MODE_PATTERN && !menu_open && help_page < 0) {
        chaining = true;
        chain_n = 0;
    }
    if ((up & IN_SHIFT) && chaining) {
        chaining = false;
        if (chain_n) {
            seq_chain(&SQ, chain_buf, chain_n);
            ui_changed(ms);
            msgf(ms, "A CHAIN OF %d PATTERNS%s", chain_n, SQ.state == SEQ_PLAY ? " NEXT" : "");
        }
    }
    if (key != prev_key) {
        const int was = prev_key;
        prev_key = key;
        if (was >= 0) key_up(was, ms);
        if (key >= 0) key_down(key, ms);
    } else if (key >= 0) {
        key_hold(key, ms);
    }
    for (int d = 0; d < 4; d++) {
        const uint8_t bit = (uint8_t)(1u << d);
        if (down & bit) {
            stick(bit, ms);
            dir_rep[d] = ms + 350;
        } else if ((held & bit) && (int32_t)(ms - dir_rep[d]) >= 0) {
            stick(bit, ms);
            dir_rep[d] = ms + 90;
        }
    }
    if (down & IN_FIRE) fire_press(ms, late);
    if (up & IN_FIRE) fire_release();
    prev_held = held;
}

void ui_cell(int cell, bool down, uint32_t ms) {
    if (down) {
        if (help_page >= 0 || menu_open) return;
        cur[mode] = (uint8_t)cell;
        cell_key = cell;
        if (prev_held & IN_FIRE) {          // already held (another cell key): this one's press now
            if (mode == MODE_EFFECT) let_go_fx();
            fire_press(ms, 8000);
        }
        cell_fire = IN_FIRE;
    } else if (cell == cell_key) {
        cell_fire = 0;
        cell_key = -1;
    }
}

void ui_midi_note(int ch, int note, int vel, uint32_t ms) {
    if (vel == 0) return;
    int snd = SQ.cur_snd;
    if (ch == 9)
        for (int s = 0; s < NDRUM; s++)
            if (SOUNDS[s].midi_note == note) snd = s;
    int ofs = 0;
    if (snd_melodic(snd)) {
        ofs = note - SOUNDS[snd].root;
        while (ofs > SOUNDS[snd].hi) ofs -= 12;
        while (ofs < SOUNDS[snd].lo) ofs += 12;
        ofs = clampi(ofs, SOUNDS[snd].lo, SOUNDS[snd].hi);
        last_note[snd] = (int8_t)ofs;
    }
    seq_live(&SQ, snd, P.a[snd], P.b[snd], note_of(snd, ofs), false);
    if (!SQ.writing) return;
    if (SQ.state == SEQ_PLAY) {
        if (seq_record(&SQ, snd, ofs, 3000) >= 0) ui_changed(ms);
        return;
    }
    // stopped: step by step, from the steps' cursor
    const int step = cur[MODE_STEP];
    cell_t *c = &P.pat[SQ.pat].c[step][snd];
    c->flags |= CELL_ON;
    c->note = (int8_t)ofs;
    cur[MODE_STEP] = (uint8_t)((step + 1) % NSTEP);
    msgf(ms, "%s ON STEP %d", SOUNDS[snd].name, step + 1);
    ui_changed(ms);
}

// ---- the screen -------------------------------------------------------------------------------
// the parrot, 16x16: R red, Y yellow, G green, K dark green, B blue, D the
// perch. Each 8-pixel half of a row has one colour and black, or two
// colours and no black.
static const char *const PARROT[16] = {
    "................", "...RRRR.........", "..RRRRRR........", "..RR.RRRYYY.....",
    ".RRRRRRRYYYY....", ".RRRRRRR..YY....", ".RRRRRRR...Y....", "..GGGGGG........",
    ".GGGGGGGG.......", "GKKKGGGGGG......", "GKKKKGGGGG......", "GGKKKGGGG.......",
    "..GGGGGG........", "DDDDDDDDDDDDDDDD", "...BBBB.........", "....BB..........",
};

static void parrot(canvas_t *c, int x0, int y0) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            uint8_t k;
            switch (PARROT[y][x]) {
            case 'R': k = C_MRED; break;
            case 'Y': k = C_LYELLOW; break;
            case 'G': k = C_MGREEN; break;
            case 'K': k = C_DGREEN; break;
            case 'B': k = C_LBLUE; break;
            case 'D': k = C_DYELLOW; break;
            default: continue;
            }
            canvas_fill(c, x0 + x, y0 + y, 1, 1, k);
        }
}

static void text(canvas_t *c, int x, int y, uint8_t ink, const char *s) { canvas_text(c, x, y, s, ink, 1); }

static void __attribute__((format(printf, 5, 6))) textf(canvas_t *c, int x, int y, uint8_t ink, const char *fmt, ...) {
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    canvas_text(c, x, y, s, ink, 1);
}

static int cell_x(int i) { return 16 + 40 * (i % 4); }
static int cell_y(int i) { return 28 + 32 * (i / 4); }

// text centred in a cell's 32 pixels
static void centred(canvas_t *c, int x, int y, uint8_t ink, const char *s) {
    const int n = (int)strlen(s);
    text(c, x + (32 - 8 * n) / 2, y, ink, s);
}

static bool in_chain(int pat) {
    for (int i = 0; i < P.chain_len; i++)
        if (P.chain[i] == pat) return true;
    return false;
}

// (a cell's two lines are 7 characters at most: GCC sees that a huge number would
// cut them short, which can't happen with the cell numbers and counts here)
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
static void draw_cell(canvas_t *c, int i) {
    const int x = cell_x(i), y = cell_y(i);
    uint8_t bg, fg, fg2;
    char l1[8] = "", l2[8] = "";
    const bool playing = SQ.state == SEQ_PLAY;
    switch (mode) {
    case MODE_STEP: {
        const int snd = SQ.cur_snd;
        const cell_t *x0 = &P.pat[SQ.pat].c[i][snd];
        const bool on = x0->flags & CELL_ON, here = playing && SQ.last_src == i;
        bg = on ? (here ? C_WHITE : C_LYELLOW) : (here ? C_GRAY : C_DBLUE);
        fg = on || here ? C_BLACK : C_LBLUE;
        fg2 = on || here ? C_DRED : C_LBLUE;
        if (x0->fx) snprintf(l1, sizeof l1, "%-2d%s", i + 1, FX_CODE[x0->fx]);
        else snprintf(l1, sizeof l1, "%d", i + 1);
        int others = 0;
        for (int s = 0; s < NSOUND; s++) others += s != snd && (P.pat[SQ.pat].c[i][s].flags & CELL_ON);
        const bool locked = x0->flags & (CELL_LOCK_A | CELL_LOCK_B);
        if (on && snd_melodic(snd)) {
            char nn[5];
            note_name(seq_note(snd, x0->note), nn);
            snprintf(l2, sizeof l2, "%s%s", nn, locked ? "*" : "");
        } else if (on && locked) {
            snprintf(l2, sizeof l2, "OWN");
        } else if (others) {
            snprintf(l2, sizeof l2, "+%d", others);
        }
        break;
    }
    case MODE_SOUND: {
        const bool picked = i == SQ.cur_snd, busy = app.sy.busy >> i & 1;
        bg = picked ? C_LYELLOW : busy ? C_WHITE : i < NDRUM ? C_DGREEN : C_DRED;
        fg = picked || busy ? C_BLACK : C_WHITE;
        fg2 = picked || busy ? C_DRED : i < NDRUM ? C_LGREEN : C_LRED;
        snprintf(l1, sizeof l1, "%s", SND_CELL[i]);
        int n = 0;
        for (int st = 0; st < NSTEP; st++) n += P.pat[SQ.pat].c[st][i].flags & CELL_ON;
        if (n) snprintf(l2, sizeof l2, "%d", n);
        break;
    }
    case MODE_PATTERN: {
        const bool now = i == SQ.pat, next = SQ.pend && SQ.pend_chain[0] == i;
        if (now) bg = C_WHITE;
        else if (next) bg = C_LYELLOW;
        else if (in_chain(i)) bg = C_LGREEN;
        else if (!pattern_empty(&P.pat[i])) bg = C_DGREEN;
        else bg = C_DBLUE;
        fg = bg == C_DGREEN ? C_WHITE : bg == C_DBLUE ? C_LBLUE : C_BLACK;
        fg2 = fg == C_BLACK ? C_DRED : fg;
        snprintf(l1, sizeof l1, "%d", i + 1);
        if (now) snprintf(l2, sizeof l2, "%s", playing ? "PLAY" : "EDIT");
        else if (next) snprintf(l2, sizeof l2, "NEXT");
        break;
    }
    default: {
        const bool held = fx_held == i + 1, on = SQ.fx == i + 1;
        bg = held ? C_WHITE : on ? C_LYELLOW : C_MAGENTA;
        fg = held || on ? C_BLACK : C_WHITE;
        fg2 = fg;
        snprintf(l1, sizeof l1, "%s", FX_CELL[i][0]);
        snprintf(l2, sizeof l2, "%s", FX_CELL[i][1]);
        break;
    }
    }
    canvas_fill(c, x, y, 32, 28, bg);
    centred(c, x, y + 5, fg, l1);
    centred(c, x, y + 16, fg2, l2);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

static void draw_cursor(canvas_t *c) {
    const int i = cur[mode], x = cell_x(i), y = cell_y(i);
    const uint8_t k = SQ.writing ? C_LRED : C_WHITE;
    canvas_fill(c, x - 4, y - 3, 40, 2, k);
    canvas_fill(c, x - 4, y + 29, 40, 2, k);
    canvas_fill(c, x - 4, y - 3, 2, 34, k);
    canvas_fill(c, x + 34, y - 3, 2, 34, k);
}

static void draw_panel(canvas_t *c) {
    const int x = 176, snd = SQ.cur_snd;
    const sound_def_t *sd = &SOUNDS[snd];
    text(c, x, 28, MODE_INK[mode], MODE_NAME[mode]);
    text(c, x, 40, snd < NDRUM ? C_LGREEN : C_LRED, sd->name);
    // A and B: the step's own (red) where the cursor's step has them
    const cell_t *cc = mode == MODE_STEP ? cellp(cur[MODE_STEP]) : NULL;
    for (int w = 0; w < 2; w++) {
        const bool own = cc && (cc->flags & CELL_ON) && (cc->flags & (w ? CELL_LOCK_B : CELL_LOCK_A));
        const int v = own ? (w ? cc->b : cc->a) : (w ? P.b[snd] : P.a[snd]);
        char val[4];
        param_text(snd, w, v, val);
        textf(c, x, 50 + 10 * w, own ? C_LRED : C_WHITE, "%-5s%3s", w ? sd->b_name : sd->a_name, val);
    }
    if (snd_melodic(snd)) {
        const bool on = cc && (cc->flags & CELL_ON);
        char nn[5];
        note_name(seq_note(snd, on ? cc->note : last_note[snd]), nn);
        textf(c, x, 70, on ? C_WHITE : C_GRAY, "NOTE %s", nn);
    }
    textf(c, x, 84, C_CYAN, "PAT %d", SQ.pat + 1);
    textf(c, x, 94, C_GRAY, "%d OF %d", SQ.chain_pos + 1, P.chain_len);
    textf(c, x, 108, SQ.ext ? C_CYAN : C_WHITE, "%d BPM", seq_bpm(&SQ));
    textf(c, x, 118, C_WHITE, "SWING %d", P.swing);
    if (SQ.writing) cvs_line(c, x, 131, 64, " WRITE", C_WHITE, C_MRED, 1);
    const char *st = SQ.state == SEQ_PLAY ? (SQ.ext ? "SYNC" : "PLAY") : SQ.state == SEQ_PAUSE ? "PAUSE" : "STOP";
    text(c, x, 143, SQ.state == SEQ_PLAY ? C_LGREEN : SQ.state == SEQ_PAUSE ? C_LYELLOW : C_GRAY, st);
}

static void draw_menu(canvas_t *c) {
    int row = 0;
    for (int i = 0; i < MI_N; i++) {
        if (!item_shown(i)) continue;
        char s[40];
        item_text(i, s, sizeof s);
        const int y = 28 + 9 * row++;
        if (i == menu_item) cvs_line(c, 16, y, 224, s, C_BLACK, C_LYELLOW, 1);
        else text(c, 16, y, C_WHITE, s);
    }
}

static const char *const HELP[2][14] = {
    {
        "HELP 1 OF 2: THE CONTROLLER",
        "STICK    MOVE THE CURSOR",
        "FIRE     PRESS A CELL",
        "R FIRE   HOLD FOR SHIFT",
        "0  PLAY, STOP. SHIFT: PAUSE",
        "1  SOUNDS     2  PATTERNS",
        "4  EFFECTS    3  WRITE",
        "5 6  A DOWN, UP  8 9  B",
        "SHIFT+5 6 8 9  STEP'S OWN",
        "SHIFT+STICK    STEP'S NOTE",
        "SHIFT+FIRE     CLEAR THOSE",
        "7 SWING  # TEMPO, OR HOLD",
        "  AND MOVE THE STICK",
        "*  MENU     FIRE: PAGE 2",
    },
    {
        "HELP 2 OF 2: USB",
        "KEYBOARD 1234 QWER ASDF ZXCV",
        "  ARE THE CELLS",
        "SPACE PLAY   ARROWS MOVE",
        "ENTER FIRE   SHIFT SHIFT",
        "F1 SOUNDS    F2 PATTERNS",
        "F3 WRITE     F4 EFFECTS",
        "5-9 0 AS ON THE KEYPAD",
        "T TEMPO  ESC MENU  H HELP",
        "PAD: BOTTOM BUTTON FIRE",
        "RIGHT SHIFT  TOP MENU",
        "LEFT TEMPO   START PLAY",
        "SELECT MODE  L R A  ZL ZR B",
        "L3 WRITE  R3 SWING",
    },
};

static void draw_help(canvas_t *c) {
    for (int i = 0; i < 14; i++) text(c, 16, 28 + 9 * i, i ? C_WHITE : C_LYELLOW, HELP[help_page][i]);
}

static void hint(char *s, size_t n) {
    if (menu_open) {
        snprintf(s, n, "FIRE: DO IT  LEFT/RIGHT: SET");
    } else if (help_page >= 0) {
        snprintf(s, n, "FIRE: NEXT PAGE  A KEY: BACK");
    } else if (mode == MODE_STEP) {
        snprintf(s, n, "%s", SQ.writing ? "FIRE: THE SOUND ON OR OFF" : "FIRE: HEAR IT  3: WRITE");
    } else if (mode == MODE_SOUND) {
        snprintf(s, n, "%s", SQ.writing && SQ.state == SEQ_PLAY ? "FIRE: PLAY AND RECORD IT" : "FIRE: PICK A SOUND, PLAY IT");
    } else if (mode == MODE_PATTERN) {
        if (chaining) {
            size_t o = (size_t)snprintf(s, n, "CHAIN:");
            for (int i = chain_n > 7 ? chain_n - 7 : 0; i < chain_n && o < n; i++)
                o += (size_t)snprintf(s + o, n - o, " %d", chain_buf[i] + 1);
        } else {
            snprintf(s, n, "FIRE: NEXT. SHIFT: A CHAIN");
        }
    } else {
        const int f = fx_held ? fx_held : cur[MODE_EFFECT] + 1;
        snprintf(s, n, fx_held ? "%s" : "%s: HOLD FIRE", FX_NAME[f]);
    }
}

void ui_draw(canvas_t *c, uint32_t ms) {
    canvas_fill(c, 0, 0, VDP_W, VDP_H, C_BLACK);
    parrot(c, 16, 6);
    text(c, 40, 10, C_LYELLOW, "PSG TRACKER");
    if (app.card) {
        textf(c, 176, 10, C_GRAY, "SLOT %d", app.slot + 1);
        if (app.dirty) text(c, 232, 10, C_LRED, "*");
    } else {
        text(c, 176, 10, C_LRED, "NO CARD");
    }
    if (help_page >= 0) {
        draw_help(c);
    } else if (menu_open) {
        draw_menu(c);
    } else {
        for (int i = 0; i < NSTEP; i++) draw_cell(c, i);
        draw_cursor(c);
        draw_panel(c);
    }
    char s[40];
    if ((int32_t)(msg_until - ms) > 0) {
        text(c, 16, 160, C_WHITE, msg);
    } else {
        hint(s, sizeof s);
        s[28] = 0;
        text(c, 16, 160, C_GRAY, s);
    }
    text(c, 16, 172, C_LBLUE, app.usb);
}
