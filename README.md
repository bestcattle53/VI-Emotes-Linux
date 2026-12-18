 VI-Emotes-native (Linux)

A native Linux port of **[VI Emotes v1.2](https://github.com/skicarver522/VI-Emotes)**
for **nativ64** (no Wine / Proton, no Larp and no Windows `.asi` or `.dll`). It runs as a
`LD_PRELOAD` library through the nativ64 launcher, in its own folder, separate
from the Kerosene native port. Kerosene keeps working beside it.

VI Emotes is a Fortnite-style emote wheel and custom skeletal pose engine for
GTA VI (build 1.0.2.1). This port keeps the original Luau scripts and all 129
emote clips, and replaces the Windows parts with Linux builds:

- **VISE 0.6.2** Linux core (`libvise_core.so`) and Luau plugin
  (`libvise-luau.so`), with a native X11 overlay for `vise.ui` scripts, a
  Linux implementation of VISE's game function hooks, and an X11 keyboard
  fallback for `vise.input`.
- **`libvi-emotes-pose.so`**, the Linux build of `vi-emotes-pose.asi`: the
  pose/retarget engine, the `eval_pose`, `fast_pose`, `expressions` and
  `cloth` hooks, the ped grid/pool lookup, and a PulseAudio music player.

## Features

- **129 emotes on 17 wheel pages**, retargeted onto GTA VI's live ped skeleton
  by a native C++20 pose engine. This includes 14 Fortnite emotes on the first
  pages: Office Chariot (experimental prop emote), BIRDBRAIN, Miku Miku ni
  Shite Ageru, Peko Rap (traversal), PINKY UP, IShowFlip, REDRED, SHE DID IT
  AGAIN, She Bugging (Whatchu Gonna Do), Music Box Mannequin (traversal), Cry
  For Me, 6 Foot 7 Foot, It's Me, and Jump.
- **Experimental prop emote engine (EXP badge)**: spawns, ground-aligns and
  live-tracks GTA VI world props onto the ped skeleton (`SKEL_L_Thigh` /
  `SKEL_R_Thigh`) with no timer drift. First emote: Office Chariot.
- **Smooth emote switching**: background WAV loader, 64-clip RAM cache,
  background wheel icon pre-warming, and no crossed-arms idle flashes between
  emotes.
- **Stable arms, shoulders and cloth**: no progressive shoulder/forearm twist
  drift across loops and switches. Shirt sleeves and simulated cloth stay
  clean.
- **Pause menu sync (audio + animation)**: gapless intro + loop music engine
  with a pause-state watcher. Opening the Pause Menu freezes the song and the
  dancing skeletons on the same frame, and resumes them together.
- **Walking / traversal emotes** (`W` or Left Stick): phase-matched changes
  between standing and moving clips, with steady, slope-safe speed.
- **Cloth and expression sync**: hooks GTA VI's `cloth_job` (`0x048B0590`),
  `crExpressions` (`0x0435EC20`), `eval_pose` (`0x04DA5740`) and LOD
  `fast_pose_job` (`0x048AB040`).
- **Party Mode / NPC sync (up to 500 NPCs)**: uses GTA VI's spatial ped grid
  (`0x04F8D270`) and CPed entity pool (`g_EntityPools`) with budget-safe area
  rescans every 1.0 s. Stops NPC scenarios, freezes synced NPCs and locks
  their AI state. Releases any NPC hit by a vehicle, damaged, ragdolled or
  killed. Synced NPCs keep dancing after you exit your own emote, until you
  unlock them (`Y` / Triangle or Reset).
- **Reset / unstuck** (`R` on keyboard, Square / X on controller inside the
  wheel): stops all audio, clears stuck state and releases all synced NPCs.
- **Smooth loops and IK guard**: C1-smooth loop-seam closure plus Arm and
  Head/Look-At IK suppression, so camera movement does not twist arms or head.
- **Keyboard, mouse and controller support**: page switching with `,` `.` /
  `PgUp` `PgDn` or controller bumpers, and native PlayStation (DualSense /
  DualShock) and Xbox bindings.
- **Wheel UI on the real game screen**: drawn through an X11 overlay window
  that is click-through, so the game keeps receiving input.

## Controls

### Keyboard and mouse

| Input | Action |
|---|---|
| **Hold `B`** | Open the emote wheel (release to play the selected emote) |
| **`1`-`8` / `0`** | Select a wheel slot / clear selection |
| **`,` `.`** or **`PgUp` `PgDn`** | Previous / next wheel page |
| **`Y`** | Toggle Party Mode (NPC sync on/off and unlock synced NPCs) |
| **`R`** (wheel open) | Reset / unstuck (stop emote, music, unlock all NPCs) |
| **`W`** | Walk during traversal emotes (marked `W` on the wheel) |
| **`A` `S` `D` `Space`** | Exit the player emote (synced NPCs keep dancing) |

### Controller (PlayStation / Xbox)

| Input | Action |
|---|---|
| **Hold D-Pad Left** | Open the emote wheel (release to play) |
| **Right Stick** | Aim wheel slot |
| **`L1` / `R1`** (`LB` / `RB`) | Previous / next wheel page |
| **Circle (`B`)** | Cancel wheel |
| **Triangle (`Y`)** | Toggle Party Mode / unlock NPCs while the wheel is open |
| **Square (`X`)** | Reset / unstuck while the wheel is open |
| **Left Stick** | Walk (traversal emotes) or exit the player emote |

Bindings can be edited by hand in `runtime/scripts/.data/vi_emotes.json`
(`wheel_key`, `sync_key`, `pad_button`). Party Mode limits (`sync_max`,
`sync_radius`) are in the same file.

## Requirements

- Linux x86-64 with X11 (the overlay and input fallback use X11; the game must
  run on X11/XWayland).
- **nativ64** (tested with nativ64-linux 1.7.5 and GTA VI build 1.0.2.1).
- PulseAudio (or a PulseAudio-compatible sound server such as PipeWire's
  `pipewire-pulse`).
- Font `NotoSans-Regular.ttf` (`/usr/share/fonts/noto/NotoSans-Regular.ttf`).
- For building: `g++` with C++20, `make`, `cmake` >= 3.24, `git`, `unzip`,
  `libpulse-dev`, `libx11-dev`, `libxext-dev`.
- **VI-Emotes v1.2** release zip, which contains the emote clips, icons and
  WAV music: <https://github.com/skicarver522/VI-Emotes/releases> (file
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
  and keys use the script defaults (`runtime/scripts/.data/vi_emotes.json` can
  still be edited by hand).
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
