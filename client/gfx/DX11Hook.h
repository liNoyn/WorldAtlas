#pragma once
// DXGI Present hook that draws the WorldAtlas ImGui overlay on top of the game
// (D3D11, or D3D12 through D3D11On12). Adapted from CoralMap's DX11Hook
// (CoralFans-Dev/CoralMap, CC0 1.0).

#include <windows.h>

#define D3D12_FEATURE_DATA_D3D12_OPTIONS D3D12_FEATURE_DATA_D3D12_OPTIONS_LEGACY
#define D3D12_FEATURE_DATA_ARCHITECTURE  D3D12_FEATURE_DATA_ARCHITECTURE_LEGACY
#define D3D12_RAYTRACING_GEOMETRY_DESC   D3D12_RAYTRACING_GEOMETRY_DESC_LEGACY
#include <d3d11.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#undef D3D12_FEATURE_DATA_D3D12_OPTIONS
#undef D3D12_FEATURE_DATA_ARCHITECTURE
#undef D3D12_RAYTRACING_GEOMETRY_DESC

#include <functional>

struct ImFont;

namespace atlas::client::gfx {

// `frame` is called on the render thread between ImGui::NewFrame and Render.
// `wantsInput` decides whether window messages go to ImGui instead of the game.
bool init(std::function<void()> frame, std::function<bool()> wantsInput);
void shutdown();

ID3D11Device* device();
HWND          window();
// The font of the Minecraft-style screens for text of `size` screen pixels (null before the first frame).
ImFont* uiFont(float size);
// The look the fonts are for: Java's pixel letters with `guiScale` screen pixels per GUI pixel, or
// the Ore UI ones (where the scale does not matter). Used from the next frame.
void setUiStyle(bool java, int guiScale);
// Milliseconds (steady clock) since the window last delivered a mouse button / key
// message; input that also arrives through LeviLamina's events is used only when
// the window did not deliver it (no double clicks).
long long msSinceWin32Mouse();
long long msSinceWin32Key();

} // namespace atlas::client::gfx
