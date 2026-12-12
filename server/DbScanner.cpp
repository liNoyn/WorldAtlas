#include "DbScanner.h"

#include "Log.h"

#include "atlas/ChunkKey.h"
#include "atlas/SubChunk.h"

#include <algorithm>
#include <chrono>
#include <set>

#include "mc/world/level/storage/LevelStorage.h"
#include "mc/world/level/storage/db_helpers/Category.h"

namespace atlas::server {

namespace {

std::uint64_t nowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

} // namespace

DbScanner::DbScanner(LevelStorage& storage, RegionStore& store, int chunksPerSecond)
: mStorage(storage), mStore(store), mChunksPerSecond(chunksPerSecond) {}

DbScanner::~DbScanner() { stop(); }

void DbScanner::start(bool force) {
    stop();
    mStop = false;
    mThread = std::thread([this, force] { run(force); });
}

void DbScanner::stop() {
    mStop = true;
    mWake.notify_all();
    if (mThread.joinable()) mThread.join();
}

void DbScanner::setPaused(bool paused) {
    mPaused = paused;
    mWake.notify_all();
}

std::string DbScanner::statusText() const {
    std::string s = mRunning ? (mPaused ? "paused" : "scanning") : "idle";
    s += ": " + std::to_string(mDone.load()) + "/" + std::to_string(mTotal.load()) + " chunks";
    s += " (skipped " + std::to_string(mSkipped.load()) + ", failed " + std::to_string(mFailed.load()) + ")";
    return s;
}

void DbScanner::run(bool force) {
    mRunning = true;
    mDone = mSkipped = mFailed = mTotal = 0;
    try {
        // 1. Every saved chunk has a Version record; collect their positions.
        // (12 bytes per chunk: a world of millions of chunks stays in tens of MB)
        std::vector<ChunkRef> chunks;
        mStorage.forEachKeyWithPrefix("", DBHelpers::Category::Chunk, [&](std::string_view key, std::string_view) {
            auto k = ChunkKey::decode(key);
            if (k && (k->tag == ChunkTag::Version || k->tag == ChunkTag::LegacyVersion)) chunks.push_back({k->dim, k->x, k->z});
        });
        // Region by region, so each region is loaded and written once.
        std::sort(chunks.begin(), chunks.end(), [](ChunkRef const& a, ChunkRef const& b) {
            auto ra = RegionPos::ofChunk(a.dim, a.x, a.z), rb = RegionPos::ofChunk(b.dim, b.x, b.z);
            if (ra != rb) return ra < rb;
            return std::tie(a.z, a.x) < std::tie(b.z, b.x);
        });
        chunks.erase(std::unique(chunks.begin(), chunks.end(),
                                 [](ChunkRef const& a, ChunkRef const& b) { return a.dim == b.dim && a.x == b.x && a.z == b.z; }),
                     chunks.end());
        chunks.shrink_to_fit();
        mTotal = chunks.size();
        logInfo("WorldAtlas: " + std::to_string(chunks.size()) + " saved chunks found, rendering in the background");

        auto const interval   = std::chrono::microseconds(1'000'000 / std::max(1, mChunksPerSecond));
        auto       next       = std::chrono::steady_clock::now();
        RegionPos  lastRegion{-99, 0, 0};
        for (auto const& c : chunks) {
            if (mStop) break;
            {
                std::unique_lock lock(mWaitMutex);
                mWake.wait(lock, [&] { return mStop || !mPaused; });
            }
            if (mStop) break;
            auto rp = RegionPos::ofChunk(c.dim, c.x, c.z);
            if (rp != lastRegion) {
                mStore.flush();
                lastRegion = rp;
            }
            if (!force && mStore.hasChunk(c.dim, c.x, c.z)) {
                ++mSkipped;
                ++mDone;
                continue;
            }
            try {
                scanChunk(c);
            } catch (std::exception const&) {
                ++mFailed;
            }
            ++mDone;
            next += interval;
            std::unique_lock lock(mWaitMutex);
            mWake.wait_until(lock, next, [&] { return mStop.load(); });
            if (std::chrono::steady_clock::now() > next + std::chrono::seconds(1)) next = std::chrono::steady_clock::now();
        }
        mStore.flush();
        if (!mStop) logInfo("WorldAtlas: world render finished, " + statusText());
    } catch (std::exception const& e) {
        logError(std::string("WorldAtlas: world render stopped: ") + e.what());
    }
    mRunning = false;
}

RawChunk DbScanner::readRaw(LevelStorage& storage, int dim, int cx, int cz) {
    auto const info = dimensionInfo(dim);
    RawChunk   raw;
    raw.dim = dim;
    std::string buffer;
    for (int sy = info.minSubChunk(); sy < info.minSubChunk() + info.subChunkCount(); ++sy) {
        ChunkKey key{cx, cz, dim, ChunkTag::SubChunk, static_cast<std::int8_t>(sy)};
        buffer.clear();
        if (storage.loadData(key.encode(), buffer, DBHelpers::Category::Chunk) && !buffer.empty())
            raw.subChunks[static_cast<std::int8_t>(sy)].assign(buffer.begin(), buffer.end());
    }
    buffer.clear();
    if (storage.loadData(ChunkKey{cx, cz, dim, ChunkTag::Data3D, 0}.encode(), buffer, DBHelpers::Category::Chunk))
        raw.data3d.assign(buffer.begin(), buffer.end());
    return raw;
}

void DbScanner::scanChunk(ChunkRef const& c) {
    auto         raw = readRaw(mStorage, c.dim, c.x, c.z);
    BlockPalette palette;
    auto         cols = scanRawChunk(raw, palette, /*skipCeiling=*/c.dim == 1);
    mStore.putChunk(c.dim, c.x, c.z, cols, palette, nowMs());
}

} // namespace atlas::server
