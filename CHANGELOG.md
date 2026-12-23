# Changelog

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
