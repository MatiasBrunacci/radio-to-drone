"""Adapt the vendored fm1-base emulator shell for this local site."""
import re

def replace(source, old, new):
    if old not in source:
        raise ValueError(f"Upstream emulator integration point missing: {old}")
    return source.replace(old, new, 1)

def integrate_page(page, version):
    page = page.replace("{{NAME}}", "Radio To Drone").replace("{{ID}}", "radio-to-drone")
    page = re.sub(r'^<link rel="(?:preconnect|stylesheet)" href="https://fonts[^\n]*\n', "", page, flags=re.M)
    page = replace(page, "</head>", '<link rel="stylesheet" href="emulator.css">\n</head>')
    page = replace(page, "<header>\n  <h1>Radio To Drone</h1>\n</header>", """<header class="emulator-header">
  <h1>Radio To Drone · Emulator</h1>
  <a href="../#emulator">Product page</a>
</header>""")
    page = replace(page, "<script>\n\"use strict\";", """<script>
"use strict";
if (new URLSearchParams(location.search).has("embedded")) {
  document.documentElement.dataset.embedded = "";
}
if (location.protocol === "file:") {
  document.getElementById("go").disabled = true;
  document.getElementById("status").textContent = "Open the emulator through the local HTTP server. Run python3 site/serve.py.";
}""")
    page = replace(page, '<button id="mute"', '<button id="demo-radio" type="button" disabled>Demo radio</button>\n  <button id="mute"')
    page = replace(page, 'Factory reset</button>', 'Reset emulator</button>')
    page = replace(page, '</div>\n\n<details class="speak"', f'''</div>
<p class="emulator-usage">Firmware {version}. Click OCT− or OCT+ to hold it, and click again to release. Shift-click or right-click to hold other buttons. Drag or scroll to turn a knob. Choose SAVE → LOAD SCENE. The local demo starts playing in MIX. If the example opens in EUCLID, press PLAY. Demo radio also works offline. LIVE and SOUNDSCAPES use the local MP3 relay. USB audio capture requires the hardware.</p>

<details class="speak"''')
    page = replace(page, '    const [wasm] = await Promise.all', '    const [wasm, catalog, demo] = await Promise.all')
    page = replace(page, 'r.arrayBuffer(); }),\n                                      ac.audioWorklet', '''r.arrayBuffer(); }),
                                      fetch("stations.bin").then((r) => {
                                        if (!r.ok) throw new Error("Could not load station catalog");
                                        return r.arrayBuffer();
                                      }),
                                      fetch("demo-scene.bin").then((r) =>
                                        r.ok && r.headers.get("content-type") === "application/octet-stream"
                                          ? r.arrayBuffer() : null
                                      ).catch(() => null),
                                      ac.audioWorklet''')
    page = replace(page, 'ac.audioWorklet.addModule("app_worklet.js").catch(() => {})', 'ac.audioWorklet.addModule("app_worklet.js")')
    page = replace(page, '    <label><input type="radio" name="speak" value="voice"> Built-in voice</label>\n', '')
    page = replace(page, '["sr", "voice", "off"].includes(prefs.speak)', '["sr", "off"].includes(prefs.speak)')
    page = replace(page, 'import("./reader/words.js").then((m) => { spoken = m.spoken; return m; }).catch(() => null)', 'Promise.resolve(null)')
    page = replace(page, '  try {\n    const ac = new AudioContext', '  let ac;\n  try {\n    ac = new AudioContext')
    page = replace(page, '  } catch (err) {\n    node = null;', '  } catch (err) {\n    await ac?.close().catch(() => {});\n    node = null;')
    page = replace(page, 'const ready = new Promise((res) => {', '''const ready = new Promise((res, reject) => {
      node.addEventListener("processorerror", () => reject(new Error("Audio engine failed to start")), { once: true });''')
    page = replace(page, 'if (m.type === "ready") res();', 'if (m.type === "ready") res();\n        else if (m.type === "error") { showAlert(m.message); reject(new Error(m.message)); }')
    page = replace(page, 'await import("./app.js").catch(() => null)', 'await import("./app.js")')
    page = replace(page, 'store: loadStore(), master }, [wasm]',
                   'store: loadStore(), catalog, demo, master }, demo ? [wasm, catalog, demo] : [wasm, catalog]')
    page = replace(page, '    btnHeldBy.set("p" + e.pointerId, b.bit);\n    syncButtons();',
                   '    holdDown("p" + e.pointerId, "btn", b.bit);')
    page = replace(page, 'if (e.shiftKey || e.button === 2) { latched ^= 1 << b.bit;',
                   'if (e.shiftKey || e.button === 2 || (e.button === 0 && isOctaveButton(b.bit))) { latched ^= 1 << b.bit;')
    page = replace(page, 'function syncButtons() {', '''function isOctaveButton(bit) {
  return bit === BTN["OCT-"] || bit === BTN["OCT+"];
}
function syncButtons() {''')
    page = replace(page, '    if (kind === "btn" && latched & (1 << c.bit))',
                   '    if (kind === "btn" && isOctaveButton(c.bit)) { latched ^= 1 << c.bit; syncButtons(); return; }\n'
                   '    if (kind === "btn" && latched & (1 << c.bit))')
    page = replace(page, '    keyHeldBy.set("p" + e.pointerId, i);\n    syncKeys();',
                   '    holdDown("p" + e.pointerId, "key", i);')
    page = replace(page, '  if (btnHeldBy.delete(id)) syncButtons();\n  if (keyHeldBy.delete(id)) syncKeys();',
                   '  letGo(id);')
    page = replace(page, 'ctx.imageSmoothingEnabled = false;', 'ctx.imageSmoothingEnabled = true;')
    return page

def integrate_worklet(worklet):
    worklet = replace(worklet, 'this.port.onmessage = (e) => this.onMessage(e.data);', '''this.port.onmessage = (e) => {
      this.onMessage(e.data).catch((error) => {
        this.port.postMessage({ type: "error", message: error.message || String(error) });
      });
    };''')
    worklet = replace(worklet, '      const max = this.ex.web_store_max();', '''      const flash = new Uint8Array(this.mem.buffer, this.ex.web_flash(), this.ex.web_flash_size());
      if (m.store?.flash?.byteLength === flash.length) {
        flash.set(new Uint8Array(m.store.flash));
      } else {
        const catalog = new Uint8Array(m.catalog);
        if (catalog.length > 40960) throw new Error("Station catalog exceeds its flash bank");
        new Uint8Array(this.mem.buffer, this.ex.web_catalog_buffer(), catalog.length).set(catalog);
        this.ex.web_load_catalog(catalog.length);
      }
      const max = this.ex.web_store_max();''')
    worklet = replace(worklet, '      for (const [obj, bytes] of Object.entries(m.store || {})) {', '''      for (const [obj, bytes] of Object.entries(m.store || {})) {
        if (obj === "flash" || !/^\\d+$/.test(obj) || +obj >= this.ex.web_nobj()) continue;''')
    worklet = replace(worklet, '      this.ex.web_boot();', '''      this.ex.web_boot();
      if (m.demo) {
        const address = this.ex.web_demo_buffer(m.demo.byteLength);
        if (address) new Uint8Array(this.mem.buffer, address, m.demo.byteLength).set(new Uint8Array(m.demo));
      }
      this.ex.web_browser_wifi();''')
    worklet = replace(worklet, '      msg.store = {};', '''      const flash = new Uint8Array(this.mem.buffer, ex.web_flash(), ex.web_flash_size()).slice();
      msg.store = { flash };
      transfer.push(flash.buffer);''')
    return worklet
