#ifndef __AUTHVIEWINTERNAL_H__
#define __AUTHVIEWINTERNAL_H__

// The state of the view of the cutscenes, shared by its files: authView.c (opening, drawing, tree, timeline and
// properties) and authProgram.c (the items of the program in the tree). The cutscene is played by cutscene/

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include "cutscene/cutscenePlayer.h"
#include "ui/freeCamera.h"
#include "ui/properties.h"
#include "ui/tree.h"

#define AUTHVIEW_LABEL_SIZE     128


// What the program of the map does while the cutscene plays (scnCutscene.h), in the tree: the calls that move a node of
// a character, place a character, show, hide, wake or put to sleep one, or attach or detach one, grouped while they follow each other frame
// after frame, the sound commands and the sound banks loaded, and the calls that fade a character or a MAP model (grouped
// as the nodes) or show or hide a MAP model, those that change the lights (grouped as the nodes) and those that shake
// the camera. Those before the cutscene are at its frame 0
typedef enum {
    PROGRAM_NODE,
    PROGRAM_PLACE,
    PROGRAM_DISPLAY,
    PROGRAM_ATTACH,
    PROGRAM_SOUND,
    PROGRAM_BANK,
    PROGRAM_FADE,
    PROGRAM_LIGHT,
    PROGRAM_SHAKE,
    PROGRAM_SCALE,
    PROGRAM_CLOTH,
    PROGRAM_CLOTH_FLAGS,
    PROGRAM_CLOTH_RESET,
    PROGRAM_SCREEN,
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

// The open cutscene (authView.c)
extern AUTHView_State g_auth;

// authView.c: with movement, shown in the tree, and not hidden by the program of the map at the current frame
bool AUTHView_IsCharacterShown(uint32_t character);
// The state of the map at the current frame (scnMap.h), as the run of the program follows it. Returns false if not
bool AUTHView_MapState(SCNMap_State* state);

// authProgram.c: what the program of the map does with the cutscene (run by the player), its items in the tree. Returns
// false on memory error
bool AUTHProgram_CreateItems(void);
void AUTHProgram_Properties(Properties* properties, uint32_t index);

#endif
