#include "ServerNet.h"

#include "AtlasService.h"
#include "AtlasPacket.h"

#include <atomic>
#include <memory>

#include "ll/api/command/CommandHandle.h"
#include "ll/api/command/CommandRegistrar.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/player/PlayerDestroyBlockEvent.h"
#include "ll/api/event/player/PlayerDisconnectEvent.h"
#include "ll/api/event/player/PlayerPlaceBlockEvent.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "ll/api/network/packet/Packet.h"

#include "mc/common/SubClientId.h"
#include "mc/server/ServerPlayer.h"
#include "mc/server/commands/CommandOrigin.h"
#include "mc/server/commands/CommandOutput.h"
#include "mc/server/commands/CommandPermissionLevel.h"
#include "mc/world/level/BlockPos.h"

namespace atlas::server {

namespace {

std::atomic<bool> g_enabled{false};

class ServerAtlasHandler final : public ll::network::PacketHandlerBase<ServerAtlasHandler, AtlasPacket> {
public:
    void handlePacket(NetworkIdentifier const& source, NetEventCallback&, ll::network::PacketSide, AtlasPacket const& packet) const {
        if (g_enabled) AtlasService::instance().enqueueInbound(source, packet.frame);
    }
};
[[maybe_unused]] ServerAtlasHandler s_handler;

ll::event::ListenerPtr g_tick;
ll::event::ListenerPtr g_disconnect;
ll::event::ListenerPtr g_place;
ll::event::ListenerPtr g_destroy;

} // namespace

void sendFrameToClient(NetworkIdentifier const& target, std::vector<std::uint8_t> frame) {
    AtlasPacket packet(std::move(frame));
    packet.sendToClient(target, SubClientId::PrimaryClient);
}

bool installServerHooks() {
    g_enabled = true;
    if (g_tick) return true; // re-enabled: the listeners are still registered
    auto& bus = ll::event::EventBus::getInstance();
    g_tick = bus.emplaceListener<ll::event::world::ServerLevelTickEvent>([](ll::event::world::ServerLevelTickEvent&) {
        if (g_enabled) AtlasService::instance().tick();
    });
    g_disconnect = bus.emplaceListener<ll::event::player::PlayerDisconnectEvent>([](ll::event::player::PlayerDisconnectEvent& e) {
        if (g_enabled) AtlasService::instance().onDisconnect(e.self().getNetworkIdentifier());
    });
    g_place = bus.emplaceListener<ll::event::player::PlayerPlacedBlockEvent>([](ll::event::player::PlayerPlacedBlockEvent& e) {
        if (!g_enabled) return;
        auto const& p = e.pos();
        AtlasService::instance().onBlockChanged(static_cast<int>(e.self().getDimensionId()), p.x, p.z);
    });
    g_destroy = bus.emplaceListener<ll::event::player::PlayerDestroyBlockEvent>([](ll::event::player::PlayerDestroyBlockEvent& e) {
        if (!g_enabled) return;
        auto const& p = e.pos();
        AtlasService::instance().onBlockChanged(static_cast<int>(e.self().getDimensionId()), p.x, p.z);
    });
    return g_tick && g_disconnect;
}

void uninstallServerHooks() {
    // Listeners are not removed: removing the last one makes LeviLamina unhook the
    // engine function, which races with a tick in progress during shutdown and
    // crashes. The callbacks check this flag instead.
    g_enabled = false;
}

// Command parameter types must have external linkage (reflection).
struct AtlasNoParams {};

bool registerCommands() {
    auto& cmd = ll::command::CommandRegistrar::getServerInstance().getOrCreateCommand(
        "atlas",
        "WorldAtlas world map",
        CommandPermissionLevel::GameDirectors
    );
    cmd.overload<AtlasNoParams>().text("status").execute([](CommandOrigin const&, CommandOutput& out, AtlasNoParams const&) {
        out.success(AtlasService::instance().statusText());
    });
    cmd.overload<AtlasNoParams>().text("rescan").execute([](CommandOrigin const&, CommandOutput& out, AtlasNoParams const&) {
        AtlasService::instance().rescan();
        out.success("WorldAtlas: re-rendering every saved chunk");
    });
    cmd.overload<AtlasNoParams>().text("pause").execute([](CommandOrigin const&, CommandOutput& out, AtlasNoParams const&) {
        AtlasService::instance().setPaused(true);
        out.success("WorldAtlas: world render paused");
    });
    cmd.overload<AtlasNoParams>().text("resume").execute([](CommandOrigin const&, CommandOutput& out, AtlasNoParams const&) {
        AtlasService::instance().setPaused(false);
        out.success("WorldAtlas: world render resumed");
    });
    return true;
}

} // namespace atlas::server
