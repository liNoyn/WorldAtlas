#include "CaveBuilder.h"

#include "DbScanner.h"
#include "Log.h"

#include "atlas/ChunkKey.h"
#include "atlas/Protocol.h"
#include "atlas/SubChunk.h"

#include <chrono>

namespace atlas::server {

CaveBuilder::CaveBuilder(LevelStorage& storage, RegionStore& surface, RegionStore& caves)
: mStorage(storage), mSurface(surface), mCaves(caves) {
    mThread = std::thread([this] { run(); });
}

CaveBuilder::~CaveBuilder() { stop(); }

void CaveBuilder::stop() {
    mStop = true;
    mWake.notify_all();
    if (mThread.joinable()) mThread.join();
}

std::size_t CaveBuilder::queued() const {
    std::lock_guard lock(mMutex);
    return mQueue.size();
}

void CaveBuilder::request(int dim, int layer, int rx, int rz) {
    auto surfaceRev = mSurface.revision({dim, rx, rz});
    if (!surfaceRev) return;
    std::lock_guard lock(mMutex);
    Key             k{dim, layer, rx, rz};
    if (auto it = mFilledFrom.find(k); it != mFilledFrom.end() && it->second == *surfaceRev) return;
    if (mQueued.count(k) || mQueue.size() > 4096) return;
    mQueued.insert(k);
    mQueue.emplace_back(k, *surfaceRev);
    mWake.notify_one();
}

void CaveBuilder::run() {
    while (!mStop) {
        std::pair<Key, std::uint32_t> job;
        {
            std::unique_lock lock(mMutex);
            mWake.wait(lock, [&] { return mStop || !mQueue.empty(); });
            if (mStop) break;
            job = mQueue.front();
            mQueue.pop_front();
        }
        try {
            fill(job.first, job.second);
        } catch (std::exception const& e) {
            logWarn(std::string("WorldAtlas: cave layer failed: ") + e.what());
        }
        std::lock_guard lock(mMutex);
        mQueued.erase(job.first);
        mFilledFrom[job.first] = job.second;
    }
}

void CaveBuilder::fill(Key const& key, std::uint32_t) {
    auto [dim, layer, rx, rz] = key;
    auto surface              = mSurface.region({dim, rx, rz});
    if (!surface) return;
    int const  vdim = proto::caveDim(dim, layer);
    auto       cave = mCaves.region({vdim, rx, rz});
    auto const now  = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    for (int lcz = 0; lcz < kRegionChunks && !mStop; ++lcz) {
        for (int lcx = 0; lcx < kRegionChunks; ++lcx) {
            // Only chunks the cave layer does not have: the live scanner keeps the others current.
            if (!surface->hasChunk(lcx, lcz) || (cave && cave->hasChunk(lcx, lcz))) continue;
            int const cx  = rx * kRegionChunks + lcx, cz = rz * kRegionChunks + lcz;
            auto      raw = DbScanner::readRaw(mStorage, dim, cx, cz);
            if (raw.subChunks.empty()) continue; // not saved yet
            BlockPalette palette;
            auto         cols = scanRawChunk(raw, palette, /*skipCeiling=*/true, proto::caveTop(layer));
            mCaves.putChunk(vdim, cx, cz, cols, palette, now);
        }
    }
}

} // namespace atlas::server
