#pragma once
// Keeps the map current where players are: re-scans loaded chunks around them
// from the live world (BlockSource) on the server thread, a few per tick. Cave
// layers someone is looking at are rescanned too, closer around the players.

#include "ServerConfig.h"
#include "atlas/RegionStore.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <vector>

class BlockSource;

namespace atlas::server {

class LiveScanner {
public:
    // `activeLayers(dim)`: the cave layers of that dimension clients are viewing now.
    LiveScanner(RegionStore& store, RegionStore& caves, ServerConfig::Scan const& cfg, std::function<std::vector<int>(int)> activeLayers)
    : mStore(store), mCaves(caves), mCfg(cfg), mActiveLayers(std::move(activeLayers)) {}

    // Called every server tick on the server thread.
    void tick(std::uint64_t tick);
    // A block changed (place/destroy): re-scan its chunk soon.
    void markDirty(int dim, int bx, int bz);

private:
    using Key     = std::tuple<int, int, int>;      // dim, cx, cz
    using CaveKey = std::tuple<int, int, int, int>; // dim, layer, cx, cz
    struct KeyHash {
        std::size_t operator()(Key const& k) const noexcept {
            auto [d, x, z] = k;
            return std::hash<std::int64_t>()((static_cast<std::int64_t>(x) << 32) ^ static_cast<std::uint32_t>(z)) ^ static_cast<std::size_t>(d);
        }
    };
    void collect(std::uint64_t tick);
    bool scan(BlockSource& source, int dim, int cx, int cz);
    bool scanCave(BlockSource& source, int dim, int layer, int cx, int cz);
    BlockSource* sourceFor(int dim, int cx, int cz);

    RegionStore&                            mStore;
    RegionStore&                            mCaves;
    ServerConfig::Scan const&               mCfg;
    std::function<std::vector<int>(int)>    mActiveLayers;
    std::deque<Key>                         mQueue;
    std::set<Key>                           mQueued;
    std::set<Key>                           mDirty;
    std::unordered_map<Key, std::uint64_t, KeyHash> mLastScanTick;
    std::deque<CaveKey>                     mCaveQueue;
    std::set<CaveKey>                       mCaveQueued;
    std::map<CaveKey, std::uint64_t>        mCaveLastScan;
};

} // namespace atlas::server
