#include "ClientNet.h"

#include "AtlasClient.h"
#include "AtlasPacket.h"
#include "HarnessLink.h"
#include "MenuLink.h"
#include "game/GameColors.h"
#include "game/LocalMap.h"
#include "ui/MapUi.h"

#include <atomic>
#include <chrono>
#include <cmath>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/client/ClientJoinLevelEvent.h"
#include "ll/api/event/input/KeyInputEvent.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "ll/api/network/packet/Packet.h"
#include "ll/api/service/TargetedBedrock.h"

#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/locale/I18n.h"
#include "mc/locale/Localization.h"

#include "mc/world/actor/player/Player.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/biome/Biome.h"

#include "mc/world/level/Level.h"

#include <algorithm>
#include <string_view>

namespace atlas::client {

namespace {

std::atomic<bool> g_enabled{false};

class ClientAtlasHandler final : public ll::network::PacketHandlerBase<ClientAtlasHandler, AtlasPacket> {
public:
    void handlePacket(NetworkIdentifier const&, NetEventCallback&, ll::network::PacketSide, AtlasPacket const& packet) const {
        if (g_enabled) AtlasClient::instance().onFrame(packet.frame);
    }
};
[[maybe_unused]] ClientAtlasHandler s_handler;

ll::event::ListenerPtr g_join, g_exit, g_tick, g_key, g_mouse, g_ui;
// The local player may be read for the camera only between a tick that saw it and
// leaving the level (the render thread reads it).
std::atomic<bool>      g_inLevel{false};
std::atomic<long long> g_lastTickUs{0};
long long              nowUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool                   g_wasCapturing = false;

void followLanguage() {
    try {
        MapUi::instance().setGameLanguage(langFromCode(getI18n().getCurrentLanguage()->mCode.get()));
    } catch (...) {
    }
}

LocalPlayer snapshot(ClientInstance& ci) {
    LocalPlayer out;
    auto*       p = ci.getLocalPlayer();
    if (!p) return out;
    auto const pos = p->getFeetPos();
    out.valid      = std::isfinite(pos.x) && std::isfinite(pos.z);
    out.dim        = static_cast<int>(p->getDimensionId());
    out.x          = pos.x;
    out.y          = pos.y;
    out.z          = pos.z;
    out.yaw        = p->getRotation().y;
    out.inMenu     = !ci.getMouseGrabbed() && !MapUi::instance().capturing();
    out.alive      = p->isAlive();
    // Under a roof: something that is not air, plants, glass or water within 64 blocks above the head.
    try {
        auto const& bs  = p->getDimensionBlockSourceConst();
        int const   bx  = static_cast<int>(std::floor(pos.x)), bz = static_cast<int>(std::floor(pos.z));
        int const   top = std::min(static_cast<int>(std::floor(pos.y)) + 66, out.dim == 1 ? 127 : 319);
        for (int y = static_cast<int>(std::floor(pos.y)) + 2; y <= top; ++y) {
            std::string_view n = bs.getBlock(BlockPos(bx, y, bz)).getTypeName();
            if (n.starts_with("minecraft:")) n.remove_prefix(10);
            if (n == "air" || n.find("leaves") != n.npos || n.find("_log") != n.npos || n.find("_wood") != n.npos || n.find("vine") != n.npos
                || n.find("glass") != n.npos || n.find("water") != n.npos || n.find("light_block") != n.npos || n == "snow_layer"
                || n.find("mushroom_block") != n.npos || n.find("bamboo") != n.npos)
                continue;
            out.underRoof = true;
            break;
        }
    } catch (...) {
    }
    try {
        auto const& bs = p->getDimensionBlockSourceConst();
        out.biome      = bs.getBiome(BlockPos(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y)), static_cast<int>(std::floor(pos.z))))
                        .mId->mValue;
    } catch (...) {
    }
    try {
        out.name = p->getRealName();
    } catch (...) {
    }
    return out;
}

} // namespace

CameraPose cameraPose() {
    CameraPose out;
    if (!g_enabled || !g_inLevel) return out;
    auto ci = ll::service::getClientInstance();
    if (!ci) return out;
    auto* p = ci->getLocalPlayer();
    if (!p) return out;
    try {
        // part of the way from the previous tick's position to this one's
        float const alpha = std::clamp(static_cast<float>(nowUs() - g_lastTickUs.load()) / 50000.f, 0.f, 1.f);
        auto const  pos   = p->getInterpolatedPosition(alpha); // the eyes, for a player
        auto const  rot   = p->getRotation();
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return out;
        out.valid = true;
        out.dim   = static_cast<int>(p->getDimensionId());
        out.x     = pos.x;
        out.y     = pos.y;
        out.z     = pos.z;
        out.pitch = rot.x;
        out.yaw   = rot.y;
    } catch (...) {
        out.valid = false;
        return out;
    }
    // The field of view the game renders with this frame (setting, sprint, effects).
    try {
        if (auto* lr = ci->getLevelRenderer()) {
            if (auto const& lrp = lr->mLevelRendererPlayer.get()) {
                float const alpha = std::clamp(static_cast<float>(nowUs() - g_lastTickUs.load()) / 50000.f, 0.f, 1.f);
                float const f     = lrp->getFov(alpha, true);
                if (std::isfinite(f) && f > 10.f && f < 170.f) out.fov = f;
                // The camera the frame was drawn with: its axes follow the mouse every
                // frame, where the player's rotation only changes with ticks.
                auto const& cam = lrp->mWorldSpaceCamera.get();
                glm::vec3 const fw = cam.mForward.get(), rt = cam.mRight.get(), up = cam.mUp.get();
                auto unit = [](glm::vec3 const& v) {
                    float const l = v.x * v.x + v.y * v.y + v.z * v.z;
                    return std::isfinite(l) && l > 0.98f && l < 1.02f;
                };
                if (unit(fw) && unit(rt) && unit(up) && std::abs(fw.x * up.x + fw.y * up.y + fw.z * up.z) < 0.02f) {
                    out.hasAxes = true;
                    out.fwd[0] = fw.x, out.fwd[1] = fw.y, out.fwd[2] = fw.z;
                    out.right[0] = rt.x, out.right[1] = rt.y, out.right[2] = rt.z;
                    out.up[0] = up.x, out.up[1] = up.y, out.up[2] = up.z;
                    // and where it was this frame (between ticks, or behind the player in
                    // third person)
                    Vec3 const cp = lrp->mCameraPos.get();
                    if (std::isfinite(cp.x) && std::isfinite(cp.y) && std::isfinite(cp.z) && std::abs(cp.x - out.x) < 16
                        && std::abs(cp.y - out.y) < 16 && std::abs(cp.z - out.z) < 16)
                        out.x = cp.x, out.y = cp.y, out.z = cp.z;
                }
            }
        }
    } catch (...) {
    }
    return out;
}

void sendFrameToServer(std::vector<std::uint8_t> frame) {
    AtlasPacket packet(std::move(frame));
    packet.sendToServer();
}

bool installClientHooks() {
    g_enabled = true;
    if (g_tick) return true;
    auto& bus = ll::event::EventBus::getInstance();
    g_join = bus.emplaceListener<ll::event::client::ClientJoinLevelEvent>([](ll::event::client::ClientJoinLevelEvent&) {
        if (g_enabled) AtlasClient::instance().onJoin();
    });
    g_exit = bus.emplaceListener<ll::event::client::ClientExitLevelEvent>([](ll::event::client::ClientExitLevelEvent&) {
        g_inLevel = false;
        if (!g_enabled) return;
        LocalMap::instance().reset();
        AtlasClient::instance().onLeave();
        GameColors::instance().onWorldLeft();
        MapUi::instance().onWorldLeft();
    });
    g_tick = bus.emplaceListener<ll::event::world::ClientLevelTickEvent>([](ll::event::world::ClientLevelTickEvent&) {
        auto ci = ll::service::getClientInstance();
        if (!g_enabled || !ci) return;
        g_inLevel    = ci->getLocalPlayer() != nullptr;
        g_lastTickUs = nowUs();
        // the game's language, before the first Hello and then about once a second
        static int langTick = 0;
        if (langTick++ % 20 == 0) followLanguage();
        AtlasClient::instance().tick(snapshot(*ci));
        LocalMap::instance().tick(*ci, MapUi::instance().mapsWithoutServer());
        GameColors::instance().tick();
        bool cap = MapUi::instance().capturing();
        // The game grabs the mouse again on its own (focus changes, its own screens
        // closing...), so keep it released for as long as a WorldAtlas screen is open.
        if (cap && (!g_wasCapturing || ci->getMouseGrabbed())) ci->releaseMouse();
        if (!cap && g_wasCapturing) ci->grabMouse();
        g_wasCapturing = cap;
    });
    g_key = bus.emplaceListener<ll::event::KeyInputEvent>([](ll::event::KeyInputEvent& e) {
        if (!g_enabled) return;
        auto ci     = ll::service::getClientInstance();
        bool inGame = ci && ci->getMouseGrabbed() && ci->getLocalPlayer();
        if (MapUi::instance().onKey(e.keyCode(), e.isDown(), inGame)) e.cancel();
    });
    g_mouse = bus.emplaceListener<ll::event::MouseInputEvent>([](ll::event::MouseInputEvent& e) {
        if (!g_enabled || !MapUi::instance().capturing()) return;
        int button = static_cast<int>(e.actionButtonId());
        int data   = static_cast<int>(e.buttonData());
        MapUi::instance().onMouse(button, data);
        // a button released while the map is open still reaches the game (no stuck mining)
        if (!(button >= 1 && button <= 3 && data == 0)) e.cancel();
    });
    g_ui = bus.emplaceListener<ll::event::AfterUIRenderEvent>([](ll::event::AfterUIRenderEvent&) { // also while the game is paused
        if (!g_enabled) return;
        static int frames = 0;
        if (frames++ % 60 == 0) followLanguage(), harness_link::tick(); // on the title screen too, for what other mods show
        if (menu_link::onFrame()) MapUi::instance().openSettings();
        auto ci = ll::service::getClientInstance();
        // opened on the title screen: closed when the game goes on to another one
        if (ci && !ci->getLocalPlayer() && MapUi::instance().capturing() && ci->getTopScreenName() != "start_screen") MapUi::instance().onWorldLeft();
        MapUi::instance().setGameMenuOpen(ci && !ci->getMouseGrabbed() && !MapUi::instance().capturing());
    });
    return g_join && g_exit && g_tick;
}

void uninstallClientHooks() {
    // See the server: removing listeners can unhook engine functions mid-call.
    g_enabled = false;
}

} // namespace atlas::client
