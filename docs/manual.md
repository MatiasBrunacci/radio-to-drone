# Radio To Drone 1.0.9 user manual

Radio To Drone plays internet radio and field recordings on the M-VAVE FM-1. The live signal has its own mixer channel, and each of the three sampler tracks has its own clip and playback engine.

## First session

> [!IMPORTANT]
> **The FM-1 needs 2.4 GHz Wi-Fi for streaming.** A 5 GHz-only network will not appear. A dual-band router can use the same name for both bands as long as 2.4 GHz is enabled. [Phone hotspot setup](#use-a-phone-hotspot).

- **Connect to Wi-Fi.** In HOME, hold **OCT−** and press **GLO**. Press **SEL** to scan, turn **SELECT** to choose a network, then press **PLAY** to join. Use the keys for the password. Hold **OCT−** for uppercase or **OCT+** for digits and symbols.
- **Play the hardware example.** With empty tracks, press **SEQ** to open STEPS, press **SEL** to load the example, and press **PLAY**. Open **GLO** to hear and adjust the layers in MIX.
- **Try the browser demo.** From a fresh emulator session, open **SAVE**, turn **SELECT** to LOAD SCENE, and press **SEL**. If a browser scene is already saved, LOAD SCENE opens that scene.

### Use a phone hotspot

Turn on mobile data and the Wi-Fi hotspot. A 5G cellular connection works fine. The hotspot’s Wi-Fi band is what matters.

- **iPhone** Open Settings → Personal Hotspot and turn on Allow Others to Join. On iPhone 12 or later, enable Maximize Compatibility. Keep this screen open while the FM-1 scans.
- **Android** Open Settings and search for “hotspot”. In the Wi-Fi hotspot settings, choose 2.4 GHz under Band or AP band and turn off Hidden network. Menu names vary by phone.
- **Network missing?** Make sure the router or hotspot broadcasts its name. Move closer and press SEL on the FM-1 to scan again.
- **Network visible but unable to join?** Check the password. If the hotspot uses WPA3 only, try WPA2-Personal with a password. If the FM-1 says CONNECTED but stations stay silent, check internet access and try another station.

## Tune the radio

Turn **ALGORITHM** in HOME to switch sources. Turn **SELECT** to browse the current source, and press **SEL** to tune or pick a Soundscape at random. **PLAY** starts or stops the radio. With monitoring off and the stream active, the first press enables monitoring.

| Source | Browse |
| --- | --- |
| LIVE | Turn **PRESETS** to choose a genre. |
| SOUNDSCAPES | Turn **PRESETS** to choose ALL, WEATHER, BIRDS, WATER, or URBAN from the 98 radio aporee recordings. The white time remaining appears above the bitrate. |
| WORLD | Turn **PRESETS** to choose a country. The FM-1 ships with the station catalog. |
| FAVORITES | Hold **OCT+** and press the lit **SAVE** button to add or remove the focused source. Turn **ALGORITHM** to FAVORITES to browse the list. |

Hold **OCT−** to reveal the four HOME controls and adjust them immediately. A turn of any K knob also reveals them. Its first step opens the controls, and its next step adjusts the setting. The controls close after three seconds of inactivity.

| Source | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| SOUNDSCAPES | LENGTH | REGION | END | FADE |
| LIVE, WORLD, FAVORITES | LEVEL | PAN | SEND | MON |

LENGTH and REGION apply to the next Soundscape selection. END can loop the current take, choose the next matching take, or stop when the file ends. FADE sets the loop transition to 35, 70, or 140 ms. For the other sources, LEVEL, PAN, and SEND share their settings with MIX. MON switches listening on or off while the stream continues.

## Capture and play clips

Choose a track with **PRESETS** in EDIT. In HOME, press **REC** to capture up to two seconds from the radio. Press **REC** again to stop early. The capture uses the clean radio signal. Choose a free track before recording to keep an existing take.

- **CLIP.** Use K1 IN and K2 OUT to trim. Hold **OCT+** for fine trim. Use K3 to set the loop mode and K4 for radio monitoring. **PLAY** starts the clip and the keys play pitched notes. **SEL** switches the clip's effects on or off. Hold **OCT−** for slices, autoplay, fade, and clip gain.
- **GRAIN.** Adjust position, size, density, and spread with K1–K4. **SEL** freezes or releases the scan. Hold **OCT−** for scan, wet mix, grain interval, and quality.
- **STRETCH.** Choose 8×, 16×, or 32× with K1. K2 sets the quality profile. AUTO adapts to system load. K3 transposes in semitones and K4 fine-tunes in cents.

Press **EDIT** or turn **SELECT** within EDIT to switch pages. Press **PLAY** on the engine page you want to hear.

## Make patterns and choose scales

- **STEPS.** Press **SEQ** and use the white keys to toggle steps. Use K1 for tempo and K2 to choose a slice. Select the radio lane to gate the incoming signal on marked steps.
- **EUCLID.** Press **SEQ** to cycle from STEPS. K1–K4 set steps, pulses, rotation, and chance. Turn **ALGORITHM** to choose a scale. Pitched modes move sampler hits through the scale as the pattern advances. The outer radio ring controls the radio gate.
- **ORBIT.** Continue cycling with **SEQ**. Play the keys to enter notes, use **SELECT** to move the cursor, and press **SEL** to clear a step. Three playheads share the phrase. K1–K4 set speed, direction, transpose, and enable. Hold **OCT−** for length, tempo, swing, and start position. Use **ALGORITHM** to choose the scale. Notes are adjusted to the scale after transposition.
- **ARP.** Press **ARP**, choose a track with **PRESETS**, and hold notes. K1–K4 set rate, order, gate, and hold. Turn **SELECT** to choose the scale. **SEL** or **PLAY** clears the current arpeggio.

ARP, ORBIT, and EUCLID each have their own scale. Options are Chromatic, Major, Minor, Major Pentatonic, Minor Pentatonic, and Dorian. Chromatic keeps the entered notes for ARP and ORBIT and uses the clip pitch for EUCLID. Scale selections are saved with the scene.

## Mix, effects, and Morph

Press **GLO** to open MIX. Turn **SELECT** or press **GLO** to switch between LEVEL, PAN, and FX SEND. K1–K3 address the tracks and K4 addresses the radio. In FX SEND, use **PRESETS** to focus a channel and **SEL** to toggle its effects. Hold **OCT−** and turn a channel knob to mute or solo. **OCT−** + **SEL** clears solo.

Press **FX** or turn **SELECT** on the effects screen to cycle Filter, Delay, and Reverb. Choose a track or Radio with **PRESETS**. In the Delay and Reverb pages, each channel has its own send and the return is shared. Lowering a channel's level reduces new signal to the effects and lets existing tails decay.

**Comb mode.** On DELAY, hold **OCT−** and turn **K2** to COMB. While holding **OCT−**, use **K1** to choose STEREO or PING PONG. Release **OCT−**, pick a channel with **PRESETS**, and raise its **K1** SEND. With **OCT−** released, **K2** sets the short delay from 1.0 to 11.0 ms in 0.1 ms steps, **K3** sets feedback up to 90%, and **K4** adjusts tone. Try 3.0 ms with moderate feedback, then turn K2 slowly to sweep the resonance.

The three tracks and Radio each have their own Delay send. Every channel feeding Delay shares its mode, time, feedback, tone, stereo routing, width, and return level. Switching between FREE, CLOCK, and COMB keeps the time control at the same position and changes how that position maps to delay time. To use a scene on firmware older than 1.0.9, switch to FREE or CLOCK and save the scene before downgrading.

Press **LFO** to open MORPH. Pick a channel with **PRESETS** and a destination with **SELECT**. K1 and K4 set endpoints A and B, K2 sets the curve, and K3 sets the cycle time. Hold **OCT−** for MODE, ROUTE, and HOLD position. Press **SEL** to capture the current parameter value into the selected endpoint.

## Save, resample, and use USB audio

- **Save or load.** Press **SAVE**, turn **SELECT** to SAVE SCENE or LOAD SCENE, and press **SEL**.
- **Record outside EDIT.** Press **REC** from HOME, MIX, FX, LFO, or another page. If a track is free, recording starts immediately. MIX records the mix. Other pages capture the radio when it is playing, or resample the playing tracks if the radio is stopped. When all three tracks are occupied, choose a resample destination with **SELECT** and **SEL**, or press **HOME** to cancel. If no track is playing, the chosen track records the radio instead.
- **Replace a take in EDIT.** Press **REC** on the track you want to record into. If it already contains a take, REC blinks and the prompt shows the take name. Press **REC** again or **SEL** to confirm, or press **HOME** to cancel.
- **Include live radio.** Direct radio is off in the resample by default. Toggle INCLUDE LIVE RADIO in the destination menu, or hold **OCT+** and press **REC** in MIX. The setting lasts until you turn it off or restart the FM-1.
- **Record from a computer.** Send USB audio to the FM-1 and press **OCT−** + **REC**. The SAVE menu also offers IMPORT USB AUDIO.
- **Restore the radio catalog.** SCAN RADIOS appears below IMPORT USB AUDIO in the SAVE menu and is dimmed when the full catalog is available. If it is selectable, connect the FM-1 to Wi-Fi, turn **SELECT** to SCAN RADIOS, and press **SEL**. Live radio pauses during the download. Press **HOME** to cancel, or wait for RADIOS READY.
