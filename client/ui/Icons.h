#pragma once
// Line icons for the world map's buttons, drawn with ImGui primitives
// (WorldAtlas' own drawings; placed where Xaero's World Map has its buttons).

#include <imgui.h>

namespace atlas::client::icon {

enum class Kind { Gear, ZoomIn, ZoomOut, Export, Controls, Grid, Camera, Players, Waypoints, Dimension, Cave, Menu, Goto }; // Goto: line icon only

void draw(ImDrawList* dl, Kind kind, ImVec2 center, float size, ImU32 color);
// The compass rose in the top right corner.
void compass(ImDrawList* dl, ImVec2 center, float size, ImU32 color);
// Text with a 1-pixel black shadow, as Minecraft draws it.
void shadowText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, char const* text);

} // namespace atlas::client::icon
