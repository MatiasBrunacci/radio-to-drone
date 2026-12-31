/* SPDX-License-Identifier: MPL-2.0 */
/* The FM-1's LIVE/WORLD station catalog. Same format as firmware/radio/live_catalog.py. */
export const PAGE = 32, CAPACITY = 0xa000 - PAGE, MAGIC = 0x3143564c;
const STATION = 12, COUNTRY = 6;
/* As HOME shows them. The position is the stored value. */
export const GENRES = ['ALL', 'AMBIENT', 'TALK', 'JAZZ', 'CLASSICAL', 'ELECTRO', 'EXTRA', 'ECLECTIC', 'DUB',
  'FOLK', 'SOUL', 'INDIE', 'ROCK', 'LATIN', 'ASIA', 'CHILL', 'EXPERIMENTAL'];

export function crc32(bytes) {
  let crc = ~0;
  for (const byte of bytes) {
    crc ^= byte;
    for (let i = 0; i < 8; i++) crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0);
  }
  return ~crc >>> 0;
}

export function readHeader(bytes) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const head = { magic: view.getUint32(0, true), crc: view.getUint32(8, true), size: view.getUint16(12, true),
    stations: view.getUint16(14, true), countries: view.getUint16(16, true) };
  if (head.magic !== MAGIC || bytes.length !== PAGE + head.size || crc32(bytes.subarray(PAGE)) !== head.crc)
    throw new Error('The station catalog is damaged.');
  return head;
}

export function decode(bytes) {
  const head = readHeader(bytes), data = bytes.subarray(PAGE);
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const text = (at) => String.fromCharCode(...data.subarray(at, data.indexOf(0, at)));
  const stations = [], countries = [];
  let at = 0;
  for (let i = 0; i < head.stations; i++, at += STATION) stations.push({
    title: text(view.getUint16(at, true)), url: text(view.getUint16(at + 2, true)),
    lat: view.getInt16(at + 4, true), lon: view.getInt16(at + 6, true),
    genre: data[at + 8], country: data[at + 9], kbps: data[at + 10], located: data[at + 11] });
  for (let i = 0; i < head.countries; i++, at += COUNTRY) countries.push({
    name: text(view.getUint16(at, true)), lat: view.getInt16(at + 2, true), lon: view.getInt16(at + 4, true) });
  return { stations, countries };
}

/* Returns the bytes even when they do not fit, so the page can show by how much. */
export function encode(stations, countries) {
  const table = stations.length * STATION + countries.length * COUNTRY;
  const offsets = new Map(), strings = [];
  const text = (value) => {
    if (!offsets.has(value)) {
      offsets.set(value, table + strings.length);
      for (let i = 0; i < value.length; i++) strings.push(value.charCodeAt(i));
      strings.push(0);
    }
    return offsets.get(value);
  };
  const records = new DataView(new ArrayBuffer(table));
  let at = 0;
  for (const s of stations) {
    records.setUint16(at, text(s.title), true); records.setUint16(at + 2, text(s.url), true);
    records.setInt16(at + 4, s.lat, true); records.setInt16(at + 6, s.lon, true);
    [s.genre, s.country, s.kbps, s.located].forEach((v, i) => records.setUint8(at + 8 + i, v));
    at += STATION;
  }
  for (const c of countries) {
    records.setUint16(at, text(c.name), true);
    records.setInt16(at + 2, c.lat, true); records.setInt16(at + 4, c.lon, true);
    at += COUNTRY;
  }
  const out = new Uint8Array(PAGE + table + strings.length).fill(0xff, 0, PAGE);
  out.set(new Uint8Array(records.buffer), PAGE);
  out.set(strings, PAGE + table);
  const head = new DataView(out.buffer);
  head.setUint32(0, MAGIC, true); head.setUint32(4, 1, true); head.setUint32(8, crc32(out.subarray(PAGE)), true);
  head.setUint16(12, out.length - PAGE, true); head.setUint16(14, stations.length, true);
  head.setUint16(16, countries.length, true); head.setUint16(18, 0, true);
  return out;
}

const point = (value, limit, name) => {
  const n = Number(value.replace(',', '.'));
  if (!Number.isFinite(n) || Math.abs(n) > limit) throw new Error(`${name} goes from -${limit} to ${limit}.`);
  return Math.round(n * 100);
};

/* Turns what the person typed into a station, or explains what to fix. */
export function station({ title, url, kbps, genre, country, lat = '', lon = '' }) {
  title = title.normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/\s+/g, ' ').trim();
  if (!title) throw new Error('Write a name.');
  if (!/^[\x20-\x7e]+$/.test(title)) throw new Error('The FM-1 can only show plain letters, numbers and signs in the name.');
  if (title.length > 95) throw new Error('Use a name of up to 95 characters.');
  let link;
  try { link = new URL(url.trim()); } catch { throw new Error('Write the full stream address, starting with http:// or https://.'); }
  if (!/^https?:$/.test(link.protocol) || link.username || link.password) throw new Error('The stream address must start with http:// or https://, without a password.');
  if (/\.(m3u8?|pls|xspf|asx)$/i.test(link.pathname)) throw new Error('That is a playlist. Open it and copy the stream address inside.');
  if (/\.(aac|ogg|opus|flac)$/i.test(link.pathname)) throw new Error('The FM-1 plays MP3 streams only.');
  if (link.href.length > 511) throw new Error('That address is too long for the FM-1.');
  kbps = Number(kbps);
  if (!Number.isInteger(kbps) || kbps < 1 || kbps > 192) throw new Error('The FM-1 plays streams of up to 192 kbps.');
  if (country === '') throw new Error('Choose a country.');
  lat = lat.trim(); lon = lon.trim();
  if (!lat !== !lon) throw new Error('Fill in both latitude and longitude, or leave both empty.');
  return { title, url: link.href, kbps, genre: Number(genre), country: Number(country), located: lat ? 1 : 0,
    lat: lat ? point(lat, 90, 'Latitude') : 0, lon: lon ? point(lon, 180, 'Longitude') : 0 };
}
