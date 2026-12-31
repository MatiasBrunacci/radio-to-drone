/* SPDX-License-Identifier: MPL-2.0 */
import { CAPACITY, GENRES, PAGE, decode, encode, readHeader, station } from './catalog.mjs';
import { active, upload } from './usb.mjs';
import { t } from './text.mjs';

const $ = (id) => document.getElementById(id);
const KEY = 'rtd-radios-1', SIZE = 78;      // bytes a station usually takes
const form = $('add'), open = new Audio(), closed = new Audio();
const wave = document.createElement('canvas'), samples = new Float32Array(2048);
let analyser, frame, loudest = 0;
open.crossOrigin = 'anonymous';
wave.className = 'wave';
wave.setAttribute('aria-hidden', 'true');
let official, list, mine = [], removed = new Set(), lastCrc = 0;
let heard = { url: '', state: '' }, tried = '';
let midi, input, port, now, busy = false, wanted = false;

const say = (text, bad = false, values) => { $('status').textContent = t(text, values); $('status').classList.toggle('error', bad); };
const isFm1 = (p) => p.state === 'connected' && /fm.?1|radio to drone/i.test(p.name || '');
const make = (tag, text, cls) => { const e = document.createElement(tag); e.textContent = text; if (cls) e.className = cls; return e; };

function store() {
  try { localStorage.setItem(KEY, JSON.stringify({ mine, removed: [...removed], lastCrc })); } catch { /* private window */ }
}
function recall() {
  try {
    const saved = JSON.parse(localStorage.getItem(KEY)) || {};
    /* Read every saved station again, so an old or edited entry cannot build a broken catalog. */
    mine = (saved.mine || []).map((s) => station({ ...s, kbps: String(s.kbps), lat: s.located ? String(s.lat / 100) : '', lon: s.located ? String(s.lon / 100) : '' }))
      .filter((s) => s.genre > 0 && s.genre < GENRES.length && s.country >= 0 && s.country < list.countries.length);
    removed = new Set(saved.removed || []);
    lastCrc = saved.lastCrc || 0;
  } catch { mine = []; removed = new Set(); }
}

const build = () => encode([...list.stations.filter((s) => !removed.has(s.url)), ...mine], list.countries);

/* One station at a time. A page on https cannot play plain http streams, so it tries the same address on https. */
const plain = (url) => location.protocol === 'https:' && /^http:/i.test(url);
function quiet() {
  for (const player of [open, closed]) { player.pause(); player.removeAttribute('src'); player.load(); }
}
function hush() { heard = { url: '', state: '' }; quiet(); mark(); }
/* The browser lets a page read the sound only if the station's server allows it. Try that first, for the wave. */
function scope() {
  if (!analyser) {
    const context = new AudioContext();
    analyser = context.createAnalyser();
    context.createMediaElementSource(open).connect(analyser).connect(context.destination);
  }
  return analyser.context.resume();
}
async function listen(url) {
  if (heard.url === url && heard.state !== 'failed') { hush(); return; }
  const turn = heard = { url, state: 'loading', wave: false };
  loudest = 0;
  const waiting = () => heard === turn && turn.state === 'loading';
  quiet();
  mark();
  const late = setTimeout(() => { if (waiting()) { turn.state = 'failed'; quiet(); mark(); } }, 15000);
  for (const player of [open, closed]) {
    if (!waiting()) break;
    try {
      if (player === open) await scope();
      if (!waiting()) break;
      player.src = plain(url) ? url.replace(/^http:/i, 'https:') : url;
      await player.play();
      if (waiting()) { turn.state = 'playing'; turn.wave = player === open; }
    } catch { /* try the next player */ }
  }
  clearTimeout(late);
  if (waiting()) turn.state = 'failed';
  if (heard === turn) mark();
}
/* The wave of the station that is playing, like an oscilloscope. It stays flat when the sound cannot be read. */
function draw() {
  cancelAnimationFrame(frame);
  if (!wave.isConnected) return;
  const ratio = devicePixelRatio || 1, width = Math.round(wave.clientWidth * ratio), height = Math.round(wave.clientHeight * ratio);
  if (wave.width !== width || wave.height !== height) { wave.width = width; wave.height = height; }
  const pen = wave.getContext('2d'), middle = height / 2, moving = heard.wave;
  pen.clearRect(0, 0, width, height);
  pen.strokeStyle = getComputedStyle(wave).color;
  pen.lineWidth = 1.5 * ratio;
  pen.lineJoin = 'round';
  pen.beginPath();
  if (moving) {
    analyser.getFloatTimeDomainData(samples);
    /* Measure against the recent peak, so quiet stations show too. */
    loudest = Math.max(.02, loudest * .996, ...samples.map(Math.abs));
    /* Start where the sound crosses zero, so the line does not jump sideways. */
    let start = 0;
    while (start < 1024 && !(samples[start] <= 0 && samples[start + 1] > 0)) start++;
    if (start === 1024) start = 0;
    for (let x = 0; x <= width; x += ratio) {
      const at = x / width, level = samples[start + Math.floor(at * 1023)] / loudest * Math.min(1, at * 8, (1 - at) * 8);
      pen.lineTo(x, middle - level * (middle - ratio));
    }
  } else { pen.moveTo(0, middle); pen.lineTo(width, middle); }
  pen.stroke();
  if (moving) frame = requestAnimationFrame(draw);
}
function mark() {
  let place;
  for (const button of document.querySelectorAll('.play')) {
    const li = button.closest('li'), state = heard.url === button.value ? heard.state : '';
    li.dataset.sound = state && (state === 'playing' && heard.wave ? 'wave' : state);
    if (state === 'playing') place = li;
    button.setAttribute('aria-label', `${t(state === 'loading' || state === 'playing' ? 'Stop' : 'Play')} ${li.querySelector('strong').textContent}`);
    li.querySelector('.heard').textContent = t({ loading: 'Connecting…', playing: heard.wave ? '' : 'Playing here', failed: plain(button.value) ? 'Try it on the FM-1' : 'It does not play here' }[state] || '');
  }
  if (!place) wave.remove(); else if (wave.parentNode !== place) place.append(wave);
  draw();
  const mineNow = tried && heard.url === tried;
  $('listen').textContent = t(mineNow && heard.state !== 'failed' ? 'Stop' : 'Listen here');
  if (tried) $('heard').textContent = !mineNow ? '' : t({ loading: 'Connecting…', playing: 'It plays here. The FM-1 also needs it to be MP3, up to 192 kbps.', failed: plain(tried) ? 'The browser cannot play this http:// address here, but the FM-1 may.' : 'It does not play in this browser. Check the address.' }[heard.state]);
}

function row(s, label, action, off = false) {
  const li = make('li', '', off ? 'off' : '');
  const about = make('div', '');
  about.append(make('strong', s.title), make('span', `${list.countries[s.country].name} · ${GENRES[s.genre]} · ${s.kbps} kbps`), make('span', '', 'heard'));
  const play = make('button', '', 'play');
  play.type = 'button';
  play.value = s.url;
  play.addEventListener('click', () => { tried = ''; listen(s.url); });
  const button = make('button', t(label));
  button.type = 'button';
  button.disabled = busy;
  button.setAttribute('aria-label', `${t(label)} ${s.title}`);
  button.addEventListener('click', action);
  li.append(play, about, button);
  return li;
}
function showList() {
  const words = $('search').value.trim().toLowerCase(), genre = Number($('filter').value);
  const found = list.stations.filter((s) => (!genre || s.genre === genre) &&
    (!words || `${s.title} ${list.countries[s.country].name}`.toLowerCase().includes(words)));
  $('all-list').replaceChildren(...found.map((s) => {
    const off = removed.has(s.url);
    return row(s, off ? 'Put back' : 'Take out', () => { if (off) removed.delete(s.url); else removed.add(s.url); changed(); }, off);
  }));
  if (heard.url && !tried && ![...document.querySelectorAll('.play')].some((button) => button.value === heard.url)) hush();
  mark();
  $('shown').textContent = !found.length ? t('No station matches.')
    : t(removed.size ? '{n} shown, {out} taken out in total' : '{n} shown', { n: found.length, out: removed.size });
}
function show() {
  const bytes = build(), used = bytes.length - PAGE, free = CAPACITY - used, head = readHeader(bytes);
  $('count').textContent = t('{n} stations', { n: head.stations });
  const room = Math.floor(Math.abs(free) / SIZE);
  $('free').textContent = t(free < 0 ? 'Too many' : room ? 'Room for about {n} more' : 'Full', { n: room });
  $('free').classList.toggle('error', free < 0);
  $('space').value = Math.min(1, used / CAPACITY);
  $('connect').textContent = t(wanted ? 'Disconnect' : 'Connect');
  $('connect').classList.toggle('primary', !now);
  $('connect').disabled = busy;
  $('load').disabled = busy || !now || free < 0 || !head.stations || now.crc === head.crc;
  $('load').classList.toggle('primary', !!now);
  $('official').disabled = busy || !now || now.crc === readHeader(official).crc;
  $('mine').hidden = !mine.length;
  $('mine-list').replaceChildren(...mine.map((s, i) => row(s, 'Remove', () => { mine.splice(i, 1); changed(); })));
  showList();
  if (free < 0) say('The list does not fit. Take out about {n}.', true, { n: room + 1 });
  else if (now && !busy) {
    if (now.crc === head.crc) say(mine.length || removed.size ? 'Your list is on the FM-1.' : 'Connected. The FM-1 has the official stations.');
    else if (now.crc === readHeader(official).crc) say('Connected. The FM-1 has the official stations. Load your list to change them.');
    else if (now.crc === lastCrc) say('Connected. Your list has changes to load.');
    else if (now.stations) say('Connected. The FM-1 has another list, with {n} stations. This page cannot read it, and loading replaces it.', false, { n: now.stations });
    else say('Connected. The FM-1 has only its five built-in stations.');
  }
}
/* Keep the reader's place: the lists are drawn again after every change. */
function changed() { const y = scrollY; store(); show(); scrollTo({ top: y, behavior: 'instant' }); }

function lost() {
  if (input) input.onmidimessage = null;
  input = port = now = null;
  if (wanted) say('Waiting for the FM-1. Connect it with a USB data cable.');
  show();
}
async function attach() {
  if (!wanted || !midi || input) return;
  const nextIn = [...midi.inputs.values()].find(isFm1), nextOut = [...midi.outputs.values()].find(isFm1);
  if (!nextIn || !nextOut) { lost(); return; }
  input = nextIn;
  say('Connecting…');
  try { await Promise.all([nextIn.open(), nextOut.open()]); } catch {
    lost();
    say('Another program is using the FM-1. Close it and connect again.', true);
    return;
  }
  port = { send: (m) => nextOut.send(m), receive: null };
  const mine = port;
  nextIn.onmidimessage = (event) => mine.receive?.(event.data);
  try { now = await active(port); show(); } catch {
    if (port === mine) say('No answer. This needs Radio To Drone running on the FM-1.', true);
  }
}
async function connect() {
  if (!navigator.requestMIDIAccess) { say('Use Chrome or Edge on a computer.', true); return; }
  wanted = true;
  show();
  try { midi ??= await navigator.requestMIDIAccess({ sysex: true }); } catch {
    wanted = false;
    show();
    say('Allow MIDI for this page and connect again.', true);
    return;
  }
  midi.onstatechange = () => {
    if (input && (input.state === 'disconnected' || ![...midi.outputs.values()].some(isFm1))) lost();
    attach();
  };
  attach();
}
function disconnect() {
  wanted = false;
  const old = input;
  lost();
  old?.close().catch(() => {});
  say('Disconnected.');
}

function sure(title, text, yes, values) {
  $('confirm-title').textContent = t(title);
  $('confirm-text').textContent = t(text, values);
  $('confirm-yes').textContent = t(yes);
  const box = $('confirm');
  box.returnValue = 'no';
  box.showModal();
  return new Promise((done) => box.addEventListener('close', () => done(box.returnValue === 'yes'), { once: true }));
}
async function load(bytes, done) {
  busy = true;
  show();
  $('progress').hidden = false;
  $('progress').value = 0;
  say('Loading. Keep the FM-1 connected.');
  let error;
  try {
    await upload(port, bytes, (part) => { $('progress').value = part; });
    lastCrc = readHeader(bytes).crc;
    store();
  } catch (e) { error = e; }
  busy = false;
  $('progress').hidden = true;
  try { if (port) now = await active(port); } catch { now = null; }
  show();
  if (error) say(error.message, true); else say(done);
}

$('connect').addEventListener('click', () => (wanted ? disconnect() : connect()));
$('load').addEventListener('click', async () => {
  const bytes = build();
  if (await sure('Load this list?', 'The FM-1 will have these {n} stations instead of the ones it has now. Favorites, takes and your scene stay. It takes under a minute.', 'Load', { n: readHeader(bytes).stations })) load(bytes, 'Done. Your stations are in LIVE RADIOS and WORLD.');
});
$('official').addEventListener('click', async () => {
  if (await sure('Restore the official stations?', 'The FM-1 will go back to the official list. The stations you added stay on this page, so you can load them again.', 'Restore')) load(official, 'Done. The FM-1 has the official stations.');
});
form.addEventListener('submit', (event) => {
  event.preventDefault();
  try {
    const s = station(Object.fromEntries(new FormData(form)));
    if (mine.some((m) => m.url === s.url)) throw new Error('You already added that address.');
    const twin = list.stations.find((m) => m.url === s.url);
    if (twin) throw new Error(t('That address is already in the official stations, as {name}.', { name: twin.title }));
    mine.push(s);
    $('error').textContent = '';
    tried = '';
    hush();
    $('heard').textContent = t('Added {name}. Load the list to send it to the FM-1.', { name: s.title });
    const { country, genre, kbps } = form.elements, keep = [country.value, genre.value, kbps.value];
    form.reset();
    [country.value, genre.value, kbps.value] = keep;
    changed();
  } catch (error) { $('error').textContent = t(error.message); $('heard').textContent = ''; }
});
$('listen').addEventListener('click', () => {
  $('error').textContent = '';
  tried = form.elements.url.value.trim();
  if (tried) listen(tried);
  else $('heard').textContent = t('It does not play in this browser. Check the address.');
});
for (const player of [open, closed]) {
  player.addEventListener('error', () => { if (heard.state === 'playing' && player.hasAttribute('src')) { heard.state = 'failed'; mark(); } });
  player.addEventListener('ended', hush);
}
addEventListener('resize', draw);
$('search').addEventListener('input', showList);
$('filter').addEventListener('change', showList);
addEventListener('beforeunload', (event) => { if (busy) event.preventDefault(); });

try {
  const reply = await fetch('../emulator/stations.bin');
  if (!reply.ok) throw new Error();
  official = new Uint8Array(await reply.arrayBuffer());
  list = decode(official);
  const names = list.countries.map((c, i) => [c.name, i]).sort((a, b) => a[0].localeCompare(b[0]));
  form.elements.country.append(new Option(t('Choose'), ''), ...names.map(([name, i]) => new Option(name, i)));
  form.elements.genre.append(...GENRES.slice(1).map((g, i) => new Option(g, i + 1)));
  $('filter').append(...GENRES.map((g, i) => new Option(g, i)));
  recall();
  show();
  navigator.permissions?.query({ name: 'midi', sysex: true }).then((p) => { if (p.state === 'granted') connect(); }).catch(() => {});
} catch { say('Could not open the official stations. Reload the page.', true); $('connect').disabled = true; }
