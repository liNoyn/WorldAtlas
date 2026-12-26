#pragma once
// Map colors from the game itself, like Xaero's World Map on Java: the average of
// each block's top texture (from other mods through Harness, else the game's resource packs) times the biome's
// grass / foliage / water color. Biome names for the cursor readout.
//
// Lookups happen on the client thread (they need the block and biome registries);
// the render thread only reads the results.

#include "atlas/Colors.h"
#include "atlas/PackFiles.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace atlas::client {

struct BiomeInfo {
    std::string   name; // e.g. "lukewarm_ocean"
    std::uint32_t grass   = 0x91BD59;
    std::uint32_t foliage = 0x77AB2F;
    std::uint32_t water   = 0x3F76E4;
};

class GameColors final : public color::ColorProvider {
public:
    static GameColors& instance();

    // ColorProvider (any thread).
    color::BlockColor block(std::string_view name) const override;
    std::uint32_t     tint(color::Tint tint, std::uint16_t biome) const override;

    // Render thread: are all these names resolved? Unresolved ones are queued.
    bool ready(std::vector<std::string> const& names);
    [[nodiscard]] std::string biomeName(std::uint16_t id) const; // localized when known
    [[nodiscard]] std::uint32_t epoch() const { return mEpoch.load(); }

    // Client thread: resolve queued names (time-boxed) and read biomes once per world.
    void tick();
    void onWorldLeft();

private:
    std::optional<color::BlockColor> resolve(std::string const& name);
    void                             loadBiomes();

    mutable std::mutex                                 mMutex;
    std::unordered_map<std::string, color::BlockColor> mBlocks;
    std::set<std::string>                              mQueue;
    std::vector<std::optional<BiomeInfo>>              mBiomes;
    bool                                               mBiomesLoaded = false;
    PackFiles                                          mPacks;
    bool                                               mPacksReady = false;
    bool                                               mRecolor    = false; // all known blocks are being resolved again
    std::atomic<std::uint32_t>                         mEpoch{0};
};

} // namespace atlas::client
