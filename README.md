# MasterLink

Stream your DAW's master bus, lossless, to a client listening in Chrome.

```
Ableton master → MasterLink plugin (AU/VST3) → relay server → browser player (/listen/<session>)
```

| Part | Folder | Status |
|---|---|---|
| Relay server + web player | `relay/` | Working (PCM 24-bit) |
| Plugin (JUCE, AU + VST3, macOS) | `plugin/` | Next |

## Try the relay and player

Needs Node.js 18 or newer.

```bash
cd relay
npm install
npm start                 # relay on http://localhost:8080
npm run tone              # in a second terminal: streams a test tone to session "test1234"
```

Open http://localhost:8080/listen/test1234 in Chrome and press **Listen**.
You should hear a steady 220 Hz tone on the left and a slow sweep on the right.

### Settings

| Env var | Meaning |
|---|---|
| `PORT` | HTTP/WebSocket port (default 8080) |
| `MASTERLINK_SOURCE_KEY` | If set, only sources that know this key can stream into the relay |

## Protocol

- **Source** (the plugin) connects to `ws(s)://<relay>/ws/source/<session>?key=<sourceKey>` and sends
  `{"type":"hello","codec":"pcm_s24le"|"flac","sampleRate":48000,"channels":2,"bitsPerSample":24,"password":"optional"}`,
  then binary frames: `uint32 LE sequence number` followed by the audio payload
  (interleaved signed 24-bit little-endian PCM, or one FLAC frame).
- **Listener** (the browser) connects to `ws(s)://<relay>/ws/listen/<session>?password=<pw>` and receives the hello, then the frames.
- The relay sends `{"type":"status","live":bool,"listeners":n}` to everyone and `{"type":"ended"}` when the source leaves.

The player keeps about 1.5 s of audio buffered, so short network hiccups don't cause dropouts.
