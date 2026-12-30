# Changelog

## 1.5.0

- STEPS, EUCLID, and ORBIT now play at the same time, one per track, on the same clock. **PLAY** starts or stops only the selected track with the sequencer on that page. **OCT−** + **PLAY** moves every track.
- Added settings for each step. Hold a step's key in STEPS to set PROB, REPEAT, GATE, and RAND, for one step or several at once.
- Each STEPS row has its own length (1 to 16) and ORDER: FWD, REV, BOUNCE, or RANDOM. STEPS has its own scale for RAND.
- Added TUNE, from −100 to +100 cents per track in CLIP and GRAIN. Hold **OCT+** in CLIP and turn K4.
- ENV LEN reaches FULL, so a sequencer hit plays the whole clip.
- SAVE SCENE asks before it replaces the saved scene.
- Added a [screen viewer](https://matiasbrunacci.github.io/radio-to-drone/mirror/) that shows the FM-1 screen in Chrome or Edge over USB.
- In ORBIT, **SELECT** now changes the scale and **ALGORITHM** moves the cursor. In EUCLID, **SELECT** changes the scale. All four sequencers now choose the scale with the same knob.
- STEPS and EUCLID highlight the selected track. EUCLID tells playing pulses, idle pulses, and empty steps apart, and its K1 is now called LEN.
- Fixed ORBIT and GRAIN showing "d ST" instead of the transposition in semitones.
- Fixed USB screen captures that kept showing another page after returning to HOME.
- Scenes saved in earlier versions open with their tracks in STEPS or EUCLID. To hear ORBIT, press **PLAY** there once per track.
- Earlier versions cannot open a scene that uses PROB, REPEAT, GATE, or RAND.

## 1.4.0

- Added USB IN, a new source in HOME. It plays the sound of a computer through the radio channel, with LEVEL, PAN, filter, Delay, Reverb, DIAL, and **REC**. It appears only while a computer is connected over USB, and HOME moves to it when you connect the cable.
- The globe marks with white dots the sources you can browse. The land is darker, so the text over it is easier to read.
- Only the buttons that act on the current page are lit. **PLAY** and **REC** glow dimly and brighten while the FM-1 plays or records.
- AUTO GAIN no longer lowers takes from loud sources more than the radio. With the same LEVEL, the take and the radio now sound alike. Gains saved in scenes do not change.
- With STRETCH on all three tracks while the radio or USB IN plays, AUTO keeps one track at 16 kHz and two at 8 kHz to avoid gaps. Two of the tracks sound darker than before.
- Fixed USB screen captures of HOME, which came out empty in 1.3.0.

## 1.3.0

- Added MIDI input over USB and the MIDI IN jack. Notes play the tracks with their CLIP, GRAIN, or STRETCH engine, and CC messages move level, pan, filter, sends, and the GRAIN controls. **SAVE → MIDI IN** chooses between every channel on the selected track and one channel per track.
- STEPS, EUCLID, ORBIT, ARP, and a CLOCK delay follow external MIDI Clock. Start, Continue, and Stop control the sequence.
- Added DIAL, a second page in HOME that treats the radio as an instrument, with a needle that drifts between stations through static. **REC** records it as you hear it.
- Added **SAVE → EDIT SCENE → RESET SOUND**, which returns the sound, mix, and effects to their defaults and keeps recordings and patterns. The SAVE menu is now grouped.
- New startup screen. The logo opens on the globe, centered on the source in your saved scene, and moves straight into HOME. The copyright notice now comes first, and HOME appears about a second sooner.
- Radio stations on servers that require P-384 encryption now connect.
- Reduced the short gaps in STRETCH tracks while the FM-1 joins Wi-Fi, reopens a recording, or changes stations.
- Soundscapes repeat without silence: the end blends into the start, and FADE sets for how long.
- Updated 12 stations that had moved or stopped working. Installing this version also updates the official station catalogs from 1.0.9 onwards.

## 1.2.2

- Fixed the radio staying silent on every station after tuning one that broadcasts in AAC, until the FM-1 was restarted. The FM-1 plays MP3 streams. A station in another format still shows OFFLINE, and the next one now plays normally.

## 1.2.1

- Redesigned Wi-Fi password entry. A grid shows all 95 printable ASCII characters, including symbols that could not be typed before. A failed attempt keeps what you typed.
- NETWORKS marks each network as SAVED, LOCK, or OPEN and shows its signal as STRONG, FAIR, or WEAK.
- Fixed Wi-Fi getting stuck after a wrong password, and failed reconnections while an HTTPS station was playing.
- SOUNDSCAPES now browses like the other sources. SELECT browses while the current recording plays, SEL tunes, and OCT− + SEL picks a match at random.
- Removed the short dropout in reverb and delay tails when changing stations with the tracks stopped, and the gaps in STRETCH tracks while a new station connects.
- A station that does not respond no longer holds up the next one.
- Replaced stations the FM-1 could not open. Installing this version also updates the official station catalogs from 1.0.9 onwards.

## 1.2.0

- Added EDIT SCENE to SAVE. Clear a sample, a STEPS row or the shared ORBIT phrase, clear a whole track, or start a new scene.
- Added LIVE MICS from the Locustream Soundmap. WORLD groups stations, microphones, and Soundscapes by country. Supported microphones show local time in HOME.
- Expanded the broadcast catalog to over 500 stations and refreshed the recovery catalog. Added four Soundscapes themes and visible credits or licence labels for field sources.
- Added scene-saved AUTO GAIN per track, smoother CLIP transitions, and direct recording and MIX resampling with all tracks occupied.
- Restored LIVE and WORLD stations by URL and kept unavailable favorites visible.
- Clarified the 2.4 GHz Wi-Fi requirement, closed streams before switching off Wi-Fi, and queued overlapping USB MIDI messages.

The catalog, sampler, and radio control changes above include work prepared in the local 1.1.0 build since the public 1.0.9 release. See the [installation guide](docs/release.md) and [manual](docs/manual.md).
