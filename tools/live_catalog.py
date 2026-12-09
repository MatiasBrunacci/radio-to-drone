#!/usr/bin/env python3
"""Build or transfer the native LIVE/WORLD station catalog."""
import argparse
from contextlib import closing
import csv
from pathlib import Path
import struct
from time import sleep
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


def read_rows(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file))


def coord(value, limit):
    point = round(float(value) * 100)
    if not -limit <= point <= limit:
        raise ValueError(f"Coordenada fuera de rango: {value}")
    return point


def build_catalog(stations, countries):
    codes = [row["code"] for row in countries]
    if codes[:3] != ["US", "DE", "FR"] or len(set(codes)) != len(codes) or len(codes) > 255:
        raise ValueError("El catálogo debe conservar los índices de USA, Germany y France.")
    table_size = len(stations) * STATION.size + len(countries) * COUNTRY.size
    strings = bytearray()
    offsets = {}

    def text(value):
        if not value or "\0" in value:
            raise ValueError("Texto vacío o con NUL en el catálogo.")
        if value not in offsets:
            offsets[value] = table_size + len(strings)
            strings.extend(value.encode("ascii") + b"\0")
        return offsets[value]

    records = bytearray()
    for row in stations:
        url = urlsplit(row["url"])
        if url.scheme not in ("http", "https") or not url.hostname or url.username or url.password:
            raise ValueError(f"URL inválida para {row['title']}.")
        rate = int(row["kbps"])
        if not 0 < rate <= 192 or len(row["url"]) >= 512 or len(row["title"]) >= 96:
            raise ValueError(f"Emisora fuera de los límites del FM-1: {row['title']}.")
        located = bool(row["lat"] and row["lon"])
        genre = GENRES.index(row["genre"])
        if not genre:
            raise ValueError(f"Falta el género de {row['title']}.")
        records += STATION.pack(text(row["title"]), text(row["url"]),
                                coord(row["lat"], 9000) if located else 0,
                                coord(row["lon"], 18000) if located else 0,
                                genre, codes.index(row["country"]), rate, located)
    for row in countries:
        records += COUNTRY.pack(text(row["name"]), coord(row["lat"], 9000), coord(row["lon"], 18000))
    payload = records + strings
    if not stations or len(payload) > CAPACITY:
        raise ValueError(f"El catálogo usa {len(payload)} bytes de {CAPACITY} disponibles.")
    header = HEADER.pack(MAGIC, 1, zlib.crc32(payload), len(payload), len(stations), len(countries), 0)
    return header.ljust(PAGE, b"\xff") + payload


def upload(link, catalog):
    from fm1_lab import RADIO, request
    from radio_bank import address, nibble

    def send(op, data=(), timeout=2):
        prefix = RADIO + bytes((0x66, USB_CATALOG))
        packet = RADIO + bytes((0x65, USB_CATALOG, op, *data, 0xF7))
        reply = request(link, packet, prefix, timeout)
        if not reply or reply[0]:
            raise OSError(f"El FM-1 rechazó la operación de catálogo {op}.")
        return bytes((a << 4) | b for a, b in zip(reply[1::2], reply[2::2]))

    magic, _, crc, size, stations, countries, _ = HEADER.unpack_from(catalog)
    payload = catalog[PAGE:]
    if magic != MAGIC or len(payload) != size or zlib.crc32(payload) != crc:
        raise ValueError("El catálogo tiene un encabezado o CRC inválido.")
    expected = struct.pack("<HBI", stations, countries, crc)
    if send(0) == expected:
        print("El catálogo ya está cargado y verificado.")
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
                raise OSError(f"Se perdió la conexión en el byte {offset} del catálogo.") from error
            except OSError:
                # A flash write can complete after the USB reply was lost.
                # The device accepts the next offset only if this range was
                # committed, and the final CRC covers every transferred byte.
                pass
        except OSError as error:
            raise OSError(f"El FM-1 rechazó el catálogo en el byte {offset}.") from error
        if not (offset + PAGE) % 4096:
            print(f"Catálogo: {offset+PAGE}/{size} bytes enviados.", flush=True)
    try:
        send(3, nibble(struct.pack("<IHH", crc, stations, countries)))
    except TimeoutError:
        pass
    if send(0) != expected:
        raise OSError("El FM-1 no confirmó el catálogo cargado.")
    print(f"Catálogo verificado: {stations} emisoras nuevas, {countries} países.")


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
    catalog = build_catalog(read_rows(args.stations), read_rows(args.countries))
    if args.action == "build":
        args.output.write_bytes(catalog)
    else:
        from fm1_lab import open_radio
        from windows_midi import WindowsMidi
        with closing(open_radio(WindowsMidi(), args.port)) as link:
            upload(link, catalog)


if __name__ == "__main__":
    main()
