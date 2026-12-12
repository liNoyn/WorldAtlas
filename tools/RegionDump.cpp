// Debug tool: prints a WAR1 region's palette and a few columns, and writes a
// rough PPM preview (fixed color table, height shading).
//   xmake build AtlasRegionDump && xmake run AtlasRegionDump <r.x.z.war> [out.ppm]

#include "atlas/Region.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace atlas;

static std::uint32_t roughColor(std::string const& name) {
    auto has = [&](char const* s) { return name.find(s) != std::string::npos; };
    if (has("water")) return 0x3F76E4;
    if (has("grass")) return 0x7FB238;
    if (has("dirt")) return 0x976D4D;
    if (has("sand")) return 0xF7E9A3;
    if (has("stone") || has("bedrock")) return 0x707070;
    if (has("leaves")) return 0x007C00;
    if (has("log") || has("planks")) return 0x8F7748;
    if (has("snow")) return 0xFFFFFF;
    if (has("air")) return 0x101010;
    return 0xA0A0A0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: AtlasRegionDump <r.x.z.war> [out.ppm]\n");
        return 2;
    }
    std::ifstream             in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), {});
    try {
        auto r = Region::decode(data);
        std::printf("region dim %d (%d, %d) rev %u\n", r.pos().dim, r.pos().x, r.pos().z, r.revision());
        int chunks = 0;
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) chunks += r.hasChunk(x, z);
        std::printf("chunks recorded: %d\n", chunks);
        std::map<std::uint16_t, int> hist;
        for (int z = 0; z < 256; ++z)
            for (int x = 0; x < 256; ++x) hist[r.column(x, z).block]++;
        auto const& names = r.palette().names();
        for (auto [id, n] : hist) std::printf("  %5d x %s\n", n, id ? names[id].c_str() : "(not recorded)");
        for (int i : {0, 100, 255}) {
            auto const& c = r.column(i, i);
            std::printf("column (%d,%d): %s y=%d biome=%u water=%u floor=%s\n", i, i, names[c.block].c_str(), c.height, c.biome,
                        c.waterDepth, names[c.floor].c_str());
        }
        if (argc >= 3) {
            std::ofstream out(argv[2], std::ios::binary);
            out << "P6\n256 256\n255\n";
            for (int z = 0; z < 256; ++z) {
                for (int x = 0; x < 256; ++x) {
                    auto const& c   = r.column(x, z);
                    std::uint32_t rgb = c.block ? roughColor(names[c.block]) : 0x202020;
                    int shade = 0;
                    if (c.block && z > 0 && r.column(x, z - 1).block) shade = (c.height - r.column(x, z - 1).height) * 12;
                    for (int s = 16; s >= 0; s -= 8) {
                        int v = static_cast<int>((rgb >> s) & 0xFF) + shade;
                        out.put(static_cast<char>(v < 0 ? 0 : v > 255 ? 255 : v));
                    }
                }
            }
        }
    } catch (std::exception const& e) {
        std::printf("error: %s\n", e.what());
        return 1;
    }
    return 0;
}
