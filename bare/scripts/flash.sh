#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$SCRIPT_DIR/env.sh"
PROJECT_NAME="sismik_bare"
ELF="$SCRIPT_DIR/../build/Debug/${PROJECT_NAME}.elf"
[ -f "$ELF" ] || { echo "ELF tidak ditemukan: $ELF" >&2; exit 1; }
command -v cube >/dev/null 2>&1 || { echo "cube tidak ditemukan" >&2; exit 1; }
lsusb 2>/dev/null | grep -qi '0483:' || { echo "ST-Link belum attach" >&2; exit 1; }
exec cube programmer -c port=SWD -w "$ELF" -v -rst
