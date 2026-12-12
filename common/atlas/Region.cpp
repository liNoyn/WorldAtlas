#include "atlas/Region.h"

#include "atlas/Bytes.h"

#include <zlib.h>

namespace atlas {

namespace {
constexpr char          kMagic[4]   = {'W', 'A', 'R', '1'};
constexpr std::uint16_t kVersion    = 1;
constexpr std::size_t   kHeaderSize = 4 + 2 + 1 + 4 + 4 + 4 + 4 + 4;
constexpr std::size_t   kMaxRaw     = 16u << 20;
} // namespace

bool Region::putChunk(int lcx, int lcz, ChunkColumns const& cols, BlockPalette const& chunkPalette, std::uint64_t timeMs) {
    auto const& names = chunkPalette.names();
    std::vector<std::uint16_t> remap(names.size(), 0);
    auto map = [&](std::uint16_t id) -> std::uint16_t {
        if (id == 0 || id >= names.size()) return 0;
        if (!remap[id]) remap[id] = mPalette.intern(names[id]);
        return remap[id];
    };
    bool changed = !hasChunk(lcx, lcz);
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            ColumnSample c = cols.columns[static_cast<std::size_t>(z * 16 + x)];
            c.block        = map(c.block);
            c.floor        = map(c.floor);
            auto& dst      = mColumns[static_cast<std::size_t>((lcz * 16 + z) * kRegionBlocks + lcx * 16 + x)];
            if (!(dst == c)) {
                dst     = c;
                changed = true;
            }
        }
    }
    auto i = static_cast<std::size_t>(lcz * 16 + lcx);
    mChunkMask.set(i);
    mChunkTime[i] = timeMs;
    if (changed) ++mRevision;
    return changed;
}

std::vector<std::uint8_t> Region::encode() const {
    ByteWriter body;
    for (int w = 0; w < 8; ++w) {
        std::uint32_t bits = 0;
        for (int b = 0; b < 32; ++b)
            if (mChunkMask.test(static_cast<std::size_t>(w * 32 + b))) bits |= 1u << b;
        body.u32(bits);
    }
    for (auto t : mChunkTime) body.u64(t);
    auto const& names = mPalette.names();
    body.u16(static_cast<std::uint16_t>(names.size()));
    for (auto const& n : names) body.str16(n);
    for (auto const& c : mColumns) {
        body.u16(c.block);
        body.i16(c.height);
        body.u16(c.biome);
        body.u8(c.waterDepth);
        body.u16(c.floor);
    }

    auto const& raw   = body.data();
    uLongf      bound = compressBound(static_cast<uLong>(raw.size()));
    std::vector<std::uint8_t> packed(bound);
    if (compress2(packed.data(), &bound, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK)
        throw FormatError("zlib compress failed");
    packed.resize(bound);

    ByteWriter out;
    out.bytes(kMagic, 4);
    out.u16(kVersion);
    out.u8(static_cast<std::uint8_t>(mPos.dim));
    out.i32(mPos.x);
    out.i32(mPos.z);
    out.u32(mRevision);
    out.u32(static_cast<std::uint32_t>(raw.size()));
    out.u32(static_cast<std::uint32_t>(packed.size()));
    out.bytes(packed);
    return out.take();
}

bool Region::peekHeader(std::span<std::uint8_t const> blob, RegionPos& pos, std::uint32_t& revision) {
    if (blob.size() < kHeaderSize) return false;
    ByteReader r(blob);
    auto       m = r.bytes(4);
    if (std::memcmp(m.data(), kMagic, 4) != 0) return false;
    if (r.u16() != kVersion) return false;
    pos.dim  = r.u8();
    pos.x    = r.i32();
    pos.z    = r.i32();
    revision = r.u32();
    return true;
}

Region Region::decode(std::span<std::uint8_t const> blob) {
    RegionPos     pos;
    std::uint32_t rev = 0;
    if (!peekHeader(blob, pos, rev)) throw FormatError("not a WAR1 region");
    ByteReader r(blob);
    r.skip(4 + 2 + 1 + 4 + 4 + 4);
    auto rawSize    = r.u32();
    auto storedSize = r.u32();
    if (rawSize > kMaxRaw || storedSize != r.remaining()) throw FormatError("bad region sizes");
    std::vector<std::uint8_t> raw(rawSize);
    uLongf                    got = rawSize;
    auto                      src = r.bytes(storedSize);
    if (uncompress(raw.data(), &got, src.data(), static_cast<uLong>(src.size())) != Z_OK || got != rawSize)
        throw FormatError("zlib inflate failed");

    Region     reg(pos);
    reg.mRevision = rev;
    ByteReader b(raw);
    for (int w = 0; w < 8; ++w) {
        auto bits = b.u32();
        for (int i = 0; i < 32; ++i)
            if (bits & (1u << i)) reg.mChunkMask.set(static_cast<std::size_t>(w * 32 + i));
    }
    for (auto& t : reg.mChunkTime) t = b.u64();
    auto                     count = b.u16();
    std::vector<std::string> names;
    names.reserve(count);
    for (int i = 0; i < count; ++i) names.push_back(b.str16());
    reg.mPalette.assign(std::move(names));
    auto const paletteSize = reg.mPalette.names().size();
    for (auto& c : reg.mColumns) {
        c.block      = b.u16();
        c.height     = b.i16();
        c.biome      = b.u16();
        c.waterDepth = b.u8();
        c.floor      = b.u16();
        if (c.block >= paletteSize) c.block = 0;
        if (c.floor >= paletteSize) c.floor = 0;
    }
    if (!b.atEnd()) throw FormatError("trailing region data");
    return reg;
}

} // namespace atlas
