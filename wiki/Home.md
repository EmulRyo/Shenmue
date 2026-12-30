# Shenmue file formats

This wiki describes the file formats of Shenmue, with their fields and sizes.

## Formats

| Format             | Extension     | Magic            | Type              | Description                                  |
|--------------------|---------------|------------------|-------------------|----------------------------------------------|
| [TAD / TAC](TAD-TAC) | `.tad` `.tac` | —              | Container         | Archive of the PC version (index + data)     |
| [AFS](AFS)         | `.afs`        | `AFS\0`          | Container         | List of files without names                  |
| [IDX](IDX)         | `.idx`        | `IDX0` / —       | Index             | Names of the files of an AFS                 |
| [PKF](PKF)         | `.pkf`        | `PAKF`           | Container         | Textures + IPAC block                        |
| [PKS](PKS)         | `.pks`        | `PAKS`           | Container         | IPAC block                                   |
| [IPAC](IPAC)       | —             | `IPAC`           | Container (block) | Named files inside PKF/PKS                   |
| [CHRT](CHRT)       | `.chrt`       | `CHRS`           | Script            | Characters and objects of a scene: models, position, flags... |
| [MAPINFO](MAPINFO) | `.bin`        | —                | Map               | Program, characters, cameras, lights, fog, collisions, sounds and cutscenes of a map |
| [SCN](SCN)         | `.scn`        | `SCN3`           | Map               | Program of a map, as a bytecode              |
| [WEATHER](WEATHER) | `.bin`        | `WDAT`           | Map               | Weather of the game day by day: clouds, rain, snow and the events of the days (snow on the ground, Christmas, New Year) |
| [CYCLEMAN](CYCLEMAN) | `.bin` (`cycleman.bin`, `cm_*.bin`) | `MOBJ` | Map     | Objects of the day of a map: the shutters and the insides of the shops of Dobuita, with their opening hours |
| [SCNF](SCNF)       | — (`BIN`)     | `SCNF`           | Dialogue          | Voice and subtitle of each dialogue line     |
| [Lip-sync](Lip-sync) | —           | —                | Dialogue          | Speaker, subtitle and mouth movements of each voice clip |
| [AUTH](AUTH)       | `.auth`       | `TRCK`           | Cutscene          | Commands, camera and character movement of a cutscene |
| [MOTN](MOTN)       | `.motn` (`motion.bin`, `m_*.bin`) | —                | Animation         | Bank of named motions (skeletal animations) of the characters |
| [XWM](XWM)         | `.xwm`        | `RIFF` .... `XWMA` | Audio           | xWMA audio clip (voices and music)           |
| [SND](SND)         | `.snd`        | `DTPK`           | Audio             | Sound bank: instruments, sequences, DSP settings and samples |
| [MT5 / CHRM](MT5)  | `.mt5` `.chrm` | `HRCM`          | Model             | 3D model (CHRM: textures stored in the PKF)  |
| [FTBL](FTBL)       | `.bin` (`*_ftbl.bin`) | —         | Model             | Skin of a face: 25 face bones and the bones and weights of each vertex |
| [MVS](MVS)         | `.mvs` `.bin` | `MVSD`           | Model             | Shadow volume: simple bodies attached to the nodes of a character |
| [TALK](TALK)       | `.bin` (`talk_*.bin`) | —         | Animation         | Poses of the faces: expressions, blinking and shapes of the mouth |
| [HM](HM)           | `.bin` (`*_hm.bin`) | —           | Model             | Skeleton (71 nodes) and skin of the detailed hands |
| [HMOT](HMOT)       | `.bin` (`hmot*.bin`) | —          | Animation         | Motions of the detailed hands, numbered |
| [PVR](PVR)         | `.pvr`        | `GBIX` / `PVRT`  | Texture           | PowerVR texture                              |
| [SPR](SPR)         | `.spr`        | `TEXN` / `SCRL`  | Texture           | TEXN blocks with a PVR texture each          |
| [GZ](GZ)           | `.gz`         | `1F 8B 08`       | Texture           | Gzipped SPR file                             |
| [DDS](DDS)         | `.dds` (`.png`, `.tga`) | `DDS ` / — | Texture       | DirectDraw Surface texture of the PC version (BC1, BC3, cube maps), also without header |
| [FON](FON)         | `.fon`        | —                | Font              | Bitmap font: kana and ASCII, or JIS X 0208 kanji |
| [SUB](SUB)         | `.sub`        | —                | Text              | Subtitles and texts of a language of the PC version, by key |

## How the formats are nested

```
TAD/TAC
 ├─ AFS (+ IDX for the names)
 │   ├─ XWM (+ Lip-sync table per group of clips)
 │   ├─ PKF ─┬─ TEXN → PVR / DDS
 │   │       └─ IPAC → CHRT, PVR, ...
 │   └─ PKS ─── IPAC → CHRT, CHRM (textures in the PKF), SCNF, AUTH, MOTN, PVR, ...
 ├─ MAPINFO → CHRT, AUTH, SCNF
 ├─ SCN (scenario/*.scn, the program of each MAPINFO)
 ├─ WEATHER (misc/coldinit/WEATHER.bin, misc/cold_s/WEATHER.bin, sprite/weather.bin, sprite/weat_org.bin)
 ├─ CYCLEMAN (cycleman.bin of d000, jomo and mfsy, misc/cm_*.bin)
 ├─ MOTN (motion/motion.bin, m_*.bin of the maps)
 ├─ MT5 → TEXN → PVR / DDS
 ├─ MVS (misc/*.mvs, SYD_MUNE.BIN of misc/cold.bin)
 ├─ FTBL, TALK (model/face, with the faces _F.MT5)
 ├─ HM (model/hand, with the hands _TL.MT5 and _TR.MT5)
 ├─ HMOT (hmot*.bin of the maps and of their packages)
 ├─ PVR
 ├─ SPR → PVR
 ├─ GZ → SPR → PVR (misc/battle*.gz, sprite/*.gz)
 ├─ SND
 ├─ FON (misc/*.fon)
 ├─ DDS (tex/assets/*: .dds, .png, .tga; .png without header in modeloverride)
 ├─ SUB (tex/assets/subs/*.sub)
 └─ ...
```

## Conventions

- All values are **little-endian**.
- Offsets and sizes are in bytes; offsets are written in hexadecimal.
- `char[N]` is a fixed size string, not necessarily null terminated.
- `N` in a size column is the number of entries given by a count field.

## Magic numbers

Most formats can be identified by their first bytes. This is useful in containers that don't store the type of their files ([AFS](AFS)) or store it wrong ([IPAC](IPAC)):

| Magic (bytes)                 | Extension | Format                  |
|-------------------------------|-----------|-------------------------|
| `RIFF` .... `WAVE`            | `.wav`    | WAVE audio              |
| `RIFF` .... `XWMA`            | `.xwm`    | [XWM](XWM)              |
| `DXBC`                        | —         | Compiled DirectX shader |
| `CHRS`                        | `.chrt`   | [CHRT](CHRT)            |
| `SCNF`                        | —         | [SCNF](SCNF)            |
| `DTPK`                        | `.snd`    | [SND](SND)              |
| `TRCK`                        | `.auth`   | [AUTH](AUTH)            |
| `HRCM`                        | `.mt5` `.chrm` | [MT5 / CHRM](MT5)  |
| `MVSD`                        | `.mvs`    | [MVS](MVS)              |
| `PAKF`                        | `.pkf`    | [PKF](PKF)              |
| `PAKS`                        | `.pks`    | [PKS](PKS)              |
| `TEXN`                        | `.spr`    | [SPR](SPR)              |
| `SCRL`                        | `.spr`    | [SPR](SPR) (`scroll*.spr`) |
| `GBIX` / `PVRT`               | `.pvr`    | [PVR](PVR)              |
| `DDS `                        | `.dds`    | [DDS](DDS)              |
| `AFS`                         | `.afs`    | [AFS](AFS)              |
| `IDX`                         | `.idx`    | [IDX](IDX)              |
| `1F 8B 08`                    | `.gz`     | gzip ([GZ](GZ), [Compression](#compression)) |

## Compression

[PKF](PKF), [PKS](PKS), [CHRT](CHRT), [MT5](MT5) files and [IPAC](IPAC) entries can be compressed with **gzip** (RFC 1952), and the [GZ](GZ) files are gzipped [SPR](SPR) files. A compressed file starts with the bytes `1F 8B 08`. The uncompressed size is the last 4 bytes of the file (gzip trailer).
