#pragma once
// Owns the server side: region store, scanners, client sessions and the
// player-position broadcast. Everything except `enqueueInbound` runs on the
// server thread (from the level tick).

#include "CaveBuilder.h"
#include "DbScanner.h"
#include "LiveScanner.h"
#include "ServerConfig.h"
#include "Sharing.h"

#include "atlas/Protocol.h"
#include "atlas/RegionStore.h"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "mc/network/NetworkIdentifier.h"

class ServerPlayer;

namespace atlas::server {

class AtlasService {
public:
    static AtlasService& instance();

    bool start(ServerConfig config, std::filesystem::path const& dataDir);
    void stop();

    // Network thread: copy the frame for the next tick.
    void enqueueInbound(NetworkIdentifier const& source, std::vector<std::uint8_t> frame);
    void onDisconnect(NetworkIdentifier const& source);
    void onBlockChanged(int dim, int x, int z) { if (mLive) mLive->markDirty(dim, x, z); }
    void tick();
    void tickImpl();

    // Commands.
    [[nodiscard]] std::string statusText() const;
    void rescan();
    void setPaused(bool paused);

private:
    struct Session {
        bool                                     ready = false;
        std::deque<std::vector<std::uint8_t>>    outbox;
        struct Want {
            RegionPos    pos;
            std::int16_t layer;
        };
        std::deque<Want>      wanted; // regions requested, served in order (cave layers once built)
        std::set<std::string> facesSent;
        std::uint64_t         lastShareTick = 0;
        Lang                  lang = Lang::Japanese; // for notices; from the last Hello
    };

    void handle(NetworkIdentifier const& source, proto::Message const& msg);
    void send(Session& s, proto::Message const& msg);
    void queueRegion(Session& s, RegionPos pos, std::int16_t layer);
    void sendFaces();
    void broadcastPlayers();
    void broadcastChanged();
    void drain(NetworkIdentifier const& id, Session& s);
    void broadcast(proto::Message const& msg);
    ::ServerPlayer* playerOf(NetworkIdentifier const& id) const;

    ServerConfig                                    mConfig;
    std::string                                     mWorldId;
    std::unique_ptr<RegionStore>                    mStore;
    std::unique_ptr<DbScanner>                      mDb;
    std::unique_ptr<LiveScanner>                    mLive;
    std::unique_ptr<RegionStore>                    mCaveStore;
    std::unique_ptr<CaveBuilder>                    mCaves;
    std::map<std::string, proto::Face>              mFaces; // uuid -> face
    std::map<std::pair<int, int>, std::uint64_t>    mActiveLayers; // (dim, cave layer) -> last request tick
    std::vector<int> activeLayers(int dim) const;
    SharedWaypointStore                             mShared;
    ReplayAreas                                     mReplays;
    std::unordered_map<NetworkIdentifier, Session>  mSessions;
    std::mutex                                      mInboxMutex;
    std::deque<std::pair<NetworkIdentifier, std::vector<std::uint8_t>>> mInbox;
    std::deque<NetworkIdentifier>                   mDisconnects;
    std::uint64_t                                   mTick = 0;
    double                                          mTickMsSum = 0, mTickMsMax = 0, mTickMsLastAvg = 0, mTickMsLastMax = 0;
    std::uint64_t                                   mTickReports = 0;
    bool                                            mStarted = false;
};

} // namespace atlas::server
