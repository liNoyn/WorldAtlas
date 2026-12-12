#include "LiveScanner.h"

#include "atlas/ChunkKey.h"
#include "atlas/Nbt.h"
#include "atlas/Protocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "ll/api/service/Bedrock.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/ChunkPos.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/biome/Biome.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/chunk/ChunkState.h"
#include "mc/world/level/chunk/LevelChunk.h"

namespace atlas::server {

namespace {

constexpr std::uint64_t kTicksPerSecond = 20;
constexpr int           kCaveRadius     = 4; // chunks around a player whose cave layers are rescanned
constexpr int           kCaveBudget     = 1; // cave chunk-layers per tick (each walks down through rock)
constexpr std::uint64_t kCaveRescan     = 30 * kTicksPerSecond;

std::uint64_t nowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::uint16_t biomeId(Biome const& biome) {
    std::uint16_t id;
    static_assert(sizeof(biome.mId) == 2);
    std::memcpy(&id, &biome.mId, 2);
    return id;
}

} // namespace

void LiveScanner::markDirty(int dim, int bx, int bz) {
    mDirty.emplace(dim, floorDiv(bx, 16), floorDiv(bz, 16));
}

void LiveScanner::collect(std::uint64_t tick) {
    auto level = ll::service::getLevel();
    if (!level) return;
    int const r = mCfg.liveRadiusChunks;
    std::uint64_t const rescan = static_cast<std::uint64_t>(mCfg.liveRescanSeconds) * kTicksPerSecond;
    level->forEachPlayer([&](Player& player) {
        if (player.isSimulatedPlayer()) return true;
        int const  dim = static_cast<int>(player.getDimensionId());
        auto const p   = player.getFeetPos();
        int const  pcx = floorDiv(static_cast<int>(std::floor(p.x)), 16);
        int const  pcz = floorDiv(static_cast<int>(std::floor(p.z)), 16);
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                Key  k{dim, pcx + dx, pcz + dz};
                auto it = mLastScanTick.find(k);
                if (it != mLastScanTick.end() && tick - it->second < rescan) continue;
                if (mQueued.insert(k).second) mQueue.push_back(k);
            }
        }
        for (int layer : mActiveLayers(dim)) {
            for (int dz = -kCaveRadius; dz <= kCaveRadius; ++dz)
                for (int dx = -kCaveRadius; dx <= kCaveRadius; ++dx) {
                    CaveKey k{dim, layer, pcx + dx, pcz + dz};
                    auto    it = mCaveLastScan.find(k);
                    if (it != mCaveLastScan.end() && tick - it->second < kCaveRescan) continue;
                    if (mCaveQueued.insert(k).second) mCaveQueue.push_back(k);
                }
        }
        return true;
    });
}

BlockSource* LiveScanner::sourceFor(int dim, int cx, int cz) {
    auto level = ll::service::getLevel();
    if (!level) return nullptr;
    // A player's BlockSource sees the chunks loaded around that player, so use the
    // one (in that dimension) whose view holds this chunk.
    BlockSource* source = nullptr;
    level->forEachPlayer([&](Player& player) {
        if (static_cast<int>(player.getDimensionId()) != dim) return true;
        auto& bs    = player.getDimensionBlockSource();
        auto* chunk = bs.getChunk(cx, cz);
        if (!chunk || chunk->mLoadState->load() != ChunkState::Loaded) return true;
        source = &bs;
        return false;
    });
    return source;
}

void LiveScanner::tick(std::uint64_t tick) {
    if (!mCfg.enabled) return;
    if (tick % (static_cast<std::uint64_t>(mCfg.liveIntervalSeconds) * kTicksPerSecond) == 0) collect(tick);

    auto level = ll::service::getLevel();
    if (!level) return;

    // Dirty chunks (block changes) first, after a short settle delay of one collect interval.
    for (auto it = mDirty.begin(); it != mDirty.end();) {
        if (mQueued.insert(*it).second) mQueue.push_front(*it);
        auto [d, x, z] = *it;
        for (int layer : mActiveLayers(d)) {
            CaveKey k{d, layer, x, z};
            if (mCaveQueued.insert(k).second) mCaveQueue.push_front(k);
        }
        it = mDirty.erase(it);
    }

    // Live scans run on the server thread: stop once this tick's time is used up
    // (the rest waits for the next tick), whatever the chunk budget says.
    auto const start    = std::chrono::steady_clock::now();
    auto const timeUp   = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= mCfg.liveBudgetMs;
    };
    int budget = mCfg.liveChunksPerTick;
    while (budget > 0 && !mQueue.empty() && !timeUp()) {
        Key k = mQueue.front();
        mQueue.pop_front();
        mQueued.erase(k);
        auto [dim, cx, cz] = k;
        BlockSource* source = sourceFor(dim, cx, cz);
        if (!source) continue;
        if (scan(*source, dim, cx, cz)) {
            mLastScanTick[k] = tick;
            --budget;
        }
    }
    if (mLastScanTick.size() > 200000) mLastScanTick.clear();

    int caveBudget = kCaveBudget;
    while (caveBudget > 0 && !mCaveQueue.empty() && !timeUp()) {
        CaveKey k = mCaveQueue.front();
        mCaveQueue.pop_front();
        mCaveQueued.erase(k);
        auto [dim, layer, cx, cz] = k;
        BlockSource* source        = sourceFor(dim, cx, cz);
        if (!source) continue;
        if (scanCave(*source, dim, layer, cx, cz)) {
            mCaveLastScan[k] = tick;
            --caveBudget;
        }
    }
    if (mCaveLastScan.size() > 100000) mCaveLastScan.clear();
}

bool LiveScanner::scanCave(BlockSource& source, int dim, int layer, int cx, int cz) {
    LevelChunk* chunk = source.getChunk(cx, cz);
    if (!chunk || chunk->mLoadState->load() != ChunkState::Loaded) return false;
    auto const   info = dimensionInfo(dim);
    int const    top  = std::clamp(proto::caveTop(layer), info.minY, info.maxY - 1);
    BlockPalette palette;
    ChunkColumns cols;
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            int const bx = cx * 16 + x, bz = cz * 16 + z;
            auto      at = [&](int y) -> BlockView {
                BlockPos    pos(bx, y, bz);
                auto const& b      = source.getBlock(pos);
                bool        logged = classifyBlock(source.getBlock(pos, 1).getTypeName()) == BlockClass::Water;
                return {b.getTypeName(), {}, logged};
            };
            auto biomeAt = [&](int y) -> std::uint16_t { return biomeId(source.getBiome(BlockPos(bx, y, bz))); };
            cols.columns[static_cast<std::size_t>(z * 16 + x)] = scanColumn(top, info.minY, palette, at, biomeAt, true);
        }
    }
    mCaves.putChunk(proto::caveDim(dim, layer), cx, cz, cols, palette, nowMs());
    return true;
}

bool LiveScanner::scan(BlockSource& source, int dim, int cx, int cz) {
    LevelChunk* chunk = source.getChunk(cx, cz);
    if (!chunk) return false;
    if (chunk->mLoadState->load() != ChunkState::Loaded) return false;

    auto const   info = dimensionInfo(dim);
    BlockPalette palette;
    ChunkColumns cols;
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            int const bx = cx * 16 + x;
            int const bz = cz * 16 + z;
            int       top;
            if (dim == 1) {
                top = info.maxY - 1; // the Nether is scanned under its roof
            } else {
                // The light heightmap ignores see-through blocks; start a little above it.
                top = std::min(info.maxY - 1, source.getHeightmapPos(BlockPos(bx, 0, bz)).y + 8);
            }
            auto at = [&](int y) -> BlockView {
                BlockPos pos(bx, y, bz);
                auto const& b      = source.getBlock(pos);
                auto const& extra  = source.getBlock(pos, 1);
                bool        logged = classifyBlock(extra.getTypeName()) == BlockClass::Water;
                return {b.getTypeName(), {}, logged};
            };
            auto biomeAt = [&](int y) -> std::uint16_t { return biomeId(source.getBiome(BlockPos(bx, y, bz))); };
            cols.columns[static_cast<std::size_t>(z * 16 + x)] =
                scanColumn(top, info.minY, palette, at, biomeAt, dim == 1);
        }
    }
    mStore.putChunk(dim, cx, cz, cols, palette, nowMs());
    return true;
}

} // namespace atlas::server
