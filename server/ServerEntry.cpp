// WorldAtlasServer: LeviLamina server plugin entry.

#include "AtlasService.h"
#include "Log.h"
#include "ServerConfig.h"
#include "ServerNet.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/server/ServerStartedEvent.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"
#include "mc/world/level/Level.h"

namespace atlas::server {

class WorldAtlasServer {
public:
    static WorldAtlasServer& getInstance() {
        static WorldAtlasServer instance;
        return instance;
    }

    bool load() { return true; }

    bool enable() {
        auto&       mod = *ll::mod::NativeMod::current();
        std::string warning;
        mConfig = ServerConfig::loadOrCreate(mod.getConfigDir(), warning);
        if (!warning.empty()) logWarn("WorldAtlas: " + warning + " (using defaults)");
        if (!installServerHooks()) {
            logError("WorldAtlas: event listeners failed to install");
            return false;
        }
        registerCommands();
        // LeviLamina enables mods after the server has started; on a reload the
        // level exists already. Otherwise wait for it.
        if (ll::service::getLevel()) {
            if (!AtlasService::instance().start(mConfig, mod.getDataDir())) logError("WorldAtlas: failed to start");
            logInfo("WorldAtlasServer enabled");
            return true;
        }
        mStarted = ll::event::EventBus::getInstance().emplaceListener<ll::event::ServerStartedEvent>(
            [this, dataDir = mod.getDataDir()](ll::event::ServerStartedEvent&) {
                if (!AtlasService::instance().start(mConfig, dataDir)) logError("WorldAtlas: failed to start");
            }
        );
        logInfo("WorldAtlasServer enabled");
        return true;
    }

    bool disable() {
        uninstallServerHooks();
        AtlasService::instance().stop();
        return true;
    }

    bool unload() { return true; }

private:
    ServerConfig           mConfig;
    ll::event::ListenerPtr mStarted;
};

} // namespace atlas::server

LL_REGISTER_MOD(atlas::server::WorldAtlasServer, atlas::server::WorldAtlasServer::getInstance());
