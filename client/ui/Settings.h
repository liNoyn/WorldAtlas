#pragma once
// WorldAtlas client settings (mods/WorldAtlas/data/settings.json).

#include "atlas/Strings.h"

#include <cstdint>
#include <filesystem>

namespace atlas::client {

struct Settings {
    // World map
    bool          chunkGrid       = false;
    int           slopes          = 2;     // 0 off, 1 2D, 2 3D
    bool          depthShading    = false;
    bool          biomeBlend      = true;
    bool          showArrow       = true;
    bool          showZoom        = true;
    bool          cursorCoords    = true;
    bool          footsteps       = true;
    float         waypointScale   = 1.0f;
    float         waterOpacity    = 1.0f;
    bool          showPlayers     = true;
    bool          showWaypoints   = true;
    bool          beous           = false; // the Beous tools; only on servers that have it (MapUi::beousOn)
    bool          showReplayAreas = true;
    bool          showBiome       = true;
    std::uint32_t arrowColor      = 0xE53935;
    // Minimap
    bool  minimap      = true;
    int   minimapSize  = 0; // 0 = 20 % of the screen height
    float minimapScale = 1.0f;
    bool  minimapCoords = true;
    int   minimapCorner = 1; // 0 top left, 1 top right, 2 bottom left, 3 bottom right
    int   minimapShape  = 0; // 0 square, 1 round
    bool  minimapChunkGrid = false;
    // Waypoints
    bool deathpoints     = true;
    bool waypointsInMini = true;
    // Waypoints shown in the world (a marker with name and distance)
    bool  worldWaypoints   = true;
    int   worldWpMaxDist   = 0;     // blocks, 0 = no limit
    float worldWpScale     = 1.0f;
    int   cameraFov        = 0;     // degrees, 0 = read the game's setting
    // Cave mode: 0 off, 1 automatic (under a roof), 2 always
    int  caveMode        = 1;
    int  waypointStyle   = 0; // 0 pennant, 1 stepped pennant, 2 square
    int  compassStyle    = 3; // 0 needle, 1 arrow, 2 cross, 3 hidden (as Xaero's World Map)
    int  guiScale        = 0; // size of the Minecraft-style screens: 0 auto, 1-6 GUI pixels
    bool javaStyle       = false; // the look of the screens: Java Edition's, or Bedrock's Ore UI ("uiStyle" in the file)
    bool playerFaces     = true;
    Lang language        = Lang::Unknown; // Unknown = the game's; "auto" / "en" / "ja" / "zh" in the file
    // On servers without WorldAtlas: map the chunks the game loads around the player.
    bool localMap        = true;

    void load(std::filesystem::path file);
    void resetDefaults(); // keeps the file
    void save() const;

private:
    std::filesystem::path mFile;
};

} // namespace atlas::client
