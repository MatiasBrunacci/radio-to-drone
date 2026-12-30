/* SPDX-License-Identifier: MPL-2.0 */
/* Decoder for the USB screen mirror. Based on FM1 Field's mirror (docs/mirror/pixels.mjs), by its authors.
 * Radio To Drone adds the compact message 0x55. A message is checked whole before it touches the screen. */
export const SIZE = 240;

const slot = (color) => (Math.imul(color, 40503) >>> 10) & 63;

function unpack(raw) {
  if (raw.length < 4 || raw[0] !== 0xf0 || raw[raw.length - 1] !== 0xf7) return null;
  const bytes = new Uint8Array(Math.floor(((raw.length - 2) * 7) / 8));
  let acc = 0, bits = 0, n = 0;
  for (let i = 1; i < raw.length - 1; i++) {
    if (raw[i] > 127) return null;
    acc |= raw[i] << bits;
    bits += 7;
    if (bits >= 8) { bytes[n++] = acc & 255; acc >>>= 8; bits -= 8; }
  }
  if (n < 7 || bytes[0] !== 0 || bytes[1] !== 0x59) return null;
  const length = bytes[3] + bytes[4] * 256 + bytes[5] * 65536;
  if (length + 7 !== n) return null;
  let sum = bytes[n - 1];
  for (let i = 6; i < n - 1; i++) sum += bytes[i];
  return (sum & 255) === 255 ? { type: bytes[2], body: bytes.subarray(6, n - 1) } : null;
}

function plainRuns(body, pixels) {
  let at = 5, out = 0;
  while (at < body.length) {
    const op = body[at++], run = (op & 63) + 1;
    if (op < 0xc0 || at + 2 > body.length || out + run > pixels.length) return false;
    pixels.fill(body[at] * 256 + body[at + 1], out, out + run);
    at += 2;
    out += run;
  }
  return out === pixels.length;
}

function compactRuns(body, pixels, width) {
  const cache = new Uint16Array(64);
  let at = 5, out = 0, color = 0;
  while (at < body.length) {
    const op = body[at++];
    let run = 1;
    if (op < 0x80) run = op + 1;                       // the same colour again
    else if (op < 0xc0) color = cache[op & 63];        // a recent colour
    else if (op < 0xe0) {                              // the row above
      const n = op & 31;
      run = n < 24 ? n + 1 : 30 * (n - 23);
      if (out < width || run > width || out + run > pixels.length) return false;
      pixels.copyWithin(out, out - width, out - width + run);
      out += run;
      continue;
    } else {                                           // a new colour
      if (at + 2 > body.length) return false;
      run = (op & 31) + 1;
      color = body[at] * 256 + body[at + 1];
      at += 2;
      cache[slot(color)] = color;
    }
    if (out + run > pixels.length) return false;
    pixels.fill(color, out, out + run);
    out += run;
  }
  return out === pixels.length;
}

export function decodeFrame(raw) {
  const message = unpack(raw);
  if (!message) return null;
  const { type, body } = message;
  if (type === 0x50) return body.length === 5 ? { hello: true, on: body[1] !== 0, error: body[4] } : null;
  if ((type !== 0x51 && type !== 0x52 && type !== 0x55) || body.length < 6) return null;
  const [x, y, w, h] = body;
  if (!w || !h || x + w > SIZE || y + h > SIZE) return null;
  const pixels = new Uint16Array(w * h);
  if (type === 0x52) {
    if (body.length !== 7) return null;
    pixels.fill(body[5] * 256 + body[6]);
  } else if (!(type === 0x55 ? compactRuns(body, pixels, w) : plainRuns(body, pixels))) return null;
  return { type, x, y, w, h, pixels };
}

export function applyFrame(screen, { x, y, w, h, pixels }) {
  for (let row = 0; row < h; row++) screen.set(pixels.subarray(row * w, (row + 1) * w), (y + row) * SIZE + x);
}
