#include "ui/McGui.h"

#include "atlas/Strings.h"
#include "gfx/DX11Hook.h"
#include "ui/PixelIcons.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace atlas::client::mc {

namespace {

float g_u    = 2.0f;
bool  g_java = false;

ImU32 rgba(std::uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }
float px() { return std::max(1.0f, std::round(g_u)); } // one GUI pixel, whole screen pixels

// OreUI-like colours (Bedrock's newer screens): flat faces, a dark outline and a
// darker strip along the bottom that makes a button look raised.
constexpr ImU32 kOutline = IM_COL32(30, 30, 31, 255);
constexpr ImU32 kWhite   = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kInk     = IM_COL32(30, 30, 31, 255);

struct Look {
    ImU32 face, hover, depth, text;
};
constexpr Look kSecondary{IM_COL32(208, 209, 212, 255), IM_COL32(236, 236, 238, 255), IM_COL32(88, 88, 90, 255), kInk};
constexpr Look kPrimary{IM_COL32(60, 133, 39, 255), IM_COL32(74, 160, 50, 255), IM_COL32(29, 77, 19, 255), kWhite};
constexpr Look kDark{IM_COL32(72, 73, 74, 255), IM_COL32(92, 93, 95, 255), IM_COL32(39, 40, 41, 255), kWhite};
constexpr Look kDisabled{IM_COL32(72, 73, 74, 255), IM_COL32(72, 73, 74, 255), IM_COL32(49, 50, 51, 255), IM_COL32(140, 141, 144, 255)};

// A button like those of Java Edition: a black (hovered: white) outline, a light top and left
// edge, a dark bottom and a slightly uneven stone face. As in MiniHUD's Java style; no game texture is used.
void javaButton(ImDrawList* dl, ImVec2 a, ImVec2 b, bool dark, bool hovered) {
    float const p = px();
    dl->AddRectFilled(a, b, hovered ? kWhite : IM_COL32(0, 0, 0, 255));
    ImVec2 const ia{a.x + p, a.y + p}, ib{b.x - p, b.y - p};
    if (ib.x <= ia.x || ib.y <= ia.y) return;
    if (dark) {
        dl->AddRectFilled(ia, ib, IM_COL32(44, 44, 44, 255));
        dl->AddRectFilled({ia.x, ib.y - p}, ib, IM_COL32(36, 36, 36, 255));
        return;
    }
    dl->AddRectFilled(ia, ib, hovered ? IM_COL32(124, 124, 124, 255) : IM_COL32(111, 111, 111, 255));
    int const w = static_cast<int>((ib.x - ia.x) / p), h = static_cast<int>((ib.y - ia.y) / p);
    if (w >= 24 && h >= 10) { // the same few specks every frame, from the button's size
        auto seed = static_cast<std::uint32_t>(w) * 2654435761u + 12345u;
        for (int i = 0, n = std::min(40, w * h / 70); i < n; ++i) {
            seed           = seed * 1664525u + 1013904223u;
            float const sw = static_cast<float>(2 + ((seed >> 28) & 3));
            float const x  = ia.x + p * static_cast<float>(1 + (seed >> 8) % static_cast<std::uint32_t>(w - 7));
            float const y  = ia.y + p * static_cast<float>(1 + (seed >> 20) % static_cast<std::uint32_t>(h - 4));
            dl->AddRectFilled({x, y}, {x + sw * p, y + p}, (seed & 0x80) ? IM_COL32(255, 255, 255, 18) : IM_COL32(0, 0, 0, 22));
        }
    }
    dl->AddRectFilled(ia, {ib.x, ia.y + p}, IM_COL32(170, 170, 170, 255));
    dl->AddRectFilled(ia, {ia.x + p, ib.y}, IM_COL32(170, 170, 170, 255));
    dl->AddRectFilled({ia.x, ib.y - 2 * p}, ib, IM_COL32(86, 86, 86, 255));
}

// Draws a raised button body; returns how far its content moves down (pressed).
float bevel(ImDrawList* dl, ImVec2 a, ImVec2 b, Look const& look, bool hovered, bool pressed) {
    float const p = px(), d = 2 * p;
    if (g_java) {
        javaButton(dl, a, b, &look == &kDisabled, hovered);
        return 0;
    }
    dl->AddRectFilled(a, b, kOutline);
    ImVec2 const ia{a.x + p, a.y + p}, ib{b.x - p, b.y - p};
    ImU32 const  face = hovered ? look.hover : look.face;
    if (pressed) {
        dl->AddRectFilled({ia.x, ia.y + d}, ib, face);
        return d * 0.5f;
    }
    dl->AddRectFilled(ia, {ib.x, ib.y - d}, face);
    dl->AddRectFilled({ia.x, ib.y - d}, ib, look.depth);
    dl->AddRectFilled(ia, {ib.x, ia.y + p}, IM_COL32(255, 255, 255, 48)); // a faint light edge on top
    return -d * 0.5f;
}

// The label of a button with this look.
ImU32 labelColor(Look const& look) { return !g_java ? look.text : &look == &kDisabled ? IM_COL32(160, 160, 160, 255) : kWhite; }

// Pixel letters are only drawn at whole multiples of their size, or they blur.
float snap(float size) {
    if (size <= 0) return fontSize();
    if (!g_java) return size;
    if (g_u < 3) return size >= fontSize() * 0.74f ? fontSize() : size; // half the size could not be read
    return 9 * std::max(1.0f, std::round(size / 9));
}

// Text as on the widgets: flat in Ore UI, with the drop shadow in Java.
void plain(ImDrawList* dl, ImVec2 pos, ImU32 col, char const* t, float size = 0) {
    if (g_java) text(dl, pos, col, t, false, size);
    else dl->AddText(font(), size > 0 ? size : fontSize(), pos, col, t);
}

// The y that centres a line between two others. (Java's letters take the upper 7 of its 9 pixels.)
float textTop(float y0, float y1, float size) { return std::round((y0 + y1 - size) * 0.5f + (g_java ? size / 9 * 0.5f : 0)); }

void centredLabel(ImDrawList* dl, ImVec2 a, ImVec2 b, char const* t, ImU32 col, float dy = 0) {
    float const pad = px() * 3;
    float const fs  = fitSize(t, b.x - a.x - pad * 2);
    ImVec2      ts  = textSize(t, fs);
    dl->PushClipRect({a.x + pad, a.y}, {b.x - pad, b.y}, true);
    float x = ts.x > b.x - a.x - pad * 2 ? a.x + pad : std::round((a.x + b.x - ts.x) * 0.5f);
    plain(dl, {x, textTop(a.y, b.y, fs) + dy}, col, t, fs);
    dl->PopClipRect();
}

// A settings row: the label on the left, clipped before the control at `right`.
void rowLabel(ImDrawList* dl, ImVec2 a, ImVec2 b, float right, char const* t, bool hovered) {
    if (hovered) dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 16));
    float const fs = fitSize(t, right - a.x - px() * 6);
    dl->PushClipRect(a, {right - px() * 3, b.y}, true);
    plain(dl, {std::round(a.x + px() * 3), std::round((a.y + b.y - fs) * 0.5f)}, kWhite, t, fs);
    dl->PopClipRect();
}

// "Label: value", as on Java's option buttons and sliders.
void javaOption(ImDrawList* dl, ImVec2 a, ImVec2 b, char const* lbl, char const* value) {
    centredLabel(dl, a, b, (std::string(lbl) + tr(Str::Colon) + value).c_str(), kWhite);
}

void maybeTip(char const* tip) {
    if (tip && *tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoSharedDelay))
        tooltip(tip);
}

void pushText() {
    ImGui::PushFont(font());
    ImGui::SetWindowFontScale(fontSize() / font()->FontSize);
}

std::unordered_map<ImGuiID, float> g_menuWidth;
float                              g_menuNeed = 0;
ImGuiID                            g_menuId   = 0;

} // namespace

void beginFrame(int setting, bool java) {
    ImVec2 ds  = ImGui::GetIO().DisplaySize;
    int    fit = std::max(1, static_cast<int>(std::min(ds.x / 320.0f, ds.y / 240.0f)));
    int    n   = setting > 0 ? std::min(setting, fit) : (fit >= 4 ? fit - 1 : fit);
    g_u        = static_cast<float>(std::clamp(n, 1, 6));
    g_java     = java;
    gfx::setUiStyle(java, static_cast<int>(g_u));
}

bool isJava() { return g_java; }

float u() { return g_u; }

ImFont* font(float size) {
    if (ImFont* f = gfx::uiFont(size > 0 ? size : fontSize())) return f;
    return ImGui::GetFont();
}

float fontSize() { return std::round(g_u * 9.0f); }

ImVec2 textSize(char const* t, float size) {
    size = snap(size);
    return font(size)->CalcTextSizeA(size, FLT_MAX, 0, t);
}

float fitSize(char const* t, float width, float size) {
    float const fs = snap(size);
    float const w  = textSize(t, fs).x;
    if (g_java && w > width && width > 0) {
        if (g_u < 3) return std::round(fs * 0.73f);
        float const least = 9 * std::max(1.0f, std::round(fs / 9 * 0.7f));
        float       s     = fs - 9;
        while (s > least && textSize(t, s).x > width) s -= 9;
        return std::max(s, least);
    }
    return w <= width || width <= 0 ? fs : std::max(std::floor(fs * width / w), std::round(fs * 0.7f));
}

void text(ImDrawList* dl, ImVec2 pos, ImU32 color, char const* t, bool centred, float size) {
    float const fs = snap(size);
    ImFont*     f  = font(fs);
    if (centred) pos.x = std::round(pos.x - textSize(t, fs).x * 0.5f);
    float const s = std::max(1.0f, std::round(fs / 9.0f));
    // Minecraft's shadow: the same text a quarter as bright, one pixel down-right
    ImU32 shadow = IM_COL32(((color >> IM_COL32_R_SHIFT) & 0xFF) / 4, ((color >> IM_COL32_G_SHIFT) & 0xFF) / 4,
                            ((color >> IM_COL32_B_SHIFT) & 0xFF) / 4, (color >> IM_COL32_A_SHIFT) & 0xFF);
    dl->AddText(f, fs, {pos.x + s, pos.y + s}, shadow, t);
    dl->AddText(f, fs, pos, color, t);
}

float hudSize() { return g_java ? 9 * std::clamp(g_u - 1, std::min(g_u, 2.0f), 3.0f) : ImGui::GetFontSize(); }

ImVec2 hudTextSize(char const* t) { return g_java ? font(hudSize())->CalcTextSizeA(hudSize(), FLT_MAX, 0, t) : ImGui::CalcTextSize(t); }

void hudText(ImDrawList* dl, ImVec2 pos, ImU32 color, char const* t) {
    if (!g_java) return icon::shadowText(dl, ImGui::GetFont(), ImGui::GetFontSize(), pos, color, t);
    float const fs = hudSize(), s = fs / 9;
    pos = {std::round(pos.x), std::round(pos.y)};
    dl->AddText(font(fs), fs, {pos.x + s, pos.y + s}, IM_COL32(40, 40, 40, 230), t);
    dl->AddText(font(fs), fs, pos, color, t);
}

bool beginScreen(char const* id, bool dim) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ds);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    bool open = ImGui::Begin(id, nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground
                                 | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    pushText();
    if (dim) ImGui::GetWindowDrawList()->AddRectFilled({0, 0}, ds, g_java ? IM_COL32(16, 16, 16, 216) : IM_COL32(49, 50, 51, 250));
    return open;
}

void endScreen() {
    ImGui::PopFont();
    ImGui::End();
}

namespace {
// The line between a Java screen's list and its header or footer.
void separator(ImDrawList* dl, float y) {
    float const w = ImGui::GetIO().DisplaySize.x, p = px();
    dl->AddRectFilled({0, y}, {w, y + p}, IM_COL32(255, 255, 255, 51));
    dl->AddRectFilled({0, y + p}, {w, y + 2 * p}, IM_COL32(0, 0, 0, 191));
}
} // namespace

void title(char const* t) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    auto*       dl = ImGui::GetWindowDrawList();
    float const h  = std::round(26 * g_u);
    if (g_java) { // only the text and a thin line
        text(dl, {ds.x * 0.5f, std::round(10 * g_u)}, kWhite, t, true);
        separator(dl, h);
        return;
    }
    // a header bar across the top, as OreUI screens have
    dl->AddRectFilled({0, 0}, {ds.x, h}, IM_COL32(72, 73, 74, 255));
    dl->AddRectFilled({0, h - 2 * px()}, {ds.x, h}, kOutline);
    plain(dl, {std::round(ds.x * 0.5f - textSize(t).x * 0.5f), std::round((h - 2 * px() - fontSize()) * 0.5f)}, kWhite, t);
}

void footer(float y) {
    ImVec2 const ds = ImGui::GetIO().DisplaySize;
    auto*        dl = ImGui::GetWindowDrawList();
    if (g_java) return separator(dl, y);
    dl->AddRectFilled({0, y}, ds, IM_COL32(72, 73, 74, 255));
    dl->AddRectFilled({0, y}, {ds.x, y + 2 * px()}, kOutline);
}

bool button(char const* id, char const* lbl, ImVec2 pos, ImVec2 size, bool enabled, char const* tip, bool primary) {
    ImGui::SetCursorScreenPos(pos);
    bool pressed = ImGui::InvisibleButton(id, size) && enabled;
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    auto* dl     = ImGui::GetWindowDrawList();
    Look const& look = !enabled ? kDisabled : primary ? kPrimary : kSecondary;
    float const dy   = bevel(dl, pos, {pos.x + size.x, pos.y + size.y}, look, hovered && enabled, enabled && ImGui::IsItemActive());
    centredLabel(dl, pos, {pos.x + size.x, pos.y + size.y}, lbl, labelColor(look), dy);
    maybeTip(tip);
    return pressed;
}

bool iconButton(char const* id, icon::Kind kind, ImVec2 pos, float size, char const* tip, bool enabled, bool active) {
    ImGui::SetCursorScreenPos(pos);
    bool pressed = ImGui::InvisibleButton(id, {size, size}) && enabled;
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    auto* dl     = ImGui::GetWindowDrawList();
    Look const& look = !enabled ? kDisabled : active ? kPrimary : kDark;
    float const dy   = bevel(dl, pos, {pos.x + size, pos.y + size}, look, hovered && enabled, enabled && ImGui::IsItemActive());
    pixel::draw(dl, kind, {pos.x + size * 0.5f, pos.y + size * 0.5f + dy}, std::max(1.0f, std::floor(size / 20.0f)), labelColor(look));
    maybeTip(tip);
    return pressed;
}

bool cycle(char const* id, char const* lbl, int& value, std::span<char const* const> names, ImVec2 pos, ImVec2 size, char const* tip) {
    int const n = static_cast<int>(names.size());
    if (n == 0) return false;
    value = std::clamp(value, 0, n - 1);
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    bool changed = false;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) value = (value + 1) % n, changed = true;
    else if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) value = (value + n - 1) % n, changed = true;
    bool  hovered = ImGui::IsItemHovered();
    auto* dl      = ImGui::GetWindowDrawList();
    float const p = px();
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    char const* v = names[static_cast<std::size_t>(value)];
    if (g_java) {
        javaButton(dl, pos, b, false, hovered);
        javaOption(dl, pos, b, lbl, v);
        maybeTip(tip);
        return changed;
    }
    // the value in a dropdown-like box on the right, the label on the left
    float const bw = std::clamp(textSize(v).x + 22 * p, size.x * 0.34f, size.x * 0.5f);
    ImVec2 const ba{b.x - bw, pos.y + p}, bb{b.x, b.y - p};
    rowLabel(dl, pos, b, ba.x, lbl, hovered);
    float const dy = bevel(dl, ba, bb, kDark, hovered, ImGui::IsItemActive());
    centredLabel(dl, ba, {bb.x - 8 * p, bb.y}, v, kWhite, dy);
    // a small chevron pointing down
    float const cx = bb.x - 7 * p, cy = std::round((ba.y + bb.y) * 0.5f + dy - p);
    dl->AddTriangleFilled({cx - 3 * p, cy - p}, {cx + 3 * p, cy - p}, {cx, cy + 2 * p}, IM_COL32(208, 209, 212, 255));
    maybeTip(tip);
    return changed;
}

bool toggle(char const* id, char const* lbl, bool& value, ImVec2 pos, ImVec2 size, char const* tip) {
    ImGui::SetCursorScreenPos(pos);
    bool const clicked = ImGui::InvisibleButton(id, size);
    if (clicked) value = !value;
    bool const  hovered = ImGui::IsItemHovered();
    auto*       dl      = ImGui::GetWindowDrawList();
    float const p       = px();
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    if (g_java) {
        javaButton(dl, pos, b, false, hovered);
        javaOption(dl, pos, b, lbl, value ? tr(Str::On) : tr(Str::Off));
        maybeTip(tip);
        return clicked;
    }
    // a switch on the right: green with "I" when on, grey with "O" when off
    float const th = std::round(size.y * 0.6f), tw = std::round(th * 2.0f);
    ImVec2 const ta{b.x - tw - p, std::round(pos.y + (size.y - th) * 0.5f)}, tb{b.x - p, ta.y + th};
    rowLabel(dl, pos, b, ta.x, lbl, hovered);
    dl->AddRectFilled(ta, tb, kOutline);
    dl->AddRectFilled({ta.x + p, ta.y + p}, {tb.x - p, tb.y - p}, value ? kPrimary.face : IM_COL32(88, 89, 90, 255));
    float const half = tw * 0.5f, mx = value ? ta.x + half * 0.5f : ta.x + half * 1.5f, my = (ta.y + tb.y) * 0.5f;
    if (value) dl->AddRectFilled({std::round(mx - p * 0.5f), std::round(my - th * 0.22f)}, {std::round(mx + p * 0.5f) + 1, std::round(my + th * 0.22f)}, kWhite);
    else dl->AddRect({std::round(mx - th * 0.2f), std::round(my - th * 0.2f)}, {std::round(mx + th * 0.2f), std::round(my + th * 0.2f)}, IM_COL32(208, 209, 212, 255), 0, 0, p);
    float const kx = value ? tb.x - half - p : ta.x - p;
    bevel(dl, {kx, ta.y - p}, {kx + half + 2 * p, tb.y + p}, kSecondary, hovered, false);
    maybeTip(tip);
    return clicked;
}

bool slider(char const* id, char const* lbl, float& value, float lo, float hi, char const* format, ImVec2 pos, ImVec2 size, bool logarithmic,
            char const* tip) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size);
    bool const  hovered = ImGui::IsItemHovered();
    float const p       = px();
    float const kw = (g_java ? 8 : 6) * p, kh = std::round(size.y * 0.42f), side = g_java ? 0 : p * 3;
    float const x0 = pos.x + side + kw * 0.5f, x1 = pos.x + size.x - side - kw * 0.5f; // where the knob's middle can go
    bool        changed = false;
    if (ImGui::IsItemActive()) {
        float t = std::clamp((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.0f, 1.0f);
        float v = logarithmic ? lo * std::pow(hi / lo, t) : lo + (hi - lo) * t;
        if (v != value) value = v, changed = true;
    }
    float t = logarithmic ? std::log(value / lo) / std::log(hi / lo) : (value - lo) / (hi - lo);
    t       = std::clamp(t, 0.0f, 1.0f);
    auto* dl = ImGui::GetWindowDrawList();
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    char v[48];
    std::snprintf(v, sizeof(v), format, value);
    if (g_java) { // the text lies over the track and its knob
        bool const hot = hovered || ImGui::IsItemActive();
        javaButton(dl, pos, b, true, false);
        float const left = std::round(x0 + t * (x1 - x0) - kw * 0.5f);
        javaButton(dl, {left, pos.y}, {left + kw, b.y}, false, hot);
        javaOption(dl, pos, b, lbl, v);
        maybeTip(tip);
        return changed;
    }
    if (hovered || ImGui::IsItemActive()) dl->AddRectFilled(pos, b, IM_COL32(255, 255, 255, 16));
    // label and value on the first line
    float const fs = fontSize();
    float const vw = textSize(v).x;
    dl->PushClipRect(pos, {b.x - vw - p * 6, b.y}, true);
    float const ls = fitSize(lbl, size.x - vw - p * 9);
    plain(dl, {std::round(pos.x + p * 3), std::round(pos.y + p + (fs - ls) * 0.5f)}, kWhite, lbl, ls);
    dl->PopClipRect();
    plain(dl, {std::round(b.x - p * 3 - vw), std::round(pos.y + p)}, IM_COL32(208, 209, 212, 255), v);
    // the track below: green up to the knob
    float const ty = std::round(pos.y + p + fs + (size.y - p - fs) * 0.5f);
    float const kx = std::round(x0 + t * (x1 - x0));
    dl->AddRectFilled({x0 - kw * 0.5f, ty - 2 * p}, {x1 + kw * 0.5f, ty + 2 * p}, kOutline);
    dl->AddRectFilled({x0 - kw * 0.5f + p, ty - p}, {x1 + kw * 0.5f - p, ty + p}, IM_COL32(88, 89, 90, 255));
    dl->AddRectFilled({x0 - kw * 0.5f + p, ty - p}, {kx, ty + p}, kPrimary.face);
    bevel(dl, {std::round(kx - kw * 0.5f), std::round(ty - kh * 0.5f)}, {std::round(kx + kw * 0.5f), std::round(ty + kh * 0.5f)}, kSecondary,
          hovered || ImGui::IsItemActive(), false);
    (void)fs;
    maybeTip(tip);
    return changed;
}

bool sliderInt(char const* id, char const* lbl, int& value, int lo, int hi, char const* format, ImVec2 pos, ImVec2 size, char const* tip) {
    float f = static_cast<float>(value);
    char  fmt[32];
    std::snprintf(fmt, sizeof(fmt), "%s", format);
    // the int format becomes a float one with no decimals
    std::string ff = fmt;
    if (auto i = ff.find("%d"); i != std::string::npos) ff.replace(i, 2, "%.0f");
    if (!slider(id, lbl, f, static_cast<float>(lo), static_cast<float>(hi), ff.c_str(), pos, size, false, tip)) return false;
    int nv = static_cast<int>(std::lround(f));
    if (nv == value) return false;
    value = nv;
    return true;
}

namespace {
float g_fieldOldScale = 1.0f;
void pushField(ImVec2 dims) {
    float const p = px();
    // fields can sit in any window: use the UI font at the UI size, restore afterwards
    g_fieldOldScale = ImGui::GetCurrentWindow()->FontWindowScale;
    ImGui::PushFont(font());
    ImGui::SetWindowFontScale(fontSize() / font()->FontSize);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {p * 4, std::max(0.0f, (dims.y - fontSize()) * 0.5f)});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, p);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, g_java ? IM_COL32(0, 0, 0, 255) : IM_COL32(30, 30, 31, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, g_java ? IM_COL32(0, 0, 0, 255) : IM_COL32(39, 40, 41, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, g_java ? IM_COL32(0, 0, 0, 255) : IM_COL32(30, 30, 31, 255));
    ImGui::PushStyleColor(ImGuiCol_Border, g_java ? IM_COL32(160, 160, 160, 255) : IM_COL32(140, 141, 144, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(140, 141, 144, 255));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, g_java ? IM_COL32(46, 107, 229, 220) : IM_COL32(60, 133, 39, 200));
}
void popField(ImVec2 pos, ImVec2 dims) {
    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar(3);
    ImGui::PopFont();
    ImGui::SetWindowFontScale(g_fieldOldScale);
    if (ImGui::IsItemActive()) {
        float const p = px();
        ImGui::GetWindowDrawList()->AddRect(pos, {pos.x + dims.x, pos.y + dims.y}, IM_COL32_WHITE, 0, 0, p);
    }
}
} // namespace

bool textField(char const* id, char* buffer, std::size_t size, ImVec2 pos, ImVec2 dims, char const* hint, bool focus, int flags) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::SetNextItemWidth(dims.x);
    pushField(dims);
    if (focus) ImGui::SetKeyboardFocusHere();
    bool enter = ImGui::InputTextWithHint(id, hint ? hint : "", buffer, size, flags | ImGuiInputTextFlags_EnterReturnsTrue);
    popField(pos, dims);
    return enter;
}

bool intField(char const* id, int& value, ImVec2 pos, ImVec2 dims) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::SetNextItemWidth(dims.x);
    pushField(dims);
    bool changed = ImGui::InputScalar(id, ImGuiDataType_S32, &value, nullptr, nullptr, "%d");
    popField(pos, dims);
    return changed;
}

void label(char const* t, ImVec2 pos) { plain(ImGui::GetWindowDrawList(), pos, IM_COL32(208, 209, 212, 255), t); }

void tooltip(char const* t) {
    auto*        dl = ImGui::GetForegroundDrawList();
    ImVec2 const ds = ImGui::GetIO().DisplaySize;
    ImVec2       m  = ImGui::GetIO().MousePos;
    float const  p  = px();
    // long explanations wrap instead of running off the screen
    float const  wrap = std::min(ds.x * 0.6f, 260 * g_u);
    ImVec2       ts   = font()->CalcTextSizeA(fontSize(), FLT_MAX, wrap, t);
    ImVec2       a{m.x + 12 * g_u, m.y - 12 * g_u};
    ImVec2       size{ts.x + 8 * p, ts.y + 8 * p};
    if (a.x + size.x > ds.x) a.x = std::max(0.0f, m.x - 12 * g_u - size.x);
    a.y = std::clamp(a.y, 0.0f, std::max(0.0f, ds.y - size.y));
    ImVec2 b{a.x + size.x, a.y + size.y};
    if (g_java) { // nearly black, with a purple frame that fades downwards
        ImU32 const bg = IM_COL32(16, 0, 16, 240), top = IM_COL32(80, 0, 255, 80), low = IM_COL32(40, 0, 127, 80);
        dl->AddRectFilled({a.x + p, a.y}, {b.x - p, b.y}, bg);
        dl->AddRectFilled({a.x, a.y + p}, {a.x + p, b.y - p}, bg);
        dl->AddRectFilled({b.x - p, a.y + p}, {b.x, b.y - p}, bg);
        dl->AddRectFilled({a.x + p, a.y + p}, {b.x - p, a.y + 2 * p}, top);
        dl->AddRectFilled({a.x + p, b.y - 2 * p}, {b.x - p, b.y - p}, low);
        dl->AddRectFilledMultiColor({a.x + p, a.y + 2 * p}, {a.x + 2 * p, b.y - 2 * p}, top, top, low, low);
        dl->AddRectFilledMultiColor({b.x - 2 * p, a.y + 2 * p}, {b.x - p, b.y - 2 * p}, top, top, low, low);
        dl->AddText(font(), fontSize(), {a.x + 5 * p, a.y + 5 * p}, IM_COL32(63, 63, 63, 255), t, nullptr, wrap);
        dl->AddText(font(), fontSize(), {a.x + 4 * p, a.y + 4 * p}, kWhite, t, nullptr, wrap);
        return;
    }
    // a dark box with a light grey outline
    dl->AddRectFilled(a, b, IM_COL32(140, 141, 144, 255));
    dl->AddRectFilled({a.x + p, a.y + p}, {b.x - p, b.y - p}, IM_COL32(30, 30, 31, 245));
    dl->AddText(font(), fontSize(), {a.x + 4 * p, a.y + 4 * p}, kWhite, t, nullptr, wrap);
}

namespace {
ImVec2 g_listOrigin;
}

bool beginList(char const* id, ImVec2 pos, ImVec2 size) {
    ImGui::SetCursorScreenPos(pos);
    float const p = px();
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6 * p);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, g_java ? IM_COL32(0, 0, 0, 255) : IM_COL32(30, 30, 31, 160));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, g_java ? IM_COL32(192, 192, 192, 255) : IM_COL32(140, 141, 144, 255));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, IM_COL32(208, 209, 212, 255));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, IM_COL32(208, 209, 212, 255));
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::SetWindowFontScale(fontSize() / font()->FontSize);
    // the wheel moves about a row and a half per notch (ImGui's default is much less here)
    float const wheel = ImGui::GetIO().MouseWheel;
    if (wheel != 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
        ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - wheel * 36 * g_u, 0.0f, ImGui::GetScrollMaxY()));
    g_listOrigin = ImGui::GetCursorScreenPos();
    return open;
}

ImVec2 listOrigin() { return g_listOrigin; }

void endList(float contentHeight) {
    ImGui::SetCursorScreenPos(g_listOrigin);
    ImGui::Dummy({1, contentHeight});
    ImGui::EndChild();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(3);
}

bool swatch(char const* id, std::uint32_t rgb, ImVec2 pos, float size, bool selected) {
    ImGui::SetCursorScreenPos(pos);
    bool  pressed = ImGui::InvisibleButton(id, {size, size});
    bool  hovered = ImGui::IsItemHovered();
    auto* dl      = ImGui::GetWindowDrawList();
    float const p = px();
    dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, selected ? IM_COL32_WHITE : hovered ? IM_COL32(208, 209, 212, 255) : kOutline);
    float in = selected ? p * 2 : p;
    dl->AddRectFilled({pos.x + in, pos.y + in}, {pos.x + size - in, pos.y + size - in}, rgba(rgb));
    return pressed;
}

void openMenu(char const* id) { ImGui::OpenPopup(id); }

bool beginMenu(char const* id, char const* ttl, std::uint32_t titleRgb) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(0, 0, 0, 0));
    bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (!open) return false;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    pushText();
    g_menuId   = ImGui::GetID(id);
    g_menuNeed = ttl ? textSize(ttl).x + 12 * px() : 0;
    if (ttl) {
        float const w  = std::max(g_menuWidth[g_menuId], 120 * g_u);
        float const rh = 12 * g_u;
        ImVec2      a  = ImGui::GetCursorScreenPos();
        auto*       dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, {a.x + w, a.y + rh}, rgba(titleRgb, 240));
        plain(dl, {std::round(a.x + (w - textSize(ttl).x) * 0.5f), textTop(a.y, a.y + rh, fontSize())}, kWhite, ttl);
        ImGui::Dummy({w, rh});
    }
    return true;
}

bool menuItem(char const* lbl, bool enabled, bool keepOpen) {
    float const w  = std::max(g_menuWidth[g_menuId], 120 * g_u);
    float const rh = 12 * g_u;
    g_menuNeed     = std::max(g_menuNeed, textSize(lbl).x + 12 * px());
    ImVec2 a       = ImGui::GetCursorScreenPos();
    ImGui::PushID(lbl);
    bool clicked = ImGui::InvisibleButton("##item", {w, rh}) && enabled;
    ImGui::PopID();
    bool  hovered = ImGui::IsItemHovered() && enabled;
    auto* dl      = ImGui::GetWindowDrawList();
    if (g_java) {
        dl->AddRectFilled(a, {a.x + w, a.y + rh}, IM_COL32(0, 0, 0, 224));
        if (hovered) dl->AddRectFilled(a, {a.x + w, a.y + rh}, IM_COL32(255, 255, 255, 64));
    } else {
        dl->AddRectFilled(a, {a.x + w, a.y + rh}, hovered ? IM_COL32(72, 73, 74, 250) : IM_COL32(49, 50, 51, 245));
        dl->AddRectFilled({a.x, a.y}, {a.x + w, a.y + px()}, kOutline);
    }
    plain(dl, {std::round(a.x + (w - textSize(lbl).x) * 0.5f), textTop(a.y, a.y + rh, fontSize())},
          enabled ? kWhite : IM_COL32(140, 141, 144, 255), lbl);
    if (clicked && !keepOpen) ImGui::CloseCurrentPopup();
    return clicked;
}

void menuSeparator() {
    float const w = std::max(g_menuWidth[g_menuId], 120 * g_u);
    ImVec2      a = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(a, {a.x + w, a.y + 2 * px()}, g_java ? IM_COL32(96, 96, 96, 224) : kOutline);
    ImGui::Dummy({w, 2 * px()});
}

void endMenu() {
    g_menuWidth[g_menuId] = std::max(g_menuNeed, 120 * g_u);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}

} // namespace atlas::client::mc
