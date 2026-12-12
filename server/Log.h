#pragma once

#include <string>

#include "ll/api/mod/NativeMod.h"

namespace atlas::server {

inline void logInfo(std::string const& m) {
    if (auto mod = ll::mod::NativeMod::current()) mod->getLogger().info(m);
}
inline void logWarn(std::string const& m) {
    if (auto mod = ll::mod::NativeMod::current()) mod->getLogger().warn(m);
}
inline void logError(std::string const& m) {
    if (auto mod = ll::mod::NativeMod::current()) mod->getLogger().error(m);
}

} // namespace atlas::server
