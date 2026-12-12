#include "gfx/TileCache.h"

#include "atlas/Colors.h"
#include "game/GameColors.h"
#include "gfx/DX11Hook.h"

#include <algorithm>

namespace atlas::client {

namespace {
constexpr int         kUploadsPerFrame = 8;   // region textures made per frame
constexpr std::size_t kMaxTiles        = 500;
constexpr std::size_t kMaxLods         = 600;
constexpr std::size_t kMaxThumbs       = 1500; // 64 KiB each
constexpr int         kThumb           = 128;
constexpr auto        kColorWait       = std::chrono::milliseconds(1500);
constexpr auto        kColorRetry      = std::chrono::milliseconds(200);
constexpr auto        kLodRecheck      = std::chrono::seconds(2);

template <class Map>
void evictLru(Map& m, std::size_t max) {
    if (m.size() <= max) return;
    std::vector<std::pair<std::uint64_t, typename Map::key_type>> order;
    for (auto& [k, v] : m) order.emplace_back(v.lastUse, k);
    std::sort(order.begin(), order.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    for (std::size_t i = 0; i < order.size() - max; ++i) {
        auto it = m.find(order[i].second);
        if constexpr (requires { it->second.srv; }) {
            if (it->second.srv) it->second.srv->Release();
        }
        m.erase(it);
    }
}
} // namespace

// ------------------------------------------------------------- workers ----

TileCache::TileCache() : mPool(std::make_shared<Pool>()) {
    unsigned const hw = std::thread::hardware_concurrency();
    int const      n  = std::clamp(static_cast<int>(hw) - 2, 1, 3);
    for (int i = 0; i < n; ++i) mPool->threads.emplace_back(&TileCache::work, mPool);
}

TileCache::~TileCache() {
    // At process exit: let the threads go (joining here could wait on the loader lock).
    {
        std::lock_guard lock(mPool->m);
        mPool->stop = true;
        mPool->jobs.clear();
    }
    mPool->cv.notify_all();
    for (auto& t : mPool->threads)
        if (t.joinable()) t.detach();
    clear();
}

void TileCache::stopWorkers() {
    {
        std::lock_guard lock(mPool->m);
        mPool->stop = true;
        mPool->jobs.clear();
    }
    mPool->cv.notify_all();
    for (auto& t : mPool->threads)
        if (t.joinable()) t.join();
    mPool->threads.clear();
}

// Shades regions, nearest the middle of the view first (the render thread sets the
// list again every frame, so what scrolled away is dropped).
void TileCache::work(std::shared_ptr<Pool> pool) {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(pool->m);
            pool->cv.wait(lock, [&] { return pool->stop || !pool->jobs.empty(); });
            if (pool->stop) return;
            job = std::move(pool->jobs.front());
            pool->jobs.pop_front();
            pool->busy.insert(job.pos);
        }
        Shaded s;
        s.pos   = job.pos;
        s.rev   = job.rev;
        s.epoch = job.epoch;
        s.gen   = job.gen;
        try {
            if (auto region = job.store->region(job.pos)) {
                s.colorsReady = GameColors::instance().ready(region->palette().names());
                s.ok          = shade(*job.store, job.pos, job.shade, s.px);
            }
        } catch (...) {
            s.ok = false;
        }
        job.store.reset();
        std::lock_guard lock(pool->m);
        pool->busy.erase(job.pos);
        pool->done.push_back(std::move(s));
    }
}

void TileCache::want(StoreRef const& store, RegionPos pos, std::uint32_t rev) {
    if (!mWantedSet.insert(pos).second) return;
    Job j;
    j.store = store;
    j.pos   = pos;
    j.rev   = rev;
    j.epoch = GameColors::instance().epoch();
    j.gen   = mGen;
    j.shade = mShade;
    mWanted.push_back(std::move(j));
}

TileCache::Shaded* TileCache::shaded(RegionPos pos, std::uint32_t rev) {
    auto it = mReady.find(pos);
    if (it == mReady.end() || it->second.rev != rev || it->second.epoch != GameColors::instance().epoch()) return nullptr;
    return &it->second;
}

void TileCache::beginFrame(ShadeSettings const& shade) {
    ++mFrame;
    mUploads = 0;
    if (!(shade == mShade)) {
        mShade = shade;
        clear();
    }
    evict();

    // Take what the workers finished and give them this frame's list.
    std::vector<Shaded> done;
    {
        std::lock_guard lock(mPool->m);
        done.swap(mPool->done);
        mPool->jobs.clear();
        for (auto& j : mWanted) {
            if (mPool->busy.contains(j.pos)) continue;
            if (std::any_of(done.begin(), done.end(), [&](Shaded const& s) { return s.pos == j.pos && s.rev == j.rev; })) continue;
            mPool->jobs.push_back(std::move(j));
        }
    }
    mPool->cv.notify_all();
    mWanted.clear();
    mWantedSet.clear();

    // Full pictures are kept for a few frames (region textures); every one also becomes
    // a thumbnail (zoomed-out tiles).
    std::erase_if(mReady, [&](auto const& e) { return e.second.frame + 3 < mFrame; });
    for (auto& s : done) {
        if (s.gen != mGen) continue;
        s.frame = mFrame;
        if (!s.ok) { // could not be read: not asked for again for a while
            RegionPos const pos = s.pos;
            mReady[pos]         = std::move(s);
            continue;
        }
        Thumb t;
        t.rev     = s.rev;
        t.epoch   = s.epoch;
        t.lastUse = mFrame;
        t.px.resize(kThumb * kThumb);
        for (int y = 0; y < kThumb; ++y) {
            for (int x = 0; x < kThumb; ++x) {
                // 2x2 box filter; unrecorded pixels (alpha 0) do not darken their neighbours
                int r = 0, g = 0, b = 0, n = 0;
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        auto p = s.px[static_cast<std::size_t>((y * 2 + dy) * kRegionBlocks + x * 2 + dx)];
                        if (!(p >> 24)) continue;
                        r += p & 0xFF;
                        g += (p >> 8) & 0xFF;
                        b += (p >> 16) & 0xFF;
                        ++n;
                    }
                t.px[static_cast<std::size_t>(y * kThumb + x)] =
                    n ? (0xFF000000u | static_cast<std::uint32_t>(b / n) << 16 | static_cast<std::uint32_t>(g / n) << 8 | static_cast<std::uint32_t>(r / n)) : 0;
            }
        }
        mThumbs[s.pos] = std::move(t);
        RegionPos const pos = s.pos;
        mReady[pos]         = std::move(s);
    }
}

// ---------------------------------------------------------------- cache ----

ID3D11ShaderResourceView* TileCache::cached(int dim, int level, int tx, int tz) {
    if (level == 0) {
        auto it = mTiles.find({dim, tx, tz});
        if (it == mTiles.end() || !it->second.srv) return nullptr;
        it->second.lastUse = mFrame;
        return it->second.srv;
    }
    auto it = mLods.find({dim, level, tx, tz});
    if (it == mLods.end() || !it->second.srv) return nullptr;
    it->second.lastUse = mFrame;
    return it->second.srv;
}

void TileCache::evict() {
    evictLru(mTiles, kMaxTiles);
    evictLru(mLods, kMaxLods);
    evictLru(mThumbs, kMaxThumbs);
}

void TileCache::invalidate(RegionPos pos) {
    if (auto it = mTiles.find(pos); it != mTiles.end()) it->second.sig = ~0ull;
    mThumbs.erase(pos);
    mReady.erase(pos);
}

void TileCache::clear() {
    for (auto& [p, t] : mTiles)
        if (t.srv) t.srv->Release();
    for (auto& [k, t] : mLods)
        if (t.srv) t.srv->Release();
    mTiles.clear();
    mLods.clear();
    mThumbs.clear();
    mReady.clear();
    mWanted.clear();
    mWantedSet.clear();
    ++mGen; // what the workers are doing now is for the old settings / world
}

ID3D11ShaderResourceView* TileCache::upload(std::uint32_t const* px, int size) {
    auto* dev = gfx::device();
    if (!dev) return nullptr;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width            = static_cast<UINT>(size);
    desc.Height           = static_cast<UINT>(size);
    desc.MipLevels        = 1;
    desc.ArraySize        = 1;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{px, static_cast<UINT>(size * 4), 0};
    ID3D11Texture2D*       tex = nullptr;
    if (FAILED(dev->CreateTexture2D(&desc, &init, &tex))) return nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    dev->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    return srv;
}

bool TileCache::shade(RegionStore& store, RegionPos pos, ShadeSettings const& s, std::vector<std::uint32_t>& out) {
    auto region = store.region(pos);
    if (!region) return false;
    auto north = store.region({pos.dim, pos.x, pos.z - 1});
    auto west  = store.region({pos.dim, pos.x - 1, pos.z});
    color::shadeRegion(*region, north.get(), west.get(), out, {s.slopes, s.waterOpacity, s.depth, s.biomeBlend}, &GameColors::instance());
    return true;
}

ID3D11ShaderResourceView* TileCache::region(StoreRef const& store, RegionPos pos) {
    auto  now  = std::chrono::steady_clock::now();
    auto& tile = mTiles[pos];
    tile.lastUse = mFrame;
    auto rev     = store->revision(pos);
    if (!rev) return nullptr;
    auto const epoch = GameColors::instance().epoch();
    bool const fresh = tile.srv && tile.sig == *rev;
    if (fresh && tile.epoch == epoch) return tile.srv;
    if (tile.firstWanted == std::chrono::steady_clock::time_point{}) tile.firstWanted = now;
    if (auto* s = shaded(pos, *rev)) {
        if (!s->ok) {
            tile.checked = now + std::chrono::seconds(5);
            mReady.erase(pos);
            return tile.srv;
        }
        // Wait (briefly) until the game has resolved this region's block colors; a
        // picture that is only being recolored waits for all of them.
        bool const early = !s->colorsReady && (fresh || (!tile.srv && now - tile.firstWanted < kColorWait));
        if (early) {
            tile.checked = now;
            mReady.erase(pos);
            return tile.srv;
        }
        if (mUploads >= kUploadsPerFrame) return tile.srv; // next frame (kept until then)
        ++mUploads;
        if (auto* srv = upload(s->px.data(), kRegionBlocks)) {
            if (tile.srv) tile.srv->Release();
            tile.srv   = srv;
            tile.sig   = *rev;
            tile.epoch = epoch;
        }
        mReady.erase(pos);
        return tile.srv;
    }
    if (now - tile.checked >= kColorRetry) want(store, pos, *rev);
    return tile.srv;
}

TileCache::Thumb const* TileCache::thumb(StoreRef const& store, RegionPos pos, std::uint32_t rev) {
    auto const epoch = GameColors::instance().epoch();
    auto       it    = mThumbs.find(pos);
    if (it != mThumbs.end() && it->second.rev == rev && it->second.epoch == epoch) {
        it->second.lastUse = mFrame;
        return &it->second;
    }
    want(store, pos, rev);
    return nullptr;
}

// A LOD tile is filled in region by region as the workers shade them, into its own
// pixels; a new tile shows what it has so far, a changed one keeps showing its old
// picture until the new one is complete.
ID3D11ShaderResourceView* TileCache::lod(StoreRef const& store, int dim, int level, int tx, int tz, bool* complete) {
    auto  now  = std::chrono::steady_clock::now();
    auto& tile = mLods[{dim, level, tx, tz}];
    tile.lastUse = mFrame;
    if (complete) *complete = true;
    int const n = 1 << level;
    if (!tile.building) {
        if (tile.checked != std::chrono::steady_clock::time_point{} && now - tile.checked < kLodRecheck) return tile.srv;
        tile.checked = now;
        // Summary of what the tile shows: revisions of its regions and the color epoch.
        std::uint64_t    sig = GameColors::instance().epoch();
        std::vector<int> slots;
        for (int z = 0; z < n; ++z)
            for (int x = 0; x < n; ++x)
                if (auto rev = store->revision({dim, tx * n + x, tz * n + z})) {
                    sig = sig * 1099511628211ull ^ (static_cast<std::uint64_t>(*rev) << 20 ^ static_cast<std::uint64_t>(z * n + x));
                    slots.push_back(z * n + x);
                }
        if (slots.empty() || (tile.srv && tile.sig == sig)) return tile.srv;
        // nearest the middle of the tile first
        auto d2 = [n](int s) { int dx = 2 * (s % n) - n + 1, dz = 2 * (s / n) - n + 1; return dx * dx + dz * dz; };
        std::sort(slots.begin(), slots.end(), [&](int a, int b) { return d2(a) < d2(b); });
        tile.building    = true;
        tile.buildSig    = sig;
        tile.pending     = std::move(slots);
        tile.showPartial = !tile.srv;
        tile.px.assign(256 * 256, 0);
    }
    if (complete) *complete = !tile.showPartial;

    int const per      = 256 / n;      // pixels per region in this tile
    int const step     = kThumb / per; // >= 1
    bool      progress = false;
    std::size_t keep   = 0;
    for (std::size_t i = 0; i < tile.pending.size(); ++i) {
        int const slot = tile.pending[i];
        int const x = slot % n, z = slot / n;
        RegionPos pos{dim, tx * n + x, tz * n + z};
        auto      rev = store->revision(pos);
        if (!rev) continue; // gone
        if (auto* s = shaded(pos, *rev); s && !s->ok) continue; // cannot be read
        auto const* t = thumb(store, pos, *rev);
        if (!t) {
            tile.pending[keep++] = slot; // asked for; drawn in when it is shaded
            continue;
        }
        for (int y = 0; y < per; ++y)
            for (int xx = 0; xx < per; ++xx)
                tile.px[static_cast<std::size_t>((z * per + y) * 256 + x * per + xx)] = t->px[static_cast<std::size_t>((y * step) * kThumb + xx * step)];
        progress = true;
    }
    tile.pending.resize(keep);
    bool const done = tile.pending.empty();
    if (done || (progress && tile.showPartial && now - tile.lastUpload > std::chrono::milliseconds(250))) {
        if (auto* srv = upload(tile.px.data(), 256)) {
            if (tile.srv) tile.srv->Release();
            tile.srv        = srv;
            tile.lastUpload = now;
        }
    }
    if (done) {
        tile.building = false;
        tile.sig      = tile.buildSig;
        tile.checked  = now;
        tile.px       = {};
        if (complete) *complete = true;
    }
    return tile.srv;
}

bool TileCache::column(RegionStore& store, int dim, int bx, int bz, ColumnSample& out, std::string& blockName) {
    auto pos    = RegionPos::ofBlock(dim, bx, bz);
    auto region = store.region(pos);
    if (!region) return false;
    out = region->column(floorMod(bx, kRegionBlocks), floorMod(bz, kRegionBlocks));
    if (!out.block) return false;
    auto const& names = region->palette().names();
    blockName         = names[out.waterDepth ? out.floor : out.block];
    return true;
}

} // namespace atlas::client
