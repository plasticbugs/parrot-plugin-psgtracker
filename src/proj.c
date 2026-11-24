// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// proj.c -- the projects on the card (proj.h).
#include <string.h>

#include "cvsd.h"               // the card: cvsd_*, and fsro.h's files and folders
#include "proj.h"

#define COPY_SECS  41           // a header and 40 sectors of patterns
#define FILE_SECS  (2 * COPY_SECS)
#define FILE_BYTES (FILE_SECS * 512)
#define MAGIC      "PSGTRAK1"
#define SET_MAGIC  "PSGTSET1"

_Static_assert(sizeof(cell_t) == 5, "cell_t is 5 bytes on the card");
_Static_assert(sizeof(pattern_t) * NPAT == 40 * 512, "the patterns are 40 sectors");

static fs_t fs;                 // big (an open file's map): static
static bool ready;
static const char *why = "NOT STARTED";
static uint8_t sec[512];

// the save going on
static project_t snap;
static int job_slot = -1, job_copy, job_next;   // job_next: the next sector, 0-40 (40: the header)
static uint32_t job_gen, job_sum;
static int saved_slot = -1;
static bool failed;

bool proj_ready(void) { return ready; }
const char *proj_why(void) { return why; }
bool proj_busy(void) { return job_slot >= 0; }
int proj_saved_slot(void) { return saved_slot; }
bool proj_failed(void) { return failed; }

static int name16(const char *s, uint16_t *out) {
    int n = 0;
    for (; s[n]; n++) out[n] = (uint8_t)s[n];
    return n;
}

static void slot_name(int slot, char out[12]) {
    memcpy(out, "PROJ00.PST", 11);
    out[4] = (char)('0' + (slot + 1) / 10);
    out[5] = (char)('0' + (slot + 1) % 10);
}

static uint32_t fnv(uint32_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool proj_start(void) {
    if (!cvsd_card_in()) {
        why = "NO CARD";
        return false;
    }
    if (!cvsd_init()) {
        why = "THE CARD DIDN'T START";
        return false;
    }
    if (fs_mount(&fs, cvsd_read) != FS_OK) {
        why = "NO FAT OR EXFAT ON THE CARD";
        return false;
    }
    fs_set_writer(&fs, cvsd_write);
    uint16_t name[16];
    const int n = name16(&PROJ_FOLDER[1], name);
    fs_file_t dir;
    bool made;
    if (fs_mkdir(&fs, "/", name, n, &dir, &made) != FS_OK) {
        why = "NO FOLDER " PROJ_FOLDER;
        return false;
    }
    ready = true;
    why = NULL;
    return true;
}

// open a file in the folder: found, or made `bytes` long (0: found only)
static bool open_file(const char *file, uint32_t bytes) {
    uint16_t name[16];
    const int n = name16(file, name);
    fs_file_t f;
    bool made;
    int r = fs_create(&fs, PROJ_FOLDER, name, n, bytes, &f, &made);
    if (r == FS_OK && bytes && f.size != bytes) {       // not ours: made again
        if (fs_delete(&fs, PROJ_FOLDER, name, n) != FS_OK) return false;
        r = fs_create(&fs, PROJ_FOLDER, name, n, bytes, &f, &made);
    }
    if (r != FS_OK || (bytes && f.size != bytes)) return false;
    return fs_open(&fs, &f) == FS_OK;
}

static bool rd(uint32_t s, uint8_t *buf) {
    const uint32_t lba = fs_lba(&fs, s);
    return lba && cvsd_read(lba, buf);
}

static bool wr(uint32_t s, const uint8_t *buf) { return fs_write_sec(&fs, s, buf) == FS_OK; }

// ---- a project's header -----------------------------------------------------------------
static void header_put(uint8_t *h, const project_t *p) {
    memset(h, 0, 512);
    memcpy(h, MAGIC, 8);
    h[16] = p->bpm;
    h[17] = p->swing;
    h[18] = p->volume;
    h[19] = p->chain_len;
    memcpy(h + 20, p->a, NSOUND);
    memcpy(h + 36, p->b, NSOUND);
    memcpy(h + 52, p->chain, CHAIN_MAX);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// what the card has, made safe to play: every value in its range
static void header_get(const uint8_t *h, project_t *p) {
    p->bpm = (uint8_t)clampi(h[16], BPM_MIN, BPM_MAX);
    p->swing = (uint8_t)clampi(h[17], 0, SWING_MAX);
    p->volume = (uint8_t)clampi(h[18], 0, VOL_MAX);
    p->chain_len = (uint8_t)clampi(h[19], 1, CHAIN_MAX);
    for (int s = 0; s < NSOUND; s++) {
        p->a[s] = (uint8_t)clampi(h[20 + s], 0, SOUNDS[s].a_max);
        p->b[s] = (uint8_t)clampi(h[36 + s], 0, SOUNDS[s].b_max);
    }
    for (int i = 0; i < CHAIN_MAX; i++) p->chain[i] = (uint8_t)(h[52 + i] % NPAT);
}

static void cells_fix(project_t *p) {
    for (int pt = 0; pt < NPAT; pt++)
        for (int st = 0; st < NSTEP; st++)
            for (int s = 0; s < NSOUND; s++) {
                cell_t *c = &p->pat[pt].c[st][s];
                c->flags &= CELL_ON | CELL_LOCK_A | CELL_LOCK_B;
                c->a = (uint8_t)clampi(c->a, 0, SOUNDS[s].a_max);
                c->b = (uint8_t)clampi(c->b, 0, SOUNDS[s].b_max);
                c->note = (int8_t)(snd_melodic(s) ? clampi(c->note, SOUNDS[s].lo, SOUNDS[s].hi) : 0);
                if (c->fx > NFX) c->fx = 0;
            }
}

// ---- loading ------------------------------------------------------------------------------
static project_t loading;

// copy k whole into `loading`: its generation, or 0 if it isn't whole
static uint32_t load_copy(int k) {
    uint8_t h[512];
    if (!rd((uint32_t)(k * COPY_SECS), h) || memcmp(h, MAGIC, 8)) return 0;
    const uint32_t gen = get32(h + 8), want = get32(h + 12);
    uint32_t sum = fnv(2166136261u, h + 16, 512 - 16);
    uint8_t *pat = (uint8_t *)loading.pat;
    for (int i = 0; i < 40; i++) {
        if (!rd((uint32_t)(k * COPY_SECS + 1 + i), pat + 512 * i)) return 0;
        sum = fnv(sum, pat + 512 * i, 512);
    }
    if (sum != want || !gen) return 0;
    header_get(h, &loading);
    return gen;
}

static uint32_t copy_gen(int k) {           // a copy's generation by its header alone (0: none)
    if (!rd((uint32_t)(k * COPY_SECS), sec) || memcmp(sec, MAGIC, 8)) return 0;
    return get32(sec + 8);
}

bool proj_load(int slot, project_t *p) {
    if (!ready || proj_busy()) return false;
    char file[12];
    slot_name(slot, file);
    if (!open_file(file, 0)) return false;
    // the newer copy, or the older if the newer is cut short
    const uint32_t g0 = copy_gen(0), g1 = copy_gen(1);
    const int first = g1 > g0 ? 1 : 0;
    if (!load_copy(first) && !load_copy(1 - first)) return false;
    cells_fix(&loading);
    *p = loading;
    return true;
}

// ---- saving -------------------------------------------------------------------------------
bool proj_save(int slot, const project_t *p) {
    if (!ready || proj_busy()) return false;
    char file[12];
    slot_name(slot, file);
    failed = false;
    if (!open_file(file, FILE_BYTES)) {
        failed = true;
        return false;
    }
    snap = *p;
    const uint32_t g0 = copy_gen(0), g1 = copy_gen(1);
    job_copy = g0 > g1 ? 1 : 0;                         // the older copy
    job_gen = (g0 > g1 ? g0 : g1) + 1;
    header_put(sec, &snap);
    job_sum = fnv(2166136261u, sec + 16, 512 - 16);
    job_next = 0;
    job_slot = slot;
    return true;
}

bool proj_task(void) {
    if (job_slot < 0) return false;
    const uint32_t base = (uint32_t)(job_copy * COPY_SECS);
    bool ok;
    if (job_next < 40) {
        const uint8_t *data = (const uint8_t *)snap.pat + 512 * job_next;
        job_sum = fnv(job_sum, data, 512);
        ok = wr(base + 1 + (uint32_t)job_next, data);
        job_next++;
    } else {                                            // the header, last
        header_put(sec, &snap);
        put32(sec + 8, job_gen);
        put32(sec + 12, job_sum);
        ok = wr(base, sec);
        if (ok) saved_slot = job_slot;
        job_slot = -1;
    }
    if (!ok) {
        failed = true;
        job_slot = -1;
    }
    return job_slot >= 0;
}

// ---- the settings -------------------------------------------------------------------------
bool proj_load_settings(settings_t *s) {
    if (!ready || proj_busy() || !open_file("SETTINGS.DAT", 0)) return false;
    if (!rd(0, sec) || memcmp(sec, SET_MAGIC, 8)) return false;
    s->slot = sec[8] % NSLOT;
    s->midi_notes = sec[9] != 0;
    s->midi_clock = sec[10] != 0;
    s->follow = sec[11] != 0;
    return true;
}

void proj_save_settings(const settings_t *s) {
    if (!ready || proj_busy() || !open_file("SETTINGS.DAT", 512)) return;
    memset(sec, 0, sizeof sec);
    memcpy(sec, SET_MAGIC, 8);
    sec[8] = s->slot;
    sec[9] = s->midi_notes;
    sec[10] = s->midi_clock;
    sec[11] = s->follow;
    wr(0, sec);
}
