# WorldAtlas design

How WorldAtlas stores the map and how the server and the client talk to each other.
For usage and settings, see the [README](../README.md).

## 1. Overview

```
BDS + LeviLamina (WorldAtlasServer)              Minecraft + LeviLamina (WorldAtlas)

 DbScanner    reads the saved world                AtlasClient  handshake, requests, players
 LiveScanner  rescans chunks around players        RegionStore  disk cache, one per world
 CaveBuilder  fills the cave layers        <--->   LocalMap     maps loaded chunks without a server
 RegionStore  r.<x>.<z>.war + revisions  AtlasPacket
 Sharing      waypoints, Beous recordings          TileCache    colors, shading, zoomed-out tiles
 AtlasService sessions, permissions, bandwidth     MapUi        world map, minimap, screens
```

- With the server mod, the server holds the original of the map. Clients get the whole world, wherever they have been.
- Without it, the client reads the chunks the game has loaded (`LocalMap`) and keeps its own map of each world.
- The server does not decide colors. It sends block names, heights and biome IDs, and the client colors them with
  its own textures, so resource packs change the map.
- `common/atlas/` does not depend on the game. Both mods and the tests share it.

## 2. Data model

### 2.1 Column

One block column is one pixel of the map.

| Field | Type | Meaning |
|---|---|---|
| `block` | u16 | Top block as an index into the region's palette (0 = not recorded) |
| `height` | i16 | Y of the top block |
| `biome` | u16 | Numeric biome ID (0xFFFF = unknown) |
| `waterDepth` | u8 | Depth from the water surface to the floor (0 = no water, at most 255) |
| `floor` | u16 | Block under the water (only when `waterDepth > 0`) |

Air, light blocks, structure voids and barriers are skipped.

### 2.2 Region

A region is 256 x 256 columns (16 x 16 chunks) and is saved as `dim<N>/r.<rx>.<rz>.war`.
The format is `WAR1`, little endian:

```
header: "WAR1" | u16 version (1) | u8 dim | i32 rx | i32 rz | u32 revision | u32 rawSize | u32 storedSize
body (zlib): u32 chunkMask[8]            recorded chunks
             u64 chunkTime[256]          Unix ms, 0 = not recorded
             u16 paletteCount | paletteCount x (u16 length | UTF-8 name)
             columns[65536], row by row: u16 block | i16 height | u16 biome | u8 waterDepth | u16 floor
```

`revision` goes up whenever something in the region changes. The client compares it with its cache and only
downloads what is new.

### 2.3 Cave layers

Cave layer `L` shows the world from `Y = L * 16 + 15` down, skipping the rock above the first open space. Layers are stored
as regions of a virtual dimension (`caveDim(dim, L)`) with their own revisions.

## 3. Server

- **DbScanner** lists the chunk keys through the game's own `LevelStorage` (BDS locks the LevelDB, so it cannot be opened
  from outside) and parses SubChunk v8 / v9 and Data3D on a background thread, limited by `scan.chunksPerSecond`.
  Chunks that were already drawn are skipped after a restart. `/atlas rescan` draws them again.
- **LiveScanner** rescans the loaded chunks around each player on the server thread, within a chunk and time budget per tick.
  A placed or broken block marks its chunk for an early rescan. Cave layers someone is looking at are updated
  within 4 chunks of the players.
- **World ID**: a UUID made on the first start and saved with the path of the world folder in `data/world-id.txt`.
  When the path differs, the old data is moved aside and a new ID is made.
- **Sharing** keeps shared waypoints and passes Beous commands on as the player who asked, so the player's own permissions apply.

## 4. Protocol

Everything travels in one LeviLamina custom packet, `AtlasPacket` (`wire/AtlasPacket.h`). It is optional: players and servers
without WorldAtlas can still connect. A frame is at most 256 KiB:

```
u8 'W' | u8 'A' | u8 protocolVersion (3) | u8 type | body
```

| Type | Message | Direction | Content |
|---|---|---|---|
| 1 | Hello | C -> S | Protocol version, flags, the client's language |
| 2 | HelloAck | S -> C | World ID, server name, available features |
| 3 / 4 | IndexReq / Index | C -> S / S -> C | Regions of a dimension with their revisions |
| 5 | RegionReq | C -> S | Regions to send, with the revision the client has |
| 6 | RegionPart | S -> C | A piece (48 KiB at most) of a region file |
| 7 | RegionDirty | S -> C | Regions that changed |
| 8 | Players | S -> C | Player positions |
| 9 | NotFound | S -> C | The requested region does not exist |
| 10 | Teleport | C -> S | Teleport request. The server checks the permission |
| 11 / 12 / 13 | WaypointPut / WaypointDel / SharedWaypoints | C -> S / C -> S / S -> C | Shared waypoints |
| 14 / 15 / 16 | ReplayStart / ReplayStop / ReplayState | C -> S / C -> S / S -> C | Beous recording areas |
| 17 | Notice | S -> C | A short message for the player |
| 18 | Faces | S -> C | Player faces, 8 x 8 RGBA |
| 19 | ShareLocation | C -> S | Share a place in chat |
| 20 / 21 | ReplayCamStart / ReplayCams | C -> S / S -> C | Beous cameras |

Region messages also carry a layer: the surface or a cave layer.

The client asks for the visible regions from the center outwards, six at a time. The server queues them and stays within
`transfer.maxBytesPerTickPerPlayer`.

After a dimension change and every 30 seconds the client sends Hello again to find out whether a proxy has moved it to another
world. If nobody answers, it drops the server's map and continues with its own.

### Languages

Bits 8 to 15 of the Hello flags hold the language of the client's screens: 0 = not given, 1 = English, 2 = Japanese,
3 = Simplified Chinese. The protocol version stays 3, because older versions on either side keep working:

- The server writes a Notice in the language of its receiver. A client that gives none (up to 0.1.0) gets Japanese,
  like its screens. A number the server does not know is a newer language and gets English.
- Servers up to 0.1.0 ignore the bits and always write Japanese. The client recognizes the notices it knows by their
  text in any language and shows them in its own (`localizeNotice`), which also covers a language changed after the last
  Hello. A notice it does not know is shown as it came. This is why the Japanese notice texts must not be reworded.
- A place shared in chat is written for each player in their WorldAtlas language, or in their game's language when they do not have the mod.

## 5. Client

- Regions are cached in `mods/WorldAtlas/data/cache/<worldId>/`.
- A block's color is the average color of its top texture times the biome color (grass, leaves, water).
  Blocks without a texture use a built-in table.
- `TileCache` colors regions on worker threads, nearest the center of the view first. Zoomed-out views use smaller tiles,
  and a tile that is not ready is filled in from another zoom level.
- All texts are in `common/atlas/Strings.def`, one line per text with its three languages, and are read with `tr(Str::...)`.
  The language is the one in the settings, or on Auto the game's. Every Chinese locale uses Simplified Chinese, and a
  language without texts uses English.
- Letters and kana come from Yu Gothic, and the remaining Chinese characters from Microsoft YaHei. In Chinese, YaHei comes first
  for the characters both have, so the font atlas is rebuilt when the language changes to or from Chinese.
- Text that does not fit a button or a row is drawn smaller, down to 70 %.
- `McGui` draws every screen in one of two styles (`uiStyle` in `settings.json`: `oreui` or `java`). In the Java style an
  option is one button with "name: value" on it.
- The Java style's letters are baked at whole multiples of a font pixel (`gfx/PixelFont`), so the font atlas is also rebuilt
  when the style or the GUI size changes. Latin letters are read at run time from the game's own
  `data/fonts/Mojangles.ttf`; Japanese and Chinese ones are the bitmaps inside MS Gothic and SimSun. No font is shipped
  with the mod. Without Mojangles the Java style uses the Ore UI letters.
- The overlay is drawn with Dear ImGui through a DirectX 11 / 12 present hook. All screens and icons are WorldAtlas' own drawings.

## 6. Tests

- `AtlasCoreTests`: parsers, region files, the store, the protocol, and the texts (all languages present,
  the same printf conversions in each, notices recognized).
- `AtlasFuzz`: damaged input for the protocol, region, SubChunk and Data3D decoders.
- `AtlasRegionDump <r.x.z.war> [out.ppm]`: shows what a region file holds.
