#pragma once
// Client side of the protocol: handshake, server region index, downloads into
// the on-disk cache, and the latest player positions. Network/tick calls run on
// the client thread; the render thread reads through the locked accessors.

#include "atlas/Protocol.h"
#include "atlas/RegionStore.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace atlas::client {

struct LocalPlayer {
    bool  valid = false;
    int   dim   = 0;
    float x = 0, y = 0, z = 0, yaw = 0;
    bool        inMenu = false; // a game screen (pause, inventory, chat) is open
    bool        alive  = true;
    bool        underRoof = false; // rock or a building above the head (not trees)
    int         biome     = -1;    // the game's biome id where the player stands (-1: not known)
    std::string name;
};

enum class Link { Offline, Waiting, Connected, NoServer };

class AtlasClient {
public:
    static AtlasClient& instance();

    void setCacheRoot(std::filesystem::path root) { mCacheRoot = std::move(root); }

    // Client thread.
    void onJoin();
    void onLeave();
    void onFrame(std::vector<std::uint8_t> const& frame);
    void tick(LocalPlayer const& self);

    // Render thread.
    [[nodiscard]] Link                               link() const { return mLink.load(); }
    [[nodiscard]] std::string                        serverName() const;
    [[nodiscard]] LocalPlayer                        self() const;
    [[nodiscard]] std::vector<proto::PlayerInfo>     players() const;
    [[nodiscard]] RegionStore*                       store() { return mStore.get(); }
    // Cave layers, stored under proto::caveDim(dim, layer).
    [[nodiscard]] RegionStore*                       caveStore() { return mCaveStore.get(); }
    // The same, kept alive for whoever holds it (map shading threads).
    [[nodiscard]] std::shared_ptr<RegionStore>       storeRef(bool cave) {
        std::lock_guard lock(mMutex);
        return cave ? mCaveStore : mStore;
    }
    // Regions the view needs (by priority); the client thread requests them.
    // `regions` are surface positions; `layer` is proto::kSurface or a cave layer.
    void want(int dim, std::vector<RegionPos> regions, int layer = proto::kSurface);
    // Regions whose cached data changed since the last call (texture refresh).
    std::vector<RegionPos> takeUpdated();
    // The server's index for a dimension: does a region exist there at all?
    [[nodiscard]] bool serverHas(RegionPos pos) const;
    [[nodiscard]] std::size_t serverRegionCount(int dim) const;
    [[nodiscard]] std::string worldId() const;
    void requestTeleport(int dim, float x, float y, float z);
    [[nodiscard]] std::uint32_t features() const { return mFeatures.load(); }
    [[nodiscard]] std::vector<proto::SharedWaypoint> sharedWaypoints() const;
    [[nodiscard]] std::vector<proto::ReplayArea>     replayAreas() const;
    [[nodiscard]] std::vector<proto::ReplayCam>      replayCams() const;
    std::vector<std::string>                         takeNotices();
    // Where the local player last died (consumed once).
    std::optional<LocalPlayer>                       takeDeath();
    void putShared(proto::SharedWaypoint const& w) { send(proto::WaypointPut{w}); }
    void deleteShared(std::uint32_t id) { send(proto::WaypointDel{id}); }
    void startReplay(proto::ReplayArea const& a) { send(proto::ReplayStart{a}); }
    void startReplayCam(proto::ReplayArea const& a, proto::ReplayCam const& c) { send(proto::ReplayCamStart{a, c}); }
    void stopReplay(std::string const& name) { send(proto::ReplayStop{name}); }
    void shareLocation(int dim, int x, int y, int z, std::string label) {
        send(proto::ShareLocation{static_cast<std::uint8_t>(dim), x, y, z, std::move(label)});
    }
    // Player faces (8x8 RGBA) by uuid; the version changes when a face arrives.
    // No WorldAtlas on this server: the client makes its own map of what it loads.
    // Opens (or keeps) the local cache for `id`; ignored while a server map is in use.
    void openLocal(std::string const& id);
    [[nodiscard]] bool isLocal() const { return mLocal.load(); }
    void markUpdated(RegionPos pos);
    // The cave layer the map is showing for `dim` (proto::kSurface when none).
    [[nodiscard]] int wantedLayer(int dim) const;
    [[nodiscard]] std::map<std::string, std::vector<std::uint8_t>> faces() const;
    [[nodiscard]] std::uint32_t facesVersion() const { return mFacesVersion.load(); }

private:
    void send(proto::Message const& m);
    void handle(proto::Message const& m);
    void resetWorldLocked(); // forgets everything that belongs to the current server's world
    void requestMissing();

    std::filesystem::path                 mCacheRoot;
    std::shared_ptr<RegionStore>          mStore;
    std::shared_ptr<RegionStore>          mCaveStore;
    std::atomic<Link>                     mLink{Link::Offline};
    std::chrono::steady_clock::time_point mHelloAt;
    int                                   mHelloTries = 0;
    // Proxies (WaterdogPE etc.) move a player to another server without a
    // new join, so the client asks again which world it is on: after a dimension
    // change and every half minute.
    bool                                  mRecheck = false;
    int                                   mRecheckTries = 0;
    std::chrono::steady_clock::time_point mRecheckAt;
    std::chrono::steady_clock::time_point mLastCheck;
    int                                   mLastDim = -1;

    mutable std::mutex                                       mMutex;
    std::string                                              mServerName;
    std::string                                              mWorldId;
    LocalPlayer                                              mSelf;
    std::vector<proto::PlayerInfo>                           mPlayers;
    std::map<RegionPos, std::uint32_t>                       mServerIndex; // pos -> server revision
    std::map<RegionPos, std::uint32_t>                       mCaveIndex;   // caveDim pos -> server revision (from change notices)
    std::set<int>                                            mIndexAsked;
    std::vector<RegionPos>                                   mWanted;
    int                                                      mWantedDim = -1;
    int                                                      mWantedLayer = proto::kSurface;
    std::map<std::string, std::vector<std::uint8_t>>         mFaces;
    std::atomic<std::uint32_t>                               mFacesVersion{0};
    std::map<RegionPos, std::chrono::steady_clock::time_point> mInFlight;
    std::set<RegionPos>                                      mUpdated;
    proto::PartAssembler                                     mAssembler;
    std::atomic<std::uint32_t>                               mFeatures{0};
    std::atomic<bool>                                        mLocal{false};
    std::vector<proto::SharedWaypoint>                       mShared;
    std::vector<proto::ReplayArea>                           mReplays;
    std::vector<proto::ReplayCam>                            mReplayCams;
    std::vector<std::string>                                 mNotices;
    std::optional<LocalPlayer>                               mDeath;
    bool                                                     mWasAlive = true;
};

} // namespace atlas::client
