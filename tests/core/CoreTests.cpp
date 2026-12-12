// Unit tests for the engine-free core: xmake build AtlasCoreTests && xmake run AtlasCoreTests

#include "atlas/Bytes.h"
#include "atlas/ChunkKey.h"
#include "atlas/Nbt.h"
#include "atlas/PackFiles.h"
#include "atlas/Protocol.h"
#include "atlas/Region.h"
#include "atlas/RegionStore.h"
#include "atlas/Strings.h"

#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "atlas/SubChunk.h"

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace atlas;

static int g_failed = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failed;                                                            \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                          \
    } while (0)

// ---- fixture writers (the inverse of what the game stores) ----

static void nbtString(ByteWriter& w, std::string const& s) { w.str16(s); }

static void paletteEntry(ByteWriter& w, std::string const& name, std::vector<std::pair<std::string, std::string>> states = {}) {
    w.u8(10);
    nbtString(w, "");
    w.u8(8);
    nbtString(w, "name");
    nbtString(w, name);
    w.u8(10);
    nbtString(w, "states");
    for (auto& [k, v] : states) {
        w.u8(8);
        nbtString(w, k);
        nbtString(w, v);
    }
    // an ignored state with a nested list, to exercise skipping
    w.u8(9);
    nbtString(w, "ignored_list");
    w.u8(3);
    w.i32(2);
    w.i32(7);
    w.i32(8);
    w.u8(0);
    w.u8(3);
    nbtString(w, "version");
    w.i32(18100737);
    w.u8(0);
}

using BlockFn = std::function<int(int x, int y, int z)>; // palette index

static void packed(ByteWriter& w, int bits, BlockFn const& f) {
    w.u8(static_cast<std::uint8_t>(bits << 1));
    if (bits == 0) return;
    int perWord = 32 / bits;
    int words   = (4096 + perWord - 1) / perWord;
    int i       = 0;
    for (int wd = 0; wd < words; ++wd) {
        std::uint32_t word = 0;
        for (int k = 0; k < perWord && i < 4096; ++k, ++i) {
            int x = i >> 8, z = (i >> 4) & 15, y = i & 15;
            word |= static_cast<std::uint32_t>(f(x, y, z)) << (k * bits);
        }
        w.u32(word);
    }
}

struct Layer {
    std::vector<std::string> names;
    BlockFn                  at;
    int                      bits;
};

static std::vector<std::uint8_t> subChunkV9(std::int8_t y, std::vector<Layer> const& layers) {
    ByteWriter w;
    w.u8(9);
    w.u8(static_cast<std::uint8_t>(layers.size()));
    w.i8(y);
    for (auto const& l : layers) {
        packed(w, l.bits, l.at);
        if (l.bits != 0) w.i32(static_cast<std::int32_t>(l.names.size()));
        for (auto const& n : l.names) {
            if (n == "minecraft:white_wool")
                paletteEntry(w, "minecraft:wool", {{"color", "white"}});
            else
                paletteEntry(w, n);
        }
    }
    return w.take();
}

static std::vector<std::uint8_t> data3d(int sections, std::vector<std::int32_t> const& perSectionBiome) {
    ByteWriter w;
    for (int i = 0; i < 256; ++i) w.i16(0);
    for (int s = 0; s < sections; ++s) {
        if (s > 0 && perSectionBiome[static_cast<std::size_t>(s)] == perSectionBiome[static_cast<std::size_t>(s - 1)]) {
            w.u8(0xFF);
            continue;
        }
        w.u8(0); // bits 0 -> single biome, no count
        w.i32(perSectionBiome[static_cast<std::size_t>(s)]);
    }
    return w.take();
}

// ---- tests ----

static void testNbt() {
    ByteWriter w;
    paletteEntry(w, "minecraft:wool", {{"color", "red"}, {"facing", "north"}});
    ByteReader r(w.data());
    auto       e = nbt::readBlockPaletteEntry(r);
    CHECK(e.name == "minecraft:wool");
    CHECK(e.stateKey == "color=red");
    CHECK(r.atEnd());

    std::vector<std::uint8_t> truncated(w.data().begin(), w.data().begin() + 10);
    ByteReader                r2(truncated);
    bool                      threw = false;
    try {
        nbt::readBlockPaletteEntry(r2);
    } catch (FormatError const&) { threw = true; }
    CHECK(threw);
}

static void testChunkKey() {
    ChunkKey k{-5, 12, 1, ChunkTag::SubChunk, -3};
    auto     enc = k.encode();
    CHECK(enc.size() == 14);
    auto d = ChunkKey::decode(enc);
    CHECK(d && d->x == -5 && d->z == 12 && d->dim == 1 && d->tag == ChunkTag::SubChunk && d->subY == -3);
    ChunkKey v{100, -100, 0, ChunkTag::Version, 0};
    auto     dv = ChunkKey::decode(v.encode());
    CHECK(dv && dv->x == 100 && dv->z == -100 && dv->dim == 0 && dv->tag == ChunkTag::Version);
    CHECK(!ChunkKey::decode("~local_player"));
    CHECK(!ChunkKey::decode("AutonomousEntities"));
}

static void testSubChunkDecode() {
    for (int bits : {1, 2, 3, 4, 5, 6, 8, 16}) {
        int  maxIdx = bits >= 4 ? 9 : (1 << bits) - 1;
        std::vector<std::string> names;
        for (int i = 0; i <= maxIdx; ++i) names.push_back("minecraft:b" + std::to_string(i));
        auto data = subChunkV9(2, {{names, [&](int x, int y, int z) { return (x + y * 3 + z * 7) % (maxIdx + 1); }, bits}});
        auto s    = decodeSubChunk(data, 2);
        CHECK(s && s->y == 2 && s->layers.size() == 1);
        bool ok = true;
        for (int x = 0; x < 16; ++x)
            for (int y = 0; y < 16; ++y)
                for (int z = 0; z < 16; ++z)
                    ok = ok && s->layers[0].at(x, y, z).name == names[static_cast<std::size_t>((x + y * 3 + z * 7) % (maxIdx + 1))];
        CHECK(ok);
    }
    auto single = subChunkV9(-4, {{{"minecraft:stone"}, [](int, int, int) { return 0; }, 0}});
    auto s      = decodeSubChunk(single, -4);
    CHECK(s && s->layers[0].at(3, 3, 3).name == "minecraft:stone");

    std::vector<std::uint8_t> legacy{0, 1, 2, 3};
    CHECK(!decodeSubChunk(legacy, 0));
}

static void testData3D() {
    std::vector<std::int32_t> b(24, 1);
    b[0] = 7; // deepest section differs
    b[5] = 4; // y 16..31
    b[6] = 4;
    auto bc = decodeData3D(data3d(24, b), -4);
    CHECK(bc.sections.size() == 24);
    CHECK(bc.at(0, -64, 0) == 7);
    CHECK(bc.at(0, 20, 0) == 4);
    CHECK(bc.at(0, 40, 0) == 4); // repeated by 0xFF
    CHECK(bc.at(0, 100, 0) == 1);
}

static void testScanChunk() {
    // Overworld chunk, subchunk 4 (y 64..79):
    //  x < 8:  grass at y=64 (local 0), air above
    //  x >= 8: sand at y=64, water y=65..67, seagrass (waterlogged) at y=65 for z == 0
    std::vector<std::string> names{"minecraft:air", "minecraft:grass_block", "minecraft:sand", "minecraft:water", "minecraft:seagrass", "minecraft:white_wool"};
    auto blocks = [&](int x, int y, int z) {
        if (x == 0 && z == 15 && y == 3) return 5; // wool pillar top at y=67
        if (x == 0 && z == 15 && y < 3) return 5;
        if (y == 0) return x < 8 ? 1 : 2;
        if (x >= 8 && y <= 3) return (z == 0 && y == 1) ? 4 : 3;
        return 0;
    };
    auto water = [&](int x, int y, int z) { return (x >= 8 && z == 0 && y == 1) ? 1 : 0; };
    RawChunk chunk;
    chunk.dim          = 0;
    chunk.subChunks[4] = subChunkV9(4, {{names, blocks, 3}, {{"minecraft:air", "minecraft:water"}, water, 1}});
    std::vector<std::int32_t> biomes(24, 1);
    biomes[8] = 21; // jungle at y 64..79
    chunk.data3d = data3d(24, biomes);

    BlockPalette palette;
    auto         cols  = scanRawChunk(chunk, palette, false);
    auto         name  = [&](std::uint16_t id) { return palette.names()[id]; };
    auto const&  grass = cols.columns[3 * 16 + 2];
    CHECK(name(grass.block) == "minecraft:grass_block");
    CHECK(grass.height == 64);
    CHECK(grass.biome == 21);
    CHECK(grass.waterDepth == 0);

    auto const& sea = cols.columns[5 * 16 + 10];
    CHECK(name(sea.block) == "minecraft:water");
    CHECK(sea.height == 67);
    CHECK(sea.waterDepth == 3);
    CHECK(name(sea.floor) == "minecraft:sand");

    auto const& kelp = cols.columns[0 * 16 + 10]; // seagrass at y=65 is waterlogged -> still water
    CHECK(name(kelp.block) == "minecraft:water");
    CHECK(kelp.waterDepth == 3);
    CHECK(name(kelp.floor) == "minecraft:sand");

    auto const& wool = cols.columns[15 * 16 + 0];
    CHECK(name(wool.block) == "minecraft:wool");
    CHECK(wool.height == 67);

    // Nether with a roof: bedrock at y=127, air below, netherrack floor at y=30
    RawChunk nether;
    nether.dim = 1;
    std::vector<std::string> nn{"minecraft:air", "minecraft:bedrock", "minecraft:netherrack"};
    nether.subChunks[7] = subChunkV9(7, {{nn, [](int, int y, int) { return y == 15 ? 1 : 0; }, 2}});
    nether.subChunks[1] = subChunkV9(1, {{nn, [](int, int y, int) { return y == 14 ? 2 : 0; }, 2}});
    BlockPalette np;
    auto         roofed = scanRawChunk(nether, np, false);
    CHECK(np.names()[roofed.columns[0].block] == "minecraft:bedrock");
    // a cave layer starting at y 20, under the roof: the floor at y 30 is above it, so the column is empty
    BlockPalette np3;
    auto         layer = scanRawChunk(nether, np3, true, 20);
    CHECK(np3.names()[layer.columns[0].block] == "minecraft:air");
    BlockPalette np4;
    auto         layer2 = scanRawChunk(nether, np4, true, 40);
    CHECK(np4.names()[layer2.columns[0].block] == "minecraft:netherrack" && layer2.columns[0].height == 30);
    BlockPalette np2;
    auto         cave = scanRawChunk(nether, np2, true);
    CHECK(np2.names()[cave.columns[0].block] == "minecraft:netherrack");
    CHECK(cave.columns[0].height == 30);
}

static void testRegion() {
    BlockPalette p;
    ChunkColumns c;
    for (int i = 0; i < 256; ++i) c.columns[i] = {p.intern(i % 2 ? "minecraft:stone" : "minecraft:dirt"), static_cast<std::int16_t>(i - 64), 3, 0, 0};
    c.columns[17] = {p.intern("minecraft:water"), 62, 0, 5, p.intern("minecraft:gravel")};

    Region r({0, -2, 3});
    CHECK(r.empty());
    CHECK(r.putChunk(4, 5, c, p, 1234));
    CHECK(r.revision() == 1);
    CHECK(!r.putChunk(4, 5, c, p, 2000)); // identical -> no revision bump
    CHECK(r.revision() == 1);
    CHECK(r.hasChunk(4, 5) && !r.hasChunk(5, 4));

    auto blob = r.encode();
    RegionPos pos;
    std::uint32_t rev;
    CHECK(Region::peekHeader(blob, pos, rev) && pos == (RegionPos{0, -2, 3}) && rev == 1);
    auto back = Region::decode(blob);
    CHECK(back.hasChunk(4, 5));
    CHECK(back.chunkTime(4, 5) == 2000);
    auto const& col = back.column(4 * 16 + 1, 5 * 16 + 1);
    CHECK(back.palette().names()[col.block] == "minecraft:water");
    CHECK(back.palette().names()[col.floor] == "minecraft:gravel");
    CHECK(col.waterDepth == 5 && col.height == 62);
    CHECK(back.column(0, 0).block == 0); // untouched chunk

    blob[blob.size() - 1] ^= 0x55;
    bool threw = false;
    try {
        Region::decode(blob);
    } catch (FormatError const&) { threw = true; }
    CHECK(threw);

    CHECK(RegionPos::ofBlock(0, -1, 256) == (RegionPos{0, -1, 1}));
    CHECK(RegionPos::ofChunk(0, -17, 15) == (RegionPos{0, -2, 0}));
}


static void testRegionStore() {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "atlas-store-test";
    fs::remove_all(root);
    BlockPalette p;
    ChunkColumns c;
    for (auto& col : c.columns) col = {p.intern("minecraft:stone"), 70, 1, 0, 0};
    {
        RegionStore s(root, 4);
        CHECK(s.putChunk(1, -1, -1, c, p, 5));
        CHECK(!s.putChunk(1, -1, -1, c, p, 6));
        for (int i = 0; i < 10; ++i) s.putChunk(0, i * 16, 0, c, p, 7); // forces eviction to disk
        auto changed = s.takeChanged();
        CHECK(changed.size() == 11);
        CHECK(s.takeChanged().empty());
        CHECK(s.hasChunk(1, -1, -1) && !s.hasChunk(1, -2, -1));
        s.flush();
    }
    RegionStore s2(root);
    CHECK(s2.loadIndex() == 11);
    auto idx = s2.index(1);
    CHECK(idx.size() == 1 && idx[0].x == -1 && idx[0].z == -1 && idx[0].rev == 1);
    auto r = s2.region({1, -1, -1});
    CHECK(r && r->hasChunk(15, 15) && r->column(255, 255).height == 70);
    auto blob = s2.blob({0, 3, 0});
    CHECK(blob && !blob->empty());

    RegionStore cache(root / "cache");
    CHECK(cache.putBlob(*blob));
    CHECK(cache.revision({0, 3, 0}) == 1u);
    CHECK(!cache.putBlob({1, 2, 3}));
    fs::remove_all(root);
}


static void testBrarchive() {
    namespace fs = std::filesystem;
    ByteWriter w;
    std::uint8_t magic[8] = {0x7d, 0x27, 0x25, 0xb1, 0xa0, 0x52, 0x70, 0x26};
    w.bytes(magic, 8);
    w.u32(2);
    w.u32(1);
    std::vector<std::pair<std::string, std::string>> files{{"stone.png", "STONE"}, {"grass_top.tga", "GRASS!"}};
    std::uint32_t off = 0;
    for (auto& [n, d] : files) {
        std::vector<std::uint8_t> e(256, 0);
        e[0] = static_cast<std::uint8_t>(n.size());
        std::memcpy(&e[1], n.data(), n.size());
        std::uint32_t sz = static_cast<std::uint32_t>(d.size());
        std::memcpy(&e[248], &off, 4);
        std::memcpy(&e[252], &sz, 4);
        w.bytes(e);
        off += sz;
    }
    for (auto& [n, d] : files) w.bytes(d.data(), d.size());
    Brarchive a(w.data());
    CHECK(a.size() == 2);
    auto g = a.find("grass_top.tga");
    CHECK(g && std::string(g->begin(), g->end()) == "GRASS!");
    CHECK(!a.find("dirt.png"));

    auto root = fs::temp_directory_path() / "atlas-pack-test";
    fs::remove_all(root);
    fs::create_directories(root / "vanilla" / "__brarchive" / "textures");
    fs::create_directories(root / "vanilla_1.26.40" / "textures" / "blocks");
    fs::create_directories(root / "vanilla_1.9.0");
    { std::ofstream(root / "vanilla" / "__brarchive" / "textures" / "blocks.brarchive", std::ios::binary).write(reinterpret_cast<char const*>(w.data().data()), static_cast<std::streamsize>(w.size())); }
    { std::ofstream(root / "vanilla_1.26.40" / "textures" / "blocks" / "stone.png", std::ios::binary) << "NEWSTONE"; }
    PackFiles pf;
    pf.addGameVanilla(root);
    CHECK(pf.rootCount() == 3);
    auto st = pf.read("textures/blocks/stone", {".png", ".tga"});
    CHECK(st && std::string(st->begin(), st->end()) == "NEWSTONE"); // newer loose file wins
    auto gr = pf.read("textures/blocks/grass_top", {".png", ".tga"});
    CHECK(gr && std::string(gr->begin(), gr->end()) == "GRASS!");
    CHECK(!pf.read("textures/blocks/nothing", {".png"}));
    fs::remove_all(root);
}

static void testProtocolSharing() {
    proto::SharedWaypoints sw;
    sw.waypoints.push_back({7, "Steve", "家", "H", 0, 10, 64, -20, 0x33AAFF});
    auto d = proto::decode(proto::encode(sw));
    CHECK(d && std::get<proto::SharedWaypoints>(*d).waypoints == sw.waypoints);
    proto::ReplayStart rs{{"town_1", "駅前", "", 1, -150, -250, 350, 250}};
    auto dr = proto::decode(proto::encode(rs));
    CHECK(dr && std::get<proto::ReplayStart>(*dr).area == rs.area);
    proto::ReplayCamStart cs{{"cam_1", "", "", 0, 0, 0, 0, 0}, {"cam_1", 8.5f, 72.f, -7.5f, 12}};
    auto dcs = proto::decode(proto::encode(cs));
    CHECK(dcs && std::get<proto::ReplayCamStart>(*dcs).cam == cs.cam && std::get<proto::ReplayCamStart>(*dcs).area == cs.area);
    proto::ReplayCams rc{{cs.cam, {"b", -1.f, 0.f, 1.f, 64}}};
    auto drc = proto::decode(proto::encode(rc));
    CHECK(drc && std::get<proto::ReplayCams>(*drc).cams == rc.cams);
    CHECK(proto::validReplayName("town_1"));
    CHECK(!proto::validReplayName("toolongname"));
    CHECK(!proto::validReplayName("a b"));
    proto::Faces fc;
    fc.faces.push_back({"uuid-1", std::vector<std::uint8_t>(256, 7)});
    auto dfc = proto::decode(proto::encode(fc));
    CHECK(dfc && std::get<proto::Faces>(*dfc).faces == fc.faces);
    proto::RegionReq cr{0, {{1, 2, 3}}, 3};
    auto             dcr = proto::decode(proto::encode(cr));
    CHECK(dcr && std::get<proto::RegionReq>(*dcr).layer == 3);
    auto cparts = proto::splitRegion(0, 1, 2, 5, std::vector<std::uint8_t>(10, 1), -2);
    auto dcp    = proto::decode(proto::encode(cparts[0]));
    CHECK(dcp && std::get<proto::RegionPart>(*dcp).layer == -2);
    CHECK(proto::caveDim(0, -4) == 15 && proto::caveDim(2, 15) < 256);
    auto dn = proto::decode(proto::encode(proto::Notice{"ok"}));
    CHECK(dn && std::get<proto::Notice>(*dn).text == "ok");
}

static void testProtocol() {
    proto::HelloAck ack{1, "world-uuid", "My Server", proto::FeatureMap | proto::FeaturePlayers};
    auto            f = proto::encode(ack);
    auto            d = proto::decode(f);
    CHECK(d && std::holds_alternative<proto::HelloAck>(*d));
    CHECK(std::get<proto::HelloAck>(*d).serverName == "My Server");

    proto::Players pl;
    pl.players.push_back({"uuid-1", "Steve", 1, 1.5f, 64.f, -3.25f, 90.f});
    auto dp = proto::decode(proto::encode(pl));
    CHECK(dp && std::get<proto::Players>(*dp).players[0].name == "Steve");
    CHECK(std::get<proto::Players>(*dp).players[0].z == -3.25f);

    proto::RegionReq req{2, {{1, 2, 3}, {-4, -5, 0}}};
    auto             dr = proto::decode(proto::encode(req));
    CHECK(dr && std::get<proto::RegionReq>(*dr).regions == req.regions);

    std::vector<std::uint8_t> blob(130000);
    for (std::size_t i = 0; i < blob.size(); ++i) blob[i] = static_cast<std::uint8_t>(i * 31);
    auto parts = proto::splitRegion(0, 7, -8, 9, blob);
    CHECK(parts.size() == 3);
    proto::PartAssembler as;
    std::optional<std::vector<std::uint8_t>> done;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        auto dec = proto::decode(proto::encode(*it));
        CHECK(dec.has_value());
        done = as.feed(std::get<proto::RegionPart>(*dec));
    }
    CHECK(done && *done == blob);
    CHECK(as.pendingCount() == 0);

    std::vector<std::uint8_t> junk{'W', 'A', 1, 200};
    CHECK(!proto::decode(junk));
    auto bad = proto::encode(proto::IndexReq{0});
    bad.push_back(0);
    CHECK(!proto::decode(bad)); // trailing bytes
}

// The printf conversions of a text, e.g. "%s%.0f%zu".
static std::string conversions(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        if (i + 1 < s.size() && s[i + 1] == '%') {
            ++i;
            out += "%%";
            continue;
        }
        do out += s[i];
        while (!std::isalpha(static_cast<unsigned char>(s[i])) && ++i < s.size());
        if (i < s.size() && s[i] == 'z' && i + 1 < s.size()) out += s[++i];
    }
    return out;
}

// UTF-8 characters, an ideograph or kana as two columns.
static int columns(std::string_view s) {
    int n = 0;
    for (char c : s) {
        auto const u = static_cast<unsigned char>(c);
        if ((u & 0xC0) != 0x80) n += u >= 0xE0 ? 2 : 1;
    }
    return n;
}

static void testStrings() {
    for (int i = 0; i < static_cast<int>(Str::Count); ++i) {
        auto const id = static_cast<Str>(i);
        std::string_view const en = text(id, Lang::English);
        for (Lang const l : kLanguages) {
            std::string_view const t = text(id, l);
            bool const ok = !t.empty() && conversions(t) == conversions(en);
            if (!ok) std::printf("  text %d (%s), %s\n", i, en.data(), langCode(l));
            CHECK(ok);
        }
        // English has no ideographs, kana or full-width punctuation (but the languages' own names)
        bool const ascii = id == Str::LangJa || id == Str::LangZh || columns(en) == static_cast<int>(en.size()) || en.find("\u00d7") != en.npos;
        if (!ascii) std::printf("  text %d (%s)\n", i, en.data());
        CHECK(ascii);
    }
    CHECK(conversions("a %.0f%% %zu %s") == "%.0f%%%zu%s");
    CHECK(biomeText("plains", Lang::English) == "Plains" && biomeText("plains", Lang::Japanese) == "平原");
    CHECK(biomeText("something_new", Lang::Chinese) == "something_new");

    CHECK(langFromCode("ja_JP") == Lang::Japanese && langFromCode("zh_CN") == Lang::Chinese && langFromCode("zh-TW") == Lang::Chinese);
    CHECK(langFromCode("en_US") == Lang::English && langFromCode("ko_KR") == Lang::English && langFromCode("jam_JM") == Lang::English);
    CHECK(langFromCode("") == Lang::Unknown);
    setLanguage(Lang::Chinese);
    CHECK(language() == Lang::Chinese && std::string_view(tr(Str::Done)) == "完成");
    setLanguage(Lang::Unknown);
    CHECK(language() == Lang::English);

    // notices: from an older server (Japanese), from a newer one, unknown text
    CHECK(localizeNotice("録画を開始しました: map1", Lang::English) == "Recording started: map1");
    CHECK(localizeNotice("範囲が広すぎます", Lang::Chinese) == "范围过大");
    for (int i = static_cast<int>(Str::NoticePutRefused); i <= static_cast<int>(Str::NoticeStopFailed); ++i) {
        auto const id    = static_cast<Str>(i);
        bool const named = std::string_view(text(id, Lang::English)).ends_with(": ");
        NoticeText const n{id, named ? "town_1" : ""};
        for (Lang const a : kLanguages)
            for (Lang const b : kLanguages) CHECK(localizeNotice(n.in(a), b) == n.in(b));
    }
    CHECK(localizeNotice("hello", Lang::Japanese) == "hello");

    // the language in Hello; older clients send none
    for (Lang const l : kLanguages) {
        auto d = proto::decode(proto::encode(proto::Hello{proto::kVersion, proto::kHelloCheckOnly | proto::helloLangBits(l)}));
        CHECK(d && proto::helloLang(std::get<proto::Hello>(*d).caps) == l && (std::get<proto::Hello>(*d).caps & proto::kHelloCheckOnly));
    }
    CHECK(proto::helloLang(proto::kHelloCheckOnly) == Lang::Unknown && proto::helloLang(200u << 8) == Lang::English);
}

int main() {
    struct T { char const* name; void (*fn)(); };
    T tests[] = {{"nbt", testNbt}, {"chunkKey", testChunkKey}, {"subChunk", testSubChunkDecode},
                 {"data3d", testData3D}, {"scanChunk", testScanChunk}, {"region", testRegion}, {"regionStore", testRegionStore}, {"protocol", testProtocol}, {"brarchive", testBrarchive}, {"protocolSharing", testProtocolSharing}, {"strings", testStrings}};
    for (auto& t : tests) {
        std::printf("[%s]\n", t.name);
        try {
            t.fn();
        } catch (std::exception const& e) {
            ++g_failed;
            std::printf("  EXCEPTION %s\n", e.what());
        }
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
