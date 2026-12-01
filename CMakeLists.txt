# PSG Tracker: A 16-step sequencer and sound box for the console's sound chip.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/PSGTRACK.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(psg_tracker C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-11-28).
set(BUILD_EPOCH 1795824000)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(psg_tracker src/main.c src/ui.c src/seq.c src/synth.c src/sounds.c src/songs.c src/proj.c)
# the cart's build, as against the Mac's (test/host, sim): no sound record
target_compile_definitions(psg_tracker PRIVATE PSGT_CART=1)
parrotcart_screen(psg_tracker)           # text and pictures, drawn for you: the screen kernel

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(psg_tracker PADS KEYBOARD MIDI_IN MIDI_OUT CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(psg_tracker ID parrotcart.psgtracker NAME "PSG Tracker" VERSION 0.1.3 BY "Parrot Cart"
              ICON src/icon.txt README README.md FILE PSGTRACK.CVP
              HOME /PSGTRACK)
