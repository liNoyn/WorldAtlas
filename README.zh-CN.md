<p align="left">
  <a href="README.md">English</a> &nbsp;·&nbsp; <a href="README.ja.md">日本語</a>
</p>

# WorldAtlas for LeviLamina

<p align="center"><img src="assets/icon.png" width="128" alt="WorldAtlas for LeviLamina"></p>

**Version 0.4.0** · **Author: Noyn** · **Windows x64** · **Minecraft 1.26.60**

面向 Minecraft **基岩版**的世界地图与小地图，是一个 LeviLamina 客户端模组，并可选配服务端模组。
安装服务端模组后，服务器会根据存档绘制地图并分享给玩家，因此没有去过的地方和其他玩家的位置也能看到。

## 目录

1. [功能](#功能)
2. [安装](#安装)
3. [使用方法](#使用方法)
4. [服务端模组 (WorldAtlasServer)](#服务端模组-worldatlasserver)
5. [构建](#构建)
6. [致谢](#致谢)
7. [许可证](#许可证)

## 功能

- **世界地图**：全屏地图，支持平移、缩放（最小 1/16 倍）、跳转到坐标、区块网格，以及将整个维度导出为 PNG。
  方块颜色取自游戏材质和生物群系颜色，更换资源包后地图颜色也会随之改变。可设置坡度阴影（2D / 3D）、深度阴影和水的不透明度。
- **没有服务端模组也能绘制地图**：在单人游戏或没有 WorldAtlasServer 的服务器中，客户端会把游戏加载的区块绘制成地图，并按世界分别保存。
- **小地图**：方形或圆形，显示 N / E / S / W、坐标和生物群系名称，也可显示区块网格。大小、缩放和位置（四角）均可设置。
- **洞穴模式**：进入岩石或建筑物下方时，自动切换到当前高度的地图。
- **路径点**：创建、编辑、隐藏、筛选和传送。除地图外，也会在世界中显示名称和距离。
  另有到达后自动消失的临时路径点，并会自动记录死亡地点。
- **足迹**：显示最近走过的路线。
- **Java 版风格的界面**：使用灰色石质按钮和与游戏菜单相同的字体。
- **语言**：英语、日语和简体中文。默认跟随游戏语言，也可以自行选择。
- **与其他模组协作**：安装 [Harness](https://github.com/liNoyn/Harness) 后，地图颜色也会取自其他模组提供的方块图片
  （约定 `harness.block-textures.v1`），并向其他模组公布按键，
  其他模组也能查看和修改设置。WorldAtlas 不依赖 Harness。
  按下 [ModMenu](https://github.com/liNoyn/ModMenu) 或 [ModMenuBE](https://github.com/AFAlimru/ModMenuBE) 的设置按钮，会打开 WorldAtlas 自己的设置界面，在标题画面也可以。

服务器安装 WorldAtlasServer 时：

- **整个已保存的世界**都会显示在地图上，包括安装模组后没有人去过的地方。
- **其他玩家**：以皮肤的脸部显示其位置和朝向。
- **共享路径点**：服务器上的所有人都能看到，也可以在聊天中分享地点。
- **传送**：从地图传送到某个地点或玩家身边（默认仅限管理员）。
- **Beous 录制**：如果服务器安装了回放模组 Beous，在设置中打开“Beous 录制”后，可以在地图上选择范围或放置摄像机并开始录制。该设置只在装有 Beous 的服务器上显示，默认关闭。

## 安装

从 [Releases](https://github.com/liNoyn/WorldAtlas/releases) 下载 zip，并解压其中的文件夹。

| 文件 | 解压到 | 是否必需 |
|---|---|---|
| `WorldAtlas-*-client.zip` | 游戏的 `mods/`（LeviLamina 客户端） | 必需 |
| `WorldAtlasServer-*-server.zip` | Bedrock Dedicated Server 的 `mods/`（LeviLamina 服务端） | 可选 |

已在 LeviLamina 26.60.8（客户端）以及 Bedrock Dedicated Server 1.26.60.6 + LeviLamina 26.60.0（服务端）上确认可用。

## 使用方法

| 操作 | 按键 |
|---|---|
| 打开 / 关闭世界地图 | `M` |
| 路径点列表 | `U` |
| 在当前位置创建路径点 | `B` |
| 显示 / 隐藏小地图 | `Ctrl + M` |

在世界地图上：

| 操作 | 按键 |
|---|---|
| 移动 | 左键拖动、`WASD`、方向键 |
| 缩放 | 滚轮、`+` / `-` |
| 菜单（路径点、传送、复制坐标、录制） | 右键 |
| 回到当前位置 | `Space` |
| 区块网格 | `G` |
| 洞穴模式 / 洞穴高度 | `C` / `PageUp`、`PageDown` |
| 关闭 | `Esc` |

点击地图左上角的齿轮图标打开设置，语言和界面样式的选项在该界面的最下方。
选择“自动”时使用游戏的语言；如果 WorldAtlas 不支持该语言，则显示英语。
地图、路径点和设置保存在 `mods/WorldAtlas/data/` 中。

## 服务端模组 (WorldAtlasServer)

首次启动时，服务器会在后台绘制整个已保存的世界，之后持续更新玩家周围的区域。
没有安装客户端模组的玩家仍可照常加入。

设置位于 `mods/WorldAtlasServer/config/config.json`（首次启动时生成）：

| 选项 | 说明 |
|---|---|
| `scan.chunksPerSecond` (64) | 首次绘制整个世界的速度。服务器负载较高时请调低 |
| `scan.liveRadiusChunks`、`liveIntervalSeconds`、`liveRescanSeconds` | 玩家周围的更新范围和间隔 |
| `scan.liveChunksPerTick`、`liveBudgetMs` (2 / 2.0 ms) | 每 tick 用于更新的区块数和时间上限 |
| `transfer.maxBytesPerTickPerPlayer` (65536) | 每位玩家的带宽上限。上行带宽较小时请调低 |
| `players.enabled`、`sameDimensionOnly`、`hideSneaking`、`hideInvisible` | 共享哪些玩家的位置 |
| `teleport` (`op`) | 允许谁从地图传送：`op` / `all` / `none` |
| `serverName` | 在客户端显示的名称 |

命令（管理员）：`/atlas status`、`/atlas rescan`、`/atlas pause`、`/atlas resume`

**在代理（WaterdogPE 等）后使用**：每个后端服务器都有各自的地图和世界 ID。客户端会在维度改变时以及每 30 秒确认当前所在的世界，
转到其他服务器后会切换地图。

**复制服务器**：世界 ID 与世界文件夹绑定。如果将 `mods` 文件夹复制到其他服务器，或移动了服务器文件夹，
旧数据会移到 `data/previous-<ID>/`，并重新绘制地图。

文件格式和通信协议见 [docs/DESIGN.md](docs/DESIGN.md)（英文）。

## 构建

需要 [xmake](https://xmake.io)、LLVM (clang-cl) 和 Visual Studio 2022 Build Tools。

客户端（输出到 `bin/WorldAtlas/`）：

```powershell
xmake f -c -p windows -a x64 -m release --target_type=client --vs=2022 -y
```

```powershell
xmake build WorldAtlas
```

服务端（输出到 `bin/WorldAtlasServer/`）：

```powershell
xmake f -c -p windows -a x64 -m release --target_type=server --vs=2022 -y
```

```powershell
xmake build WorldAtlasServer
```

共用核心的测试：

```powershell
xmake build AtlasCoreTests
```

```powershell
xmake run AtlasCoreTests
```

## 致谢

- [Xaero's World Map](https://www.curseforge.com/minecraft/mc-mods/xaeros-world-map)（xaero96）：操作方式和界面布局的范本。未使用其代码或素材。
- [CoralMap](https://github.com/CoralFans-Dev/CoralMap)（CoralFans，CC0-1.0）：`client/gfx/DX11Hook.cpp` 改编自其 DirectX 11 钩子。水和阴影的绘制方法也参考了它。
- [Lamium](https://github.com/amatouhake/Lamium)（amatouhake，LGPL-3.0）：参考了其地图存储的设计资料，以及世界内路径点的思路。
- [LeviLamina](https://github.com/LiteLDev/LeviLamina)（LiteLDev）：模组加载器和构建工具。
- [Dear ImGui](https://github.com/ocornut/imgui) (MIT)、[MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause)、[stb](https://github.com/nothings/stb) (MIT / 公有领域)、[zlib](https://zlib.net/) (Zlib)、[JSON for Modern C++](https://github.com/nlohmann/json) (MIT)：模组内置的库。

第三方许可证见 [NOTICE.md](NOTICE.md)。

## 许可证

采用 **LGPL-3.0-only** 许可证（[LICENSE](LICENSE)、[COPYING](COPYING)）。

Minecraft 是 Mojang Studios 的商标。本项目与 Mojang、Microsoft 以及 Xaero's World Map 的作者无关。
