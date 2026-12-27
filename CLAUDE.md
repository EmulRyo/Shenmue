# Shenmue

## Build and tests

The build folder is `build/`, already configured with the Visual Studio 17 2022 generator (multi-config, so `--config` is needed). `SHENMUE_CONTENT` points to `content/Shenmue1`, the extracted files of Shenmue I. Don't reconfigure or create other build folders.

- Build the application: `cmake --build build --config Release --target Shenmue` → `build/Release/Shenmue.exe`. Use Release: the emulation of the programs is several times slower in Debug.
- MSBuild is verbose: filter the output, e.g. `cmake --build build --config Release --target Shenmue 2>&1 | grep -E " error | warning C"`.
- If the link fails because the executable is in use, stop the running instance: `Get-Process Shenmue -ErrorAction SilentlyContinue | Stop-Process -Force`.
- Build the tests: `cmake --build build --config Release --target ShenmueTests`.
- While iterating, run only the affected test: `ctest --test-dir build -C Release -R cutscene --output-on-failure`. The whole set (`ctest --test-dir build -C Release -j 16 --output-on-failure`) takes about 70 s: run it once, at the end.
- Tests (`tests/CMakeLists.txt`): `mapinfo_chunks scn3_chunks scn_files scn_pairs sh4_encodings sh4_code sh4_program sh4_listing game_functions bc_encodings bc_files scn_pair decompile scn_data vm display cutscene faces lip_sync hands map_state map_scene cutscene_player player_characters player_cloth player_effects player_sound texture_cache tad_mount game_install settings catalog cutscene_index arrivals`. The longest are `cutscene_index`, `display`, `cutscene`, `map_state`, `scn_data` and `vm`. A test can also be run directly, to see all its output: `build/tests/Release/ShenmueTests.exe content/Shenmue1 <test>`; with `SHENMUE_PRINT_CHECKS=1` set it also prints the checks that pass, with their values.
- The tests link `ShenmueCore` and `ShenmueEngine` (game, render, audio, cutscene, without the interface). `map_scene`, `cutscene_player` and the `player_*` tests load the models of a map and of cutscenes in a hidden window, and check what the views show without them: prefer such a test to screenshots to check a change of the playing of the cutscenes or of the maps. They open the cutscenes with the functions of `tests/testPlayer.h` (`TestPlayer_OpenCutscene`, `TestPlayer_OpenSequence`); a new check goes to the file of its subject (`testPlayerCharacters.c`, `testPlayerCloth.c`, `testPlayerEffects.c`, `testPlayerSound.c`).
- The audit of the 408 cutscenes (`tests/auditCutscenes.c`, not in CTest) searches them all for missing models and sounds, ignored functions of the game and jumps of the characters: `SHENMUE_AUDIT=build/audit/audit.tsv build/tests/Release/ShenmueTests.exe content/Shenmue1 audit` (`SHENMUE_AUDIT_PART=n/4` to run 4 at once, `SHENMUE_AUDIT_ONLY=<MAP>/<cutscene>` for one), then `python tools/audit_report.py build/audit/report.md build/audit/audit.tsv` sorts what it found by severity. After looking at a finding, write what it is in `tools/audit_verdicts.tsv` (`fault`, `doubt`, or `ok` to leave it out).
- A test that only checks that the output doesn't change: run it before and after the change, with `SHENMUE_PRINT_CHECKS=1`, and compare the outputs.

## Running the application

- `build/Release/Shenmue.exe <file>` opens the file at start (e.g. a `mapinfo.bin` or an `.auth` of `content/Shenmue1`); the log goes to stdout/stderr.
- There is no computer-use, and the user keeps working on the PC: to see a change, use the headless mode, which never shows the window nor touches the mouse or the keyboard of the desktop. `tools/ui.ps1` (from PowerShell) drives a hidden instance through its control pipe: `start [file] [log]`, `shot <png>`, `click <x> <y> [right|middle]`, `wheel <x> <y> [ticks]`, `type <text>`, `key <keys>` (e.g. `ctrl+s`), `do <command>` (any other command of `src/app/headless.h`: `move`, `drag`, `hold`, `frames`, `status`, `open`, `dialog`, `resize`) and `stop`. Each action returns when done, with the output of the application or `ok`, and fails on an error. `stop` ends only the instance started by `start`, never one opened by the user.
- The coordinates are pixels of the screenshot, from the top left corner of the window contents (1600x1000 at the 125 % scale of the screen). Time advances only with the actions, 1/60 s per frame drawn (`do "frames 70"` shows a tooltip), so the same actions give the same images; the fps are the only difference. The file dialogs aren't shown: queue their answer before the action that opens them (`do "dialog C:/path/model.glb"` then `key ctrl+s`), with Windows paths. The sound is muted.
- The home screen (catalog of the game folder, `game/catalog.h`, drawn by `shell/home.cpp`), without clicks: `do "home maps"` (or `characters`, `cutscenes`, `sounds`, `files`) closes the open file and shows that tab; `do "select D000"` selects an item by its title or ID (or else the first that contains the text); `do "entry A001"` selects an entry of the selected archive of voices; `do open` without file opens it at the next frame (a cutscene opens its map and plays). The pictures of the cards (`app/thumbnails.h`) are made by a hidden headless instance with the commands `thumb`, `character`, `portrait`, `mapcamera`, `layer` and `close`; the headless mode doesn't start it by itself but keeps them in `%TEMP%/ShenmueHeadless/thumbs`, and `do "thumbs maps 12"` (or `characters`, `cutscenes`) makes those of the first items and waits for them. The cutscenes of the home screen come from `resources/Shenmue1Cutscenes.tsv`: when a change alters them (the cutscene_index test fails), write it again with `SHENMUE_WRITE_INDEX=1` set for the test `cutscene_index` (about 180 s). The headless mode doesn't read the settings nor search Steam: `ui.ps1 start` passes `--game` with `content/Shenmue1` (or `$env:SHENMUE_GAME`); a script needs `--game <folder>`. `do memory` prints the RAM of the application and what the loaded pictures take. The pictures are made in batches, an instance each, in a small window (`--size 768x480`), and saved as DXT1 `.dds` (`app/pictureFile.h`); the `.png` of older versions are converted when their card is drawn.
- Cutscenes of the open map, without clicks: `do cutscenes` lists them (`scex <n>` of the SCEX chunk, `loaded <slot> <name> of <folder>` loaded by the program); `do "cutscene <n>"` or `do "cutscene <name> [folder]"` (e.g. `cutscene seqdata1.bin D0W0`) opens one paused at frame 0; `do "seek <frame>"` goes to a frame (frames of the cutscene, 30 per second); `do play` / `do pause`. Each replies `frame <n>/<duration> playing|paused`.
- For a fixed sequence, a script runs without `ui.ps1`: `build/Release/Shenmue.exe --headless <script> [file]`, a command per line, ending at the last one (exit code 1 if a command failed).
- Save the screenshots in the scratchpad, read them to see the window, and stop the application when done. Extend the commands of the headless mode if an action is missing instead of writing another tool.

## Environment

- Windows 11, Windows PowerShell 5.1 with Spanish messages (no `&&`, `?:` or `??`); Git Bash is also available. Python 3.13 (`python`) for one-off analysis scripts, kept in the scratchpad, not in the repository.
- The working tree has CRLF line ends (`.gitattributes`, `.editorconfig`); the repository stores LF. Write new files with CRLF.

## Changing files

These rules override the default of the auto mode, which allows editing through the shell. Edits through the shell broke files again and again here (lost backslashes, LF in CRLF files, half-applied `sed`) and had to be redone.

- Change files only with the Edit tool (exact replacement, keeps CRLF) or the Write tool (new file or full rewrite). Never with `sed -i`, `perl -i`, `awk` into a file, a heredoc or `>`/`>>`/`tee` into a file, `Set-Content`/`Add-Content`/`Out-File`, or `python -c`. A hook (`.claude/hooks/block_shell_edits.py`) rejects these commands.
- The Bash tool turns `\\` into `\` even inside a quoted heredoc (`<<'EOF'`): never write code inline in a command. A script (Python, PowerShell) goes in a file of the scratchpad written with Write, then runs with `python <file>`; it may then edit many files at once.
- Read with the Read tool (`offset`/`limit`) and search with the Grep tool, not with `cat`/`sed -n`/`grep` in the shell.
- Redirecting an output into the scratchpad (a log, a dump) is fine.

## Keeping the context small

Every step resends the whole conversation, so what enters the context is paid again at each later step. A session that reached 735k tokens spent 80 % of its cost rereading it.

- Don't read whole sources or headers: Grep the names first, then Read only the lines needed (`offset`/`limit`). Don't print the same file twice; don't reread `tools/ui.ps1` or `src/app/headless.h`, this file already describes them.
- For a wide search over the sources (where something is handled, who calls what), use an `Explore` subagent and keep only its conclusion.
- For many similar edits, write one helper script in the scratchpad once (with Write) and call it, instead of many Edit calls.
- Filter long outputs (build, tests, logs) with `grep`/`head`/`tail` before they reach the context.
- Take screenshots only when the image tells something the log or `do status` doesn't, and don't read the same image twice.
- When the user asks for several independent fixes at once, propose to do each in its own session (or compact between them), so what was read for one doesn't weigh on the others.

## Code layout

- `ShenmueCore` (`core`, `formats`, `scenario`, `sh4`): the files and the emulation of the programs. `ShenmueEngine` (`game`, `render`, `audio`, `cutscene`, `app/gameDB`): what the views show, without the interface. The application adds `app`, `ui` and `views`. The engine never includes `ui/` or `views/`; the link of the tests checks it.
- The IDs of the functions of the game called by the programs are in `scenario/scnGame.h` (`SCNGAME_*`), once each; the helpers of their arguments in `scnVm.h` (`VM_Known`, `VM_DataString`).
- A cutscene is played by `cutscene/cutscenePlayer.h` (`CutscenePlayer`, passed as `player`); a map at a date by `game/mapScene.h` (`MapScene`, passed as `scene`). The views own one each (`g_auth.player`, `g_map.scene`) and add the tree, the properties and the camera.
- The interface (Dear ImGui) is `src/shell`, in C++. The views don't know it: they call `src/ui` (toolbar, tree, properties, tooltip), whose functions draw with `shell/shellUi.h`; their icons are `ui/icons.h`, and the texts that they draw with raylib use `Style_Font()` (`app/style.h`). The actions that a view adds to the toolbar go to its panel by sections (`Toolbar_Section`), those of `TOOLBAR_PLAYBACK` to the bar at the bottom. A view draws only its content: in the whole window under the panels if its `View` has `.scene` (maps, cutscenes, models, motions, characters, images), else between them, inside a panel (`Views_DrawPanel`; its scroll panels with `Views_ScrollPanel`). It gives its tree and properties in `.list` (drawn inside a floating panel, `ShellUi_SetInside`), its position in `.playback`/`.seek` and its timeline in `.timeline` (the bar at the bottom), and fits an image or a model in `Views_FreeArea`. The views use logical pixels and ImGui real ones: the conversion is only in `src/shell`.
- An option kept between runs is bound in the `settings` function of its `View` (`Settings_BindBool`...); its default is the initial value of the variable.
- A format or a view is added in one place: the `View` of the view (its functions and its formats, `views/views.h`) and its line in the list of `views/views.c`; the formats only extracted or printed are in `app/fileOpen.c`.
- The files of the game are read with `core/fileSystem.h` (`FS_FileExists`, `FS_ListFilesEx`, `FS_Open`, and `File_LoadToMemory*` over them), never with `fopen` or the file functions of raylib: they can be inside the TAC archives of the installed game (`formats/archive/tadMount.h`, `app/gameInstall.h`). The tests also run over them: `build/tests/Release/ShenmueTests.exe "<Steam>/steamapps/common/SMLaunch/sm1/archives/dx11/data" <test>`. Nothing is written there (`FS_IsMounted`).
- Subjects split in several files have an internal header whose first comment says what each file has: `scenario/scnCutsceneInternal.h`, `scenario/scnMapInternal.h`, `render/clothSimInternal.h`, `views/auth/authViewInternal.h`. What several files share is declared there, not in the public header.
- What repeats per kind goes in a table with a function per line, not in a chain of `if`: the items of the program in the tree of a cutscene (`g_kinds`, `views/auth/authProgram.c`), the embedded tables (`LoadRows`, `app/gameDB.c`), the headless commands (`g_commands`, `app/headless.c`).
- The textures of the models are shared by all of them in a cache with references (`render/textureCache.h`): a model reads its own with `MT5Render_Texture` and never frees nor changes them.
- Before writing a helper, look for it: `core/text.h` (case-insensitive comparison, lower and upper case), `Scene3D_CameraAxes` (`render/scene3D.h`), `MT5Mesh_FindNode`, `SCNGame_RandomFloat` (the random numbers of the game), `Catalog_FirstScene`.
- Arrays that grow: `GROWARRAY_PUSH` (`core/growArray.h`).

## Commits

Only when asked. The messages follow the style of the commits up to 2026-11-07 (`git log --until=2026-11-07`), not the long single-paragraph ones after it:

- A title line in English, imperative, without prefix, that says what changes for the user (e.g. "Open the gzipped SPR files (.gz) and list the textures of the SPR files with several"), up to about 100 characters.
- A small change has only the title. Otherwise a blank line and a few short paragraphs, wrapped at about 80 columns: what was found in the files and why the change is needed, then what the application does now. No list of every function, file or field touched.
- A last line for the wiki when it changes (e.g. "Document the PKF families in the wiki.").

## File format wiki

`wiki/` holds a GitHub-wiki-compatible description of every file format the tool handles (one page per format, plus `Home.md` and `_Sidebar.md`).

Whenever a format is added, or what is known about one changes (new fields, sizes, variants, compression, magic detection in `File_ExtensionFromMagic`), update the wiki in the same commit:

- Add or update the format page `wiki/<FORMAT>.md`: description, extension, magic, layout diagram, and a table per structure with offset, size, type, name and description of every field. Unknown fields are documented as unknown, not omitted.
- Add the format to the table and the nesting tree in `wiki/Home.md`, to the magic numbers table if it is detected by magic, and to `wiki/_Sidebar.md`.
- The wiki documents only the formats and the particularities found in the files (variants, unknown or unreliable fields, wrong extensions, statistics over the game files...). It never mentions this application, its source code, its resources or how it handles the files (extraction, naming, viewer, workarounds, what it supports).
- Use wiki-style links between pages (`[PKF](PKF)`, no `.md`), so the pages work when copied to the GitHub wiki repository.
- Values are little-endian; write offsets in hexadecimal.
- Don't edit the GitHub wiki directly: `.github/workflows/wiki.yml` copies `wiki/` to it on every push to master, overwriting it.
