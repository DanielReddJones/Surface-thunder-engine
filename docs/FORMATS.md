# Formats

All integers little-endian. "Verified" means tested on every sample.
File name case varies between the EXE and disk: use case-insensitive lookup.

## MGF archive - solved, verified on all 9 (1,164 entries, no gaps)
    0   char[4] "MGFs"      4  u16 1    6  u16 1
    8   u32 archive size    12 u32 entry count
    16  u32 data start      20 u32 directory offset (24)
Entry, 16 bytes: u32 name offset, u32 size, u32 unix time, u32 data offset.
Names are NUL-terminated. Entries are stored uncompressed.

## "lz77" image - solved, verified on all .mgp and .npf images
64-byte header: "lz77", u32 width, height, bytes per pixel, pitch, colour key,
flags. The remaining bytes are unknown. If flags & 8, a 0x408-byte palette block
precedes the data: u16 2, u16 colour count, 4 bytes, then packed 8-bit RGB
triplets, zero-padded. Pixels: pitch*height bytes.
If flags & 0x20000, a second stream of width*height alpha bytes follows, with
decoder state reset.

Compression: 16384-byte ring window, starting zeroed at position 0. Token b:

| Top bits | Meaning |
|---|---|
| 11 | copy the next (b & 63) literal bytes |
| 01 | repeat the next byte (b & 63) times |
| 10 | count = (b & 63)<<8 \| next byte; repeat the following byte |
| 00 | position = (b & 63)<<8 \| next byte; length = following byte; copy from that ABSOLUTE window position |

All output is also written to the window. EXE: 0x451570 and 0x4513a0.

## .mgp - solved
One lz77 image, 16-bit X1R5G5B5.

## .mgSnd / .mgMusic - solved, verified on 84 + 12
40-byte header, then PCM: u32 16, u32 0xFA0101CE, u32 0, u32 data size,
u32 rate, u32 channels, u16 bits. Rates and channels vary between sounds.

## .mgText - solved
u32 (file size - 4), u32 count, u32 directory offset, then (u32 id, u32 offset)
pairs. Offsets are relative to byte 4. Strings are NUL-terminated.

## .npf model - solved, verified on all 422 (876 parts, 35,546 faces)
Layout: header (512 bytes), part records (256 each), part geometry in order,
shading ramp (65536), materials. No gaps anywhere. EXE loader: near 0x458E7E.

Header:

    0      u32 version 4, u32 960         12     source path (3ds Max .ASE)
    0x10C  u32 part count                 0x110  u32 material count
    0x114  f32[6] bounds min, max         0x12C  f32 bounding radius
    0x184  u32 flags (8 = a 64-byte BSP node ends the file; only Tiki2)

Part record (other fields are stale pointers or runtime state):

    0      i16 id      2  name            0x30   u32 faces, vertices, UVs
    0x44   u32[5] file offsets: faces, vertices, vertex indices, UVs, UV indices
    0x64   f32[6] bounds min, max         0xA4   u32 flags
    0xBC   u32 kind                       0xC8   i32 next id, 0xCC previous id
    0xD0   f32[3] pivot

- Face, 64 bytes: u32 3, u32 flags, u32 material, u32 vertex-index byte offset,
  u32 UV-index byte offset, u32 0, f32[3] normal, rest zero or unknown
- Vertex, 64 bytes: f32[3] position at 0, f32[3] normal at 48
- Indices: u32[3] per face, separate lists for vertices and UVs
- UV: f32[2] = texels * 65536. Divide by 65536 and the texture size.

Part flags: 0x800 = positioned by the pivot (geometry is around its own origin:
rotate, then add pivot; EXE 0x461910). 0x40 = animation frame. If all parts of
a multi-part model have 0x40, each part is one whole frame (10 models). Named
parts such as HitLoc have vertices but no faces: they are marker points.
`kind` looks like a category (turret, radar, mine...); values not confirmed.

Coordinates are left-handed: +X bow, +Y up, +Z left.

Ramp: 64 shades x 256 colours, X1R5G5B5 stored twice. Only the software renderer
needs it; the last shade equals the first texture's palette.

Material: u32 flags, u32 colour (if untextured), u32 0, u32 0, then an lz77 image
with an RGB palette if flags & 0x400.

| Flag | Meaning | Basis |
|---|---|---|
| 0x40 | texture wraps (otherwise clamps) | EXE 0x45F125 |
| 0x200 | flat colour, 0xRRGGBB | 3 materials |
| 0x400 | has a texture | EXE 0x4593C1 |
| 0x800 | alpha blend (SRCALPHA, INVSRCALPHA) | EXE 0x45E723 |
| 0x1000 | colour 0 is transparent | EXE 0x4603ED, 0x46054C |
| 0x10000 | additive blend (SRCALPHA, ONE) | EXE 0x45E679 |
| 0x20 | flipbook: materials are successive animation images | inferred from usage |
| 0x4, 0x8, 0x10 | unknown | |

Not in the file, so still to be found in the EXE: animation speeds, and blend
modes chosen at run time (Fireball, for example, has a black background).

## .geo terrain - solved, verified on all 32
u32 file size, u32 0xFF5432DD, i16 width and height at 16 (64, 64), u32 cell
offset at 0x418 (0x41C). Other header bytes are unused by the loader (0x43FFC0).
Cell, 8 bytes: u32 tile, f32 (always -3.0, unused so far).

- Bits 0-11: tile, 0-44, an index into a name table in the EXE (0x47CFF0, 0x124
  bytes per entry). Add the climate prefix Tr-, Ar- or Te- to get the model.
- Bits 12-13: quarter turns. Bit 14: mirrored.

A tile is 4 x 4 units. Column c, row r is centred at x = 4(c-32)+2,
z = 4(31-r)+2, so the map spans -128 to 128 and row 0 is north (EXE 0x43A394).
Transform: turn by +90 x turns; if mirrored, negate X first and turn by -90 x
turns (EXE 0x43BCC0). Tested by comparing heights along neighbouring tile edges:
4, 0 and 0 mismatches of 8,064 on three maps; every other rule gives 500 to 2,400.

Table entry extras: +0x104 a water value (deep 255, medium 128, shallow 64),
+0x108 a land height, +0x114 index of the matching WL- water tile, +0x118 surf type.

## .mgTile / .m2d - structure only
99 and 103 lz77 images respectively. .m2d starts with u32 count.
.mgTile: u32 1648, u32 0xFF4321DD, tables, images from 0x670. Not decoded yet.

## .gmb mission - solved for the first mission, verified on all 34
u32 0, u32 header size, header, then records {u32 tag, u32 length, data} to the
end. Records start at 8 + header size. Header: u32 0xABCDEF63, u32 0x10000000,
u32 file size, u32 record count, ... at +0x24 u32 climate (0 tropical, 1 arctic,
2 temperate), +0x28 a name (usually empty).

BShipWaypoint, Ship, Static and Trigger.gmb hold templates: tag 14 (u32 type)
starts one. In missions tag 1 starts an object, and later tags override its
template. All 6,324 mission objects have a template.

| Tag | Data |
|---|---|
| 1 | f32 x, y, z; u32 class (0 waypoint, 1 ship, 2 static, 3 trigger), type, group, id |
| 2, 3 | waypoint: 2 f32 size + u32; u32 order in its group |
| 4 | trigger: f32 x 2 radius; script name |
| 5 | u32 kind, side (1 player, 2 enemy, 3 neutral), health, flags; model name |
| 6 | f32 heading, degrees anticlockwise from +X |
| 7 | wreck model |
| 8, 9 | main, second weapon: f32 speed, side range, front range; i32 type, reload ms, ?, damage, ?; model |
| 10 | static: f32 x 2 radius, u32 x 2 |
| 12 | ship: f32 search radius, encounter radius, acceleration, turn rate; i32 count, top speed, flags |
| 13 | i32 waypoint group, script name |
| 15, 16 | not decoded |
| 11 | one record in msn26 |

Flags: 4 = height 3.0, 0x10 = sea level, 0x20 = on the terrain, 0x80 = hidden.
Speeds are units per hour and turn rates degrees per hour (EXE 0x425508).

## .gle script - solved, verified on all 379
u32 0x2498AFFE, u32 2, u32 0, u32 node count, u32 x 2; then nodes from 24:
NUL-terminated command, i32 parameter 1, i32 parameter 2, i32 next if yes, i32
next if no (-1 = none). Bytes after the nodes are ignored. GOTO n jumps to LABEL
n. Command meanings are described in the .sai files.

## .slg (0x277AF7C5) and .sai (0x821F3C5B) - structure only
.slg is the script source format compiled to .gle by the original `sluggle.exe`.
.sai appears to be the command definitions, with English descriptions.

## .mgs sprite - solved, verified on all 74 (101 frames)
    0   u32 body size (palette follows)   4  u32 0x7851DE34
    8   u32 0x01000002                    12 u32 flags
    16  i32 -1, u32 0, u32 0              28 u16 width, u16 height
    32  u16 type (82, 83 or 0; unused by the decoder), u16 frame count
    36  u32 stale pointer, ignore         40 u32 frame table offset (44)
Flags: 1 = palette follows, 8 = has alpha. 0x200 and 0x2000 are also always set.
Frame, 12 bytes: u32 0, u32 pixel offset, i32 alpha offset (-1 if none).

Pixels are 8-bit palette indices, coded per row from the top. Read a u16:
- 0xFFFF: this row is empty
- 0xFFFE: u16 n follows; skip n empty rows
- otherwise it is the start x: u16 count, then count pixels, padded to even

Everything outside a span is transparent. The alpha stream has one byte (0-255)
per span pixel, in the same order and padding, without row headers. If there is
no alpha stream, colour 0 is transparent. EXE: 0x4499A0, row loop 0x449BE7.

Palette: u32 length, u16 2, u16 colour count, u16 0, u16 0xFFFF, then RGB bytes
(8 bits per channel).

## .mgFont - solved, verified on all 31 (7,626 glyphs)
    0   u32 body size                     4  u32 0x29DE4A12
    8   u16 1, u16 1                      12 u32 0, u32 flags (3)
    20  u16 first char, u16 last char     24 u16 glyph count, u16 height
    28  u32 metrics offset (36)           32 u32 sprite offset
Metrics: per character, i16 advance and i16 x offset. The sprite is an embedded
.mgs with one frame per character and its own palette after the font body.

Layout (EXE 0x441220): draw at pen + x offset, then pen += advance. Tab is 9
spaces wide. Bytes 1-4 switch to preset text colours and 5 restores the default.
Line height is the sprite height, not the header height.

Impact5Reg, Stencil16Reg and Stencil24Reg use an older layout: no magic or
version in the font header (8 bytes shorter), no size-adjacent magic, version or
-1 in the sprite header (12 bytes shorter), and a 4-byte palette header. The
EXE's font loader rejects these, so an engine does not need them.

## Text formats
.fem menus, .ini tuning, .txt sound events: `[section]` and `key = value`.
.kef: NUL-separated action/key pairs.

## .buc career
{u32 tag, u32 length, data}. Tag 0x81 is the officer name; the rest unknown.

## How a mission looks: TDmsnNN-00.ini and the drawing rules
Colours are 0-255. Fallbacks for missing values are in `makeLook()` in `src/game.cpp`.
- Order: sky, terrain, caustics, objects, water sheet, wake, effects, chart, instruments.
  (The original draws objects after the water; the engine draws them before it so hulls
  show through.)
- Light (EXE 0x456450) is per vertex: ambient + main light x N.L, clamped to 255, times the
  texture. Direction to the light is (2, 1, 2) normalised, in game axes (x, up, z).
  `[ambLightColor]` is for terrain and water, `[ambObjLightColor]` for objects.
- `[shipLight]`: point light at the player, terrain only: colour x N.L x (1 - distance /
  radius) (EXE 0x456650).
- Under water, 255 x min(depth, F) / F is subtracted, F = `[map] underwaterFactor`
  (EXE 0x41F320), and points sway by `[underwater] SpeedScaleFactor`.
- Water (EXE 0x43B290) is a flat-coloured lit sheet (WaterTropical, WaterArctic,
  WaterTemperate). Opacity 0-255 = base + distance / div x scale, from `[map]`.
- Caustics (EXE 0x43BE10): two sliding additive layers, strength 50/255, on submerged tiles.
- Fog (EXE 0x45AC60) is linear from `fogRange.min` to `.max` x 64 units. Fog and water
  distances start at the point the camera looks at, not at the camera.
- Sky (EXE 0x43A911): a dome centred on that same point, plus an additive cloud dome at
  180/255. Fog applies to both, so the horizon is the fog colour x 1.7.
- Camera: focal length 0.8 x the width of a 4:3 screen. Distance and pitch run together
  from `minView` to `maxView`; the start value is 0.8 (EXE 0x423215).
- Wake (EXE 0x42B720): foam (Churn) every 100 ms, bow waves (Wake1) every 250 ms, additive.
- Flags (EXE 0x43E3C0) are not in the mission files: the game adds FredonianFlag to
  friendly ports and EnemyFlag to enemy docks, shipyards, submarine pens and prisons.
- Chart (EXE 0x423480): model msnNN-00 in Frame with MapPointer, opacity 165/255; tilted
  35 degrees and 4 x enlarged in the corner, or flat and whole.
