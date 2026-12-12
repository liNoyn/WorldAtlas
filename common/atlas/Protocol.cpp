#include "atlas/Protocol.h"

#include "atlas/Bytes.h"

#include <algorithm>
#include <cmath>

namespace atlas::proto {

namespace {

enum class Type : std::uint8_t {
    Hello = 1, HelloAck, IndexReq, Index, RegionReq, RegionPart, RegionDirty, Players, NotFound, Teleport,
    WaypointPut, WaypointDel, SharedWaypoints, ReplayStart, ReplayStop, ReplayState, Notice, Faces, ShareLocation,
    ReplayCamStart, ReplayCams
};

void putRefs(ByteWriter& w, std::vector<RegionRef> const& refs) {
    w.u32(static_cast<std::uint32_t>(refs.size()));
    for (auto const& r : refs) {
        w.i32(r.x);
        w.i32(r.z);
        w.u32(r.rev);
    }
}

std::vector<RegionRef> getRefs(ByteReader& r) {
    auto n = r.u32();
    if (n > kMaxListEntries || static_cast<std::size_t>(n) * 12 > r.remaining()) throw FormatError("bad list");
    std::vector<RegionRef> out(n);
    for (auto& ref : out) {
        ref.x   = r.i32();
        ref.z   = r.i32();
        ref.rev = r.u32();
    }
    return out;
}

void putWaypoint(ByteWriter& w, SharedWaypoint const& p) {
    w.u32(p.id);
    w.str16(p.owner);
    w.str16(p.name);
    w.str16(p.initials);
    w.u8(p.dim);
    w.i32(p.x);
    w.i32(p.y);
    w.i32(p.z);
    w.u32(p.color);
}
SharedWaypoint getWaypoint(ByteReader& r) {
    SharedWaypoint p;
    p.id       = r.u32();
    p.owner    = r.str16(64);
    p.name     = r.str16(128);
    p.initials = r.str16(16);
    p.dim      = r.u8();
    p.x        = r.i32();
    p.y        = r.i32();
    p.z        = r.i32();
    p.color    = r.u32() & 0xFFFFFF;
    return p;
}
void putArea(ByteWriter& w, ReplayArea const& a) {
    w.str16(a.name);
    w.str16(a.title);
    w.str16(a.owner);
    w.u8(a.dim);
    w.i32(a.x1);
    w.i32(a.z1);
    w.i32(a.x2);
    w.i32(a.z2);
}
void putCam(ByteWriter& w, ReplayCam const& c) {
    w.str16(c.name);
    w.f32(c.x);
    w.f32(c.y);
    w.f32(c.z);
    w.u8(c.radius);
}
ReplayCam getCam(ByteReader& r) {
    ReplayCam c;
    c.name   = r.str16(16);
    c.x      = r.f32();
    c.y      = r.f32();
    c.z      = r.f32();
    c.radius = r.u8();
    if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z)) throw FormatError("bad camera");
    return c;
}
ReplayArea getArea(ByteReader& r) {
    ReplayArea a;
    a.name  = r.str16(16);
    a.title = r.str16(128);
    a.owner = r.str16(64);
    a.dim   = r.u8();
    a.x1    = r.i32();
    a.z1    = r.i32();
    a.x2    = r.i32();
    a.z2    = r.i32();
    return a;
}

struct Encoder {
    ByteWriter& w;
    void operator()(Hello const& m) {
        w.u16(m.proto);
        w.u32(m.caps);
    }
    void operator()(HelloAck const& m) {
        w.u16(m.proto);
        w.str16(m.worldId);
        w.str16(m.serverName);
        w.u32(m.features);
    }
    void operator()(IndexReq const& m) { w.u8(m.dim); }
    void operator()(Index const& m) {
        w.u8(m.dim);
        putRefs(w, m.regions);
    }
    void operator()(RegionReq const& m) {
        w.u8(m.dim);
        putRefs(w, m.regions);
        w.i16(m.layer);
    }
    void operator()(RegionPart const& m) {
        w.u8(m.dim);
        w.i32(m.x);
        w.i32(m.z);
        w.u32(m.rev);
        w.u16(m.part);
        w.u16(m.parts);
        w.u32(static_cast<std::uint32_t>(m.bytes.size()));
        w.bytes(m.bytes);
        w.i16(m.layer);
    }
    void operator()(RegionDirty const& m) {
        w.u8(m.dim);
        putRefs(w, m.regions);
        w.i16(m.layer);
    }
    void operator()(Players const& m) {
        w.u32(static_cast<std::uint32_t>(m.players.size()));
        for (auto const& p : m.players) {
            w.str16(p.id);
            w.str16(p.name);
            w.u8(p.dim);
            w.f32(p.x);
            w.f32(p.y);
            w.f32(p.z);
            w.f32(p.yaw);
        }
    }
    void operator()(NotFound const& m) {
        w.u8(m.dim);
        w.i32(m.x);
        w.i32(m.z);
        w.i16(m.layer);
    }
    void operator()(ShareLocation const& m) {
        w.u8(m.dim);
        w.i32(m.x);
        w.i32(m.y);
        w.i32(m.z);
        w.str16(m.label);
    }
    void operator()(Faces const& m) {
        w.u32(static_cast<std::uint32_t>(m.faces.size()));
        for (auto const& f : m.faces) {
            w.str16(f.id);
            w.u16(static_cast<std::uint16_t>(f.rgba.size()));
            w.bytes(f.rgba);
        }
    }
    void operator()(WaypointPut const& m) { putWaypoint(w, m.waypoint); }
    void operator()(WaypointDel const& m) { w.u32(m.id); }
    void operator()(SharedWaypoints const& m) {
        w.u32(static_cast<std::uint32_t>(m.waypoints.size()));
        for (auto const& p : m.waypoints) putWaypoint(w, p);
    }
    void operator()(ReplayStart const& m) { putArea(w, m.area); }
    void operator()(ReplayStop const& m) { w.str16(m.name); }
    void operator()(ReplayState const& m) {
        w.u32(static_cast<std::uint32_t>(m.areas.size()));
        for (auto const& a : m.areas) putArea(w, a);
    }
    void operator()(ReplayCamStart const& m) {
        putArea(w, m.area);
        putCam(w, m.cam);
    }
    void operator()(ReplayCams const& m) {
        w.u32(static_cast<std::uint32_t>(m.cams.size()));
        for (auto const& c : m.cams) putCam(w, c);
    }
    void operator()(Notice const& m) { w.str16(m.text); }
    void operator()(Teleport const& m) {
        w.u8(m.dim);
        w.f32(m.x);
        w.f32(m.y);
        w.f32(m.z);
    }
};

} // namespace

std::vector<std::uint8_t> encode(Message const& m) {
    ByteWriter w;
    w.u8('W');
    w.u8('A');
    w.u8(kVersion);
    w.u8(static_cast<std::uint8_t>(m.index() + 1));
    std::visit(Encoder{w}, m);
    if (w.size() > kMaxFrameBytes) throw FormatError("frame too large");
    return w.take();
}

std::optional<Message> decode(std::span<std::uint8_t const> frame) {
    if (frame.size() < 4 || frame.size() > kMaxFrameBytes) return std::nullopt;
    try {
        ByteReader r(frame);
        if (r.u8() != 'W' || r.u8() != 'A' || r.u8() != kVersion) return std::nullopt;
        auto    type = static_cast<Type>(r.u8());
        Message out;
        switch (type) {
        case Type::Hello: {
            Hello m;
            m.proto = r.u16();
            m.caps  = r.u32();
            out     = m;
            break;
        }
        case Type::HelloAck: {
            HelloAck m;
            m.proto      = r.u16();
            m.worldId    = r.str16(128);
            m.serverName = r.str16(256);
            m.features   = r.u32();
            out          = std::move(m);
            break;
        }
        case Type::IndexReq: out = IndexReq{r.u8()}; break;
        case Type::Index: {
            Index m;
            m.dim     = r.u8();
            m.regions = getRefs(r);
            out       = std::move(m);
            break;
        }
        case Type::RegionReq: {
            RegionReq m;
            m.dim     = r.u8();
            m.regions = getRefs(r);
            m.layer   = r.i16();
            out       = std::move(m);
            break;
        }
        case Type::RegionPart: {
            RegionPart m;
            m.dim   = r.u8();
            m.x     = r.i32();
            m.z     = r.i32();
            m.rev   = r.u32();
            m.part  = r.u16();
            m.parts = r.u16();
            auto n  = r.u32();
            if (m.parts == 0 || m.part >= m.parts || n > kPartBytes) return std::nullopt;
            auto b  = r.bytes(n);
            m.bytes.assign(b.begin(), b.end());
            m.layer = r.i16();
            out     = std::move(m);
            break;
        }
        case Type::RegionDirty: {
            RegionDirty m;
            m.dim     = r.u8();
            m.regions = getRefs(r);
            m.layer   = r.i16();
            out       = std::move(m);
            break;
        }
        case Type::Players: {
            Players m;
            auto    n = r.u32();
            if (n > 4096) return std::nullopt;
            m.players.resize(n);
            for (auto& p : m.players) {
                p.id   = r.str16(64);
                p.name = r.str16(64);
                p.dim  = r.u8();
                p.x    = r.f32();
                p.y    = r.f32();
                p.z    = r.f32();
                p.yaw  = r.f32();
            }
            out = std::move(m);
            break;
        }
        case Type::NotFound: {
            NotFound m;
            m.dim   = r.u8();
            m.x     = r.i32();
            m.z     = r.i32();
            m.layer = r.i16();
            out     = m;
            break;
        }
        case Type::Teleport: {
            Teleport m;
            m.dim = r.u8();
            m.x   = r.f32();
            m.y   = r.f32();
            m.z   = r.f32();
            if (!std::isfinite(m.x) || !std::isfinite(m.y) || !std::isfinite(m.z)) return std::nullopt;
            out = m;
            break;
        }
        case Type::WaypointPut: out = WaypointPut{getWaypoint(r)}; break;
        case Type::WaypointDel: out = WaypointDel{r.u32()}; break;
        case Type::SharedWaypoints: {
            SharedWaypoints m;
            auto            n = r.u32();
            if (n > 4096) return std::nullopt;
            for (std::uint32_t i = 0; i < n; ++i) m.waypoints.push_back(getWaypoint(r));
            out = std::move(m);
            break;
        }
        case Type::ReplayStart: out = ReplayStart{getArea(r)}; break;
        case Type::ReplayStop: out = ReplayStop{r.str16(16)}; break;
        case Type::ReplayState: {
            ReplayState m;
            auto        n = r.u32();
            if (n > 256) return std::nullopt;
            for (std::uint32_t i = 0; i < n; ++i) m.areas.push_back(getArea(r));
            out = std::move(m);
            break;
        }
        case Type::ReplayCamStart: {
            ReplayCamStart m;
            m.area = getArea(r);
            m.cam  = getCam(r);
            out    = std::move(m);
            break;
        }
        case Type::ReplayCams: {
            ReplayCams m;
            auto       n = r.u32();
            if (n > 256) return std::nullopt;
            for (std::uint32_t i = 0; i < n; ++i) m.cams.push_back(getCam(r));
            out = std::move(m);
            break;
        }
        case Type::Notice: out = Notice{r.str16(1024)}; break;
        case Type::ShareLocation: {
            ShareLocation m;
            m.dim   = r.u8();
            m.x     = r.i32();
            m.y     = r.i32();
            m.z     = r.i32();
            m.label = r.str16(96);
            out     = std::move(m);
            break;
        }
        case Type::Faces: {
            Faces m;
            auto  n = r.u32();
            if (n > 1024) return std::nullopt;
            for (std::uint32_t i = 0; i < n; ++i) {
                Face f;
                f.id    = r.str16(64);
                auto sz = r.u16();
                if (sz != 256) return std::nullopt;
                auto b = r.bytes(sz);
                f.rgba.assign(b.begin(), b.end());
                m.faces.push_back(std::move(f));
            }
            out = std::move(m);
            break;
        }
        default: return std::nullopt;
        }
        if (!r.atEnd()) return std::nullopt;
        return out;
    } catch (FormatError const&) {
        return std::nullopt;
    }
}

bool validReplayName(std::string const& name) {
    if (name.empty() || name.size() > 8) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

std::vector<RegionPart> splitRegion(std::uint8_t dim, std::int32_t x, std::int32_t z, std::uint32_t rev,
                                    std::span<std::uint8_t const> blob, std::int16_t layer) {
    std::vector<RegionPart> out;
    std::size_t const       parts = std::max<std::size_t>(1, (blob.size() + kPartBytes - 1) / kPartBytes);
    if (parts > 0xFFFF) throw FormatError("region too large");
    for (std::size_t i = 0; i < parts; ++i) {
        RegionPart p;
        p.dim   = dim;
        p.x     = x;
        p.z     = z;
        p.rev   = rev;
        p.part  = static_cast<std::uint16_t>(i);
        p.parts = static_cast<std::uint16_t>(parts);
        p.layer = layer;
        auto begin = i * kPartBytes;
        auto end   = std::min(blob.size(), begin + kPartBytes);
        p.bytes.assign(blob.begin() + static_cast<std::ptrdiff_t>(begin), blob.begin() + static_cast<std::ptrdiff_t>(end));
        out.push_back(std::move(p));
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> PartAssembler::feed(RegionPart const& part) {
    auto it = std::find_if(mPending.begin(), mPending.end(), [&](Pending const& p) {
        return p.dim == part.dim && p.x == part.x && p.z == part.z && p.layer == part.layer;
    });
    if (it != mPending.end() && (it->rev != part.rev || it->parts.size() != part.parts)) {
        mPending.erase(it); // a newer revision replaces an unfinished transfer
        it = mPending.end();
    }
    if (it == mPending.end()) {
        if (mPending.size() >= 64) mPending.erase(mPending.begin());
        mPending.push_back({part.dim, part.x, part.z, part.rev, part.layer, std::vector<std::vector<std::uint8_t>>(part.parts), 0});
        it = std::prev(mPending.end());
    }
    auto& slot = it->parts[part.part];
    if (slot.empty() && !part.bytes.empty()) {
        slot = part.bytes;
        ++it->received;
    } else if (slot.empty()) {
        ++it->received; // an empty blob (never sent by the server, accepted anyway)
    }
    if (it->received < it->parts.size()) return std::nullopt;
    std::vector<std::uint8_t> blob;
    for (auto& p : it->parts) blob.insert(blob.end(), p.begin(), p.end());
    mPending.erase(it);
    return blob;
}

} // namespace atlas::proto
