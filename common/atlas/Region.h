#pragma once
// A map region: 256x256 columns (16x16 chunks) with its own block palette,
// stored and transferred as a WAR1 blob (see docs/DESIGN.md 2.2).

#include "atlas/Column.h"
#include "atlas/SubChunk.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <span>
#include <vector>

namespace atlas {

inline constexpr int kRegionChunks  = 16;
inline constexpr int kRegionBlocks  = 256;
inline constexpr int kRegionColumns = kRegionBlocks * kRegionBlocks;

constexpr int floorDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
constexpr int floorMod(int a, int b) { return a - floorDiv(a, b) * b; }

struct RegionPos {
    int dim = 0;
    int x   = 0;
    int z   = 0;
    friend bool operator==(RegionPos const&, RegionPos const&) = default;
    friend auto operator<=>(RegionPos const&, RegionPos const&) = default;
    static RegionPos ofChunk(int dim, int cx, int cz) { return {dim, floorDiv(cx, kRegionChunks), floorDiv(cz, kRegionChunks)}; }
    static RegionPos ofBlock(int dim, int bx, int bz) { return {dim, floorDiv(bx, kRegionBlocks), floorDiv(bz, kRegionBlocks)}; }
};

struct RegionPosHash {
    std::size_t operator()(RegionPos const& p) const noexcept {
        auto h = static_cast<std::uint64_t>(static_cast<std::uint32_t>(p.x)) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(p.z)) + 0x7F4A7C15ull + (h << 6) + (h >> 2);
        return static_cast<std::size_t>(h ^ static_cast<std::uint64_t>(p.dim) << 61);
    }
};

class Region {
public:
    explicit Region(RegionPos pos = {}) : mPos(pos), mColumns(kRegionColumns) {}

    [[nodiscard]] RegionPos const&     pos() const { return mPos; }
    [[nodiscard]] std::uint32_t        revision() const { return mRevision; }
    void                               setRevision(std::uint32_t r) { mRevision = r; }
    [[nodiscard]] BlockPalette&        palette() { return mPalette; }
    [[nodiscard]] BlockPalette const&  palette() const { return mPalette; }

    [[nodiscard]] ColumnSample const& column(int lx, int lz) const { return mColumns[static_cast<std::size_t>(lz * kRegionBlocks + lx)]; }
    [[nodiscard]] bool hasChunk(int lcx, int lcz) const { return mChunkMask.test(static_cast<std::size_t>(lcz * 16 + lcx)); }
    [[nodiscard]] std::uint64_t chunkTime(int lcx, int lcz) const { return mChunkTime[static_cast<std::size_t>(lcz * 16 + lcx)]; }
    [[nodiscard]] bool empty() const { return mChunkMask.none(); }

    // Copies a scanned chunk in. `chunkPalette` is the palette the columns were
    // interned with; indices are remapped into this region's palette.
    // Returns true when anything changed (and bumps the revision).
    bool putChunk(int lcx, int lcz, ChunkColumns const& cols, BlockPalette const& chunkPalette, std::uint64_t timeMs);

    [[nodiscard]] std::vector<std::uint8_t> encode() const;
    // Throws FormatError.
    static Region decode(std::span<std::uint8_t const> blob);
    // Reads only the header (position + revision) without inflating the body.
    static bool peekHeader(std::span<std::uint8_t const> blob, RegionPos& pos, std::uint32_t& revision);

private:
    RegionPos                    mPos;
    std::uint32_t                mRevision = 0;
    BlockPalette                 mPalette;
    std::bitset<256>             mChunkMask;
    std::array<std::uint64_t, 256> mChunkTime{};
    std::vector<ColumnSample>    mColumns;
};

} // namespace atlas
