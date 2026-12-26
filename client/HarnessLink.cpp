#include "HarnessLink.h"

#include "AtlasClient.h"
#include "atlas/Strings.h"
#include "ui/MapUi.h"

#include "harness/offers.hpp"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <map>

namespace atlas::client::harness_link {

namespace {

harness::Client                    g_client;
harness::OfferFinder               g_finder; // after the client: it goes first
std::atomic<bool>                  g_changed{false};
std::map<std::string, std::string> g_pictures; // texture path with extension -> resource

Lang                               g_lang = Lang::Unknown; // of the labels

void addKey(char const* name, char const* label, char const* keys, int vk, bool ctrl) {
    // Fixed keys: other mods can press them and see clashes, not rebind them.
    g_client.addKey(name, (std::string("WorldAtlas: ") + label).c_str(), keys, [vk, ctrl] {
        auto const self = AtlasClient::instance().self();
        if (self.valid && !self.inMenu) MapUi::instance().press(vk, ctrl);
    }, nullptr, HARNESS_KEY_IN_GAME);
}

// The settings screen's options, in its order and with its texts. (The Beous ones
// are left out: they exist only on servers that have it.)
class Sharer {
public:
    void tab(Str title) { mTab = tr(title); }
    void toggle(char const* id, Str label, bool Settings::*field, char const* tip = nullptr) {
        g_client.addToggle(name(id).c_str(), tr(label), [field] { return now().*field; }, [field](bool v) { return set(field, v); }, mTab, tip);
    }
    void whole(char const* id, Str label, int Settings::*field, int min, int max, char const* tip = nullptr) {
        g_client.addInt(name(id).c_str(), tr(label), min, max, [field] { return std::int64_t{now().*field}; },
                        [field](std::int64_t v) { return set(field, static_cast<int>(v)); }, mTab, tip);
    }
    void real(char const* id, Str label, float Settings::*field, float min, float max, char const* tip = nullptr) {
        g_client.addFloat(name(id).c_str(), tr(label), min, max, 0.05, [field] { return double{now().*field}; },
                          [field](double v) { return set(field, static_cast<float>(v)); }, mTab, tip);
    }
    void choice(char const* id, char const* label, std::vector<std::string> const& names, int Settings::*field, char const* tip = nullptr) {
        g_client.addEnum(name(id).c_str(), label, names, [field] { return std::int64_t{now().*field}; },
                         [field](std::int64_t v) { return set(field, static_cast<int>(v)); }, mTab, tip);
    }
    // Values that are not simply 0, 1, 2 ...
    template <class T>
    void pick(char const* id, char const* label, std::vector<std::string> const& names, std::vector<T> values, T Settings::*field, char const* tip = nullptr) {
        g_client.addEnum(
            name(id).c_str(), label, names,
            [field, values] {
                auto const it = std::find(values.begin(), values.end(), now().*field);
                return it == values.end() ? std::int64_t{0} : static_cast<std::int64_t>(it - values.begin());
            },
            [field, values](std::int64_t v) { return set(field, values[static_cast<std::size_t>(v)]); }, mTab, tip
        );
    }

private:
    static std::string     name(char const* id) { return std::string("worldatlas:") + id; }
    static Settings const& now() { return MapUi::instance().settings(); }
    template <class T>
    static bool set(T Settings::*field, T value) {
        MapUi::instance().changeSettings([field, value](Settings& s) { s.*field = value; });
        return true;
    }
    char const* mTab = "";
};

void shareSettings() {
    using S = Settings;
    Sharer s;
    s.tab(Str::WorldMap);
    s.choice("slopes", tr(Str::Slopes), {tr(Str::Off), "2D", "3D"}, &S::slopes, tr(Str::SlopesTip));
    s.toggle("depth_shading", Str::DepthShading, &S::depthShading);
    s.toggle("biome_blend", Str::BiomeBlend, &S::biomeBlend, tr(Str::BiomeBlendTip));
    s.real("water_opacity", Str::WaterOpacity, &S::waterOpacity, 0.3f, 1.0f);
    s.choice("cave_mode", tr(Str::CaveMode), {tr(Str::Off), tr(Str::Auto), tr(Str::On)}, &S::caveMode, tr(Str::CaveModeTip));
    s.toggle("chunk_grid", Str::ChunkGrid, &S::chunkGrid);
    s.toggle("cursor_coords", Str::CursorCoords, &S::cursorCoords);
    s.toggle("biome_name", Str::BiomeName, &S::showBiome);
    s.toggle("local_map", Str::LocalMap, &S::localMap, tr(Str::LocalMapTip));
    s.toggle("zoom_factor", Str::ZoomFactor, &S::showZoom);
    s.toggle("footsteps", Str::Footsteps, &S::footsteps);

    s.tab(Str::OnTheMap);
    s.toggle("players", Str::Players, &S::showPlayers);
    s.toggle("player_faces", Str::PlayerFaces, &S::playerFaces);
    s.toggle("show_waypoints", Str::Waypoints, &S::showWaypoints);
    s.toggle("own_arrow", Str::OwnArrow, &S::showArrow);
    s.pick<std::uint32_t>("arrow_color", tr(Str::ArrowColor),
                          {tr(Str::Red), tr(Str::Green), tr(Str::Blue), tr(Str::Yellow), tr(Str::Purple), tr(Str::White), tr(Str::Black)},
                          {0xE53935, 0x43A047, 0x1E88E5, 0xFDD835, 0x8E24AA, 0xFFFFFF, 0x202020}, &S::arrowColor);
    s.choice("compass", tr(Str::Compass), {tr(Str::CompassNeedle), tr(Str::CompassArrow), tr(Str::CompassCross), tr(Str::CompassNone)}, &S::compassStyle);
    s.choice("waypoint_style", tr(Str::WaypointStyle), {tr(Str::StylePennant), tr(Str::StyleStepped), tr(Str::Square)}, &S::waypointStyle);
    s.real("waypoint_size", Str::WaypointSize, &S::waypointScale, 0.5f, 3.0f);
    s.toggle("deathpoints", Str::RecordDeaths, &S::deathpoints);

    s.tab(Str::InWorldHead);
    s.toggle("in_world", Str::InWorld, &S::worldWaypoints);
    s.whole("in_world_distance", Str::InWorldDistance, &S::worldWpMaxDist, 0, 10000);
    s.real("in_world_size", Str::InWorldSize, &S::worldWpScale, 0.5f, 3.0f);
    s.whole("fov", Str::Fov, &S::cameraFov, 0, 150, tr(Str::FovTip));

    s.tab(Str::Minimap);
    s.toggle("minimap_shown", Str::Minimap, &S::minimap);
    s.whole("minimap_size", Str::MinimapSize, &S::minimapSize, 0, 500);
    s.real("minimap_zoom", Str::MinimapZoom, &S::minimapScale, 0.25f, 8.0f);
    s.toggle("minimap_coords", Str::Coords, &S::minimapCoords);
    s.choice("minimap_corner", tr(Str::MinimapCorner), {tr(Str::TopLeft), tr(Str::TopRight), tr(Str::BottomLeft), tr(Str::BottomRight)}, &S::minimapCorner);
    s.choice("minimap_shape", tr(Str::MinimapShape), {tr(Str::Square), tr(Str::Round)}, &S::minimapShape);
    s.toggle("minimap_grid", Str::MinimapGrid, &S::minimapChunkGrid);
    s.toggle("minimap_waypoints", Str::Waypoints, &S::waypointsInMini);

    s.tab(Str::Display);
    s.pick<Lang>("language", tr(Str::Language), {tr(Str::LangAuto), tr(Str::LangEn), tr(Str::LangJa), tr(Str::LangZh)},
                 {Lang::Unknown, Lang::English, Lang::Japanese, Lang::Chinese}, &S::language, tr(Str::LanguageTip));
    s.choice("gui_size", tr(Str::GuiSize), {tr(Str::Auto), "1", "2", "3", "4", "5", "6"}, &S::guiScale, tr(Str::GuiSizeTip));
}

} // namespace

void connect() {
    g_lang = language();
    if (!g_client.connect("WorldAtlas", WORLDATLAS_VERSION)) return;
    addKey("worldatlas:world_map", tr(Str::HelpMap), "M", 'M', false);
    addKey("worldatlas:minimap", tr(Str::HelpMinimap), "CONTROL,M", 'M', true);
    addKey("worldatlas:waypoints", tr(Str::WaypointList), "U", 'U', false);
    addKey("worldatlas:new_waypoint", tr(Str::HelpNew), "B", 'B', false);
    shareSettings();
    g_finder.start(g_client, HARNESS_CONTRACT_BLOCK_TEXTURES, [] { g_changed = true; });
}

void disconnect() {
    g_finder.stop();
    (void)g_client.close();
    g_changed = true; // back to the game's pictures
}

void tick() {
    if (!g_client || language() == g_lang) return;
    disconnect();
    connect();
}

bool picturesChanged() {
    if (!g_changed.exchange(false)) return false;
    g_pictures = g_finder.resolve();
    return true;
}

std::optional<std::vector<std::uint8_t>> picture(std::string const& path) {
    if (!g_client || g_pictures.empty()) return std::nullopt;
    auto it = g_pictures.find(path.ends_with(".png") ? path : path + ".png");
    if (it == g_pictures.end()) return std::nullopt;
    auto const png = g_client.acquireResource(it->second.c_str());
    if (!png || png.type() != HARNESS_TYPE_PNG) return std::nullopt;
    auto const* data = static_cast<std::uint8_t const*>(png.data());
    return std::vector<std::uint8_t>(data, data + png.size());
}

} // namespace atlas::client::harness_link
