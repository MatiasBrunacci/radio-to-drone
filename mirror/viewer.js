/* SPDX-License-Identifier: MPL-2.0 */
/* The FM-1's screen over USB MIDI. Based on FM1 Field's mirror (docs/mirror/viewer.js), by its authors. */
import { SIZE, decodeFrame, applyFrame } from './pixels.mjs';

const STOP = 0, KEEP = 1, START = 4;     // 4 asks for compact messages; older firmware answers it like a plain start
const $ = (id) => document.getElementById(id);
const canvas = $('screen');
const ctx = canvas.getContext('2d');
const image = ctx.createImageData(SIZE, SIZE);
const rgba = new Uint32Array(image.data.buffer);
const pixels = new Uint16Array(SIZE * SIZE);
let midi, input, output, wanted = false, live = false, painting = false, slow = false;
let sentAt = 0, heardAt = 0;

const say = (text) => { if ($('status').textContent !== text) $('status').textContent = text; };
const isFm1 = (port) => port.state === 'connected' && /fm.?1|radio to drone/i.test(port.name || '');

function paint() {
  painting = false;
  for (let i = 0; i < pixels.length; i++) {
    const c = pixels[i], r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    rgba[i] = (0xff000000 | ((b << 3 | b >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (r << 3 | r >> 2)) >>> 0;
  }
  ctx.putImageData(image, 0, 0);
}
function schedule() { if (!painting) { painting = true; requestAnimationFrame(paint); } }

function send(op) {
  sentAt = performance.now();
  try { output?.send([0xf0, 0x7d, 0x57, 0x60, op, 0xf7]); } catch { lost(); }
}
/* The FM-1 stops after 6 s without a message. A hidden tab can miss that, so then it starts again. */
function keep() {
  const now = performance.now();
  if (!input) return;
  if (now - sentAt > 5000 || now - heardAt > 5000) start();
  else if (now - sentAt > 1800) send(KEEP);
}
function start() { slow = false; send(STOP); send(START); }

function show() {
  $('connect').textContent = wanted ? 'Disconnect' : 'Connect';
  $('connect').classList.toggle('primary', !wanted);
  $('save').disabled = !live;
  document.body.classList.toggle('live', live);
}
function receive(event) {
  const frame = decodeFrame(event.data);
  if (!frame) return;
  heardAt = performance.now();
  if (frame.hello) {
    if (frame.on && !live) { live = true; say('Live.'); show(); }
    if (frame.error) say('The FM-1 cannot send its screen right now. Restart it and try again.');
  } else {
    if (frame.type === 0x51 && !slow) { slow = true; say('Live. This firmware sends the screen slowly. Radio To Drone 1.4.1 or later is faster.'); }
    applyFrame(pixels, frame);
    schedule();
  }
  if (performance.now() - sentAt > 1800) keep();
}

function lost() {
  if (input) input.onmidimessage = null;
  input = output = null;
  live = false;
  if (wanted) say('Waiting for the FM-1. Connect it with a USB data cable.');
  show();
}
async function attach() {
  if (!wanted || !midi || input) return;
  const nextIn = [...midi.inputs.values()].find(isFm1), nextOut = [...midi.outputs.values()].find(isFm1);
  if (!nextIn || !nextOut) { lost(); return; }
  input = nextIn;
  output = nextOut;
  say('Connecting…');
  try { await Promise.all([input.open(), output.open()]); } catch {
    lost();
    say('Another program is using the FM-1. Close it and connect again.');
    return;
  }
  if (!wanted) return;
  heardAt = performance.now();
  input.onmidimessage = receive;
  start();
  setTimeout(() => { if (wanted && input && !live) say('No answer. This needs Radio To Drone running on the FM-1.'); }, 3000);
}
async function connect() {
  if (!navigator.requestMIDIAccess) { say('Use Chrome or Edge on a computer.'); return; }
  wanted = true;
  show();
  try {
    midi ??= await navigator.requestMIDIAccess({ sysex: true });
  } catch {
    wanted = false;
    show();
    say('Allow MIDI for this page and connect again.');
    return;
  }
  midi.onstatechange = () => {
    if (input && (input.state === 'disconnected' || output.state === 'disconnected')) lost();
    attach();
  };
  attach();
}
function disconnect() {
  send(STOP);
  wanted = false;
  const ports = [input, output];
  lost();
  ports.forEach((port) => port?.close().catch(() => {}));
  say('Disconnected.');
}

$('connect').addEventListener('click', () => (wanted ? disconnect() : connect()));
$('full').addEventListener('click', () => {
  if (document.fullscreenElement) document.exitFullscreen();
  else $('display').requestFullscreen().catch(() => say('This browser did not allow full screen.'));
});
$('save').addEventListener('click', () => {
  paint();
  canvas.toBlob((blob) => {
    const link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = `fm-1-${new Date().toISOString().slice(0, 19).replaceAll(':', '-')}.png`;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
  });
});
setInterval(keep, 1000);
document.addEventListener('visibilitychange', () => { if (!document.hidden && input) start(); });
addEventListener('pagehide', () => { if (input) send(STOP); });
navigator.permissions?.query({ name: 'midi', sysex: true })
  .then((permission) => { if (permission.state === 'granted') connect(); }).catch(() => {});
paint();
