#!/usr/bin/env bash
# Local end-to-end verification without hardware or touching production Fly.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# iotcore server source (private joncloud repo); default: sibling checkout.
IOTCORE_GO_DIR="${IOTCORE_GO_DIR:-$ROOT/../oscore_pocketbase/go}"

echo "==> 1. C core host tests + MakeCode C++ sync check"
(cd "$ROOT/core-c" && make test && make pxt && make clean)

echo "==> 2. Go core + live Bitrelay multi-tenant & single-tenant E2E (temp data dirs)"
(cd "$IOTCORE_GO_DIR" && BITRELAY_DIR="$ROOT" go test -v ./internal/platform/microbit/... ./internal/platform/microbitclassapi/... ./internal/platform/deviceapi/ -run 'Microbit|Gateway|DefaultProfile|CreateClass|Collision|Unique|Sliding|BitrelayAddonLiveE2E' -count=1)

echo "All local Bitrelay checks passed (no hardware flashed, no Fly app touched)."
