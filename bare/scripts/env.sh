#!/usr/bin/env bash
# Menyiapkan PATH toolchain STM32 untuk shell non-interaktif (dipakai task VS Code).
export STM32CUBE_BUNDLES="$HOME/.local/share/stm32cube/bundles"

_latest() { ls -d "$1"/*/ 2>/dev/null | sort -V | tail -1; }

for _bundle in gnu-tools-for-stm32 cmake ninja gnu-gdb-for-stm32 st-arm-clangd; do
    _dir="$(_latest "$STM32CUBE_BUNDLES/$_bundle")bin"
    [ -d "$_dir" ] && PATH="$_dir:$PATH"
done

export PATH="$HOME/.local/bin:$PATH"
unset -f _latest 2>/dev/null || true
unset _bundle _dir 2>/dev/null || true
