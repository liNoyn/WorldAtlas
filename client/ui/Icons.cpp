#include "ui/Icons.h"

#include <algorithm>
#include <cmath>

namespace atlas::client::icon {

namespace {
constexpr float kPi = 3.14159265f;
ImU32 const     kShadow = IM_COL32(0, 0, 0, 150);

ImVec2 add(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
} // namespace

void shadowText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, char const* text) {
    float o = std::max(1.0f, size / 14.0f);
    dl->AddText(font, size, {pos.x + o, pos.y + o}, IM_COL32(40, 40, 40, 230), text);
    dl->AddText(font, size, pos, color, text);
}

static void drawOne(ImDrawList* dl, Kind kind, ImVec2 c, float s, ImU32 col) {
    float const h = s * 0.5f, t = std::max(2.0f, s * 0.12f);
    switch (kind) {
    case Kind::Gear: {
        dl->AddCircle(c, h * 0.55f, col, 0, t * 1.4f);
        for (int i = 0; i < 8; ++i) {
            float  a = i * kPi / 4;
            ImVec2 d{std::cos(a), std::sin(a)};
            dl->AddLine(add(c, {d.x * h * 0.55f, d.y * h * 0.55f}), add(c, {d.x * h * 0.95f, d.y * h * 0.95f}), col, t * 1.6f);
        }
        dl->AddCircleFilled(c, h * 0.22f, IM_COL32(0, 0, 0, 0));
        break;
    }
    case Kind::ZoomIn:
        dl->AddLine({c.x - h * 0.7f, c.y}, {c.x + h * 0.7f, c.y}, col, t);
        dl->AddLine({c.x, c.y - h * 0.7f}, {c.x, c.y + h * 0.7f}, col, t);
        break;
    case Kind::ZoomOut: dl->AddLine({c.x - h * 0.7f, c.y}, {c.x + h * 0.7f, c.y}, col, t); break;
    case Kind::Export: // a picture frame with a downward arrow
        dl->AddRect({c.x - h * 0.8f, c.y - h * 0.45f}, {c.x + h * 0.8f, c.y + h * 0.5f}, col, 0, 0, t);
        dl->AddLine({c.x - h * 0.9f, c.y + h * 0.75f}, {c.x + h * 0.9f, c.y + h * 0.75f}, col, t);
        break;
    case Kind::Controls: // a door with an arrow going in
        dl->AddLine({c.x + h * 0.1f, c.y - h * 0.8f}, {c.x + h * 0.8f, c.y - h * 0.8f}, col, t);
        dl->AddLine({c.x + h * 0.8f, c.y - h * 0.8f}, {c.x + h * 0.8f, c.y + h * 0.8f}, col, t);
        dl->AddLine({c.x + h * 0.8f, c.y + h * 0.8f}, {c.x + h * 0.1f, c.y + h * 0.8f}, col, t);
        dl->AddLine({c.x - h * 0.85f, c.y}, {c.x + h * 0.35f, c.y}, col, t);
        dl->AddTriangleFilled({c.x - h * 0.9f, c.y}, {c.x - h * 0.45f, c.y - h * 0.4f}, {c.x - h * 0.45f, c.y + h * 0.4f}, col);
        break;
    case Kind::Grid:
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j) {
                ImVec2 p{c.x - h * 0.8f + i * h * 0.85f, c.y - h * 0.8f + j * h * 0.85f};
                dl->AddRect(p, {p.x + h * 0.75f, p.y + h * 0.75f}, col, 0, 0, t * 0.8f);
            }
        break;
    case Kind::Camera:
        dl->AddRect({c.x - h * 0.85f, c.y - h * 0.45f}, {c.x + h * 0.4f, c.y + h * 0.55f}, col, 2, 0, t);
        dl->AddTriangleFilled({c.x + h * 0.45f, c.y + h * 0.05f}, {c.x + h * 0.9f, c.y - h * 0.35f}, {c.x + h * 0.9f, c.y + h * 0.45f}, col);
        dl->AddCircleFilled({c.x - h * 0.6f, c.y - h * 0.75f}, h * 0.22f, col);
        dl->AddCircleFilled({c.x - h * 0.1f, c.y - h * 0.75f}, h * 0.22f, col);
        break;
    case Kind::Players: // a face
        dl->AddRect({c.x - h * 0.8f, c.y - h * 0.8f}, {c.x + h * 0.8f, c.y + h * 0.8f}, col, 2, 0, t);
        dl->AddRectFilled({c.x - h * 0.45f, c.y - h * 0.2f}, {c.x - h * 0.15f, c.y + h * 0.1f}, col);
        dl->AddRectFilled({c.x + h * 0.15f, c.y - h * 0.2f}, {c.x + h * 0.45f, c.y + h * 0.1f}, col);
        dl->AddLine({c.x - h * 0.35f, c.y + h * 0.45f}, {c.x + h * 0.35f, c.y + h * 0.45f}, col, t);
        break;
    case Kind::Waypoints: { // a banner
        ImVec2 pts[5] = {{c.x - h * 0.6f, c.y - h * 0.85f}, {c.x + h * 0.6f, c.y - h * 0.85f}, {c.x + h * 0.6f, c.y + h * 0.85f},
                         {c.x, c.y + h * 0.4f}, {c.x - h * 0.6f, c.y + h * 0.85f}};
        dl->AddConvexPolyFilled(pts, 3, col);
        dl->AddPolyline(pts, 5, col, ImDrawFlags_Closed, t);
        dl->AddTriangleFilled(pts[0], pts[2], pts[4], col);
        break;
    }
    case Kind::Dimension: // a portal frame
        dl->AddRect({c.x - h * 0.55f, c.y - h * 0.85f}, {c.x + h * 0.55f, c.y + h * 0.85f}, col, 1, 0, t);
        dl->AddRectFilled({c.x - h * 0.3f, c.y - h * 0.6f}, {c.x + h * 0.3f, c.y + h * 0.6f}, (col & 0x00FFFFFF) | 0x80000000);
        break;
    case Kind::Cave: // an arch
        dl->PathArcTo({c.x, c.y + h * 0.2f}, h * 0.7f, kPi, 2 * kPi, 12);
        dl->PathStroke(col, 0, t * 1.2f);
        dl->AddLine({c.x - h * 0.7f, c.y + h * 0.2f}, {c.x - h * 0.7f, c.y + h * 0.8f}, col, t * 1.2f);
        dl->AddLine({c.x + h * 0.7f, c.y + h * 0.2f}, {c.x + h * 0.7f, c.y + h * 0.8f}, col, t * 1.2f);
        break;
    case Kind::Menu:
        for (int i = -1; i <= 1; ++i) dl->AddLine({c.x - h * 0.75f, c.y + i * h * 0.55f}, {c.x + h * 0.75f, c.y + i * h * 0.55f}, col, t);
        break;
    case Kind::Goto: // a target: ring with four ticks
        dl->AddCircle(c, h * 0.55f, col, 24, t);
        dl->AddLine({c.x, c.y - h}, {c.x, c.y - h * 0.3f}, col, t);
        dl->AddLine({c.x, c.y + h * 0.3f}, {c.x, c.y + h}, col, t);
        dl->AddLine({c.x - h, c.y}, {c.x - h * 0.3f, c.y}, col, t);
        dl->AddLine({c.x + h * 0.3f, c.y}, {c.x + h, c.y}, col, t);
        break;
    }
}

void draw(ImDrawList* dl, Kind kind, ImVec2 c, float size, ImU32 color) {
    drawOne(dl, kind, {c.x + 1.5f, c.y + 1.5f}, size, kShadow);
    drawOne(dl, kind, c, size, color);
}

void compass(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    float const  h    = s * 0.5f;
    ImFont*      font = ImGui::GetFont();
    float const  fs   = s * 0.36f;
    // two crossing strokes, slightly rotated like a hand-drawn rose
    for (int pass = 0; pass < 2; ++pass) {
        ImU32  cc = pass ? col : kShadow;
        ImVec2 o  = pass ? ImVec2{0, 0} : ImVec2{1.5f, 1.5f};
        dl->AddLine({c.x - h * 0.15f + o.x, c.y - h * 0.62f + o.y}, {c.x + h * 0.15f + o.x, c.y + h * 0.62f + o.y}, cc, 2.0f);
        dl->AddLine({c.x - h * 0.62f + o.x, c.y + h * 0.15f + o.y}, {c.x + h * 0.62f + o.x, c.y - h * 0.15f + o.y}, cc, 2.0f);
    }
    auto letter = [&](char const* t, ImVec2 p) {
        ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, t);
        shadowText(dl, font, fs, {p.x - ts.x * 0.5f, p.y - ts.y * 0.5f}, col, t);
    };
    letter("N", {c.x - h * 0.15f, c.y - h * 0.85f});
    letter("S", {c.x + h * 0.15f, c.y + h * 0.85f});
    letter("W", {c.x - h * 0.85f, c.y + h * 0.15f});
    letter("E", {c.x + h * 0.85f, c.y - h * 0.15f});
}

} // namespace atlas::client::icon
