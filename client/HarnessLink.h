#pragma once
// The optional connection to Harness (https://github.com/liNoyn/Harness), a hub
// through which mods find each other. The map takes its block colors from the block
// pictures other mods offer (contract "harness.block-textures.v1"), so it looks like
// the world when a mod replaces them, and shares its keys and settings.
// Without Harness nothing changes.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atlas::client::harness_link {

void connect();
void disconnect();
void tick(); // client thread: the labels follow the language

// Client thread. True once after the offered pictures changed.
bool picturesChanged();
// Client thread. The offered PNG for a texture path ("textures/blocks/stone"), if any.
std::optional<std::vector<std::uint8_t>> picture(std::string const& path);

} // namespace atlas::client::harness_link
