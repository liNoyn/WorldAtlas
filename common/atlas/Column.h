#pragma once
// One map pixel (a block column) and the column scan shared by the disk scanner
// (LevelDB bytes) and the live scanner (BlockSource on the server thread).

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace atlas {

inline constexpr std::uint16_t kNoBiome = 0xFFFF;

struct ColumnSample {
    std::uint16_t block      = 0;   // palette index, 0 = not recorded
    std::int16_t  height     = 0;   // Y of the top visible block
    std::uint16_t biome      = kNoBiome;
    std::uint8_t  waterDepth = 0;   // 0 = no water above the floor
    std::uint16_t floor      = 0;   // block under the water

    friend bool operator==(ColumnSample const&, ColumnSample const&) = default;
};

// Block names (with an optional "[k=v,...]" suffix) interned per region.
// Index 0 is reserved for "not recorded".
class BlockPalette {
public:
    BlockPalette() { mNames.emplace_back(); }

    std::uint16_t intern(std::string_view name, std::string_view states = {}) {
        std::string key(name);
        if (!states.empty()) {
            key += '[';
            key += states;
            key += ']';
        }
        if (auto it = mIndex.find(key); it != mIndex.end()) return it->second;
        if (mNames.size() >= 0xFFFF) return 0;
        auto id = static_cast<std::uint16_t>(mNames.size());
        mIndex.emplace(key, id);
        mNames.push_back(std::move(key));
        return id;
    }
    [[nodiscard]] std::vector<std::string> const& names() const { return mNames; }
    void assign(std::vector<std::string> names) {
        mNames = std::move(names);
        if (mNames.empty()) mNames.emplace_back();
        mIndex.clear();
        for (std::size_t i = 1; i < mNames.size(); ++i) mIndex.emplace(mNames[i], static_cast<std::uint16_t>(i));
    }

private:
    std::vector<std::string>                       mNames;
    std::unordered_map<std::string, std::uint16_t> mIndex;
};

enum class BlockClass : std::uint8_t { Invisible, Water, Solid };

// Air-like blocks are skipped, water is see-through, everything else (glass,
// leaves, lava ...) is the map surface.
inline BlockClass classifyBlock(std::string_view name) {
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    if (name == "air" || name == "structure_void" || name == "barrier" || name.starts_with("light_block")
        || name == "cave_air" || name == "void_air" || name == "client_request_placeholder_block")
        return BlockClass::Invisible;
    if (name == "water" || name == "flowing_water") return BlockClass::Water;
    return BlockClass::Solid;
}

// What a column scan needs to know about one block position.
struct BlockView {
    std::string_view name;
    std::string_view states;      // compact map-relevant states, may be empty
    bool             waterlogged; // layer 1 holds water
};

// Scans one column top-down. `at(y)` returns the BlockView at that height.
// `biomeAt(y)` returns the numeric biome id. Heights are [minY, topY].
// With `skipCeiling` (cave view, the Nether) the solid blocks at the top are
// passed first, so the map shows the floor under the roof.
template <class BlockAt, class BiomeAt>
ColumnSample scanColumn(int topY, int minY, BlockPalette& palette, BlockAt&& at, BiomeAt&& biomeAt, bool skipCeiling = false) {
    ColumnSample out;
    int          y = topY;
    if (skipCeiling) {
        while (y >= minY && classifyBlock(at(y).name) == BlockClass::Solid) --y;
    }
    for (; y >= minY; --y) {
        BlockView b = at(y);
        auto      c = classifyBlock(b.name);
        if (c == BlockClass::Invisible && !b.waterlogged) continue;
        if (c == BlockClass::Water || b.waterlogged) {
            // Water surface: count depth down to the first block that is neither water nor waterlogged.
            out.height     = static_cast<std::int16_t>(y);
            out.block      = palette.intern("minecraft:water");
            out.biome      = biomeAt(y);
            int depth      = 0;
            int fy         = y;
            for (; fy >= minY; --fy) {
                BlockView f  = at(fy);
                auto      fc = classifyBlock(f.name);
                if (fc == BlockClass::Water || f.waterlogged || fc == BlockClass::Invisible) {
                    ++depth;
                    continue;
                }
                out.floor = palette.intern(f.name, f.states);
                break;
            }
            out.waterDepth = static_cast<std::uint8_t>(depth > 255 ? 255 : (depth < 1 ? 1 : depth));
            return out;
        }
        out.height = static_cast<std::int16_t>(y);
        out.block  = palette.intern(b.name, b.states);
        out.biome  = biomeAt(y);
        return out;
    }
    // Empty column (End void, unfinished chunk): record it as known-empty air.
    out.height = static_cast<std::int16_t>(minY);
    out.block  = palette.intern("minecraft:air");
    return out;
}

} // namespace atlas
