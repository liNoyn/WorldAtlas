#pragma once
// WorldAtlas wire protocol (docs/DESIGN.md 4). Frames ride inside one LeviLamina
// custom packet; this layer is engine-free so both sides and the tests share it.

#include "atlas/Strings.h"

#include <climits>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace atlas::proto {

inline constexpr std::uint8_t  kVersion        = 3;
// RegionReq / RegionPart / NotFound: the surface map, or a cave layer (blocks below layer * 16 + 15).
inline constexpr std::int16_t  kSurface        = INT16_MIN;
inline constexpr std::size_t   kMaxFrameBytes  = 256 * 1024;
inline constexpr std::size_t   kPartBytes      = 48 * 1024;
inline constexpr std::uint32_t kMaxListEntries = 65536;

enum Feature : std::uint32_t {
    FeatureMap     = 1u << 0,
    FeaturePlayers = 1u << 1,
    FeatureSharedWaypoints = 1u << 2,
    FeatureReplay  = 1u << 3, // Beous is installed: replay areas can be recorded from the map
    FeatureTeleport = 1u << 4, // this player may teleport from the map
    FeatureReplayCam = 1u << 5, // the server takes ReplayCamStart (Beous' `cam`)
};

struct RegionRef {
    std::int32_t  x   = 0;
    std::int32_t  z   = 0;
    std::uint32_t rev = 0;
    friend bool operator==(RegionRef const&, RegionRef const&) = default;
};

// caps bit: the client already has a world and only asks which one this is (after a
// dimension change, or a server switch behind a proxy); a known session gets just the ack.
inline constexpr std::uint32_t kHelloCheckOnly = 1;
// caps bits 8-15: the language of the client's screens (Lang), for the server's notices.
// Servers up to 0.1.0 ignore them; clients up to 0.1.0 send 0 (Lang::Unknown).
constexpr std::uint32_t helloLangBits(Lang lang) { return static_cast<std::uint32_t>(lang) << 8; }
constexpr Lang          helloLang(std::uint32_t caps) {
    auto const n = (caps >> 8) & 0xFF;
    return n > static_cast<std::uint32_t>(Lang::Chinese) ? Lang::English : static_cast<Lang>(n); // a newer client's language
}
struct Hello { std::uint16_t proto = kVersion; std::uint32_t caps = 0; };
struct HelloAck {
    std::uint16_t proto = kVersion;
    std::string   worldId;
    std::string   serverName;
    std::uint32_t features = 0;
};
struct IndexReq { std::uint8_t dim = 0; };
struct Index { std::uint8_t dim = 0; std::vector<RegionRef> regions; };
struct RegionReq { std::uint8_t dim = 0; std::vector<RegionRef> regions; std::int16_t layer = kSurface; }; // rev = revision the client has
struct RegionPart {
    std::uint8_t              dim = 0;
    std::int32_t              x = 0, z = 0;
    std::uint32_t             rev = 0;
    std::uint16_t             part = 0, parts = 1;
    std::vector<std::uint8_t> bytes;
    std::int16_t              layer = kSurface;
};
struct RegionDirty { std::uint8_t dim = 0; std::vector<RegionRef> regions; std::int16_t layer = kSurface; };
struct PlayerInfo {
    std::string  id;
    std::string  name;
    std::uint8_t dim = 0;
    float        x = 0, y = 0, z = 0, yaw = 0;
};
struct Players { std::vector<PlayerInfo> players; };
struct NotFound { std::uint8_t dim = 0; std::int32_t x = 0, z = 0; std::int16_t layer = kSurface; };
// Client asks the server to move its player (the server checks permission).
struct Teleport { std::uint8_t dim = 0; float x = 0, y = 0, z = 0; };

// Waypoints shared through the server with every player of the world.
struct SharedWaypoint {
    std::uint32_t id = 0; // 0 in a WaypointPut = new
    std::string   owner;  // set by the server
    std::string   name;
    std::string   initials;
    std::uint8_t  dim = 0;
    std::int32_t  x = 0, y = 0, z = 0;
    std::uint32_t color = 0xFFFFFF;
    friend bool operator==(SharedWaypoint const&, SharedWaypoint const&) = default;
};
struct WaypointPut { SharedWaypoint waypoint; };
struct WaypointDel { std::uint32_t id = 0; };
struct SharedWaypoints { std::vector<SharedWaypoint> waypoints; };

// Beous replay areas (block corners, inclusive).
struct ReplayArea {
    std::string  name;  // Beous recording name: [A-Za-z0-9_]{1,8}
    std::string  title;
    std::string  owner;
    std::uint8_t dim = 0;
    std::int32_t x1 = 0, z1 = 0, x2 = 0, z2 = 0;
    friend bool operator==(ReplayArea const&, ReplayArea const&) = default;
};
struct ReplayStart { ReplayArea area; };
struct ReplayStop { std::string name; };
struct ReplayState { std::vector<ReplayArea> areas; };
// One Beous virtual camera (`/beous cam`) recording the square of (2 * radius + 1)
// chunks around it. Its square is also in ReplayState (as an area of the same name),
// so older clients still see and stop it; ReplayCams adds where the camera stands.
struct ReplayCam {
    std::string  name;
    float        x = 0, y = 0, z = 0;
    std::uint8_t radius = 8; // chunks, 2..64
    friend bool operator==(ReplayCam const&, ReplayCam const&) = default;
};
struct ReplayCamStart { ReplayArea area; ReplayCam cam; }; // area: name, title, dim
struct ReplayCams { std::vector<ReplayCam> cams; };
// A short message for the player (shown as a toast on the map).
struct Notice { std::string text; };
// Player faces from their skins (8x8 RGBA, face with the hat layer on top).
struct Face {
    std::string               id;   // player uuid, as in PlayerInfo
    std::vector<std::uint8_t> rgba; // 256 bytes
    friend bool operator==(Face const&, Face const&) = default;
};
struct Faces { std::vector<Face> faces; };
// The server posts a place (or a waypoint) in everyone's chat.
struct ShareLocation { std::uint8_t dim = 0; std::int32_t x = 0, y = 0, z = 0; std::string label; };

using Message = std::variant<Hello, HelloAck, IndexReq, Index, RegionReq, RegionPart, RegionDirty, Players, NotFound, Teleport,
                             WaypointPut, WaypointDel, SharedWaypoints, ReplayStart, ReplayStop, ReplayState, Notice, Faces, ShareLocation,
                             ReplayCamStart, ReplayCams>;

// Beous accepts names of letters, digits and '_' up to 8 characters.
bool validReplayName(std::string const& name);

std::vector<std::uint8_t> encode(Message const& m);
// Returns nullopt for frames that are not WorldAtlas frames, have another
// protocol version, or are malformed.
std::optional<Message> decode(std::span<std::uint8_t const> frame);

// Splits a region blob into RegionPart messages of at most kPartBytes.
std::vector<RegionPart> splitRegion(std::uint8_t dim, std::int32_t x, std::int32_t z, std::uint32_t rev,
                                    std::span<std::uint8_t const> blob, std::int16_t layer = kSurface);

// Cave layers are stored as regions of a "virtual dimension" so one RegionStore holds them all.
constexpr int caveDim(int dim, int layer) { return 3 + (layer + 8) * 3 + dim; }
// Highest block a cave layer shows.
constexpr int caveTop(int layer) { return layer * 16 + 15; }

// Reassembles parts; feed every RegionPart, returns the blob when complete.
class PartAssembler {
public:
    std::optional<std::vector<std::uint8_t>> feed(RegionPart const& part);
    void clear() { mPending.clear(); }
    [[nodiscard]] std::size_t pendingCount() const { return mPending.size(); }

private:
    struct Pending {
        std::uint8_t dim; std::int32_t x, z; std::uint32_t rev; std::int16_t layer;
        std::vector<std::vector<std::uint8_t>> parts;
        std::size_t received = 0;
    };
    std::vector<Pending> mPending;
};

} // namespace atlas::proto
