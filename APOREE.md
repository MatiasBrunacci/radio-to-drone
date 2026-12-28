# radio aporee Soundscapes

Radio To Drone includes the metadata for 100 field recordings from the [radio aporee maps](https://aporee.org/maps/). The FM-1 streams the selected MP3 over Wi-Fi. Each Soundscape carries its title, place, author, license label, coordinates, and duration. The catalog was checked against the firmware's 192 kbps MP3 limit.

- Choose **SOUNDSCAPES** with ALGORITHM, and choose a theme with PRESETS.
- Hold **OCT−** for **LENGTH**, **REGION**, **END**, and **FADE**. A K knob also reveals these controls in HOME.
- Turn **SELECT** to browse the filtered catalog while the current recording plays, and press **SEL** to tune. Hold **OCT−** and press **SEL** for a random match.
- Choose **LOOP**, **NEXT**, or **STOP** for the natural end of the recording. The loop blends its end into its start over 35, 70, or up to 140 ms, the default.

The firmware bundles catalog metadata and streams the audio from its source. Themes are curated from titles, places, and radio aporee search results. The region filter uses recording coordinates and Natural Earth continent boundaries. Browse the original maps for the source recordings and their contributor credits.

The browser emulator uses the same catalog. When run via the local site server, it can relay the listed MP3 URLs through localhost.

Run `python3 tools/make_aporee_catalog.py --curated app/aporee_catalog.h` from the source directory to regenerate the firmware table from the curated CSV and theme assignments.

## Recording credits

Use the [recording catalog](tools/aporee_catalog.csv) to look up each title, contributor and licence. For live field microphones, credit [Locus Sonus Vitae](https://locusonus.org/) and the contributing recordist identified in the [Locustream catalog](tools/locustream_catalog.csv). See the [Locustream terms](https://locusonus.org/soundmap/policy/).
