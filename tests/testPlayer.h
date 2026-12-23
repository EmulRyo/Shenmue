#ifndef __TEST_PLAYER_H__
#define __TEST_PLAYER_H__

#include "cutscene/cutscenePlayer.h"
#include "game/mapScene.h"
#include "scenario/scnData.h"
#include "test.h"

// The playing of the cutscenes (cutscene/cutscenePlayer.h) and the maps at a date (game/mapScene.h) as the views show
// them, without the views. Their models are loaded to the GPU: a hidden window gives the tests an OpenGL context.
// What the tests of the player share: the maps are given by their folder in the scene folder (e.g. "01/op00")

// Opens the hidden window and the muted audio device, once. Returns false, with a failed check, without OpenGL context
bool TestPlayer_OpenWindow(void);
// The start of a test of the player: the files of the game are there (told if not), and the window is open
bool TestPlayer_Start(const TestContext* context);

// The path of the mapinfo.bin of a map
void TestPlayer_MapPath(const TestContext* context, const char* map, char path[1024]);

// The date emulation of the map runs in a thread: waits for the display of the last request
void TestPlayer_WaitDate(void);

// What the program of a map loads
typedef struct {
    char        path[1024];     // Of the mapinfo.bin
    SD_Data     data;
} TestProgram;

// Reads the program of a map. Returns false, with a failed check, if it can't be read
bool TestPlayer_ReadProgram(const TestContext* context, const char* map, TestProgram* program);
void TestPlayer_FreeProgram(TestProgram* program);

// The functions that open a cutscene in a player, closed with CutscenePlayer_Close. scene: the map at its date, NULL for
// none. Those named Open have a failed check if they return false; those named Try don't

// A cutscene of the SCEX chunk of a map
bool TestPlayer_TryCutscene(const TestContext* context, const char* map, uint32_t cutscene, MapScene* scene,
    CutscenePlayer* player);
bool TestPlayer_OpenCutscene(const TestContext* context, const char* map, uint32_t cutscene, MapScene* scene,
    CutscenePlayer* player);
// A cutscene that the program of a map loads: its SD_SEQUENCE reference, or the name of its file and its folder (e.g.
// seqdata1.bin of D0W0), in any case
bool TestPlayer_TryReference(const TestProgram* program, const SD_Reference* reference, MapScene* scene, CutscenePlayer* player);
bool TestPlayer_OpenLoaded(const TestProgram* program, const char* name, const char* folder, MapScene* scene,
    CutscenePlayer* player);
// The same, reading the program of the map
bool TestPlayer_OpenSequence(const TestContext* context, const char* map, const char* name, const char* folder,
    MapScene* scene, CutscenePlayer* player);

// The character of the cutscene with an ID and a loaded model, -1 if none
int32_t TestPlayer_FindCharacter(const CutscenePlayer* player, const char* id);
// The character with an ID that the program places in the cutscene, NULL if none
const CutscenePlayer_Placed* TestPlayer_FindPlaced(const CutscenePlayer* player, const char* id);
// The model of a character, NULL if character is -1
CutscenePlayer_Model* TestPlayer_ModelOf(CutscenePlayer* player, int32_t character);

#endif
