#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
if [ $have_mame = 1 ] && ! SDL_VIDEODRIVER=dummy mame -verifyroms coleco ${MAME_ROMPATH:+-rompath "$MAME_ROMPATH"} \
        -video none -videodriver dummy -window -nomaximize -sound none \
        -nothrottle -skip_gameinfo -seconds_to_run 10 >/dev/null 2>&1; then
    have_mame=0
    echo "(no MAME step: MAME can't find the ColecoVision BIOS, coleco.zip, which isn't in the kit."
    echo " Put it in a folder and run MAME_ROMPATH=/path/to/that/folder test/run.sh, or put it in"
    echo " MAME's own rompath. docs/testing.md has more.)"
fi

# run NAME DIR -- with PC_* in the environment; then the log must match each
# remaining argument (a grep -E pattern). (sh keeps a function's PC_*=...
# after it returns: they are cleared, so one run's script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_BACK_TO_BACK
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" 2>"$o/build.log"; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK
    for want in "$@"; do
        grep -Eq -- "$want" "$o/log.txt" || { echo "  FAIL: nothing in $o/log.txt matches: $want"; status=1; }
    done
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders if asked (card SPEC /FOLDER ...). FILESYSTEM and
# LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a plugin's own
# cards too: it gives the volume a name, which hdiutil needs when the
# folder's name is longer than 11 characters)
card() {
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do mkdir -p "$tree$d"; done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
}

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() {
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; status=1; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; status=1; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    return 0
}

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() {
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    card_fsck "$cname" "$fs" quiet
    img=$out/card-$cname.cdr
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$mnt$save" "$magic" 2>&1) || true
    detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  macOS: fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the Mac: $got (wanted run $runs)"; status=1; fi
}

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C').
# PSG Tracker's own: the sequencer and synth on the Mac (test/seq.sh), then
# the plugin on the models. The projects it saves are read back on the Mac
# by test/pstcheck.py.
if wanted psg-tracker-model; then
    printf 'psg-tracker-model\n'
    if "$kit/test/seq.sh" >"$out/psg-tracker-model.log" 2>&1; then echo "  $(tail -1 "$out/psg-tracker-model.log")"
    else echo "  FAIL:"; grep -E 'FAIL|error' "$out/psg-tracker-model.log" | head -20 | sed 's/^/    /'; status=1; fi
fi
# the beat in slot 1 played; a kick written on step 2 while it plays; the
# sounds, the clap picked and played; ROLL held; stopped
PSGT_SCRIPT1="300:key=0 400:key= 2500:joy=right 2600:joy= 2700:key=3 2800:key= 2900:joy=fire 3000:joy= 3200:key=1 3300:key= 3400:joy=down 3500:joy= 3600:joy=fire 3700:joy= 3900:key=4 4000:key= 4100:joy=fire 4600:joy= 4800:key=0 4900:key= 5000:key=4 5100:key="
# a hub: F1 the sounds, Q the clap, space plays, a pad's Select and fire
# pick pattern 2, a MIDI note, H the help and back, the pad's Start stops
PSGT_SCRIPT2="0:computer=0 1700:midiin=80,3C,00 1800:mods=0 2000:keydown=3A 2050:keyup=3A 2100:keydown=14 2150:keyup=14 2300:keydown=2C 2350:keyup=2C 2500:pad=minus 2550:pad= 2700:joy=right 2800:joy= 2900:pad=south 2950:pad= 3100:midiin=90,3C,64 3200:keydown=0B 3250:keyup=0B 3400:snap=help 3500:keydown=0B 3550:keyup=0B 3700:pad=plus 3750:pad= 3900:snap=usb"
# a computer's clock: Start, 125 BPM (a clock every 20 ms) for 2 s, Stop
PSGT_SCRIPT3="500:midiin=FA"
t=500; while [ $t -lt 2500 ]; do PSGT_SCRIPT3="$PSGT_SCRIPT3 $t:midiin=F8"; t=$((t + 20)); done
PSGT_SCRIPT3="$PSGT_SCRIPT3 2400:snap=sync 2500:midiin=FC"
if wanted psg-tracker; then
    PC_END=6000 PC_SCRIPT=$PSGT_SCRIPT1 \
        run psg-tracker "$kit/src" 'midi FA' 'midi F8' 'midi 99 24 64' 'midi 90 30 64' 'midi 99 27 64' 'midi FC' \
            'noise control E4' 'sound [0-9]+Hz@[0-9]+' 'the port is a MIDI device' 'back to the menu'
fi
if wanted psg-tracker-usb; then
    PC_END=4500 PC_SCRIPT=$PSGT_SCRIPT2 \
        run psg-tracker-usb "$kit/src" 'usb: the port is a host' 'midi 99 27 64 \(to the MIDI device\)' \
            'midi FA \(to the MIDI device\)' 'midi FC \(to the MIDI device\)' 'back to the menu'
fi
if wanted psg-tracker-sync; then
    PC_END=3000 PC_SCRIPT=$PSGT_SCRIPT3 run psg-tracker-sync "$kit/src" 'midi 99 24 64' 'midi 90 30 64' 'back to the menu'
    # following, it sends notes but no clock or Start of its own. 100 clocks are
    # 16 steps and a bit: the demo's kicks on steps 1, 5, 9, 13, 15 and the next 1
    if grep -Eq '^ *[0-9]+ midi (F8|FA|FC)$' "$out/psg-tracker-sync/log.txt"; then
        echo "  FAIL: it sent a clock, Start or Stop while following one"; status=1
    fi
    kicks=$(grep -Ec '^ *[0-9]+ midi 99 24 64$' "$out/psg-tracker-sync/log.txt")
    [ "$kicks" = 6 ] && echo "  followed the clock: 6 kicks in 100 clocks" || { echo "  FAIL: $kicks kicks in 100 clocks, not 6"; status=1; }
fi
if wanted psg-tracker-card; then
    PC_END=1500 run psg-tracker-nocard "$kit/src" 'note "PSG Tracker: no card"' 'back to the menu'
    for spec in "MS-DOS FAT32:MBRSPUD:fat32" "ExFAT:MBRSPUD:exfat"; do
        cname=${spec##*:}
        card "$spec"            # no /PSGTrack: the plugin makes it (card() sets fs and cname)
        cname=${spec##*:}
        # 1: the beat; # to 120 BPM; a kick written on step 2; saved on its own
        PC_CARD=$out/card-$cname.cdr PC_END=4000 PC_SCRIPT="300:key=# 400:key= 600:joy=right 700:joy= 800:key=3 900:key= 1000:joy=fire 1100:joy=" \
            run "psg-tracker-card-$cname-1" "$kit/src" 'note "PSG Tracker: slot 1 saved"' 'back to the menu'
        # 2: it opens as it was saved; the menu saves it in slot 3
        PC_CARD=$out/card-$cname.cdr PC_END=3000 PC_SCRIPT="300:key=* 400:key= 500:joy=right 600:joy= 700:joy=right 800:joy= 900:joy=fire 1000:joy=" \
            run "psg-tracker-card-$cname-2" "$kit/src" 'note "PSG Tracker: slot 1 saved"' 'note "PSG Tracker: slot 3 saved"' 'back to the menu'
        # 3: slot 3 opens, the last one used
        PC_CARD=$out/card-$cname.cdr PC_END=1500 run "psg-tracker-card-$cname-3" "$kit/src" 'note "PSG Tracker: slot 3 saved"' 'back to the menu'
        card_fsck "$cname" "${spec%%:*}" quiet
        img=$out/card-$cname.cdr; mnt=$out/mnt-$cname; mkdir -p "$mnt"
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        if python3 -I "$kit/test/pstcheck.py" "$mnt/PSGTrack/PROJ01.PST" bpm=120 swing=10 chain=1,2,1,3 on=1,2,1 >"$out/pst-$cname.txt" &&
           python3 -I "$kit/test/pstcheck.py" "$mnt/PSGTrack/PROJ03.PST" bpm=120 on=1,2,1 >>"$out/pst-$cname.txt" &&
           python3 -I "$kit/test/pstcheck.py" "$mnt/PSGTrack/SETTINGS.DAT" slot=3 >>"$out/pst-$cname.txt"; then
            echo "  macOS: fsck clean; slots 1 and 3 hold the project, the settings slot 3"
        else echo "  FAIL: the card's projects:"; sed 's/^/    /' "$out/pst-$cname.txt"; status=1; fi
        ls "$mnt" | grep -qx PSGTrack || { echo "  FAIL: no folder named PSGTrack: $(ls "$mnt" | tr '\n' ' ')"; status=1; }
        detach "$mnt"
        # 4: a save cut short (the run ends 40 ms into it, as RESET would):
        # the copy half written has no header yet, so the one before is read
        if [ "$cname" = fat32 ]; then
            cp "$img" "$out/card-cut.cdr"
            PC_CARD=$out/card-cut.cdr PC_END=2000 PC_SCRIPT="300:key=# 400:key=" \
                run psg-tracker-card-cut "$kit/src" 'note "PSG Tracker: slot 3 not saved"'
            hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$out/card-cut.cdr"
            half=$(python3 -I -c 'import sys; d=open(sys.argv[1],"rb").read(); b=41*512; print(sum(1 for i in range(40) if any(d[b+512*(i+1):b+512*(i+2)])), int.from_bytes(d[b+8:b+12],"little"))' "$mnt/PSGTrack/PROJ03.PST")
            if [ "${half#0 }" != "$half" ] || [ "${half#* }" != 0 ]; then
                echo "  FAIL: the run didn't end inside the save (copy 2: $half): change its PC_END"; status=1
            elif python3 -I "$kit/test/pstcheck.py" "$mnt/PSGTrack/PROJ03.PST" bpm=120 >"$out/pst-cut.txt"; then
                echo "  cut short: copy 2 half written ($half), copy 1 read as it was"
            else echo "  FAIL: after the cut:"; sed 's/^/    /' "$out/pst-cut.txt"; status=1; fi
            detach "$mnt"
        fi
    done
    # a card with the folder's old name, /PSGTRACK: the project goes in it, and no second folder is made
    card "MS-DOS FAT32:MBRSPUD:old" /PSGTRACK
    PC_CARD=$out/card-old.cdr PC_END=4000 PC_SCRIPT="300:key=# 400:key= 600:joy=right 700:joy= 800:key=3 900:key= 1000:joy=fire 1100:joy=" \
        run psg-tracker-card-old "$kit/src" 'note "PSG Tracker: slot 1 saved"' 'back to the menu'
    mnt=$out/mnt-old; mkdir -p "$mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$out/card-old.cdr"
    if [ "$(ls "$mnt" | grep -ix psgtrack)" = PSGTRACK ] &&
       python3 -I "$kit/test/pstcheck.py" "$mnt/PSGTRACK/PROJ01.PST" bpm=120 swing=10 chain=1,2,1,3 on=1,2,1 >"$out/pst-old.txt"; then
        echo "  the old folder name: slot 1 saved in /PSGTRACK, no second folder"
    else echo "  FAIL: the old folder: $(ls "$mnt" | tr '\n' ' ')"; sed 's/^/    /' "$out/pst-old.txt"; status=1; fi
    detach "$mnt"
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && echo "all checks passed (pictures: $out/*/screen.png)"
exit $status
