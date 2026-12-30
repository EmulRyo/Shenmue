# MVS — Shadow volume

An MVS file has the simple bodies whose shadow darkens the map around a character: each one is attached to a node of its [model](MT5), and the game stretches it away from a light to get the volume in shadow (see [Shadows of the characters](MAPINFO#shadows-of-the-characters)).

- **Extension:** `.mvs`, or `.bin` inside the [PKS](PKS)
- **Magic:** `MVSD`
- **Compression:** none

| File | Parts | Vertices | Description |
| ---- | ----- | -------- | ----------- |
| `SYD_MUNE.BIN` of `misc/cold.bin` | 13 | 116 | The one of all the persons |
| `misc/ykb_m.mvs` | 15 | 506 | Of Ryo (`YKB_M`), more detailed |
| `misc/sin_m.mvs` | 15 | 830 | Unknown whose |

## Layout

```
+--------------------------+ 0x00
| Header (0x0C bytes)      |
+--------------------------+ rootOffset
| Part (0x28 bytes)        |  a tree by childOffset and siblingOffset, each with
| Edges, triangles,        |  its own arrays
| vertices, normals        |
+--------------------------+
| ...                      |
+--------------------------+
```

## Header (0x0C bytes)

| Offset | Size | Type    | Name         | Description |
|--------|------|---------|--------------|-------------|
| 0x00   | 4    | char[4] | `magic`      | `MVSD` |
| 0x04   | 2    | uint16  | `unknown`    | 0 |
| 0x06   | 2    | uint16  | `relocated`  | 0; the game sets it when it has turned the offsets into pointers |
| 0x08   | 4    | uint32  | `rootOffset` | First part (0x0C) |

## Part (0x28 bytes)

| Offset | Size | Type   | Name              | Description |
|--------|------|--------|-------------------|-------------|
| 0x00   | 2    | uint16 | `node`            | ID of the node of the character it is attached to (lowest 16 bits of the `id` of the [node](MT5)). Those of `SYD_MUNE.BIN`: 1, 5, 6, 0xA, 0xB, 0xE, 0x10, 0x11, 0x15, 0x16, 0xFFBD, 0xFFBE, 0xFFBF |
| 0x02   | 2    | uint16 | `padding`         | |
| 0x04   | 4    | uint32 | `childOffset`     | Another part, 0 for none |
| 0x08   | 4    | uint32 | `siblingOffset`   | Another part, 0 for none |
| 0x0C   | 4    | uint32 | `verticesOffset`  | Vertices: 3 floats each, in the space of the node |
| 0x10   | 4    | uint32 | `normalsOffset`   | Normals of the triangles: 3 floats each |
| 0x14   | 4    | uint32 | `placedOffset`    | Room for the vertices in the space of the camera, filled by the game |
| 0x18   | 4    | uint32 | `edgesOffset`     | Edges |
| 0x1C   | 4    | uint32 | `trianglesOffset` | Triangles |
| 0x20   | 2    | uint16 | `vertexCount`     | |
| 0x22   | 2    | uint16 | `edgeCount`       | |
| 0x24   | 2    | uint16 | `triangleCount`   | |
| 0x26   | 2    | uint16 | `padding2`        | 0 |

All the offsets are from the start of the file.

## Edge (4 bytes)

| Offset | Size | Type      | Name       | Description |
|--------|------|-----------|------------|-------------|
| 0x00   | 4    | uint16[2] | `vertices` | Indices of its two vertices |

## Triangle (0x18 bytes)

| Offset | Size | Type      | Name       | Description |
|--------|------|-----------|------------|-------------|
| 0x00   | 12   | float[3]  | `normal`   | Out of the body. Same as the one at `normalsOffset`; the game writes here the turned one |
| 0x0C   | 6    | uint16[3] | `vertices` | Indices of its vertices |
| 0x12   | 6    | uint16[3] | `edges`    | Indices of its edges |

The game takes the triangles that face the light: the edges that only one of them has are the outline of the body, whose sides are stretched to close the volume. Some parts have open borders, so their volume is closed by the triangles that face the light and their copy at the other end.
