# AUTH — Cutscene sequence

An AUTH file describes a scripted cutscene: a timeline of commands (which characters take part, which motions they play, their voice clips and sound effects), the animation of the camera, the movement of each character in the scene and the names of the sounds used.

They are stored in the [IPAC](IPAC) block of the [PKS](PKS) files of the scenes, with the `AUTH` extension and names such as `SEQDATA0`…`SEQDATAD` (also `SEQDATK0` and `SEQDATS1`). The same PKS holds the motions ([MOTN](MOTN); for a PKS named as a map, they are in the [map](MOTN#motions-of-the-maps); for some PKS split in a family, in [another PKS of the family](MOTN#motions-of-a-family-of-pks)), the models ([CHRM](MT5)) and the character script ([CHRT](CHRT)) used by the cutscene. The game files contain 306 AUTH files, in 119 PKS files of `scene/01`, `scene/02` and `scene/03`, from 796 to 108052 bytes. The `SCEX` chunk of [MAPINFO](MAPINFO) files holds 185 more cutscenes (in 259 `TRCK` chunks, 74 of them empty, see [SCEX](MAPINFO#scex--cutscenes)), and its `ECAM` cameras use the same [curves](#animation-curves).

- **Extension:** `.auth` (`AUTH` in the [IPAC](IPAC) dictionary)
- **Magic:** `TRCK` (`54 52 43 4B`)
- **Compression:** none in the game files (the [PKS](PKS) files that contain them are [gzipped](Home#compression))

The sound names in `ASTR` are paths of the authoring tool (`/p16/prj16m5/AUTH01/...`), which gives the format its name.

## Layout

The file is a `TRCK` chunk that contains four chunks, always in this order. `ASTR` is missing in 65 of the 306 files (those without voices or sound effects).

```
+------------------------+ 0x00
| TRCK header (8 bytes)  |
+------------------------+ 0x08
| ASEQ  commands         |
+------------------------+
| ACAM  camera           |
+------------------------+
| AMOV  character moves  |
+------------------------+
| ASTR  sound names      |  optional
+------------------------+ size
```

## Chunk header (8 bytes)

`TRCK` and every chunk inside it start with the same header. The size includes the header, so the next chunk starts at `offset + size`.

| Offset | Size | Type    | Name   | Description                                           |
|-------:|-----:|---------|--------|-------------------------------------------------------|
| 0x00   | 4    | char[4] | `id`   | `TRCK`, `ASEQ`, `ACAM`, `AMOV` or `ASTR`              |
| 0x04   | 4    | uint32  | `size` | Size of the chunk in bytes, header included. For `TRCK`, the size of the file |

Time is measured in two units: the commands of `ASEQ` use **frames** (30 per second) and the curves of `ACAM` and `AMOV` use **seconds**.

The positions of the camera and of the characters are in the space of the map of the cutscene, the same as the models of the map (`MAP*.mt5`) and the positions of the characters and doors of its [MAPINFO](MAPINFO): the `mapinfo.bin` of the parent folder of the PKS (e.g. the bus stop of `scene/01/d000` for `scene/01/d000/buss/SEQDATA5`), or the file itself for the cutscenes of its `SCEX` chunk (e.g. the dining room of `scene/01/jomo` for its third cutscene, the bus of `scene/03/msbs` for its second one).

## ASEQ — Commands

The timeline of the cutscene. All offsets in this section are relative to the start of the `ASEQ` chunk.

| Offset | Size | Type   | Name       | Description                                    |
|-------:|-----:|--------|------------|------------------------------------------------|
| 0x00   | 8    | —      | header     | [Chunk header](#chunk-header-8-bytes) (`ASEQ`) |
| 0x08   | 4    | uint32 | `unknown`  | Always `0x500` (1280)                          |
| 0x0C   | 4    | uint32 | `duration` | Length of the cutscene in frames               |
| 0x10   | 4    | uint32 | `unknown`  | Always 1                                       |
| 0x14   | —    | —      | commands   | Command stream, up to the end marker           |

The stream is a list of 32-bit words. A word `0` is a **wait**: the next word is the frame at which the following commands run (the frames only grow). A wait to frame `0xFFFFFFFF` ends the stream, at the end of the chunk. The commands before the first wait run at frame 0 (in the game at the first frame drawn, 1: it counts up the frame before it runs the commands, `0x0C155598`, so the first turn of a motion of 35 frames repeated without a pause ends at 36, then at 71, 106..., e.g. the bicycles of `scene/03/dxms`), and several commands can follow the same wait.

Any other word is a command header followed by its arguments:

| Offset | Size | Type   | Name     | Description                                  |
|-------:|-----:|--------|----------|----------------------------------------------|
| 0x00   | 1    | uint8  | `opcode` | Command (see below)                          |
| 0x01   | 1    | uint8  | `count`  | Number of 32-bit arguments that follow       |
| 0x02   | 2    | uint16 | `unused` | Always 0                                     |
| 0x04   | 4×N  | —      | `args`   | Arguments                                    |

Characters are identified by a 4-character ID (`char[4]`, e.g. `AKIR` for Ryo, `YAMA`, `SMTH`), the same ones used by the other formats (see [Characters](#characters)). The commands that play a sound (5 and 6) number them in order: the first one plays sound 0, the second one sound 1, and so on; the number is stored in the command and is the index of the sound name in `ASTR`.

### Commands

| Opcode | Arguments | Count in the game files | Description |
|-------:|----------:|------------------------:|-------------|
| 1      | 2 | 306  | Start of the sequence. Always the first command |
| 2      | 2 | 996  | Declares a character |
| 3      | 5 | 2562 | Plays a motion on a character |
| 4      | 4 | 714  | Changes the expression of the face of a character |
| 5      | 5 | 1880 | Plays a voice clip |
| 6      | 3 or 9 | 1132 / 2892 | Plays a sound effect |

**1 — Start**

| Arg | Type    | Description            |
|----:|---------|------------------------|
| 0   | char[4] | Always `(^^;`          |
| 1   | uint32  | Always 0               |

**2 — Declare character.** All of them come before the first wait.

| Arg | Type    | Description                                     |
|----:|---------|-------------------------------------------------|
| 0   | char[4] | Character ID                                    |
| 1   | uint32  | Index of the character: 0, 1, 2… in order        |

**3 — Motion**

| Arg | Type    | Description                                                                 |
|----:|---------|-----------------------------------------------------------------------------|
| 0   | char[4] | Character ID (always a declared one)                                        |
| 1   | uint32  | [Motion ID](MOTN#motion-ids). Most values are `0x10xx`, `0x11xx` or `0x20xx` (e.g. `0x1003`, `0x2003`), motions of the MOTN files of the same PKS (or of the [map](MOTN#motions-of-the-maps) with the name of the PKS); a few are small (`0x59`, `0x2DF`, `0x55E`), motions of the [common motions](MOTN#common-motions) of `motion/motion.bin` (e.g. `0x2DF`, the walk `AKI_AKI_WALK_SP1_LP`) |
| 2   | uint32  | First frame of the motion                                                   |
| 3   | uint32  | Last frame of the motion (always ≥ arg 2)                                   |
| 4   | uint32  | Bit 0: plays the motion [mirrored](MOTN#mirrored-motions), left and right swapped. 0 in every command but one, at the frame 1072 of the cutscene 5 of `scene/03/dxms` |

In that cutscene Ryo turns to his right with the turn to the left `0x25C` (`AKI_AKI_WALK090_L`): his curves turn him by -92.5 degrees at the frame 1090, where the mirrored motion ends. The code of the command (`0x0C1547F6` of `1ST_READ.BIN`) reads the bit only if the byte `0x09` of the chunk (the second one of the unknown word `0x500`) is more than 3, so that word is *probably* a version.

The frames of args 2 and 3 are frames of the motion (30 per second), counted from 1, played from the frame of the command: the game plays the keys from frame `arg 2 - 1` to `arg 3 - 1` of the motion, then keeps the last one. A motion of `frames` frames played whole goes from 1 to `frames` (its keys go from 0 to `frames - 1`). A loop is played again and again from 1 to `frames - 1` when its last key is its first pose moved forward: e.g. the walk `0x2DF` (37 frames) of Ryo in the cutscene 5 of `scene/03/dxms` is played from 1 to 36 every 36 frames, while the curves of Ryo move him forward by what the hips go in its keys 0 to 36. The position of the hips in the motion (bone 0, see [MOTN](MOTN#skeleton)) moves the character from the position of its curves, in the space of the character: while a motion moves the hips (e.g. 2.9 m for `0x100A` in `scene/01/d000/d0w0/SEQDATA4`), the curves of the character stay still, and while the curves move a character a long way (a character sitting in the bus of `scene/01/d000/buss/SEQDATA1`, 29 m), its motion keeps the hips in place.

**4 — Face expression.** The game runs it with the same code as the function `0x113` (FaceExpression) of the programs of the maps (see [MAPINFO](MAPINFO#functions-of-the-game)): the entry 4 of the table of the commands at `0x0C2A8608` of `1ST_READ.BIN` (PAL v1.001) calls `0x0C0BC2F8`, as `0x113` does. The face goes to the expression, with the eyes as they are and the mouth in the given pose, while the character doesn't speak: the [lip-sync](Lip-sync) of a voice clip moves the mouth, and puts it back at rest (pose 0) at its end.

| Arg | Type    | Description                                                      |
|----:|---------|------------------------------------------------------------------|
| 0   | char[4] | Character ID                                                     |
| 1   | uint32  | Expression, 0 to 12: the poses `6 × expression` of the [TALK](TALK#poses) set of the face |
| 2   | uint32  | Pose of the mouth within the expression (`6 × expression + mouth`), usually 0 (rest), up to 6 |
| 3   | uint32  | Frames to go to the new pose, 1 to 49; most often 10, 20 or 1   |

**5 — Voice clip.** The sound name is a path in a `SOUND` folder (e.g. `.../01TEL/SOUND/01TELA001.aiff`), whose file name is the name of the [xWMA](XWM) clip in the [IDX](IDX) of a voice [AFS](AFS) of the same scene (`scene/0N/stream/pc/eng/` and `.../jap/`). The name of the AFS is the name of the clip without its last 4 characters (the speaker letter and the number), which is not always the name of the folder: `01TELA001` is in `01tel.afs`, `01JUCEAA005` in `01jucea.afs`, and the clips of the `01YAMA` folder (`E1020B001`…) in `e1020.afs`. The two voices of `scene/01/yq14`, `/AUTH01/01114/SOUND/01201014166.aiff` (Ryo) and `01201014167.aiff` (Tony), have names that are in no [IDX](IDX): the archive of their folder, `a01114.afs` (also named `A01114` in the data of the program of the map), holds two clips, `A01114A001` and `A01114B001`, in the same order. None of their lengths is the one of the command (2.64 s and 0.75 s; `A001` 1.21 s and `B001` 0.88 s in English, 1.77 s and 0.60 s in Japanese).

Some voices have no clip in any voice archive, in English nor in Japanese: `01m046000038` (Guizhang, at the frame 275 of `chaiauth/SEQDATA3` of `scene/03/mend`), `01GARA001` (`SEQDATA2` of `scene/01/yd8s`) and the ten `A01123…` of the cutscene 0 of `scene/02/gmct`.

| Arg | Type    | Description                                                         |
|----:|---------|---------------------------------------------------------------------|
| 0   | char[4] | Character that speaks                                               |
| 1   | uint32  | Sound number (index in `ASTR`)                                      |
| 2   | int32   | Always -1                                                           |
| 3   | int32   | Always -1                                                           |
| 4   | float   | Length of the clip in seconds. It is close to, but not the same as, the length of the [XWM](XWM) clip with that name |

**6 — Sound effect.** The 3-argument form plays the sound; the 9-argument form adds a second character and a length.

| Arg | Type    | Description                                                                 |
|----:|---------|-----------------------------------------------------------------------------|
| 0   | char[4] | Character that makes the sound                                              |
| 1   | uint32  | Sound ID: the low 16 bits are the ID of a group of the [sequence bank](SND#section-3-sequence-bank) of a [SND](SND) bank (`0x04A9`, or `0x0FA9` in 13 commands), the high 16 bits the index of an [effect sequence](SND#effect-sequence) in that group (0 to 38). `0xFFFFFFFF` in 33 commands, which play no sound. See [Sound bank](#sound-bank) |
| 2   | uint32  | Sound number (index in `ASTR`)                                              |
| 3   | char[4] | *9 arguments only.* A declared character, or a value `0x1000xxxx` / `0x1001xxxx` (160 commands) |
| 4   | uint32  | *9 arguments only.* Always `0x7F` (127)                                     |
| 5   | uint32  | *9 arguments only.* Always 4                                                |
| 6   | uint32  | *9 arguments only.* Always `0x10` (16)                                      |
| 7   | uint32  | *9 arguments only.* Always 0                                                |
| 8   | float   | *9 arguments only.* Length of the sound in seconds (the same for every use of a sound name): the length of the sample of the effect plus about 0.5 s (0.498) |

See [Sound bank](#sound-bank) for the bank of the sequences.

Example (`scene/01/d000/auth.pks`, `SEQDATA0`):

```
frame   0  1 Start        "(^^;"
frame   0  2 Character    AKIR = 0
frame   0  3 Motion       AKIR 0x1418 frames 18-925
frame  59  6 Sound        AKIR 0x000004A9 sound 0  (smallobject/book1.aiff)
...
frame 489  5 Voice        AKIR sound 6 3.30 s     (SOUND/01TELA001.aiff)
...
frame 856  6 Sound        AKIR 0x000104A9 sound 9  (smallobject/bookcl.aiff)
end
```

### Sound bank

The bank of the sound commands is not named in the AUTH file: the [program](MAPINFO#scn3--scene-program) of the map that contains the cutscene (the `mapinfo.bin` of the parent folder of its PKS) loads it with the cutscene. In `scene/01/d000`, one or more functions of the program load the name of the PKS of the cutscenes, their `seqdataN.bin` files, the name of the [AFS](AFS) of their voices and the banks of the `sound` folder of the scene (see [Strings of the code](MAPINFO#strings-of-the-code)). Of the banks loaded by the functions that load the name of the PKS or of the AFS of the voices, a single one has a group with the ID of the sound commands (`0x04A9`), the bank of the cutscene; the others are music banks (groups `xxA8`, e.g. `3FA8` in `bgm085.snd`) or other banks (`76AB` and `77AB` in `battle_1.snd`):

| PKS | Names loaded with the bank | Banks loaded | Bank of the cutscene |
|-----|----------------------------|--------------|----------------------|
| `auth` | `AUTH`, `seqdata0.bin`, `01TEL` | `a1_telp.snd` | `a1_telp.snd` |
| `buss` | `BUSS`, `seqdata1.bin`, `seqdata2.bin`, `seqdata4.bin`, `seqdata5.bin` | `a1_busno.snd` | `a1_busno.snd` |
| `d0w0` | `D0W0`, `seqdata1.bin`…`seqdataC.bin`, `E1020` | `battle_1.snd`, `a1_yamaw.snd`, `bgm085.snd` | `a1_yamaw.snd` |
| `djhn`, `djhn_01`…`djhn_07` | `01JUCEA` (the PKS are loaded by other functions) | `a1_yanji.snd` | `a1_yanji.snd` |
| `drauth` | `DRAUTH`, `01REV` | `battle_1.snd`, `a1_senfk.snd`, `bgm013.snd` | `a1_senfk.snd` |
| `ybhn` | `YBHN`, `seqdata0.bin`, `DR15_012` | `bgm018.snd`, `a1_yobi.snd` | `a1_yobi.snd` |

With these banks, every sound command with a sound ID of the 33 files of these PKS with sound commands has an effect sequence in the bank, also those of the files with only 3-argument commands. The sequence is not always the effect with the same index: in `a1_busno.snd`, sequences 0 to 27 play effects 0 to 27, sequence 28 stops effect 27 (volume 0), 29 plays effect 28 and 30 stops it, and sequences 31 to 38 play effects 29 to 36 (the commands of sequences 37 and 38 of `buss/SEQDATA2` have the length of effects 35 and 36). The functions that load `YQ14` (`d000/yq14`, sound ID `0x0FA9`) load no bank, and the program of `scene/01/yd01` (`sakr`) is a bytecode.

The cutscenes of the [SCEX chunk](MAPINFO) have no PKS to look for. The sound commands of the cutscene 0 of `scene/01/d000` (Ryo's steps, `RYOASHIKONKURI_1` and `_2`) play the group `0x0FA9`, the same group as the cutscenes of `yq14`, which only `n1014_4.snd` has among the SND files of the game (5 sequences: sequence N starts effect N). No bank of the SNDD chunk of the map has it: `n1014_4.snd` is loaded by a function of the program that also loads `bgm067.snd`, `e1senqte.snd` and `qtebat.snd` (a QTE with the sailors Smith Bradley and Tony Abrams, the characters of the cutscene).

The program of the map also plays sequences of the bank of a cutscene while it plays (see [Code run with the cutscenes](MAPINFO#code-run-with-the-cutscenes)): in `scene/01/d000`, the sequences 27 to 30 of `a1_busno.snd` (`0x1B04A9` to `0x1E04A9`) start and stop the effects 27 and 28 with the cutscenes of `buss`.

Most banks have the group `0x04A9`, so having the sequences of a cutscene doesn't tell its bank, but the length of the 9-argument commands does: it is that of the sample of the effect plus 0.498 s in 1,730 of 1,930 commands played with the bank that the program has in its slots, and only in a few with any other bank. By these lengths:

- `scene/02/dski`: the two cutscenes with Mitsui were made for `s1_sekai.snd` (7 of the 8 sounds of the first one), in the `sound` folder of the scene 02, but no program names it.
- `scene/02/ju00`: the program has `a1_neko1.snd` loaded for `cata2/seqdata3.bin`, which was made for `a1_neko4.snd` (46 of its 47 commands), only in the `sound` folder of the scene 01 and named by no program.
- `scene/03/jomo`: no SND file has the sounds of the cutscenes 38 and 39 (Fuku-san at the door, `01ROO`): only their steps are found, in many banks. The programs of `jomo` name two banks that are in no scene, `a1_houou.snd` and `a1_oresu.snd`.

A few commands play a sequence past the end of the group of their bank, so they have no sound: 2 in the cutscene 15 of `scene/02/jomo` (sequences 6 and 7 of `a1_butu.snd`, which has 6), 8 in `scene/02/ms08/ms08.pks` (over the 27 of `a1_chide.snd`), 1 in `mizumark.pks` (21 of `a1_mad.snd`) and 1 in `bokomark.pks` (28 of `a1_mkb.snd`) of `scene/03/mfsy`.

The sound commands of the cutscenes of the `SCEX` chunk of the [MAPINFO](MAPINFO) files use the same kind of banks. The program of the file loads the bank with the name of the map or of the AFS of the voices in `jomo` (the three discs), `msbs` and `ydma` (e.g. `a1_fukan.snd`, `a1_gakri.snd`, `a1_busno.snd`), and in some cutscenes of `scene/01/op00` (`a1_tkine.snd`, `a1_unasa.snd`). For the other cutscenes of `op00` and those of `scene/01/op02` and `scene/03/dxms`, no function of the program loads a bank with those names, and a single bank of the `SNDD` chunk of the file has the groups of their sound commands: `a1_prolg.snd`, `a1_opni.snd` and `a1_crido.snd`; with them, every sound command of these three files has an effect sequence (409 commands).

## Characters

The file only has the IDs of the characters. Their models are those of the `Character` blocks with the same ID in the [CHRT](CHRT) scripts (the model file of their first `Image`), found in:

- the `CHARA.chrt` of the same [PKS](PKS), for the characters and objects of the cutscene (e.g. the bus driver `BUSS`, `OGM_L.chrm`, and the policeman `COP_` of `scene/01/d000`);
- the `CHARA.chrt` of the folder of the character in the scene, `scene/0N/stream/humans/<ID>` (e.g. `YAMA`, `YMG_L.chrm`; `SMTH`, `GIB_M.chrm`; the bus `BUS_`, `BUSS530G.chrm`);
- the characters of the [MAPINFO](MAPINFO) of the map that contains the cutscene (the parent folder): Ryo, `AKIR`, is `YKB_M`, whose model is `scene/01/model/chara/ykb_m.mt5`.

The persons (`Human` command) have the origin of their model at the hips; the position of their curves is the point of the floor where they stand.

The nodes of the models of some characters are moved by the [program](MAPINFO#code-run-with-the-cutscenes) of the map while the cutscene plays, not by the AUTH file: e.g. the doors and the wheels of the bus `BUS_` in the cutscenes of `scene/01/d000/buss`. The program can also place characters that the AUTH file doesn't declare: in `scene/01/d000/auth.pks` (`SEQDATA0`, only `AKIR`), it swaps the closed phone book of the map, `TBK1`, for the open one of the `CHARA.chrt` of the package, `TBK2` (`DENS502G`), at the frame 120, while Ryo turns its pages.

## Animation curves

`ACAM` and `AMOV` store their values as curves of keys. A curve with `count` keys:

| Offset    | Size    | Type     | Name       | Description                                              |
|----------:|--------:|----------|------------|----------------------------------------------------------|
| 0x00      | 4       | uint32   | `count`    | Number of keys (can be 0: the curve is not used)         |
| 0x04      | 4×count | float[]  | `times`    | Time of each key in seconds. The first one is 0, they only grow |
| 0x04+4×count | 4×count | float[] | `values` | Value at each key                                        |
| 0x04+8×count | 4×count | float[] | `tangents` | Slope of the curve at each key, in units per second; only the ones of the first and last keys of a [section](#interpolation) are used |

The size of a curve is `4 + 12 × count` bytes. Most keys are stored twice, with the same time, value and tangent; the two keys of a cut of the camera have the same time and different values.

### Interpolation

The game plays the curves with the time of the cutscene in seconds (frame / 30) and computes them as follows (`0x0C17DBEC`, `0x0C08F0A8`, the same for the curves of the characters and of the camera, and for the [ECAM](MAPINFO) cameras):

- The keys are split in **sections** at each key that has the same time as the next one: a section ends at that key, and the next one starts at its twin. As most keys are stored twice, most sections have two keys. A section of 200 keys or more stops the game. The game moves to the next section when the time reaches the last key of the current one; after the last key, the value is the one of the last key.
- Each section is a cubic spline. The slopes at its first and last keys are their `tangents`; the slopes at the other keys are computed so that the second derivative is continuous, solving for each inner key `i` the equation `h[i]·m[i-1] + 2·(h[i-1]+h[i])·m[i] + h[i-1]·m[i+1] = 3·(h[i]·d[i-1] + h[i-1]·d[i])`, where `h` are the spans between the keys, `d` the slopes of the spans and `m` the slopes at the keys. The game solves it without the terms of the slopes of the first and last keys, and its elimination uses the span `h[1]` for the second inner key and `h[0]` for the third one, instead of the opposite.
- Between two keys, the value is the cubic Hermite curve with the slopes at both keys, written in Bernstein form: `(v0·b³ + (3·v0 + m0·h)·a·b² + (3·v1 − m1·h)·a²·b + v1·a³) / h³`, with `a` the time since the first key, `b` the time until the second one and `h` the span.

So, in the sections of two keys, the tangents of the file make the speed continuous from one span to the next: in the cutscene 4 of `scene/01/op00`, the camera position has a key every 0.5 to 1 s, with tangents such as −0.0621, −0.0513 and −0.2104, and it turns around the face of Lan Di without changes of speed.

### Jumps

A span shorter than 0.04 s (the spans of one frame, 1/30 s) after the time 0.04 s can be a **jump**: the value stays at the one of the first key until the second key, so no frame shows the curve between them. The rule depends on the map that plays the cutscene (`0x0C2268C4`, from the ID of the map at `0x0C20DF5C`). The spans around it are taken skipping the twins of its keys:

| Maps | Jumps |
|------|-------|
| `MA00`, `OP00`, `MS8A`, `YDMA`, `M3FB`, `TOKI`, `DXMS`, `MFSY` | Every short span |
| `NBIK` | A short span whose value changes more than 1 (5 for the angles: the rotations of the characters, the roll and the field of view of the camera), or next to a short span whose value changes that much |
| The others | A short span after a span longer than 0.04 s |

The camera curves use them for the cuts that are one frame long (e.g. from 16.3331 s to 16.3667 s in the cutscene 4 of `scene/01/op00`). The characters use them to be placed where their motion left them when the next motion starts: in `scene/01/d000/buss/SEQDATA5`, Ryo plays the walk `0x2DF` (frames 1–36) at the frames 166, 202 and 238, and between the frames 201 and 202 and 237 and 238 his position jumps 1.43 m forward, about as far as the hips move in the motion from frame 1 to frame 36 (1.44 m over the whole loop), while it stays still during each walk; in `buss/SEQDATA1` and `SEQDATA4` it jumps 1.47 m at frame 126, when his motion changes, while the spans around it move about 1 mm per frame. Keys one frame apart are also found inside a movement: the objects carried by a character have a key every 1 to 3 frames (e.g. the bottle `BIN_` of `scene/01/d000/yq14/SEQDATA2`, which stays at about 0.14 m from the wrist that the motion of `SMTH` gives to bone 29, see [MOTN](MOTN#skeleton)); with the rule of most maps, only the first span of one frame after a longer one is a jump.

The tangents of the curves of the characters are the slope of the curve in units per second: at the keys between two others, the tangent divided by the slope between the previous and the next key has a median of 1.00 (2710 keys; half of them between 0.48 and 1.05). In the camera curves the tangents are often 0 (in at least three quarters of the 2508 keys measured): the camera stops at those keys.

### Blending of the motions

When a motion of a character starts (command 3), the game keeps the last pose of its motion before, still, and goes from it to the new motion in 5 frames: 1/5 of the motion at the first frame, 4/5 at the fourth, all of it at the fifth (`0x0C10D0CC`, `0x0C10F610`). The rotations of the bones go by the shortest way and the targets of the feet and of the hands in a straight line (`0x0C109620`); the arms and the legs are bent to them afterwards. The pose before turns as the character was turned in the map, and is moved in X and Z so that its hips are over those of the new motion (`0x0C093030`).

There is no blend:

- if the character has no motion before;
- if the program of the map cleared the bit `0x40` of its motions, with `0x040` ([MotionFlags](MAPINFO#functions-of-the-game));
- if the camera has a cut at that frame (`0x0C155260`): two keys of its curve 0 (position X) one frame apart, the second one at the frame of the command.

The program can change the 5 frames of a character with `0x09C` ([BlendFrames](MAPINFO#functions-of-the-game)), until another call. It does so before or during 18 cutscenes (of `scene/03/tery`, `scene/03/ydma`, `scene/03/mfsy` and `scene/03/ma00`, and the cutscene 2 of `scene/02/arar`), but none of their motions is blended: the bit `0x40` is cleared, or they start at the frame 0 or at a cut. All the blends of the cutscenes are of 5 frames.

E.g. in `scene/03/jd00/bike/SEQDATA1` the motion `0x101A` of `ITOH` starts at the frame 620 in the middle of a shot, with the character turned to another side: without the blend he would jump half a metre.

## ACAM — Camera

| Offset | Size | Type   | Name      | Description                                               |
|-------:|-----:|--------|-----------|-----------------------------------------------------------|
| 0x00   | 8    | —      | header    | [Chunk header](#chunk-header-8-bytes) (`ACAM`)            |
| 0x08   | 4    | uint32 | `unknown` | Always 0                                                  |
| 0x0C   | 4    | uint32 | `count`   | Number of cameras. Always 1                               |
| 0x10   | 4    | uint32 | `offset`  | Position of the camera, from the start of the chunk. Always `0x18` |
| 0x14   | 4    | uint32 | `end`     | End of the camera data: the size of the chunk             |
| 0x18   | 4    | uint32 | `unknown` | Always `0x61` (97)                                        |
| 0x1C   | —    | —      | curves    | 8 [curves](#animation-curves)                             |

| Curve | Description                                                    |
|------:|----------------------------------------------------------------|
| 0     | Position X                                                     |
| 1     | Position Y                                                     |
| 2     | Position Z                                                     |
| 3     | Target X (the point the camera looks at)                       |
| 4     | Target Y                                                       |
| 5     | Target Z                                                       |
| 6     | Roll in degrees: a positive one turns the picture clockwise (0 in most files, between -17 and 25) |
| 7     | Horizontal field of view in degrees, of the 4:3 screen (usually 55.4, a vertical one of about 43; between 32 and 92). The vertical one is `2 × atan(0.75 × tan(fov / 2))` |

The time of the last key of curve 0 is usually the `duration` of `ASEQ` (in seconds instead of frames).

## AMOV — Character movement

One entry per character, in the same number as the characters declared by command 2. Every frame, the game sets the position (curves 0 to 2) and the angles (curves 3 to 5) of the character to the values of the curves, unchanged: the character stands at the height of curve 1.

| Offset | Size      | Type     | Name      | Description                                              |
|-------:|----------:|----------|-----------|----------------------------------------------------------|
| 0x00   | 8         | —        | header    | [Chunk header](#chunk-header-8-bytes) (`AMOV`)           |
| 0x08   | 4         | uint32   | `unknown` | Always 0                                                 |
| 0x0C   | 4         | uint32   | `count`   | Number of entries                                        |
| 0x10   | 4×count   | uint32[] | `offsets` | Position of each entry, from the start of the chunk      |
| —      | 4         | uint32   | `end`     | End of the last entry: the size of the chunk             |
| —      | —         | —        | entries   | 9 [curves](#animation-curves) each                       |

| Curve | Description                                                    |
|------:|----------------------------------------------------------------|
| 0     | Position X                                                     |
| 1     | Position Y                                                     |
| 2     | Position Z                                                     |
| 3     | Rotation X in degrees                                          |
| 4     | Rotation Y in degrees (the direction the character faces)      |
| 5     | Rotation Z in degrees                                          |
| 6–8   | A point the head of the character looks at, X, Y and Z: the game gives it every frame to the bone 6 of the skeleton (the point the head looks at, see [MOTN](MOTN)) instead of the one of the motion. Empty in 964 of the 996 entries; in the others it is a small point (X and Z between -4 and 4, Y between 0.4 and 1.7), *probably* in the space of the character (e.g. `KURA`, a man in black, in the cutscene 7 of `scene/01/op00`: about (−0.13, 1.61, 0.16)) |

## ASTR — Sound names

The names of the sounds played by commands 5 and 6, in the order they are played.

| Offset | Size        | Type     | Name      | Description                                             |
|-------:|------------:|----------|-----------|---------------------------------------------------------|
| 0x00   | 8           | —        | header    | [Chunk header](#chunk-header-8-bytes) (`ASTR`)          |
| 0x08   | 4           | uint32   | `unknown` | Always 0                                                |
| 0x0C   | 4           | uint32   | `count`   | Number of names: the number of sound commands in `ASEQ` |
| 0x10   | 4×(count+1) | uint32[] | `offsets` | Position of each name, from the start of the chunk. The extra last one is the end of the names |
| —      | —           | char[]   | names     | Null terminated strings, padded with zeros to 4 bytes   |

Every name is the path of an `.aiff` file in the authoring tool, e.g. `/p16/prj16m5/AUTH01/01TEL/SE/smallobject/book1.aiff`. The voice clips are in a `SOUND` folder; the sound effects in folders such as `foot`, `footsoil`, `cloths2`, `smallobject`, `vehicle`. A name appears once per use, so the same path can be repeated.
