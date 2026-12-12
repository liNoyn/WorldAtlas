#pragma once
// Renders every saved chunk of the world into the RegionStore on a background
// thread, reading the world database through the engine's LevelStorage.

#include "atlas/RegionStore.h"
#include "atlas/SubChunk.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class LevelStorage;

namespace atlas::server {

class DbScanner {
public:
    DbScanner(LevelStorage& storage, RegionStore& store, int chunksPerSecond);
    ~DbScanner();

    void start(bool force);
    void stop();
    void setPaused(bool paused);

    [[nodiscard]] std::string statusText() const;
    // Reads every record of one chunk the map needs (any thread).
    static RawChunk readRaw(LevelStorage& storage, int dim, int cx, int cz);

private:
    struct ChunkRef {
        int dim, x, z;
    };
    void run(bool force);
    void scanChunk(ChunkRef const& c);

    LevelStorage&           mStorage;
    RegionStore&            mStore;
    int                     mChunksPerSecond;
    std::thread             mThread;
    std::atomic<bool>       mStop{false};
    std::atomic<bool>       mPaused{false};
    std::atomic<bool>       mRunning{false};
    std::atomic<std::uint64_t> mTotal{0};
    std::atomic<std::uint64_t> mDone{0};
    std::atomic<std::uint64_t> mSkipped{0};
    std::atomic<std::uint64_t> mFailed{0};
    std::mutex              mWaitMutex;
    std::condition_variable mWake;
};

} // namespace atlas::server
