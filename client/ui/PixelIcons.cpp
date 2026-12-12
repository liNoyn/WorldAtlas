#include "ui/PixelIcons.h"

#include "gfx/DX11Hook.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include <backends/imgui_impl_dx11.h>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb/stb_image.h>

#include <filesystem>

namespace atlas::client::pixel {

namespace {

// 16x16 icons: 'X' is a lit pixel. One per icon::Kind, in enum order.
constexpr std::array<std::array<std::string_view, 16>, 12> kIcons{{
    // Gear
    {"................", "......XXXX......", "..XX..X..X..XX..", "..X.XXX..XXX.X..", "..XX........XX..", "...X..XXXX..X...", ".XXX.X....X.XXX.", ".X...X....X...X.", ".X...X....X...X.", ".XXX.X....X.XXX.", "...X..XXXX..X...", "..XX........XX..", "..X.XXX..XXX.X..", "..XX..X..X..XX..", "......XXXX......", "................"},
    // ZoomIn
    {"................", "................", ".......X........", ".......X........", ".......X........", ".......X........", ".......X........", "..XXXXXXXXXXX...", ".......X........", ".......X........", ".......X........", ".......X........", ".......X........", "................", "................", "................"},
    // ZoomOut
    {"................", "................", "................", "................", "................", "................", "................", "..XXXXXXXXXXX...", "................", "................", "................", "................", "................", "................", "................", "................"},
    // Export
    {"................", ".......X........", ".......X........", ".......X........", ".......X........", "....X..X..X.....", ".....X.X.X......", "......XXX.......", ".......X........", "................", ".X...........X..", ".X...........X..", ".XXXXXXXXXXXXX..", "................", "................", "................"},
    // Controls
    {"................", "................", "................", ".XXXXXXXXXXXXX..", ".X...........X..", ".X.X.X.X.X.X.X..", ".X...........X..", ".X..X.X.X.X..X..", ".X...........X..", ".X...XXXXX...X..", ".X...........X..", ".XXXXXXXXXXXXX..", "................", "................", "................", "................"},
    // Grid
    {"................", ".XXXXXXXXXXXXX..", ".X...X...X...X..", ".X...X...X...X..", ".X...X...X...X..", ".XXXXXXXXXXXXX..", ".X...X...X...X..", ".X...X...X...X..", ".X...X...X...X..", ".XXXXXXXXXXXXX..", ".X...X...X...X..", ".X...X...X...X..", ".X...X...X...X..", ".XXXXXXXXXXXXX..", "................", "................"},
    // Camera
    {"................", "................", "..XXX..XXX......", ".X...XX...X.....", ".X...XX...X.....", "..XXX..XXX......", ".XXXXXXXXXX.....", ".X........X...X.", ".X........X..XX.", ".X........XXX.X.", ".X........X..XX.", ".X........X...X.", ".XXXXXXXXXX.....", "................", "................", "................"},
    // Players
    {"................", "...XXXXXXXXX....", "...X.......X....", "...X.XX.XX.X....", "...X.......X....", "...X.......X....", "...X..XXX..X....", "...X.......X....", "...XXXXXXXXX....", "................", "..XXXXXXXXXXX...", ".X...........X..", ".X...........X..", ".XXXXXXXXXXXXX..", "................", "................"},
    // Waypoints
    {"................", ".....XXXXX......", "....X.....X.....", "...X..XXX..X....", "...X..X.X..X....", "...X..XXX..X....", "....X.....X.....", ".....X...X......", "......X.X.......", ".......X........", "................", "...XXXXXXXXX....", "................", "................", "................", "................"},
    // Dimension
    {"....XXXXXXXX....", "....X......X....", "....X.X..X.X....", "....X..XX..X....", "....X.X..X.X....", "....X......X....",
     "....X..X.X.X....", "....X.X.X..X....", "....X......X....", "....X.X..X.X....", "....X..XX..X....", "....X.X..X.X....",
     "....X......X....", "....XXXXXXXX....", "................", "................"},
    // Cave
    {"................", "................", "......XXXX......", "....XXXXXXXX....", "...XXXXXXXXXX...", "..XXXX....XXXX..",
     ".XXXX......XXXX.", ".XXX........XXX.", "XXX..........XXX", "XXX..........XXX", "XXX..........XXX", "XXXXXXXXXXXXXXXX",
     "................", "................", "................", "................"},
    // Menu
    {"................", "................", "................", "..XXXXXXXXXXXX..", "..XXXXXXXXXXXX..", "................",
     "................", "..XXXXXXXXXXXX..", "..XXXXXXXXXXXX..", "................", "................", "..XXXXXXXXXXXX..",
     "..XXXXXXXXXXXX..", "................", "................", "................"},
}};

// 5x7 letters for the compass.
constexpr std::array<std::array<std::string_view, 7>, 4> kLetters{{
    {"X...X", "XX..X", "X.X.X", "X..XX", "X...X", "X...X", "X...X"}, // N
    {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "XXXXX"}, // E
    {".XXXX", "X....", "X....", ".XXX.", "....X", "....X", "XXXX."}, // S
    {"X...X", "X...X", "X...X", "X.X.X", "X.X.X", "XX.XX", "X...X"}, // W
}};

constexpr int kAtlasW = 256, kAtlasH = 32;

ID3D11ShaderResourceView* g_atlas = nullptr;
ID3D11ShaderResourceView* g_customCompass = nullptr;
std::filesystem::path     g_customFile;
bool                      g_customTried = false;
int                       g_customW = 0, g_customH = 0;

bool loadCustomCompass() {
    if (g_customCompass) return true;
    if (g_customTried || g_customFile.empty() || !gfx::device()) return false;
    g_customTried = true;
    int   w = 0, h = 0, n = 0;
    auto* px = stbi_load(g_customFile.string().c_str(), &w, &h, &n, 4);
    if (!px) return false;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(w);
    desc.Height = static_cast<UINT>(h);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{px, static_cast<UINT>(w * 4), 0};
    ID3D11Texture2D*       tex = nullptr;
    if (SUCCEEDED(gfx::device()->CreateTexture2D(&desc, &init, &tex))) {
        gfx::device()->CreateShaderResourceView(tex, nullptr, &g_customCompass);
        tex->Release();
    }
    stbi_image_free(px);
    g_customW = w;
    g_customH = h;
    return g_customCompass != nullptr;
}

ImFont* serifFont() {
    auto& fonts = ImGui::GetIO().Fonts->Fonts;
    return fonts.Size > 2 ? fonts[2] : (fonts.Size > 1 ? fonts[1] : fonts[0]);
}

// An ornamental compass rose drawn for WorldAtlas, in white: a ring of scrolls and
// leaves, a double ring with ticks, an inner double ring, an eight-pointed star with
// lit and shaded halves, a large centre disc, and serif N/E/S/W outside.
void compassRose(ImDrawList* dl, ImVec2 c, float R) {
    constexpr float kPi    = 3.14159265f;
    ImU32 const     white  = IM_COL32(250, 250, 250, 255);
    ImU32 const     soft   = IM_COL32(236, 236, 236, 235);
    ImU32 const     shade  = IM_COL32(196, 196, 200, 255);
    ImU32 const     shadow = IM_COL32(0, 0, 0, 110);
    float const     lw     = std::max(1.0f, R * 0.018f); // thin line width
    auto at  = [&](float ang, float r) { return ImVec2{c.x + std::sin(ang) * r, c.y - std::cos(ang) * r}; };
    auto off = [](ImVec2 v, float o) { return ImVec2{v.x + o, v.y + o}; };

    // ---- ring of scrolls and leaves (broken where the four long points pass) ----
    auto scroll = [&](float ang, float dir, ImU32 col, float o) {
        // a spiral curling inwards, starting on the band and turning `dir` (+1 / -1)
        ImVec2 base = at(ang, R * 0.98f);
        float  rs   = R * 0.10f;
        ImVec2 ctr  = at(ang + dir * 0.06f, R * 0.98f);
        for (int i = 0; i <= 22; ++i) {
            float  t  = static_cast<float>(i) / 22.0f;
            float  th = ang + dir * (kPi * 0.5f + t * 3.4f * kPi);
            float  rr = rs * (1.0f - t * 0.82f);
            ImVec2 q{ctr.x + std::sin(th) * rr + o, ctr.y - std::cos(th) * rr + o};
            dl->PathLineTo(i == 0 ? off(base, o) : q);
        }
        dl->PathStroke(col, 0, lw * 1.4f);
    };
    auto leaf = [&](float ang, float dir, float len, float r, ImU32 col, float o) {
        // a curved teardrop lying along the band
        ImVec2 p0 = at(ang, r), p1 = at(ang + dir * len, r * 1.02f);
        ImVec2 out = at(ang + dir * len * 0.5f, r + R * 0.13f), in = at(ang + dir * len * 0.5f, r - R * 0.02f);
        dl->PathLineTo(off(p0, o));
        dl->PathBezierQuadraticCurveTo(off(out, o), off(p1, o), 10);
        dl->PathBezierQuadraticCurveTo(off(in, o), off(p0, o), 10);
        dl->PathFillConcave(col);
    };
    for (int pass = 0; pass < 2; ++pass) {
        ImU32 const col = pass ? soft : shadow;
        float const o   = pass ? 0.0f : 1.5f;
        for (int q = 0; q < 4; ++q) {
            float const q0 = q * kPi / 2;
            // three motifs per quarter, mirrored either side of the diagonal
            for (int m = 0; m < 4; ++m) {
                float a1 = q0 + 0.17f + m * 0.41f;
                if (m == 3) a1 = q0 + kPi / 2 - 0.17f;
                float dir = (m % 2) ? -1.0f : 1.0f;
                scroll(a1, dir, col, o);
                leaf(a1 + dir * 0.11f, dir, 0.30f, R * 1.03f, col, o);
                leaf(a1 - dir * 0.06f, -dir, 0.20f, R * 0.90f, col, o);
                leaf(a1 + dir * 0.18f, dir, 0.14f, R * 1.12f, col, o);
            }
        }
    }

    // ---- rings and ticks ----
    for (int pass = 0; pass < 2; ++pass) {
        ImU32 const col = pass ? white : shadow;
        ImVec2 const cc = pass ? c : off(c, 1.5f);
        dl->AddCircle(cc, R * 0.84f, col, 96, lw * 1.6f);
        dl->AddCircle(cc, R * 0.70f, col, 96, lw * 1.2f);
        for (int i = 0; i < 40; ++i) {
            float a  = (i + 0.5f) * 2 * kPi / 40;
            ImVec2 p0 = at(a, R * 0.73f), p1 = at(a, R * 0.80f);
            dl->AddLine(pass ? p0 : off(p0, 1.5f), pass ? p1 : off(p1, 1.5f), col, lw * 1.3f);
        }
        dl->AddCircle(cc, R * 0.42f, col, 72, lw * 1.6f);
        dl->AddCircle(cc, R * 0.36f, col, 72, lw);
        dl->AddCircle(cc, R * 0.32f, col, 72, lw * 0.8f);
    }

    // ---- the star ----
    auto point = [&](float ang, float len, float half, ImU32 lit, ImU32 dark) {
        ImVec2 tip = at(ang, len), l = at(ang - kPi / 2, half), r = at(ang + kPi / 2, half);
        dl->AddTriangleFilled(off(tip, 2), off(l, 2), off(r, 2), shadow);
        dl->AddTriangleFilled(tip, l, c, lit);
        dl->AddTriangleFilled(tip, c, r, dark);
        dl->AddLine(tip, c, IM_COL32(150, 150, 155, 200), std::max(1.0f, lw * 0.6f));
    };
    for (int i = 0; i < 4; ++i) point(kPi / 4 + i * kPi / 2, R * 0.66f, R * 0.075f, white, shade);
    for (int i = 0; i < 4; ++i) point(i * kPi / 2, R * 1.08f, R * 0.105f, white, shade);
    dl->AddCircleFilled(off(c, 2), R * 0.17f, shadow, 40);
    dl->AddCircleFilled(c, R * 0.17f, IM_COL32(226, 226, 230, 255), 40);
    dl->AddCircle(c, R * 0.17f, white, 40, lw * 1.4f);

    // ---- serif letters well outside ----
    ImFont*     font = serifFont();
    float const fs   = R * 0.40f;
    auto letter = [&](char const* t, float ang) {
        ImVec2 pp = at(ang, R * 1.42f);
        ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, t);
        dl->AddText(font, fs, {pp.x - ts.x * 0.5f + 2, pp.y - ts.y * 0.5f + 2}, shadow, t);
        dl->AddText(font, fs, {pp.x - ts.x * 0.5f, pp.y - ts.y * 0.5f}, white, t);
    };
    letter("N", 0);
    letter("E", kPi / 2);
    letter("S", kPi);
    letter("W", 3 * kPi / 2);
}
ID3D11SamplerState*       g_point = nullptr;

void pointSampler(ImDrawList const*, ImDrawCmd const*) {
    auto* rs = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (!rs) return;
    if (!g_point && gfx::device()) {
        D3D11_SAMPLER_DESC d{};
        d.Filter         = D3D11_FILTER_MIN_MAG_MIP_POINT;
        d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        d.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
        d.MaxLOD         = D3D11_FLOAT32_MAX;
        gfx::device()->CreateSamplerState(&d, &g_point);
    }
    if (g_point) rs->DeviceContext->PSSetSamplers(0, 1, &g_point);
}

bool ensure() {
    if (g_atlas) return true;
    auto* dev = gfx::device();
    if (!dev) return false;
    std::vector<std::uint32_t> px(kAtlasW * kAtlasH, 0);
    for (std::size_t i = 0; i < kIcons.size(); ++i)
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16 && x < static_cast<int>(kIcons[i][y].size()); ++x)
                if (kIcons[i][y][x] == 'X') px[y * kAtlasW + static_cast<int>(i) * 16 + x] = 0xFFFFFFFF;
    for (std::size_t i = 0; i < kLetters.size(); ++i) // letters at row 16, 8 pixels apart
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 5; ++x)
                if (kLetters[i][y][x] == 'X') px[(16 + y) * kAtlasW + static_cast<int>(i) * 8 + x] = 0xFFFFFFFF;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kAtlasW;
    desc.Height = kAtlasH;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{px.data(), kAtlasW * 4, 0};
    ID3D11Texture2D*       tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&desc, &init, &tex))) return false;
    dev->CreateShaderResourceView(tex, nullptr, &g_atlas);
    tex->Release();
    return g_atlas != nullptr;
}

// One sprite from the atlas at whole-pixel positions, with a shadow one pixel down-right.
void sprite(ImDrawList* dl, int sx, int sy, int w, int h, ImVec2 topLeft, float px, ImU32 color) {
    ImVec2 const uv0{static_cast<float>(sx) / kAtlasW, static_cast<float>(sy) / kAtlasH};
    ImVec2 const uv1{static_cast<float>(sx + w) / kAtlasW, static_cast<float>(sy + h) / kAtlasH};
    ImVec2 const p0{std::round(topLeft.x), std::round(topLeft.y)};
    ImVec2 const p1{p0.x + w * px, p0.y + h * px};
    dl->AddImage(reinterpret_cast<ImTextureID>(g_atlas), {p0.x + px, p0.y + px}, {p1.x + px, p1.y + px}, uv0, uv1, IM_COL32(70, 70, 70, 220));
    dl->AddImage(reinterpret_cast<ImTextureID>(g_atlas), p0, p1, uv0, uv1, color);
}

} // namespace

void draw(ImDrawList* dl, icon::Kind kind, ImVec2 c, float px, ImU32 color) {
    if (!ensure()) {
        icon::draw(dl, kind, c, px * 16, color);
        return;
    }
    px = std::max(1.0f, std::floor(px));
    dl->AddCallback(&pointSampler, nullptr);
    sprite(dl, static_cast<int>(kind) * 16, 0, 16, 16, {c.x - 8 * px, c.y - 8 * px}, px, color);
    dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

void compass(ImDrawList* dl, ImVec2 c, float px, int style) {
    if (style == 0) {
        compassRose(dl, c, std::max(1.0f, px) * 15.0f);
        return;
    }
    if (style == 4) {
        if (loadCustomCompass()) {
            float const size = std::max(1.0f, px) * 38.0f;
            float const k    = size / static_cast<float>(std::max(g_customW, g_customH));
            float const w = g_customW * k, h = g_customH * k;
            dl->AddImage(reinterpret_cast<ImTextureID>(g_customCompass), {c.x - w * 0.5f, c.y - h * 0.5f}, {c.x + w * 0.5f, c.y + h * 0.5f});
            return;
        }
        style = 0; // no image: the rose
        compassRose(dl, c, std::max(1.0f, px) * 15.0f);
        return;
    }
    style = style == 1 ? 0 : style == 2 ? 1 : 2; // the older designs below use 0 needle, 1 arrow, 2 cross
    px = std::max(1.0f, std::floor(px));
    c  = {std::round(c.x), std::round(c.y)};
    ImU32 const white = IM_COL32(245, 245, 245, 255), shadow = IM_COL32(70, 70, 70, 220), red = IM_COL32(229, 57, 53, 255);
    auto dot = [&](float x, float y, ImU32 col) {
        dl->AddRectFilled({c.x + x * px + px, c.y + y * px + px}, {c.x + (x + 1) * px + px, c.y + (y + 1) * px + px}, shadow);
        dl->AddRectFilled({c.x + x * px, c.y + y * px}, {c.x + (x + 1) * px, c.y + (y + 1) * px}, col);
    };
    auto tri = [&](ImVec2 a, ImVec2 b, ImVec2 d, ImU32 col, bool withShadow) {
        auto P = [&](ImVec2 v, float o) { return ImVec2{c.x + v.x * px + o, c.y + v.y * px + o}; };
        if (withShadow) dl->AddTriangleFilled(P(a, px), P(b, px), P(d, px), shadow);
        dl->AddTriangleFilled(P(a, 0), P(b, 0), P(d, 0), col);
    };
    auto letters = [&](bool all) {
        if (!ensure()) return;
        dl->AddCallback(&pointSampler, nullptr);
        auto letter = [&](int i, float lx, float ly, ImU32 col) { sprite(dl, i * 8, 16, 5, 7, {c.x + lx * px, c.y + ly * px}, px, col); };
        if (style == 2) {
            letter(0, -3, -16, white);
            letter(1, 10, -4, white);
            letter(2, -3, 9, white);
            letter(3, -15, -4, white);
        } else {
            letter(0, -2, style == 0 ? -22 : -20, white); // above the ring / the arrow
        }
        dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    };

    if (style == 2) { // diagonal cross with the four letters between its arms
        for (int i = 3; i <= 12; ++i) {
            dot(static_cast<float>(i), static_cast<float>(i), white);
            dot(static_cast<float>(-i - 1), static_cast<float>(i), white);
            dot(static_cast<float>(i), static_cast<float>(-i - 1), white);
            dot(static_cast<float>(-i - 1), static_cast<float>(-i - 1), white);
        }
        dot(-1, -1, white);
        dot(0, 0, white);
        letters(true);
        return;
    }
    if (style == 1) { // an arrow pointing north, with N above it
        tri({0, -12}, {-6, -4}, {6, -4}, white, true);
        for (int y = -4; y < 9; ++y) {
            dot(-2, static_cast<float>(y), white);
            dot(-1, static_cast<float>(y), white);
            dot(0, static_cast<float>(y), white);
            dot(1, static_cast<float>(y), white);
        }
        letters(false);
        return;
    }
    // a compass needle in a ring: red north half, white south half, ticks at the four points
    float const r = 13.0f;
    dl->AddCircle({c.x + px, c.y + px}, r * px, shadow, 48, 2 * px);
    dl->AddCircle(c, r * px, white, 48, 2 * px);
    for (auto [tx, ty] : {std::pair{0.f, -1.f}, {1.f, 0.f}, {0.f, 1.f}, {-1.f, 0.f}}) {
        ImVec2 o{c.x + tx * (r - 3) * px, c.y + ty * (r - 3) * px}, i2{c.x + tx * (r - 0.5f) * px, c.y + ty * (r - 0.5f) * px};
        dl->AddLine(o, i2, white, std::max(1.0f, px));
    }
    tri({0, -11}, {-3, 0}, {3, 0}, red, true);
    tri({0, 11}, {-3, 0}, {3, 0}, white, true);
    tri({0, -11}, {-3, 0}, {3, 0}, red, false); // north on top of the south half's shadow
    dl->AddCircleFilled(c, 1.5f * px, IM_COL32(40, 40, 40, 255));
    letters(false);
}

void setCompassImage(std::filesystem::path file) {
    g_customFile  = std::move(file);
    g_customTried = false;
}

void release() {
    if (g_customCompass) g_customCompass->Release();
    g_customCompass = nullptr;
    g_customTried   = false;
    if (g_atlas) g_atlas->Release();
    if (g_point) g_point->Release();
    g_atlas = nullptr;
    g_point = nullptr;
}

} // namespace atlas::client::pixel
