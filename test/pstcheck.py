#!/usr/bin/env python3
"""pstcheck.py FILE [bpm=N] [swing=N] [chain=1,2,...] [on=PAT,STEP,SOUND ...]
              [slot=N (a SETTINGS.DAT)]

Reads a project file PSG Tracker wrote on the card (src/proj.h has the
layout): two copies, each a header and 40 sectors of patterns, and the one
to use is the newer copy whose checksum holds. Prints what it has, and
checks what it is asked to (numbers from 1, as the screen shows them).
Exits 1 if a check fails or no copy is whole.
"""
import struct
import sys


def fnv(h, data):
    for x in data:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def settings(path, want):
    d = open(path, "rb").read()
    if len(d) != 512 or d[:8] != b"PSGTSET1":
        print(f"{path}: not a settings file")
        return 1
    print(f"{path}: slot {d[8] + 1}, MIDI notes {d[9]}, clock {d[10]}, follow {d[11]}")
    if "slot" in want and d[8] + 1 != int(want["slot"]):
        print(f"  FAIL: slot {d[8] + 1}, not {want['slot']}")
        return 1
    return 0


def main(argv):
    path = argv[1]
    want, cells = {}, []
    for a in argv[2:]:
        k, v = a.split("=", 1)
        if k == "on":
            cells.append(tuple(int(x) for x in v.split(",")))
        else:
            want[k] = v
    if path.upper().endswith("SETTINGS.DAT"):
        return settings(path, want)
    d = open(path, "rb").read()
    if len(d) != 82 * 512:
        print(f"{path}: {len(d)} bytes, not {82 * 512}")
        return 1
    best = None
    for k in (0, 1):
        base = k * 41 * 512
        h = d[base:base + 512]
        if h[:8] != b"PSGTRAK1":
            continue
        gen, sum_ = struct.unpack_from("<II", h, 8)
        s = fnv(fnv(2166136261, h[16:512]), d[base + 512:base + 41 * 512])
        if s == sum_ and (best is None or gen > best[0]):
            best = (gen, k)
    if best is None:
        print(f"{path}: no whole copy")
        return 1
    gen, k = best
    base = k * 41 * 512
    h = d[base:base + 512]
    bpm, swing, vol, n = h[16], h[17], h[18], h[19]
    chain = [x + 1 for x in h[52:52 + n]]
    pats = d[base + 512:base + 41 * 512]
    print(f"{path}: copy {k + 1}, generation {gen}: {bpm} BPM, swing {swing}, volume {vol}, chain {chain}")
    bad = 0
    if "bpm" in want and bpm != int(want["bpm"]):
        print(f"  FAIL: {bpm} BPM, not {want['bpm']}")
        bad = 1
    if "swing" in want and swing != int(want["swing"]):
        print(f"  FAIL: swing {swing}, not {want['swing']}")
        bad = 1
    if "chain" in want and chain != [int(x) for x in want["chain"].split(",")]:
        print(f"  FAIL: chain {chain}, not {want['chain']}")
        bad = 1
    for pat, step, snd in cells:
        flags = pats[(((pat - 1) * 16 + step - 1) * 16 + snd - 1) * 5]
        if not flags & 1:
            print(f"  FAIL: sound {snd} isn't on in pattern {pat}, step {step}")
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv))
