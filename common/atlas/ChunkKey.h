#pragma once
// Bedrock LevelDB chunk keys: [x i32][z i32]([dim i32] if dim != 0)[tag u8]([subchunk y i8]).

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace atlas {

enum class ChunkTag : std::uint8_t {
    Data3D       = 0x2B, // 43: heightmap + 3D biomes
    Version      = 0x2C, // 44: chunk format version (present for every saved chunk)
    SubChunk     = 0x2F, // 47
    LegacyVersion = 0x76, // 'v'
};

struct ChunkKey {
    std::int32_t  x   = 0;
    std::int32_t  z   = 0;
    std::int32_t  dim = 0;
    ChunkTag      tag = ChunkTag::Version;
    std::int8_t   subY = 0; // only for SubChunk

    [[nodiscard]] std::string encode() const {
        std::string k;
        k.reserve(14);
        auto put = [&](auto v) {
            char b[sizeof(v)];
            std::memcpy(b, &v, sizeof(v));
            k.append(b, sizeof(v));
        };
        put(x);
        put(z);
        if (dim != 0) put(dim);
        k.push_back(static_cast<char>(tag));
        if (tag == ChunkTag::SubChunk) k.push_back(static_cast<char>(subY));
        return k;
    }

    // Parses a key; returns nullopt for non-chunk keys (players, villages, ...).
    static std::optional<ChunkKey> decode(std::string_view k) {
        auto rd = [&](std::size_t off) {
            std::int32_t v;
            std::memcpy(&v, k.data() + off, 4);
            return v;
        };
        ChunkKey out;
        std::size_t tagPos;
        switch (k.size()) {
        case 9:
        case 10: tagPos = 8; break;
        case 13:
        case 14: tagPos = 12; break;
        default: return std::nullopt;
        }
        out.x = rd(0);
        out.z = rd(4);
        if (tagPos == 12) {
            out.dim = rd(8);
            if (out.dim < 1 || out.dim > 2) return std::nullopt;
        }
        out.tag = static_cast<ChunkTag>(static_cast<std::uint8_t>(k[tagPos]));
        bool const hasY = k.size() == tagPos + 2;
        if (hasY != (out.tag == ChunkTag::SubChunk)) return std::nullopt;
        if (hasY) out.subY = static_cast<std::int8_t>(k[tagPos + 1]);
        // Coordinates beyond the world border are not chunk keys (avoids misreading text keys).
        if (out.x < -1875000 || out.x > 1875000 || out.z < -1875000 || out.z > 1875000) return std::nullopt;
        return out;
    }
};

struct DimensionInfo {
    int minY;
    int maxY; // exclusive
    [[nodiscard]] int minSubChunk() const { return minY >> 4; }
    [[nodiscard]] int subChunkCount() const { return (maxY - minY) >> 4; }
};

inline DimensionInfo dimensionInfo(int dim) {
    switch (dim) {
    case 1: return {0, 128};   // Nether
    case 2: return {0, 256};   // End
    default: return {-64, 320}; // Overworld
    }
}

} // namespace atlas
