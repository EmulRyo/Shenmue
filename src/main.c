#include <stdio.h>
#include <math.h>
#include <string.h>
#include <nfd.h>
#include <raylib.h>
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include "core/hashTable.h"
#include "core/log.h"
#include "views/imageView.h"
#include "views/motnView.h"
#include "views/mt5View.h"
#include "views/program/programView.h"
#include "views/views.h"
#include "app/dialog.h"
#include "app/fileOpen.h"
#include "app/filenameDB.h"
#include "app/gameInstall.h"
#include "app/headless.h"
#include "app/settings.h"
#include "app/style.h"
#include "app/tadBatch.h"
#include "shell/shell.h"
#include "ui/input.h"
#include "ui/toolbar.h"
#include "ui/tooltip.h"

static HashTable g_filenameDB;
static bool g_gameNotFound; // The last folder chosen by the user has no game

static void Init() {
    Style_Init();
    NFD_Init();
    g_filenameDB = FilenameDB_Load();
}

// The game of a folder given by the user. Returns false if it has none
static bool OpenGame(const char* folder) {
    char content[GAMEINSTALL_PATH_SIZE];
    return GameInstall_Resolve(folder, content, sizeof(content)) && GameInstall_Open(content, g_filenameDB);
}

// Finds the files of the game at the start: in folder if it is given, else in the folder that the user chose, or in the one
// where Steam installed it. Headless, only the given folder is used, so the same commands always do the same
static void FindGame(const char* folder, bool headless) {
    if (folder != NULL) {
        if (!OpenGame(folder))
            Log_Error("No files of Shenmue I in %s\n", folder);
        return;
    }
    if (headless)
        return;
    char path[SETTINGS_PATH_SIZE], content[GAMEINSTALL_PATH_SIZE];
    Settings_Load(Settings_DefaultPath(path, sizeof(path)) ? path : NULL);
    const char* saved = Settings_Get(SETTINGS_GAME);
    if (saved != NULL && OpenGame(saved))
        return;
    if (GameInstall_FindSteam(content, sizeof(content)))
        GameInstall_Open(content, g_filenameDB);
}

// Asks for the folder of the game, and remembers it
static void ChooseGame(void) {
    char folder[DIALOG_PATH_SIZE];
    if (Dialog_PickFolder(folder, NULL) != DIALOG_OK)
        return;
    // The views can be using the files of the previous one
    Views_CloseAll();
    g_gameNotFound = !OpenGame(folder);
    if (!g_gameNotFound)
        Settings_Set(SETTINGS_GAME, GameInstall_Folder());
}

static void ProcessDroppedFiles() {
    if (IsFileDropped()) {
        FilePathList files = LoadDroppedFiles();
        for (unsigned int i = 0; i < files.count; i++)
            FileOpen_Open(files.paths[i]);
        UnloadDroppedFiles(files);
    }
}

static void Update() {
    Style_Update();
    ProcessDroppedFiles();
    TADBatch_Update();
}

// A field of the status bar. The whole text is shown in a tooltip if it is cut
static void DrawField(Rectangle bounds, const char* text, bool path) {
    float padding = (float)GuiGetStyle(STATUSBAR, TEXT_PADDING);
    GuiStatusBar(bounds, Tooltip_Fit(bounds, text, bounds.width - 2.0f * padding, path));
}

// The open file, what it contains, what the mouse does, the progress of the TAD extraction while it runs, and the refresh
// rate. The file and the refresh rate have a fixed width, and the contents and the mouse share the rest
static void DrawStatusBar(Rectangle area) {
    ViewStatus status;
    if (!Views_Status(&status)) {
        status = (ViewStatus) { "Open a file, or drop it on the window", "", "" };
        const char* game = GameInstall_Folder();
        if (g_gameNotFound)
            snprintf(status.info, sizeof(status.info), "The folder has no files of Shenmue I");
        else if (game != NULL)
            snprintf(status.info, sizeof(status.info), "Shenmue I: %s", game);
        else
            snprintf(status.info, sizeof(status.info), "Shenmue I not found: select its folder with Game");
    }
    TADBatch_Progress progress = TADBatch_GetProgress();
    float fileWidth = 280.0f;
    float fpsWidth = 64.0f;
    float progressWidth = progress.running || progress.finished ? 300.0f : 0.0f;
    float infoWidth = floorf(fmaxf(area.width - fileWidth - fpsWidth - progressWidth, 0.0f) * 0.5f);
    float hintWidth = fmaxf(area.width - fileWidth - fpsWidth - progressWidth - infoWidth, 0.0f);

    float x = area.x;
    DrawField((Rectangle) { x, area.y, fileWidth, area.height }, status.file, true);
    x += fileWidth;
    DrawField((Rectangle) { x, area.y, infoWidth, area.height }, status.info, false);
    x += infoWidth;
    DrawField((Rectangle) { x, area.y, hintWidth, area.height }, status.hint, false);
    x += hintWidth;
    Rectangle progressBounds = { x, area.y, progressWidth, area.height };
    bool overProgress = CheckCollisionPointRec(GetMousePosition(), progressBounds);
    if (progress.running) {
        // The text over a bar of the entries extracted of all the files
        float padding = (float)GuiGetStyle(STATUSBAR, TEXT_PADDING);
        GuiStatusBar(progressBounds, NULL);
        float ratio = progress.total > 0 ? (float)progress.extracted / progress.total : 0.0f;
        DrawRectangleRec((Rectangle) { x + 1, area.y + 1, ratio * (progressWidth - 2), area.height - 2 }, (Color) { 40, 110, 60, 255 });
        GuiLabel((Rectangle) { x + padding, area.y, progressWidth - 2.0f * padding, area.height },
            TextFormat("TAD %u/%u, file %zu/%zu", progress.file + 1, progress.fileCount, progress.extracted, progress.total));
        if (overProgress)
            Tooltip_Set(progressBounds, TextFormat("Extracting to %s (%.0f s)", progress.outputPath, progress.seconds));
        x += progressWidth;
    }
    else if (progress.finished) {
        // The result stays until it is clicked: left to open the folder, right to close it
        DrawField(progressBounds, TextFormat("Extracted %zu files to %s", progress.extracted, progress.outputPath), false);
        if (overProgress) {
            Tooltip_Set(progressBounds, TextFormat("Extracted %zu files in %.1f s to %s\nClick to open the folder, right click to close",
                progress.extracted, progress.seconds, progress.outputPath));
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                TADBatch_OpenOutput();
                TADBatch_Dismiss();
            }
            else if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
                TADBatch_Dismiss();
        }
        x += progressWidth;
    }
    DrawField((Rectangle) { x, area.y, area.x + area.width - x, area.height }, TextFormat("%d fps", GetFPS()), false);
}

// The actions of the application, then those of the open view
static void DrawToolbar(Rectangle area) {
    Toolbar_Begin(area);
    if (Toolbar_Button(ICON_SUITCASE_ZIP, "Extract TAD", "Extract the files of TAD archives", 0))
        TADBatch_Dialog(g_filenameDB);
    if (Toolbar_Button(ICON_FOLDER_FILE_OPEN, "Open", "Open files", TOOLBAR_CTRL | KEY_O))
        FileOpen_Dialog();
    if (Toolbar_Button(ICON_FOLDER, "Game", "Select the folder of Shenmue I: the one of Steam, or the one of the extracted files", 0))
        ChooseGame();
    // The image, the model or the model with its motions of the open view
    bool model = MT5View_IsOpen(), motions = MOTNView_CanExport(), program = ProgramView_CanExport();
    if (!model && !motions && !program && !ImageView_IsOpen())
        GuiDisable();
    const char* tooltip = model ? "Export the model (glTF or OBJ)" : motions ? "Export the model with the motions (glTF)" :
        program ? "Export the listing of the program (text)" : "Export the image";
    if (Toolbar_Button(ICON_FILE_EXPORT, "Export", tooltip, TOOLBAR_CTRL | KEY_S)) {
        if (program)
            ProgramView_ExportDialog();
        else if (model)
            MT5View_ExportDialog();
        else if (motions)
            MOTNView_ExportDialog();
        else
            ImageView_ExportDialog();
    }
    GuiEnable();
    Views_Toolbar();
    Toolbar_End();
}

static void Draw() {
    float toolbarHeight = 40.0f, statusHeight = 30.0f;
    DrawToolbar((Rectangle) { 0, 0, (float)GetScreenWidth(), toolbarHeight });
    Views_Draw((Rectangle) { 0, toolbarHeight, (float)GetScreenWidth(), (float)GetScreenHeight() - toolbarHeight - statusHeight });
    DrawStatusBar((Rectangle) { 0, (float)GetScreenHeight() - statusHeight, (float)GetScreenWidth(), statusHeight });
    Tooltip_Draw();
    Input_EndFrame();
}

// Shenmue [--headless <script>] [--control <pipe>] [--game <folder>] [--ui] [file]
// --ui shows the prototype of the new interface (shell/shell.h)
int main(int argc, char** argv) {
    const char* file = NULL;
    const char* script = NULL;
    const char* pipe = NULL;
    const char* game = NULL;
    bool shell = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0 && i + 1 < argc)
            script = argv[++i];
        else if (strcmp(argv[i], "--control") == 0 && i + 1 < argc)
            pipe = argv[++i];
        else if (strcmp(argv[i], "--game") == 0 && i + 1 < argc)
            game = argv[++i];
        else if (strcmp(argv[i], "--ui") == 0)
            shell = true;
        else
            file = argv[i];
    }
    bool headless = script != NULL || pipe != NULL;

    // Headless, the window is hidden and the frames are drawn as fast as possible
    unsigned int flags = FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI;
    SetConfigFlags(headless ? flags | FLAG_WINDOW_HIDDEN : flags | FLAG_VSYNC_HINT);
    InitWindow(1280, shell ? 800 : 720, "Shenmue");
    // Escape doesn't close the application, as raylib does by default (e.g. while a text box is edited)
    SetExitKey(KEY_NULL);
    // Its input comes from the callbacks of the window, which the headless mode takes
    if (shell && !Shell_Init()) {
        CloseWindow();
        return 1;
    }
    if (headless && !Headless_Start(script, pipe)) {
        CloseWindow();
        return 1;
    }

    Init();
    FindGame(game, headless);
    if (file != NULL)
        FileOpen_Open(file);

    bool running = true;
    while (running && !WindowShouldClose()) {
        Update();

        BeginDrawing();

        ClearBackground((Color) {28, 28, 28, 255});
        if (shell)
            Shell_Draw();
        else
            Draw();
        if (headless)
            Headless_Capture();

        EndDrawing();
        if (headless)
            running = Headless_Update();
    }
    if (headless) {
        if (running)
            Log_Warning("[Headless] The window was closed before the end of the commands\n");
        Headless_End();
    }

    TADBatch_Stop();
    Views_CloseAll();
    if (IsAudioDeviceReady())
        CloseAudioDevice();
    if (shell)
        Shell_Shutdown();
    CloseWindow();
    NFD_Quit();
    return headless && Headless_Errors() > 0 ? 1 : 0;
}
