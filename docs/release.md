# Install Radio To Drone 1.5.0

Radio To Drone 1.5.0 is a free firmware release for the M-VAVE FM-1. The package uses USB identity `FM-1_81010500` and includes its update loader, the radio station catalogs, and the hardware example scene.

1. Press **SAVE → SAVE SCENE**. Installing firmware can erase it, so record over USB any audio you cannot lose.
2. Start the FM-1 normally. Connect the FM-1 using a USB data cable and close other apps or tabs using MIDI.
3. In a Web MIDI browser, open either the [web installer](https://matiasbrunacci.github.io/radio-to-drone/install/) or [Radio To Drone on The Firmware Hub](https://thefirmwarehub.com/#fw-radiotodrone). Follow the prompts to install Radio To Drone 1.5.0. Keep the FM-1 connected until it restarts.
4. Open HOME and connect to 2.4 GHz Wi-Fi to stream audio. If **SAVE → SCAN RADIOS** appears, use it to recover the expanded catalog.

[Download radio-1.5.0.fwsc](https://github.com/MatiasBrunacci/radio-to-drone/releases/download/v1.5.0/radio-1.5.0.fwsc) · [Checksums](https://github.com/MatiasBrunacci/radio-to-drone/releases/download/v1.5.0/SHA256SUMS)

Before downgrading, switch Delay to FREE or CLOCK and save the scene. Versions before 1.0.9 cannot load scenes saved with COMB. Versions before 1.5.0 cannot load scenes with PROB, REPEAT, GATE, or RAND set on a step, so clear those settings first. An earlier version may also open on a station you chose some time ago.

[User manual](manual.md) · [Component licenses](../LICENSE.md)

The corresponding source and license notices are included with the release tree. Firmware Hub uses `fmhub.json` and the cover at `docs/hub-cover.webp` for its listing. The website has a separate browser demo asset.

## Restore the stock firmware

There is no tool yet to copy scenes or takes to a computer, so record any audio you want to keep over USB first. Open the same [web installer](https://matiasbrunacci.github.io/radio-to-drone/install/), use its stock restore section, and select the official V15 package linked there. Keep USB connected until the FM-1 restarts. On the test unit, the switch to V15 cleared the Radio To Drone scene and takes. The exact 1.0 package was then installed successfully from V15 over USB-MIDI.
