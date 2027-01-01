# MAPINFO — Map information

`mapinfo.bin` describes a map (an area) of the game: the program of the scene, its characters and objects, the cameras, the lights, the fog, the collisions and event areas, the sound banks and some cutscenes. Every map folder of the [TAD / TAC](TAD-TAC) archive has one, at `scene/0N/<map>/mapinfo.bin` (e.g. `scene/01/d000/mapinfo.bin`).

The Shenmue I data contains 136 `mapinfo.bin` files (44 in `scene/01`, 42 in `scene/02` and 50 in `scene/03`), from 452 to 1,053,576 bytes. 134 of them are different: some maps have the same file in two discs.

- **Extension:** `.bin` (always named `mapinfo.bin`)
- **Magic:** none. The file starts with its first chunk: `ATTR` in 120 files, `LGHT` in 14 and `DYNA` in 2
- **Compression:** none in the game files

Several chunks hold formats that are also found as separate files: [CHRT](CHRT) (`CHRD`), [AUTH](AUTH) (`SCEX`) and [SCNF](SCNF).

## Layout

The file is a list of chunks, one after the other, that ends with an `END` chunk. The order of the chunks changes from one file to another (`LGHT` and `DYNA` can even come before `ATTR`), and most of them are optional.

```
+------------------------+ 0x00
| Chunk                  |  ATTR, LGHT, DYNA...
+------------------------+
| Chunk                  |  SCN3
+------------------------+
| ...                    |
+------------------------+
| END chunk (8 bytes)    |
+------------------------+ file size
```

## Chunk header (8 bytes)

| Offset | Size | Type    | Name   | Description                                                   |
|-------:|-----:|---------|--------|---------------------------------------------------------------|
| 0x00   | 4    | char[4] | `id`   | Chunk ID (see the table below). `FOG ` ends with a space and `END` with a null byte |
| 0x04   | 4    | uint32  | `size` | Size of the chunk in bytes, header included. The next chunk starts at `offset + size` |

## Chunks

Counts are the number of files (of 136) that contain the chunk.

| Chunk  | Files | Size          | Description |
|--------|------:|---------------|-------------|
| `ATTR` | 136   | 8             | Empty (header only) |
| `SCN3` | 136   | 0x90–0xE4A54  | [Program of the scene](#scn3--scene-program) |
| `REGD` | 136   | 8             | Empty |
| `CHRD` | 136   | 0x4C–0x1954   | [Characters and objects](#chrd--characters) ([CHRT](CHRT) script) |
| `END\0`| 136   | 8             | End of the file. Always the last chunk |
| `ECAM` | 135   | 0x84–0x10AFC  | [Cameras](#ecam--cameras) |
| `MAPR` | 135   | 0xC           | [Single value](#single-value-chunks) |
| `LGHT` | 122   | 0x40–0x2C70   | [Lights](#lght--lights) |
| `COLS` | 100   | 0x248–0x1551C | [Collisions and areas](#cols--collisions-and-areas) |
| `SNDD` | 100   | 0x3C–0x2B0    | [Sound banks](#sndd--sound-banks) |
| `MAPT` | 93    | 0xC           | [Single value](#single-value-chunks) |
| `LSCN` | 86    | 8             | Empty |
| `DIRT` | 86    | 0xC           | [Single value](#single-value-chunks) |
| `FOG ` | 78    | 0x58 or 0xA8  | [Fog and background](#fog--fog) |
| `SCRL` | 62    | 0xC           | [Single value](#single-value-chunks) |
| `SCEX` | 22    | 8–0x48BC4     | [Cutscenes](#scex--cutscenes) |
| `CMPS` | 17    | 8             | Empty |
| `SCOF` | 12    | 0xC           | [Single value](#single-value-chunks) |
| `DYNA` | 10    | 8–0x51DCC     | [Paths of the objects moved by the program](#dyna--paths-of-objects) |
| `MAPD` | 6     | 0x10–0x24     | [List of values](#list-chunks) |
| `SCNF` | 3     | 0x26C         | [Dialogue lines](SCNF) (only in `scene/0N/jhd0`: Ryo's lines with the voices `SYS01` and `SYS02`) |
| `SCLM` | 2     | 0x14–0x1C     | [List of values](#list-chunks) |
| `MVTR` | 1     | 8             | Empty |
| `HGML` | 1     | 8             | Empty |
| `BLKS` | 1     | 0xC           | [Single value](#single-value-chunks) (`scene/03/fbgg`) |

The empty chunks (`ATTR`, `REGD`, `LSCN`, `CMPS`, `MVTR`, `HGML`) have no data: *probably* their presence is a flag.

## SCN3 — Scene program

The program of the map. In 119 files it is **native SH-4 machine code** (the CPU of the Dreamcast): version `0x20000`. In the other 17 (`scene/01/0000`, `betd`, `jd99`, `mf99`...) it is a [bytecode](SCN#bytecode): version `0x100`. All the offsets are relative to the start of the chunk. The `scenario/` folder has the program of every map as a bytecode, in a separate [SCN](SCN) file.

| Offset | Size | Type   | Name        | Description |
|-------:|-----:|--------|-------------|-------------|
| 0x00   | 8    | —      | header      | [Chunk header](#chunk-header-8-bytes) (`SCN3`) |
| 0x08   | 4    | uint32 | `version`   | `0x20000` (SH-4 code) or `0x100` (bytecode) |
| 0x0C   | 4    | uint32 | `entry`     | Entry point. In version `0x20000` the code there always starts with `E6 2D` (`mov.l r14,@-r13`). In version `0x100` it can be an odd offset (`0x30`, `0xCC5`, `0x3C62`...) |
| 0x10   | 4    | uint32 | `dataStart` | Start of the data that follows the code |
| 0x14   | 4    | uint32 | `end`       | End of the data. In version `0x20000`, the size of the chunk; in version `0x100`, the size of the chunk minus 8 (16 of 17 files) |
| 0x18   | 4    | uint32 | `variables` | Size of the variables of the program, an area of the game (see [Context and calls](#context-and-calls)): 0 to `0xF50`, 0 in 11 files |
| 0x1C   | 4    | uint32 | —           | Always 0 |
| 0x20   | 4    | uint32 | `codeStart` | Start of the code. Always `0x30` |
| 0x24   | 4    | uint32 | `unknown`   | Version `0x100`: same as `end`. Version `0x20000`: 0 |
| 0x28   | 8    | —      | —           | Always 0 |
| 0x30   | —    | —      | code        | Code, up to `dataStart`. In the 119 SH-4 files it starts with the same bytes `86 2F 96 2F A6 2F D6 2F` (`mov.l r8,@-r15` … `mov.l r13,@-r15`) |
| `dataStart` | — | —   | data        | Data used by the code: floats, colors, tables of offsets and null terminated strings (paths such as `scene/02/model`, model names such as `C1305S3G.MT5`, sprite names such as `SCROLL27.SPR`) |
| `end`  | —    | —      | relocations | Version `0x100` only: list of [relocations](SCN#relocations), ended by 8 null bytes. Only `scene/03/door` has entries (49); the other 16 chunks have only the 8 null bytes |

The data of 129 files contains the values `20.0, 800.0, 1.0, 0xFFFFFFFF`, the same as the default [fog](#fog--fog).

### SH-4 code

In version `0x20000` the code, from `codeStart` to `dataStart`, is a list of functions, each one followed by its literals. It uses the SH-4 instruction set of the SH7750 with its FPU, but no privileged instruction (no `ldc` to `SR`, `rte`, `sleep`...).

- **Code at `codeStart`:** in all 119 files, a routine that starts saving `r8`, `r9`, `r10`, `r13`, `r14` and `pr` on the stack `r15` (`86 2F 96 2F A6 2F D6 2F E6 2F 22 4F`).
- **Functions:** the other 23,864 functions start with `mov.l r14,@-r13` and `sts.l pr,@-r13` (`E6 2D 22 4D`), followed by `add #-n,r13` and `mov r13,r14`: they use `r13` as their stack and `r14` as their frame pointer. They end with `lds.l @r13+,pr`, `rts` and, in its delay slot, `mov.l @r13+,r14` (`26 4D 0B 00 D6 6E`, also found 23,864 times). The entry point (`entry`) is one of them.
- **Position-independent code:** the calls between the functions of the program are `bsrf Rn` (or `bsr` for the near ones), and the long jumps inside a function are `braf Rn` (268,755 in the 119 files). `Rn` is loaded just before with `mov.l @(disp,PC),Rn`: the target is the address of the `braf`/`bsrf` + 4 + that literal (e.g. `D1 02 23 01 09 00`: `mov.l`, `braf r1`, `nop`, with its literal two words after).
- **Calls outside the program:** `jsr @Rn` (323,828), through the function pointers of a context (see [Context and calls](#context-and-calls)).
- **Literals:** each `mov.w`/`mov.l @(disp,PC)` reads a 16- or 32-bit literal placed after an unconditional branch (`rts`, `bra`, `braf`), aligned to its size with `00 00` or `09 00` (`nop`). Some literals are not read by any instruction.

Following the flow from `codeStart`, the entry point and every function that starts with the prologue, 84% of the words are instructions (8,951,779), 14.6% literals (1,558,416) and 1.3% are not reached. The rest are alignment words, unused literals, dead code left after branches (e.g. an epilogue after a `braf`), and code reached only through an address: in `scene/01/d000` the routine at `0x64`, whose address the code at `codeStart` loads with `mova`. The branches and literals never leave the code, the delay slots never hold a branch, and no word is both an instruction and a literal.

### Context and calls

The program runs as a coroutine of the game. The code from `0x30` to `0x73` is the same in the 119 files:

- **Resume (`0x30`):** called with `r5` pointing to a context and `r6` to a state of 3 words (address to run, `r13` and `r14`). It keeps the context in `r8`, stores `r4` at `ctx+0x34`, `r6` at `ctx+0x38` and the address of the yield routine (`0x64`, loaded with `mova`) at `ctx+0x3C`, loads `r9` and `r10` from `ctx+0x0C` and `ctx+0x10`, and calls the address of the state with its `r13` and `r14`. When that call returns, it returns 0.
- **Yield (`0x64`):** saves `pr` (the return address), `r13`, `r14` and `r0` in the state (`ctx+0x38`, words 0, 1, 2 and 3), and returns from the resume code with the state. The next resume continues after the call to the yield.

No function writes `r8`, `r9` or `r10`: in the whole program they hold the context, `ctx[0x0C]` and `ctx[0x10]`. `r9` is the base of the variables of the program, an area of the game whose size is the field `variables` (0x18) of the header: the offsets added to `r9` (e.g. `mov #120,r4` and `add r9,r4` before a `mov.b r5,@r4`) are below that size in the 119 files, within 16 bytes of it in 106. They are the same variables as those of the [bytecode](SCN#bytecode) of the map (e.g. `r9 + 0x78` and the variable `0x78` of `act01_d000.scn`). The use of `r10` is unknown.

| Context | Use |
|---------|-----|
| `0x04`  | Base of the data. A string or a table of the data is `ctx[0x04]` + an offset loaded from a literal (52,363 literals in the 119 files), e.g. the paths and file names passed to the game |
| `0x0C`  | Base of the variables of the program, loaded in `r9` |
| `0x10`  | Loaded in `r10`: unknown |
| `0x14`, `0x18`, `0x1C` | Functions, 1,446 calls |
| `0x28`  | Function of the game: 255,148 calls (see [Functions of the game](#functions-of-the-game)) |
| `0x2C`  | Function with an ID: 31,569 calls, 12 IDs from 0 to `0x13` (ID 0 in 30,583) |
| `0x30`  | Function with an ID: 3,431 calls, IDs 0 to 6 |
| `0x34`  | `r4` of the resume, passed in `r4` to the functions of `0x1C`, `0x28`, `0x2C` and `0x30` (not to those of `0x14` and `0x18`; checked in `scene/01/d000`) |
| `0x38`  | State of the coroutine |
| `0x3C`  | Yield: 32,115 calls |

A call to the game pushes its arguments on the stack `r13` (`mov.l Rn,@-r13`), loads the ID of the function in `r5` (`mov #imm,r5` or a literal), `ctx[0x34]` in `r4` and the function in `r0`, and passes the stack in `r6` in the delay slot of the `jsr`. The function reads the arguments from that stack, from its top: the first argument is the last one pushed. After the call, `add #n,r13` drops the `n / 4` arguments. For example, in `scene/01/d000`, a call with the arguments `0, 4, "seqdata1.bin", "D0W0"`:

```
mov.l  r4,@-r13         ; argument 3: ctx[0x04] + offset of "D0W0"
mov.l  r5,@-r13         ; argument 2: ctx[0x04] + offset of "seqdata1.bin"
mov.l  r6,@-r13         ; argument 1: 4
mov.l  r7,@-r13         ; argument 0: 0
mov.l  @(disp,pc),r5    ; ID 0x13E
mov.l  @(0x28,r8),r0
mov.l  @(0x34,r8),r4
jsr    @r0
mov    r13,r6
add    #16,r13          ; 4 arguments
```

The ID is always a constant: 329 different IDs, from 0 to `0x1CC`. 59 of them are called with different numbers of arguments; for 51 of those the number depends only on the first argument, always a constant, e.g. `0x166` takes 1, 2, 3 or more arguments depending on it (29 different values). The functions of the program call each other with the same convention (`bsrf` instead of the `jsr`): 43,591 calls. 11,672 of the 23,983 functions are not called by any `bsr`/`bsrf`.

The code also passes the address of the [door table](#door-table) (`ctx[0x04]` + offset) to a function of the program: it is the only reference to the table in 93 of the 96 SH-4 programs that have one. In the three `jomo`, other records of the data also point to the names of the door models (6 references).

### Functions of the game

The ID of a call to `ctx[0x28]` is the index of a table of 461 functions of the game (IDs 0 to `0x1CC`), at `0x0C2A90A8` in `1ST_READ.BIN` of the PAL version (v1.001). The function of `ctx[0x28]` (`0x0C0BB30C`) clears the result, calls the function of the table with `r4` of the call and the stack of the arguments, and returns the result. In the game, the context is part of a work area of 0x25EC bytes (ID `SCNW`): it starts at its byte 0x28. Only `0x76`, `0x77` and `0x125` have no function, and the 119 programs call 342 of the IDs, all of them with a function (347 with the [bytecode](SCN#bytecode) of the SCN files).

The functions with a known meaning (*probably*: inferred from the values passed by the programs):

| ID      | Name           | Calls  | Arguments | Description |
|---------|----------------|-------:|-----------|-------------|
| `0x000` | Print          | 8,736  | 1 to 5, 17 | Debug message: `printf` with the format in argument 0 (e.g. `"POS POS_RYOU_0 = %f, %f, %f.\n"`) |
| `0x002` | StartThread    | 8,159  | 2 to 9, 11 | Starts a thread of the program (a structure `SCNT`): the function in argument 0, the number of its arguments in argument 1, then those arguments. Returns the thread. It is added to the list of the threads just after the one that starts it (`0x0C0BAE46`), and every frame the threads run in the order of the list (`0x0C0BAE16`): it runs for the first time in the same frame, and of the threads started by the same one, the last started runs first. The programs rely on it: before the cutscene 1 of `scene/02/arar`, the last thread started is the one that counts the frames in a variable that the other one reads |
| `0x003` | KillThread     | 2,419  | 1 | Ends the thread of argument 0 (0: the current one). Returns 1 if it was running |
| `0x006` | DebugText      | 133    | 3, 4, 6 | Draws a debug text when a debug flag of the game is set: a column and a row (arguments 0 and 1), a `printf` format (e.g. `"Volume = %3d"`) and its values |
| `0x009` | FloatMath      | 7,790  | 2, 3 | Operation on floats chosen by argument 0 (comparisons, conversions, differences of vectors); 16 returns a random float from 0 to argument 1 (`0x0C1CFEA0`: the 15 bits of the random numbers of the game, `state × 1103515245 + 12345`, bits 16 to 30, at `0x0C1CFE80`, divided by 32768) |
| `0x00C` | Grip           | —      | 4 | Where the object of ID argument 0 is held, before attaching it with Attach (`0x0E6`): a position (3 floats, argument 2) and angles (3 integers, `0x10000` = 360°, argument 3) in the object. The module `FIXO` keeps their inverse (`0x0C0BE9C6` of `1ST_READ.BIN`, PAL v1.001) and applies it before the position and the angles of Attach (`0x0C0BE4D6`): that point goes to the bone, instead of the origin of the object. Detach (`0x01B`) forgets it. Only for the pipe `PIPE` of the fight of `scene/03/mfbt`, held at 0.1 m from its origin by Terry and at 0.3 m by Ryo. With argument 1 not 0, never in the cutscenes, *probably* by a node of its model |
| `0x011` | MapCamera      | 3,108  | 3 | Shows the camera of the [ECAM](#ecam--cameras) chunk whose ID is argument 0 as a number (2019 for the camera `2019`), through the camera controller of the game. Arguments 1 and 2 are two [character IDs](#character-ids) or 0: the [relative cameras](#cameras-near-the-origin) are shown with a character |
| `0x018` | SetPosition    | 4,689  | 3 | Sets the position of the character of ID argument 0 (the word 0x08 of the character, as `Position` of the [CHRT](CHRT) scripts) from the vector of 3 floats pointed by argument 2. Argument 1 has flags: `0x20000000`, `0x10000000` and `0x08000000` select X, Y and Z (`0x38000000`: the three), `0x80000000` adds the vector to the position, and `0x40000000` goes through the character of the word 0x04 of the character (*probably* the one it is attached to): when that word is 0, the values are the same as without it (GetPosition and GetAngle have the same flag) |
| `0x019` | GetPosition    | 6,892  | 4 | Copies to the vector pointed by argument 2 the position of the character of ID argument 0 (argument 1: -1) or of its node of argument 1. Argument 3 has flags, `0x40000000` as for SetPosition; with `0x01000000` the bone is taken from the other skeleton of the motion module (that of its word `0xC8` instead of `0xCC`; code at `0x0C157E6C` of `1ST_READ.BIN`) |
| `0x01B` | Detach         | 548    | 1 | Detaches the character of ID argument 0 from the character it was attached to with `0x0E6` (Attach): the game clears the attachment of its module `FIXO`. The character *probably* stays where it was (the programs read its position after it to move it from there) |
| `0x01C` | GetAngle       | 2,878  | 3 | Copies to the vector pointed by argument 1 the angles of the character of ID argument 0 (the words 0x14 to 0x1C, as `Angle` of the CHRT scripts), each one masked with `0xFFFF` |
| `0x01D` | SetAngle       | 3,519  | 4 | Sets the angles of the character of ID argument 0 from the vector pointed by argument 2, with the flags of SetPosition in argument 1 (`0x38000000`: the three angles, `0x10000000`: only Y, the direction it faces). The angles are integers, `0x10000` = 360° (e.g. `0x2D92`, 64.08°, for the `Angle` 64.0833 of a CHRT script) |
| `0x01E` | TurnTowards    | 58     | 4 | Computes the direction from the position of the character of ID argument 0 to the point pointed by argument 2, and sets it as SetAngle does, with the flags of argument 1 |
| `0x01F` | CharacterDisplay | 8,123 | 2 | The display flag of the character of ID argument 0, the one that the flag `DISP` of the CHRT scripts sets: argument 1 equal to 1 sets it, 2 clears it, 0 returns it. A character whose `Flags` command has no `DISP` is hidden until a call sets it: the lightning bolts `THN1` to `THN5` of the cutscene 24 of `scene/01/op00` (`Flags("SLEEP")`) are shown only for the 2 to 4 frames of each bolt |
| `0x025` | ClothFlags     | 568 | 3 | Sets (argument 2 not 0) or clears (0) the bits of argument 1 in the [flags of the cloth panels](MT5#hair-and-cloth-nodes) (robes, skirts, jackets) of the character of ID argument 0, the first byte of its component `CLMD` (`0x0C0AE08E`): 2 at rest, 4 still, 8 without ground. They are kept until another call, or until the model of the character changes (`0x08F`): the panels of the new model start again with their own flags 2 frames later, which loses the calls made before. E.g. the jacket of Ryo is at rest in the first 280 frames of the cutscene 0 of `scene/01/op00` |
| `0x026` | ArrivalPoint   | 118    | 0 | Returns the point of arrival in the map: argument 2 of the last `0x030` (MapChange), kept at `0x0C20DF60` beside the scene (`0x0C20DF58`) and the map (`0x0C20DF5C`). The program of the map chooses with it where Ryo appears and what it plays first. See [Points of arrival](#points-of-arrival) |
| `0x027` | CharacterScale | 400    | 2 | Scales the model of the character of ID argument 0 by the vector of 3 floats (x, y, z) pointed by argument 1 (`0x0C0AB2D8`: the words 0x34 to 0x3C of the character), kept until another call. The lightning bolts of the cutscene 24 of `scene/01/op00`, which all have the same model, are each scaled to another size when they are shown (e.g. 2.6, 5.2, 2.6 and 3.6, 5.6, 3.6). The program of `scene/03/mend` scales the planes `SCRT` and `CVGF` to 0.5 once, before the first cutscene of the ending |
| `0x028` | PlayMotion     | 4,627  | 7 | Plays a motion on the character of ID argument 0 through its motion module (ID `MOTM`): argument 1 is the motion ID (e.g. 724), arguments 2 to 4 floats (usually -1), argument 5 the speed (usually 1.0). The ID is searched in the loaded [MOTN](MOTN) files: the dog `DOG_` of the cutscene 5 of `scene/03/dxms` walks with `0xEA05` (`DOG_DOG_WALK3_LP` of `xmas.pks`), then MotionSpeed slows it to 0.4 |
| `0x029` | MotionEnded    | 1,853  | 1 | Returns a bit of the motion module of the character of ID argument 0 that PlayMotion clears: the programs wait for it after a motion |
| `0x02B` | MotionFrame    | 1,695  | 1 | Returns the current frame (float, from 0) of the motion of the character of ID argument 0, that of PlayMotion or of the [AUTH](AUTH#commands) motion commands (the word `0xF0` of its motion module `MOTM`, read at `0x0C1148B0`). At each frame, the module poses the character at the current frame, then adds the speed to it, up to the last frame (`0x0C10DB04`, `0x0C093274`): the programs, run before, read the frame that is about to be drawn, or the last one again when the motion has ended. See the [pedals of the bicycles](#code-run-with-the-cutscenes) of `scene/03/dxms` |
| `0x02C` | LookAtStart    | 963    | 4 | Turns the head of the character of ID argument 0 to a point: `LookAtStart(character, mode, &point, part)`. See [Where the characters look](#where-the-characters-look) |
| `0x02E` | Fade           | 2,915  | 1, 9 | Fades the screen (`0x0C1745B8`): argument 0 is a number of frames, arguments 1 to 4 the first color and 5 to 8 the second one, each as alpha, red, green, blue (0 to 255). The color starts at the first one; every frame (`0x0C17451C`) the step (the difference divided by the frames) is added to it, and at the last frame it becomes the second one; it is drawn over the whole screen while its alpha is not 0. With 0 frames the first color stays (e.g. `Fade(0, 164, 255, 255, 255, 0, 0, 0, 0)` leaves a white flash for a frame). With -1, returns 1 while the frames of the fade have not passed: the programs wait for it. E.g. 80 frames from (255, 0, 0, 0) to (0, 0, 0, 0) fades in from black, from (0, 0, 0, 0) to (255, 0, 0, 0) fades out to black |
| `0x030` | MapChange      | 233    | 3 | Ryo goes to another map: argument 0 a kind, argument 1 the ID of the map (e.g. `MFSY`), argument 2 the point of arrival there, which its program reads with `0x026`. The change is queued (`0x0C0F09E0`, kind 10 when argument 0 is negative, else 7) |
| `0x040` | MotionFlags    | —      | 3 | Sets (argument 1 equal to 1) or clears (2) the bits of argument 2 in the first word of the motion module (`MOTM`) of the character of ID argument 0 (`0x0C1663D2`): `0x02` the motion has ended, `0x04` it is a loop, `0x20` it is played backwards, `0x40` it is blended with the pose before it, `0x80` it is mirrored. The bit `0x40` is set when the character is created: see [Blending of the motions](AUTH#blending-of-the-motions). Most programs clear it for some of their characters before a cutscene and set it again after it |
| `0x042` | AutoMotion     | —      | 2 | Sets (argument 1 not 0) or clears (0) the bit `0x01` of the first word of the motion module of the character of ID argument 0 (`0x0C113DE8`): *probably* the motions that the game chooses by itself from the state of the character. The cutscenes clear it for their characters |
| `0x049` | Fog            | 117    | 1 | Sets the fog from the 4 values pointed by argument 0, as the [FOG](#fog--fog) chunk has them: the distance where it starts, the distance where it is complete, its density and its color, and enables it. `0x04A` copies them to its argument, and `0x04B` (FogEnable, 34 calls) enables (argument 0 not 0) or disables the fog. Every frame, the game fills the fog table of the PowerVR from them (`0x0C0BEC2C`): the table has 128 entries indexed by the logarithm of the end divided by the depth, 16 for each halving of the depth, and its values go linearly from 1 at the end to 0 at the start, so that the fog grows with the logarithm of the distance, about `log(d / start) / log(end / start)`; when the start is nearer than 1 / 256 of the end (e.g. 0.1 and 1400), the table doesn't reach it and the values go down to 0 at 1 / 256 of the end, whatever the start. Then it multiplies them by the density, at most 1 (`0x0C0BEB5C`). See [the fog of the Steam version](#fog--fog), which is different |
| `0x04C` | LineWalk       | 193    | 2, 3, 5, 7 | A character that goes through a list of points, by itself every frame (module `LNWK` of the character, code at `0x0C0EE758` and `0x0C0ED832` of `1ST_READ.BIN`), the operation in argument 0, `'LW' << 16` plus a number: `0x4C570000` gives the character of ID argument 1 the list pointed by argument 2 (with a value in argument 3 and flags in argument 4, e.g. `0x10000`), `0x4C570001` its distance per frame (argument 2, float, e.g. 0.008), `0x4C570002` returns its state, `0x4C570003` changes a point. The list has points of 16 bytes: a halfword (usually 1), a halfword type (0: go on to the next point), then X, Z and a distance (floats); the character heads for the next point and takes it once it is closer than the distance of the point it comes from (or than its distance per frame, if more). The list ends with 4 bytes of another type: 3 goes back to the first point, 5 stops there. 10 maps give 27 lists with constant arguments: the 6 carps `KOI0` to `KOI5` of the pond of `scene/01/op00` swim around in loops of 4 to 7 points (0.005 to 0.01 per frame), the cars and forklifts of `scene/03/ma00` drive around, and Ryo and other persons walk in the events of `d000`, `djaz`, `jd00` and `jhd0` |
| `0x04D` | CharacterKill  | 241    | 2 | Calls on the character of ID argument 0 the function of the flag `KILL` of the CHRT scripts, with argument 1 (always 1) |
| `0x04E` | MotionSpeed    | 1,944  | 2 | *Probably* the speed of the motions of the character of ID argument 0: the float of argument 1 (1.0, 1.3...) in the field that PlayMotion sets from its argument 5 |
| `0x050` | Cutscene       | 1,465  | 1 to 3 | Plays the cutscene of a slot of the [table of cutscenes](#table-of-cutscenes) (argument 0, 0 to 69). Negative values of argument 0 are other operations: -1 returns the state of the cutscene being played (the programs wait while it isn't 0), -4 and -5 set and clear a flag of it, -6 stops it, -8 returns a flag of the slot of argument 1 and -12 sets it to argument 2, -10 returns 1 when the player presses the button that skips the cutscenes (only in `scene/01/op00`, see [cutscenes played one after the other](#cutscenes-played-one-after-the-other)) |
| `0x051` | GameFlags      | 7,554  | 1 to 3 | [Flags of the game](#flags-of-the-game), the operation in argument 0: 11 returns the flag of argument 1 (0 to 1023) and 12 sets it to argument 2; 15 returns the byte of argument 1 (0 to 31) and 16 sets it; 13 and 14 the same for 64 other flags. Other values of argument 0 are other operations |
| `0x058` | SetDate        | 110    | 1 | Sets the date and the hour of the game from the 7 bytes pointed by argument 0, in the layout of GetDate (the day of the week is computed from the date). The programs fill them with GetDate and change only the hour and the minute. See [Date, weather and variants of the map](#date-weather-and-variants-of-the-map) |
| `0x059` | GetDate        | 784    | 1 | Copies the date and the hour of the game to the 7 bytes pointed by argument 0: the year minus 1900 (86 for 1986), the month, the day, the day of the week, the hour, the minute and the second. See [Date, weather and variants of the map](#date-weather-and-variants-of-the-map) |
| `0x062` | LightsReset    | ~87    | 1 | Switches off the 128 lights of the game and puts their default values, with the mode of argument 0 (`0x0C0EB920`): 1 (the light 0 is then on, a directional light: the sun) or 2 (all off: the program then sets its own with AmbientColor and LightControl, e.g. before the cutscenes of `DNOZ` in `scene/01/jd00`). The maps of the exteriors have the sun by day in this way, with the direction, the color and the intensity that the [weather module](#sky) gives to the light 0 every frame, and call LightGroup at night (see [LGHT](#lght--lights)) |
| `0x063` | LightReset     | —      | 1 | The light of argument 0 back to the default values, which LightsReset and LightGroup also put first in all of them (`0x0C0EB8B4`): off, no type, white, intensity 1, range 2 with 0.25 of it full, at (0, 0, 0), towards (0, −1, 0) |
| `0x064` | AmbientColor   | 83     | 1 | The ambient color of the lights: copies the 4 floats pointed by argument 0 for the graphics library of the game, in the form of the ambient color of the [LGHT](#lght--lights) chunks (0.3, then red, green and blue; the game replaces the first one by the luminance of the color): the cutscene of `seqdata0.bin` of `scene/02/toki` goes frame after frame from (0.3, 0.17, 0.21, 0.35), blue, to (0.3, 0.21, 0.17, 0.12), brown, from its frame 2501 to 2530 |
| `0x065` | LightEnable    | —      | 2 | Switches the light of argument 0 on (argument 1: 1) or off (0), or returns its state (−1). E.g. the lamps 1 to 5 and the lamp 6 of `scene/01/op00` take turns in the flashes of its cutscene 21, and one lamp flickers in `seqdata5.bin` of `YORU` of `d000` |
| `0x066` | LightControl   | 965    | 3 | Changes the light of the current group whose ID (`id` of the [LGHT](#lght--lights) light) is argument 0, in a table of lights of 0x44 bytes, with an operation in argument 1 (0 to 11) and a value in argument 2: 0 sets its type (below 5), 2 its color, 4 its intensity, 5 its range, 6 the part of the range that it lights fully, 7 its position, 8 its direction, 10 its angle and 11 whether `0x170` bakes it; the others do nothing. The values of 2 (1, red, green, blue), 6, 7 and 8 are pointed by the argument. The light 4 of the group 1 of `scene/02/toki` fades out from 0.97 to 0 with the ambient color |
| `0x068`, `0x069`, `0x06A` | DirectionalLight, PointLight, SpotLight | — | 2, 2, 3 | Reset the light of argument 0, give it the type 2, 3 or 4 and switch it on, with the vectors pointed by the next arguments: its direction, its position, or both. E.g. the light 0 of the endings of `scene/03/mend` |
| `0x06C` | SoundCommand   | 6,031  | 3 | A command to the sound driver (see [sound commands](#sound-commands)): argument 0 is the command, its operation in the low byte, arguments 1 and 2 a slot of the [sound banks](#sndd--sound-banks) and a value (masked with `0x7F`). `0xA8` plays a music sequence and `0xA9` or `0xAB` an effect sequence, by the ID of their group and their index in it, as the sound IDs of the [AUTH](AUTH#sound-bank) files (e.g. `0x1D04A9`, see [Code run with the cutscenes](#code-run-with-the-cutscenes)); `0xA0` sets the volume of the bank of a slot or fades it out |
| `0x06D` | PlayVoice      | 14,339 | 1 | *Probably* plays the voice clip named in argument 0 (e.g. `"SY11A006"`) |
| `0x06F` | BackColors     | 125    | 2 | The 4 colors of the background of the [sky](#sky) (those of the `BACK` chunk of the [FOG](#fog--fog) chunk), ARGB: the game draws over the sky a quad with these colors at its corners, 0 and 1 at the top, 2 and 3 at the bottom (code at `0x0C09A31C`), a gradient blended by their alpha, from the bottom of the screen to far above the texture of the sky (see [SPR](SPR#scroll-files-skies)). The operation in argument 0: 0 sets them from the 4 words pointed by argument 1, 1 copies them to it, 2 sets the color that the screen is cleared with (argument 1, RGB) and the flag that uses it instead of the first pixel of the sky (`0x0C09B366`), 3 reads that color, 4 sets the flag (argument 1, `0x0C09B376`), 5 reads it |
| `0x070` | Reach          | 57     | 4 | Where a bone of the skeleton of the character of ID argument 0 goes: argument 1 is the ID of the bone in the skeleton of the game (0 the hips, 3 the head, 6 the point the head looks at, 11 the hand of the −Z side, 17 the one of the +Z side, 21, 26 and 33), argument 2 points to a position (3 floats). With the flag `0x40000000` in argument 3 the position is in the space of the map; with `0x01000000` it is kept apart; else it is first moved by a matrix of the character. For a hand, the arm reaches it instead of the target of the motion, brought first to 0.998 times the length of the arm from the shoulder; with the flag `0x01000000` of the motion of the character, the hand goes there in 8 frames. The programs give it every frame: e.g. in the cutscene 7 of `scene/01/op00` the position of the hand of Lan Di (`0x019` GetPosition of his node 12) moved by (−0.11, −0.06, −0.16) for the bone 17 of Ryo and by (−0.12, −0.04, −0.08) for his bone 11, so his hands hold the forearm of Lan Di (code at `0x0C157E0E`, `0x0C1142D6` and `0x0C101340` of `1ST_READ.BIN`) |
| `0x074` | FaceSlot       | 811    | 3 | With argument 1 equal to 0, returns the slot (0 to 7) of the detailed face of the character of ID argument 0 (the `_F` [MT5](MT5#faces-and-hands) model and its [FTBL](FTBL) skin, attached to the character the first time), or -1 if it has none. With 1, returns another value of the character (-1 if it is below 1) |
| `0x075` | FaceAnimation  | 1,248  | 4 | Animates (argument 1: 1) or freezes (0) the face of the character of ID argument 0: a frozen face keeps its pose, and doesn't blink, look or speak. Argument 2 is an expression (the poses `6 × expression` of its [TALK](TALK#poses) set; usually 0, up to 11), which the face takes at its next change (e.g. a blink), and argument 3 a number of frames (usually 2 or 1) |
| `0x081` | BodyHand       | 1,089  | 4 | The shape of the fingers of the hands of the body of the character of ID argument 0 (not the detailed hands of `0x0DF`): argument 1 is 0 for the hand `0xFFBF`, 1 for `0xFFBE`, 2 for both, argument 2 the shape (0 to 14, table of 15 × 2 × 10 integers at `0x0C295FC0` of `1ST_READ.BIN`, `0x10000` = 360°: e.g. 0 a fist at 70°, 2 and 6 fingers half bent, 11 open), argument 3 the frames to reach it. A shape gives, for each hand, the angles of the hand around X, Y and Z and those of the nodes of the fingers whose ID has the low 16 bits `0x19` (around Z, also for its child `0x1A`), `0x1C` (Y and Z), `0x1D` (Y), `0x1F` (Y and Z) and `0x20` (Y) for `0xFFBF`, `0x28`, `0x2B`, `0x2C`, `0x2E` and `0x2F` for `0xFFBE`; the game writes them in the nodes of the model, which keep them. The angles of the hand turn it (around X, then Y, then Z) after the rotation that the motion gives to its node, only when the hand of the body is drawn (code at `0x0C0DF2B4`): not the detailed hand, nor what is attached to it. With argument 3 below 2 the hand takes the shape at once; else each frame every angle moves by the integer `(shape − angle at the call) / argument 3`, and takes the shape at the last frame (code at `0x0C0D9540` and `0x0C0D92E8`). The programs often call it every frame, so the fingers approach the shape by a sixteenth of what they lack each frame (e.g. the hands of Ryo on the forearm of Lan Di, shape 6 in 16 frames, in the cutscene 7 of `scene/01/op00`). Below 0, argument 1 asks other operations |
| `0x084` | LoadMotionBank | 258    | 3 | Loads a [motion](MOTN) file `m_*.bin` (argument 2, e.g. `"M_TPIN.BIN"`) from `scene/NN/<folder>`, `NN` being argument 0 and the folder the 4-character ID of argument 1 (`'FREE'`, `'D000'`...); `"M_MOBJ.BIN"` and `"M_MDOR.BIN"` are loaded from `misc` |
| `0x08A` | Path           | 102    | 5 | Writes to the vectors of arguments 2 and 3 the position (floats) and the rotation (integers, `0x10000` = 360°) of the object of argument 0 at the frame of argument 1, from the chunk of [DYNA](#dyna--paths-of-objects) named in argument 4 (e.g. `"DAT0"`) |
| `0x08C` | ImageNumber    | — | 2 | Chooses the image that the object of ID argument 0 shows, when its model is animated (an `Image` with a block in the [CHRT](CHRT#inside-an-animated-image) script): argument 1 is its number, from 0 (byte `0x09` of the module `IMGM`, `0x0C0E3328` of `1ST_READ.BIN`, PAL v1.001). In the programs of 36 maps for the flames `FIR1` to `FIR4`, and in `scene/02/mfsy` also for `BIR1` to `BIR7`. In the cutscenes, only the flames of the candles of the dojo (`bfa0101g.mt5`, 6 images): the cutscene 4 of `scene/01/op00`, the cutscene 0 of `scene/03/msbs` and `seqdata5.bin` of `HIHY` in `scene/01/jhd0`. A thread gives the four flames the same image every frame, from two counters in turns, each one growing by 1 from 0 to 5: the image goes back and forth between two that advance together |
| `0x08F` | CharacterImage | 469    | 3 | Changes the model of the character of ID argument 0 (`0x0C173ED4`): argument 1 points to the name of an image, a `DefImage` of the [CHRT](CHRT) scripts loaded, and argument 2 is the number of images of an animated one (always 0: a single model). With argument 1 at 0 it removes the model, which the programs often do right before setting another one. See [models of the characters](#models-of-the-characters) |
| `0x094` | Eyelids        | 662    | 4 | The eyelids of the face of the character of ID argument 0, the mode in argument 1: 0 blinks by itself (closing the eyes in 2 frames and opening them in 4, then counting 60 to 90 frames with the eyes open, `60 + 10 × (rand() & 3)` with the random numbers of the game, `state × 1103515245 + 12345`, bits 16 to 30, at `0x0C1CFE80`, shared by all the characters; the count stops while the face changes its expression; first opening the eyes in 4 frames if they are closed), 1 closes the eyes and 2 opens them, in the number of frames of argument 2 (pose 1 and pose 0 of the expression, see [TALK](TALK#poses)), and keeps them so, without blinking, until the next call. The game also has a mode 3, which closes them too and isn't used by the programs. With argument 3 at 2 or more (usually 0 or 1), the eyes go only 1/argument 3 of the way from where they are to the pose (e.g. `Eyelids(Ryo, 1, 3, 4)` in the cutscene 0 of `scene/01/op00` closes them a quarter, a frown), and stay as they are after the change: no more blinking, even with the mode 0 (code at `0x0C0BC38A`, `0x0C0BBB60` and `0x0C0902F8` of `1ST_READ.BIN`, PAL v1.001) |
| `0x096` | Text           | 11     | 1 | Puts the text of argument 0 on the screen, drawn as the subtitles of the voices ([Lip-sync](Lip-sync)), until another one replaces it or `0x097` takes it away, also through the next cutscenes. The text is in Shift-JIS: `81 9C 90 C2` (●青) at its start makes its border blue and `81 9C 90 D4` (●赤) brown, neither drawn, and `81 95` (＆) starts a line. Only used by `scene/03/nbik`, for the 11 texts of its song: a thread per text, started with its cutscene (the cutscenes 3 to 21), waits a number of frames before it, which can be longer than the cutscene (the one started with the 17, of 42 frames, waits 50) |
| `0x097` | TextHide       | 1      | 0 | Takes away the text of `0x096` |
| `0x098` | MapModelDisplay | 1,206 | 2 | Shows (argument 1: 1) or hides (0) the MAP model of the slot of argument 0, in a table of 32 slots of 0x60 bytes (`0x0C21E328`, the value at 0): see [slots of the MAP models](#slots-of-the-map-models). Returns the previous value |
| `0x099` | EyesLook       | 1,368  | 2 to 4 | Where the eyes of the character of ID argument 0 look (the nodes `0x4D` and `0x4E` of its face), the mode in argument 1: 0 to the front; 2 to the point of 3 floats pointed by argument 2, turning in the number of frames of argument 3, within the limits of its [FTBL](FTBL#header-0x30-bytes) file. The programs usually take the point from GetPosition, of the head or a hand of another character; it is the place at the time of the call, the eyes don't follow the character unless they call it again every frame; 1 *probably* to a target chosen by the game, in argument 2 frames |
| `0x09A` | ArrayAccess    | 37,378 | 3, 4 | An operation (argument 1) on the element of argument 2 of the array of argument 0: 1, 2 and 4 return the byte, the halfword or the word, 5 the float, 8 the word added to the start of the program (an offset made an address), and 11, 12 and 14, 15 or 18 write argument 3 in a byte, a halfword or a word |
| `0x091` | Shadow         | 177    | 2 | Switches the shadow of the character of ID argument 0 on (argument 1 not 0) or off (0). See [Shadows of the characters](#shadows-of-the-characters) |
| `0x09C` | BlendFrames    | — | 2 | How many frames the motions of the character of ID argument 0 take to go from the pose before them to their own (argument 1, the halfword `0x7C` of its module `MOTM`, `0x0C1668CE` of `1ST_READ.BIN`, PAL v1.001): see [Blending of the motions](AUTH#blending-of-the-motions). It is 5 when the character is created, and stays as set until another call; 0 for no blend. The programs set from 0 to 60 for the scenes that they play themselves, and often 5 again after them. It changes nothing in the cutscenes of the game |
| `0x09D` | Neck           | 580    | 2 | Limits how far the head of the character of ID argument 0 turns from its torso: argument 1 is −1 for no limit, or 0 to 3. See [Reach of the neck](#reach-of-the-neck) |
| `0x0A1` | PartMotion     | 36     | 5 | Plays a second motion on a part of the body of the character of ID argument 0, through its motion module (`MOTM`), over the motion that poses the body (that of PlayMotion or of the [AUTH](AUTH) motion commands): argument 1 is the [motion ID](MOTN#motion-ids) (kept at `0x72` of the module), argument 2 its first frame (float), argument 3 a bone of the skeleton of the module (kept at `0x74`, see [bones of the attachments](#bones-of-the-attachments)) and argument 4 is 1 to play the motion [mirrored](MOTN#mirrored-motions), left and right swapped (if the [attribute block](MOTN#attribute-block) of the motion already mirrors it, 1 plays it as it is). The bone and all the bones under it take the second motion (code at `0x0C103A68` of `1ST_READ.BIN`), the rest keeps the motion of the body; the change is blended in 5 frames: the weight of the second motion goes up by 1/5 at each frame, from 1/5 at the one of the call (`0x0C11016C`), with the rotations of the bones and the targets of the hands and the head mixed; a call with another motion while one plays waits until this one goes back to the motion of the body. A call with the motion, the bone and the frame that already play does nothing (`0x0C10D700`). The programs pass the bones 1 (the torso, with the head and the arms), 3 (the head), 8 and 14 (the arms from the upper arm) and 13 (the arm of the +Z side from the shoulder): before the cutscenes of `scene/03/dxms`, Ryo walks with his right hand on the strap of his bag (`AKI_AKI_NBAG_R`, `0x101E` of `xmas.pks`, bone 13) while the cutscenes play his walk `0x2DF`, the bag `ABAG` attached to his bone 2 (`0x0E6`); in `scene/03/mend`, when he gets off the bus, the motion 657 of `motion/motion.bin`, which only has the left arm with the hand on the shoulder, is played mirrored from the bone 14: the right hand, to which the bag `BAG0` is attached (bone 18). Called in 10 maps (`djaz` of the three scenes, `ju00` of `scene/01`, `d000`, `mfsy` and `mksg` of `scene/02`, `dxms`, `mend` and `ydma` of `scene/03`) |
| `0x0A2` | PartMotionStop | 66     | 1 | Stops the motion that `0x0A1` (PartMotion) plays on a part of the body of the character of ID argument 0: the part goes back to the motion of the body, blended: the weight goes down by 1/5 at each frame from where it is (`0x0C10DA66`) |
| `0x0A8` | CharacterActive | 2,944 | 2 | Wakes (argument 1: 1) or puts to sleep (0) the character whose ID is argument 0 (e.g. `'AKIR'`, see [Character IDs](#character-ids)): it sets or clears the bit `0x04` of the word `0x5C` of the character, as the flag `SLEEP` of the [CHRT](CHRT) scripts clears it, and makes the same two other calls as that flag: asleep, the task of the character only counts down instead of running its function. The character is still drawn: the bit is only read by the searches of the characters near another one (e.g. the vending machine `JIHN`, put to sleep at the frame 1600 of the cutscene 22 of `scene/01/d000`, stays in view until its end) |
| `0x0B2` | VoicePlaying   | 10,502 | 1 | Returns 1 while the voice of argument 0 (the value returned by PlayVoice) is playing, or with 0 while any of the 2 voices is: the programs wait after PlayVoice until it returns 0 |
| `0x0B4` | ScrollSprite   | 106    | 2 to 4 | The [sky](#sky) of the map, the operation in argument 0: 0 loads the [SPR](SPR#scroll-files-skies) file of argument 2 (e.g. `"SCROLL00.SPR"`, `sprite/scroll00.spr`) from the folder of argument 1 (`"sprite"`) and shows it, 1 loads it in a slot (argument 3, 0 to 2), 2 shows the sky of a slot (argument 2) if it has one (argument 1: 1 empties the slot), 3 crossfades to the sky of a slot (argument 2) in argument 3 frames (argument 1: 1 empties the slot at the end); 4 and 5 set the angles (argument 1, a short, `0x10000` for a turn) added to those of the camera when the sky is placed: 4 the one from the horizon (`0x0C1F8DD8`, which starts with the `SCOF` chunk of the map) and 5 the one around the vertical axis (`0x0C1F8DDC`), which turns the sky. `scene/03/mend` uses them in its last cutscenes: (5, 9808) and (5, 0) before and after the ship is seen from behind, (5, 2592) and (4, 39). See [sky](#sky) |
| `0x0C4` | BodyHandPose   | 126    | 4 | Bends the fingers of a hand of the body of the character of ID argument 0, and turns the hand, with the angles of the program: as BodyHand (`0x081`), but argument 2 points to the 10 integers of the shape (`0x10000` = 360°) of the hand of argument 1 (0 `0xFFBF`, 1 `0xFFBE`, 2 the same for both) instead of giving its number in the table. Argument 3 is the frames to reach it, below 2 at once (code at `0x0C0D9714` of `1ST_READ.BIN`). E.g. (57344, 0, 0, 0, 1092, 0, 4004, 3094, 0, 7463) for a hand that holds the chopsticks in the cutscene 2 of `scene/01/jomo`, the hands of Megumi in `CATA1` of `scene/01/ju00`, and the hand that takes the letter in `MARU_LET` of `scene/03/mfsy` |
| `0x0C8` | Blur           | —      | 2 | The trail of a part of the body (argument 1, 0 for none) of the character of ID argument 0. See [Trail of the blows](#trail-of-the-blows) |
| `0x0C9` | NodeTransform  | 9,117  | 5 | Moves a node of the model of the character of ID argument 0: the node whose `id` has argument 1 in its low 16 bits, searched in the tree of the [MT5](MT5#node-0x40-bytes) nodes of the model. Argument 4 is the operation: 0 sets the `position` of the node (3 floats) from the vector pointed by argument 2 and its `rotation` (3 integers, `0x10000` = 360°) from the vector pointed by argument 3, 1 adds the vectors to them, 2 copies them to the vectors, 3 sets the `scale` from the vector of argument 2. A vector at 0 leaves the value. See [Code run with the cutscenes](#code-run-with-the-cutscenes) |
| `0x0E6` | Attach         | 862    | 5 | Attaches the character of ID argument 0 to the one of argument 1, at a bone of its skeleton (argument 2, see [bones of the attachments](#bones-of-the-attachments)), with a position (3 floats, argument 3) and angles (3 integers, `0x10000` = 360°, argument 4) relative to that bone, through the module `FIXO` of the character: it then follows the bone (e.g. a can in the hand). When the character to attach to has no motion module or no such bone, it is *probably* attached to the character itself (another mode of the attachment) |
| `0x0CA` | VoiceArchive   | 1,312  | 2 | *Probably* opens (argument 0: 1) or closes (0) the archive of voices of argument 1 (e.g. `"E1032"`) |
| `0x0DD` | LoadHmotFile   | 70     | 3 | Loads a `HMOT_*.BIN` file (argument 2, e.g. `"HMOT_CAN.BIN"`) of the loaded package of argument 1, or else from `scene/NN/<folder>` as LoadMotionBank (e.g. `scene/01/d000/hmot_can.bin`): motions of the detailed hands (see [HMOT](HMOT)) |
| `0x0D8` | CameraShake    | 30     | 3 | Shakes the camera (`0x0C09F544`): the floats x, y and a damping (arguments 0 to 2). Every frame (`0x0C09F586`, called where the view matrix is built, `0x0C09E81E`) the view is moved by (x, y, 0) in the space of the camera (a translation applied before the camera), x and y each times a random factor from 0.75 to 1.25 (`1 + (0.5 − r) / 2`, `r` a random float of `0x009` 16), then x is multiplied by the damping and y by −damping (y changes its sign every frame), and x changes its sign when y is 0 or a random number is odd; x and y below 0.003 become 0, and the shake ends when both are 0. A damping of 0 or less stops it (x = y = 0, damping 1). The lightning of the cutscene 24 of `scene/01/op00` shakes the camera 6 frames after five of its seven bolts, with the thunder, with x and y of `±0.01` to `±0.16` and a damping from 0.35 to 0.55, random values of `0x009` 16: the shake lasts about 5 frames |
| `0x05E` | HandPose       | 1,825  | 4 | A pose of the fingers of a detailed hand of the character of ID argument 0 (argument 1: 0 left, else right): argument 2 points to 19 times 3 integers, the angles around X, Y and Z (`0x10000` = 360°) of the joints 31, 30, 29, 35 to 32, 39 to 36, 43 to 40 and 47 to 44 of the [HM](HM) skeleton (table at `0x0C296FB4` of `1ST_READ.BIN`), added to their angles at rest; the other joints go back to rest. The hand goes to the pose in `max(argument 3 / 2, 1)` frames: each frame every joint moves by what it lacks divided by the frames left (the difference wrapped to half a turn). When the hand holds an object, each finger moves up to 2.5° per frame (1° or 0.4° in some states), so it may take longer, and stops when its tip touches the object. It keeps the pose, without its motion, until the next motion (`0x0DF`, `0x0E7`) (code at `0x0C0DED08` and `0x0C0DDEFC`) |
| `0x0DF` | HandMotion     | 2,748  | 4 | A hand of the character of ID argument 0, the left one (node `0xFFBE` of the body) if argument 2 is 0, else the right one (`0xFFBF`): with argument 1 at 1, the game draws the detailed hand of the character (`_TL`, `_TR` [MT5](MT5#faces-and-hands) models with its [HM](HM) skin) instead of the hand of the body, and plays on it in a loop the motion of ID argument 3 of the loaded [HMOT](HMOT) files; with 0, the hand of the body. A motion that isn't loaded leaves the detailed hand as its model, open (the programs pass 0, which no file has). Below 0, another model of the hand, with the same name but `X` instead of `T` (only Ryo has them: `ykb_xl.mt5`, `ykb_xr.mt5`), which no program uses (code at `0x0C0DEA54` and `0x0C0DF2B4` of `1ST_READ.BIN`) |
| `0x0E7` | PlayHandMotion | 333    | 9 | Plays on a hand of the character of ID argument 0 (argument 1: 0 left, 1 right) the motion of ID argument 2 of the [HMOT](HMOT) files: from the frame `argument 5 − 1` between the frames `argument 3 − 1` and `argument 4 − 1` (0: the first and the last frames of the motion), with the flags of argument 6 (1: in a loop, else stopping at the end; 2: backwards; 4: paused), advancing `2 × argument 7` (float) frames of the motion per frame (code at `0x0C0DEADA` and `0x0C0DDEFC`). If argument 8 is above 0, the hand first goes from its pose to the starting frame of the motion in `max(argument 8 / 2, 1)` frames, as in HandPose, and then the motion advances. It doesn't show the detailed hand |
| `0x0E9` | HandControl    | — | 4, 5 | Changes the motion that plays on a hand of the character of ID argument 0 (argument 1: 0 left, 1 right). With argument 2 at 0, sets the flags of argument 4 if argument 3 isn't 0, else clears them: the flags of PlayHandMotion (`0x0E7`), 1 loop, 2 backwards, 4 paused. With argument 2 at 1, argument 3 (float) is the new speed, if above 0. The next motion that plays on the hand replaces both. The cutscenes 6, 9, 19 and 44 of `scene/01/op00` take the motion of a hand of Lan Di out of the loop, set its speed to 20 and, in 9 and 19, pause it two frames later, at the frame 80 of the motion; those of Tom in `scene/03/mfsy` pause his hands, some by a call in every frame (code at `0x0C165A74`, `0x0C0DEC34` and `0x0C0DECBE` of `1ST_READ.BIN`) |
| `0x0EB` | HandTurn       | 657    | 4 | Turns a detailed hand of the character of ID argument 0 (argument 1: 0 left, else right) at the wrist. Argument 3 points to 3 integers, angles around X, Y and Z (`0x10000` = 360°). For each axis, the flags of argument 2 say what to do with its angle: bit `2 × axis` sets it, the next bit adds it. The programs pass 21, which sets all three, e.g. (0, 10012, 182) for the left hand of Lan Di that holds Ryo by the throat in the cutscene 7 of `scene/01/op00`, and (0, 0, 0) to put a hand back. The angles are kept as the rotation of the root node of the hand model, which is drawn in the space of the wrist bone turned by them (around X, then Y, then Z), then turned 90° around Z and, for the left hand, mirrored (scale (1, 1, −1)), which brings the space of the [HM](HM) skeleton to the one of the hand models. They stay until the next call, also in the next cutscenes (code at `0x0C165AF2` and `0x0C0DE4F6` of `1ST_READ.BIN`) |
| `0x0F1` | Phone          | –      | 2–4 | Operation of argument 0 on the telephone of ID argument 1 (its module `TELM`): 0 puts its receiver in the hand of the character of argument 2 (argument 3: 3 the hand `0xFFBE`, any other the hand `0xFFBF`), 1 hangs it up, 11 and 12 give the position (3 floats) and the angles (3 integers, 0x10000 = 360°) of the receiver in the hand (argument 2). See [Telephones](#telephones). The operations 2 to 10 and 13 to 17 are not decoded |
| `0x0EC` | ObjectMotion   | 560    | 7 | Plays on the nodes of the model of the character of ID argument 0 a [sampled motion](MOTN#sampled-motions) of ID argument 1 (0: the motion playing goes on): the motion starts at frame 0, up to its last frame, at the speed of its header (`0x0C182FDA`); then the first frame (argument 2), the last one (3) and the current one (4) are set if 0 or more, the speed (5) if below 32767, and the flags (6) are cleared if 0 or or-ed if more. Every frame the current frame moves by the speed; past the first or the last frame, it goes on from the other end with the flag 4 (the last frame is shown, then the one after the first), else it stops there (`0x0C183328`). The program of `scene/01/op02` beats the wings of the hawk `HAWK` with the motions `0xE00n` of `M_TORI` in a loop: (`0xE002`, 0, 32767, 0, 1, 0), then (0, −1, −1, −1, 32767, 4) and (0, −1, −1, −1, 1, −1). Called in 18 maps (`jhd0`, `jomo`, `ju00`, `op00`, `mfsy`, `ydb1`, `ydma`...) |
| `0x0F3` | SoundBanks     | 77     | 8 | The [sound banks](#sndd--sound-banks) of the 8 slots at once, a name per argument (e.g. `"system1.snd"`, `"amb022.snd"`), `"FREE"` to empty a slot, `"SELECT"` for the music chosen by the game and 0 to keep the slot |
| `0x101` | MapModelCells  | — | 2 | How the game draws the `MAP` model of the slot of argument 0 (at 0x2C of the slot, see MapModelDisplay, `0x098`). With argument 1 at 1, the value that every slot has when the map starts, by cells: its nodes are grouped in a grid when it loads, and only those of the cells around the camera and in front of it (one of 16 lists of cells by its direction, `0x0C2A5D88`) are drawn. With 0, the whole model. Returns whether it was by cells. The program of `scene/03/mend` passes 0 for the slot 12 in the cutscenes `seqdata8` and `seqdataD` of `ENDAUTH`; the one of `scene/03/nbik` passes 1 for the slot 18, which changes nothing (code at `0x0C1652A4`, `0x0C1310D4` and `0x0C12FD8E` of `1ST_READ.BIN`) |
| `0x10E` | Mirror         | 15     | 2 | A mirror: the characters are drawn a second time reflected in a plane. Argument 0 points to the plane, a point and its normal (6 floats): a point `x` is drawn at `x - 2 (n·x - n·p) n`; argument 1 points to 3 angles (around X, Y and Z, `0x10000` per turn) that turn the reflection around the point, or is 0. A plane 0 removes the mirror. Every character is reflected but those with the flag `NOTMIRRORED` of the [CHRT](CHRT) scripts; the map isn't. Called by the programs of `drht`, `drsa`, `dtky` and `toki` of the three scenes, and of `ydb1` of `scene/02` and `scene/03` (twice). The shop of `scene/01/toki` sets it at its start without angles, at (6.3, 1.18, 1.44) with the normal (1, 0, 0), so that Ryo, Xia Xiu Yu and the letter appear in the mirror of the wall in its cutscene |
| `0x10F` | LightGroup     | 329    | 1 | Lights the map with the group of lights of argument 0 (0 to 23): the inner chunk of that number of the [LGHT](#lght--lights) chunk, whose ambient color (`0x10`) and lights the game reads (its value at `0x0E` equal to 3 sets a flag of the game). The cutscene of `seqdata0.bin` of `scene/02/toki` switches to the group 1 at its frame 1900, for a vision, and back to the group 0 at 2640. The group is often chosen before the cutscene: `scene/03/mfbt` lights those of `TERY` with the group 6 |
| `0x110` | BlurCopies     | —      | 3 | The size of that trail for the character of ID argument 0: the frames before the current one (argument 1) and the poses between each two (argument 2) |
| `0x112` | LightSetup     | —      | 3 | Resets the light of argument 0 and switches it on with the type of argument 1 and the floats pointed by argument 2: the color (3) and the intensity, then the direction (type 2), the position, the range and its full part (type 3), or the direction, the position, 4 bytes unused, the full part and the angle (type 4). `scene/02/ms08` |
| `0x118` | ShadowLights   | 828    | 3 | The lights that cast the shadow of the character of ID argument 0, the operation in argument 1. See [Shadows of the characters](#shadows-of-the-characters) |
| `0x11A` | StopStream     | — | 1 | Stops the clip of a stream player: argument 0 is the handle returned by PlayVoice (`0x06D`) or StreamMusic (`0x15C`), which share the 2 players, or 0 for both. It also clears the subtitle of the voice. The program of `scene/01/op00` passes 0 twice, before the cutscene 4, just before it streams `OPEN2`, and before the cutscene 26: in both cases the music streamed before has already ended by itself (code at `0x0C16BC4E` and `0x0C0B45B4` of `1ST_READ.BIN`) |
| `0x120` | Occlusion      | —      | 2, 3 | Whether the models hidden behind the walls are left out of the drawing: argument 0 is 0 for all the map slots, 1 for the slot of argument 1, 2 for a `MAP` slot; the last argument is on (1) or off (0). The game keeps a horizon of 193 columns (`0x0C2942B0`) and skips the models under it: it only saves work, the picture is the same |
| `0x121` | ShadowKind     | 504    | 2 to 4 | The kind of the shadow of the character of ID argument 0. See [Shadows of the characters](#shadows-of-the-characters) |
| `0x119` | LightPosition  | —      | 2 | Writes the position of the light of argument 0 where argument 1 points. `scene/03/mfbt` moves a light with it and PointLight |
| `0x113` | FaceExpression | 1,817  | 4 | The expression of the face of the character of ID argument 0: argument 1 (0 to 11) is the expression, the group of poses `6 × expression` of its [TALK](TALK#poses) set, reached in the number of frames of argument 3 (usually 10, 5 or 0). Argument 2 is the pose of the mouth within the expression (`6 × expression + mouth`; usually 0, up to 8, and -1 for the rest, pose 0), which the module `CLIP` of the character keeps while it doesn't speak: the [lip-sync](Lip-sync) of a voice clip moves the mouth, and puts it back at rest at its end. The command 4 of the [AUTH](AUTH) files runs the same code (`0x0C0BC2F8`) |
| `0x128` | FogSet         | 85     | 1 | Applies the set of argument 0 of the [FOG](#fog--fog) chunk (its `DEMO`, `FOG ` and `BACK` chunks, 0x50 bytes): the fog as `0x049` sets it, then enabled or not by the value after its color (`0x04B`), the 4 colors of `BACK` as `0x06F` sets them, its clear color (as the operation 2 of `0x06F`), then the flag of the clear color from the value at 0x18 of `BACK` (the operation 4), and the value at 0x1C (to `0x0C09B3AC`) |
| `0x12C` | DebugMessage   | 361    | 1, 2 | Does nothing in this version: the programs pass it error messages (e.g. `"Don't make BOX Buffer!!\n"`) |
| `0x132` | OsageReset     | 821    | 1 | Starts again the [hair and the clothes](MT5#hair-and-cloth-nodes) of the character of ID argument 0 (`0x0C131FEA`): the chains of its component `OSAG` (braids, sleeves) follow the body for 8 frames before they swing again, and its cloth panels hang from their first row at the next frame |
| `0x13A` | CharacterOpacity | 278 | 2 | The opacity of the character of ID argument 0: the float of argument 1 (1.0 opaque, 0.0 invisible), stored at `0x48` of the character. The programs call it frame after frame to fade characters in and out: in the cutscene of `seqdata0.bin` of `scene/02/toki`, the picture `GAKU`, the doors `DOOR` and `DOR2` and Ryo fade out from the frame 1800 to 1900 and back in from 2521 to 2580, while the stars `HOSI` fade in to 0.8 and the constellations `SEZ1` and `SEZ2` to 0.3. In `seqdataE.bin` of `ENDAUTH` of `scene/03/mend`, Shenhua appears in the night sky without being faded herself: two planes stand between her and the camera, outside the map, both shown and faded by the program. `SCRT` (`SCRT0BUG.MT5`) has the picture of the sky at the horizon and, above it, a square of the color of the sky whose 16x16 ARGB4444 texture has an oval hole with soft edges; `CVGF` (`SCRT0CWG.MT5`) covers that square with the plain sky. Both fade in from the frame 420 to 435, when Shenhua is shown behind them, then `CVGF` fades out from 437 to 585, so that she appears through the hole, and back in from 646 to 759 |
| `0x13C` | Package        | 1,875  | 2 to 5 | The packages ([PKF](PKF)/[PKS](PKS) pairs), in a table of 32 loaded ones, the operation in arguments 0 and 1. `(0, 0, folder, name)` starts loading the package (e.g. `"scene/01/JOMO"`, `"COMMON01"`: the `PKF` or `PKS` extension is added), and returns 0 if it is already loaded; `(0, 2)` returns the state of the loading (the programs wait while it isn't 0); `(0, 5, name)` returns 1 if the package is loaded; `(0, 6, name)` frees it, with its models in the slots of the map (e.g. `MPK00`, the whole house of `scene/02/jomo` and `scene/03/jomo`, before the dreams of the packages `KKYA` to `KKYF`, and loaded again after them); `(0, 8, afs, entry, entry)` loads the PKF and PKS of two entries of an [AFS](AFS) (`OP99.afs` in `scene/01/op00`). `(2, 2, name)` and `(2, 3, name)` also take a package by name |
| `0x13E` | SequenceData   | 584    | 2, 4 | Loads a cutscene in a slot of the [table of cutscenes](#table-of-cutscenes) (argument 1, 0 to 69): with argument 0 equal to 0, the [AUTH](AUTH) file named in argument 2 (`"seqdata1.bin"` is `SEQDATA1.AUTH`) of the package of argument 3 (`"D0W0"`: `d0w0.pks` of the folder of the map). With an empty argument 3, argument 2 is the package and the slot is the number of the `AUTH` file in it, from 0 |
| `0x13F` | OsageSpeed     | —      | 2 | How fast the time of the [chains](MT5#hair-and-cloth-nodes) (hair and sleeves) of the character of ID argument 0 goes: the float of argument 1, stored at `0x1E8` of its component `OSAG` (`0x0C132078`). It is 0 when the component is created, which stands for the speed of the motion of the character. Only used by the programs of `scene/01/op00`, for the slow motions of the fight with Lan Di (e.g. 0.1 in the cutscene 14) and with 3 for the fast ones |
| `0x142` | ClothType      | 17     | 2 | Chooses how the cloth panels (robes, skirts, jackets) of the character of ID argument 0 move: argument 1 is one of the [types of movement](MT5#hair-and-cloth-nodes), 0 at first, stored in the byte 6 of the component `CLMD` of the character (`0x0C0AE048`) and kept until another call. E.g. 9 for Lan Di on the ship, at the start of the cutscene of `YARN` in `scene/03/mend` |
| `0x14F` | ArmTwist       | —      | 1 | How much of the [twist of the arms](MOTN#twist-of-the-arms) of all the characters the upper halves of their arms leave out: a float kept at `0x0C21D834`, 0.5 at the start of the game (`0x0C10B99C`). The programs set it to 0 (the arms as the motions say) for some cutscenes, and to 0.4, 0.5 or 0.6 after them |
| `0x152` | Poem           | 4      | 3 | The poem of the letter in Japanese over the screen, at the end of the game, by the operation of argument 0: 0 puts it at (-256, 0); 1 loads the 3 textures of `sprite/ENDMOJI0.SPR` (`ED_C01` and `ED_C02`, 512×512, and `ED_C03`, 128×128) and draws them every frame; 2 frees them; 3 moves it to (argument 1, argument 2). x is the right edge of `ED_C01`, `ED_C02` is at its left and `ED_C03` at the left of that, 42 pixels higher; y is their middle, in the 640×480 pixels of the screen. Only the ending of `scene/03/mend` calls it: a thread moves the poem from x = 0 to 2199, 1 pixel per frame, at y = 253, during its last cutscenes. The PC version shows the English translation of the voice that reads it ([SUB](SUB#voices-without-lip-sync-table)) |
| `0x156` | Border         | 17     | 3 | The border of the memories, over the corners of the screen: `Border(0, kind, frames)` loads `sprite/MEMORIES.SPR` and makes it appear, `Border(1, 0, frames)` makes it disappear and frees it. See [Border of the memories](#border-of-the-memories) |
| `0x15C` | StreamMusic    | 25     | 2 | Plays a music clip streamed from the disc: the entry named argument 0 (e.g. `"OPEN1"`) of the music AFS files of the scene (`bgm0N.afs`); argument 1 is always 0. See [streamed music](#streamed-music) |
| `0x15F` | CameraFade     | 896    | 2 | Fades out the character of ID argument 0 when it is far from the camera or the camera is inside it: argument 1 enables it (1) or disables it (0). See [Fade with the camera](#fade-with-the-camera) |
| `0x163` | Water          | 323    | 2 to 6, 8 | A surface of water, the operation in argument 0 (code at `0x0C160B5C`, its operations at `0x0C18A410` to `0x0C18D600` of `1ST_READ.BIN`): 0 creates it and returns it (0 or 1, for argument 1 of the others), from the position pointed by argument 1 (3 floats), a texture (folder and name in arguments 2 and 3, e.g. `"model/object"`, `"trlake1.pvr"`), a model (arguments 4 and 5, e.g. `"trsea025.mt6"`, a grid of 17 by 17 points spaced by the scale of argument 6), the scale (float: 0.25 for the pond of `scene/01/op00`, 4 for the sea) and flags (argument 7, e.g. 4096); the model is drawn as a single tile centered on the position unless 10 gives the spacing of the tiles along X and Z (floats in arguments 2 and 3, 16 if not given) and how many are drawn after and before the first one along X (arguments 4 and 5) and after and before it along Z (arguments 6 and 7): 4, 4, 0, 1, 0, 1 for the pond (2 by 2 tiles of 4 m, 8 m wide), 64, 64 and 1 to 3 tiles on each side for the sea; 17 loads a grid of points (`"grid025.bin"`: the 17 × 17 points X, Y, Z of `trsea025.mt6`, from -2 to 2); 24 sets a color (arguments 2 to 5: 255, 169, 190, 125 for the pond, 0 then red, green and blue for the sea); 1 and 2 set and clear a flag of it, 3 frees it, 5 moves it to the position pointed by argument 2 (3 floats, copied at `0x0C18A500`: in `scene/03/mend` the program puts the sea every frame at the position of the ship `SHIP` (`0x019`, GetPosition) with the height -1.8, and turns it as the ship with 12 (`0x01C`, GetAngle), so the sea moves with the ship that leaves in the ending), 18 *probably* returns the height of the water at a point (called with the positions of the lotus leaves `HAS0` to `HASF` of `scene/01/op00`, which are then placed again); 12 turns the tiles around Y (argument 2, 0x10000 a turn: 0x4000 for the sea of `scene/03/mend`; the tiles are placed after the turn); 21 gives the points of the model their texture coordinates (`0x0C1C9CE0`): the points of the model have none (the word of each point that holds U and V, as two 16-bit values in 1/256 of the texture, is 0), and 21 gives the column and the row k of the grid 16·a·k and 16·b·k (arguments 2 and 3), so the texture repeats a and b times across the tile (2, 2 for the pond, 8, 8 for the sea); 16 adds U and V (arguments 2 and 3, in 1/256 of the texture) to the texture coordinates of every point every frame (`0x0C1CB1E0`, keeping them within 256): 0 and 10 if not given, 0, 0 for the pond, -1, 0 for the sea. Waves (`0x0C1C9800` to `0x0C1CB630`): every frame the heights of the 17 × 17 points are the real part of a 16 × 16 Fourier transform (each row then each column, e^-i, divided by 16; the last row and column repeat the first ones) of a spectrum built from 8 × 8 waves, each with an amplitude and two phases: the wave (j, i) puts amplitude·(cos, sin) of its first phase at (j, i) and of its second at (j, 16 - i), and the conjugates at (16 - j, 16 - i) and (16 - j, i); the middle row and column (8) are not written, so they keep the transform of the frame before. The amplitude of (j, i) is 100·a / √(i² + j²)^(5·b) (0 for (0, 0)): 13 sets a and b (floats in arguments 2 and 3: 0.0196 and 0.494 for the pond, 0.0902 and 0.196 for the sea; 0.3 and 0.276 when created). The phases start at random (from the generator of the game) and advance every frame by their speed, kept within -π and π: 14 sets the speeds of all the waves (floats in arguments 2 and 3: -0.0196 and -0.0431 for the pond; -0.06 and -0.06 when created), 15 loads them from a file instead (folder and name in arguments 2 and 3, `"TRWTBL1.BIN"` for the sea: 64 pairs of floats, the speeds of the two phases of each wave, all 0.11 but one 0.4). Each point then takes a color (`0x0C1CA7F0`): the normal of the triangle of the grid toward its next row and column (the last row toward the row before), dotted with the light, plus an ambient term, clamped to 0 to 1, times the red, green and blue of 24. 11 gives the direction of the light (floats in arguments 2 to 4, the light shines along it: 0.44, -0.78, -0.46 for the pond, -0.51, -0.68, 0.52 for the sea); 22 sets (argument 3 = 1), clears (2) or toggles (3) a type of lighting (argument 2): with neither, the ambient term is the luminance of the ambient color (0.3 R + 0.59 G + 0.11 B); type 1 also gives the points an offset color (added after the texture), red, green and blue times the lit value (before the clamp) to the power 16, at most 1, when that value is 0.37 or more, else black; type 2 also multiplies the color by that luminance and uses 0.3 as ambient term (the second sea `SEA2.PVR` of `scene/03/mend`). Foam: 400 loads its texture and a model (handle, then folder and name of each: `"SIRANAMI.PVR"`, `"TRSEA4.MT6"`), 401 starts it (where Chai falls into the sea in `scene/03/mend`), 402 stops it and 403 frees it. Started, the 17 × 17 points of the tile at the position take an alpha that starts at 5, rises by a speed to a top set by the square of their distance to the position (below 2: 128 by 7, 4: 107 by 6, 8: 50 by 4, 12: 30 by 3, 19: 16 by 2, else 5 by 1), then falls back by 1 to 5 every frame (distance below 2) or every other frame (below 4.36), or at once. The foam is drawn twice over the water, 0.001 and 0.002 above it, with its texture repeated 4 times across the tile, the first layer sliding along U by 2/256 every frame and the second along V by 4/256. Spray at the bow of a ship (`0x0C18CC60` to `0x0C18D600`): 200 starts it (handle, the position pointed by argument 2, folder and name of its texture in arguments 3 and 4: `"shibu.pvr"`), 201 the same with `model/object/shibu.pvr`, 202 and 203 stop it, 210 sets its color (alpha, red, green, blue in arguments 2 to 5: 62, 255, 255, 255 in `scene/03/mend`; 62, 198, 248, 246 when started). It is 6 emitters of particles (table at `0x0C2AB888`) around the stem, at X, Z = (96.2, 109.91), (95.5, 109.91), (98.9, 107.7), (92.6, 107.7), (100.8, 105), (90.5, 105) plus the position and (-96, 0, -89), with a spread of 0.4, 0.3, 0.4, a velocity outwards and backwards (±0.2, 0.06, -0.15 at the stem to ±0.09, 0.03, -0.22 at the sides), a chance of 0.6 per frame that a dead particle is born again, particles of 1.73 × 1.65, 1.49 × 1.02 and 1.1 × 0.86, and 100, 75 and 50 particles. Every frame (`0x0C18C7B4`, while the surface is shown) each emitter takes the height of the waves under it, and the two at the stem widen their particles by 0.05 when that height is 0 or more and narrow them by 0.05 below it (an extra width from 0.6, within -0.6 and 1.3). A particle moves by its velocity, which falls by 0.005 every frame, shrinks by 0.04 and loses 0.01 of alpha (in 0 to 1) every frame, and dies below the scale 0.1 or the alpha 0.05. The particles are drawn in the frame of the surface: on its position, turned by its angle, then moved by the vector pointed by argument 2 of 23 (`0x0C18A7C0`: 0, 0, 26 for the ship that leaves `scene/03/mend`, whose spray is then about 40 m ahead of `SHIP`). Wake behind a ship (the same ship, before its spray): 300 loads its texture (`0x0C18C43C`: handle, folder, name, folder and name of the model of the grid: `siranami.pvr` on `trsea4.mt6`), 310 the alpha of its points (`0x0C18C3B4`: handle, folder, name: `ALPHTBL2.BIN`, 4 layers of 17 x 17 bytes, each row a line across the wake from the front to the back, the last row of a layer the first of the next), 311 the shift of the coordinates of its texture every frame (`0x0C18C3F8`: handle, u, v in 1/256 of the texture; 0 and -2 when the surface is created, 0 and -3 for the ship) and 312 their repeat across the tile (`0x0C18C408`: handle, a, b; 4 and 4, also that of the foam of 400). Once the alpha is loaded, the surface draws the wake after its tiles (`0x0C18C4E8`): on its position 0.01 higher, turned by its angle, moved by the offset of 23, a tile of the grid on the waves, white with the alpha of the first layer, then each next layer one tile further back by the spacing along Z of 10, for the tiles before the first along Z plus one, 4 at most (2 for the ship, whose wake starts narrow under the bow and widens over 128 m). 6 maps create one: the pond of `scene/01/op00` (at y = -0.08), and the sea of the harbor (`scene/03/ma00`, `mfbt`, `mksg`, and `mfsy` of `scene/02` and `03`, at y = -1.8, `TRSEA4.MT6` with `SEA3.PVR`, `SEA2.PVR` or `Z1SEA3.PVR`) |
| `0x164` | OsageValue     | —      | 2 | Sets one of the [values of the chains](MT5#hair-and-cloth-nodes) of all the characters: its number in argument 0 and the float in argument 1 (`0x0C1320AA`). They go back to 0 when a character that uses them is created |
| `0x16A` | TailLamp       | 42     | 3 | The tail lamp of a motorbike: `TailLamp(0, character, on)`. See [Tail lamp of the motorbike](#tail-lamp-of-the-motorbike) |
| `0x16C` | LookAt         | 508    | 4 | As LookAtStart (`0x02C`), but when the character already looks somewhere it only changes the point. See [Where the characters look](#where-the-characters-look) |
| `0x16D` | SoundBank      | 1,372  | 4 | Sound banks in slots: with argument 0 equal to 0, loads the bank of argument 2 (or `"FREE"`, or `"SELECT"`) in the slot of argument 1 |
| `0x170` | BakeLights     | ~343   | 2 | Bakes the lamps of the group of lights in the MAP model of the slot of argument 0 (-1: every slot) if argument 1 is 1, or lights it every frame again if it is 0. See [The night of the exteriors](#the-night-of-the-exteriors) |
| `0x174` | WeatherEnable  | 139    | 1 | Enables (argument 1: 1) or disables (0) the weather module: the levels of the [rain and the snow](#rain-and-snow), their particles and the sky of the weather; the operation in argument 0 is 1 (2 returns the state) |
| `0x175` | SkyWeather     | 483    | 1, 2 | The module of the [sky](#sky) and of the light of the weather of the game (an object of 100 bytes with the ID `WAIR`), the operation in argument 0: 1 starts it (from the date of the game) and 2 stops it, 27 loads the sky of the hour and the weather; 23, 24, 25, 26 and 28 (argument 1: 1 or 0) let the module set or not every frame the fog (bits `0x780` of its flags), the 4 colors of the background (`0x1800`), the light and the ambient color (`0x0C`), the colors of the rain, the snowfall and the ripples (`0x70`) and the light (`0x0F`), and 21 clears the bits of argument 1; 10 to 13 replace its tables of the hours (see the sky) for a clear sky, the clouds, the rain and the snowfall, with a pointer and a number of entries; 3 sets the level of the clouds at once (argument 1, a float), 4 in a number of frames (argument 2), 5 returns it (argument 1: a pointer), and 6 to 8 the same for the fourth curve; 15 (argument 1: 0 or 1) stops or lets the module give its three colors to the [rain and the snow](#rain-and-snow) every frame (14 and 17 return it) |
| `0x176` | Weather        | 346    | 2, 4 to 7 | The weather of the game ([WEATHER](WEATHER)), the operation in argument 0: 12 returns the `events` of the `FCAS` chunk of the current date with argument 1 equal to 0, whether one of their bits 0 to 3 is set with 2 to 5, and whether the day has no event with 1; 11 returns the low byte of the `FCAS` entry of a date (arguments 1 to 3: year, month, day). 1 makes the levels of the [rain and the snow](#rain-and-snow) follow the date of the game (argument 1: 0) or stop following it (1), 2 follows it again in a number of frames (argument 2), 3 returns whether it is not followed, and 13 overrides a level (arguments 1 to 4: kind, back to the date, frames, value). The operations 4 to 10 take a date (arguments 1 to 5: year, month, day, hour, minute): 4 to 7 return the curves of the rain, the snowfall, the clouds and the fourth curve, 8 and 9 the direction and the strength of the wind, and 10 returns 3 if it snows, 2 if it rains, 1 if there are clouds and 0 otherwise |
| `0x178` | WeatherArea    | 76     | 1 | The objects of the particles of the [rain and the snow](#rain-and-snow), the operation in argument 0: 1 and 8 create one around the camera (argument 1: a number, `0x4000` or 8192), 6 one in a fixed box (center x, y, z, then the full sides), 7 deletes the one of argument 1 (returned by 1, 6 and 8), 9 deletes the first object, 10 takes it out of the module and 11 puts it back; 13 (argument 1: 0 or 1) stops or lets the module lower the number of particles when the frames are too long, and 14 stops or lets it change the sky with the weather |
| `0x179` | RainSnow       | 288    | 1 to 11 | The particles of the [rain and the snow](#rain-and-snow), the operation in argument 0: for the rain 2 (a float) and 3 add and remove its layers, 4 sets its level at once, 5 in a number of frames, 6 returns it, 7 sets its color, 9 two floats (*probably* the width and the length of the drops); 11 to 18 the same for the snowfall (16 the color, 18 the size), 20 to 27 for the ripples; 36 and 37 set the velocity and its random part (two vectors) of the rain and the snowfall; 38 and 43 set the two volumes without particles (4 points x, z, then the bottom and the top), 39 and 44 give a table of such volumes for each (pointer, number), 40 and 45 delete it, 41 and 46 enable or disable it (0 or 1), 42 and 47 one of its entries (index, 0 or 1) |
| `0x189` | CameraZoom     | — | 3 | Dolly zoom of the camera of the game, the operation in argument 0. 2 starts it (`0x0C1C8B3C` of `1ST_READ.BIN`, PAL v1.001): during argument 2 / 2 frames the tangent of half the field of view goes in a line from that of the camera to that of half the angle of argument 1 (an integer, `0x10000` = 360°, only its low 16 bits), and every frame, after the camera of the cutscene is placed (`0x0C1C8EC2`), it is moved along its line to the target to where the target is seen as big as at the call. The program runs before the cutscene advances, so the distance and the field of view of the start are those of the frame before. 0 ends it. 1 (`0x0C1C8AD8`), never in the cutscenes, is the opposite: the field of view follows the distance. Only in the cutscene 0 of `arar` (`scene/02` and `scene/03`), from its frame 1824 to the end, with 800 and the float 180 (`0x43340000`) as the angle, whose low 16 bits are 0: the field of view closes towards 0°, but the cutscene ends before, with the camera 2.8 times as far |
| `0x18A` | AmbientControl | 141    | 2 | Plays and controls the [ambient sound](#ambient-sound) of the map, the operation in argument 0 |
| `0x18B` | AmbientSource  | 607    | 8 | Sets a source of the [ambient sound](#ambient-sound) (argument 0, 1 to 16): its position, distances, hours and weather |
| `0x18E` | HideClock      | — | 1 | Hides (argument 0 not 0) or shows (0) the clock of the screen, whose three hands turn with the hour, the minute and the second (`0x0C0AD822` of `1ST_READ.BIN`). The game hides it anyway while a cutscene plays (`0x0C0AD8BC`), so the program of `scene/nn/jomo`, which passes 1, doesn't change its cutscenes (code at `0x0C163FF0`) |
| `0x190` | BlurModel      | —      | 2 | Changes the model of the trail of the character of ID argument 0 to the file named by argument 1 (`0x0C0BCEC2` of `1ST_READ.BIN`, PAL v1.001). Only in `jhd0`, for the clothes of Ryo: `YGB_B.MT5` or `YKA_B.MT5` |
| `0x193` | LoadingScreen  | 387    | 2 | *Probably* the loading screen (its code uses `LOADNUM.GZ`, `LSCN` and the `sprite` folder): argument 0 equal to 1 shows it, 0 and 2 another operation, with a map ID in argument 1 for 2 |
| `0x19D` | ItemModel      | 565    | 2–3 | Creates characters with the models of a list, which no [CHRT](CHRT) script declares (`0x0C0C8CE8`), the operation in argument 0. See [models of the characters](#models-of-the-characters) |
| `0x1A1` | FadeKept       | 6      | 1, 10 | Fade (`0x02E`) with a mode in argument 1, before the two colors (`0x0C16B728`): 0 as Fade; 1 also keeps the second color (at `0x0C226340`), which outlives the change of map; 2 starts from the color kept, if there is one, instead of the first one, and forgets it. With -1, returns whether the fade is going, as Fade. Only used by `scene/01/yd01`, whose flashback ends fading in 50 frames from (150, 68, 50, 0), the color of an old picture that it has all along over the screen, to white with the mode 1, and by `scene/01/jhd0` |
| `0x1A3` | MapModelOpacity | 1 | 2 | The opacity of the MAP model of the slot of argument 0 (see `0x098`, MapModelDisplay): the float of argument 1, limited to 1.0, stored at `0x58` of the 0x60 bytes of the slot. Its only call is in `scene/02/toki`, called frame after frame in the cutscene of `seqdata0.bin`: `map.mt5` (slot 0) fades out from the frame 1800 to 1900, MapModelDisplay hides it at 1900 and shows it at 2520, and it fades in from 2521 to 2580 |
| `0x1AD` | SlotSun        | ~269   | 2 | Whether (argument 1) the MAP model of the slot of argument 0 is lit by the light 0 and the ambient light of the [weather module](#sky), whatever the group of lights. `mksg` calls it for its slots 0 to 8 while it lights the slot 9 with the lamps of another group (*probably* the inside of a warehouse) |
| `0x1B8` | Shot           | 8      | 2 | A continuous sound whose intensity the program changes, one of the [shots](SND#section-5-shots) of a loaded bank (code at `0x0C16BBC4` and `0x0C17B644` of `1ST_READ.BIN`). Argument 0 = 1 takes one of the 16 channels of the shots for the shot of argument 1 (the number of the bank in the high byte, the index of the shot in the low one) and returns the channel, or -1 if none is free; 0 stops and frees the channel of argument 1. It sounds when a [sound command](#sound-commands) `0xA6` gives it an intensity. `scene/01/op00` plays the rain of `o15rain.snd` in its cutscene 24, with the intensity 30, then one more at each frame for some 80 frames while it rains harder, and 0 at the frame 498; `scene/03/ma00` the engine of the forklifts (`0x401` and `0x402`, `e1forkli.snd`, by their speed), and `scene/03/mfsy` the shot 0 at 127 for 70 frames, both outside the cutscenes; `scene/03/fbgg` also calls it |
| `0x1C9` | CharacterSun   | ~36    | 2 | Whether (argument 1) the player (argument 0: 0) or the other characters (1) are lit by a mix of the light 0 and the nearest lamp instead of the lights of the group. See [The night of the exteriors](#the-night-of-the-exteriors) |
| `0x1CA` | DiscTrack      | 3      | 3 | Plays a music track of the disc, as an audio CD (code at `0x0C16BD86` and `0x0C17B39C` of `1ST_READ.BIN`): argument 0 = 1 plays the track of the low byte of argument 1, at the volume of its high 16 bits (0 to 15), argument 2 *probably* the repetitions; 0 stops it. Only used by `scene/03/nbik`, for the song of the motorbike: `(1, 0xF0005, 0)` at the frame 200 of its cutscene 1, and stopped after the last one. The PC version plays the clip `NOZOMIBIKE` instead, whatever the track (see [streamed music](#streamed-music)) |

The function of `ctx[0x2C]` (`0x0C0BB318`) copies the arguments to the thread and calls `0x0C155DB4` with the ID; that of `ctx[0x30]` (`0x0C0BB32E`) calls `0x0C16110C`.

The counts below are those of the 136 programs: the SH-4 code of the 119 maps, with the arguments that it computes in registers taken from the paired calls of the [bytecode](SCN#relation-with-the-scn3-chunk-of-the-map) of their SCN file, and the bytecode of the other 17. Only the calls whose arguments are constants or strings are counted; the values that the programs pass to the game through their own functions are counted apart (see [Values passed through functions](#values-passed-through-functions)).

#### Character IDs

The characters are named by their 4-character ID (`AKIR`, `YAMA`...), passed as a 32-bit constant: `'AKIR'` is `0x52494B41`, the bytes `A`, `K`, `I`, `R` in memory. 152 of the 461 functions of the game look up a character by such an ID: their code calls the function at `0x0C15413E`, which returns the character of an ID (or 0), directly or through another function. Those functions receive 49,180 IDs (letters, digits and `_`) as constants. Every one is in the files of its map, the `mapinfo.bin` or a PKF of its folder (the [CHRT](CHRT) scripts of the [CHRD](#chrd--characters) chunk and of the packages): 4,171 different IDs per map.

In the game, the character of an ID is a structure with its position at 0x08 (3 floats), its angles at 0x14 (3 values, masked with `0xFFFF` by GetAngle) and flags at 0x5C (bit `0x04`: awake), set from the `Position`, `Angle` and `Flags` of its CHRT script; the functions of the game read and write them (SetPosition, GetAngle...). Its modules are found by an ID, e.g. `MOTM`, the motion module used by PlayMotion.

Among them, `0x0A8` (CharacterActive) wakes 1,025 times and puts to sleep 1,445 times a character given by a constant, e.g. `scene/01/d000` wakes 22 different characters and puts 30 to sleep.

#### Table of cutscenes

The game has a table of 70 cutscenes of 0x14 bytes (at `0x0C224178`), used by `0x050` (Cutscene), which plays the cutscene of a slot, and `0x13E` (SequenceData), which loads one in a slot. The [TRCK](#scex--cutscenes) chunk `n` of the `SCEX` chunk of the map is the cutscene of the slot `n`: `scene/01/op00` plays the slots 0 to 46 of its 47 chunks, and the `jomo` programs load cutscenes in the slots 50 to 55 and 60 to 63, after their 49 chunks.

The programs play a constant slot 333 times: 176 times a `TRCK` chunk of the map, 94 times a slot loaded by the same program with constant arguments. Most of the others are slots loaded by their number in a package (e.g. in `jd00`, `jhd0`, `ju00`).

They load 204 cutscenes by the name of their file, with constant arguments, in 26 maps. The file is an [AUTH](AUTH) file of a package of the folder of the map: `"seqdata1.bin"` of `"D0W0"` is the file `SEQDATA1` of type `AUTH` of `d0w0.pks` (184 of them are found). When argument 3 is a folder (`"SCENE/01/DNOZ"`), the file is in that folder with its name (`scene/01/dnoz/seqdata2.bin`, which starts with its `TRCK` chunk header). E.g. `scene/01/d000` loads `seqdata1.bin` to `seqdataC.bin` of `D0W0` in the slots 4 to 15 (`SEQDATA1`, in the slot 4, has the characters `AKIR`, `YAMA` and `COP_`: 3320 frames, 92 commands), and plays them through a function that adds 4 to the number given. It is never called with the number 10: `seqdataB.bin`, loaded in the slot 14, is never played. The 20 that aren't found are packages of other discs (`KKYA` to `KKYF` of `jomo` aren't in every scene folder) and files missing from `scene/02/ms08`.

Another 124 are loaded by their number in a package, in 20 programs, with the name of the package in argument 2 and an empty argument 3: the game takes the `AUTH` file of the package whose number, in the order of its directory and counting only the `AUTH` files, is the slot. E.g. `scene/01/d000` loads `"DRAUTH"` in the slots 0 and 1, which are `SEQDATA1` and `SEQDATA2` of `drauth.pks` (its first two files are of type `MOTN`), and `scene/02/d000` loads `"CTERMO1"` in the slots 0 to 2 (`SEQDATA1` to `SEQDATA3` of `ctermo1.pks`).

#### Flags of the game

`0x051` (GameFlags) reads and writes the flags of the game: 1024 flags, the bits of 128 bytes at `0x0C225AE8` in `1ST_READ.BIN` (operations 11 and 12), and 32 byte values just after them, at `0x0C225B68` (operations 15 and 16); 64 other flags are just before (`0x0C225AE0`, operations 13 and 14). The bytecode of the SCN files reads a flag of constant number 4,346 times and sets one 1,951 times (flags 5 to 1023), and reads and sets the bytes 3 to 31 (104 and 150 times). E.g. a function of the vending machines of `scene/01/d000` prints `"vendmachine exit is EV_STOP\n"` when the flag 800 is 1, and clears it.

With the values passed through functions of the programs (see below), the 136 programs read a flag 4,529 times and set one 1,951 times (1,665 times to 1, 286 to 0), and read a byte 123 times and set one 150 times. The programs of 121 maps use 405 different flags: 344 are read and 398 set, 354 are used by more than one map, and 121 are read by a map that doesn't set them but set by another one. Some are read by almost every map: the flags 390, 395, 525, 530, 970, 1014, 1015 and 1019 are read by the programs of 101 maps.

#### Values passed through functions

Many calls to the game take their arguments from the parameters of the function of the program that makes them: in the [bytecode](SCN#push-0x400x7f), the parameters are pushed with the push operations 12 to 15 (relative to `fp`), the first one at `fp + 8` and the next ones every 4 bytes. The values are then given by the calls of the program to that function, or to the functions that call it with their own parameters. E.g. `scene/01/dcbn` loads its packages with a function `f(folder, name)` that calls another one with the same parameters, which starts the loading with `0x13C` (`0, 0, folder, name`); it calls `f` with `"/scene/01/DCBN/"` and `"DCB0"` to `"DCB4"`, the [packages that share their character IDs](#characters-of-the-other-packages).

Following the calls up to 6 functions back, the 136 programs give in this way 173 more packages (171 found in their folder), 431 more cutscenes played, 420 more characters woken and 191 put to sleep, 1,975 more cameras shown (all of them in the `ECAM` chunk of the map; 800 more relative cameras with a character) and 42 more sound banks. With them: 374 packages loaded (350 found), 764 cutscenes played (672 of them a `TRCK` chunk of the map or a slot loaded by the same program), 1,445 characters woken and 1,636 put to sleep, 4,986 cameras shown (4,982 in the `ECAM` chunk).

Other arguments are computed at run time, from the variables of the program, its local variables or tables of its data (e.g. a loop over a table of character IDs). Running the [bytecode](SCN#bytecode) of the 136 SCN files from their entry point and the threads they start with `0x002` (StartThread), with the functions of the game returning unknown values and both ways of the branches on them, gives the values of 704,420 arguments that are constants in the code (all of them equal) and some computed ones: 122 more characters woken and 177 put to sleep, 46 more cameras (all of them in the `ECAM` chunk of the map), 131 byte values of the game set and 6 sound banks. Every character ID found in this way is in the files of its map.

#### Packages loaded

The programs start loading a package with constant arguments 201 times (`0x13C` with `0, 0, folder, name`). The folder is a scene folder with the case of the program (`"scene/01/JOMO"`, `"/scene/01/D000/"`), and 179 of the packages are PKF or PKS files of it. The others are packages of other discs (e.g. `NINJIN` and `HOUMON` of `jomo`), `DUMY` of `/scene/01/D000/pack/` and `ALLMAP` of `scene/03/m3fb`. Many programs load their packages through functions of their own (see below) or with names computed at run time.

Some packages hold a character that the program chooses at run time: a function of the program loads the package named by one of its parameters until the character named by another one exists (`0x13C` with `0, 0, folder, name`, then `0x166` with 1 and the character, every frame), and the program calls it with two variables, the character and the name. E.g. the vending machines of `scene/01/d000` load the can `CAN1` from the package of the drink chosen (see [code run with the cutscenes](#before-the-cutscene)).

#### Sound commands

`0x06C` (SoundCommand) sends a command to the sound driver: a 32-bit word whose low byte is the operation, with a slot of the [sound banks](#sndd--sound-banks) (argument 1) and a value (argument 2, 0 to 127). The game turns them into the words of the driver, which only take the commands with bit 7 of the low byte set:

| Operation | Example | Description |
|-----------|---------|-------------|
| `xxA8`    | `0x3FA8`, `0x414A8` | Plays a music sequence of the loaded banks: the low 16 bits are the ID of its group in the [SND](SND#group-reference-4-bytes) bank, the high 16 bits its index in the group. The slot and the value are 0 |
| `xxA9`, `xxAB` | `0x1D04A9`, `0x805AB` | Plays an effect sequence, in the same way (the sound IDs of the [AUTH](AUTH#sound-bank) files) |
| `0x4A0`   | `0x4A0` (2, 110) | Volume of the bank of the slot, 0 to 127. A debug function of the programs changes it with the pad and shows `Volume = %3d` |
| `0xAA0`   | `0xAA0` (2, 30) | Fades out the bank of the slot in the number of frames of the value: the programs give it with the fades of the screen of the same length (`0x02E` with 60 and `0xAA0` with 60) |
| `0x9A0`   | `0x9A0` (1, 40) | Fades in the next music of the slot, with the same table of rates as `0xAA0`: given before the command that plays it (and in the [SNDD](#sndd--sound-banks) chunk) |
| Other `xxA0` | `0x11A0` (4, ±10) | Unknown settings of the slot (bits 8 to 15): the game takes 1 to 7, 9, 0x0A, 0x10, 0x11, 0x1B, 0x28, 0x29 and 0x30, with the value in bits 16 to 22 (none for 2 and 3, the value plus 64 for 5 to 7 and 0x11, 0 to 15 for 0x1B, the value minus 1 for 0x28 to 0x30) and the slot in bits 24 to 27 |
| `0x00A0` with a value | `0x1200A0` (2, 0) | Unknown: the word is sent as it is, with the slot in bits 24 to 27. A program sends `0x1200A0` every 3 frames in a loop |
| `0xA6`    | `0xA6` (channel, 30) | Intensity of a [shot](SND#section-5-shots), 0 to 127, in the channel given by `0x1B8`; 0 stops it. The game itself sends `0xA5` (the shot of a channel), `0x10A5` and `0x20A5` |
| `xxA3`    | | *Probably* the volume of the tracks of the disc, 0 to 15: sent by `0x1CA` |
| `xxB0`, other `xxA5` to `xxA7` | | Other commands, not given by the programs |

Most music banks (113 of the 191 names of SND files with music sequences: `bgm*.snd`, `fre*.snd`, `tsm*.snd`, `rim*.snd`, `ykm*.snd`) have their music, usually a single sequence, in the group `0x3FA8`: `0x3FA8` plays the music of the bank loaded in the slot 2, which the programs load before (e.g. `bgm127.snd` in `scene/01/betd`, loaded with the voices of its cutscene, `bgm117.snd` in `scene/03/mfsy`). The ambient sounds `amb023.snd`, `amb024.snd`, `amb027.snd`, `amb028.snd`, `amb042.snd`, `amb043.snd` and `amb049.snd` share the group `0x5EA8`. The other music banks have their own group (`0x4AA8` `bgm068.snd`, `0x25A8` `bgm013.snd`, `0x15A8` `bgm001.snd`, `0x64A8` `bgm067.snd`...). The slots of the banks are usually 0 for `system1.snd`, 1 and 3 for the ambient sounds, 2 for the music (`SELECT`, the music chosen by the game, or a `bgm*.snd` bank), 4 for the effects of the scene (`f1dobuit.snd`, `a1_busno.snd`...) and 5 for `battle_1.snd`.

#### Ambient sound

The sounds of the surroundings (birds, dogs, traffic, the rain...) are a music sequence that never stops, `0x5DA8` of `amb021.snd`, loaded in the slot 1. Its parts are in the channels 0 to 13 with the volume 0 in the bank: each channel is a sound that comes from a place of the map, its source, and the game sets its volume and its pan every frame. The programs set the sources with `0x18B` and then play the sequence with `0x18A` (`0`, `0x5DA8`), not with `0x06C`. There are 607 calls to `0x18B` in 35 maps and 141 to `0x18A` in 57. A map can have several sets of sources: the function at `0x1000` of `scene/03/dxms` chooses one of four by the date and the hour.

`0x18B` (AmbientSource, code at `0x0C16BB56` and `0x0C17C426` of `1ST_READ.BIN` PAL) fills an entry of a table of 16 (0x2C bytes each, pointer at `0x0C226734`, tag `AMB1`):

| Argument | Type     | Name     | Description |
|----------|----------|----------|-------------|
| 0        | uint32   | source   | 1 to 16: the channel of the sequence plus 1 |
| 1        | uint32   | centered | 1 = without pan (if the volume is 1.0) |
| 2        | pointer  | position | 3 floats: the place of the sound. Only x and z are used |
| 3        | float    | near     | The sound has its full volume up to this distance (1.5 to 100) |
| 4        | float    | range    | From there the volume goes down, to 0 at near + range (3 to 170) |
| 5        | float    | volume   | 1.0, 0.9, 0.8 or 0.7. It doesn't change the volume: below 1.0 the sound is filtered (MIDI controller 2) when its source is behind the camera |
| 6        | uint32   | weather  | 0 = any weather (447 calls), 1 = quieter with the clouds (none), 2 = quieter with the clouds and the rain (107), 3 = the rain itself (53, always the source 15) |
| 7        | pointer  | hours    | 34 floats, 0.0 to 1.0: a factor of the volume for each half hour from 7:00 to 23:30 |

`0x18A` (AmbientControl, code at `0x0C16BAC8`) takes the operation in argument 0:

| Operation | Calls | Description |
|-----------|-------|-------------|
| 0         | 82    | Plays the sequence of argument 1 (always `0x5DA8`), after a fade in of 25 (`0x9A0`) in the slot 1; the 16 channels start at the volume 0 and follow their sources from the next frame |
| 1         | 28    | Plays the sequence of argument 1 (always `0x5EA8`, the group of `amb023.snd`, `amb024.snd`...) after a fade in of 50: *probably* the noise of the people in a place, as the volume of the channels 1 to 3 of the slot 3 depends on the number of characters near (`0x0C17C500`) |
| 2         | 26    | Stops the source of argument 1, or all of them over 16 (17 in 21 calls) |
| 3         | 5     | Sounds the source of argument 1 again, if it was set |

The volume of a source (0 to 127) is calculated every frame at `0x0C17BFF8`:

- The distance is taken on the ground (x and z) from the camera, or from Ryo while the player controls him: 127 up to *near*, then linear down to 0 at *near* + *range*.
- It is multiplied by the factor of the hour, interpolated between its half hour and the next one. The hours before 7:00 use the last factor.
- With the weather 1, it loses the level of the clouds (`v -= v * clouds`). With 2, `v -= v * 0.45 * k`, where `k` is 1 plus the [level of the rain or the snow](#levels) if it is over 0.01, or else the level of the clouds. With 3, `v = v * rain + 32`, up to 127.
- A volume under 50 is silent.

The pan is the angle between the direction of the camera and the source, 64 for 90°, limited to 40 to each side; a source behind the camera sounds at the same side as in front of it (`0x0C17BF40`).

#### Streamed music

Some music is not in the [SND](SND) banks but streamed from the disc: the clips of the music [AFS](AFS) files of the stream folder of each scene (`scene/0N/stream/pc/eng/bgm0N.afs`, mono [xWMA](XWM) clips on PC, named in the [IDX](IDX)). The game opens the archives of the stream folder of the scene (`BGM01` to `BGM03`, names at `0x0C26C880` of `1ST_READ.BIN`), and `0x15C` (StreamMusic, handler `0x0C16BC14`) looks for the name of argument 0 among their entries (`0x0C0B4370`, the name in capitals, 20 open archives) and plays it in one of 2 stream players; the result is a handle of the player. 25 calls in 17 programs (`d000`, `jd00`, `jhd0`, `jomo` and `mkyu` of several discs, `op00`, `ma00`, `mend`).

The prologue, `scene/01/op00`, plays its music this way, not with the [sound commands](#sound-commands): `OPEN1` (1:22, quiet at its start) right before its first cutscene (cutscenes 0 to 3, about 1:50) and `OPEN2` (4:09) before the cutscene 4 (cutscenes 4, 18, 19, 5 to 17, 20, 21 and 24). Its first sound commands that play music come after them (`bgm049.snd` before the cutscene 26).

The song of `scene/03/nbik` was an audio track of the disc on the Dreamcast, played with `0x1CA` (DiscTrack). On PC it is the clip `NOZOMIBIKE` of `bgm03.afs` (2:04), which the same function plays. It starts at the frame 200 of the cutscene 1 and lasts until the cutscene 22: from there to its end there are about 1:58.

#### Date, weather and variants of the map

The programs show their map as it is at the date and the hour of the game. They read them with `0x059` (GetDate), called by 117 of the 136 programs, and the events of the day with the operation 12 of `0x176` (Weather): the bits of the `FCAS` chunk of [WEATHER](WEATHER), snow on the ground (bit 1, argument 3), Christmas (bit 2, argument 4) and New Year (bit 3, argument 5), or all of them (argument 0). The bytecode of 23 programs of 12 maps asks for them 69 times (`d000`, `dnoz`, `dxms`, `jd00`, `jhd0`, `ju00`, `m3fb`, `ma00`, `mend`, `mfsy`, `mksg`, `ydma`): 34 times for the snow, 4 for Christmas, 10 for New Year, 16 for the bit 0, which no day sets (`mfsy`, `mksg`, `m3fb`, `ma00`), and 5 with argument 0 (`jhd0`, which tests the bit 1 of the result, or compares it with 2).

With them, they choose:

- **Packages of variants of the map**, loaded with `0x13C`. Their [MT5](MT5) models are MAP models that continue the numbers of those of the base package `mpk00`, but they take the first free slots (see [slots of the MAP models](#slots-of-the-map-models)): without snow, `MAP10` of `mapn` takes the slot 9 of `jd00` and `ju00`. `jd00` (Sakuragaoka) loads `MAPY` with snow on the ground and `MAPN` otherwise, and also `MAPS` on New Year: `mpk00` has `MAP.MT5` to `MAP07.MT5`, `mapn` `MAP08` and `MAP10`, `mapy` `MAP09`, `MAP11` and `MAP12` (the same places with snow) and `maps` `MAP13`. `ju00` (Yamanose) does the same with `MAPZ` instead of `MAPY`. `jhd0` (the Hazuki residence) loads `MPSN` with snow on the ground and `MPSU` otherwise. `d000` (Dobuita) loads `MAP1` with snow and `MAP0` otherwise, then `MAP3` on New Year or `MAP2` at Christmas (`map0.pks` has `MAP23.MT5`, `map2.pks` `MAP25.MT5`).
- **MAP models**, shown and hidden with `0x098` (MapModelDisplay), 1,206 times in the SH-4 code. `dnoz` shows the slots 9, 11 and 12 instead of 8 and 10 with snow on the ground, `ydma` the slots 3, 5, 6 and 10 instead of 2, 4 and 9, and `dxms` shows the slot 14, or 15 with snow on the ground, and also 16 at Christmas and 17 on New Year. `d000` also follows the hour, with a function `f(h1, m1, h2, m2)` that tests whether the hour is between two times (the hours below 6 count as 24 to 29): it shows the slot 17 instead of 20 and 8 instead of 11 from 8:30 to 18:30, 10 instead of 12 from 10:00 to 21:00, 21 and 22 instead of 18 and 19 from 19:00 to 23:00 and 23:30, hides 13 and 14 from 8:30 to 17:00 and 19:00, and shows the slots 2 and 6 by day and 3 and 7 from 19:00 to 6:59. `betd` (the Hazuki residence for the bad ending) hides the slots 4 to 10 when it starts, among them `map04.mt5`, the ground of `map03.mt5` with snow, and the slots 0 to 3 at the end of its cutscene.
- **Cutscenes** played only at some hours, e.g. those of the package `NIGHT` of `mksg` (scenes 02 and 03) and of `mfsy`, and `YORU` of `d000`, only from 19:00 on.
- Other variants by the date itself: `dcbn` loads one of its packages `DCB0` to `DCB4` each week, `((days since 30 November) + 1) / 7 % 5` (from the month and the day of GetDate), and `mkyu` one of `MKY0` to `MKY4` (the same ones at the dates below, *probably* in the same way).

37 of the 136 programs also change the hour with `0x058` (SetDate), usually from the 7 bytes of an earlier GetDate with a new hour and minute: a fixed one (23:30 in `dnoz` and `jd00`, 17:00 in `mfsy` of scene 03 before the cutscenes of `GBTM`, 22:00 before those of `NIGHT2`), or one added to the hour of the game (20 minutes later in `mfsy`). Often between `0x175` operations 2 and 1, which stop the sky and the light of the hour and start them again at the new one. An hour set before `0x030` (MapChange) is the one at which the next map starts: `mfsy` of scene 03 sets 22:00 before it goes to `mfbt`, whose cutscenes are all at night.

Running the [bytecode](SCN#bytecode) of the 136 SCN files with the date known (GetDate and the operation 12 of Weather giving it, at 4 dates from 3 December 1986 to 1 January 1987 at 12:00, and at 23:00), the loads of the packages finishing at once, the point of arrival known when the map has only one in its scene (see below), and the display of each slot taken when the threads of the program first yield (their first frame), or else, for a slot that no thread sets then, after it while the screen stays covered: 29 programs show or hide MAP models when they start, and 28 change their models or their packages with the date or the hour.

Many programs cover the screen at once with an opaque color (`0x02E` Fade with 0 frames and alpha 255: the first color stays), wait a frame or the loads of their packages, set up the map, and only then fade the screen in: what they show or hide while the screen is covered is the state of the map at the start, though it comes after the first frame. In `scene/02/ms08` (Warehouse No. 8), the program hides `MAP.MT5` and `MAP01.MT5` a frame after it covers the screen, leaving `MAP02.MT5` to `MAP04.MT5`, which are modelled in the same place; in `scene/02/mksg` and `scene/03/mksg`, it chooses `MAP02`, `MAP04` or `MAP05` by the snow and `MAP03` or `MAP07` by the hour. The events that a thread plays only on some of its ways (e.g. the one of `scene/01/jd00` that hides `MAP02`, `MAP04` and `MAP06`) don't set the start of the map.

#### Points of arrival

When Ryo goes to another map, `0x030` (MapChange) gives the ID of the map and a point of arrival, which the program of that map reads with `0x026` (ArrivalPoint) and compares with constants to choose where Ryo appears, what it loads and which cutscene it plays first. Over the 136 SCN files, the constant arguments of the calls (also those passed through the parameters of a function, and the values known by running the bytecode) give 270 points of arrival, per map and scene:

- Most maps have only the point 0 in a scene: the shops and houses of Dobuita (`DAZA`, `DBHB`... from `D000`), `BETD`, `DNOZ`, `JABE`, `JBIK`, `MS08`, `MSBS`, `YDB1`; others only another one, e.g. 1 for `MA00`, 90 for `MS8A`, 99 for `TERY`.
- `D000` (Dobuita) has a point per door of a shop: 1 to 26 (no 16), 0 from `MFSY`.
- `JOMO` (Hazuki residence) has 0, 1, 3, 4, 5, 17, 19 and 31; `MFSY` 1, 4, 5, 19, 33 and 41; `JHD0` 0, 1, 2, 5 and 6; `JD00` 0 to 3 and 40; `MKSG` 0 (from `MFSY`) and 8 (from `MS08`).
- The programs also test points that no call gives in their scene: the program of `MS08` has a way for the point 90 that waits for the pad to choose a cutscene, and only `scene/03/mfsy` goes to `MS08` with 90.

#### Models of the characters

The [CHRT](CHRT) scripts give a character its first model, and the program changes it with `0x08F` (CharacterImage):

- **By the date**: in `dxms`, the man with the orange jacket `ETC1` (`SCA_L`) takes the image `ETCS` (`SNT_L`, Santa Claus) when the events of the day, read with `0x176`, have Christmas (15 to 25 December).
- **The clothes of Ryo** (`AKIR`): `YKB_M` with shoes, `YKC_M` without them in the house (`jomo`, `jhd0`), `YKD_M` in a T-shirt in bed (the cutscene 16 of `jomo`), `YKE_M` and `YKF_M` in `jhd0`, `YKG_M` on the motorbike (`tery`, `jd00`). The face follows the body (see [FTBL](FTBL#notes)).
- **During a cutscene**: the hawk `HAWK` of the cutscene 1 of `op02` has the image `KAKU`, with the feathers of its open wings, from the frame 152 to 281, and Ryo changes between `YKB_M` and `YKC_M` in several cutscenes of `jomo`.
- **The furniture** of the house: the lamps of `jomo` (`LGWS201G`, `LGWS261G`...), the flowers `HANA` and the radio cassette `rrad`.

Some objects are in no script: the program creates them. With `0x008` (CreateCharacter), argument 1 is the name of an image, a `DefImage` of the scripts loaded, and argument 2 the ID, e.g. in `scene/03/mfsy` the box where Goro sits, `HAKO`, with the image `GORO_HAKO` (`B49M2B1G`, of `mpk00.pkf`), and in `scene/03/mend` the steel beam `TETU`, with the image `TEKKOTU` (`TEKS500G`, of `models.pkf`). With `0x19D` (ItemModel), the operation is in argument 0:

| Operation | Calls | Description |
|-----------|-------|-------------|
| 0         | 360   | Sets the list of models: argument 1 points to the names of [MT5](MT5) files, one after another, each ended by a zero, up to an empty one. Only its address is kept, until the next call |
| 1         | 109   | Creates the character of ID argument 1 with the model of index argument 2 in the list. Nothing if there is no list or the character already exists |
| 5         | 30    | The same, and the light 31 lights the character (its component `REFB`, as `0x16B` with 1) |
| 2         | 50    | Removes the character of ID argument 1 |
| 3         | 8     | *Probably* throws the character of ID argument 1 to the point (3 floats) of argument 2 |
| 4         | 8     | Stops the movement of the operation 3 |

The first character of a name is the folder of the file (`0x0C0C90C0`): `$` that of the map (`scene/NN/<map>`), `#` `scene/NN/model/item`, `@` `scene/NN/model/chara`, `%` `model/item`, and none of them `model/chara`. The lists of the 24 SCN files with calls have 201 different names with `%`, 11 with `$` and one without folder. The PAL version loads `GAPRCASG.MT5` instead of `GACRCASG` and `GACGSHPG.MT5` instead of `GACGSHEG`. E.g. in the cutscene 18 of `jomo`, where Ine-san gives Ryo the letter to his father, the list is `$TTMS246G.MT5`, `$MALS501G.MT5`: `TTMI` takes the first one and `MAIL`, the envelope, the second one.

#### Slots of the MAP models

The game keeps the MAP models of a map in a table of 32 slots of 0x60 bytes (`0x0C21E328`): at 0 whether the slot is shown (`0x098`, MapModelDisplay), at 0xC its model, at 0x1C a translation (3 floats) and at 0x28 an angle around Y (`0x10000` for a turn) given by `0x0AE` (MapModelPosition), at 0x58 its opacity (`0x1A3`, MapModelOpacity). The model is drawn turned by the angle, then translated (`0x0C12F1E2`): the program of `scene/02/ydb1` (the basement of the Hazuki residence) moves `MAP01.MT5` by (7.88, 1.21, 1.45) when it starts, which is modelled overlapping `MAP.MT5`. When the map starts, its loader (`0x0C130B40`) empties every slot and shows it (`0x0C130704`: shown, opacity 1, no translation nor angle), then loads the models of the map:

- With the chunk `MAPE`, the models of its list: `MAP.MT5` for 0, `MAPnn.MT5` for `nn`, in the slots 0, 1, 2... (no file has it).
- Else with the chunk `MAPT`, the packages `MPK00` to `MPKnn` (`MAPR` of them, at least one).
- Else with `MAPR` at 0 or more (0 without the chunk, at most 31), `MAP.MT5` in the slot 0 and `MAP01.MT5` to `MAPnn.MT5` in the slots 1 to `nn` (`nn` = `MAPR`); with `MAPR` at -1, none.

Then the slots of the [chunk `MAPD`](#list-chunks) are hidden (`0x0C130FC4`, called by `0x0C0F258A` after the loader).

The models of a package are its files of types `MAPM` and `MAPD` (the extension in the [IPAC](IPAC) dictionary, an [MT5](MT5) model): when the package is loaded (`0x13C`, Package, or by the loader), each one takes the first free slot (`0x0C130888`), in the order of the dictionary, whatever its name (`0x0C13895E`), a `MAPM` model keeping the display of the slot and a `MAPD` model hiding it. The 18 `MAPD` models are in the packages `souko02`, `souko03`, `souko04`, `souko12`, `souko13`, `souko14`, `souko18`, `alpha` and `shokudo` of the two `mfsy` (`MAPSO02`... `MAPALP`, `MAPSHOK`), one each; when the package is freed (`0x13C` operation 6), its slots are emptied and shown again (`0x0C1387EC`, `0x0C1308FE`). The slot is the number of the name of the model (`MAP.MT5` 0, `MAPnn.MT5` `nn`) only when the packages fill the slots in that order. Running the [bytecode](SCN#bytecode) of the 136 SCN files from the start of their map, with the `MAPM` files of the packages of their folder (and of the packages of other folders that they load by name), 534 of the 633 models are loaded, and 62 take a slot other than the number of their name:

| Map | Packages | Slots |
|-----|----------|-------|
| `scene/01/op00` | The pairs of entries of `op99.afs` (see [the map of scene/01/op00](#the-map-of-scene01op00)) | `JIMENHAL`, `NAIB`, `NIWAKAL` and `OMADO` (entries 26 and 27) 0 to 3, `JYUU` (30 and 31) 4; after the first cutscenes, `OOSAKI` (28 and 29) 4 and `OMO` (24 and 25) 5, the others freed. The program hides and shows them by these slots, e.g. `OMADO` (the wall at the door of the dojo) hidden in the cutscene 4 |
| `scene/03/ma00` | `ALLMAP` | `MAP_00` to `MAP_20` (16 models) 0 to 15 |
| `scene/03/m3fb` | `ALLMAP` of `scene/03/MA00` (by name, with its folder), then `PK_BOX` and `M3FB` | `MAP_SOKO` 16 |
| `scene/03/mend` | `ENDMAP` | `MAP01` to `MAP12` (8 models) 0 to 7 |
| `scene/0N/mksg` | `MPK00` (`MAP` to `MAP08`), then `SOKO_01`... | `MAP` of `SOKO_01` 9 |
| `jd00`, `ju00` (3 discs) | `MPK00` (`MAP` to `MAP07`), then `MAPN` or `MAPY` (`MAPZ`), then `MAPS` | Without snow, `MAP08` and `MAP10` of `MAPN` 8 and 9 |
| `scene/01/dhqb` | `MPK00`: `MAP` and `MAP02` | 0 and 1 |

#### Sky

The sky of a map is drawn behind it: a panorama of an [SPR](SPR#scroll-files-skies) file `SCROLLnn.SPR` of the folder `sprite`, which turns with the camera. It comes from:

- The `SCRL` chunk (see [single values](#single-value-chunks)), when the map starts: the number `nn`, or -1 for none. 5 files give one: `SCROLL00` in the three `betd` (the bad ending), `SCROLL01` in `scene/01/0000` and `SCROLL23` in `scene/01/yd01`.
- The program, with `0x0B4` (ScrollSprite): 13 other programs load their sky this way, such as `jd00`, `jhd0`, `op02` and `nbik`, some of them several, with the fades of its operation 3 (e.g. `SCROLL27` at night in `op02`). `jomo` loads `SCROLL00` by day, `SCROLL19` in the evening and `SCROLL25` at night for some of its cutscenes.
- The `SCLM` chunk (see [list chunks](#list-chunks)), which loads skies in the 3 slots of the code of the sky when the map starts (`0x0C09B406`, called after the code of the sky reads `SCRL`), for the program to show them with the operations 2 and 3 of `0x0B4`: `scene/01/op00` (the prologue) loads `SCROLL07` (grey storm clouds) in the slot 0 and `SCROLL28` in the slot 1, and shows the slot 0 with `0x0B4` (2, 0, 0) before its first cutscene; `scene/03/msbs` loads `SCROLL99` (not in the files) in the slot 0.
- The packages of the map: an [IPAC](IPAC) entry of type `SCR0` or `SCR1` (an [SPR](SPR#scroll-files-skies) scroll file) is loaded in the slot 0 or 1 when its package is loaded (`0x0C09BAB0`, called by the loader of the packages `0x0C138374`), replacing what the slot held; an entry of type `SCRL` becomes the sky shown (`0x0C09B9FE`). `scene/01/op02` (the hawk of the opening) has `SCROLL67` (sunset) as `SCR0` in `shdr` and `SCROLL53` as `SCR1` in `shd2`, and its program shows the slot 0 with `0x0B4` (2, 0, 0), then crossfades to the slot 1 in 560 frames with `0x0B4` (3, 0, 1, 560).
- The weather module of the game (`0x175`, SkyWeather): it chooses the sky when a program starts it with its operation 1 (`0x0C1BCA18`), since the flag that lets it choose is set at the start of every map (`0x0C1BC3D8`) and never cleared, and again with its operation 27. 111 programs do one or the other, those of Dobuita (`d000`) and its shops, Sakuragaoka (`dnoz`), Yamanose (`ju00`), the Hazuki residence (`jhd0`) and others; 10 of them use the operation 27, those of `d000` (3 discs), `dnoz` (discs 1 and 2), `jomo` (the Hazuki house, 3 discs), `mend` and `msbs` (disc 3). The module takes the intensities of the clouds, the rain and the snowfall of [WEATHER](WEATHER) at the date and the hour of the game, and chooses (code at `0x0C1BE78E`, names at `0x0C2AFE80`):

| Condition | Sky | Picture |
|-----------|-----|---------|
| Rain or snowfall of 0.1 or more | `SCROLL64` | Dark grey clouds |
| Otherwise, clouds above 0.25 | `SCROLL65` | Overcast sky |
| Otherwise, from 5:30 to 7:29 | `SCROLL60` | Dawn: pink near the horizon, blue above |
| From 7:30 to 16:29 | `SCROLL61` | Day: blue with white clouds |
| From 16:30 to 17:59 | `SCROLL66` | Sunset: orange with red clouds |
| From 18:00 to 5:29 | `SCROLL63` | Night |

`SCROLL62` (an evening sky) is in the files but never chosen.

The code of the sky (state at `0x0C1F8D90`) draws the sky only while it has one shown and its flag at 0x18 is set (set when the map starts; `0x073` sets it from its argument). It clears the screen with the first pixel of the sky shown, or with the color of the operation 2 of `0x06F` when its flag is set (the operation 4). The operation 3 of `0x0B4` keeps the sky shown and the one of the slot as two layers: the first one starts opaque and the second one transparent, and every frame, before drawing them (`0x0C09B6FA`), their alphas go down and up by 255 / frames and the count of frames goes down; when it goes below 0 (frames + 1 frames after the call), the sky of the slot is the one shown (`0x0C09B5F8`), and its slot is emptied if argument 1 is 1. Meanwhile, the screen is cleared with the first pixels of both, weighted by their alphas (`0x0C09B75C`), and the operations 0 and 2 end the crossfade first. The colors of the background are not set when the map starts: they are those of the last map until the program sets them (`0x06F`, `0x128`) or the weather module does. The module runs every frame: when the program lets it (`0x175` operations 23 to 28), it sets the fog, the colors of the background and the light of the map from four tables of the hours in `1ST_READ.BIN` (`0x0C2AFE60`: 4 pointers and numbers of entries), one for a clear sky (12 entries), the clouds (10), the rain (9) and the snowfall (9). Each entry has 100 bytes:

| Offset | Size | Type      | Description |
|-------:|-----:|-----------|-------------|
| 0x00   | 4    | uint32    | Time of the day, in seconds (0 for 0:00, `0x2A30` for 3:00...: the entries of the clear sky are at 0, 3, 6, 7, 8, 12, 16, 17, 18, 19, 21 and 23 hours) |
| 0x04   | 12   | float[3]  | A direction: always (0, -0.71, -0.71) |
| 0x10   | 16   | float[4]  | The color of the light: 1, then red, green and blue (e.g. 0.86, 0.85, 0.9 at 0:00) |
| 0x20   | 4    | float     | *Probably* the ambient light (0.3 to 0.4) |
| 0x24   | 4    | float     | Unknown: 0.35 to 1 |
| 0x28   | 12   | uint32[3] | The ARGB colors of the [rain, the snowfall and the ripples](#rain-and-snow), mixed with signed bytes: the rain is always `0x15B7B9BB` and the ripples `0xA0FFFFFF`; the snowfall is `0xA8ACA7B0` at noon, `0xA89B97A0` in the morning and the evening, and darker at night (`0x908B8C8D` from 19:00 with clouds, rain or snowfall, `0xA86B6770` at 0:00 with a clear sky) |
| 0x34   | 24   | —         | The fog: the distance where it starts (10 to 15), the distance where it is complete (600 or 800) and its density (0.5 to 1) as floats, its color (e.g. `0x000C0C0E` at night, `0x007B8193` at noon, `0x009E5D68` at 18:00), then the colors of the background at the top and at the bottom of the texture of the sky (ARGB, the colors 0 and 1 and the colors 2 and 3 of `0x06F`: e.g. `0xFF3E18D8`, opaque blue, at the top at 6:00, `0x8BFFFFFF`, white at 55%, at the bottom at 12:00, and `0x90000000`, black at 56%, at the bottom at night) |
| 0x4C   | 24   | —         | The same, usually with the density higher by 2 (the same one at 19:00 and 21:00 of the clear sky): used instead of the previous one by a fourth curve of the weather, which is always 0 (two keys at 0, in 1986 and 2001) |

Between two entries the values are interpolated, from the last one of the day to the first one of the next. The four tables are mixed by the weather (`0x0C1BEF96`): the clouds, the rain and the snowfall count three times their intensity (at most 1); by day, the rain or the snowfall (the greater one) replace the clouds, fully from 6:00 to 16:30 and less and less until 18:00; the clear sky counts 1 minus the greatest of the three, and the four weights are divided by their sum.

The operations that the programs use set only part of the values: 23 the fog (`0x780`), 24 the 4 colors of the background (`0x1800`), 25 the ambient light, a gray of the level at 0x20 (`0x04`), and the intensity of the light 0 of the map, the value at 0x24 (`0x08`). The bits are all set at the start of every map (`0x1FFF` at `0x0C227FF8`, written by the setup of the module at `0x0C1BC36C`, which the setup of the map at `0x0C0F0432` calls after reading the [LGHT](#lght--lights) chunk), and the operations 26 and 28, which would also set or clear the direction of the entries (`0x01`, rotated by the date and the hour at `0x0C1BE98C`), the color of the light (`0x02`) and the three colors at 0x28 (`0x10` to `0x40`), are never called; the operation 20 sets the bits of its argument and the operation 21 clears them: 3 (the direction and the color of the light) in `m3fb`, 12 in `jd00` and `0x784` in `mksg` and `fbgg`. So the three colors at 0x28 always follow the tables: they are the colors of the rain, the snowfall and the ripples of the rain (see [rain and snow](#rain-and-snow)). So the module sets the fog, the colors of the background and the light of every map that starts it, unless its program clears them: 29 maps keep the fog and 29 the light, all of them exteriors (`d000`, `dnoz`, `jhd0`, `jomo`, `ju00`, `mfsy`, `mksg`, `mbqc`, `mc5q`, `mend`, `msbs`, `ydma`...), and the maps of the shops and the houses clear them (`0x175` operations 23 and 25 with 0). The ambient light that the module sets every frame (`0x0C0EAE0C`, the function that [LightGroup](#lght--lights) also calls) replaces the one of the group of lights of the map, whatever its mode: e.g. the group 0 of `jhd0` (mode 2, ambient 0.19 and the lamps of the house) is its light of the night, and the module lights it by day.

#### Rain and snow

The rain and the snowfall around the camera, and the ripples of the rain on the ground, are particles of the weather module of the game, the one of the [sky](#sky) (state at `0x0C227F50`, set up at `0x0C1BC36C` at the start of every map, run every frame at `0x0C1BC794`).

##### When the module runs

Only while it is enabled with `0x174` (WeatherEnable) 1, 1: 131 calls in 50 maps, among them Dobuita (`d000`) and all its shops, Sakuragaoka (`dnoz`, `jd00`), Yamanose (`ju00`), the Hazuki house (`jomo`, `jhd0`), the harbour (`ma00`, `mfsy`, `mksg`...) and the prologue (`op00`); 13 calls disable it (`0x174` 1, 0), e.g. in `dhqb`, `mk80` and `tery`. Otherwise, the levels below stay as they are and no particle is drawn. The programs start their map with:

| Call | Effect |
|------|--------|
| `0x174(1, 1)` | Enables the module |
| `0x176(1, 0)` | The levels follow the date and the hour of the game |
| `0x175(1)` | Starts the sky and the light of the weather, choosing the sky |
| `0x179(38, x1, z1, x2, z2, x3, z3, x4, z4, bottom, top)` | The volume without particles (below), in 92 programs |

##### Levels

Three levels from 0 to 1, each one a value that reaches a target in a number of frames, decide how much it rains and snows: the rain (`0x0C227F98`), the snowfall (`0x0C227FC0`) and the ripples (`0x0C227FE4`), besides the clouds (`0x0C227F84`) and the fourth curve (`0x0C227F88`) of the sky. They come from the curves of [WEATHER](WEATHER), as intensity / 255:

- `0x176` 1 with argument 0 makes the levels follow the date of the game: the clouds, the rain and the snowfall take at once the values of `CLUD`, `RAIN` and `SNOW` at the current date and minute. With argument 1, they stop following it and stay as they are, as when the game starts. Only `op00` (the prologue, played when the game starts, where the levels are still 0) and `msbs` call it, both before their cutscenes.
- While they follow it, every time the minute of the game changes, the levels go in 120 frames (2 seconds) to the curves at the new minute: the rain and the ripples to `RAIN`, the snowfall to `SNOW`, the clouds to `CLUD`. When the day changes, the wind changes too (below).
- `0x176` 2, 0, n follows the date again, the levels going in n frames to the curves at the hour of the game n frames later, counting 240 frames per minute of the game.
- `0x176` 13 overrides a level, with the arguments kind, back, frames and value. The kind is 0 for the clouds, 1 for the rain and the ripples, 2 for the snowfall and 3 for the rain and the snowfall (ignored while one of them is overridden). With back at 0, the level goes in the number of frames (0 or 1: at once) to the value (0 to 1); with back at 1, it goes back to the curve, taken (frames / 120 + 1) minutes later, and the override *probably* ends there. The minutes of the game do not change an overridden level. 114 calls in 20 programs, nearly all with the value 0: the programs remove the rain or the snow before a cutscene or in some places and give it back after, e.g. `dnoz` removes the rain at once before its cutscene (13, 1, 0, 1, 0) and `d000` gives it back in 400 frames (13, 1, 1, 400, 0); `fbgg` sets the snowfall at 0.5 or 0 by the position of Ryo. While a level is overridden (flags at `0x0C228020`), the module sets it again every frame to the value of the override (`0x0C1BC836`), so that neither following the date (`0x176` 1 and 2) nor the levels of `0x179` change it: `d000` removes the rain (13, 1, 0, 1, 0) just before following the date again with `0x176` 1, 0.
- `0x179` sets the levels directly: 4 the rain at once, 5 in a number of frames, 6 returns it; 13, 14 and 15 the same for the snowfall and 22, 23 and 24 for the ripples. `jomo` brings the snowfall to 1 in 60 frames (14, 1, 60), `mend` to 0.1 in 120 frames, and `op00` (the prologue) sets its own snowfall and rain. `ju00` reads the rain and the snowfall (6 and 15).

`0x176` 10 returns the weather of a date (arguments 1 to 5: year, month, day, hour, minute): 3 if it snows, otherwise 2 if it rains, 1 if there are clouds and 0 for a clear sky, from the current levels for the current date and minute and from the curves otherwise. The sky of the weather follows the same levels: see [the sky](#sky).

##### Particles

Every frame, the module draws the particles of objects `CARA` (28 bytes, a list at `0x0C228088`), each with up to five layers of particles around the camera (the module reads the position of the camera and the point it looks at, `0x0C1C3E46`). The size of the layers grows with the field of view of the camera: `t` below is the tangent of half its horizontal angle (`0x0C1C0FFE`, `0x0C1BFDDA`):

| Layer | Objects | Volume | Particles created | Texture |
|-------|---------|--------|------------------:|---------|
| Rain near the camera | `RINP` | Box of side 2.8 × 2t | 1.5 × side³ | None: untextured quadrilaterals (see below) |
| Rain farther | `RINP` | Box of side 6 × 2t | 0.4727 × 1.5 × side³ | The same |
| Snowfall near the camera | `SNWP` | Sphere of radius 2.8 × 1.5t | 1.15 × 2.7π × radius³ | `w_snow.pvr` (32 × 32, a white flake) |
| Snowfall farther | `SNWP` | Sphere of radius 7.8 × 1.5t | 1.15 × 1.1π × radius³ | The same |
| Ripples | `RPLP` | 4 | | `w_hamon.pvr` (64 × 64, a ring) |

The two textures are read when the game starts (`0x0C0EF8C8`), from the `TEXTURES` package of the folder `misc`; they are also in the folder `sprite`. The number of particles of a layer is a density times its volume (`0x0C1C127C`, `0x0C1BFE10`): 1.5 for the rain and 1.15 for the snowfall, set when the game starts (`0x0C1BC332`, also by a game function of the programs, `0x0C1736E8`), at most 2.5 and 4 (`0x0C1BF324`); at most 1,100 drops (`0x0C1C14E2`) and 3,000 flakes (`0x0C1C04AC`) per layer. With a horizontal angle of 60°, the near rain has about 50 drops and the farther one 240, the near snowfall about 140 flakes and the farther one 1,220. The particles appear gradually: at the top of the box for the rain (within 8 × 0.06 of it, `0x0C1C448C`), in the sphere for the snowfall (`0x0C1C5D7E`), each with its own random part of the velocity (from −half to +half of the random part of the layer). Every frame of the game (30 per second), each particle moves by the velocity of the layer plus its part (`0x0C1C453C`, no other scaling), comes back by the other side of the box when it goes out of one, and appears again when it falls out of the bottom. When the frames take too long, the module lowers the number of particles, to at most 90 drops and 200 flakes (`0x0C1C1A94`), unless `0x178` 13, 0 turns this off (11 programs do it around their cutscenes, e.g. `dnoz`, `d000` and `jomo`, and turn it on again with 13, 1).

Default parameters (`0x0C2AFEE8`), which the programs can change with `0x179`; the farther layers of the rain and the snowfall have their own (`0x0C2AFF10`, `0x0C2AFF5C`, taken by `0x0C1C014C`):

| Parameter | Rain | Farther rain | Snowfall | Farther snowfall | Ripples |
|-----------|------|--------------|----------|------------------|---------|
| Color (ARGB) | `0x15B7B9BB` (7) | `0x15B7B9BB` | `0xE8CDC8D1` (16) | `0xE8CDC8D1` | `0xA0FFFFFF` (25) |
| Size | 0.0035 and 0.15, half the width and half the length of a drop (9) | 0.002 and 0.2 | 0.08 (18) | 0.05 | 0.15 (27) |
| Velocity per frame | (0, −0.28, 0) (36) | (0, −0.18, 0) | (0, −0.095, 0) (37) | (0, −0.05, 0) | — |
| Random part of the velocity | (0, 0, 0) (36) | (0, 0, 0) | (0.013, 0.02, 0.013) (37) | (0.032, 0.02, 0.032) | — |
| Unknown | 0.06 | 0.06 | 0.037 | 0.037 | |

The drops are untextured quadrilaterals centred on each particle, 2 × 0.0035 wide and 2 × 0.15 long near the camera (`0x0C095222`), drawn by the routine of the `CARA` objects (`0x0C094C60`, a task added by `0x0C1C1832`) in the translucent list with the usual alpha blending (source alpha, inverse source alpha, `0x0C1C4338`): with the alpha 0x15 of the color each drop covers about 8 % of what is behind it. The drops are not widened to a pixel: a far drop is thinner than a pixel of the 640 × 480 screen.

The operation of `0x179` that sets each value is in parentheses. While the module runs (`0x175` 1), it also gives the particles every frame the three colors at 0x28 of its [tables of the hours](#sky), so that the snowfall is grayer at night: `op00` stops it (`0x175` 15, 0) to set its own colors, `0x20FFFFFF` for the rain and `0xFFC7D3E8` for the snowfall. The prologue also sets a slower rain (0, −0.15, 0) with a random part of 0.01, and `0x179` 2, 5 and 11, 7 (layers of the rain and the snowfall with a float, 1 in `jomo` and `mend`).

A first object follows the camera from the start of each map (the debug messages of `1ST_READ.BIN` call it `DefaultWeatherArea`, `0x0C1BDD10`); it is created with the three layers, of densities 1.5, 1.15 and 0.95 (`0x0C1BC322`). `0x178` 1 and 8 create another one that follows the camera (`0x0C1C3398`, `0x0C1C33C4`; `op00` with `0x4000`, `jomo` with 8192) and `0x178` 6 one in a fixed box (objects `GBLS`, `0x0C1C0704`: the box is centered on the point given, with the three sides given, `0x0C1C0A7C`, `0x0C1C0CFE`); `0x178` 7 deletes them. A new object has no layer: `0x179` 2, 11 and 20 add a layer to every object of the module (`0x0C1BD320`), with the density given in argument 1 (at most 2.5 for the rain and 4 for the snowfall), and 3, 12 and 21 remove it from all of them. `0x178` 10 takes the first object out of the module (`0x0C1BDD4E`): it is no longer drawn and gets no layer; 11 puts it back (if it was out) and adds again the three layers of densities 1.5, 1.15 and 0.95 to every object; 9 deletes it (`0x0C1BDCC0`). A fixed box has the density times its volume of particles (`0x0C1C0AA8` for the rain, at most 1,100, and `0x0C1C0B76` for the snowfall, at most 3,000), with the parameters of the near layers.

`op00` takes the first object out (10) before its first cutscenes, which have the snowfall of an object around the camera (1, `0x4000`, and 11 with a density of 7, so 4); the fight in the dojo (cutscenes 4 to 24) deletes it and has only three fixed boxes outside the dojo, of centers (4.8, 2.8, −23), (1.6, 2.8, −13.5) and (1.6, 4.5, −31.5) and sides (3, 5, 18), (3, 5, 6) and (3, 3, 6), so that it doesn't snow inside; cutscene 3 has two other boxes.

##### Volume without particles

The particles of the first object are not drawn inside a volume: a quadrilateral of 4 points (x, z) between two heights, which keeps the rain and the snow out of the rooms and from under the roofs while the outside is still seen through the doors and the windows. `0x179` 38 sets it (the heights 0.1 farther apart): 92 calls, mostly in the programs of the shops and the houses, with the volume of the room (e.g. `dbyo` and `jomo`), and in `d000` and `msbs` around a position (±4 by ±4, from 0 to 3.5 high).

`0x179` 39 and 44 give instead tables of volumes in the data of the program (a pointer and a number of entries; 39 for the first table, 44 for the second, at `0x0C228008`), copied by the game with an enabled flag before each entry (`0x0C1BE098`): 85 and 14 entries in `d000`, 28 and 5 in `mfsy`, 28 and 4 in `ma00`, 21 in `jd00`, 10 in `ju00`, 9 in `mksg`, 3 in `jhd0` and `fbgg`, 1 in `ms8s` and `m3fb`. Every frame, the module takes the enabled entry nearest to the camera, in x and z, among those whose sphere is in view (`0x0C093FF0`), and makes it a volume without rain, snowfall and ripples: the first object has two of them, the first one set by the first table (`0x0C1BDEC0`) or by the operation 38, the second one by the second table (`0x0C1BDFAE`) or by the operation 43 (same arguments as 38, not used by the programs), so that two places can be kept dry at once. Without an entry, there is no volume (heights 0 and −100,000). `0x179` 42 and 47 (index, 0 or 1) disable or enable an entry of the first and the second table (`jd00` enables its 21 entries, `d000` its 85, and disables them again), 41 and 46 (0 or 1) the whole table, and 40 and 45 delete it. Entry in the program (0x38 bytes):

| Offset | Size | Type     | Description |
|-------:|-----:|----------|-------------|
| 0x00   | 32   | float[8] | The 4 points (x, z) of the quadrilateral |
| 0x20   | 4    | float    | Bottom |
| 0x24   | 4    | float    | Top |
| 0x28   | 12   | float[3] | Center of the sphere (x, y, z) |
| 0x34   | 4    | float    | Radius of the sphere |

##### Wind

When the day of the game changes, the module reads a byte for the day in a table of `1ST_READ.BIN` (`0x0C2AFFC0`, a pointer and a number of days per month, the same for the 3 years): the high 4 bits are a direction (× 22.5°, stored × 4096 in 1/65536 of a turn) and the low 4 bits a strength (/ 8), given to the wind object of the module (`WIND`, / 30 per frame). The table has only three months of values: January, April, June, August, October and December have the same days, March, May, July, September and November others, and February its own. `0x176` 8 and 9 return the direction and the strength of a date.

#### Code run with the cutscenes

The function of a program that plays a cutscene of the table goes on while the cutscene plays: after `0x050` with the slot, it loops once per frame, calling `0x050` with -1 (1 while the cutscene plays, 0 at its end) and waiting a frame (the service 0 of `ctx[0x2C]` with 1), and counts the frames. The count is 0 at the call that plays the cutscene and grows 30 times per second, a frame behind the frames of the commands of [AUTH](AUTH#aseq--commands): at each frame the game runs the program, then counts up the frame of the cutscene, runs its commands and poses its characters (`0x0C155598`), so what the program does at its count `n` is drawn with the frame `n + 1` of the cutscene (e.g. the hand of Ryo that it shows at 920 in the cutscene 5 of `scene/03/dxms`, whose camera cuts at the frame 921). At given frames, it does what the AUTH file doesn't:

- it moves nodes of the models of the characters of the cutscene with `0x0C9` (NodeTransform), before the cutscene starts (the pose at its first frame) and during it;
- it places characters with `0x018` (SetPosition) and `0x01D` (SetAngle), also characters that the AUTH file doesn't declare: objects of the [CHRT](CHRT) scripts of the map or of the package of the cutscene, which then appear, move or go away (to a position out of sight) at those frames;
- it attaches characters to the bones of the characters of the cutscene with `0x0E6` (Attach), e.g. an object in a hand, and detaches them with `0x01B` (Detach);
- it plays effect sequences of the bank of the cutscene with `0x06C` (SoundCommand), with the sound IDs of the sound commands of AUTH;
- it plays the music of the cutscene or ambient sounds with `0x06C` (a music sequence, usually at the frame 0, followed by the volume of its slot, e.g. `0x3FA8` then `0x4A0` (2, 110)), fades out the music and the ambient sounds of the slots 1 to 3 at the end (`0xAA0` (n, 30)), and loads other [sound banks](#sndd--sound-banks) with `0x16D` (SoundBank) and `0x0F3` (SoundBanks), e.g. those of the map again at the end of the cutscene (see [sound commands](#sound-commands));
- it turns the eyes of the characters with `0x099` (EyesLook): in 146 of the cutscenes, usually back to the front (mode 0) at the frame 0, and in some to a point of the map (mode 2, e.g. Ryo in the cutscene 1 of `scene/02/gmct` looks at (0.05, 1.62, −2.50) from the frame 233, in 3 frames), or to a point every frame (Shenhua in the cutscenes 13 and 14 of `scene/03/mend`); it also changes the expression and the eyelids with `0x075`, `0x094` and `0x113`;
- it shows the detailed hands of the characters with `0x0DF` (HandMotion): in 112 of the cutscenes, 434 calls with argument 1 at 1, all of them with the motion 0; it bends their fingers with 635 poses of `0x05E` (HandPose, e.g. the fist of Ryo in the cutscene 19 of `scene/01/op00`), and plays motions of [HMOT](HMOT) files on them with `0x0E7` (15 calls, e.g. the motion 9504 of `scene/01/op00/hmot0102.bin` on the right hand of Lan Di in the same cutscene, from the frame 65), and turns them at the wrist with `0x0EB` (HandTurn). Most of these calls are in threads that the function that plays the cutscene starts just before it (e.g. `func_855` for the cutscene 1 of `scene/01/op00`), which count the frames of the cutscene with `0x050` (Cutscene) and call the functions of the game at given frames;
- it starts threads with `0x002` (StartThread) that do the same every frame, until the cutscene ends or the function ends them with `0x003` (KillThread).

In `scene/03/dxms`, a thread turns the bicycles `CHA1` and `CHA2` with their riders (`ETB1`, `ETB4`, `ETB2`, `ETB5`), who play again and again the frames 1 to 35 of the motion `0x1019` or `0x101D`, a turn of the pedals. It adds at each frame −3640 (−20°) around X to the nodes 18 and 23 (the wheels), −1875 (−10.3°) to the node 1 (the pedals and their cranks), and 1875 to the nodes 7 and 12 under it (each pedal, which stays level). When MotionFrame returns 34, the second frame in a row, it puts the nodes 1, 7 and 12 back to 0 instead: the pedals start each turn with the motion of the rider, at the frames 36, 71, 106... of the cutscene. In the cutscene 3, the thread is ended at 210 and started again at 211 for another rider.

In `scene/01/d000` (Dobuita), the cutscenes 16 (`seqdata1.bin` or `seqdata4.bin` of `BUSS`, Ryo gets on the bus) and 17 (`seqdata2.bin` or `seqdata5.bin`, he gets off) open and close the doors of the bus `BUS_` (its model `BUSS530G.chrm`) and turn its wheels. Its nodes:

| Node | Parent | Position | Part |
|-----:|--------|----------|------|
| 153, 154 | root, 153 | −1.32, 0.21, −3.80 | Front door: two leaves, 154 at 0.45 m from 153 |
| 157, 158 | root, 157 | −1.32, 0.22, −1.26 | Middle door, first pair of leaves |
| 155, 156 | root, 155 | −1.32, 0.22, 0.54 | Middle door, second pair of leaves, toward the first one |
| 163 | 162 (1.11, 0.5, −2.08) | | Front wheel of one side |
| 173 | 172 (−1.11, 0.5, −2.08) | | Front wheel of the other side, turned 180° around Y |
| 182 | root | 0, 0.5, 2.40 | Back wheels (one mesh) |
| 196 | root | 0, 0, 0 | *Probably* the lights: moved 100 down (out of sight) before 17:30, at its place after (GetDate) |

| Cutscene | Frame | Calls |
|---------:|------:|-------|
| 16 | 0 | Front door open: rotation Y of 153 `0x371C` (77.3°) and of 154 `0x770A` (167.6°). Sound `0x1D04A9` (the effect 28 of `a1_busno.snd`) |
| 16 | 100 to 130 | A thread closes the front door: 153 from `0x393E`, −455 per frame, and 154 from `-0x770A`, +983 per frame, 31 frames (to 0) |
| 16 | 125 | Sound `0x1E04A9` (stops the effect 28). A thread turns the wheels every frame: `0xAAA` (15°) added to the rotation X of 163 and 173, `-0xAAA` to 182 |
| 16 | 260 | The thread of the wheels is ended and the loop of the function ends (the two files last 325 frames) |
| 17 | 0 | Middle door open: rotation Y of 157 `0x371C`, 158 `-0x770A`, 155 `-0x371C`, 156 `0x770A`. With `seqdata2.bin`, sound `0x1B04A9` (the effect 27) |
| 17 | 132 to 162 | A thread closes the middle door in 31 frames, as the front door |
| 17 | 165 | Sound `0x1C04A9` (stops the effect 27) and the wheels turn, until the end |
| 17 | 216 | The loop of the function ends: a fade of 30 frames, then the cutscene is stopped (`0x050` with -6; the two files last 246 frames) |

The same function of `scene/03/ma00` (cutscene 0) and `scene/03/msbs` (cutscene 1) moves the same nodes of `BUS_`.

In the cutscene 2 of `scene/01/d000` (`seqdata0.bin` of `AUTH`, Ryo looks for a number in the phone book of the tobacco shop), the AUTH file declares only `AKIR`; a thread started by the function places two phone books, with the flags `0x78000000`:

| Character | Model | Script | Frame | Calls |
|-----------|-------|--------|------:|-------|
| `TBK1` | `DENS501G` (closed book) | `CHARA.chrt` of `omg.pkf`, at (38.1611, 1.002, 10.1892), angle Y 64.0833 | 0 | Position (38.1611, 0.972, 10.1892), angles (0, `0x2D92`, 0): the place of its script, 3 cm lower |
| `TBK2` | `DENS502G` (open book) | `CHARA.chrt` of `auth.pkf`, at (6.3, -10, -3.645) | 0 | Position (0, -10, 100), out of sight |
| `TBK1` | | | 120 | Position (0, -10, 100) |
| `TBK2` | | | 120 | Position (38.2248, 0.9712, 10.056), angles (0, `0xACBC` (242.9°), 0): the open book on the counter, under the hand of Ryo |

After the cutscene, the function places `TBK2` once more, with a vector of its data.

##### Bones of the attachments

The bone of `0x0E6` (Attach), as the node of `0x019` (GetPosition, argument 1), is a bone of the skeleton of the motion module (`MOTM`) of the character, not a node ID of its [MT5](MT5) model nor a bone of the [MOTN](MOTN) motions. The game builds the skeleton from one of six templates of 37 bones (a table of 12-byte entries at `0x0C2A22C4` in `1ST_READ.BIN`, each one with a pointer to the count of bones and one to the bones, 0x24 bytes each: the number in the byte 0, the position (3 floats at 0x08) and the rotation (3 integers at 0x14) relative to the parent, and a pointer to the indices of the children at 0x20); the templates differ in the lengths of the bones, and two of them list the arm of the +Z side first. The bones, by number:

| Bones | Parent | Part | Nodes of the bodies |
|------:|-------:|------|---------------------|
| 0 | — | Hips (1.15 above the floor in the template 0) | |
| 1 to 3 | 0 | Torso, 0.381 long | `0x01` |
| 4 to 6 | 3 | Head, 0.209 long (and bone 47, a child of 5) | `0xFFBD` |
| 7 to 12 | 3 | Arm of the −Z side: shoulder, upper arm (bone 10 at 0.243 from 9), forearm (bone 11 at 0.251 from 10), and the hand (12, at the place of 11) | `0x09`–`0x0B`, `0xFFBE` |
| 13 to 18 | 3 | Arm of the +Z side, the hand at 18 | `0x04`–`0x06`, `0xFFBF` |
| 19 to 21 | 0 | Pelvis | `0x0E` |
| 22 to 28 | 21 | Leg of the −Z side: thigh, shin (bone 25 at 0.393), foot (bone 26 at 0.445) and toes | `0x15`–`0x18` |
| 29 to 35 | 21 | Leg of the +Z side | `0x10`–`0x13` |

The bone 18 is then the right hand (the node `0xFFBF` of the bodies, the one of the hands `_TR`) and the bone 12 the left hand. In the bytecode of the 136 SCN files, `0x0E6` attaches to the bone 18 374 times, to 12 112 times, to 0 35 times (often characters that aren't persons, e.g. `KEIH`, `GABS`), to 5 5 times and to 11 twice.

##### Telephones

The cutscenes 44 of `scene/01/jomo`, 4 of `scene/02/jomo` and 14 and 46 of `scene/03/jomo` put the receiver of the telephone of the house (`TEL_`, model `TELS514G`) in the hand of who speaks with `0x0F1`: the left one, but the right one of Ryo in the cutscene 4. The game draws these nodes of its model by itself (`0x0C16C504`):

| Node   | Part |
|--------|------|
| `3`    | The receiver. In a hand, its transform is the one of the hand, moved (0.075, 0.025, 0) and turned 90° around Z, then moved by the position of the operation 11 and turned by the angles of the operation 12 (around X, then Y, then Z) |
| `0`    | The switch under the receiver. It goes up 0.002 per frame, up to 0.011247, while the receiver is in a hand, and down when it is hung up |
| `1`    | The dial |
| `0xFC` | A link of the cord, at the place where the cord leaves the base |
| `0xFD` | No mesh: where the cord joins the receiver on the hook. In a hand, it joins it at (-0.08, -0.01, 0) of the receiver |

The cord is the mesh of the node `0xFC` drawn 30 times along an arc of a circle that hangs down between both ends, at a distance `d` from each other (`0x0C0F4F50`). Under 0.2, the angle of the arc is `sqrt(24 - 120 d)` radians and its radius 0.2 divided by the angle (from the first terms of the sine, so the arc goes a little past its ends when they are near). From 0.2, the angle is `85 - 80 d / 4.8` degrees, between 5 and 85, and the arc goes through both ends. The links are stretched along the cord when they are more than 0.02 apart.

##### Before the cutscene

The function that plays a cutscene is often called by the function of an event, which prepares it before: it loads the packages, hides, wakes or puts characters to sleep (`0x01F` CharacterDisplay, `0x0A8` CharacterActive) and places objects, often where other characters are (GetPosition and GetAngle of one, then SetPosition and SetAngle of the other, with the same flags). That event is itself called by the loop of the map (a thread started at the start of the program, which runs once per frame), when Ryo is at its place. What the cutscene shows is then what the program has done until then, also in the frames before.

The vending machines of `scene/01/d000` (Dobuita) work in this way. The map has two machines, `VM_0` and `VM_1` of the `CHARA.chrt` of `omg.pkf` (model `JIHS5GTG`, flags `DISP`, at (17.95, 0.0724, 25.969) and (−97.8901, 0.0724, 96.8261) in the script). The program moves them: at the end of each frame, the loop of the map takes Ryo's position (a variable of the program, written every frame by the loop of the game with GetPosition of `AKIR`) and, by the zone where he is, puts the two machines at two of four places (Y 0.0724; the angles are integers, `0x10000` = 360°):

| Zone of Ryo (X, Z) | `VM_0` | `VM_1` |
|--------------------|--------|--------|
| X > −22.5 and Z < 70 | (17.95, 25.969), `0xED27` | (−70.8, 56.6), `0x2882` |
| X > −90.1 and Z < 70.1 | (−70.8, 56.6), `0x2882` | (17.95, 25.969), `0xED27` |
| X > −70.1 and Z > 70 | (−15.99, 72.2601), 0 | (−70.8, 56.6), `0x2882` |
| X < −70 and Z < 85 | (−108.82, 74.61), `0xA1C6` | (−70.8, 56.6), `0x2882` |
| otherwise | (−97.89, 96.83), `0xA60F` | (−108.82, 74.61), `0xA1C6` |

The machine of the third zone is the one of the cutscenes 20, 21, 22 and 24: the event that plays them (when Ryo is at X between −23 and −11, Z above 72.5 and above the line Z = 0.4274 X + 79.49, from 8:00 to 18:59, with some flags of the game) loads the package `VEND` of `/scene/01/stream/` (`scene/01/stream/vend.pkf`, with `JIHN`, model `JIHS5KNG.MT5` of `vend.pks`, at (0, 0, 10000) in its script, and `HAND`, the arm of Ryo `YKB_UR`) and `VMSA` (`MALS` and `GOMB`, a bin, `GMKHI99G`, at (−15.295, 0.072, 72.273), which it puts to sleep at once), hides `VM_0`, and copies its position and angles to `JIHN` (flags `0x78000000`): the machine of the close-ups takes the place of the machine of the map. It then loads the packages `DJHN_01` to `DJHN_07` and plays their cutscenes (slots 20 to 26) by the choices of the player (whether Ryo has 100 yen, buys and which drink); another event, at another place, does the same with the cutscenes 20, 21, 23, 25 and 26.

The drink is a variable of the program: before the choice, the event sets the character of the can to `CAN1` and the drink to `"SPRT"`, and the menu of the machine changes it to `"COKE"`, `"FATG"`, `"FATO"`, `"SPRT"` or `"CAFE"` (the choice of the player; another function sets `"ATRK"` instead when a number of `0x009` from 0 to 100, *probably* random, is above 74). Once a drink is chosen, a function of the program loads the package of that name from `/scene/01/stream/` (`0x13C` with `0, 0, "/scene/01/stream/", drink`) until the character `CAN1` exists (`0x166` with 1): each of `atrk.pkf`, `cafe.pkf`, `coke.pkf`, `fatg.pkf`, `fato.pkf` and `sprt.pkf` has a `CAN1`, the can of its drink. With no choice (the value at the start of the event), the can is that of `sprt.pkf`.

In the cutscene 22 (`seqdata3.bin` of `djhn_03.pks`, 2260 frames, `AKIR` and `YKHI`, Ryo buys a drink for the shopkeeper and shows him a letter), the function:

| Frame | Calls |
|------:|-------|
| 0, 1 | `0x0C9` on the nodes 152 and 153 of `MALS` (the letter, of `VMSA`: closed) and, from a thread, of `CAN1` |
| 160 | Shows `CAN1` and attaches it to the bone 18 (right hand) of `AKIR`, at (0.1081, 0.0192, −0.0134), angles (`-0x101D`, `0x5078`, `-0x24E8`) |
| 255 | Detaches `CAN1` and attaches it to the bone 18 of `YKHI`, at (0.0961, 0.0192, −0.0174), angles (`-0xFBF8`, `0x5078`, `0xF3F9`) |
| 580 | Shows `MALS` and attaches it to the bone 18 of `AKIR`, at (0.0871, 0.0302, −0.0924) |
| 625 to 666 | Opens the letter: the rotation Z of its node 152 (+1456 per frame, 21 frames) and of 153 (−1456) |
| 675 to 981 | `0x02C` on `YKHI` with the position of `MALS` (GetPosition), every frame: he [turns his head](#where-the-characters-look) to the letter, slowly. At 981, back to his motion |
| 700 | Detaches `MALS` and attaches it again to the bone 18 of `AKIR`, at (0.1491, 0.0812, −0.0234) (Ryo shows it) |
| 1031 to 1120 | Closes the letter |
| 1160 | Detaches and hides `MALS` |
| 1600 | Puts `JIHN` to sleep |
| 1810 | Detaches `CAN1` (`YKHI` drops it): from then on, it goes down 0.04 per frame (GetPosition, then SetPosition with `0x38000000`) while its height is above 0.62 |
| 1838 | Hides `CAN1` |

Running the [bytecode](SCN#bytecode) of the 136 SCN files frame after frame from the function that plays each slot (the slots played or loaded with known values: 290; the call that plays them is found in 270), with `0x050` (-1) returning 1 during 600 frames, the threads it starts and the waits of `ctx[0x2C]` (the service 0 waits the number of frames of its argument), and before it from the functions that call it, as long as they get to the call (the cutscenes played before ending at once, the waits for another thread going on with the variables they read unknown, the other ones kept): 38 cutscenes are reached from the functions of their events (102 functions up in all), and what the programs do before them gives 6,368 calls at their frame 0. 22 cutscenes move nodes (15,247 calls), 116 place characters (3,350 calls of SetPosition and SetAngle with known values), 253 show, hide, wake or put characters to sleep (10,099 calls), 15 attach or detach characters (29 calls in their first 600 frames), and 49 play sound commands (126): 41 start a music sequence (42 commands, 23 of them `0x3FA8`, 4 the ambient sounds `0x5EA8`), 42 set the volume of a slot (43 commands), 9 fade slots out (18 commands), 10 play effect sequences (19 commands), and 15 load sound banks (38). In 7 cutscenes (20 to 26 of `scene/01/d000`), the variables of a function that loads the package of a character are known at the start of the cutscene: `CAN1` and `"SPRT"`, the can of `scene/01/stream/sprt.pkf`. The cutscenes 20 to 26 of `scene/01/d000` place `JIHN` at the place of `VM_0` of the zone of Ryo at the start of the cutscene (without it, only its height is known: Y 0.0724, the same at every place).

The vectors that the programs read with `0x019` (GetPosition) and `0x01C` (GetAngle) aren't in the program: they are those that it has set itself, or for a character of the cutscene those of its [AUTH](AUTH) curves at that frame. E.g. the cutscene 51 of the `jomo` programs copies every frame the position and the angles of a character to nine others (`HBL1`…`HBL9` or `RBL1`…`RBL9`, almost transparent), each one the values of a frame before the previous one, as a trail; the cutscenes `seqdata5.bin` and `seqdata6.bin` of `M0W1` of `scene/03/mfsy` do the same with one copy (`BTLD`) of the bottle `BTL1`; `LEFC` of `seqdata2.bin` of `scene/03/m3fb` goes up with the shutter `SHUT`, 3.635 below it. For a character that was attached to another one, they are where it was in the world: in `seqdata4.bin` of `DJHN_04` of `scene/01/d000`, the can `CAN1` detached at the frame 1107 falls from the hand until it is hidden at 1120, 0.007 faster at each frame. Besides the bus: the nodes 8, 13 and 18 of `CAR_` in the cutscenes 0 and 1 of `scene/02/d000` (every frame), 8, 18 and 23 of `FORK` in the cutscene 0 of `scene/03/m3fb`, 7 and 12 of `DOOR` in the cutscenes 0 to 3 of `scene/02/gmct`, the bus `BUS_` in the cutscene 0 of `scene/03/mend`, `FORK` in the cutscene 1 of `scene/03/mfsy`, 152 and 153 of `MALS` in the cutscenes 22 and 24 of `scene/01/d000`, and one or two calls in `scene/01/toki` (`TEGS`), `scene/03/mend` (`SHIP`) and `scene/03/mfsy` (`KMEM`). Among the characters placed: the phone books of `scene/01/d000`, `AKIR` at the frame 216 of the cutscene 17 of the `d000` maps, the forklifts, boxes and other objects of the cutscene 0 of `scene/03/ma00` (`FORK`, `FOR2`, `BOX1`…`BOXG`, 28 characters), `HIK_` every frame in the cutscene 4 of `scene/01/op00`, and one or two characters in `scene/01/tatq` (`ITEM`), `scene/02/gmct` (`SLOT`), `scene/02/mfsy` (`AKIR`), `scene/02/ms08` (`SHIN`, `SARC`), `scene/03/mend` (`STR_`, `SHIP`) and `scene/03/mfsy` (`BTLD`).

#### Reach of the neck

The motion module of a character limits how far its head turns from its torso, also when only its motion moves it (`0x0C105E08`, called by `0x0C106AA0` every frame, when the head is posed), if the bit `0x4000` of its first word is set. It is set when the module is created (`0x0C10BDC8`), so the limit is on until the program frees the neck. `0x09D` (`0x0C166918` of `1ST_READ.BIN`, PAL v1.001) changes it: argument 0 is the character and argument 1 the reach, that goes to the word `0x1CC` of the module:

| Argument 1 | Word `0x1CC` | Yaw of the motions, to each side | Yaw of [LookAt](#where-the-characters-look), before the factor of the type |
| ---------- | ------------ | -------------------------------- | -------------------------------------------------------------------------- |
| −1 or any other | 0       | No limit (clears the bit `0x4000`) | 65° |
| 0          | 3            | 61.9° | 60° |
| 1          | 7            | 39.4° | 50° |
| 2          | 0, the one at the start | 78.8° | 65° |
| 3          | 5            | 50.6° | 55° |

The yaw of a motion is limited to `0x3800 − 0x400 × word`. Its pitch is limited to 22.5° down (`0x1000`); nothing limits it up. From 157.5° of yaw (`0x7000`), a head that was at one of its limits stays there instead of going to the other side. A limited head also has a top speed (`0x0C10683C`): 11.25° of yaw and 5.6° of pitch per frame.

LookAt and LookAtStart set the bit again, so a neck that was free is limited from then on, also after the head goes back to its motion.

Most programs call it with −1 for the characters of a cutscene before playing it, in the function that prepares them, and some with 0 afterwards. The cutscenes that don't call it keep the limits, although the motions of many go over them: e.g. Fuku-san bows his head 52° in the cutscene 0 of `scene/03/ydma`.

#### Fade with the camera

`0x15F` (`0x0C158CC8` of `1ST_READ.BIN`, PAL v1.001) enables or disables the component `CPAM` of a character, which changes its opacity (`0x48` of the character, the one of `0x13A`) every frame (`0x0C0F5348`):

| Condition, in order | Opacity |
|---------------------|---------|
| A person farther from the camera than the float `0x10C` of the camera (48 at the start of the game; `0x071` with the operation 4 changes it: the programs give it 20, 32, 48, 100, 160 and 230, the last three in cutscenes) | Goes down by 0.05, to 0 |
| The camera is inside the character: its position in the space of the camera is between -0.5 and 0.5 both in X and in Z | Twice its depth in front of the camera, 0 if it is behind |
| Else | Goes up by 0.05, to 1 |

Disabling it sets the opacity to 1. The persons of the [CHRT](CHRT) scripts (`Human`) have it enabled from their creation, except the one with `Player`, and so do the objects with `ProjectionTrans`.

The programs disable it for the characters of a cutscene before playing it: each program has a function, called with each of them, that prepares a character (its eyes, hands, shadow, cloth and display) and ends with `CameraFade(character, 0)`. In the `jomo` programs it is called with `AKIR`, `FUKU`, `INE_`, `IWAO`, `JAKR` and `AKID`. So the close-ups, where the camera is often within 0.5 of the hips of a person, show it opaque, and the opacities that the program gives (Ryo at 0.5 in `seqdata0` and `seqdata1` of `scene/02/toki`) aren't changed. Another function enables it again when the cutscene ends. Only 7 cutscenes enable it earlier, for Ryo and near their end (e.g. the frame 3630 of 3660 of `seqdata0` of `scene/02/dkty`), when he is neither far from the camera nor around it.

#### Shadows of the characters

Each character casts a shadow for each light of the map that is on and in its mask of lights, unless its script has [`ShadowOff`](CHRT) or the program switches it off with `0x091`. The programs choose the lights and the kind (PAL v1.001; the numbers of calls are those of the cutscenes).

**Lights** (`0x118`, `0x0C1650A0`): `ShadowLights(character, operation, value)`. The character 0 changes the defaults of all.

| Operation | Value | Description |
| --------- | ----- | ----------- |
| 0 | light | Takes a light away from the mask |
| 1 | light | Adds a light to the mask |
| 2 | count | The mask is the first `count` lights; 0: no shadow |
| 3 | float | How far a point or spot light casts the shadow (10 at the start). Not used in the cutscenes |
| 4, 5 | — | How the volumes are stretched: all along the same direction (4, at the start), or 5. Not used in the cutscenes |
| 6 | float | Darkness of the volumes, 0 to 1 (0.5 at the start). Not used in the cutscenes |

The mask starts with the lights 0, 1 and 2 (`0x0C2265FC`). Most cutscenes leave only the light 0 (`2, 1`: 373 calls) or none (`2, 0`: 52), or change the light 0 for another one (`0, 0` then `1, 5`).

**Kind** (`0x121`, `0x0C158BD0`): `ShadowKind(character, kind)`, or the command [`Shadow`](CHRT) of its script. The table of the kinds is at `0x0C113C1C`:

| Kind | Shadow |
| ---- | ------ |
| 0, 10 | A silhouette on the ground of a simple body (`SYD_S.BIN` of `misc/cold.bin`, a [MT5](MT5) with the nodes of a person), lighter the lower the light is. The one of the characters without a kind |
| 1    | The same, always at full strength |
| 6    | The same, at half |
| 2, 3, 9 | The silhouette of a shared model at its own place |
| 4, 5 | A volume: the bodies of `SYD_MUNE.BIN` ([MVS](MVS)), each at the node of the character with its ID, stretched away from the light |
| 7    | The silhouette of the model of the character itself, with the strength of the kind 0 |
| 8, 11 | The same, with other strengths (8: full) |

`ShadowKind(character, 100, ...)` places the shared model, and `ShadowKind(character, 101, on, height)` fixes the height of the ground.

**Silhouette** (`0x0C179C56`). The model takes the pose of the character and is flattened on the plane 0.013 over the ground, along the line from the light to the position of the character; a lamp less than 2 over it counts as 2 over it. It isn't drawn with the camera under the ground. Its opacity is 0.498 (the color of the materials of the model) by the strength, sin(40° · (h − 0.25) / 0.75), where h is the sine of the height of the light (0 under 0.25), and it fades with the distance to the camera. In the exteriors at night, only the two lights nearest to the character among the first 7 count, and the bits 0 and 1 of the mask are for the first and the second.

**Volume** (`0x0C12DCE4`). The length is 1.8 / −y for a directional light that goes down in the direction (x, y, z), up to 50, and 50 for the lamps. What is inside of any volume keeps half of its light, once, whatever the number of volumes. The map and the objects are darkened; the persons (`Human`), their hands and the objects with [`CutMvShadow`](CHRT) aren't.

The PC version draws the silhouettes in a texture first, then on the screen: each pixel is darkened once, with the fog over it.

#### Where the characters look

`0x02C` (`0x0C0FF152` of `1ST_READ.BIN`, PAL v1.001) and `0x16C` (`0x0C0FF30A`) turn the head of a character to a point of the map, by its component `LKPT` and its motion module: `LookAt(character, mode, &point, part)`.

| Argument | Description |
| -------- | ----------- |
| `mode`   | The speed (below). Negative: the head goes back to where its motion looks, at the speed of the absolute value (12 for −1); nothing if the character wasn't looking anywhere |
| `&point` | 3 floats. The programs usually take them from GetPosition: the node 5 of another character (its head), or the character itself (−1) for a thing |
| `part`   | 0: only the head turns. 1 to 3: the torso turns too, up to 45°. Always 0 in the cutscenes |

`0x02C` starts the turn again each time, `0x16C` only when the character wasn't looking: the programs call `0x16C` every frame to follow a point that moves. Those that call `0x02C` every frame (`djhn_03.pks` of `scene/01/d000`, `SEQDATA2.BIN` of `scene/01/toki`) never let the turn speed up, and the head only moves about 0.1° per frame.

**Speed.** A mode of `0x10000` or more has a word in its low half (`0x18008`: `0x8008`); the others take it from a table of 22 (`0x0C2A8AC8`): `0x1000`, `0x800`, `0x200`, `0x80`, `0x40`, `0x20`, `0x1000`, `0x800`, `0x8002`, `0x8003`, `0x8004`, `0x8006`, `0x8008`, `0x800A`, `0x800`, `0x8066`, `0x8068`, `0x806C`, `0x800`, `0x800`, `0x8065`, `0x800`. The word gives one of three speeds (`0x0C106FA6`), or the point at once with `0x8065`:

| Word | Growth of the step per frame (yaw, pitch) | Highest step (yaw, pitch) |
| ---- | ----------------------------------------- | ------------------------- |
| `0x900` or more, `0x8000` to `0x8004`, `0x8066` | 1.28, 1.24 | 1024, 512 (5.6°, 2.8°) |
| `0x500` to `0x8FF`, `0x8005` to `0x800A`, `0x8068` | 1.14, 1.12 | 768, 352 (4.2°, 1.9°) |
| Others | 1.1, 1.1 | 640, 288 (3.5°, 1.6°) |

**Turn** (`0x0C106AA0`, every frame, when the head is posed). The angles are integers (`0x10000` = 360°) in the space of the torso, whose X axis goes up and whose front is −Y: yaw = atan2(−z, −y), pitch = −atan2(x, √(y² + z²)), positive down. Each one goes from its angle in the motion to that of the point (`0x0C1063F6`): the first step is 12, then it grows by the factor of the table up to 0.7 times the highest one (the two change with the sine of the angle where the turn starts and the cosine of what is left, `0x0C106134`), and from the half of the way it shrinks as it grew. A head that has reached the point follows it exactly, unless it moves more than `0xC00` (16.9°) in yaw or `0x180` (2.1°) in pitch in a frame: then the turn starts again.

**Limits** (`0x0C105E08`). The yaw is limited to 65° (`11832`; from 50° to 60° with other [reaches of the neck](#reach-of-the-neck), table at `0x0C2A23D8`) times a factor of the [character type](MOTN#character-types) (table of pairs of floats for the yaw and the pitch at `0x0C2A23E0`): 1.4 for the type 0 (Ryo, 91°), 1.04 for the types 4, 8 and 9, 0.8 for the 7, 0.9 for the 10 and 1.2 for the others. The pitch is limited to 60° up (1.2 times for the type 7, 1.5 for the 20) and 31° down, times the cosine of the yaw.

The cutscenes that turn a head this way:

| Cutscene | Character | Looks at |
| -------- | --------- | -------- |
| `scene/01/d000`, `seqdata3.bin` of `djhn_03.pks` | `YKHI` | The letter `MALS`, in the hand of Ryo |
| `scene/01/jomo`, 2 | `IWAO` | 0.2 under the head of `JAKR` at the frame 100, until the end |
| `scene/01/tatq`, 1 and 2 | `AKIR` | A point, then the head of `CHRL` |
| `scene/01/toki`, `SEQDATA2.BIN` | `AKIR` | The head of `ASDA` |
| `scene/02/gmct`, 0 | `AKIR` | The head of `JIMY` at the frame 659 |
| `scene/02/jd00`, `seqdata1.bin` of `KSBT` | `AKIR` | The head of `KISY` |
| `scene/02/jomo`, 31 | `ITOH` | The head of `AKIR` |
| `scene/03/mfsy`, `seqdataD.bin` and `seqdata5.bin` of `M8W0` | `AKIR` | The head of `KISY` |
| `scene/03/mfsy`, `seqdata1.bin` of `MARU` | `AKIR` and `TMRA` | The head of `MARK` |

#### Tail lamp of the motorbike

`0x16A` (`0x0C166082` of `1ST_READ.BIN`, PAL v1.001) acts on a character whose script has the command [`TailLamp`](CHRT) (a component with the ID `LAMP`); in the cutscenes, always the motorbike `BIKE`. The operation is in argument 0 and the character in argument 1:

| Operation | Argument 2 | Description |
| --------- | ---------- | ----------- |
| 0         | 1 or 0     | Switches the lamp on or off. It is off at the start, and stays as it is from one cutscene to the next |
| 1         | 0 to 0x100 | Brightness, 0x80 at the start |

While the lamp is on, the game leaves every frame a copy of the glow, `model/object/TALS500G.MT5`, where the motorbike is (`0x0C0F54E8`). Its opacity is 0.25 + brightness / 512 (0.5 by default) and loses 0.0375 every frame (`0x0C0F54A2`), so 14 copies are seen at once, also after the lamp is switched off. Each copy keeps the matrix of the model in the space of the camera of its frame: the trail shows how the motorbike moves over the screen, not over the ground.

The lamp also has a light, the number 29: a red point light of range 1.4, at (0, 0.5, 1.2) from the motorbike, which faces −Z. It is set up when the character is created, unless the mode of the lights is then 1 (LightsReset), and only its position is given again every frame. LightGroup resets all the lights, so the light is lost if the program calls it later: by the order of the calls, `scene/03/tery` keeps it (the package `BIKE` is loaded after LightGroup) and `scene/03/nbik` doesn't (`BIKE` is in the script of the map).

The cutscenes that call it are the 0 and the 1 of `scene/03/nbik`, and `seqdata2`, `5`, `6`, `8`, `9` and `A.bin` of `BIKE` in `scene/03/tery`.

#### Trail of the blows

In the fights of the cutscenes, the body of a character or one of its limbs leaves behind a trail, as if it was blurred. It is the component `FIGP` of the character, which only those with the command [`Blur`](CHRT) in their script have: it gives the model of the trail, a simpler body with translucent polygons, one of the 15 files `*_b.mt5` of the folder `model/chara` of the scenes. Without that command the functions do nothing.

`0x0C8` (`0x0C09BC1E` of `1ST_READ.BIN`, PAL v1.001) chooses the part of the body, which stays until it is changed. Each one is a node of the model with all those under it (table at `0x0C28F538`):

| Part | Nodes | Description |
| ---- | ----- | ----------- |
| 0    | —     | No trail |
| 1    | 1     | The whole body |
| 2    | 1 without 14 | The upper half |
| 3    | 14    | The legs |
| 4    | 5     | The left arm |
| 5    | 10    | The right arm |
| 6    | 16    | The left leg |
| 7    | 21    | The right leg |
| 8    | 5 and 10 | Both arms |

`0x110` (`0x0C09BC40`) sets its size: `copies`, 8 at most, and `steps`, 4 at most. Every frame (`0x0C09BD36`) the game keeps the matrices of 15 nodes of the body (1, 3, 5, 6, 8, 10, 11, 13, 14, 16, 17, 18, 21, 22 and 23) and those of the `copies` frames before, and draws the model `(copies + 1) × (steps + 1) − 1` times: in the poses of those frames, and in `steps` poses between each one and the next, whose matrices go in a straight line from one to the other. When the trail is switched on, all the frames before are the current one.

The programs switch the trail on with 1 copy, add another in each of the next frames up to 2, 3, 4 or 6, and take them away the same way at the end. E.g. in the cutscene 3 of `scene/01/op00`, Fukuhara thrown out of the dojo has a trail from the frame 263 to the 300, with 2 copies and 1 step: 5 poses. They are used in 21 cutscenes, of `op00`, `yd01`, `betd`, `gmct`, `jd00`, `ms8a`, `mc5q`, `mend` and `tery`, mostly with Chai.

The motions can also switch it on, with the entries of kind `0x18` of their [attribute block](MOTN#attribute-block) (`0x0C09BC94`).

#### Border of the memories

`0x156` (`0x0C163E4A` of `1ST_READ.BIN`, PAL v1.001) darkens the corners of the screen in the memories and the dreams. `sprite/MEMORIES.SPR` has 18 textures of 16 x 16 (ARGB4444) of a single color, whose alpha goes down from a corner. The kind chooses one, drawn four times, mirrored, with the texture coordinates from 0.1 to 0.9 (`0x0C17FA50`), in the 640 x 480 pixels of the screen:

| Kind     | Texture  | Centers of the four quads (x; y) | Size      |
|----------|----------|----------------------------------|-----------|
| 0, 1     | kind     | 160, 480; 120, 360               | 320 x 240 |
| 2, 3     | kind     | 120, 520; 80, 400 (100, 380 with NTSC) | 240 x 160 |
| 4, 5     | kind     | 120, 520; 100, 380 (110, 370 with NTSC) | 280 x 200 |
| 6 to 8   | kind - 2 | 160, 480; 120, 360               | 320 x 240 |
| 9, 10    | kind - 2 | 64, 288; 84, 244                 | 224 x 160 |
| 11 to 19 | kind - 2 | 160, 480; 120, 360               | 320 x 240 |

- The texture 5 is black, with its opacity from 11/15 at the corner to 0. The texture 7 is a dark oval ring.
- The opacity (0 to 255) grows by the integer part of 256 / frames every frame (`0x0C17F9AC`), from the one of the call; when it disappears, it goes down from 255 the same way. Showing it while it is already on the screen does nothing.
- It is drawn over the color of the fade of the screen (`0x02E`), which the memories keep on: (150, 68, 50, 0) in the ones with the father of Ryo.
- The programs only use the kind 5 (`scene/01/yd01`, `scene/01/jhd0`, `scene/02/jhd0` and `jomo` in the 3 scenes) and, in a cutscene that is never played (`seqdataC.bin` of `ENDAUTH`, `scene/03/mend`), the kind 9.

#### Cutscenes played one after the other

The programs often play cutscenes one after the other, each function waiting for the end of its cutscene, and what a cutscene leaves isn't reset when the next one starts: the detailed hands stay shown or hidden, a hand motion goes on, the music goes on until the program fades it out or loads another bank in its slot, the [MAP models](#slots-of-the-map-models) of the packages loaded during a cutscene keep their slots, and the characters stay shown, hidden or placed. The state at the start of a cutscene is that of the end of the cutscene before, changed by the code between them.

The prologue of `scene/01/op00` plays its 47 cutscenes in three blocks:

| Block | Cutscenes, in order | Music |
|-------|---------------------|-------|
| The fight in the dojo | 0, 1, 2, 3, 4, 18, 19, 5 to 13, 22, 23, 14 to 17, 20, 21, 24 (11,141 frames) | None: effects of the cutscenes, the rain (`amb*`) in the 24 |
| Ine and the funeral | 26, 27, 25 | `bgm049.snd` (`0x42A8`, volume 96 in the slot 2), with `amb036.snd` in the slot 1, started before the 26 and played through the three (1,006 frames); faded out (`0xAA0` (2, 60)) before the 28 |
| Ryo's memories | 28, 30 to 46, 29 | `bgm120.snd` (`0x3FA8`) in the 28; `tsm006.snd` (`0x12A8`, volume 120) started before the 30 and played through the 17 short cutscenes 30 to 46 (12 to 193 frames, 1,165 in all); `bgm120.snd` again before the 29 |

E.g. the right hand of Lan Di (`SORY`) is shown by `0x0DF` at the frame 65 of the cutscene 19 and is still the detailed hand in the cutscene 5, which only plays motions on it. The packages of the cutscenes of the first block are still loaded when the program loads the pair 24â€“25 before the cutscene 28, so that `OMO` takes the slot 5, the one that the 28 shows.

The prologue can be skipped: a thread started at the start of the map calls `0x050` with -10 every frame (1 when the player presses the button), then fades the screen out (`0x02E`), stops the cutscene (`0x050` with -6) and sets a variable (`var_2E`) to 1. After each cutscene, the program tests that variable (50 times in all) and skips the cutscenes left in the block. No other program calls `0x050` with -10.

### Strings of the code

In version `0x20000`, the code loads the strings of the data with `mov.l @(disp,PC),Rn` (`Dndd`): the 32-bit literal at `(pc & ~3) + 4 + disp × 4` is the offset of the string from `dataStart`. Each function ends with an `rts` (`000B`), followed by its literals. The functions of `scene/01/d000` that load the cutscenes load, in this way, the path of the scene (`/scene/01/D000/`), the name of each PKS of the cutscenes, their `seqdataN.bin` files (e.g. `D0W0` and `seqdata1.bin`…`seqdataC.bin`), the name of the [AFS](AFS) of their voices (`E1020`) and the sound banks of the [AUTH](AUTH#sound-bank) files (`a1_yamaw.snd`, with the music `bgm085.snd` and `battle_1.snd`). The family of PKS `djhn_01`…`djhn_07` and `djhn_mot` is loaded by one function, its `seqdata1.bin`…`seqdata7.bin` by another one, and the bank `a1_yanji.snd` with the AFS `01JUCEA` by a third one.

### Door table

The data of 97 files (96 of version `0x20000` and the bytecode of `scene/03/door`) contains a table with the doors of the map and other models placed with them: a list of models followed by the list of placements. No field of the header points to it; it is preceded by the [door records](#door-records) and the names of its models. It has 1 to 36 models and 1 to 120 placements (`scene/0x/d000`); there are 861 placements in all. The SCN files have the same table, with the records, at the same place of their data.

The `dnoz` maps (`scene/01` and `scene/02`, Sakuragaoka) have no door table: their `map.mt5` and several numbered MAP models are those of `jd00` (the same place), whose doors fill doorways that are empty in them.

| Offset    | Size   | Type             | Name       | Description |
|----------:|-------:|------------------|------------|-------------|
| 0x00      | 16×M   | DoorModel[M]     | models     | Models |
| 16×M      | 36×N   | DoorPlacement[N] | placements | Placements. The list ends where the data is not a valid placement |

#### Door model (16 bytes)

| Offset | Size | Type   | Name      | Description |
|-------:|-----:|--------|-----------|-------------|
| 0x00   | 4    | uint32 | `name`    | Offset of the null terminated name of the model, relative to the start of the chunk |
| 0x04   | 4    | uint32 | `type`    | 0 to 37. 0 for the models that are not doors (44 models); for the doors it is often the number of the `DRnn_` model (2 for `DR02_017`, 15 for `DR15_012`...) |
| 0x08   | 4    | uint32 | `unknown` | `0xFFFFFFFF` for the type 0. For the doors, `0xnn02AB` (*probably* a sound: e.g. `0x1402AB`, `0x1602AB`) in all the models but one (`0x514AB` in `scene/03/door`) |
| 0x0C   | 4    | uint32 | `unknown` | Same as the previous one. For the doors, usually the next number (278 of 283 models: `0x1502AB` after `0x1402AB`, `0x1702AB` after `0x1602AB`); the same number in 4 and the previous one in 1. *Probably* the sounds of opening and closing |

The name is either:

- The name of a model file of the map (MT5 or CHRM, in the [PKF](PKF) of the map, e.g. `mpk00.pkf`): the doors `DR01_011`, `DR15_012`..., the dark boxes behind the doors `DR00_002`..., and other models (`GNKS2STG`, `B010425G`, `B49I2B1G`...).
- The name of a `DefImage` of the [CHRT](CHRT) scripts of the map, which gives the model file: `DOOR` (46 files), `TOKOYA_DOOR`, `AUTO_DOOR`, `SOBA_DOOR`, `DOR1`, `DOR2`, `MS8S_DOOR`. E.g. in `scene/01/daza` the `CHARA.chrt` of `mpk00.pkf` has `DefImage("DOOR") { Image(1, "DR13_010.MT5") }`, and in `scene/01/dpiz` the [CHRD](#chrd--characters) chunk has `DefImage("DOOR") { Image(1, "$DR01_009.MT5") }`.

#### Door placement (36 bytes)

The model is scaled, rotated around the vertical axis and moved to its position, as the nodes of the [MT5](MT5) models. The coordinates are those of the map models and the cameras (Z is not negated as in the [shapes](#shape)). The door models are made around the origin (e.g. the leaves of a sliding door side by side along X, from the floor), and the placed doors fill the doorways of the map models, on the lines of the [COLI](#group) walls.

| Offset | Size | Type     | Name       | Description |
|-------:|-----:|----------|------------|-------------|
| 0x00   | 4    | uint32   | `type`     | 2: door (531 placements). 1: a model that is not a door (330): the dark boxes `DR00` (312) and the objects of `scene/0x/mksg` (18) |
| 0x04   | 4    | uint32   | `model`    | Index of the model in the list of models |
| 0x08   | 12   | float[3] | `scale`    | Scale. Not 1 in 126 placements (e.g. `(0.45, 1, 1)` for a box behind a narrow door) |
| 0x14   | 12   | float[3] | `position` | Position X, Y, Z |
| 0x20   | 4    | int32    | `angle`    | Rotation around the vertical axis in units of 1/65536 of a turn (`0x4000` = 90°). It can be negative (`0xFFFFC001`): 354 placements |

A door and a dark box are often placed together, at the same or almost the same position, with the same angle or with angles 180° apart.

### Door records

Before the door table, the data has the records that the code of the doors keeps of each door, read and written with `0x09A` (ArrayAccess), and the list of the placements of each record. The code receives their addresses with that of the table (e.g. in `scene/01/jd00`: the player `AKIR`, the records, the list, the models and the placements of the table).

```
+---------------------------+
| DoorRecord[R]             |  52 bytes each
| int32 -1                  |  alone (55 files) or the first word of a 52-byte record (42 files)
+---------------------------+
| int32 list[]              |  indices of placements; -1 ends the placements of a record
+---------------------------+
| names of the models       |
+---------------------------+
| door table                |
+---------------------------+
```

The 97 files have 528 records: 1 in the shops (the door seen from inside), up to 65 in `scene/0x/d000`. Each record lists the placements of its door and of its dark box (333 records) or of its door alone (195): e.g. the record 0 of `scene/01/d000` has the placements 98 and 99 (`DR00_003` and `DR28_001`, the door of the jazz bar). 3 records have two doors (in `scene/0x/dmaj`, whose second record starts at the second placement of the first one). 528 of the 531 doors have a record; one door of each `jomo` has none.

The doors that move are characters: when the map starts, the code of the doors creates ten, `dor0` to `dor9` (`0x008`, CreateCharacter), which no [CHRT](CHRT) script declares, and gives them the place, the scale and the model (`0x08F`, CharacterImage) of doors of the table. The function 1 of `ctx[0x30]` with the arguments (3, record, 2) returns the placement of type 2 (door) of a record. Three cutscenes of the `jomo` maps (35, 40 and 41) set them again before they start, with the doors of the records 11, 13, 5, 3, 4, 6, 7, 10, 2 and 0 in this order, and their [AUTH](AUTH) sequence moves `dor0`, the `DR01_015` of the record 11: its first key is less than 4 cm from the placement of the table. The cutscenes 38 (`dor0`) and 39 (`dor4`) of `scene/03/jomo`, which the program doesn't play, also have a door, at the place of one of the table: `dor0` at (16.3, 0, 1.8), as in the cutscene 41 (the record 11), and `dor4` exactly at (21.882, 0, −0.014), the `DR15_026` of the record 2. The number of the character doesn't tell the door: the list above gives the record 2 to `dor8`.

With the arguments (5, &position), the same function returns the index of the character (0 for `dor0`) of the door nearest to a position, among those near the player that have one. The cutscene 36 of `scene/02/jomo` searches so the door at (4, 0, −2.2), a `DR15_026`, and moves its leaf (the node 7 of the model) with `0x0C9` (NodeTransform): 0.75 m to the side at the frame 0, so that Ryo comes in through the open door, and back to its place from the frame 1140 to 1195. The arguments (12) stop the opening of the doors by the code while a cutscene plays, and (1) resumes it.

With the arguments (4, angle), it returns the index of the character of the door near the player (-1 if none); the angle is a float, 1.69 in `scene/02/d000`. Only that map uses it outside the code of the doors to hide one: a thread started before the event of the package `CTERMO1` hides with `0x01F` (CharacterDisplay), every frame, the door near the player if it is the one of the record 25, a `DR13_010` at (−71.768, 0.072, 79.458). In the cutscene of `seqdata3.bin` its place is taken by its two leaves, the characters `DOR1` (`DR07_001`) and `DOR2` (`DR08_001`) of the package `CTERST`, 0.9 m to each side of it, which the sequence turns.

#### Door record (52 bytes)

| Offset | Size | Type      | Name      | Description |
|-------:|-----:|-----------|-----------|-------------|
| 0x00   | 4    | int32     | `first`   | Index in the list of the first placement of the record |
| 0x04   | 4    | uint32    | `state`   | 0 in the files. Flags set by the program: `0x20` the door is open (its [sign](MT5#door-signs) shows OPEN), `0x02` closed by the hours (see below), `0x100` and `0x80` unknown (`0x100` moves the nodes 10 and 5 of the door model 1200 units down when it is clear) |
| 0x08   | 4    | uint16[2] | `unknown` | Two equal or almost equal halfwords: 100 and 100 (469 records), 110 and 110, 101 and 101, 103 and 102... |
| 0x0C   | 16   | uint32[4] | `unknown` | 0 |
| 0x1C   | 24   | int32[6]  | `unknown` | -1 |

The programs open and close the doors of the shops at their opening hours. Each record starts with `state` 0, and the program sets `0x02` in all of them after the first frame. Then a thread checks the hour of the game every minute, for the doors of the area of the map where Ryo is: a door within its hours whose `state` has `0x02` loses it and is opened (`0x20` set), a door outside its hours without `0x02` gets it and is closed (`0x20` cleared). Opening or closing a door that is on screen shows the side of its sign: the program moves the node `0x0D` (OPEN) or `0x08` (CLOSE) of its model 1000 units down with `0x0C9` (NodeTransform) and puts the other one at its place. In `scene/01/d000`, e.g., the records 26, 27, 31 and 38 are open from 10:00 to 21:00, the jazz bar (record 0) and Heartbeats (record 30) from 19:00 to 4:00 and 5:00, Bar Linda... The doors that the program never opens stay closed.

### Jukebox

The program of the 13 bars with a jukebox (`dbhb`, `dgct` and `dsli` of `scene/01`, `02` and `03`, `mfsy` and `mkyu` of `scene/02` and `03`) uses the jukebox as a character: its code has the IDs `JBOX` (the jukebox) and `JCNT` as 4-character literals, next to other character IDs such as `AKIR`, `ASTD` or `MO01`, and its data has strings of the jukebox such as `HMOT_JBX.BIN` and the list of its songs (`bgm045.snd`, `bgm015.snd`...). The jukebox isn't placed by the program nor by the chunks of the file: it is the character `JBOX` of a [CHRT](CHRT) script (`CHARA`) of a [PKF](PKF) of the map folder, with the model of its `DefImage("JBOX")`:

| Maps   | PKF           | Model          | Position                   | Angle |
|--------|---------------|----------------|----------------------------|------:|
| `dbhb` | `jukebox.pkf` | `JUKK202G.MT5` | (4.5, 0, -8.09)            | 0     |
| `dgct` | `mpk00.pkf`   | `JUKK203G.MT5` | (4.3, 0, -0.69)            | 229.99 |
| `mkyu` | `mpk00.pkf`   | `JUKK204G.MT5` | (-79.1523, 0.0007, 46.2496) | -45  |
| `mfsy` | `alpha.pkf`   | `JUKK205G.MT5` | (-29.419, 0, 76.4475)      | 44.99 |
| `dsli` | `mpk00.pkf`   | `JUKK206G.MT5` | (-0.754, 0, -0.086)        | 180   |

The model file is in the PKS of the same name (e.g. `jukebox.pks`). The package that isn't `mpk00` is named in the data of the program: `JUKEBOX` after `scene/01/DBHB` in `scene/01/dbhb`, `ALPHA` after `scene/02/MFSY` in `scene/02/mfsy`. The character is a standing object with a collision: `Image("JBOX")`, `OBJECT`, `FLAGS("DISP")`, `Position`, `Angle` (none in `dbhb`), `SHADOWOFF`, `TinyMot`, and in all but `dsli` `Coli(8)`, `Size(1.0, 1.5, 0.55)` and `Level(1.0)`. The position and the angle are in the coordinates of the map models and the cameras; the model is made around the origin, on the floor, with its front towards -Z at angle 0, and the placed jukebox stands with its back against a wall of the bar.

The same scripts have the characters `JCNT`, `ASTD` and `D_TE` (with `Position(0, 0, 0)`, or without a position in `dgct`) and `YKUR` (the model `YKB_UR.MT5` of the `DefImage("YKB_UDE_R")`, a right arm, placed next to the jukebox). In `mfsy` they are in another package, `alp_juke.pkf` (named `ALP_JUKE` in the program). `scene/03/m3fb` and `scene/03/ma00` also have `JBOX` in their program, but no jukebox character in their folder.

They are the helpers of the close-up where Ryo uses the jukebox. In the program of `scene/01/dbhb`, `game 0x043` attaches `JCNT` and `ASTD` to `JBOX`, and they get a position and an angle relative to it. `YKUR`, `D_TE` and `ASTD` are inactive, and `YKUR` and `D_TE` hidden, until the jukebox is used:

- `ASTD` (no image) is *probably* the place where Ryo stands, about 1.1 from the jukebox: the program reads its position and angle and passes them to the function that moves `AKIR`.
- `YKUR` is attached to `JBOX` and shown in place of `AKIR`, with the motion of the hand, then hidden again.
- `D_TE` is attached to `YKUR` and is the target of the camera 152. It is never shown, although in `dbhb`, `mfsy` and `mkyu` it has the image of the arm.
- `JCNT` (no image) is another point of the jukebox, of unknown use.

## CHRD — Characters

Holds a [CHRT](CHRT) script: the characters and objects of the map, with their models, positions and flags.

| Offset | Size | Type | Name   | Description |
|-------:|-----:|------|--------|-------------|
| 0x00   | 8    | —    | header | [Chunk header](#chunk-header-8-bytes) (`CHRD`) |
| 0x08   | —    | —    | script | `CHRS` block followed by its `STRG` block, exactly as in a [CHRT](CHRT) file. `CHRD.size` = 8 + `CHRS.size` + size of the `STRG` block |

26 files have no characters in this chunk: their `CHRD` chunk, the smallest one (0x4C bytes), holds the [empty script](CHRT#empty-script) `Character('____', 3) { Flags("Kill") }`. 21 of them (`dgct`, `dkpa`, `dmaj`, `drht`, `dsba` and `dsus` of `scene/01`, `02` and `03`, `ydb1` of `scene/02` and `03`, and `scene/03/tery`) have exactly that script; the other 5 (`scene/01/dhqb`, `dslt` of `scene/01`, `02` and `03`, and `scene/03/mb9q`) have the variant `Character('....', 3) { Flags("KILL") }`. All 26 maps have their characters in the script of their base package (see below).

### Characters of the base package

Most map folders have a package named `mpk00` (`mpk00.pkf` and `mpk00.pks`, 96 of the 136 maps). In 87 of them, the [IPAC](IPAC) block of `mpk00.pkf` has a [CHRT](CHRT) script named `CHARA`, with more characters and objects of the map than the `CHRD` chunk: 1294 characters in those 87 scripts, against 395 in the `CHRD` chunks of 110 maps. Counting only the characters with an image, without the flag `SLEEP` and with a position in the scene (no coordinate of ±1000 or more), there are 490 in the `CHARA` scripts of 63 maps and 242 in the `CHRD` chunks.

The positions are in the coordinates of the map models and of the cameras, as those of the `CHRD` chunk. In `scene/01/dslt` (a slot machine hall), the `CHRD` chunk is the empty script and the `CHARA` script has the 38 characters of the map: `AKIR`, the slot machines `SLT1` to `SLTG` (all with the model `$SLT02LWX.MT5`) placed in rows along the walls (e.g. `SLT1` to `SLT4` at x = 0 and z from -6.9 to -4.65, at angle 90, and `SLT5` to `SLT8` at x = 5.7, at angle -90), the ceiling fans `FAN1` to `FAN4`, `DRAM` (`$DRM02S2G.MT5`, a set of reels), `RMP1` to `RMP3`, `RMPY`, `RMPR` and `RMPG` (`RAMP`, *probably* lamps), and others. `SLTM` (`$SLT02HXG.MT5`) is placed at (0, -10, 0), under the floor.

Ryo (`AKIR`) has the image `YKB_M`, his body, but only 3 of the 136 map folders have its model: `YKB_M.chrm` in the `mpk00` of `dgct`, `dhqb` and `dkpa` of `scene/01`, with the other parts of Ryo (`YKB_B`, `YKB_F`, the hands `YKB_TL` and `YKB_TR`, the arms `YKB_UL` and `YKB_UR`). The other maps reference `YKB_M` without the model, e.g. `scene/01/daza`, whose `mpk00` only has the arms. The model of the body is in the model folder of each scene, `scene/01/model/chara/ykb_m.mt5` (also in `scene/02` and `scene/03`), and in `misc/coldinit/YKB_M.chrm`.

Other characters also reference models that are only in that folder. In `scene/01/jd99`, which has no packages, the `CHRD` chunk has `AKIR` and `TAXI`, an `Object` with the image `@C85N310G.MT5`, *probably* the taxi: the map folder only has the map models, and the model is `scene/01/model/chara/c85n310g.mt5`.

Not every character of the script is in the map when it is loaded:

- Many have the flag `SLEEP` and no position, e.g. the 6 objects of `scene/01/dbhb` (`SHAKER`, `GLASS`, `SAKE_SET`...). Others have `SLEEP` and a position in the map, e.g. `TAXI` of `scene/01/jd99` at (10.9, -0.1, -2.6).
- Many wait off the scene, e.g. most characters of `scene/01/dcbn`, at (0, 0, -1000). Some wait at positions below 1000, outside the map models: `ZASI` of `scene/01/daza` has a single `Position(300, 0, 0)`.

### Characters of the other packages

Other packages of the folder have their own `CHARA` script, with the characters of other situations of the map: `scene/01/d000` has 17 more (`yoru`, `omg`, `yq14`, `buss`, `auth`...), `scene/01/dcbn` has `dcb0` to `dcb4`, and some bars have the [jukebox](#jukebox) in another package (`jukebox`, `alp_juke`). The data of the [scene program](#scn3--scene-program) usually has their names in uppercase (`COMMON01`, `NINJIN`, `DCB0`...): *probably* the program loads them when needed. The package `shuki` of `d000` has the shutters and the insides of the shops seen from the street, sleeping and without position: their places and their opening hours are in [CYCLEMAN](CYCLEMAN#shut--shops-seen-from-the-street).

The Hazuki house (`jomo` of `scene/01`, `02` and `03`) has no `CHARA` script in `mpk00`, which only has the map models (`MAP.MAPM` to `MAP08.MAPM` in `mpk00.pks`). The furniture parts that open are in the `CHARA` script of `common01`, `common02` or `common03` (141 characters, the models in the PKS of the same name), as objects with `Flags("SLEEP")`, a first `Position(0, 0, -1000)` and a second `POSITION` and `ANGLE` in the map:

| Characters        | Models                                   | Position (scene/01) | Object |
|-------------------|------------------------------------------|---------------------|--------|
| `DDR1`, `DDR2`    | `REIO101G`, `REIO102G`                   | (12.81, 1.55 and 0.62, -1.8), -90 | Upper and lower doors of the fridge |
| `ATS1` to `ATS7`  | `TANM4w3G` (4), `TANM4w4G` (2), `TANM402G` | x 18.02 to 18.59, z 2.44 | Drawers of the chest of Ryo's room |
| `AKD2` to `AKD4`  | `DESM402G` (2), `DESM403G`               | (16.87, 0.1 to 0.56, 3.77), 90 | Drawers of Ryo's desk |
| `ITS1` to `ITS7`  | as `ATS1` to `ATS7`                      | x 20.26, z -4.15 to -3.58, -90 | Drawers of the chest of Iwao's room |
| `IKD1`, `IKD2`    | `HIKW101G`                               | (20.35, 0.24, -2.26 and -2.55), -90 | Drawers of Iwao's room |
| `BMB1` to `BMB5`, `BMBO` | `BUTM401G` to `BUTM403G`, `BUTK300G` | x 2.63 to 2.69 | Drawers and doors of the Buddhist altar |
| `D1C1` to `D1C4`, `IMC1` to `IMC4` | `CHDS500G`, `CHSS500G`, `CHSS501G` | x 12.89 and x 14.15 | Doors and drawers of two cupboards |
| `DND1`, `DND2`    | `TUDT202G`, `TUDT203G`                   | (11.92, 1.92, -4.84) | Doors of a wall cupboard of the kitchen |
| `itbL`/`itbR`, `btbL`/`btbR`, `ktbL`/`ktbR` | `TNBR102G`, `TNBR101G` | y 2.2 | Left and right doors of the upper closets |

The same script has other objects of the house (the lamps `LGWS2nnG`, the telephone `TEL_`, clocks, pictures, futons, a radio cassette...) and the `DefImage` of the doors of the door table (`DR15_026`, `DR23_000`, `DR01_015`...). Some objects have positions near the origin, e.g. `pwkm` (`WALKMAN`) at (0.02, 0.01, -0.2) and `IDEN` at (0, 0.05, -0.2): *probably* relative to something that holds them. The package `ninjin` of `scene/01/jomo` has a meal for two (rice `GOHR`/`GOHI`, miso soup `MISR`/`MSOI`, chopsticks `HSR1`/`HSR2` and `HSI1`/`HSI2`, the carrots `NINJ`...) on the table at about (10.7, 0.75, -2.5).

The characters with a place in the map whose `Flags` have no `DISP` are hidden until the program shows them (CharacterDisplay, `0x01F`), in two ways. The IDs of the furniture (444 characters over the 136 maps) are in lists of the data of the program, e.g. one per room in `jomo`. The IDs of the others (about 50, most of them in `jomo`) are only in the calls: objects of one scene. The bed of Ryo has one of each: `FUT2` (`FUTS302G`), the quilt of the made bed, is in the list of his room, and `FUT1` (`FUTS301G`), at the same place, is only shown by the end of the scene where he wakes up, which hides `FUT2`. During the cutscene 16, where Ryo lies dressed on the bed, there is no quilt: the program moves `FUT2` to Y = -10 before it, and back after it.

Some packages define the same character IDs as another one: they are *probably* alternatives, of which the program loads one. `dcb0` to `dcb4` of `dcbn` and `mky0` to `mky4` of `mkyu` share their 20 IDs (`cnc1`..., `mnc1`..., objects waiting at (0, 0, -1000) with a different image in each package, e.g. `mnc1` has the image `mnc1`, `mnc8`, `mncc`, `mncg` or `mnck`), and `pk_box` and `pk_box2` of `scene/03/ma00` and `mfsy` share the boxes `BOX1`, `BOX2`... (images `BOX_M` and `BOX2_M`). Fewer IDs are shared elsewhere: `HAUK` in `mpm1` and `mpm2` of `jhd0`, `SINF` in `bebf` and `houmon` of `scene/02/jomo`, and the can `CAN1` in `coke`, `fatg`, `fato` and `sprt` of `d000` (`COKS520G`, `FAGS520G`, `FAOS520G`, `SPRS520G`, one per drink).

## ECAM — Cameras

A list of fixed or animated cameras, each one with a 4-digit ID. The game files have 4924 cameras, 1 to 261 per file. The chunk header is followed by the cameras, one after the other, until the end of the chunk.

### Camera

| Offset | Size | Type    | Name    | Description |
|-------:|-----:|---------|---------|-------------|
| 0x00   | 4    | char[4] | `id`    | Camera ID: 4 ASCII digits (`0000`, `0101`, `5010`...) |
| 0x04   | 4    | uint32  | `size`  | Size of the camera in bytes, from `id`. The next camera starts at `offset + size` |
| 0x08   | 4    | uint32  | `flags` | Bit `0x20`: there is a roll curve. Bit `0x40`: there is a field of view curve. Bit `0x400000`: [transition from the current camera](#transitions-from-the-current-camera). The rest of the bits (`0x80` and the higher bits: values such as `0x197660`) are unknown. The usual values of the low byte are `0x60` (4381 cameras), `0x40` (409) and `0x00` (134) |
| 0x0C   | —    | —       | curves  | 6 to 8 curves, with the same format as the [curves of AUTH](AUTH#animation-curves): `uint32 count`, `float times[count]`, `float values[count]`, `float tangents[count]` (`4 + 12 × count` bytes) |

| Curve | Present          | Description |
|------:|------------------|-------------|
| 0–2   | Always           | Position X, Y, Z |
| 3–5   | Always           | Target X, Y, Z (the point the camera looks at) |
| next  | If `flags & 0x20` | Roll in degrees, as in [AUTH](AUTH): a positive one turns the picture clockwise (usually 0) |
| next  | If `flags & 0x40` | Horizontal field of view in degrees, as in the [AUTH cameras](AUTH#acam--camera) (usually 60) |

Most cameras have curves of one key (a fixed camera). The camera of the `ACAM` chunk of [AUTH](AUTH) has the same curves, with the value `0x61` in the place of `flags`.

### Transitions from the current camera

Bit `0x400000` of `flags` is set in 362 cameras, always together with bit `0x200000` (neither appears without the other). In all of them every key at time 0 has the value 0, even in the field of view curve: the keys at time 0 are *probably* a placeholder of the camera at the start, and the camera is a transition from the current one to the values of the last keys. The roll and field of view curves often have no key at time 0, only one key at the end (for example cameras `0150` and `0151` of the shops `dbhb`, `dgct`, `dsli`, `mfsy` and `mkyu`: one key at 1 s with a roll of 5 and a field of view of 15). A few curves have only the placeholder key (the target of camera `7211` of `dgct` and `mkyu`, all the curves of cameras `1100` and `1200` of `scene/02/d000`).

The values of the transitions depend on bit `0x200` (see [Cameras near the origin](#cameras-near-the-origin)): 189 of the 203 transitions with it stay within 5 units of the origin (142 of 156 in the maps with a camera beyond 30 units), and only 32 of the 159 without it (3 of 63 in those maps). The transitions without bit `0x200` end at a place of the map; those with it *probably* end at a place relative to a character.

### Cameras near the origin

Bit `0x200` (almost always together with bit `0x2000`) is set in many cameras whose values stay near the origin, even in maps whose other cameras are 100 or more units away. In the maps with a camera beyond 30 units, 985 of the 1200 cameras with bit `0x200` stay within 5 units of the origin, against 24 of the 1087 cameras without it. Those positions are *probably* relative to a character or an object, not to the map. Cameras `0150` to `0152` of the shops are an example: their targets are about 0.25 units from the origin, with a field of view of 15 (a close-up). The 13 files that have them (`dbhb`, `dgct`, `dsli`, `mfsy` and `mkyu`) are the bars with a jukebox, and their [scene program](#scn3--scene-program) contains the strings `JBOX` and `JCNT`: they are *probably* the cameras of the jukebox, relative to it or to Ryo in front of it. Its position isn't in the chunks of the file but in a CHRT script of the map folder (see [Jukebox](#jukebox)); only `scene/03/m3fb` and `scene/03/ma00` also contain `JBOX`, without these cameras.

The [scene program](#functions-of-the-game) shows the cameras with the function `0x011` (MapCamera), the camera ID as a number and two character IDs or 0. Its 3,011 calls with a constant ID show 2,056 of the 4,924 cameras (the other 4 show the camera 0 of `scene/03/mfsy`, which has none). The relative cameras are shown with a character: 963 of the 1,139 calls that show a camera with bit `0x200` give a constant character ID (e.g. `AKIR`, Ryo, for the camera `2900` of `scene/01/d000`; `TBOX` for the cameras `6228` to `6234` of `jd00`), most of the others an ID computed at run time, while only 111 of the 1,868 calls for the other cameras give one. The jukebox camera `0152` of `dbhb` and `dgct` is shown with `D_TE`, a character of the scripts of the jukebox.

## LGHT — Lights

The chunk contains 1 to 17 inner `LGHT` chunks (74 files have one, 26 have two), one after the other. Each one is a group of lights: the program of the map chooses the group that lights the map with the game function `0x10F` (LightGroup), by its number, and changes the lights of the group with `0x066` (LightControl) and the ambient color with `0x064` (AmbientColor). One file (`scene/03/mb9q`) has bytes `0xFF` after its inner chunks, up to the end of the outer chunk. Most of the values of the lights are **half floats** (IEEE 754 binary16).

### Inner LGHT

| Offset | Size  | Type     | Name      | Description |
|-------:|------:|----------|-----------|-------------|
| 0x00   | 8     | —        | header    | [Chunk header](#chunk-header-8-bytes) (`LGHT`) |
| 0x08   | 4     | float    | `unknown` | 1.2 or 1.1 |
| 0x0C   | 2     | uint16   | `count`   | Number of lights |
| 0x0E   | 2     | uint16   | `mode`    | 3 in the 18 groups 0 of the exteriors (`d000`, `jd00`, `jomo`, `ju00`, `mfsy`, `mksg`, `mbqc`...), 2 in the 99 of the other maps (the shops, the houses, but also `jhd0`), 1 in 5 (`op02`, `yd01`, `m3fb`, `ma00`, `msbs`). LightGroup gives it to the graphics library (`0x0C0EB920`: 1 keeps only the light 0) and sets a flag of the game (`0x0C299184`) when it is 3, which makes the code at `0x0C0EBB20` pick the 16 lights nearest to the camera, up to 60 units away; the setup of the map clears that flag after its LightGroup of the group 0 (`0x0C0EC140`). The light of the hour and the weather is not given by the mode but by the [weather module](#sky), to the light 0, which is off in the groups of mode 3: they are the lamps of the night. The programs choose them from 19:00 to 6:00 (`ju00`) or 6:59 (`d000`), and put the sun in their place with `0x062` (LightsReset) the rest of the day |
| 0x10   | 8     | half[4]  | `ambient` | The ambient color: 0.3, then red, green and blue (0.3 for the 4 values in most chunks). The game replaces the first value by the luminance of the color (0.3 × red + 0.59 × green + 0.11 × blue); `0x064` (AmbientColor) takes the 4 values in the same form |
| 0x18   | 32×N  | Light[N] | lights    | `count` lights |
| —      | —     | —        | unused    | In 11 chunks the size is bigger than `0x18 + 32 × count`. The rest is unused: zeros, `0xFF` bytes or leftover lights |

### Light (32 bytes)

| Offset | Size | Type    | Name        | Description |
|-------:|-----:|---------|-------------|-------------|
| 0x00   | 2    | uint16  | `id`        | Number of the light: the game keeps the lights of the group by it, and `0x066` (LightControl) changes the light of that number. The light 31 is the [light of the characters](#lighting) |
| 0x02   | 2    | uint16  | `on`        | 1 (2728 lights) or 0 (334). The light is switched on (`0x065`, LightEnable, changes it): the group 1 of `scene/02/toki`, the vision of its cutscene, has the lamps 1, 2, 3 and 16 of the group 0 at 0 and only its blue light 4 at 1 |
| 0x04   | 2    | uint16  | `flags`     | The type of the light in the low bits (2 directional, 3 point, 4 spot) and the bit `0x08` of the lamps that `0x170` bakes in the map: 11 (1680), 3 (1151), 2, 4, 12 or 10. `0x066` operation 0 sets it |
| 0x06   | 6    | half[3] | `color`     | Red, green and blue, from 0 to 1 |
| 0x0C   | 2    | half    | `intensity` | The intensity: usually 1 (0.5 to 1.3); 0 is read as 1. A few are negative and take light away (e.g. the spot light 1 of the group 3 of `jomo`, the room of Ryo). `0x066` operation 4 sets it |
| 0x0E   | 2    | half    | `range`     | The distance where the light ends: usually 2 to 6. The game keeps it with its square and its inverse. See [lighting](#lighting) |
| 0x10   | 2    | half    | `full`      | The part of the range that the light lights fully, usually about 0.65 (65% of it); the game keeps it with `1 / (1 - full)`, and the eighth power of `range × full` for the falloff of the light (see [lighting](#lighting)) |
| 0x12   | 6    | half[3] | `position`  | Position X, Y, Z. Y is the height, usually 1 to 4 |
| 0x18   | 6    | half[3] | `direction` | `(0, -1, 0)` (pointing down) in 2776 of 3062 lights. Where a directional light goes, but the opposite of where a spot light goes: most of the spot lights are at the ceiling with `(0, 1, 0)` |
| 0x1E   | 2    | uint16  | `angle`     | Angle from the axis of a spot light to its border, in units of 1/65536 of a turn: `0x071C` (10°) in 2922 lights, 9° to 60° in the spot lights |

### Lighting

The game lights the vertices of the models (the maps and the characters) with the group of lights chosen by the program (vertex lighting code at `0x0C1F3AA0` in `1ST_READ.BIN` PAL, with a table of lights of `0xB0` bytes at `0x0C22FBA8`):

- Each point light (type 3) lights a vertex by the cosine of the angle between its normal and the direction to the light, times the color and the intensity of the light. It lights fully up to `range × full` from its position, then as `(range × full / distance)^8`, and not at all from `range` on. The vertices facing away from the light aren't lit by it. Type 2 is a directional light (along its `direction`), without range: 61 of the lights that are on in the files, some with a negative intensity or a dark color.
- A spot light (type 4, 24 different ones on in the files) lights as a point light, by `(cos a − cos angle) / (1 − cos angle)`, where *a* is the angle between its axis (the opposite of `direction`) and the direction from the light to the vertex, and nothing out of its cone.
- The [weather module](#sky), while it runs, writes every frame the direction and the color of the light 0, and also its intensity and the ambient light unless the operation 25 stops it, whatever the group is. The program stops the module (operation 2) before setting a light 0 of its own, as in the ending of `scene/03/mend`.
- The sum of the lights is limited to 0 to 1 (255) in each component, then added to the ambient color, saturating at 1: the lights that take light away don't darken the ambient light. The result multiplies the texture and the base color of the polygons ([MT5](MT5#colors-8-bytes)). As only the vertices are lit, a big triangle whose corners are out of the range of a light stays dark, even if the light is in front of it (e.g. the containers of `scene/03/mfbt`).
- The triangles of strips with vertex colors (`0x001A`, `0x001C` of [MT5](MT5#face-data)) aren't lit: their colors are used as they are. Most of the maps have none: e.g. 212 of the 222 strip chunks of `scene/02/toki/map.mt5` have no vertex colors, so the room is dark away from its lamps (ambient 0.21, 0.17, 0.12).
- The light 31, a white directional light (type 2, intensity 1) switched off in 91 groups, is the light of the characters. The models of the map aren't lit by it.

#### The night of the exteriors

At night the programs of the exteriors choose the lamps with LightGroup and call `0x170` (-1, 1) just after it: the game adds once, to the color of every vertex of the MAP models, the ambient color of the group and all its lamps with the bit `0x08` of `flags` (`0x0C131394`, by vertex as above), up to the 123 of `scene/03/nbik` and the 97 of `d000`. Nothing else lights those models until `0x170` (-1, 0). The characters, and the maps without baked lamps, are lit every frame by the 16 lamps nearest to the camera, over the ambient light that the [weather module](#sky) gives every frame, or the one of the group if the module doesn't run (`nbik`) or doesn't give it (operation 25).

`d000` and `mksg` play a cutscene when the clock gets to 19:00 with the map open: those of `YORU` and `NIGHT`. They light a map without baked lamps, so that they can change: `NIGHT` puts the intensity of the lamps 4 to 11 at 0 with LightControl, and a thread raises it, some lamps before others. The programs bake the lamps after it.

With `0x1C9` a person (the objects don't change) is drawn with the light 0 and its own light only. The light 0 comes down at 45 degrees from beyond the character towards the camera, whatever the hour. Let *d* be its distance to the nearest lamp (of the lights 1 to 27 that are on), and *w* 1 up to `range × full` and `(1 − (d − range × full) / (range − range × full))^4` from there to `range`, 0 beyond it. The color, the intensity and the direction of the light are those of the lamp (towards the character) by *w* plus those of the light 0 (its intensity by 1.5) by 1 − *w*, and the ambient light is multiplied by 1.25. The interiors of `scene/03/mfsy` (`MARU`) and `scene/03/tery` (`TER2`) also play cutscenes with it.

With `0x1AD` a MAP model is drawn with the light 0 only, with the ambient light and the intensity of the weather module, which keeps them even if the program doesn't let it set them in the scene (`0x0C228058`, `0x0C22805C`). It lights so what is outside of an interior, seen through its windows and doors: e.g. the slot 1 of `jomo`. A model with its lamps baked by `0x170` isn't lit by it.

#### Light of the characters

The game lights each character with a light of its own (its component `REFB`; code at `0x0C145296` of `1ST_READ.BIN` PAL). Before drawing the character, it starts the light 31 again (`0x0C0EB8B4`: intensity 1, whatever the group gives it, even if the group doesn't have it), gives it the color and the place for this character (`0x0C1450E0`) and switches it on; after drawing it, it switches it off. If the group has the light 31 already on, nothing of this is done. So the faces seen by the camera are lit even far from the lamps (e.g. Ryo in the cutscene of `seqdata0.bin` of `scene/02/toki`).

A character has the light if its script has the command [`RefBoard`](CHRT) (persons and objects, e.g. the alarm clock `TOKE` of `jomo`), or if it is created by the operation 5 of `0x19D` (ItemModel). The persons (`Human`) without `RefBoard` have the component with the light off: the program can switch it on.

| Function | Arguments | Description |
|----------|-----------|-------------|
| `0x105` CharacterLightsEnable | on | 0 leaves all the characters without their light |
| `0x10B` CharacterLightColor | &color | The color of the characters without their own: 4 floats, the last 3 the red, green and blue. 0.3 gray at the start (set at `0x0C144A34`) |
| `0x15B` CharacterOwnLightColor | character, &color | The color of a character, e.g. (0.16, 0.12, 0.2) in the night of the dojo of `op00`. The components below 0.00001 are 0 (e.g. the −0.2 of `TERY` in `scene/03/mfbt`) |
| `0x16B` CharacterOwnLight | character, on | Switches the light of a character on (1) or off |
| `0x1A0` CharacterLightMode | character, mode, &angle | The mode of a character (0: of those without their own), with an angle (`0x10000` = 360°, NULL: 0) |

After `0x15B`, `0x16B` or `0x1A0`, a character uses its own color, mode and angle instead of those of the others. Its own color is black until `0x15B` gives it, unless `0x1A0` was the first one: then it is the color that the others have.

| Mode | Light |
|-----:|-------|
| 0 | Directional, from the camera to the head of the character (the place of the character if it isn't a person) (`0x0C144CD8`) |
| 1 | Directional, from the camera turned by the angle around the point it looks at, at the height of this point, to the head (`0x0C144BAE`) |
| 2 | As 1, by an angle computed from where the head looks (`0x0C144FB4`): 0 if it looks at the camera or away from it, up to 45° when it is seen from its side, away from where it looks |
| 3, 4, 5 | As 0, 1 and 2, but a point light at 0.4 of the head in that direction, of range 1.5, full up to 0.375 (`0x0C144EA0`, `0x0C144D66`) |

The programs of `op00` use the modes 2, 3 and 5; e.g. in its cutscene 23, Iwao has the mode 3 up to the frame 177 and then the mode 5.

## COLS — Collisions and areas

The chunk header is followed by 1 to 3 blocks with a 4-digit ID (`0000`, `0001`...). 80 files have one block. After the blocks there are 8 (93 files) or 12 (7 files) zero bytes, up to the end of the chunk.

### Block

| Offset | Size | Type     | Name     | Description |
|-------:|-----:|----------|----------|-------------|
| 0x00   | 4    | char[4]  | `id`     | Block ID: 4 ASCII digits |
| 0x04   | 4    | uint32   | `size`   | Size of the block in bytes, from `id` |
| 0x08   | —    | Group[6] | groups   | Always the 6 groups `COLI`, `HGHT`, `EVNT`, `UNDU`, `SOND` and `PROP`, in this order. A group can be empty |
| —      | 8    | uint32[2] | —       | Always 0 |
| —      | 24   | int32[6] | `grids`  | Offset of the grid of each group (same order), from the end of this table; -1 if the group has no grid (always for the empty groups) |
| —      | —    | Grid[]   | grids    | The grids of the groups, in the same order |

### Group

| Offset | Size | Type    | Name   | Description |
|-------:|-----:|---------|--------|-------------|
| 0x00   | 4    | char[4] | `id`   | `COLI`, `HGHT`, `EVNT`, `UNDU`, `SOND` or `PROP` |
| 0x04   | 4    | uint32  | `size` | Size of the records in bytes, **header not included** (0 for an empty group) |
| 0x08   | —    | —       | records | Records, one after the other. Each record is a prefix that depends on the group, followed by a shape |

| Group  | Meaning | Prefix | Description |
|--------|---------|--------|-------------|
| `COLI` | COLIsion | `uint32 type` (0, 9, 100, 1, 10, 7, 200...) | Collision walls and obstacles |
| `HGHT` | HeiGHT | `float height` | *Probably* areas with a different floor height (-1.8, 5.4...) |
| `EVNT` | EVeNT | `uint32 unknown` (`0xFF`, `0x100FF`, `0x40001`, `0x40002`...) | *Probably* event areas |
| `UNDU` | UNDUlation | `float heights[4]` | Sloped floor ("undulation"): *probably* the height at each corner of the shape (the fourth one is usually 0 for triangles) |
| `SOND` | SOuND | `uint32 unknown` | *Probably* sound areas |
| `PROP` | PROPerty | `char[4] type` + `uint32 unknown[4]` (20 bytes) | Areas with a property: `CAM2` (609), `STIR` (260), `WALK` (129), `CAM3` (127), `CNT0` (98), `PRIV` (45), `INSH` (39), `CAM1`, `TALK`, `STOP` |

### Shape

All the coordinates are in the horizontal plane (X, Z). Z has the opposite sign to the Z of the map models, the cameras and the lights: a shape point `(x, z)` is at `(x, -z)` in the map (the collisions follow the walls and streets of the models when Z is negated).

| Offset | Size | Type   | Name   | Description |
|-------:|-----:|--------|--------|-------------|
| 0x00   | 4    | uint32 | `type` | Type of shape (see below) |
| 0x04   | —    | —      | data   | Depends on the type |
| —      | 4    | uint32 | —      | `0xFFFFFFFF`: end of the shape |

| Type | Data | Shape | Count |
|-----:|------|-------|------:|
| 0    | `float x, z` | Point | 9 |
| 1    | `float x1, z1, x2, z2` | Segment | 4375 |
| 2    | `uint32 n` + `n × (float x, z)` | Polyline | 2234 |
| 3    | `float radius, x, z` | Circle | 874 |
| 4    | `3 × (float x, z)` | Triangle | 1935 |
| 5    | `float x, z, ax, az, bx, bz` | Rectangle: *probably* the center and two half axes (the two vectors are perpendicular in 95% of the rectangles) | 3610 |
| 6    | `uint32 n` + `n × (float x, z)` | Polygon | 3284 |

### Grid

Divides the area of a group in cells, and lists the records found in each cell.

| Offset | Size  | Type     | Name      | Description |
|-------:|------:|----------|-----------|-------------|
| 0x00   | 4     | char[4]  | `id`      | Name of the group in lower case: `coli`, `hght`, `evnt`, `undu`, `sond` or `prop` |
| 0x04   | 4     | uint32   | `size`    | Size of the grid header without `id` and `size`: always `0x40` |
| 0x08   | 4     | uint32   | `cells`   | Number of cells: `columns × rows` (1, 4, 16, 256...) |
| 0x0C   | 4     | uint32   | `columns` | Number of cells in X |
| 0x10   | 4     | uint32   | `rows`    | Number of cells in Z |
| 0x14   | 16    | float[4] | `bounds`  | *Probably* the limits of the area (minimum X, maximum X, minimum Z, maximum Z) |
| 0x24   | 16    | float[4] | `unknown` | *Probably* sizes of the cells (e.g. `7, 6, 7, 6`) |
| 0x34   | 4     | float    | `unknown` | Always 1 |
| 0x38   | 16    | int32[4] | `unknown` | The first two are always -1; the others are 0, -4, or values such as 8, 12, 24 |
| 0x48   | —     | —        | cells     | For each cell, a list of `uint32` offsets of the records of the group (from the group header) that are in the cell, ended by `0xFFFFFFFF` |

## SNDD — Sound banks

A list of commands that end with a 0. The commands load the [SND](SND) sound banks of the map in numbered slots (0 to 7). `FREE` frees a slot.

| Command | Size | Arguments | Description |
|--------:|-----:|-----------|-------------|
| 0       | 4    | —         | End of the list |
| 1       | 24   | `uint32 slot`, `char[16] name` | Loads the bank `name` (`bgm087.snd`, `amb028.snd`, `f1tomato.snd`...) in `slot`. `FREE` empties the slot, and `SELECT` is found twice |
| 2       | 16   | `uint32 command`, `uint32 slot`, `uint32 value` | *Probably* plays the music of the map: the first argument always has `0xA8` in its low byte (`0x3FA8` in 83 of 91 commands), as the [sound commands](#sound-commands) that play a music sequence; the third one is 80 to 127 (*probably* the volume of the slot, as `0x4A0`) |
| 3       | 16   | `uint32 command`, `uint32 slot`, `uint32 value` | The fade in of the music of the slot: the first argument is always `0x9A0`, the [sound command](#sound-commands) also given by the programs; the third one is 15 or 30 |

5 files (`d000`, `mksg`, `ms08`) also have conditions, nested one in another:

| Command | Arguments | Description |
|--------:|-----------|-------------|
| `0xFFFFFFFF` | `uint32 values[]` | A condition, up to the next `0xFFFFFFFE`, which gives where to go on if it is false |
| `0xFFFFFFFE` | `uint32 size` | Goes on `size` bytes after the offset of `size`. After a condition, only if it is false; alone, always (at the end of the commands of a condition, over those of the opposite case) |

| Values | Condition |
|--------|-----------|
| `19, operation, 16, number` | The month (1 to 12) compared with the number |
| `20, operation, 16, number` | The day of the month |
| `6, 17, number` | *Probably* a [flag of the game](#flags-of-the-game) (260 and 913 in `mksg`, 500 in `ms08`) |

The operations found are 0 (equal), 1 (less than or equal) and 4 (greater). The meaning of the date is that of the function `0x3898E` of the program of `d000`, which loads the same banks by the same dates with `0x0F3`: the ambient sound of the slot 1 is `amb050.snd` from 15 to 18 December, `amb051.snd` from 19 to 23, `amb022.snd` on 24 and 25, `amb052.snd` from 1 to 5 January, and `amb021.snd` the other days.

## FOG — Fog

Contains one set (78 chunks) or two sets (2 chunks, size `0xA8`: `scene/02/mksg` and `scene/03/mfbt`) of three chunks `DEMO`, `FOG ` and `BACK`, each one with a [chunk header](#chunk-header-8-bytes). The 80 `FOG ` chunks are in 78 files: `daza` of `scene/01` and `scene/02` have two identical `FOG ` chunks of 0x58 bytes.

| Chunk  | Size | Data | Description |
|--------|-----:|------|-------------|
| `DEMO` | 0xC  | `uint32` | Unknown. Always 1 |
| `FOG ` | 0x1C | `float near`, `float far`, `float density`, `uint32 color`, `uint32 enabled` | The fog, as `0x049` (Fog) sets it: the distance where it starts and where it is complete (e.g. 0.1 and 150), its density (0 to 1.06: 0 for none in `drme`) and its color (ARGB, the alpha ignored, e.g. `0xFF605010`); it grows with the logarithm of the distance (see `0x049`). The last value, always 1, enables it (`0x04B`). The default values are `20, 800, 1, 0xFFFFFFFF` |
| `BACK` | 0x28 | `uint32 colors[4]`, `uint32 clear`, `uint32`, `uint32 flag`, `uint32` | The 4 colors of the background of the [sky](#sky) (ARGB, as `0x06F` sets them), then the color that the screen is cleared with instead of the first pixel of the sky (always 0, black), a value 0 or 1 that `0x128` doesn't read, the flag that uses the clear color (always 0: the clear color is set but not used), and a value at 0 given to the code of the sky (`0x0C09B3AC`) |

The fog applies to the polygons whose TSP instruction word has the fog bits (22 and 23) at 0: nearly all those of the [models](MT5), and the surfaces of water with their foam and their wake (`0x163`), but not the particles (the bits are 2).

The Steam version computes the fog at the vertices, in its shaders, from the same values but with another index of the table: `x = (d - start) / (end - start) × end`, between 1 and 256, instead of `end / d`. The fog is `(entries - 127 + 16 × log2(x)) / entries × density`, where `entries` is 128 when the start is nearer than 1 / 256 of the end, else `16 × log2(end / start)`. So with a start of 0.1 the fog is about `log2(d) / 8 × density` whatever the end: at 11 meters with an end of 1400 and a density of 1.3 (the end of the ending of `scene/03/mend`) it is 0.56, and 0.17 in the Dreamcast version. It has no limit: over 1 (with a density over 1) the color goes past the color of the fog. A fog of color `0x000000` isn't drawn. In `MFSY`, the fog from 40 to 60 is replaced by one from 20.25 to 200, with 800 instead of the end in the product of `x`.

The game applies a set with the function `0x128` (FogSet), by its number: 71 programs apply the set 0 of their map, 85 times (the shops, the houses and other interiors, which also stop the [weather module](#sky) from setting the fog, with `0x175` operations 23 and 25 at 0), and `scene/02/mksg` also its set 1. `djaz` and `ju00` have a chunk that their program doesn't apply: `ju00` sets its fog with `0x049` instead.

## SCEX — Cutscenes

Contains `TRCK` chunks: [AUTH](AUTH) cutscenes, with their `ASEQ`, `ACAM`, `AMOV` and optional `ASTR` chunks. `scene/01/op00` also has two `MLWD` chunks of 0x2C bytes, unknown, between the `TRCK` chunks (after the 10th and the 22nd). An `SCEX` chunk can be empty (size 8): `jabe` of the three discs and `scene/03/tery`.

The game files have 259 `TRCK` chunks in 18 files, but 74 of them are empty: only the 8-byte header (`TRCK`, size 8), with no `ASEQ`. They are only found in the three `jomo` files (the Hazuki house), which have 49 `TRCK` chunks each, empty or not, as if each disc filled its own cutscenes in a table of 49:

| File | `TRCK` | Cutscenes | Empty |
|------|-------:|----------:|------:|
| `scene/01/jomo` | 49 | 21 | 28 |
| `scene/02/jomo` | 49 | 30 | 19 |
| `scene/03/jomo` | 49 | 22 | 27 |
| `scene/01/op00` | 47 | 47 | 0 |
| `scene/03/nbik` | 23 | 23 | 0 |
| `scene/01/op02` | 7 | 7 | 0 |
| `scene/02/arar`, `scene/03/dxms` | 5 | 5 | 0 |
| `scene/02/gmct` | 4 | 4 | 0 |
| `betd` (3 discs), `scene/01/tatq` | 3 | 3 | 0 |
| `scene/01/yq14`, `scene/02/dski`, `scene/03/msbs`, `scene/03/ydma` | 2 | 2 | 0 |
| `scene/03/arar` | 1 | 1 | 0 |

The empty chunks are scattered among the others (e.g. `scene/01/jomo` starts with two empty chunks, then a cutscene, two empty chunks...).

The chunk `n` is the cutscene of the slot `n` of the [table of cutscenes](#table-of-cutscenes) of the game, which the [scene program](#scn3--scene-program) plays by its number. The programs of the three `jomo` files play the same constant slots, some of them empty in some discs (e.g. 10 and 13, empty in `scene/01/jomo` and not in `scene/02/jomo`). The programs can also load other cutscenes, AUTH files of the packages of the map, in the slots of the table.

### The map of scene/01/op00

The folder of `scene/01/op00` (the prologue, 47 cutscenes) has no model of the map: its map and its characters are in `op00/op99.afs`, an [AFS](AFS) without [IDX](IDX) whose 32 entries are 16 pairs of a [PKF](PKF) (the textures and a `CHARA.CHRT`) and a [PKS](PKS) (the models). The program of the file names them by the AFS and the indices of each pair (`OP99.afs#000#001`... `OP99.afs#030#031`), several times, next to the names `OPEN1`, `OPEN2`, `A0114` and `A01103`.

| Entries | Models of the PKS |
|---------|-------------------|
| 0–23 | Characters and objects (e.g. Iwao `IWA_M`, 16–17; Lan Di `KOK_M`, 18–19; Fukusan `FUK_M`, 8–9; `BLA_M` and `BLB_M` (`KURA` and `KURB` of the cutscenes), 12–13; Ine `INE_M`, 4–5) |
| 24–25 | `OMO.MAPM`, and `YKD_M` |
| 26–27 | `JIMENHAL.MAPM`, `NAIB.MAPM`, `NIWAKAL.MAPM`, `OMADO.MAPM`, and `COLLI.COLI` |
| 28–29 | `OOSAKI.MAPM` |
| 30–31 | `JYUU.MAPM` |

The lightning of the storm of the cutscene 24 (the night of the fight with Lan Di) is made of characters, `THN1` to `THN5`, whose models are in the entries 14–15, with `Flags("SLEEP")` and no `DISP`: they are hidden when the package is loaded. A thread of the program (`func_608A`) wakes them, then shows one bolt at a time (CharacterDisplay, `0x01F`) for 2 to 4 frames at the frames 138, 142, 146, 292, 300, 308 and 317, scaling it (`0x027`, CharacterScale: the five characters have the same model, `KAMS203G.MT5`, and only `THN1`, `THN3` and `THN4` are shown, each time 1.4 to 3.6 times wider and 3.9 to 5.6 times taller), with a flash of the lights and of the fog, plays the thunder 6 frames later (a thread per sound, `func_6B01`), and shakes the camera at the same time after five of them (138, 146, 292, 300 and 317; `0x0D8`, CameraShake, from `func_6B5D`). When the cutscene ends, the main function fades the screen to black in 80 frames (`0x02E`), over its last frame, before it loads the next packages; the thread `func_125`, started before the cutscene 26, fades it in from black in its first 80 frames.

The map models are the `MAPM` files (the extension in the [IPAC](IPAC) dictionary; their data is an [MT5](MT5) model), which are not named `MAP*` as in the other maps: these are the only `MAPM` files with another name (none of the PKF/PKS files of the scene folders has one). They take the first free [slots](#slots-of-the-map-models) when the program loads their pairs: 0 to 3 for the four models of the entries 26 and 27, 4 for `JYUU`, and after the first cutscenes 4 for `OOSAKI` and 5 for `OMO`. `JYUU` (the trees around the residence) is freed before the cutscene 1, whose thread loads `OOSAKI` (the tree by the east fence) into its slot after waiting for another pair, and hides it; the cutscene 2 shows the slot 4 again, so the camera, inside that tree, looks through its trunks and branches. They are in the same space as the cutscenes of the file: e.g. Iwao and Lan Di fight inside the dojo in the cutscene 18, and the characters of the cutscenes are those of the `CHARA.CHRT` scripts of the pairs (`SORY`, Lan Di, is the `KOK_M` of the pair 18–19).

### Motions and characters

The cutscenes of a map play the motions ([MOTN](MOTN)) of the map, as the [AUTH](AUTH) files of a PKS named as a map (see [Motions of the maps](MOTN#motions-of-the-maps)): the `m_*.bin` files of the folder of the map (e.g. `scene/03/nbik/m_01bike.bin`), the MOTN files of the [PKS](PKS) files of the folder of the map (e.g. `M_01JA` of `scene/01/jomo/common01.pks`, `M_0605` of `scene/01/op02/shd2.pks`), or the [common motions](MOTN#common-motions) for the small IDs. Of the 450 motions played by the cutscenes (each motion counted once per cutscene, with the last frame played by its commands), 447 are found with that length: 260 in the `m_*.bin` files, 172 in the PKS files of the map (`jomo`, `op02`, `tatq`, `scene/03/arar`, `dxms`) and 15 in the common motions. The other three are `0x1913` in `scene/01/op00`, `0x1004` in `scene/01/yq14` (the same ID that is missing in `scene/01/d000/yq14.pks`) and `0x1CB1` in `scene/02/jomo`.

## DYNA — Paths of objects

The paths of the objects that the scene program moves: the pieces of a plate or of a bottle that breaks, the keys of a motorbike, the boxes and the bicycles that Ryo knocks down... The chunk contains others with a name of 4 characters (`DAT0`, `BIKA`, `HAKA`, `KADY`, `BC0D`, `BLKS`, `BDAG`...), from 0x3930 to 0x1D04C bytes. A `DYNA` chunk can be empty (size 8). The [PKS](PKS) files also have them, as files of type `DYNA` of the [IPAC](IPAC) dictionary with the same contents: `DAT0` in `bike.pks` of `scene/03/jd00`, `m0w1.pks` of `scene/03/mfsy` and `jqso.pks` of `scene/01/ju00`, `DAT1` in `ms08.pks` of `scene/02/ms08`, `DATA` to `DATD` in `koji.pks` of `scene/01/jd00`...

An inner chunk:

| Offset | Size | Type    | Name      | Description |
|-------:|-----:|---------|-----------|-------------|
| 0x00   | 4    | char[4] | `name`    | The name that the program gives to the function that reads it |
| 0x04   | 4    | uint32  | `size`    | Size of the chunk, header included |
| 0x08   | —    | object[] | `objects` | The objects, one after the other up to the end of the chunk (1 to 37) |

An object:

| Offset | Size | Type    | Name      | Description |
|-------:|-----:|---------|-----------|-------------|
| 0x00   | 4    | uint32  | `size`    | Size of the object, this field included: the offset of the next one |
| 0x04   | —    | curve[6] | `curves` | X, Y and Z of the position, then the angles around X, Y and Z in degrees |

A curve is the number of its keys (uint32) and the keys, of 8 bytes. In the chunks read, the six curves of an object have the same number of keys, most of them every 2 frames:

| Offset | Size | Type    | Name      | Description |
|-------:|-----:|---------|-----------|-------------|
| 0x00   | 4    | int32   | `frame`   | Frame, from 0 |
| 0x04   | 4    | float   | `value`   | Value |

The programs read them with the function `0x08A` (Path, `0x0C16C08A` of `1ST_READ.BIN`, PAL v1.001; `0x0C0B562A`): the object, the frame, the addresses of the position and of the rotation, and the name of the chunk. It is searched in the `DYNA` chunk of the current package (`0x13C` with 2, 2 and its name), or in that of the map. The keys are joined by straight lines and the last value stays after the last key; the angles are converted to integers (`0x10000` = 360°). The program then usually multiplies the position by 10 and gives both to a node of a character with `0x0C9` (NodeTransform), whose `id` it takes from a list (`0x98`, `0x99`...), one for each object, every frame. Five cutscenes do it while they are played: the keys of the motorbike in `seqdata1.bin` of `BIKE` (`scene/03/jd00`), which move with the hand and are thrown to Ryo, the bottle that breaks with a kick in `seqdata5.bin` and `seqdata6.bin` of `M0W1` (`scene/03/mfsy`; in `seqdata7.bin` its pieces stay at the last frame) and the plate that Ryo drops in `SEQDATA0.BIN` of `MS08` (`scene/02/ms08`).

## Single value chunks

Chunks of 0xC bytes: the header and one 4-byte value.

| Chunk  | Type   | Probable meaning | Description |
|--------|--------|------------------|-------------|
| `MAPR` | int32  | number of MAP models | 1 (97 files), -1 (19), 0 (6), or 2 to 22. In the 26 folders with loose `MAP.MT5`, `MAP01.MT5`, `MAP02.MT5`... models and no `mpk*.pkf` packages, the number of numbered models that the game loads: without the chunks `MAPE` and `MAPT`, the map loader of the game reads `MAPR` (at most 31) and loads `MAP.MT5` in the slot 0 and `MAP01.MT5` to `MAPnn.MT5` in the slots 1 to `nn`, and none with a negative value (`MAPT` makes it load the packages `MPKnn` instead, `MAPR` of them, at least one). It is equal to the number of numbered models in 17 folders (0 with only `MAP.MT5`, 11 in `betd`, 22 in `nbik`...) and lower in 6, whose last models the game never loads: `map13.mt5` of `dnoz` (12), `map08.mt5` of `scene/01/mf99` (7), `map16.mt5` and `map17.mt5` of `mbqc` and `mc5q` (15), and `map01.mt5` of `scene/02/toki` (0), the street in front of the shop, which its cutscenes never show. It is -1 in `jhd0` (1), whose `map.mt5` and `map01.mt5` are *probably* loaded otherwise. -1 in the folders without map models (`yd01`, `op00`, `ms08`...) and in `jomo`. 1 in all the files with `MAPT`. The number of a loose model is its slot for the function `0x098` of the game (MapModelDisplay), which shows or hides it; the models of packages take the first free slots: see [slots of the MAP models](#slots-of-the-map-models) and [Date, weather and variants of the map](#date-weather-and-variants-of-the-map) |
| `MAPT` | int32  | MAP Type | Always 1. Present in 93 of the 96 folders whose map models are in `mpk*.pkf` packages (all but the 3 `jomo`), and in no other: not 0, the map loads the packages `MPK00` to `MPKnn` when it starts (see [slots of the MAP models](#slots-of-the-map-models)) |
| `DIRT` | int32  | DIRecTion | *Probably* a direction in degrees: 0 to 343 (90, 220, 335, 260, 180...). The same in a map of every disc |
| `SCRL` | int32  | SCRoLl | The [sky](#sky) of the map: the number `nn` of the file `sprite/SCROLLnn.SPR`, or -1 (57 files) for none; 0 (the three `betd`), 1 (`scene/01/0000`) or 23 (`scene/01/yd01`). The game also reads chunks `SHOF` and `SENT` with it, which no file has |
| `SCOF` | float  | SCroll OFfset | Degrees added to the angle of the camera from the horizon when the game places the [sky](#sky): it converts them to its angles (`0x10000` for a turn, times 8192/45, `0x0C09B478`) and adds them to that angle (`0x0C09A4C6`), so that a negative value raises the sky (the horizon of its picture appears higher). -4 in `d000` (Dobuita) and `jd00` (Sakuragaoka), -6 in `jhd0` (the Hazuki residence), -2 in `ju00` (Yamanose), in the three discs |
| `BLKS` | float  | BLocKS | Unknown: 100 |

## List chunks

Lists of `int32` values ended by -1.

| Chunk  | Example | Description |
|--------|---------|-------------|
| `MAPD` | `4, 8, 12, 13, 14, 15, -1` | MAP Display: slots of the MAP models hidden when the map starts, once its models are loaded (`0x0C130FC4`). In the two `mkyu` (slot 1), `m3fb` and `ma00` (3, 7, 10), `mbqc` and `mc5q` (4, 8, 12 to 15). See [slots of the MAP models](#slots-of-the-map-models) |
| `SCLM` | `0, 7, 1, 28, -1` | Skies loaded in the slots of the code of the sky when the map starts: pairs of a slot (0 to 2) and the number `nn` of `SCROLLnn.SPR`, ended by -1 (`scene/01/op00`: `SCROLL07` in the slot 0 and `SCROLL28` in the slot 1; `scene/03/msbs`: `SCROLL99` in the slot 0). See [sky](#sky) |
