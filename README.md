# PSG Tracker

A 16-step sequencer and sound box for the console's sound chip.

## Controls

- Stick, fire buttons and keypad: shown on the TV and counted as you press them
- A USB game pad: works like the console's controller. The d-pad or left stick is the stick, B and A are the fire buttons, and X and Y are the keypad's \* and #. Its buttons and sticks show on the TV.
- A USB keyboard: what you type shows on the TV
- Keypad 1-8: send MIDI notes, C to C
- RESET, or both fire buttons and \* held for 2 seconds (Select and Start on a USB pad): back to the cart's menu

## What it needs

- For game pads, a keyboard and a USB MIDI keyboard, you need a powered USB hub between them and the cart, because the cart can't power them.
- For MIDI out, you need a computer. Plug the cart into it before you start PSG Tracker, and it shows up as a MIDI port called PSG Tracker. On a Mac, allow the accessory to connect the first time.
- The USB port works with either a computer or a hub. If no computer connects within a second and a half, the cart uses the hub instead.
- Saves go in `/PSGTRACK/PSGTRACK.SAV`. Make the folder `/PSGTRACK` on the card first.

## Credits

- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Source: put your repository's address here.

## License

MIT. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## Building

Your code is in `src/main.c`, where it says YOUR CODE. To build `build/PSGTRACK.CVP`:

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

- docs/getting-started.md: installing the tools, and using the card
- docs/features.md: the features and how to use them
- docs/testing.md: `test/run.sh psg-tracker psg-tracker-usb` tries it on a model of the console
- docs/simulator.md: `sim/run.sh src` plays it in a window, with sound and controls
- docs/release-checklist.md: what to check before you tag a release
