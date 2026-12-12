// Mutation fuzzing of every decoder that reads data from the network or from disk:
// protocol frames, WAR1 region blobs, brarchive archives, SubChunk/Data3D records,
// and the region-part reassembly. Run: xmake build AtlasFuzz && xmake run AtlasFuzz [iterations]
// A crash, hang or exception other than FormatError is a finding.

#include "atlas/Bytes.h"
#include "atlas/PackFiles.h"
#include "atlas/Protocol.h"
#include "atlas/Region.h"
#include "atlas/SubChunk.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace atlas;

static std::mt19937_64 rng(12345);

static std::vector<std::uint8_t> mutate(std::vector<std::uint8_t> v) {
    int n = 1 + static_cast<int>(rng() % 8);
    for (int i = 0; i < n && !v.empty(); ++i) {
        switch (rng() % 6) {
        case 0: v[rng() % v.size()] ^= static_cast<std::uint8_t>(1u << (rng() % 8)); break;
        case 1: v[rng() % v.size()] = static_cast<std::uint8_t>(rng()); break;
        case 2: v.resize(rng() % (v.size() + 1)); break; // truncate
        case 3: v.insert(v.begin() + static_cast<std::ptrdiff_t>(rng() % (v.size() + 1)), static_cast<std::uint8_t>(rng())); break;
        case 4: { // write a large little-endian number somewhere (lengths, counts)
            if (v.size() >= 4) {
                std::uint32_t big = static_cast<std::uint32_t>(rng());
                std::memcpy(&v[rng() % (v.size() - 3)], &big, 4);
            }
            break;
        }
        default: v.push_back(static_cast<std::uint8_t>(rng())); break;
        }
    }
    return v;
}

template <class Fn>
static void run(char const* name, std::vector<std::vector<std::uint8_t>> const& seeds, long iterations, Fn fn) {
    auto t0 = std::chrono::steady_clock::now();
    long fmt = 0, ok = 0;
    double worst = 0;
    for (long i = 0; i < iterations; ++i) {
        auto input = mutate(seeds[static_cast<std::size_t>(rng() % seeds.size())]);
        auto s     = std::chrono::steady_clock::now();
        try {
            fn(input);
            ++ok;
        } catch (FormatError const&) {
            ++fmt;
        } catch (std::exception const& e) {
            std::printf("  [%s] UNEXPECTED exception: %s (input %zu bytes)\n", name, e.what(), input.size());
        }
        worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count());
    }
    double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("[%s] %ld runs in %.1fs: %ld accepted, %ld rejected, slowest %.2f ms\n", name, iterations, total, ok, fmt, worst);
}

int main(int argc, char** argv) {
    long const n = argc > 1 ? std::atol(argv[1]) : 200000;

    // ---- protocol frames ----
    std::vector<std::vector<std::uint8_t>> frames;
    frames.push_back(proto::encode(proto::Hello{}));
    frames.push_back(proto::encode(proto::HelloAck{proto::kVersion, "abc", "srv", 7}));
    frames.push_back(proto::encode(proto::RegionReq{0, {{1, 2, 3}, {4, 5, 6}}, 2}));
    frames.push_back(proto::encode(proto::splitRegion(0, 1, 2, 3, std::vector<std::uint8_t>(500, 9))[0]));
    proto::Players pl;
    pl.players.push_back({"id", "name", 0, 1, 2, 3, 4});
    frames.push_back(proto::encode(pl));
    proto::SharedWaypoints sw;
    sw.waypoints.push_back({1, "o", "n", "i", 0, 1, 2, 3, 4});
    frames.push_back(proto::encode(sw));
    frames.push_back(proto::encode(proto::ReplayStart{{"a", "b", "c", 0, 1, 2, 3, 4}}));
    frames.push_back(proto::encode(proto::ReplayCamStart{{"a", "b", "c", 0, 1, 2, 3, 4}, {"a", 1, 2, 3, 8}}));
    frames.push_back(proto::encode(proto::ReplayCams{{{"a", 1, 2, 3, 8}}}));
    proto::Faces fc;
    fc.faces.push_back({"id", std::vector<std::uint8_t>(256, 1)});
    frames.push_back(proto::encode(fc));
    frames.push_back(proto::encode(proto::ShareLocation{0, 1, 2, 3, "x"}));
    run("protocol", frames, n, [](auto const& in) { (void)proto::decode(in); });

    // ---- region part reassembly: hostile part counts must not exhaust memory ----
    {
        proto::PartAssembler as;
        std::size_t          peak = 0;
        for (long i = 0; i < n / 10; ++i) {
            proto::RegionPart p;
            p.dim   = 0;
            p.x     = static_cast<std::int32_t>(rng() % 70);
            p.z     = 0;
            p.rev   = static_cast<std::uint32_t>(rng() % 3);
            p.parts = static_cast<std::uint16_t>(1 + rng() % 65535);
            p.part  = static_cast<std::uint16_t>(rng() % p.parts);
            p.bytes.assign(proto::kPartBytes, 1);
            (void)as.feed(p);
            peak = std::max(peak, as.pendingCount());
        }
        std::printf("[parts] %ld hostile parts: at most %zu transfers pending (cap 64)\n", n / 10, peak);
    }

    // ---- region blobs ----
    std::vector<std::vector<std::uint8_t>> regions;
    {
        BlockPalette p;
        ChunkColumns c;
        for (int i = 0; i < 256; ++i) c.columns[i] = {p.intern(i % 3 ? "minecraft:stone" : "minecraft:water"), static_cast<std::int16_t>(i), 1, static_cast<std::uint8_t>(i % 4), p.intern("minecraft:sand")};
        Region r({0, 1, -1});
        r.putChunk(3, 4, c, p, 5);
        regions.push_back(r.encode());
        regions.push_back(Region({1, 0, 0}).encode());
    }
    run("region", regions, n / 4, [](auto const& in) {
        auto r = Region::decode(in);
        RegionPos pos;
        std::uint32_t rev;
        (void)Region::peekHeader(in, pos, rev);
        (void)r.column(255, 255);
    });

    // ---- brarchive ----
    std::vector<std::vector<std::uint8_t>> archives;
    {
        ByteWriter w;
        std::uint8_t magic[8] = {0x7d, 0x27, 0x25, 0xb1, 0xa0, 0x52, 0x70, 0x26};
        w.bytes(magic, 8);
        w.u32(2);
        w.u32(1);
        for (int i = 0; i < 2; ++i) {
            std::vector<std::uint8_t> e(256, 0);
            e[0] = 5;
            std::memcpy(&e[1], i ? "b.png" : "a.png", 5);
            std::uint32_t off = static_cast<std::uint32_t>(i * 4), sz = 4;
            std::memcpy(&e[248], &off, 4);
            std::memcpy(&e[252], &sz, 4);
            w.bytes(e);
        }
        w.bytes("AAAABBBB", 8);
        archives.push_back(w.take());
    }
    run("brarchive", archives, n / 4, [](auto const& in) {
        Brarchive a(in);
        (void)a.find("a.png");
    });

    // ---- subchunk + data3d ----
    std::vector<std::vector<std::uint8_t>> subs;
    {
        ByteWriter w;
        w.u8(9);
        w.u8(1);
        w.i8(2);
        w.u8(1 << 1); // 1 bit per block
        for (int i = 0; i < 128; ++i) w.u32(0xAAAAAAAA);
        w.i32(2);
        for (char const* name : {"minecraft:air", "minecraft:stone"}) {
            w.u8(10);
            w.str16("");
            w.u8(8);
            w.str16("name");
            w.str16(name);
            w.u8(0);
        }
        subs.push_back(w.take());
    }
    run("subchunk", subs, n / 4, [](auto const& in) { (void)decodeSubChunk(in, 2); });
    std::vector<std::vector<std::uint8_t>> d3;
    {
        ByteWriter w;
        for (int i = 0; i < 256; ++i) w.i16(64);
        for (int s = 0; s < 24; ++s) {
            if (s) {
                w.u8(0xFF);
                continue;
            }
            w.u8(0);
            w.i32(1);
        }
        d3.push_back(w.take());
    }
    run("data3d", d3, n / 4, [](auto const& in) { (void)decodeData3D(in, -4); });
    // a whole chunk scan over mutated subchunks never throws (damaged parts read as air)
    run("scanRawChunk", subs, n / 20, [](auto const& in) {
        RawChunk c;
        c.dim          = 0;
        c.subChunks[2] = in;
        BlockPalette p;
        (void)scanRawChunk(c, p, false);
    });
    std::printf("fuzz done\n");
    return 0;
}
