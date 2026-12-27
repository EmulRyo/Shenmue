#include <stdio.h>
#include <string.h>
#include <nfd.h>
#include <raylib.h>
#include <rlgl.h>
#include "core/frameTime.h"
#include "audio/audioOutput.h"
#include "core/log.h"
#include "views/views.h"
#include "app/appActions.h"
#include "app/fileOpen.h"
#include "app/headless.h"
#include "app/settings.h"
#include "app/style.h"
#include "app/tadBatch.h"
#include "shell/shell.h"
#include "shell/windowFrame.h"
#include "ui/input.h"

static bool g_drawing;  // Inside DrawFrame

static void LoadSettings(bool headless) {
    char path[SETTINGS_PATH_SIZE];
    Settings_Load(!headless && Settings_DefaultPath(path, sizeof(path)) ? path : NULL);
    Views_BindSettings();
    Shell_BindSettings();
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
    Settings_Update(FrameTime_Get());
}

// Updates the application and draws its window, up to the swap of its buffers
static void DrawFrame(void) {
    g_drawing = true;
    Update();
    BeginDrawing();
    ClearBackground((Color) {28, 28, 28, 255});
    Shell_Draw();
    if (Headless_IsActive())
        Headless_Capture();
    g_drawing = false;
}

// A frame while the system moves or resizes the window, inside EndDrawing: it doesn't end with EndDrawing, which would take
// the messages that the system waits for. The state of the keyboard and of the mouse isn't updated, so they are ignored
static void Redraw(float seconds) {
    // A dialog is open, and the window is moved behind it
    if (g_drawing)
        return;
    bool headless = Headless_IsActive();
    if (!headless)
        FrameTime_SetFixed(seconds);
    Input_SetBlocked(true);
    DrawFrame();
    rlDrawRenderBatchActive();
    SwapScreenBuffer();
    Input_SetBlocked(false);
    if (!headless)
        FrameTime_SetFixed(0.0f);
}

// Shenmue [--headless <script>] [--control <pipe>] [--game <folder>] [--size <width>x<height>] [file]
// --size: of the window contents when it is created, in logical pixels (for the headless mode)
// --ui, which showed the interface of src/shell when it wasn't the only one, is accepted and does nothing
int main(int argc, char** argv) {
    const char* file = NULL;
    const char* script = NULL;
    const char* pipe = NULL;
    const char* game = NULL;
    int width = 1280, height = 800;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0 && i + 1 < argc)
            script = argv[++i];
        else if (strcmp(argv[i], "--control") == 0 && i + 1 < argc)
            pipe = argv[++i];
        else if (strcmp(argv[i], "--game") == 0 && i + 1 < argc)
            game = argv[++i];
        else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            int size[2];
            if (sscanf(argv[++i], "%dx%d", &size[0], &size[1]) == 2 && size[0] > 0 && size[1] > 0) {
                width = size[0];
                height = size[1];
            }
        }
        else if (strcmp(argv[i], "--ui") != 0)
            file = argv[i];
    }
    bool headless = script != NULL || pipe != NULL;

    // Headless, the window is hidden and the frames are drawn as fast as possible. If not, it is shown once it is where it
    // was the last time. Without samples: the views are drawn in the scene buffer, which has them (render/sceneBuffer.h)
    unsigned int flags = FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_WINDOW_HIDDEN;
    if (!headless)
        flags |= FLAG_VSYNC_HINT;
    SetConfigFlags(flags);
    InitWindow(width, height, "Shenmue");
    // Escape doesn't close the application, as raylib does by default (e.g. while a text box is edited)
    SetExitKey(KEY_NULL);
    // Its input comes from the callbacks of the window, which the headless mode takes
    if (!Shell_Init()) {
        CloseWindow();
        return 1;
    }
    if (headless && !Headless_Start(script, pipe)) {
        CloseWindow();
        return 1;
    }

    Style_Init();
    NFD_Init();
    LoadSettings(headless);
    AppActions_Init(game, !headless);
    WindowFrame_SetRedraw(Redraw);
    if (!headless)
        Shell_ShowWindow();
    if (file != NULL)
        FileOpen_Open(file);

    bool running = true;
    while (running && !WindowShouldClose()) {
        DrawFrame();
        EndDrawing();
        if (headless)
            running = Headless_Update();
    }
    if (headless) {
        if (running)
            Log_Warning("[Headless] The window was closed before the end of the commands\n");
        Headless_End();
    }

    WindowFrame_SetRedraw(NULL);
    Settings_Save();
    TADBatch_Stop();
    Views_CloseAll();
    AudioOutput_Close();
    Shell_Shutdown();
    Style_Shutdown();
    CloseWindow();
    NFD_Quit();
    return headless && Headless_Errors() > 0 ? 1 : 0;
}
