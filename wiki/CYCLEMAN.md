# CYCLEMAN — Objects of the day of a map

`cycleman.bin` holds data of the objects and the people that move through the day in a few maps, in sections named by a 4-character ID, most of them the ID of a map. Only one section is decoded: `SHUT`, the shops of Dobuita seen from the street, with their shutters and their insides, placed in the map and opened by the hours of the shops.

There are three different files, each in several folders:

| Files                                                                                        | Size    | Sections |
|----------------------------------------------------------------------------------------------|--------:|---------:|
| `scene/01/d000/cycleman.bin`, the same file in `scene/02/d000` and `scene/03/d000`, and `misc/cm_d000.bin` | 629,716 | 20 |
| `scene/01/jomo/cycleman.bin`, the same file in `scene/02/jomo` and `scene/03/jomo`, and `misc/cm_jomo.bin` | 21,064  | 1  |
| `scene/02/mfsy/cycleman.bin`, the same file in `scene/03/mfsy`, and `misc/cm_mfsy.bin`        | 329,144 | 5  |

- **Extension:** `.bin`
- **Magic:** `MOBJ` (`4D 4F 42 4A`)
- **Compression:** none in the game files

## Layout

```
+---------------------------+ 0x00
| Header (8 bytes)          |
+---------------------------+ 0x08
| Section[N] (8 bytes each) |
+---------------------------+ 0x08 + 8 × N
| Data of the sections      |  in the order of the list
+---------------------------+
```

## Header (8 bytes)

| Offset | Size | Type    | Name    | Description             |
|-------:|-----:|---------|---------|-------------------------|
| 0x00   | 4    | char[4] | `id`    | Magic `MOBJ`            |
| 0x04   | 4    | uint32  | `count` | Number of sections      |

## Section (8 bytes)

| Offset | Size | Type    | Name     | Description |
|-------:|-----:|---------|----------|-------------|
| 0x00   | 4    | char[4] | `id`     | ID of the section |
| 0x04   | 4    | uint32  | `offset` | Position of its data in the file. The data of a section ends where the next one starts, the last one at the end of the file |

The sections of the files:

| File   | Sections (size of their data in bytes) |
|--------|----------------------------------------|
| `d000` | `D000` (1008), `JD00` (176), `JU00` (80), `DSBA` (144), `CPDA` (1776), `DCHA` (80), `DKPA` (48), `DAZA` (48), `MNRB` (3008), `DSKI` (48), `DCBN` (48), `DBYO` (112), `MSCR` (613,292), `MCIR` (8180), `DSUS` (80), `DGCT` (80), `DSLT` (48), `SHUT` (1164), `DKTY` (48), `DJAZ` (80) |
| `jomo` | `MSCR` (21,048) |
| `mfsy` | `MS08` (48), `MNRB` (3008), `MSCR` (321,424), `MCIR` (3992), `MFSY` (624) |

Most IDs are those of maps: Dobuita (`D000`) and the places that open onto it (`JD00`, `DSBA`, `DCHA`, `DKPA`, `DAZA`, `DSKI`, `DCBN`, `DBYO`, `DSUS`, `DGCT`, `DSLT`, `DKTY`, `DJAZ`...). The content of the sections other than `SHUT` is unknown: the map sections are *probably* lists of points (their sizes are multiples of 16, and they start with floats), `MSCR` is the largest one in each file (*probably* the schedules of the people), and `MNRB` and `MCIR` start with 4-character names (`GYOU`, `ISU_`).

## SHUT — Shops seen from the street

The section `SHUT` of the `d000` file is the only one with a header of its own: a block `SHF2` with the 16 shops of Dobuita that open onto the street without a door. Each shop has a shutter and, in 13 of them, the inside of the shop (the shelves, the goods, the counter). They are characters of the [CHRT](CHRT) script `CHARA` of the package `shuki` of `scene/0x/d000` (`shuki.pkf` and `shuki.pks`, 什器, the furniture of the shops): the shutters `BS01` to `BS16` (images `*_SHUTTER`, models `DBS9901G` to `DBS9916G`) and the insides `BN01` to `BN16` without `BN02`, `BN04` and `BN11` (images `*_TENPO`, 店舗, models `DBN9901G` to `DBN9916G`). In that script they all have the flag `SLEEP` and no position: this block gives their places.

| Offset | Size  | Type       | Name     | Description |
|-------:|------:|------------|----------|-------------|
| 0x00   | 4     | char[4]    | `id`     | `SHF2` |
| 0x04   | 4     | char[4]    | `map`    | `D000` |
| 0x08   | 4     | uint32     | `count`  | Number of shops (16) |
| 0x0C   | 72×N  | Shop[N]    | `shops`  | The shops |

### Shop (72 bytes)

| Offset | Size | Type     | Name              | Description |
|-------:|-----:|----------|-------------------|-------------|
| 0x00   | 4    | char[4]  | `shutter`         | Character ID of the shutter (`BS01`...) |
| 0x04   | 4    | char[4]  | `inside`          | Character ID of the inside (`BN01`...), 0 if the shop has none (`BS02`, `BS04`, `BS11`) |
| 0x08   | 12   | float[3] | `shutterPosition` | Position of the shutter, in the coordinates of the map models and of the cameras |
| 0x14   | 12   | float[3] | `insidePosition`  | Position of the inside, (0, 0, 0) if none |
| 0x20   | 4    | float    | `angle`           | Angle of the shutter around the vertical axis in degrees (e.g. -90, 15.2, 180). The model of the inside isn't turned: its vertices are turned already by this angle |
| 0x24   | 4    | float    | `unknown`         | Unknown, always 0 |
| 0x28   | 4    | float    | `height`          | *Probably* the height of the shutter: 2.4 in 13 shops, 2.2, 1.2 and 1.0 in the others |
| 0x2C   | 4    | int32    | `opens`           | Opening time, in minutes from midnight (e.g. 600, 10:00) |
| 0x30   | 4    | int32    | `closes`          | Closing time, in minutes from midnight (e.g. 1200, 20:00) |
| 0x34   | 4    | int32    | `unknown`         | Unknown: 15 in 4 shops, 6 in 1, 0 in the others |
| 0x38   | 12   | float[3] | `point`           | Unknown point in front of the shop, at the height 0; (0, 0, 0) in 10 shops |
| 0x44   | 4    | float    | `pointAngle`      | Unknown angle in degrees, with the point |

Placed at their positions, the shutter turned by `angle` and the inside not turned, the models fill the shops of the map models, which are empty: the inside stands in the room of the shop, and the shutter closes its front. The models of the shutters are flat rectangles along the X axis, while the shelves, counters and boxes of the models of the insides are already along the front of their shop (e.g. turned by 15° in `DBN9906G` and by 37° in `DBN9915G`). The shops are *probably* shown open (the inside, without the shutter) from `opens` to `closes`, and closed (the shutter) the rest of the day.

The hours: 10:00 to 20:00 (7 shops, e.g. the pharmacy `YAKKYOKU`, `BN06`), 6:00 to 18:30 (6 shops, e.g. the greengrocer `YAOKATSU`, `BN16`), 6:00 to 22:30 (the florist `AIDA`, `BN01`), 10:00 to 21:00 (`KURITA`, `BN09`) and 9:59 to 20:01 (`ASIA`, `BS02`, a shutter alone). Some are written on the signs of the shops in the map models: the pharmacy shows 10:00 to 20:00, and the florist 7:00 to 22:30.

| Shutter | Inside | Images                              | Position of the inside  | Angle of the shutter | Hours |
|---------|--------|-------------------------------------|-------------------------|------:|--------------|
| `BS01`  | `BN01` | `AIDA_SHUTTER`, `AIDA_TENPO`         | (-60.7, 0, 72.0)        | -90   | 6:00–22:30   |
| `BS06`  | `BN06` | `YAKKYOKU_SHUTTER`, `YAKKYOKU_TENPO` | (-92.3, 0, 59.9)        | 15.2  | 10:00–20:00  |
| `BS16`  | `BN16` | `YAOKATSU_SHUTTER`, `YAOKATSU_TENPO` | (-73.0, 0, 66.3)        | 0     | 6:00–18:30   |

The same `CHARA` script has other sleeping objects without position: bags, newspapers, school bags, a bicycle, scooters (`BA00`, `SO00`, `BIKE`, `CABU`...). Their IDs are also in the other sections of the `d000` file (e.g. `HAL1` 12 times, `BIKE` 8 times): *probably* objects carried or used by the people of the map.
