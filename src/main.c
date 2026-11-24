// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// PSG Tracker: a 16-step sequencer and sound box for the console's sound
// chip, the SN76489.
//
//   psgt.h, sounds.c   the project and the 16 sounds' table
//   synth.c            the sounds, made 500 times a second as the chip's bytes
//   seq.c              the sequencer: steps, swing, the chain, effects, MIDI
//   ui.c               the controls and the screen
//   proj.c             the projects on the card
//   main.c             this: the loop, and every device turned into ui.c's inputs
//
// It runs on the SDK's screen kernel. The kernel reads the sound mailbox
// all the time (between a list's commands too), so the sound can change
// every 2 ms, which keeps envelopes, sweeps and arpeggios smooth.
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "../midihello/mailbox.h"
#include "cvinput.h"
#include "cvkernel.h"
#include "cvscreen.h"
#include "cvusb.h"
#include "handoff.h"
#include "proj.h"
#include "songs.h"
#include "rom_image.h"
#include "ui.h"

#define P  (app.p)
#define SQ (app.sq)

// ---- a record of the sound, on the Mac only ------------------------------------------------
// PSGT_CAPTURE=file: every mailbox write with its time, for test/loudness.sh
// to play to the real kernel in MAME (the kit's replay plays a screen
// plugin's pictures, not its sound). The cart's build has none of it.
#ifndef PSGT_CART
#include <stdlib.h>
static FILE *cap;
static void cap_open(void) {
    const char *f = getenv("PSGT_CAPTURE");
    if (f) cap = fopen(f, "wb");
}
static void cap_put(uint32_t t, uint8_t kind, const uint8_t *b, int n) {
    if (!cap) return;
    const uint8_t h[5] = {(uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24), kind};
    fwrite(h, 1, 5, cap);
    fwrite(b, 1, (size_t)n, cap);
    fflush(cap);
}
#else
static void cap_open(void) {}
static void cap_put(uint32_t t, uint8_t kind, const uint8_t *b, int n) {
    (void)t, (void)kind, (void)b, (void)n;
}
#endif

static uint64_t now_us;         // since the start
static bool triggered;          // a sound started: work its bytes out now

// ---- the sequencer's outputs ------------------------------------------------------------------
static bool on_trigger(void *ctx, int snd, int a, int b, int note, uint32_t batch, uint32_t step_us) {
    (void)ctx;
    triggered = true;
    return synth_trigger(&app.sy, snd, a, b, note, batch, step_us);
}

static void on_midi(void *ctx, const uint8_t *m, int n) {
    (void)ctx;
    cvusb_midi_send(m, (uint32_t)n);    // false: nowhere to send it, which is fine
}

static const seq_io_t IO = {on_trigger, on_midi};

// ---- the sound: the synth's bytes to the mailbox ----------------------------------------------
static uint8_t nseq, snd_last[MB_SND_LEN];
static uint64_t snd_at;

static void sound(void) {
    synth_t *sy = &app.sy;
    sy->octave = SQ.mod_octave;
    sy->chop_shut = SQ.mod_chop;
    sy->mute_drums = SQ.mod_mute_drums;
    sy->mute_tunes = SQ.mod_mute_tunes;
    sy->brake = SQ.mod_brake;
    sy->volume = P.volume;
    synth_tick(sy);
    uint8_t nctl;
    const bool nc = synth_take_nctl(sy, &nctl);
    if (nc) {
        cvk_mb(MB_NCTL, nctl);
        cvk_mb(MB_NSEQ, ++nseq);        // (written with the sound below: that restarts the noise)
        cap_put((uint32_t)now_us, 1, &nctl, 1);
    }
    // again every 100 ms even if it is the same, as the kit asks
    if (nc || memcmp(snd_last, sy->bytes, MB_SND_LEN) || now_us - snd_at >= 100000) {
        memcpy(snd_last, sy->bytes, MB_SND_LEN);
        snd_at = now_us;
        cvk_sound(sy->bytes);
        cap_put((uint32_t)now_us, 0, sy->bytes, MB_SND_LEN);
    }
}

// ---- the inputs -------------------------------------------------------------------------------
static cvin_t in;               // player 1: the console's controller and USB pad 1
static uint8_t kb_held;         // the keyboard's arrows, Enter and Shift, as IN_*
static int kb_key = -1;         // a keyboard key standing for a keypad key
static uint8_t kb_key_usage;
static uint32_t pad_prev;

// HID usages: the 4x4 block of cells, and the keys that are the keypad's
static const uint8_t CELL_KEY[NSTEP] = {0x1E, 0x1F, 0x20, 0x21, 0x14, 0x1A, 0x08, 0x15,
                                        0x04, 0x16, 0x07, 0x09, 0x1D, 0x1B, 0x06, 0x19};

static int key_of(uint8_t usage) {
    switch (usage) {
    case 0x22: return 5;
    case 0x23: return 6;
    case 0x24: return 7;
    case 0x25: return 8;
    case 0x26: return 9;
    case 0x27: return 0;
    case 0x2C: return 0;        // space: play and stop
    case 0x29: return K_STAR;   // Esc: the menu
    case 0x17: return K_HASH;   // T: the tempo
    case 0x3A: return 1;        // F1-F4: as the keypad's 1-4
    case 0x3B: return 2;
    case 0x3C: return 3;
    case 0x3D: return 4;
    default: return -1;
    }
}

static void key_in(const cvkey_t *k, uint32_t ms) {
    kb_held = (uint8_t)((kb_held & ~IN_SHIFT) | (k->mods & CVKEY_SHIFT ? IN_SHIFT : 0));
    uint8_t bit = 0;
    switch (k->usage) {
    case 0x52: bit = IN_UP; break;
    case 0x51: bit = IN_DOWN; break;
    case 0x50: bit = IN_LEFT; break;
    case 0x4F: bit = IN_RIGHT; break;
    case 0x28: bit = IN_FIRE; break;
    case 0x0B:
        if (k->down) ui_help();
        return;
    }
    if (bit) {
        kb_held = (uint8_t)(k->down ? kb_held | bit : kb_held & ~bit);
        return;
    }
    for (int i = 0; i < NSTEP; i++)
        if (CELL_KEY[i] == k->usage) {
            ui_cell(i, k->down, ms);
            return;
        }
    const int key = key_of(k->usage);
    if (key < 0) return;
    if (k->down) {
        kb_key = key;
        kb_key_usage = k->usage;
    } else if (k->usage == kb_key_usage) {
        kb_key = -1;
    }
}

static void midi_in(const uint8_t *m, int n, uint32_t ms) {
    if (m[0] >= 0xF0) seq_midi_in(&SQ, m, n);       // clock, start, stop, continue, song position
    else if ((m[0] & 0xF0) == 0x90 && n == 3) ui_midi_note(m[0] & 15, m[1], m[2], ms);
}

static bool leaving;            // the way back to the menu is held: save at once

static void inputs(uint32_t ms) {
    cvin_update(&in);
    gamepad_t gp;
    const uint32_t b = cvusb_pad(0, &gp) ? gp.buttons : 0;
    if (b & ~pad_prev & GP_MINUS) ui_next_mode();   // Select
    pad_prev = b;
    const int pad_key = b & GP_PLUS ? 0 : b & GP_L ? 5 : b & GP_R ? 6 : b & GP_ZL ? 8 : b & GP_ZR ? 9
                      : b & (GP_HOME | GP_LSTICK) ? 3 : b & GP_RSTICK ? 7 : -1;
    const uint8_t held = (uint8_t)(in.held | kb_held);
    const int key = in.key >= 0 ? in.key : kb_key >= 0 ? kb_key : pad_key;
    // how long ago a fire press was made: the console's controller takes two
    // reports, a frame apart, to count
    const uint32_t late = in.console_held & CVIN_FIRE_L ? 25000 : ui_cell_fire() ? 8000 : 6000;
    ui_input(held, key, ms, late);
    leaving = ((in.held & (CVIN_FIRE_L | CVIN_FIRE_R)) == (CVIN_FIRE_L | CVIN_FIRE_R) && in.key == CVIN_STAR) ||
              (b & (GP_MINUS | GP_PLUS)) == (GP_MINUS | GP_PLUS);
}

// ---- the USB line -------------------------------------------------------------------------------
static void usb_line(void) {
    const cvusb_mode_t mode = cvusb_mode();
    app.usb_asking = mode == CVUSB_ASKING || mode == CVUSB_WAITING;
    if (app.use_hub) {
        app.use_hub = false;
        cvusb_host_now();
    }
    cvusb_status_t s;
    cvusb_status(&s);
    char *u = app.usb;
    const size_t n = sizeof app.usb;
    switch (mode) {
    case CVUSB_WAITING: snprintf(u, n, "USB: LOOKING FOR A COMPUTER"); break;
    case CVUSB_ASKING: snprintf(u, n, "USB: THE COMPUTER IS ASKING"); break;
    case CVUSB_DEVICE: snprintf(u, n, "%s", SQ.ext ? "USB: MIDI, ON ITS CLOCK" : "USB: MIDI ON A COMPUTER"); break;
    case CVUSB_HOST: {
        char pads[8] = "PAD";
        if (s.pads > 1) snprintf(pads, sizeof pads, "%u PADS", (unsigned)s.pads % 10u);
        if (!s.pads && !s.keyboards && !s.midi) {
            snprintf(u, n, "USB HUB: NOTHING IN IT YET");
        } else {
            char line[64] = "USB HUB:";
            const char *part[3] = {s.pads ? pads : NULL, s.keyboards ? "KEYS" : NULL, s.midi ? "MIDI" : NULL};
            const char *sep = " ";
            for (int i = 0; i < 3; i++)
                if (part[i]) {
                    strcat(line, sep);
                    strcat(line, part[i]);
                    sep = ", ";
                }
            snprintf(u, n, "%.28s", line);
        }
        break;
    }
    default: snprintf(u, n, "USB: OFF"); break;
    }
}

// ---- the card -----------------------------------------------------------------------------------
static bool announce;           // say when this save is done
static uint64_t wrote_at;

static void note_update(void) {
    static char note[33], last[33];
    if (!app.card) snprintf(note, sizeof note, "PSG Tracker: no card");
    else snprintf(note, sizeof note, "PSG Tracker: slot %u%s", (unsigned)(app.slot + 1) % 100u,
                  app.dirty || proj_busy() ? " not saved" : " saved");
    if (strcmp(note, last)) {
        strcpy(last, note);
        cvk_note(note);         // the menu's bottom line when RESET takes the console back
    }
}

static void saved_msg(uint32_t ms) {
    char s[29];
    snprintf(s, sizeof s, "SAVED IN SLOT %u", (unsigned)(app.slot + 1) % 100u);
    ui_msg(s, ms);
}

static void storage(uint32_t ms) {
    if (!app.card) return;
    if (proj_busy()) {
        // a sector at a time; while it plays, one every 4 ms at most
        if (!leaving && SQ.state == SEQ_PLAY && now_us - wrote_at < 4000) return;
        wrote_at = now_us;
        if (proj_task()) return;
        if (proj_failed()) ui_msg("THE SAVE DIDN'T WRITE", ms);
        else if (announce) saved_msg(ms);
        return;
    }
    if (app.set_dirty) {
        app.set_dirty = false;
        proj_save_settings(&app.set);
        return;
    }
    if (app.load_slot >= 0 && app.dirty) app.save_now = true;     // this one first
    if (leaving && app.dirty) app.save_now = true;
    if (app.dirty) {
        const uint32_t quiet = ms - app.dirty_ms;
        if (app.save_now || quiet >= (SQ.state == SEQ_PLAY ? 5000u : 1500u)) {
            announce = app.save_now && app.load_slot < 0;
            app.save_now = false;
            app.dirty = false;
            if (!proj_save(app.slot, &P)) ui_msg("THE SAVE DIDN'T START", ms);
        }
        return;
    }
    if (app.save_now) {         // SAVE with nothing new
        app.save_now = false;
        saved_msg(ms);
    }
    if (app.load_slot >= 0) {
        const int slot = app.load_slot;
        app.load_slot = -1;
        seq_stop(&SQ);
        char s[29];
        if (proj_load(slot, &P)) {
            snprintf(s, sizeof s, "SLOT %u LOADED", (unsigned)(slot + 1) % 100u);
        } else {
            const char *what = project_for_slot(&P, slot);
            if (what) snprintf(s, sizeof s, "SLOT %u: %s", (unsigned)(slot + 1) % 100u, what);
            else snprintf(s, sizeof s, "SLOT %u WAS EMPTY: A NEW ONE", (unsigned)(slot + 1) % 100u);
        }
        ui_msg(s, ms);
        app.slot = slot;
        app.set.slot = (uint8_t)slot;
        app.set_dirty = true;
        app.dirty = false;
        ui_loaded();
    }
}

static void start_project(void) {
    app.set = (settings_t){0, true, true, true};
    app.card = proj_start();
    if (app.card) proj_load_settings(&app.set);
    app.slot = app.set.slot;
    // the last one used; slot 1 the first time holds a beat to start from,
    // and slots 2 and 3 a song each (songs.h)
    if (!app.card || !proj_load(app.slot, &P)) project_for_slot(&P, app.slot);
    seq_init(&SQ, &P, &IO, NULL);
    SQ.midi_notes = app.set.midi_notes;
    SQ.midi_clock = app.set.midi_clock;
    SQ.follow = app.set.follow;
    synth_init(&app.sy);
    ui_loaded();
}

// ---- the screen ---------------------------------------------------------------------------------
static cvs_t screen;
static uint8_t list[CVS_LIST_MAX];
static uint32_t draw_ms;

static void draw(canvas_t *c, bool all, void *ctx) {
    (void)all;
    (void)ctx;
    ui_draw(c, draw_ms);        // all of it each time: only what changed reaches the console
}

int main(void) {
    static const cvk_config_t cfg = {rom_image, addr_line, data_bit, handoff_bin, HANDOFF_BIN_LEN};
    cvk_start(&cfg);
    cvs_init(&screen);
    cvin_init(&in);
    cap_open();
    ui_init();
    start_project();            // the card: a second or so, with the screen standing still
    if (!app.card) ui_msg(proj_why(), 0);
    note_update();
    cvusb_start();              // a MIDI device for 1.5 s, then a host if no computer takes it

    uint32_t t_last = time_us_32(), t_tick = t_last, t_draw = t_last;
    for (;;) {
        const uint32_t t = time_us_32();
        cvk_task(t);            // every pass: RESET, the power, the way back to the menu
        cvusb_task();
        const uint32_t dt = t - t_last;
        t_last = t;
        now_us += dt;
        const uint32_t ms = (uint32_t)(now_us / 1000);
        seq_run(&SQ, dt > 50000 ? 50000 : dt);
        uint8_t m[3];
        int mn;
        while ((mn = cvusb_midi_read(m)) > 0) midi_in(m, mn, ms);
        cvkey_t k;
        while (cvusb_key(&k)) key_in(&k, ms);
        int kind;
        uint8_t bits;
        while (cvk_report(t, &kind, &bits)) {
            if (kind == REPORT_KIND_HELLO || kind == REPORT_KIND_ACK)
                cvs_report(&screen, kind == REPORT_KIND_HELLO, bits & 31, t);
            else
                cvin_report(&in, kind, bits);
        }
        if (SQ.dirty) {
            SQ.dirty = false;
            ui_changed(ms);
        }
        // the controls and the sound: every 2 ms, and at once when a sound starts
        if (t - t_tick >= SYNTH_TICK_US || triggered) {
            t_tick = t;
            triggered = false;
            inputs(ms);
            sound();
        }
        storage(ms);
        if (t - t_draw >= 20000) {
            t_draw = t;
            draw_ms = ms;
            usb_line();
            note_update();
            const size_t n = cvs_update(&screen, draw, NULL, list, sizeof list, t);
            if (n) cvk_list(list, n, screen.out_full, screen.seq);
        }
    }
}
