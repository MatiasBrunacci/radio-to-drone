#!/usr/bin/env python3
"""Prepare a small list of directly playable Aporee MP3 URLs for SOUNDSCAPES."""

import argparse
import csv
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import random
import time
import unicodedata
from urllib.error import URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

API = 'https://aporee.org/api/maps/'
AUDIO = 'https://aporee.org/maps/files/'
HEADERS = {'Accept': 'application/json', 'X-Requested-With': 'XMLHttpRequest',
           'Referer': 'https://aporee.org/maps/', 'User-Agent': 'FM-1 Radio Catalog/1.0'}


THEMES = {
    1: {16369, 28451, 28452, 9158, 40493, 35152, 22705, 14579, 14355, 4279, 15513, 12346},  # Weather
    2: {15433, 37702, 11658, 30124, 25391, 30098, 31732, 31164},  # Birds
    4: {15371, 16217, 15369, 17280, 9736, 1421, 24087, 6690, 8110, 5685, 1222, 35152, 1233, 23510, 23511},  # Water
    8: {15277, 15439, 15435, 15365, 15193, 15362, 15428, 17808, 1938, 30098, 21020, 3871, 28451, 28452, 4139, 13099, 30124, 12082, 7873, 712, 8142, 8145, 9430, 9434, 1897, 31731},  # Urban
    16: {1772, 7873, 8189, 12082, 15562, 15563, 35152},  # Machines
    32: {5685, 6621, 8142, 21908, 15371, 15439, 15193},  # Hollow
    64: {1222, 1233, 24087, 9736},  # Submerged
    128: {2671, 5738, 7112, 39643, 12346, 14579, 15362},  # Impact
}

# Continent of the recording coordinates in the bundled catalog (Natural Earth).
REGIONS = {
    1: [15193, 15362, 15365, 15369, 15371, 15428, 15433, 15435, 15439, 16369, 712, 931, 1766, 1772, 1897, 1938, 2671, 2795, 3871, 4139, 4279, 5685, 5885, 6621, 6690, 6807, 7049, 10594, 12082, 12346, 13099, 14579, 15513, 15562, 15563, 16665, 21020, 21908, 22705, 30098, 30124, 35152],
    2: [1275, 3199, 5246, 5259, 15277, 7112, 9158, 17280],
    3: [4695, 4894, 9430, 9434, 23144, 23145, 24818, 28451, 28452, 31164, 33744, 39643, 39778, 40493],
    4: [16217, 8110, 8142, 8145, 8189, 8949, 11017, 11658, 14355, 16211, 23508, 23510, 23511, 24007, 25391, 31731, 31732, 37702],
    5: [17808, 10767, 24087, 35886],
    6: [1421, 3607, 4705, 7873, 11087],
    7: [1222, 1233],
}

EXCLUDED = {5849, 27945, 21015, 23919, 42904, 23918, 23178, 21828, 24551, 21755, 21754}
# Keep index 2 reserved for legacy catalogues.
LICENCES = ("CC-BY-SA", "PUBLIC-DOMAIN", "CC-BY-NC-ND", "CC-BY")


def tags_for(sound_id):
    themes = sum(mask for mask, ids in THEMES.items() if sound_id in ids)
    return themes


def region_for(sound_id):
    return next((region for region, ids in REGIONS.items() if sound_id in ids), 0)


def api(method):
    with urlopen(Request(API + method, headers=HEADERS), timeout=20) as response:
        return json.load(response)


def mp3_prefix(data):
    """Return the bitrates of the first 16 consecutive Layer III frames."""
    start = 0
    if data.startswith(b'ID3') and len(data) >= 10:
        for byte in data[6:10]:
            start = (start << 7) | (byte & 127)
        start += 10 + (10 if data[5] & 16 else 0)
    tables = ((0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0),
              (0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0))
    rates = (44100, 48000, 32000)
    for first in range(start, min(start + 1024, len(data) - 4)):
        offset, bitrates = first, []
        while offset + 4 <= len(data) and len(bitrates) < 16:
            a, b, c, _ = data[offset:offset+4]
            version, rate = (b >> 3) & 3, (c >> 2) & 3
            if a != 255 or b & 0xE6 != 0xE2 or version == 1 or rate == 3:
                break
            mpeg1 = version == 3
            kbps = tables[mpeg1][c >> 4]
            if not kbps:
                break
            hz = rates[rate] >> (0 if mpeg1 else 1 if version == 2 else 2)
            offset += (144000 if mpeg1 else 72000) * kbps // hz + ((c >> 1) & 1)
            bitrates.append(kbps)
        if len(bitrates) == 16:
            return bitrates
    return []


def allowed(sound_id, licence):
    return sound_id not in EXCLUDED and licence in LICENCES and licence != "CC-BY-NC-ND"


def curated(cap):
    ids, paths = set(), set()
    with Path(__file__).with_name("aporee_catalog.csv").open(encoding="ascii", newline="") as src:
        for row in csv.DictReader(src):
            sid = int(row["id"])
            licence = row["licence"]
            names = [row[key] for key in ("path", "title", "place", "artist")]
            lat, lon, rate, seconds = (int(row[key]) for key in ("lat_e4", "lon_e4", "kbps", "seconds"))
            if not (0 < sid <= 0xffffff and sid not in ids and allowed(sid, licence)
                    and names[0] not in paths and names[0].lower().endswith(".mp3")
                    and all(names) and abs(lat) <= 900000 and abs(lon) <= 1800000
                    and 0 < rate <= cap and 0 < seconds < 65535):
                raise ValueError(f"Invalid or duplicate Aporee entry {sid}")
            ids.add(sid)
            paths.add(names[0])
            yield names + [sid | (LICENCES.index(licence) << 24), lat, lon, rate, tags_for(sid), seconds]


def eligible(track, max_kbps):
    url, duration = track.get('mp3', ''), track.get('duration', 0)
    if not url.startswith(AUDIO) or not duration or not allowed(int(track['sndid']), track.get('licence')):
        return False
    try:
        request = Request(url, headers={'Range': 'bytes=0-65535', 'User-Agent': HEADERS['User-Agent']})
        with urlopen(request, timeout=7) as response:
            total = response.headers.get('Content-Range', '').rpartition('/')[2]
            if not total and response.status == 200:
                total = response.headers.get('Content-Length', '')
            if not total.isdecimal() or int(total) * 8 > max_kbps * 1000 * (float(duration) + 2):
                return False
            bitrates = mp3_prefix(response.read(65536))
    except (OSError, ValueError, URLError):
        return False
    return round(sum(bitrates)/len(bitrates)) if bitrates and max(bitrates) <= max_kbps else 0


def c_string(value, limit):
    value = unicodedata.normalize('NFKD', str(value)).encode('ascii', 'ignore').decode()
    return json.dumps(' '.join(value.split())[:limit])


def catalog_fields(track, loc, kbps):
    fields = [c_string(track[k], n) for k, n in
              (('ctitle', 95), ('ltitle', 95), ('artist', 63))]
    fields.insert(0, json.dumps(track["mp3"].removeprefix(AUDIO)))
    sound_id = int(track["sndid"])
    fields.append(str(sound_id | (LICENCES.index(track["licence"]) << 24)))
    fields.extend(str(round(float(loc[key]) * 10000)) for key in ('lat', 'lng'))
    fields.extend((str(kbps), str(tags_for(sound_id)), str(min(65534, int(track["duration"])))))
    return '    {' + ', '.join(fields) + '},'


def candidates_for(locations):
    buckets = defaultdict(list)
    for loc in locations:
        bucket = (float(loc['lat']) // 25, float(loc['lng']) // 35)
        buckets[bucket].append(loc)
    rng = random.Random(971)
    groups = list(buckets.values())
    rng.shuffle(groups)
    for group in groups:
        rng.shuffle(group)
    while groups:
        for group in groups:
            yield group.pop()
        groups = [group for group in groups if group]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--index', type=Path, help='reuse a downloaded getAllLocations response')
    parser.add_argument('--count', type=int, default=100, choices=range(1, 129), metavar='1–128')
    parser.add_argument('--keep', action='store_true', help='retain the entries already in the output')
    parser.add_argument('--curated', action='store_true', help='build offline from aporee_catalog.csv')
    args = parser.parse_args()
    cap = 192
    lines = ['/* SPDX-License-Identifier: MPL-2.0 */',
             '/* Generated by make_aporee_catalog.py from the public Aporee maps API. */',
             f'enum {{ APOREE_CATALOG_MAX_KBPS={cap} }};',
             'static const AporeeCatalogEntry aporee_catalog[] = {']
    entries = []
    if args.curated:
        if args.keep or args.index:
            parser.error("--curated cannot be combined with --keep or --index")
        entries = ["    {" + ", ".join(map(json.dumps, fields)) + "}," for fields in curated(cap)]
        if len(entries) != args.count:
            parser.error(f"Expected {args.count} curated tracks, found {len(entries)}")
    if args.keep:
        strings = {}
        offset = 0
        for line in args.output.read_text(encoding="ascii").splitlines():
            if line.endswith(r' "\0"'):
                name = json.loads(line.strip().removesuffix(r' "\0"'))
                strings[offset] = name
                offset += len(name) + 1
        for line in args.output.read_text(encoding="ascii").splitlines():
            if not line.startswith("    {"):
                continue
            fields = json.loads("[" + line.strip()[1:-2] + "]")
            for field in range(4):
                if isinstance(fields[field], int):
                    fields[field] = strings[fields[field]]
            fields[0] = fields[0].removeprefix(AUDIO)
            if isinstance(fields[4], str):
                licence = LICENCES.index(fields.pop(4))
                fields[4] = int(fields[4]) | (licence << 24)
            sound_id = fields[4] & 0xFFFFFF
            if not allowed(sound_id, LICENCES[(fields[4] >> 24) & 15]):
                continue
            duration = fields[-1] if len(fields) >= 9 else 0
            fields[8:] = (tags_for(sound_id), duration)
            entries.append("    {" + ", ".join(map(json.dumps, fields)) + "},")
            if len(entries) == args.count:
                break
    seen = {AUDIO + json.loads('[' + line.strip()[1:-2] + ']')[0] for line in entries}
    if len(entries) < args.count:
        locations = json.loads(args.index.read_bytes()) if args.index else api('getAllLocations')
        candidates = candidates_for(locations)
        with ThreadPoolExecutor(max_workers=4) as pool:
            for _ in range(24):
                batch = {loc['locid']: loc for loc in (next(candidates) for _ in range(24))}
                playlist = api('getPlaylist?' + urlencode([('locids[]', locid) for locid in batch]))
                selected = [track for track in playlist
                            if track.get('locid') in batch and track.get('mp3') not in seen]
                for track, accepted in zip(selected, pool.map(lambda track: eligible(track, cap), selected)):
                    if accepted and track['mp3'] not in seen:
                        entries.append(catalog_fields(track, batch[track['locid']], accepted))
                        seen.add(track['mp3'])
                        print(f"{len(entries):2} {track['sndid']} {track['ctitle']}", flush=True)
                        if len(entries) == args.count:
                            break
                if len(entries) == args.count:
                    break
                time.sleep(.20)
    if not entries:
        raise SystemExit('Aporee did not return any eligible tracks')
    if len(entries) < args.count:
        print(f'Only {len(entries)} tracks met the limit.', flush=True)
    table = {}
    offset = 0
    packed = []
    for line in entries:
        fields = json.loads("[" + line.strip()[1:-2] + "]")
        for field in range(4):
            name = fields[field]
            if name not in table:
                table[name] = offset
                offset += len(name) + 1
            fields[field] = table[name]
        # Keep the low 24 ID bits and four licence bits. Move region to
        # the spare high nibble so all eight theme bits are independent.
        fields[4] = (fields[4] & 0x0FFFFFFF) | (region_for(fields[4] & 0xFFFFFF) << 28)
        packed.append("    {" + ", ".join(map(json.dumps, fields)) + "},")
    if offset > 65536:
        raise SystemExit("Aporee string table exceeds 16-bit offsets")
    declaration = lines.pop()
    lines.append("static const char aporee_strings[] =")
    lines.extend("    " + json.dumps(name) + r' "\0"' for name in table)
    lines.extend((";", declaration))
    args.output.write_text("\n".join(lines + packed + ["};", ""]), encoding="ascii")


if __name__ == '__main__':
    main()
