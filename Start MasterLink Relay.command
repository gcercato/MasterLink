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

echo
echo "MasterLink relay is running. Keep this window open while you stream."
echo "In the plugin, use relay server: http://localhost:8080"
echo
node server.js
