#!/usr/bin/env bash
# Build the native Linux port of VI-Emotes:
#   1. VISE 0.6.2 Linux core + Luau plugin, with the native patches in src/vise_patches
#   2. libvi-emotes-pose.so (the pose plugin, ported from vi-emotes-pose.asi)
#   3. the runtime folder (runtime/)
#
# Requirements: git, g++ (C++20), make, cmake >= 3.24, libpulse-dev, libx11-dev, libxext-dev.
# Usage: ./build.sh            (then: ./install.sh)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
VISE_DIR="${VISE_DIR:-$ROOT/third_party/VISE}"
VISE_TAG="${VISE_TAG:-v0.6.2}"
VISE_REPO="${VISE_REPO:-https://github.com/letilav0/VISE.git}"
CMAKE="${CMAKE:-cmake}"
BUILD_DIR="$ROOT/build/vise"
RUNTIME="$ROOT/runtime"

if [ ! -d "$VISE_DIR" ]; then
    echo "== Cloning VISE $VISE_TAG =="
    mkdir -p "$(dirname "$VISE_DIR")"
    git clone --depth 1 --branch "$VISE_TAG" "$VISE_REPO" "$VISE_DIR"
fi

echo "== Applying Linux patches =="
"$ROOT/src/vise_patches/apply.sh" "$VISE_DIR"

echo "== Building VISE core + Luau plugin =="
"$CMAKE" -S "$VISE_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release \
    -DVISE_BUILD_ADAPTERS=ON -DVISE_BUILD_CORE=ON -DVISE_BUILD_HOSTS=OFF \
    -DVISE_BUILD_LUAU_PLUGIN=ON -DVISE_BUILD_LUAU_TESTS=OFF \
    -DVISE_BUILD_MENU_PLUGIN=OFF -DVISE_BUILD_PLUGINS=OFF
"$CMAKE" --build "$BUILD_DIR" --target vise_linux_core_preload vise_luau_plugin -j"$(nproc)"

echo "== Building libvi-emotes-pose.so =="
mkdir -p "$ROOT/dist"
g++ -std=c++20 -O2 -g -fPIC -shared -fvisibility=hidden \
    -Wno-unused-parameter -Wno-sign-compare \
    -I"$VISE_DIR/sdk/include" -I"$ROOT/src/poseplug" \
    "$ROOT/src/poseplug/plugin.cpp" "$ROOT/src/poseplug/win_compat.cpp" \
    -o "$ROOT/dist/libvi-emotes-pose.so" \
    -lpulse-simple -lpulse -ldl -lpthread

echo "== Assembling runtime =="
mkdir -p "$RUNTIME/plugins" "$RUNTIME/profiles" "$RUNTIME/scripts"
cp "$BUILD_DIR/adapters/linux_preload/libvise_core.so" "$RUNTIME/"
cp "$BUILD_DIR/plugins/luau/libvise-luau.so" "$RUNTIME/plugins/"
cp "$ROOT/dist/libvi-emotes-pose.so" "$RUNTIME/plugins/"
cp "$VISE_DIR/profiles/1.0.2.1.json" "$RUNTIME/profiles/"
cp "$VISE_DIR/profiles/natives.1.0.2.1.json" "$RUNTIME/profiles/"
cp "$ROOT/src/runtime-vise.ini" "$RUNTIME/vise.ini"

if [ ! -f "$RUNTIME/scripts/vi_emotes.luau" ]; then
    ZIP="${VI_EMOTES_ZIP:-}"
    if [ -z "$ZIP" ]; then
        for cand in "$ROOT/assets"/VI-Emotes-v1.2.zip "$HOME/Downloads/VI-Emotes-v1.2.zip"; do
            if [ -f "$cand" ]; then ZIP="$cand"; break; fi
        done
    fi
    if [ -n "$ZIP" ] && [ -f "$ZIP" ]; then
        echo "== Extracting VI-Emotes scripts from $ZIP =="
        tmp="$(mktemp -d)"
        (cd "$tmp" && unzip -q "$ZIP" 'scripts/*')
        cp -a "$tmp/scripts/." "$RUNTIME/scripts/"
        rm -rf "$tmp"
    else
        echo "WARNING: VI-Emotes-v1.2.zip not found; download it from" >&2
        echo "  https://github.com/skicarver522/VI-Emotes/releases" >&2
        echo "  and run: VI_EMOTES_ZIP=/path/to/VI-Emotes-v1.2.zip ./install.sh" >&2
    fi
fi

echo "== Build done. Next: ./install.sh =="
