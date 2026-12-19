#pragma once
// The glyphs of the Java-style screens: the game's own pixel font (data/fonts/Mojangles.ttf,
// read from the player's installation) and, for the characters it does not have, the bitmap
// glyphs inside the Windows fonts MS Gothic and SimSun. Every font pixel becomes a whole
// number of screen pixels, so the text stays sharp.

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace atlas::client::gfx {

struct PixelGlyph {
    ImWchar                   ch = 0;
    int                       x = 0, y = 0, w = 0, h = 0; // screen pixels from the pen / the top of the line
    float                     advance = 0;
    std::vector<std::uint8_t> alpha; // w * h
};

// The TTF file, or empty when the game has none.
std::vector<unsigned char> readGameFont();

// The glyphs of `ranges` (ImGui's pairs, zero ended) with `scale` screen pixels per GUI pixel.
// A text line is 9 GUI pixels high. `chinese`: ideographs the Chinese way where both fonts have them.
std::vector<PixelGlyph> pixelGlyphs(std::vector<unsigned char> const& gameFont, int scale, ImWchar const* ranges, bool chinese);

} // namespace atlas::client::gfx
