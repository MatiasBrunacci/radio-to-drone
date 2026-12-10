/* Pass MP3 chunks to native firmware with backpressure from its compressed ring. */
globalThis.fm1App = {
  load(fm1) {
    fm1.radio = { generation: -1, pending: null };
  },

  message(fm1, message) {
    const { ex, radio } = fm1;
    if (message.op === "demo") {
      ex.web_demo_radio();
    } else if (message.generation === radio.generation) {
      if (message.op === "chunk") radio.pending = { bytes: message.bytes, offset: 0 };
      if (message.op === "end") ex.web_radio_finish(message.generation, message.status);
    }
  },

  process(fm1) {
    const { ex, radio, port } = fm1;
    const generation = ex.web_radio_generation();
    if (generation !== radio.generation) {
      radio.generation = generation;
      radio.pending = null;
      const address = ex.web_radio_url();
      let url = null;
      if (address) {
        const bytes = new Uint8Array(fm1.mem.buffer, address);
        url = "";
        for (let i = 0; i < 2048 && bytes[i]; i++) url += String.fromCharCode(bytes[i]);
      }
      port.postMessage({ type: "app", op: "tune", generation, url });
    }
    const chunk = radio.pending;
    if (chunk) {
      new Uint8Array(fm1.mem.buffer, ex.web_radio_chunk(), 4096).set(chunk.bytes.subarray(chunk.offset));
      chunk.offset += ex.web_radio_push(generation, chunk.bytes.length - chunk.offset);
      if (chunk.offset === chunk.bytes.length) {
        radio.pending = null;
        port.postMessage({ type: "app", op: "next", generation });
      }
    }
  },
};
