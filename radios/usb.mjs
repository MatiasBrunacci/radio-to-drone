/* SPDX-License-Identifier: MPL-2.0 */
/* Sends a station catalog to the FM-1 over USB MIDI. Same protocol as firmware/radio/live_catalog.py.
 * `port` needs send(bytes) and calls port.receive(bytes) for each message. */
import { PAGE, readHeader } from './catalog.mjs';

const HEAD = [0xf0, 0x7d, 0x57], OP = 61;
const address = (n) => [n & 127, n >> 7 & 127, n >> 14 & 127];
const nibbles = (bytes) => [...bytes].flatMap((b) => [b >> 4, b & 15]);
const wait = (ms) => new Promise((done) => setTimeout(done, ms));
class Silence extends Error {}
class Refused extends Error {}

function ask(port, op, data = [], timeout = 2000) {
  return new Promise((done, fail) => {
    const timer = setTimeout(() => { port.receive = null; fail(new Silence('The FM-1 did not answer.')); }, timeout);
    port.receive = (m) => {
      if (m[0] !== HEAD[0] || m[1] !== HEAD[1] || m[2] !== HEAD[2] || m[3] !== 0x66 || m[4] !== OP) return;
      clearTimeout(timer);
      port.receive = null;
      if (m[5]) { fail(new Refused('The FM-1 refused.')); return; }
      const out = [];
      for (let i = 6; i + 1 < m.length - 1; i += 2) out.push(m[i] << 4 | m[i + 1]);
      done(new Uint8Array(out));
    };
    try { port.send([...HEAD, 0x65, OP, op, ...data, 0xf7]); }
    catch (error) { clearTimeout(timer); port.receive = null; fail(error); }
  });
}

/* What the FM-1 has now. It can report the size and checksum, not the list itself. */
export async function active(port) {
  const reply = await ask(port, 0);
  if (reply.length !== 7) throw new Error('This needs Radio To Drone running on the FM-1.');
  const view = new DataView(reply.buffer);
  return { stations: view.getUint16(0, true), countries: reply[2], crc: view.getUint32(3, true) };
}

export async function upload(port, bytes, progress = () => {}) {
  const head = readHeader(bytes), data = bytes.subarray(PAGE);
  const same = (now) => now.crc === head.crc && now.stations === head.stations && now.countries === head.countries;
  if (same(await active(port))) return;
  try { await ask(port, 1, address(data.length), 10000); } catch (error) {
    if (error instanceof Refused) throw new Error('The FM-1 is busy. Stop the radio, every track and the sequencers, then try again.');
    throw error;
  }
  for (let at = 0; at < data.length; at += PAGE) {
    const block = [...address(at), ...nibbles(data.subarray(at, at + PAGE))];
    try { await ask(port, 2, block); } catch (error) {
      if (!(error instanceof Silence)) throw new Error('The FM-1 stopped the load. The previous stations are still there.');
      /* The block can be stored even if its answer was lost. Then the FM-1 refuses it the second
       * time and accepts the next one. The final checksum covers everything. */
      try { await ask(port, 2, block); } catch (again) {
        if (!(again instanceof Refused)) throw new Error('Lost the connection. The previous stations are still there.');
      }
    }
    progress(Math.min(1, (at + PAGE) / data.length));
    if (at % 1024 === 0) await wait(0);
  }
  const end = new Uint8Array(8), view = new DataView(end.buffer);
  view.setUint32(0, head.crc, true); view.setUint16(4, head.stations, true); view.setUint16(6, head.countries, true);
  try { await ask(port, 3, nibbles(end)); } catch (error) { if (!(error instanceof Silence)) throw new Error('The FM-1 did not accept the list. The previous stations are still there.'); }
  if (!same(await active(port))) throw new Error('The FM-1 did not confirm the new list. Load it again.');
}
