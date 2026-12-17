# libvi-emotes-pose.so (Linux port of vi-emotes-pose.asi)

This folder contains the native Linux port of the VI-Emotes pose engine
(`poseplug/src/plugin.cpp` in the upstream repository, v1.2, MIT licensed).

Files:

- `plugin.cpp` — the ported plugin source (Linux build).
- `plugin_win.cpp` — the unmodified upstream Windows source, kept as reference.
- `pose_core.hpp` — upstream pose/retarget core; only the file-open call
  (`_wfopen_s`) was replaced by a portable `wfopen_utf8`.
- `win_compat.hpp`, `win_compat.cpp` — small Win32 compatibility layer:
  types, SEH macros (`VISE_SEH_TRY` / `VISE_SEH_EXCEPT` replaced `__try` /
  `__except`), threads, case-preserving wide-path file open, and the
  `VISE_GAME_CALL` (`ms_abi`) macro used for game function hooks.
- `music_pulse.inc` — PulseAudio replacement for the XAudio2 music player
  (software volume, intro + loop, pausing, same public API).
- `LICENSE.VI-EMOTES` — upstream MIT license.

What changed against the Windows source:

- Game function hooks use `__attribute__((ms_abi))` and the Linux `EntryHook`
  implementation in the patched VISE core.
- SEH `__try` / `__except` blocks use a `sigsetjmp`-based guard
  (`VISE_SEH_TRY` / `VISE_SEH_EXCEPT`).
- The Windows mouse-wheel hook thread is not started; mouse wheel page
  switching is still available with `,` `.` / `PgUp` `PgDn` and controller
  bumpers, and mouse buttons work through VISE's X11 input fallback.
- Paths are built with `/` separators, and the plugin finds its own folder
  (for `.vian` clips and music) with `dladdr`.
- XAudio2 music playback is replaced by PulseAudio (`libpulse-simple`).

Build command (also run by `../../build.sh`):

```
g++ -std=c++20 -O2 -g -fPIC -shared -fvisibility=hidden \
    -I<patch>/VISE/sdk/include -I. \
    plugin.cpp win_compat.cpp -o libvi-emotes-pose.so \
    -lpulse-simple -lpulse -ldl -lpthread
```
