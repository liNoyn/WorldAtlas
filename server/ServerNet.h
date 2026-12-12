#pragma once

#include <cstdint>
#include <vector>

class NetworkIdentifier;

namespace atlas::server {

void sendFrameToClient(NetworkIdentifier const& target, std::vector<std::uint8_t> frame);
bool installServerHooks();   // packet handler is static; this adds tick/disconnect/block listeners
void uninstallServerHooks();
bool registerCommands();

} // namespace atlas::server
