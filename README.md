# MasterLink

Stream your DAW's master bus, lossless, to a client listening in Chrome.

```
Ableton master → MasterLink plugin (AU/VST3) → relay server → browser player (/listen/<session>)
```

| Part | Folder | Status |
|---|---|---|
| Relay server + web player | `relay/` | Working (PCM 24-bit) |
| Plugin (JUCE, AU + VST3, macOS) | `plugin/` | Working (PCM 24-bit), built by GitHub Actions |

## Try the relay and player

**On a Mac, no Terminal needed:** install Node.js (LTS) from nodejs.org once, then double-click
`Start MasterLink Relay.command` in this folder. Keep the window open while you stream.

The launcher also opens a free public link through a Cloudflare quick tunnel (no account needed), so clients
anywhere can listen. The plugin's **Copy link** picks up that public address by itself. The address changes each time
you start the launcher, and the audio goes out through your own internet connection.
Only the plugin on your own Mac can stream into the relay: sources arriving through the tunnel are refused.

**From a terminal** (Node.js 18 or newer):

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
| `MASTERLINK_TUNNEL` | `1` starts a Cloudflare quick tunnel (`relay/bin/cloudflared`) and reports its public URL to the plugin |

## The plugin

Download the latest Mac build from the repo's **Actions** tab (workflow "Build macOS plugin", artifact `MasterLink-macOS`)
and follow `INSTALL.txt` inside it.

In the plugin window:

- **Relay server**: where the relay runs, e.g. `http://localhost:8080` while testing, or your hosted `https://...` address.
- **Session**: the ID in the listen link. **New** makes a fresh one.
- **Password**: optional. Listeners must type it to hear the stream.
- **Relay key**: only if the relay was started with `MASTERLINK_SOURCE_KEY`.
- **Start streaming**, then **Copy link** and send it to your client.

Your audio passes through the plugin unchanged; streaming happens on a background thread.

### Build it yourself (macOS)

Needs Xcode command line tools and CMake 3.22+.

```bash
cmake -S plugin -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release -j 8
# plugins end up in build/MasterLink_artefacts/Release/{AU,VST3}
```

`masterlink_streamtest` (built alongside) streams a test tone through the same engine:
`build/masterlink_streamtest_artefacts/Release/masterlink_streamtest http://localhost:8080 test1234 30`

## Protocol

- **Source** (the plugin) connects to `ws(s)://<relay>/ws/source/<session>?key=<sourceKey>` and sends
  `{"type":"hello","codec":"pcm_s24le"|"flac","sampleRate":48000,"channels":2,"bitsPerSample":24,"password":"optional"}`,
  then binary frames: `uint32 LE sequence number` followed by the audio payload
  (interleaved signed 24-bit little-endian PCM, or one FLAC frame).
- **Listener** (the browser) connects to `ws(s)://<relay>/ws/listen/<session>?password=<pw>` and receives the hello, then the frames.
- The relay sends `{"type":"status","live":bool,"listeners":n}` to everyone and `{"type":"ended"}` when the source leaves.

The player keeps about 1.5 s of audio buffered, so short network hiccups don't cause dropouts.
