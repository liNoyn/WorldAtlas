#pragma once

#include <filesystem>
#include <string>

namespace atlas::server {

struct ServerConfig {
    struct Scan {
        bool enabled             = true;
        int  chunksPerSecond     = 64;
        int  liveRadiusChunks    = 8;
        int  liveIntervalSeconds = 5;
        int  liveRescanSeconds   = 600; // block changes re-scan their chunk anyway
        int  liveChunksPerTick   = 2;
        // Most server-thread time live scanning may take in one tick (ms).
        double liveBudgetMs      = 2.0;
    } scan;
    struct Transfer {
        int maxBytesPerTickPerPlayer = 64 * 1024;
        int maxRegionsPerRequest     = 32;
    } transfer;
    struct Players {
        bool enabled           = true;
        int  intervalTicks     = 10;
        bool sameDimensionOnly = false;
        bool hideSneaking      = true;
        bool hideInvisible     = true;
    } players;
    // Who may teleport from the map's right-click menu: "op", "all" or "none".
    std::string teleport   = "op";
    std::string serverName = "WorldAtlas";

    // Reads config.json (writing defaults and any missing keys back). `warning`
    // is set when the file could not be parsed.
    static ServerConfig loadOrCreate(std::filesystem::path const& dir, std::string& warning);
};

} // namespace atlas::server
