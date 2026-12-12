// MasterLink relay: one source (the plugin) per room, many listeners (browsers).
//
// Protocol (WebSocket):
//   Source  -> ws(s)://host/ws/source/<room>?key=<sourceKey>
//     1st message: JSON text {type:"hello", codec:"pcm_s24le"|"flac", sampleRate, channels, password?}
//     then binary audio frames (opaque to the relay).
//   Listener -> ws(s)://host/ws/listen/<room>?password=<pw>
//     receives the source's hello (JSON text), then the binary frames.
//   The relay also sends JSON status messages: {type:"status", live:bool, listeners:n}

const http = require("http");
const fs = require("fs");
const path = require("path");
const crypto = require("crypto");
const { WebSocketServer } = require("ws");

const PORT = Number(process.env.PORT || 8080);
// Optional shared secret so strangers can't push audio into your relay.
const SOURCE_KEY = process.env.MASTERLINK_SOURCE_KEY || "";
const PUBLIC_DIR = path.join(__dirname, "public");
const ROOM_RE = /^[A-Za-z0-9_-]{4,64}$/;
// Drop a listener whose socket backs up more than this (bytes): it can't keep up.
const MAX_LISTENER_BUFFER = 8 * 1024 * 1024;

/** @type {Map<string, {source: any, hello: string|null, listeners: Set<any>}>} */
const rooms = new Map();

function room(id) {
  let r = rooms.get(id);
  if (!r) {
    r = { source: null, hello: null, listeners: new Set() };
    rooms.set(id, r);
  }
  return r;
}

function cleanup(id) {
  const r = rooms.get(id);
  if (r && !r.source && r.listeners.size === 0) rooms.delete(id);
}

function broadcastStatus(id) {
  const r = rooms.get(id);
  if (!r) return;
  const msg = JSON.stringify({ type: "status", live: !!r.hello, listeners: r.listeners.size });
  for (const l of r.listeners) if (l.readyState === 1) l.send(msg);
  if (r.source && r.source.readyState === 1) r.source.send(msg);
}

function safeEqual(a, b) {
  const ba = Buffer.from(String(a));
  const bb = Buffer.from(String(b));
  return ba.length === bb.length && crypto.timingSafeEqual(ba, bb);
}

const MIME = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml" };

const server = http.createServer((req, res) => {
  const url = new URL(req.url, "http://x");
  let file;
  if (url.pathname === "/" ) file = "index.html";
  else if (url.pathname.startsWith("/listen/")) file = "player.html";
  else if (url.pathname === "/healthz") { res.end("ok"); return; }
  else file = url.pathname.slice(1);

  const full = path.join(PUBLIC_DIR, path.normalize(file));
  if (!full.startsWith(PUBLIC_DIR + path.sep)) { res.writeHead(403).end(); return; }
  fs.readFile(full, (err, data) => {
    if (err) { res.writeHead(404).end("not found"); return; }
    res.writeHead(200, { "Content-Type": MIME[path.extname(full)] || "application/octet-stream" });
    res.end(data);
  });
});

const wss = new WebSocketServer({ server, maxPayload: 4 * 1024 * 1024 });

wss.on("connection", (ws, req) => {
  const url = new URL(req.url, "http://x");
  const m = url.pathname.match(/^\/ws\/(source|listen)\/([^/]+)$/);
  if (!m || !ROOM_RE.test(m[2])) { ws.close(4000, "bad path"); return; }
  const [, role, id] = m;
  const r = room(id);

  if (role === "source") {
    if (SOURCE_KEY && !safeEqual(url.searchParams.get("key") || "", SOURCE_KEY)) {
      ws.close(4001, "bad source key"); cleanup(id); return;
    }
    if (r.source) r.source.close(4002, "replaced by new source");
    r.password = "";
    r.source = ws;
    r.hello = null;
    let password = "";

    ws.on("message", (data, isBinary) => {
      if (!isBinary) {
        let msg;
        try { msg = JSON.parse(data.toString()); } catch { return; }
        if (msg.type === "hello") {
          password = typeof msg.password === "string" ? msg.password : "";
          r.password = password;
          const { password: _omit, ...pub } = msg;
          r.hello = JSON.stringify(pub);
          for (const l of r.listeners) {
            if (l.readyState !== 1) continue;
            if (password && !safeEqual(l.password, password)) { l.close(4005, "wrong password"); continue; }
            l.send(r.hello);
          }
          broadcastStatus(id);
        }
        return;
      }
      if (!r.hello) return;
      for (const l of r.listeners) {
        if (l.readyState !== 1) continue;
        if (l.bufferedAmount > MAX_LISTENER_BUFFER) { l.close(4003, "too slow"); continue; }
        l.send(data, { binary: true });
      }
    });

    ws.on("close", () => {
      if (r.source !== ws) return;
      r.source = null;
      r.hello = null;
      r.password = "";
      for (const l of r.listeners) if (l.readyState === 1) l.send(JSON.stringify({ type: "ended" }));
      broadcastStatus(id);
      cleanup(id);
    });
    return;
  }

  // listener
  if (r.password && !safeEqual(url.searchParams.get("password") || "", r.password)) {
    ws.close(4005, "wrong password"); cleanup(id); return;
  }
  ws.password = url.searchParams.get("password") || "";
  r.listeners.add(ws);
  if (r.hello) ws.send(r.hello);
  broadcastStatus(id);
  ws.on("close", () => { r.listeners.delete(ws); broadcastStatus(id); cleanup(id); });
});

// Keepalive so proxies don't drop idle sockets.
setInterval(() => {
  for (const ws of wss.clients) {
    if (ws.isAlive === false) { ws.terminate(); continue; }
    ws.isAlive = false;
    ws.ping();
  }
}, 15000);
wss.on("connection", (ws) => { ws.isAlive = true; ws.on("pong", () => (ws.isAlive = true)); });

server.listen(PORT, () => console.log(`MasterLink relay on http://localhost:${PORT}`));
