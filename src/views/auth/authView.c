// The view of the cutscenes: opening, the time, the input, the toolbar and the status (see authViewInternal.h)
#include "app/gameDB.h"
#include "app/settings.h"
#include "app/style.h"
#include "core/log.h"
#include "core/path.h"
#include "core/text.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"
#include "game/mapProgram.h"
#include "render/bounds.h"
#include "render/scene3D.h"
#include "render/sceneBuffer.h"
#include "ui/input.h"
#include "ui/toolbar.h"
#include "views/auth/authView.h"
#include "views/auth/authViewInternal.h"
#include "views/mapinfo/mapinfoView.h"

static bool g_openNext;             // The next cutscene is opened at the next frame (once it is prepared)

AUTHView_State g_auth;
AUTHView_Options g_authOptions = {
    .cutsceneCamera = true,
    .fly = true,
    .subtitles = true,
    .map = true,
    .lights = true,
    .chain = true,
    .expanded = { true, true, true, true, true, true },
    .charactersShown = true,
};

static void OpenMap(void);

// The seconds the screen goes on fading after the end of the cutscene, as the program fades it (e.g. to black after the
// cutscene 24 of scene/01/op00): the last frame stays under the fade
static float Tail(void) {
    uint32_t end = g_auth.player.program.found ? SCNCutscene_DrawnFrame(SCNCutscene_ScreenEnd(&g_auth.player.program)) : 0;
    return end > g_auth.player.sequence.duration ? (end - g_auth.player.sequence.duration) / AUTH_FRAME_RATE : 0.0f;
}

// Box around the keys of the camera and of the characters
static void ComputeBounds(void) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    Bounds bounds = Bounds_Empty();
    for (int c = 0; c <= AUTH_CAMERA_TARGET_X; c += AUTH_CAMERA_TARGET_X) {
        const AUTH_Curve* curves = &sequence->camera[c];
        for (uint32_t k = 0; k < curves[0].count; k++) {
            float time = curves[0].times[k];
            Bounds_AddPoint(&bounds, (Vector3) { AUTH_CurveValue(&curves[0], time, 0.0f), AUTH_CurveValue(&curves[1], time, 0.0f),
                AUTH_CurveValue(&curves[2], time, 0.0f) });
        }
    }
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        const AUTH_Curve* curves = sequence->characters[i].curves;
        for (uint32_t k = 0; k < curves[AUTH_CHARACTER_X].count; k++) {
            float time = curves[AUTH_CHARACTER_X].times[k];
            Bounds_AddPoint(&bounds, (Vector3) { AUTH_CurveValue(&curves[AUTH_CHARACTER_X], time, 0.0f),
                AUTH_CurveValue(&curves[AUTH_CHARACTER_Y], time, 0.0f), AUTH_CurveValue(&curves[AUTH_CHARACTER_Z], time, 0.0f) });
        }
    }
    if (Bounds_IsEmpty(&bounds))
        bounds = (Bounds) { { -1.0f, 0.0f, -1.0f }, { 1.0f, 2.0f, 1.0f } };
    g_auth.center = Bounds_Center(&bounds);
    g_auth.radius = Bounds_Radius(&bounds, 2.0f);
}

static void ResetCamera(void) {
    FreeCamera_Reset(&g_auth.camera, g_auth.center, (Vector3) { sinf(0.6f), 0.0f, cosf(0.6f) }, g_auth.radius, SCENE3D_FOVY);
    g_auth.camera.pitch = 0.6f;
}

// Closes the cutscene, but the sounds when they go on into the next one
void AUTHView_Clear(bool sounds) {
    g_openNext = false;
    if (sounds)
        CutsceneSounds_Free();
    CutscenePlayer_Close(&g_auth.player);
    free(g_auth.labels);
    free(g_auth.characterLabels);
    free(g_auth.shownCharacters);
    free(g_auth.programItems);
    free(g_auth.programLabels);
    memset(&g_auth, 0, sizeof(g_auth));
}

void AUTHView_Close(void) {
    AUTHNext_Cancel();
    AUTHView_Clear(true);
    MAPINFOView_SetCutsceneHour(-1);
    SceneBuffer_SetStencil(false);
}

// The characters shown are posed by the drawing at the current frame
static bool CharacterDrawn(void* context, uint32_t character) {
    (void)context;
    return AUTHDraw_IsCharacterShown(character);
}

// Shows the cutscene of the player once prepared (CutscenePlayer_Prepare): loads its models, and plays its sounds, loaded
// apart (CutsceneSounds_LoadApart, with carry if it plays on after the previous one) or else loaded now (package and
// soundMapinfo: as Start)
bool AUTHView_Show(const char* package, const char* soundMapinfo, CutsceneSounds_Loaded* sounds, bool carry) {
    if (!CutscenePlayer_Finish(&g_auth.player, package) || !AUTHTimeline_CreateLabels() ||
        (g_auth.player.ran && !AUTHProgram_CreateItems())) {
        Log_Error("[AUTHView_Open]: Memory error\n");
        CutsceneSounds_FreeLoaded(sounds);
        AUTHView_Close();
        return false;
    }
    g_auth.player.characterDrawn = CharacterDrawn;
    g_auth.current = -1;
    g_auth.selectedCharacter = -1;
    g_auth.selectedProgram = -1;
    g_auth.open = true;
    SceneBuffer_SetStencil(true); // For the shadows of the characters
    if (g_authOptions.map)
        OpenMap();
    // The program of the map loads the bank of the sounds with the name of the PKS of an AUTH file (the package it loads
    // the cutscene from, e.g. a1_busno.snd with BUSS for the cutscene 16 of scene/01/d000), or of the map
    if (sounds != NULL)
        CutsceneSounds_Use(sounds, g_auth.player.program.found ? &g_auth.player.program : NULL, carry);
    else
        CutsceneSounds_Load(g_auth.player.sceneFolder[0] != '\0' ? g_auth.player.sceneFolder : NULL,
            soundMapinfo != NULL ? soundMapinfo : g_auth.player.mapinfoPath,
            package != NULL && package[0] != '\0' ? package : GetFileName(GetDirectoryPath(g_auth.player.path)), &g_auth.player.sequence,
            g_auth.player.program.found ? &g_auth.player.program : NULL);
    ComputeBounds();
    ResetCamera();
    FreeCamera_SetFly(&g_auth.camera, g_authOptions.fly);
    g_auth.playing = true;
    // Played on from the previous cutscene: the music goes on
    g_auth.jumped = sounds == NULL || !carry;
    // The time of the loading, which is in that of one of the next two frames, isn't played: it would skip the start
    g_auth.heldFrames = g_auth.jumped ? 2 : 0;
    return true;
}

// Shows a loaded cutscene, of the AUTH file filepath or of the TRCK chunk cutscene of the SCEX chunk of the mapinfo.bin
// filepath (cutscene -1 for an AUTH file), replacing the current one. package and file: the package and the AUTH file
// that the program of the map loads in the slot cutscene (e.g. "BUSS", "seqdata1.bin"), NULL if none; motionBank: the
// motion file that it loads for it, NULL if none. soundMapinfo: the mapinfo.bin whose program loads the banks of the
// sounds and of the music, NULL for that of the map (another map for a cutscene that it loads in a slot played by the
// map, MapProgram_SequenceMapinfo)
static bool Start(const AUTH_Sequence* sequence, const char* filepath, int cutscene, const char* package,
    const SD_Reference* file, const char* motionBank, const char* soundMapinfo) {
    AUTHNext_Cancel();
    AUTHView_Clear(true);
    MAPINFOView_SetCutsceneHour(MapProgram_CutsceneHour(filepath, cutscene, file));
    if (!CutscenePlayer_Prepare(&g_auth.player, sequence, filepath, cutscene, file, motionBank, MAPINFOView_Scene(), NULL)) {
        Log_Error("[AUTHView_Open]: Memory error\n");
        return false;
    }
    return AUTHView_Show(package, soundMapinfo, NULL, false);
}

bool AUTHView_Open(const char* filepath) {
    AUTH_Sequence sequence;
    return AUTH_Load(filepath, &sequence) && Start(&sequence, filepath, -1, NULL, NULL, NULL, NULL);
}

bool AUTHView_OpenMapCutscene(const char* filepath, uint32_t cutscene) {
    AUTH_Sequence sequence;
    return CutscenePlayer_LoadMapCutscene(filepath, cutscene, &sequence) &&
        Start(&sequence, filepath, (int)cutscene, NULL, NULL, NULL, NULL);
}

bool AUTHView_OpenMapSequence(const char* filepath, const SD_Reference* sequence, const char* motionBank) {
    AUTH_Sequence loaded;
    char package[SD_NAME_SIZE], soundMapinfo[1024];
    MapProgram_SequenceMapinfo(filepath, sequence, soundMapinfo, sizeof(soundMapinfo));
    if (!CutscenePlayer_LoadMapSequence(filepath, sequence, &loaded, package) ||
        !Start(&loaded, filepath, sequence->number, package, sequence, motionBank, soundMapinfo))
        return false;
    g_auth.sequence = sequence;
    return true;
}

int AUTHView_MapCutscene(void) {
    return g_auth.open ? g_auth.player.cutscene : -1;
}

const SD_Reference* AUTHView_MapSequence(void) {
    return g_auth.open ? g_auth.sequence : NULL;
}

bool AUTHView_IsMapCutscene(void) {
    return g_auth.open && g_auth.player.cutscene >= 0;
}

bool AUTHView_UsesMap(void) {
    const char* map = MapScene_Path(MAPINFOView_Scene());
    return g_auth.open && map != NULL && Path_Equals(map, g_auth.player.mapinfoPath);
}

// Opens the view of the map of an AUTH file (its parent folder) if it isn't open, behind this one. The view of the map of
// a cutscene of a mapinfo.bin is already open
static void OpenMap(void) {
    if (!AUTHView_UsesMap() && g_auth.player.hasMapinfo && !MAPINFOView_Open(g_auth.player.mapinfoPath))
        Log_Error("[AUTHView_Open]: Failed to load the map %s\n", g_auth.player.mapinfoPath);
}

bool AUTHView_MapState(SCNMap_State* state) {
    return g_auth.player.hasMapSetup && g_auth.player.program.found &&
        SCNCutscene_MapAt(&g_auth.player.program, &g_auth.player.mapSetup, CutscenePlayer_ProgramFrame(&g_auth.player), state);
}

bool AUTHView_IsOpen(void) {
    return g_auth.open;
}

static void Seek(float time) {
    g_auth.player.time = Clamp(time, 0.0f, Duration());
    g_auth.after = 0.0f;
    g_auth.jumped = true;
    // The sounds at the new time are played from it, so it is drawn before it advances
    if (g_auth.heldFrames < 1)
        g_auth.heldFrames = 1;
}

static void SeekFrame(uint32_t frame) {
    Seek(frame / AUTH_FRAME_RATE);
}

// Goes to the frame of the previous (direction -1) or next (1) commands
static void SeekCommand(int direction) {
    uint32_t frame = CutscenePlayer_Frame(&g_auth.player);
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    if (direction > 0) {
        for (uint32_t i = 0; i < sequence->commandCount; i++) {
            if (sequence->commands[i].frame > frame) {
                SeekFrame(sequence->commands[i].frame);
                return;
            }
        }
        Seek(Duration());
    }
    else {
        for (uint32_t i = sequence->commandCount; i-- > 0;) {
            if (sequence->commands[i].frame < frame) {
                SeekFrame(sequence->commands[i].frame);
                return;
            }
        }
        Seek(0.0f);
    }
}

static void TogglePlay(void) {
    if (!g_auth.playing && g_auth.player.time >= Duration() && g_auth.after >= Tail())
        Seek(0.0f);
    g_auth.playing = !g_auth.playing;
}

void AUTHView_Look(Vector3 position, Vector3 target) {
    if (!g_auth.open)
        return;
    FreeCamera_LookFrom(&g_auth.camera, (Camera3D) { position, target, { 0.0f, 1.0f, 0.0f }, SCENE3D_FOVY, CAMERA_PERSPECTIVE });
    g_authOptions.cutsceneCamera = false;
}

bool AUTHView_Seek(uint32_t frame) {
    if (!g_auth.open)
        return false;
    SeekFrame(frame);
    return true;
}

void AUTHView_SetSeeking(bool seeking) {
    g_auth.seeking = seeking;
}

bool AUTHView_SetPlaying(bool playing) {
    if (!g_auth.open)
        return false;
    if (playing != g_auth.playing)
        TogglePlay();
    return true;
}

void AUTHView_SetCutsceneCamera(bool cutscene) {
    g_authOptions.cutsceneCamera = cutscene;
}

bool AUTHView_HasCutsceneCamera(void) {
    return g_authOptions.cutsceneCamera;
}

bool AUTHView_Playback(uint32_t* frame, uint32_t* duration, bool* playing) {
    if (!g_auth.open)
        return false;
    *frame = ProgramFrame();
    *duration = g_auth.player.sequence.duration;
    *playing = g_auth.playing;
    return true;
}

static bool Playback(ViewPlayback* playback) {
    playback->rate = AUTH_FRAME_RATE;
    playback->seekable = true;
    return AUTHView_Playback(&playback->frame, &playback->duration, &playback->playing);
}

static void SeekBar(uint32_t frame, bool seeking) {
    g_auth.seeking = seeking;
    if (seeking)
        AUTHView_Seek(frame);
}

static void Settings(void) {
    Settings_BindBool("cutscene.fly", &g_authOptions.fly);
    Settings_BindBool("cutscene.labels", &g_authOptions.labels);
    Settings_BindBool("cutscene.subtitles", &g_authOptions.subtitles);
    Settings_BindBool("cutscene.map", &g_authOptions.map);
    Settings_BindBool("cutscene.lights", &g_authOptions.lights);
    Settings_BindBool("cutscene.chain", &g_authOptions.chain);
    Settings_BindInt("cutscene.screen", &g_authOptions.screen, AUTHVIEW_SCREEN_GAME, AUTHVIEW_SCREEN_FILL);
}

void AUTHView_Toolbar(void) {
    // The view of the map is open behind the cutscene
    if (AUTHView_UsesMap()) {
        Toolbar_Section(TOOLBAR_NAVIGATION);
        if (Toolbar_Button(ICON_ARROW_LEFT, "Back", "Back to the map", KEY_BACKSPACE)) {
            AUTHView_Close();
            return;
        }
    }
    Toolbar_Section(TOOLBAR_PLAYBACK);
    if (Toolbar_Button(g_auth.playing ? ICON_PLAYER_PAUSE : ICON_PLAYER_PLAY, NULL, "Play or pause", KEY_SPACE))
        TogglePlay();
    if (Toolbar_Button(ICON_PLAYER_PREVIOUS, NULL, "Go to the start", KEY_HOME))
        Seek(0.0f);
    if (Toolbar_Button(ICON_ARROW_LEFT_FILL, NULL, "Previous command", TOOLBAR_REPEAT | KEY_LEFT))
        SeekCommand(-1);
    if (Toolbar_Button(ICON_ARROW_RIGHT_FILL, NULL, "Next command", TOOLBAR_REPEAT | KEY_RIGHT))
        SeekCommand(1);
    Toolbar_Disable(AUTHNext_Slot() < 0);
    if (Toolbar_Button(ICON_PLAYER_NEXT, NULL, "Next cutscene", KEY_PAGE_DOWN)) {
        AUTHNext_Open(false);
        Toolbar_Disable(false);
        return;
    }
    // The next one is the one that the program of the map plays after this one
    Toolbar_Disable(g_auth.player.cutscene < 0);
    Toolbar_Toggle(ICON_REPEAT_FILL, "Chain", "Play the next cutscene at the end, as the game does", KEY_N, &g_authOptions.chain);
    Toolbar_Disable(false);
    Toolbar_Section("Camera");
    int mode = g_authOptions.cutsceneCamera ? 1 : 0;
    if (Toolbar_Choice("Free camera;Cutscene", "Free camera, or the camera of the cutscene", KEY_C, &mode))
        g_authOptions.cutsceneCamera = mode == 1;
    Toolbar_Choice("4:3;16:9;Fill", "Screen of the cutscene: 4:3 is the one of the game", KEY_V, &g_authOptions.screen);
    if (Toolbar_Button(ICON_RESTART, NULL, "Reset the free camera", KEY_R)) {
        ResetCamera();
        g_authOptions.cutsceneCamera = false;
    }
    bool fly = !g_authOptions.cutsceneCamera && g_authOptions.fly;
    if (Toolbar_Toggle(ICON_TARGET_MOVE, "Fly", "Fly with W/A/S/D and Q/E", KEY_F, &fly)) {
        // Flies from the position of the camera of the cutscene, or of the free camera, looking around it
        if (fly && g_authOptions.cutsceneCamera)
            FreeCamera_LookFrom(&g_auth.camera, AUTHDraw_Camera());
        g_authOptions.fly = fly;
        g_authOptions.cutsceneCamera = false;
    }
    Toolbar_Section("Show");
    Toolbar_Toggle(ICON_TEXT_A, "Labels", "Name, sound and motion of each character", KEY_L, &g_authOptions.labels);
    Toolbar_Toggle(ICON_TEXT_POPUP, "Subtitles", "Show the subtitles of the voices", KEY_T, &g_authOptions.subtitles);
    // As the program of the map changes them (LightGroup, AmbientColor, LightControl), else a light from the camera. The
    // exteriors are always lit from the camera: the game also lights them by the hour and the weather
    Toolbar_Toggle(ICON_STAR, "Lights", "Light the characters with the lights of the map", KEY_I, &g_authOptions.lights);
    Toolbar_Disable(!g_auth.player.hasMapinfo);
    if (Toolbar_Toggle(ICON_MAPS, "Map", "Show the map around the cutscene", KEY_M, &g_authOptions.map) && g_authOptions.map)
        OpenMap();
    Toolbar_Disable(false);
}

// The ambient sound of the map is heard from the camera of the cutscene, at the hour and with the weather of the map
SCNCutscene_Listener AUTHView_Listener(void) {
    SCNCutscene_Listener listener = { .hour = 10 };
    MapScene* scene = MAPINFOView_Scene();
    if (scene != NULL && scene->options->dateSet) {
        listener.hour = scene->options->gameDate.hour;
        listener.minute = scene->options->gameDate.minute;
        SCNMap_State state;
        SCNWeather weather;
        if (g_auth.player.program.sourceCount > 0 && MapSceneDate_Weather(scene, AUTHView_MapState(&state) ? &state : NULL,
            CutscenePlayer_ProgramFrame(&g_auth.player), &weather)) {
            listener.clouds = weather.levels[SCNMAP_CLOUDS];
            listener.rain = weather.levels[SCNMAP_RAIN];
            listener.snow = weather.levels[SCNMAP_SNOW];
        }
    }
    return listener;
}

static void UpdateInput(Rectangle scene) {
    FreeCamera_KeepFly(&g_auth.camera, g_authOptions.fly);
    if (!g_authOptions.cutsceneCamera)
        FreeCamera_Update(&g_auth.camera, scene, 0.1f);

    if (g_auth.heldFrames > 0)
        g_auth.heldFrames--;
    else if (g_auth.playing && !g_auth.seeking) {
        if (g_auth.player.time >= Duration())
            g_auth.after += Scene3D_FrameTime();
        else
            g_auth.player.time += Scene3D_FrameTime();
        if (g_auth.player.time >= Duration()) {
            g_auth.player.time = Duration();
            if (g_auth.after >= Tail()) {
                g_auth.after = Tail();
                // The music goes on while the next cutscene is opened
                g_openNext = g_authOptions.chain && AUTHNext_Slot() >= 0;
                g_auth.playing = g_openNext;
            }
        }
    }
    SCNCutscene_Listener listener = AUTHView_Listener();
    CutsceneMusic_SetListener(g_auth.player.sequence.camera, &listener);
    CutsceneSounds_Update(g_auth.player.time, g_auth.playing && !g_auth.seeking, g_auth.jumped);
    g_auth.jumped = false;
}

void AUTHView_Draw(Rectangle area) {
    if (g_openNext && g_auth.open && AUTHNext_IsReady()) {
        g_openNext = false;
        AUTHNext_Open(true);
    }
    if (g_auth.open && g_authOptions.chain)
        AUTHNext_Prepare();
    if (!g_auth.open || area.width <= 0.0f || area.height <= 0.0f)
        return;

    UpdateInput(area);
    AUTHDraw_Scene(area, Style_Font(), STYLE_FONT_SIZE);
}

// The cutscene of the mapinfo.bin and its map, if they are known, before the rest of the status
static const char* CutsceneText(void) {
    const GameDB_Map* map = GameDB_MapOfFile(g_auth.player.mapinfoPath);
    if (g_auth.player.cutscene >= 0)
        return map != NULL ? TextFormat("Cutscene %d of %s, ", g_auth.player.cutscene, map->name) : TextFormat("Cutscene %d, ", g_auth.player.cutscene);
    return map != NULL ? TextFormat("%s, ", map->name) : "";
}

void AUTHView_Status(ViewStatus* status) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    snprintf(status->file, sizeof(status->file), "%s", g_auth.player.path);
    CutsceneSounds_Info sounds;
    CutsceneSounds_GetInfo(&sounds);
    CutsceneMusic_Info music;
    CutsceneMusic_GetInfo(&music);
    char musicText[32] = "";
    if (music.music > 0)
        snprintf(musicText, sizeof(musicText), ", music %u/%u", music.found, music.music);
    snprintf(status->info, sizeof(status->info), "%s%s, %u characters, %u commands, voices %u/%u, effects %u/%u%s%s%s%s",
        CutsceneText(), Text_FormatTime(Duration()), sequence->characterCount, sequence->commandCount, sounds.voices, sounds.voiceCommands, sounds.effects, sounds.effectCommands,
        sounds.bank[0] != '\0' ? " in " : "", sounds.bank, g_auth.player.program.found ? TextFormat(", program: %u node calls, sounds %u/%u",
        g_auth.player.program.nodeCount, sounds.programEffects, sounds.programCommands) : "",
        musicText);
    if (g_authOptions.cutsceneCamera)
        snprintf(status->hint, sizeof(status->hint), "Click the timeline: seek");
    else
        snprintf(status->hint, sizeof(status->hint), "%s", FreeCamera_Help(&g_auth.camera));
}

// The map of the cutscene stays open behind it
static bool KeepsOpen(const View* other) {
    return other == &MAPINFOView_View && AUTHView_UsesMap();
}

static const ViewFormat g_formats[] = {
    { "AUTH", ".auth", "auth", NULL, AUTHView_Open, "Cutscenes", "auth" },
};

const View AUTHView_View = {
    .name = "Cutscene",
    .formatCount = 1,
    .formats = g_formats,
    .scene = true,
    .sound = true,
    .close = AUTHView_Close,
    .isOpen = AUTHView_IsOpen,
    .draw = AUTHView_Draw,
    .list = AUTHTimeline_DrawList,
    .playback = Playback,
    .seek = SeekBar,
    .timeline = AUTHView_DrawTimeline,
    .toolbar = AUTHView_Toolbar,
    .settings = Settings,
    .status = AUTHView_Status,
    .look = AUTHView_Look,
    .keepsOpen = KeepsOpen,
};
