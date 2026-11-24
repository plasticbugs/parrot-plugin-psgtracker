#!/bin/sh
# test/seq.sh -- PSG Tracker's sequencer and synth on the Mac, by themselves
# (test/seq_test.c): timing, swing, chains, locks, effects, recording, MIDI
# out and the outside clock, and the synth's channels. Built with the
# sanitizers, as test/run.sh builds the plugin.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test/psg-tracker-seq
mkdir -p "$out"
cc -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Werror \
    -Wno-missing-field-initializers -I"$kit/src" \
    "$kit/test/seq_test.c" "$kit/src/seq.c" "$kit/src/synth.c" "$kit/src/sounds.c" "$kit/src/songs.c" -o "$out/seq_test"
"$out/seq_test"
