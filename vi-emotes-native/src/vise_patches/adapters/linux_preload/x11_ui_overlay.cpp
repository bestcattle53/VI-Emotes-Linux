// X11 screen overlay and VISE Luau UI bridge for the native Linux VISE port.
//
// Renders the Luau `vise.ui` widgets on a transparent override-redirect X11
// window on top of the game. The window is click-through: the mod reads the
// keyboard, pad and mouse through VISE's Linux input backend.

#include "x11_ui_overlay.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "vendor/stb_image.h"
#include "vendor/stb_truetype.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <unistd.h>

namespace vise_linux_ui {
namespace {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

struct Texture {
    int w = 0, h = 0;
    std::vector<uint32_t> px; // premultiplied 0xAARRGGBB
};

struct Glyph {
    int w = 0, h = 0, xoff = 0, yoff = 0;
    std::vector<uint8_t> bmp;
};

struct Font {
    std::vector<uint8_t> data;
    stbtt_fontinfo info{};
    float scale = 1.0f;
    float ascent = 0.0f;
    float descent = 0.0f;
    float line_gap = 0.0f;
    float size_px = 20.0f;
    std::unordered_map<uint32_t, Glyph> glyphs;
};

struct Canvas {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
};

// ---- overlay state ---------------------------------------------------------

Display* g_dpy = nullptr;
Window g_win = 0;
GC g_gc = nullptr;
XImage* g_ximg = nullptr;
Visual* g_visual = nullptr;
int g_screen = 0;
int g_w = 0;
int g_h = 0;
std::vector<uint32_t> g_pixels;
std::atomic<bool> g_running{false};
std::thread g_thread;
bool g_mapped = false;
std::string g_asset_root;
std::function<void()> g_render_cb;
std::atomic<bool> g_frame_active{false};
std::vector<Rect> g_clip;
float g_clip_l = 0, g_clip_t = 0, g_clip_r = 0, g_clip_b = 0;

std::vector<std::shared_ptr<Font>> g_fonts; // index 0 is the default font
std::vector<uint32_t> g_font_stack;
std::unordered_map<std::string, std::shared_ptr<Texture>> g_textures;
std::unordered_map<uint32_t, std::shared_ptr<Canvas>> g_canvases;
uint32_t g_next_canvas_id = 1;

std::mutex g_log_mu;

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

int to8(float v) { return static_cast<int>(clamp01(v) * 255.0f + 0.5f); }

std::string asset_path(const char* p)
{
    std::string s = p ? p : "";
    for (char& c : s)
        if (c == '\\')
            c = '/';
    if (s.empty())
        return s;
    if (s[0] == '/')
        return s;
    std::string root = g_asset_root;
    if (!root.empty() && root.back() != '/')
        root += '/';
    return root + s;
}

// ---- framebuffer primitives -------------------------------------------------

inline void blend_over(int x, int y, uint32_t src_premul)
{
    if (x < 0 || y < 0 || x >= g_w || y >= g_h)
        return;
    if (x < g_clip_l || y < g_clip_t || x >= g_clip_r || y >= g_clip_b)
        return;
    const uint32_t sa = (src_premul >> 24) & 0xFFu;
    if (sa == 0u)
        return;
    uint32_t& dst = g_pixels[static_cast<size_t>(y) * static_cast<size_t>(g_w) + static_cast<size_t>(x)];
    if (sa >= 255u) {
        dst = src_premul;
        return;
    }
    const uint32_t da = (dst >> 24) & 0xFFu;
    const uint32_t dr = (dst >> 16) & 0xFFu;
    const uint32_t dg = (dst >> 8) & 0xFFu;
    const uint32_t db = dst & 0xFFu;
    const uint32_t inv = 255u - sa;
    const uint32_t sr = (src_premul >> 16) & 0xFFu;
    const uint32_t sg = (src_premul >> 8) & 0xFFu;
    const uint32_t sb = src_premul & 0xFFu;
    const uint32_t oa = sa + da * inv / 255u;
    uint32_t orr = sr + dr * inv / 255u;
    uint32_t og = sg + dg * inv / 255u;
    uint32_t ob = sb + db * inv / 255u;
    if (orr > 255u) orr = 255u;
    if (og > 255u) og = 255u;
    if (ob > 255u) ob = 255u;
    dst = (oa << 24) | (orr << 16) | (og << 8) | ob;
}

inline uint32_t premul(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(r * a / 255u) << 16) |
           (static_cast<uint32_t>(g * a / 255u) << 8) |
           static_cast<uint32_t>(b * a / 255u);
}

void fill_rounded(float fx, float fy, float fw, float fh, uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                  float radius, bool outline, float thickness)
{
    if (fw <= 0.0f || fh <= 0.0f || a == 0)
        return;
    const float x0 = std::max(fx, g_clip_l);
    const float y0 = std::max(fy, g_clip_t);
    const float x1 = std::min(fx + fw, g_clip_r);
    const float y1 = std::min(fy + fh, g_clip_b);
    if (x1 <= x0 || y1 <= y0)
        return;
    const int ix0 = std::max(0, static_cast<int>(std::floor(x0)));
    const int iy0 = std::max(0, static_cast<int>(std::floor(y0)));
    const int ix1 = std::min(g_w, static_cast<int>(std::ceil(x1)));
    const int iy1 = std::min(g_h, static_cast<int>(std::ceil(y1)));
    const float rad = std::min(std::min(radius, fw * 0.5f), fh * 0.5f);
    const float cx = fx + fw * 0.5f;
    const float cy = fy + fh * 0.5f;
    const float hx = fw * 0.5f - rad;
    const float hy = fh * 0.5f - rad;
    for (int y = iy0; y < iy1; ++y) {
        const float py = static_cast<float>(y) + 0.5f;
        for (int x = ix0; x < ix1; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float qx = std::fabs(px - cx) - hx;
            const float qy = std::fabs(py - cy) - hy;
            const float mx = std::max(qx, 0.0f);
            const float my = std::max(qy, 0.0f);
            const float d = std::sqrt(mx * mx + my * my) + std::min(std::max(qx, qy), 0.0f) - rad;
            float cov = 0.0f;
            if (!outline) {
                cov = std::clamp(0.5f - d, 0.0f, 1.0f);
            } else {
                const float half = std::max(thickness, 1.0f) * 0.5f;
                cov = std::clamp(0.5f - (std::fabs(d + half) - half), 0.0f, 1.0f);
            }
            if (cov <= 0.0f)
                continue;
            const uint8_t aa = static_cast<uint8_t>(std::clamp(a * cov + 0.5f, 0.0f, 255.0f));
            blend_over(x, y, premul(r, g, b, aa));
        }
    }
}

// ---- textures ---------------------------------------------------------------

std::shared_ptr<Texture> load_texture(const std::string& path)
{
    auto it = g_textures.find(path);
    if (it != g_textures.end())
        return it->second;
    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &comp, 4);
    if (!data) {
        g_textures[path] = nullptr;
        return nullptr;
    }
    auto t = std::make_shared<Texture>();
    t->w = w;
    t->h = h;
    t->px.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int i = 0; i < w * h; ++i) {
        const uint8_t r = data[i * 4 + 0], g = data[i * 4 + 1], b = data[i * 4 + 2], a = data[i * 4 + 3];
        t->px[static_cast<size_t>(i)] = premul(r, g, b, a);
    }
    stbi_image_free(data);
    g_textures[path] = t;
    return t;
}

void draw_texture(const Texture& t, float fx, float fy, float fw, float fh, float tr, float tg, float tb, float ta)
{
    if (t.w <= 0 || t.h <= 0 || fw <= 0.0f || fh <= 0.0f)
        return;
    ta = clamp01(ta);
    if (ta <= 0.0f)
        return;
    tr = clamp01(tr);
    tg = clamp01(tg);
    tb = clamp01(tb);
    int x0 = static_cast<int>(std::lround(fx));
    int y0 = static_cast<int>(std::lround(fy));
    int x1 = static_cast<int>(std::lround(fx + fw));
    int y1 = static_cast<int>(std::lround(fy + fh));
    x0 = std::max(x0, static_cast<int>(std::floor(g_clip_l)));
    y0 = std::max(y0, static_cast<int>(std::floor(g_clip_t)));
    x1 = std::min(x1, static_cast<int>(std::ceil(g_clip_r)));
    y1 = std::min(y1, static_cast<int>(std::ceil(g_clip_b)));
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    x1 = std::min(x1, g_w);
    y1 = std::min(y1, g_h);
    if (x1 <= x0 || y1 <= y0)
        return;
    const float dw = static_cast<float>(x1 - x0);
    const float dh = static_cast<float>(y1 - y0);
    auto sample = [&](int x, int y) -> uint32_t {
        const int cx = std::clamp(x, 0, t.w - 1);
        const int cy = std::clamp(y, 0, t.h - 1);
        return t.px[static_cast<size_t>(cy) * static_cast<size_t>(t.w) + static_cast<size_t>(cx)];
    };
    for (int y = y0; y < y1; ++y) {
        const float v = (static_cast<float>(y - y0) + 0.5f) / dh * static_cast<float>(t.h) - 0.5f;
        const int y_lo = std::max(0, static_cast<int>(std::floor(v)));
        const int y_hi = std::min(t.h - 1, y_lo + 1);
        const float fy_lerp = std::clamp(v - static_cast<float>(y_lo), 0.0f, 1.0f);
        for (int x = x0; x < x1; ++x) {
            const float u = (static_cast<float>(x - x0) + 0.5f) / dw * static_cast<float>(t.w) - 0.5f;
            const int x_lo = std::max(0, static_cast<int>(std::floor(u)));
            const int x_hi = std::min(t.w - 1, x_lo + 1);
            const float fx_lerp = std::clamp(u - static_cast<float>(x_lo), 0.0f, 1.0f);
            const uint32_t p00 = sample(x_lo, y_lo);
            const uint32_t p10 = sample(x_hi, y_lo);
            const uint32_t p01 = sample(x_lo, y_hi);
            const uint32_t p11 = sample(x_hi, y_hi);
            auto mix = [&](int shift) -> float {
                const float c00 = static_cast<float>((p00 >> shift) & 0xFFu);
                const float c10 = static_cast<float>((p10 >> shift) & 0xFFu);
                const float c01 = static_cast<float>((p01 >> shift) & 0xFFu);
                const float c11 = static_cast<float>((p11 >> shift) & 0xFFu);
                return (c00 * (1.0f - fx_lerp) + c10 * fx_lerp) * (1.0f - fy_lerp) +
                       (c01 * (1.0f - fx_lerp) + c11 * fx_lerp) * fy_lerp;
            };
            const float a = mix(24) * ta;
            if (a <= 0.5f)
                continue;
            const float r = mix(16) * tr * ta;
            const float g = mix(8) * tg * ta;
            const float b = mix(0) * tb * ta;
            const uint32_t sp = (static_cast<uint32_t>(std::clamp(a, 0.0f, 255.0f)) << 24) |
                                (static_cast<uint32_t>(std::clamp(r, 0.0f, 255.0f)) << 16) |
                                (static_cast<uint32_t>(std::clamp(g, 0.0f, 255.0f)) << 8) |
                                static_cast<uint32_t>(std::clamp(b, 0.0f, 255.0f));
            blend_over(x, y, sp);
        }
    }
}

// ---- fonts ------------------------------------------------------------------

bool load_font_file(const std::string& path, float size_px, std::shared_ptr<Font>& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.size() < 64)
        return false;
    auto f = std::make_shared<Font>();
    f->data = std::move(data);
    const int off = stbtt_GetFontOffsetForIndex(f->data.data(), 0);
    if (off < 0 || !stbtt_InitFont(&f->info, f->data.data(), off))
        return false;
    f->size_px = std::clamp(size_px, 6.0f, 128.0f);
    f->scale = stbtt_ScaleForPixelHeight(&f->info, f->size_px);
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(&f->info, &asc, &desc, &gap);
    f->ascent = static_cast<float>(asc) * f->scale;
    f->descent = static_cast<float>(desc) * f->scale;
    f->line_gap = static_cast<float>(gap) * f->scale;
    out = std::move(f);
    return true;
}

void load_default_font()
{
    static const char* candidates[] = {
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
    };
    for (const char* p : candidates) {
        std::shared_ptr<Font> f;
        if (load_font_file(p, 20.0f, f)) {
            g_fonts.push_back(std::move(f));
            return;
        }
    }
    g_fonts.push_back(nullptr);
}

const Glyph& glyph_for(Font& f, uint32_t cp)
{
    auto it = f.glyphs.find(cp);
    if (it != f.glyphs.end())
        return it->second;
    Glyph gl;
    unsigned char* bitmap = stbtt_GetCodepointBitmap(&f.info, 0.0f, f.scale, static_cast<int>(cp), &gl.w, &gl.h,
                                                     &gl.xoff, &gl.yoff);
    if (bitmap && gl.w > 0 && gl.h > 0) {
        gl.bmp.assign(bitmap, bitmap + static_cast<size_t>(gl.w) * static_cast<size_t>(gl.h));
    }
    if (bitmap)
        stbtt_FreeBitmap(bitmap, nullptr);
    return f.glyphs.emplace(cp, std::move(gl)).first->second;
}

std::vector<uint32_t> decode_utf8(const char* s)
{
    std::vector<uint32_t> out;
    if (!s)
        return out;
    const auto* p = reinterpret_cast<const uint8_t*>(s);
    while (*p) {
        uint32_t cp = 0;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xE0) == 0xC0 && p[1]) {
            cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F);
            p += 2;
        } else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
            cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            p += 3;
        } else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
            cp = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
            p += 4;
        } else {
            cp = '?';
            ++p;
        }
        if (cp == '\r')
            continue;
        out.push_back(cp);
    }
    return out;
}

Font* font_by_id(uint32_t id)
{
    if (id >= 1u && id <= g_fonts.size())
        return g_fonts[id - 1u].get();
    return nullptr;
}

Font* active_font()
{
    for (auto it = g_font_stack.rbegin(); it != g_font_stack.rend(); ++it) {
        if (Font* f = font_by_id(*it))
            return f;
    }
    return g_fonts.empty() ? nullptr : g_fonts[0].get();
}

void measure_with(Font* f, const std::vector<uint32_t>& cps, float& out_w, float& out_h)
{
    out_w = 0.0f;
    out_h = 0.0f;
    if (!f)
        return;
    int prev = 0;
    float widest = 0.0f;
    float w = 0.0f;
    int lines = 1;
    for (uint32_t cp : cps) {
        if (cp == '\n') {
            widest = std::max(widest, w);
            w = 0.0f;
            ++lines;
            prev = 0;
            continue;
        }
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&f->info, static_cast<int>(cp), &adv, &lsb);
        if (prev != 0)
            w += stbtt_GetCodepointKernAdvance(&f->info, prev, static_cast<int>(cp)) * f->scale;
        w += static_cast<float>(adv) * f->scale;
        prev = static_cast<int>(cp);
    }
    widest = std::max(widest, w);
    out_w = widest;
    out_h = (f->ascent - f->descent + f->line_gap) * static_cast<float>(lines);
}

void draw_text_with(Font* f, float fx, float fy, const char* text, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (!f || !text || a == 0)
        return;
    g_frame_active.store(true, std::memory_order_relaxed);
    const auto cps = decode_utf8(text);
    float pen_x = fx;
    float pen_y = fy + f->ascent;
    int prev = 0;
    for (uint32_t cp : cps) {
        if (cp == '\n') {
            pen_x = fx;
            pen_y += f->ascent - f->descent + f->line_gap;
            prev = 0;
            continue;
        }
        if (prev != 0)
            pen_x += stbtt_GetCodepointKernAdvance(&f->info, prev, static_cast<int>(cp)) * f->scale;
        const Glyph& gl = glyph_for(*f, cp);
        const int gx = static_cast<int>(std::floor(pen_x)) + gl.xoff;
        const int gy = static_cast<int>(std::floor(pen_y)) + gl.yoff;
        for (int y = 0; y < gl.h; ++y) {
            for (int x = 0; x < gl.w; ++x) {
                const uint8_t cov = gl.bmp[static_cast<size_t>(y) * static_cast<size_t>(gl.w) + static_cast<size_t>(x)];
                if (cov == 0)
                    continue;
                const uint8_t aa = static_cast<uint8_t>((static_cast<int>(a) * cov) / 255);
                blend_over(gx + x, gy + y, premul(r, g, b, aa));
            }
        }
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&f->info, static_cast<int>(cp), &adv, &lsb);
        pen_x += static_cast<float>(adv) * f->scale;
        prev = static_cast<int>(cp);
    }
}

void draw_line_impl(float x1, float y1, float x2, float y2, uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                    float thickness)
{
    const float half = std::max(thickness, 1.0f) * 0.5f;
    const int ix0 = std::max(0, static_cast<int>(std::floor(std::min(x1, x2) - half - 1.0f)));
    const int iy0 = std::max(0, static_cast<int>(std::floor(std::min(y1, y2) - half - 1.0f)));
    const int ix1 = std::min(g_w, static_cast<int>(std::ceil(std::max(x1, x2) + half + 1.0f)));
    const int iy1 = std::min(g_h, static_cast<int>(std::ceil(std::max(y1, y2) + half + 1.0f)));
    const float dx = x2 - x1, dy = y2 - y1;
    const float len2 = dx * dx + dy * dy;
    for (int y = iy0; y < iy1; ++y) {
        for (int x = ix0; x < ix1; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            float t = len2 > 1e-6f ? ((px - x1) * dx + (py - y1) * dy) / len2 : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const float cxp = x1 + dx * t;
            const float cyp = y1 + dy * t;
            const float d = std::sqrt((px - cxp) * (px - cxp) + (py - cyp) * (py - cyp));
            const float cov = std::clamp(half + 0.5f - d, 0.0f, 1.0f);
            if (cov <= 0.0f)
                continue;
            const uint8_t aa = static_cast<uint8_t>(std::clamp(a * cov + 0.5f, 0.0f, 255.0f));
            blend_over(x, y, premul(r, g, b, aa));
        }
    }
}

// ---- VISE Luau UI bridge ----------------------------------------------------

int VISE_CALL b_begin_window(void*, const char*, float, float, float, float, uint32_t)
{
    return 0;
}
void VISE_CALL b_end_window(void*) {}
void VISE_CALL b_text(void*, const char*) {}
int VISE_CALL b_button(void*, const char*) { return 0; }
int VISE_CALL b_checkbox(void*, const char*, int*) { return 0; }
int VISE_CALL b_slider_float(void*, const char*, float*, float, float) { return 0; }
int VISE_CALL b_slider_int(void*, const char*, int*, int, int) { return 0; }
void VISE_CALL b_separator(void*) {}
void VISE_CALL b_same_line(void*) {}
void VISE_CALL b_push_color(void*, uint32_t, float, float, float, float) {}
void VISE_CALL b_pop_color(void*, int) {}

void VISE_CALL b_draw_rect(void*, float x, float y, float w, float h, float r, float g, float b, float a,
                           float rounding)
{
    g_frame_active.store(true, std::memory_order_relaxed);
    fill_rounded(x, y, w, h, static_cast<uint8_t>(to8(r)), static_cast<uint8_t>(to8(g)),
                 static_cast<uint8_t>(to8(b)), static_cast<uint8_t>(to8(a)), rounding, false, 0.0f);
}

void VISE_CALL b_draw_text(void*, float x, float y, const char* text, float r, float g, float b, float a)
{
    draw_text_with(active_font(), x, y, text, static_cast<uint8_t>(to8(r)), static_cast<uint8_t>(to8(g)),
                   static_cast<uint8_t>(to8(b)), static_cast<uint8_t>(to8(a)));
}

void VISE_CALL b_draw_line(void*, float x1, float y1, float x2, float y2, float r, float g, float b, float a,
                           float thickness)
{
    g_frame_active.store(true, std::memory_order_relaxed);
    draw_line_impl(x1, y1, x2, y2, static_cast<uint8_t>(to8(r)), static_cast<uint8_t>(to8(g)),
                   static_cast<uint8_t>(to8(b)), static_cast<uint8_t>(to8(a)), thickness);
}

int VISE_CALL b_draw_image(void*, const char* path, float x, float y, float w, float h, float r, float g, float b,
                           float a)
{
    if (!path || !*path)
        return 0;
    const std::string full = asset_path(path);
    auto tex = load_texture(full);
    if (!tex)
        return 0;
    g_frame_active.store(true, std::memory_order_relaxed);
    draw_texture(*tex, x, y, w, h, r, g, b, a);
    return 1;
}

uint32_t VISE_CALL b_load_font(void*, const char* path, float size_px)
{
    if (!path || !*path)
        return 0u;
    std::shared_ptr<Font> f;
    if (!load_font_file(asset_path(path), size_px, f))
        return 0u;
    g_fonts.push_back(std::move(f));
    return static_cast<uint32_t>(g_fonts.size());
}

int VISE_CALL b_push_font(void*, uint32_t font_id)
{
    if (font_by_id(font_id) == nullptr)
        return 0;
    g_font_stack.push_back(font_id);
    return 1;
}

void VISE_CALL b_pop_font(void*)
{
    if (!g_font_stack.empty())
        g_font_stack.pop_back();
}

void VISE_CALL b_measure_text(void*, const char* text, uint32_t font_id, float* out_w, float* out_h)
{
    Font* f = font_by_id(font_id);
    if (!f)
        f = active_font();
    const auto cps = decode_utf8(text);
    float w = 0.0f, h = 0.0f;
    measure_with(f, cps, w, h);
    if (out_w)
        *out_w = w;
    if (out_h)
        *out_h = h;
}

void VISE_CALL b_draw_text_ex(void*, float x, float y, const char* text, float r, float g, float b, float a,
                              uint32_t font_id)
{
    Font* f = font_by_id(font_id);
    if (!f)
        f = active_font();
    draw_text_with(f, x, y, text, static_cast<uint8_t>(to8(r)), static_cast<uint8_t>(to8(g)),
                   static_cast<uint8_t>(to8(b)), static_cast<uint8_t>(to8(a)));
}

uint32_t VISE_CALL b_create_canvas(void*, uint32_t width, uint32_t height)
{
    if (width == 0u || height == 0u || width > 8192u || height > 8192u)
        return 0u;
    auto c = std::make_shared<Canvas>();
    c->w = static_cast<int>(width);
    c->h = static_cast<int>(height);
    c->px.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    const uint32_t id = g_next_canvas_id++;
    g_canvases[id] = std::move(c);
    return id;
}

int VISE_CALL b_update_canvas(void*, uint32_t canvas_id, const uint8_t* rgba, size_t byte_len, uint32_t stride_bytes)
{
    auto it = g_canvases.find(canvas_id);
    if (it == g_canvases.end() || !rgba)
        return 0;
    Canvas& c = *it->second;
    const size_t row = static_cast<size_t>(c.w) * 4u;
    const size_t stride = stride_bytes != 0u ? static_cast<size_t>(stride_bytes) : row;
    if (stride < row || byte_len < stride * static_cast<size_t>(c.h))
        return 0;
    for (int y = 0; y < c.h; ++y) {
        const uint8_t* src = rgba + stride * static_cast<size_t>(y);
        for (int x = 0; x < c.w; ++x) {
            c.px[static_cast<size_t>(y) * static_cast<size_t>(c.w) + static_cast<size_t>(x)] =
                premul(src[x * 4 + 0], src[x * 4 + 1], src[x * 4 + 2], src[x * 4 + 3]);
        }
    }
    return 1;
}

int VISE_CALL b_draw_canvas(void*, uint32_t canvas_id, float x, float y, float w, float h, float r, float g, float b,
                            float a)
{
    auto it = g_canvases.find(canvas_id);
    if (it == g_canvases.end())
        return 0;
    Texture t;
    t.w = it->second->w;
    t.h = it->second->h;
    t.px = it->second->px;
    g_frame_active.store(true, std::memory_order_relaxed);
    draw_texture(t, x, y, w, h, r, g, b, a);
    return 1;
}

void VISE_CALL b_destroy_canvas(void*, uint32_t canvas_id)
{
    g_canvases.erase(canvas_id);
}

void VISE_CALL b_get_viewport_size(void*, float* out_w, float* out_h)
{
    if (out_w)
        *out_w = static_cast<float>(g_w);
    if (out_h)
        *out_h = static_cast<float>(g_h);
}

void VISE_CALL b_push_clip_rect(void*, float x, float y, float w, float h)
{
    Rect r;
    r.x = std::max(x, g_clip_l);
    r.y = std::max(y, g_clip_t);
    r.w = std::min(x + w, g_clip_r) - r.x;
    r.h = std::min(y + h, g_clip_b) - r.y;
    if (r.w < 0.0f)
        r.w = 0.0f;
    if (r.h < 0.0f)
        r.h = 0.0f;
    g_clip_l = r.x;
    g_clip_t = r.y;
    g_clip_r = r.x + r.w;
    g_clip_b = r.y + r.h;
}

void VISE_CALL b_pop_clip_rect(void*)
{
    g_clip_l = 0.0f;
    g_clip_t = 0.0f;
    g_clip_r = static_cast<float>(g_w);
    g_clip_b = static_cast<float>(g_h);
}

void VISE_CALL b_draw_rect_outline(void*, float x, float y, float w, float h, float r, float g, float b, float a,
                                   float rounding, float thickness)
{
    g_frame_active.store(true, std::memory_order_relaxed);
    fill_rounded(x, y, w, h, static_cast<uint8_t>(to8(r)), static_cast<uint8_t>(to8(g)),
                 static_cast<uint8_t>(to8(b)), static_cast<uint8_t>(to8(a)), rounding, true, thickness);
}

// ---- render thread ----------------------------------------------------------

void render_thread_fn()
{
    while (g_running.load(std::memory_order_acquire)) {
        g_frame_active.store(false, std::memory_order_relaxed);
        if (!g_pixels.empty())
            std::memset(g_pixels.data(), 0, g_pixels.size() * sizeof(uint32_t));
        g_clip_l = 0.0f;
        g_clip_t = 0.0f;
        g_clip_r = static_cast<float>(g_w);
        g_clip_b = static_cast<float>(g_h);
        g_font_stack.clear();
        if (g_render_cb)
            g_render_cb();
        const bool active = g_frame_active.load(std::memory_order_relaxed);
        if (active) {
            if (!g_mapped) {
                XMapRaised(g_dpy, g_win);
                g_mapped = true;
            }
            if (g_ximg) {
                g_ximg->data = reinterpret_cast<char*>(g_pixels.data());
                XPutImage(g_dpy, g_win, g_gc, g_ximg, 0, 0, 0, 0, g_w, g_h);
            }
            XFlush(g_dpy);
        } else if (g_mapped) {
            XUnmapWindow(g_dpy, g_win);
            XFlush(g_dpy);
            g_mapped = false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}

} // namespace

void log_line(const char* fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lk(g_log_mu);
    FILE* f = std::fopen("/tmp/vise-ui.log", "a");
    if (f) {
        std::fputs(buf, f);
        std::fputc('\n', f);
        std::fclose(f);
    }
}

bool start(const std::string& asset_root, std::function<void()> render_cb)
{
    if (g_running.load())
        return true;
    g_asset_root = asset_root;
    g_render_cb = std::move(render_cb);
    g_textures.clear();
    g_fonts.clear();
    g_font_stack.clear();
    load_default_font();

    XInitThreads();
    g_dpy = XOpenDisplay(nullptr);
    if (!g_dpy) {
        const char* d = std::getenv("DISPLAY");
        if (d)
            g_dpy = XOpenDisplay(d);
    }
    if (!g_dpy) {
        log_line("X11 overlay: cannot open display; UI disabled");
        return false;
    }
    g_screen = DefaultScreen(g_dpy);
    const Window root = RootWindow(g_dpy, g_screen);
    g_w = DisplayWidth(g_dpy, g_screen);
    g_h = DisplayHeight(g_dpy, g_screen);

    XVisualInfo tmpl{};
    tmpl.screen = g_screen;
    tmpl.depth = 32;
    tmpl.c_class = TrueColor;
    int n = 0;
    XVisualInfo* vi = XGetVisualInfo(g_dpy, VisualScreenMask | VisualDepthMask | VisualClassMask, &tmpl, &n);
    if (!vi || n <= 0) {
        if (vi)
            XFree(vi);
        log_line("X11 overlay: no depth-32 TrueColor visual; UI disabled");
        XCloseDisplay(g_dpy);
        g_dpy = nullptr;
        return false;
    }
    g_visual = vi[0].visual;
    XFree(vi);

    const Colormap cmap = XCreateColormap(g_dpy, root, g_visual, AllocNone);
    XSetWindowAttributes attrs{};
    attrs.colormap = cmap;
    attrs.background_pixel = 0;
    attrs.border_pixel = 0;
    attrs.override_redirect = True;
    attrs.event_mask = 0;
    g_win = XCreateWindow(g_dpy, root, 0, 0, static_cast<unsigned>(g_w), static_cast<unsigned>(g_h), 0, 32,
                          InputOutput, g_visual,
                          CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect, &attrs);
    // Click-through: input goes to the game window underneath.
    XShapeCombineRectangles(g_dpy, g_win, ShapeInput, 0, 0, nullptr, 0, ShapeSet, Unsorted);
    XStoreName(g_dpy, g_win, "VI Emotes Overlay");
    g_gc = XCreateGC(g_dpy, g_win, 0, nullptr);
    g_pixels.assign(static_cast<size_t>(g_w) * static_cast<size_t>(g_h), 0u);
    g_ximg = XCreateImage(g_dpy, g_visual, 32, ZPixmap, 0, reinterpret_cast<char*>(g_pixels.data()),
                          static_cast<unsigned>(g_w), static_cast<unsigned>(g_h), 32,
                          static_cast<int>(g_w * 4));
    XFlush(g_dpy);
    g_mapped = false;
    log_line("X11 overlay ready: %dx%d", g_w, g_h);
    g_running.store(true, std::memory_order_release);
    g_thread = std::thread(render_thread_fn);
    return true;
}

void stop()
{
    if (!g_running.exchange(false))
        return;
    if (g_thread.joinable())
        g_thread.join();
    if (g_dpy && g_win) {
        XDestroyWindow(g_dpy, g_win);
        XCloseDisplay(g_dpy);
    }
    g_dpy = nullptr;
    g_win = 0;
    g_gc = nullptr;
    g_ximg = nullptr;
}

void fill_bridge(vise_luau_ui_bridge_v1& bridge)
{
    std::memset(&bridge, 0, sizeof(bridge));
    bridge.size = sizeof(vise_luau_ui_bridge_v1);
    bridge.ctx = nullptr;
    bridge.begin_window = &b_begin_window;
    bridge.end_window = &b_end_window;
    bridge.text = &b_text;
    bridge.button = &b_button;
    bridge.checkbox = &b_checkbox;
    bridge.slider_float = &b_slider_float;
    bridge.slider_int = &b_slider_int;
    bridge.separator = &b_separator;
    bridge.same_line = &b_same_line;
    bridge.push_color = &b_push_color;
    bridge.pop_color = &b_pop_color;
    bridge.draw_rect = &b_draw_rect;
    bridge.draw_text = &b_draw_text;
    bridge.draw_line = &b_draw_line;
    bridge.draw_image = &b_draw_image;
    bridge.load_font = &b_load_font;
    bridge.push_font = &b_push_font;
    bridge.pop_font = &b_pop_font;
    bridge.measure_text = &b_measure_text;
    bridge.draw_text_ex = &b_draw_text_ex;
    bridge.create_canvas = &b_create_canvas;
    bridge.update_canvas = &b_update_canvas;
    bridge.draw_canvas = &b_draw_canvas;
    bridge.destroy_canvas = &b_destroy_canvas;
    bridge.get_viewport_size = &b_get_viewport_size;
    bridge.push_clip_rect = &b_push_clip_rect;
    bridge.pop_clip_rect = &b_pop_clip_rect;
    bridge.draw_rect_outline = &b_draw_rect_outline;
}

} // namespace vise_linux_ui
