// WorldAtlas: LeviLamina client mod entry.

#include "AtlasClient.h"
#include "ClientNet.h"
#include "HarnessLink.h"
#include "MenuLink.h"
#include "gfx/DX11Hook.h"
#include "ui/MapUi.h"
#include "ui/PixelIcons.h"

#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"

namespace atlas::client {

extern ll::mod::NativeMod* g_mod;

class WorldAtlas {
public:
    static WorldAtlas& getInstance() {
        static WorldAtlas instance;
        return instance;
    }

    bool load() { return true; }

    bool enable() {
        auto& mod = *ll::mod::NativeMod::current();
        g_mod     = &mod;
        AtlasClient::instance().setCacheRoot(mod.getDataDir() / "cache");
        MapUi::instance().setDataRoot(mod.getDataDir());
        if (!installClientHooks()) {
            mod.getLogger().error("WorldAtlas: event listeners failed to install");
            return false;
        }
        if (!gfx::init([] { MapUi::instance().frame(); }, [] { return MapUi::instance().capturing(); }))
            mod.getLogger().warn("WorldAtlas: overlay hook failed; the map will not be drawn");
        harness_link::connect();
        mod.getLogger().info("WorldAtlas enabled (M: world map, U: waypoints, B: new waypoint, Ctrl+M: minimap)");
        return true;
    }

    bool disable() {
        harness_link::disconnect();
        menu_link::disconnect();
        uninstallClientHooks();
        pixel::release();
        gfx::shutdown();
        MapUi::instance().stopWorkers();
        AtlasClient::instance().onLeave();
        return true;
    }

    bool unload() { return true; }
};

} // namespace atlas::client

LL_REGISTER_MOD(atlas::client::WorldAtlas, atlas::client::WorldAtlas::getInstance());
