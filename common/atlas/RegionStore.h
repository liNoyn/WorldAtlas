#pragma once
// Disk-backed set of regions with a revision index. The server uses it as the
// map's source of truth; the client uses the same class as its download cache.
// Thread-safe. Layout: <root>/dim<N>/r.<x>.<z>.war

#include "atlas/Protocol.h"
#include "atlas/Region.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace atlas {

class RegionStore {
public:
    explicit RegionStore(std::filesystem::path root, std::size_t maxLoaded = 48);

    // Reads every region header under the root. Returns the number of regions.
    std::size_t loadIndex();

    // Server: merges a scanned chunk. Returns true when the region's revision changed.
    bool putChunk(int dim, int cx, int cz, ChunkColumns const& cols, BlockPalette const& palette, std::uint64_t timeMs);
    // Server: whether a chunk was ever recorded (loads the region if needed).
    bool hasChunk(int dim, int cx, int cz);

    // Stores a whole region (replacing it) and writes it.
    void putRegion(Region region);

    // Client: stores a downloaded blob after validating it. Returns false when it does not decode.
    bool putBlob(std::vector<std::uint8_t> blob);

    [[nodiscard]] std::vector<proto::RegionRef> index(int dim) const;
    [[nodiscard]] std::optional<std::uint32_t>  revision(RegionPos pos) const;
    // Encoded region (cached until the revision changes); null when unknown.
    std::shared_ptr<std::vector<std::uint8_t> const> blob(RegionPos pos);
    // Decoded region, immutable snapshot; null when unknown or unreadable.
    std::shared_ptr<Region const> region(RegionPos pos);

    // Regions whose revision changed since the last call: (dim, ref).
    std::vector<std::pair<int, proto::RegionRef>> takeChanged();

    // Writes dirty regions; evicts clean ones above the memory budget.
    void flush();
    // Writes at most `maxRegions` changed regions (spreads saving over ticks); returns how many.
    int flushSome(int maxRegions);
    void clear(); // forget everything in memory (does not delete files)
    [[nodiscard]] std::filesystem::path const& root() const { return mRoot; }

    static std::filesystem::path fileFor(std::filesystem::path const& root, RegionPos pos);

private:
    struct Entry {
        std::uint32_t                                     rev = 0;
        std::shared_ptr<Region>                           region; // mutable working copy (server)
        std::shared_ptr<Region const>                     snapshot;
        std::shared_ptr<std::vector<std::uint8_t> const>  blob;
        std::uint32_t                                     blobRev  = 0;
        bool                                              dirty    = false;
        bool                                              changed  = false;
        std::uint64_t                                     lastUse  = 0;
    };

    Entry*      loadLocked(RegionPos pos, bool create);
    void        writeLocked(RegionPos pos, Entry& e);
    void        evictLocked();

    std::filesystem::path                                  mRoot;
    std::size_t                                            mMaxLoaded;
    mutable std::mutex                                     mMutex;
    std::unordered_map<RegionPos, Entry, RegionPosHash>    mEntries;
    std::uint64_t                                          mClock = 0;
};

} // namespace atlas
