#pragma once
// Minimal little-endian (Bedrock disk) NBT reader. It only extracts what the map
// needs from a block palette entry; every other tag is skipped with bounds checks.

#include "atlas/Bytes.h"

#include <string>

namespace atlas::nbt {

enum class Tag : std::uint8_t {
    End = 0, Byte, Short, Int, Long, Float, Double, ByteArray, String, List, Compound, IntArray, LongArray
};

struct PaletteEntry {
    std::string name;     // e.g. "minecraft:grass_block"
    std::string stateKey; // compact "k=v,k=v" of selected states (may be empty)
};

// Reads one root compound (type byte, name, payload) from the reader and returns
// its "name" string and selected block states. Throws FormatError on malformed data.
PaletteEntry readBlockPaletteEntry(ByteReader& reader);

// Skips the payload of a tag of the given type. Depth-limited.
void skipPayload(ByteReader& reader, Tag type, int depth = 0);

} // namespace atlas::nbt
