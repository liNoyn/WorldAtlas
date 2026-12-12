#include "atlas/SubChunk.h"

#include "atlas/ChunkKey.h"

#include <algorithm>
#include "atlas/Nbt.h"

namespace atlas {

namespace {

// Reads the packed index array that follows a storage header byte. Returns the
// bits per value; when 0 the array is absent and every index is 0.
template <class Index>
int readPacked(ByteReader& r, std::uint8_t header, std::array<Index, 4096>& out) {
    int bits = header >> 1;
    if (bits == 0) {
        out.fill(0);
        return 0;
    }
    if (bits > 16) throw FormatError("bits per value too large");
    int const      perWord = 32 / bits;
    int const      words   = (4096 + perWord - 1) / perWord;
    std::uint32_t const mask = (bits == 32) ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    r.need(static_cast<std::size_t>(words) * 4);
    int i = 0;
    for (int w = 0; w < words; ++w) {
        std::uint32_t word = r.u32();
        for (int k = 0; k < perWord && i < 4096; ++k, ++i) {
            out[i] = static_cast<Index>((word >> (k * bits)) & mask);
        }
    }
    return bits;
}

BlockLayer readBlockLayer(ByteReader& r) {
    BlockLayer    layer;
    std::uint8_t  header = r.u8();
    if (header & 1) throw FormatError("runtime-id palette in a disk subchunk");
    int bits = readPacked(r, header, layer.indices);
    std::int32_t count = bits == 0 ? 1 : r.i32();
    if (count < 1 || count > 4096) throw FormatError("bad palette size");
    layer.palette.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i) layer.palette.push_back(nbt::readBlockPaletteEntry(r));
    for (auto idx : layer.indices)
        if (idx >= layer.palette.size()) throw FormatError("palette index out of range");
    return layer;
}

} // namespace

std::optional<DecodedSubChunk> decodeSubChunk(std::span<std::uint8_t const> data, std::int8_t keyY) {
    ByteReader r(data);
    auto       version = r.u8();
    DecodedSubChunk out;
    out.y = keyY;
    int layers;
    switch (version) {
    case 1: layers = 1; break;
    case 8: layers = r.u8(); break;
    case 9:
        layers = r.u8();
        out.y  = r.i8();
        break;
    default: return std::nullopt; // legacy formats
    }
    if (layers < 0 || layers > 8) throw FormatError("bad layer count");
    for (int i = 0; i < layers; ++i) out.layers.push_back(readBlockLayer(r));
    return out;
}

std::uint16_t BiomeColumns::at(int x, int y, int z) const {
    int s = (y >> 4) - minSubChunk;
    if (s < 0 || sections.empty()) return kNoBiome;
    if (s >= static_cast<int>(sections.size())) s = static_cast<int>(sections.size()) - 1;
    auto const& sec = sections[static_cast<std::size_t>(s)];
    if (!sec) return kNoBiome;
    auto id = (*sec)[(x << 8) | (z << 4) | (y & 15)];
    return (id < 0 || id >= 0xFFFF) ? kNoBiome : static_cast<std::uint16_t>(id);
}

BiomeColumns decodeData3D(std::span<std::uint8_t const> data, int minSubChunk) {
    BiomeColumns out;
    out.minSubChunk = minSubChunk;
    ByteReader r(data);
    r.skip(512); // heightmap (not needed; the column scan finds the surface itself)
    std::shared_ptr<std::array<std::int32_t, 4096>> previous;
    while (!r.atEnd() && out.sections.size() < 64) {
        std::uint8_t header = r.u8();
        if (header == 0xFF) { // same as the section below
            out.sections.push_back(previous);
            continue;
        }
        auto                               ids = std::make_shared<std::array<std::int32_t, 4096>>();
        std::array<std::uint16_t, 4096>    idx{};
        int                                bits  = readPacked(r, header, idx);
        std::int32_t                       count = bits == 0 ? 1 : r.i32();
        if (count < 1 || count > 4096) throw FormatError("bad biome palette size");
        std::vector<std::int32_t> palette(static_cast<std::size_t>(count));
        for (auto& v : palette) v = r.i32();
        for (int i = 0; i < 4096; ++i) {
            if (idx[i] >= palette.size()) throw FormatError("biome index out of range");
            (*ids)[i] = palette[idx[i]];
        }
        previous = ids;
        out.sections.push_back(std::move(ids));
    }
    return out;
}

ChunkColumns scanRawChunk(RawChunk const& chunk, BlockPalette& palette, bool skipCeiling, std::optional<int> topOverride) {
    auto const dimInfo = dimensionInfo(chunk.dim);
    std::map<int, DecodedSubChunk> subs;
    for (auto const& [y, bytes] : chunk.subChunks) {
        try {
            if (auto s = decodeSubChunk(bytes, y); s && !s->layers.empty()) subs.emplace(s->y, std::move(*s));
        } catch (FormatError const&) {
            // a damaged subchunk reads as air
        }
    }
    BiomeColumns biomes;
    if (!chunk.data3d.empty()) {
        try {
            biomes = decodeData3D(chunk.data3d, dimInfo.minSubChunk());
        } catch (FormatError const&) {
            biomes = {};
        }
    }

    int topY = dimInfo.minY;
    if (!subs.empty()) topY = std::min(dimInfo.maxY - 1, subs.rbegin()->first * 16 + 15);
    if (topOverride) topY = std::clamp(*topOverride, dimInfo.minY, dimInfo.maxY - 1);

    static nbt::PaletteEntry const kAir{"minecraft:air", {}};
    ChunkColumns out;
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            auto at = [&](int y) -> BlockView {
                auto it = subs.find(y >> 4);
                if (it == subs.end()) return {kAir.name, {}, false};
                auto const& layers = it->second.layers;
                auto const& e      = layers[0].at(x, y & 15, z);
                bool        logged = false;
                if (layers.size() > 1) {
                    auto c = classifyBlock(layers[1].at(x, y & 15, z).name);
                    logged = c == BlockClass::Water;
                }
                return {e.name, {}, logged}; // states are dropped: the live scan cannot see them cheaply
            };
            auto biomeAt = [&](int y) { return biomes.at(x, y, z); };
            out.columns[static_cast<std::size_t>(z * 16 + x)] =
                scanColumn(topY, dimInfo.minY, palette, at, biomeAt, skipCeiling);
        }
    }
    return out;
}

} // namespace atlas
