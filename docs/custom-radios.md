# Add your own radio stations

The easiest way is [Your radios](https://matiasbrunacci.github.io/radio-to-drone/radios/), a page for Chrome or Edge. This guide covers the Python tool, which works with a spreadsheet and is handy for longer lists.

`tools/live_catalog.py` builds a station catalog and uploads it to the FM-1 over USB. Uploading works on **Windows** and needs [Python 3](https://www.python.org/downloads/). It installs nothing else.

Custom stations are your responsibility. Only add streams you have the right to use. Radio To Drone does not review or support them.

## Before you start

- **Your file replaces the whole expanded catalog.** Keep the existing rows and add yours, or the other stations disappear until you restore them.
- The five built-in stations, Soundscapes, favorites, takes and the saved scene stay as they are.
- There is room for about 1.5 KB more than the official catalog: a few extra stations. Remove some rows if you need more.
- Installing a newer Radio To Drone version keeps a custom catalog. To get that version's official list, restore it as shown below.

## Add a station

1. Download the [current source code](https://github.com/MatiasBrunacci/radio-to-drone/archive/refs/heads/main.zip), unzip it and open a terminal in its `tools` folder. The source packages of version 1.5.0 and earlier cannot upload.
2. Copy `live_catalog.csv` as `my_radios.csv`. Leave the original untouched, so you can go back to it.
3. Add one line per station to `my_radios.csv`:

   ```csv
   AMBIENT,My Radio,DK,128,https://example.com/stream.mp3,55.68,12.57
   ```

   | Column | What it takes |
   | --- | --- |
   | `genre` | AMBIENT, TALK, JAZZ, CLASSICAL, ELECTRO, WORLD, ECLECTIC, DUB, FOLK, SOUL, INDIE, ROCK, LATIN, ASIA, CHILL or EXPERIMENTAL |
   | `title` | Up to 95 plain ASCII characters, without accents |
   | `country` | A code from `live_countries.csv` |
   | `kbps` | 1 to 192 |
   | `url` | The direct MP3 stream, HTTP or HTTPS. A web page or a playlist does not work |
   | `lat`, `lon` | Optional position on the globe. Leave both empty to use the country |

   Keep commas between the columns. Some spreadsheet programs save semicolons instead.

4. Connect the FM-1 by USB. Stop the radio, every track and the sequencers. Close other programs or browser tabs that use the FM-1.
5. Upload the catalog:

   ```powershell
   python live_catalog.py --stations my_radios.csv upload
   ```

   Wait for `Done`. If the upload is interrupted, the previous catalog stays active.

Your station appears in HOME, under LIVE RADIOS and WORLD.

To check the file without an FM-1, run `python live_catalog.py --stations my_radios.csv build my_radios.bin`.

## Restore the official catalog

```powershell
python live_catalog.py upload
```

This uses the original `live_catalog.csv`. If your catalog has fewer stations than the official one, **SAVE → SCAN RADIOS** also restores it over Wi-Fi.
