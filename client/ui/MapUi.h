#pragma once
// The WorldAtlas screens, drawn with ImGui on the render thread. The world map
// follows the layout and controls of Xaero's World Map (own implementation and
// drawings, Minecraft-style widgets from McGui): coordinates and biome at the top,
// settings top left, map buttons down the right edge, the waypoint list beside
// them, go-to / dimension / cave / info bottom left. Dialogs are full screens.

#include "atlas/Protocol.h"
#include "atlas/Strings.h"
#include "gfx/Export.h"
#include "gfx/TileCache.h"
#include "ui/Settings.h"
#include "ui/Waypoints.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <tuple>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct ImDrawList;
struct ImVec2;
struct ID3D11ShaderResourceView;

namespace atlas::client {

class MapUi {
public:
    static MapUi& instance();

    void setDataRoot(std::filesystem::path root);

    // Client thread (LeviLamina input events). Return true when the input was used.
    bool onKey(int vk, bool down, bool inGame);
    bool press(int vk, bool ctrl); // what a key does while playing; any thread
    void onMouse(int button, int data); // button: 1 left, 2 right, 3 middle, 4 wheel
    // Render thread.
    void frame();
    void onWorldLeft() { mLeaveRequested = true; }
    void stopWorkers() { mTiles.stopWorkers(); }

    // Any thread: a WorldAtlas screen owns mouse and keyboard.
    [[nodiscard]] bool capturing() const { return mCapturing.load(); }
    // Any thread: a look at the settings, and a change that is made and saved with the next frame.
    [[nodiscard]] Settings const& settings() const { return mSettings; }
    void openSettings() { mOpenSettings = true; }
    std::atomic<bool> mGameMenuOpen{false};
    // A game screen is open (told every frame: the client does not tick while the game is paused).
    void setGameMenuOpen(bool open) { mGameMenuOpen = open; }
    void changeSettings(std::function<void(Settings&)> change);
    [[nodiscard]] bool mapsWithoutServer() const { return mSettings.localMap; }
    // Any thread: the language the game is set to (used when the setting is automatic).
    void setGameLanguage(Lang lang) { mGameLang = lang; }

private:
    struct View {
        double cx = 0, cz = 0; // world block at the screen center
        float  scale = 1.0f;   // screen pixels per block
        int    dim   = 0;
        bool   followSelf = true;
    };
    // A waypoint as drawn and listed: a local one or one shared through the server.
    struct WpView {
        Waypoint      w;
        bool          shared   = false;
        std::size_t   index    = 0; // local index
        std::uint32_t sharedId = 0;
        std::string   owner;
    };
    struct Editor {
        bool          open = false;
        int           index = -1;      // local waypoint being edited, -1 = none
        std::uint32_t sharedId = 0;    // shared waypoint being edited, 0 = none
        char          name[96]{};
        char          initials[8]{};
        int           x = 0, y = 64, z = 0, dim = 0;
        std::uint32_t color = 0xFF3030;
        bool          shared = false;
    };
    struct ReplayDialog {
        bool open = false;
        char name[16]{};
        char title[96]{};
        int  dim = 0, x1 = 0, z1 = 0, x2 = 0, z2 = 0;
        bool  cam = false; // one Beous camera (`/beous cam`) instead of a grid
        float cx = 0, cy = 0, cz = 0;
        int   radius = 8;
    };
    enum class Target { Ground, Waypoint, Replay, Player };
    struct Toast {
        std::string                           text;
        std::chrono::steady_clock::time_point until;
    };

    void drawWorldMap();
    void drawMinimap();
    void drawWorldWaypoints();
    float gameFov();
    void drawWaypointMenu();
    void drawEditor();
    void drawSettings();
    void drawHelp();
    void drawReplayDialog();
    void selBounds(int c[4]) const; // the area being picked, in chunks
    void openReplayDialog();
    // Turned on in the settings, and the server says it has Beous.
    [[nodiscard]] bool beousOn() const;
    void cancelReplaySelect() { mReplaySelect = mHasSel = false, mSelDrag = 0; }
    void drawToasts(float y);
    void drawTerrain(ImDrawList* dl, float x0, float y0, float x1, float y1, double cx, double cz, float scale, int dim, int layer, bool request);
    // While > 0, drawTerrain keeps to this circle (the round minimap).
    float  mTerrainCircleX = 0, mTerrainCircleY = 0;
    float  mTerrainCircleR = 0;
    // proto::kSurface, or the cave layer to show for this dimension (cave mode, player height).
    int  activeLayer(int dim);
    void syncFaces();
    // Draws a player's face (or an arrow when the face is unknown).
    void drawPlayer(ImDrawList* dl, ImVec2 p, float size, std::string const& id, float yaw);
    void openEditorNew(int x, int y, int z, int dim);
    void openEditorFor(WpView const& v);
    void teleport(int dim, double x, double y, double z);
    void toast(std::string text);
    void handleKey(int key);
    void syncWorld();
    std::vector<WpView> waypointViews() const;

    std::filesystem::path mDataRoot;
    TileCache             mTiles;
    Waypoints             mWaypoints;
    Settings              mSettings;
    MapExport             mExport;
    std::string           mWorld;
    View                  mView;
    Editor                mEditor;
    ReplayDialog          mReplay;
    bool                  mMapOpen      = false;
    bool                  mMenuOpen     = false;
    bool                  mSettingsOpen = false;
    bool                  mHelpOpen     = false;
    bool                  mReplaySelect = false; // picking a Beous area (or camera) on the map
    bool                  mReplayCam    = false; // ... one camera (`cam`) rather than a grid
    bool                  mHasSel       = false; // it is on the map and can be adjusted
    int                   mSelC[4]{};            // grid: chunks x1, z1, x2, z2 (inclusive)
    int                   mCamCX = 0, mCamCZ = 0, mCamR = 8; // camera: its chunk and radius in chunks
    // what the left drag changes: 1 a new area, 2 moves it, else edges (4 W, 8 E, 16 N, 32 S)
    int                   mSelDrag = 0;
    int                   mDragCX = 0, mDragCZ = 0, mDragOrig[4]{};
    bool                  mDragging     = false;
    Target                mCtxTarget = Target::Ground;
    double                mCtxX = 0, mCtxZ = 0;
    int                   mCtxY = 64;
    std::optional<WpView> mCtxWaypoint;
    std::string           mCtxReplay;
    std::optional<proto::PlayerInfo> mCtxPlayer;
    bool                  mDeleteArmed = false; // the second click on the delete row deletes
    bool                  mResetArmed  = false;
    int                   mSettingsPage    = 0;
    int                   mSettingsSection = 0; // 0: all, else the n-th
    char                  mSettingsSearch[64]{};
    bool                  mOpenCtx     = false; // open the right-click menu in the map window
    bool                  mEditorFocus = false; // focus the first field of a screen that just opened
    bool                  mGotoOpen    = false;
    bool                  mGotoFocus   = false;
    char                  mGotoBuf[48]{};
    float                 mPanelX0 = 0, mPanelX1 = 0; // the waypoint list on the map
    std::deque<std::tuple<int, float, float>> mTrail; // footsteps: dim, x, z
    std::chrono::steady_clock::time_point     mTrailAt{};
    int                   mMenuSelected = -1;
    char                  mMenuFilter[64]{};
    std::vector<Toast>    mToasts;
    int                   mRequestTick = 0;

    std::atomic<bool> mCapturing{false};
    std::atomic<Lang> mGameLang{Lang::Unknown};
    std::atomic<bool> mToggleMap{false};
    std::atomic<bool> mToggleMenu{false};
    std::atomic<bool> mOpenSettings{false};
    std::atomic<unsigned long long> mClosedAt{0}; // GetTickCount64 when the last screen closed
    std::atomic<bool> mNewAtSelf{false};
    std::atomic<bool> mToggleMinimap{false};
    float             mFov = 70.f;
    std::chrono::steady_clock::time_point mFovReadAt{};
    bool              mEscWasDown = false;
    bool              mMapHovered = false; // last frame: the mouse was on the map itself
    std::atomic<bool> mLeaveRequested{false};
    std::atomic<bool> mTextInput{false};
    std::mutex        mKeyMutex;
    std::mutex        mChangeMutex;
    std::vector<std::function<void(Settings&)>> mChanges;
    std::vector<int>  mPendingKeys;
    std::vector<int>  mPendingFieldKeys;
    std::unordered_map<int, std::chrono::steady_clock::time_point> mKeyHandledAt;
    std::atomic<int>  mPendingWheel{0};
    std::atomic<int>  mButtonState{0};
    int               mAppliedButtons = 0;
    int               mWin32WheelAge  = 1000;
    bool              mLoggedOpen     = false;
    int               mLayerOffset    = 0; // PageUp / PageDown in cave mode
    std::uint32_t     mFacesVersion   = ~0u;
    std::unordered_map<std::string, struct ID3D11ShaderResourceView*> mFaceTextures;
};

} // namespace atlas::client
