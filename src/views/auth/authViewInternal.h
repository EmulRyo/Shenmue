#ifndef __AUTHVIEWINTERNAL_H__
#define __AUTHVIEWINTERNAL_H__

// The state of the view of the cutscenes, shared by its files: authView.c (opening, time, input and toolbar), authNext.c
// (the next cutscene, prepared while this one plays), authDraw.c (the scene), authTimeline.c (the timeline, the tree and
// the properties) and authProgram.c (the items of the program in the tree). The cutscene is played by cutscene/

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include "cutscene/cutscenePlayer.h"
#include "cutscene/cutsceneSounds.h"
#include "ui/freeCamera.h"
#include "ui/properties.h"
#include "ui/tree.h"

#define AUTHVIEW_LABEL_SIZE     128

// Colors of the timeline and of the scene
#define AUTHVIEW_CAMERA_COLOR   ((Color) { 255, 255, 255, 255 })
#define AUTHVIEW_VOICE_COLOR    ((Color) { 240, 160, 60, 255 })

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

// What the program of the map does while the cutscene plays (scnCutscene.h), in the tree: the calls that move a node of
// a character, place a character, show, hide, wake or put to sleep one, or attach or detach one, grouped while they
// follow each other frame after frame, the sound commands and the sound banks loaded, and the calls that fade a
// character or a MAP model (grouped as the nodes) or show or hide a MAP model, those that change the lights (grouped as
// the nodes) and those that shake or zoom the camera. Those before the cutscene are at its frame 0
typedef enum {
    PROGRAM_NODE,
    PROGRAM_PLACE,
    PROGRAM_DISPLAY,
    PROGRAM_ATTACH,
    PROGRAM_PHONE,
    PROGRAM_SOUND,
    PROGRAM_BANK,
    PROGRAM_FADE,
    PROGRAM_LIGHT,
    PROGRAM_SHAKE,
    PROGRAM_ZOOM,
    PROGRAM_IMAGE_NUMBER,
    PROGRAM_SCALE,
    PROGRAM_CLOTH,
    PROGRAM_CLOTH_FLAGS,
    PROGRAM_CLOTH_RESET,
    PROGRAM_SCREEN,
    PROGRAM_BORDER,
    PROGRAM_LAMP,
    PROGRAM_BLUR,
    PROGRAM_GRIP,
    PROGRAM_SHADOW,
    PROGRAM_LOOK,
    PROGRAM_NECK,
    PROGRAM_MOTION_BLEND,
    PROGRAM_ARM_TWIST,
    PROGRAM_HAIR_SPEED,
    PROGRAM_HAIR_VALUE,
    PROGRAM_TEXT,
} ProgramKind;

typedef struct {
    uint8_t         kind;       // ProgramKind
    uint32_t        first;      // Index of the first call (of the nodes, the places or the sounds) and of the last one
    uint32_t        last;
    uint32_t        count;
    uint32_t        firstFrame;
    uint32_t        lastFrame;
} AUTHView_ProgramItem;

typedef struct {
    bool            open;
    char            (*labels)[AUTHVIEW_LABEL_SIZE]; // Of the commands
    char            (*characterLabels)[AUTHVIEW_LABEL_SIZE];
    bool*           shownCharacters; // Their eye in the tree
    Tree            tree;
    int             current;    // Command of the current frame in the tree, to follow it while playing
    int             selectedCharacter; // -1 if none: the properties are those of the current command
    Properties      properties;
    float           after;      // Seconds played after the end (time at the end), while the screen fades after it
    bool            playing;
    bool            seeking;    // Dragging on the timeline
    bool            jumped;     // The time was changed by a seek, not by playing
    int             heldFrames; // Frames drawn before the time advances, after a seek or the opening
    Vector3         center;     // Of the scene
    float           radius;
    FreeCamera     camera;     // Free camera
    uint32_t        programItemCount;
    AUTHView_ProgramItem* programItems;
    char            (*programLabels)[AUTHVIEW_LABEL_SIZE];
    int             selectedProgram; // Item of the program selected, -1 if none
    const SD_Reference* sequence; // See AUTHView_MapSequence
    CutscenePlayer  player;     // The cutscene played
} AUTHView_State;

// The open cutscene, and the options (authView.c)
extern AUTHView_State g_auth;
extern AUTHView_Options g_authOptions;

static inline float Duration(void) {
    return g_auth.player.sequence.duration / AUTH_FRAME_RATE;
}

// The frame of the program with the frames played after the end
static inline uint32_t ProgramFrame(void) {
    return SCNCutscene_ProgramFrame(CutscenePlayer_Frame(&g_auth.player) + (uint32_t)(g_auth.after * AUTH_FRAME_RATE + 0.001f));
}

// authView.c

// The state of the map at the current frame (scnMap.h), as the run of the program follows it. Returns false if not
bool AUTHView_MapState(SCNMap_State* state);
// Shows the cutscene of the player once prepared (CutscenePlayer_Prepare), with its sounds loaded apart, NULL to load them
bool AUTHView_Show(const char* package, const char* soundMapinfo, CutsceneSounds_Loaded* sounds, bool carry);
// The hour and the weather of the map with which the ambient sound of the cutscene is heard
SCNCutscene_Listener AUTHView_Listener(void);
// Closes the cutscene, but the sounds when they go on into the next one
void AUTHView_Clear(bool sounds);

// authNext.c

// The slot of the cutscene that the program of the map plays after this one, -1 if none or not known
int AUTHNext_Slot(void);
// Starts preparing it in a thread, if it isn't yet
void AUTHNext_Prepare(void);
// It isn't being prepared: opening it doesn't wait
bool AUTHNext_IsReady(void);
// Opens it, waiting for its preparation. carry: at the end of this one, whose music and sounds play on into it
void AUTHNext_Open(bool carry);
void AUTHNext_Cancel(void);

// authDraw.c

void AUTHDraw_Scene(Rectangle area, Font font, float fontSize);
// The camera of the cutscene at the current time
Camera3D AUTHDraw_Camera(void);
// With movement, shown in the tree, and not hidden by the program of the map at the current frame
bool AUTHDraw_IsCharacterShown(uint32_t character);

// authTimeline.c

// The texts of the commands and of the characters in the tree. Returns false on memory error
bool AUTHTimeline_CreateLabels(void);
Color AUTHTimeline_CharacterColor(int character);
// NULL if the motion isn't found
const char* AUTHTimeline_MotionName(uint32_t id);
// The last voice or sound and the motion of a character at the current frame, NULL if none
const char* AUTHTimeline_CharacterSound(uint32_t idValue);
const AUTH_Command* AUTHTimeline_CharacterMotion(uint32_t idValue);
// The tree and the properties
void AUTHTimeline_DrawList(Rectangle area);

// authProgram.c: what the program of the map does with the cutscene (run by the player), its items in the tree. Returns
// false on memory error
bool AUTHProgram_CreateItems(void);
void AUTHProgram_Properties(Properties* properties, uint32_t index);

#endif
