#include "Sharing.h"

#include "Log.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>

#include <nlohmann/json.hpp>

#include "ll/api/mod/ModManagerRegistry.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/utility/MCRESULT.h"
#include "mc/server/commands/CommandContext.h"
#include "mc/server/commands/CurrentCmdVersion.h"
#include "mc/server/commands/MinecraftCommands.h"
#include "mc/server/commands/PlayerCommandOrigin.h"
#include "mc/world/Minecraft.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"

namespace atlas::server {

namespace {

void writeJson(std::filesystem::path const& file, nlohmann::json const& j) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp);
        if (!out) return;
        out << j.dump(2);
    }
    std::filesystem::rename(tmp, file, ec);
}

std::optional<nlohmann::json> readJson(std::filesystem::path const& file) {
    std::ifstream in(file);
    if (!in) return std::nullopt;
    try {
        return nlohmann::json::parse(in);
    } catch (...) {
        return std::nullopt;
    }
}

// Runs a command as the player, like typing it in chat. Output goes to the player.
bool runAs(Player& player, std::string const& command) {
    auto mc = ll::service::getMinecraft();
    if (!mc || !mc->mCommands) return false;
    CommandContext ctx(command, std::make_unique<PlayerCommandOrigin>(player.getLevel(), player.getOrCreateUniqueID()),
                       static_cast<int>(CurrentCmdVersion::Latest));
    auto result = mc->mCommands->executeCommand(ctx, false);
    return result.mSuccess;
}

std::string quoted(std::string s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') continue;
        out += c;
    }
    return out + "\"";
}

} // namespace

// ---- shared waypoints ----

void SharedWaypointStore::load(std::filesystem::path file) {
    mFile = std::move(file);
    mItems.clear();
    auto j = readJson(mFile);
    if (!j) return;
    try {
        for (auto const& e : j->at("waypoints")) {
            proto::SharedWaypoint w;
            w.id       = e.value("id", 0u);
            w.owner    = e.value("owner", std::string());
            w.name     = e.value("name", std::string());
            w.initials = e.value("initials", std::string());
            w.dim      = static_cast<std::uint8_t>(e.value("dim", 0));
            w.x        = e.value("x", 0);
            w.y        = e.value("y", 64);
            w.z        = e.value("z", 0);
            w.color    = e.value("color", 0xFFFFFFu) & 0xFFFFFF;
            if (!w.id) continue;
            mNextId = std::max(mNextId, w.id + 1);
            mItems.push_back(std::move(w));
        }
    } catch (...) {
    }
}

void SharedWaypointStore::save() const {
    nlohmann::json arr = nlohmann::json::array();
    for (auto const& w : mItems)
        arr.push_back({{"id", w.id}, {"owner", w.owner}, {"name", w.name}, {"initials", w.initials}, {"dim", w.dim},
                       {"x", w.x}, {"y", w.y}, {"z", w.z}, {"color", w.color}});
    writeJson(mFile, {{"version", 1}, {"waypoints", arr}});
}

bool SharedWaypointStore::put(proto::SharedWaypoint wp, std::string const& who, bool isOp) {
    if (wp.name.empty() || wp.name.size() > 96 || wp.dim > 2 || mItems.size() >= 2000) return false;
    if (wp.id == 0) {
        wp.id    = mNextId++;
        wp.owner = who;
        mItems.push_back(std::move(wp));
        save();
        return true;
    }
    auto it = std::find_if(mItems.begin(), mItems.end(), [&](auto const& w) { return w.id == wp.id; });
    if (it == mItems.end() || (it->owner != who && !isOp)) return false;
    wp.owner = it->owner;
    *it      = std::move(wp);
    save();
    return true;
}

bool SharedWaypointStore::remove(std::uint32_t id, std::string const& who, bool isOp) {
    auto it = std::find_if(mItems.begin(), mItems.end(), [&](auto const& w) { return w.id == id; });
    if (it == mItems.end() || (it->owner != who && !isOp)) return false;
    mItems.erase(it);
    save();
    return true;
}

// ---- Beous replay areas ----

void ReplayAreas::load(std::filesystem::path file) {
    mFile = std::move(file);
    mItems.clear();
    mCams.clear();
    auto j = readJson(mFile);
    if (!j) return;
    try {
        for (auto const& e : j->at("areas")) {
            proto::ReplayArea a;
            a.name  = e.value("name", std::string());
            a.title = e.value("title", std::string());
            a.owner = e.value("owner", std::string());
            a.dim   = static_cast<std::uint8_t>(e.value("dim", 0));
            a.x1    = e.value("x1", 0);
            a.z1    = e.value("z1", 0);
            a.x2    = e.value("x2", 0);
            a.z2    = e.value("z2", 0);
            if (!proto::validReplayName(a.name)) continue;
            if (auto c = e.find("cam"); c != e.end() && c->is_object()) {
                proto::ReplayCam cam;
                cam.name   = a.name;
                cam.x      = c->value("x", 0.f);
                cam.y      = c->value("y", 0.f);
                cam.z      = c->value("z", 0.f);
                cam.radius = static_cast<std::uint8_t>(std::clamp(c->value("radius", 8), 2, 64));
                mCams.push_back(cam);
            }
            mItems.push_back(std::move(a));
        }
    } catch (...) {
    }
}

void ReplayAreas::save() const {
    nlohmann::json arr = nlohmann::json::array();
    for (auto const& a : mItems) {
        nlohmann::json e{{"name", a.name}, {"title", a.title}, {"owner", a.owner}, {"dim", a.dim}, {"x1", a.x1}, {"z1", a.z1},
                         {"x2", a.x2}, {"z2", a.z2}};
        for (auto const& c : mCams)
            if (c.name == a.name) e["cam"] = {{"x", c.x}, {"y", c.y}, {"z", c.z}, {"radius", c.radius}};
        arr.push_back(std::move(e));
    }
    writeJson(mFile, {{"version", 1}, {"areas", arr}});
}

bool ReplayAreas::beousInstalled() { return ll::mod::ModManagerRegistry::getInstance().hasMod("Beous"); }

std::optional<NoticeText> ReplayAreas::start(Player& player, proto::ReplayArea area) {
    if (!beousInstalled()) return NoticeText{Str::NoticeNoBeous, {}};
    if (!proto::validReplayName(area.name)) return NoticeText{Str::NoticeBadName, {}};
    if (std::any_of(mItems.begin(), mItems.end(), [&](auto const& a) { return a.name == area.name; }))
        return NoticeText{Str::NoticeSameName, area.name};
    if (static_cast<int>(player.getDimensionId()) != area.dim) return NoticeText{Str::NoticeWrongDim, {}};
    auto lo = [](int a, int b) { return std::min(a, b); };
    auto hi = [](int a, int b) { return std::max(a, b); };
    int  x1 = lo(area.x1, area.x2), x2 = hi(area.x1, area.x2), z1 = lo(area.z1, area.z2), z2 = hi(area.z1, area.z2);
    if (x2 - x1 > 20000 || z2 - z1 > 20000) return NoticeText{Str::NoticeTooLarge, {}};
    std::string cmd = "beous grid " + area.name + " " + std::to_string(x1) + " " + std::to_string(z1) + " " + std::to_string(x2) + " "
                    + std::to_string(z2);
    if (!runAs(player, cmd)) return NoticeText{Str::NoticeStartFailed, {}};
    if (!area.title.empty()) runAs(player, "beous title " + area.name + " " + quoted(area.title));
    area.x1    = x1;
    area.x2    = x2;
    area.z1    = z1;
    area.z2    = z2;
    area.owner = player.getRealName();
    logInfo("WorldAtlas: " + area.owner + " started Beous recording " + area.name);
    mItems.push_back(std::move(area));
    save();
    return std::nullopt;
}

std::optional<NoticeText> ReplayAreas::startCam(Player& player, proto::ReplayArea area, proto::ReplayCam cam) {
    if (!beousInstalled()) return NoticeText{Str::NoticeNoBeous, {}};
    if (!proto::validReplayName(area.name)) return NoticeText{Str::NoticeBadName, {}};
    if (std::any_of(mItems.begin(), mItems.end(), [&](auto const& a) { return a.name == area.name; }))
        return NoticeText{Str::NoticeSameName, area.name};
    if (static_cast<int>(player.getDimensionId()) != area.dim) return NoticeText{Str::NoticeWrongDim, {}};
    if (!std::isfinite(cam.x) || !std::isfinite(cam.y) || !std::isfinite(cam.z) || std::abs(cam.x) > 3.0e7f || std::abs(cam.z) > 3.0e7f)
        return NoticeText{Str::NoticeBadCam, {}};
    int const radius = std::clamp<int>(cam.radius, 2, 64);
    float const y    = std::clamp(cam.y, area.dim == 1 ? 1.f : -60.f, area.dim == 1 ? 126.f : 318.f);
    char      pos[96];
    std::snprintf(pos, sizeof(pos), "%.1f %.1f %.1f", cam.x, y, cam.z);
    if (!runAs(player, "beous cam " + area.name + " " + pos + " " + std::to_string(radius)))
        return NoticeText{Str::NoticeStartFailed, {}};
    if (!area.title.empty()) runAs(player, "beous title " + area.name + " " + quoted(area.title));
    // the square Beous records: the camera's chunk and `radius` chunks around it
    int const cx = static_cast<int>(std::floor(cam.x)) >> 4, cz = static_cast<int>(std::floor(cam.z)) >> 4;
    area.x1    = (cx - radius) * 16;
    area.z1    = (cz - radius) * 16;
    area.x2    = (cx + radius) * 16 + 15;
    area.z2    = (cz + radius) * 16 + 15;
    area.owner = player.getRealName();
    cam.name   = area.name;
    cam.y      = y;
    cam.radius = static_cast<std::uint8_t>(radius);
    logInfo("WorldAtlas: " + area.owner + " started Beous camera " + area.name);
    mItems.push_back(std::move(area));
    mCams.push_back(cam);
    save();
    return std::nullopt;
}

std::optional<NoticeText> ReplayAreas::stop(Player& player, std::string const& name) {
    auto it = std::find_if(mItems.begin(), mItems.end(), [&](auto const& a) { return a.name == name; });
    if (it == mItems.end()) return NoticeText{Str::NoticeNoSuch, name};
    if (!beousInstalled()) {
        mItems.erase(it);
        std::erase_if(mCams, [&](auto const& c) { return c.name == name; });
        save();
        return std::nullopt;
    }
    if (!runAs(player, "beous stop " + name)) return NoticeText{Str::NoticeStopFailed, {}};
    mItems.erase(it);
    std::erase_if(mCams, [&](auto const& c) { return c.name == name; });
    save();
    return std::nullopt;
}

} // namespace atlas::server
