#include "ui/Settings.h"

#include <algorithm>
#include <fstream>

#include <nlohmann/json.hpp>

namespace atlas::client {

namespace {
template <class T>
void field(nlohmann::json const& j, char const* key, T& v) {
    if (!j.contains(key)) return;
    try {
        v = j.at(key).get<T>();
    } catch (...) {
    }
}
} // namespace

void Settings::load(std::filesystem::path file) {
    mFile = std::move(file);
    std::ifstream in(mFile);
    if (!in) return;
    try {
        auto j = nlohmann::json::parse(in);
        field(j, "chunkGrid", chunkGrid);
        if (j.contains("heightShading") && !j.contains("slopes")) slopes = j.value("heightShading", true) ? 2 : 0;
        field(j, "slopes", slopes);
        field(j, "depthShading", depthShading);
        field(j, "biomeBlend", biomeBlend);
        field(j, "showArrow", showArrow);
        field(j, "showZoom", showZoom);
        field(j, "cursorCoords", cursorCoords);
        field(j, "footsteps", footsteps);
        field(j, "waypointScale", waypointScale);
        field(j, "waterOpacity", waterOpacity);
        field(j, "showPlayers", showPlayers);
        field(j, "showWaypoints", showWaypoints);
        field(j, "beous", beous);
        field(j, "showReplayAreas", showReplayAreas);
        field(j, "showBiome", showBiome);
        field(j, "arrowColor", arrowColor);
        field(j, "minimap", minimap);
        field(j, "minimapSize", minimapSize);
        field(j, "minimapScale", minimapScale);
        field(j, "minimapCoords", minimapCoords);
        field(j, "minimapCorner", minimapCorner);
        field(j, "minimapShape", minimapShape);
        field(j, "minimapChunkGrid", minimapChunkGrid);
        field(j, "localMap", localMap);
        field(j, "deathpoints", deathpoints);
        field(j, "waypointsInMini", waypointsInMini);
        field(j, "worldWaypoints", worldWaypoints);
        field(j, "worldWpMaxDist", worldWpMaxDist);
        field(j, "worldWpScale", worldWpScale);
        field(j, "cameraFov", cameraFov);
        field(j, "caveMode", caveMode);
        field(j, "waypointStyle", waypointStyle);
        // UI v2 (Minecraft-style screens): the compass starts hidden once
        if (j.value("ui", 1) >= 2) {
            int old = 0; // up to 0.3.0: 1 needle, 2 arrow, 3 cross; 0 (rose) and 4 (image file) are gone, 5 = hidden
            field(j, "compassStyle", old);
            if (old >= 1 && old <= 3) compassStyle = old - 1;
            field(j, "compass", compassStyle);
        }
        field(j, "guiScale", guiScale);
        field(j, "playerFaces", playerFaces);
        javaStyle = j.value("uiStyle", std::string()) == "java";
        std::string code;
        field(j, "language", code);
        for (Lang const l : kLanguages)
            if (code == langCode(l)) language = l;
    } catch (...) {
    }
    waterOpacity = std::clamp(waterOpacity, 0.0f, 1.0f);
    minimapSize  = std::clamp(minimapSize, 0, 600);
    minimapScale = std::clamp(minimapScale, 0.25f, 8.0f);
    minimapCorner = std::clamp(minimapCorner, 0, 3);
    minimapShape  = std::clamp(minimapShape, 0, 1);
    worldWpMaxDist = std::clamp(worldWpMaxDist, 0, 100000);
    worldWpScale   = std::clamp(worldWpScale, 0.5f, 3.0f);
    cameraFov      = std::clamp(cameraFov, 0, 150);
    caveMode     = std::clamp(caveMode, 0, 2);
    waypointStyle = std::clamp(waypointStyle, 0, 2);
    compassStyle  = std::clamp(compassStyle, 0, 3);
    guiScale      = std::clamp(guiScale, 0, 6);
    slopes       = std::clamp(slopes, 0, 2);
    waypointScale = std::clamp(waypointScale, 0.5f, 3.0f);
}

void Settings::resetDefaults() {
    auto file = mFile;
    *this     = Settings{};
    mFile     = std::move(file);
}

void Settings::save() const {
    if (mFile.empty()) return;
    nlohmann::json j{{"chunkGrid", chunkGrid},       {"slopes", slopes}, {"waterOpacity", waterOpacity},
                     {"showPlayers", showPlayers},   {"showWaypoints", showWaypoints}, {"beous", beous}, {"showReplayAreas", showReplayAreas},
                     {"showBiome", showBiome},       {"arrowColor", arrowColor},       {"minimap", minimap},
                     {"minimapSize", minimapSize},   {"minimapScale", minimapScale},   {"minimapCoords", minimapCoords}, {"minimapCorner", minimapCorner}, {"minimapShape", minimapShape}, {"minimapChunkGrid", minimapChunkGrid}, {"localMap", localMap},
                     {"deathpoints", deathpoints},   {"waypointsInMini", waypointsInMini}, {"worldWaypoints", worldWaypoints}, {"worldWpMaxDist", worldWpMaxDist}, {"worldWpScale", worldWpScale}, {"cameraFov", cameraFov}, {"caveMode", caveMode}, {"playerFaces", playerFaces}, {"waypointStyle", waypointStyle}, {"compass", compassStyle}, {"guiScale", guiScale}, {"uiStyle", javaStyle ? "java" : "oreui"}, {"language", langCode(language)}, {"ui", 2},
                     {"depthShading", depthShading}, {"biomeBlend", biomeBlend}, {"showArrow", showArrow}, {"showZoom", showZoom},
                     {"cursorCoords", cursorCoords}, {"footsteps", footsteps}, {"waypointScale", waypointScale}};
    std::error_code ec;
    std::filesystem::create_directories(mFile.parent_path(), ec);
    std::ofstream(mFile) << j.dump(2);
}

} // namespace atlas::client
