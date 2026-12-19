#include <chrono>
// Adapted from CoralMap's helper/DX11Hook.cpp (CoralFans-Dev/CoralMap, CC0 1.0):
// Present/Present1/ResizeBuffers/ExecuteCommandLists hooks with D3D11On12 support.
// Changes: Win32 ImGui backend for input, Japanese and Chinese fonts, callbacks instead of fixed renderers.

#include "gfx/DX11Hook.h"

#include "gfx/PixelFont.h"

#include "atlas/Strings.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#include <imgui.h>

#include "ll/api/memory/Hook.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace atlas::client::gfx {

namespace {

using Present_t             = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
using Present1_t            = HRESULT(__stdcall*)(IDXGISwapChain1*, UINT, UINT, DXGI_PRESENT_PARAMETERS const*);
using ResizeBuffers_t       = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ExecuteCommandLists_t = void(__stdcall*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

Present_t             oPresent             = nullptr;
Present1_t            oPresent1            = nullptr;
ResizeBuffers_t       oResizeBuffers       = nullptr;
ExecuteCommandLists_t oExecuteCommandLists = nullptr;

ll::memory::FuncPtr tPresent = nullptr, dPresent = nullptr;
ll::memory::FuncPtr tPresent1 = nullptr, dPresent1 = nullptr;
ll::memory::FuncPtr tResize = nullptr, dResize = nullptr;
ll::memory::FuncPtr tExec = nullptr, dExec = nullptr;
ll::memory::FuncPtr tSetPos = nullptr, dSetPos = nullptr;
ll::memory::FuncPtr tClip = nullptr, dClip = nullptr;
ll::memory::FuncPtr tSetCur = nullptr, dSetCur = nullptr;
using SetCursorPos_t = BOOL(WINAPI*)(int, int);
using ClipCursor_t   = BOOL(WINAPI*)(RECT const*);
SetCursorPos_t oSetCursorPos = nullptr;
ClipCursor_t   oClipCursor   = nullptr;
using SetCursor_t    = HCURSOR(WINAPI*)(HCURSOR);
SetCursor_t    oSetCursor    = nullptr;

ID3D11Device*        g_device      = nullptr;
ID3D11DeviceContext* g_context     = nullptr;
ID3D11On12Device*    g_on12        = nullptr;
ID3D12CommandQueue*  g_queue       = nullptr;
HWND                 g_hwnd        = nullptr;
WNDPROC              g_origWndProc = nullptr;
std::atomic<bool>    g_ready{false};
std::atomic<bool>    g_shutting{false};
std::atomic<int>     g_inFlight{0};

std::function<void()> g_frame;
std::function<bool()> g_wantsInput;

bool wantsInput() {
    if (g_shutting.load(std::memory_order_acquire) || !g_wantsInput) return false;
    try {
        return g_wantsInput();
    } catch (...) {
        return false;
    }
}

std::atomic<long long> g_win32MouseAt{-1000000}, g_win32KeyAt{-1000000};
long long steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// While a WorldAtlas screen is open the game must not move or confine the cursor
// (it re-centres it for mouse look, which walked the cursor off to a corner).
BOOL WINAPI hkSetCursorPos(int x, int y) {
    if (g_ready && wantsInput()) return TRUE;
    return oSetCursorPos(x, y);
}
BOOL WINAPI hkClipCursor(RECT const* rect) {
    if (rect && g_ready && wantsInput()) return TRUE;
    return oClipCursor(rect);
}

// While a WorldAtlas screen is open ImGui draws the cursor and the system one stays
// hidden: the game and ImGui both set the system cursor, and switching between the two
// as they did made the cursor blink.
HCURSOR WINAPI hkSetCursor(HCURSOR cursor) {
    if (g_ready && wantsInput()) cursor = nullptr;
    return oSetCursor(cursor);
}

// The game confines the cursor while playing; free it while a WorldAtlas screen is open.
void syncCursor(bool capture) {
    if (!capture) return;
    if (oClipCursor) oClipCursor(nullptr);
    else ClipCursor(nullptr);
}

LRESULT CALLBACK wndProcHook(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    syncCursor(g_ready && wantsInput());
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        g_win32MouseAt = steadyMs();
        break;
    case WM_KEYDOWN: case WM_KEYUP: case WM_CHAR:
        g_win32KeyAt = steadyMs();
        break;
    default: break;
    }
    if (g_ready && wantsInput()) {
        if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT) {
            SetCursor(nullptr); // ImGui draws it
            return TRUE;
        }
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
        switch (msg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        case WM_CHAR: case WM_KEYDOWN: case WM_SYSKEYDOWN:
            return 0; // the game does not see input while a WorldAtlas screen is open
        case WM_INPUT: // raw mouse movement turns the camera behind the map
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        // Releases still reach the game: a key held when the map opened (walking)
        // must be let go, or the player keeps moving behind the map.
        default: break;
        }
    }
    if (g_origWndProc) return CallWindowProcW(g_origWndProc, hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void releaseImGui() {
    if (!g_ready) return;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_ready = false;
}

ImFont* g_uiFont       = nullptr;
ImFont* g_uiFontSmall  = nullptr; // Java style: one GUI scale down, for texts that do not fit
bool    g_fontsChinese = false; // the loaded fonts draw ideographs the Chinese way

struct UiStyle {
    bool java  = false;
    int  scale = 0;
    bool operator==(UiStyle const&) const = default;
};
UiStyle g_wantedStyle, g_fontsStyle; // set by the screens; the one the loaded fonts are for

struct FontFile {
    std::vector<char> data;
    float             ratio = 1; // line height / em, which ImGui sizes fonts by
};

// The first of these Windows fonts that exists (empty data when none does).
FontFile readFont(std::initializer_list<char const*> names) {
    FontFile out;
    for (char const* name : names) {
        std::ifstream in(std::string("C:\\Windows\\Fonts\\") + name, std::ios::binary);
        if (!in) continue;
        out.data.assign(std::istreambuf_iterator<char>(in), {});
        auto const& d  = out.data;
        auto        at = [&](std::size_t p, int bytes) { // big endian
            std::uint32_t v = 0;
            for (int i = 0; i < bytes; ++i) v = v << 8 | (p + i < d.size() ? static_cast<unsigned char>(d[p + i]) : 0);
            return v;
        };
        if (d.size() < 64) {
            out.data.clear();
            continue;
        }
        std::size_t const base = std::memcmp(d.data(), "ttcf", 4) == 0 ? at(12, 4) : 0; // first font of a collection
        float             em = 0, height = 0;
        for (std::uint32_t i = 0, n = at(base + 4, 2); i < n; ++i) {
            std::size_t const rec = base + 12 + i * 16, table = at(rec + 8, 4);
            if (rec + 16 > d.size()) break;
            if (std::memcmp(&d[rec], "head", 4) == 0) em = static_cast<float>(at(table + 18, 2));
            if (std::memcmp(&d[rec], "hhea", 4) == 0)
                height = static_cast<float>(static_cast<std::int16_t>(at(table + 4, 2)) - static_cast<std::int16_t>(at(table + 6, 2)));
        }
        if (em > 0 && height > 0) out.ratio = height / em;
        return out;
    }
    return out;
}

// A font with the letters of `latin`, then the ideographs of `first`, then what is still
// missing from `second`: names and waypoints can be in any of the languages. Line height
// and letters stay the same in every language.
ImFont* addFont(FontFile& latin, FontFile& first, FontFile& second, float size, ImWchar const* ranges) {
    auto& atlas = *ImGui::GetIO().Fonts;
    auto  add   = [&](FontFile& f, ImWchar const* glyphs, bool merge) -> ImFont* {
        if (f.data.empty()) return nullptr;
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.MergeMode            = merge;
        cfg.OversampleH          = merge && size > 20 ? 1 : 0; // thousands of large glyphs: keep the texture small
        return atlas.AddFontFromMemoryTTF(f.data.data(), static_cast<int>(f.data.size()), merge ? size * f.ratio / latin.ratio : size, &cfg, glyphs);
    };
    ImFont* font = add(latin, atlas.GetGlyphRangesDefault(), false);
    if (!font) return nullptr;
    add(first, ranges, true);
    add(second, ranges, true);
    return font;
}

// A font of the Java style, its glyphs registered in the atlas and kept for paintPixelFont.
struct PixelFont {
    ImFont*                 font = nullptr;
    int                     scale = 0;
    std::vector<PixelGlyph> glyphs;
    std::vector<int>        rects; // -1: nothing to draw
};

PixelFont addPixelFont(std::vector<unsigned char>& file, int scale, ImWchar const* ranges) {
    auto&     atlas = *ImGui::GetIO().Fonts;
    PixelFont out;
    out.scale  = scale;
    out.glyphs = pixelGlyphs(file, scale, ranges, g_fontsChinese);
    if (out.glyphs.empty()) return out;
    static constexpr ImWchar kOne[] = {'A', 'A', 0}; // ImGui wants a source; the glyphs below replace it
    ImFontConfig             cfg;
    cfg.FontDataOwnedByAtlas = false;
    out.font = atlas.AddFontFromMemoryTTF(file.data(), static_cast<int>(file.size()), static_cast<float>(9 * scale), &cfg, kOne);
    if (!out.font) return out;
    for (auto const& g : out.glyphs) // one pixel of room, so that neighbors do not bleed in
        out.rects.push_back(atlas.AddCustomRectFontGlyph(out.font, g.ch, g.w + 1, g.h + 1, g.advance, {static_cast<float>(g.x), static_cast<float>(g.y)}));
    return out;
}

void paintPixelFont(PixelFont const& f) {
    auto& atlas = *ImGui::GetIO().Fonts;
    if (!atlas.TexPixelsAlpha8) return;
    for (std::size_t i = 0; i < f.rects.size(); ++i) {
        auto const* r = atlas.GetCustomRectByIndex(f.rects[i]);
        auto const& g = f.glyphs[i];
        if (!r->IsPacked()) continue;
        for (int y = 0; y < g.h; ++y)
            std::copy_n(g.alpha.data() + static_cast<std::size_t>(y) * g.w, g.w, atlas.TexPixelsAlpha8 + (r->Y + y) * atlas.TexWidth + r->X);
    }
}

void loadFonts() {
    ImGuiIO& io    = ImGui::GetIO();
    io.IniFilename = nullptr;
    g_uiFont       = nullptr;
    g_uiFontSmall  = nullptr;
    g_fontsStyle   = g_wantedStyle;
    g_fontsChinese = language() == Lang::Chinese;
    io.Fonts->Clear();

    // The common ideographs of Japanese and simplified Chinese, and every character of our own texts.
    ImVector<ImWchar>        ranges;
    ImFontGlyphRangesBuilder wanted;
    wanted.AddRanges(io.Fonts->GetGlyphRangesJapanese());
    wanted.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    for (int i = 0; i < static_cast<int>(Str::Count); ++i)
        for (Lang const l : kLanguages) wanted.AddText(text(static_cast<Str>(i), l));
    forEachBiomeText([](char const* t, void* w) { static_cast<ImFontGlyphRangesBuilder*>(w)->AddText(t); }, &wanted);
    wanted.BuildRanges(&ranges);

    auto ja = readFont({"YuGothM.ttc", "meiryo.ttc", "msgothic.ttc"}), jaBold = readFont({"YuGothB.ttc", "meiryob.ttc"});
    auto zh = readFont({"msyh.ttc", "simsun.ttc"}), zhBold = readFont({"msyhbd.ttc", "msyh.ttc", "simsun.ttc"});
    if (ja.data.empty()) std::swap(ja, zh);
    auto& first  = g_fontsChinese ? zh : ja;
    auto& second = g_fontsChinese ? ja : zh;
    if (addFont(ja, first, second, 17.0f, ranges.Data)) {
        // serif capitals for the compass rose
        for (char const* serif : {"C:\\Windows\\Fonts\\georgiab.ttf", "C:\\Windows\\Fonts\\timesbd.ttf", "C:\\Windows\\Fonts\\yumindb.ttf"}) {
            std::error_code ec;
            if (std::filesystem::exists(serif, ec)) {
                io.Fonts->AddFontFromFileTTF(serif, 40.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
                break;
            }
        }
    } else {
        io.Fonts->AddFontDefault();
    }
    std::vector<unsigned char> gameFont;
    PixelFont                  pixel, pixelSmall;
    if (g_fontsStyle.java) {
        wanted.AddRanges(io.Fonts->GetGlyphRangesDefault());
        ImVector<ImWchar> all;
        wanted.BuildRanges(&all);
        gameFont = readGameFont();
        pixel    = addPixelFont(gameFont, g_fontsStyle.scale, all.Data);
        g_uiFont = pixel.font;
        if (g_fontsStyle.scale > 2) { // also on the minimap (mc::hudSize)
            pixelSmall    = addPixelFont(gameFont, std::min(g_fontsStyle.scale - 1, 3), all.Data);
            g_uiFontSmall = pixelSmall.font;
        }
    }
    if (!g_uiFont) { // bold text for the Ore UI style, and when the game's font is not there
        if (jaBold.data.empty()) std::swap(jaBold, zhBold);
        g_uiFont = addFont(jaBold, g_fontsChinese ? zhBold : jaBold, g_fontsChinese ? jaBold : zhBold, 36.0f, ranges.Data);
    }
    io.Fonts->Build(); // while the files and ranges above are in memory
    paintPixelFont(pixel);
    paintPixelFont(pixelSmall);
    // They are not needed again. (Not ClearInputData: that drops ImGui's mouse cursor images too.)
    for (auto& source : io.Fonts->Sources) {
        source.GlyphRanges = nullptr;
        if (!source.FontDataOwnedByAtlas) source.FontData = nullptr;
    }
}

void applyStyle() {
    ImGuiStyle& s     = ImGui::GetStyle();
    s.WindowRounding  = 2.f;
    s.FrameRounding   = 2.f;
    s.PopupRounding   = 2.f;
    s.WindowBorderSize = 1.f;
    auto* c = s.Colors;
    c[ImGuiCol_WindowBg]       = ImVec4(0.06f, 0.06f, 0.07f, 0.92f);
    c[ImGuiCol_PopupBg]        = ImVec4(0.08f, 0.08f, 0.09f, 0.96f);
    c[ImGuiCol_Border]         = ImVec4(0.35f, 0.35f, 0.38f, 0.8f);
    c[ImGuiCol_Button]         = ImVec4(0.20f, 0.20f, 0.22f, 0.95f);
    c[ImGuiCol_ButtonHovered]  = ImVec4(0.32f, 0.32f, 0.36f, 1.f);
    c[ImGuiCol_ButtonActive]   = ImVec4(0.42f, 0.42f, 0.46f, 1.f);
    c[ImGuiCol_Header]         = ImVec4(0.22f, 0.22f, 0.25f, 1.f);
    c[ImGuiCol_HeaderHovered]  = ImVec4(0.30f, 0.30f, 0.34f, 1.f);
    c[ImGuiCol_FrameBg]        = ImVec4(0.14f, 0.14f, 0.16f, 1.f);
}

bool initGraphics(IDXGISwapChain* swap) {
    if (g_ready) return true;
    if (!g_device) {
        if (SUCCEEDED(swap->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_device)))) {
            g_device->GetImmediateContext(&g_context);
        } else {
            if (!g_queue) return false;
            ID3D12Device* d12 = nullptr;
            if (SUCCEEDED(swap->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&d12)))) {
                if (SUCCEEDED(D3D11On12CreateDevice(d12, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                                    reinterpret_cast<IUnknown**>(&g_queue), 1, 0, &g_device, &g_context, nullptr)))
                    g_device->QueryInterface(__uuidof(ID3D11On12Device), reinterpret_cast<void**>(&g_on12));
                d12->Release();
            }
        }
    }
    if (!g_device) return false;
    DXGI_SWAP_CHAIN_DESC sd;
    swap->GetDesc(&sd);
    if (!g_hwnd) {
        g_hwnd = sd.OutputWindow ? sd.OutputWindow : FindWindowW(L"Minecraft", nullptr);
        if (g_hwnd && !g_origWndProc)
            g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&wndProcHook)));
    }
    ImGui::CreateContext();
    loadFonts();
    applyStyle();
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);
    g_ready = true;
    return true;
}

void drawFrame(ID3D11RenderTargetView* rtv) {
    g_context->OMSetRenderTargets(1, &rtv, nullptr);
    if (g_fontsStyle != g_wantedStyle || g_fontsChinese != (language() == Lang::Chinese)) { // another look, or the other ideographs first
        loadFonts();
        ImGui_ImplDX11_InvalidateDeviceObjects(); // made again, with the new texture, by NewFrame
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io        = ImGui::GetIO();
    bool     capture   = wantsInput();
    io.MouseDrawCursor = capture; // the system cursor is kept hidden meanwhile (hkSetCursor)
    if (!capture) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // no hover effects while playing
    ImGui::NewFrame();
    try {
        if (g_frame) g_frame();
    } catch (...) {
    }
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ID3D11RenderTargetView* none = nullptr;
    g_context->OMSetRenderTargets(1, &none, nullptr);
    rtv->Release();
}

void render(IDXGISwapChain* swap) {
    if (g_shutting.load(std::memory_order_acquire)) return;
    g_inFlight.fetch_add(1, std::memory_order_acq_rel);
    struct Guard {
        ~Guard() { g_inFlight.fetch_sub(1, std::memory_order_acq_rel); }
    } guard;
    if (g_shutting.load(std::memory_order_acquire)) return;
    if (!initGraphics(swap)) return;

    if (g_on12) {
        UINT             index = 0;
        IDXGISwapChain3* swap3 = nullptr;
        if (SUCCEEDED(swap->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&swap3)))) {
            index = swap3->GetCurrentBackBufferIndex();
            swap3->Release();
        }
        ID3D12Resource* back = nullptr;
        if (FAILED(swap->GetBuffer(index, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&back)))) return;
        ID3D11Resource*      wrapped = nullptr;
        D3D11_RESOURCE_FLAGS flags   = {D3D11_BIND_RENDER_TARGET};
        if (SUCCEEDED(g_on12->CreateWrappedResource(back, &flags, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT,
                                                    __uuidof(ID3D11Resource), reinterpret_cast<void**>(&wrapped)))) {
            ID3D11RenderTargetView* rtv = nullptr;
            g_device->CreateRenderTargetView(wrapped, nullptr, &rtv);
            g_on12->AcquireWrappedResources(&wrapped, 1);
            if (rtv) drawFrame(rtv);
            g_on12->ReleaseWrappedResources(&wrapped, 1);
            wrapped->Release();
            g_context->Flush();
        }
        back->Release();
    } else {
        ID3D11Texture2D* back = nullptr;
        if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back)))) return;
        ID3D11RenderTargetView* rtv = nullptr;
        g_device->CreateRenderTargetView(back, nullptr, &rtv);
        back->Release();
        if (rtv) drawFrame(rtv);
    }
}

HRESULT __stdcall hkPresent(IDXGISwapChain* swap, UINT sync, UINT flags) {
    render(swap);
    return oPresent(swap, sync, flags);
}

HRESULT __stdcall hkPresent1(IDXGISwapChain1* swap, UINT sync, UINT flags, DXGI_PRESENT_PARAMETERS const* params) {
    render(swap);
    return oPresent1(swap, sync, flags, params);
}

HRESULT __stdcall hkResizeBuffers(IDXGISwapChain* swap, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    // Nothing of ImGui's depends on the back buffers (the render target view is made
    // per frame and released), so a resize needs no work here. Re-making ImGui's
    // device objects from this call crashed when it ran beside the render thread or
    // for another swap chain.
    return oResizeBuffers(swap, count, w, h, fmt, flags);
}

void __stdcall hkExecuteCommandLists(ID3D12CommandQueue* queue, UINT n, ID3D12CommandList* const* lists) {
    if (!g_queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        g_queue = queue;
        g_queue->AddRef();
    }
    oExecuteCommandLists(queue, n, lists);
}

template <class Fn>
void hookAt(void* target, Fn detour, ll::memory::FuncPtr& t, ll::memory::FuncPtr& d, void* original) {
    t = ll::memory::toFuncPtr(target);
    d = ll::memory::toFuncPtr(detour);
    ll::memory::hook(t, d, reinterpret_cast<ll::memory::FuncPtr*>(original), ll::memory::HookPriority::Normal);
}

} // namespace

ImFont* uiFont(float size) { return g_uiFontSmall && size <= g_uiFontSmall->FontSize ? g_uiFontSmall : g_uiFont; }

void setUiStyle(bool java, int guiScale) { g_wantedStyle = {java, java ? guiScale : 0}; }
long long msSinceWin32Mouse() { return steadyMs() - g_win32MouseAt.load(); }
long long msSinceWin32Key() { return steadyMs() - g_win32KeyAt.load(); }

bool init(std::function<void()> frame, std::function<bool()> wantsInputFn) {
    g_frame      = std::move(frame);
    g_wantsInput = std::move(wantsInputFn);
    g_shutting   = false;

    HWND hwnd = FindWindowW(L"Minecraft", nullptr);
    if (!hwnd) hwnd = GetForegroundWindow();
    if (!hwnd) return false;

    D3D_FEATURE_LEVEL    level = D3D_FEATURE_LEVEL_11_0;
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount       = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow      = hwnd;
    sd.SampleDesc.Count  = 1;
    sd.Windowed          = TRUE;
    sd.SwapEffect        = DXGI_SWAP_EFFECT_DISCARD;
    ID3D11Device*        dev   = nullptr;
    IDXGISwapChain*      swap  = nullptr;
    ID3D11DeviceContext* ctx   = nullptr;
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &sd, &swap,
                                             &dev, nullptr, &ctx)))
        return false;
    void** vt = *reinterpret_cast<void***>(swap);
    hookAt(vt[8], &hkPresent, tPresent, dPresent, &oPresent);
    hookAt(vt[13], &hkResizeBuffers, tResize, dResize, &oResizeBuffers);
    IDXGISwapChain1* swap1 = nullptr;
    if (SUCCEEDED(swap->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&swap1)))) {
        void** vt1 = *reinterpret_cast<void***>(swap1);
        hookAt(vt1[22], &hkPresent1, tPresent1, dPresent1, &oPresent1);
        swap1->Release();
    }
    swap->Release();
    dev->Release();
    ctx->Release();

    ID3D12Device* d12 = nullptr;
    if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(&d12)))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type                 = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ID3D12CommandQueue* q   = nullptr;
        if (SUCCEEDED(d12->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&q)))) {
            void** vtq = *reinterpret_cast<void***>(q);
            hookAt(vtq[10], &hkExecuteCommandLists, tExec, dExec, &oExecuteCommandLists);
            q->Release();
        }
        d12->Release();
    }
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        if (auto p = GetProcAddress(user32, "SetCursorPos")) hookAt(reinterpret_cast<void*>(p), &hkSetCursorPos, tSetPos, dSetPos, &oSetCursorPos);
        if (auto p = GetProcAddress(user32, "ClipCursor")) hookAt(reinterpret_cast<void*>(p), &hkClipCursor, tClip, dClip, &oClipCursor);
        if (auto p = GetProcAddress(user32, "SetCursor")) hookAt(reinterpret_cast<void*>(p), &hkSetCursor, tSetCur, dSetCur, &oSetCursor);
    }
    return true;
}

void shutdown() {
    g_shutting.store(true, std::memory_order_release);
    for (int i = 0; i < 200 && g_inFlight.load(std::memory_order_acquire) > 0; ++i) Sleep(10);
    for (auto [t, d] : {std::pair{tPresent, dPresent}, {tPresent1, dPresent1}, {tResize, dResize}, {tExec, dExec}, {tSetPos, dSetPos}, {tClip, dClip}, {tSetCur, dSetCur}})
        if (t && d) ll::memory::unhook(t, d);
    releaseImGui();
    if (g_hwnd && g_origWndProc && GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(&wndProcHook)) {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
        g_origWndProc = nullptr;
    }
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
    if (g_on12) g_on12->Release();
    if (g_queue) g_queue->Release();
    g_context = nullptr;
    g_device  = nullptr;
    g_on12    = nullptr;
    g_queue   = nullptr;
    g_hwnd    = nullptr;
}

ID3D11Device* device() { return g_device; }
HWND          window() { return g_hwnd; }

} // namespace atlas::client::gfx
