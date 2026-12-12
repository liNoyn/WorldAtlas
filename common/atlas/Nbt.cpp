#include "atlas/Nbt.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace atlas::nbt {

namespace {

constexpr int kMaxDepth = 32;

std::string readString(ByteReader& r) { return r.str16(32767); }

std::int32_t readLength(ByteReader& r, std::size_t elementSize) {
    auto n = r.i32();
    if (n < 0) throw FormatError("negative NBT length");
    if (elementSize && static_cast<std::size_t>(n) > r.remaining() / elementSize) throw FormatError("NBT length overflow");
    return n;
}

// States whose value changes how a block looks from above on a map. Everything
// else (facing, open bits, ...) would only bloat the palette.
constexpr std::array<std::string_view, 5> kMapStates{
    "color", "wood_type", "stone_type", "sand_type", "dirt_type"};

bool interesting(std::string_view key) {
    return std::find(kMapStates.begin(), kMapStates.end(), key) != kMapStates.end();
}

std::string scalarToString(ByteReader& r, Tag t) {
    switch (t) {
    case Tag::Byte: return std::to_string(static_cast<int>(r.i8()));
    case Tag::Short: return std::to_string(r.i16());
    case Tag::Int: return std::to_string(r.i32());
    case Tag::String: return readString(r);
    default: skipPayload(r, t, 1); return {};
    }
}

void readStates(ByteReader& r, PaletteEntry& out) {
    std::vector<std::pair<std::string, std::string>> kv;
    for (;;) {
        auto t = static_cast<Tag>(r.u8());
        if (t == Tag::End) break;
        auto key = readString(r);
        if (interesting(key)) {
            auto v = scalarToString(r, t);
            if (!v.empty()) kv.emplace_back(std::move(key), std::move(v));
        } else {
            skipPayload(r, t, 2);
        }
    }
    std::sort(kv.begin(), kv.end());
    for (auto& [k, v] : kv) {
        if (!out.stateKey.empty()) out.stateKey += ',';
        out.stateKey += k;
        out.stateKey += '=';
        out.stateKey += v;
    }
}

} // namespace

void skipPayload(ByteReader& r, Tag type, int depth) {
    if (depth > kMaxDepth) throw FormatError("NBT nesting too deep");
    switch (type) {
    case Tag::End: return;
    case Tag::Byte: r.skip(1); return;
    case Tag::Short: r.skip(2); return;
    case Tag::Int:
    case Tag::Float: r.skip(4); return;
    case Tag::Long:
    case Tag::Double: r.skip(8); return;
    case Tag::ByteArray: r.skip(static_cast<std::size_t>(readLength(r, 1))); return;
    case Tag::IntArray: r.skip(static_cast<std::size_t>(readLength(r, 4)) * 4); return;
    case Tag::LongArray: r.skip(static_cast<std::size_t>(readLength(r, 8)) * 8); return;
    case Tag::String: r.skip(r.u16()); return;
    case Tag::List: {
        auto elem = static_cast<Tag>(r.u8());
        auto n    = readLength(r, 0);
        for (std::int32_t i = 0; i < n; ++i) skipPayload(r, elem, depth + 1);
        return;
    }
    case Tag::Compound:
        for (;;) {
            auto t = static_cast<Tag>(r.u8());
            if (t == Tag::End) return;
            r.skip(r.u16());
            skipPayload(r, t, depth + 1);
        }
    default: throw FormatError("unknown NBT tag");
    }
}

PaletteEntry readBlockPaletteEntry(ByteReader& r) {
    auto rootType = static_cast<Tag>(r.u8());
    if (rootType != Tag::Compound) throw FormatError("palette entry is not a compound");
    r.skip(r.u16()); // root name
    PaletteEntry out;
    for (;;) {
        auto t = static_cast<Tag>(r.u8());
        if (t == Tag::End) break;
        auto key = readString(r);
        if (key == "name" && t == Tag::String) {
            out.name = readString(r);
        } else if (key == "states" && t == Tag::Compound) {
            readStates(r, out);
        } else {
            skipPayload(r, t, 1);
        }
    }
    if (out.name.empty()) throw FormatError("palette entry without name");
    return out;
}

} // namespace atlas::nbt
