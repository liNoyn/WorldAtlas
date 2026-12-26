#pragma once
// Minecraft-style widgets for the WorldAtlas screens, in the look of Java Edition's: buttons, text fields, option
// buttons that cycle through values, sliders, dropdown / right-click menus and
// tooltips, all measured in GUI pixels like Minecraft's own screens. Own drawings
// in the look of the vanilla game, used to lay the screens out the way Xaero's
// World Map does (nothing of Xaero's code or textures).

#include "ui/Icons.h"

#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace atlas::client::mc {

// Size of one GUI pixel on screen. `setting` 0 picks it from the screen size: Java's automatic
// GUI size when `full`, a step less on large screens otherwise (the map keeps more room).
void  beginFrame(int setting, bool full = false);
float u();
// The UI font for a text size (0: the UI one) and that size (one Minecraft text line is 9 GUI pixels).
ImFont* font(float size = 0);
float   fontSize();
ImVec2  textSize(char const* text, float size = 0);
// The text size (`size`, or the UI one) made smaller, down to 70 %, until `text` fits in `width`.
float fitSize(char const* text, float width, float size = 0);
// Text with Minecraft's drop shadow; `centred` centres it on pos.x.
void text(ImDrawList* dl, ImVec2 pos, ImU32 color, char const* text, bool centred = false, float size = 0);

// Smaller text on the minimap and the map's markings.
float  hudSize();
ImVec2 hudTextSize(char const* text);
void   hudText(ImDrawList* dl, ImVec2 pos, ImU32 color, char const* text);

// A full-screen window for a screen; widgets go between begin and end.
bool beginScreen(char const* id, bool dim = true);
void endScreen();
// The screen title, centred, 15 GUI pixels from the top (as in Minecraft).
void title(char const* text);
// The line above the buttons at the bottom of a screen, at `y`.
void footer(float y);

// All positions are screen pixels (top-left); sizes too.
bool button(char const* id, char const* label, ImVec2 pos, ImVec2 size, bool enabled = true, char const* tip = nullptr);
// A square map button with one of WorldAtlas' pixel icons (yellow while `active`).
bool iconButton(char const* id, icon::Kind kind, ImVec2 pos, float size, char const* tip, bool enabled = true, bool active = false);
// "Label: value" option button. Left click: next value, right click: previous.
bool cycle(char const* id, char const* label, int& value, std::span<char const* const> names, ImVec2 pos, ImVec2 size, char const* tip = nullptr);
bool toggle(char const* id, char const* label, bool& value, ImVec2 pos, ImVec2 size, char const* tip = nullptr);
// "Label: value" slider; `format` is printf-style for the value.
bool slider(char const* id, char const* label, float& value, float lo, float hi, char const* format, ImVec2 pos, ImVec2 size,
            bool logarithmic = false, char const* tip = nullptr);
bool sliderInt(char const* id, char const* label, int& value, int lo, int hi, char const* format, ImVec2 pos, ImVec2 size,
               char const* tip = nullptr);
// A black text field. Returns true when Enter was pressed in it.
bool textField(char const* id, char* buffer, std::size_t size, ImVec2 pos, ImVec2 dims, char const* hint = nullptr, bool focus = false,
               int flags = 0);
bool intField(char const* id, int& value, ImVec2 pos, ImVec2 dims);
// A grey label above a field.
void label(char const* text, ImVec2 pos);

// Minecraft's tooltip box, at the mouse.
void tooltip(char const* text);
// A scrolling area (wheel / scrollbar). Lay rows out from listOrigin(), then
// endList with the height they took.
bool   beginList(char const* id, ImVec2 pos, ImVec2 size);
ImVec2 listOrigin();
void   endList(float contentHeight);

// A coloured square that can be picked (waypoint colours).
bool swatch(char const* id, std::uint32_t rgb, ImVec2 pos, float size, bool selected);

// A black box of 12 GUI pixels that opens a list below it. True while it is open: then its
// menuItem()s and endMenu() follow.
bool dropDown(char const* id, char const* value, ImVec2 pos, float width);

// A dropdown / right-click menu: rows of text under a coloured title row.
void openMenu(char const* id);
bool beginMenu(char const* id, char const* title, std::uint32_t titleRgb = 0x2B4A7A);
bool menuItem(char const* label, bool enabled = true, bool keepOpen = false);
void menuSeparator();
void endMenu();

} // namespace atlas::client::mc
