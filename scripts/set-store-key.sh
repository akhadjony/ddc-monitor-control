#!/bin/bash
# After the first Chrome Web Store upload: puts the store's public key into the manifest so
# that your local copy, the store version and the helper all use the store's extension ID.
#
#   1. Developer Dashboard → your item → Package → "View public key" → copy it.
#   2. ./scripts/set-store-key.sh "<paste the key>"      (or: pbpaste | ./scripts/set-store-key.sh)
#   3. ./scripts/install.sh, then reload the extension in chrome://extensions.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MANIFEST="$ROOT/extension/manifest.json"

if [[ $# -ge 1 ]]; then RAW="$*"; else RAW="$(cat)"; fi
# Accept the key with or without the PEM header/footer and line breaks.
KEY="$(printf '%s' "$RAW" | sed -e '/-----BEGIN/d' -e '/-----END/d' | tr -d ' \n\r\t')"
KEY="${KEY#-----BEGINPUBLICKEY-----}"
KEY="${KEY%-----ENDPUBLICKEY-----}"

if [[ ! "$KEY" =~ ^[A-Za-z0-9+/]+=*$ ]]; then
  echo "That doesn't look like a public key (expected base64 text)." >&2
  exit 1
fi
DER_BYTES="$(printf %s "$KEY" | base64 -d 2>/dev/null | wc -c | tr -d ' ')"
if [[ "$DER_BYTES" -lt 200 ]]; then
  echo "That key is too short to be an RSA public key ($DER_BYTES bytes)." >&2
  exit 1
fi

OLD_ID="$(sed -nE 's/.*"key": *"([^"]+)".*/\1/p' "$MANIFEST" | base64 -d | shasum -a 256 | head -c 32 | tr '0-9a-f' 'a-p')"
NEW_ID="$(printf %s "$KEY" | base64 -d | shasum -a 256 | head -c 32 | tr '0-9a-f' 'a-p')"

python3 - "$MANIFEST" "$KEY" <<'PY'
import json, sys
path, key = sys.argv[1], sys.argv[2]
with open(path, encoding="utf-8") as f:
    m = json.load(f)
m["key"] = key
with open(path, "w", encoding="utf-8") as f:
    json.dump(m, f, indent=2, ensure_ascii=False)
    f.write("\n")
PY

echo "Extension ID: $OLD_ID → $NEW_ID"
if [[ "$OLD_ID" == "$NEW_ID" ]]; then
  echo "(unchanged: the manifest already had this key)"
else
  echo "Next: run ./scripts/install.sh, reload the extension in chrome://extensions, and commit manifest.json."
  echo "Check that $NEW_ID matches the item ID shown in the Developer Dashboard."
fi
