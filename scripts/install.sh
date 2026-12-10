#!/bin/bash
# Builds the ddc-host helper, installs it with a copy of the extension, and registers it
# as a Chrome native-messaging host. Safe to re-run (it updates the installed copy).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$HOME/Library/Application Support/DDCMonitorControl"
HOST_NAME="com.ddc_monitor_control.host"

# Apple Silicon only: the helper talks to monitors through the M-series display controller.
# hw.optional.arm64 is 1 on Apple Silicon even when this shell runs under Rosetta.
if [[ "$(uname -s)" != "Darwin" || "$(sysctl -n hw.optional.arm64 2>/dev/null || echo 0)" != "1" ]]; then
  echo "DDC Monitor Control supports Apple Silicon Macs only (M1, M2, M3, M4 and later)." >&2
  echo "Intel Macs, Windows and Linux are not supported." >&2
  exit 1
fi

if ! xcode-select -p >/dev/null 2>&1; then
  echo "Apple's command line developer tools are needed to build the helper." >&2
  echo "Install them with:  xcode-select --install   then run this script again." >&2
  exit 1
fi

echo "› Building helper"
make -s -C "$ROOT/native" >/dev/null

KEY="$(sed -nE 's/.*"key": *"([^"]+)".*/\1/p' "$ROOT/extension/manifest.json")"
if [[ -z "$KEY" ]]; then
  echo "extension/manifest.json has no \"key\"; cannot compute the extension ID." >&2
  exit 1
fi
EXT_ID="$(printf %s "$KEY" | base64 -d | shasum -a 256 | head -c 32 | tr '0-9a-f' 'a-p')"

echo "› Installing to $DEST"
mkdir -p "$DEST"
install -m 755 "$ROOT/native/build/ddc-host" "$DEST/ddc-host"
# extension/dev holds the in-browser self-test; ship it only when asked (INCLUDE_DEV=1).
if [[ "${INCLUDE_DEV:-0}" == "1" ]]; then
  rsync -a --delete "$ROOT/extension/" "$DEST/extension/"
else
  rsync -a --delete --delete-excluded --exclude 'dev/' "$ROOT/extension/" "$DEST/extension/"
fi

manifest() {
  cat <<EOF
{
  "name": "$HOST_NAME",
  "description": "DDC Monitor Control helper",
  "path": "$DEST/ddc-host",
  "type": "stdio",
  "allowed_origins": ["chrome-extension://$EXT_ID/"]
}
EOF
}

registered=0
for browser in "Google/Chrome" "Google/Chrome Beta" "Google/Chrome Dev" "Google/Chrome Canary" "Chromium" \
               "BraveSoftware/Brave-Browser" "Microsoft Edge"; do
  base="$HOME/Library/Application Support/$browser"
  [[ -d "$base" ]] || continue
  mkdir -p "$base/NativeMessagingHosts"
  manifest > "$base/NativeMessagingHosts/$HOST_NAME.json"
  echo "› Registered helper for $browser"
  registered=1
done
if [[ $registered -eq 0 ]]; then
  echo "No Chromium-based browser profile found; install Chrome first." >&2
  exit 1
fi

echo "› Checking the helper can see your monitor"
"$DEST/ddc-host" --cli detect | sed -nE 's/.*"(name|ddc)" : (.*),?$/    \1: \2/p'

cat <<EOF

Done. Extension ID: $EXT_ID

Next, add the extension to Chrome if you haven't already:
  https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf
Then click its icon in the toolbar. If the popup is already open, click "Try again".

Working on the extension itself? See "Loading the extension unpacked" in the README.
EOF
