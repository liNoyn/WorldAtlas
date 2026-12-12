#include "atlas/Colors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_map>

namespace atlas::color {

namespace {

struct Entry {
    std::string_view name;
    std::uint32_t    rgb;
    Tint             tint = Tint::None;
};

// Approximate top-face colors of common blocks (hand-picked, not taken from any mod).
constexpr Entry kTable[] = {
    {"grass_block", 0xFFFFFF, Tint::Grass},
    {"short_grass", 0xFFFFFF, Tint::Grass},
    {"tall_grass", 0xFFFFFF, Tint::Grass},
    {"tallgrass", 0xFFFFFF, Tint::Grass},
    {"fern", 0xE0E0E0, Tint::Grass},
    {"large_fern", 0xE0E0E0, Tint::Grass},
    {"vine", 0xD0D0D0, Tint::Foliage},
    {"water", 0xFFFFFF, Tint::Water},
    {"flowing_water", 0xFFFFFF, Tint::Water},
    {"lava", 0xD4580E},
    {"flowing_lava", 0xD4580E},
    {"dirt", 0x866043},
    {"coarse_dirt", 0x77553B},
    {"rooted_dirt", 0x90684D},
    {"podzol", 0x5B3F1D},
    {"mycelium", 0x6F6265},
    {"dirt_with_roots", 0x90684D},
    {"farmland", 0x4F2F12},
    {"grass_path", 0x947A41},
    {"dirt_path", 0x947A41},
    {"mud", 0x3C3A3D},
    {"clay", 0xA0A6B3},
    {"gravel", 0x837F7E},
    {"sand", 0xDBCFA3},
    {"red_sand", 0xBE6621},
    {"sandstone", 0xD8CB9B},
    {"red_sandstone", 0xB5621F},
    {"stone", 0x7D7D7D},
    {"cobblestone", 0x7A7A7A},
    {"mossy_cobblestone", 0x6E7A5E},
    {"granite", 0x95675A},
    {"diorite", 0xBCBCBC},
    {"andesite", 0x888889},
    {"deepslate", 0x505053},
    {"cobbled_deepslate", 0x4D4D50},
    {"tuff", 0x6C6D66},
    {"calcite", 0xDFE0DC},
    {"dripstone_block", 0x866B5C},
    {"bedrock", 0x555555},
    {"obsidian", 0x0F0B19},
    {"snow", 0xF9FEFE},
    {"snow_layer", 0xF9FEFE},
    {"powder_snow", 0xF8FDFD},
    {"ice", 0x91B7FD},
    {"packed_ice", 0x8DB4FA},
    {"blue_ice", 0x74A8FD},
    {"moss_block", 0x596D2D},
    {"moss_carpet", 0x596D2D},
    {"pale_moss_block", 0x6B7069},
    {"pale_moss_carpet", 0x6B7069},
    {"oak_leaves", 0xC0C0C0, Tint::Foliage},
    {"jungle_leaves", 0xC0C0C0, Tint::Foliage},
    {"acacia_leaves", 0xC0C0C0, Tint::Foliage},
    {"dark_oak_leaves", 0xC0C0C0, Tint::Foliage},
    {"mangrove_leaves", 0xC0C0C0, Tint::Foliage},
    {"birch_leaves", 0x6B8F48},
    {"spruce_leaves", 0x4F7A4F},
    {"cherry_leaves", 0xE5ACC2},
    {"azalea_leaves", 0x5A7426},
    {"azalea_leaves_flowered", 0x6A7A3E},
    {"pale_oak_leaves", 0x8A9388},
    {"oak_log", 0x6E5634},
    {"spruce_log", 0x3B2812},
    {"birch_log", 0xC8B77A},
    {"jungle_log", 0x56441C},
    {"acacia_log", 0x67615A},
    {"dark_oak_log", 0x3C2E1A},
    {"mangrove_log", 0x5C2A23},
    {"cherry_log", 0x371E24},
    {"pale_oak_log", 0x504744},
    {"oak_planks", 0xA2834F},
    {"spruce_planks", 0x725431},
    {"birch_planks", 0xC0AF79},
    {"jungle_planks", 0xA0734D},
    {"acacia_planks", 0xA85A32},
    {"dark_oak_planks", 0x432B14},
    {"mangrove_planks", 0x763631},
    {"cherry_planks", 0xE2B3AC},
    {"bamboo_planks", 0xC4AF52},
    {"pale_oak_planks", 0xE3D9D6},
    {"crimson_planks", 0x653147},
    {"warped_planks", 0x2B6963},
    {"netherrack", 0x612626},
    {"nether_bricks", 0x2C1519},
    {"soul_sand", 0x513E32},
    {"soul_soil", 0x4B3A2E},
    {"basalt", 0x515155},
    {"blackstone", 0x2A2328},
    {"magma", 0x8E3F1F},
    {"glowstone", 0xFBDA74},
    {"crimson_nylium", 0x821F1F},
    {"warped_nylium", 0x2B7265},
    {"nether_wart_block", 0x730303},
    {"warped_wart_block", 0x167E86},
    {"shroomlight", 0xF09246},
    {"end_stone", 0xDBDE9E},
    {"purpur_block", 0xA97DA9},
    {"chorus_plant", 0x5E395E},
    {"chorus_flower", 0x977A97},
    {"prismarine", 0x63A397},
    {"dark_prismarine", 0x335A4B},
    {"sea_lantern", 0xACC8BE},
    {"kelp", 0x57822C},
    {"seagrass", 0x3B7A1E},
    {"lily_pad", 0x208030},
    {"cactus", 0x587D26},
    {"sugar_cane", 0x94C065},
    {"reeds", 0x94C065},
    {"bamboo", 0x5D9A1E},
    {"pumpkin", 0xC67618},
    {"melon_block", 0x6F9122},
    {"hay_block", 0xA68B0C},
    {"brown_mushroom_block", 0x95705A},
    {"red_mushroom_block", 0xC82E2D},
    {"snow_block", 0xF9FEFE},
    {"terracotta", 0x985E43},
    {"hardened_clay", 0x985E43},
    {"bricks", 0x976253},
    {"brick_block", 0x976253},
    {"stone_bricks", 0x7A7979},
    {"mossy_stone_bricks", 0x737A6A},
    {"quartz_block", 0xEBE5DE},
    {"smooth_stone", 0x9F9F9F},
    {"glass", 0xC0D8DA},
    {"iron_block", 0xDCDCDC},
    {"gold_block", 0xF6D03D},
    {"diamond_block", 0x62DBD5},
    {"emerald_block", 0x2ACB57},
    {"lapis_block", 0x1E4392},
    {"redstone_block", 0xAF1805},
    {"coal_block", 0x101010},
    {"copper_block", 0xC0694E},
    {"amethyst_block", 0x8562C0},
    {"bookshelf", 0x6B5838},
    {"crafting_table", 0x825F3A},
    {"furnace", 0x6D6D6D},
    {"chest", 0x9B6E2E},
    {"tnt", 0xD84A33},
    {"rail", 0x7E6E50},
    {"torch", 0xFFD860},
    {"wheat", 0xA6913F},
    {"carrots", 0x3A8A23},
    {"potatoes", 0x4B8A2A},
    {"beetroot", 0x4B7A2A},
    {"sweet_berry_bush", 0x395F2B},
    {"dandelion", 0xF1D31B},
    {"poppy", 0xBD2414},
    {"sculk", 0x0D1E24},
    {"mangrove_roots", 0x4A3B2A},
    {"muddy_mangrove_roots", 0x463E35},
    {"air", 0x000000},
};

// Dye colors for "<color>_wool", "<color>_concrete", ... prefixes.
constexpr std::pair<std::string_view, std::uint32_t> kDyes[] = {
    {"light_blue", 0x3AAFD9}, {"light_gray", 0x8E8E86}, {"white", 0xE9ECEC},  {"orange", 0xF07613},
    {"magenta", 0xBD44B3},    {"yellow", 0xF8C527},     {"lime", 0x70B919},   {"pink", 0xED8DAC},
    {"gray", 0x3E4447},       {"cyan", 0x158991},       {"purple", 0x792AAC}, {"blue", 0x35399D},
    {"brown", 0x724728},      {"green", 0x546D1B},      {"red", 0xA12722},    {"black", 0x141519},
};

std::uint32_t darken(std::uint32_t rgb, float f) {
    auto ch = [&](int s) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(((rgb >> s) & 0xFF) * f), 0, 255)) << s; };
    return ch(16) | ch(8) | ch(0);
}

std::uint32_t multiply(std::uint32_t a, std::uint32_t b) {
    auto ch = [&](int s) { return ((((a >> s) & 0xFF) * ((b >> s) & 0xFF)) / 255) << s; };
    return ch(16) | ch(8) | ch(0);
}

std::uint32_t mix(std::uint32_t a, std::uint32_t b, float t) {
    auto ch = [&](int s) {
        float va = static_cast<float>((a >> s) & 0xFF), vb = static_cast<float>((b >> s) & 0xFF);
        return static_cast<std::uint32_t>(std::clamp(static_cast<int>(std::lround(va + (vb - va) * t)), 0, 255)) << s;
    };
    return ch(16) | ch(8) | ch(0);
}

BlockColor heuristic(std::string_view n) {
    auto has = [&](std::string_view s) { return n.find(s) != std::string_view::npos; };
    for (auto const& [dye, rgb] : kDyes) {
        if (n.starts_with(dye) && n.size() > dye.size() && n[dye.size()] == '_') {
            auto rest = n.substr(dye.size() + 1);
            if (rest.starts_with("stained_glass")) return {mix(rgb, 0xFFFFFF, 0.35f), Tint::None, true};
            if (rest.starts_with("terracotta")) return {mix(rgb, 0x985E43, 0.5f), Tint::None, true};
            return {rgb, Tint::None, true};
        }
    }
    if (has("leaves")) return {0xC0C0C0, Tint::Foliage, true};
    if (has("_log") || has("_wood") || has("_stem") || has("_hyphae")) return {0x6E5634, Tint::None, true};
    if (has("planks") || has("_slab") || has("_stairs") || has("fence") || has("door")) {
        if (has("stone") || has("brick") || has("deepslate") || has("cobble") || has("andesite") || has("diorite") || has("granite"))
            return {0x7D7D7D, Tint::None, true};
        if (has("sandstone")) return {0xD8CB9B, Tint::None, true};
        if (has("quartz")) return {0xEBE5DE, Tint::None, true};
        return {0xA2834F, Tint::None, true};
    }
    if (has("copper")) return {has("oxidized") ? 0x52A284u : has("weathered") ? 0x6C996Eu : has("exposed") ? 0xA17E68u : 0xC0694Eu, Tint::None, true};
    if (has("deepslate")) return {0x505053, Tint::None, true};
    if (has("stone") || has("ore") || has("brick")) return {0x7D7D7D, Tint::None, true};
    if (has("sand")) return {0xDBCFA3, Tint::None, true};
    if (has("ice")) return {0x91B7FD, Tint::None, true};
    if (has("snow")) return {0xF9FEFE, Tint::None, true};
    if (has("glass")) return {0xC0D8DA, Tint::None, true};
    if (has("coral")) return {0xC86C9E, Tint::None, true};
    if (has("flower") || has("tulip") || has("orchid") || has("allium") || has("daisy") || has("rose")) return {0xC8A23C, Tint::None, true};
    if (has("mushroom")) return {0x9A6A4E, Tint::None, true};
    if (has("crimson")) return {0x7B2A3A, Tint::None, true};
    if (has("warped")) return {0x2B7265, Tint::None, true};
    if (has("nether")) return {0x612626, Tint::None, true};
    return {0x8A8A8A, Tint::None, false};
}

} // namespace

BlockColor blockColor(std::string_view name) {
    if (auto br = name.find('['); br != std::string_view::npos) name = name.substr(0, br);
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    static auto const table = [] {
        std::unordered_map<std::string_view, Entry> m;
        for (auto const& e : kTable) m.emplace(e.name, e);
        return m;
    }();
    if (auto it = table.find(name); it != table.end()) return {it->second.rgb, it->second.tint, true};
    return heuristic(name);
}

namespace {

enum class Climate { Temperate, Forest, Birch, Dark, Jungle, Swamp, Dry, Badlands, Taiga, Snowy, Mountain, Mushroom, Cherry, Pale, Meadow, Ocean, Warm, Lukewarm, Cold, Frozen, Mangrove, Nether, End };

Climate climate(std::uint16_t b) {
    switch (b) {
    case 0: case 24: case 7: return Climate::Ocean;
    case 40: case 41: return Climate::Warm;
    case 42: case 43: return Climate::Lukewarm;
    case 44: case 45: return Climate::Cold;
    case 10: case 11: case 46: case 47: case 12: case 13: case 26: case 30: case 31: case 140: case 158: case 183: case 184: return Climate::Frozen;
    case 4: case 18: case 132: return Climate::Forest;
    case 27: case 28: case 155: case 156: return Climate::Birch;
    case 29: case 157: return Climate::Dark;
    case 21: case 22: case 23: case 48: case 49: case 149: case 151: return Climate::Jungle;
    case 6: case 134: return Climate::Swamp;
    case 191: return Climate::Mangrove;
    case 2: case 17: case 130: case 35: case 36: case 163: case 164: return Climate::Dry;
    case 37: case 38: case 39: case 165: case 166: case 167: return Climate::Badlands;
    case 5: case 19: case 32: case 33: case 133: case 160: case 161: case 185: return Climate::Taiga;
    case 3: case 20: case 34: case 131: case 162: case 182: case 189: case 25: return Climate::Mountain;
    case 14: case 15: return Climate::Mushroom;
    case 192: return Climate::Cherry;
    case 193: return Climate::Pale;
    case 186: return Climate::Meadow;
    case 8: case 178: case 179: case 180: case 181: return Climate::Nether;
    case 9: return Climate::End;
    default: return Climate::Temperate;
    }
}

} // namespace

std::uint32_t grassTint(std::uint16_t b) {
    switch (climate(b)) {
    case Climate::Forest: return 0x79C05A;
    case Climate::Birch: return 0x88BB67;
    case Climate::Dark: return 0x507A32;
    case Climate::Jungle: return 0x59C93C;
    case Climate::Swamp: return 0x6A7039;
    case Climate::Mangrove: return 0x6A7039;
    case Climate::Dry: return 0xBFB755;
    case Climate::Badlands: return 0x90814D;
    case Climate::Taiga: return 0x86B783;
    case Climate::Snowy:
    case Climate::Frozen: return 0x80B497;
    case Climate::Mountain: return 0x8AB689;
    case Climate::Mushroom: return 0x55C93F;
    case Climate::Cherry: return 0xB6DB61;
    case Climate::Pale: return 0x778272;
    case Climate::Meadow: return 0x83BB6D;
    default: return 0x91BD59;
    }
}

std::uint32_t foliageTint(std::uint16_t b) {
    switch (climate(b)) {
    case Climate::Forest: return 0x59AE30;
    case Climate::Birch: return 0x6BA941;
    case Climate::Dark: return 0x3E6A24;
    case Climate::Jungle: return 0x30BB0B;
    case Climate::Swamp:
    case Climate::Mangrove: return 0x6A7039;
    case Climate::Dry: return 0xAEA42A;
    case Climate::Badlands: return 0x9E814D;
    case Climate::Taiga: return 0x68A464;
    case Climate::Snowy:
    case Climate::Frozen: return 0x60A17B;
    case Climate::Mountain: return 0x6DA36B;
    case Climate::Mushroom: return 0x2BBB0F;
    case Climate::Pale: return 0x878D76;
    default: return 0x77AB2F;
    }
}

std::uint32_t waterTint(std::uint16_t b) {
    switch (climate(b)) {
    case Climate::Warm: return 0x43D5EE;
    case Climate::Lukewarm: return 0x45ADF2;
    case Climate::Cold: return 0x3D57D6;
    case Climate::Frozen: return 0x3938C9;
    case Climate::Swamp: return 0x617B64;
    case Climate::Mangrove: return 0x3A7A6A;
    default: return 0x3F76E4;
    }
}

BlockColor ColorProvider::block(std::string_view name) const { return blockColor(name); }

std::uint32_t ColorProvider::tint(Tint t, std::uint16_t biome) const {
    switch (t) {
    case Tint::Grass: return grassTint(biome);
    case Tint::Foliage: return foliageTint(biome);
    case Tint::Water: return waterTint(biome);
    default: return 0xFFFFFF;
    }
}

void shadeRegion(Region const& region, Region const* north, Region const* west, std::vector<std::uint32_t>& out,
                 ShadeOptions const& opt, ColorProvider const* provider) {
    static ColorProvider const kDefault;
    ColorProvider const&       cp = provider ? *provider : kDefault;
    out.assign(static_cast<std::size_t>(kRegionColumns), 0);
    auto const& names = region.palette().names();
    std::vector<BlockColor> colors(names.size());
    for (std::size_t i = 1; i < names.size(); ++i) colors[i] = cp.block(names[i]);

    std::unordered_map<std::uint32_t, std::uint32_t> tintCache;
    auto tintOf = [&](Tint t, std::uint16_t biome) {
        std::uint32_t key = static_cast<std::uint32_t>(t) << 16 | biome;
        auto          it  = tintCache.find(key);
        if (it != tintCache.end()) return it->second;
        return tintCache[key] = cp.tint(t, biome);
    };
    // the tint at a column, averaged over its neighbours when blending
    auto tintAt = [&](Tint t, int x, int z, std::uint16_t biome) -> std::uint32_t {
        if (!opt.biomeBlend) return tintOf(t, biome);
        int r = 0, g = 0, b = 0, n = 0;
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = x + dx, nz = z + dz;
                if (nx < 0 || nz < 0 || nx >= kRegionBlocks || nz >= kRegionBlocks) continue;
                auto const& c = region.column(nx, nz);
                if (!c.block || c.biome == kNoBiome) continue;
                auto v = tintOf(t, c.biome);
                r += (v >> 16) & 0xFF;
                g += (v >> 8) & 0xFF;
                b += v & 0xFF;
                ++n;
            }
        if (!n) return tintOf(t, biome);
        return static_cast<std::uint32_t>(r / n) << 16 | static_cast<std::uint32_t>(g / n) << 8 | static_cast<std::uint32_t>(b / n);
    };
    auto resolve = [&](std::uint16_t id, int x, int z, std::uint16_t biome) -> std::uint32_t {
        auto const& c = colors[id];
        if (c.tint == Tint::None) return c.rgb;
        return multiply(c.rgb, tintAt(c.tint, x, z, biome));
    };
    auto heightAt = [&](int x, int z, int& h) -> bool {
        ColumnSample const* c = nullptr;
        if (x >= 0 && z >= 0) c = &region.column(x, z);
        else if (z < 0 && x >= 0 && north) c = &north->column(x, kRegionBlocks - 1);
        else if (x < 0 && z >= 0 && west) c = &west->column(kRegionBlocks - 1, z);
        if (!c || !c->block) return false;
        h = c->waterDepth ? c->height - c->waterDepth : c->height;
        return true;
    };

    for (int z = 0; z < kRegionBlocks; ++z) {
        for (int x = 0; x < kRegionBlocks; ++x) {
            auto const& col = region.column(x, z);
            if (col.block == 0) continue;
            std::uint32_t rgb;
            int const     h = col.waterDepth ? col.height - col.waterDepth : col.height;
            if (col.waterDepth > 0) {
                std::uint32_t water = resolve(col.block, x, z, col.biome);
                std::uint32_t floor = col.floor ? resolve(col.floor, x, z, col.biome) : water;
                float         a     = std::clamp(0.5f + col.waterDepth * 0.05f, 0.5f, 0.92f) * opt.waterOpacity;
                rgb                 = mix(floor, water, std::clamp(a, 0.0f, 1.0f));
            } else {
                rgb = resolve(col.block, x, z, col.biome);
            }
            float f = 1.0f;
            if (opt.slopes == 2) { // light from the north-west
                int   hn, hw;
                float d = 0;
                if (heightAt(x, z - 1, hn)) d += static_cast<float>(h - hn);
                if (heightAt(x - 1, z, hw)) d += 0.6f * static_cast<float>(h - hw);
                f = 1.0f + std::clamp(d * 0.07f, -0.28f, 0.18f);
            } else if (opt.slopes == 1) { // flat: only steps against the north neighbour
                int hn;
                if (heightAt(x, z - 1, hn)) f = h > hn ? 1.08f : h < hn ? 0.86f : 1.0f;
            }
            if (col.waterDepth) f = 1.0f + (f - 1.0f) * 0.35f; // the water surface softens the relief
            if (opt.depth) f *= std::clamp(0.72f + static_cast<float>(h + 64) / 400.0f, 0.72f, 1.08f);
            if (f != 1.0f) rgb = darken(rgb, f);
            out[static_cast<std::size_t>(z * kRegionBlocks + x)] =
                0xFF000000u | ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF); // RGBA8, R lowest
        }
    }
}

} // namespace atlas::color
