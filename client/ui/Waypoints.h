#pragma once
// Per-world waypoints (render thread). Saved as JSON under the mod's data folder.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace atlas::client {

struct Waypoint {
    std::string   name;
    int           x = 0, y = 0, z = 0;
    int           dim     = 0;
    std::uint32_t color   = 0xFF3030; // 0xRRGGBB
    bool          visible = true;
    std::string   initials;          // shown in the square; empty = first letter of the name
    bool          death   = false;   // a deathpoint
    bool          temporary = false; // removed when the player gets there
};

// The letters drawn in a waypoint's square.
std::string waypointInitials(std::string const& name, std::string const& initials);

class Waypoints {
public:
    void load(std::filesystem::path file);
    void save() const;
    void unload();
    [[nodiscard]] bool loaded() const { return !mFile.empty(); }

    std::vector<Waypoint>&       items() { return mItems; }
    std::vector<Waypoint> const& items() const { return mItems; }
    void                         add(Waypoint w);
    void                         remove(std::size_t index);
    [[nodiscard]] std::string    nextName() const;

private:
    std::filesystem::path mFile;
    std::vector<Waypoint> mItems;
};

// The 12 colors offered when creating a waypoint.
inline constexpr std::uint32_t kWaypointColors[] = {0xFF3030, 0xFF8C1A, 0xFFE11A, 0x7CDB2E, 0x1FBF5A, 0x1ACFCF,
                                                    0x2F8CFF, 0x3B4BDB, 0x9B4BFF, 0xFF5CC8, 0xFFFFFF, 0x555555};

} // namespace atlas::client
