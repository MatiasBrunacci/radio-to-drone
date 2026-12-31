# Radio To Drone

[![Radio To Drone, Wi-Fi Soundscape Machine. A radio wave reaches a point in Europe on a dark globe dotted with stations.](https://matiasbrunacci.github.io/radio-to-drone/assets/cover.webp)](https://matiasbrunacci.github.io/radio-to-drone/)

**A Wi-Fi soundscape machine for the M-VAVE FM-1.** Tune in to live internet radio, field recordings from radio aporee, and live field microphones from Locustream directly on the FM-1 over Wi-Fi. Capture a fragment, turn it into a loop, a cloud of grains, or a stretched drone, and keep the original stream playing underneath.

[Try it in your browser](https://matiasbrunacci.github.io/radio-to-drone/#emulator) · [Watch the trailer](https://matiasbrunacci.github.io/radio-to-drone/#demo) · [Installation guide](docs/release.md) · [Install via The Firmware Hub](https://thefirmwarehub.com/#fw-radiotodrone) · [Read the illustrated manual](https://matiasbrunacci.github.io/radio-to-drone/#manual)

[What changed in 1.5.0](CHANGELOG.md) · [User manual](docs/manual.md) · [Add your own radios](docs/custom-radios.md) · [Browser build](tools/browser-emulator/README.md)

## What you can do

- **Tune in over Wi-Fi.** Browse over 500 radio stations and 100 field recordings, then save sources to Favorites.
- **Edit the active scene.** Use **SAVE → EDIT SCENE** to clear a take, a STEPS row, the shared ORBIT phrase, or a track. **NEW SCENE** resets the active scene and keeps the selected radio source and its playback state.
- **Capture and transform.** Record into three tracks. Use **Clip** to trim and loop, **Grain** to scatter a fragment, or **Stretch** to turn it into a sustained texture.
- **Build a scene.** Sequence with **Steps**, **Euclid**, and **Orbit** at the same time, one per track. Hold a step to set its probability, repeats, length, and random notes. Animate parameters with **Morph**, mix the three tracks and the live radio channel, then shape them with filter, delay, and plate reverb.
- **Play it with MIDI.** Send notes, knobs, and clock over USB or the MIDI IN jack. Each track plays its own engine, and STEPS, EUCLID, ORBIT, ARP, and delay can follow an external clock.
- **Play your computer.** Choose **USB IN** to bring any sound from a computer into the FM-1 over USB, then filter it, send it to the effects, and sample it.
- **Play the radio itself.** Press **HOME** again to open **DIAL**, drift between stations through static, and record what you hear.
- **Add your own stations.** Open [Your radios](https://matiasbrunacci.github.io/radio-to-drone/radios/) in Chrome or Edge with the FM-1 connected over USB.
- **See the screen on a computer.** Open the [screen viewer](https://matiasbrunacci.github.io/radio-to-drone/mirror/) in Chrome or Edge with the FM-1 connected over USB.
- **Shape the resonance.** On DELAY, hold **OCT−** and turn **K2** to [COMB](https://matiasbrunacci.github.io/radio-to-drone/#comb). Each track and the radio can send audio to the shared 1–11 ms delay.

## Your first soundscape

1. **Get online.** Hold **OCT−** and press **GLO** to open Wi-Fi settings. Press **SEL** to scan, choose a network with **SELECT**, then press **PLAY** to join.
2. **Find a source.** In **HOME**, use **ALGORITHM** to choose **LIVE RADIOS**, **LIVE MICS**, **SOUNDSCAPES**, **WORLD**, or **FAVORITES**. **USB IN** joins them while a computer is connected. Browse with **SELECT** and press **SEL** to tune in.
3. **Grab a fragment.** In **EDIT**, select a track with **PRESETS**. Return to **HOME** and press **REC**. Press it again to stop before the two-second limit.
4. **Make it yours.** In **EDIT**, trim the take in **CLIP**, or press **EDIT** again to reach **GRAIN** or **STRETCH**. Start playback with **PLAY** and use **SAVE** to keep the scene.

To hear the built-in example on hardware, start with empty tracks, press **SEQ** to open **STEPS**, then press **SEL** to load the example. Hold **OCT−** and press **PLAY** to start all its tracks. The [manual in this repository](docs/manual.md) covers the full set of controls.

## Build from source

Run `bash build.sh host` with Python 3 and Pillow, a C compiler, and FFmpeg. It runs the native simulator scenarios and writes their output to `build/`.

For an FM-1 build, set `AC79_SDK` to the JieLi AC79 SDK and `JIELI_TOOLCHAIN` to the Linux pi32v2 toolchain, then run `bash build.sh device`. The app and update loader are packaged together in `app/build/`. To reproduce the packaged build from its source snapshot, run `RADIO_BUILD_REVISION=996e6db0 bash build.sh device`.

## Credits and licensing

Created by [Matias Brunacci](https://www.matiasbrunacci.com/). Built on [FM1 Field](https://github.com/AveyCole/FM1-Field), [fm1-base](https://github.com/charlesvestal/fm1-base), and [felucca-bsp](https://github.com/hugelton/felucca-bsp). Field recordings come from radio aporee contributors. Live field microphones are provided by Locus Sonus Vitae and contributing recordists through the Locustream Soundmap. [Locustream Soundmap](https://locusonus.org/soundmap/) · [Terms](https://locusonus.org/soundmap/policy/)

The firmware source uses [MPL 2.0](LICENSE), with individual notices for third-party components. See [licensing and reuse](LICENSE.md) and [source provenance](PROVENANCE.md) for details.

<a href="https://buymeacoffee.com/matiasbrunacci"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy me a coffee" width="196"></a>
