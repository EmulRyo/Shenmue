#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "app/dialog.h"
#include "app/settings.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "cutscene/cutscenePlayer.h"
#include <math.h>
#include "render/mt5Export.h"
#include "render/mt5Pose.h"
#include "render/mt5Render.h"
#include "ui/freeCamera.h"
#include "render/scene3D.h"
#include "ui/toolbar.h"
#include "views/mt5View.h"

#define MT5VIEW_FRAME_RATE 15.0f

typedef struct {
    bool            open;
    char            path[1024];  // Of the open file
    MT5Render       render;
    MT5Render_Model model;
    FreeCamera     camera;
    bool            fit;        // The camera is fitted to the model in the next draw, when the size of the view is known
    bool            portrait;   // To the head and the shoulders (MT5View_Portrait)
    uint32_t        frame;
    float           frameTime;  // Time since the current frame was shown
    bool            paused;
    IPAC_FileList   files;      // Of the package of a character, which its model and textures point into
} MT5View_State;

// Kept when another model is opened
typedef struct {
    bool            wireframe;
    bool            noCulling;  // Draw the back faces too
    bool            fly;
} MT5View_Options;

static MT5View_State g_view;
static MT5View_Options g_options;

static void ResetCamera(void) {
    FreeCamera_Reset(&g_view.camera, g_view.model.mesh.center, g_view.model.mesh.front, g_view.model.mesh.radius, SCENE3D_FOVY);
    g_view.fit = true;
    g_view.portrait = false;
}

// The height under which the vertices are left out of a portrait: under the shoulders, as far under the head node as the
// top of the model is over it, and a half more. Without a head, the top quarter of the model
static float PortraitBottom(const Vector3* points, uint32_t count) {
    float top = -INFINITY, bottom = INFINITY;
    for (uint32_t i = 0; i < count; i++) {
        top = fmaxf(top, points[i].y);
        bottom = fminf(bottom, points[i].y);
    }
    MT5Pose_Body body;
    const MT5Mesh* mesh = &g_view.model.mesh;
    if (MT5Pose_FindBody(mesh, &body) && body.head >= 0 && mesh->pose != NULL) {
        float head = mesh->pose[body.head].m13;
        if (head < top && head > bottom)
            return head - (top - head) * 1.5f;
    }
    return top - (top - bottom) * 0.25f;
}

static void FitCamera(Rectangle area) {
    g_view.fit = false;
    MT5Render_Instance instance = { &g_view.model, MatrixIdentity(), g_view.model.mesh.center, 0 };
    uint32_t count;
    Vector3* points = MT5Render_InstanceVertices(&instance, 1, 0, &count);
    if (points == NULL)
        return;
    if (g_view.portrait) {
        float bottom = PortraitBottom(points, count);
        uint32_t kept = 0;
        for (uint32_t i = 0; i < count; i++) {
            if (points[i].y >= bottom)
                points[kept++] = points[i];
        }
        count = kept > 0 ? kept : count;
    }
    FreeCamera_FitIn(&g_view.camera, points, count, area, Views_FreeArea(area));
    free(points);
}

bool MT5View_Portrait(void) {
    if (!g_view.open)
        return false;
    ResetCamera();
    g_view.portrait = true;
    return true;
}

void MT5View_Close(void) {
    MT5Render_FreeModel(&g_view.model);
    MT5Render_Free(&g_view.render);
    IPAC_FreeFiles(&g_view.files);
    memset(&g_view, 0, sizeof(g_view));
}

// Shows a loaded model, of the given path. files: those of its package, kept with it
static bool Show(const char* path, MT5Render_Model model, IPAC_FileList files) {
    MT5View_Close();
    snprintf(g_view.path, sizeof(g_view.path), "%s", path);
    g_view.model = model;
    g_view.files = files;
    MT5Render_Init(&g_view.render);
    if (model.mesh.hiddenNodes > 0)
        Log_Info("[MT5View_Open]: %u alternative meshes and invisible meshes are not shown\n", model.mesh.hiddenNodes);
    if (model.mesh.skippedTriangles > 0)
        Log_Info("[MT5View_Open]: %u triangles with unresolved vertex indices are not shown\n", model.mesh.skippedTriangles);

    ResetCamera();
    FreeCamera_SetFly(&g_view.camera, g_options.fly);
    g_view.open = true;
    return true;
}

bool MT5View_Open(const char* filepath) {
    MT5Render_Model model;
    if (!MT5Render_LoadModel(filepath, &model))
        return false;
    return Show(filepath, model, (IPAC_FileList) { 0 });
}

bool MT5View_OpenCharacter(const char* sceneFolder, const char* id) {
    IPAC_FileList files = { 0 };
    char path[1024];
    const IPAC_File* packed;
    MT5Render_Model model;
    bool loaded = false;
    if (CutsceneModels_Human(sceneFolder, id, &files, path, sizeof(path), &packed))
        loaded = packed != NULL ? MT5Render_LoadPackedModel(packed, &files, &model) : MT5Render_LoadModel(path, &model);
    if (!loaded) {
        IPAC_FreeFiles(&files);
        return false;
    }
    // The model in its package: e.g. scene/01/stream/humans/FUKU/FUK_M.MT5
    char shown[1024];
    if (packed != NULL)
        snprintf(shown, sizeof(shown), "%s/stream/humans/%s", sceneFolder, path);
    else
        snprintf(shown, sizeof(shown), "%s", path);
    return Show(shown, model, files);
}

bool MT5View_IsOpen(void) {
    return g_view.open;
}

static void StepFrame(int direction) {
    uint32_t frameCount = g_view.model.mesh.frameCount;
    g_view.paused = true;
    g_view.frame = (g_view.frame + frameCount + direction) % frameCount;
}

static void Settings(void) {
    Settings_BindBool("model.fly", &g_options.fly);
    Settings_BindBool("model.wireframe", &g_options.wireframe);
    Settings_BindBool("model.backFaces", &g_options.noCulling);
}

void MT5View_Toolbar(void) {
    Toolbar_Section("Camera");
    if (Toolbar_Button(ICON_RESTART, "Reset", "Reset the camera", KEY_R))
        ResetCamera();
    Toolbar_Toggle(ICON_TARGET_MOVE, "Fly", "Fly with W/A/S/D and Q/E", KEY_F, &g_options.fly);
    Toolbar_Section("Show");
    Toolbar_Toggle(ICON_GRID, "Wireframe", "Draw the edges of the triangles", KEY_Z, &g_options.wireframe);
    Toolbar_Toggle(ICON_CUBE_FACE_BACK, "Back faces", "Draw the back faces", KEY_B, &g_options.noCulling);
    if (g_view.model.mesh.frameCount == 0)
        return;
    Toolbar_Section(TOOLBAR_PLAYBACK);
    if (Toolbar_Button(g_view.paused ? ICON_PLAYER_PLAY : ICON_PLAYER_PAUSE, NULL, "Play or pause the animation", KEY_SPACE))
        g_view.paused = !g_view.paused;
    if (Toolbar_Button(ICON_PLAYER_PREVIOUS, NULL, "First frame", KEY_HOME)) {
        g_view.frame = 0;
        g_view.frameTime = 0.0f;
    }
    if (Toolbar_Button(ICON_ARROW_LEFT_FILL, NULL, "Previous frame", TOOLBAR_REPEAT | KEY_LEFT))
        StepFrame(-1);
    if (Toolbar_Button(ICON_ARROW_RIGHT_FILL, NULL, "Next frame", TOOLBAR_REPEAT | KEY_RIGHT))
        StepFrame(1);
}

static void UpdateInput(Rectangle area) {
    FreeCamera_KeepFly(&g_view.camera, g_options.fly);
    FreeCamera_Update(&g_view.camera, area, g_view.model.mesh.radius * 0.01f);
    uint32_t frameCount = g_view.model.mesh.frameCount;
    if (frameCount > 0 && !g_view.paused) {
        g_view.frameTime += Scene3D_FrameTime();
        for (; g_view.frameTime >= 1.0f / MT5VIEW_FRAME_RATE; g_view.frameTime -= 1.0f / MT5VIEW_FRAME_RATE)
            g_view.frame = (g_view.frame + 1) % frameCount;
    }
}

void MT5View_Draw(Rectangle area) {
    if (!g_view.open || area.width <= 0.0f || area.height <= 0.0f)
        return;
    UpdateInput(area);
    if (g_view.fit)
        FitCamera(area);

    DrawRectangleRec(area, (Color) { 45, 45, 48, 255 });
    Camera3D camera = FreeCamera_Begin3D(&g_view.camera, area);

    // The faces are counter-clockwise, and the models have explicit back faces where both sides are seen (e.g. the
    // posters): the culling mode of the polygon parameters is always "small polygons", so the game culls them itself
    if (g_options.noCulling)
        rlDisableBackfaceCulling();
    if (g_options.wireframe)
        rlEnableWireMode();
    MT5Render_Instance instance = { &g_view.model, MatrixIdentity(), g_view.model.mesh.center, g_view.frame };
    MT5Render_DrawInstances(&g_view.render, &instance, 1, camera);
    rlDisableWireMode();
    rlEnableBackfaceCulling();

    FreeCamera_End3D();
}

// The animated models (e.g. the water), at the rate of their frames
static bool Playback(ViewPlayback* playback) {
    uint32_t frameCount = g_view.model.mesh.frameCount;
    if (!g_view.open || frameCount == 0)
        return false;
    playback->frame = g_view.frame;
    playback->duration = frameCount - 1;
    playback->rate = MT5VIEW_FRAME_RATE;
    playback->playing = !g_view.paused;
    playback->seekable = true;
    return true;
}

static void SeekBar(uint32_t frame, bool seeking) {
    uint32_t frameCount = g_view.model.mesh.frameCount;
    if (!seeking || frameCount == 0)
        return;
    // It doesn't advance while it is dragged
    g_view.frame = frame < frameCount ? frame : frameCount - 1;
    g_view.frameTime = 0.0f;
}

void MT5View_ExportDialog(void) {
    static char lastFolder[1024];
    static bool lastOBJ;
    if (!g_view.open)
        return;

    // The name of the model, with the frame of the animated ones, and the format of the last export
    char name[256];
    File_GetBaseName(g_view.path, name, sizeof(name));
    if (name[0] == '\0')
        snprintf(name, sizeof(name), "model");
    if (g_view.model.mesh.frameCount > 0) {
        size_t length = strlen(name);
        snprintf(name + length, sizeof(name) - length, "_frame%u", g_view.frame + 1);
    }
    File_SanitizeName(name);
    const DialogFilter glb = { "glTF binary", "glb" }, obj = { "Wavefront OBJ", "obj" };
    DialogFilter filters[2] = { lastOBJ ? obj : glb, lastOBJ ? glb : obj };
    strncat(name, lastOBJ ? ".obj" : ".glb", sizeof(name) - strlen(name) - 1);

    // It opens in the folder of the last export, or in that of the model
    char folder[1024];
    snprintf(folder, sizeof(folder), "%s", lastFolder[0] != '\0' ? lastFolder : GetDirectoryPath(g_view.path));
    // Not a folder of the installed game, nor of a package (a model of a character)
    if (lastFolder[0] == '\0' && (FS_IsMounted(folder) || !DirectoryExists(folder)))
        folder[0] = '\0';

    char outPath[DIALOG_PATH_SIZE];
    if (Dialog_Save(outPath, filters, 2, folder[0] != '\0' ? folder : NULL, name) == DIALOG_OK) {
        // A name typed with another extension is exported in the format of the last export
        char path[1100];
        bool known = IsFileExtension(outPath, ".glb") || IsFileExtension(outPath, ".obj");
        snprintf(path, sizeof(path), "%s%s", outPath, known ? "" : (lastOBJ ? ".obj" : ".glb"));
        if (MT5Export_Save(&g_view.model, g_view.frame, NULL, path)) {
            snprintf(lastFolder, sizeof(lastFolder), "%s", GetDirectoryPath(path));
            lastOBJ = IsFileExtension(path, ".obj");
            Log_Info("Exported the model to %s\n", path);
        }
        else
            Log_Error("Failed to export the model to %s\n", path);
    }
}

void MT5View_Status(ViewStatus* status) {
    const MT5Render_Model* model = &g_view.model;
    snprintf(status->file, sizeof(status->file), "%s", g_view.path);
    int length = snprintf(status->info, sizeof(status->info), "%u nodes, %u triangles, %u/%u textures", model->nodeCount,
        model->mesh.triangleCount, model->loadedTextures, model->textureCount);
    if (model->mesh.frameCount > 0)
        snprintf(status->info + length, sizeof(status->info) - length, ", frame %u/%u", g_view.frame + 1, model->mesh.frameCount);
    snprintf(status->hint, sizeof(status->hint), "%s", FreeCamera_Help(&g_view.camera));
}

// The model is also printed
static bool OpenFile(const char* filepath) {
    MT5_Print(filepath);
    return MT5View_Open(filepath);
}

static const ViewFormat g_formats[] = {
    { "MT5", ".mt5;.chrm", "mt5", NULL, OpenFile, "Models", "mt5,chrm,mt7" },
};

const View MT5View_View = {
    .name = "MT5",
    .formatCount = 1,
    .formats = g_formats,
    .scene = true,
    .close = MT5View_Close,
    .isOpen = MT5View_IsOpen,
    .draw = MT5View_Draw,
    .playback = Playback,
    .seek = SeekBar,
    .toolbar = MT5View_Toolbar,
    .settings = Settings,
    .status = MT5View_Status,
};
