#include "ui/Waypoints.h"

#include "atlas/Strings.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

#include <nlohmann/json.hpp>

namespace atlas::client {

void Waypoints::load(std::filesystem::path file) {
    mFile = std::move(file);
    mItems.clear();
    std::ifstream in(mFile);
    if (!in) return;
    try {
        auto j = nlohmann::json::parse(in);
        for (auto const& e : j.at("waypoints")) {
            Waypoint w;
            w.name    = e.value("name", std::string("?"));
            w.x       = e.value("x", 0);
            w.y       = e.value("y", 64);
            w.z       = e.value("z", 0);
            w.dim     = e.value("dim", 0);
            w.color   = e.value("color", 0xFF3030u) & 0xFFFFFFu;
            w.visible = e.value("visible", true);
            w.initials = e.value("initials", std::string());
            w.death    = e.value("death", false);
            w.temporary = e.value("temporary", false);
            mItems.push_back(std::move(w));
        }
    } catch (...) {
        mItems.clear();
    }
}

void Waypoints::save() const {
    if (mFile.empty()) return;
    nlohmann::json arr = nlohmann::json::array();
    for (auto const& w : mItems)
        arr.push_back({{"name", w.name}, {"x", w.x}, {"y", w.y}, {"z", w.z}, {"dim", w.dim}, {"color", w.color}, {"visible", w.visible},
                       {"initials", w.initials}, {"death", w.death}, {"temporary", w.temporary}});
    std::error_code ec;
    std::filesystem::create_directories(mFile.parent_path(), ec);
    auto tmp = mFile;
    tmp += ".tmp";
    {
        std::ofstream out(tmp);
        if (!out) return;
        out << nlohmann::json{{"version", 1}, {"waypoints", arr}}.dump(2);
    }
    std::filesystem::rename(tmp, mFile, ec);
}

void Waypoints::unload() {
    mFile.clear();
    mItems.clear();
}

void Waypoints::add(Waypoint w) {
    mItems.push_back(std::move(w));
    save();
}

void Waypoints::remove(std::size_t index) {
    if (index >= mItems.size()) return;
    mItems.erase(mItems.begin() + static_cast<std::ptrdiff_t>(index));
    save();
}

std::string waypointInitials(std::string const& name, std::string const& initials) {
    std::string const& src = initials.empty() ? name : initials;
    if (src.empty()) return "?";
    if (!initials.empty()) return initials.substr(0, std::min<std::size_t>(initials.size(), 6));
    // first UTF-8 character of the name, ASCII upper-cased
    auto c   = static_cast<unsigned char>(src[0]);
    int  len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    std::string out = src.substr(0, std::min<std::size_t>(src.size(), static_cast<std::size_t>(len)));
    if (len == 1 && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 32);
    return out;
}

std::string Waypoints::nextName() const {
    char name[64];
    std::snprintf(name, sizeof(name), tr(Str::NewWaypointName), mItems.size() + 1);
    return name;
}

} // namespace atlas::client
