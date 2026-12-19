#pragma once
// WorldAtlas' own 16x16 pixel-art icons (drawn for this mod), rendered from one
// small texture at whole-number scales with a Minecraft-style drop shadow.

#include "ui/Icons.h"

#include <imgui.h>

namespace atlas::client::pixel {

// Draws an icon centred on `c`; `px` is the size of one icon pixel on screen.
void draw(ImDrawList* dl, icon::Kind kind, ImVec2 c, float px, ImU32 color);
// The compass. style: 0 needle in a ring, 1 arrow with N, 2 diagonal cross.
// `px` scales it (about 40 px per unit across).
void compass(ImDrawList* dl, ImVec2 c, float px, int style = 0);
// Releases the texture (before the device goes away).
void release();

} // namespace atlas::client::pixel
