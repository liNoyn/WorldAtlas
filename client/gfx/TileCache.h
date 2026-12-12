#pragma once
// GPU textures for the map (render thread only; regions are shaded on worker threads).
// Level 0: one 256x256 texture per region (1 pixel = 1 block).
// Level L >= 1: one 256x256 texture per 2^L x 2^L regions, filled in from 128x128
// region thumbnails, for zooming far out.

#include "atlas/Region.h"
#include "atlas/RegionStore.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct ID3D11ShaderResourceView;

namespace atlas::client {

struct ShadeSettings {
    int   slopes       = 2;
    float waterOpacity = 1.0f;
    bool  depth        = false;
    bool  biomeBlend   = true;
    friend bool operator==(ShadeSettings const&, ShadeSettings const&) = default;
};

class TileCache {
public:
    TileCache();
    ~TileCache();
    void beginFrame(ShadeSettings const& shade);
    void clear();
    void invalidate(RegionPos pos);
    void stopWorkers(); // before the mod goes away

    using StoreRef = std::shared_ptr<RegionStore>;
    ID3D11ShaderResourceView* region(StoreRef const& store, RegionPos pos);
    // complete: false while the tile is still being filled in (draw something under it)
    ID3D11ShaderResourceView* lod(StoreRef const& store, int dim, int level, int tx, int tz, bool* complete = nullptr);
    // What is already on the GPU for a tile (level 0: a region), without building anything.
    ID3D11ShaderResourceView* cached(int dim, int level, int tx, int tz);

    // Column under a block position (for the cursor readout); false when unknown.
    bool column(RegionStore& store, int dim, int bx, int bz, ColumnSample& out, std::string& blockName);

    // Shades one region with the game's colors (any thread).
    static bool shade(RegionStore& store, RegionPos pos, ShadeSettings const& s, std::vector<std::uint32_t>& out);

private:
    struct Tile {
        ID3D11ShaderResourceView* srv     = nullptr;
        std::uint64_t             sig     = 0; // revision (level 0) or summary (LOD) it was built from
        std::uint32_t             epoch   = 0; // game color epoch it was built with
        std::uint64_t             lastUse = 0;
        std::chrono::steady_clock::time_point checked{};
        std::chrono::steady_clock::time_point firstWanted{};
        // LOD tile being filled in: its pixels and the regions not drawn into it yet
        std::vector<std::uint32_t>            px;
        std::vector<int>                      pending;
        std::uint64_t                         buildSig = 0;
        bool                                  building = false;
        bool                                  showPartial = false;
        std::chrono::steady_clock::time_point lastUpload{};
    };
    struct Thumb {
        std::uint32_t              rev   = 0;
        std::uint32_t              epoch = 0;
        std::vector<std::uint32_t> px; // 128x128 RGBA
        std::uint64_t              lastUse = 0;
    };
    // A region shaded by a worker, waiting to be used on the render thread.
    struct Shaded {
        RegionPos                  pos;
        std::uint32_t              rev   = 0;
        std::uint32_t              epoch = 0;
        std::uint64_t              gen   = 0;
        bool                       colorsReady = true;
        bool                       ok          = false;
        std::uint64_t              frame       = 0; // when it was taken from the workers
        std::vector<std::uint32_t> px; // 256x256 RGBA
    };
    struct Job {
        StoreRef      store;
        RegionPos     pos;
        std::uint32_t rev   = 0;
        std::uint32_t epoch = 0;
        std::uint64_t gen   = 0;
        ShadeSettings shade;
    };
    struct Pool {
        std::mutex                                     m;
        std::condition_variable                        cv;
        std::deque<Job>                                jobs;
        std::vector<Shaded>                            done;
        std::unordered_set<RegionPos, RegionPosHash>   busy; // being shaded now
        bool                                           stop = false;
        std::vector<std::thread>                       threads;
    };
    using LodKey = std::tuple<int, int, int, int>; // dim, level, tx, tz

    ID3D11ShaderResourceView* upload(std::uint32_t const* px, int size);
    // The region's thumbnail if it is made; otherwise asks a worker for it (nullptr).
    Thumb const*              thumb(StoreRef const& store, RegionPos pos, std::uint32_t rev);
    Shaded*                   shaded(RegionPos pos, std::uint32_t rev);
    void                      want(StoreRef const& store, RegionPos pos, std::uint32_t rev);
    void                      evict();
    static void               work(std::shared_ptr<Pool> pool);

    std::unordered_map<RegionPos, Tile, RegionPosHash>   mTiles;
    std::map<LodKey, Tile>                               mLods;
    std::unordered_map<RegionPos, Thumb, RegionPosHash>  mThumbs;
    std::unordered_map<RegionPos, Shaded, RegionPosHash> mReady;  // shaded, not used yet
    std::vector<Job>                                     mWanted; // this frame's requests, nearest first
    std::unordered_set<RegionPos, RegionPosHash>         mWantedSet;
    std::shared_ptr<Pool>                                mPool;
    std::uint64_t                                        mGen     = 1; // bumped when shaded results go stale
    std::uint64_t                                        mFrame   = 0;
    int                                                  mUploads = 0; // region textures made this frame
    ShadeSettings                                        mShade;
};

} // namespace atlas::client
