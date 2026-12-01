# PSG Tracker

A 16-step sequencer and sound box for the ColecoVision's sound chip. It has 16 sounds, 16 patterns that chain into a song, and 16 effects that work while you hold them.

## Controls

- Stick: move the cursor on the 4x4 grid
- Left fire: press the cell under the cursor
- Right fire: hold for shift
- 0: play or stop. Shift+0 pauses, and again carries on
- 1: the sounds mode
- 2: the patterns mode
- 3: writing on or off
- 4: the effects mode
- 5 and 6: the sound's A down and up
- 8 and 9: the sound's B down and up
- Shift+5, 6, 8 or 9: the step's own A or B
- Shift+stick: the step's note. Up and down by a semitone, left and right by an octave
- Shift+fire: clear the step's own A, B and effect
- 7: the swing, 0 to 50 in steps of 10. Hold 7 and move the stick to set it by 1 or 5
- #: the tempo, 80, 100, 120, 140 or 160 BPM. Hold # and move the stick to set it by 1 or 10
- \*: the menu
- RESET, or both fire buttons and \* held for 2 seconds: back to the cart's menu

Keys 5, 6, 8 and 9 repeat while held. Press a mode's key again to go back to the steps.

## The modes

- Steps: the cells are the 16 steps of the pattern, for the current sound. Fire plays the step. With writing on, fire turns the sound on or off there.
- Sounds: the cells are the 16 sounds. Fire picks one and plays it. While it plays with writing on, each sound you play is written on the nearest step.
- Patterns: the cells are the 16 patterns. Fire picks the one to play next, and it starts when the pattern playing ends. To make a chain, hold shift and press the patterns in order, then let go of shift.
- Effects: hold fire on an effect to use it, and let go to stop. Move the stick while you hold fire to change effects. With writing on, the effect is written on each step it was held over, and plays from there.

The steps, the A and B values and the effects you edit are in the pattern playing. When it's stopped, that's the pattern at the start of the chain.

## The screen

- The panel on the right shows the mode, the current sound with its A and B, its note, the pattern and its place in the chain, the tempo, the swing, WRITE when writing is on, and PLAY, STOP, PAUSE or SYNC.
- A and B show in red when the step under the cursor has its own.
- In the steps mode a cell is yellow where the sound is on and white where the step is playing. +3 means three other sounds play there. A melodic step shows its note, with a \* if it has its own values. Two letters show an effect written there.
- The cursor's frame is red while writing is on.
- The top right shows the project's slot, with a red \* until it's saved.

## The sounds

A and B change each sound in its own way. Melodic sounds play a note on each step. The default is the root shown here, and each has two octaves or more.

1. Kick: pitch, decay
2. Snare: tone, snap
3. Hat: tone, decay
4. Open hat: tone, decay
5. Clap: spread, decay
6. Low tom: pitch, decay
7. High tom: pitch, decay
8. Blip: pitch, length
9. Bass, from C3: length, punch
10. Lead, from C5: length, vibrato
11. Pluck, from C5: decay, echo
12. Arp major, from C4: speed, length
13. Arp minor, from C4: speed, length
14. Chord, from C4: the kind of chord, length
15. Sweep, from C4: how far and which way, time
16. Hiss pad, from C4: attack, release

## The effects

1. Roll: the step four times a step
2. Repeat 1/16: the step over and over
3. Repeat 1/8: every second step
4. Repeat 1/4: every fourth step
5. Loop 4: the last 4 steps
6. Loop 2: the last 2 steps
7. Reverse: backwards
8. Random: the steps in a random order
9. Double time
10. Half time
11. Octave up: the melodic sounds
12. Octave down
13. Chop: the sound cut on and off
14. Slow stop: slows to a stop over a beat
15. No drums
16. No tunes: the melodic sounds muted

When an effect stops, the pattern carries on where it would have been.

## The menu

- Save to slot: left and right pick the slot, 1 to 16
- Load slot
- Copy pattern: left and right pick where to
- Clear pattern
- Clear the current sound from the pattern
- Volume
- MIDI notes out, MIDI clock out, and follow a MIDI clock: on or off
- New project
- Use a USB hub, while a computer is asking to allow the cart
- Help: the controls on two pages

What can't be undone asks for a second press.

## Saving

Projects are on the card in `/PSGTRACK/`, PROJ01.PST to PROJ16.PST, and the plugin makes the folder. A change saves on its own a moment later, 1.5 seconds after you stop editing, or 5 seconds while it plays. Holding the way back to the menu saves at once. RESET straight after a change can lose that change. The last slot used opens at the start.

Three slots come with something in them. Slot 1 has a beat, slot 2 a song called Feather Run, and slot 3 a song called Parrot Bop. Load one from the menu and press 0. Once you save your own project in one of those slots, yours is what opens there.

## USB

The cart's USB port works with a computer or a powered hub. If no computer takes it within a second and a half, it looks for a hub.

On a computer, the cart is a MIDI device called PSG Tracker. On a Mac, allow the accessory to connect the first time.

- It sends a MIDI clock, 24 to the quarter note, and Start, Stop and Continue.
- It sends the notes it plays, each with a note off when its step ends.
- Drums are on channel 10. Kick 36, snare 38, clap 39, hat 42, low tom 45, open hat 46, high tom 50, blip 56.
- Melodic sounds are on channels 1 to 8, bass on 1 up to the hiss pad on 8.
- It follows a clock from the computer, with Start, Stop, Continue and song position.
- Notes from the computer play the current sound. On channel 10, the notes above play those drums. With writing on they're written, on the nearest step while it plays, or step by step from the cursor while it's stopped.
- The menu turns the notes, the clock, and following a clock off.

On a powered hub, the cart takes a keyboard, game pads and a MIDI keyboard.

- Keyboard: 1234, QWER, ASDF and ZXCV are the 16 cells
- Keyboard: Space plays and stops, the arrows move, Enter is fire and Shift is shift
- Keyboard: F1 sounds, F2 patterns, F3 writing, F4 effects
- Keyboard: 5, 6, 7, 8, 9 and 0 work as on the keypad
- Keyboard: T is the tempo (hold it and use the arrows), Esc the menu, H the help
- Pad: the d-pad moves, the bottom button is fire, the right one shift, the top one the menu and the left one the tempo
- Pad: Start plays and stops, Select changes the mode
- Pad: L and R are A, ZL and ZR are B, L3 or Home is writing, and R3 the swing
- Pad: Select and Start held go back to the cart's menu
- MIDI keyboard: plays and writes like notes from a computer, and its clock is followed

## Credits

Every sound is made by this plugin's own code, from the chip's tones and noise. There are no samples. The screen art and the icon are its own too.

- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- OGX-Mini's Xbox pad drivers, by wiredOpposite, OpenStickCommunity, Jason Skuby and Ryan Wendland, MIT: <https://github.com/wiredopposite/OGX-Mini>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Source: <https://github.com/plasticbugs/parrot-plugin-psgtracker>

## License

MIT. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## For developers

### Voices

The chip has three square-wave tones and one noise channel, and each plays one sound at a time. A sound takes a channel of its kind like this:

1. A sound that is already playing takes its own channel again.
2. If not, it takes a free channel. Tone sounds leave tone 3 for last, because the hiss pad wants it.
3. If none is free, the channel whose sound has played longest gives way.
4. If every channel of its kind started on this same step, the sound doesn't play. Sounds 1 to 16 start in order, so lower numbers win.

The snare also takes a tone channel for its body by the same rules, if it can. The hiss pad uses tone 3 to set its noise's pitch, but only when tone 3 is free. Without it, the pad's noise has a fixed pitch.

The snare, both hats, the clap and the hiss pad use the noise channel. When two of them are on one step, the lower number plays.

### Timing

A step is a sixteenth note, split into 120 ticks. Swing delays every second step by up to half a step. The MIDI clock doesn't swing. The sound is worked out every 2 ms and goes to the screen kernel's sound mailbox, which the kernel reads all the time.

### Building and testing

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

That makes `build/PSGTRACK.CVP`.

- `test/seq.sh` checks the sequencer and the synth on the Mac: timing, swing, chains, locks, every effect, recording, MIDI out, following a clock, the voice rules, and the songs in slots 2 and 3.
- `test/run.sh psg-tracker-model psg-tracker psg-tracker-usb psg-tracker-card` runs that and the plugin on the kit's models, with MAME showing the same picture. The card test saves on FAT32 and exFAT images, reads the projects back, and cuts a save short.
- `sim/test.sh psg-tracker psg-tracker-usb psg-tracker-card` runs it in the simulator, headless.
- `test/loudness.sh` plays 30 seconds of the beat through the real kernel in headless MAME and measures it with `tools/wavlevel.py`. The kit's MAME replay doesn't play a screen plugin's sound, so this records the sound mailbox on the Mac and plays it to the kernel with `test/psgplay.lua`.

The songs in slots 2 and 3 are written in `tools/songs.py`, which turns them into `src/songs.c`. Change a song there and run it again. `tools/songs.py --pst DIR` also writes them as project files.

The rest of the kit's docs are in `docs/`.
