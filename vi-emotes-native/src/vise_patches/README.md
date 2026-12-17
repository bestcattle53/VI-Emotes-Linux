# VISE 0.6.2 Linux patches

VISE upstream (`https://github.com/letilav0/VISE`, tag `v0.6.2`) already has
a Linux preload core (`libvise_core.so`) and a Luau plugin
(`libvise-luau.so`). They load `.so` plugins and scripts, but have no UI
overlay bridge, no Linux function hook implementation, and no X11 keyboard
input fallback. This folder holds the modified files that fill those gaps.
`apply.sh` copies them over a clean VISE source tree.

Files and what they change:

- `adapters/linux_preload/x11_ui_overlay.hpp`, `x11_ui_overlay.cpp`,
  `vendor/stb_image.h`, `vendor/stb_truetype.h`
  New: an X11 ARGB override-redirect, click-through overlay window that
  implements the `vise_luau_ui_bridge_v1` API used by `vise.ui.*` scripts
  (rects, outlines, lines, text with stb_truetype, images with stb_image,
  canvases, clipping, viewport size). Logs to `/tmp/vise-ui.log`.
- `adapters/linux_preload/linux_core_preload.cpp`
  - Activates `libvise_core.so` only in the game process (cmdline contains
    `nativ64-run.bin`), so `LD_PRELOAD` does not start it in shells/helpers.
  - Sets the target image on the core and enables the `hooks` capability.
  - Binds the overlay bridge to `libvise-luau.so` and starts the overlay
    render loop, calling `vise_luau_dispatch_ui(0)`.
- `adapters/linux_preload/CMakeLists.txt`
  Adds `x11_ui_overlay.cpp`, the `X11` / `Xext` libraries, and the vendor
  include path.
- `core/include/vise/entry_hook.hpp`, `core/src/entry_hook.cpp`
  Linux implementation of `EntryHook`: target checks from `/proc/self/maps`,
  near `mmap` relay (±2 GB), absolute jump, trampoline via the existing
  instruction planner, atomic 8-byte patch, install/uninstall/disarm.
- `plugins/luau/CMakeLists.txt`, `plugins/luau/src/input_keys.cpp`,
  `plugins/luau/src/linux_x11_input.hpp`, `linux_x11_input.cpp`
  X11 keymap fallback for `vise.input.is_down` / `just_pressed` and mouse
  buttons. Used when `/dev/input/event*` is not readable (user not in the
  `input` group). Only reports input while the game window has focus.
  `X11` is linked into `libvise-luau.so`.

Apply with:

```
./apply.sh /path/to/VISE
```
