#!/bin/bash
# Builds the zip to upload to the Chrome Web Store, in dist/.
# The package leaves out the in-browser self-test (extension/dev) and the manifest "key":
# the store refuses a "key" on a new item's first upload and assigns its own ID instead.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

rsync -a --exclude 'dev/' --exclude '.DS_Store' "$ROOT/extension/" "$STAGE/"

VERSION="$(python3 - "$STAGE" <<'PY'
import json, os, sys
stage = sys.argv[1]
path = os.path.join(stage, "manifest.json")
with open(path, encoding="utf-8") as f:
    m = json.load(f)

problems = []
if m.get("manifest_version") != 3:
    problems.append("manifest_version must be 3")
if len(m.get("name", "")) > 75:
    problems.append("name is longer than 75 characters")
if len(m.get("description", "")) > 132:
    problems.append("description is longer than 132 characters")
for size, icon in m.get("icons", {}).items():
    if not os.path.isfile(os.path.join(stage, icon)):
        problems.append(f"icon {size} missing: {icon}")
if "128" not in m.get("icons", {}):
    problems.append("a 128x128 icon is required")
if problems:
    sys.exit("manifest problems:\n  " + "\n  ".join(problems))

m.pop("key", None)
with open(path, "w", encoding="utf-8") as f:
    json.dump(m, f, indent=2, ensure_ascii=False)
    f.write("\n")
print(m["version"])
PY
)"

if grep -rq "<your-account>\|<owner>" "$STAGE"; then
  echo "A placeholder link is still in the extension; set REPO_URL in extension/lib/links.js." >&2
  exit 1
fi

mkdir -p "$ROOT/dist"
OUT="$ROOT/dist/ddc-monitor-control-$VERSION.zip"
rm -f "$OUT"
(cd "$STAGE" && zip -q -r -X "$OUT" .)

echo "Built $OUT"
echo "  version $VERSION · $(unzip -Z1 "$OUT" | grep -vc '/$') files · $(du -h "$OUT" | cut -f1 | tr -d ' ')"
echo "Each upload needs a higher \"version\" in extension/manifest.json than the last one."
