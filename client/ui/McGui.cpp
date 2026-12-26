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

float g_u = 2.0f;

ImU32 rgba(std::uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }
float px() { return std::max(1.0f, std::round(g_u)); } // one GUI pixel, whole screen pixels

constexpr ImU32 kOutline = IM_COL32(30, 30, 31, 255);
constexpr ImU32 kWhite   = IM_COL32(255, 255, 255, 255);

// A button like those of Java Edition: a black (hovered: white) outline, a light top and left
// edge, a dark bottom and a slightly uneven stone face. As in MiniHUD; no game texture is used.
void stoneButton(ImDrawList* dl, ImVec2 a, ImVec2 b, bool dark, bool hovered) {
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

// The label of a button.
ImU32 labelColor(bool enabled) { return enabled ? kWhite : IM_COL32(160, 160, 160, 255); }

// Pixel letters are only drawn at whole multiples of their size, or they blur.
float snap(float size) {
    if (size <= 0) return fontSize();
    if (g_u < 3) return size >= fontSize() * 0.74f ? fontSize() : size; // half the size could not be read
    return 9 * std::max(1.0f, std::round(size / 9));
}

// The y that centres a line between two others. (Java's letters take the upper 7 of its 9 pixels.)
float textTop(float y0, float y1, float size) { return std::round((y0 + y1 - size) * 0.5f + (size / 9 * 0.5f)); }

void centredLabel(ImDrawList* dl, ImVec2 a, ImVec2 b, char const* t, ImU32 col) {
    float const pad = px() * 3;
    float const fs  = fitSize(t, b.x - a.x - pad * 2);
    ImVec2      ts  = textSize(t, fs);
    dl->PushClipRect({a.x + pad, a.y}, {b.x - pad, b.y}, true);
    float x = ts.x > b.x - a.x - pad * 2 ? a.x + pad : std::round((a.x + b.x - ts.x) * 0.5f);
    text(dl, {x, textTop(a.y, b.y, fs)}, col, t, false, fs);
    dl->PopClipRect();
}

// "Label: value", as on Java's option buttons and sliders.
void optionLabel(ImDrawList* dl, ImVec2 a, ImVec2 b, char const* lbl, char const* value) {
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

void beginFrame(int setting, bool full) {
    ImVec2 ds  = ImGui::GetIO().DisplaySize;
    int    fit = std::max(1, static_cast<int>(std::min(ds.x / 320.0f, ds.y / 240.0f)));
    int    n   = setting > 0 ? std::min(setting, fit) : (fit >= 4 && !full ? fit - 1 : fit);
    g_u        = static_cast<float>(std::clamp(n, 1, 6));
    gfx::setUiScale(static_cast<int>(g_u));
}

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
    if (w > width && width > 0) {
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
    float const s = std::max(1.0f, std::round(fs / 18.0f)); // a light shadow: the letters are smooth
    // Minecraft's shadow: the same text a quarter as bright, down-right
    ImU32 shadow = IM_COL32(((color >> IM_COL32_R_SHIFT) & 0xFF) / 4, ((color >> IM_COL32_G_SHIFT) & 0xFF) / 4,
                            ((color >> IM_COL32_B_SHIFT) & 0xFF) / 4, (color >> IM_COL32_A_SHIFT) & 0xFF);
    dl->AddText(f, fs, {pos.x + s, pos.y + s}, shadow, t);
    dl->AddText(f, fs, pos, color, t);
}

float hudSize() { return 9 * std::clamp(g_u - 1, std::min(g_u, 2.0f), 3.0f); }

ImVec2 hudTextSize(char const* t) { return font(hudSize())->CalcTextSizeA(hudSize(), FLT_MAX, 0, t); }

void hudText(ImDrawList* dl, ImVec2 pos, ImU32 color, char const* t) {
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
    if (dim) ImGui::GetWindowDrawList()->AddRectFilled({0, 0}, ds, IM_COL32(16, 16, 16, 216));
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
    // only the text and a thin line
    text(dl, {ds.x * 0.5f, std::round(10 * g_u)}, kWhite, t, true);
    separator(dl, std::round(26 * g_u));
}

void footer(float y) {
    separator(ImGui::GetWindowDrawList(), y);
}

bool button(char const* id, char const* lbl, ImVec2 pos, ImVec2 size, bool enabled, char const* tip) {
    ImGui::SetCursorScreenPos(pos);
    bool pressed = ImGui::InvisibleButton(id, size) && enabled;
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    auto* dl     = ImGui::GetWindowDrawList();
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    stoneButton(dl, pos, b, !enabled, hovered && enabled);
    centredLabel(dl, pos, b, lbl, labelColor(enabled));
    maybeTip(tip);
    return pressed;
}

bool iconButton(char const* id, icon::Kind kind, ImVec2 pos, float size, char const* tip, bool enabled, bool active) {
    ImGui::SetCursorScreenPos(pos);
    bool pressed = ImGui::InvisibleButton(id, {size, size}) && enabled;
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    auto* dl     = ImGui::GetWindowDrawList();
    stoneButton(dl, pos, {pos.x + size, pos.y + size}, !enabled, hovered && enabled);
    pixel::draw(dl, kind, {pos.x + size * 0.5f, pos.y + size * 0.5f}, std::max(1.0f, std::floor(size / 20.0f)),
                enabled && active ? IM_COL32(255, 255, 85, 255) : labelColor(enabled));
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
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    char const* v = names[static_cast<std::size_t>(value)];
    stoneButton(dl, pos, b, false, hovered);
    optionLabel(dl, pos, b, lbl, v);
    maybeTip(tip);
    return changed;
}

bool toggle(char const* id, char const* lbl, bool& value, ImVec2 pos, ImVec2 size, char const* tip) {
    ImGui::SetCursorScreenPos(pos);
    bool const clicked = ImGui::InvisibleButton(id, size);
    if (clicked) value = !value;
    bool const  hovered = ImGui::IsItemHovered();
    auto*       dl      = ImGui::GetWindowDrawList();
    ImVec2 const b{pos.x + size.x, pos.y + size.y};
    stoneButton(dl, pos, b, false, hovered);
    optionLabel(dl, pos, b, lbl, value ? tr(Str::On) : tr(Str::Off));
    maybeTip(tip);
    return clicked;
}

bool slider(char const* id, char const* lbl, float& value, float lo, float hi, char const* format, ImVec2 pos, ImVec2 size, bool logarithmic,
            char const* tip) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, size);
    bool const  hovered = ImGui::IsItemHovered();
    float const p       = px();
    float const kw = 8 * p;
    float const x0 = pos.x + kw * 0.5f, x1 = pos.x + size.x - kw * 0.5f; // where the knob's middle can go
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
    // the text lies over the track and its knob
    bool const hot = hovered || ImGui::IsItemActive();
    stoneButton(dl, pos, b, true, false);
    float const left = std::round(x0 + t * (x1 - x0) - kw * 0.5f);
    stoneButton(dl, {left, pos.y}, {left + kw, b.y}, false, hot);
    optionLabel(dl, pos, b, lbl, v);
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
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(160, 160, 160, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(140, 141, 144, 255));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, IM_COL32(46, 107, 229, 220));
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

void label(char const* t, ImVec2 pos) { text(ImGui::GetWindowDrawList(), pos, IM_COL32(208, 209, 212, 255), t); }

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
    // nearly black, with a purple frame that fades downwards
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
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(192, 192, 192, 255));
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

bool dropDown(char const* id, char const* value, ImVec2 pos, float width) {
    float const  p = px();
    ImVec2 const b{pos.x + width, pos.y + 12 * p};
    ImGui::SetCursorScreenPos(pos);
    std::string const box = std::string(id) + "box";
    if (ImGui::InvisibleButton(box.c_str(), {width, 12 * p})) ImGui::OpenPopup(id);
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, b, ImGui::IsItemHovered() ? kWhite : IM_COL32(160, 160, 160, 255));
    dl->AddRectFilled({pos.x + p, pos.y + p}, {b.x - p, b.y - p}, IM_COL32(0, 0, 0, 255));
    centredLabel(dl, pos, b, value, kWhite);
    ImGui::SetNextWindowPos({pos.x, b.y});
    g_menuWidth[ImGui::GetID(id)] = width; // as wide as the box
    bool const open = beginMenu(id, nullptr);
    if (open) g_menuWidth[g_menuId] = g_menuNeed = width;
    return open;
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
        text(dl, {std::round(a.x + (w - textSize(ttl).x) * 0.5f), textTop(a.y, a.y + rh, fontSize())}, kWhite, ttl);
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
    dl->AddRectFilled(a, {a.x + w, a.y + rh}, IM_COL32(0, 0, 0, 224));
    if (hovered) dl->AddRectFilled(a, {a.x + w, a.y + rh}, IM_COL32(255, 255, 255, 64));
    text(dl, {std::round(a.x + (w - textSize(lbl).x) * 0.5f), textTop(a.y, a.y + rh, fontSize())},
          enabled ? kWhite : IM_COL32(140, 141, 144, 255), lbl);
    if (clicked && !keepOpen) ImGui::CloseCurrentPopup();
    return clicked;
}

void menuSeparator() {
    float const w = std::max(g_menuWidth[g_menuId], 120 * g_u);
    ImVec2      a = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(a, {a.x + w, a.y + 2 * px()}, IM_COL32(96, 96, 96, 224));
    ImGui::Dummy({w, 2 * px()});
}

void endMenu() {
    g_menuWidth[g_menuId] = std::max(g_menuNeed, 120 * g_u);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}

} // namespace atlas::client::mc
