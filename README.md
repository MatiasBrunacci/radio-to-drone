# Radio To Drone

Radio To Drone turns the M-VAVE FM-1 into a Wi-Fi soundscape machine. Stream internet radio and radio aporee soundscapes over Wi-Fi, capture fragments on three tracks, and process them with granular synthesis, stretching, sequencers and effects.

Created by [Matias Brunacci](https://www.matiasbrunacci.com/). Built on [FM1 Field](https://github.com/AveyCole/FM1-Field).

[User manual](docs/manual.md) · [Installation](docs/release.md)

## Play

| Task | Panel controls |
| --- | --- |
| Connect to Wi-Fi | Hold **OCT−** and press **GLO**. Press **SEL** to scan, turn **SELECT** to choose a network, then press **PLAY** to join. |
| Find a source | In **HOME**, turn **ALGORITHM** to choose LIVE, SOUNDSCAPES, WORLD or FAVORITES. Browse with **SELECT**. Press **SEL** to tune in or choose a random soundscape. Hold **OCT−** to reach the four HOME controls. |
| Grab a sample | Choose a track with **PRESETS** in **EDIT**. Return to **HOME** and press **REC**. Press it again to stop before the two-second limit. |
| Shape the sample | In **EDIT**, use the knobs to trim and loop in CLIP. Press **EDIT** again to reach GRAIN or STRETCH, then press **PLAY**. |
| Play the demo on hardware | With empty tracks, press **SEQ** to open STEPS, then **SEL** to load the example and **PLAY** to start it. |
| Sequence and mix | **SEQ** cycles through STEPS, EUCLID and ORBIT. **GLO** opens the mixer, **FX** cycles through effects, and **LFO** opens Morph. Choose scales with **ALGORITHM** in EUCLID and ORBIT or with **SELECT** in ARP. |
| Keep a scene | Press **SAVE**, turn **SELECT** to choose SAVE SCENE or LOAD SCENE, then confirm with **SEL**. |

## Build

Run `bash build.sh host` with Python 3 and Pillow, a C compiler and FFmpeg. It runs the native simulator scenarios and writes their output to `build/`.

For an FM-1 build, set `AC79_SDK` to the AC79 SDK and `JIELI_TOOLCHAIN` to the Linux pi32v2 toolchain, then run `bash build.sh device`. The app and update loader are packaged together in `app/build/`. The tools can build the firmware without a connected instrument. To reproduce the official 1.0.0 package, use `RADIO_BUILD_REVISION=LOCAL bash build.sh device`.

Read [licensing and reuse](LICENSE.md) before reusing files. For installation and the Firmware Hub listing, see the [release notes](docs/release.md).
