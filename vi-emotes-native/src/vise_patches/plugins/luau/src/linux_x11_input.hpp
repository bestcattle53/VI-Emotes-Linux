#pragma once

namespace vise::luau {

// X11 fallback for vise.input keyboard/mouse state when Linux evdev devices
// are not readable (user not in the "input" group). Reads the X server keymap
// and pointer buttons, and only reports input while this process owns focus.
bool x11_is_vk_down(int vk) noexcept;

} // namespace vise::luau
