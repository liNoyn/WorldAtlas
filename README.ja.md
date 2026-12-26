<p align="left">
  <a href="README.md">English</a> &nbsp;·&nbsp; <a href="README.zh-CN.md">简体中文</a>
</p>

# WorldAtlas for LeviLamina

<p align="center"><img src="assets/icon.png" width="128" alt="WorldAtlas for LeviLamina"></p>

**Version 0.4.0** · **Author: Noyn** · **Windows x64** · **Minecraft 1.26.60**

Minecraft 統合版 (Bedrock Edition) 向けのワールドマップとミニマップです。LeviLamina のクライアント MOD で、サーバー MOD も任意で使えます。
サーバー MOD を入れると、サーバーがワールドの保存データから地図を描いて配るので、行ったことのない場所や
他のプレイヤーの位置も見られます。

## 目次

1. [機能](#機能)
2. [導入](#導入)
3. [使い方](#使い方)
4. [サーバー MOD (WorldAtlasServer)](#サーバー-mod-worldatlasserver)
5. [ビルド](#ビルド)
6. [謝辞](#謝辞)
7. [ライセンス](#ライセンス)

## 機能

- **ワールドマップ**: 全画面の地図。移動、ズーム (1/16 倍まで)、座標へのジャンプ、チャンクグリッド、
  ディメンション全体の PNG 書き出し。色はゲームのテクスチャとバイオーム色から作るので、リソースパックを変えると地図の色も変わります。
  傾斜の陰影 (2D / 3D)、深さの陰影、水の不透明度を設定できます。
- **サーバー MOD 無しでも地図**: シングルプレイや WorldAtlasServer の無いサーバーでは、ゲームが読み込んだチャンクを
  クライアントが地図にして、ワールドごとに保存します。
- **ミニマップ**: 四角か円。N / E / S / W、座標、バイオーム名を表示し、チャンクグリッドも出せます。
  大きさ、ズーム、位置 (四隅) を設定できます。
- **洞窟モード**: 岩や建物の下に入ると、その高さの地図に切り替わります。
- **ウェイポイント**: 作成、編集、非表示、絞り込み、テレポート。地図のほか、ワールド内にも名前と距離を表示します。
  着くと消える一時ウェイポイントと、死亡地点の自動記録もあります。
- **足跡**: 最近歩いた道を表示します。
- **Java 版風の画面**: 灰色の石のボタンに、ゲームのメニューと同じ文字の画面です。
- **言語**: 英語、日本語、簡体字中国語。ゲームの言語に合わせて切り替わり、自分で選ぶこともできます。
- **他の MOD との連携**: [Harness](https://github.com/liNoyn/Harness) を入れると、他の MOD が渡すブロックの絵
  (契約 `harness.block-textures.v1`) も地図の色に使います。
  キーを他の MOD に知らせ、設定も他の MOD から見たり変えたりできます。
  Harness がなくても WorldAtlas は動きます。
  [ModMenu](https://github.com/liNoyn/ModMenu) と [ModMenuBE](https://github.com/AFAlimru/ModMenuBE) の設定ボタンを押すと、WorldAtlas 自身の設定画面が開きます。タイトル画面からも開けます。

サーバーに WorldAtlasServer があるとき:

- **保存済みのワールド全体**を地図で見られます。MOD を入れてから誰も行っていない場所も含みます。
- **他のプレイヤー**の位置と向きを、スキンの顔で表示します。
- **共有ウェイポイント**をサーバーの全員に見せたり、場所をチャットで共有したりできます。
- **テレポート**: 地図から場所やプレイヤーの所へ移動できます (初期設定では OP のみ)。
- **Beous の録画**: サーバーにリプレイ MOD の Beous があれば、設定の「Beous 録画」をオンにすると、地図で範囲を選ぶかカメラを置いて録画を始められます。この設定は Beous のあるサーバーでだけ出て、初期はオフです。

## 導入

[Releases](https://github.com/liNoyn/WorldAtlas/releases) から zip を取得し、中のフォルダを展開します。

| ファイル | 展開先 | 必要か |
|---|---|---|
| `WorldAtlas-*-client.zip` | ゲームの `mods/` (LeviLamina クライアント) | 必須 |
| `WorldAtlasServer-*-server.zip` | Bedrock Dedicated Server の `mods/` (LeviLamina サーバー) | 任意 |

LeviLamina 26.60.8 (クライアント) と、Bedrock Dedicated Server 1.26.60.6 + LeviLamina 26.60.0 (サーバー) で確認しています。

## 使い方

| 操作 | キー |
|---|---|
| ワールドマップを開く / 閉じる | `M` |
| ウェイポイント一覧 | `U` |
| 現在地にウェイポイントを作成 | `B` |
| ミニマップの表示 / 非表示 | `Ctrl + M` |

ワールドマップの上では:

| 操作 | キー |
|---|---|
| 移動 | 左ドラッグ、`WASD`、矢印キー |
| ズーム | ホイール、`+` / `-` |
| メニュー (ウェイポイント、テレポート、座標コピー、録画) | 右クリック |
| 現在地へ戻る | `Space` |
| チャンクグリッド | `G` |
| 洞窟モード / 洞窟の高さ | `C` / `PageUp`、`PageDown` |
| 閉じる | `Esc` |

設定は、地図の左上の歯車から開きます。言語と UI のスタイルの設定は、その画面の一番下にあります。
「自動」ではゲームの言語を使い、対応していない言語のときは英語になります。
地図、ウェイポイント、設定は `mods/WorldAtlas/data/` に保存されます。

## サーバー MOD (WorldAtlasServer)

初回起動時に、保存済みのワールド全体をバックグラウンドで描きます。その後はプレイヤーの周りを更新し続けます。
クライアント MOD の無いプレイヤーも、今まで通り参加できます。

設定は `mods/WorldAtlasServer/config/config.json` にあります (初回起動時に生成)。

| 項目 | 内容 |
|---|---|
| `scan.chunksPerSecond` (64) | 最初に全体を描く速さ。重いサーバーでは下げます |
| `scan.liveRadiusChunks`、`liveIntervalSeconds`、`liveRescanSeconds` | プレイヤーの周りを更新する範囲と間隔 |
| `scan.liveChunksPerTick`、`liveBudgetMs` (2 / 2.0 ms) | その更新に 1 tick で使うチャンク数と時間の上限 |
| `transfer.maxBytesPerTickPerPlayer` (65536) | 1 人あたりの通信量の上限。回線が細いときは下げます |
| `players.enabled`、`sameDimensionOnly`、`hideSneaking`、`hideInvisible` | 位置を共有するプレイヤーの範囲 |
| `teleport` (`op`) | 地図からのテレポートを許す相手: `op` / `all` / `none` |
| `serverName` | クライアントに表示する名前 |

コマンド (OP): `/atlas status`、`/atlas rescan`、`/atlas pause`、`/atlas resume`

**プロキシ (WaterdogPE など) の後ろで使う場合**: 地図とワールド ID は後ろのサーバーごとに別々です。クライアントは
ディメンションが変わった時と 30 秒ごとに今のワールドを確認し、別のサーバーへ移ると地図を切り替えます。

**サーバーをコピーする場合**: ワールド ID はワールドのフォルダと結び付いています。`mods` フォルダを別のサーバーへコピーしたり、
サーバーのフォルダを移動したりすると、古いデータを `data/previous-<ID>/` に移して、新しい地図を描きます。

ファイル形式と通信は [docs/DESIGN.md](docs/DESIGN.md) (英語) にまとめています。

## ビルド

[xmake](https://xmake.io)、LLVM (clang-cl)、Visual Studio 2022 Build Tools が必要です。

クライアント (出力先は `bin/WorldAtlas/`):

```powershell
xmake f -c -p windows -a x64 -m release --target_type=client --vs=2022 -y
```

```powershell
xmake build WorldAtlas
```

サーバー (出力先は `bin/WorldAtlasServer/`):

```powershell
xmake f -c -p windows -a x64 -m release --target_type=server --vs=2022 -y
```

```powershell
xmake build WorldAtlasServer
```

共通コアのテスト:

```powershell
xmake build AtlasCoreTests
```

```powershell
xmake run AtlasCoreTests
```

## 謝辞

- [Xaero's World Map](https://www.curseforge.com/minecraft/mc-mods/xaeros-world-map) (xaero96 氏): 操作と画面配置の手本。コードや素材は使っていません。
- [CoralMap](https://github.com/CoralFans-Dev/CoralMap) (CoralFans、CC0-1.0): `client/gfx/DX11Hook.cpp` は CoralMap の DirectX 11 フックを改変したものです。水と陰影の描き方も参考にしました。
- [Lamium](https://github.com/amatouhake/Lamium) (amatouhake 氏、LGPL-3.0): 地図の保存についての設計資料と、ワールド内ウェイポイントの考え方。
- [LeviLamina](https://github.com/LiteLDev/LeviLamina) (LiteLDev): MOD ローダーとビルドツール。
- [Dear ImGui](https://github.com/ocornut/imgui) (MIT)、[MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause)、[stb](https://github.com/nothings/stb) (MIT / パブリックドメイン)、[zlib](https://zlib.net/) (Zlib)、[JSON for Modern C++](https://github.com/nlohmann/json) (MIT): MOD に組み込んでいるライブラリ。

第三者のライセンスは [NOTICE.md](NOTICE.md) を見てください。

## ライセンス

**LGPL-3.0-only** ([LICENSE](LICENSE)、[COPYING](COPYING)) です。

Minecraft は Mojang Studios の商標です。このプロジェクトは Mojang、Microsoft、Xaero's World Map の作者とは関係ありません。
