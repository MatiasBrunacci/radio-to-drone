# Radio To Drone 1.5.0 user manual

Radio To Drone plays internet radio and field recordings on the M-VAVE FM-1. The live signal has its own mixer channel, and each of the three sampler tracks has its own clip and playback engine. You can also play a computer through the radio channel over USB.

**MASTER** sets the output volume. In EDIT, MIX, FX and the other track pages, **PRESETS** chooses the track. Only the buttons that act on the current page are lit. **PLAY** and **REC** glow dimly and brighten while the FM-1 plays or records.

## First session

> [!IMPORTANT]
> **The FM-1 needs 2.4 GHz Wi-Fi for streaming.** A 5 GHz-only network will not appear. A dual-band router can use the same name for both bands as long as 2.4 GHz is enabled. [Phone hotspot setup](#use-a-phone-hotspot).

- **Connect to Wi-Fi.** In HOME, hold **OCT−** and press **GLO**. Press **SEL** to scan, turn **SELECT** to choose a network, then press **PLAY** to join. For the password, turn **K1** to pick a character and **K2** to change rows. Press **SEL** to add it, **OCT−** to delete (hold to keep deleting), and **PLAY** to join.
- **Play the hardware example.** With empty tracks, press **SEQ** to open STEPS, press **SEL** to load the example, then hold **OCT−** and press **PLAY** to start all its tracks. Open **GLO** to hear and adjust the layers in MIX.
- **Try the browser demo.** From a fresh emulator session, open **SAVE**, turn **SELECT** to LOAD SCENE, and press **SEL**. If a browser scene is already saved, LOAD SCENE opens that scene.

### Saved, hidden, and switched-off networks

The FM-1 reconnects to a saved network on its own. In the network list, a network marked SAVED joins with **PLAY** without typing the password again. Press **SAVE** to enter a new password for it. For a hidden network, choose the last row and press **PLAY**, type its name, press **PLAY**, then type the password (leave it empty if the network is open) and press **PLAY**. On the Wi-Fi screen, **PLAY** turns Wi-Fi off or on.

### Use a phone hotspot

Turn on mobile data and the Wi-Fi hotspot. A 5G cellular connection works fine. The hotspot’s Wi-Fi band is what matters.

- **iPhone** Open Settings → Personal Hotspot and turn on Allow Others to Join. On iPhone 12 or later, enable Maximize Compatibility. Keep this screen open while the FM-1 scans.
- **Android** Open Settings and search for “hotspot”. In the Wi-Fi hotspot settings, choose 2.4 GHz under Band or AP band and turn off Hidden network. Menu names vary by phone.
- **Network missing?** Make sure the router or hotspot broadcasts its name. Move closer and press SEL on the FM-1 to scan again.
- **Network visible but unable to join?** Check the password. If the hotspot uses WPA3 only, try WPA2-Personal with a password. If the FM-1 says CONNECTED but stations stay silent, check internet access and try another station.

## Tune the radio

Turn **ALGORITHM** in HOME to switch sources. Turn **SELECT** to browse the current source, and press **SEL** to tune. The current source keeps playing while you browse. In SOUNDSCAPES, hold **OCT−** and press **SEL** to pick a recording at random. **PLAY** starts or stops the radio. With monitoring off and the stream active, the first press enables monitoring.

| Source | Browse |
| --- | --- |
| LIVE RADIOS | Turn **PRESETS** to choose a broadcast radio genre. |
| LIVE MICS | Turn **SELECT** to browse the Locustream field microphones. Press **SEL** to listen and **REC** to capture. |
| SOUNDSCAPES | Turn **PRESETS** to browse the 100 radio aporee recordings by theme. Choose ALL, WEATHER, BIRDS, WATER, URBAN, MACHINES, HOLLOW, SUBMERGED, or IMPACT. The white time remaining appears above the bitrate. |
| WORLD | Turn **PRESETS** to choose a country. **SELECT** alternates between its broadcast radios, live microphones and Soundscapes as available. HOME shows the type of the selected source. |
| FAVORITES | Hold **OCT+** and press the lit **SAVE** button to add or remove the focused source. Turn **ALGORITHM** to FAVORITES to browse the list. |
| USB IN | Plays the sound of a connected computer. It appears only while a computer is connected over USB. See [Play your computer](#play-your-computer-with-usb-in). |

White dots on the globe mark the sources you can browse with the current **ALGORITHM** and **PRESETS** choice.

Hold **OCT−** to reveal the four HOME controls and adjust them immediately. A turn of any K knob also reveals them. Its first step opens the controls, and its next step adjusts the setting. The controls close after three seconds of inactivity.

| Source | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| SOUNDSCAPES | LENGTH | REGION | END | FADE |
| LIVE RADIOS, LIVE MICS, WORLD, FAVORITES, USB IN | LEVEL | PAN | SEND | MON |

LENGTH and REGION apply to the next Soundscape selection. END can loop the current take, choose the next matching take, or stop when the file ends. FADE sets the loop transition to 35, 70, or 140 ms. For the other sources, LEVEL, PAN, and SEND share their settings with MIX. MON switches listening on or off while the stream continues.

HOME remembers your last source and selection. If the radio was playing, it starts again after Wi-Fi connects.

## Add your own stations

Connect the FM-1 with a USB data cable and open [Your radios](https://matiasbrunacci.github.io/radio-to-drone/radios/) in Chrome or Edge on a computer. Stop the radio, every track, and the sequencers. Press **Connect**, allow MIDI, add the station, and press **Load to FM-1**. It needs a direct MP3 stream of up to 192 kbps, and appears in LIVE RADIOS and WORLD.

The play button next to each station plays it on the computer. Some play only on the FM-1.

There is room for about 20 more stations. Take out official ones to fit more. If your list ends up shorter than the official one, SCAN RADIOS appears in the SAVE menu, and running it brings the official list back. **Restore official stations** does the same. You are responsible for the stations you add. To work with a spreadsheet and Python instead, see [Add your own radio stations](custom-radios.md).

## Play your computer with USB IN

USB IN brings the sound of a computer into the FM-1, on the same channel as the radio.

1. Connect the FM-1 to the computer with a USB data cable. HOME moves to USB IN by itself. You can also turn **ALGORITHM** to it.
2. On the computer, choose **FM-1 Radio** as the sound output and play something. Windows can still show it as **FIELD** if you used FM1 Field before.
3. Press **SEL**. The radio stops and you hear the computer. **PLAY** stops it.

LEVEL, PAN, the filter, Delay, Reverb, and DIAL work as they do with the radio, and **REC** captures up to two seconds to a track. To go back to the radio, turn **ALGORITHM** to another source and press **SEL**.

- **NO SIGNAL** means the computer is not sending sound to the FM-1. Check its sound output.
- **CONNECT USB** means no computer is connected. If USB IN was playing, it continues when you reconnect the cable.
- Connecting the cable does not stop a station that is already playing. A charger or power bank does not show USB IN.
- If you also record the FM-1 on the same computer, turn off monitoring in the recording app to avoid feedback.
- The browser emulator does not include USB IN.

## Play the radio with DIAL

In HOME, press **HOME** again to switch between the globe and DIAL, which treats the radio as an instrument.

| Control | DIAL |
| --- | --- |
| K1 TUNE | Moves the needle off the station. The signal closes into static and a whistle. Past the edge, another station comes in. |
| K2 STATIC | Sets the amount of noise. |
| K3 DRIFT | Makes the needle wander on its own. |
| K4 AUTO | Changes station every 60, 30, 15, or 8 seconds, or OFF. |
| SELECT | Jumps to another station at random. |
| SEL | Locks or releases the needle. |
| Keys | Move the needle while held. |
| ALGORITHM, PLAY | Change the source, and stop or start the radio. |

**REC** records DIAL as you hear it, static included. DIAL keeps sounding on other pages. Return to the globe to switch it off and hear the clean radio. DIAL settings last until you switch the FM-1 off.

## Capture and play clips

Choose a track with **PRESETS** in EDIT. In HOME, press **REC** to capture up to two seconds from the radio. Press **REC** again to stop early. The capture uses the clean radio signal. Choose a free track before recording to keep an existing take.

- **CLIP.** Use K1 IN and K2 OUT to trim. Hold **OCT+** for fine trim and for TUNE on K4, which tunes the track from −100 to +100 cents, up to a semitone either way. TUNE applies to CLIP and GRAIN from the keys, the sequencers, ARP, and MIDI. Use K3 to choose ONE SHOT, FORWARD, REVERSE, or PING-PONG, and K4 for radio monitoring. **PLAY** starts the clip and the keys play pitched notes. **SEL** switches the clip's effects on or off. Hold **OCT−** for SLICES (K1, 2 to 8, played from the keys), AUTO PLAY (K2), FADE (K3), and clip GAIN (K4). Hold **OCT−** and press **SEL** to toggle AUTO GAIN for the current track. AUTO GAIN keeps a loud source at the volume of the radio when both have the same LEVEL, and raises quiet takes by up to 12 dB. Turning the gain control switches to manual gain. Scenes remember each track’s setting.
- **GRAIN.** Adjust position, size, density, and spread with K1–K4. **SEL** freezes or releases the scan. **PLAY** starts the cloud and the keys set its pitch. Hold **OCT−** for SCAN speed, WET balance, grain INTERVAL, and QUALITY (22 kHz, AUTO, or 44 kHz, shared by all GRAIN tracks).
- **STRETCH.** Choose 8×, 16×, or 32× with K1. K2 sets the quality profile. AUTO adapts to system load. With STRETCH on all three tracks while the radio or USB IN plays, AUTO keeps one track at higher quality and the other two sound darker, which avoids gaps. K3 transposes in semitones and K4 fine-tunes in cents. Holding **OCT−** shows performance readings.

Press **EDIT** or turn **SELECT** within EDIT to switch pages. Press **PLAY** on the engine page you want to hear.

## Make patterns and choose scales

STEPS, EUCLID, and ORBIT play together on the same clock. Each track uses one of them. Press **SEQ** to cycle through the three pages and turn **PRESETS** to choose a track.

- **Start and stop.** **PLAY** starts the selected track with the sequencer on that page, or stops it. The other tracks keep going, and a track that joins later falls in step. Press **PLAY** on another sequencer's page to move the track there. **OCT−** + **PLAY** starts or stops every track.
- **STEPS.** Use the white keys to toggle steps on the selected row. K1 sets the tempo, K3 STEPS sets how many steps the row plays (1 to 16), and K4 ORDER chooses FWD, REV, BOUNCE, or RANDOM. On a sliced clip, K2 SLICE picks the slice new steps play. Turn **SELECT** to choose the scale RAND uses. Choose the RADIO row to gate the incoming signal on marked steps. An empty row lets the radio through.
- **Edit a step.** In STEPS, hold a step's key on a track to edit it, or hold several to edit them together. A mark in the cell shows a step with its own settings, and removing the step clears them.

  | Knob | Setting | Range |
  | --- | --- | --- |
  | K1 | PROB: how likely the step is to play | 10 to 100% |
  | K2 | REPEAT: hits inside the step | 1 to 8 |
  | K3 | GATE: how long the hit lasts | LEN from ENV, 25, 50, or 75% of a step, 1 to 16 steps, or FULL |
  | K4 | RAND: how likely each hit is to jump to another note of the scale, up to an octave away, or to another slice on a sliced clip | 0 to 100% |

- **EUCLID.** K1–K4 set length, pulses, rotation, and chance. Turn **SELECT** to choose a scale. Pitched scales move the hits through their notes as the pattern advances. The selected ring is red. Filled pulses play, hollow pulses belong to a track that is using something else, and dots are empty steps. Press **SEL** to cycle a track between MANUAL (the STEPS row), CONT (a continuous grain loop), and EUCLID. The outer radio ring controls the radio gate, and **SEL** switches the radio between that ring and the STEPS row.
- **ORBIT.** Play the keys to enter notes, use **ALGORITHM** to move the cursor, and press **SEL** to clear a step. Three playheads share the phrase. K1–K4 set speed, direction, transpose, and enable. Hold **OCT−** for length, tempo, swing, and start position. Use **SELECT** to choose the scale. Notes are adjusted to the scale after transposition.
- **ARP.** Press **ARP**, choose a track with **PRESETS**, and hold notes. K1–K4 set rate, order, gate, and hold. Turn **SELECT** to choose the scale. **SEL** or **PLAY** clears the current arpeggio.
- **ENV.** Press **ENV** and use K1–K3 to set attack, length, and release of the notes triggered by STEPS, EUCLID, and ORBIT. Turn K2 past 800 ms to set LEN to FULL. Each hit then plays the whole clip once, from IN to OUT.

STEPS, EUCLID, ORBIT, and ARP each have their own scale. Options are Chromatic, Major, Minor, Major Pentatonic, Minor Pentatonic, and Dorian. Chromatic keeps the entered notes for ARP and ORBIT, uses the clip pitch for EUCLID, and lets RAND reach any semitone in STEPS. Scale selections are saved with the scene.

In a scene saved before 1.5.0, the tracks open in STEPS or EUCLID. To hear ORBIT, open it, choose each track with **PRESETS**, and press **PLAY** once.

## Mix, effects, and Morph

Press **GLO** to open MIX. Turn **SELECT** or press **GLO** to switch between LEVEL, PAN, and FX SEND. K1–K3 address the tracks and K4 addresses the radio. In FX SEND, use **PRESETS** to focus a channel and **SEL** to toggle its effects. Hold **OCT−** and turn a channel knob to mute or solo. **OCT−** + **SEL** clears solo. In LEVEL and PAN, **SEL** mutes or unmutes the focused channel. **PLAY** starts or stops the focused channel, and the keys play the selected track.

Press **FX** or turn **SELECT** on the effects screen to cycle Filter, Delay, and Reverb. Choose a track or Radio with **PRESETS**. In the Delay and Reverb pages, each channel has its own send and the return is shared. Lowering a channel's level reduces new signal to the effects and lets existing tails decay.

| Effect | K1 | K2 | K3 | K4 | Holding OCT− |
| --- | --- | --- | --- | --- | --- |
| FILTER | MODE: OFF, LP, HP, BP | CUTOFF | RES | | |
| DELAY | SEND | TIME | FB (feedback) | TONE | STEREO or PING PONG, FREE, CLOCK or COMB, WIDTH, RETURN |
| REVERB | SEND | DECAY | DAMP | PRE DLY | RETURN, TONE, MOD, and how much Delay feeds the Reverb |

In CLOCK, the delay time follows the tempo. In REVERB, **SEL** freezes or releases the tail.

**Comb mode.** On DELAY, hold **OCT−** and turn **K2** to COMB. While holding **OCT−**, use **K1** to choose STEREO or PING PONG. Release **OCT−**, pick a channel with **PRESETS**, and raise its **K1** SEND. With **OCT−** released, **K2** sets the short delay from 1.0 to 11.0 ms in 0.1 ms steps, **K3** sets feedback up to 90%, and **K4** adjusts tone. Try 3.0 ms with moderate feedback, then turn K2 slowly to sweep the resonance.

The three tracks and Radio each have their own Delay send. Every channel feeding Delay shares its mode, time, feedback, tone, stereo routing, width, and return level. Switching between FREE, CLOCK, and COMB keeps the time control at the same position and changes how that position maps to delay time. To use a scene on firmware older than 1.0.9, switch to FREE or CLOCK and save the scene before downgrading.

Press **LFO** to open MORPH. Pick a channel with **PRESETS** and a destination with **SELECT**. K1 and K4 set endpoints A and B, K2 sets the curve, and K3 sets the cycle time. Hold **OCT−** for MODE, ROUTE, and HOLD position. Press **SEL** to capture the current parameter value into the selected endpoint.

## Save, resample, and use USB audio

- **Save or load.** Press **SAVE**, turn **SELECT** to SAVE SCENE or LOAD SCENE, and press **SEL**. The FM-1 keeps one scene. If you already saved one, SAVE SCENE asks before replacing it and starts on CANCEL. The saved scene loads when the FM-1 starts. Recordings and settings you have not saved are lost when you switch it off.
- **Edit the active scene.** Press **SAVE**, turn **SELECT** to EDIT SCENE, and press **SEL**. Choose an action and a destination where prompted. The dialog starts on CANCEL. Turn **SELECT** to CONFIRM and press **SEL** to apply, or press **HOME** to go back.
  - **CLEAR SAMPLE** removes the recording from track 1, 2, or 3 and keeps that track’s settings and steps.
  - **CLEAR SEQUENCE** clears one STEPS row (1, 2, 3, or RADIO) or the ORBIT phrase shared by all three tracks. Clearing the RADIO row lets incoming audio through when using STEPS.
  - **CLEAR TRACK** clears the selected track’s recording and steps and restores its default settings. Other tracks and the shared ORBIT phrase are preserved.
  - **RESET SOUND** returns the sound of the tracks and radio, the mix, and the effects to their defaults. It keeps the recordings, their trim and slices, the patterns, the scales, and the tempo.
  - **NEW SCENE** clears all active takes, including the USB slot, and resets patterns, effects, and the mix. It selects track 1 at 100 BPM and keeps the active radio source and its playback state. The mix reset can make a muted radio audible again.
  - These actions apply to the active scene. LOAD SCENE recalls the saved scene. Use SAVE SCENE when you want to replace that save.
- **Record radio from HOME.** Press **REC** while the radio is playing. If all three tracks are occupied, turn **SELECT** in RECORD RADIO TO to choose a track, then press **REC** or **SEL** to replace its take. Press **HOME** to cancel.
- **Resample from GLO → MIX.** Press **REC** while a track is playing, or while the radio monitor is playing with INCLUDE LIVE RADIO enabled. When all tracks are occupied, turn **SELECT** in RESAMPLE TO to choose a track, then press **REC** or **SEL** to confirm. Press **HOME** to cancel.
- **Replace a take in EDIT.** Press **REC** on the track you want to record into. If it already contains a take, REC blinks and the prompt shows the take name. Press **REC** again or **SEL** to confirm, or press **HOME** to cancel.
- **Check the source licence.** HOME shows PUBLIC DOMAIN, CC BY or CC BY-SA below the coordinates for catalogued Soundscapes. The licence moves up to the coordinates row when a source has no coordinates. HOME reserves this licence row for field recordings and field microphones. CHECK LICENSE appears when their licence information is unavailable. LIVE MICS shows CREDIT LOCUS SONUS for Locustream, with local time where available. Credit Locus Sonus Vitae and the contributing recordist when using captured audio. The [Locustream terms](https://locusonus.org/soundmap/policy/) cover the stream material. Follow the terms for the specific recording before sharing audio. For CC BY and CC BY-SA, give credit and indicate changes. When sharing a BY-SA adaptation, use the applicable BY-SA licence or an allowed compatible licence. [Creative Commons ShareAlike terms](https://creativecommons.org/licenses/by-sa/4.0/).

- **Include live radio.** Direct radio is off in the resample by default. Toggle INCLUDE LIVE RADIO in the destination menu, or hold **OCT+** and press **REC** in MIX. The setting lasts until you turn it off or restart the FM-1.
- **Sample audio from a computer.** Play it with [USB IN](#play-your-computer-with-usb-in) and press **REC**. To record without listening first, send USB audio to the FM-1 and press **OCT−** + **REC**. The SAVE menu also offers IMPORT USB AUDIO.
- **Restore the radio catalog.** SCAN RADIOS appears below IMPORT USB AUDIO when the expanded catalog needs recovery. If it appears, connect the FM-1 to Wi-Fi, turn **SELECT** to SCAN RADIOS, and press **SEL**. Live radio pauses during the download. Press **HOME** to cancel, or wait for RADIOS READY.

## Record the FM-1 on a computer

The FM-1 works as a USB audio input, so you can record it with just the USB cable, with no mixer or drivers.

1. Connect the FM-1 to your computer with a USB data cable.
2. In a recording app such as Audacity, choose **FM-1 Radio** as the stereo recording device. It offers 44.1 and 48 kHz.
3. Record and play.

The recording is the master output, so **MASTER** also sets the recording level. If the app records silence on Windows or macOS, allow it to use the microphone.

## See the screen on a computer

Connect the FM-1 with a USB data cable and open the [screen viewer](https://matiasbrunacci.github.io/radio-to-drone/mirror/) in Chrome or Edge on a computer. Press **Connect** and allow MIDI. It has a full screen view and saves PNG captures. The page only shows the screen. Play on the FM-1 as usual.

## Play it with MIDI

Send MIDI from a computer or USB host over the USB cable, or connect a 3.5 mm TRS type A cable to MIDI IN. DIN and TRS type B gear needs an adapter. A keyboard that only has USB cannot be plugged straight into the FM-1.

Notes play a track with its CLIP, GRAIN, or STRETCH engine. Middle C (note 60) plays the take at its recorded pitch, velocity sets the volume, and each track plays one note at a time. A looping track sounds while the key is held. With slices, each note plays one slice.

Press **SAVE** and choose the last row to set the channels:

- **MIDI IN: ANY CH** (default). Every channel plays the selected track.
- **MIDI IN: CH 1-4**. Channels 1 to 3 play tracks 1 to 3. Channel 4 controls the radio. Other channels are ignored.

| CC | Parameter |
| --- | --- |
| 1 or 20, 21, 22, 23 | GRAIN position, size, density, spread |
| 7, 10 | Level, pan (also radio) |
| 71, 74 | Filter resonance and cutoff (also radio) |
| 91, 94 | Reverb send, delay send (also radio) |

With external MIDI Clock, STEPS, EUCLID, ORBIT, ARP, and a CLOCK delay follow that tempo, shown as MIDI instead of BPM. Start, Continue, and Stop control the sequence.
