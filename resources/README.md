# Resources

Databases used by the application, in plain text so they can be edited and reviewed in a diff, and the fonts of its interface.

## fonts

Fonts of the interface, built into the application, with their licenses.

| File | Description |
|------|-------------|
| `Inter-Regular.ttf`, `Inter-SemiBold.ttf` | [Inter](https://github.com/rsms/inter) 4.1, the text. SIL Open Font License 1.1 (`Inter-LICENSE.txt`) |
| `Lucide.ttf` | [Lucide](https://lucide.dev) 0.544.0 (package `lucide-static`), the icons. ISC License (`Lucide-LICENSE.txt`) |

## FilenameDatabase.txt

Paths of the files of the TAD archives of the PC version, one per line (see its header comment).

## Shenmue1Maps.tsv

Maps of Shenmue I, from the [Shenmue-Mods Knowledgebase](https://github.com/Shenmue-Mods/Knowledgebase) (`Shenmue_I/Map_Names_IDs.md`). Tab-separated, with a header row.

| Column   | Description |
|----------|-------------|
| `id`     | Map ID, the name of its folder (`scene/0N/<id>`) in uppercase |
| `ipac`   | For the maps stored inside another one: the name of its IPAC block (e.g. `ALPHA` in `MFSY`). Empty otherwise |
| `scenes` | Scenes (Dreamcast discs) whose folder has the map, from the game files, separated by commas |
| `name`   | Name of the map |
| `area`   | Area of the map (Dobuita, Harbor...) |
| `notes`  | Entry points and other notes of the Knowledgebase |
| `loading` | Loading screens of the map (`sprite/<name>.gz`, in English; `<name>.spr` is the Japanese one), separated by commas, the one of its picture first (only `OP00` isn't in the order of the table: `ldopning` before `ld4dayaf`, "4 Days Later..."), from the table of the game that gives them by map ID (`1ST_READ.BIN` of the PAL version v1.001 at `0x0C2AAA58`: 85 entries of 12 bytes, the pointer to the map ID, the pointer to the file name and a value `0x80`, `0x100` or `0x200`, ended by the ID `9999`; the four dated screens `ld_0101`, `ld_1224`, `ld_1225` and `ld_1231` are before it). A map with several has them in the order of the table. Empty for the maps that the table doesn't have and for the IPAC blocks |
| `camera` | The camera of the map (index in its `mapinfo.bin`, of the first scene that has it) from which its picture in the home screen is drawn, without its characters: the one whose image had the most detail and contrast, chosen once over the first 30 cameras of each map. `-` for a view of the whole map from above (some interiors with few cameras) |

## Shenmue1Characters.tsv

Characters of Shenmue I. Tab-separated, with a header row.

The rows up to Yutaka Koizumi come from the [Shenmue-Mods Knowledgebase](https://github.com/Shenmue-Mods/Knowledgebase) (`Shenmue_I/Characters_Names_IDs_Models.md`), with three errors fixed from the game files (`SYM` → `ISYM`, `JME_` → `JME_L`, `OGM_` → `OGM_L`). The rows after it are the characters of `scene/0N/stream/humans.idx` missing from that page; its vehicles and objects (cars, doors...) are left out. Those whose files contain the ID or the own voices of a named character are versions of it and have its name; the passers-by have the English translation of their role in `jpname` (`Worker`, `Young woman`...); the others have no name. The last six have no package there, only models in some maps and cutscenes: `AKI2`, `AKID`, `AKI_` and `LUV2` are other IDs of Ryo, `DOG_` and `HAWK` are animals.

| Column   | Description |
|----------|-------------|
| `id`     | Character ID (4 characters). Empty for some characters of the Knowledgebase |
| `model`  | Model of the character (e.g. `HOS_L`). Two rows have two models, separated by a comma |
| `name`   | Name of the character |
| `jpname` | Name of the speaker in the Japanese subtitles of its lines (the SCNF of its PKS in `humans.afs`): a name, or a role for the passers-by (`作業員`, worker; `若い女`, young woman...). Empty when it has no lines |
| `area`   | Area where it is found, from the Knowledgebase |
| `place`  | Place or occupation, from the Knowledgebase |
| `maps`   | Maps (`scene/0N/<map>`) whose character scripts, cutscenes, `cycleman.bin` or scene program use the ID, from the game files, separated by commas. Empty when no map uses it |
| `scenes` | Scenes of those maps, separated by commas |
| `wiki`   | Page of the character in the Neoseeker wiki |

The files are UTF-8 (`jpname` has Japanese text).

## Shenmue1Cutscenes.tsv

Cutscenes of the maps of Shenmue I, generated from the game files by the test `cutscene_index` (with `SHENMUE_WRITE_INDEX=1`; without it, the test checks that the file matches the game files, but the subtitles). `unused`, `instead` and `notes` are written by hand, and the test keeps them. Those of the `SCEX` chunk of each `mapinfo.bin` and those that its scene program loads from its packages, once each: a cutscene found in several scenes with the same duration, characters, next cutscene and hour is one row. Tab-separated, with a header row, in the order of the maps.

| Column       | Description |
|--------------|-------------|
| `map`        | Map ID, the name of its folder in uppercase |
| `scenes`     | Scenes whose map has the cutscene, separated by commas |
| `cutscene`   | Number of the cutscene in the `SCEX` chunk, or the file that the program loads (e.g. `seqdata1.bin`) |
| `folder`     | Package of a cutscene loaded by the program (e.g. `D0W0`), empty for those of the `SCEX` chunk |
| `duration`   | Frames, 30 per second |
| `characters` | IDs of its characters, separated by spaces |
| `hour`       | Hour at which the game plays it (`H:MM`), found by the emulation of the programs: the one that the path to the cutscene sets (`SetDate`, e.g. `17:00` for `GBTM` of `scene/03/mfsy`), else the one that all the maps that go to the map set before (`22:00` for `scene/03/mfbt`, set by `mfsy`), else, when the path asks for the date, the first hour of the view of the maps (6:30, 10:00, 15:00, 17:00, 19:30, 23:00) at which the program gets to it from the furthest function (`19:30` for those played from 19:00 on, such as `NIGHT` of `scene/02/mksg`). `any` when the hour doesn't decide it, and for the cutscenes of slots filled by another map |
| `unused`     | `yes` for the cutscenes that the game never plays, empty for the others. Found by reading the scene programs of all the maps: the calls of `Cutscene` (`0x050`) reached from their entry, with the points of arrival that the other maps give; those of the menus of the developers (90 to 99) don't count. It is about the row, not the file: some of these are played by another map that has them too (e.g. those of `YQ14`, by `D000`). A cutscene that depends on a flag counts as played |
| `instead`    | For an unused cutscene that is another version of one that the program plays: the file of the same package in whose place it is played (e.g. `seqdataE.bin`), so that it starts as that one. Empty for the others |
| `notes`      | Why the cutscene is unused, empty for the others |
| `subtitle`   | First line of its English subtitles, in ASCII (the full-width punctuation and the ellipsis of the game font replaced), empty if it has none |

## Shenmue1GameFunctions.tsv

Functions of the game that the scene programs of Shenmue I (the `SCN3` chunk of the `mapinfo.bin` files) call by their ID, one row per entry of the table of the game: IDs `0x000` to `0x1CC`. Tab-separated, with a header row.

| Column        | Description |
|---------------|-------------|
| `id`          | ID of the function, in hexadecimal (the value of `r5` of the call) |
| `handler`     | Address of its code in `1ST_READ.BIN` of the PAL version (v1.001), from the table at `0x0C2A90A8`. Empty for the three IDs without one (`0x076`, `0x077`, `0x125`) |
| `arguments`   | Numbers of arguments of the calls of the programs (the SH-4 code of the `mapinfo.bin` files and the bytecode of the SCN files), from the game files (e.g. `3`, `1-5, 17`). `0` when the calls never drop arguments. Empty for the IDs that no program calls |
| `name`        | Name given from its code and its calls. Empty when it isn't known yet |
| `description` | What it does, with its arguments in the order of the parameters. "Probably" marks what is inferred from the values passed by the programs more than from its code |
| `character`   | `yes` when its code looks up a character by an ID taken from its arguments (e.g. `AKIR`), directly or through the function it calls: the function at `0x0C15413E`, which returns the character of an ID |
