#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace atlas::client {

void sendFrameToServer(std::vector<std::uint8_t> frame);
bool installClientHooks();

// Where the camera is this frame (first person): the local player's eyes, moved
// between the last two ticks, and where it looks. For drawing waypoints in the world.
struct CameraPose {
    bool   valid = false;
    int    dim   = 0;
    double x = 0, y = 0, z = 0;
    float  pitch = 0, yaw = 0; // degrees, Minecraft's (yaw 0 = south)
    float  fov   = 0;          // vertical degrees the game draws with now (0: not known)
    // The render camera's own axes, when they could be read (else use pitch/yaw).
    bool  hasAxes = false;
    float fwd[3]{}, right[3]{}, up[3]{};
};
CameraPose cameraPose();
void uninstallClientHooks();

} // namespace atlas::client
