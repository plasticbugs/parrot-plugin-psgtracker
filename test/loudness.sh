#!/bin/sh
# test/loudness.sh [SECONDS] -- how loud PSG Tracker is, measured the kit's
# way (docs/testing.md, "How loud"): MAME's -wavwrite and tools/wavlevel.py.
#
# The kit's tools/mame-replay.sh plays a screen plugin's lists, not its
# sound, so this does the sound by itself:
#   1. the plugin runs on the Mac (test/host) and plays the beat in slot 1
#      for SECONDS (default 30), with PSGT_CAPTURE recording each write to
#      the sound mailbox and its time
#   2. headless MAME runs the SDK's real screen kernel, with test/psgplay.lua
#      as the cart, playing that record by MAME's clock; -wavwrite keeps it
#   3. tools/wavlevel.py measures it
# Ordinary cartridges measure -20.5 to -23.9 dBFS rms, about -22; this
# fails above -20.5 (louder than any of them), below -26, or on a clipped
# peak.
#
# Needs mame, sjasmplus and the ColecoVision BIOS where MAME looks
# (MAME_ROMPATH=dir holding coleco.zip). MAME runs headless, always.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
secs=${1:-30}
out=${TMPDIR:-/tmp}/parrotcart-test/psg-tracker-loudness
rm -rf "$out"; mkdir -p "$out/mame"
"$kit/test/host/build.sh" "$kit/src" "$out/run" 2>"$out/build.log"
PSGT_CAPTURE=$out/psg.bin PC_OUT=$out PC_END=$((secs * 1000 + 500)) PC_SCRIPT="300:key=0 400:key=" "$out/run" >/dev/null
(cd "$out/mame" && sjasmplus --nologo "$kit/sdk/firmware/revc/midihello/midihello.asm" >/dev/null 2>&1)
PSGT_PSG=$out/psg.bin SDL_VIDEODRIVER=dummy mame coleco ${MAME_ROMPATH:+-rompath "$MAME_ROMPATH"} \
    -cart "$out/mame/mhkernel.bin" \
    -video none -videodriver dummy -window -nomaximize -sound none \
    -nothrottle -skip_gameinfo -seconds_to_run $((secs + 10)) \
    -cfg_directory "$out/mame/cfg" -nvram_directory "$out/mame/nvram" \
    -wavwrite "$out/psg.wav" -autoboot_script "$kit/test/psgplay.lua" 2>&1 | grep '^psgplay:' || true
[ -s "$out/psg.wav" ] || { echo "loudness: MAME wrote no WAV (is coleco.zip where MAME_ROMPATH says?)"; exit 1; }
python3 -I "$kit/tools/wavlevel.py" "$out/psg.wav" | tee "$out/level.txt"
python3 -I - "$out/level.txt" <<'EOF'
import re, sys
t = open(sys.argv[1]).read()
def val(name):
    m = re.search(name + r"\s+(-?[0-9.]+|-inf)", t)
    return float(m.group(1)) if m else None
rms, peak = val("rms"), val("peak")
if rms is None:
    sys.exit("loudness: no rms in wavlevel's output")
ok = -26.0 <= rms <= -20.5 and (peak is None or peak < -0.1)
print(f"loudness: rms {rms:.1f} dBFS (cartridges -20.5 to -23.9), peak {peak} dBFS: {'OK' if ok else 'FAIL'}")
sys.exit(0 if ok else 1)
EOF
