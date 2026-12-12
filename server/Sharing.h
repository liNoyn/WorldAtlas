#pragma once
// Server-side state shared with every WorldAtlas client: waypoints players chose
// to share, and Beous replay areas started from the map.

#include "atlas/Protocol.h"
#include "atlas/Strings.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

class Player;

namespace atlas::server {

class SharedWaypointStore {
public:
    void load(std::filesystem::path file);
    // Adds (id 0) or replaces a waypoint. Only its owner or an operator may replace it.
    // Returns false when refused.
    bool put(proto::SharedWaypoint wp, std::string const& who, bool isOp);
    bool remove(std::uint32_t id, std::string const& who, bool isOp);
    [[nodiscard]] std::vector<proto::SharedWaypoint> const& all() const { return mItems; }

private:
    void save() const;
    std::filesystem::path             mFile;
    std::vector<proto::SharedWaypoint> mItems;
    std::uint32_t                     mNextId = 1;
};

class ReplayAreas {
public:
    void load(std::filesystem::path file);
    [[nodiscard]] static bool beousInstalled();
    // Runs Beous' commands as `player` (so Beous' own permission rules apply).
    // Returns what to tell the player, or nullopt on success.
    std::optional<NoticeText> start(Player& player, proto::ReplayArea area);
    // One virtual camera (`/beous cam`); its square is kept as an area of the same name.
    std::optional<NoticeText> startCam(Player& player, proto::ReplayArea area, proto::ReplayCam cam);
    std::optional<NoticeText> stop(Player& player, std::string const& name);
    [[nodiscard]] std::vector<proto::ReplayArea> const& all() const { return mItems; }
    [[nodiscard]] std::vector<proto::ReplayCam> const&  cams() const { return mCams; }

private:
    void save() const;
    std::filesystem::path          mFile;
    std::vector<proto::ReplayArea> mItems;
    std::vector<proto::ReplayCam>  mCams;
};

} // namespace atlas::server
