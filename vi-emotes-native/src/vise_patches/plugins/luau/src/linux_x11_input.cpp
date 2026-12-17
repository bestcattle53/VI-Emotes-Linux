#include "linux_x11_input.hpp"
#include "linux_evdev_input.hpp"

#if defined(__linux__)
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <unistd.h>
#include <mutex>

namespace vise::luau {
namespace {

std::mutex g_x11_input_mutex;
Display* g_x11_input_display = nullptr;
bool g_x11_input_failed = false;

Display* display_locked() noexcept
{
    if (g_x11_input_failed)
        return nullptr;
    if (g_x11_input_display == nullptr) {
        g_x11_input_display = XOpenDisplay(nullptr);
        if (g_x11_input_display == nullptr) {
            g_x11_input_failed = true;
            return nullptr;
        }
    }
    return g_x11_input_display;
}

bool process_has_focus_locked(Display* display) noexcept
{
    Window focus = 0;
    int revert = 0;
    XGetInputFocus(display, &focus, &revert);
    if (focus == 0 || focus == PointerRoot || focus == None)
        return false;
    const Atom pid_atom = XInternAtom(display, "_NET_WM_PID", True);
    if (pid_atom == None)
        return true;
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long item_count = 0;
    unsigned long bytes_after = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, focus, pid_atom, 0, 1, False, XA_CARDINAL, &actual_type,
                           &actual_format, &item_count, &bytes_after, &data) != Success ||
        data == nullptr) {
        if (data != nullptr)
            XFree(data);
        return true;
    }
    long pid = -1;
    if (actual_format == 32 && item_count >= 1)
        pid = static_cast<long>(*reinterpret_cast<unsigned long*>(data));
    XFree(data);
    if (pid <= 0)
        return true;
    return pid == static_cast<long>(getpid());
}

bool keycode_down(const char keys[32], int keycode) noexcept
{
    if (keycode < 8 || keycode > 255)
        return false;
    const int byte = keycode / 8;
    const int bit = keycode % 8;
    return ((static_cast<unsigned char>(keys[byte]) >> bit) & 1u) != 0u;
}

} // namespace

bool x11_is_vk_down(int vk) noexcept
{
    if (vk < 0 || vk > 255)
        return false;
    std::lock_guard<std::mutex> lock(g_x11_input_mutex);
    Display* display = display_locked();
    if (display == nullptr)
        return false;
    if (!process_has_focus_locked(display))
        return false;

    const int evdev_code = vk_to_evdev_code(vk);
    if (evdev_code >= 0 && evdev_code >= 0x110) {
        Window root = DefaultRootWindow(display);
        Window root_return = 0, child_return = 0;
        int root_x = 0, root_y = 0, win_x = 0, win_y = 0;
        unsigned int mask = 0;
        if (!XQueryPointer(display, root, &root_return, &child_return, &root_x, &root_y, &win_x,
                           &win_y, &mask))
            return false;
        switch (evdev_code) {
        case 0x110: return (mask & Button1Mask) != 0;
        case 0x111: return (mask & Button2Mask) != 0;
        case 0x112: return (mask & Button3Mask) != 0;
        default: return false;
        }
    }

    char keys[32]{};
    XQueryKeymap(display, keys);
    if (evdev_code >= 0 && keycode_down(keys, evdev_code + 8))
        return true;
    const int secondary = vk_to_evdev_secondary_code(vk);
    if (secondary >= 0 && keycode_down(keys, secondary + 8))
        return true;
    return false;
}

} // namespace vise::luau

#else

namespace vise::luau {
bool x11_is_vk_down(int) noexcept { return false; }
} // namespace vise::luau

#endif
