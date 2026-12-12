#pragma once
// Writes the whole known map of one dimension to a PNG (like Xaero's map export),
// on a worker thread. Large maps are scaled down to at most 8192 pixels a side.

#include "atlas/RegionStore.h"
#include "gfx/TileCache.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <thread>

namespace atlas::client {

class MapExport {
public:
    ~MapExport();
    // False when an export is already running.
    bool start(RegionStore* store, int dim, std::filesystem::path file, ShadeSettings shade);
    [[nodiscard]] bool  running() const { return mRunning.load(); }
    [[nodiscard]] float progress() const { return mProgress.load(); }
    // The message of the last finished export (path or error), consumed once.
    std::string takeResult();

private:
    std::thread        mThread;
    std::atomic<bool>  mRunning{false};
    std::atomic<float> mProgress{0};
    std::mutex         mMutex;
    std::string        mResult;
};

} // namespace atlas::client
