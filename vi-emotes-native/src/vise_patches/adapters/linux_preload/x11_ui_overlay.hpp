#pragma once

#include <vise_luau.h>

#include <functional>
#include <string>

namespace vise_linux_ui {

// Starts the X11 screen overlay. The overlay thread calls `render_cb` once per
// frame after it clears the frame buffer. Draw calls made from inside
// `render_cb` (through the bridge) are drawn into that frame and copied to the
// game screen. Returns false when X11 or an ARGB visual is not available.
bool start(const std::string& asset_root, std::function<void()> render_cb);
void stop();

// Fills the VISE Luau UI bridge with the overlay's callbacks. Bind it with
// vise_luau_set_ui_bridge() after the Luau plugin has loaded.
void fill_bridge(vise_luau_ui_bridge_v1& bridge);
void log_line(const char* fmt, ...);

} // namespace vise_linux_ui
