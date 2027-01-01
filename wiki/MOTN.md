# MOTN — Motions

A MOTN file is a bank of motions (skeletal animations) of characters, with a name for each motion. The motions animate the bones of the [MT5 / CHRM](MT5) models; the cutscenes ([AUTH](AUTH)) and the character scripts ([CHRT](CHRT)) play them by their [motion ID](#motion-ids).

They are stored in the [IPAC](IPAC) block of the [PKS](PKS) files of the scenes, with the `MOTN` extension and names that start with `M_` (e.g. `M_01TE`, `M_D000`, `M_0000`). The game files contain 291 MOTN files (185 different ones: some are repeated in several scenes, e.g. `M_01JA` in `jomo/common01.pks` and `jomo/common03.pks`) in 207 PKS files of `scene/01`, `scene/02` and `scene/03`, from 528 to 1032292 bytes, with 1 to 513 motions each (4180 in total). Most PKS files hold one MOTN; a few hold up to 18. The motions shared by the whole game are in another MOTN file, `motion/motion.bin` (see [Common motions](#common-motions)), and each map has its own ones (see [Motions of the maps](#motions-of-the-maps)).

## Motions of a family of PKS

Some cutscenes are split in several PKS files named `<family>_<suffix>`, next to a PKS with the name of the family. In `scene/01/d000`, `djhn_01.pks` to `djhn_07.pks` hold one cutscene each (`SEQDATA1` to `SEQDATA7`), and only `djhn_01.pks` has a MOTN (`M_JUCE1`, IDs `0x1001`–`0x1004`); `djhn_mot.pks` holds only motions (`M_JUCE2`, IDs `0x1011`–`0x1014`, and `M_JUCE3`, `0x1021`–`0x1024`). The cutscenes without a MOTN play the motions of the other PKS of the family:

| PKS | Motions played | MOTN |
|-----|----------------|------|
| `djhn_02` | `0x1011`, `0x1013` | `M_JUCE2` (`djhn_mot`) |
| `djhn_03` | `0x1021`–`0x1024` | `M_JUCE3` (`djhn_mot`) |
| `djhn_04` | `0x1022`, `0x1023` | `M_JUCE3` (`djhn_mot`) |
| `djhn_05` | `0x1002`, `0x1004` | `M_JUCE1` (`djhn_01`) |
| `djhn_06` | `0x1012`, `0x1014` | `M_JUCE2` (`djhn_mot`) |
| `djhn_07` | `0x1002`, `0x1004` | `M_JUCE1` (`djhn_01`) |

In each case the motions have the length of the last frame played by the commands, and their names are those of the scene and of the characters (e.g. `AKI_AT5A_MISERU_TEGAMI_WANTOJIDOUHANBAIKI_0100`, 1315 frames, and `JIJ_WAN_AT5A_MISERU_TEGAMI_WANTOJIDOUHANBAIKI_0100`, 1252, for Ryo and the shopkeeper `YKHI` in `djhn_05` and `djhn_07`). The PKS of the family name, `djhn.pks`, holds the same motions and the cutscenes `SEQDATA1`–`SEQDATA7` too, in a single MOTN (`M_01JUCE`, `0x1001`–`0x101A`) with other IDs: there, `0x1002` and `0x1004` are `AKI_AT2_SEIKOU_TOUKIYA_YANJIHANKI_0100` and `AKI_IRERU_COIN`.

## Motions of the maps

The map folders (`scene/0N/<map>/`, those with a [MAPINFO](MAPINFO)) hold MOTN files with the `.bin` extension and a name that starts with `m_` (e.g. `scene/01/yq14/m_01114.bin`, `m_0114.bin` and `m_yq14.bin`): 154 files in 45 map folders (82 different ones), not compressed, from 980 to 2769320 bytes, with 17332 motions in total. Their `firstID` is usually `0x1000` (30 files) or `0x800` (16).

The cutscenes of a PKS whose name is the name of a map play the motions of that map, not of the PKS: `scene/01/d000/yq14.pks` has no MOTN, and its `SEQDATA2` plays the motions `0x1001`, `0x1002` and `0x1003` of `scene/01/yq14/m_01114.bin` (`AKI_WHATS_0114`, `OTH_GIA_WHATS_0114` and `OTH_GIB_YOPPARAI_0114`, of 638, 642 and 1007 frames: the last frames played by the commands). The IDs of the files of a map overlap: `m_0114.bin` of the same map also has the IDs `0x1001` and `0x1002`, for other motions (`BKB_KAKOMU_AKIREN_B_0258`, 470 frames, and `BKC_KAKOMU_AKIREN_C_0258`, 296 frames), too short for the commands. The other cutscene of the PKS, `SEQDATA1`, plays the motion `0x1004` from frame 612 to frame 691, while `0x1004` of `m_01114.bin` (`AKI_AITU_MASAKA_0448`) has 80 frames, and no MOTN file of the game has a motion `0x1004` of Ryo that long.

The program of the map tells which file a cutscene plays, with the game function `0x084` (LoadMotionBank, see [MAPINFO](MAPINFO)) next to the load of the cutscene: the program of `scene/01/dnoz` loads `M_01SKI.BIN` with `SEQDATA4.BIN` and `SEQDATA5.BIN`, and `M_01FUL.BIN` with `SEQDATA2.BIN` and `SEQDATA3.BIN`. Both files have IDs from `0x1000`, for different motions: in `SEQDATA4`, Ryo plays `0x1005` from frame 151 to frame 1090, which is `AKI_AT1_KOKUHAKUSURU_NOZOMIKOKUHAKU_0100` (1090 frames) in `m_01ski.bin` and `SIN_NOZ_AT1_NOZOMI_NAMIDA_0100`, a motion of Nozomi of 2315 frames, in `m_01ful.bin`.

- **Extension:** `.motn` (`MOTN` in the [IPAC](IPAC) dictionary)
- **Magic:** none
- **Compression:** none in the game files (the [PKS](PKS) files that contain them are usually [gzipped](Home#compression))

The motion names are in Japanese written in Latin letters, with a prefix for the character (e.g. `AKI_FIND_TELBOOK_F`, `AKI_MAWASU_DAIL_LP_F`, `TMN_KOI_SUISUI_LP`). `LP` marks the loops: their first and last keys are the same.

## Layout

```
+---------------------------+ 0x00
| Header (32 bytes)         |
+---------------------------+ 0x20 (tableOffset)
| Motion table              |  count × 8 bytes
+---------------------------+
| Attribute blocks          |  one per motion, variable size
+---------------------------+ namesOffset
| Name offsets              |  count × 4 bytes
| Names                     |  null-terminated strings
+---------------------------+ dataOffset (multiple of 4)
| Motion data               |
| ...                       |
+---------------------------+ size - 0x20
| Timestamp (32 bytes)      |
+---------------------------+ size
```

`count`, the number of motions, is not stored directly: it is `lastID - firstID - 1`, and also `(name offset 0 - namesOffset) / 4`.

## Header (32 bytes)

| Offset | Size | Type   | Name          | Description                                                     |
|-------:|-----:|--------|---------------|-----------------------------------------------------------------|
| 0x00   | 4    | uint32 | `tableOffset` | Position of the motion table. Always `0x20`                     |
| 0x04   | 4    | uint32 | `namesOffset` | Position of the name offsets                                    |
| 0x08   | 4    | uint32 | `dataOffset`  | Position of the motion data. The offsets of the motions are relative to it |
| 0x0C   | 4    | uint32 | `lastID`      | End of the range of [motion IDs](#motion-ids): `firstID + count + 1` |
| 0x10   | 4    | uint32 | `size`        | Size of the file                                                |
| 0x14   | 4    | uint32 | `firstID`     | Start of the range of [motion IDs](#motion-ids) (e.g. `0x1000`, `0x1400`, `0x7000`, `0x7923`) |
| 0x18   | 4    | uint32 | `lastID2`     | The same as `lastID`, except in `motion/motion.bin`, where it is 0 |
| 0x1C   | 4    | uint32 | `unknown`     | Always 0                                                        |

## Motion IDs

The motions are played by a number, not by their name: the motion `i` of the file (0-based) has the ID `firstID + 1 + i`, so the IDs of a file go from `firstID + 1` to `lastID - 1`. For example, `M_01TE` in `scene/01/d000/auth.pks` has `firstID = 0x1400` and 25 motions (IDs `0x1401` to `0x1419`, `lastID = 0x141A`); the cutscene `SEQDATA0` of the same PKS plays the motion `0x1418` (motion 23, `AKI_SIRABERU_DENWATYOU_ETC_TABACOYA_0100`, 925 frames) from frame 18 to frame 925.

## Common motions

`motion/motion.bin` (1826800 bytes, not compressed) is a MOTN file with the motions shared by the whole game: the walks, the stands, the doors... of Ryo and of the other characters. Its header has `firstID = 0`, `lastID = 0x618` and `lastID2 = 0`: it holds 1559 motions, with the IDs `0x1` to `0x617`, the small motion IDs of the cutscenes ([AUTH](AUTH)). For example, `scene/01/d000/buss/SEQDATA5` plays the motion `0x2DF` on Ryo three times (frames 1–36 of `AKI_AKI_WALK_SP1_LP`, 37 frames) while he walks away from the bus.

- 108 entries are placeholders named `ERROR`, `ERROR_1`… up to `ERROR_142` (the numbers have gaps), scattered through the table (the first is motion 0). They all point to the same data (a keyframe motion of 55 frames) and to the same attribute block, which no named entry uses. The 1559 entries point to 1319 different motions.
- The prefixes are mostly `AKI` (751) and `YKI` (207), then `AK`, `DMY`, `TA`, `RUF`…
- Of the 1559 entries, 1531 are keyframe motions (1292 of [character type](#character-types) 0, 207 of type 13), 19 are sampled and 9 are raw.
- It ends with the same [timestamp](#timestamp) as the other files (`Fri Nov 12 16:10:23 1999`).

## Motion table (8 bytes per motion)

| Offset | Size | Type   | Name         | Description                                                       |
|-------:|-----:|--------|--------------|-------------------------------------------------------------------|
| 0x00   | 4    | uint32 | `dataOffset` | Position of the [motion data](#motion-data), relative to `dataOffset` of the header |
| 0x04   | 4    | uint32 | `attributes` | Position of the [attribute block](#attribute-block) of the motion (from the start of the file) |

The motions are not stored in the order of the table, and two entries can share the same data or the same attribute block. In 3 files (`M_ZAKO` of `drauth.pks`, `M_0000` of `jd00/koji.pks`, `M_EXBS` of `mfbt/mpk00.pks`) several entries are shared; `M_ZAKO` and `M_0000` of `koji.pks` have 513 entries, most of them placeholders named `F1ERROR0`, `F1ERROR1`… that point to the data of another motion and to an empty attribute block.

## Attribute block

A variable-size block of 32-bit words for each motion, between the motion table and the names. Its size is the distance to the next block (the last one ends at `namesOffset`); it is a multiple of 4 and always ends with a word `0`. After the first 12 bytes (unknown) it is a list of entries of bytes: the first byte is the kind of the entry, whose size is in a table of the game (at `0x0C2A265C` of `1ST_READ.BIN`: 4 bytes for the kind 1, 8 for 2, 20 for 4, 4 for `0x13`...). A kind 0 or 8 ends the list (code at `0x0C10C460`). The entry `0x13` marks the [mirrored motions](#mirrored-motions); the meaning of the others is unknown.

- 2597 of the 3753 different blocks are 16 bytes of zeros, and 569 are `0, 0, 0, 0xFFFF0001, 0`.
- The rest (up to 188 bytes) start with three words (often 0) followed by a list of words that looks like a stream of commands at given frames: e.g. `0x00000008`, then pairs such as `0x00120001 0x00050008` and `0x01120001 0x00050008` (same values for `0x0012` and `0x0112`, probably the left and right side), or `0x05040005 0x001B76AB`.
- An entry of kind `0x18` changes the [trail of the blows](MAPINFO#trail-of-the-blows) of the character when its frame is played: its byte 3 is the part of the body (0 for none; a mirrored motion exchanges the arms, 4 and 5, and the legs, 6 and 7), and its bytes 4 and 5 the copies and the steps.

## Names

`namesOffset` points to `count` uint32 offsets (from the start of the file), one per motion in the order of the table. Each one points to a null-terminated name. The names follow the offsets, padded with zeros up to `dataOffset`.

## Motion data

Every motion starts with a 32-bit word:

| Bits  | Name     | Description                                                                     |
|------:|----------|---------------------------------------------------------------------------------|
| 0–14  | `frames` | Length of the motion in frames: the keys go from frame 0 to frame `frames - 1` (`frames + 1` samples in the [sampled motions](#sampled-motions)) |
| 15    | `wide`   | The keyframe counts are uint16 instead of uint8 (61 motions, from 446 to 4412 frames) |
| 16–31 | `type`   | `0xFFFF`: [sampled motion](#sampled-motions). Bit 31 set: [raw motion](#raw-motions). Otherwise a [keyframe motion](#keyframe-motions), and the value is a [character type](#character-types) (0 to 20). The raw motions use the same values in bits 16–30 |

| Variant   | Motions | Files |
|-----------|--------:|-------|
| Keyframe  | 3661    | all   |
| Sampled   | 58      | objects and animals (e.g. the fish of `M_UO`, the birds of `M_TORI`) |
| Raw       | 69      | `M_EXBS` (`mfbt/mpk00.pks`), `M_CTER` (`d000/cterbase.pks`), `M_0000` (`jd00/koji.pks`) |

(Counts of different motions, without the repeated files.)

### Keyframe motions

The usual format: the motion is a list of channels (one value of one bone), and each channel is a curve of keys stored in four sections. All the offsets are relative to the start of the motion.

```
+---------------------------+ 0x00
| Header (12 bytes)         |
| Bone list                 |  uint16 per bone, ends with 0
+---------------------------+ offsets[0]
| Keyframe counts           |  one per channel
+---------------------------+ offsets[1]
| Keyframe frames           |
+---------------------------+ offsets[2]
| Key types                 |  2 bits per key
+---------------------------+ offsets[3]
| Values                    |  float16
+---------------------------+
```

| Offset | Size | Type      | Name      | Description                                                |
|-------:|-----:|-----------|-----------|------------------------------------------------------------|
| 0x00   | 4    | uint32    | `frames`  | [Frame count and flags](#motion-data)                      |
| 0x04   | 8    | uint16[4] | `offsets` | Position of each section                                   |
| 0x0C   | 2×N  | uint16[]  | `bones`   | Bone list, ended by a value `0`. `offsets[0]` is just after the end |

**Bone list.** Each uint16 is a bone and the channels it animates:

| Bits | Description                                                                           |
|-----:|---------------------------------------------------------------------------------------|
| 0–2  | Never set                                                                             |
| 3    | Rotation Z                                                                            |
| 4    | Rotation Y                                                                            |
| 5    | Rotation X                                                                            |
| 6    | Position Z                                                                            |
| 7    | Position Y                                                                            |
| 8    | Position X                                                                            |
| 9–15 | Bone number (0 to 42)                                                                 |

The channels are numbered in the order of the list, and inside a bone from bit 8 down to bit 3, i.e. X, Y, Z. Almost every bone has only the rotation (`0x038`). Bone 0 (the hips) has position and rotation (`0x1F8`); its position Y is the height of the hips (about 1.13). A few bones have only the position (`0x1C0`), between bones with rotation (e.g. `5r 8p 9r`): they are the positions that the head, the hands and the feet reach (see [Skeleton](#skeleton)). The bone numbers are not the node IDs of the [MT5 / CHRM](MT5) models: a body has the nodes `0x01`, `0x04`–`0x06`, `0x09`–`0x0B`, `0x0E`, `0x10`–`0x13`, `0x15`–`0x18`… (e.g. `TAT_M.chrm`), with no node for some of the bones of the motions, and no bone for some of the nodes.

**Bone sets.** All the keyframe motions use one of three sets of bones (`p` = position, `r` = rotation, `pr` = both). A motion lists the bones of its set, and some motions leave out a few of them.

| Set | Motions | Character types | Bones |
|-----|--------:|-----------------|-------|
| Human | 3381 | 0–5, 7, 8, 10, 12, 13 | `0pr 1r 5r 8p 9r 12r 15p 16r 18r 20p 21r 23p 25r 26r 29p 30r 31r 32r 35p 36r`. 211 motions add `4r` and `11r` |
| Human, other numbering | 121 | 9, 15, 19 | `0pr 1r 5r 8p 9r 11r 14p 15r 16r 18p 19r 21p 23r 24r 27p 28r 29r 30r 33p 34r`: the same structure as the human set, from bone 11 on numbered one or two lower |
| Quadruped | 115 | 18, 20 | `0pr 1r 4r 5r 8p 9r 10r 11r 14p 15r 16r 17r 18r 19r 21p 22r 25r 27p 31r 32r 35p 36r 37r 38r 41p 42r`. Some add the ears, `29r 30r` (e.g. `KCT_YOKOTAWARU_TABERU`). See [skeleton of the animals](#skeleton-of-the-animals) |

(Counts of different motions, without the repeated files. One motion of type 20 is in the second set but with the bones of the quadruped one.)

The bones left out are not always the same, and the highest bone of a motion is not always the last of its set. In the 1559 entries of `motion/motion.bin`:

- 370 leave out the shoulders (bones 25 and 31), e.g. `AKIRA_BPK_MISS`.
- 11 leave out the rotations of the hands (30 and 36), e.g. `AKI_AKI_L_STAND`, so their highest bone is 35. 4 more (`TA_NG_IP_NA_WA`) also leave out the rotation of the head (21).
- 13 are motions of a part of the body, without the hips (bone 0) or the legs: one arm (`AKI_UDE_AISATU`: `31r 32r 35p 36r`; `AKI_AKI_BAG_L`: `26r 29p 30r`), the upper body (`AKI_PART_HARAU_R`: `18r 20p … 36r`), or one arm of the second set (`SIN_NOZ_YS00_R_ST`, type 15: `29r 30r 33p 34r`). Their positions are those of a character standing (e.g. the wrist of `AKI_UDE_AISATU` at the height of the head when the hand is raised), so they are *probably* played over another motion that moves the rest of the body.

#### Skeleton

The motions don't animate the nodes of the models one by one: they give the hips, the rotations of a few parts of the body, and the **positions that the head, the hands and the feet reach** (inverse kinematics). The knees and the elbows are not in the motions: their bones (e.g. 6, 7, 27, 28) are never used, and their bend comes from the distance between the hip or the shoulder and the position of the foot or the hand. The meaning of the bones below was found by comparing the motions of Ryo (`AKI_*`) with his model `YKB_M.MT5`, in which the legs measure 0.838 (thigh 0.393, shin 0.445) and the arms 0.492 (upper arm 0.243, forearm 0.249).

All the positions are in the space of the character, with the floor at y = 0 and the front at −Z: they are not relative to the hips. The rotations are relative to the bone in the Parent column.

Bones of the human set (the numbers of the second set in parentheses, when they differ):

| Bone | Channels | Parent | Part | Node of the bodies | Description |
|-----:|----------|-------:|------|--------------------|-------------|
| 0    | p, r | — | Hips | — | Position of the hips (y ≈ 1.13 for Ryo standing, 0.56 in the motions of characters sitting on a seat that is not in the motion, e.g. `OTH_TKA_KAIWA_LP_HB_A`) and rotation of the whole body. The position moves the character in the walks, up to several meters. The rotation can change from one frame to the next between two ways of writing the same rotation, `(x, y, z)` and `(x + 0.5, 0.5 - y, z + 0.5)` turns, with keys whose tangents are of about 25 turns per second: in `AK_KOUTEN_KI_01` it is `(-0.09, -0.444, -0.029)` at frame 6 and `(0.41, -0.056, 0.471)` at frame 7, the same rotation, and the curves between both frames go through other ones |
| 1    | r | 0 | Pelvis | `0x0E` | About a quarter turn around Y (`(0, 0.25, 0)`, or other angles of the same rotation such as `(0.25, 0.25, 0.25)`) when the pelvis is as in the models. With this rotation, the positions of the feet are within reach of the legs of `YKB_M` in 199 of the 204 motions of Ryo; with the pelvis turned as the torso, only in 106 |
| 4, 11 | r | 3 | Hip | — | In 211 motions only. The hips of the +Z and −Z sides in the skeleton of the game (at `(-0.110, 0, ±0.056)` from the end of the pelvis, bone 3), parents of the thighs; the models of the people have no node for them, unlike the [animals](#skeleton-of-the-animals) |
| 5    | r | 1 | Thigh | `0x10` | Rotation of the thigh, which is not the direction of the leg: in `AKI_QOK_QOK_HIGHKICK_HB_QTE` it only turns around the axis of the thigh (X) while the ankle goes from the floor to above the head. It gives the plane in which the knee bends, once the leg points to the ankle position (see [how the game poses a body](#how-the-game-poses-a-body)) |
| 8    | p | | Ankle | `0x12` | Position of the ankle (y ≈ 0.12 standing), on the +Z side of the pelvis of the models |
| 9    | r | | Foot | `0x12` | Rotation of the foot, about 0 when it is flat on the floor and points to the front (*probably* in the space of the character) |
| 12 (11) | r | 1 | Thigh | `0x15` | As bone 5, for the other leg |
| 15 (14) | p | | Ankle | `0x17` | As bone 8 |
| 16 (15) | r | | Foot | `0x17` | As bone 9 |
| 18 (16) | r | 0 | Torso | `0x01` | Rotation of the torso. In `motion/motion.bin` it starts at `(0, 0.25, 0)` in 694 motions, the rest of the pelvis (bone 1), and at about `(0.25, 0, 0.25)`, the angles of the node `0x01` of the models, in 149 (other values in the rest, mostly `(0, y, 0)` with y from 0.1 to 0.45, e.g. 0.38 in `AK_TA_SY_F`). The two are a quarter turn apart, but both have the Z axis (the side of the torso) along the same axis, so the direction of the torso comes from the position of the head (bone 20): the torso is aimed at it |
| 20 (18) | p | | Head | `0xFFBD` | Position of the head. It is at 0.380 from the hips (median), the length of the torso of Ryo (0.381), but the rotation of bone 18 alone doesn't always bring the head there (it ends more than 0.5 away in 10% of the frames): the torso turns to point to it. In some fast motions it gets much closer to the hips, also at a key of both: in `AK_TA_SY_F` (10 frames) it is at 0.38 at frames 0 and 10 but at 0.25 at frame 4 (hips `(0, 0.88, -0.42)`, head `(-0.06, 1.05, -0.60)`), and the rigid torso can't reach it |
| 21 (19) | r | 18 | Head | `0xFFBD` | Rotation of the head, with the angles of the node `0xFFBD`. In `motion/motion.bin` it starts at `(0.5, -0.25, 0)` in 562 motions, `(0.25, 0, 0.25)` in 326, `(-0.25, 0, -0.25)` in 315 and `(-0.25, -0.5, -0.25)` in 71, whatever the rotation of the torso: they are quarter or half turns apart around the Z axis of the head (its top), which is the same in all of them, and the face looks to the front, a side or the back. E.g. `AKI_AKI_PORI_ST` starts at `(0.25, 0, 0.25)`, the face to the back of `(-0.25, 0, -0.25)`, `AKI_AKI_PORI_ST` starts there and goes to `(0.226, 0.475, 0.052)` (head bowed, held by `AKI_AKI_PORI_LP`), and `AKI_AKI_PORI_EN` goes back; their look position (bone 23) stays in front of the face all along, so the face follows the look position and this rotation only gives the tilt. The look position can jump from one frame to the next (e.g. from the left to the right of the head between frames 0 and 1 of `AKI_AKI_LOW_S1`) |
| 23 (21) | p | | Look | — | A point 0.2 in front of the face, on the X axis of the head (where the face looks): the point the head looks at |
| 25 (23) | r | 18 | Shoulder | `0x09` | Small rotation of the shoulder (under 0.06 turns) |
| 26 (24) | r | 25 | Upper arm | `0x0A` | Rotation of the upper arm (around Z about ±0.5, the 180° of the node `0x0A`), as bone 5 for the elbow. A few motions have about 0 around Z instead, half a turn away, for the whole motion and for both arms (e.g. `JIJ_WAN_AT1_WANTOJIDOUHANBAIKI_0100` in `djhn`, while the other `JIJ_WAN_*` motions of the same cutscenes have about −0.46): Z is the axis around which the elbow bends, so *probably* only the X and Y rotations count, giving the plane of the bend |
| 29 (27) | p | | Wrist | `0xFFBE` | Position of the wrist. It is the arm of the −Z side of the models: from the other shoulder it is out of reach in 188 of the 204 motions of Ryo |
| 30 (28) | r | — | Hand | `0xFFBE` | Rotation of the hand, small: relative to the forearm |
| 31 (29) | r | 18 | Shoulder | `0x04` | As bone 25, for the arm of the +Z side |
| 32 (30) | r | 31 | Upper arm | `0x05` | As bone 26 |
| 35 (33) | p | | Wrist | `0xFFBF` | As bone 29 |
| 36 (34) | r | — | Hand | `0xFFBF` | As bone 30 |

**Swapped arms.** In the motions of the [character types](#character-types) 4 (`GAK`, `JAK`: Ryo as a child), 5 (`GEN`, `GIW`), 7 (`JIJ`) and 19 (`PNW`), the two arms are swapped: bones 25, 26, 29 and 30 are the arm of the +Z side and bones 31, 32, 35 and 36 the arm of the −Z side, while the legs keep their sides. Over the motions of `scene/01` and `motion/motion.bin` (taking the side from the direction the face looks, bone 23 from bone 20), the wrist of bone 29 is on the −Z side in 1213 of the 1292 motions of type 0, 280 of 314 of type 13 and 115 of 119 of type 10, and on the +Z side in all the 5 motions of type 4, all the 37 of type 7 and 13 of the 17 of type 5; the wrist of bone 27 of type 19 (other numbering) is on the +Z side in 118 of its 125 motions (counting the motions with a different name or length). The ankle of bone 8 is on the +Z side in almost all of them, whatever the type. The rotations follow: the median X rotation of the upper arm is positive for bone 26 and negative for bone 32 in types 0 and 13 (0.068 and −0.056 in type 0), and the opposite in types 4, 5, 7 and 19 (−0.135 and 0.114 in type 7, −0.063 and 0.058 for bones 24 and 30 in type 19). The models of these characters (e.g. `JKB_M.chrm`, young Ryo, in `scene/01/yd01/sakr`) have the arms as the others.

The rest of the pelvis differs from the models: the node `0x0E` is a child of the torso turned 180° around Z, while bone 1 is relative to the hips and is a quarter turn around Y in the same pose. The rotations of the motions don't depend on how the body is turned in the file: in a few models the nodes above the torso are turned (e.g. 180° around Y in `OGM_L.chrm`), or the torso itself (`BAT_L.chrm` has `(270°, 0°, 90°)`, the usual rest turned 180° around Y, with the rest of the body turned with it). Bone 3 has a position in a single motion. The toes (`0x13`, `0x18`), the fingers and the faces of the models have no bones.

#### How the game poses a body

The game executable (`1ST_READ.BIN`, table at `0x0C2A22C4`) holds a skeleton for each [character type](#character-types): the bones of the set with their parent, their offset (the lengths of the limbs) and what the motion gives for each one. The models are made to it: the offsets of `YKB_M` (type 0) and `KOK_M` (Lan Di, type 9: arms 0.260 and 0.243, head 0.420 from the hips) match their skeletons. The motion is played on the skeleton of the character's type, its positions scaled by the height of the hips of that skeleton over the one of the motion's type (1.150 for type 0, 1.199 for type 9, 0.908 for type 4…). In the skeletons of the types 4, 5, 7 and 19 the two wrists are swapped, which gives the [swapped arms](#skeleton) above.

The pose is then built from the hips (code from `0x0C109C54`), with these rules:

- **Aim.** A bone *aimed* at a position takes the rotation of the motion, then turns so that its X axis points to the position, with its new Y axis in its old XY plane (its Z axis stays as close as it can: the side of the torso, the top of the head).
- **Torso and head.** The torso (bone 18) is aimed at the position of the head (bone 20), from the hips. The head (bone 21) is aimed at the look position (bone 23), from where the head ends; the face looks along its X axis. The turn is limited to 78.8° to each side and 22.5° down, unless the program frees the neck, as most do before a cutscene ([reach of the neck](MAPINFO#reach-of-the-neck)). The programs can turn it elsewhere ([LookAt](MAPINFO#where-the-characters-look)).
- **Legs and arms** (code at `0x0C109794`). The thigh (bone 5) and the upper arm (bone 26) are aimed at the ankle or the wrist. The limb bends in that bone's XY plane: the joint at the hip or the shoulder turns around Z by the angle of the triangle of the two lengths and the distance to the target (law of cosines, the distance clamped to the reach), the knee or the elbow by the outer angle, the knees to +Y and the elbows to −Y. Without a target (the raw motions) the knee and the elbow take their own rotation.
- **Feet and hands.** The ankle and the wrist are only placed at the end of the limb. The rotation of the foot (bone 9) is in the space of the character, whatever the shin; the rotation of the hand (bone 30) is relative to the forearm.

When a motion is changed, the game blends the two: the rotations of each bone (and the aimed ones) with a quaternion interpolation, the targets linearly.

##### Twist of the arms

The motions turn the arms around their length: the upper arm (bone 26) can be up to 80 degrees or more away from how the shoulder alone would leave it. The game takes a part of that turn off the upper half of the arm, so that the sleeve isn't wrung at the shoulder. The forearm and the hand don't change. At each frame (`0x0C10E74E` and `0x0C1107E4` of `1ST_READ.BIN`):

1. A share, 0 at first, goes up by 0.05 to the value of the program (0.5, or that of [ArmTwist](MAPINFO#functions-of-the-game)) if the hips are nearer than 10 m from the camera, else down by 0.05 to 0.
2. If the share is 0, there is no correction. Otherwise the shoulder (bone 25) and the bent upper arm are both aimed at the wrist: they only differ in a turn around X, the twist.
3. The angle of each arm goes 2 % of the way to the twist times the share.
4. The upper arm is turned back by that angle around its X axis.

It takes about 50 frames to do most of the turn. E.g. the arms of `TAIJ` in `scene/02/ms8a/SEQDATA7` are twisted 70 degrees, and turned back 35.

**Skeleton entries.** Each skeleton of the table is a count (uint16) followed by one 36-byte entry per bone, in the order of the bone numbers of the motions:

| Offset | Size | Type     | Name       | Description |
|-------:|-----:|----------|------------|-------------|
| 0x00   | 1    | uint8    | `id`       | Joint of the body, the same in all the skeletons (e.g. `0x01` the torso, `0x04` the head, `0x1D` the hip of the +Z side). Not the node IDs of the models |
| 0x01   | 1    | uint8    | `kind`     | 0 or 1 a rotation of the motion, 2 the root of an inverse kinematics chain, 3 a joint of a chain, 4 the end of a chain (a position of the motion), 6 the hips (bone 0) |
| 0x02   | 1    | uint8    | `ik`       | Of a root: 1 aimed at the end of its chain (torso, neck, head), 2 two bones (legs, arms). Of the joint at the middle of a two-bone chain (the knee or the elbow): the side of the bend, 1 to +Y (the knees of the people), 0 to −Y (the elbows, and all the legs of the animals) |
| 0x03   | 1    | uint8    | `space`    | Of an end: 1 if the rotation of the next bone (the foot) is in the space of the character, 0 if relative to the limb (the hand) |
| 0x04   | 1    | uint8    | `unknown`  | 0 or 1 |
| 0x05   | 1    | uint8    | `children` | Number of children |
| 0x06   | 1    | uint8    | `mirror`   | Index of the same bone of the other side, on the bones of one side; 0 otherwise |
| 0x07   | 1    | uint8    | `mirrorRule` | How the rotation changes in a [mirrored motion](#mirrored-motions), 0 to 4 |
| 0x08   | 12   | float[3] | `position` | Relative to the parent: the lengths of the limbs |
| 0x14   | 12   | int32[3] | `rest`     | Rotation at rest, around X, Y, Z (`0x10000` = 360°) |
| 0x20   | 4    | uint32   | `children` | Address of the indices of the children (uint8 each) |

A bone aimed at a position that the motion doesn't give keeps its rotation, and the joint after it its rest (e.g. the neck of the animals). With the position, the joint takes the aim, without its rest.

#### Mirrored motions

The game can play a motion as seen in a mirror, with the left and the right of the body swapped: a turn to the left becomes a turn to the right. The motions that programs and the game itself play are mirrored if their [attribute block](#attribute-block) has an entry `0x13`: 62 of `motion/motion.bin`, mostly those of a right side, which share the data of the left one (e.g. `AKI_AKI_WALK090_R` and `AKI_AKI_WALK090_L`, `AKI_AKI_TURN045_R` and `_L`), and a few of other files (e.g. `EXB_AKI_AKI_WALK045_R` of `scene/01/free/m_exbf.bin`). The motions of the commands of the cutscenes ignore that entry, and are mirrored if the command [says so](AUTH#commands) (code at `0x0C10D0CC` and `0x0C10D5EE`). A motion played on a part of the body ([PartMotion](MAPINFO), `0x0A1`) has its own state: mirrored if either its attributes or the last argument of the call say so, but not both (code at `0x0C10D7F6`).

Each bone with a side takes the channels of the bone of the other side (`mirror` of the [skeleton](#skeleton)), the positions change the sign of X, and the rotations change by the `mirrorRule` of the bone (table at `0x0C2A24EC`), in turns:

| Rule | Bones | Rotation (x, y, z) becomes |
|-----:|-------|----------------------------|
| 0    | Hips and feet | (x, −y, −z) |
| 1    | Pelvis and torso | (−x, −y − 0.5, −z) |
| 2    | Head | (−x − 0.5, −y, z) |
| 3    | Thighs, shoulders, upper arms and hands | (−x, −y, z) |
| 4    | The rest | unchanged |

#### Skeleton of the animals

The dogs (type 18, `DOG`) and the cats (type 20, `KCT`) have skeletons of their own in the table, with 43 bones: hips between the pelvis and the thighs, a tail, a neck and ears, and the front legs numbered as the arms of the people. The models of the animals are made to them: their nodes are the bones of the skeleton at rest, the rotations of the bones of a chain combined (e.g. the node `0x02` of the neck is turned 48.1° around Z, the 1.67° of bone 22 and the 46.45° of bone 23; the upper arm `0x05` of `KC1_M.chrm`, the kitten, 170.6°, the −90° of bone 38 and the −99.4° of bone 39). The positions below are those of the skeletons of the dogs and of the cats (`DG2_M.chrm` of `stream/humans/DOGA.pks` measures the same; `KC1_M.chrm` the same but 0.047 instead of 0.052 for the paws).

| Bone | Channels | Parent | Part | Node of the dogs (cats) | Description |
|-----:|----------|-------:|------|-------------------------|-------------|
| 0    | p, r | — | Hips | — | Position and rotation of the body. Height at rest 0.40 (dogs), 0.12 (cats); 0.063 in `KCT_YOKOTAWARU_TABERU`, where the kitten lies |
| 1    | r | 0 | Pelvis | `0x0E` | As bone 1 of the people: `(0, 0.25, 0)` at rest |
| 2, 3 | — | 1 | Pelvis | — | Joint and end of the pelvis, 0.162 (0.079) behind the hips: the hind legs and the tail hang from bone 3 |
| 4    | r | 3 | Hip | `0x0F` (`0x14`) | Rotation of the hip of the +Z side of the dogs (the −Z side of the cats) |
| 5    | r | 4 | Thigh | `0x10` (`0x15`) | As bone 5 of the people: aimed at bone 8, the leg bends in its XY plane |
| 6, 7 | — | | Knee | `0x11` (`0x16`) | Joints of the leg: bone 7 is the shin, 0.114 (0.036) from the thigh |
| 8    | p | | Foot | `0x12` (`0x17`) | Position of the foot, 0.095 (0.030) from the shin |
| 9    | r | | Foot | `0x12` (`0x17`) | Rotation of the foot, in the space of the character |
| 10–15 | r, r, —, —, p, r | | Hind leg | `0x14`–`0x17` (`0x0F`–`0x12`) | As bones 4 to 9, for the other side |
| 16–18 | r | 3 | Tail | `0x37`–`0x39` | Rotations of the three parts of the tail, each relative to the previous one |
| 19   | r | 0 | Torso | `0x01` | Rotation of the torso, aimed at bone 21. At rest `(0, 90°, 0)` for the cats, `(270°, 88.33°, 270°)` for the dogs (−1.67° around Z) |
| 20   | — | 19 | Torso | — | Joint |
| 21   | p | | Neck | `0x02` | Position of the base of the neck, 0.164 (0.083) from the hips |
| 22   | r | 21 | Neck | `0x02` | Rotation of the neck. Bone 23 adds 46.45° around Z, its rest: nothing aims it (bone 24 has no channel) |
| 23, 24 | — | | Neck | — | Joint and end of the neck: the head is 0.155 (0.019) from its base |
| 25   | r | 24 | Head | `0xFFBD` | Rotation of the head, aimed at bone 27, as bone 21 of the people |
| 26   | — | 25 | Head | — | Joint: the node of the head is its frame |
| 27   | p | | Look | — | A point 0.135 (0.053) in front of the face, which the head looks at |
| 28   | — | 26 | Ears | — | Base of the ears |
| 29, 30 | r | 28 | Ears | `0x3A`, `0x3B` | Rotations of the ears of the −Y and +Y sides of the head of the dogs (+Y and −Y for the cats, whose models have no ears) |
| 31–36 | r, r, —, —, p, r | 21 | Front leg | `0x09`, `0x0A`, `0x0B`, `0xFFBE` | The leg of the −Z side, as the arm of the people (bones 25 to 30): shoulder, upper arm aimed at the paw, two joints (34 is the forearm), position of the paw, rotation of the paw relative to the forearm |
| 37–42 | r, r, —, —, p, r | 21 | Front leg | `0x04`, `0x05`, `0x06`, `0xFFBF` | The leg of the +Z side |

All four legs of the animals bend to −Y, as the elbows of the people: the hind legs of the models fold with their hock to the back. The models of the dogs come with a lighter one without paws, feet and ears (17 nodes, in the same packages), and `DOGC.pks` has one without front legs. `DG1_M.chrm` of `scene/03/dxms/xmas.pks` (the dog of the Christmas Dobuita) has no shoulder: its upper arms `0x05` and `0x0A` hang from the torso `0x01`, so bones 31 and 37 move no node.

`xmas.pks` also has the 21 dog motions of `scene/02/free/m_dog.bin` with the same IDs (`0xEA01` to `0xEA15`), which the program of `scene/03/dxms` plays: `scene/03/free/m_dog.bin` has only `0xEA01`. In its cutscene 5 the dog walks with `0xEA05` (`DOG_DOG_WALK3_LP`), played by PlayMotion ([MAPINFO](MAPINFO#functions-of-the-game)) with no motion command of the [AUTH](AUTH) file. The game finds a motion ID in the first loaded file whose `firstID` and `lastID2` enclose it (`0x0C092F14` of `1ST_READ.BIN`).

The other skeletons of animals in the table, types 16 (41 bones) and 17 (42 bones), are numbered differently (e.g. the torso is bone 19 in type 16 and 17 in type 17, with one bone of tail). The raw motions of the cat (`EXB_CAT_*`, type 16) have bones up to 42 in their mask, out of the skeleton of type 16: how they map is unknown. `DOG_DOG_WALK_LP` of `free/m_dog.bin` (type 18) has yet another numbering, with bones up to 44 (`0pr 1r 4r 7p 8r 9r 13p 14r 15r 19p 20r 23p 24r 27r 29p 31r 32r 33r 34r 37p 38r 39r 40r 43p 44r`), which fits no skeleton of the table; the 21 dog motions of `free/m_free.bin` use the quadruped set.

**Section 0 — Keyframe counts.** One uint8 per channel (uint16 if `wide` is set): the number of keys of the channel besides the first and the last one, which always exist. If the next section uses uint16 and the size is odd, one padding byte follows.

**Section 1 — Keyframe frames.** For each channel in order, the frames of its inner keys: uint8 if `frames` is 255 or less, uint16 otherwise. The first key is at frame 0 and the last one at frame `frames - 1`; neither of them is stored. No inner key of the 1531 keyframe motions of `motion/motion.bin` is at frame `frames - 1`, and the channels with only these two keys move at the speed of their tangents only with the last key there: e.g. the hips of the walk `0x2DF` of Ryo (37 frames) go from Z = -0.040 to Z = -1.479 with tangents of -1.20 units per second, 0.040 per frame, which takes 36 frames. The frames grow, but two keys can have the same frame (683 channels), which makes a jump in the value.

**Section 2 — Key types.** For each channel in order, 2 bits per key (counting the first and the last one), 4 keys per byte starting with the highest bits; every channel starts on a new byte and the unused bits are 0. One padding byte follows if needed to make `offsets[3]` even. The type is the number of values the key stores in section 3:

| Type | Values | Description                                                                   |
|-----:|-------:|-------------------------------------------------------------------------------|
| 0    | 0      | No value. Channels with type 0 in all their keys (e.g. unused rotation axes) are common, so the value is probably 0 |
| 1    | 1      | `value`                                                                       |
| 2    | 2      | `tangent`, `value`: the slope of the curve at the key                         |
| 3    | 3      | `tangent`, `tangent`, `value` (probably the slopes before and after the key)  |

Most inner keys are of type 2; the first and last keys are usually of type 1 or 2.

The tangents are in units per **second**, at 30 frames per second: over the 381980 inner keys of type 2 of the files, the tangent divided by the slope between the previous and the next key (in units per frame) has a median of 29.99. The curves between two keys are *probably* cubic Hermite curves with these tangents (and a slope of 0 at the keys of type 1).

**Section 3 — Values.** float16 (IEEE 754 half precision) values for each channel in order, and inside a channel for each key in order, as many as its type says. Section 3 ends exactly at the end of the motion. Positions are in the units of the models (meters). Rotations are in **turns** (1 = 360°), around X, then Y, then Z, as the rotations of the nodes of the [MT5](MT5) models: the torso (bone 18) of the motions of Ryo is about `(0.25, 0, 0.25)`, the rotation (90°, 0°, 90°) of the node `0x01` of his model `YKB_M.MT5`, and the head (bone 21) about `(-0.25, 0, -0.25)`, like the node `0xFFBD` (270°, 0°, 270°). The same rotation can be written with other angles (e.g. `(-0.24, 0.48, -0.25)` for `(0.25, 0, 0.25)`).

Example (`scene/01/jomo/common01.pks`, `M_TBLK`, motion 0 `AKI_KAIWA_LP_DENWA_HADUKIKE`, 60 frames):

```
bone list    0x01F8 (bone 0, pos+rot) 0x0238 (bone 1, rot) 0x0A38 (bone 5, rot) 0x11C0 (bone 8, pos) ... 0 → 63 channels
channel 1    bone 0 position Y   counts 1  frames [0] 30 [59]  types 2 2 2
             values (-0.0011, 1.1309) (-0.0046, 1.1299) (-0.0011, 1.1309)
channel 3    bone 0 rotation X   counts 0  frames [0] [59]     types 3 1
             values (-0.0061, 0.0, -0.0010) (-0.0010)
```

### Sampled motions

`type` is `0xFFFF`. The motion stores, for each node, up to 6 channels with one signed 16-bit value per frame (`frames + 1` values). Used for objects and animals (e.g. fish and birds), not for the characters. All the offsets are relative to the start of the motion.

| Offset | Size  | Type    | Name       | Description                                    |
|-------:|------:|---------|------------|------------------------------------------------|
| 0x00   | 4     | uint32  | `frames`   | [Frame count](#motion-data) and `0xFFFF`       |
| 0x04   | 2     | uint16  | `unknown`  | Always `0x3C00`                                |
| 0x06   | 2     | uint16  | `unknown`  | Always 0                                       |
| 0x08   | 2     | uint16  | `count`    | Number of nodes                                |
| 0x0A   | 2     | uint16  | `unknown`  | Always 0                                       |
| 0x0C   | 32×N  | —       | nodes      | One entry per node                             |
| —      | —     | int16[] | samples    | `frames + 1` values for each animated channel, in the order of the entries |

Node entry (32 bytes):

| Offset | Size | Type       | Name       | Description                                                          |
|-------:|-----:|------------|------------|----------------------------------------------------------------------|
| 0x00   | 2    | uint16     | `unknown`  | Usually 0                                                            |
| 0x02   | 6    | float16[3] | `scale`    | Probably the scale X, Y, Z. Usually (1, 1, 1)                        |
| 0x08   | 24   | —          | channels   | 6 channels of 4 bytes: uint16 `offset` of the samples (0 if the channel is constant) and uint16 `value` (the constant value, or the first sample). The channels are the rotation X, Y, Z (int16, `0x10000` = 1 turn) and the position X, Y, Z (float16, relative to the parent node) |

The rotations are animated in almost all the nodes; the positions rarely (e.g. `TMN_GART_02` and `TMN_HURU_KATANA_SAYS` in `jhd0/jhd0.pks`), and their samples are float16 too.

The entries are the nodes of the [MT5 / CHRM](MT5) model of the object, in the order of the file, and the values replace their rotation and position. E.g. `TMN_NOBORI`, `TMN_NOBORI_HARD` and `TMN_NOBORI_BIG` in `motion/motion.bin` (4 entries) animate `NOBA001G.chrm` of `ju00/nbri.pks`, a *nobori* banner: 4 nodes, the top of the pole at `(0.01, 2.36, 0)` and 3 nodes hanging 0.305 below each other, which are the constant positions of the motions, while the rotation around Y of each node waves the cloth (up to about 8 degrees in `TMN_NOBORI_HARD`). The `TMN_*` motions of `motion/motion.bin` are all sampled motions of objects (e.g. `TMN_A_MEMO*`, 8 or 9 nodes; `TMN_NEWBAG_*`, 21 nodes; `TMN_BENM1`–`4`, 5 nodes). 3 of the 58 sampled motions (motion 22 of `M_01JAN` in `jhd0/kakg.pks`, motions 5 and 6 of `M_TORI` in `op02/shdr.pks`) don't follow this layout: in `M_01JAN` the first entry has more channels and the next entry is shifted.

### Raw motions

Bit 31 of the first word is set. The motion stores the value of every channel at each frame, with no keys: `frames` blocks of the same size, one after the other, like the frames 0 to `frames - 1` of the keyframe motions. Unlike the keyframe motions, they give the bend of the knees and the elbows instead of the positions that the feet, the hands and the head reach (forward kinematics).

| Offset | Size          | Type      | Name        | Description                                                |
|-------:|--------------:|-----------|-------------|------------------------------------------------------------|
| 0x00   | 4             | uint32    | `frames`    | [Frame count](#motion-data); bit 31 set                     |
| 0x04   | 2             | uint16    | `frameSize` | Size of each frame in bytes                                |
| 0x06   | 6             | uint16[3] | `bones`     | Mask of the bones stored, one bit per bone: bit `b % 16` of word `b / 16` for bone `b` (0 to 47) |
| 0x0C   | 2             | uint16    | `unknown`   | Always 0                                                    |
| 0x0E   | frames × frameSize | —    | frames      | One block per frame                                        |

**Frame block.** The values of the hips, then those of each bone of the mask in increasing order:

| Values | Type      | Description |
|-------:|-----------|-------------|
| 3      | float16   | Position of the hips (bone 0), as in the keyframe motions (e.g. y = 1.15 for Ryo standing in `AKI_AKI_YS00_R_ST`) |
| 3      | int16     | Rotation of the hips, in turns (`0x10000` = 1 turn) |
| 3      | int16     | For each bone of the mask: its rotation X, Y, Z, in turns, as in the keyframe motions (e.g. the torso about `(0.25, 0, 0.25)` and the head about `(-0.25, 0, -0.25)`) |
| 1      | int16     | For bones 7, 14, 28 and 34 (the knees and the elbows, which the keyframe motions never use): the bend of the joint, a rotation around Z in turns: negative for the knees (e.g. -0.104, 37 degrees, in `EXB_YKI_AKI_STANDBY1`), positive for the elbows |

The size of the block is then `2 × (6 + 3 × rotations + joints)`. In the human bone set the masks are `52A2 D625 0015` (98 bytes: bones 1, 5, 7, 9, 12, 14, 16, 18, 21, 25, 26, 28, 30, 31, 32, 34, 36, i.e. every rotation of the [set](#keyframe-motions) and the four joints), `52A2 D627 0015` (104 bytes, with bone 17), `52A2 5425 0015` (86 bytes, without bones 25 and 31) or `0000 8000 0015` (32 bytes: bones 31, 32, 34 and 36, one arm, in the `AKI_AKI_YS*` motions of `motion/motion.bin`, where Ryo points with his arm). With these values the ankles of `YKB_M` stay at 0.12 from the floor, as when standing.

The raw motions are in `motion/motion.bin` (9), in the MOTN files `M_EXBS` (`mfbt/mpk00.pks`), `M_CTER` (`d000/cterbase.pks`) and `M_0000` (`jd00/koji.pks`), and in the MOTN files of the maps (e.g. `free/m_exbf.bin`): 995 in the game files counting the repeated files, all with the layout above except the 7 of the cat (`EXB_CAT_CAT_RUN_LP`, `EXB_CAT_CAT_STAND`: mask `AAA2 8936 0575`, 118 bytes), a quadruped with other joints.

A few motions whose first word has bit 31 set are [sampled motions](#sampled-motions): their type is `0xFFFF` (e.g. the `TMN_*` motions of `motion/motion.bin`).

## Character types

The value of bits 16–30 of the first word of a keyframe or raw motion depends on the character, given by the prefix of the motion name: all the motions with the same prefix have the same type, except `DMY` (types 0, 1, 5, 10 and 13). Several characters share a type, and different types use the same [bone set](#keyframe-motions), so the type is not the skeleton.

| Type | Motions | Prefixes |
|-----:|--------:|----------|
| 0    | 1711 | `AKI` (1392, Ryo), `TKA`, `TA`, `JACKY`, `WOLF`, `SAM`, `OHS`, `GRD`, `WLF`, `JEF`, `TOU`, `SEK`… |
| 1    | 18   | `BIG`, `DMY` |
| 2    | 34   | `CHA` |
| 3    | 17   | `DEB`, `BKB`, `BKF` |
| 4    | 67   | `GAK`, `JAK` |
| 5    | 36   | `GEN`, `GIW`, `DMY` |
| 7    | 108  | `JIJ`, `INE` |
| 8    | 32   | `KOD` |
| 9    | 7    | `KOK` |
| 10   | 789  | `OTH` (700), `IWA`, `LLY`, `FUK`, `BKA`, `BKG`, `BKD`, `DMY` |
| 12   | 66   | `SYP` |
| 13   | 503  | `YKI` (407), `KIS`, `CIN`, `DMY`, `KEB`, `JIM`, `BKE`, `TAT`, `BKC`, `BKH`, `SMM` |
| 15   | 107  | `SIN` |
| 18   | 21   | `DOG` |
| 19   | 6    | `PNW` |
| 20   | 95   | `KCT` |

The raw motions (prefix `EXB`) have the types 0, 7, 10, 12, 13 and 16.

The files don't reference any model or skeleton, and their names (`M_01TE`, `M_ZAKO`…) are not the names of the characters: a motion is bound to a character by its [motion ID](#motion-ids), used by the cutscenes ([AUTH](AUTH)) together with the ID of the character.

## Timestamp

The last 32 bytes of every file hold the date of creation of the file as a C `ctime` string, e.g. `Thu Sep 16 16:13:32 1999\n`, followed by a null and garbage up to the 32 bytes. It starts at a multiple of 4; up to 2 bytes of padding separate it from the last motion. The dates go from November 1998 to November 1999 (most of them September 1999).
