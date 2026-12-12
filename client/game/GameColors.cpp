#include "game/GameColors.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#include <stb/stb_image.h>

#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/client/renderer/texture/TextureUVCoordinateSet.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/biome/Biome.h"
#include "mc/world/level/biome/biome_color_sampling/BiomeColorSampling.h"
#include "mc/world/level/biome/registry/BiomeRegistry.h"
#include "mc/world/level/block/Block.h"

namespace atlas::client {

namespace {

std::filesystem::path gameDir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD   n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

std::uint32_t argbToRgb(int argb) { return static_cast<std::uint32_t>(argb) & 0xFFFFFF; }

std::uint32_t scaleRgb(std::uint32_t rgb, float f) {
    auto ch = [&](int s) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(((rgb >> s) & 0xFF) * f), 0, 255)) << s; };
    return ch(16) | ch(8) | ch(0);
}

std::string bare(std::string_view name) {
    if (auto br = name.find('['); br != std::string_view::npos) name = name.substr(0, br);
    return std::string(name);
}

// Blocks whose top texture the game draws gray and tints (the rest of the
// tint rules come from the built-in table).
color::Tint tintFor(std::string const& n, color::BlockColor const& table) {
    if (table.tint != color::Tint::None) return table.tint;
    auto has = [&](char const* s) { return n.find(s) != std::string::npos; };
    if (has("leaves") && !has("cherry") && !has("azalea") && !has("pale_oak")) return color::Tint::Foliage;
    if (has("vine")) return color::Tint::Foliage;
    if (has("sugar_cane") || has("reeds")) return color::Tint::Grass;
    return color::Tint::None;
}

// Japanese names for the biomes players meet most (the game ships none for biomes).
std::string japanese(std::string const& id) {
    static std::unordered_map<std::string, std::string> const k{
        {"ocean", "海"}, {"deep_ocean", "深海"}, {"warm_ocean", "暖かい海"}, {"lukewarm_ocean", "ぬるい海"},
        {"deep_lukewarm_ocean", "ぬるい深海"}, {"cold_ocean", "冷たい海"}, {"deep_cold_ocean", "冷たい深海"},
        {"frozen_ocean", "凍った海"}, {"deep_frozen_ocean", "凍った深海"}, {"legacy_frozen_ocean", "凍った海"},
        {"river", "川"}, {"frozen_river", "凍った川"}, {"beach", "砂浜"}, {"cold_beach", "雪の砂浜"},
        {"stone_beach", "石だらけの海岸"}, {"plains", "平原"}, {"sunflower_plains", "ヒマワリ平原"}, {"ice_plains", "雪原"},
        {"ice_plains_spikes", "樹氷"}, {"desert", "砂漠"}, {"forest", "森林"}, {"flower_forest", "花の森"},
        {"birch_forest", "シラカバの森"}, {"birch_forest_mutated", "シラカバの原生林"}, {"roofed_forest", "暗い森"},
        {"taiga", "タイガ"}, {"cold_taiga", "雪のタイガ"}, {"mega_taiga", "マツの原生林"}, {"redwood_taiga_mutated", "トウヒの原生林"},
        {"extreme_hills", "吹きさらしの丘"}, {"extreme_hills_plus_trees", "吹きさらしの森"}, {"extreme_hills_mutated", "吹きさらしの砂利の丘"},
        {"savanna", "サバンナ"}, {"savanna_plateau", "サバンナの台地"}, {"savanna_mutated", "吹きさらしのサバンナ"},
        {"jungle", "ジャングル"}, {"jungle_edge", "まばらなジャングル"}, {"bamboo_jungle", "竹林"}, {"swampland", "沼地"},
        {"mangrove_swamp", "マングローブの沼地"}, {"mesa", "荒野"}, {"mesa_plateau_stone", "森のある荒野"},
        {"mesa_bryce", "侵食された荒野"}, {"mushroom_island", "キノコ島"}, {"mushroom_island_shore", "キノコ島"},
        {"meadow", "牧草地"}, {"grove", "林"}, {"snowy_slopes", "雪の斜面"}, {"jagged_peaks", "尖った山頂"},
        {"frozen_peaks", "凍った山頂"}, {"stony_peaks", "石だらけの山頂"}, {"cherry_grove", "サクラの林"},
        {"pale_garden", "ペールの庭"}, {"lush_caves", "繁茂した洞窟"}, {"dripstone_caves", "鍾乳洞"}, {"deep_dark", "ディープダーク"},
        {"hell", "ネザーの荒地"}, {"soulsand_valley", "ソウルサンドの谷"}, {"crimson_forest", "真紅の森"},
        {"warped_forest", "歪んだ森"}, {"basalt_deltas", "玄武岩の三角州"}, {"the_end", "ジ・エンド"},
    };
    auto it = k.find(id);
    return it == k.end() ? id : it->second;
}

} // namespace

GameColors& GameColors::instance() {
    static GameColors g;
    return g;
}

color::BlockColor GameColors::block(std::string_view name) const {
    std::lock_guard lock(mMutex);
    if (auto it = mBlocks.find(bare(name)); it != mBlocks.end()) return it->second;
    return color::blockColor(name);
}

std::uint32_t GameColors::tint(color::Tint t, std::uint16_t biome) const {
    {
        std::lock_guard lock(mMutex);
        if (biome < mBiomes.size() && mBiomes[biome]) {
            auto const& b = *mBiomes[biome];
            switch (t) {
            case color::Tint::Grass: return b.grass;
            case color::Tint::Foliage: return b.foliage;
            case color::Tint::Water: return b.water;
            default: return 0xFFFFFF;
            }
        }
    }
    return ColorProvider::tint(t, biome);
}

bool GameColors::ready(std::vector<std::string> const& names) {
    std::lock_guard lock(mMutex);
    bool            all = true;
    for (std::size_t i = 1; i < names.size(); ++i) {
        auto n = bare(names[i]);
        if (mBlocks.count(n)) continue;
        mQueue.insert(std::move(n));
        all = false;
    }
    return all && mBiomesLoaded;
}

std::string GameColors::biomeName(std::uint16_t id) const {
    std::lock_guard lock(mMutex);
    if (id < mBiomes.size() && mBiomes[id]) return japanese(mBiomes[id]->name);
    return {};
}

void GameColors::onWorldLeft() {
    std::lock_guard lock(mMutex);
    mBiomes.clear();
    mBiomesLoaded = false;
}

void GameColors::loadBiomes() {
    auto ci = ll::service::getClientInstance();
    if (!ci) return;
    auto* player = ci->getLocalPlayer();
    if (!player) return;
    auto&                                 registry = player->getLevel().getBiomeRegistry();
    std::vector<std::optional<BiomeInfo>> table;
    BlockPos const                        pos(0, 64, 0);
    for (auto const& ptr : registry.mBiomesById->keys()) {
        Biome const&  b = *ptr;
        std::uint16_t id;
        std::memcpy(&id, &b.mId, 2);
        BiomeInfo info;
        info.name = b.mHash->getString();
        if (auto colon = info.name.find(':'); colon != std::string::npos) info.name = info.name.substr(colon + 1);
        try {
            info.grass = argbToRgb(BiomeColorSampling::getMapGrassColor(b, pos));
            info.water = argbToRgb(BiomeColorSampling::getWaterColor(b, pos));
        } catch (...) {
        }
        // The game has no map foliage color call; foliage runs a little darker and greener than grass.
        info.foliage = scaleRgb(info.grass, 0.82f);
        if (id >= table.size()) table.resize(static_cast<std::size_t>(id) + 1);
        table[id] = std::move(info);
    }
    std::lock_guard lock(mMutex);
    mBiomes       = std::move(table);
    mBiomesLoaded = true;
    ++mEpoch;
}

std::optional<color::BlockColor> GameColors::resolve(std::string const& name) {
    auto table = color::blockColor(name);
    auto block = Block::tryGetFromRegistry(HashedString(name));
    if (!block) return table;
    auto const* graphics = BlockGraphics::getForBlock(*block);
    if (!graphics) return table;
    std::string path;
    try {
        auto const& uv = graphics->getTexture(1 /* up */, block->getData());
        path           = const_cast<Core::PathBuffer<std::string>&>(*uv.sourceFileLocation->mPath).get();
    } catch (...) {
        return table;
    }
    if (path.empty() || path.find("missing") != std::string::npos) return table;
    if (!mPacksReady) {
        mPacks.addGameVanilla(gameDir() / "data" / "resource_packs");
        mPacksReady = true;
    }
    auto bytes = mPacks.read(path, {".png", ".tga", ""});
    if (!bytes) return table;
    int   w = 0, h = 0, n = 0;
    auto* px = stbi_load_from_memory(bytes->data(), static_cast<int>(bytes->size()), &w, &h, &n, 4);
    if (!px) return table;
    // Flipbook textures stack frames vertically: use the first square frame.
    int    frameH = std::min(w, h);
    double r = 0, g = 0, b = 0, weight = 0;
    for (int i = 0; i < w * frameH; ++i) {
        double a = px[i * 4 + 3] / 255.0;
        r += px[i * 4] * a;
        g += px[i * 4 + 1] * a;
        b += px[i * 4 + 2] * a;
        weight += a;
    }
    stbi_image_free(px);
    if (weight < 0.5) return table;
    auto c = [&](double v) { return static_cast<std::uint32_t>(std::clamp(std::lround(v / weight), 0L, 255L)); };
    color::BlockColor out;
    out.rgb   = (c(r) << 16) | (c(g) << 8) | c(b);
    out.tint  = tintFor(bare(name), table);
    out.known = true;
    // Birch and spruce leaves: gray textures with a fixed tint in the game.
    if (name.find("birch_leaves") != std::string::npos) out = {(c(r) * 0x80 / 255) << 16 | (c(g) * 0xA7 / 255) << 8 | (c(b) * 0x55 / 255), color::Tint::None, true};
    if (name.find("spruce_leaves") != std::string::npos) out = {(c(r) * 0x61 / 255) << 16 | (c(g) * 0x99 / 255) << 8 | (c(b) * 0x61 / 255), color::Tint::None, true};
    return out;
}

void GameColors::tick() {
    if (!mBiomesLoaded) loadBiomes();
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(4);
    bool       changed  = false;
    while (std::chrono::steady_clock::now() < deadline) {
        std::string name;
        {
            std::lock_guard lock(mMutex);
            if (mQueue.empty()) break;
            name = *mQueue.begin();
            mQueue.erase(mQueue.begin());
        }
        color::BlockColor c;
        try {
            c = resolve(name).value_or(color::blockColor(name));
        } catch (...) {
            c = color::blockColor(name);
        }
        std::lock_guard lock(mMutex);
        mBlocks[name] = c;
        changed       = true;
    }
    if (changed) ++mEpoch;
}

} // namespace atlas::client
