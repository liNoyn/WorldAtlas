<p align="left">
  <a href="README.ja.md">日本語</a> &nbsp;·&nbsp; <a href="README.zh-CN.md">简体中文</a>
</p>

# WorldAtlas for LeviLamina

<p align="center"><img src="assets/icon.png" width="128" alt="WorldAtlas for LeviLamina"></p>

**Version 0.4.0** · **Author: Noyn** · **Windows x64** · **Minecraft 1.26.60**

A world map and minimap for Minecraft Bedrock Edition, built as a LeviLamina client mod with an optional server mod.
With the server mod, the server draws the map from the saved world and shares it, so players can also see
places they have never visited and where other players are.

## Table of Contents

1. [Features](#features)
2. [Installation](#installation)
3. [Usage](#usage)
4. [Server-side mod (WorldAtlasServer)](#server-side-mod-worldatlasserver)
5. [Building](#building)
6. [Acknowledgments](#acknowledgments)
7. [License](#license)

## Features

- **World map**: full screen, with panning, zoom (down to 1/16), jump to coordinates, a chunk grid and
  PNG export of a whole dimension. Block colors come from the game's textures and biome colors,
  so a resource pack changes the map too. Slope shading (2D / 3D), depth shading and water opacity are configurable.
- **Maps without the server mod**: in singleplayer and on servers without WorldAtlasServer, the client maps the
  chunks the game loads and saves them per world.
- **Minimap**: square or round, with N / E / S / W, coordinates, the biome name and an optional chunk grid.
  Size, zoom and corner are configurable.
- **Cave mode**: switches to a map of the current height when you are under rock or a building.
- **Waypoints**: create, edit, hide, filter and teleport. Shown on the maps and in the world with name and distance.
  Temporary waypoints disappear on arrival, and death points are recorded automatically.
- **Footsteps**: the path you walked recently.
- **Java Edition look**: the screens have grey stone buttons and the letters of the game's own menus.
- **Languages**: English, Japanese and Simplified Chinese. WorldAtlas follows the game's language, and you can also choose one yourself.
- **Works with other mods**: with [Harness](https://github.com/liNoyn/Harness) installed, block colors also come from the block pictures
  other mods offer (contract `harness.block-textures.v1`), and other mods can see its keys
  and see and change its settings.
  WorldAtlas does not need Harness.
  In [ModMenu](https://github.com/liNoyn/ModMenu) and [ModMenuBE](https://github.com/AFAlimru/ModMenuBE), the Config button opens WorldAtlas's own settings, on the title screen too.

With WorldAtlasServer on the server:

- **The whole saved world** on the map, including places nobody has visited since the mod was installed.
- **Other players** with their skin's face, their position and direction.
- **Shared waypoints** for everyone on the server, and sharing a place in chat.
- **Teleport** from the map to a place or a player (operators only by default).
- **Beous recording**: if the Beous replay mod is installed on the server, turn on **Beous recording** in the settings, then pick an area or place a camera on the map and start recording. The setting only appears on servers that have Beous, and is off at first.

## Installation

Download the zip files from [Releases](https://github.com/liNoyn/WorldAtlas/releases) and extract the folder inside.

| File | Extract to | Needed |
|---|---|---|
| `WorldAtlas-*-client.zip` | the game's `mods/` (LeviLamina client) | Yes |
| `WorldAtlasServer-*-server.zip` | the Bedrock Dedicated Server's `mods/` (LeviLamina server) | Optional |

Checked with LeviLamina 26.60.8 (client) and Bedrock Dedicated Server 1.26.60.6 with LeviLamina 26.60.0 (server).

## Usage

| Action | Key |
|---|---|
| Open / close the world map | `M` |
| Waypoint list | `U` |
| New waypoint at your position | `B` |
| Show / hide the minimap | `Ctrl + M` |

On the world map:

| Action | Key |
|---|---|
| Move | Left drag, `WASD`, arrow keys |
| Zoom | Wheel, `+` / `-` |
| Menu (waypoint, teleport, copy coordinates, recording) | Right click |
| Back to your position | `Space` |
| Chunk grid | `G` |
| Cave mode / cave height | `C` / `PageUp`, `PageDown` |
| Close | `Esc` |

The settings are behind the gear icon at the top left of the map. The language is on its last page.
On **Auto**, WorldAtlas uses the game's language, and English when it does not have that language.
Maps, waypoints and settings are saved in `mods/WorldAtlas/data/`.

## Server-side mod (WorldAtlasServer)

On the first start, the server draws the whole saved world in the background. After that it keeps the
area around players up to date. Players without the client mod can join as usual.

The settings are in `mods/WorldAtlasServer/config/config.json` (created on the first start):

| Option | Meaning |
|---|---|
| `scan.chunksPerSecond` (64) | Speed of the first full drawing. Lower it on a busy server |
| `scan.liveRadiusChunks`, `liveIntervalSeconds`, `liveRescanSeconds` | Range and interval of the updates around players |
| `scan.liveChunksPerTick`, `liveBudgetMs` (2 / 2.0 ms) | Most chunks and time spent on those updates per tick |
| `transfer.maxBytesPerTickPerPlayer` (65536) | Bandwidth limit per player. Lower it on a slow uplink |
| `players.enabled`, `sameDimensionOnly`, `hideSneaking`, `hideInvisible` | Whose positions are shared |
| `teleport` (`op`) | Who may teleport from the map: `op`, `all` or `none` |
| `serverName` | Name shown to the clients |

Commands (operators): `/atlas status`, `/atlas rescan`, `/atlas pause`, `/atlas resume`

**Behind a proxy (WaterdogPE etc.)**: each backend server has its own map and world ID. The client checks
which world it is in after a dimension change and every 30 seconds, and switches maps when you move to another server.

**Copying a server**: the world ID is tied to the world folder. If the `mods` folder is copied to another server, or the
server folder is moved, the old data is moved to `data/previous-<ID>/` and a new map is drawn.

The file format and protocol are described in [docs/DESIGN.md](docs/DESIGN.md).

## Building

[xmake](https://xmake.io), LLVM (clang-cl) and Visual Studio 2022 Build Tools are required.

Client (output in `bin/WorldAtlas/`):

```powershell
xmake f -c -p windows -a x64 -m release --target_type=client --vs=2022 -y
```

```powershell
xmake build WorldAtlas
```

Server (output in `bin/WorldAtlasServer/`):

```powershell
xmake f -c -p windows -a x64 -m release --target_type=server --vs=2022 -y
```

```powershell
xmake build WorldAtlasServer
```

Tests of the shared core:

```powershell
xmake build AtlasCoreTests
```

```powershell
xmake run AtlasCoreTests
```

## Acknowledgments

- [Xaero's World Map](https://www.curseforge.com/minecraft/mc-mods/xaeros-world-map) by xaero96: the model for the controls and screen layout. No code or assets are used.
- [CoralMap](https://github.com/CoralFans-Dev/CoralMap) by CoralFans (CC0-1.0): `client/gfx/DX11Hook.cpp` is adapted from its DirectX 11 hook. Also a reference for drawing water and shading.
- [Lamium](https://github.com/amatouhake/Lamium) by amatouhake (LGPL-3.0): its design notes on storing maps and the idea of in-world waypoints.
- [LeviLamina](https://github.com/LiteLDev/LeviLamina) by LiteLDev: the mod loader and build tools.
- [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause), [stb](https://github.com/nothings/stb) (MIT / public domain), [zlib](https://zlib.net/) (Zlib) and [JSON for Modern C++](https://github.com/nlohmann/json) (MIT): libraries built into the mods.

See [NOTICE.md](NOTICE.md) for the third-party licenses.

## License

**LGPL-3.0-only** ([LICENSE](LICENSE), [COPYING](COPYING)).

Minecraft is a trademark of Mojang Studios. This project is not affiliated with Mojang, Microsoft or the author of Xaero's World Map.
