#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <raylib.h>
#include <raymath.h>
#include "app/style.h"
#include "app/settings.h"
#include "audio/audioOutput.h"
#include "core/log.h"
#include "core/growArray.h"
#include "app/gameDB.h"
#include "core/path.h"
#include "core/text.h"
#include "core/thread.h"
#include "formats/animation/auth.h"
#include "formats/animation/motn.h"
#include "formats/archive/pkf.h"
#include "formats/archive/pks.h"
#include "formats/map/mapinfo.h"
#include "formats/script/chrt.h"
#include "scenario/scnCutscene.h"
#include "render/bounds.h"
#include "ui/freeCamera.h"
#include "render/mt5Pose.h"
#include "render/mt5Render.h"
#include "render/particlesRender.h"
#include "render/scene3D.h"
#include "ui/properties.h"
#include "shell/shellUi.h"
#include "ui/input.h"
#include "ui/toolbar.h"
#include "ui/tree.h"
#include "cutscene/cutsceneSounds.h"
#include "views/auth/authView.h"
#include "cutscene/cutsceneMusic.h"
#include "views/auth/authViewInternal.h"
#include "game/mapProgram.h"
#include "game/mapFiles.h"
#include "views/mapinfo/mapinfoView.h"

#define AUTHVIEW_SOUND_TIME     0.5f    // Seconds a sound with no length is shown
#define AUTHVIEW_NEAR           0.05    // Planes of the camera of the cutscene, and of the free camera with the map
#define AUTHVIEW_FAR            2000.0
#define AUTHVIEW_CAMERA_FOV     55.4f   // Horizontal, of the cameras without a valid field of view (the usual one)

// Groups of the tree: the characters, then the commands in the lanes of the timeline
typedef enum {
    GROUP_CHARACTERS,
    GROUP_MOTIONS,
    GROUP_VOICES,
    GROUP_SOUNDS,
    GROUP_OTHER,
    GROUP_PROGRAM,
    GROUP_COUNT,
} Group;

static const char* g_groupNames[GROUP_COUNT] = { "Characters", "Motions", "Voices", "Sounds", "Other", "Program" };

// Kept when another cutscene is opened
typedef struct {
    bool            cutsceneCamera; // Show the scene from the camera of the cutscene
    bool            fly;
    bool            expanded[GROUP_COUNT];
    bool            charactersShown;
    bool            labels;         // Name, sound and motion over the characters
    bool            subtitles;      // The text of the voices, as the game draws it
    bool            map;            // The models of the map of the cutscene, as its view shows them
    bool            lights;         // The characters are lit by the lights of the map, as the program changes them
    bool            chain;          // At the end of a cutscene of a map, play the one that its program plays next
    int             screen;         // Screen of the camera of the cutscene: AUTHVIEW_SCREEN_*
} AUTHView_Options;

// Screens of the camera of the cutscene. All of them keep the vertical field of view of the 4:3 screen of the game
enum { AUTHVIEW_SCREEN_GAME, AUTHVIEW_SCREEN_WIDE, AUTHVIEW_SCREEN_FILL };

static bool g_openNext;             // The next cutscene is opened at the next frame (once it is prepared)

// The next cutscene that the program of the map plays, prepared in a thread while the current one plays (the run of the
// program and the sounds), so that it plays on without a stop
static struct {
    Thread                  thread;     // NULL when not preparing
    AtomicInt               done;
    int                     cutscene;   // Prepared or being prepared, -1 if none
    char                    path[CUTSCENEPLAYER_PATH_SIZE];
    MapScene*               map;
    const SD_Reference*     sequence;   // The AUTH file that the program loads in the slot (NextSequence), NULL if none
    char                    motionBank[1024];   // Its motion file, empty if none
    char                    soundMapinfo[1024]; // The mapinfo.bin with the banks of its sounds
    char                    package[SD_NAME_SIZE]; // Its package, set by the thread
    CutscenePlayer*         player;     // Prepared (CutscenePlayer_Prepare), NULL if it failed
    CutsceneSounds_Loaded*  sounds;
} g_next = { .cutscene = -1 };

AUTHView_State g_auth;
static AUTHView_Options g_options = {
    .cutsceneCamera = true,
    .fly = true,
    .subtitles = true,
    .map = true,
    .lights = true,
    .chain = true,
    .expanded = { true, true, true, true, true, true },
    .charactersShown = true,
};

static const Color g_characterColors[] = {
    { 230, 120, 80, 255 }, { 90, 170, 255, 255 }, { 120, 210, 110, 255 }, { 230, 200, 80, 255 },
    { 200, 120, 230, 255 }, { 80, 210, 200, 255 }, { 240, 140, 170, 255 }, { 170, 170, 170, 255 },
};

static const Color g_cameraColor = { 255, 255, 255, 255 };
static const Color g_motionColor = { 90, 140, 220, 255 };
static const Color g_voiceColor = { 240, 160, 60, 255 };
static const Color g_soundColor = { 110, 200, 110, 255 };
static const Color g_otherColor = { 170, 120, 220, 255 };
static const Color g_programColor = { 80, 200, 220, 255 };

#define COLOR_COUNT (sizeof(g_characterColors) / sizeof(g_characterColors[0]))

static void OpenMap(void);

static float Duration(void) {
    return g_auth.player.sequence.duration / AUTH_FRAME_RATE;
}

// The seconds the screen goes on fading after the end of the cutscene, as the program fades it (e.g. to black after the
// cutscene 24 of scene/01/op00): the last frame stays under the fade
static float Tail(void) {
    uint32_t end = g_auth.player.program.found ? SCNCutscene_ScreenEnd(&g_auth.player.program) : 0;
    return end > g_auth.player.sequence.duration ? (end - g_auth.player.sequence.duration) / AUTH_FRAME_RATE : 0.0f;
}

// The frame of the program with the frames played after the end
static uint32_t ProgramFrame(void) {
    return CutscenePlayer_Frame(&g_auth.player) + (uint32_t)(g_auth.after * AUTH_FRAME_RATE + 0.001f);
}

static Color CharacterColor(int character) {
    return character >= 0 ? g_characterColors[character % COLOR_COUNT] : LIGHTGRAY;
}

// Name of the character of an ID value, its ID if it has none
static const char* CharacterText(uint32_t id) {
    return GameDB_CharacterDisplay(IDText(id));
}

// File name of a sound path, without the extension
static const char* SoundName(uint32_t sound) {
    if (sound >= g_auth.player.sequence.soundCount)
        return TextFormat("sound %u", sound);
    return GetFileNameWithoutExt(g_auth.player.sequence.sounds[sound]);
}

static const char* MotionName(uint32_t id) {
    for (uint32_t i = 0; i < g_auth.player.motionCount; i++) {
        if (g_auth.player.motions[i].id == id && g_auth.player.motions[i].name != NULL)
            return g_auth.player.motions[i].name;
    }
    for (uint32_t i = 0; i < g_auth.player.bankCount; i++) {
        const char* name = MOTN_FindName(&g_auth.player.banks[i], id);
        if (name != NULL)
            return name;
    }
    return NULL;
}

// Seconds a voice or a sound is heard
static float CommandLength(const AUTH_Command* command) {
    if (command->opcode == AUTH_COMMAND_VOICE)
        return AUTH_ArgFloat(command, 4);
    if (command->opcode == AUTH_COMMAND_SOUND && command->argCount >= 9)
        return AUTH_ArgFloat(command, 8);
    return AUTHVIEW_SOUND_TIME;
}

static const char* CommandText(const AUTH_Command* command) {
    const char* id = CharacterText(Arg(command, 0));
    switch (command->opcode) {
    case AUTH_COMMAND_START:
        return "Start";
    case AUTH_COMMAND_CHARACTER:
        return TextFormat("Character %s = %u", id, Arg(command, 1));
    case AUTH_COMMAND_MOTION: {
        const char* name = MotionName(Arg(command, 1));
        return TextFormat("Motion %s 0x%X %u-%u%s%s", id, Arg(command, 1), Arg(command, 2), Arg(command, 3),
            name != NULL ? " " : "", name != NULL ? name : "");
    }
    case AUTH_COMMAND_EXPRESSION:
        return TextFormat("Expression %s %u, mouth %u, %u frames", id, Arg(command, 1), Arg(command, 2), Arg(command, 3));
    case AUTH_COMMAND_VOICE:
        return TextFormat("Voice %s %s %.2f s", id, SoundName(Arg(command, 1)), AUTH_ArgFloat(command, 4));
    case AUTH_COMMAND_SOUND:
        if (command->argCount >= 9)
            return TextFormat("Sound %s %s 0x%08X to %s %.2f s", id, SoundName(Arg(command, 2)), Arg(command, 1),
                CharacterText(Arg(command, 3)), AUTH_ArgFloat(command, 8));
        return TextFormat("Sound %s %s 0x%08X", id, SoundName(Arg(command, 2)), Arg(command, 1));
    default:
        return TextFormat("Command %u (%u arguments)", command->opcode, command->argCount);
    }
}

// What the command does, and to what: its character and its motion or sound, without the other arguments
static const char* CommandName(const AUTH_Command* command) {
    const char* id = CharacterText(Arg(command, 0));
    switch (command->opcode) {
    case AUTH_COMMAND_START:
        return "Start";
    case AUTH_COMMAND_CHARACTER:
        return TextFormat("Character %s", id);
    case AUTH_COMMAND_MOTION: {
        const char* name = MotionName(Arg(command, 1));
        return name != NULL ? TextFormat("Motion %s %s", id, name) : TextFormat("Motion %s 0x%X", id, Arg(command, 1));
    }
    case AUTH_COMMAND_EXPRESSION:
        return TextFormat("Expression %s %u", id, Arg(command, 1));
    case AUTH_COMMAND_VOICE:
        return TextFormat("Voice %s %s", id, SoundName(Arg(command, 1)));
    case AUTH_COMMAND_SOUND:
        return TextFormat("Sound %s %s", id, SoundName(Arg(command, 2)));
    default:
        return TextFormat("Command %u", command->opcode);
    }
}

// The frame and the name of the commands; the ID and the name of the characters
static bool CreateLabels(void) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    g_auth.labels = malloc((sequence->commandCount + 1) * sizeof(*g_auth.labels));
    g_auth.characterLabels = malloc((sequence->characterCount + 1) * sizeof(*g_auth.characterLabels));
    g_auth.shownCharacters = malloc((sequence->characterCount + 1) * sizeof(bool));
    if (g_auth.labels == NULL || g_auth.characterLabels == NULL || g_auth.shownCharacters == NULL)
        return false;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        snprintf(g_auth.labels[i], AUTHVIEW_LABEL_SIZE, "%5u  %s", command->frame, CommandName(command));
    }
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        snprintf(g_auth.characterLabels[i], AUTHVIEW_LABEL_SIZE, "%s", GameDB_CharacterLabel(sequence->characters[i].id));
        g_auth.shownCharacters[i] = true;
    }
    return true;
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

static void PrepareNext(void* arg) {
    (void)arg;
    CutscenePlayer* player = malloc(sizeof(CutscenePlayer));
    AUTH_Sequence sequence;
    const SD_Reference* reference = g_next.sequence;
    g_next.package[0] = '\0';
    if (player != NULL && (!(reference != NULL ? CutscenePlayer_LoadMapSequence(g_next.path, reference, &sequence, g_next.package) :
        CutscenePlayer_LoadMapCutscene(g_next.path, (uint32_t)g_next.cutscene, &sequence)) ||
        !CutscenePlayer_Prepare(player, &sequence, g_next.path, g_next.cutscene, reference,
            reference != NULL && g_next.motionBank[0] != '\0' ? g_next.motionBank : NULL, g_next.map))) {
        free(player);
        player = NULL;
    }
    if (player != NULL) {
        // As Show: the bank of the sounds with the name of the package of the AUTH file, or of the map
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        Path_Directory(player->path, folder, sizeof(folder));
        g_next.sounds = CutsceneSounds_LoadApart(player->sceneFolder[0] != '\0' ? player->sceneFolder : NULL,
            reference != NULL ? g_next.soundMapinfo : player->mapinfoPath,
            reference != NULL && g_next.package[0] != '\0' ? g_next.package : Path_LastComponent(folder), &player->sequence,
            player->program.found ? &player->program : NULL);
    }
    g_next.player = player;
    Atomic_Store(&g_next.done, 1);
}

// Waits for the thread that prepares the next cutscene, if any
static void JoinNext(void) {
    if (g_next.thread != NULL)
        Thread_Join(g_next.thread);
    g_next.thread = NULL;
}

static void CancelNext(void) {
    JoinNext();
    if (g_next.player != NULL) {
        CutscenePlayer_Close(g_next.player);
        free(g_next.player);
    }
    CutsceneSounds_FreeLoaded(g_next.sounds);
    g_next.player = NULL;
    g_next.sounds = NULL;
    g_next.cutscene = -1;
}

// Closes the cutscene, but the sounds when they go on into the next one
static void CloseView(bool sounds) {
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
    CancelNext();
    CloseView(true);
    MAPINFOView_SetCutsceneHour(-1);
}

// Shows a loaded cutscene, of the AUTH file filepath or of the TRCK chunk cutscene of the SCEX chunk of the mapinfo.bin
// filepath (cutscene -1 for an AUTH file), replacing the current one. package and file: the package and the AUTH file
// that the program of the map loads in the slot cutscene (e.g. "BUSS", "seqdata1.bin"), NULL if none; motionBank: the
// motion file that it loads for it, NULL if none
// The characters shown are posed by the drawing at the current frame
static bool CharacterDrawn(void* context, uint32_t character) {
    (void)context;
    return AUTHView_IsCharacterShown(character);
}

// Shows the cutscene of the player once prepared (CutscenePlayer_Prepare): loads its models, and plays its sounds, loaded
// apart (CutsceneSounds_LoadApart, with carry if it plays on after the previous one) or else loaded now (package and
// soundMapinfo: as Start)
static bool Show(const char* package, const char* soundMapinfo, CutsceneSounds_Loaded* sounds, bool carry) {
    if (!CutscenePlayer_Finish(&g_auth.player, package) || !CreateLabels() ||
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
    if (g_options.map)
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
    FreeCamera_SetFly(&g_auth.camera, g_options.fly);
    g_auth.playing = true;
    // Played on from the previous cutscene: the music goes on
    g_auth.jumped = sounds == NULL || !carry;
    // The time of the loading, which is in that of one of the next two frames, isn't played: it would skip the start
    g_auth.heldFrames = g_auth.jumped ? 2 : 0;
    return true;
}

// soundMapinfo: the mapinfo.bin whose program loads the banks of the sounds and of the music, NULL for that of the map
// (another map for a cutscene that it loads in a slot played by the map, MapProgram_SequenceMapinfo)
static bool Start(const AUTH_Sequence* sequence, const char* filepath, int cutscene, const char* package,
    const SD_Reference* file, const char* motionBank, const char* soundMapinfo) {
    CancelNext();
    CloseView(true);
    MAPINFOView_SetCutsceneHour(MapProgram_CutsceneHour(filepath, cutscene, file));
    if (!CutscenePlayer_Prepare(&g_auth.player, sequence, filepath, cutscene, file, motionBank, MAPINFOView_Scene())) {
        Log_Error("[AUTHView_Open]: Memory error\n");
        return false;
    }
    return Show(package, soundMapinfo, NULL, false);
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

// The fade that the program of the map gives to a character at the current frame (CharacterOpacity): 0 if none
static float ProgramFade(uint32_t idValue) {
    float opacity = 1.0f;
    return SCNCutscene_OpacityAt(&g_auth.player.program, idValue, CutscenePlayer_Frame(&g_auth.player), &opacity) ? 1.0f - opacity : 0.0f;
}

// The characters of the map that are in the cutscene aren't drawn with the map: the cutscene places them; nor those that
// the program of the map has placed at the current frame, drawn by the cutscene, nor those that it hides or puts to
// sleep (e.g. the machine VM_0 of scene/01/d000, replaced by JIHN for the cutscene 22 of its vending machine), nor the
// props of other scenes (e.g. the quilt FUT1 of scene/01/jomo, over Ryo on his bed in the cutscene 16). The
// others are drawn with the opacity that the program gives them (e.g. the picture GAKU and the doors DOOR and DOR2 of
// scene/02/toki, which fade out from the frame 1800 to 1900 of the cutscene of seqdata0.bin)
static float MapCharacterFade(const CHRT_Character* character) {
    const char* id = character->id;
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        if (strcmp(g_auth.player.sequence.characters[i].id, id) == 0)
            return 1.0f;
    }
    uint32_t idValue = 0;
    memcpy(&idValue, id, strlen(id) < 4 ? strlen(id) : 4);
    if (CutscenePose_MapCharacterHidden(&g_auth.player, character))
        return 1.0f;
    for (uint32_t i = 0; i < g_auth.player.placedCount; i++) {
        if (strcmp(g_auth.player.placed[i].id, id) == 0 && g_auth.player.placed[i].model >= 0 && CutscenePose_PlacedDrawn(&g_auth.player, &g_auth.player.placed[i], CutscenePlayer_Frame(&g_auth.player)))
            return 1.0f;
    }
    return ProgramFade(idValue);
}

// The door that a character of the cutscene is at the current frame (e.g. dor0 in the cutscene 35 of scene/01/jomo)
static bool MapDoorHidden(const MAPINFO_Door* door) {
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount && door->record >= 0; i++) {
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(&g_auth.player.program, g_auth.player.sequence.characters[i].idValue,
            CutscenePlayer_Frame(&g_auth.player));
        if (image != NULL && image->door && image->record == (uint32_t)door->record && g_auth.player.characterModels[i].model >= 0)
            return true;
    }
    return false;
}

// The MAP models that the program of the map shows or hides (MapModelDisplay) and fades (MapModelOpacity) up to the
// current frame (e.g. map.mt5 of scene/02/toki, faded out from the frame 1800 to 1900 of the cutscene of seqdata0.bin,
// hidden until 2520 and faded in up to 2580)
static void MapModelChange(int slot, bool* shown, float* fade) {
    float opacity = 1.0f - *fade;
    SCNMap_State state;
    if (AUTHView_MapState(&state)) {
        // As the path of the program to the cutscene and the cutscene leave it (scnMap.h): the slots it doesn't set
        // are as the map shows them
        uint32_t bit = 1u << slot;
        if ((state.displaySet & bit) && !(state.displayVaries & bit))
            *shown = (state.shown & bit) != 0;
        if (state.opacitySet & bit)
            *fade = 1.0f - state.opacity[slot];
        return;
    }
    if (SCNCutscene_MapModelAt(&g_auth.player.program, (uint32_t)slot, CutscenePlayer_Frame(&g_auth.player), shown, &opacity))
        *fade = 1.0f - opacity;
}

// The place of a MAP model (MapModelPosition) as the path of the program to the cutscene and the cutscene leave it
static void MapModelPlace(int slot, bool* placed, float translation[3], float* angle) {
    SCNMap_State state;
    if (AUTHView_MapState(&state))
        *placed = SCNMap_SlotPlace(&state, slot, translation, angle);
}

// The slot of a MAP model of a package that the program loads, as the state of the map at the current frame has it
static bool MapModelSlot(const char* package, const char* model, int* slot) {
    SCNMap_State state;
    if (!AUTHView_MapState(&state))
        return false;
    int index = SCNMap_FindPackage(&g_auth.player.mapSetup, package);
    if (index < 0 || SCNMap_ModelIndex(&g_auth.player.mapSetup, index, model) < 0)
        return false;
    *slot = SCNMap_SlotOf(&g_auth.player.mapSetup, &state, index, model);
    return true;
}

// Whether a package of the map is loaded, as the state of the map at the current frame has it
static bool PackageLoaded(const char* package, bool* loaded) {
    SCNMap_State state;
    return AUTHView_MapState(&state) && SCNMap_IsPackageKnown(&g_auth.player.mapSetup, &state, package, loaded);
}

static MapScene_Changes g_mapChanges = { .characterFade = MapCharacterFade, .mapModel = MapModelChange, .mapModelPlace = MapModelPlace,
    .mapModelSlot = MapModelSlot, .packageLoaded = PackageLoaded, .doorHidden = MapDoorHidden };

bool AUTHView_MapState(SCNMap_State* state) {
    return g_auth.player.hasMapSetup && g_auth.player.program.found &&
        SCNCutscene_MapAt(&g_auth.player.program, &g_auth.player.mapSetup, CutscenePlayer_Frame(&g_auth.player), state);
}

// The lights of the map at the current frame, as the program of the map changes them
static struct {
    uint32_t            capacity;
    MT5Render_Light*    lights;
    uint16_t*           ids;
    MT5Render_Lighting  lighting;
    MT5Render_Lighting  objectLighting; // The same without the light of the people, for the objects
} g_lights;

// The lighting of a character of the cutscene: the objects (e.g. the constellations SEZ1 and SEZ2 of the cutscene of
// seqdata0.bin of scene/02/toki) aren't lit by the light that the game gives to the people
static const MT5Render_Lighting* CharacterLighting(bool human) {
    const MT5Render_Lighting* lighting = g_mapChanges.lighting;
    if (human || lighting == NULL || !lighting->fromCamera)
        return lighting;
    g_lights.objectLighting = *lighting;
    g_lights.objectLighting.fromCamera = false;
    memset(g_lights.objectLighting.sunColor, 0, sizeof(g_lights.objectLighting.sunColor));
    return &g_lights.objectLighting;
}

// The lights that light the characters at the current frame, NULL if from the camera (the Lights toggle is off, the
// map has no lights, or they are of an exterior, which the game also lights by the hour and the weather): the group of
// lights of the map chosen by the last call to LightGroup, before the cutscene (e.g. the group 6 of scene/03/mfbt for
// those of TERY) or in it, with the ambient color and the intensities that the calls to AmbientColor and LightControl
// after it give (e.g. the blue light 4 of the group 1 of scene/02/toki, which fades out from the frame 2501 to 2530 of
// the cutscene of seqdata0.bin)
static const MT5Render_Lighting* CutsceneLighting(void) {
    uint32_t total = MapScene_LightCount(MAPINFOView_Scene());
    if (!g_options.lights || !AUTHView_UsesMap() || total == 0)
        return NULL;
    if (total > g_lights.capacity) {
        MT5Render_Light* lights = realloc(g_lights.lights, total * sizeof(MT5Render_Light));
        if (lights != NULL)
            g_lights.lights = lights;
        uint16_t* ids = realloc(g_lights.ids, total * sizeof(uint16_t));
        if (ids != NULL)
            g_lights.ids = ids;
        if (lights == NULL || ids == NULL)
            return NULL;
        g_lights.capacity = total;
    }
    // As the path of the program to the cutscene and the cutscene leave them
    SCNMap_State mapState;
    bool hasState = AUTHView_MapState(&mapState);
    uint32_t group = hasState ? mapState.lightGroup : 0;
    if (MapScene_IsOutdoorGroup(MAPINFOView_Scene(), group))
        return NULL;
    // The weather module sets its light over the one of the group at every frame (e.g. the day of the harbor of
    // scene/03/mend, whose groups are of the night), unless the program switched it off (the night of the shrine of the
    // cutscene of seqdata0.bin of NZOM there)
    bool airOff = hasState && mapState.airLight == SCNMAP_SET && !mapState.airLightOn;
    const MT5Render_Lighting* air = airOff ? NULL : MapScene_AirLighting(MAPINFOView_Scene());
    if (air != NULL)
        return air;
    MT5Render_Lighting* lighting = &g_lights.lighting;
    lighting->lightCount = MapScene_GroupLights(MAPINFOView_Scene(), group, lighting->ambient, g_lights.lights, g_lights.ids, total);
    lighting->lights = g_lights.lights;
    // The light that the game gives to each character, from the camera
    float characterColor[3] = { 0.0f, 0.0f, 0.0f };
    lighting->fromCamera = MapScene_CharacterLight(MAPINFOView_Scene(), group, characterColor);
    memcpy(lighting->sunColor, characterColor, sizeof(characterColor));
    if (hasState && mapState.ambientSet == SCNMAP_SET)
        memcpy(lighting->ambient, mapState.ambient, sizeof(lighting->ambient));
    for (uint32_t l = 0; hasState && l < lighting->lightCount; l++) {
        if (g_lights.ids[l] < SCNMAP_LIGHTS && (mapState.intensitySet & (1u << g_lights.ids[l])))
            g_lights.lights[l].intensity = mapState.intensities[g_lights.ids[l]];
    }
    return lighting;
}

static bool ShowsMap(void) {
    return g_options.map && AUTHView_UsesMap();
}

bool AUTHView_IsOpen(void) {
    return g_auth.open;
}

// Index of the last command at or before the current frame, -1 if none
static int CurrentCommand(void) {
    uint32_t frame = CutscenePlayer_Frame(&g_auth.player);
    int current = -1;
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount && g_auth.player.sequence.commands[i].frame <= frame; i++)
        current = (int)i;
    return current;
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

// The SCEX chunk of the map has a cutscene in a slot
static bool HasMapCutscene(const MapScene* map, int slot) {
    return (uint32_t)slot < map->file.cutsceneCount && map->cutscenes[slot].valid;
}

// The cutscene that the program of the map plays after this one, none if its file isn't known (CutsceneProgram_FindNext)
static CutsceneProgram_Next FindNext(void) {
    const CutscenePlayer* player = &g_auth.player;
    MapScene* map = MAPINFOView_Scene();
    int next = player->cutscene >= 0 && player->program.found ? player->program.next : -1;
    if (next < 0 || map == NULL)
        return (CutsceneProgram_Next) { next, -1 };
    return CutsceneProgram_FindNext(&map->program, next, player->nextFile, player->nextFolder, HasMapCutscene(map, next));
}

// The AUTH file that the program loads for the next cutscene (e.g. seqdata3.bin of BIKE after seqdata2.bin in
// scene/03/TERY), NULL if it is of the SCEX chunk
static const SD_Reference* NextSequence(void) {
    CutsceneProgram_Next next = FindNext();
    return next.load >= 0 ? &MAPINFOView_Scene()->program.references[next.load] : NULL;
}

// Its slot of the table of cutscenes of the map, -1 if none
static int NextCutscene(void) {
    return FindNext().slot;
}

// The motion file of a cutscene that the program loads (MapProgram_SequenceMotionBank), empty if none
static void SequenceMotionBank(const SD_Reference* sequence, char* path, size_t size) {
    MapScene* map = MAPINFOView_Scene();
    if (map == NULL || !MapProgram_SequenceMotionBank(map->filename, &map->program, sequence, path, size))
        path[0] = '\0';
}

// Starts preparing the next cutscene in a thread, if it isn't yet
static void PrepareNextCutscene(void) {
    int next = NextCutscene();
    if (next < 0 || (next == g_next.cutscene && NextSequence() == g_next.sequence))
        return;
    CancelNext();
    // Not at another hour, which changes the map: it is opened at the end of this one (e.g. GBTM, then NIGHT2 of
    // scene/03/mfsy)
    if (MapProgram_CutsceneHour(g_auth.player.path, next, NextSequence()) !=
        MapProgram_CutsceneHour(g_auth.player.path, g_auth.player.cutscene, g_auth.sequence))
        return;
    // The sounds are loaded in the thread with the audio device ready
    AudioOutput_Open();
    g_next.cutscene = next;
    snprintf(g_next.path, sizeof(g_next.path), "%s", g_auth.player.path);
    g_next.map = MAPINFOView_Scene();
    g_next.sequence = NextSequence();
    g_next.motionBank[0] = '\0';
    if (g_next.sequence != NULL) {
        SequenceMotionBank(g_next.sequence, g_next.motionBank, sizeof(g_next.motionBank));
        MapProgram_SequenceMapinfo(g_next.path, g_next.sequence, g_next.soundMapinfo, sizeof(g_next.soundMapinfo));
    }
    Atomic_Store(&g_next.done, 0);
    g_next.thread = Thread_Create(PrepareNext, NULL);
    if (g_next.thread == NULL)
        Atomic_Store(&g_next.done, 1);
}

// Opens the next cutscene, which plays from its start with what this one leaves: the one prepared if any (waiting for
// it), the music and the sounds of this one playing on into it with carry (at the end of this one)
static void OpenNext(bool carry) {
    int next = NextCutscene();
    if (next < 0)
        return;
    JoinNext();
    if (next == g_next.cutscene && NextSequence() == g_next.sequence && g_next.player != NULL) {
        CutscenePlayer* player = g_next.player;
        CutsceneSounds_Loaded* sounds = g_next.sounds;
        const SD_Reference* sequence = g_next.sequence;
        char package[SD_NAME_SIZE];
        snprintf(package, sizeof(package), "%s", g_next.package);
        g_next.player = NULL;
        g_next.sounds = NULL;
        g_next.cutscene = -1;
        // The hair and the clothes of the characters go on from where this one leaves them
        uint32_t clothCount = 0;
        CutscenePlayer_CarriedCloth* cloth = carry ? CutsceneCloth_Save(&g_auth.player, &clothCount) : NULL;
        CloseView(sounds == NULL);
        g_auth.player = *player;
        free(player);
        if (Show(sequence != NULL ? package : NULL, NULL, sounds, carry)) {
            g_auth.sequence = sequence;
            CutsceneCloth_Carry(&g_auth.player, cloth, clothCount);
        }
        CutsceneCloth_FreeCarried(cloth, clothCount);
        return;
    }
    char path[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(path, sizeof(path), "%s", g_auth.player.path);
    const SD_Reference* sequence = NextSequence();
    if (sequence != NULL) {
        char motionBank[1024];
        SequenceMotionBank(sequence, motionBank, sizeof(motionBank));
        if (!AUTHView_OpenMapSequence(path, sequence, motionBank[0] != '\0' ? motionBank : NULL)) {
            Log_Error("[AUTHView_Open]: Failed to load the cutscene %s of %s\n", sequence->name, sequence->folder);
            // This one ends here, instead of trying again at every frame
            g_auth.playing = false;
        }
    }
    else if (!AUTHView_OpenMapCutscene(path, (uint32_t)next)) {
        Log_Error("[AUTHView_Open]: Failed to load the cutscene %d\n", next);
        g_auth.playing = false;
    }
}

static void TogglePlay(void) {
    if (!g_auth.playing && g_auth.player.time >= Duration() && g_auth.after >= Tail())
        Seek(0.0f);
    g_auth.playing = !g_auth.playing;
}

// The camera of the cutscene at the current time, with its roll, and shaken by the program of the map (CameraShake, e.g.
// by the lightning of the cutscene 24 of scene/01/op00): the game moves the view in the space of the camera
static Camera3D CutsceneCamera(void) {
    Camera3D camera = Scene3D_CurveCamera(g_auth.player.sequence.camera, g_auth.player.time, AUTHVIEW_CAMERA_FOV);
    float shake[2];
    if (SCNCutscene_ShakeAt(&g_auth.player.program, CutscenePlayer_Frame(&g_auth.player), shake)) {
        Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
        Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
        Vector3 up = Vector3CrossProduct(right, forward);
        Vector3 move = Vector3Add(Vector3Scale(right, -shake[0]), Vector3Scale(up, -shake[1]));
        camera.position = Vector3Add(camera.position, move);
        camera.target = Vector3Add(camera.target, move);
    }
    return camera;
}

void AUTHView_Look(Vector3 position, Vector3 target) {
    if (!g_auth.open)
        return;
    FreeCamera_LookFrom(&g_auth.camera, (Camera3D) { position, target, { 0.0f, 1.0f, 0.0f }, SCENE3D_FOVY, CAMERA_PERSPECTIVE });
    g_options.cutsceneCamera = false;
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
    g_options.cutsceneCamera = cutscene;
}

bool AUTHView_HasCutsceneCamera(void) {
    return g_options.cutsceneCamera;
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
    Settings_BindBool("cutscene.fly", &g_options.fly);
    Settings_BindBool("cutscene.labels", &g_options.labels);
    Settings_BindBool("cutscene.subtitles", &g_options.subtitles);
    Settings_BindBool("cutscene.map", &g_options.map);
    Settings_BindBool("cutscene.lights", &g_options.lights);
    Settings_BindBool("cutscene.chain", &g_options.chain);
    Settings_BindInt("cutscene.screen", &g_options.screen, AUTHVIEW_SCREEN_GAME, AUTHVIEW_SCREEN_FILL);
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
    Toolbar_Disable(NextCutscene() < 0);
    if (Toolbar_Button(ICON_PLAYER_NEXT, NULL, "Next cutscene", KEY_PAGE_DOWN)) {
        OpenNext(false);
        Toolbar_Disable(false);
        return;
    }
    // The next one is the one that the program of the map plays after this one
    Toolbar_Disable(g_auth.player.cutscene < 0);
    Toolbar_Toggle(ICON_REPEAT_FILL, "Chain", "Play the next cutscene at the end, as the game does", KEY_N, &g_options.chain);
    Toolbar_Disable(false);
    Toolbar_Section("Camera");
    int mode = g_options.cutsceneCamera ? 1 : 0;
    if (Toolbar_Choice("Free camera;Cutscene", "Free camera, or the camera of the cutscene", KEY_C, &mode))
        g_options.cutsceneCamera = mode == 1;
    Toolbar_Choice("4:3;16:9;Fill", "Screen of the cutscene: 4:3 is the one of the game", KEY_V, &g_options.screen);
    if (Toolbar_Button(ICON_RESTART, NULL, "Reset the free camera", KEY_R)) {
        ResetCamera();
        g_options.cutsceneCamera = false;
    }
    bool fly = !g_options.cutsceneCamera && g_options.fly;
    if (Toolbar_Toggle(ICON_TARGET_MOVE, "Fly", "Fly with W/A/S/D and Q/E", KEY_F, &fly)) {
        // Flies from the position of the camera of the cutscene, or of the free camera, looking around it
        if (fly && g_options.cutsceneCamera)
            FreeCamera_LookFrom(&g_auth.camera, CutsceneCamera());
        g_options.fly = fly;
        g_options.cutsceneCamera = false;
    }
    Toolbar_Section("Show");
    Toolbar_Toggle(ICON_TEXT_A, "Labels", "Name, sound and motion of each character", KEY_L, &g_options.labels);
    Toolbar_Toggle(ICON_TEXT_POPUP, "Subtitles", "Show the subtitles of the voices", KEY_T, &g_options.subtitles);
    // As the program of the map changes them (LightGroup, AmbientColor, LightControl), else a light from the camera. The
    // exteriors are always lit from the camera: the game also lights them by the hour and the weather
    Toolbar_Toggle(ICON_STAR, "Lights", "Light the characters with the lights of the map", KEY_I, &g_options.lights);
    Toolbar_Disable(!g_auth.player.hasMapinfo);
    if (Toolbar_Toggle(ICON_MAPS, "Map", "Show the map around the cutscene", KEY_M, &g_options.map) && g_options.map)
        OpenMap();
    Toolbar_Disable(false);
}

// The ambient sound of the map is heard from the camera of the cutscene, at the hour and with the weather of the map
static void SetListener(void) {
    SCNCutscene_Listener listener = { .hour = 10 };
    MapScene* scene = MAPINFOView_Scene();
    if (scene != NULL && scene->options->dateSet) {
        listener.hour = scene->options->gameDate.hour;
        listener.minute = scene->options->gameDate.minute;
        SCNMap_State state;
        SCNWeather weather;
        if (g_auth.player.program.sourceCount > 0 && MapSceneDate_Weather(scene, AUTHView_MapState(&state) ? &state : NULL,
            CutscenePlayer_Frame(&g_auth.player), &weather)) {
            listener.clouds = weather.levels[SCNMAP_CLOUDS];
            listener.rain = weather.levels[SCNMAP_RAIN];
            listener.snow = weather.levels[SCNMAP_SNOW];
        }
    }
    CutsceneMusic_SetListener(g_auth.player.sequence.camera, &listener);
}

static void UpdateInput(Rectangle scene) {
    FreeCamera_KeepFly(&g_auth.camera, g_options.fly);
    if (!g_options.cutsceneCamera)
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
                g_openNext = g_options.chain && NextCutscene() >= 0;
                g_auth.playing = g_openNext;
            }
        }
    }
    SetListener();
    CutsceneSounds_Update(g_auth.player.time, g_auth.playing && !g_auth.seeking, g_auth.jumped);
    g_auth.jumped = false;
}

// Time of the first jump (a key with the same time as the next one) of the three curves after a time, INFINITY if none
static float NextJump(const AUTH_Curve* curves, float after) {
    float next = INFINITY;
    for (int c = 0; c < 3; c++) {
        for (uint32_t k = 0; k + 1 < curves[c].count; k++) {
            if (curves[c].times[k] == curves[c].times[k + 1] && curves[c].times[k] > after) {
                next = fminf(next, curves[c].times[k]);
                break;
            }
        }
    }
    return next;
}

// Path of a position over the whole cutscene, one point per frame, broken at the jumps
static void DrawPath(const AUTH_Curve* curves, Color color) {
    if (curves[0].count == 0)
        return;
    float step = 1.0f / AUTH_FRAME_RATE;
    Vector3 previous = CurvePoint(curves, 0.0f);
    float jump = NextJump(curves, 0.0f);
    for (float time = step; time <= Duration() + step * 0.5f; time += step) {
        Vector3 point = CurvePoint(curves, time);
        if (time >= jump)
            jump = NextJump(curves, time);
        else
            DrawLine3D(previous, point, color);
        previous = point;
    }
}

// Direction a character faces: rotation Y of 0 faces -Z
static Vector3 CharacterForward(const AUTH_Character* character) {
    float yaw = AUTH_CurveValue(&character->curves[AUTH_CHARACTER_ROTATION_Y], g_auth.player.time, 0.0f) * DEG2RAD;
    return (Vector3) { -sinf(yaw), 0.0f, -cosf(yaw) };
}

// With movement, shown in the tree, and not hidden nor put to sleep by the program of the map at the current frame (e.g.
// SINF, HOSI, SEZ1, SEZ2 and PNXM, hidden at the frame 1 of the cutscene of seqdata0.bin of scene/02/toki), nor made
// invisible by it (CharacterOpacity 0)
bool AUTHView_IsCharacterShown(uint32_t character) {
    const AUTH_Character* c = &g_auth.player.sequence.characters[character];
    bool shown = g_auth.player.characterModels[character].displayed;
    SCNCutscene_ShownAt(&g_auth.player.program, c->idValue, CutscenePlayer_Frame(&g_auth.player), &shown);
    return HasMovement(c) && g_options.charactersShown && g_auth.shownCharacters[character] && shown &&
        ProgramFade(c->idValue) < 1.0f;
}

// Aspect ratio of the screen of the camera of the cutscene in a view
static float ScreenAspect(Rectangle area) {
    switch (g_options.screen) {
    case AUTHVIEW_SCREEN_WIDE: return 16.0f / 9.0f;
    case AUTHVIEW_SCREEN_FILL: return area.height > 0.0f ? area.width / area.height : SCENE3D_GAME_ASPECT;
    default: return SCENE3D_GAME_ASPECT;
    }
}

static void DrawCameraGizmo(float aspect) {
    Camera3D camera = CutsceneCamera();
    Scene3D_DrawCameraGizmo(camera, fmaxf(g_auth.radius * 0.15f, 0.5f), aspect, true, g_cameraColor);
    DrawLine3D(camera.position, camera.target, Fade(g_cameraColor, 0.3f));
    DrawSphere(camera.target, 0.05f, g_cameraColor);
}

static void DrawGround(void) {
    int half = (int)ceilf(g_auth.radius) + 2;
    float x0 = floorf(g_auth.center.x), z0 = floorf(g_auth.center.z);
    Color color = { 70, 70, 75, 255 };
    for (int i = -half; i <= half; i++) {
        DrawLine3D((Vector3) { x0 + i, 0.0f, z0 - half }, (Vector3) { x0 + i, 0.0f, z0 + half }, color);
        DrawLine3D((Vector3) { x0 - half, 0.0f, z0 + i }, (Vector3) { x0 + half, 0.0f, z0 + i }, color);
    }
}

// Copies of instances moved by the transform of the mirror, added to *reflected
static void Reflect(const MT5Render_Instance* instances, uint32_t count, Matrix mirror, MT5Render_Instance** reflected,
    uint32_t* reflectedCount) {
    for (uint32_t i = 0; i < count; i++) {
        MT5Render_Instance copy = instances[i];
        copy.transform = MatrixMultiply(copy.transform, mirror);
        copy.center = Vector3Transform(copy.center, mirror);
        if (!GROWARRAY_PUSH(*reflected, *reflectedCount, 16, copy))
            return;
    }
}

// With their model, or as cylinders with a line to the direction they face if it wasn't found; then the characters placed
// or attached by the program, from the first call that places or attaches them. With the mirror of the map (Mirror), those
// without the NOTMIRRORED flag drawn again reflected in it, as the game draws each character a second time with the
// transform of the mirror after its own (code at 0x0C11D9DA)
static void DrawCharacters(Camera3D camera, const SCNMap_State* mapState) {
    uint32_t count = 0;
    Matrix mirror;
    bool reflects = MapScene_MirrorTransform(mapState, &mirror);
    MT5Render_Instance* reflected = NULL;
    uint32_t reflectedCount = 0;
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        uint32_t first = count;
        int model = g_auth.player.characterModels[i].model;
        if (!AUTHView_IsCharacterShown(i) || model < 0)
            continue;
        CutscenePose_PoseCharacter(&g_auth.player, i);
        Matrix transform = CutscenePose_CharacterTransform(&g_auth.player, i);
        MT5Render_Model* instanced = &g_auth.player.models[model].model;
        Vector3 center = Vector3Transform(instanced->mesh.center, transform);
        float fade = ProgramFade(g_auth.player.sequence.characters[i].idValue);
        const MT5Render_Lighting* lighting = CharacterLighting(g_auth.player.characterModels[i].human);
        g_auth.player.instances[count++] = (MT5Render_Instance) { instanced, transform, center, 0, fade, lighting };
        MT5Render_Model* face = CutsceneFaces_Pose(&g_auth.player, i, CutscenePose_BodyWorld(&g_auth.player, i), transform);
        if (face != NULL)
            g_auth.player.instances[count++] = (MT5Render_Instance) { face, transform, center, 0, fade, lighting };
        MT5Render_Model* hands[CUTSCENEPLAYER_HAND_SIDES];
        uint32_t handCount = CutsceneHands_Pose(&g_auth.player, i, CutscenePose_BodyWorld(&g_auth.player, i), hands);
        for (uint32_t h = 0; h < handCount; h++)
            g_auth.player.instances[count++] = (MT5Render_Instance) { hands[h], transform, center, 0, fade, lighting };
        if (reflects && g_auth.player.characterModels[i].mirrored)
            Reflect(g_auth.player.instances + first, count - first, mirror, &reflected, &reflectedCount);
    }
    for (uint32_t i = 0; i < g_auth.player.placedCount && g_options.charactersShown; i++) {
        const CutscenePlayer_Placed* placed = &g_auth.player.placed[i];
        bool shown = placed->displayed;
        Matrix transform;
        SCNCutscene_ShownAt(&g_auth.player.program, placed->idValue, CutscenePlayer_Frame(&g_auth.player), &shown);
        // One that the program only shows is drawn with the map, unless its script places it out of the map
        if (placed->shownOnly && MapScene_HasCharacter(MAPINFOView_Scene(), placed->id))
            continue;
        if (placed->model < 0 || !shown ||
            !CutscenePose_ProgramTransform(&g_auth.player, placed, &transform))
            continue;
        float fade = ProgramFade(placed->idValue);
        if (fade >= 1.0f)
            continue;
        // Along the path that the program gives it, at the height where it places it (e.g. the carps of scene/01/op00)
        if (!placed->human)
            MapScene_WalkTransform(placed->idValue, transform.m13, g_auth.player.time * AUTH_FRAME_RATE, &transform);
        CutscenePose_PosePlaced(&g_auth.player, placed);
        MT5Render_Model* instanced = &g_auth.player.models[placed->model].model;
        g_auth.player.instances[count++] = (MT5Render_Instance) { instanced, transform, Vector3Transform(instanced->mesh.center, transform), 0,
            fade, CharacterLighting(placed->human) };
        if (reflects && placed->mirrored)
            Reflect(g_auth.player.instances + count - 1, 1, mirror, &reflected, &reflectedCount);
    }
    // Fogged as the map: the game draws every model with the fog of its polygons (the fog table of the frame)
    MT5Render_SetFog(&g_auth.player.render, ShowsMap() ? MapScene_Fog(MAPINFOView_Scene()) : NULL);
    MT5Render_DrawInstances(&g_auth.player.render, g_auth.player.instances, count, camera);
    if (reflectedCount > 0)
        MT5Render_DrawReflected(&g_auth.player.render, reflected, reflectedCount, camera);
    free(reflected);

    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        const AUTH_Character* character = &g_auth.player.sequence.characters[i];
        if (!AUTHView_IsCharacterShown(i) || g_auth.player.characterModels[i].model >= 0)
            continue;
        Color color = CharacterColor((int)i);
        Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time);
        DrawCylinder(position, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_HEIGHT, 12, Fade(color, 0.6f));
        DrawCylinderWires(position, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_HEIGHT, 12, color);
        Vector3 eyes = Vector3Add(position, (Vector3) { 0.0f, SCENE3D_CHARACTER_HEIGHT * 0.9f, 0.0f });
        Vector3 front = Vector3Add(eyes, Vector3Scale(CharacterForward(character), 0.6f));
        DrawLine3D(eyes, front, color);
        DrawSphere(front, 0.06f, color);
    }
}

// Is the character speaking, or making a sound, at the current frame: text of the last voice or sound
static const char* CharacterSound(uint32_t idValue) {
    const char* text = NULL;
    float time = g_auth.player.time;
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount; i++) {
        const AUTH_Command* command = &g_auth.player.sequence.commands[i];
        float start = command->frame / AUTH_FRAME_RATE;
        if (start > time)
            break;
        if (Arg(command, 0) != idValue || time > start + CommandLength(command))
            continue;
        if (command->opcode == AUTH_COMMAND_VOICE)
            text = TextFormat("\"%s\"", SoundName(Arg(command, 1)));
        else if (command->opcode == AUTH_COMMAND_SOUND)
            text = SoundName(Arg(command, 2));
    }
    return text;
}

// Motion of the character at the current frame, NULL if none
static const AUTH_Command* CharacterMotion(uint32_t idValue) {
    const AUTH_Command* motion = NULL;
    uint32_t frame = CutscenePlayer_Frame(&g_auth.player);
    for (uint32_t i = 0; i < g_auth.player.sequence.commandCount; i++) {
        const AUTH_Command* command = &g_auth.player.sequence.commands[i];
        if (command->frame > frame)
            break;
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 0) == idValue &&
            frame - command->frame <= Arg(command, 3) - Arg(command, 2))
            motion = command;
    }
    return motion;
}

// Name, sound and motion of the characters, over the 3D view
static void DrawCharacterLabels(Camera3D camera, Rectangle area, Font font, float fontSize) {
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        const AUTH_Character* character = &g_auth.player.sequence.characters[i];
        if (!AUTHView_IsCharacterShown(i))
            continue;
        Vector3 head = Vector3Add(CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time), (Vector3) { 0.0f, CutscenePose_CharacterHeight(&g_auth.player, i) + 0.15f, 0.0f });
        Vector2 point;
        if (!Scene3D_ScreenPoint(camera, area, head, &point))
            continue;

        const char* lines[3] = { GameDB_CharacterDisplay(character->id), CharacterSound(character->idValue), NULL };
        const AUTH_Command* motion = CharacterMotion(character->idValue);
        if (motion != NULL) {
            const char* name = MotionName(Arg(motion, 1));
            lines[2] = name != NULL ? name : TextFormat("motion 0x%X", Arg(motion, 1));
        }
        // Stacked upwards, from a line over the head
        Vector2 bottom = { point.x, point.y - fontSize * 0.2f };
        for (int l = 0; l < 3; l++) {
            if (lines[l] == NULL)
                continue;
            Scene3D_DrawLabel(bottom, lines[l], font, fontSize, l == 0 ? CharacterColor((int)i) : l == 1 ? g_voiceColor : LIGHTGRAY);
            bottom.y -= fontSize * 1.2f;
        }
    }
}

static void DrawScene(Rectangle area, Font font, float fontSize) {
    DrawRectangleRec(area, (Color) { 45, 45, 48, 255 });
    CutsceneModels_Update(&g_auth.player);
    Camera3D camera;
    Rectangle view = area;
    bool map = ShowsMap();
    // The sky of the map behind it, as the game draws it in the cutscenes (e.g. the night sky of the vision of the
    // cutscene of seqdata0.bin of scene/02/toki, where the program fades the room out)
    // The sky, the colors of the background and the fog as the program of the map leaves them at the current frame
    SCNMap_State mapState;
    bool hasState = map && AUTHView_MapState(&mapState);
    MAPINFO_Fog fog = { 0 };
    g_mapChanges.fog = NULL;
    if (hasState && mapState.fogEnabled == SCNMAP_SET && (!mapState.fogOn || mapState.fog == SCNMAP_SET)) {
        fog = (MAPINFO_Fog) { mapState.fogOn != 0, mapState.fogValues[0], mapState.fogValues[1], mapState.fogValues[2],
            mapState.fogColor };
        g_mapChanges.fog = &fog;
    }
    if (g_options.cutsceneCamera) {
        camera = CutsceneCamera();
        view = Scene3D_Letterbox(area, ScreenAspect(area));
        if (hasState)
            MapScene_DrawSkyState(MAPINFOView_Scene(), camera, view, &mapState, CutscenePlayer_Frame(&g_auth.player));
        else if (map)
            MapScene_DrawSky(MAPINFOView_Scene(), camera, view);
        FreeCamera_BeginCamera3D(camera, view, AUTHVIEW_NEAR, AUTHVIEW_FAR);
    }
    else if (map) {
        // The planes of the free camera are those of the cutscene, which can be much smaller than the map
        camera = FreeCamera_Camera3D(&g_auth.camera);
        if (hasState)
            MapScene_DrawSkyState(MAPINFOView_Scene(), camera, view, &mapState, CutscenePlayer_Frame(&g_auth.player));
        else
            MapScene_DrawSky(MAPINFOView_Scene(), camera, view);
        FreeCamera_BeginCamera3D(camera, view, AUTHVIEW_NEAR, AUTHVIEW_FAR);
    }
    else
        camera = FreeCamera_Begin3D(&g_auth.camera, view);

    g_mapChanges.lighting = CutsceneLighting();
    g_mapChanges.frame = g_auth.player.time * AUTH_FRAME_RATE;
    if (map) {
        // The water as the program leaves it (e.g. the sea of the harbor of scene/03/mend, created on the way to the fight
        // with Chai, after the first frame of the map), under the ship that leaves in the ending
        if (hasState)
            CutscenePlayer_PlaceWaters(&g_auth.player, &mapState);
        g_mapChanges.waters = hasState ? mapState.waters : NULL;
        g_mapChanges.waterAfter = true;
        MapScene_DrawMap(MAPINFOView_Scene(), camera, &g_mapChanges);
        // The rain and the snow move with the time of the cutscene (not while it is paused), 60 frames of the game per second
        static float lastTime = -1.0f;
        float frames = lastTime < 0.0f ? 0.0f : (g_auth.player.time + g_auth.after - lastTime) * AUTH_FRAME_RATE;
        lastTime = g_auth.player.time + g_auth.after;
        MapScene_DrawWeather(MAPINFOView_Scene(), camera, view, hasState ? &mapState : NULL, CutscenePlayer_Frame(&g_auth.player), frames < 0.0f || frames > 10.0f ? 0.0f : frames);
    }
    else
        DrawGround();
    if (!g_options.cutsceneCamera) {
        DrawPath(&g_auth.player.sequence.camera[AUTH_CAMERA_X], Fade(g_cameraColor, 0.5f));
        for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
            if (AUTHView_IsCharacterShown(i))
                DrawPath(&g_auth.player.sequence.characters[i].curves[AUTH_CHARACTER_X], Fade(CharacterColor((int)i), 0.5f));
        }
        DrawCameraGizmo(ScreenAspect(area));
    }
    DrawCharacters(camera, hasState ? &mapState : NULL);
    // The water of the map over the characters under it, before the particles over it
    if (map) {
        MapScene_DrawWater(MAPINFOView_Scene(), &g_mapChanges);
        g_mapChanges.waters = NULL;
    }
    // The particles of the program (e.g. the splash of Chai falling into the sea of scene/03/mend), over the characters
    const SCNMap_State* particleState = NULL;
    const Particles* particles = map ? CutscenePlayer_Particles(&g_auth.player, &particleState) : NULL;
    if (particles != NULL)
        ParticlesRender_Draw(particles, particleState, camera);
    FreeCamera_End3D();
    // The poem that the program of the ending moves over the screen, and the color it puts over it (Fade), seen with
    // the camera of the cutscene
    if (g_options.cutsceneCamera)
        CutscenePoem_Draw(&g_auth.player, ProgramFrame(), view);
    uint8_t color[4];
    if (g_options.cutsceneCamera && SCNCutscene_ScreenAt(&g_auth.player.program, ProgramFrame(), color))
        DrawRectangleRec(view, (Color) { color[1], color[2], color[3], color[0] });
    if (g_options.labels) {
        // Clipped to the rendered view, inside the letterbox of the cutscene camera
        BeginScissorMode((int)view.x, (int)view.y, (int)view.width, (int)view.height);
        DrawCharacterLabels(camera, view, font, fontSize);
        EndScissorMode();
    }
    if (g_options.subtitles) {
        // Over the panel at the bottom of the window, if it reaches them
        float covered = view.y + view.height - (area.y + area.height - Views_BottomInset());
        Rectangle shown = view;
        shown.y -= fmaxf(covered, 0.0f);
        float left = area.x + Views_LeftInset(), right = area.x + area.width - Views_RightInset();
        CutsceneSubtitles_Draw(&g_auth.player, g_auth.player.time + g_auth.after, shown, left, right);
    }
}

static const char* const g_laneNames[4] = { "Motions", "Voices", "Sounds", "Other" };

static void DrawBlock(Rectangle block, Color color) {
    ShellUi_Box(block, color, 1.0f);
}

// Lanes of the timeline: motions, voices, sounds, other commands; the cuts of the camera over them
static void DrawTimeline(Rectangle area) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    float duration = Duration();
    ShellUi_Box(area, Fade(BLACK, 0.3f), 4.0f);
    if (duration <= 0.0f)
        return;
    float scale = area.width / duration;
    float laneHeight = area.height / 4.0f;
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        float start = command->frame / AUTH_FRAME_RATE;
        float x = area.x + start * scale;
        Color color = CharacterColor(AUTH_FindCharacter(sequence, Arg(command, 0)));
        switch (command->opcode) {
        case AUTH_COMMAND_MOTION: {
            float length = (Arg(command, 3) - Arg(command, 2)) / AUTH_FRAME_RATE;
            float width = fmaxf(fminf(length, duration - start) * scale, 2.0f);
            DrawBlock((Rectangle) { x, area.y + 2.0f, width, laneHeight - 4.0f }, Fade(color, 0.35f));
            DrawBlock((Rectangle) { x, area.y + 2.0f, 2.0f, laneHeight - 4.0f }, color);
            break;
        }
        case AUTH_COMMAND_VOICE: {
            float width = fmaxf(CommandLength(command) * scale, 2.0f);
            DrawBlock((Rectangle) { x, area.y + laneHeight + 2.0f, width, laneHeight - 4.0f }, Fade(g_voiceColor, 0.6f));
            DrawBlock((Rectangle) { x, area.y + laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, color);
            break;
        }
        case AUTH_COMMAND_SOUND:
            DrawBlock((Rectangle) { x, area.y + 2.0f * laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, g_soundColor);
            break;
        default:
            DrawBlock((Rectangle) { x, area.y + 3.0f * laneHeight + 2.0f, 2.0f, laneHeight - 4.0f }, g_otherColor);
            break;
        }
    }
    // The calls of the program, in the lane of the other commands
    for (uint32_t i = 0; i < g_auth.programItemCount; i++) {
        const AUTHView_ProgramItem* item = &g_auth.programItems[i];
        float x = area.x + item->firstFrame / AUTH_FRAME_RATE * scale;
        float width = fmaxf((item->lastFrame - item->firstFrame) / AUTH_FRAME_RATE * scale, 2.0f);
        bool sound = item->kind == PROGRAM_SOUND || item->kind == PROGRAM_BANK;
        float y = area.y + 3.0f * laneHeight + (sound ? 2.0f : laneHeight * 0.5f);
        if (item->kind == PROGRAM_DISPLAY || item->kind == PROGRAM_ATTACH)
            width = 2.0f;
        DrawBlock((Rectangle) { x, y, width, laneHeight * 0.5f - 2.0f }, Fade(g_programColor, sound ? 1.0f : 0.6f));
    }
    const AUTH_Curve* camera = &sequence->camera[AUTH_CAMERA_X];
    for (uint32_t k = 0; k + 1 < camera->count; k++) {
        if (camera->times[k] == camera->times[k + 1]) {
            float x = area.x + camera->times[k] * scale;
            DrawBlock((Rectangle) { x, area.y, 1.0f, area.height }, Fade(g_cameraColor, 0.25f));
        }
    }
    float x = area.x + g_auth.player.time * scale;
    DrawBlock((Rectangle) { x - 1.0f, area.y, 2.0f, area.height }, RED);
}

// With the names of the lanes at the left
Rectangle AUTHView_DrawTimeline(Rectangle area) {
    const float names = 62.0f;
    Rectangle lanes = { area.x + names, area.y, area.width - names, area.height };
    float height = area.height / 4.0f;
    for (int i = 0; i < 4; i++)
        ShellUi_Text((Rectangle) { area.x, area.y + i * height, names, height }, area.x, names, g_laneNames[i], GRAY, false, false);
    DrawTimeline(lanes);
    return lanes;
}

static Group CommandGroup(const AUTH_Command* command) {
    switch (command->opcode) {
    case AUTH_COMMAND_MOTION:
        return GROUP_MOTIONS;
    case AUTH_COMMAND_VOICE:
        return GROUP_VOICES;
    case AUTH_COMMAND_SOUND:
        return GROUP_SOUNDS;
    default:
        return GROUP_OTHER;
    }
}

// The characters, whose eye shows or hides them in the scene; a click on one selects it and looks at it with the free
// camera, or unselects it. Then the commands by lane of the timeline, with the one of the current frame selected while
// no character is; a click on one goes to its frame. The current command is followed while playing or seeking, without
// expanding its group
static void DrawTree(Rectangle bounds) {
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    Tree* tree = &g_auth.tree;
    int current = CurrentCommand();
    if (current != g_auth.current && (g_auth.playing || g_auth.seeking))
        Tree_Reveal(tree, false);
    g_auth.current = current;

    int clickedCharacter = -1, clickedCommand = -1;
    Tree_Begin(tree, bounds);
    Tree_BeginGroup(tree, g_groupNames[GROUP_CHARACTERS], &g_options.expanded[GROUP_CHARACTERS], &g_options.charactersShown);
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        bool moves = HasMovement(&sequence->characters[i]);
        int flags = ((int)i == g_auth.selectedCharacter ? TREE_SELECTED : 0) | (moves ? 0 : TREE_DIMMED);
        if (Tree_Item(tree, g_auth.characterLabels[i], flags, moves ? &g_auth.shownCharacters[i] : NULL))
            clickedCharacter = (int)i;
    }
    Tree_EndGroup(tree);
    for (int g = GROUP_MOTIONS; g < GROUP_PROGRAM; g++) {
        Tree_BeginGroup(tree, g_groupNames[g], &g_options.expanded[g], NULL);
        for (uint32_t i = 0; i < sequence->commandCount; i++) {
            if ((int)CommandGroup(&sequence->commands[i]) == g &&
                Tree_Item(tree, g_auth.labels[i], (int)i == current && g_auth.selectedCharacter < 0 ? TREE_SELECTED : 0, NULL))
                clickedCommand = (int)i;
        }
        Tree_EndGroup(tree);
    }
    int clickedProgram = -1;
    if (g_auth.programItemCount > 0) {
        Tree_BeginGroup(tree, g_groupNames[GROUP_PROGRAM], &g_options.expanded[GROUP_PROGRAM], NULL);
        for (uint32_t i = 0; i < g_auth.programItemCount; i++) {
            if (Tree_Item(tree, g_auth.programLabels[i], (int)i == g_auth.selectedProgram ? TREE_SELECTED : 0, NULL))
                clickedProgram = (int)i;
        }
        Tree_EndGroup(tree);
    }
    Tree_End(tree);

    if (clickedCommand >= 0) {
        SeekFrame(sequence->commands[clickedCommand].frame);
        g_auth.selectedCharacter = -1;
        g_auth.selectedProgram = -1;
    }
    if (clickedProgram >= 0) {
        SeekFrame(g_auth.programItems[clickedProgram].firstFrame);
        g_auth.selectedCharacter = -1;
        g_auth.selectedProgram = clickedProgram == g_auth.selectedProgram ? -1 : clickedProgram;
    }
    if (clickedCharacter >= 0 && clickedCharacter == g_auth.selectedCharacter)
        g_auth.selectedCharacter = -1;
    else if (clickedCharacter >= 0) {
        g_auth.selectedCharacter = clickedCharacter;
        g_auth.selectedProgram = -1;
        const AUTH_Character* character = &sequence->characters[clickedCharacter];
        if (!HasMovement(character))
            return;
        g_options.cutsceneCamera = false;
        g_auth.camera.target = Vector3Add(CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time),
            (Vector3) { 0.0f, CutscenePose_CharacterHeight(&g_auth.player, (uint32_t)clickedCharacter) * 0.5f, 0.0f });
        g_auth.camera.distance = 6.0f;
    }
}

static const char* g_characterCurves[AUTH_CHARACTER_CURVES] = { "X", "Y", "Z", "Rotation X", "Rotation Y", "Rotation Z", "Unknown 6",
    "Unknown 7", "Unknown 8" };

// Its values at the current time, what it does, and the keys of its curves
static void CharacterProperties(Properties* properties, uint32_t index) {
    const AUTH_Character* character = &g_auth.player.sequence.characters[index];
    const CutscenePlayer_CharacterModel* characterModel = &g_auth.player.characterModels[index];
    Properties_Text(properties, "ID", character->id);
    Properties_Hex(properties, "ID value", character->idValue);
    Views_CharacterProperties(properties, character->id);
    if (HasMovement(character)) {
        Properties_Text(properties, "Model", characterModel->model >= 0 ? GetFileName(g_auth.player.models[characterModel->model].path) :
            characterModel->source != NULL ? "invalid model file" : "not found");
        if (characterModel->source != NULL)
            Properties_Text(properties, "Found in", characterModel->source);
        Properties_Bool(properties, "Human", characterModel->human);
        const CutscenePlayer_Face* face = &g_auth.player.faces[index];
        Properties_Text(properties, "Face", face->loaded ? (face->set != NULL ? face->name :
            TextFormat("%s (no FTBL file: not animated)", face->name)) : face->jawCount > 0 ? "none: jaws of the body" : "none");
    }
    if (HasMovement(character)) {
        Properties_Section(properties, "Now");
        Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time);
        Vector3 rotation = CurvePoint(&character->curves[AUTH_CHARACTER_ROTATION_X], g_auth.player.time);
        Properties_Vector(properties, "Position", (const float[]) { position.x, position.y, position.z }, 3);
        Properties_Vector(properties, "Rotation", (const float[]) { rotation.x, rotation.y, rotation.z }, 3);
        const AUTH_Command* motion = CharacterMotion(character->idValue);
        const char* name = motion != NULL ? MotionName(Arg(motion, 1)) : NULL;
        Properties_Text(properties, "Motion", motion == NULL ? "none" : name != NULL ? name : TextFormat("0x%X", Arg(motion, 1)));
        if (characterModel->model >= 0) {
            const CutscenePlayer_Model* model = &g_auth.player.models[characterModel->model];
            Properties_Text(properties, "Pose", model->posed ? "of the motion" : model->programPosed ? "nodes moved by the program" :
                !model->body ? "of the file: not a body" : "of the file: no motion found");
        }
        const char* sound = CharacterSound(character->idValue);
        Properties_Text(properties, "Sound", sound != NULL ? sound : "none");
        if (g_auth.player.faces[index].set != NULL) {
            Properties_Int(properties, "Expression", g_auth.player.faces[index].expression);
            Properties_Int(properties, "Mouth", g_auth.player.faces[index].mouth);
            Properties_Text(properties, "Eyelids", TextFormat("%.0f %% closed", g_auth.player.faces[index].eyelids * 100.0f));
            Properties_Bool(properties, "Frozen", g_auth.player.faces[index].frozen);
            const Vector2* eyes = g_auth.player.faces[index].eyes;
            Properties_Text(properties, "Eyes", TextFormat("%.1f, %.1f / %.1f, %.1f", eyes[0].x, eyes[0].y, eyes[1].x, eyes[1].y));
        }
        if (g_auth.player.faces[index].jawCount > 0)
            Properties_Text(properties, "Jaw", TextFormat("%.0f %% open", g_auth.player.faces[index].jawOpen * 100.0f));
        if (g_auth.player.hands != NULL && g_auth.player.hands[index].loaded) {
            const char* names[CUTSCENEPLAYER_HAND_SIDES] = { "Left hand", "Right hand" };
            for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
                const CutscenePlayer_Hand* hand = &g_auth.player.hands[index].hands[side];
                Properties_Text(properties, names[side], !hand->shown ? "of the body" : hand->posed ? "detailed, posed" :
                    hand->motion == NULL ? "detailed, open" : TextFormat("detailed, %s frame %.0f", hand->motion->name,
                    hand->motionFrame));
            }
        }
    }
    Properties_Section(properties, "Keys of the curves");
    for (int c = 0; c < AUTH_CHARACTER_CURVES; c++)
        Properties_Int(properties, g_characterCurves[c], character->curves[c].count);
}

// Its frame, its text and its arguments, as integers and as floats
static void CommandProperties(Properties* properties, uint32_t index) {
    const AUTH_Command* command = &g_auth.player.sequence.commands[index];
    Properties_Int(properties, "Frame", command->frame);
    Properties_Text(properties, "Time", Text_FormatTime(command->frame / AUTH_FRAME_RATE));
    Properties_Int(properties, "Opcode", command->opcode);
    Properties_Text(properties, "Command", CommandText(command));
    if (command->opcode == AUTH_COMMAND_VOICE || command->opcode == AUTH_COMMAND_SOUND)
        Properties_Text(properties, "Audio", CutsceneSounds_HasSound(index) ? "found" : "not found");
    Properties_Section(properties, TextFormat("%u arguments", command->argCount));
    for (uint32_t i = 0; i < command->argCount; i++)
        Properties_Text(properties, TextFormat("%u", i), TextFormat("0x%08X  %d  %g", command->args[i], (int32_t)command->args[i],
            AUTH_ArgFloat(command, i)));
}

// Of the selected character or item of the program, or of the command of the current frame
static void DrawProperties(Rectangle bounds) {
    Properties* properties = &g_auth.properties;
    const AUTH_Sequence* sequence = &g_auth.player.sequence;
    int current = CurrentCommand();
    if (g_auth.selectedCharacter >= 0) {
        const AUTH_Character* character = &sequence->characters[g_auth.selectedCharacter];
        Properties_Begin(properties, bounds, TextFormat("Character %s", GameDB_CharacterDisplay(character->id)));
        CharacterProperties(properties, (uint32_t)g_auth.selectedCharacter);
    }
    else if (g_auth.selectedProgram >= 0) {
        Properties_Begin(properties, bounds, "Program of the map");
        AUTHProgram_Properties(properties, (uint32_t)g_auth.selectedProgram);
    }
    else if (current >= 0) {
        Properties_Begin(properties, bounds, TextFormat("Command %d", current));
        CommandProperties(properties, (uint32_t)current);
    }
    else {
        Properties_Begin(properties, bounds, NULL);
        Properties_Note(properties, "No command before the current frame");
    }
    Properties_End(properties);
}

static void DrawList(Rectangle area) {
    Rectangle list, properties;
    Properties_Split(area, &list, &properties);
    if (!g_auth.open || list.height <= 0.0f || list.width <= 0.0f)
        return;
    DrawTree(list);
    DrawProperties(properties);
}

void AUTHView_Draw(Rectangle area) {
    if (g_openNext && g_auth.open && (g_next.thread == NULL || Atomic_Load(&g_next.done) != 0)) {
        g_openNext = false;
        OpenNext(true);
    }
    if (g_auth.open && g_options.chain)
        PrepareNextCutscene();
    if (!g_auth.open || area.width <= 0.0f || area.height <= 0.0f)
        return;

    UpdateInput(area);
    DrawScene(area, Style_Font(), STYLE_FONT_SIZE);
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
    if (g_options.cutsceneCamera)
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
    .list = DrawList,
    .playback = Playback,
    .seek = SeekBar,
    .timeline = AUTHView_DrawTimeline,
    .toolbar = AUTHView_Toolbar,
    .settings = Settings,
    .status = AUTHView_Status,
    .look = AUTHView_Look,
    .keepsOpen = KeepsOpen,
};
