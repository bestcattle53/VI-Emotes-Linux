# VI-Emotes-native (Linux)

A native Linux port of **[VI Emotes v1.2](https://github.com/skicarver522/VI-Emotes)**
for **nativ64** (no Wine / Proton, no Windows `.asi` or `.dll`). It runs as a
`LD_PRELOAD` library through the nativ64 launcher, in its own folder, separate
from the Kerosene native port. Kerosene keeps working beside it.

The port includes:

- The patched **VISE 0.6.2** Linux core (`libvise_core.so`) and Luau plugin
  (`libvise-luau.so`), with a native X11 overlay for `vise.ui` scripts, a
  Linux implementation of VISE's game function hooks, and an X11 keyboard
  fallback for `vise.input`.
- **`libvi-emotes-pose.so`**, the Linux build of `vi-emotes-pose.asi`: the
  pose/retarget engine, the `eval_pose`, `fast_pose`, `expressions` and
  `cloth` hooks, the ped grid/pool lookup, and PulseAudio emotes music.
- The original VI-Emotes v1.2 Luau scripts and assets (129 emotes, 17 wheel
  pages), unchanged.

## Features

- Emote wheel with 129 emotes on 17 pages.
- Native skeletal pose engine with walking/traversal emotes, cloth and
  expression sync, and NPC "Party Mode" sync.
- PulseAudio music player (intro + loop, pause sync with the GTA VI pause
  menu).
- Wheel UI drawn on the real game screen through an X11 overlay window.

## Controls

| Input | Action |
|---|---|
| **Hold `B`** | Open the emote wheel (release to play the selected emote) |
| **`1`-`8` / `0`** | Select a wheel slot / clear selection |
| **`,` `.`** or **`PgUp` `PgDn`** | Previous / next wheel page |
| **`Y`** | Toggle Party Mode (NPC sync) |
| **`R`** | Reset / unstuck (inside the wheel) |
| **`W`** | Walk during traversal emotes |
| **`A` `S` `D` `Space`** | Exit the player emote |
| **Hold `D-Pad Left`** | Open the wheel (controller) |
| **`L1`/`R1`** (`LB`/`RB`) | Previous / next wheel page |

VI-Emotes' Windows mouse-wheel hook is not ported; use `,` `.` /
`PgUp` `PgDn` or controller bumpers for pages. Left/right/middle mouse buttons
are available to the scripts.

## Requirements

- Linux x86-64 with X11 (the overlay and input fallback use X11; game must run
  on X11/XWayland).
- **nativ64** (tested with nativ64-linux 1.7.5 and GTA VI build 1.0.2.1).
- PulseAudio (or a PulseAudio-compatible sound server such as PipeWire's
  `pipewire-pulse`).
- Font `NotoSans-Regular.ttf` (`/usr/share/fonts/noto/NotoSans-Regular.ttf`).
- For building: `g++` with C++20, `make`, `cmake` >= 3.24, `git`, `unzip`,
  `libpulse-dev`, `libx11-dev`, `libxext-dev`.
- **VI-Emotes v1.2** release zip, which contains the emote clips, icons and
  WAV music:
  <https://github.com/skicarver522/VI-Emotes/releases> (file
  `VI-Emotes-v1.2.zip`).

The large game assets are not stored in this repository.

## Build and install

```bash
git clone <this-repo> vi-emotes-native
cd vi-emotes-native

# Put VI-Emotes-v1.2.zip in ~/Downloads or ./assets/
./build.sh      # clones VISE v0.6.2, applies patches, builds core, Luau and pose plugin
./install.sh    # extracts the VI-Emotes scripts, updates the launcher Extra line
```

`build.sh` accepts these environment overrides: `VISE_DIR`, `VISE_TAG`,
`CMAKE`, `VI_EMOTES_ZIP`.

`install.sh` edits `~/.config/nativ64-launcher/settings.json` and backs it up
first. It adds `runtime/libvise_core.so` to `LD_PRELOAD` and sets
`VISE_ROOT_DIR`, while keeping all existing Extra variables (including
Kerosene). After it finishes, **close and reopen the nativ64 launcher**, then
press Play.

To assemble the runtime without touching the launcher settings, use
`./install.sh --no-launcher`.

### Manual launcher Extra line

If you prefer to edit the launcher Extra line yourself, it should look like
this (keep your existing paths):

```
LD_PRELOAD=/path/to/vi-emotes-native/runtime/libvise_core.so:/home/<user>/.local/share/nativ64/kerosene-native/libkerosene_native.so VISE_ROOT_DIR=/path/to/vi-emotes-native/runtime NATIV64_MODS_DIR=/home/<user>/.local/share/nativ64/mods
```

## What is in this repository

```
vi-emotes-native/
├── build.sh                 build VISE + Luau + pose plugin, fill runtime/
├── install.sh               extract scripts, update nativ64 launcher Extra
├── src/
│   ├── runtime-vise.ini     vise.ini used for the runtime
│   ├── poseplug/            Linux port of vi-emotes-pose.asi
│   │   ├── plugin.cpp       ported plugin source
│   │   ├── plugin_win.cpp   upstream Windows source (reference)
│   │   ├── pose_core.hpp    upstream pose/retarget core (one file-open edit)
│   │   ├── win_compat.*     Win32/SEH compatibility for Linux
│   │   └── music_pulse.inc  PulseAudio music player
│   └── vise_patches/        VISE 0.6.2 Linux patches + apply.sh
│       ├── adapters/linux_preload/  X11 overlay + preload core changes
│       ├── core/                    Linux EntryHook implementation
│       └── plugins/luau/            X11 input fallback
├── runtime/                 assembled runtime (generated; large items ignored)
└── dist/                    built libraries (generated)
```

After `./build.sh`, the runtime folder looks like this:

```
runtime/
├── libvise_core.so
├── vise.ini
├── plugins/
│   ├── libvise-luau.so
│   └── libvi-emotes-pose.so
├── profiles/
│   ├── 1.0.2.1.json
│   └── natives.1.0.2.1.json
└── scripts/                 VI-Emotes v1.2 scripts + assets (not in git)
```

Logs:

- `runtime/vise.log` — VISE core, plugins and script messages (look for
  `[VI Emotes] ready` and `vi-emotes-pose: ready`).
- `/tmp/vise-ui.log` — X11 overlay messages.

## How it works

- **Preload.** `libvise_core.so` starts only when the process command line
  contains `nativ64-run.bin`. It finds the game image through `/proc/self/maps`
  using the VISE profile `1.0.2.1`, registers the native table, loads
  `plugins/*.so`, and hooks the game's script thread (`0x03DE2550`).
- **Hooks.** `core/src/entry_hook.cpp` implements VISE's `EntryHook` on Linux:
  an absolute jump through a relay mapped within ±2 GB, a trampoline built
  from the original instructions, and an atomic 8-byte patch. The pose plugin
  registers its four game hooks through VISE's `hooks` capability.
- **Overlay.** The Luau script draws with `vise.ui.*`. The patched core binds
  VISE's `vise_luau_ui_bridge_v1` to an X11 overlay window: override-redirect,
  click-through, ARGB framebuffer over the full screen, software drawing with
  stb_truetype/stb_image. Rendering runs on the Luau UI dispatch callback.
- **Input.** The Luau plugin reads keyboard/mouse state from `/dev/input` when
  readable, and otherwise from the X11 keymap (`XQueryKeymap` /
  `XQueryPointer`), only while the game window has focus. Gamepad input uses
  SDL3. The overlay is click-through, so the game keeps receiving input.
- **Audio.** `music_pulse.inc` replaces XAudio2 with `libpulse-simple` on the
  same public player API (volume in software, intro + loop, pause).

## Known limitations

- X11 only for the overlay and the keyboard fallback. A pure Wayland session
  without XWayland will not draw the wheel.
- Mouse wheel page switching from the Windows hook is not ported (keyboard
  and controller page switching work).
- In-game VISE settings menu (`Insert`) is not part of this port; load order
  and keys use the script defaults (`scripts/.data/vi_emotes.json` can still
  be edited by hand).
- The port targets GTA VI build 1.0.2.1 on nativ64. Other builds need a new
  VISE profile.

## Credits and licenses

- **VI Emotes** by skicarver522 et al. — MIT —
  <https://github.com/skicarver522/VI-Emotes>
- **VISE** by letilav0 — MIT — <https://github.com/letilav0/VISE>
- **stb_image.h**, **stb_truetype.h** by Sean Barrett — public domain / MIT
- Linux port, patches and compatibility layer in this repository — MIT
  (see `LICENSE`).

This project is not affiliated with Rockstar Games or Take-Two Interactive.
