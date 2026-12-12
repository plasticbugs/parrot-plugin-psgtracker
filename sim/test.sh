#!/bin/sh
# sim/test.sh [NAME...] -- the simulator, checked headless: the kit's
# examples and the template's plugin, each built with sim/run.sh and run
# with --headless and a script of inputs, as test/run.sh runs them on the
# models alone. No window opens and nothing plays.
#
# For each: the log must say what test/run.sh's does; the picture must be a
# 256x192 screenshot; and where test/run.sh has run first (its pictures in
# $TMPDIR/parrotcart-test), the simulator's picture and log must be the
# same as its. Beyond that, what only the simulator does: the Sound
# example's scale, in tune in the WAV; the SD card as a folder, the save
# landing in it as a file; a file opened with --open.
#
#   sim/test.sh                 everything
#   sim/test.sh sound sd-card   just those
#
# The names: hello screen sound usb-gamepad usb-keyboard-mouse usb-midi-out
# sd-card open-file frames samples two-controllers psram lua vdp usb. Pictures and
# logs: build-sim/test/.
set -e
# (on Windows, in Git Bash or MSYS2: C:/... paths throughout, and the shell
# told not to turn the card's "/NOTES/..." into a path on this computer)
kit=$(cd "$(dirname "$0")/.." && { pwd -W 2>/dev/null || pwd; })
export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'
out=$kit/build-sim/test
host=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy  # (the simulator insists, headless, anyway)
py=
for p in python3 python; do "$p" -c 'import sys' >/dev/null 2>&1 && { py=$p; break; }; done
[ -n "$py" ] || { echo "sim/test.sh: needs Python 3"; exit 2; }
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) windows=1 ;; *) windows=0 ;; esac
status=0
ONLY="$*"
wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
fail() { echo "  FAIL: $*"; status=1; }
compared=0

# run NAME DIR [simulator options] -- the plugin in DIR, headless; o= its
# output, $out/NAME. A run clears that folder only if a run made it (it holds
# .sim-test, or run.txt from an older sim/test.sh), so a card folder with the
# test's name is left alone and the test fails.
run() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    echo "$name"
    skip=
    if [ -e "$o" ] && [ ! -f "$o/.sim-test" ] && [ ! -f "$o/run.txt" ] && [ -n "$(ls -A "$o" 2>/dev/null)" ]; then
        fail "$o isn't a test's output, so it stays: give the test or that folder another name"
        skip=1; return 0
    fi
    rm -rf "$o"; mkdir -p "$o"; : > "$o/.sim-test"
    [ -d "$dir" ] || { echo "  (not here: $dir)"; skip=1; return 0; }
    if "$kit/sim/run.sh" "$dir" --headless --out "$o" "$@" >"$o/run.txt" 2>&1; then :; else
        fail "the simulator stopped with an error:"; sed 's/^/    /' "$o/run.txt" | tail -15
    fi
    # (warnings fail the check, as in test/run.sh; not MSVC's, about code written for GCC)
    if grep -q 'compiler warnings' "$o/run.txt"; then
        if [ $windows = 1 ]; then grep 'compiler warnings' "$o/run.txt"; else fail "$(grep 'compiler warnings' "$o/run.txt")"; fi
    fi
    grep '^  [0-9]* ms' "$o/run.txt" || true
    [ -f "$o/screen.png" ] && { "$py" -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || fail "screen.png isn't a 256x192 screenshot"; }
    same_as "$name"
}

# midi_log FILE LINE... -- what --midi-log wrote: these lines, no others
midi_log() {
    [ -z "$skip" ] || return 0
    f=$1; shift
    printf '%s\n' "$@" > "$f.want"
    cmp -s "$f" "$f.want" || { fail "$f isn't what the plugin should have sent:"; diff "$f.want" "$f" | head -8 | sed 's/^/    /'; }
}

# same_as NAME [picture] -- the last run's picture and log against test/run.sh's
# NAME, if it has run (the picture only: a card folder isn't macOS's image, so
# its sector reads, and the log's times, differ)
same_as() {
    [ -z "$skip" ] && [ -f "$host/$1/screen.png" ] || return 0
    compared=$((compared + 1))
    if "$py" -I "$kit/tools/png256.py" same "$o/screen.png" "$host/$1/screen.png" >"$o/same.txt" 2>&1; then
        echo "  test/host: the same picture"
    else fail "the picture isn't test/host's $1: $(cat "$o/same.txt")"; fi
    if [ "$2" != picture ] && [ -f "$host/$1/log.txt" ] && ! cmp -s "$o/log.txt" "$host/$1/log.txt"; then
        fail "the log isn't test/host's $1:"; diff "$host/$1/log.txt" "$o/log.txt" | head -8 | sed 's/^/    /'
    fi
}

# expect PATTERN... -- in the last run's log (grep -E)
expect() {
    [ -z "$skip" ] || return 0
    for want in "$@"; do
        grep -Eq -- "$want" "$o/log.txt" || fail "nothing in $o/log.txt matches: $want"
    done
}

# save_check FILE MAGIC RUNS -- a save file a plugin wrote in a card folder:
# 512 bytes, starting with MAGIC, a run count at byte 8 (as test/run.sh's
# card_check reads it on a card image)
save_check() {
    got=$("$py" -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$1" "$2" 2>&1) || true
    if [ "$got" = "512 $2 $3" ]; then echo "  the folder: $(basename "$1") is 512 bytes, run $3"
    else fail "$1: $got (wanted run $3)"; fi
}

# a card, as a folder: test/run.sh's tree
tree() {
    rm -rf "$1"
    mkdir -p "$1/NOTES" "$1/PLUGINS"
    printf 'Hello from the card.\nThis is the first file.\n' > "$1/A first file.txt"
    i=1; : > "$1/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$1/NOTES/Long story.txt"; i=$((i + 1)); done
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). With expect,
# add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C').
# (the same scripts as test/run.sh's, so the pictures and logs compare)
PSGT_SCRIPT1="300:key=0 400:key= 2500:joy=right 2600:joy= 2700:key=3 2800:key= 2900:joy=fire 3000:joy= 3200:key=1 3300:key= 3400:joy=down 3500:joy= 3600:joy=fire 3700:joy= 3900:key=4 4000:key= 4100:joy=fire 4600:joy= 4800:key=0 4900:key= 5000:key=4 5100:key="
PSGT_SCRIPT2="0:computer=0 1700:midiin=80,3C,00 1800:mods=0 2000:keydown=3A 2050:keyup=3A 2100:keydown=14 2150:keyup=14 2300:keydown=2C 2350:keyup=2C 2500:pad=minus 2550:pad= 2700:joy=right 2800:joy= 2900:pad=south 2950:pad= 3100:midiin=90,3C,64 3200:keydown=0B 3250:keyup=0B 3400:snap=help 3500:keydown=0B 3550:keyup=0B 3700:pad=plus 3750:pad= 3900:snap=usb"
PSGT_SCRIPT3="500:midiin=FA"
t=500; while [ $t -lt 2500 ]; do PSGT_SCRIPT3="$PSGT_SCRIPT3 $t:midiin=F8"; t=$((t + 20)); done
PSGT_SCRIPT3="$PSGT_SCRIPT3 2400:snap=sync 2500:midiin=FC"
if wanted psg-tracker; then
    run psg-tracker "$kit/src" --ms 6000 --script "$PSGT_SCRIPT1"
    expect 'midi FA' 'midi F8' 'midi 99 24 64' 'midi 90 30 64' 'midi 99 27 64' 'midi FC' \
        'noise control E4' 'sound [0-9]+Hz@[0-9]+' 'the port is a MIDI device' 'back to the menu'
fi
if wanted psg-tracker-usb; then
    run psg-tracker-usb "$kit/src" --ms 4500 --script "$PSGT_SCRIPT2"
    expect 'usb: the port is a host' 'midi 99 27 64 \(to the MIDI device\)' \
        'midi FA \(to the MIDI device\)' 'midi FC \(to the MIDI device\)' 'back to the menu'
fi
if wanted psg-tracker-sync; then
    run psg-tracker-sync "$kit/src" --ms 3000 --script "$PSGT_SCRIPT3"
    expect 'midi 99 24 64' 'midi 90 30 64' 'back to the menu'
fi
if wanted psg-tracker-card; then
    run psg-tracker-nocard "$kit/src" --ms 1500
    expect 'note "PSG Tracker: no card"' 'back to the menu'
    tree "$out/card"            # no /PSGTrack: the plugin makes it
    run psg-tracker-card-folder-1 "$kit/src" --card "$out/card" --ms 4000 \
        --script "300:key=# 400:key= 600:joy=right 700:joy= 800:key=3 900:key= 1000:joy=fire 1100:joy="
    expect 'note "PSG Tracker: slot 1 saved"' 'back to the menu'
    run psg-tracker-card-folder-2 "$kit/src" --card "$out/card" --ms 3000 \
        --script "300:key=* 400:key= 500:joy=right 600:joy= 700:joy=right 800:joy= 900:joy=fire 1000:joy="
    expect 'note "PSG Tracker: slot 3 saved"' 'back to the menu'
    run psg-tracker-card-folder-3 "$kit/src" --card "$out/card" --ms 1500
    expect 'note "PSG Tracker: slot 3 saved"' 'back to the menu'
    if "$py" -I "$kit/test/pstcheck.py" "$out/card/PSGTrack/PROJ01.PST" bpm=120 swing=10 chain=1,2,1,3 on=1,2,1 >"$out/pst.txt" &&
       "$py" -I "$kit/test/pstcheck.py" "$out/card/PSGTrack/PROJ03.PST" bpm=120 on=1,2,1 >>"$out/pst.txt" &&
       "$py" -I "$kit/test/pstcheck.py" "$out/card/PSGTrack/SETTINGS.DAT" slot=3 >>"$out/pst.txt"; then
        echo "  the folder: slots 1 and 3 hold the project, the settings slot 3"
    else fail "the card folder's projects:"; sed 's/^/    /' "$out/pst.txt"; fi
    ls "$out/card" | grep -qx PSGTrack || fail "no folder named PSGTrack: $(ls "$out/card" | tr '\n' ' ')"
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $compared = 0 ] && echo "(no test/host pictures to compare with: test/run.sh hasn't run here)"
[ $status = 0 ] && echo "all simulator checks passed (pictures: $out/*/screen.png)"
exit $status
