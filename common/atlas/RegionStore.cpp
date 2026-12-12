#include "atlas/RegionStore.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

namespace atlas {

namespace fs = std::filesystem;

namespace {

std::optional<std::vector<std::uint8_t>> readFile(fs::path const& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    in.seekg(0, std::ios::end);
    auto size = in.tellg();
    if (size < 0 || size > (64 << 20)) return std::nullopt;
    in.seekg(0);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
    return data;
}

bool writeFileAtomic(fs::path const& p, std::vector<std::uint8_t> const& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    auto tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<char const*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out) return false;
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(p, ec);
        fs::rename(tmp, p, ec);
    }
    return !ec;
}

} // namespace

RegionStore::RegionStore(fs::path root, std::size_t maxLoaded) : mRoot(std::move(root)), mMaxLoaded(std::max<std::size_t>(4, maxLoaded)) {}

fs::path RegionStore::fileFor(fs::path const& root, RegionPos pos) {
    return root / ("dim" + std::to_string(pos.dim)) / ("r." + std::to_string(pos.x) + "." + std::to_string(pos.z) + ".war");
}

std::size_t RegionStore::loadIndex() {
    std::lock_guard lock(mMutex);
    std::error_code ec;
    if (!fs::exists(mRoot, ec)) return 0;
    std::size_t count = 0;
    for (auto const& dimDir : fs::directory_iterator(mRoot, ec)) {
        if (!dimDir.is_directory()) continue;
        for (auto const& f : fs::directory_iterator(dimDir.path(), ec)) {
            if (f.path().extension() != ".war") continue;
            std::ifstream in(f.path(), std::ios::binary);
            std::vector<std::uint8_t> head(32);
            in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
            head.resize(static_cast<std::size_t>(in.gcount()));
            RegionPos     pos;
            std::uint32_t rev = 0;
            if (!Region::peekHeader(head, pos, rev)) continue;
            if (fileFor(mRoot, pos) != f.path()) continue; // misnamed file
            auto& e = mEntries[pos];
            e.rev   = rev;
            ++count;
        }
    }
    return count;
}

RegionStore::Entry* RegionStore::loadLocked(RegionPos pos, bool create) {
    auto it = mEntries.find(pos);
    if (it != mEntries.end() && it->second.region) {
        it->second.lastUse = ++mClock;
        return &it->second;
    }
    std::shared_ptr<Region> region;
    if (it != mEntries.end()) {
        if (auto data = readFile(fileFor(mRoot, pos))) {
            try {
                region = std::make_shared<Region>(Region::decode(*data));
            } catch (FormatError const&) {
                region.reset();
            }
        }
    }
    if (!region) {
        if (!create) return nullptr;
        region = std::make_shared<Region>(pos);
        if (it != mEntries.end()) region->setRevision(it->second.rev); // damaged file: keep counting up
    }
    auto& e   = mEntries[pos];
    e.region  = std::move(region);
    e.rev     = e.region->revision();
    e.lastUse = ++mClock;
    evictLocked();
    return &e;
}

bool RegionStore::putChunk(int dim, int cx, int cz, ChunkColumns const& cols, BlockPalette const& palette, std::uint64_t timeMs) {
    std::lock_guard lock(mMutex);
    auto            pos = RegionPos::ofChunk(dim, cx, cz);
    auto*           e   = loadLocked(pos, true);
    bool changed = e->region->putChunk(floorMod(cx, kRegionChunks), floorMod(cz, kRegionChunks), cols, palette, timeMs);
    // Only a change in what the map shows needs writing (chunk times alone are not
    // worth re-encoding and rewriting the region every minute).
    if (changed) {
        e->dirty    = true;
        e->rev      = e->region->revision();
        e->changed  = true;
        e->snapshot.reset();
    }
    return changed;
}

bool RegionStore::hasChunk(int dim, int cx, int cz) {
    std::lock_guard lock(mMutex);
    auto*           e = loadLocked(RegionPos::ofChunk(dim, cx, cz), false);
    return e && e->region->hasChunk(floorMod(cx, kRegionChunks), floorMod(cz, kRegionChunks));
}

void RegionStore::putRegion(Region region) {
    auto pos = region.pos();
    auto blob = std::make_shared<std::vector<std::uint8_t> const>(region.encode());
    auto ptr  = std::make_shared<Region>(std::move(region));
    std::lock_guard lock(mMutex);
    auto& e    = mEntries[pos];
    e.rev      = ptr->revision();
    e.snapshot = ptr;
    e.region   = std::move(ptr);
    e.blob     = std::move(blob);
    e.blobRev  = e.rev;
    e.lastUse  = ++mClock;
    e.changed  = true;
    writeFileAtomic(fileFor(mRoot, pos), *e.blob);
    e.dirty = false;
    evictLocked();
}

bool RegionStore::putBlob(std::vector<std::uint8_t> blob) {
    std::shared_ptr<Region> region;
    try {
        region = std::make_shared<Region>(Region::decode(blob));
    } catch (FormatError const&) {
        return false;
    }
    auto pos = region->pos();
    std::lock_guard lock(mMutex);
    auto& e    = mEntries[pos];
    e.rev      = region->revision();
    e.snapshot = region;
    e.region   = std::move(region);
    e.blob     = std::make_shared<std::vector<std::uint8_t> const>(std::move(blob));
    e.blobRev  = e.rev;
    e.lastUse  = ++mClock;
    writeFileAtomic(fileFor(mRoot, pos), *e.blob);
    e.dirty = false;
    evictLocked();
    return true;
}

std::vector<proto::RegionRef> RegionStore::index(int dim) const {
    std::lock_guard               lock(mMutex);
    std::vector<proto::RegionRef> out;
    for (auto const& [pos, e] : mEntries)
        if (pos.dim == dim) out.push_back({pos.x, pos.z, e.rev});
    return out;
}

std::optional<std::uint32_t> RegionStore::revision(RegionPos pos) const {
    std::lock_guard lock(mMutex);
    auto            it = mEntries.find(pos);
    if (it == mEntries.end()) return std::nullopt;
    return it->second.rev;
}

std::shared_ptr<std::vector<std::uint8_t> const> RegionStore::blob(RegionPos pos) {
    std::lock_guard lock(mMutex);
    auto*           e = loadLocked(pos, false);
    if (!e) return nullptr;
    if (!e->blob || e->blobRev != e->rev) {
        e->blob    = std::make_shared<std::vector<std::uint8_t> const>(e->region->encode());
        e->blobRev = e->rev;
    }
    return e->blob;
}

std::shared_ptr<Region const> RegionStore::region(RegionPos pos) {
    std::lock_guard lock(mMutex);
    auto*           e = loadLocked(pos, false);
    if (!e) return nullptr;
    if (!e->snapshot) e->snapshot = std::make_shared<Region const>(*e->region);
    return e->snapshot;
}

std::vector<std::pair<int, proto::RegionRef>> RegionStore::takeChanged() {
    std::lock_guard                               lock(mMutex);
    std::vector<std::pair<int, proto::RegionRef>> out;
    for (auto& [pos, e] : mEntries) {
        if (!e.changed) continue;
        e.changed = false;
        out.push_back({pos.dim, {pos.x, pos.z, e.rev}});
    }
    return out;
}

void RegionStore::writeLocked(RegionPos pos, Entry& e) {
    if (!e.dirty || !e.region) return;
    if (!e.blob || e.blobRev != e.rev) {
        e.blob    = std::make_shared<std::vector<std::uint8_t> const>(e.region->encode());
        e.blobRev = e.rev;
    }
    if (writeFileAtomic(fileFor(mRoot, pos), *e.blob)) e.dirty = false;
}

void RegionStore::flush() {
    std::lock_guard lock(mMutex);
    for (auto& [pos, e] : mEntries) writeLocked(pos, e);
    evictLocked();
}

int RegionStore::flushSome(int maxRegions) {
    std::lock_guard lock(mMutex);
    int written = 0;
    for (auto& [pos, e] : mEntries) {
        if (written >= maxRegions) break;
        if (!e.dirty || !e.region) continue;
        writeLocked(pos, e);
        ++written;
    }
    return written;
}

void RegionStore::evictLocked() {
    std::size_t loaded = 0;
    for (auto const& [pos, e] : mEntries)
        if (e.region) ++loaded;
    while (loaded > mMaxLoaded) {
        Entry*    oldest = nullptr;
        RegionPos oldestPos;
        for (auto& [pos, e] : mEntries) {
            if (e.region && (!oldest || e.lastUse < oldest->lastUse)) {
                oldest    = &e;
                oldestPos = pos;
            }
        }
        if (!oldest) break;
        writeLocked(oldestPos, *oldest);
        if (oldest->dirty) break; // could not write; keep it rather than lose data
        oldest->region.reset();
        oldest->snapshot.reset();
        oldest->blob.reset();
        --loaded;
    }
}

void RegionStore::clear() {
    std::lock_guard lock(mMutex);
    mEntries.clear();
}

} // namespace atlas
