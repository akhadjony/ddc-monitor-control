#!/bin/bash
# Removes the helper and its native-messaging registrations. Remove the extension itself
# from chrome://extensions.
set -euo pipefail

DEST="$HOME/Library/Application Support/DDCMonitorControl"
HOST_NAME="com.ddc_monitor_control.host"

for browser in "Google/Chrome" "Google/Chrome Beta" "Google/Chrome Dev" "Google/Chrome Canary" "Chromium" \
               "BraveSoftware/Brave-Browser" "Microsoft Edge"; do
  f="$HOME/Library/Application Support/$browser/NativeMessagingHosts/$HOST_NAME.json"
  if [[ -f "$f" ]]; then
    rm "$f"
    echo "› Unregistered helper from $browser"
  fi
done

if [[ -d "$DEST" ]]; then
  rm -r "$DEST"
  echo "› Removed $DEST"
fi
echo "Done. Remove “DDC Monitor Control” from chrome://extensions to finish."
