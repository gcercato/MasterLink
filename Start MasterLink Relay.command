#!/bin/bash
# Double-click this file in Finder to start the MasterLink relay on this Mac.
# Close the window (or press Ctrl+C) to stop it.
cd "$(dirname "$0")/relay" || exit 1
export PATH="/usr/local/bin:/opt/homebrew/bin:$PATH"

if ! command -v node >/dev/null 2>&1; then
  echo "Node.js isn't installed. Opening nodejs.org: install the LTS version, then double-click this file again."
  open "https://nodejs.org"
  read -n 1 -s -r -p "Press any key to close."
  exit 1
fi

if [ ! -d node_modules ]; then
  echo "First run: installing the relay (takes a few seconds)..."
  npm install --no-audit --no-fund || { read -n 1 -s -r -p "Install failed. Press any key to close."; exit 1; }
fi

# Cloudflare quick tunnel gives the relay a free public link (no account needed).
if [ ! -x bin/cloudflared ]; then
  echo "First run: downloading Cloudflare's tunnel tool for the public link..."
  mkdir -p bin
  case "$(uname -m)" in arm64) CF_ARCH=arm64 ;; *) CF_ARCH=amd64 ;; esac
  if curl -fsSL "https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-darwin-${CF_ARCH}.tgz" | tar -xz -C bin; then
    chmod +x bin/cloudflared
  else
    echo "Couldn't download it. The relay will still work on this Mac, but without a public link."
  fi
fi

echo
echo "MasterLink relay is running. Keep this window open while you stream."
echo "In the plugin, keep the relay server set to: http://localhost:8080"
echo "Your Mac won't go to sleep while this window is open."
echo

if [ -x bin/cloudflared ]; then export MASTERLINK_TUNNEL=1; fi
exec caffeinate -i node server.js
