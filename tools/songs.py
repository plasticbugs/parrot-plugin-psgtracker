#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Parrot Cart
"""tools/songs.py [--pst DIR] -- the songs that come in PSG Tracker's slots.

Slot 1 has the beat (src/sounds.c, project_init). Slots 2 and 3 have the
two songs here, until a project is saved over them. This writes them into
src/songs.c as data; run it again after changing a song. With --pst DIR,
it also writes each one as the project file the plugin would save
(DIR/PSGTrack/PROJ02.PST and PROJ03.PST, the layout in src/proj.h).

  Feather Run   A minor, 116 BPM, swing 10, 30 bars. Am F C G: a plucked
                intro, the verse twice, the chorus, a breakdown, a build,
                the chorus twice, one long chord.
  Parrot Bop    C major, 124 BPM, straight, 33 bars. C G Am F: four on the
                floor, a clap on 2 and 4, an octave-bouncing bass and a hook.

A step is written "step:note[:A]", steps from 0, notes as C4 or F#3, and A
the step's own A (a melodic sound's length). Each song keeps to the
console's three tones and one noise (README, "Voices"). A recorded roll
repeats the step before it.
"""
import os
import struct
import sys

# the sounds, as src/sounds.c numbers them
KICK, SNARE, HAT, OHAT, CLAP, LTOM, HTOM, BLIP = range(8)
BASS, LEAD, PLUCK, ARPMAJ, ARPMIN, CHORD, SWEEP, PAD = range(8, 16)
ROOT = {BASS: 48, LEAD: 72, PLUCK: 72, ARPMAJ: 60, ARPMIN: 60, CHORD: 60, SWEEP: 60, PAD: 60}
RANGE = {BASS: (-3, 24), LEAD: (-12, 12), PLUCK: (-12, 12), ARPMAJ: (-12, 12),
         ARPMIN: (-12, 12), CHORD: (-12, 12), SWEEP: (-12, 12), PAD: (-12, 12)}
A_MAX = [31, 15, 15, 15, 15, 31, 31, 31, 31, 31, 31, 15, 15, 15, 31, 15]
B_MAX = [31, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 31, 31, 31, 15, 15]
A_DEF = [12, 6, 3, 3, 6, 10, 10, 16, 10, 12, 12, 8, 8, 0, 24, 6]     # sounds.c's defaults
B_DEF = [12, 7, 5, 6, 6, 8, 8, 4, 6, 5, 6, 10, 10, 8, 6, 8]
FX_ROLL = 1
MAJ, MIN, MI7 = 0, 1, 4         # CHORD's A: the kind (synth.c, CHORDS)
CELL_ON, LOCK_A, LOCK_B = 1, 2, 4
NAMES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}


def midi(name):
    return NAMES[name[:-1]] + 12 * (int(name[-1]) + 1)


class Song:
    def __init__(self):
        self.pats = [[[[0, 0, 0, 0, 0] for _ in range(16)] for _ in range(16)] for _ in range(16)]
        self.a, self.b = A_DEF[:], B_DEF[:]

    def on(self, pat, snd, step, note=None, a=None, b=None, fx=0):
        """pattern pat (from 1), sound snd, step (from 0)"""
        c = self.pats[pat - 1][step][snd]
        c[0] |= CELL_ON
        if note is not None:
            rel = midi(note) - ROOT[snd]
            lo, hi = RANGE[snd]
            assert lo <= rel <= hi, (pat, snd, step, note, rel)
            c[3] = rel
        if a is not None:
            assert 0 <= a <= A_MAX[snd]
            c[0] |= LOCK_A
            c[1] = a
        if b is not None:
            assert 0 <= b <= B_MAX[snd]
            c[0] |= LOCK_B
            c[2] = b
        if fx:
            c[4] = fx

    def notes(self, pat, snd, seq, **kw):
        for item in seq.split():
            parts = item.split(":")
            a = int(parts[2]) if len(parts) > 2 else None
            self.on(pat, snd, int(parts[0]), parts[1], a=a, **kw)

    def drums(self, pat, snd, steps, **kw):
        for st in steps:
            self.on(pat, snd, st, **kw)


# ---- Feather Run -----------------------------------------------------------------
def feather_run():
    s = Song()
    s.a[PLUCK], s.b[PLUCK] = 10, 0         # short, no echoes
    s.b[HAT] = 4
    s.a[LEAD], s.b[LEAD] = 6, 6
    s.a[BASS], s.b[BASS] = 7, 8
    s.b[CHORD] = 8
    s.a[SWEEP], s.b[SWEEP] = 28, 12         # a long slide up
    s.a[PAD], s.b[PAD] = 8, 10

    # ---- 1-4: the intro, a plucked arpeggio over each chord, hats, then the kick
    arps = {
        1: "0:A4 2:C5 4:E5 6:A5 8:E5 10:C5 12:A4 14:E5",
        2: "0:F4 2:A4 4:C5 6:F5 8:C5 10:A4 12:F4 14:C5",
        3: "0:C5 2:E5 4:G5 6:C6 8:G5 10:E5 12:C5 14:G5",
        4: "0:G4 2:B4 4:D5 6:G5 8:D5 10:B4 12:G4",
    }
    for p, line in arps.items():
        s.notes(p, PLUCK, line)
        s.drums(p, HAT, [2, 6, 10, 14] if p < 3 else [0, 2, 4, 6, 8, 10, 14] if p == 3 else [0, 2, 4, 6, 8, 10])
    s.drums(3, KICK, [0, 8])
    s.drums(4, KICK, [0, 8])
    s.drums(4, SNARE, [12, 13, 14, 15])
    s.on(4, SNARE, 14, fx=FX_ROLL)          # a roll into the verse (a roll repeats
    s.on(4, SNARE, 15, fx=FX_ROLL)          # the step before it: 13, the snare alone)

    # ---- the groove the verse and chorus share
    def groove(p, open_hat=True, kicks=(0, 7, 8, 10)):
        s.drums(p, KICK, kicks)
        s.drums(p, SNARE, [4, 12])
        s.drums(p, HAT, [0, 2, 6, 8, 10] + ([] if open_hat else [14]))
        if open_hat:
            s.on(p, OHAT, 14)

    bass = {
        "Am": "0:A2 3:A2 6:A3 8:A2 10:E3 13:G3 14:A3",
        "F": "0:F3 3:F3 6:F4 8:F3 10:C4 13:A3 14:C4",
        "C": "0:C3 3:C3 6:C4 8:C3 10:G3 13:E3 14:G3",
        "G": "0:G3 3:G3 6:G4 8:G3 10:D4 13:B3 14:D4",
    }

    # ---- 5-8: the verse
    verse = {
        5: ("Am", "0:A4:6 3:C5:3 6:E5:8 10:D5:3 13:C5:3"),
        6: ("F", "0:F5:8 6:E5:3 8:D5:3 10:C5:5 14:A4:3"),
        7: ("C", "0:E5:8 6:G5:3 8:E5:3 10:D5:3 13:C5:3"),
        8: ("G", "0:D5:12 6:B4:3 8:D5:3 10:G4:6"),
    }
    for p, (ch, lead) in verse.items():
        groove(p, open_hat=p != 8)
        s.notes(p, BASS, bass[ch])
        s.notes(p, LEAD, lead)
    for st in (12, 14):                     # 8 ends in a tom fill (the noise is free)
        s.pats[8 - 1][st][HAT] = [0, 0, 0, 0, 0]
    s.drums(8, HTOM, [12, 13])
    s.drums(8, LTOM, [14, 15])

    # ---- 9-12: the chorus, the lead an octave up, a clap with the snare
    chorus = {
        9: ("Am", "0:A5:8 4:G5:3 6:E5:3 8:A5:6 12:C6:3 14:B5:3"),
        10: ("F", "0:A5:10 6:F5:3 8:G5:6 12:A5:3 14:C6:3"),
        11: ("C", "0:G5:10 6:E5:3 8:G5:3 12:E5:3 14:D5:3"),
        12: ("G", "0:D5:16 8:B4:6 12:D5:3 14:E5:3"),
    }
    for p, (ch, lead) in chorus.items():
        groove(p, kicks=(0, 3, 7, 8, 10))
        s.notes(p, BASS, bass[ch])
        s.notes(p, LEAD, lead)
        s.drums(p, BLIP, [6], a=19)        # a little high blip
    s.drums(12, CLAP, [12])
    s.pats[12 - 1][12][SNARE] = [0, 0, 0, 0, 0]

    # ---- 13-14: the breakdown, held chords and the hiss pad, no kick
    s.on(13, CHORD, 0, "A3", a=MIN, b=31)
    s.on(13, CHORD, 8, "F4", a=MAJ, b=31)
    s.on(14, CHORD, 0, "C4", a=MAJ, b=31)
    s.on(14, CHORD, 8, "G3", a=MAJ, b=20)
    for p in (13, 14):
        s.on(p, PAD, 0, "A4")
        s.notes(p, PLUCK, "4:E5 6:A5 12:C5 14:E5" if p == 13 else "4:G5 6:C6 12:B4 14:D5")
        s.drums(p, HAT, [10, 14])
    s.on(14, SWEEP, 12, "A3")                # a slide up into the build

    # ---- 15: the build, the snare on every step, then a roll
    s.drums(15, KICK, [0, 4, 8, 12])
    s.drums(15, SNARE, range(0, 16, 2))
    s.drums(15, SNARE, range(9, 16))
    s.on(15, SNARE, 14, fx=FX_ROLL)         # repeats 13: the snare and the low tom
    s.on(15, SNARE, 15, fx=FX_ROLL)
    s.notes(15, BASS, "0:A2 4:A2 8:A2 12:A2")
    s.drums(15, HTOM, [11])
    s.drums(15, LTOM, [13])

    # ---- 16: the end, one long chord
    s.drums(16, KICK, [0])
    s.on(16, OHAT, 0)
    s.on(16, BASS, 0, "A2", a=31)
    s.on(16, CHORD, 0, "A3", a=MI7, b=31)
    s.on(16, LEAD, 0, "A5", a=31)

    # intro, verse twice, chorus, breakdown twice, the build,
    # chorus twice, the end
    chain = [1, 2, 3, 4] + [5, 6, 7, 8] * 2 + [9, 10, 11, 12] + [13, 14] * 2 + [15] + [9, 10, 11, 12] * 2 + [16]
    return s, chain, 116, 10


# ---- Parrot Bop -------------------------------------------------------------------
PROG = ["C", "G", "Am", "F"]
BASS_LO = {"C": "C3", "G": "G3", "Am": "A2", "F": "F3"}
BASS_HI = {"C": "C4", "G": "G4", "Am": "A3", "F": "F4"}
STAB = {"C": ("C4", MAJ), "G": ("G3", MAJ), "Am": ("A3", MIN), "F": ("F3", MAJ)}


def parrot_bop():
    s = Song()
    s.b[KICK] = 8                 # a tighter kick
    s.b[OHAT] = 2
    s.a[BASS], s.b[BASS] = 5, 8   # short and punchy
    s.a[LEAD], s.b[LEAD] = 4, 4
    s.b[CHORD] = 1                # stabs
    s.a[BLIP], s.b[BLIP] = 24, 3
    s.a[SWEEP], s.b[SWEEP] = 30, 14

    def bounce(p, ch, steps=range(0, 16, 2)):
        for st in steps:
            s.on(p, BASS, st, BASS_LO[ch] if st % 4 == 0 else BASS_HI[ch])

    def floor(p, clap=True):
        s.drums(p, KICK, [0, 4, 8, 12])
        if clap:
            s.drums(p, CLAP, [4, 12])
        s.drums(p, OHAT, [2, 6, 10, 14])
        s.drums(p, HAT, [0, 8])

    def stabs(p, ch, steps):
        note, kind = STAB[ch]
        for st in steps:
            s.on(p, CHORD, st, note, a=kind)

    # ---- 1-4: the intro, chord stabs on the off-beats, then the kick
    for i, ch in enumerate(PROG):
        p = 1 + i
        stabs(p, ch, [2, 6, 10, 14] if p < 4 else [2, 6, 10])
        s.drums(p, OHAT if p > 1 else HAT, [2, 6, 10] + ([14] if p < 4 else []))
        if p >= 3:
            s.drums(p, KICK, [0, 4, 8, 12])
    s.drums(4, SNARE, [12, 13])
    s.on(4, SNARE, 14, fx=FX_ROLL)          # a roll repeats the step before it
    s.on(4, SNARE, 15, fx=FX_ROLL)

    # ---- 5-8: the verse
    verse = [
        "0:G4:6 4:C5:4 6:D5:2 8:E5:8 14:D5:2",
        "0:D5:6 4:B4:4 6:A4:2 8:G4:8 14:A4:2",
        "0:C5:6 4:E5:4 6:D5:2 8:C5:6 12:A4:6",
        "0:A4:6 4:C5:4 6:D5:2 8:C5:8 14:B4:2",
    ]
    for i, ch in enumerate(PROG):
        p = 5 + i
        floor(p)
        bounce(p, ch)
        s.notes(p, LEAD, verse[i])

    # ---- 9-12: the chorus, the hook
    hook = [
        "0:E5:4 2:G5:2 4:C6:6 7:B5:2 8:G5:4 10:E5:2 12:G5:6",
        "0:D5:4 2:G5:2 4:B5:6 7:A5:2 8:G5:6 12:D5:2 14:E5:2",
        "0:C5:4 2:E5:2 4:A5:6 7:G5:2 8:E5:4 10:C5:2 12:E5:6",
        "0:F5:4 2:A5:2 4:C6:4 6:A5:2 8:G5:8 12:E5:2 14:D5:2",
    ]
    for i, ch in enumerate(PROG):
        p = 9 + i
        floor(p)
        bounce(p, ch)
        s.notes(p, LEAD, hook[i])
        s.on(p, BLIP, 15)                   # a pickup into the next bar

    # ---- 13-14: the breakdown, no kick: stabs, the clap and a held bass
    for p, ch in ((13, "Am"), (14, "F")):
        stabs(p, ch, [0, 3, 6, 10, 12])
        s.drums(p, CLAP, [4, 12])
        s.drums(p, HAT, [2, 6, 10, 14])
        s.on(p, BASS, 0, BASS_LO[ch], a=31)
        s.on(p, BASS, 8, BASS_LO[ch], a=31)
    s.drums(14, KICK, [8, 12])

    # ---- 15: the build on G, the snare closing in, a slide up, a roll
    s.drums(15, KICK, [0, 4, 8, 12])
    s.drums(15, SNARE, [0, 4, 8, 10, 12, 13])
    s.on(15, SNARE, 14, fx=FX_ROLL)
    s.on(15, SNARE, 15, fx=FX_ROLL)
    bounce(15, "G", [0, 2, 4, 6, 8, 10])
    s.on(15, SWEEP, 0, "G3")

    # ---- 16: the end, one big C
    s.drums(16, KICK, [0])
    s.on(16, CLAP, 0)
    s.on(16, BASS, 0, "C3", a=31)
    s.on(16, CHORD, 0, "C4", a=MAJ, b=31)
    s.on(16, LEAD, 0, "C6", a=24)

    chain = ([1, 2, 3, 4] + [5, 6, 7, 8] + [9, 10, 11, 12] + [5, 6, 7, 8] + [9, 10, 11, 12]
             + [13, 14, 13, 15] + [9, 10, 11, 12] * 2 + [16])
    return s, chain, 124, 0


SONGS = [  # slot (from 1), the name on the screen, the song
    (2, "FEATHER RUN", feather_run),
    (3, "PARROT BOP", parrot_bop),
]


# ---- the output ----------------------------------------------------------------------
def fnv(h, data):
    for x in data:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def pattern_bytes(s):
    out = bytearray()
    for pat in s.pats:
        for step in pat:
            for c in step:
                out += bytes([c[0], c[1], c[2], c[3] & 0xFF, c[4]])
    return bytes(out)


def project_sum(s, chain, bpm, swing, vol):
    """src/sounds.c's project_sum(): the test checks the C data against it"""
    head = bytes([bpm, swing, vol, len(chain)]) + bytes(s.a) + bytes(s.b) + bytes(p - 1 for p in chain).ljust(64, b"\0")
    return fnv(fnv(2166136261, head), pattern_bytes(s))


def pst(s, chain, bpm, swing, vol):
    """the project file, as src/proj.c writes it: copy 1 only, generation 1"""
    h = bytearray(512)
    h[0:8] = b"PSGTRAK1"
    h[16], h[17], h[18], h[19] = bpm, swing, vol, len(chain)
    h[20:36] = bytes(s.a)
    h[36:52] = bytes(s.b)
    h[52:52 + len(chain)] = bytes(p - 1 for p in chain)
    pats = pattern_bytes(s)
    struct.pack_into("<II", h, 8, 1, fnv(fnv(2166136261, h[16:512]), pats))
    return bytes(h) + pats + bytes(41 * 512)


def c_source():
    out = ["// SPDX-License-Identifier: MIT",
           "// Copyright (c) 2026 Parrot Cart",
           "//",
           "// songs.c -- the songs in slots 2 and 3, made by tools/songs.py from the",
           "// songs written there. Change them there and run it again.",
           '#include "songs.h"',
           ""]
    table = []
    for slot, name, fn in SONGS:
        s, chain, bpm, swing = fn()
        assert 1 <= len(chain) <= 64
        var = name.replace(" ", "_")
        cells = []
        for p in range(16):
            for st in range(16):
                for snd in range(16):
                    c = s.pats[p][st][snd]
                    if c[0] or c[4]:
                        cells.append(f"{{{p}, {st}, {snd}, {c[0]}, {c[1]}, {c[2]}, {c[3]}, {c[4]}}}")
        out.append(f"static const song_cell_t {var}[{len(cells)}] = {{")
        for i in range(0, len(cells), 4):
            out.append("    " + ", ".join(cells[i:i + 4]) + ",")
        out.append("};")
        out.append("")
        ch = ", ".join(str(p - 1) for p in chain)
        table.append(f"    {{\"{name}\", {slot - 1}, {bpm}, {swing}, 14, {len(chain)},\n"
                     f"     {{{', '.join(map(str, s.a))}}},\n"
                     f"     {{{', '.join(map(str, s.b))}}},\n"
                     f"     {{{ch}}},\n"
                     f"     {len(cells)}, {var}, 0x{project_sum(s, chain, bpm, swing, 14):08X}u}},")
    out.append("const song_t SONGS[NSONG] = {")
    out += table
    out.append("};")
    return "\n".join(out) + "\n"


def main(argv):
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    assert len(SONGS) == 2, "NSONG in src/songs.h"
    with open(os.path.join(root, "src", "songs.c"), "w") as f:
        f.write(c_source())
    print("src/songs.c: " + ", ".join(name for _, name, _ in SONGS))
    if len(argv) > 2 and argv[1] == "--pst":
        d = os.path.join(argv[2], "PSGTrack")
        os.makedirs(d, exist_ok=True)
        for slot, name, fn in SONGS:
            s, chain, bpm, swing = fn()
            with open(os.path.join(d, f"PROJ{slot:02d}.PST"), "wb") as f:
                f.write(pst(s, chain, bpm, swing, 14))
            print(f"{d}/PROJ{slot:02d}.PST: {name}")


if __name__ == "__main__":
    main(sys.argv)
