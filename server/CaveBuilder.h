#pragma once
// Cave layers: maps of the blocks below a layer's top height, skipping the rock
// above (proto::caveTop). Stored in their own RegionStore under
// proto::caveDim(dim, layer), with revisions of their own.
//
// Two sources keep them current:
//  - this builder (worker thread) fills chunks a cave region does not have yet
//    from the world's saved data, whenever the surface region gained chunks;
//  - LiveScanner rescans loaded chunks near players from the live world, so
//    digging shows up before the server saves the world.

#include "atlas/RegionStore.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>

class LevelStorage;

namespace atlas::server {

class CaveBuilder {
public:
    CaveBuilder(LevelStorage& storage, RegionStore& surface, RegionStore& caves);
    ~CaveBuilder();

    // Queues a fill when the surface region changed since the last one.
    void request(int dim, int layer, int rx, int rz);
    void stop();
    [[nodiscard]] std::size_t queued() const;

private:
    using Key = std::tuple<int, int, int, int>; // dim, layer, rx, rz
    void run();
    void fill(Key const& key, std::uint32_t surfaceRev);

    LevelStorage&                     mStorage;
    RegionStore&                      mSurface;
    RegionStore&                      mCaves;
    mutable std::mutex                mMutex;
    std::condition_variable           mWake;
    std::deque<std::pair<Key, std::uint32_t>> mQueue;
    std::set<Key>                     mQueued;
    std::map<Key, std::uint32_t>      mFilledFrom; // surface revision of the last fill
    std::atomic<bool>                 mStop{false};
    std::thread                       mThread;
};

} // namespace atlas::server
