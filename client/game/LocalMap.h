#pragma once
// Map making on servers without WorldAtlas: the chunks the game has loaded around
// the player are read on the client thread (a few each tick) and kept in a local
// cache of their own, one per world.

#include <cstdint>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

class ClientInstance;

namespace atlas::client {

class LocalMap {
public:
    static LocalMap& instance();

    // Client thread, every tick. `enabled`: the setting.
    void tick(ClientInstance& ci, bool enabled);
    void reset(); // left the world

private:
    using Key = std::tuple<int, int, int, int>; // dim, layer, cx, cz
    struct KeyHash {
        std::size_t operator()(Key const& k) const noexcept {
            auto [d, l, x, z] = k;
            return std::hash<std::int64_t>()((static_cast<std::int64_t>(x) << 32) ^ static_cast<std::uint32_t>(z))
                 ^ (static_cast<std::size_t>(d) << 8) ^ static_cast<std::size_t>(l + 64);
        }
    };

    std::uint64_t                               mTick = 0;
    std::string                                 mId;
    std::unordered_map<Key, std::uint64_t, KeyHash> mLastScan; // tick of the last complete scan
    std::vector<Key>                            mQueue;       // due now, nearest first
    std::size_t                                 mNext = 0;
};

} // namespace atlas::client
