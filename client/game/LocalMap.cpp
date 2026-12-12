#include "LocalMap.h"

#include "AtlasClient.h"
#include "atlas/ChunkKey.h"
#include "atlas/Protocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/biome/Biome.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/chunk/ChunkState.h"
#include "mc/world/level/chunk/LevelChunk.h"
#include "mc/world/level/storage/LevelData.h"

namespace atlas::client {

namespace {

constexpr int           kRadius      = 16;  // chunks around the player (the game loads fewer)
constexpr int           kCaveRadius  = 4;
constexpr std::uint64_t kCollectEvery = 10; // ticks
constexpr double        kBudgetMs     = 2.0; // per tick, on the client thread
constexpr int           kMaxPerTick   = 8;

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

// Chunk offsets within kRadius, nearest first.
std::vector<std::pair<int, int>> const& offsets() {
    static std::vector<std::pair<int, int>> const v = [] {
        std::vector<std::pair<int, int>> o;
        for (int z = -kRadius; z <= kRadius; ++z)
            for (int x = -kRadius; x <= kRadius; ++x)
                if (x * x + z * z <= kRadius * kRadius) o.emplace_back(x, z);
        std::stable_sort(o.begin(), o.end(), [](auto const& a, auto const& b) {
            return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second;
        });
        return o;
    }();
    return v;
}

// How often a scanned chunk is read again (ticks), by its distance in chunks.
std::uint64_t rescanAfter(int d2, bool cave) {
    if (cave) return d2 <= 1 ? 100 : 600;
    if (d2 <= 4) return 60;   // where the player is: changes show within seconds
    if (d2 <= 36) return 400;
    return 1200;
}

// One id per world: the level id the server sent with its name, hashed.
std::string worldKey(Level& level) {
    std::string seed;
    try {
        seed = level.getLevelId();
    } catch (...) {
    }
    seed += '\n';
    try {
        seed += level.getLevelData().mLevelName.get();
    } catch (...) {
    }
    if (seed.size() <= 1) return {};
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : seed) h = (h ^ c) * 1099511628211ull;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "local-%016llx", static_cast<unsigned long long>(h));
    return buf;
}

bool chunkReady(BlockSource& bs, int cx, int cz) {
    LevelChunk* chunk = bs.getChunk(cx, cz);
    if (!chunk) return false;
    auto const st = chunk->mLoadState->load();
    return st != ChunkState::Unloaded && st != ChunkState::Generating && st != ChunkState::Invalid;
}

// Reads one chunk; false when it is not (completely) there yet.
bool scanChunk(BlockSource& bs, int dim, int layer, int cx, int cz, BlockPalette& palette, ChunkColumns& cols) {
    if (!chunkReady(bs, cx, cz)) return false;
    bool const cave       = layer != proto::kSurface;
    auto const info       = dimensionInfo(dim);
    bool       incomplete = false;
    for (int z = 0; z < 16 && !incomplete; ++z) {
        for (int x = 0; x < 16; ++x) {
            int const bx = cx * 16 + x, bz = cz * 16 + z;
            int       top;
            if (cave) {
                top = std::clamp(proto::caveTop(layer), info.minY, info.maxY - 1);
            } else if (dim == 1) {
                top = info.maxY - 1;
            } else {
                int const hm = bs.getHeightmapPos(BlockPos(bx, 0, bz)).y;
                top          = hm > info.minY ? std::min(info.maxY - 1, hm + 8) : info.maxY - 1;
            }
            auto at = [&](int y) -> BlockView {
                BlockPos         pos(bx, y, bz);
                std::string_view name = bs.getBlock(pos).getTypeName();
                // sub-chunks the server has not sent yet
                if (name == "minecraft:client_request_placeholder_block") incomplete = true;
                bool logged = classifyBlock(bs.getBlock(pos, 1).getTypeName()) == BlockClass::Water;
                return {name, {}, logged};
            };
            auto biomeAt = [&](int y) -> std::uint16_t { return biomeId(bs.getBiome(BlockPos(bx, y, bz))); };
            auto col     = scanColumn(top, info.minY, palette, at, biomeAt, cave || dim == 1);
            if (incomplete) break;
            // Nothing at all in a column of the Overworld or the Nether: not loaded yet.
            if (!cave && dim != 2 && col.height == info.minY && palette.names()[col.block] == "minecraft:air") {
                incomplete = true;
                break;
            }
            cols.columns[static_cast<std::size_t>(z * 16 + x)] = col;
        }
    }
    return !incomplete;
}

} // namespace

LocalMap& LocalMap::instance() {
    static LocalMap m;
    return m;
}

void LocalMap::reset() {
    mId.clear();
    mLastScan.clear();
    mQueue.clear();
    mNext = 0;
}

void LocalMap::tick(ClientInstance& ci, bool enabled) {
    auto& client = AtlasClient::instance();
    if (!enabled || client.link() != Link::NoServer) {
        if (!mId.empty()) reset();
        return;
    }
    auto* p = ci.getLocalPlayer();
    if (!p) return;
    ++mTick;

    // Which world (a proxy may move us to another one without a new join).
    if (mId.empty() || mTick % 100 == 0 || !client.isLocal()) {
        std::string id = worldKey(p->getLevel());
        if (id.empty()) return;
        if (id != mId) {
            reset();
            mId = id;
        }
        client.openLocal(mId);
    }
    auto store = client.storeRef(false);
    auto caves = client.storeRef(true);
    if (!store || !caves || !client.isLocal()) return;

    int const  dim = static_cast<int>(p->getDimensionId());
    if (dim < 0 || dim > 2) return;
    auto const pos = p->getFeetPos();
    if (!std::isfinite(pos.x) || !std::isfinite(pos.z)) return;
    int const   pcx   = floorDiv(static_cast<int>(std::floor(pos.x)), 16);
    int const   pcz   = floorDiv(static_cast<int>(std::floor(pos.z)), 16);
    int const   layer = client.wantedLayer(dim);
    auto&       bs    = p->getDimensionBlockSource();

    if (mTick % kCollectEvery == 0 || mNext >= mQueue.size()) {
        mQueue.clear();
        mNext = 0;
        auto due = [&](int l, int dx, int dz) {
            Key  k{dim, l, pcx + dx, pcz + dz};
            auto it = mLastScan.find(k);
            if (it != mLastScan.end() && mTick - it->second < rescanAfter(dx * dx + dz * dz, l != proto::kSurface)) return;
            mQueue.push_back(k);
        };
        // the cave layer in view first (around the player), then the surface
        if (layer != proto::kSurface)
            for (auto [dx, dz] : offsets())
                if (dx * dx + dz * dz <= kCaveRadius * kCaveRadius) due(layer, dx, dz);
        for (auto [dx, dz] : offsets()) due(proto::kSurface, dx, dz);
    }

    auto const start  = std::chrono::steady_clock::now();
    auto const timeUp = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= kBudgetMs; };
    int        done   = 0;
    try {
        while (mNext < mQueue.size() && done < kMaxPerTick && !timeUp()) {
            Key const k = mQueue[mNext++];
            auto [kd, kl, cx, cz] = k;
            if (kd != dim) continue;
            if (!chunkReady(bs, cx, cz)) continue;
            BlockPalette palette;
            ChunkColumns cols;
            ++done;
            if (!scanChunk(bs, dim, kl, cx, cz, palette, cols)) continue;
            mLastScan[k]   = mTick;
            bool const cv  = kl != proto::kSurface;
            int const  vd  = cv ? proto::caveDim(dim, kl) : dim;
            if ((cv ? *caves : *store).putChunk(vd, cx, cz, cols, palette, nowMs())) client.markUpdated(RegionPos::ofChunk(vd, cx, cz));
        }
    } catch (...) {
    }
    if (mLastScan.size() > 200000) mLastScan.clear();
    if (mTick % 200 == 0) {
        store->flushSome(4);
        caves->flushSome(4);
    }
}

} // namespace atlas::client
