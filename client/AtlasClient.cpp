#include "AtlasClient.h"

#include "ClientNet.h"

#include <algorithm>
#include <utility>

namespace atlas::client {

namespace {
constexpr int  kMaxInFlight     = 6;
constexpr auto kRequestTimeout  = std::chrono::seconds(20);
constexpr auto kHelloInterval   = std::chrono::seconds(2);
constexpr int  kHelloAttempts   = 5;
constexpr auto kRecheckEvery    = std::chrono::seconds(30);

bool safeId(std::string const& id) {
    if (id.empty() || id.size() > 64) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; });
}
} // namespace

AtlasClient& AtlasClient::instance() {
    static AtlasClient c;
    return c;
}

void AtlasClient::send(proto::Message const& m) {
    try {
        sendFrameToServer(proto::encode(m));
    } catch (...) {
    }
}

void AtlasClient::onJoin() {
    onLeave();
    mLink       = Link::Waiting;
    mHelloTries = 0;
    mHelloAt    = std::chrono::steady_clock::now() - kHelloInterval;
}

void AtlasClient::onLeave() {
    std::lock_guard lock(mMutex);
    resetWorldLocked();
    mLink    = Link::Offline;
    mRecheck = false;
    mLastDim = -1;
    mSelf    = {};
}

void AtlasClient::resetWorldLocked() {
    if (mStore) mStore->flush();
    if (mCaveStore) mCaveStore->flush();
    mStore.reset();
    mCaveStore.reset();
    mFaces.clear();
    ++mFacesVersion;
    mWantedLayer = proto::kSurface;
    mServerName.clear();
    mWorldId.clear();
    mPlayers.clear();
    mServerIndex.clear();
    mCaveIndex.clear();
    mIndexAsked.clear();
    mWanted.clear();
    mWantedDim = -1;
    mFeatures  = 0;
    mLocal     = false;
    mShared.clear();
    mReplays.clear();
    mReplayCams.clear();
    mNotices.clear();
    mDeath.reset();
    mWasAlive = true;
    mInFlight.clear();
    mUpdated.clear();
    mAssembler.clear();
}

void AtlasClient::onFrame(std::vector<std::uint8_t> const& frame) {
    auto msg = proto::decode(frame);
    if (msg) handle(*msg);
}

void AtlasClient::handle(proto::Message const& m) {
    if (auto const* ack = std::get_if<proto::HelloAck>(&m)) {
        if (ack->proto != proto::kVersion || !safeId(ack->worldId)) return;
        std::lock_guard lock(mMutex);
        mRecheck    = false;
        mLastCheck  = std::chrono::steady_clock::now();
        if (mStore && mLink == Link::Connected && mWorldId == ack->worldId) { // still the same world
            mFeatures   = ack->features;
            mServerName = ack->serverName;
            return;
        }
        resetWorldLocked(); // another server behind the same address (proxy), or first contact
        mFeatures   = ack->features;
        mServerName = ack->serverName;
        mWorldId    = ack->worldId;
        mStore      = std::make_shared<RegionStore>(mCacheRoot / mWorldId, 96);
        mStore->loadIndex();
        mCaveStore = std::make_shared<RegionStore>(mCacheRoot / mWorldId / "caves", 48);
        mCaveStore->loadIndex();
        mLink = Link::Connected;
        return;
    }
    if (mLink != Link::Connected) return;
    std::lock_guard lock(mMutex);
    if (auto const* idx = std::get_if<proto::Index>(&m)) {
        for (auto it = mServerIndex.begin(); it != mServerIndex.end();) {
            it = it->first.dim == idx->dim ? mServerIndex.erase(it) : std::next(it);
        }
        for (auto const& r : idx->regions) mServerIndex[{idx->dim, r.x, r.z}] = r.rev;
    } else if (auto const* dirty = std::get_if<proto::RegionDirty>(&m)) {
        if (dirty->layer != proto::kSurface) {
            for (auto const& r : dirty->regions) {
                RegionPos vpos{proto::caveDim(dirty->dim, dirty->layer), r.x, r.z};
                mCaveIndex[vpos] = r.rev;
                mInFlight.erase(vpos);
            }
        } else {
            for (auto const& r : dirty->regions) mServerIndex[{dirty->dim, r.x, r.z}] = r.rev;
        }
    } else if (auto const* part = std::get_if<proto::RegionPart>(&m)) {
        if (auto blob = mAssembler.feed(*part)) {
            bool const cave  = part->layer != proto::kSurface;
            RegionPos  pos{cave ? proto::caveDim(part->dim, part->layer) : part->dim, part->x, part->z};
            mInFlight.erase(pos);
            auto* store = cave ? mCaveStore.get() : mStore.get();
            if (store && store->putBlob(std::move(*blob))) mUpdated.insert(pos);
        }
    } else if (auto const* nf = std::get_if<proto::NotFound>(&m)) {
        bool const cave = nf->layer != proto::kSurface;
        mInFlight.erase({cave ? proto::caveDim(nf->dim, nf->layer) : nf->dim, nf->x, nf->z});
        mServerIndex.erase({nf->dim, nf->x, nf->z});
    } else if (auto const* pl = std::get_if<proto::Players>(&m)) {
        mPlayers = pl->players;
    } else if (auto const* sw = std::get_if<proto::SharedWaypoints>(&m)) {
        mShared = sw->waypoints;
    } else if (auto const* rs = std::get_if<proto::ReplayState>(&m)) {
        mReplays = rs->areas;
    } else if (auto const* rc = std::get_if<proto::ReplayCams>(&m)) {
        mReplayCams = rc->cams;
    } else if (auto const* no = std::get_if<proto::Notice>(&m)) {
        if (mNotices.size() < 16) mNotices.push_back(no->text);
    } else if (auto const* fc = std::get_if<proto::Faces>(&m)) {
        for (auto const& f : fc->faces) mFaces[f.id] = f.rgba;
        ++mFacesVersion;
    }
}

void AtlasClient::tick(LocalPlayer const& self) {
    {
        std::lock_guard lock(mMutex);
        mSelf = self;
        if (self.valid && mWasAlive && !self.alive) mDeath = self;
        if (self.valid) mWasAlive = self.alive;
    }
    auto const now = std::chrono::steady_clock::now();
    if (mLink == Link::Connected || mLink == Link::NoServer) {
        bool dimChanged = self.valid && mLastDim >= 0 && self.dim != mLastDim;
        if (self.valid) mLastDim = self.dim;
        bool periodic = mLink == Link::Connected && now - mLastCheck >= kRecheckEvery;
        if ((dimChanged || periodic) && !mRecheck) {
            mRecheck      = true;
            mRecheckTries = 0;
            mRecheckAt    = now - kHelloInterval;
        }
        if (mRecheck && now - mRecheckAt >= kHelloInterval) {
            if (mRecheckTries++ >= kHelloAttempts) {
                // no WorldAtlas here (anymore): drop the other server's map
                mRecheck   = false;
                mLastCheck = now;
                if (mLink == Link::Connected) {
                    std::lock_guard lock(mMutex);
                    resetWorldLocked();
                    mLink = Link::NoServer;
                }
            } else {
                mRecheckAt = now;
                send(proto::Hello{proto::kVersion, (mLink == Link::Connected ? proto::kHelloCheckOnly : 0u) | proto::helloLangBits(language())});
            }
        }
    }
    if (mLink == Link::Waiting && now - mHelloAt >= kHelloInterval) {
        if (mHelloTries++ >= kHelloAttempts) {
            mLink = Link::NoServer;
            return;
        }
        mHelloAt = now;
        send(proto::Hello{proto::kVersion, proto::helloLangBits(language())});
        return;
    }
    if (mLink != Link::Connected) return;

    // Ask for the index of the player's dimension once (pushes keep it current).
    std::vector<int> askIndex;
    {
        std::lock_guard lock(mMutex);
        for (int d : {self.valid ? self.dim : -1, mWantedDim}) {
            if (d < 0 || d > 2 || mIndexAsked.count(d)) continue;
            mIndexAsked.insert(d);
            askIndex.push_back(d);
        }
    }
    for (int d : askIndex) send(proto::IndexReq{static_cast<std::uint8_t>(d)});
    requestMissing();
}

void AtlasClient::requestMissing() {
    std::map<int, proto::RegionReq> reqs;
    {
        std::lock_guard lock(mMutex);
        if (!mStore) return;
        auto const now = std::chrono::steady_clock::now();
        for (auto it = mInFlight.begin(); it != mInFlight.end();)
            it = (now - it->second > kRequestTimeout) ? mInFlight.erase(it) : std::next(it);
        bool const cave = mWantedLayer != proto::kSurface;
        for (auto const& pos : mWanted) {
            if (static_cast<int>(mInFlight.size()) >= kMaxInFlight) break;
            auto s = mServerIndex.find(pos);
            if (s == mServerIndex.end()) continue;
            RegionPos key = cave ? RegionPos{proto::caveDim(pos.dim, mWantedLayer), pos.x, pos.z} : pos;
            if (mInFlight.count(key)) continue;
            auto have = (cave ? mCaveStore.get() : mStore.get())->revision(key);
            if (cave) {
                // cave layers have revisions of their own, learnt from change notices
                auto known = mCaveIndex.find(key);
                if (known != mCaveIndex.end() && have && *have == known->second) continue;
            } else if (have && *have == s->second) {
                continue;
            }
            auto& r = reqs[pos.dim];
            r.dim   = static_cast<std::uint8_t>(pos.dim);
            r.layer = static_cast<std::int16_t>(mWantedLayer);
            r.regions.push_back({pos.x, pos.z, have.value_or(0)});
            mInFlight[key] = now;
        }
    }
    for (auto const& [dim, r] : reqs) send(r);
}

std::vector<proto::SharedWaypoint> AtlasClient::sharedWaypoints() const {
    std::lock_guard lock(mMutex);
    return mShared;
}

std::vector<proto::ReplayArea> AtlasClient::replayAreas() const {
    std::lock_guard lock(mMutex);
    return mReplays;
}

std::vector<proto::ReplayCam> AtlasClient::replayCams() const {
    std::lock_guard lock(mMutex);
    return mReplayCams;
}

std::vector<std::string> AtlasClient::takeNotices() {
    std::lock_guard lock(mMutex);
    return std::exchange(mNotices, {});
}

std::optional<LocalPlayer> AtlasClient::takeDeath() {
    std::lock_guard lock(mMutex);
    return std::exchange(mDeath, std::nullopt);
}

std::string AtlasClient::serverName() const {
    std::lock_guard lock(mMutex);
    return mServerName;
}

std::string AtlasClient::worldId() const {
    std::lock_guard lock(mMutex);
    return mWorldId;
}

LocalPlayer AtlasClient::self() const {
    std::lock_guard lock(mMutex);
    return mSelf;
}

std::vector<proto::PlayerInfo> AtlasClient::players() const {
    std::lock_guard lock(mMutex);
    return mPlayers;
}

void AtlasClient::want(int dim, std::vector<RegionPos> regions, int layer) {
    std::lock_guard lock(mMutex);
    mWanted      = std::move(regions);
    mWantedDim   = dim;
    mWantedLayer = layer;
}

void AtlasClient::openLocal(std::string const& id) {
    if (!safeId(id)) return;
    std::lock_guard lock(mMutex);
    if (mLink != Link::NoServer) return;
    if (mStore && mLocal && mWorldId == id) return;
    resetWorldLocked();
    mWorldId   = id;
    mStore     = std::make_shared<RegionStore>(mCacheRoot / mWorldId, 96);
    mStore->loadIndex();
    mCaveStore = std::make_shared<RegionStore>(mCacheRoot / mWorldId / "caves", 48);
    mCaveStore->loadIndex();
    mLocal     = true;
}

void AtlasClient::markUpdated(RegionPos pos) {
    std::lock_guard lock(mMutex);
    mUpdated.insert(pos);
}

int AtlasClient::wantedLayer(int dim) const {
    std::lock_guard lock(mMutex);
    return mWantedDim == dim ? mWantedLayer : proto::kSurface;
}

std::map<std::string, std::vector<std::uint8_t>> AtlasClient::faces() const {
    std::lock_guard lock(mMutex);
    return mFaces;
}

void AtlasClient::requestTeleport(int dim, float x, float y, float z) {
    if (mLink != Link::Connected) return;
    send(proto::Teleport{static_cast<std::uint8_t>(dim), x, y, z});
}

std::vector<RegionPos> AtlasClient::takeUpdated() {
    std::lock_guard        lock(mMutex);
    std::vector<RegionPos> out(mUpdated.begin(), mUpdated.end());
    mUpdated.clear();
    return out;
}

bool AtlasClient::serverHas(RegionPos pos) const {
    std::lock_guard lock(mMutex);
    return mServerIndex.count(pos) != 0;
}

std::size_t AtlasClient::serverRegionCount(int dim) const {
    std::lock_guard lock(mMutex);
    if (mLocal && mStore) return mStore->index(dim).size();
    std::size_t     n = 0;
    for (auto const& [pos, rev] : mServerIndex) n += pos.dim == dim;
    return n;
}

} // namespace atlas::client
