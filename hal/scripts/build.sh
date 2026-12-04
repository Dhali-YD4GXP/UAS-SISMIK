#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$SCRIPT_DIR/env.sh"
cd "$SCRIPT_DIR/.."
PRESET="${1:-Debug}"
cmake --preset "$PRESET"
cmake --build --preset "$PRESET"
