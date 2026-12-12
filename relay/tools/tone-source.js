// Test source: streams a stereo sine sweep to a MasterLink relay, pretending to be the plugin.
// Usage: node tools/tone-source.js [ws://localhost:8080] [room] [sourceKey]
const WebSocket = require("ws");
const base = process.argv[2] || "ws://localhost:8080";
const room = process.argv[3] || "test1234";
const key = process.argv[4] || process.env.MASTERLINK_SOURCE_KEY || "";
const SR = 48000, CH = 2, BLOCK = 2048; // ~43 ms per frame

const ws = new WebSocket(`${base}/ws/source/${room}` + (key ? `?key=${encodeURIComponent(key)}` : ""));
let seq = 0, t = 0, timer;
ws.on("open", () => {
  ws.send(JSON.stringify({ type: "hello", codec: "pcm_s24le", sampleRate: SR, channels: CH, bitsPerSample: 24 }));
  console.log(`streaming tone to ${base.replace(/^ws/, "http")}/listen/${room}`);
  const start = Date.now();
  timer = setInterval(() => { // send whatever real time says is due
    const due = Math.floor((Date.now() - start) / 1000 * SR / BLOCK);
    while (seq < due) sendBlock();
  }, 10);
});
ws.on("message", (d, bin) => { if (!bin) console.log(d.toString()); });
ws.on("close", (c, r) => { clearInterval(timer); console.log("closed", c, r.toString()); });

function sendBlock() {
  const buf = Buffer.alloc(4 + BLOCK * CH * 3);
  buf.writeUInt32LE(seq++ >>> 0, 0);
  let p = 4;
  for (let i = 0; i < BLOCK; i++, t++) {
    const sec = t / SR;
    const f = 220 * 2 ** ((sec % 8) / 4); // slow sweep, 2 octaves over 8 s
    const l = 0.3 * Math.sin(2 * Math.PI * 220 * sec);
    const r = 0.3 * Math.sin(2 * Math.PI * f * sec);
    for (const v of [l, r]) { buf.writeIntLE(Math.round(v * 8388607), p, 3); p += 3; }
  }
  ws.send(buf);
}
