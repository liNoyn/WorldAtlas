#include "ui/PixelIcons.h"

#include "gfx/DX11Hook.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include <backends/imgui_impl_dx11.h>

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

void release() {
    if (g_atlas) g_atlas->Release();
    if (g_point) g_point->Release();
    g_atlas = nullptr;
    g_point = nullptr;
}

} // namespace atlas::client::pixel
