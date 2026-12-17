#!/usr/bin/env bash
# Apply the Linux patches to a VISE 0.6.2 (or newer 0.6.x) source tree.
# Usage: apply.sh /path/to/VISE
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
VISE_DIR="${1:-${VISE_DIR:-}}"
if [ -z "$VISE_DIR" ] || [ ! -d "$VISE_DIR" ]; then
    echo "usage: $0 /path/to/VISE" >&2
    exit 2
fi

copy_file() {
    local rel="$1"
    mkdir -p "$VISE_DIR/$(dirname "$rel")"
    cp "$HERE/$rel" "$VISE_DIR/$rel"
    echo "  patched $rel"
}

echo "Applying Linux overlay, EntryHook and X11 input patches to $VISE_DIR"
copy_file adapters/linux_preload/CMakeLists.txt
copy_file adapters/linux_preload/linux_core_preload.cpp
copy_file adapters/linux_preload/x11_ui_overlay.hpp
copy_file adapters/linux_preload/x11_ui_overlay.cpp
copy_file adapters/linux_preload/vendor/stb_image.h
copy_file adapters/linux_preload/vendor/stb_truetype.h
copy_file core/include/vise/entry_hook.hpp
copy_file core/src/entry_hook.cpp
copy_file plugins/luau/CMakeLists.txt
copy_file plugins/luau/src/input_keys.cpp
copy_file plugins/luau/src/linux_x11_input.hpp
copy_file plugins/luau/src/linux_x11_input.cpp
echo "Done."
