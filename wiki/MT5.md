# MT5 / CHRM — Model

An MT5 file is a 3D model: a hierarchy of nodes (bones), each one with an optional mesh, and the textures used by the meshes. CHRM files use the same format, but their textures are stored outside the model: they only keep the IDs of the textures, which are stored in the `TEXN` blocks of the [PKF](PKF) of the same scene (e.g. the models of `atrk.pks` use the textures of `atrk.pkf`).

- **Extension:** `.mt5`, `.chrm` (CHRM files are found inside the [IPAC](IPAC) blocks of [PKS](PKS) files)
- **Magic:** `HRCM` (`48 52 43 4D`)
- **Compression:** the whole file can be [gzipped](Home#compression)

The `.mt6` files also start with `HRCM`, but their meshes (`polyType` 0x80 and above) use a different face format that isn't known yet.

## Layout

All offsets are absolute (from the start of the file); an offset of 0 means none.

```
+------------------------+ 0x00
| Header (12 bytes)      |
+------------------------+ 0x0C
| Faces of mesh 0        |  usually: faces, vertices and mesh header of each mesh
| Vertices of mesh 0     |
| Mesh header 0          |
| ...                    |
+------------------------+ firstNodeOffset
| Node                   |  0x40 bytes each
| ...                    |
+------------------------+ texturesOffset
| TEXD block             |
| TEXN blocks (MT5)      |  or a NAME block (CHRM)
| TEXL block             |
| PTRL block             |
+------------------------+
```

## Header (12 bytes)

| Offset | Size | Type    | Name              | Description                     |
|-------:|-----:|---------|-------------------|---------------------------------|
| 0x00   | 4    | char[4] | `id`              | Magic `HRCM`                    |
| 0x04   | 4    | uint32  | `texturesOffset`  | Position of the `TEXD` block    |
| 0x08   | 4    | uint32  | `firstNodeOffset` | Position of the root node       |

## Node (0x40 bytes)

The nodes form a tree: each node points to its first child and to its next sibling.

The transform of a node is relative to its parent and is applied in this order: `scale`, rotation around X, rotation around Y, rotation around Z and `position`. The coordinate system is right-handed with Y up. The face of a character looks to the X axis of its head node (`0xFFBD`, or the node 3 under the node 1 in old bodies without it, e.g. `KOB_L.chrm`, which have the shoulders and upper arms `0x0004` → `0x0005` and `0x0009` → `0x000A`): −Z in most bodies, +Z in a few whose root is rotated 180° around Y (e.g. `scene/01/d000/buss/OGM_L.chrm`). The [faces and hands](#faces-and-hands) are in the space of the head and the hands; the rest of the models (e.g. the items of `model/item`) look to +Z. All the nodes of the maps (e.g. `scene/01/betd/map.mt5`) have the ID `0xFFFF`, the root included.

| Offset | Size | Type      | Name            | Description                                                                 |
|-------:|-----:|-----------|-----------------|-----------------------------------------------------------------------------|
| 0x00   | 4    | uint32    | `id`            | Node (bone) ID. The lowest byte looks like the bone number; the next byte is `0x00` or `0xFF`. The upper 16 bits go from 0 to 0xB; their meaning is unknown, except 2, which marks an [invisible mesh](#invisible-meshes). The game finds a node of a model by its low 16 bits, searching the tree depth first (children before siblings): the programs of the maps move nodes in this way, e.g. the doors and the wheels of a bus (see [MAPINFO](MAPINFO#code-run-with-the-cutscenes)) |
| 0x04   | 4    | uint32    | `meshOffset`    | Position of the [mesh header](#mesh-header-0x20-bytes), 0 if the node has no mesh |
| 0x08   | 12   | int32[3]  | `rotation`      | Rotation around X, Y, Z. `0x10000` = 360°. Only the lowest 16 bits are used (e.g. `0xFFFF` = −1, `0xC000` = −90°). See [rotation of the feet](#rotation-of-the-feet) |
| 0x14   | 12   | float[3]  | `scale`         | Scale                                                                       |
| 0x20   | 12   | float[3]  | `position`      | Position, relative to the parent                                            |
| 0x2C   | 4    | uint32    | `childOffset`   | First child node                                                            |
| 0x30   | 4    | uint32    | `siblingOffset` | Next sibling node                                                           |
| 0x34   | 4    | uint32    | `parentOffset`  | Parent node. It is 0 in the root and in some nodes that are not the root (see [alternative meshes](#alternative-meshes)) |
| 0x38   | 4    | char[4]   | `name`          | 4 characters in the root node of some characters (e.g. `HOSL` in `HOS_L.chrm`), 0 otherwise |
| 0x3C   | 4    | uint32    | `unknown`       | Unknown, always 0                                                           |

### Rotation of the feet

The feet of the bodies (`0x0012` and `0x0017`) are rotated (`0x2000`, `0xC000`, `0x2000`), i.e. (45°, −90°, 45°), or a value close to it (e.g. `0x2018`): 1202 of the 1345 feet. In 16 feet of 8 models (`SGD_L`, `SGE_L`, `SGI_L`, `SGK_L`, `SGM_L` and `SGN_L.chrm` of `scene/01/stream/humans`, and one foot of `BGA_L.chrm` and `model/chara/bga_l.mt5`) the rotation around Y is `0xFFFF` (almost 0) instead of `0xC000`, and the feet point sideways; with `0xC000` they are like the rest. In the game the motions replace the rotations of the bones, so it isn't seen. Most of the other feet (125) have no rotation (0, 0, 0).

In the pose of the files the arms of the bodies hang close to the body, and the sleeves go through it.

## Mesh header (0x20 bytes)

| Offset | Size | Type     | Name             | Description                                                    |
|-------:|-----:|----------|------------------|----------------------------------------------------------------|
| 0x00   | 4    | uint32   | `polyType`       | Unknown. Values 0–5, 0x20 and 0x24 in MT5 files; 0 or 4 in CHRM files |
| 0x04   | 4    | uint32   | `verticesOffset` | Position of the vertices                                       |
| 0x08   | 4    | int32    | `vertexCount`    | Number of vertices                                             |
| 0x0C   | 4    | uint32   | `facesOffset`    | Position of the face data                                      |
| 0x10   | 12   | float[3] | `center`         | Center of the bounding sphere                                  |
| 0x1C   | 4    | float    | `radius`         | Radius of the bounding sphere                                  |

## Vertex (24 bytes)

| Offset | Size | Type     | Name       | Description          |
|-------:|-----:|----------|------------|----------------------|
| 0x00   | 12   | float[3] | `position` | Position             |
| 0x0C   | 12   | float[3] | `normal`   | Normal (unit length) |

## Face data

The faces of a mesh are a list of chunks. Each chunk starts with a `uint16` type; chunks with a size store it in the next `uint16`, which counts the bytes after the size field. The list is padded to 4 bytes and ends with the `0x8000` chunk.

| Type     | Size after the type | Content                                                                                       |
|----------|--------------------|-----------------------------------------------------------------------------------------------|
| `0x0000` | 0                  | Padding                                                                                       |
| `0x0002` | 2 + `size`         | `uint16 size` (0x10) + [polygon parameters](#polygon-parameters-16-bytes). Opaque polygons    |
| `0x0003` | 2 + `size`         | Same as `0x0002`. Translucent polygons (see [translucent polygons](#translucent-polygons))     |
| `0x0004` | 2 + `size`         | Same as `0x0002`. Punch-through polygons (only seen in MT5 files)                              |
| `0x0008` | 2                  | `uint16` unknown. Usually 0; also 0x1E, 0x22, 0x32, 0xB4, 0x12C                              |
| `0x0009` | 2                  | `uint16` index of the texture used by the next strips, in the [texture list](#textures)       |
| `0x000B` | 2                  | `uint16` UV divisor: UV = value / divisor. Usually 0x400; also 0x200 and 0x100. Without this chunk (only in `KOB_L.chrm`, `model/object/line.mt5` and `pilon.mt5`) the UVs go from 0 to 0x100: the divisor is 0x100 |
| `0x000E` | 2 + `size`         | `uint16 size` (8) + [colors](#colors-8-bytes) of the next strips                              |
| `0x0010` | 2 + `size`         | [Strips](#strips): vertex index                                                               |
| `0x0011` | 2 + `size`         | [Strips](#strips): vertex index, U, V                                                         |
| `0x0013` | 2 + `size`         | [Strips](#strips): vertex index (difference with `0x0010` unknown)                            |
| `0x001A` | 2 + `size`         | [Strips](#strips): vertex index, color                                                        |
| `0x001C` | 2 + `size`         | [Strips](#strips): vertex index, U, V, color                                                  |
| `0x8000` | 0                  | End of the face data                                                                          |

The values set by `0x0002`–`0x000E` apply to the strip chunks that follow them. CHRM files only use the chunks `0x0002`, `0x0003`, `0x0008`, `0x0009`, `0x000B`, `0x000E`, `0x0011` and `0x8000`.

### Polygon parameters (16 bytes)

They look like the polygon header of the Dreamcast PowerVR (CLX2) graphics chip.

| Offset | Size | Type   | Name     | Description                                                                                       |
|-------:|-----:|--------|----------|---------------------------------------------------------------------------------------------------|
| 0x00   | 4    | uint32 | `pcw`    | Parameter control word. Bits 24–26 are the list type: 0 opaque, 2 translucent, 4 punch-through (it matches the chunk type). E.g. `0x808C002E` |
| 0x04   | 4    | uint32 | `isp`    | ISP/TSP instruction word (depth compare and culling). Usually `0xC8000000`. The culling mode (bits 27–28) is always 1, which only culls very small polygons; see [back faces](#back-faces) |
| 0x08   | 4    | uint32 | `tsp`    | TSP instruction word: blending (`0x20...` one/zero for opaque, `0x94...` source alpha/inverse source alpha for translucent), UV flip (bit 18 U, bit 17 V), UV clamp (bit 16 U, bit 15 V), filter, texture instruction. See [texture wrapping](#texture-wrapping) |
| 0x0C   | 4    | uint32 | `tcw`    | Texture control word (pixel format in bits 27–29). The texture address is 0                      |

### Texture wrapping

The UVs go outside [0, 1] in many meshes, and the `tsp` of the polygon parameters says how the texture is repeated in each axis:

| Flip | Clamp | Wrapping                                                    |
|------|-------|-------------------------------------------------------------|
| 0    | 0     | Repeat                                                      |
| 1    | 0     | Mirrored repeat: every other repetition is flipped          |
| any  | 1     | Clamp to the edge (only 75 polygons set both flip and clamp; which one wins is unknown) |

Symmetric details use the flip to store only part of the image: the wheels of `model/item/gacgtrxg.mt5` use a quarter of a wheel with UVs from 0 to 2 and flip U and V (`tsp` = `0x20062440`), and its bumper and windshield store half of the image with flip U (`0x20042440`). Most polygons repeat; around 15 % clamp both axes and 6 % flip some axis.

### Translucent polygons

The PowerVR of the Dreamcast sorts the translucent polygons by depth, so the models don't store them in drawing order, and many solid parts are in the translucent list with textures that are opaque in most pixels: e.g. the walls of the box of `model/item/gach5rrg.mt5` and the base of `gach5slg.mt5`. Drawn in file order without sorting, the walls at the back are drawn on top of the front ones.

The polygons with the same texture can spread over the whole model (e.g. a texture used in all the room of `scene/01/toki/map.mt5`), and the translucent list mixes solid parts with really transparent ones, like the glass of the showcases of that room with the objects behind it: they need to be sorted by polygon (or by pixel, like the PowerVR), not by texture.

### Colors (8 bytes)

| Offset | Size | Type   | Name     | Description                                                       |
|-------:|-----:|--------|----------|-------------------------------------------------------------------|
| 0x00   | 4    | uint32 | `base`   | Base color, ARGB (e.g. `0xFFFFFFFF`, `0xFFB2B2B2`)                |
| 0x04   | 4    | uint32 | `offset` | Offset (specular) color, ARGB. Usually `0xFF000000` or `0xFFFFFFFF` |

The polygons use the intensity mode of the PowerVR (PCW `0x808C002E`: bits 4–5 = 2), where the color of the polygon is the base color multiplied by the lighting, and it multiplies the texture. The base color applies to the next strips without vertex colors (`0x0010`, `0x0011`, `0x0013`) until the next colors chunk; it is white if there is none. Many models are colored only by it, with white or almost white textures: e.g. the red shoes of Tails (`model/item/gacrtl1g.mt5`, base `0xFFFF0000`) or the blue of Metal Sonic (`gacrmetg.mt5`). Of the 145 different base colors of the game, `0xFFFFFFFF` is used by 95 % of the chunks, followed by greys (`0xFFB2B2B2`, `0xFFCCCCCC`…). The offset color is probably scaled by a specular intensity computed at runtime. The lighting is computed by vertex from the lights of the map ([MAPINFO](MAPINFO#lighting)), except in the strips with vertex colors (`0x001A`, `0x001C`), which aren't lit: they are prelit (`polyType` 2 in 4593 of the 4720 meshes with only such strips, of a sample of the maps and the characters).

### Strips

| Offset | Size | Type     | Name     | Description                                              |
|-------:|-----:|----------|----------|----------------------------------------------------------|
| 0x00   | 2    | uint16   | `type`   | `0x0010`–`0x001C`                                        |
| 0x02   | 2    | uint16   | `size`   | Size of the rest of the chunk, padded to 4 bytes         |
| 0x04   | 2    | uint16   | `count`  | Number of strips                                         |
| 0x06   | …    | Strip[N] | `strips` | Strips                                                   |

Each strip is an `int16` vertex count followed by that many entries. The count is always negative; its absolute value is the number of entries.

| Field    | Size | Type   | Present in              | Description                                                       |
|----------|-----:|--------|-------------------------|-------------------------------------------------------------------|
| `vertex` | 2    | int16  | all                     | Vertex index (see below)                                          |
| `u`      | 2    | int16  | `0x0011`, `0x001C`      | U × UV divisor                                                    |
| `v`      | 2    | int16  | `0x0011`, `0x001C`      | V × UV divisor                                                    |
| `color`  | 4    | uint32 | `0x001A`, `0x001C`      | Vertex color, ARGB                                                |

The entries form a triangle strip: entries *i*, *i*+1, *i*+2 make a triangle. Taking the usual strip order (*i*, *i*+1, *i*+2 for even *i* and *i*+1, *i*, *i*+2 for odd *i*), the triangles are clockwise when looking at the side the vertex normals point to.

#### Back faces

The polygons are one-sided: where both sides of a surface are seen, the models have a second polygon in the same place with the opposite winding (e.g. the white back of the poster `model/item/srp3h00g.mt5`, the inside of the box of `gach5rrg.mt5` or of the canopy of the umbrella `model/chara/kasm400g.mt5`). The culling mode of the polygon parameters doesn't cull the back faces, so the game must cull them itself: drawn without culling, the two sides fight and pieces of the back show on the front. The winding agrees with the vertex normals in 99.8 % of the triangles of a sample of 400 models. Where they disagree, the winding gives the visible side: the triangles are one-sided, with no other polygon in the same place, and their normals are those of the neighbouring surface. E.g. 8 triangles of the shirt of `scene/01/model/chara/ykb_m.mt5` (Ryo), at the bottom of the jacket, face inwards against their normals: seen from their normals' side they would show through the jacket.

A negative vertex index `-n` points to the vertex `vertexCount - n` of the mesh of the parent node: it joins the mesh to its parent (e.g. a forearm to the arm). Some models use negative indices that point to a mesh of another model: the faces (`_F`) and hands (`_TL`, `_TR`) of a character attach to its body (`_L`, see [faces and hands](#faces-and-hands)). Some MT5 files also use indices equal to or greater than `vertexCount`; their meaning is unknown.

## Alternative meshes

Some character models have a second branch under the root with copies of a node that have no mesh (same `id` as the head) and children with `parentOffset` = 0 and the same `id` as the face. They look like alternative faces (e.g. expressions) that replace the face mesh. Their negative vertex indices point to the mesh of the node with the same `id` as their parent (the head). The copy of the head is placed at the origin, not at the head, so these meshes are only correct when attached to the original node.

`0xFFFF` is not an ID but the lack of one: a node `0xFFFF` without mesh is not a copy of another one with it. 13 models have both in different branches, e.g. the motorbike `scene/03/nbik/biks520g.mt5`, whose fork, handlebar and front wheel (`0x000E` and `0x0017`) hang from a node `0xFFFF` without mesh.

### Jaws of the bodies

In the bodies of the characters without a detailed face (e.g. `KHI_L.chrm`, Wang Guang Ji), the head `0xFFBD` has a child `0xFFBC`, the jaw, and the second branch is a copy of the head without mesh, among the children of the first node under the root, with two children `0xFFBC` that have as many vertices as the jaw: the first one is the jaw closed, the second one the jaw open. The game makes these characters speak with them: on each new shape of the mouth of the [lip-sync](Lip-sync) it moves the positions of the vertices of the jaw of the head to those of the open jaw if it was closed, or to those of the closed one if it was open, by equal steps over 4 frames (1/30 s), and to the closed one over 8 frames for the shape 0 and after the voice. It keeps the normals of the jaw of the head. The vertices of the jaw of the head are used again as they are in the file once the jaw is closed after the voice. With a detailed face, the jaw is hidden with the head.

## Hair and cloth nodes

Some bodies have nodes that the game moves with the motions of the character, by their ID (52 of the models of `scene/01/model/chara`):

| Node IDs | Content |
|----------|---------|
| `0x0078` to `0x0083`, `0x008D`, `0x0041` | Chains of nodes ("osage", a pigtail): each node is the child of the previous one, along its −Y axis. E.g. the braid of Lan Di (`kok_m.mt5`): 14 nodes `0x0078` under the head, 0.05 to 0.10 apart; two `0x0079` under the head; three `0x0081` under each lower arm (the sleeves); the moustache of Iwao (`iwa_m.mt5`) is `0x007A`; the hair of Nozomi (`nzm_m.mt5`) has 24 nodes `0x0079` under the two `0xFFFF` nodes of the head: 4 locks of 2 nodes, 0.045 apart, and 4 of 4 (the fringe), 0.015 apart |
| `0xFFB6` to `0xFFB9` | Cloth panels hanging from the pelvis or the torso (e.g. the front and back of the robe of Lan Di, `0xFFB8` and `0xFFB9`, under `0x000E`; the two halves of the bottom of the jacket of Ryo, `0xFFB6` and `0xFFB7`, under `0x0001` in `ykb_m.mt5`, `ykc_m.mt5`, `yke_m.mt5`...). Their vertices make a grid: rows at the same height, the same number of vertices in each row (7 rows of 7 in `kok_m.mt5`, from just below the waist to the ankles; 3 rows of 6 in each half of the jacket of Ryo) |
| `0xFFB2` to `0xFFB5`, `0xFFBA` | Cloth panels closed around the body (e.g. skirts, `0xFFBA` under `0x000E`): a grid as the panels above, whose rows go round the body (4 rows of 10 in the skirt of Nozomi, `nzm_m.mt5`; 4 of 8 in `kis_m.mt5`, 7 of 10 in `ine_m.mt5` and `inb_m.mt5`, 8 of 20 in `sin_m.mt5`) |
| `0x0056` to `0x005A`, `0x0092` to `0x0095` | The inside of the panels `0xFFB9` to `0xFFBA` and `0xFFB5` to `0xFFB2`: the same vertices (positions) with the normals reversed, drawn with the panel |

The game finds these nodes when it creates the character: it simulates the chains (the first nodes of the braid swing with the speed of the head, the others fall with gravity and stay outside capsules on the bones of the body; the nodes `0x0079` of Nozomi sway by about a degree with the speed of the head or the gusts of the wind) and the panels (each row falls from the one above, out of spheres on the bones of the legs, above the ground; the rows of a closed panel keep the vertices at most twice the radius of the smallest sphere apart); the inside of a panel takes its vertices. The panels `0xFFB6` and `0xFFB7`, and `0xFFB8` and `0xFFB9`, move together, and for some bodies (e.g. Ryo) an edge of both is sewn: the vertices of the same row of that column of the two panels (the last column for Ryo, below the first row) go to their middle, so the two halves of the jacket stay joined along that edge.

The programs of the maps can change how fast the time of the chains of a character goes (`0x13F`, OsageSpeed, see [MAPINFO](MAPINFO#functions-of-the-game)): its gravity, its phases and the changes of its amplitudes are multiplied by it, and the speed of the body divided. They can also set some values, shared by all the characters, 0 until then (`0x164`, OsageValue):

| Number | Value |
|--------|-------|
| 0, 1 | Length of the first node of each sleeve (`0x0081`) of Lan Di (body `KOK`), 1 for that of the model. E.g. 0.23 in the cutscene 17 of `scene/01/op00`, where the sleeve would hide his arm |
| 10, 11 | Turn of each of these sleeves around X, in degrees |
| 20, 21 | Around Z |
| 30, 31 | Around Y |
| 2 | Wind in the hair of the bodies `SIH`, `SIN`, `HGR`, `MGR`, `SIX` and `SIY` (Shenhua): it pushes the braids (`0x0078`) backwards by this distance, with a slower movement to the sides and up, and 30 times it replaces the gusts in the nodes `0x0079` and `0x0081`. 0.075 in `scene/01/op02`, and up to 0.109, rising little by little, in the ending of `scene/03/mend` |
| 3 | Wind in the hair of the bodies `NZM` and `HGN` (Nozomi): 30 times it replaces the gusts, and turns the hair by 30 degrees per unit, to the side of its sign. 0.2 on the motorbike (`scene/03/nbik`) |

The length and the turns around X and Z replace those that the sleeve takes from the turn of the hand, if any of the three isn't 0 for that side.

The programs of the maps can choose another type of movement for the panels of a character (`0x142`, ClothType, see [MAPINFO](MAPINFO#functions-of-the-game)):

| Type | Movement of the panels |
|------|------------------------|
| 0 | The default: each row takes a part of the speed of the one above (half of it for most bodies), and falls towards the knees or the ankles |
| 1, 2, 5 | Falls straight down. 1 and 2 have their own spheres, the same for every body |
| 4 | Its own spheres, with a wind and a wave by row and column (8 rows of 20, those of the skirt of Shenhua) |
| 6 | As 0, with its own spheres |
| 7 | Its own spheres, all the speed of the row above and a wave by row and column |
| 8 | All the speed of the row above |
| 9 | All the speed of the row above, with a wind on `0xFFB8` (and a fifth of it on `0xFFB9`) and a wave (0.3 times on `0xFFB9`), both stronger in the lower rows |

With all the speed of the row above, the clothes aren't left behind by a character carried by something fast. The wind blows towards the front of the character, at 0.04 m per frame plus a change of up to 0.053 m made of four sines; the wave moves the vertices horizontally, with a different phase for each column. The programs use the types 2 and 4 for Shenhua (`SINF`), 5 and 8 for Ryo (`AKIR`), 7 for Nozomi (`HRSK`) and 9 for Lan Di (`SORY`) on the ship that takes him away (the cutscene of `YARN` in `scene/03/mend`), which moves 0.46 m per frame.

They also set and clear flags of the panels of a character (`0x025`, ClothFlags):

| Bit | Meaning |
|-----|---------|
| `0x02` | At rest: the panels are drawn as in the model, without simulation |
| `0x04` | Still: they keep the last shape drawn. When it is cleared, they hang again from their first row |
| `0x08` | The ground doesn't stop them. Set at first for all the bodies but `CHA`, `SYU` and `KOK` |
| `0x10` | They hang again from their first row at the next frame, which clears it (set by `0x132`, OsageReset) |

The programs leave the clothes at rest during some shots (Ryo, Terry and his men, Nozomi...), and free them from the ground in many cutscenes and fights. In the cutscenes, the bit `0x04` is only set for Shenhua (`SINF`), `TAIJ` and `TJMA`.

## Door signs

Many doors of the shops (`DRnn_nnn` models, e.g. `scene/01/dski/dr13_012.mt5`, `scene/01/dpiz/dr01_009.mt5`) have a small sign that says whether the shop is open or closed. The sign is made of two sibling nodes, children of the node of a door leaf (`0x0C` or `0x07`), with the same transform (usually none) and the same bounding sphere (in some doors, e.g. `DR02_019` of `scene/01/drht`, the centers differ by a few hundredths of a millimeter because the meshes are slightly different): both meshes are in the same place, and only one of them is meant to be shown.

| Node ID | Content |
|---------|---------|
| `0x0D`  | Sign with the **OPEN** text |
| `0x08`  | Sign with the **CLOSE** (or **CLOSED**) text |

The frame of the sign is the same in both meshes; only the polygons of the text change (different UVs on the same texture, which has both words, sometimes with the opening hours). The program of the map chooses the side by the opening hours of the shop, and moves the other one 1000 units down (see [door records](MAPINFO#door-records)). 139 models of the `scene` folders have this sign (counting the copies of the same model in several maps). The IDs `0x08` and `0x0D` are also used by other models (the wheels of the cars, the bones of the characters), but there the two nodes are in different places.

## Invisible meshes

The nodes with 2 in the upper 16 bits of the `id` (e.g. `0x0002FFFF`) have meshes that are not shown in the game. They are found in 42 maps (e.g. `scene/01/dpiz/map01.mt5`, `scene/01/d000/mpk00/MAP05.mt5`, `scene/03/nbik/map20.mt5`) and in `scene/01/op00/op99/0026/JIMENHAL.mt5` and `0030/JYUU.mt5`: 5760 meshes. Their purpose is unknown.

- The whole mesh is untextured: a single [polygon parameters](#polygon-parameters-16-bytes) chunk with the texture bit (bit 3) of `pcw` clear (`0x808C0002` or `0x808C0026`), `tsp` = `0x20000440` and `tcw` = 0, with no texture (`0x0009`) or UV divisor (`0x000B`) chunk. It is followed by strips of type `0x001A` (vertex index, color), 3323 meshes, or by a colors chunk (`0x000E`), a `0x0008` chunk and strips of type `0x0010` (vertex index), 2437 meshes.
- In the maps it works both ways: every mesh of these nodes is untextured, and every mesh of a map without any texture belongs to one of these nodes. Untextured polygons are also found in visible meshes, mixed with textured ones.
- The shapes are simple, and are sized and placed with the `scale` and `position` of the node:

  | Vertices | Meshes | Shape |
  |---------:|-------:|-------|
  | 18       | 3530   | Vertical prism with 8 sides around the Y axis, radius 0.5 and height 1 (from −0.5 to 0.5), plus the centers of the two caps |
  | 16       | 970    | Vertical prism with 8 sides, without the centers of the caps (e.g. the 22 nodes `0x0002FFFF` of `scene/01/dpiz/map01.mt5`, radius 0.25 and height 0.5, with scales from 0.5 to 5) |
  | 12       | 106    | Vertical prism with 6 sides                                                                   |
  | 10       | 24     | Vertical prism with 5 sides                                                                   |
  | 3        | 1130   | Single triangle, all of them in `scene/01/d000/mpk00/MAP05.mt5`, children of a root `0x0002FFFF` without mesh |

  The `polyType` of their mesh header varies (0, 1, 2, 4, 5).
- The value only affects the mesh of the node, not its children: the root of `scene/01/djaz/mpk00/BOLK5DAG.chrm` is `0x0002FFFF`, without mesh, and its children (`0x98`, `0x99`) are textured and visible.

## Animation frames

Some models are animations made of frames: a node without mesh whose children are the frames, 3 or more leaf nodes with a mesh, the same transform and overlapping bounding spheres. Shown at the same time, the frames overlap. They are found in:

| Models                                                         | Frames | Root ID  | Content                                          |
|----------------------------------------------------------------|-------:|----------|--------------------------------------------------|
| `model/object/hat02l*p.mt5`, `hato/`, `scene/0x/mfsy/z4h02l*p.mt5` | 20     | `0x004F` | Pigeon: 12 frames with the wings open (82 triangles), 8 with the wings folded (62 triangles) |
| `model/object/*160201p.mt5`, `gull/`, `scene/0x/mfsy/z*e201p.mt5`  | 17     | `0x004F` | Gull flapping its wings                          |
| `model/object/bf60200g.mt5`                                     | 16     | `0xFFFF` | Bat flapping its wings                           |
| `scene/0x/model/chara/bfa0101g.mt5`                             | 6      | `0xFFFF` | Flame, a different texture in each frame         |

All the frames of a model have the same topology, except the two animations of the pigeon. The frame rate is unknown.

## Faces and hands

The detailed faces (`_F`, e.g. `model/face/aso_f.mt5`, `ASO_F.chrm`) and hands (`_TL`, `_TR`, in `model/hand`) of the characters are separate models that replace a node of the body (`_L`, `_M`): the root node has the mesh, and its negative vertex indices point to the mesh of the parent of the replaced node in the body. Their vertices are in the space of the replaced node, so on their own they are rotated. The ID of the root (its lowest 16 bits) tells the part:

| Part            | Root ID                  | Replaced node of the body | Parent in the body          | Rotation of the replaced node in the body |
|-----------------|--------------------------|---------------------------|-----------------------------|-------------------------------------------|
| Face (`_F`)     | `0x0003`                 | `0xFFBD` (head)           | `0x0001` (or `0x0002`)      | X → −Z, Y → −X, Z → Y                     |
| Left hand (`_TL`)  | `0x000B` (also `0x000A`, `0x000C`) | `0xFFBE`        | `0x000B` (lower arm)        | X → −Y, Y → −Z, Z → X                     |
| Right hand (`_TR`) | `0x0006` (also `0x0005`, `0x0007`) | `0xFFBF`        | `0x0006` (lower arm)        | X → −Y, Y → −Z, Z → X                     |

In 16 of the 83 different bodies (`_L` and `_M` files, by content) the hands are one level lower: the lower arms `0x0006` and `0x000B` have a child `0x0007` and `0x000C` (the wrist, about 0.24 from the lower arm, where the hand is in the other bodies), and `0xFFBF` and `0xFFBE`, with the fingers, are children of them at their origin: `acs_m`, `bib_l`, `bob_l`, `fub_m`, `fuc_m`, `fud_m`, `fuk_m` (Fukusan), `jea_l`, `jnc_l`, `joj_m`, `kok_m` (Lan Di), `mir_l`, `svb_l`, `tuw_l`, `yab_l` and `yea_l`. 66 have the hands under the lower arms, and `doo_l` has no `0xFFBF`. The nodes `0x0007` and `0x000C` have a mesh of their own, the end of the forearm or of the sleeve (56 vertices in `acs_m`, Terry), which stays when the detailed hands replace `0xFFBF` and `0xFFBE`: the negative vertex indices of those hands point to it instead of to the lower arm.

The upper 16 bits of the root ID are `0`, `1`, `4` or `9` (unknown meaning). The rotations are the ones of 154 of the 166 bodies of the game (the rest are posed differently). The meshes of the body nodes `0xFFBD`, `0xFFBE` and `0xFFBF` are low detail versions of the parts that replace them, with about the same bounding box. Most bodies (177 of the 244 `_L` and `_M` files) also have a child `0xFFBC` of the head: the low detail mouth and jaw, also replaced by the face. The game doesn't draw the meshes of `0xFFBD` and `0xFFBC` while the face is shown, but it draws their other children (e.g. the hair strands `0x0078`, `0x0079`). A few faces (e.g. `mgr_f.mt5`) have the root ID `0xFFFF` and only triangles with negative indices.

The mesh of the root of a hand is deformed by the skeleton of the [HM](HM) file with the same three letters (`ykb_hm.bin` for `ykb_tl.mt5` and `ykb_tr.mt5`), posed by the motions of the [HMOT](HMOT) files: that is how the fingers bend. The game draws the detailed hands only while the program of the map shows them (function `0x0DF`, see [MAPINFO](MAPINFO#functions-of-the-game)); else it draws the hands of the body.

The root of a face has two children, the eyes: the nodes `0x4D` and `0x4E` (e.g. at y = −0.031 and +0.031 in `ykb_f.mt5`, 19 vertices each), which turn to look around. The mesh of the root is deformed by the face bones of the [FTBL](FTBL) file with the same three letters (`ykb_ftbl.bin`), posed by the [TALK](TALK) files: that is how the faces blink, speak and change their expression.

## Arms of Ryo

The arms of Ryo of the close-ups (`YKB_UR`, `YKB_UL`, `YKA_UR` and `YKA_UL`, used by the [arm characters](CHRT#arms-of-ryo) of the CHRT scripts) are a chain of the nodes of an arm of the bodies, from the upper arm to the hand. The root has the scale (10, 10, 10) and the rotation (0, 0, 270°); the other nodes have no transform. The vertices have the size of the body (the arm of `YKB_UR` is about 0.75 long), so the arm is 10 times bigger than the scene.

| Model    | Nodes                                   |
|----------|-----------------------------------------|
| `YKB_UR` | `0x40005` → `0x40006` → `0x40008` (hand) |
| `YKB_UL` | `0x4000A` → `0x4000B` → `0x4000D` (hand) |
| `YKA_UR` | `0x40006` → `0x40008`                    |
| `YKA_UL` | `0x4000B` → `0x4000D`                    |

The hand of `YKB_UR` has the same mesh as the right hand `YKB_TR`.

## Textures

### TEXD block (12 bytes)

| Offset | Size | Type    | Name           | Description               |
|-------:|-----:|---------|----------------|---------------------------|
| 0x00   | 4    | char[4] | `id`           | `TEXD`                    |
| 0x04   | 4    | uint32  | `size`         | Size of the block (12)    |
| 0x08   | 4    | uint32  | `textureCount` | Number of textures (can be 0) |

It is followed by blocks with an 8-byte header (`char[4] id`, `uint32 size` including the header):

### TEXN block (MT5)

One per texture, with the same structure as in [PKF](PKF#texn-block-texture) files.

| Offset | Size    | Type     | Name        | Description                         |
|-------:|--------:|----------|-------------|-------------------------------------|
| 0x00   | 4       | char[4]  | `id`        | `TEXN`                              |
| 0x04   | 4       | uint32   | `size`      | Size of the block                   |
| 0x08   | 8       | uint8[8] | `textureID` | Texture identifier                  |
| 0x10   | size−16 | uint8[]  | `data`      | Texture: [PVR](PVR) or DDS          |

### NAME block (CHRM)

| Offset | Size | Type        | Name         | Description                                                   |
|-------:|-----:|-------------|--------------|---------------------------------------------------------------|
| 0x00   | 4    | char[4]     | `id`         | `NAME`                                                        |
| 0x04   | 4    | uint32      | `size`       | 8 + 8 × `textureCount`                                        |
| 0x08   | 8×N  | uint8[8][N] | `textureIDs` | ID of each texture, the `textureID` of a TEXN block of the [PKF](PKF) |

### TEXL block

| Offset | Size | Type         | Name           | Description                                     |
|-------:|-----:|--------------|----------------|-------------------------------------------------|
| 0x00   | 4    | char[4]      | `id`           | `TEXL`                                          |
| 0x04   | 4    | uint32       | `size`         | 16 + 12 × `count`                               |
| 0x08   | 4    | uint32       | `entriesOffset`| Position of the entries (right after this header) |
| 0x0C   | 4    | uint32       | `count`        | Number of entries, equal to `textureCount`      |
| 0x10   | 12×N | Entry[N]     | `entries`      | One entry per texture                           |

| Offset | Size | Type   | Name        | Description                                                         |
|-------:|-----:|--------|-------------|---------------------------------------------------------------------|
| 0x00   | 4    | uint32 | `idOffset`  | Position of the `textureID` of the texture (in its TEXN or NAME block) |
| 0x04   | 4    | uint32 | `unknown1`  | Unknown, always 0 (probably filled at runtime)                      |
| 0x08   | 4    | uint32 | `unknown2`  | Unknown, always 0 (probably filled at runtime)                      |

### PTRL block

A relocation table: the positions of the pointer fields of the file (offsets of the mesh headers, nodes and TEXL entries), sorted, so they can be converted to memory addresses when the file is loaded. The offsets of the header and `entriesOffset` of TEXL are not in the list.

| Offset | Size | Type      | Name       | Description                                 |
|-------:|-----:|-----------|------------|---------------------------------------------|
| 0x00   | 4    | char[4]   | `id`       | `PTRL`                                      |
| 0x04   | 4    | uint32    | `size`     | 12 + 4 × `count`                            |
| 0x08   | 4    | uint32    | `count`    | Number of pointers                          |
| 0x0C   | 4×N  | uint32[N] | `pointers` | Position of each pointer field              |

## Notes

- A CHRM file and the MT5 file of the same model are identical up to `texturesOffset` (e.g. `ATRS500G.chrm` and `model/item/atrs500g.mt5`).
