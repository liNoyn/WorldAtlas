#include "ui/MapUi.h"

#include "AtlasClient.h"
#include "ClientNet.h"
#include "atlas/ChunkKey.h"
#include "atlas/Strings.h"
#include "game/GameColors.h"
#include "gfx/DX11Hook.h"
#include "ui/Icons.h"
#include "ui/McGui.h"
#include "ui/PixelIcons.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include <backends/imgui_impl_dx11.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "ll/api/mod/NativeMod.h"

namespace atlas::client {

ll::mod::NativeMod* g_mod = nullptr;

namespace {

constexpr float kMinScale = 1.0f / 16.0f;
constexpr float kMaxScale = 16.0f;

void log(std::string const& m) {
    if (auto* mod = g_mod) mod->getLogger().info(m);
}

ImU32 rgbCol(std::uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }

char const* dimName(int dim) {
    switch (dim) {
    case 1: return tr(Str::Nether);
    case 2: return tr(Str::TheEnd);
    default: return tr(Str::Overworld);
    }
}

std::string shortName(std::string const& n) {
    auto s = n.rfind(':');
    auto r = s == std::string::npos ? n : n.substr(s + 1);
    if (auto b = r.find('['); b != std::string::npos) r = r.substr(0, b);
    return r;
}

// Bedrock yaw: 0 faces south (+Z), 90 faces west (-X).
void drawArrow(ImDrawList* dl, ImVec2 c, float yawDeg, float size, ImU32 fill, ImU32 edge) {
    float  r = yawDeg * 3.14159265f / 180.f;
    ImVec2 f{-std::sin(r), std::cos(r)};
    ImVec2 s{-f.y, f.x};
    ImVec2 tip{c.x + f.x * size, c.y + f.y * size};
    ImVec2 l{c.x - f.x * size * 0.75f + s.x * size * 0.7f, c.y - f.y * size * 0.75f + s.y * size * 0.7f};
    ImVec2 rr{c.x - f.x * size * 0.75f - s.x * size * 0.7f, c.y - f.y * size * 0.75f - s.y * size * 0.7f};
    ImVec2 back{c.x - f.x * size * 0.3f, c.y - f.y * size * 0.3f};
    dl->AddQuadFilled(tip, l, back, rr, fill);
    dl->AddQuad(tip, l, back, rr, edge, 1.5f);
}

// Xaero-style waypoint: a colored square with its initials.
int g_wpStyle = 0; // Settings::waypointStyle, set each frame

ImU32 shadeCol(std::uint32_t rgb, float f, int a) {
    auto ch = [&](int sft) { return std::clamp(static_cast<int>(((rgb >> sft) & 0xFF) * f), 0, 255); };
    return IM_COL32(ch(16), ch(8), ch(0), a);
}

// How far a waypoint marker's tip sits below its centre (pennants point at the spot).
float waypointTip(float size) {
    float u = std::max(1.0f, std::round(size / 9.0f));
    return g_wpStyle == 2 ? 0.0f : 7.5f * u;
}

// A waypoint marker centred on `c`: a pennant (plain or stepped) or a square, with its initials.
void drawWaypointIcon(ImDrawList* dl, ImVec2 c, float size, std::uint32_t color, std::string const& letters, bool shared, bool dim) {
    int const alpha = dim ? 140 : 240;
    ImFont*   font  = ImGui::GetFont();
    if (g_wpStyle == 2) {
        float  h = size * 0.5f;
        ImVec2 a{c.x - h, c.y - h}, b{c.x + h, c.y + h};
        dl->AddRectFilled({a.x - 1, a.y - 1}, {b.x + 1, b.y + 1}, IM_COL32(0, 0, 0, alpha));
        dl->AddRectFilled(a, b, rgbCol(color, alpha));
        float  fs = size * (letters.size() > 3 ? 0.55f : 0.8f);
        ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, letters.c_str());
        icon::shadowText(dl, font, fs, {c.x - ts.x * 0.5f, c.y - ts.y * 0.5f}, IM_COL32_WHITE, letters.c_str());
        if (shared) dl->AddTriangleFilled({b.x - h * 0.7f, a.y}, {b.x, a.y}, {b.x, a.y + h * 0.7f}, IM_COL32(255, 255, 255, 230));
        return;
    }
    // pennant, in whole "pixels" of u screen pixels: a 9u x 7u flag with a 4u point
    float const u  = std::max(1.0f, std::round(size / 9.0f));
    float const x0 = std::round(c.x - 4.5f * u), x1 = x0 + 9 * u, y0 = std::round(c.y - 3.5f * u), y1 = y0 + 7 * u;
    auto shape = [&](float dx, float dy, ImU32 col) {
        dl->AddRectFilled({x0 + dx, y0 + dy}, {x1 + dx, y1 + dy}, col);
        if (g_wpStyle == 0) {
            dl->AddTriangleFilled({x0 + dx, y1 + dy}, {x1 + dx, y1 + dy}, {(x0 + x1) * 0.5f + dx, y1 + 4 * u + dy}, col);
        } else { // stepped point, like stacked blocks
            for (int i = 0; i < 4; ++i)
                dl->AddRectFilled({x0 + (i + 1) * u + dx, y1 + i * u + dy}, {x1 - (i + 1) * u + dx, y1 + (i + 1) * u + dy}, col);
        }
    };
    shape(u, u, IM_COL32(0, 0, 0, dim ? 60 : 110));      // drop shadow
    shape(0, 0, shadeCol(color, 0.62f, alpha));            // darker rim
    // inner face, one u smaller on the top and sides
    dl->AddRectFilled({x0 + u, y0 + u}, {x1 - u, y1}, rgbCol(color, alpha));
    if (g_wpStyle == 0)
        dl->AddTriangleFilled({x0 + u, y1}, {x1 - u, y1}, {(x0 + x1) * 0.5f, y1 + 3 * u}, rgbCol(color, alpha));
    else
        for (int i = 0; i < 3; ++i) dl->AddRectFilled({x0 + (i + 2) * u, y1 + i * u}, {x1 - (i + 2) * u, y1 + (i + 1) * u}, rgbCol(color, alpha));
    dl->AddRectFilled({x0 + u, y0 + u}, {x1 - u, y0 + 2 * u}, shadeCol(color, 1.25f, alpha)); // highlight along the top
    float fs = 6.5f * u * (letters.size() > 3 ? 0.7f : 1.0f);
    if (u >= 2) { // whole font pixels
        fs   = 9 * std::max(1.0f, u - (letters.size() > 3 ? 2 : 1));
        font = mc::font(fs);
    }
    ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0, letters.c_str());
    icon::shadowText(dl, font, fs, {std::round((x0 + x1 - ts.x) * 0.5f), std::round(y0 + (7 * u - ts.y) * 0.5f + u * 0.5f)}, IM_COL32_WHITE, letters.c_str());
    if (shared) dl->AddTriangleFilled({x1 - 3 * u, y0}, {x1, y0}, {x1, y0 + 3 * u}, IM_COL32(255, 255, 255, 230));
}

void labelBox(ImDrawList* dl, ImVec2 p, ImU32 col, char const* text, float fontSize = 0) {
    float const fs  = mc::fitSize(text, ImGui::GetIO().DisplaySize.x * 0.95f, fontSize > 0 ? fontSize : std::round(mc::fontSize() * 0.85f));
    ImVec2 const ts = mc::textSize(text, fs);
    float const pad = std::max(1.0f, std::round(mc::u()));
    p.x             = std::round(p.x - ts.x * 0.5f);
    dl->AddRectFilled({p.x - pad * 2, p.y - pad}, {p.x + ts.x + pad * 2, p.y + ts.y + pad}, IM_COL32(0, 0, 0, 140));
    mc::text(dl, p, col, text, false, fs);
}

// Nearest-neighbour sampling when zoomed in (crisp block pixels).
ID3D11SamplerState* g_point = nullptr;
void setPointSampler(ImDrawList const*, ImDrawCmd const*) {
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

// A map button: an invisible ImGui button with an icon and a tooltip.
bool iconButton(char const* id, icon::Kind kind, ImVec2 c, float size, char const* tip, bool enabled = true, bool active = false, bool lineIcon = false) {
    ImGui::SetCursorScreenPos({c.x - size * 0.5f, c.y - size * 0.5f});
    bool        clicked = ImGui::InvisibleButton(id, {size, size}) && enabled;
    bool        hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImDrawList* dl      = ImGui::GetWindowDrawList();
    if (hovered) dl->AddRectFilled({c.x - size * 0.55f, c.y - size * 0.55f}, {c.x + size * 0.55f, c.y + size * 0.55f}, IM_COL32(255, 255, 255, 40), 3.f);
    ImU32 col = !enabled ? IM_COL32(120, 120, 120, 200) : active ? IM_COL32(255, 220, 90, 255) : IM_COL32(240, 240, 240, 255);
    if (lineIcon) icon::draw(dl, kind, c, size * 0.72f, col);
    else pixel::draw(dl, kind, c, std::floor(size / 20.f), col);
    if (hovered && tip) mc::tooltip(tip);
    return clicked;
}

std::string timestamp() {
    std::time_t t = std::time(nullptr);
    std::tm     tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tm);
    return buf;
}

} // namespace

MapUi& MapUi::instance() {
    static MapUi ui;
    return ui;
}

void MapUi::setDataRoot(std::filesystem::path root) {
    mDataRoot = std::move(root);
    mSettings.load(mDataRoot / "settings.json");
}

// ---------------------------------------------------------------- input ----

bool MapUi::onKey(int vk, bool down, bool inGame) {
    if (mCapturing) {
        // While a screen is open the window's messages go to ImGui, but some input
        // paths (GameInput, test harnesses) only raise LL key events: forward them.
        if (down && !mTextInput) {
            std::lock_guard lock(mKeyMutex);
            if (mPendingKeys.size() < 32) mPendingKeys.push_back(vk);
        } else if (down && mTextInput && gfx::msSinceWin32Key() > 1000) {
            std::lock_guard lock(mKeyMutex);
            if (mPendingFieldKeys.size() < 32) mPendingFieldKeys.push_back(vk);
        }
        // Releases go on to the game, so a key held when the map opened (walking)
        // is let go there too.
        return down;
    }
    // The key that closed a screen through the window comes here a moment later: it must neither open the map again nor
    // the game's pause menu.
    if (down && GetTickCount64() - mClosedAt.load() < 150) return true;
    if (!down || !inGame) return false;
    return press(vk, (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
}

bool MapUi::press(int vk, bool ctrl) {
    switch (vk) {
    case 'M':
        if (ctrl) mToggleMinimap = true;
        else mToggleMap = true;
        return true;
    case 'U': mToggleMenu = true; return true;
    case 'B': mNewAtSelf = true; return true;
    default: return false;
    }
}

void MapUi::onMouse(int button, int data) {
    if (!mCapturing) return;
    if (button == 4) {
        mPendingWheel += data > 0 ? 1 : (data < 0 ? -1 : 0);
    } else if (button >= 1 && button <= 3) {
        int bit = 1 << (button - 1);
        if (data) mButtonState |= bit;
        else mButtonState &= ~bit;
    }
}

void MapUi::handleKey(int key) {
    auto now = std::chrono::steady_clock::now();
    if (auto it = mKeyHandledAt.find(key); it != mKeyHandledAt.end() && now - it->second < std::chrono::milliseconds(150)) return;
    mKeyHandledAt[key] = now;
    auto self          = AtlasClient::instance().self();
    bool onMapOnly     = mMapOpen && !mEditor.open && !mSettingsOpen && !mReplay.open && !mHelpOpen;
    switch (key) {
    case VK_ESCAPE:
        if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
            // close the right-click / dropdown menu (ImGui only does this itself when
            // the key reached it through the window, which not every input path does)
            ImGui::ClosePopupsExceptModals();
            break;
        }
        if (mEditor.open) mEditor.open = false;
        else if (mReplay.open) mReplay.open = false;
        else if (mSettingsOpen) mSettingsOpen = false;
        else if (mHelpOpen) mHelpOpen = false;
        else if (mGotoOpen) mGotoOpen = false;
        else if (mMenuOpen) mMenuOpen = false;
        else if (mReplaySelect) cancelReplaySelect();
        else mMapOpen = false;
        break;
    case VK_RETURN: // Beous: on to the recording's name once the area is picked
        if (onMapOnly && mReplaySelect && mHasSel) openReplayDialog();
        break;
    case 'M':
        if (!mEditor.open && !mReplay.open) mMapOpen = !mMapOpen;
        break;
    case 'U':
        if (mEditor.open || mSettingsOpen || mReplay.open || mHelpOpen) break;
        if (!mMapOpen) mMapOpen = mMenuOpen = true;
        else mMenuOpen = !mMenuOpen;
        break;
    case 'B':
        if (self.valid) openEditorNew(static_cast<int>(std::floor(self.x)), static_cast<int>(std::floor(self.y)), static_cast<int>(std::floor(self.z)), self.dim);
        break;
    case 'G':
        if (onMapOnly) {
            mSettings.chunkGrid = !mSettings.chunkGrid;
            mSettings.save();
        }
        break;
    case 'C':
        mSettings.caveMode = (mSettings.caveMode + 1) % 3;
        mLayerOffset       = 0;
        mSettings.save();
        toast(mSettings.caveMode == 0 ? tr(Str::CaveOffMsg) : mSettings.caveMode == 1 ? tr(Str::CaveAutoMsg) : tr(Str::CaveOnMsg));
        break;
    case VK_PRIOR:
        if (onMapOnly && mSettings.caveMode != 0) ++mLayerOffset;
        break;
    case VK_NEXT:
        if (onMapOnly && mSettings.caveMode != 0) --mLayerOffset;
        break;
    case VK_SPACE:
        if (onMapOnly) {
            mView.followSelf = true;
            if (self.valid) mView.dim = self.dim;
        }
        break;
    case VK_OEM_PLUS:
    case VK_ADD:
        if (onMapOnly) mView.scale = std::clamp(mView.scale * 1.25f, kMinScale, kMaxScale);
        break;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        if (onMapOnly) mView.scale = std::clamp(mView.scale / 1.25f, kMinScale, kMaxScale);
        break;
    default: break;
    }
}

// ---------------------------------------------------------------- world ----

void MapUi::syncWorld() {
    auto id = AtlasClient::instance().worldId();
    if (mLeaveRequested.exchange(false) || id != mWorld) {
        if (mWaypoints.loaded()) mWaypoints.save();
        mWaypoints.unload();
        mTiles.clear();
        mMapOpen = mMenuOpen = mSettingsOpen = mHelpOpen = false;
        cancelReplaySelect();
        mEditor.open = mReplay.open = false;
        mWorld       = id;
        if (!id.empty()) mWaypoints.load(mDataRoot / "waypoints" / (id + ".json"));
    }
}

std::vector<MapUi::WpView> MapUi::waypointViews() const {
    std::vector<WpView> out;
    auto const&         items = mWaypoints.items();
    for (std::size_t i = 0; i < items.size(); ++i) out.push_back({items[i], false, i, 0, {}});
    for (auto const& s : AtlasClient::instance().sharedWaypoints()) {
        Waypoint w{s.name, s.x, s.y, s.z, s.dim, s.color, true, s.initials, false};
        out.push_back({std::move(w), true, 0, s.id, s.owner});
    }
    return out;
}

void MapUi::toast(std::string text) {
    log(text);
    mToasts.push_back({std::move(text), std::chrono::steady_clock::now() + std::chrono::seconds(5)});
    if (mToasts.size() > 4) mToasts.erase(mToasts.begin());
}

void MapUi::teleport(int dim, double x, double y, double z) {
    auto& c = AtlasClient::instance();
    if (!(c.features() & proto::FeatureTeleport)) {
        toast(tr(Str::NoTeleport));
        return;
    }
    c.requestTeleport(dim, static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
}

void MapUi::openEditorNew(int x, int y, int z, int dim) {
    mEditorFocus = true;
    if (!mWaypoints.loaded()) return;
    mEditor       = {};
    mEditor.open  = true;
    std::snprintf(mEditor.name, sizeof(mEditor.name), "%s", mWaypoints.nextName().c_str());
    mEditor.x     = x;
    mEditor.y     = y;
    mEditor.z     = z;
    mEditor.dim   = dim;
    mEditor.color = kWaypointColors[mWaypoints.items().size() % std::size(kWaypointColors)];
}

void MapUi::openEditorFor(WpView const& v) {
    mEditorFocus = true;
    mEditor          = {};
    mEditor.open     = true;
    mEditor.index    = v.shared ? -1 : static_cast<int>(v.index);
    mEditor.sharedId = v.shared ? v.sharedId : 0;
    mEditor.shared   = v.shared;
    std::snprintf(mEditor.name, sizeof(mEditor.name), "%s", v.w.name.c_str());
    std::snprintf(mEditor.initials, sizeof(mEditor.initials), "%s", v.w.initials.c_str());
    mEditor.x     = v.w.x;
    mEditor.y     = v.w.y;
    mEditor.z     = v.w.z;
    mEditor.dim   = v.w.dim;
    mEditor.color = v.w.color;
}

// ---------------------------------------------------------------- frame ----

void MapUi::changeSettings(std::function<void(Settings&)> change) {
    std::lock_guard lock(mChangeMutex);
    mChanges.push_back(std::move(change));
}

void MapUi::frame() {
    {
        std::vector<std::function<void(Settings&)>> changes;
        {
            std::lock_guard lock(mChangeMutex);
            changes.swap(mChanges);
        }
        for (auto const& change : changes) change(mSettings);
        if (!changes.empty()) mSettings.save();
    }
    setLanguage(mSettings.language != Lang::Unknown ? mSettings.language : mGameLang.load());
    syncWorld();
    mc::beginFrame(mSettings.guiScale, mSettingsOpen);
    g_wpStyle = mSettings.waypointStyle;
    mTiles.beginFrame({mSettings.slopes, mSettings.waterOpacity, mSettings.depthShading, mSettings.biomeBlend});
    auto& client = AtlasClient::instance();
    auto  self   = client.self();
    ImGuiIO& io  = ImGui::GetIO();

    // Mouse input that reached LeviLamina but not the window (see onMouse). A wheel
    // the window delivered recently wins, so a real mouse is not counted twice.
    {
        mWin32WheelAge = io.MouseWheel != 0 ? 0 : mWin32WheelAge + 1;
        int wheel      = mPendingWheel.exchange(0);
        if (wheel && mWin32WheelAge > 30) io.AddMouseWheelEvent(0.f, static_cast<float>(wheel));
        int state = mButtonState.load();
        if (state != mAppliedButtons && gfx::msSinceWin32Mouse() < 1000) mAppliedButtons = state; // the window has it already
        if (state != mAppliedButtons) {
            static constexpr int kButtons[3] = {ImGuiMouseButton_Left, ImGuiMouseButton_Right, ImGuiMouseButton_Middle};
            for (int b = 0; b < 3; ++b)
                if ((state ^ mAppliedButtons) & (1 << b)) io.AddMouseButtonEvent(kButtons[b], (state & (1 << b)) != 0);
            mAppliedButtons = state;
        }
    }

    // The key that opens the map can arrive a second time through the window: not to close it again (handleKey).
    // Nor the other way round: the key that closed it through the window can still arrive here a frame later.
    auto const justHandled = [&](int key) {
        auto const it = mKeyHandledAt.find(key);
        return it != mKeyHandledAt.end() && std::chrono::steady_clock::now() - it->second < std::chrono::milliseconds(150);
    };
    if (mToggleMap.exchange(false) && !justHandled('M')) {
        mMapOpen = !mMapOpen;
        mKeyHandledAt['M'] = std::chrono::steady_clock::now();
        if (mMapOpen) {
            mView.followSelf = true;
            if (self.valid) mView.dim = self.dim;
        }
    }
    if (mOpenSettings.exchange(false)) mSettingsOpen = true;
    if (mToggleMenu.exchange(false) && !justHandled('U')) {
        mKeyHandledAt['U'] = std::chrono::steady_clock::now();
        if (!mMapOpen) {
            mMapOpen = mMenuOpen = true;
            mView.followSelf = true;
            if (self.valid) mView.dim = self.dim;
        } else {
            mMenuOpen = !mMenuOpen;
        }
    }
    if (mToggleMinimap.exchange(false)) {
        mSettings.minimap = !mSettings.minimap;
        mSettings.save();
    }
    if (mNewAtSelf.exchange(false) && self.valid)
        openEditorNew(static_cast<int>(std::floor(self.x)), static_cast<int>(std::floor(self.y)), static_cast<int>(std::floor(self.z)), self.dim);
    for (auto& n : client.takeNotices()) toast(localizeNotice(n, language()));
    if (auto death = client.takeDeath(); death && mSettings.deathpoints && mWaypoints.loaded()) {
        auto& items = mWaypoints.items();
        items.erase(std::remove_if(items.begin(), items.end(), [](Waypoint const& w) { return w.death; }), items.end());
        mWaypoints.add({tr(Str::DeathpointName), static_cast<int>(std::floor(death->x)), static_cast<int>(std::floor(death->y)),
                        static_cast<int>(std::floor(death->z)), death->dim, 0x9E9E9E, true, "×", true});
        toast(tr(Str::DeathpointSaved));
    }
    if (auto r = mExport.takeResult(); !r.empty()) toast(r);
    if (self.valid) {
        auto now = std::chrono::steady_clock::now();
        if (now - mTrailAt > std::chrono::seconds(1)) {
            mTrailAt = now;
            bool moved = mTrail.empty() || std::get<0>(mTrail.back()) != self.dim
                      || std::hypot(std::get<1>(mTrail.back()) - self.x, std::get<2>(mTrail.back()) - self.z) > 2.0;
            if (moved) mTrail.emplace_back(self.dim, self.x, self.z);
            if (mTrail.size() > 300) mTrail.pop_front();
        }
        // temporary waypoints disappear on arrival
        auto& items = mWaypoints.items();
        auto  it    = std::find_if(items.begin(), items.end(), [&](Waypoint const& w) {
            return w.temporary && w.dim == self.dim && std::hypot(w.x + 0.5 - self.x, w.z + 0.5 - self.z) < 4.0;
        });
        if (it != items.end()) {
            mWaypoints.remove(static_cast<std::size_t>(it - items.begin()));
            toast(tr(Str::TempReached));
        }
    }
    syncFaces();

    bool capturing = mMapOpen || mMenuOpen || mEditor.open || mSettingsOpen || mHelpOpen || mReplay.open;
    mTextInput     = io.WantTextInput;
    std::vector<int> pending;
    {
        std::lock_guard lock(mKeyMutex);
        pending.swap(mPendingKeys);
        // editing keys for a text field that only reached LeviLamina
        for (int vk : mPendingFieldKeys) {
            ImGuiKey k = vk == VK_RETURN ? ImGuiKey_Enter : vk == VK_BACK ? ImGuiKey_Backspace : vk == VK_ESCAPE ? ImGuiKey_Escape
                       : vk == VK_DELETE ? ImGuiKey_Delete : vk == VK_LEFT ? ImGuiKey_LeftArrow : vk == VK_RIGHT ? ImGuiKey_RightArrow : ImGuiKey_None;
            if (k == ImGuiKey_None) continue;
            io.AddKeyEvent(k, true);
            io.AddKeyEvent(k, false);
        }
        mPendingFieldKeys.clear();
    }
    // Esc straight from the keyboard state as well: on some setups the game takes the
    // first press before either the window or LeviLamina passes it on.
    {
        HWND fg     = GetForegroundWindow();
        bool escNow = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 && fg && fg == gfx::window();
        if (capturing && escNow && !mEscWasDown) pending.push_back(VK_ESCAPE);
        mEscWasDown = escNow;
    }
    if (capturing && !io.WantTextInput) {
        static constexpr std::pair<ImGuiKey, int> kKeys[] = {
            {ImGuiKey_Escape, VK_ESCAPE}, {ImGuiKey_M, 'M'},         {ImGuiKey_U, 'U'},           {ImGuiKey_B, 'B'},
            {ImGuiKey_G, 'G'},           {ImGuiKey_Space, VK_SPACE}, {ImGuiKey_Equal, VK_OEM_PLUS}, {ImGuiKey_KeypadAdd, VK_ADD},
            {ImGuiKey_Minus, VK_OEM_MINUS}, {ImGuiKey_KeypadSubtract, VK_SUBTRACT}, {ImGuiKey_C, 'C'}, {ImGuiKey_PageUp, VK_PRIOR},
            {ImGuiKey_PageDown, VK_NEXT}};
        for (auto [ik, vk] : kKeys)
            if (ImGui::IsKeyPressed(ik, false)) handleKey(vk);
        for (int vk : pending) handleKey(vk);
    }
    if (mMapOpen != mLoggedOpen) {
        mLoggedOpen = mMapOpen;
        log(mMapOpen ? "world map opened" : "world map closed");
    }

    if (mSettings.worldWaypoints && !mMapOpen && self.valid && !self.inMenu && !mGameMenuOpen) drawWorldWaypoints();
    if (mSettings.minimap && !mMapOpen && self.valid && !self.inMenu && !mGameMenuOpen) drawMinimap();
    if (!mMapOpen) mMenuOpen = mGotoOpen = false; // the waypoint list is part of the map screen
    if (mMapOpen && !mSettingsOpen) drawWorldMap();
    if (mSettingsOpen) drawSettings();
    else mResetArmed = false, mSettingsPage = mSettingsSection = 0, mSettingsSearch[0] = 0; // opens on the first page
    if (mHelpOpen) drawHelp();
    if ((mReplaySelect || mReplay.open) && !beousOn()) mReplay.open = false, cancelReplaySelect(); // turned off, or left the server
    if (mReplay.open) drawReplayDialog();
    if (mEditor.open) drawEditor();
    if (!mMapOpen) drawToasts(io.DisplaySize.y * 0.12f);
    bool const now = mMapOpen || mMenuOpen || mEditor.open || mSettingsOpen || mHelpOpen || mReplay.open;
    if (mCapturing && !now) mClosedAt = GetTickCount64();
    mCapturing = now;
}

// -------------------------------------------------------------- terrain ----

namespace {

// The part of an axis-aligned image (tex) or flat rectangle (no tex) inside a circle:
// the circle as a polygon, cut by the rectangle's four sides, textured across it.
void addInCircle(ImDrawList* dl, ImTextureID tex, ImVec2 a, ImVec2 b, ImVec2 uva, ImVec2 uvb, ImU32 col, ImVec2 c, float r) {
    float const nx = std::clamp(c.x, a.x, b.x) - c.x, ny = std::clamp(c.y, a.y, b.y) - c.y;
    if (nx * nx + ny * ny >= r * r) return; // wholly outside
    auto inside = [&](float x, float y) { return (x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) <= r * r; };
    if (inside(a.x, a.y) && inside(b.x, a.y) && inside(a.x, b.y) && inside(b.x, b.y)) { // wholly inside
        if (tex) dl->AddImage(tex, a, b, uva, uvb, col);
        else dl->AddRectFilled(a, b, col);
        return;
    }
    constexpr int       kSeg = 128;
    std::vector<ImVec2> poly, next;
    poly.reserve(kSeg + 8);
    for (int i = 0; i < kSeg; ++i) {
        float const t = 6.2831853f * i / kSeg;
        poly.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)});
    }
    // keep the side of each edge where the rectangle is (Sutherland-Hodgman)
    auto cut = [&](int axis, float v, bool keepAbove) {
        next.clear();
        for (std::size_t i = 0; i < poly.size(); ++i) {
            ImVec2 const p = poly[i], q = poly[(i + 1) % poly.size()];
            float const  pv = axis ? p.y : p.x, qv = axis ? q.y : q.x;
            bool const   pin = keepAbove ? pv >= v : pv <= v, qin = keepAbove ? qv >= v : qv <= v;
            if (pin) next.push_back(p);
            if (pin != qin) {
                float const t = (v - pv) / (qv - pv);
                next.push_back({p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t});
            }
        }
        poly.swap(next);
    };
    cut(0, a.x, true);
    cut(0, b.x, false);
    cut(1, a.y, true);
    cut(1, b.y, false);
    int const n = static_cast<int>(poly.size());
    if (n < 3) return;
    if (!tex) {
        dl->AddConvexPolyFilled(poly.data(), n, col);
        return;
    }
    dl->PushTextureID(tex);
    dl->PrimReserve((n - 2) * 3, n);
    auto const base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    for (auto const& p : poly) {
        ImVec2 const uv{uva.x + (p.x - a.x) / (b.x - a.x) * (uvb.x - uva.x), uva.y + (p.y - a.y) / (b.y - a.y) * (uvb.y - uva.y)};
        dl->PrimWriteVtx(p, uv, col);
    }
    for (int i = 1; i + 1 < n; ++i) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + i + 1));
    }
    dl->PopTextureID();
}

} // namespace

void MapUi::drawTerrain(ImDrawList* dl, float x0, float y0, float x1, float y1, double cx, double cz, float scale, int dim, int layer, bool request) {
    auto&      client = AtlasClient::instance();
    bool const cave   = layer != proto::kSurface;
    auto const store  = client.storeRef(cave);
    int const  vdim   = cave ? proto::caveDim(dim, layer) : dim;
    if (!store) return;
    float const  mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
    double const wx0 = cx + (x0 - mx) / scale, wx1 = cx + (x1 - mx) / scale;
    double const wz0 = cz + (y0 - my) / scale, wz1 = cz + (y1 - my) / scale;
    int const    rx0 = floorDiv(static_cast<int>(std::floor(wx0)), kRegionBlocks);
    int const    rx1 = floorDiv(static_cast<int>(std::floor(wx1)), kRegionBlocks);
    int const    rz0 = floorDiv(static_cast<int>(std::floor(wz0)), kRegionBlocks);
    int const    rz1 = floorDiv(static_cast<int>(std::floor(wz1)), kRegionBlocks);
    auto toScreen = [&](double wx, double wz) { return ImVec2(mx + static_cast<float>((wx - cx) * scale), my + static_cast<float>((wz - cz) * scale)); };
    // everything goes through these two, so a round minimap stays round
    auto image = [&](ID3D11ShaderResourceView* srv, ImVec2 p0, ImVec2 p1, ImVec2 uv0 = {0, 0}, ImVec2 uv1 = {1, 1}) {
        auto const id = reinterpret_cast<ImTextureID>(srv);
        if (mTerrainCircleR > 0) addInCircle(dl, id, p0, p1, uv0, uv1, IM_COL32_WHITE, ImVec2{mTerrainCircleX, mTerrainCircleY}, mTerrainCircleR);
        else dl->AddImage(id, p0, p1, uv0, uv1);
    };
    auto fill = [&](ImVec2 p0, ImVec2 p1, ImU32 col) {
        if (mTerrainCircleR > 0) addInCircle(dl, {}, p0, p1, {}, {}, col, ImVec2{mTerrainCircleX, mTerrainCircleY}, mTerrainCircleR);
        else dl->AddRectFilled(p0, p1, col);
    };

    if (scale >= 1.0f) dl->AddCallback(&setPointSampler, nullptr);
    int const level = scale >= 0.4f ? 0 : std::clamp(static_cast<int>(std::floor(std::log2(1.0f / scale))), 1, 6);
    // Under a tile that is not ready yet: the same ground from a coarser level, else
    // from the finer one, whichever is already made (no holes while zooming).
    auto tileRect = [&](int lv, int x, int z) {
        double const span = 256.0 * (1 << lv);
        return std::pair{toScreen(x * span, z * span), toScreen(x * span + span, z * span + span)};
    };
    auto fallback = [&](int lv, int x, int z) {
        for (int k = 1; k <= 4 && lv + k <= 8; ++k) {
            int const  m  = 1 << k;
            int const  px = floorDiv(x, m), pz = floorDiv(z, m);
            if (auto* srv = mTiles.cached(vdim, lv + k, px, pz)) {
                float const u = static_cast<float>(x - px * m) / m, v = static_cast<float>(z - pz * m) / m, w = 1.f / m;
                auto [p0, p1] = tileRect(lv, x, z);
                image(srv, p0, p1, {u, v}, {u + w, v + w});
                return;
            }
        }
        if (lv == 0) return;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i)
                if (auto* srv = mTiles.cached(vdim, lv - 1, x * 2 + i, z * 2 + j)) {
                    auto [p0, p1] = tileRect(lv - 1, x * 2 + i, z * 2 + j);
                    image(srv, p0, p1);
                }
    };
    // tiles nearest the middle of the view first: they are built first
    int const n  = 1 << level;
    int const t0 = floorDiv(rx0, n), t1 = floorDiv(rx1, n), u0 = floorDiv(rz0, n), u1 = floorDiv(rz1, n);
    std::vector<std::pair<int, int>> tiles;
    for (int tz = u0; tz <= u1; ++tz)
        for (int tx = t0; tx <= t1; ++tx) tiles.emplace_back(tx, tz);
    double const ccx = cx / (256.0 * n) - 0.5, ccz = cz / (256.0 * n) - 0.5;
    std::sort(tiles.begin(), tiles.end(), [&](auto const& a, auto const& b) {
        return (a.first - ccx) * (a.first - ccx) + (a.second - ccz) * (a.second - ccz) < (b.first - ccx) * (b.first - ccx) + (b.second - ccz) * (b.second - ccz);
    });
    for (auto const& [tx, tz] : tiles) {
        auto [p0, p1] = tileRect(level, tx, tz);
        if (level == 0) {
            if (auto* srv = mTiles.region(store, {vdim, tx, tz})) {
                image(srv, p0, p1);
            } else if (client.serverHas({dim, tx, tz})) {
                fill(p0, p1, IM_COL32(22, 22, 26, 255));
                fallback(0, tx, tz);
            }
        } else {
            bool complete = true;
            auto* srv     = mTiles.lod(store, vdim, level, tx, tz, &complete);
            if (!complete) fallback(level, tx, tz);
            if (srv) image(srv, p0, p1);
        }
    }
    if (scale >= 1.0f) dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    // Ask the server for what is visible, nearest the centre first (not every frame).
    if (request && ++mRequestTick % 8 == 0) {
        std::vector<RegionPos> wanted;
        if (static_cast<long long>(rx1 - rx0 + 1) * (rz1 - rz0 + 1) <= 20000) {
            for (int rz = rz0; rz <= rz1; ++rz)
                for (int rx = rx0; rx <= rx1; ++rx) wanted.push_back({dim, rx, rz});
            auto dist = [&](RegionPos const& p) {
                double dx = p.x * 256.0 + 128 - cx, dz = p.z * 256.0 + 128 - cz;
                return dx * dx + dz * dz;
            };
            std::sort(wanted.begin(), wanted.end(), [&](auto const& a, auto const& b) { return dist(a) < dist(b); });
            if (wanted.size() > 1500) wanted.resize(1500);
        }
        client.want(dim, std::move(wanted), layer);
    }
}

// ------------------------------------------------------------ world map ----

void MapUi::drawWorldMap() {
    auto&    client = AtlasClient::instance();
    auto     self   = client.self();
    ImGuiIO& io     = ImGui::GetIO();
    ImVec2   ds     = io.DisplaySize;
    float const ipx = std::clamp(std::round(ds.y / 540.f), 1.f, 4.f); // one icon pixel (Minecraft GUI scale)
    float    B      = ipx * 20;                                       // button size

    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ds);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("##atlas_world_map", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus
                     | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({0, 0}, ds, IM_COL32(0, 0, 0, 255));

    if (mView.followSelf && self.valid && self.dim == mView.dim) {
        mView.cx = self.x;
        mView.cz = self.z;
    }
    float const mx = ds.x * 0.5f, my = ds.y * 0.5f;
    auto toWorldX = [&](float sx) { return mView.cx + (sx - mx) / mView.scale; };
    auto toWorldZ = [&](float sy) { return mView.cz + (sy - my) / mView.scale; };
    auto toScreen = [&](double wx, double wz) {
        return ImVec2(mx + static_cast<float>((wx - mView.cx) * mView.scale), my + static_cast<float>((wz - mView.cz) * mView.scale));
    };

    // ---- terrain and overlays on it ----
    int const layer = activeLayer(mView.dim);
    drawTerrain(dl, 0, 0, ds.x, ds.y, mView.cx, mView.cz, mView.scale, mView.dim, layer, true);
    if (mSettings.chunkGrid && mView.scale >= 1.5f) {
        double x0 = std::floor(toWorldX(0) / 16) * 16, z0 = std::floor(toWorldZ(0) / 16) * 16;
        for (double x = x0; toScreen(x, 0).x < ds.x; x += 16) {
            bool region = std::fmod(std::fabs(x), 256.0) < 0.5;
            dl->AddLine({toScreen(x, 0).x, 0}, {toScreen(x, 0).x, ds.y}, region ? IM_COL32(0, 0, 0, 110) : IM_COL32(0, 0, 0, 45));
        }
        for (double z = z0; toScreen(0, z).y < ds.y; z += 16) {
            bool region = std::fmod(std::fabs(z), 256.0) < 0.5;
            dl->AddLine({0, toScreen(0, z).y}, {ds.x, toScreen(0, z).y}, region ? IM_COL32(0, 0, 0, 110) : IM_COL32(0, 0, 0, 45));
        }
    }

    // the chunk under the cursor
    if (mMapHovered && mView.scale * 16.f >= 4.f) {
        double const hx = std::floor(toWorldX(io.MousePos.x) / 16) * 16, hz = std::floor(toWorldZ(io.MousePos.y) / 16) * 16;
        ImVec2 const p0 = toScreen(hx, hz), p1 = toScreen(hx + 16, hz + 16);
        dl->AddRectFilled(p0, p1, IM_COL32(255, 255, 255, 48));
        dl->AddRect(p0, p1, IM_COL32(255, 255, 255, 110));
    }

    // Beous replay areas
    std::string hoveredReplay;
    if (mSettings.showReplayAreas && beousOn()) {
        for (auto const& a : client.replayAreas()) {
            if (a.dim != mView.dim) continue;
            ImVec2 p0 = toScreen(a.x1, a.z1), p1 = toScreen(a.x2 + 1.0, a.z2 + 1.0);
            dl->AddRectFilled(p0, p1, IM_COL32(229, 57, 53, 28));
            dl->AddRect(p0, p1, IM_COL32(229, 57, 53, 230), 0, 0, 2.f);
            std::string label = "REC " + a.name + (a.title.empty() ? "" : "  " + a.title);
            float const r     = mc::hudSize() * 0.28f;
            dl->AddCircleFilled({p0.x + 6 + r, p0.y + 3 + mc::hudSize() * 0.5f}, r, IM_COL32(229, 57, 53, 255));
            mc::hudText(dl, {p0.x + 10 + r * 2, p0.y + 3}, IM_COL32(255, 120, 110, 255), label.c_str());
            if (io.MousePos.x >= p0.x && io.MousePos.x <= p1.x && io.MousePos.y >= p0.y && io.MousePos.y <= p1.y) hoveredReplay = a.name;
        }
        // where each Beous camera (`cam`) stands
        auto const areas = client.replayAreas();
        for (auto const& c : client.replayCams()) {
            auto a = std::find_if(areas.begin(), areas.end(), [&](auto const& r) { return r.name == c.name; });
            if (a == areas.end() || a->dim != mView.dim) continue;
            ImVec2 const p = toScreen(c.x, c.z);
            float const  s = std::clamp(B * 0.5f, 12.f, 22.f);
            dl->AddCircleFilled(p, s * 0.62f, IM_COL32(0, 0, 0, 150));
            icon::draw(dl, icon::Kind::Camera, p, s * 0.8f, IM_COL32(255, 120, 110, 255));
        }
    }
    // the area (or camera) being picked: whole chunks
    if (mReplaySelect && mHasSel) {
        int c[4];
        selBounds(c);
        ImVec2 const p0 = toScreen(c[0] * 16.0, c[1] * 16.0), p1 = toScreen((c[2] + 1) * 16.0, (c[3] + 1) * 16.0);
        dl->AddRectFilled(p0, p1, IM_COL32(255, 210, 60, 40));
        int const cw = c[2] - c[0] + 1, ch = c[3] - c[1] + 1;
        if (mView.scale * 16.f >= 5.f && cw <= 256 && ch <= 256) { // its chunks
            for (int i = 1; i < cw; ++i) {
                float const x = toScreen((c[0] + i) * 16.0, 0).x;
                dl->AddLine({x, p0.y}, {x, p1.y}, IM_COL32(255, 210, 60, 70));
            }
            for (int i = 1; i < ch; ++i) {
                float const y = toScreen(0, (c[1] + i) * 16.0).y;
                dl->AddLine({p0.x, y}, {p1.x, y}, IM_COL32(255, 210, 60, 70));
            }
        }
        dl->AddRect(p0, p1, IM_COL32(255, 210, 60, 255), 0, 0, 2.f);
        float const h = 4.f; // handles on the edges: drag them a chunk at a time
        for (ImVec2 q : {ImVec2{p0.x, (p0.y + p1.y) * 0.5f}, ImVec2{p1.x, (p0.y + p1.y) * 0.5f}, ImVec2{(p0.x + p1.x) * 0.5f, p0.y},
                         ImVec2{(p0.x + p1.x) * 0.5f, p1.y}, p0, p1, ImVec2{p0.x, p1.y}, ImVec2{p1.x, p0.y}})
            dl->AddRectFilled({q.x - h, q.y - h}, {q.x + h, q.y + h}, IM_COL32(255, 210, 60, 255));
        if (mReplayCam) {
            ImVec2 const p = toScreen(mCamCX * 16 + 8.0, mCamCZ * 16 + 8.0);
            float const  s = std::clamp(B * 0.5f, 12.f, 22.f);
            dl->AddCircleFilled(p, s * 0.62f, IM_COL32(0, 0, 0, 160));
            icon::draw(dl, icon::Kind::Camera, p, s * 0.8f, IM_COL32(255, 220, 90, 255));
        }
        char sz[160];
        if (mReplayCam) std::snprintf(sz, sizeof(sz), tr(Str::CamSize), mCamR, cw, ch, cw * 16, ch * 16);
        else std::snprintf(sz, sizeof(sz), tr(Str::AreaSize), cw, ch, cw * 16, ch * 16);
        if (!mReplay.open) labelBox(dl, {(p0.x + p1.x) * 0.5f, p1.y + 6}, IM_COL32_WHITE, sz);
    }

    // waypoints (topmost last), with hover
    auto                  views = waypointViews();
    std::optional<WpView> hoveredWp;
    float const           wpSize = std::clamp(B * 0.62f, 14.f, 26.f) * mSettings.waypointScale;
    if (mSettings.showWaypoints) {
        for (auto const& v : views) {
            if (!v.w.visible || v.w.dim != mView.dim) continue;
            ImVec2 p = toScreen(v.w.x + 0.5, v.w.z + 0.5);
            if (p.x < -40 || p.y < -40 || p.x > ds.x + 40 || p.y > ds.y + 40) continue;
            p.y -= waypointTip(wpSize); // pennants point at the spot
            drawWaypointIcon(dl, p, wpSize, v.w.color, waypointInitials(v.w.name, v.w.initials), v.shared, false);
            if (std::fabs(io.MousePos.x - p.x) <= wpSize * 0.6f && std::fabs(io.MousePos.y - p.y) <= wpSize * 0.6f) hoveredWp = v;
        }
        if (hoveredWp) {
            ImVec2 p = toScreen(hoveredWp->w.x + 0.5, hoveredWp->w.z + 0.5);
            p.y -= waypointTip(wpSize);
            char   label[256];
            if (self.valid && self.dim == hoveredWp->w.dim) {
                double dx = hoveredWp->w.x + 0.5 - self.x, dz = hoveredWp->w.z + 0.5 - self.z, dy = hoveredWp->w.y - self.y;
                char by[96] = "";
                if (hoveredWp->shared) std::snprintf(by, sizeof(by), tr(Str::SharedBy), hoveredWp->owner.c_str());
                std::snprintf(label, sizeof(label), "%s (%.0fm)%s%s", hoveredWp->w.name.c_str(), std::sqrt(dx * dx + dy * dy + dz * dz),
                              hoveredWp->shared ? "  " : "", by);
            } else {
                std::snprintf(label, sizeof(label), "%s", hoveredWp->w.name.c_str());
            }
            labelBox(dl, {p.x, p.y - wpSize - 14}, IM_COL32_WHITE, label);
        }
    }

    // footsteps
    if (mSettings.footsteps) {
        float const r = std::max(1.5f, B * 0.06f);
        for (auto const& [d, fx, fz] : mTrail) {
            if (d != mView.dim) continue;
            ImVec2 p = toScreen(fx, fz);
            dl->AddRectFilled({p.x - r, p.y - r}, {p.x + r, p.y + r}, IM_COL32(0, 0, 0, 150));
            dl->AddRectFilled({p.x - r * 0.5f, p.y - r * 0.5f}, {p.x + r * 0.5f, p.y + r * 0.5f}, IM_COL32(255, 255, 255, 200));
        }
    }

    // players and self
    std::optional<proto::PlayerInfo> hoveredPlayer;
    if (mSettings.showPlayers) {
        for (auto const& pl : client.players()) {
            if (pl.dim != mView.dim || pl.name == self.name) continue;
            ImVec2 p = toScreen(pl.x, pl.z);
            drawPlayer(dl, p, B * 0.62f, pl.id, pl.yaw);
            labelBox(dl, {p.x, p.y + B * 0.45f}, IM_COL32_WHITE, pl.name.c_str());
            if (std::fabs(io.MousePos.x - p.x) <= B * 0.4f && std::fabs(io.MousePos.y - p.y) <= B * 0.4f) hoveredPlayer = pl;
        }
    }
    if (mSettings.showArrow && self.valid && self.dim == mView.dim) drawArrow(dl, toScreen(self.x, self.z), self.yaw, B * 0.42f, rgbCol(mSettings.arrowColor), IM_COL32(0, 0, 0, 255));

    // ---- input on the map ----
    bool const inPanel   = mMenuOpen && io.MousePos.x >= mPanelX0 && io.MousePos.x < mPanelX1;
    bool const overUi    = ImGui::IsAnyItemHovered() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) || inPanel || mEditor.open
                       || mSettingsOpen || mHelpOpen || mReplay.open || ImGui::GetIO().WantTextInput;
    bool const mapHovered = ImGui::IsWindowHovered() && !overUi;
    mMapHovered           = mapHovered && mSelDrag == 0;
    int const hcx = floorDiv(static_cast<int>(std::floor(toWorldX(io.MousePos.x))), 16);
    int const hcz = floorDiv(static_cast<int>(std::floor(toWorldZ(io.MousePos.y))), 16);
    // Over the picked area: which edges (or the inside) a drag would take.
    int selHit = 0;
    if (mReplaySelect && mHasSel && mSelDrag == 0) {
        int c[4];
        selBounds(c);
        ImVec2 const p0 = toScreen(c[0] * 16.0, c[1] * 16.0), p1 = toScreen((c[2] + 1) * 16.0, (c[3] + 1) * 16.0);
        float const  tol = 7.f;
        ImVec2 const m   = io.MousePos;
        if (m.x >= p0.x - tol && m.x <= p1.x + tol && m.y >= p0.y - tol && m.y <= p1.y + tol) {
            if (std::fabs(m.x - p0.x) <= tol) selHit |= 4;
            else if (std::fabs(m.x - p1.x) <= tol) selHit |= 8;
            if (std::fabs(m.y - p0.y) <= tol) selHit |= 16;
            else if (std::fabs(m.y - p1.y) <= tol) selHit |= 32;
            if (!selHit) selHit = 2;
        }
    }
    int const cursorSel = mSelDrag ? mSelDrag : selHit;
    if (mReplaySelect && (mapHovered || mSelDrag) && cursorSel) {
        bool const ew = cursorSel & 12, ns = cursorSel & 48;
        ImGui::SetMouseCursor(cursorSel <= 2 ? (cursorSel == 2 ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Arrow)
                              : ew && ns ? (((cursorSel & 4) != 0) == ((cursorSel & 16) != 0) ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW)
                              : ew       ? ImGuiMouseCursor_ResizeEW
                                         : ImGuiMouseCursor_ResizeNS);
    }
    if (mapHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (mReplaySelect) {
            int hit = selHit;
            if (!hit) { // a new area here (or the camera moves here)
                if (mReplayCam) mCamCX = hcx, mCamCZ = hcz, hit = 2;
                else mSelC[0] = mSelC[2] = hcx, mSelC[1] = mSelC[3] = hcz, hit = 1;
                mHasSel = true;
            }
            mSelDrag = hit;
            mDragCX  = hcx;
            mDragCZ  = hcz;
            if (mReplayCam) mDragOrig[0] = mCamCX, mDragOrig[1] = mCamCZ, mDragOrig[2] = mCamR;
            else std::copy(std::begin(mSelC), std::end(mSelC), mDragOrig);
        } else {
            mDragging = true;
        }
    }
    if (mSelDrag) {
        if (!mReplaySelect || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            mSelDrag = 0;
        } else {
            int const dx = hcx - mDragCX, dz = hcz - mDragCZ;
            if (mReplayCam) {
                if (mSelDrag == 2) {
                    mCamCX = mDragOrig[0] + dx, mCamCZ = mDragOrig[1] + dz;
                } else { // an edge: the square grows or shrinks around the camera
                    int r = 0;
                    if (mSelDrag & 12) r = std::max(r, std::abs(hcx - mCamCX));
                    if (mSelDrag & 48) r = std::max(r, std::abs(hcz - mCamCZ));
                    mCamR = std::clamp(r, 2, 64);
                }
            } else if (mSelDrag == 1) {
                mSelC[0] = std::min(mDragCX, hcx), mSelC[2] = std::max(mDragCX, hcx);
                mSelC[1] = std::min(mDragCZ, hcz), mSelC[3] = std::max(mDragCZ, hcz);
            } else if (mSelDrag == 2) {
                mSelC[0] = mDragOrig[0] + dx, mSelC[2] = mDragOrig[2] + dx;
                mSelC[1] = mDragOrig[1] + dz, mSelC[3] = mDragOrig[3] + dz;
            } else {
                if (mSelDrag & 4) mSelC[0] = std::min(mDragOrig[0] + dx, mSelC[2]);
                if (mSelDrag & 8) mSelC[2] = std::max(mDragOrig[2] + dx, mSelC[0]);
                if (mSelDrag & 16) mSelC[1] = std::min(mDragOrig[1] + dz, mSelC[3]);
                if (mSelDrag & 32) mSelC[3] = std::max(mDragOrig[3] + dz, mSelC[1]);
            }
        }
    }
    if (mDragging) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) {
                mView.cx -= io.MouseDelta.x / mView.scale;
                mView.cz -= io.MouseDelta.y / mView.scale;
                mView.followSelf = false;
            }
        } else {
            mDragging = false;
        }
    }
    if (mapHovered && io.MouseWheel != 0) {
        float old   = mView.scale;
        mView.scale = std::clamp(old * std::pow(1.2f, io.MouseWheel), kMinScale, kMaxScale);
        if (!mView.followSelf) {
            double wx = mView.cx + (io.MousePos.x - mx) / old, wz = mView.cz + (io.MousePos.y - my) / old;
            mView.cx  = wx - (io.MousePos.x - mx) / mView.scale;
            mView.cz  = wz - (io.MousePos.y - my) / mView.scale;
        }
    }
    if (!io.WantTextInput && !overUi) { // WASD / arrow keys pan
        float step = 12.0f / mView.scale;
        if (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_UpArrow)) mView.cz -= step, mView.followSelf = false;
        if (ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_DownArrow)) mView.cz += step, mView.followSelf = false;
        if (ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_LeftArrow)) mView.cx -= step, mView.followSelf = false;
        if (ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_RightArrow)) mView.cx += step, mView.followSelf = false;
    }

    // ---- right click menu ----
    int const bx = static_cast<int>(std::floor(toWorldX(io.MousePos.x)));
    int const bz = static_cast<int>(std::floor(toWorldZ(io.MousePos.y)));
    ColumnSample col;
    std::string  block;
    auto* const  colStore = layer == proto::kSurface ? client.store() : client.caveStore();
    int const    colDim   = layer == proto::kSurface ? mView.dim : proto::caveDim(mView.dim, layer);
    bool const   known    = colStore && mTiles.column(*colStore, colDim, bx, bz, col, block) && !(col.block && block == "minecraft:air");
    if (mapHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        mCtxX = bx;
        mCtxZ = bz;
        mCtxY = known ? col.height + 1 : (self.valid ? static_cast<int>(self.y) : 64);
        mCtxWaypoint = hoveredWp;
        mCtxReplay   = hoveredReplay;
        mCtxPlayer   = hoveredPlayer;
        mDeleteArmed = false;
        mCtxTarget   = hoveredPlayer ? Target::Player : hoveredWp ? Target::Waypoint : !hoveredReplay.empty() ? Target::Replay : Target::Ground;
        mOpenCtx     = true;
    }
    // Xaero-style right-click menu: a title row in the target's colour, rows below.
    if (mOpenCtx) {
        mOpenCtx = false;
        mc::openMenu("##atlas_ctx");
    }
    {
        char          head[160];
        std::uint32_t headCol = 0x2B4A7A;
        if (mCtxTarget == Target::Waypoint && mCtxWaypoint) {
            std::snprintf(head, sizeof(head), "%s", mCtxWaypoint->w.name.c_str());
            auto c  = mCtxWaypoint->w.color;
            headCol = (((c >> 16) & 0xFF) * 3 / 5) << 16 | (((c >> 8) & 0xFF) * 3 / 5) << 8 | ((c & 0xFF) * 3 / 5);
        } else if (mCtxTarget == Target::Player && mCtxPlayer) {
            std::snprintf(head, sizeof(head), "%s", mCtxPlayer->name.c_str());
            headCol = 0x2E6B3A;
        } else if (mCtxTarget == Target::Replay) {
            std::snprintf(head, sizeof(head), tr(Str::BeousHead), mCtxReplay.c_str());
            headCol = 0x8A2A26;
        } else {
            std::snprintf(head, sizeof(head), "X: %d  Y: %d  Z: %d", static_cast<int>(mCtxX), mCtxY, static_cast<int>(mCtxZ));
        }
        bool const canTp = (client.features() & proto::FeatureTeleport) != 0;
        if (mc::beginMenu("##atlas_ctx", head, headCol)) {
            if (mCtxTarget == Target::Waypoint && mCtxWaypoint) {
                auto const& v = *mCtxWaypoint;
                if (mc::menuItem(tr(Str::Edit))) openEditorFor(v);
                if (mc::menuItem(tr(Str::Teleport), canTp)) teleport(v.w.dim, v.w.x + 0.5, v.w.y, v.w.z + 0.5);
                if (!v.shared && mc::menuItem(tr(Str::ShareWithServer), (client.features() & proto::FeatureSharedWaypoints) != 0 && !v.w.temporary)) {
                    proto::SharedWaypoint sw{0, {}, v.w.name, v.w.initials, static_cast<std::uint8_t>(v.w.dim), v.w.x, v.w.y, v.w.z, v.w.color};
                    client.putShared(sw);
                    mWaypoints.remove(v.index);
                }
                if (v.shared && mc::menuItem(tr(Str::MakePrivate))) {
                    mWaypoints.add(v.w);
                    client.deleteShared(v.sharedId);
                }
                if (mc::menuItem(v.w.visible ? tr(Str::Hide) : tr(Str::Show), !v.shared)) {
                    mWaypoints.items()[v.index].visible = !v.w.visible;
                    mWaypoints.save();
                }
                if (mc::menuItem(tr(Str::ShareInChat), client.link() == Link::Connected)) client.shareLocation(v.w.dim, v.w.x, v.w.y, v.w.z, v.w.name);
                if (mc::menuItem(tr(Str::CenterHere))) {
                    mView.dim        = v.w.dim;
                    mView.cx         = v.w.x + 0.5;
                    mView.cz         = v.w.z + 0.5;
                    mView.followSelf = false;
                }
                mc::menuSeparator();
                if (!mDeleteArmed) {
                    if (mc::menuItem(tr(Str::Delete), true, true)) mDeleteArmed = true;
                } else if (mc::menuItem(tr(Str::DeleteAgain))) {
                    if (v.shared) client.deleteShared(v.sharedId);
                    else mWaypoints.remove(v.index);
                    mMenuSelected = -1;
                }
            } else if (mCtxTarget == Target::Player && mCtxPlayer) {
                auto const& pl = *mCtxPlayer;
                if (mc::menuItem(tr(Str::TeleportToPlayer), canTp)) teleport(pl.dim, pl.x, pl.y, pl.z);
                if (mc::menuItem(tr(Str::CenterHere))) {
                    mView.cx         = pl.x;
                    mView.cz         = pl.z;
                    mView.followSelf = false;
                }
            } else if (mCtxTarget == Target::Replay) {
                if (mc::menuItem(tr(Str::StopRecording))) client.stopReplay(mCtxReplay);
            } else {
                if (mc::menuItem(tr(Str::CreateWaypoint))) openEditorNew(static_cast<int>(mCtxX), mCtxY, static_cast<int>(mCtxZ), mView.dim);
                if (mc::menuItem(tr(Str::CreateTemp), mWaypoints.loaded())) {
                    auto& items = mWaypoints.items();
                    items.erase(std::remove_if(items.begin(), items.end(), [](Waypoint const& w) { return w.temporary; }), items.end());
                    mWaypoints.add({tr(Str::TempWaypointName), static_cast<int>(mCtxX), mCtxY, static_cast<int>(mCtxZ), mView.dim, 0xFFD54F, true, "!", false, true});
                }
                if (mc::menuItem(tr(Str::TeleportHere), canTp)) teleport(mView.dim, mCtxX + 0.5, mCtxY, mCtxZ + 0.5);
                if (mc::menuItem(tr(Str::SharePlace), client.link() == Link::Connected))
                    client.shareLocation(mView.dim, static_cast<int>(mCtxX), mCtxY, static_cast<int>(mCtxZ), {});
                if (mc::menuItem(tr(Str::CopyCoords))) {
                    char c[64];
                    std::snprintf(c, sizeof(c), "%d %d %d", static_cast<int>(mCtxX), mCtxY, static_cast<int>(mCtxZ));
                    ImGui::SetClipboardText(c);
                    toast(tr(Str::CoordsCopied));
                }
                if (mc::menuItem(tr(Str::CenterHere))) {
                    mView.cx         = mCtxX + 0.5;
                    mView.cz         = mCtxZ + 0.5;
                    mView.followSelf = false;
                }
                if (beousOn()) {
                    mc::menuSeparator();
                    if (mc::menuItem(tr(Str::BeousPickArea))) {
                        mReplaySelect = true, mReplayCam = false, mHasSel = false;
                    }
                    if (mc::menuItem(tr(Str::BeousPlaceCam), (client.features() & proto::FeatureReplayCam) != 0)) {
                        mReplaySelect = mReplayCam = mHasSel = true;
                        mCamCX = floorDiv(static_cast<int>(mCtxX), 16), mCamCZ = floorDiv(static_cast<int>(mCtxZ), 16);
                    }
                }
            }
            mc::endMenu();
        }
    }

    // The screens are see-through: leave out the texts that would show behind their title and buttons.
    bool const covered = mEditor.open || mSettingsOpen || mHelpOpen || mReplay.open;

    // ---- top centre: coordinates and biome ----
    if (!covered) {
        char line[128];
        line[0] = 0;
        if (!mSettings.cursorCoords) {
        } else if (known) std::snprintf(line, sizeof(line), "X: %d Y: %d Z: %d", bx, col.waterDepth ? col.height - col.waterDepth : col.height, bz);
        else std::snprintf(line, sizeof(line), "X: %d Z: %d", bx, bz);
        float const fs = mc::fontSize();
        float const top = std::round(4 * mc::u());
        ImVec2      ts  = line[0] ? mc::textSize(line, fs) : ImVec2{0, 0};
        if (line[0]) mc::text(dl, {ds.x * 0.5f, top}, IM_COL32_WHITE, line, true, fs);
        float y = top + ts.y;
        if (known && mSettings.showBiome) {
            auto biome = GameColors::instance().biomeName(col.biome);
            if (!biome.empty()) {
                float  bfs = std::round(fs * 0.8f);
                ImVec2 bs  = mc::textSize(biome.c_str(), bfs);
                mc::text(dl, {ds.x * 0.5f, y}, IM_COL32(224, 224, 224, 255), biome.c_str(), true, bfs);
                y += bs.y;
            }
        }
        if (mReplaySelect) {
            char const* t  = mReplayCam ? (mHasSel ? tr(Str::PickCamAdjust)
                                                   : tr(Str::PickCamPlace))
                             : mHasSel ? tr(Str::PickAreaAdjust)
                                       : tr(Str::PickAreaDraw);
            ImVec2      tt = ImGui::CalcTextSize(t);
            float const right = mPanelX1 > 0 ? mPanelX0 : ds.x; // beside the waypoint list
            labelBox(dl, {right * 0.5f, y + 6}, IM_COL32(255, 220, 90, 255), t);
            y += std::max(tt.y + 10, mc::fontSize() + 4 * std::round(mc::u()));
        }
        if (mExport.running()) {
            char t[96];
            std::snprintf(t, sizeof(t), tr(Str::Exporting), mExport.progress() * 100);
            labelBox(dl, {ds.x * 0.5f, y + 6}, IM_COL32_WHITE, t);
            y += 24;
        }
        drawToasts(y + 10);
    }

    // ---- buttons: settings top left, map buttons down the right edge (Xaero's places) ----
    // the same thin line icons as the bottom left, mirrored down the right edge
    if (iconButton("##gear", icon::Kind::Gear, {B * 0.9f, B * 0.9f}, B, tr(Str::Settings), true, false, true)) mSettingsOpen = true;
    if (mSettings.compassStyle != 3) {
        float const cs = ipx + 1;
        pixel::compass(dl, {ds.x - cs * 26, cs * 25}, cs, mSettings.compassStyle);
    }
    auto const feat = client.features();
    {
        float gy = ds.y - B * 0.9f;
        auto  rb = [&](char const* id, icon::Kind k, char const* tip, bool enabled = true, bool active = false) {
            bool r = iconButton(id, k, {ds.x - B * 0.9f, gy}, B, tip, enabled, active, true);
            gy -= B * 1.4f;
            return r;
        };
        if (rb("##wp", icon::Kind::Waypoints, mMenuOpen ? tr(Str::ListClose) : tr(Str::ListOpen), true, mMenuOpen)) mMenuOpen = !mMenuOpen;
        if (rb("##players", icon::Kind::Players, mSettings.showPlayers ? tr(Str::PlayersShown) : tr(Str::PlayersHidden), true,
               mSettings.showPlayers)) {
            mSettings.showPlayers = !mSettings.showPlayers;
            mSettings.save();
        }
        if (beousOn() && rb("##replay", icon::Kind::Camera, tr(Str::BeousButton), true, mReplaySelect)) {
            if (mReplaySelect) cancelReplaySelect();
            else mReplaySelect = true, mHasSel = false, mReplayCam = false;
        }
        if (rb("##grid", icon::Kind::Grid, tr(Str::ChunkGridKey), true, mSettings.chunkGrid)) {
            mSettings.chunkGrid = !mSettings.chunkGrid;
            mSettings.save();
        }
        if (rb("##export", icon::Kind::Export, tr(Str::ExportButton), !mExport.running() && client.store())) {
            auto file = mDataRoot / "export" / (mWorld + "-" + std::to_string(mView.dim) + "-" + timestamp() + ".png");
            mExport.start(client.store(), mView.dim, file, {mSettings.slopes, mSettings.waterOpacity, mSettings.depthShading, mSettings.biomeBlend});
        }
        if (rb("##help", icon::Kind::Controls, tr(Str::Controls))) mHelpOpen = true;
        if (rb("##zout", icon::Kind::ZoomOut, tr(Str::ZoomOut))) mView.scale = std::clamp(mView.scale / 1.25f, kMinScale, kMaxScale);
        if (rb("##zin", icon::Kind::ZoomIn, tr(Str::ZoomIn))) mView.scale = std::clamp(mView.scale * 1.25f, kMinScale, kMaxScale);
    }

    // bottom left: WorldAtlas' line icons (kept), plus "go to coordinates" above them
    float const step = B * 1.4f;
    float const lx   = B * 0.9f;
    float       ly   = ds.y - B * 0.9f - step * 3;
    if (iconButton("##goto", icon::Kind::Goto, {lx, ly}, B, tr(Str::Goto), true, mGotoOpen, true)) {
        mGotoOpen  = !mGotoOpen;
        log(mGotoOpen ? "goto field opened" : "goto field closed");
        mGotoFocus = mGotoOpen;
        mGotoBuf[0] = 0;
    }
    if (mGotoOpen) {
        float const u  = mc::u();
        ImVec2      at{std::round(lx + B * 0.7f), std::round(ly - 8 * u)};
        bool        go = mc::textField("##gotofield", mGotoBuf, sizeof(mGotoBuf), at, {std::round(110 * u), std::round(16 * u)}, tr(Str::GotoHint), mGotoFocus);
        mGotoFocus     = false;
        if (go) {
            std::vector<long> nums;
            char const*       p = mGotoBuf;
            while (*p) {
                char* end = nullptr;
                long  v   = std::strtol(p, &end, 10);
                if (end != p) {
                    nums.push_back(v);
                    p = end;
                } else {
                    ++p;
                }
            }
            if (nums.size() == 2 || nums.size() == 3) {
                mView.cx         = static_cast<double>(nums[0]) + 0.5;
                mView.cz         = static_cast<double>(nums.back()) + 0.5;
                mView.followSelf = false;
                mGotoOpen        = false;
            } else {
                toast(tr(Str::GotoFormat));
            }
        }
    }
    ly += step;
    if (iconButton("##dim", icon::Kind::Dimension, {lx, ly}, B, tr(Str::DimensionButton), true, false, true)) mc::openMenu("##atlas_dims");
    if (mc::beginMenu("##atlas_dims", tr(Str::Dimension))) {
        for (int d = 0; d <= 2; ++d) {
            std::string item = std::string(mView.dim == d ? "> " : "") + dimName(d);
            if (mc::menuItem(item.c_str())) {
                mView.dim        = d;
                mView.followSelf = self.valid && self.dim == d;
                if (!mView.followSelf) mView.cx = mView.cz = 0;
            }
        }
        mc::endMenu();
    }
    ly += step;
    {
        char const* const modes[] = {tr(Str::CaveOffTip), tr(Str::CaveAutoTip), tr(Str::CaveOnTip)};
        if (iconButton("##cave", icon::Kind::Cave, {lx, ly}, B, modes[mSettings.caveMode], true, layer != proto::kSurface, true)) handleKey('C');
    }
    ly += step;
    if (iconButton("##menu", icon::Kind::Menu, {lx, ly}, B, tr(Str::MapInfo), true, false, true)) mc::openMenu("##atlas_info");
    {
        char srv[256];
        switch (client.link()) {
        case Link::Connected: std::snprintf(srv, sizeof(srv), "%s", client.serverName().c_str()); break;
        case Link::Waiting: std::snprintf(srv, sizeof(srv), "%s", tr(Str::Connecting)); break;
        default: std::snprintf(srv, sizeof(srv), "%s", client.isLocal() ? tr(Str::LocalServer) : tr(Str::NoServer)); break;
        }
        if (mc::beginMenu("##atlas_info", srv)) {
            char line[160];
            std::snprintf(line, sizeof(line), tr(Str::RegionCount), dimName(mView.dim), client.isLocal() ? tr(Str::MapOwn) : tr(Str::MapServer), client.serverRegionCount(mView.dim));
            mc::menuItem(line, false);
            std::snprintf(line, sizeof(line), tr(Str::SharedCount), client.sharedWaypoints().size());
            mc::menuItem(line, false);
            if (beousOn()) {
                std::snprintf(line, sizeof(line), tr(Str::RecordingCount), client.replayAreas().size());
                mc::menuItem(line, false);
            }
            mc::menuSeparator();
            if (mc::menuItem(tr(Str::Settings))) mSettingsOpen = true;
            if (mc::menuItem(tr(Str::WaypointList))) mMenuOpen = true;
            if (mc::menuItem(tr(Str::Controls))) mHelpOpen = true;
            mc::endMenu();
        }
    }

    // bottom: what is being picked for Beous, and the way on
    if (mReplaySelect && !mReplay.open) {
        float const g = mc::u(), bh = std::round(20 * g), sp = std::round(4 * g);
        float const y = ds.y - mc::fontSize() - std::round(12 * g) - bh;
        bool const  camOk = (feat & proto::FeatureReplayCam) != 0;
        float const wk = std::round(90 * g), wr = std::round(20 * g), wl = std::round(70 * g), wn = std::round(90 * g), wc = std::round(50 * g);
        float const total = wk * 2 + sp + (mReplayCam ? sp * 2 + wr * 2 + wl : 0) + sp * 3 + wn + wc;
        float       x     = std::round(ds.x * 0.5f - total * 0.5f);
        dl->AddRectFilled({x - sp, y - sp}, {x + total + sp, y + bh + sp}, IM_COL32(0, 0, 0, 120));
        if (mc::button("##selgrid", (std::string(mReplayCam ? "" : "> ") + tr(Str::GridMode)).c_str(), {x, y}, {wk, bh}, true, tr(Str::GridModeTip)) && mReplayCam) {
            if (mHasSel) mSelC[0] = mCamCX - mCamR, mSelC[1] = mCamCZ - mCamR, mSelC[2] = mCamCX + mCamR, mSelC[3] = mCamCZ + mCamR;
            mReplayCam = false;
        }
        x += wk + sp;
        if (mc::button("##selcam", (std::string(mReplayCam ? "> " : "") + tr(Str::CamMode)).c_str(), {x, y}, {wk, bh}, camOk,
                       camOk ? tr(Str::CamModeTip) : tr(Str::CamModeOld))
            && !mReplayCam) {
            if (mHasSel) {
                mCamCX = floorDiv(mSelC[0] + mSelC[2], 2), mCamCZ = floorDiv(mSelC[1] + mSelC[3], 2);
                mCamR  = std::clamp(std::max(mSelC[2] - mSelC[0], mSelC[3] - mSelC[1]) / 2, 2, 64);
            }
            mReplayCam = true;
        }
        x += wk + sp;
        if (mReplayCam) {
            x += sp;
            if (mc::button("##camr-", "-", {x, y}, {wr, bh}, mCamR > 2)) --mCamR;
            x += wr;
            char r[48];
            std::snprintf(r, sizeof(r), tr(Str::Radius), mCamR);
            mc::text(dl, {x + wl * 0.5f, y + (bh - mc::fontSize()) * 0.5f}, IM_COL32_WHITE, r, true);
            x += wl;
            if (mc::button("##camr+", "+", {x, y}, {wr, bh}, mCamR < 64)) ++mCamR;
            x += wr + sp;
        }
        x += sp * 2;
        if (mc::button("##selnext", tr(Str::ToRecordScreen), {x, y}, {wn, bh}, mHasSel, "Enter")) openReplayDialog();
        x += wn + sp;
        if (mc::button("##selcancel", tr(Str::Abort), {x, y}, {wc, bh}, true, "Esc")) cancelReplaySelect();
    }

    // bottom centre: zoom
    if (!covered) {
        char z[96];
        z[0] = 0;
        if (mSettings.showZoom) std::snprintf(z, sizeof(z), layer != proto::kSurface ? "%.3gx   " : "%.3gx", mView.scale);
        if (auto const n = std::strlen(z); layer != proto::kSurface) std::snprintf(z + n, sizeof(z) - n, tr(Str::CaveBelow), proto::caveTop(layer));
        float const fs = mc::fontSize();
        if (z[0]) mc::text(dl, {ds.x * 0.5f, ds.y - fs - std::round(6 * mc::u())}, IM_COL32_WHITE, z, true, fs);
    }
    if (mMenuOpen) drawWaypointMenu();
    else mPanelX0 = mPanelX1 = 0;
    ImGui::End();
}

void MapUi::drawToasts(float y) {
    auto        now = std::chrono::steady_clock::now();
    ImDrawList* dl  = ImGui::GetForegroundDrawList();
    std::erase_if(mToasts, [&](Toast const& t) { return t.until < now; });
    for (auto const& t : mToasts) {
        labelBox(dl, {ImGui::GetIO().DisplaySize.x * 0.5f, y}, IM_COL32(255, 255, 255, 255), t.text.c_str());
        y += std::max(ImGui::GetFontSize() + 10, mc::fontSize() + 4 * std::round(mc::u()));
    }
}

// ------------------------------------------------------- caves / faces ----

int MapUi::activeLayer(int dim) {
    auto self = AtlasClient::instance().self();
    if (mSettings.caveMode == 0 || !self.valid || self.dim != dim || !AtlasClient::instance().caveStore()) return proto::kSurface;
    auto const info = dimensionInfo(dim);
    int        y    = static_cast<int>(std::floor(self.y));
    if (mSettings.caveMode == 1) {
        // Automatic: under a roof of rock or a building (trees do not count).
        if (dim == 1 || !self.underRoof) return proto::kSurface; // the Nether map is already drawn under its roof
    }
    int layer = floorDiv(y + 2, 16) + mLayerOffset;
    return std::clamp(layer, info.minSubChunk(), info.minSubChunk() + info.subChunkCount() - 1);
}

void MapUi::syncFaces() {
    auto& client = AtlasClient::instance();
    if (client.facesVersion() == mFacesVersion || !gfx::device()) return;
    mFacesVersion = client.facesVersion();
    auto faces    = client.faces();
    for (auto it = mFaceTextures.begin(); it != mFaceTextures.end();) {
        if (!faces.count(it->first)) {
            if (it->second) it->second->Release();
            it = mFaceTextures.erase(it);
        } else {
            ++it;
        }
    }
    for (auto const& [id, rgba] : faces) {
        if (mFaceTextures.count(id) || rgba.size() != 256) continue;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = desc.Height = 8;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage            = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{rgba.data(), 32, 0};
        ID3D11Texture2D*       tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(gfx::device()->CreateTexture2D(&desc, &init, &tex))) {
            gfx::device()->CreateShaderResourceView(tex, nullptr, &srv);
            tex->Release();
        }
        mFaceTextures[id] = srv;
    }
}

void MapUi::drawPlayer(ImDrawList* dl, ImVec2 p, float size, std::string const& id, float yaw) {
    auto it = mFaceTextures.find(id);
    if (!mSettings.playerFaces || it == mFaceTextures.end() || !it->second) {
        drawArrow(dl, p, yaw, size * 0.55f, IM_COL32_WHITE, IM_COL32(0, 0, 0, 255));
        return;
    }
    float h = size * 0.5f;
    dl->AddRectFilled({p.x - h - 1.5f, p.y - h - 1.5f}, {p.x + h + 1.5f, p.y + h + 1.5f}, IM_COL32(0, 0, 0, 230));
    dl->AddCallback(&setPointSampler, nullptr);
    dl->AddImage(reinterpret_cast<ImTextureID>(it->second), {p.x - h, p.y - h}, {p.x + h, p.y + h});
    dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    // which way they look: a small notch on the frame
    float  r = yaw * 3.14159265f / 180.f;
    ImVec2 f{-std::sin(r), std::cos(r)};
    ImVec2 tip{p.x + f.x * (h + 6), p.y + f.y * (h + 6)};
    ImVec2 s{-f.y, f.x};
    dl->AddTriangleFilled(tip, {p.x + f.x * (h + 1) + s.x * 4, p.y + f.y * (h + 1) + s.y * 4}, {p.x + f.x * (h + 1) - s.x * 4, p.y + f.y * (h + 1) - s.y * 4},
                          IM_COL32_WHITE);
}

// ------------------------------------------------------ world waypoints ----

// The game's field of view: the setting if one is made, else gfx_field_of_view from
// the newest options.txt of Minecraft Bedrock (read again every 30 seconds).
float MapUi::gameFov() {
    if (mSettings.cameraFov > 0) return static_cast<float>(mSettings.cameraFov);
    auto now = std::chrono::steady_clock::now();
    if (mFovReadAt.time_since_epoch().count() != 0 && now - mFovReadAt < std::chrono::seconds(30)) return mFov;
    mFovReadAt = now;
    try {
        // LeviLauncher keeps each instance's game data next to the game; the store
        // version keeps it in %APPDATA%.
        std::vector<std::filesystem::path> roots;
        wchar_t exe[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) roots.push_back(std::filesystem::path(exe).parent_path() / "Minecraft Bedrock" / "Users");
        if (char const* appdata = std::getenv("APPDATA")) roots.push_back(std::filesystem::path(appdata) / "Minecraft Bedrock" / "Users");
        std::filesystem::path newest;
        std::filesystem::file_time_type newestAt{};
        std::error_code ec;
        for (auto const& users : roots) {
        if (!newest.empty()) break; // the first root that has one wins
        for (auto const& u : std::filesystem::directory_iterator(users, ec)) {
            auto f = u.path() / "games" / "com.mojang" / "minecraftpe" / "options.txt";
            auto t = std::filesystem::last_write_time(f, ec);
            if (ec) { ec.clear(); continue; }
            if (newest.empty() || t > newestAt) { newest = f; newestAt = t; }
        }
        }
        if (newest.empty()) return mFov;
        std::ifstream in(newest);
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("gfx_field_of_view:", 0) == 0) {
                float v = std::strtof(line.c_str() + 18, nullptr);
                // The game draws with about 10 degrees more (vertical) than the
                // setting says: measured 69 / 101 degrees for settings 60 / 90.
                if (v >= 20 && v <= 150) mFov = v + 10.f;
                break;
            }
        }
    } catch (...) {
    }
    return mFov;
}

// Waypoints in the world, as a marker with the name and distance over the spot
// (first-person camera; hidden behind the camera and beyond the set distance).
void MapUi::drawWorldWaypoints() {
    auto cam = cameraPose();
    if (!cam.valid) return;
    ImGuiIO&    io  = ImGui::GetIO();
    float const W = io.DisplaySize.x, H = io.DisplaySize.y;
    if (W < 16 || H < 16) return;
    float const rad = 3.14159265f / 180.f;
    // The render camera's own axes when they could be read: the player's rotation now
    // and then reads 0 / 0 for a frame, which made the markers jump about.
    float fx, fy, fz, rx, ry, rz, ux, uy, uz;
    if (cam.hasAxes) {
        fx = cam.fwd[0], fy = cam.fwd[1], fz = cam.fwd[2];
        rx = cam.right[0], ry = cam.right[1], rz = cam.right[2];
        ux = cam.up[0], uy = cam.up[1], uz = cam.up[2];
    } else {
        // Minecraft: yaw 0 looks south (+z), positive pitch looks down
        float const yaw = cam.yaw * rad, pitch = cam.pitch * rad;
        fx = -std::sin(yaw) * std::cos(pitch), fy = -std::sin(pitch), fz = std::cos(yaw) * std::cos(pitch);
        rx = -std::cos(yaw), ry = 0.f, rz = -std::sin(yaw);
        ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
    }
    // the game's own field of view when it can be read, else the setting / options.txt
    float const fov   = (mSettings.cameraFov <= 0 && cam.fov > 0) ? cam.fov : gameFov();
    float const focal = (H * 0.5f) / std::tan(fov * 0.5f * rad);

    struct Mark {
        float       depth, dist;
        ImVec2      at;
        WpView const* v;
    };
    auto const views = waypointViews();
    std::vector<Mark> marks;
    for (auto const& v : views) {
        if (!v.w.visible || v.w.dim != cam.dim) continue;
        double const dx = v.w.x + 0.5 - cam.x, dy = v.w.y + 1.0 - cam.y, dz = v.w.z + 0.5 - cam.z;
        float const  dist = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
        if (mSettings.worldWpMaxDist > 0 && dist > mSettings.worldWpMaxDist) continue;
        float const cz = static_cast<float>(dx * fx + dy * fy + dz * fz);
        if (cz < 0.3f) continue; // behind or at the camera
        float const cx = static_cast<float>(dx * rx + dy * ry + dz * rz);
        float const cy = static_cast<float>(dx * ux + dy * uy + dz * uz);
        ImVec2 const at{W * 0.5f + cx / cz * focal, H * 0.5f - cy / cz * focal};
        if (at.x < -50 || at.x > W + 50 || at.y < -50 || at.y > H + 50) continue;
        marks.push_back({cz, dist, at, &v});
    }
    std::sort(marks.begin(), marks.end(), [](Mark const& a, Mark const& b) { return a.depth > b.depth; }); // near ones on top
    ImDrawList* dl   = ImGui::GetBackgroundDrawList();
    float const g    = mc::u();
    float const icon = std::round(9 * g * mSettings.worldWpScale);
    float const fs   = mc::fontSize() * 0.75f * mSettings.worldWpScale;
    for (auto const& m : marks) {
        auto const& w = m.v->w;
        drawWaypointIcon(dl, m.at, icon, w.color, waypointInitials(w.name, w.initials), m.v->shared, false);
        char dist[32];
        if (m.dist >= 10000) std::snprintf(dist, sizeof(dist), "%.1f km", m.dist / 1000.f);
        else std::snprintf(dist, sizeof(dist), "%d m", static_cast<int>(std::lround(m.dist)));
        float y = m.at.y + icon * 0.5f + 3 * g;
        mc::text(dl, {m.at.x, y}, IM_COL32_WHITE, w.name.c_str(), true, fs);
        y += fs + 2 * g;
        mc::text(dl, {m.at.x, y}, IM_COL32(200, 200, 200, 255), dist, true, fs);
    }
}

// --------------------------------------------------------------- minimap ----

void MapUi::drawMinimap() {
    auto&    client = AtlasClient::instance();
    auto     self   = client.self();
    ImGuiIO& io     = ImGui::GetIO();
    float    size   = mSettings.minimapSize > 0 ? static_cast<float>(mSettings.minimapSize) : std::clamp(io.DisplaySize.y * 0.2f, 120.f, 320.f);
    // corner of the screen; at the bottom, room is left for the coordinates under it
    float const m      = 10;
    float const below  = mSettings.minimapCoords ? mc::hudSize() * (mSettings.showBiome ? 2 : 1) + 6 : 0; // coordinates, biome
    bool const  right  = mSettings.minimapCorner == 1 || mSettings.minimapCorner == 3;
    bool const  bottom = mSettings.minimapCorner >= 2;
    float const x      = right ? io.DisplaySize.x - m - size : m;
    float const y      = bottom ? io.DisplaySize.y - m - below - size : m;
    ImVec2   p0{x, y}, p1{x + size, y + size};
    ImVec2   c{(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};
    float    scale = mSettings.minimapScale * size / 160.f;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    bool const  round = mSettings.minimapShape == 1;
    float const r     = size * 0.5f;

    if (round) dl->AddCircleFilled(c, r + 2, IM_COL32(0, 0, 0, 220), 128);
    else dl->AddRectFilled({p0.x - 2, p0.y - 2}, {p1.x + 2, p1.y + 2}, IM_COL32(0, 0, 0, 220));
    dl->PushClipRect(p0, p1, true);
    int const layer = activeLayer(self.dim);
    if (round) mTerrainCircleX = c.x, mTerrainCircleY = c.y, mTerrainCircleR = r;
    drawTerrain(dl, p0.x, p0.y, p1.x, p1.y, self.x, self.z, scale, self.dim, layer, !mMapOpen);
    mTerrainCircleR = 0;
    auto toScreen = [&](double wx, double wz) { return ImVec2(c.x + static_cast<float>((wx - self.x) * scale), c.y + static_cast<float>((wz - self.z) * scale)); };
    // chunk lines (darker on region borders), cut to the circle when round
    if (mSettings.minimapChunkGrid && scale * 16.f >= 4.f) {
        auto line = [&](bool vertical, float at, bool region) {
            float const off = vertical ? at - c.x : at - c.y;
            float       h   = r;
            if (round) {
                if (std::fabs(off) >= r) return;
                h = std::sqrt(r * r - off * off);
            }
            ImU32 const col = region ? IM_COL32(255, 255, 255, 150) : IM_COL32(255, 255, 255, 70);
            if (vertical) dl->AddLine({at, c.y - h}, {at, c.y + h}, col);
            else dl->AddLine({c.x - h, at}, {c.x + h, at}, col);
        };
        double const x0 = std::floor((self.x - r / scale) / 16) * 16, z0 = std::floor((self.z - r / scale) / 16) * 16;
        for (double wx = x0; toScreen(wx, 0).x <= p1.x; wx += 16) line(true, std::round(toScreen(wx, 0).x) + 0.5f, std::fmod(std::fabs(wx), 256.0) < 0.5);
        for (double wz = z0; toScreen(0, wz).y <= p1.y; wz += 16) line(false, std::round(toScreen(0, wz).y) + 0.5f, std::fmod(std::fabs(wz), 256.0) < 0.5);
    }
    // inside the map's edge (by `pad` pixels)?
    auto inMap = [&](ImVec2 p, float pad) {
        if (round) return (p.x - c.x) * (p.x - c.x) + (p.y - c.y) * (p.y - c.y) <= (r - pad) * (r - pad);
        return p.x >= p0.x + pad && p.x <= p1.x - pad && p.y >= p0.y + pad && p.y <= p1.y - pad;
    };
    if (mSettings.showPlayers)
        for (auto const& pl : client.players()) {
            if (pl.dim != self.dim || pl.name == self.name) continue;
            ImVec2 const p = toScreen(pl.x, pl.z);
            if (round && !inMap(p, 0)) continue;
            drawPlayer(dl, p, 11.f, pl.id, pl.yaw);
        }
    dl->PopClipRect();
    if (mSettings.waypointsInMini)
        for (auto const& v : waypointViews()) {
            if (!v.w.visible || v.w.dim != self.dim) continue;
            ImVec2     p   = toScreen(v.w.x + 0.5, v.w.z + 0.5);
            bool const out = !inMap(p, 0);
            if (round) {
                float const dx = p.x - c.x, dy = p.y - c.y, d = std::sqrt(dx * dx + dy * dy);
                if (d > r - 6) p = {c.x + dx / d * (r - 6), c.y + dy / d * (r - 6)};
            } else {
                p.x = std::clamp(p.x, p0.x + 6, p1.x - 6);
                p.y = std::clamp(p.y, p0.y + 6, p1.y - 6);
            }
            drawWaypointIcon(dl, p, 11.f, v.w.color, waypointInitials(v.w.name, v.w.initials), v.shared, out);
        }
    drawArrow(dl, c, self.yaw, 7.f, rgbCol(mSettings.arrowColor), IM_COL32(0, 0, 0, 255));
    if (round) dl->AddCircle(c, r + 1, IM_COL32(190, 190, 190, 200), 128, 1.f);
    else dl->AddRect({p0.x - 1, p0.y - 1}, {p1.x + 1, p1.y + 1}, IM_COL32(190, 190, 190, 200), 0, 0, 1.f);
    // the four directions just inside the edge (north is up)
    struct Dir {
        char const* label;
        float       dx, dy;
    };
    for (Dir const d : {Dir{"N", 0, -1}, Dir{"E", 1, 0}, Dir{"S", 0, 1}, Dir{"W", -1, 0}}) {
        ImVec2 const ts = mc::hudTextSize(d.label);
        float const  in = (d.dx != 0 ? ts.x : ts.y) * 0.5f + 2;
        ImVec2 const at{c.x + d.dx * (r - in) - ts.x * 0.5f, c.y + d.dy * (r - in) - ts.y * 0.5f};
        dl->AddRectFilled({at.x - 2, at.y}, {at.x + ts.x + 2, at.y + ts.y}, IM_COL32(0, 0, 0, 110), 2.f); // readable on snow too
        mc::hudText(dl, at, d.label[0] == 'N' ? IM_COL32(255, 90, 80, 255) : IM_COL32_WHITE, d.label);
    }
    if (mSettings.minimapCoords) {
        // x, z, y and (in brackets) which 16-block section of height the feet are in
        int const by = static_cast<int>(std::floor(self.y));
        char      coords[96];
        std::snprintf(coords, sizeof(coords), "x: %d, z: %d, y: %d (%d)", static_cast<int>(std::floor(self.x)), static_cast<int>(std::floor(self.z)), by,
                      floorDiv(by, 16));
        float  ty = p1.y + 4;
        // centred under the map, but never cut off by the edge of the screen
        auto besideEdge = [&](float w) { return std::max(4.0f, std::min(c.x - w * 0.5f, ImGui::GetIO().DisplaySize.x - w - 6)); };
        ImVec2 ts = mc::hudTextSize(coords);
        // a dark backing like the direction letters, so it reads on any ground
        auto backing = [&](ImVec2 at, ImVec2 size) { dl->AddRectFilled({at.x - 3, at.y}, {at.x + size.x + 3, at.y + size.y}, IM_COL32(0, 0, 0, 110), 2.f); };
        backing({c.x - ts.x * 0.5f, ty}, ts);
        mc::hudText(dl, {besideEdge(ts.x), ty}, IM_COL32_WHITE, coords);
        ty += ts.y;
        if (mSettings.showBiome && self.biome >= 0) {
            auto const biome = GameColors::instance().biomeName(static_cast<std::uint16_t>(self.biome));
            if (!biome.empty()) {
                ImVec2 const bs = mc::hudTextSize(biome.c_str());
                backing({c.x - bs.x * 0.5f, ty}, bs);
                mc::hudText(dl, {besideEdge(bs.x), ty}, IM_COL32(224, 224, 224, 255), biome.c_str());
            }
        }
    }
}

// --------------------------------------------------------- waypoint menu ----

// The waypoint list on the right of the map (as Xaero's World Map shows it): click a
// row to look at it, double-click to edit, right-click for its menu.
void MapUi::drawWaypointMenu() {
    auto&        client = AtlasClient::instance();
    auto         self   = client.self();
    ImVec2 const ds     = ImGui::GetIO().DisplaySize;
    float const  g      = mc::u();
    float const  G      = std::round(20 * g);
    float const  col    = std::round(std::clamp(std::round(ds.y / 540.f), 1.f, 4.f) * 20 * 1.8f); // the right icon column
    float const  w      = std::min(std::round(180 * g), std::round(ds.x * 0.42f));
    float const  x0 = ds.x - col - w, x1 = ds.x - col;
    mPanelX0 = x0;
    mPanelX1 = x1;
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({x0, 0}, {x1, ds.y}, IM_COL32(0, 0, 0, 160));
    float y = std::round(5 * g);
    if (!mWaypoints.loaded()) {
        mc::text(dl, {(x0 + x1) * 0.5f, y}, IM_COL32_WHITE, tr(Str::Waypoints), true);
        mc::text(dl, {(x0 + x1) * 0.5f, y + 14 * g}, IM_COL32(160, 160, 160, 255), tr(Str::ListNeedsServer), true, mc::fitSize(tr(Str::ListNeedsServer), w - 8 * g));
        return;
    }
    auto views = waypointViews();
    char head[64];
    std::snprintf(head, sizeof(head), tr(Str::WaypointCount), views.size());
    mc::text(dl, {(x0 + x1) * 0.5f, y}, IM_COL32_WHITE, head, true);
    y += std::round(13 * g);
    mc::textField("##wpfilter", mMenuFilter, sizeof(mMenuFilter), {x0 + 4 * g, y}, {w - 8 * g, std::round(16 * g)}, tr(Str::FilterHint));
    y += std::round(20 * g);

    std::vector<int> rows;
    for (int i = 0; i < static_cast<int>(views.size()); ++i)
        if (!mMenuFilter[0] || views[static_cast<std::size_t>(i)].w.name.find(mMenuFilter) != std::string::npos) rows.push_back(i);
    if (mMenuSelected >= static_cast<int>(views.size())) mMenuSelected = -1;

    float const footer = std::round(24 * g);
    float const rowH   = std::round(18 * g);
    if (mc::beginList("##wplist", {x0, y}, {w, ds.y - y - footer})) {
        ImVec2 const o   = mc::listOrigin();
        auto*        ldl = ImGui::GetWindowDrawList();
        float const  rw  = w - 6 * g; // leave the scrollbar room
        for (std::size_t r = 0; r < rows.size(); ++r) {
            int const   i = rows[r];
            auto const& v = views[static_cast<std::size_t>(i)];
            ImVec2 const a{o.x, o.y + static_cast<float>(r) * rowH};
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(i);
            ImGui::InvisibleButton("##row", {rw, rowH}, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            bool const hov = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                mMenuSelected    = i;
                mView.dim        = v.w.dim;
                mView.cx         = v.w.x + 0.5;
                mView.cz         = v.w.z + 0.5;
                mView.followSelf = false;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) openEditorFor(v);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                mMenuSelected = i;
                mCtxTarget    = Target::Waypoint;
                mCtxWaypoint  = v;
                mDeleteArmed  = false;
                mOpenCtx      = true;
            }
            ImGui::PopID();
            bool const sel = mMenuSelected == i;
            if (sel || hov) ldl->AddRectFilled(a, {a.x + rw, a.y + rowH}, sel ? IM_COL32(255, 255, 255, 56) : IM_COL32(255, 255, 255, 28));
            if (sel) ldl->AddRect(a, {a.x + rw, a.y + rowH}, IM_COL32(255, 255, 255, 200), 0, 0, std::max(1.0f, std::round(g)));
            float const is = std::round(12 * g);
            drawWaypointIcon(ldl, {a.x + 4 * g + is * 0.5f, a.y + rowH * 0.5f}, is, v.w.color, waypointInitials(v.w.name, v.w.initials), v.shared, !v.w.visible);
            char dist[48] = "";
            if (self.valid && self.dim == v.w.dim) {
                double dx = v.w.x + 0.5 - self.x, dy = v.w.y - self.y, dz = v.w.z + 0.5 - self.z;
                std::snprintf(dist, sizeof(dist), "%.0fm", std::sqrt(dx * dx + dy * dy + dz * dz));
            } else {
                std::snprintf(dist, sizeof(dist), "%s", dimName(v.w.dim));
            }
            float const fs = std::round(mc::fontSize() * 0.9f);
            ImVec2 const dsz = mc::textSize(dist, fs);
            float const ty = std::round(a.y + (rowH - fs) * 0.5f);
            ldl->PushClipRect({a.x, a.y}, {a.x + rw - dsz.x - 8 * g, a.y + rowH}, true);
            mc::text(ldl, {a.x + 8 * g + is, ty}, v.w.visible ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255), v.w.name.c_str(), false, fs);
            ldl->PopClipRect();
            mc::text(ldl, {a.x + rw - dsz.x - 4 * g, ty}, IM_COL32(170, 170, 170, 255), dist, false, fs);
        }
        if (rows.empty()) {
            char const* const t = mMenuFilter[0] ? tr(Str::NothingFound) : tr(Str::ListEmpty);
            mc::text(ldl, {o.x + w * 0.5f, o.y + 6 * g}, IM_COL32(160, 160, 160, 255), t, true, mc::fitSize(t, w - 8 * g));
        }
        mc::endList(static_cast<float>(rows.size()) * rowH);
    }
    float const bw = std::floor((w - 12 * g) / 2);
    float const by = ds.y - footer + 2 * g;
    if (mc::button("##wpnew", tr(Str::New), {x0 + 4 * g, by}, {bw, G}, self.valid, tr(Str::NewTip)))
        openEditorNew(static_cast<int>(std::floor(self.x)), static_cast<int>(std::floor(self.y)), static_cast<int>(std::floor(self.z)), self.dim);
    bool anyHidden = std::any_of(mWaypoints.items().begin(), mWaypoints.items().end(), [](Waypoint const& wp) { return !wp.visible; });
    if (mc::button("##wpall", anyHidden ? tr(Str::ShowAll) : tr(Str::HideAll), {x0 + 8 * g + bw, by}, {bw, G}, !mWaypoints.items().empty())) {
        for (auto& wp : mWaypoints.items()) wp.visible = anyHidden;
        mWaypoints.save();
    }
}

void MapUi::drawEditor() {
    auto&        client  = AtlasClient::instance();
    ImVec2 const ds      = ImGui::GetIO().DisplaySize;
    float const  g       = mc::u();
    bool const   editing = mEditor.index >= 0 || mEditor.sharedId != 0;
    mc::beginScreen("##atlas_edit");
    mc::title(editing ? tr(Str::EditWaypoint) : tr(Str::CreateWaypoint));
    float const W = std::round(200 * g), x0 = std::round(ds.x * 0.5f - W * 0.5f);
    float const fh = std::round(20 * g), lh = std::round(11 * g), gap = std::round(6 * g), sp = std::round(4 * g);
    float const total = (lh + fh + gap) * 3 + (fh + gap) * 2 + gap + fh;
    float       y     = std::max(std::round(32 * g), std::round((ds.y - total) * 0.5f));
    bool        enter = false;

    mc::label(tr(Str::Name), {x0, y});
    y += lh;
    enter |= mc::textField("##name", mEditor.name, sizeof(mEditor.name), {x0, y}, {W, fh}, tr(Str::NameHint), mEditorFocus);
    mEditorFocus = false;
    y += fh + gap;

    float const iw = std::round(56 * g), cw = std::floor((W - iw - sp * 3) / 3);
    mc::label(tr(Str::Initials), {x0, y});
    mc::label("X", {x0 + iw + sp, y});
    mc::label("Y", {x0 + iw + sp * 2 + cw, y});
    mc::label("Z", {x0 + iw + sp * 3 + cw * 2, y});
    y += lh;
    enter |= mc::textField("##ini", mEditor.initials, sizeof(mEditor.initials), {x0, y}, {iw, fh}, waypointInitials(mEditor.name, {}).c_str());
    mc::intField("##x", mEditor.x, {x0 + iw + sp, y}, {cw, fh});
    mc::intField("##y", mEditor.y, {x0 + iw + sp * 2 + cw, y}, {cw, fh});
    mc::intField("##z", mEditor.z, {x0 + iw + sp * 3 + cw * 2, y}, {cw, fh});
    y += fh + gap;

    mc::label(tr(Str::Color), {x0, y});
    y += lh;
    {
        int const   n  = static_cast<int>(std::size(kWaypointColors));
        float const sg = std::round(2 * g);
        float const sz = std::floor((W - sg * (n - 1)) / n);
        for (int i = 0; i < n; ++i) {
            char id[16];
            std::snprintf(id, sizeof(id), "##col%d", i);
            if (mc::swatch(id, kWaypointColors[i], {x0 + i * (sz + sg), y}, sz, mEditor.color == kWaypointColors[i])) mEditor.color = kWaypointColors[i];
        }
        y += sz + gap;
    }

    char const* const dims[] = {tr(Str::Overworld), tr(Str::Nether), tr(Str::TheEnd)};
    mc::cycle("##dim", tr(Str::Dimension), mEditor.dim, dims, {x0, y}, {W, fh});
    y += fh + gap;
    if (client.features() & proto::FeatureSharedWaypoints) {
        char const* const share[] = {tr(Str::OnlyMe), tr(Str::EveryoneHere)};
        int v = mEditor.shared ? 1 : 0;
        mc::cycle("##share", tr(Str::VisibleTo), v, share, {x0, y}, {W, fh}, tr(Str::VisibleToTip));
        mEditor.shared = v != 0;
    } else {
        mc::button("##share", tr(Str::VisibleToFixed), {x0, y}, {W, fh}, false);
    }
    y += fh + gap * 2;

    float const bw = std::floor((W - sp) / 2);
    bool ok = mc::button("##ok", tr(Str::Save), {x0, y}, {bw, fh}, mEditor.name[0] != 0) || (enter && mEditor.name[0]);
    if (mc::button("##cancel", tr(Str::Cancel), {x0 + bw + sp, y}, {bw, fh})) mEditor.open = false;
    if (ok) {
        Waypoint w{mEditor.name, mEditor.x, mEditor.y, mEditor.z, mEditor.dim, mEditor.color, true, mEditor.initials, false};
        if (mEditor.shared) {
            if (mEditor.index >= 0) mWaypoints.remove(static_cast<std::size_t>(mEditor.index)); // local -> shared
            client.putShared({mEditor.sharedId, {}, w.name, w.initials, static_cast<std::uint8_t>(w.dim), w.x, w.y, w.z, w.color});
        } else {
            if (mEditor.sharedId) client.deleteShared(mEditor.sharedId); // shared -> local
            if (mEditor.index >= 0 && mEditor.index < static_cast<int>(mWaypoints.items().size())) {
                w.visible                                                   = mWaypoints.items()[static_cast<std::size_t>(mEditor.index)].visible;
                mWaypoints.items()[static_cast<std::size_t>(mEditor.index)] = w;
                mWaypoints.save();
            } else {
                mWaypoints.add(w);
            }
        }
        mEditor.open = false;
    }
    mc::endScreen();
}

void MapUi::selBounds(int c[4]) const {
    if (mReplayCam) c[0] = mCamCX - mCamR, c[1] = mCamCZ - mCamR, c[2] = mCamCX + mCamR, c[3] = mCamCZ + mCamR;
    else std::copy(std::begin(mSelC), std::end(mSelC), c);
}

bool MapUi::beousOn() const { return mSettings.beous && (AtlasClient::instance().features() & proto::FeatureReplay) != 0; }

void MapUi::openReplayDialog() {
    auto& client = AtlasClient::instance();
    int   c[4];
    selBounds(c);
    mReplay      = {};
    mReplay.open = true;
    mReplay.dim  = mView.dim;
    mReplay.x1 = c[0] * 16, mReplay.z1 = c[1] * 16, mReplay.x2 = c[2] * 16 + 15, mReplay.z2 = c[3] * 16 + 15;
    mReplay.cam = mReplayCam;
    if (mReplayCam) {
        // the middle of the camera's chunk, a little above the ground there
        int const bx = mCamCX * 16 + 8, bz = mCamCZ * 16 + 8;
        mReplay.cx = bx + 0.5f, mReplay.cz = bz + 0.5f, mReplay.radius = mCamR;
        ColumnSample col;
        std::string  block;
        auto const   self = client.self();
        if (auto* store = client.store(); store && mTiles.column(*store, mView.dim, bx, bz, col, block) && !(col.block && block == "minecraft:air"))
            mReplay.cy = static_cast<float>(col.height + 2);
        else mReplay.cy = self.valid && self.dim == mView.dim ? static_cast<float>(self.y) : (mView.dim == 1 ? 100.f : 80.f);
    }
    std::size_t n = client.replayAreas().size() + 1;
    std::snprintf(mReplay.name, sizeof(mReplay.name), mReplayCam ? "cam%zu" : "map%zu", n);
    mEditorFocus = true;
}

void MapUi::drawReplayDialog() {
    auto&        client = AtlasClient::instance();
    ImVec2 const ds     = ImGui::GetIO().DisplaySize;
    float const  g      = mc::u();
    mc::beginScreen("##atlas_replay");
    mc::title(tr(Str::RecordTitle));
    float const W = std::round(220 * g), x0 = std::round(ds.x * 0.5f - W * 0.5f);
    float const fh = std::round(20 * g), lh = std::round(11 * g), gap = std::round(6 * g), sp = std::round(4 * g);
    float       y  = std::max(std::round(36 * g), std::round(ds.y * 0.5f - 90 * g));
    auto*       dl = ImGui::GetWindowDrawList();
    int const   cw = (mReplay.x2 - mReplay.x1 + 1) / 16, ch = (mReplay.z2 - mReplay.z1 + 1) / 16;
    char        line[160];
    if (mReplay.cam)
        std::snprintf(line, sizeof(line), tr(Str::RecordCam), dimName(mReplay.dim), std::floor(mReplay.cx),
                      std::floor(mReplay.cy), std::floor(mReplay.cz), mReplay.radius);
    else std::snprintf(line, sizeof(line), tr(Str::RecordArea), dimName(mReplay.dim), mReplay.x1, mReplay.z1, mReplay.x2, mReplay.z2);
    mc::text(dl, {ds.x * 0.5f, y}, IM_COL32_WHITE, line, true);
    y += lh;
    std::snprintf(line, sizeof(line), tr(Str::AreaSize), cw, ch, cw * 16, ch * 16);
    mc::text(dl, {ds.x * 0.5f, y}, IM_COL32(170, 170, 170, 255), line, true);
    y += lh + gap;
    mc::label(tr(Str::RecordName), {x0, y});
    y += lh;
    mc::textField("##rname", mReplay.name, sizeof(mReplay.name), {x0, y}, {W, fh}, nullptr, mEditorFocus);
    mEditorFocus = false;
    y += fh + gap;
    mc::label(tr(Str::RecordLabel), {x0, y});
    y += lh;
    bool enter = mc::textField("##rtitle", mReplay.title, sizeof(mReplay.title), {x0, y}, {W, fh});
    y += fh + gap;
    bool const valid = proto::validReplayName(mReplay.name);
    auto       self  = client.self();
    if (!valid) mc::text(dl, {ds.x * 0.5f, y}, IM_COL32(255, 85, 85, 255), tr(Str::NoticeBadName), true), y += lh;
    if (self.valid && self.dim != mReplay.dim)
        mc::text(dl, {ds.x * 0.5f, y}, IM_COL32(255, 85, 85, 255), tr(Str::RecordWrongDim), true), y += lh;
    mc::text(dl, {ds.x * 0.5f, y}, IM_COL32(160, 160, 160, 255), mReplay.cam ? tr(Str::RunsCam) : tr(Str::RunsGrid), true);
    y += lh + gap;
    float const bw = std::floor((W - sp * 2) / 3);
    if (mc::button("##rstart", tr(Str::StartRecording), {x0, y}, {bw, fh}, valid) || (enter && valid)) {
        proto::ReplayArea a{mReplay.name, mReplay.title, {}, static_cast<std::uint8_t>(mReplay.dim), mReplay.x1, mReplay.z1, mReplay.x2, mReplay.z2};
        if (mReplay.cam) client.startReplayCam(a, {mReplay.name, mReplay.cx, mReplay.cy, mReplay.cz, static_cast<std::uint8_t>(mReplay.radius)});
        else client.startReplay(a);
        mReplay.open = false;
        cancelReplaySelect();
    }
    if (mc::button("##rback", tr(Str::BackToArea), {x0 + bw + sp, y}, {bw, fh})) mReplay.open = false;
    if (mc::button("##rcancel", tr(Str::Cancel), {x0 + (bw + sp) * 2, y}, {W - (bw + sp) * 2, fh})) {
        mReplay.open = false;
        cancelReplaySelect();
    }
    mc::endScreen();
}

// ------------------------------------------------------- settings / help ----

// Minecraft's options layout: two columns of 150-wide buttons, a heading per group,
// "Done" at the bottom. Left click goes to the next value, right click back.
namespace {
std::string lowered(char const* text) {
    std::string out = text;
    for (auto& ch : out)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return out;
}
} // namespace

// Laid out as Xaero's World Map lays its settings out: twelve buttons of 200 x 20 to a page,
// what they belong to and the search above them, the pages below.
void MapUi::drawSettings() {
    ImVec2 const ds = ImGui::GetIO().DisplaySize;
    float const  g  = mc::u();
    mc::beginScreen("##atlas_settings");
    auto*       dl = ImGui::GetWindowDrawList();
    if (mMapOpen || !AtlasClient::instance().self().valid) dl->AddRectFilled({0, 0}, ds, IM_COL32(11, 11, 11, 255)); // over the map and the title screen
    float const mid = std::round(ds.x * 0.5f);
    float const bw = std::round(200 * g), bh = std::round(20 * g), rowH = std::round(24 * g);
    float const xa = mid - std::round(205 * g), xb = mid + std::round(5 * g);
    float const y0 = std::round(ds.y / g / 7) * g; // Xaero's: a seventh of the height
    bool        c  = false;

    struct Entry {
        char const*                         section;
        char const*                         label;
        std::function<bool(ImVec2, ImVec2)> draw;
    };
    std::vector<Entry>       entries;
    std::vector<char const*> sections;
    char const*              section = "";
    auto                     add     = [&](char const* label, std::function<bool(ImVec2, ImVec2)> draw) {
        if (sections.empty() || sections.back() != section) sections.push_back(section);
        entries.push_back({section, label, std::move(draw)});
    };
    char const* const slopes[] = {tr(Str::Off), "2D", "3D"};
    char const* const cave[]   = {tr(Str::Off), tr(Str::Auto), tr(Str::On)};
    char const* const compass[] = {tr(Str::CompassNeedle), tr(Str::CompassArrow), tr(Str::CompassCross), tr(Str::CompassNone)};
    char const* const wpStyle[] = {tr(Str::StylePennant), tr(Str::StyleStepped), tr(Str::Square)};
    char const* const gui[]     = {tr(Str::Auto), "1", "2", "3", "4", "5", "6"};
    static constexpr std::uint32_t kArrow[] = {0xE53935, 0x43A047, 0x1E88E5, 0xFDD835, 0x8E24AA, 0xFFFFFF, 0x202020};
    char const* const arrowNames[] = {tr(Str::Red), tr(Str::Green), tr(Str::Blue), tr(Str::Yellow), tr(Str::Purple), tr(Str::White), tr(Str::Black)};

    section = tr(Str::WorldMap);
    add(tr(Str::Slopes), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##slopes", tr(Str::Slopes), mSettings.slopes, slopes, at, sz, tr(Str::SlopesTip)); });
    add(tr(Str::DepthShading), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##depth", tr(Str::DepthShading), mSettings.depthShading, at, sz); });
    add(tr(Str::BiomeBlend), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##blend", tr(Str::BiomeBlend), mSettings.biomeBlend, at, sz, tr(Str::BiomeBlendTip)); });
    add(tr(Str::WaterOpacity), [&](ImVec2 at, ImVec2 sz) { return mc::slider("##water", tr(Str::WaterOpacity), mSettings.waterOpacity, 0.3f, 1.0f, "%.2f", at, sz); });
    add(tr(Str::CaveMode), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##cave", tr(Str::CaveMode), mSettings.caveMode, cave, at, sz, tr(Str::CaveModeTip)); });
    add(tr(Str::ChunkGrid), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##grid", tr(Str::ChunkGrid), mSettings.chunkGrid, at, sz); });
    add(tr(Str::CursorCoords), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##coords", tr(Str::CursorCoords), mSettings.cursorCoords, at, sz); });
    add(tr(Str::BiomeName), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##biome", tr(Str::BiomeName), mSettings.showBiome, at, sz); });
    add(tr(Str::LocalMap), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##localmap", tr(Str::LocalMap), mSettings.localMap, at, sz,
                    tr(Str::LocalMapTip)); });
    add(tr(Str::ZoomFactor), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##zoom", tr(Str::ZoomFactor), mSettings.showZoom, at, sz); });
    add(tr(Str::Footsteps), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##steps", tr(Str::Footsteps), mSettings.footsteps, at, sz); });

    section = tr(Str::OnTheMap);
    add(tr(Str::Players), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##players", tr(Str::Players), mSettings.showPlayers, at, sz); });
    add(tr(Str::PlayerFaces), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##faces", tr(Str::PlayerFaces), mSettings.playerFaces, at, sz); });
    add(tr(Str::MapWaypoints), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##wps", tr(Str::MapWaypoints), mSettings.showWaypoints, at, sz); });
    add(tr(Str::OwnArrow), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##arrow", tr(Str::OwnArrow), mSettings.showArrow, at, sz); });
    add(tr(Str::ArrowColor), [&](ImVec2 at, ImVec2 sz) {
        int cur = 0;
        for (int i = 0; i < 7; ++i)
            if (kArrow[i] == mSettings.arrowColor) cur = i;
        if (!mc::cycle("##arrowcol", tr(Str::ArrowColor), cur, arrowNames, at, sz)) return false;
        mSettings.arrowColor = kArrow[cur];
        return true;
    });
    add(tr(Str::Compass), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##compass", tr(Str::Compass), mSettings.compassStyle, compass, at, sz); });
    add(tr(Str::WaypointStyle), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##wpstyle", tr(Str::WaypointStyle), mSettings.waypointStyle, wpStyle, at, sz); });
    add(tr(Str::WaypointSize), [&](ImVec2 at, ImVec2 sz) { return mc::slider("##wpscale", tr(Str::WaypointSize), mSettings.waypointScale, 0.5f, 3.0f, "%.1fx", at, sz); });
    add(tr(Str::RecordDeaths), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##death", tr(Str::RecordDeaths), mSettings.deathpoints, at, sz); });
    if (AtlasClient::instance().features() & proto::FeatureReplay) { // only where the server has Beous
        add(tr(Str::BeousTools), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##beous", tr(Str::BeousTools), mSettings.beous, at, sz, tr(Str::BeousToolsTip)); });
        if (mSettings.beous) add(tr(Str::ReplayAreas), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##replays", tr(Str::ReplayAreas), mSettings.showReplayAreas, at, sz); });
    }

    section = tr(Str::InWorldHead);
    add(tr(Str::InWorld), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##worldwp", tr(Str::InWorld), mSettings.worldWaypoints, at, sz); });
    add(tr(Str::InWorldDistance), [&](ImVec2 at, ImVec2 sz) { return mc::sliderInt("##worldwpdist", tr(Str::InWorldDistance), mSettings.worldWpMaxDist, 0, 10000, "%d", at, sz); });
    add(tr(Str::InWorldSize), [&](ImVec2 at, ImVec2 sz) { return mc::slider("##worldwpscale", tr(Str::InWorldSize), mSettings.worldWpScale, 0.5f, 3.0f, "%.1fx", at, sz); });
    add(tr(Str::Fov), [&](ImVec2 at, ImVec2 sz) { return mc::sliderInt("##camfov", tr(Str::Fov), mSettings.cameraFov, 0, 150, "%d", at, sz,
                       tr(Str::FovTip)); });

    section = tr(Str::Minimap);
    add(tr(Str::MinimapKey), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##mini", tr(Str::MinimapKey), mSettings.minimap, at, sz); });
    add(tr(Str::MinimapSizeLong), [&](ImVec2 at, ImVec2 sz) { return mc::sliderInt("##minisize", tr(Str::MinimapSizeLong), mSettings.minimapSize, 0, 500, "%d", at, sz); });
    add(tr(Str::MinimapZoom), [&](ImVec2 at, ImVec2 sz) { return mc::slider("##miniscale", tr(Str::MinimapZoom), mSettings.minimapScale, 0.25f, 8.0f, "%.2fx", at, sz, true); });
    add(tr(Str::MinimapCoords), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##minicoords", tr(Str::MinimapCoords), mSettings.minimapCoords, at, sz); });
    char const* const corners[] = {tr(Str::TopLeft), tr(Str::TopRight), tr(Str::BottomLeft), tr(Str::BottomRight)};
    add(tr(Str::MinimapCorner), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##minicorner", tr(Str::MinimapCorner), mSettings.minimapCorner, corners, at, sz); });
    char const* const shapes[] = {tr(Str::Square), tr(Str::Round)};
    add(tr(Str::MinimapShape), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##minishape", tr(Str::MinimapShape), mSettings.minimapShape, shapes, at, sz); });
    add(tr(Str::MinimapGrid), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##minigrid", tr(Str::MinimapGrid), mSettings.minimapChunkGrid, at, sz); });
    add(tr(Str::MinimapWaypoints), [&](ImVec2 at, ImVec2 sz) { return mc::toggle("##miniwps", tr(Str::MinimapWaypoints), mSettings.waypointsInMini, at, sz); });

    section = tr(Str::Display);
    static constexpr Lang kChoices[]  = {Lang::Unknown, Lang::English, Lang::Japanese, Lang::Chinese};
    char const* const     langNames[] = {tr(Str::LangAuto), tr(Str::LangEn), tr(Str::LangJa), tr(Str::LangZh)};
    add(tr(Str::Language), [&](ImVec2 at, ImVec2 sz) {
        int cur = static_cast<int>(std::find(std::begin(kChoices), std::end(kChoices), mSettings.language) - std::begin(kChoices));
        if (!mc::cycle("##lang", tr(Str::Language), cur, langNames, at, sz, tr(Str::LanguageTip))) return false;
        mSettings.language = kChoices[cur]; // in use from the next frame
        return true;
    });
    add(tr(Str::GuiSize), [&](ImVec2 at, ImVec2 sz) { return mc::cycle("##gui", tr(Str::GuiSize), mSettings.guiScale, gui, at, sz, tr(Str::GuiSizeTip)); });

    mSettingsSection = std::clamp(mSettingsSection, 0, static_cast<int>(sections.size()));
    std::vector<Entry const*> shown;
    std::string const         wanted = lowered(mSettingsSearch);
    for (auto const& e : entries) {
        if (mSettingsSection > 0 && e.section != sections[static_cast<std::size_t>(mSettingsSection - 1)]) continue;
        if (!wanted.empty() && lowered(e.label).find(wanted) == std::string::npos && lowered(e.section).find(wanted) == std::string::npos) continue;
        shown.push_back(&e);
    }
    constexpr int kPerPage = 12;
    int const     pages    = std::max(1, (static_cast<int>(shown.size()) + kPerPage - 1) / kPerPage);
    mSettingsPage          = std::clamp(mSettingsPage, 0, pages - 1);

    std::string const title = std::string(tr(Str::SettingsTitle)) + " (" + std::to_string(mSettingsPage + 1) + "/" + std::to_string(pages) + ")";
    mc::text(dl, {mid, y0 - 14 * g}, IM_COL32_WHITE, title.c_str(), true);
    float const sw = std::round(75 * g);
    if (mc::button("##reset", mResetArmed ? tr(Str::ResetSure) : tr(Str::ResetShort), {xb + bw - sw, y0 - 20 * g}, {sw, bh}, true,
                   mResetArmed ? tr(Str::ResetAgain) : tr(Str::Reset))) {
        if (mResetArmed) {
            mSettings.resetDefaults();
            c = true;
        }
        mResetArmed = !mResetArmed;
    }
    if (mc::dropDown("##sections", mSettingsSection == 0 ? tr(Str::AllSettings) : sections[static_cast<std::size_t>(mSettingsSection - 1)], {xa, y0 + 8 * g}, bw)) {
        for (int i = 0; i <= static_cast<int>(sections.size()); ++i)
            if (mc::menuItem(i == 0 ? tr(Str::AllSettings) : sections[static_cast<std::size_t>(i - 1)])) mSettingsSection = i, mSettingsPage = 0;
        mc::endMenu();
    }
    char before[sizeof(mSettingsSearch)];
    std::memcpy(before, mSettingsSearch, sizeof(before));
    mc::textField("##search", mSettingsSearch, sizeof(mSettingsSearch), {xb, y0 + 4 * g}, {bw, bh}, tr(Str::SearchHint));
    if (std::strcmp(before, mSettingsSearch) != 0) mSettingsPage = 0;

    float const top = y0 + 28 * g;
    for (int i = 0; i < kPerPage; ++i) {
        auto const n = static_cast<std::size_t>(mSettingsPage * kPerPage + i);
        if (n >= shown.size()) break;
        c |= shown[n]->draw({i % 2 ? xb : xa, top + static_cast<float>(i / 2) * rowH}, {bw, bh});
    }
    float const by = top + 6 * rowH;
    if (mc::button("##prev", tr(Str::PrevPage), {xa, by}, {sw, bh}, mSettingsPage > 0)) --mSettingsPage;
    if (mc::button("##next", tr(Str::NextPage), {xb + bw - sw, by}, {sw, bh}, mSettingsPage + 1 < pages)) ++mSettingsPage;
    if (mc::button("##done", tr(Str::Back), {mid - std::round(bw * 0.5f), by}, {bw, bh})) mSettingsOpen = false;
    if (c) mSettings.save();
    mc::endScreen();
}

void MapUi::drawHelp() {
    ImVec2 const ds = ImGui::GetIO().DisplaySize;
    float const  g  = mc::u();
    mc::beginScreen("##atlas_help");
    mc::title(tr(Str::Controls));
    std::pair<char const*, char const*> const rows[] = {
        {"M", tr(Str::HelpMap)},
        {"U", tr(Str::WaypointList)},
        {"B", tr(Str::HelpNew)},
        {"Ctrl+M", tr(Str::HelpMinimap)},
        {tr(Str::HelpMoveKeys), tr(Str::HelpMove)},
        {tr(Str::HelpZoomKeys), tr(Str::HelpZoom)},
        {tr(Str::HelpMenuKeys), tr(Str::HelpMenu)},
        {"Space", tr(Str::HelpCenter)},
        {"G", tr(Str::ChunkGrid)},
        {"C", tr(Str::HelpCave)},
        {"PageUp / PageDown", tr(Str::HelpCaveHeight)},
        {"Esc", tr(Str::HelpClose)},
    };
    auto*       dl  = ImGui::GetWindowDrawList();
    float const lh  = std::round(13 * g);
    float       y   = std::max(std::round(36 * g), std::round((ds.y - lh * std::size(rows)) * 0.5f - 10 * g));
    float const mid = std::round(ds.x * 0.5f);
    for (auto [k, d] : rows) {
        float const ks = mc::fitSize(k, mid - 12 * g), vs = mc::fitSize(d, mid - 12 * g);
        mc::text(dl, {mid - 6 * g - mc::textSize(k, ks).x, y}, IM_COL32(208, 209, 212, 255), k, false, ks);
        mc::text(dl, {mid + 6 * g, y}, IM_COL32_WHITE, d, false, vs);
        y += lh;
    }
    float const bw = std::round(200 * g);
    mc::footer(ds.y - std::round(32 * g));
    if (mc::button("##helpdone", tr(Str::Done), {std::round(mid - bw * 0.5f), ds.y - std::round(27 * g)}, {bw, std::round(20 * g)})) mHelpOpen = false;
    mc::endScreen();
}

} // namespace atlas::client
