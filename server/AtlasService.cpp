#include "AtlasService.h"

#include <chrono>
#include <format>

#include "Log.h"
#include "ServerNet.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>

#include "ll/api/service/Bedrock.h"
#include "mc/common/SubClientId.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/platform/UUID.h"
#include "mc/server/ServerPlayer.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/storage/LevelStorage.h"
#include "mc/deps/core/file/PathBuffer.h"
#include "mc/deps/core/container/Blob.h"
#include "mc/deps/core/image/Image.h"
#include "mc/util/ThreadOwner.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SkinImage.h"

#include <optional>
#include "mc/deps/core/math/Vec3.h"

#include "atlas/ChunkKey.h"
#include "atlas/Strings.h"

namespace atlas::server {

namespace {

std::string newWorldId() {
    std::random_device rd;
    std::mt19937_64    rng((static_cast<std::uint64_t>(rd()) << 32) ^ rd());
    char               buf[33];
    std::snprintf(buf, sizeof(buf), "%016llx%016llx", static_cast<unsigned long long>(rng()), static_cast<unsigned long long>(rng()));
    return buf;
}

// The world id names this world's map on every client, so two servers must never
// share one. It is stored with the path of the world folder it was made for: when the
// mods folder was copied to another server (or the server now runs another world),
// the old map data is moved aside to previous-<id>/ and a fresh id is made.
std::string loadOrCreateWorldId(std::filesystem::path const& dataDir, std::string const& worldPath) {
    auto const file = dataDir / "world-id.txt";
    std::string id, recorded;
    if (std::ifstream in{file}) {
        std::getline(in, id);
        std::getline(in, recorded);
        while (!recorded.empty() && (recorded.back() == '\r' || recorded.back() == ' ')) recorded.pop_back();
        while (!id.empty() && (id.back() == '\r' || id.back() == ' ')) id.pop_back();
    }
    bool const valid = id.size() >= 8 && id.size() <= 64;
    std::error_code ec;
    if (valid && !recorded.empty() && !worldPath.empty() && recorded != worldPath) {
        auto const aside = dataDir / ("previous-" + id);
        std::filesystem::create_directories(aside, ec);
        for (char const* name : {"world-id.txt", "regions", "caves", "shared-waypoints.json", "replay-areas.json"}) {
            if (std::filesystem::exists(dataDir / name, ec)) std::filesystem::rename(dataDir / name, aside / name, ec);
        }
        logWarn("WorldAtlas: this map data was made for another world (" + recorded + "); moved it to " + aside.string()
                + " and starting a new map for " + worldPath);
        id.clear();
    } else if (!valid) {
        id.clear();
    }
    if (id.empty()) id = newWorldId();
    std::filesystem::create_directories(dataDir, ec);
    if (std::ofstream out{file}) out << id << '\n' << (worldPath.empty() ? recorded : worldPath) << '\n';
    return id;
}

// Beous' virtual cameras (`grid` and `cam`): a Cam_ name and no Xbox ID, as Beous itself tells them apart.
bool isBeousCamera(Player& p) { return p.getRealName().starts_with("Cam_") && p.getXuid().empty(); }

// The 8x8 face of a classic skin layout, with the hat layer drawn over it.
std::optional<std::vector<std::uint8_t>> faceOf(Player& p) {
    try {
        auto const& ref = p.mSkin.get();
        if (!ref) return std::nullopt;
        auto const& owner = ref->mSkinImpl.get();
        if (!owner) return std::nullopt;
        SerializedSkinImpl const& skin = owner->mObject;
        mce::Image const&         img  = skin.mSkinImage.get();
        std::uint32_t const       w = img.mWidth, h = img.mHeight;
        auto const&               blob = img.mImageBytes;
        if (w < 64 || h < 32 || w % 64 || blob.empty() || blob.size() < static_cast<std::size_t>(w) * h * 4) return std::nullopt;
        auto const*         px = reinterpret_cast<std::uint8_t const*>(blob.data());
        std::uint32_t const k  = w / 64;
        std::vector<std::uint8_t> out(256, 0);
        auto at = [&](std::uint32_t x, std::uint32_t y) { return px + (static_cast<std::size_t>(y * k) * w + x * k) * 4; };
        for (std::uint32_t y = 0; y < 8; ++y) {
            for (std::uint32_t x = 0; x < 8; ++x) {
                auto const* f = at(8 + x, 8 + y);
                auto const* t = at(40 + x, 8 + y);
                auto*       o = &out[(y * 8 + x) * 4];
                float       a = t[3] / 255.f;
                for (int c = 0; c < 3; ++c) o[c] = static_cast<std::uint8_t>(f[c] * (1 - a) + t[c] * a);
                o[3] = 255;
            }
        }
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace

AtlasService& AtlasService::instance() {
    static AtlasService s;
    return s;
}

bool AtlasService::start(ServerConfig config, std::filesystem::path const& dataDir) {
    if (mStarted) return true;
    auto level = ll::service::getLevel();
    if (!level) {
        logError("WorldAtlas: no level");
        return false;
    }
    mConfig  = std::move(config);
    std::string worldPath;
    try {
        worldPath = std::filesystem::absolute(
                        std::filesystem::path(const_cast<Core::PathBuffer<std::string>&>(level->getLevelStorage().getFullPath()).get()))
                        .lexically_normal()
                        .generic_string();
    } catch (...) {
    }
    mWorldId = loadOrCreateWorldId(dataDir, worldPath);
    mStore   = std::make_unique<RegionStore>(dataDir / "regions");
    auto n   = mStore->loadIndex();
    logInfo("WorldAtlas: " + std::to_string(n) + " regions on disk, world id " + mWorldId);
    mShared.load(dataDir / "shared-waypoints.json");
    mReplays.load(dataDir / "replay-areas.json");
    mCaveStore = std::make_unique<RegionStore>(dataDir / "caves", 32);
    mCaveStore->loadIndex();
    mLive = std::make_unique<LiveScanner>(*mStore, *mCaveStore, mConfig.scan, [this](int dim) { return activeLayers(dim); });
    mDb   = std::make_unique<DbScanner>(level->getLevelStorage(), *mStore, mConfig.scan.chunksPerSecond);
    mCaves = std::make_unique<CaveBuilder>(level->getLevelStorage(), *mStore, *mCaveStore);
    if (mConfig.scan.enabled) mDb->start(false);
    mStarted = true;
    return true;
}

void AtlasService::stop() {
    if (!mStarted) return;
    if (mDb) mDb->stop();
    if (mCaves) mCaves->stop();
    if (mStore) mStore->flush();
    if (mCaveStore) mCaveStore->flush();
    mCaves.reset();
    mCaveStore.reset();
    mSessions.clear();
    mDb.reset();
    mLive.reset();
    mStore.reset();
    mStarted = false;
}

void AtlasService::enqueueInbound(NetworkIdentifier const& source, std::vector<std::uint8_t> frame) {
    std::lock_guard lock(mInboxMutex);
    if (mInbox.size() > 4096) return; // a flooding client loses frames, not the server
    mInbox.emplace_back(source, std::move(frame));
}

void AtlasService::onDisconnect(NetworkIdentifier const& source) {
    std::lock_guard lock(mInboxMutex);
    mDisconnects.push_back(source);
}

void AtlasService::send(Session& s, proto::Message const& msg) {
    try {
        s.outbox.push_back(proto::encode(msg));
    } catch (std::exception const& e) {
        logWarn(std::string("WorldAtlas: frame not sent: ") + e.what());
    }
}

void AtlasService::handle(NetworkIdentifier const& source, proto::Message const& msg) {
    if (auto const* hello = std::get_if<proto::Hello>(&msg)) {
        auto [sit, isNew] = mSessions.try_emplace(source);
        auto& s           = sit->second;
        bool const known  = !isNew && s.ready;
        s.ready = hello->proto == proto::kVersion;
        s.lang  = proto::helloLang(hello->caps);
        if (s.lang == Lang::Unknown) s.lang = Lang::Japanese; // clients up to 0.1.0 have Japanese screens
        if (!s.ready) return;
        std::uint32_t features = proto::FeatureMap | proto::FeatureSharedWaypoints;
        if (mConfig.players.enabled) features |= proto::FeaturePlayers;
        if (ReplayAreas::beousInstalled()) features |= proto::FeatureReplay | proto::FeatureReplayCam;
        if (auto* p = playerOf(source); mConfig.teleport == "all" || (mConfig.teleport == "op" && p && p->isOperator()))
            features |= proto::FeatureTeleport;
        send(s, proto::HelloAck{proto::kVersion, mWorldId, mConfig.serverName, features});
        if (known && (hello->caps & proto::kHelloCheckOnly)) return; // it has the rest already
        send(s, proto::SharedWaypoints{mShared.all()});
        send(s, proto::ReplayState{mReplays.all()});
        send(s, proto::ReplayCams{mReplays.cams()});
        s.facesSent.clear();
        return;
    }
    auto it = mSessions.find(source);
    if (it == mSessions.end() || !it->second.ready) return;
    auto& s = it->second;

    if (auto const* req = std::get_if<proto::IndexReq>(&msg)) {
        if (req->dim > 2) return;
        send(s, proto::Index{req->dim, mStore->index(req->dim)});
    } else if (auto const* wp = std::get_if<proto::WaypointPut>(&msg)) {
        auto* p = playerOf(source);
        if (!p) return;
        if (mShared.put(wp->waypoint, p->getRealName(), p->isOperator())) broadcast(proto::SharedWaypoints{mShared.all()});
        else send(s, proto::Notice{text(Str::NoticePutRefused, s.lang)});
    } else if (auto const* wd = std::get_if<proto::WaypointDel>(&msg)) {
        auto* p = playerOf(source);
        if (!p) return;
        if (mShared.remove(wd->id, p->getRealName(), p->isOperator())) broadcast(proto::SharedWaypoints{mShared.all()});
        else send(s, proto::Notice{text(Str::NoticeDelRefused, s.lang)});
    } else if (auto const* rs = std::get_if<proto::ReplayStart>(&msg)) {
        auto* p = playerOf(source);
        if (!p) return;
        if (auto err = mReplays.start(*p, rs->area)) send(s, proto::Notice{err->in(s.lang)});
        else {
            send(s, proto::Notice{NoticeText{Str::NoticeStarted, rs->area.name}.in(s.lang)});
            broadcast(proto::ReplayState{mReplays.all()});
            broadcast(proto::ReplayCams{mReplays.cams()});
        }
    } else if (auto const* rc = std::get_if<proto::ReplayCamStart>(&msg)) {
        auto* p = playerOf(source);
        if (!p) return;
        if (auto err = mReplays.startCam(*p, rc->area, rc->cam)) send(s, proto::Notice{err->in(s.lang)});
        else {
            send(s, proto::Notice{NoticeText{Str::NoticeCamStarted, rc->area.name}.in(s.lang)});
            broadcast(proto::ReplayState{mReplays.all()});
            broadcast(proto::ReplayCams{mReplays.cams()});
        }
    } else if (auto const* rp = std::get_if<proto::ReplayStop>(&msg)) {
        auto* p = playerOf(source);
        if (!p) return;
        if (auto err = mReplays.stop(*p, rp->name)) send(s, proto::Notice{err->in(s.lang)});
        else {
            send(s, proto::Notice{NoticeText{Str::NoticeStopped, rp->name}.in(s.lang)});
            broadcast(proto::ReplayState{mReplays.all()});
            broadcast(proto::ReplayCams{mReplays.cams()});
        }
    } else if (auto const* sl = std::get_if<proto::ShareLocation>(&msg)) {
        auto* p = playerOf(source);
        if (!p || sl->dim > 2 || mTick - s.lastShareTick < 40) return; // at most one every 2 s
        s.lastShareTick = mTick;
        static constexpr Str kDims[] = {Str::Overworld, Str::Nether, Str::TheEnd};
        // no formatting codes (U+00A7) or control characters from the client in chat
        std::string label;
        for (std::size_t i = 0; i < sl->label.size() && label.size() < 64; ++i) {
            unsigned char c = static_cast<unsigned char>(sl->label[i]);
            if (c == 0xC2 && i + 1 < sl->label.size() && static_cast<unsigned char>(sl->label[i + 1]) == 0xA7) {
                ++i;
                continue;
            }
            if (c < 0x20 || c == 0x7F) continue;
            label += static_cast<char>(c);
        }
        while (!label.empty() && (static_cast<unsigned char>(label.back()) & 0xC0) == 0x80) label.pop_back(); // cut a split character
        if (!label.empty() && static_cast<unsigned char>(label.back()) >= 0xC0) label.pop_back();
        std::string const line = "\u00a7b[WorldAtlas]\u00a7r " + p->getRealName() + ": " + (label.empty() ? "" : "\u00a7e" + label + "\u00a7r ") + "("
                         + std::to_string(sl->x) + ", " + std::to_string(sl->y) + ", " + std::to_string(sl->z) + ") ";
        if (auto level = ll::service::getLevel())
            level->forEachPlayer([&](Player& other) {
                // the name of the dimension in the language of the player's WorldAtlas, else of their game
                auto const at   = mSessions.find(other.getNetworkIdentifier());
                Lang const lang = at != mSessions.end() && at->second.ready ? at->second.lang : langFromCode(other.getLocaleCode());
                other.sendMessage(line + text(kDims[sl->dim], lang));
                return true;
            });
    } else if (auto const* tp = std::get_if<proto::Teleport>(&msg)) {
        if (tp->dim > 2 || mConfig.teleport == "none") return;
        auto handler = ll::service::getServerNetworkHandler();
        auto* player = handler ? handler->_getServerPlayer(source, SubClientId::PrimaryClient) : nullptr;
        if (!player) return;
        if (mConfig.teleport == "op" && !player->isOperator()) return;
        if (!std::isfinite(tp->x) || !std::isfinite(tp->y) || !std::isfinite(tp->z)) return;
        auto const info = dimensionInfo(tp->dim);
        constexpr float kBorder = 29'999'984.0f;
        float y = std::clamp(tp->y, static_cast<float>(info.minY), static_cast<float>(info.maxY));
        player->teleport(Vec3{std::clamp(tp->x, -kBorder, kBorder), y, std::clamp(tp->z, -kBorder, kBorder)}, DimensionType(tp->dim));
    } else if (auto const* rr = std::get_if<proto::RegionReq>(&msg)) {
        if (rr->dim > 2) return;
        bool const cave = rr->layer != proto::kSurface;
        if (cave) {
            auto const info = dimensionInfo(rr->dim);
            if (rr->layer < info.minSubChunk() || rr->layer >= info.minSubChunk() + info.subChunkCount()) return;
        }
        int n = 0;
        for (auto const& ref : rr->regions) {
            if (++n > mConfig.transfer.maxRegionsPerRequest) break;
            RegionPos pos{rr->dim, ref.x, ref.z};
            auto      rev = mStore->revision(pos);
            if (!rev) {
                send(s, proto::NotFound{rr->dim, ref.x, ref.z, rr->layer});
                continue;
            }
            if (cave) {
                mActiveLayers[{rr->dim, rr->layer}] = mTick;
                mCaves->request(rr->dim, rr->layer, ref.x, ref.z); // fills chunks it lacks from the saved world
                auto caveRev = mCaveStore->revision({proto::caveDim(rr->dim, rr->layer), ref.x, ref.z});
                if (caveRev && *caveRev == ref.rev) { // current: tell the client so it stops asking
                    send(s, proto::RegionDirty{rr->dim, {{ref.x, ref.z, *caveRev}}, rr->layer});
                    continue;
                }
            } else if (*rev == ref.rev) {
                continue; // client is current
            }
            if (s.wanted.size() >= 4096) break; // a client cannot queue the whole world at once
            bool queued = false;
            for (auto const& w : s.wanted) queued = queued || (w.pos == pos && w.layer == rr->layer);
            if (!queued) s.wanted.push_back({pos, rr->layer});
        }
    }
}

::ServerPlayer* AtlasService::playerOf(NetworkIdentifier const& id) const {
    auto handler = ll::service::getServerNetworkHandler();
    return handler ? handler->_getServerPlayer(id, SubClientId::PrimaryClient) : nullptr;
}

void AtlasService::broadcast(proto::Message const& msg) {
    for (auto& [id, s] : mSessions)
        if (s.ready) send(s, msg);
}

void AtlasService::queueRegion(Session& s, RegionPos pos, std::int16_t layer) {
    auto blob = layer == proto::kSurface ? mStore->blob(pos) : mCaveStore->blob({proto::caveDim(pos.dim, layer), pos.x, pos.z});
    if (!blob) {
        send(s, proto::NotFound{static_cast<std::uint8_t>(pos.dim), pos.x, pos.z, layer});
        return;
    }
    RegionPos     hp;
    std::uint32_t rev = 0;
    Region::peekHeader(*blob, hp, rev);
    for (auto& part : proto::splitRegion(static_cast<std::uint8_t>(pos.dim), pos.x, pos.z, rev, *blob, layer)) send(s, part);
}

void AtlasService::drain(NetworkIdentifier const& id, Session& s) {
    std::size_t budget = static_cast<std::size_t>(mConfig.transfer.maxBytesPerTickPerPlayer);
    // Refill the outbox with the next wanted region once the previous one is out.
    if (s.outbox.empty() && !s.wanted.empty()) {
        // the first wanted region that can go now (cave layers wait for the builder)
        for (auto it = s.wanted.begin(); it != s.wanted.end(); ++it) {
            if (it->layer != proto::kSurface && !mCaveStore->revision({proto::caveDim(it->pos.dim, it->layer), it->pos.x, it->pos.z}))
                continue; // the cave layer has no chunk there yet
            auto w = *it;
            s.wanted.erase(it);
            queueRegion(s, w.pos, w.layer);
            break;
        }
    }
    while (!s.outbox.empty()) {
        auto& f = s.outbox.front();
        if (f.size() > budget && budget < static_cast<std::size_t>(mConfig.transfer.maxBytesPerTickPerPlayer)) break;
        budget = f.size() > budget ? 0 : budget - f.size();
        sendFrameToClient(id, std::move(f));
        s.outbox.pop_front();
        if (budget == 0) break;
    }
}

void AtlasService::broadcastPlayers() {
    auto level = ll::service::getLevel();
    if (!level || mSessions.empty()) return;
    proto::Players all;
    level->forEachPlayer([&](Player& p) {
        if (p.isSimulatedPlayer()) return true;
        if (isBeousCamera(p)) return true;
        if (mConfig.players.hideSneaking && p.isSneaking()) return true;
        if (mConfig.players.hideInvisible && p.isInvisible()) return true;
        auto const pos = p.getFeetPos();
        all.players.push_back({p.getUuid().asString(), p.getRealName(), static_cast<std::uint8_t>(static_cast<int>(p.getDimensionId())),
                               pos.x, pos.y, pos.z, p.getRotation().y});
        return true;
    });
    auto handler = ll::service::getServerNetworkHandler();
    for (auto& [id, s] : mSessions) {
        if (!s.ready) continue;
        if (!mConfig.players.sameDimensionOnly) {
            send(s, all);
            continue;
        }
        int dim = -1;
        if (handler) {
            if (auto* sp = handler->_getServerPlayer(id, SubClientId::PrimaryClient))
                dim = static_cast<int>(sp->getDimensionId());
        }
        proto::Players mine;
        for (auto const& p : all.players)
            if (p.dim == dim) mine.players.push_back(p);
        send(s, mine);
    }
}

void AtlasService::sendFaces() {
    auto level = ll::service::getLevel();
    if (!level || mSessions.empty()) return;
    std::set<std::string> online;
    level->forEachPlayer([&](Player& p) {
        if (p.isSimulatedPlayer() || isBeousCamera(p)) return true;
        auto id = p.getUuid().asString();
        online.insert(id);
        if (!mFaces.count(id)) {
            if (auto face = faceOf(p)) mFaces[id] = proto::Face{id, std::move(*face)};
        }
        return true;
    });
    for (auto& [nid, s] : mSessions) {
        if (!s.ready) continue;
        proto::Faces out;
        for (auto const& id : online) {
            auto it = mFaces.find(id);
            if (it == mFaces.end() || s.facesSent.count(id)) continue;
            out.faces.push_back(it->second);
            s.facesSent.insert(id);
            if (out.faces.size() >= 64) break;
        }
        if (!out.faces.empty()) send(s, out);
    }
}

std::vector<int> AtlasService::activeLayers(int dim) const {
    std::vector<int> out;
    for (auto const& [k, t] : mActiveLayers)
        if (k.first == dim && mTick - t < 20 * 120) out.push_back(k.second);
    return out;
}

void AtlasService::broadcastChanged() {
    // cave layers: (virtual dim) -> (dim, layer)
    std::map<std::pair<int, int>, proto::RegionDirty> caveDirty;
    for (auto const& [vdim, ref] : mCaveStore->takeChanged()) {
        int const dim = (vdim - 3) % 3, layer = (vdim - 3) / 3 - 8;
        auto&     d   = caveDirty[{dim, layer}];
        d.dim         = static_cast<std::uint8_t>(dim);
        d.layer       = static_cast<std::int16_t>(layer);
        d.regions.push_back(ref);
    }
    for (auto& [k, d] : caveDirty) broadcast(d);
    auto changed = mStore->takeChanged();
    if (changed.empty() || mSessions.empty()) return;
    for (int dim = 0; dim <= 2; ++dim) {
        proto::RegionDirty d;
        d.dim = static_cast<std::uint8_t>(dim);
        for (auto const& [cd, ref] : changed)
            if (cd == dim) d.regions.push_back(ref);
        if (d.regions.empty()) continue;
        for (auto& [id, s] : mSessions)
            if (s.ready) send(s, d);
    }
}

void AtlasService::tick() {
    if (!mStarted) return;
    auto const t0 = std::chrono::steady_clock::now();
    tickImpl();
    double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    mTickMsSum += ms;
    mTickMsMax = std::max(mTickMsMax, ms);
    if (mTick % 200 == 0) { // a 10 s window
        mTickMsLastAvg = mTickMsSum / 200;
        mTickMsLastMax = mTickMsMax;
        // visible in the server log without running the command (every 10 minutes,
        // or at once when a tick took long)
        if (++mTickReports % 60 == 0 || mTickMsLastMax >= 20.0)
            logInfo("WorldAtlas: tick cost avg " + std::format("{:.3f}", mTickMsLastAvg) + " ms, max " + std::format("{:.2f}", mTickMsLastMax) + " ms (last 10 s)");
        mTickMsSum = mTickMsMax = 0;
    }
}

void AtlasService::tickImpl() {
    ++mTick;
    std::deque<std::pair<NetworkIdentifier, std::vector<std::uint8_t>>> inbox;
    std::deque<NetworkIdentifier>                                       gone;
    {
        std::lock_guard lock(mInboxMutex);
        inbox.swap(mInbox);
        gone.swap(mDisconnects);
    }
    for (auto const& id : gone) mSessions.erase(id);
    for (auto& [id, frame] : inbox) {
        if (auto msg = proto::decode(frame)) handle(id, *msg);
    }

    try {
        mLive->tick(mTick);
    } catch (std::exception const& e) {
        logWarn(std::string("WorldAtlas: live scan error: ") + e.what());
    }
    if (mTick % 20 == 0) broadcastChanged();
    if (mTick % 40 == 0) sendFaces();
    if (mConfig.players.enabled && mTick % static_cast<std::uint64_t>(mConfig.players.intervalTicks) == 0) broadcastPlayers();
    for (auto& [id, s] : mSessions) drain(id, s);
    // Save changed regions a few at a time instead of all at once every minute
    // (encoding and writing a region costs milliseconds on this thread).
    if (mTick % 10 == 0 && mStore->flushSome(1) == 0) mCaveStore->flushSome(1);
    if (mTick % (20 * 600) == 0) {
        mStore->flush();
        mCaveStore->flush();
    }
}

std::string AtlasService::statusText() const {
    if (!mStarted) return "WorldAtlas is not running";
    std::size_t regions = 0;
    for (int d = 0; d <= 2; ++d) regions += mStore->index(d).size();
    return "WorldAtlas: world " + mDb->statusText() + "; " + std::to_string(regions) + " regions; "
         + std::to_string(mSessions.size()) + " connected clients; tick cost avg "
         + std::format("{:.3f}", mTickMsLastAvg) + " ms, max " + std::format("{:.2f}", mTickMsLastMax) + " ms (last 10 s)";
}

void AtlasService::rescan() {
    if (mDb) mDb->start(true);
}

void AtlasService::setPaused(bool paused) {
    if (mDb) mDb->setPaused(paused);
}

} // namespace atlas::server
