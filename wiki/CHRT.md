# CHRT — Character script

A CHRT file is a script made of commands that places the characters and objects of a scene: the models to load, and for each character its model, position, angle, flags, collision, shadow, etc. The commands are self-describing: each one stores the type of its arguments, so they can be decoded without knowing them in advance. Some commands open a block that contains other commands.

CHRT files are found inside [IPAC](IPAC) blocks, always with the name `CHARA`, next to the models they reference. The same script is also stored in the `CHRD` chunk of every [MAPINFO](MAPINFO) file. The game has 646 different CHRT files, with 0 to 148 characters each (one character in 456 of them).

- **Extension:** `.chrt`
- **Magic:** `CHRS` (`43 48 52 53`)
- **Compression:** the whole file can be [gzipped](Home#compression)

## Layout

```
+---------------------+ 0x00
| CHRS header         |  8 bytes
+---------------------+ 0x08
| Command             |
| Command             |
| ...                 |
+---------------------+ size
| STRG block          |  null terminated strings
+---------------------+
```

## CHRS header (8 bytes)

| Offset | Size | Type    | Name   | Description                                          |
|-------:|-----:|---------|--------|------------------------------------------------------|
| 0x00   | 4    | char[4] | `id`   | Magic `CHRS`                                         |
| 0x04   | 4    | uint32  | `size` | Size of the CHRS block; the STRG block starts here   |

## Command (8 + 4×N bytes)

| Offset | Size | Type      | Name       | Description                                                  |
|-------:|-----:|-----------|------------|--------------------------------------------------------------|
| 0x00   | 4    | uint32    | `name`     | Offset of the command name, **relative to this field**       |
| 0x04   | 4    | uint32    | `argTypes` | Type of each argument, 3 bits per argument starting at the lowest bits; a 0 ends the list |
| 0x08   | 4×N  | uint32[N] | `args`     | One 4-byte value per argument                                |

Command names are case-insensitive: the same command is written `Image`, `IMAGE` or `image` in different files. The same happens with some string arguments (`DISP`, `Disp`).

### Argument types (3 bits)

| Value | Type    | Meaning of the 4-byte value                                    |
|------:|---------|----------------------------------------------------------------|
| 0     | End     | No more arguments                                              |
| 1     | Float   | 32-bit float                                                   |
| 2     | Literal | 4 characters stored in place (e.g. a character ID like `AKMI`) |
| 3     | String  | Offset of a null terminated string, **relative to the argument** |
| 4     | Int     | 32-bit unsigned integer                                        |

Other values are not used by the game files.

### Blocks

The commands `DefImage`, `Character`, `Entry` and the long form of `Image` end with an int argument: the **size of a block**, in 4-byte words, made of the commands that follow it. The size of a command is 2 + N words (name, argument types and N arguments), so the commands of a block are the following commands whose sizes add up to that value. This holds for every block of the game files.

The file is a list of `DefImage` and `Character` blocks (nothing else is found at the top level):

```
DefImage("HOS_L", 4)            ┐ model definition
    Image(1, "HOS_L.MT5")       ┘ 4 words
Character('AKMI', 31)           ┐ character
    Position(-300, 0, 0)        │ 31 words
    Angle(0, 0, 0)              │
    Human()                     │
    Flags("DISP", "NOMAPEV")    │
    MOTCLIP("HYPER")            │
    COLIOFF()                   │
    Position(-1005.3, 0, 93.56) │
    Image("HOS_L")              │
    CLOTH()                     ┘
```

A `DefImage` is usually right before the `Character` blocks that use it.

## STRG block

Holds the null terminated strings referenced by the command names and the string arguments.

## Commands

Arguments are written as `name:type`. Counts are over all the commands of the 646 CHRT files of the game. Meanings marked as *probably* are deduced from the values and the context, and the rest of the commands and arguments are unknown.

### Top level

| Command | Arguments | Count | Description |
|---------|-----------|------:|-------------|
| `DefImage` | `name:string, size:int` | 2120 | Defines a model named `name`, to be used by the `Image` commands of the characters. Its block always contains one `Image(1, "<file>.MT5")`, so `size` is always 4. `name` is usually the file name without extension, but not always (`GEOS5HG` → `GEOS5SHG.MT5`). Some names (`DOOR`, `TOKOYA_DOOR`...) are not used by any character of the file but by the [door table](MAPINFO#door-table) of the map |
| `Character` | `id:literal, size:int` | 2774 | A character or object of the scene, with a 4-character ID (`AKMI`, `DOOR`, `CAN1`, `BIKE`...). The block holds its properties. The same ID can appear in several files |

### Inside `DefImage`

| Command | Arguments | Count | Description |
|---------|-----------|------:|-------------|
| `Image` | `unknown:float, file:string` | 2120 | Model file of the definition, e.g. `HOS_L.MT5`. The model is a [MT5 / CHRM](MT5) file of the same [IPAC](IPAC) block (99.6% of the references found in the game files; the extension of the stored file can be `.chrm`). `unknown` is always 1 |

### Inside `Character`

The most common commands, from most to least used:

| Command | Arguments | Count | Description |
|---------|-----------|------:|-------------|
| `Image` | `name:string` | 2680 | Model of the character, the `name` of a `DefImage`. The programs of the maps can change it (see [models of the characters](MAPINFO#models-of-the-characters)): some `DefImage`, such as `ETCS` of `scene/03/dxms`, are only used by them. 98% of the names are defined in the same file; the rest (e.g. `KGSH501G`) are defined in other files |
| `Image` | `name:string, size:int` | 47 | Animated model: block with `Num` and optionally `Loop`, `Wait` and `Kind` (see below) |
| `Position` | `x:float, y:float, z:float` | 2708 | Position of the character in the scene. `y` is the height, usually 0. Characters can have 2 `Position` commands (401 characters): the first one is usually off the scene (`(0, 0, -1000)`, `(-300, 0, 0)`, `(0, -1000, 0)`...). The last position is also off the scene, with a coordinate of ±1000 or more, in 807 of the 2307 characters that have one: `(-1300, 0, 1000)` (233), `(0, 0, -1000)` (205), `(0, -1000, 0)` (99), `(1000, 0, 0)` (62)...; these characters *probably* wait there until other scripts place them. 467 characters have no `Position`, e.g. the 51 characters of `scene/01/d000/shuki` (shutters and fronts of shops, bikes...), whose models are centered at the origin |
| `Flags` | `flag:string` or `flag1:string, flag2:string` | 2608 | State of the character: `DISP` (displayed: without it, the character is hidden until the program shows it, function `0x01F` of the [MAPINFO](MAPINFO#functions-of-the-game) programs, e.g. the lightning bolts `THN1` to `THN5` of `scene/01/op00`, `Flags("SLEEP")`; 3 characters of the [AUTH](AUTH) cutscenes of the PKS files have a `Flags` command without `DISP`: `BIKA` and `BIKB` of `scene/03/mfsy/race`, `CHAI` of `scene/03/tery/ter2`), `SLEEP` (*probably* inactive until something wakes it), `NOMAPEV` (*probably* without map events), `NOTMIRRORED` (not reflected by the mirror that the program of the map sets, function `0x10E` of the [MAPINFO](MAPINFO#functions-of-the-game) programs; every other character is; only in a script of `scene/02/toki`). The usual combinations are `DISP`, `SLEEP`, `DISP NOMAPEV` and `SLEEP NOMAPEV`. `Kill` is only found in the [empty script](#empty-script) |
| `Angle` | `y:float` or `x:float, y:float, z:float` | 2307 | Rotation in degrees (`0`, `90`, `-90`, `180`, `270`...). The short form has only the rotation around the vertical axis. It is applied as the rotation of the nodes of the [MT5](MT5) models, so with angle 0 a character faces −Z, as the bodies of the models: in a sample of 27 maps, 110 of the 113 `Entry` blocks less than 2 m from a door of the [MAPINFO](MAPINFO) door table face away from the door, and none faces it |
| `Object` | — | 1917 | The character is an object (doors, cans, boxes, bikes...) |
| `ColiOff` | — | 1898 | *Probably* disables the collision of the character |
| `ShadowOff` | — | 1553 | The character starts without [shadow](MAPINFO#shadows-of-the-characters) |
| `Human` | — | 557 | The character is a person. Never in the same block as `Object`; 310 characters have neither. The body model of some of them has its origin at the hips, not at the feet: in the pose of its nodes, the vertices of `YKB_M.MT5` (`AKIR`, Ryo) go from y = -1.145 to 0.649, and those of `BAT_L.MT5` (`HATO`) start at -1.156, while the objects stand on their origin (e.g. the slot machine `SLT02LWX.MT5`, from 0 to 1.781). Placed at its `Position` (y = 0), such a model is under the floor up to the chest; *probably* the motions of the character give the height of its hips. Other `Human` models, like `KC1_M.MT5` (`CATM`), start at the origin |
| `Range` | `range:float` | 543 | Unknown distance. Values from 0.6 to 1000 (0.6, 5, 30, 9, 1.5, 100...) |
| `Trans` | — or `unknown:float` | 364 | Unknown. One `Trans(0.5)`, the rest without arguments |
| `MOTCLIP` | `mode:string` | 324 | Only in `Human` characters: `HYPER` (321) or `HIGH` (8), once `NONE` |
| `RefBoard` | — | 301 | The character has its own light, which goes from the camera to it (its component `REFB`, see [the light of the characters](MAPINFO#light-of-the-characters)). A `Human` without it has the light switched off until the program switches it on (function `0x16B`), and the other characters without it can't have it |
| `Shadow` | `type:int` | 267 | Kind of the [shadow](MAPINFO#shadows-of-the-characters) of the character: 3, 11, 13, 6 or 8 (12 or more is 0) |
| `Coli` | `type:int` | 237 | Collision of the character: 8, 5, 4, 3, 6, 12, 15 or 11 |
| `Mode` | `mode:float` | 222 | Unknown: 2, 4, 0, 1 or 3 |
| `Size` | `x:float` or `x:float, y:float` or `x:float, y:float, z:float` | 191 | *Probably* size of the collision of objects (e.g. `(0.9, 0.9, 0.9)`, `(0.8, 0.8, 0.8)`) |
| `Scale` | `x:float, y:float, z:float` | 145 | Unknown, almost only in objects (e.g. `(1.5, 1.5, 1.5)`) |
| `Hand` | `left:string, right:string` or `left:string, right:string, unknown:float` | 118 | Models of the hands, e.g. `KAS_TL.MT5` and `KAS_TR.MT5`. Both can be the same model. `unknown` is 1 or 2. In an `Object` it marks an [arm of Ryo](#arms-of-ryo) |
| `TinyMot` | — | 116 | Unknown, almost only in objects |
| `ProjectionTrans` | — | 113 | Unknown |
| `Height` | `height:float` | 113 | Unknown height: 0.02, 1.5, 1, -0.65 or 2.59 |
| `Face` | `file:string` | 93 | Model of the face, e.g. `KAS_F.MT5` |
| `Cloth` | — | 80 | Unknown, only in `Human` characters |
| `Level` | `level:float` | 68 | Unknown: 3, 0, 1 or 2 |
| `Bone` | `name:string` | 62 | Only in `Human` characters, always `AKI` |
| `Adjust` | 1 to 4 strings | 62 | What the collisions of the character take into account (e.g. `Adjust("MAP", "CHAR")`): `MAP` the map, `CHAR` the other characters, `FLOAT` unknown, `NONE` nothing. The game turns these into the bits 0x02, 0x04 and 0x80 of the flags of the collision of the character, with 0x01 always set |
| `LineWalk` | — | 57 | Unknown |
| `Step` | `type:string` | 35 | Sound of the steps (*probably*), always `SOFT` |
| `Walk3D` | — | 34 | Unknown |
| `Osage` | — | 31 | Only in `Human` characters. *Probably* the character has hair or clothes with physics (*osage* is a pigtail) |
| `TinyGame` | — | 26 | Unknown, only in objects |
| `DummyChara` | — | 19 | Unknown, only in `Human` characters |
| `Contact` | `unknown:int` | 18 | Unknown, always 9 |
| `Radius` | `radius:float` | 18 | Unknown radius: 2 or 3 |
| `TailLamp` | — | 17 | A motorbike with a tail lamp (its component `LAMP`), which the program switches on with the function `0x16A` (see [the tail lamp of the motorbike](MAPINFO#tail-lamp-of-the-motorbike)) |
| `Blur` | `file:string` | 12 | The model of the trail that the body of the character leaves when the program switches it on with the function `0x0C8`, e.g. `CHA_B.MT5` of `model/chara` (see [trail of the blows](MAPINFO#trail-of-the-blows)) |
| `Fight` | `unknown:int` | 12 | Unknown, always 3 |
| `Player` | — | 11 | The character is the player (e.g. `AKIR`) |
| `CutMvShadow` | — | 11 | The [shadow volumes](MAPINFO#shadows-of-the-characters) of the characters don't darken it |

Other commands without arguments, used less than 11 times: `ForkLift`, `Clock`, `Patrol`, `Knife`, `Bicycle`, `Vehicle`, `Calendar`. Others with arguments: `Tel(unknown:float)` (or without arguments), `Vender(unknown:float)`, `Entry` (see below).

### Inside an animated `Image`

The animated `Image` holds an animation of the model, e.g. `Image("BFA0101G", 12)` (fire) or `Image("GRW1", 3)`.

| Command | Arguments | Count | Description |
|---------|-----------|------:|-------------|
| `Num` | `count:float` | 47 | *Probably* number of frames: 6, 4 or 20 |
| `Loop` | `unknown:float` | 19 | Always 0 |
| `Wait` | `unknown:float` | 19 | Always 1 |
| `Kind` | `kind:string` | 19 | Always `REPEAT` |

### Inside `Entry`

`Entry(unknown:float, size:int)` is a block with a `Position` and an `Angle`, found in the player character (`AKIR`). A character can have several, with `unknown` 0, 10 and 20; they are *probably* alternative places where the character appears.

## Arms of Ryo

34 characters of 19 CHRT files are an `Object` with a `Hand` command: all of them are an arm of Ryo, with the same model as their `Image` in both arguments of `Hand`. Their IDs are `YKUR`, `URDM`, `ARMR`, `HAND` (right arm) and `YKUL`, `ARML` (left arm), and their `DefImage` names `YKB_UDE_R`, `YKB_UDE_L`, `YKA_UDE_R`, `YKA_UDE_L` (*ude* is arm) or `YKB_UR`, `YKUR`. No other `Object` has a `Hand`.

| Model        | Arm   |
|--------------|-------|
| `YKB_UR.MT5` | Right |
| `YKB_UL.MT5` | Left  |
| `YKA_UR.MT5` | Right |
| `YKA_UL.MT5` | Left  |

The models are 10 times bigger than the rest of the scene (see [MT5](MT5#arms-of-ryo)). They are *probably* the arms of the close-ups where Ryo uses an object: some are in the packages of the bars with a jukebox (e.g. `scene/01/dsli/mpk00.pkf`, `scene/01/dbhb/jukebox.pkf`), next to the motion `HMN_YKA_COIN_IRE` (putting a coin), and others in the `vend` packages of the vending machines. Their position is `(0, 0, 0)` or the place of the close-up (e.g. `(6.513, 1.061, -7.255)`, rotated, in `scene/01/dbhb/jukebox.pkf`), and their flags are `DISP`, `SLEEP` or none.

```
Character('YKUR', 26)
    Image("YKB_UDE_R")
    Object()
    Hand("YKB_UR.MT5", "YKB_UR.MT5")
    Flags("DISP")
    Position(0, 0, 0)
    Angle(0, 0, 0)
    ShadowOff()
    ColiOff()
```

The character `D_TE` of some bars with a jukebox (`dbhb`, `mfsy` and `mkyu`) is an `Object` with the same image `YKB_UDE_R` and no `Hand`, at `(0, 0, 0)`. It isn't a second arm on screen: the program hides it and only uses its place, as the target of the camera of the close-up (see [MAPINFO](MAPINFO#jukebox)).

## Empty script

The maps without characters in their [MAPINFO](MAPINFO#chrd--characters) file don't have a script without commands there: the `CHRD` chunk of 26 MAPINFO files holds a 0x44-byte script, with a single placeholder character with no model and no position, and the flag `Kill`, not used anywhere else. The characters of these maps are in the `CHARA` script of their base package (see [MAPINFO](MAPINFO#characters-of-the-base-package)). There are two variants of the placeholder, of the same size:

- 21 files: ID `____` (4 underscores) and flag `Kill`
- 5 files (`scene/01/dhqb`, `dslt` of `scene/01`, `02` and `03`, and `scene/03/mb9q`): ID `....` (4 dots) and flag `KILL`

```
Character('____', 3)
    Flags("Kill")
```

The values below are those of the first variant; the second one only differs in the ID at 0x10 and in the first string at 0x2C.

| Offset | Size | Value                    | Description |
|-------:|-----:|--------------------------|-------------|
| 0x00   | 4    | `CHRS`                   | Magic |
| 0x04   | 4    | 0x24                     | Size of the CHRS block |
| 0x08   | 4    | 0x2F                     | Name: 0x08 + 0x2F = 0x37, `Character` |
| 0x0C   | 4    | 0x22                     | Argument types: literal, int |
| 0x10   | 4    | `____`                   | ID |
| 0x14   | 4    | 3                        | Size of the block, in words |
| 0x18   | 4    | 0x19                     | Name: 0x18 + 0x19 = 0x31, `Flags` |
| 0x1C   | 4    | 0x03                     | Argument types: string |
| 0x20   | 4    | 0x0C                     | String: 0x20 + 0x0C = 0x2C, `Kill` |
| 0x24   | 4    | `STRG`                   | Magic of the STRG block |
| 0x28   | 4    | 0x20                     | Size of the STRG block |
| 0x2C   | 24   | `Kill`, `Flags`, `Character` | Null terminated strings (21 bytes), padded with zeros to 4 bytes |

No CHRT file stored in an [IPAC](IPAC) block has this placeholder.

## Packages of other clothes

The packages of the characters in `scene/0N/stream/humans.afs` are named by the ID of the character, and their `CHARA` script declares that ID. Some characters have a second package with other clothes, whose script declares the ID of the first one instead of its own: `TJM2` (Eri Tajima in kimono, `HHT_L`) declares `TJMA`, and `FUK2` (Masayuki Fukuhara with a bandage, `FUC_M`) declares `FUKU`.

## Example

A person, with the model, face and hands defined by the `DefImage` blocks of the same file:

```
Character('ASDA', 29)
    Position(-1300, 0, 1000)
    Angle(0, 0, 0)
    Human()
    Flags("DISP", "NOMAPEV")
    MOTCLIP("HYPER")
    Image("KAS_L")
    Face("KAS_F.MT5")
    Hand("KAS_TL.MT5", "KAS_TR.MT5")
```

An object:

```
Character('CAN1', 24)
    Position(0, 0, 0)
    Angle(0)
    Image("GEOS5HG")
    Flags("DISP")
    Object()
    RefBoard()
    ShadowOff()
    CutMvShadow()
    ColiOff()
```
