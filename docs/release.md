# Radio To Drone 1.0.0

Radio To Drone turns the M-VAVE FM-1 into an ambient instrument. Browse internet radio and field recordings, capture into three tracks, and shape the clips with Grain, Stretch, sequencing and effects.

## Installation

Download `radio-1.0.0.fwsc` and `SHA256SUMS` from the [GitHub release](https://github.com/MatiasBrunacci/radio-to-drone/releases/tag/v1.0.0). Connect your FM-1 by USB. For desktop installation, run `python3 base/tools/fm1_install.py /path/to/radio-1.0.0.fwsc` from this repository with `mido` and `python-rtmidi` installed. The package reports `FM-1_81010000` and includes its update loader. Use the [Firmware Hub knowledge base](https://thefirmwarehub.com/kb/) if you need to return to stock firmware.

Export your scenes and takes before switching firmware. Returning to official V15 can erase the Radio To Drone session and Wi-Fi settings.

## Radio and effects

- LIVE and WORLD include the built-in stations and 484 additional stations across 82 countries. Connect to Wi-Fi to listen and to browse Soundscapes from radio aporee.
- Stream audio fades in over two seconds. Compatible MP3 files can resume at the previous byte after a connection loss. Playback can pause while the connection recovers.
- The radio preferences save when playback permits it. If you switch off during a performance, the firmware can return to the last saved station the next time it starts.
- MIX → FX SEND shows the FX bypass state per channel. A track's bypass is shared with EDIT → CLIP. The mix level and pan apply in both states.

See the [license and credits](../LICENSE.md) for the corresponding source and bundled components.

## Hardware verification

The exact release package completed a USB MIDI round trip through official V15 (`FM-1_015`) on an FM-1 with UC25HQ80 flash (`0xB36014`). The 484 additional stations were available at first boot after installation. The same package was also installed over an earlier Radio To Drone build.
