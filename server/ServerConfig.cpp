#include "ServerConfig.h"

#include <algorithm>
#include <fstream>

#include <nlohmann/json.hpp>

namespace atlas::server {

namespace {

template <class T>
void field(nlohmann::json& j, char const* key, T& value) {
    if (j.contains(key)) {
        try {
            value = j.at(key).get<T>();
        } catch (...) {
            // keep the default, rewrite below
        }
    }
    j[key] = value;
}

} // namespace

ServerConfig ServerConfig::loadOrCreate(std::filesystem::path const& dir, std::string& warning) {
    ServerConfig   c;
    nlohmann::json j = nlohmann::json::object();
    auto const     file = dir / "config.json";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (std::ifstream in{file}) {
        try {
            j = nlohmann::json::parse(in);
            if (!j.is_object()) j = nlohmann::json::object();
        } catch (std::exception const& e) {
            warning = std::string("config.json could not be read: ") + e.what();
            j       = nlohmann::json::object();
        }
    }
    auto& scan = j["scan"];
    if (!scan.is_object()) scan = nlohmann::json::object();
    field(scan, "enabled", c.scan.enabled);
    field(scan, "chunksPerSecond", c.scan.chunksPerSecond);
    field(scan, "liveRadiusChunks", c.scan.liveRadiusChunks);
    field(scan, "liveIntervalSeconds", c.scan.liveIntervalSeconds);
    field(scan, "liveRescanSeconds", c.scan.liveRescanSeconds);
    field(scan, "liveChunksPerTick", c.scan.liveChunksPerTick);
    field(scan, "liveBudgetMs", c.scan.liveBudgetMs);
    auto& transfer = j["transfer"];
    if (!transfer.is_object()) transfer = nlohmann::json::object();
    field(transfer, "maxBytesPerTickPerPlayer", c.transfer.maxBytesPerTickPerPlayer);
    field(transfer, "maxRegionsPerRequest", c.transfer.maxRegionsPerRequest);
    auto& players = j["players"];
    if (!players.is_object()) players = nlohmann::json::object();
    field(players, "enabled", c.players.enabled);
    field(players, "intervalTicks", c.players.intervalTicks);
    field(players, "sameDimensionOnly", c.players.sameDimensionOnly);
    field(players, "hideSneaking", c.players.hideSneaking);
    field(players, "hideInvisible", c.players.hideInvisible);
    field(j, "teleport", c.teleport);
    if (c.teleport != "op" && c.teleport != "all" && c.teleport != "none") c.teleport = "op";
    field(j, "serverName", c.serverName);

    c.scan.chunksPerSecond                 = std::clamp(c.scan.chunksPerSecond, 1, 10000);
    c.scan.liveRadiusChunks                = std::clamp(c.scan.liveRadiusChunks, 0, 32);
    c.scan.liveIntervalSeconds             = std::clamp(c.scan.liveIntervalSeconds, 1, 3600);
    c.scan.liveRescanSeconds               = std::clamp(c.scan.liveRescanSeconds, 5, 86400);
    c.scan.liveChunksPerTick               = std::clamp(c.scan.liveChunksPerTick, 1, 64);
    c.scan.liveBudgetMs                    = std::clamp(c.scan.liveBudgetMs, 0.2, 20.0);
    c.transfer.maxBytesPerTickPerPlayer    = std::clamp(c.transfer.maxBytesPerTickPerPlayer, 4096, 4 << 20);
    c.transfer.maxRegionsPerRequest        = std::clamp(c.transfer.maxRegionsPerRequest, 1, 1024);
    c.players.intervalTicks                = std::clamp(c.players.intervalTicks, 1, 200);

    if (warning.empty()) {
        if (std::ofstream out{file}) out << j.dump(2) << '\n';
    }
    return c;
}

} // namespace atlas::server
