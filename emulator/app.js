/* Fetch an MP3 stream for the emulator’s decoder and mixer. */
let port;
let report;
let active;

const localHost = ["127.0.0.1", "localhost", "[::1]"].includes(location.hostname);
const relayedHosts = new Set(["aporee.org", "stream0.wfmu.org"]);
const relayUrl = document.querySelector('meta[name="radio-stream-relay"]')?.content
  || (localHost ? "../radio-stream" : "");

export function attach({ node, status }) {
  port = node.port;
  report = status;
  const demo = document.querySelector("#demo-radio");
  demo.disabled = false;
  demo.addEventListener("click", () => {
    report("");
    port.postMessage({ type: "app", op: "demo" });
  });
}

function send(stream, op, detail, transfer = []) {
  if (active === stream && !stream.cancelled) {
    port.postMessage({ type: "app", op, generation: stream.generation, ...detail }, transfer);
  }
}

function cancel() {
  if (!active) return;
  active.cancelled = true;
  active.abort.abort();
  active.next?.();
  active = undefined;
}

async function tune(generation, url) {
  cancel();
  if (!url) return;
  report("");
  const stream = { generation, abort: new AbortController() };
  let useRelay = false;
  active = stream;
  try {
    const address = new URL(url);
    if (!["http:", "https:"].includes(address.protocol)) throw new Error("Unsupported stream URL");
    const timeout = setTimeout(() => stream.abort.abort(), 12000);
    let response;
    try {
      const options = { signal: stream.abort.signal, credentials: "omit", cache: "no-store" };
      useRelay = Boolean(relayUrl) && (localHost || relayedHosts.has(address.hostname));
      if (useRelay) {
        const relay = new URL(relayUrl, location.href);
        relay.searchParams.set("url", url);
        response = await fetch(relay, options);
        if (response.status === 404) response = await fetch(address, options);
      } else {
        response = await fetch(address, options);
      }
    } finally {
      clearTimeout(timeout);
    }
    const unsupported = "This source uses a format the emulator cannot decode. Choose an MP3 stream.";
    if (response.status === 415) {
      stream.abort.abort();
      send(stream, "end", { status: 2 });
      report(unsupported);
      return;
    }
    if (!response.ok || !response.body) {
      report(`The audio server returned HTTP ${response.status}. Try again or choose another stream.`);
      send(stream, "end", { status: 1 });
      return;
    }
    const contentType = (response.headers.get("content-type") || "").split(";", 1)[0].trim();
    if (/^(text\/html|application\/json)$/i.test(contentType)) {
      stream.abort.abort();
      send(stream, "end", { status: 1 });
      report("The station sent a web page instead of audio. Try another stream.");
      return;
    }
    if (/(aac|mp4|mpegurl|ogg|flac)/i.test(contentType)) {
      stream.abort.abort();
      send(stream, "end", { status: 2 });
      report(unsupported);
      return;
    }
    const reader = response.body.getReader();
    for (;;) {
      const { done, value } = await reader.read();
      if (done || stream.cancelled) break;
      for (let offset = 0; offset < value.length && !stream.cancelled; offset += 4096) {
        const bytes = value.slice(offset, offset + 4096);
        await new Promise((resolve) => {
          stream.next = resolve;
          send(stream, "chunk", { bytes }, [bytes.buffer]);
        });
      }
    }
    send(stream, "end", { status: 0 });
  } catch {
    if (stream.cancelled) return;
    send(stream, "end", { status: 1 });
    report(useRelay
      ? "The stream could not be reached. Try again or choose another station."
      : "This stream is unavailable in the browser. Some providers block cross-site audio. Try FIP, Radio Paradise, or Demo radio.");
  }
}

export function message(message) {
  if (message.op === "tune") tune(message.generation, message.url);
  if (message.op === "next" && message.generation === active?.generation) active.next?.();
}
