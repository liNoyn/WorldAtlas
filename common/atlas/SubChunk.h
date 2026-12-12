#pragma once
// Decoders for the Bedrock on-disk chunk records the map reads:
// SubChunkPrefix (versions 1, 8, 9) and Data3D (3D biomes).

#include "atlas/Column.h"
#include "atlas/Nbt.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace atlas {

// One decoded block storage layer: 4096 palette indices in Bedrock order
// index = (x << 8) | (z << 4) | y.
struct BlockLayer {
    std::vector<nbt::PaletteEntry> palette;
    std::array<std::uint16_t, 4096> indices{};

    [[nodiscard]] nbt::PaletteEntry const& at(int x, int y, int z) const {
        return palette[indices[(x << 8) | (z << 4) | y]];
    }
};

struct DecodedSubChunk {
    std::int8_t               y = 0;
    std::vector<BlockLayer>   layers; // [0] blocks, [1] water logging (optional)
};

// Throws FormatError for malformed data. Returns nullopt for legacy numeric-id
// formats (pre-1.2.13 worlds) that the map does not support.
std::optional<DecodedSubChunk> decodeSubChunk(std::span<std::uint8_t const> data, std::int8_t keyY);

// 3D biomes from Data3D: one 16x16x16 id grid per subchunk, bottom up.
struct BiomeColumns {
    int                                              minSubChunk = 0;
    std::vector<std::shared_ptr<std::array<std::int32_t, 4096>>> sections; // may repeat ("same as below")

    [[nodiscard]] std::uint16_t at(int x, int y, int z) const;
};

BiomeColumns decodeData3D(std::span<std::uint8_t const> data, int minSubChunk);

// All records of one chunk as read from the database.
struct RawChunk {
    int                                          dim = 0;
    std::map<std::int8_t, std::vector<std::uint8_t>> subChunks; // key y -> bytes
    std::vector<std::uint8_t>                    data3d;         // may be empty
};

struct ChunkColumns {
    std::array<ColumnSample, 256> columns{}; // index z * 16 + x
};

// Scans a whole chunk. Malformed subchunks are treated as air; a chunk without
// any subchunk yields known-empty columns.
// `topOverride`: scan from this height down (cave layers) instead of the chunk's top.
ChunkColumns scanRawChunk(RawChunk const& chunk, BlockPalette& palette, bool skipCeiling, std::optional<int> topOverride = std::nullopt);

} // namespace atlas
