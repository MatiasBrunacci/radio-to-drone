#!/usr/bin/env python3
"""Build the LIVE/WORLD station catalog, or upload it to an FM-1 over USB (Windows)."""
import argparse
from contextlib import closing
import csv
from pathlib import Path
import struct
import sys
from time import monotonic, sleep
from urllib.parse import urlsplit
import zlib

ROOT = Path(__file__).parent
GENRES = ("ALL", "AMBIENT", "TALK", "JAZZ", "CLASSICAL", "ELECTRO", "WORLD",
          "ECLECTIC", "DUB", "FOLK", "SOUL", "INDIE", "ROCK", "LATIN", "ASIA", "CHILL",
          "EXPERIMENTAL")
MAGIC = 0x3143564C
PAGE = 32
CAPACITY = 0xA000 - PAGE
HEADER = struct.Struct("<III4H")
STATION = struct.Struct("<HHhhBBBB")
COUNTRY = struct.Struct("<Hhh")
USB_CATALOG = 61
RADIO = b"\xf0\x7d\x57"
COLUMNS = {"live_catalog": ("genre", "title", "country", "kbps", "url", "lat", "lon"),
           "live_countries": ("code", "name", "lat", "lon")}


def read_rows(path, columns):
    with path.open(encoding="utf-8-sig", newline="") as file:
        reader = csv.DictReader(file)
        if not set(columns) <= set(reader.fieldnames or ()):
            raise ValueError(f"{path.name} needs these columns, separated by commas: {','.join(columns)}")
        rows = []
        for row in reader:
            if None in row or None in row.values():
                raise ValueError(f"{path.name}, line {reader.line_num}: wrong number of columns.")
            rows.append(row)
        return rows


def coord(value, limit):
    point = round(float(value) * 100)
    if not -limit <= point <= limit:
        raise ValueError(f"Coordinate out of range: {value}")
    return point


def build_catalog(stations, countries):
    codes = [row["code"] for row in countries]
    if codes[:3] != ["US", "DE", "FR"] or len(set(codes)) != len(codes) or len(codes) > 255:
        raise ValueError("Keep US, DE and FR as the first three countries, without repeated codes.")
    table_size = len(stations) * STATION.size + len(countries) * COUNTRY.size
    strings = bytearray()
    offsets = {}

    def text(value):
        if not value or "\0" in value:
            raise ValueError("The catalog has an empty title, name or URL.")
        if not value.isascii():
            raise ValueError(f"Use plain ASCII, without accents: {value}")
        if value not in offsets:
            offsets[value] = table_size + len(strings)
            strings.extend(value.encode("ascii") + b"\0")
        return offsets[value]

    records = bytearray()
    for row in stations:
        url = urlsplit(row["url"])
        if url.scheme not in ("http", "https") or not url.hostname or url.username or url.password:
            raise ValueError(f"Invalid URL for {row['title']}. Use http:// or https://.")
        rate = int(row["kbps"]) if row["kbps"].isdecimal() else 0
        if not 0 < rate <= 192 or len(row["url"]) >= 512 or len(row["title"]) >= 96:
            raise ValueError(f"{row['title']} is outside the FM-1 limits: 1 to 192 kbps, "
                             "URL under 512 characters, title under 96.")
        located = bool(row["lat"] and row["lon"])
        if row["genre"] not in GENRES[1:]:
            raise ValueError(f"Unknown genre for {row['title']}. Use one of: {', '.join(GENRES[1:])}.")
        genre = GENRES.index(row["genre"])
        if row["country"] not in codes:
            raise ValueError(f"Unknown country code for {row['title']}: {row['country']}. See live_countries.csv.")
        records += STATION.pack(text(row["title"]), text(row["url"]),
                                coord(row["lat"], 9000) if located else 0,
                                coord(row["lon"], 18000) if located else 0,
                                genre, codes.index(row["country"]), rate, located)
    for row in countries:
        records += COUNTRY.pack(text(row["name"]), coord(row["lat"], 9000), coord(row["lon"], 18000))
    payload = records + strings
    if not stations or len(payload) > CAPACITY:
        raise ValueError(f"The catalog uses {len(payload)} of {CAPACITY} bytes. It needs at least one station and must fit.")
    header = HEADER.pack(MAGIC, 1, zlib.crc32(payload), len(payload), len(stations), len(countries), 0)
    return header.ljust(PAGE, b"\xff") + payload


def address(value):
    return [value & 127, value >> 7 & 127, value >> 14 & 127]


def nibble(data):
    return [n for byte in data for n in (byte >> 4, byte & 15)]


def request(link, packet, prefix, timeout):
    link.drain()
    if not link.send(packet):
        raise OSError("Could not send the USB MIDI message.")
    deadline = monotonic() + timeout
    while (remaining := deadline - monotonic()) > 0:
        reply = link.read(remaining)
        if reply and reply.startswith(prefix) and reply.endswith(b"\xf7"):
            return reply[len(prefix):-1]
    raise TimeoutError("The FM-1 did not answer.")


def open_radio(port):
    if sys.platform != "win32":
        raise OSError("Upload works on Windows only.")
    from windows_midi import WindowsMidi
    midi = WindowsMidi()
    inputs = [n for n in midi.input_names() if port.lower() in n.lower()]
    outputs = [n for n in midi.output_names() if port.lower() in n.lower()]
    if len(inputs) != 1 or len(outputs) != 1:
        raise OSError(f"Expected one FM-1 named {port}. Found {len(inputs)} MIDI inputs and "
                      f"{len(outputs)} outputs. Connect it by USB and close other programs that use it.")
    return midi.open(inputs[0], outputs[0])


def upload(link, catalog):
    def send(op, data=(), timeout=2):
        prefix = RADIO + bytes((0x66, USB_CATALOG))
        packet = RADIO + bytes((0x65, USB_CATALOG, op, *data, 0xF7))
        reply = request(link, packet, prefix, timeout)
        if not reply or reply[0]:
            raise OSError("The FM-1 rejected the catalog. Stop the radio, every track and the sequencers, then try again.")
        return bytes((a << 4) | b for a, b in zip(reply[1::2], reply[2::2]))

    magic, _, crc, size, stations, countries, _ = HEADER.unpack_from(catalog)
    payload = catalog[PAGE:]
    if magic != MAGIC or len(payload) != size or zlib.crc32(payload) != crc:
        raise ValueError("The catalog has an invalid header or CRC.")
    expected = struct.pack("<HBI", stations, countries, crc)
    if send(0) == expected:
        print("This catalog is already on the FM-1.")
        return
    send(1, address(size), timeout=10)
    for offset in range(0, size, PAGE):
        data = (*address(offset), *nibble(payload[offset:offset+PAGE]))
        sleep(.012)
        try:
            send(2, data)
        except TimeoutError:
            try:
                send(2, data)
            except TimeoutError as error:
                raise OSError(f"Lost the connection at byte {offset}. The previous catalog is still active.") from error
            except OSError:
                # A flash write can complete after the USB reply was lost.
                # The device accepts the next offset only if this range was
                # committed, and the final CRC covers every transferred byte.
                pass
        except OSError as error:
            raise OSError(f"The FM-1 rejected the catalog at byte {offset}. The previous catalog is still active.") from error
        if not (offset + PAGE) % 4096:
            print(f"Sent {offset+PAGE} of {size} bytes.", flush=True)
    try:
        send(3, nibble(struct.pack("<IHH", crc, stations, countries)))
    except TimeoutError:
        pass
    if send(0) != expected:
        raise OSError("The FM-1 did not confirm the new catalog.")
    print(f"Done. The FM-1 now has {stations} catalog stations in {countries} countries.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stations", type=Path, default=ROOT / "live_catalog.csv")
    parser.add_argument("--countries", type=Path, default=ROOT / "live_countries.csv")
    commands = parser.add_subparsers(dest="action", required=True)
    pack = commands.add_parser("build")
    pack.add_argument("output", type=Path)
    install = commands.add_parser("upload")
    install.add_argument("--port", default="FM-1 Radio")
    args = parser.parse_args()
    catalog = build_catalog(read_rows(args.stations, COLUMNS["live_catalog"]),
                            read_rows(args.countries, COLUMNS["live_countries"]))
    print(f"{HEADER.unpack_from(catalog)[4]} stations, {CAPACITY + PAGE - len(catalog)} bytes free.", flush=True)
    if args.action == "build":
        args.output.write_bytes(catalog)
    else:
        with closing(open_radio(args.port)) as link:
            upload(link, catalog)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(f"Error: {error}")
