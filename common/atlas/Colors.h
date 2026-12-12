#pragma once
// Map colors: a built-in table of block top colors, biome tints, and the
// column -> pixel shading. Engine-free so the preview tool and tests share it.
// (The client may later replace base colors with its own texture averages.)

#include "atlas/Column.h"
#include "atlas/Region.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace atlas::color {

enum class Tint : std::uint8_t { None, Grass, Foliage, Water };

struct BlockColor {
    std::uint32_t rgb  = 0x808080; // 0xRRGGBB
    Tint          tint = Tint::None;
    bool          known = false;
};

// Base color of a block name (with or without "minecraft:" and "[states]").
BlockColor blockColor(std::string_view name);

std::uint32_t grassTint(std::uint16_t biome);
std::uint32_t foliageTint(std::uint16_t biome);
std::uint32_t waterTint(std::uint16_t biome);

// Where block and biome colors come from. The default uses the built-in tables;
// the client supplies colors averaged from the game's textures and biomes.
class ColorProvider {
public:
    virtual ~ColorProvider() = default;
    virtual BlockColor    block(std::string_view name) const;
    virtual std::uint32_t tint(Tint tint, std::uint16_t biome) const;
};

struct ShadeOptions {
    int   slopes       = 2;     // relief shading: 0 off, 1 2D (north neighbour), 2 3D (light from the north-west)
    float waterOpacity = 1.0f;  // 0..1 multiplier on the depth-based water alpha
    bool  depth        = false; // lower ground darker
    bool  biomeBlend   = true;  // average tints over the 3x3 columns around
};

// Colors one region into 256x256 RGBA8 pixels (R lowest byte, alpha 255; 0 for
// columns never recorded). `north` (the region above, may be null) shades the top row.
// `west` (the region to the left, may be null) shades the left column.
void shadeRegion(Region const& region, Region const* north, Region const* west, std::vector<std::uint32_t>& outRgba,
                 ShadeOptions const& opt = {}, ColorProvider const* colors = nullptr);

} // namespace atlas::color
