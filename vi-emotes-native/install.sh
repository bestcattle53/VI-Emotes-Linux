#!/usr/bin/env bash
# Finish the install and point the nativ64 launcher at the VISE preload.
#   1. Make sure runtime/scripts has the VI-Emotes Luau files and assets
#      (from VI-Emotes-v1.2.zip, if not already there).
#   2. Add runtime/libvise_core.so and VISE_ROOT_DIR to the launcher "Extra"
#      line, keeping every existing variable (including Kerosene).
# Run ./build.sh first. Re-run this script any time; it is idempotent.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
RUNTIME="${VI_EMOTES_RUNTIME:-$ROOT/runtime}"
SETTINGS="${NATIV64_SETTINGS:-$HOME/.config/nativ64-launcher/settings.json}"
SKIP_LAUNCHER=0
[ "${1:-}" = "--no-launcher" ] && SKIP_LAUNCHER=1

for f in libvise_core.so plugins/libvise-luau.so plugins/libvi-emotes-pose.so \
         profiles/1.0.2.1.json profiles/natives.1.0.2.1.json vise.ini; do
    if [ ! -f "$RUNTIME/$f" ]; then
        echo "Missing $RUNTIME/$f. Run ./build.sh first." >&2
        exit 1
    fi
done

if [ ! -f "$RUNTIME/scripts/vi_emotes.luau" ]; then
    ZIP="${VI_EMOTES_ZIP:-}"
    if [ -z "$ZIP" ]; then
        for cand in "$ROOT/assets"/VI-Emotes-v1.2.zip "$HOME/Downloads/VI-Emotes-v1.2.zip"; do
            if [ -f "$cand" ]; then ZIP="$cand"; break; fi
        done
    fi
    if [ -n "$ZIP" ] && [ -f "$ZIP" ]; then
        echo "Extracting VI-Emotes scripts from $ZIP ..."
        tmp="$(mktemp -d)"
        (cd "$tmp" && unzip -q "$ZIP" 'scripts/*')
        mkdir -p "$RUNTIME/scripts"
        cp -a "$tmp/scripts/." "$RUNTIME/scripts/"
        rm -rf "$tmp"
    else
        echo "VI-Emotes-v1.2.zip not found." >&2
        echo "Download it from https://github.com/skicarver522/VI-Emotes/releases and run:" >&2
        echo "  VI_EMOTES_ZIP=/path/to/VI-Emotes-v1.2.zip ./install.sh" >&2
        exit 1
    fi
fi

if [ "$SKIP_LAUNCHER" = 1 ]; then
    echo "Skipped launcher settings (--no-launcher)."
    exit 0
fi

if [ ! -f "$SETTINGS" ]; then
    echo "Launcher settings not found: $SETTINGS" >&2
    echo "Add this to the launcher Extra line yourself:" >&2
    echo "  LD_PRELOAD=$RUNTIME/libvise_core.so:<your other preloads> VISE_ROOT_DIR=$RUNTIME" >&2
    exit 1
fi

cp "$SETTINGS" "$SETTINGS.bak-viemotes-$(date +%Y%m%d-%H%M%S)"
RUNTIME="$RUNTIME" SETTINGS="$SETTINGS" python3 - <<'PYEOF'
import os, shlex, json

runtime = os.environ["RUNTIME"]
path = os.environ["SETTINGS"]
with open(path, encoding="utf-8") as f:
    data = json.load(f)

extra = data.get("extra", "")
tokens = shlex.split(extra)
assign = {}
order = []
for tok in tokens:
    if "=" in tok:
        k, v = tok.split("=", 1)
        if k not in assign:
            order.append(k)
        assign[k] = v

preload_libs = [p for p in assign.get("LD_PRELOAD", "").split(":") if p]
vise_core = os.path.join(runtime, "libvise_core.so")
if vise_core not in preload_libs:
    preload_libs.insert(0, vise_core)
assign["LD_PRELOAD"] = ":".join(preload_libs)
assign["VISE_ROOT_DIR"] = runtime
if "VISE_ROOT_DIR" not in order:
    order.append("VISE_ROOT_DIR")

new_extra = " ".join(f"{k}={shlex.quote(assign[k])}" for k in order)
data["extra"] = new_extra
with open(path, "w", encoding="utf-8") as f:
    json.dump(data, f, indent=2)
    f.write("\n")
print("Updated launcher Extra:")
print("  " + new_extra)
PYEOF

echo
echo "Installed. Restart the nativ64 launcher (close and reopen it), then press Play."
echo "In game: hold B to open the emote wheel, Y for NPC sync, R to reset/unstuck."
