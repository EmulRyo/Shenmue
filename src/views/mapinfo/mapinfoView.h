#ifndef __MAPINFOVIEW_H__
#define __MAPINFOVIEW_H__

#include <stdbool.h>
#include <raylib.h>
#include "formats/map/mapinfo.h"
#include "render/mt5Render.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnMap.h"
#include "game/mapScene.h"
#include "views/views.h"

// 3D view of a mapinfo.bin: the models of the map (MAP*.mt5 files of the folder of the file and of its subfolders,
// where the PKF files of the map are extracted) and of the doors of the door table of the scene program, with the
// collisions and areas, the lights, the cameras and the characters of the file over them, and a list with the cameras,
// lights, characters, doors, cutscenes and other information. A camera of the list shows the map from it, and a cutscene
// of the SCEX chunk is played by the view of the cutscenes (authView.h), shown over this one until it is closed

// Loads a mapinfo.bin and the models of its map, replacing the current one, with the same layers and fly mode. Returns
// false if the file can't be loaded
bool MAPINFOView_Open(const char* filepath);
void MAPINFOView_Close(void);
bool MAPINFOView_IsOpen(void);
// Moves the free camera to a camera of the map (an index of its cameras). Returns false if there is none
bool MAPINFOView_LookFromCamera(uint32_t index);
// Shows the open map at a date and its hour (NULL for the date of the first map, as at the start), or without date if
// not atDate, and waits for the emulation of its program. Returns false if no map is open
bool MAPINFOView_SetDate(const WEATHER_Date* date, bool atDate);
// Shows the open map at the hour (minutes since midnight) at which the game plays a cutscene, until it is called with -1
// (no cutscene, or one whose hour isn't known): then the hour of before comes back, unless it was changed meanwhile
void MAPINFOView_SetCutsceneHour(int minutes);
// The date at which it would show the map. Returns false if it is the current one
bool MAPINFOView_CutsceneDate(int minutes, WEATHER_Date* date);
// Shows or hides a layer of the tree by its name (e.g. "Characters"). Returns false if there is none
bool MAPINFOView_ShowLayer(const char* name, bool shown);
// Handles the input (click on the list: select a camera, light, character or door, V: free/map camera, mouse on the scene:
// rotate, pan and zoom the free camera, R: reset it, toggles: layers) and draws the view inside area
void MAPINFOView_Draw(Rectangle area);
// Fills the texts of the status bar
void MAPINFOView_Status(ViewStatus* status);
// Orbits the free camera around target from position, instead of the camera of the map
void MAPINFOView_Look(Vector3 position, Vector3 target);
// The cutscenes of the open map, as the tree lists them: those of the SCEX chunk, then those that the program loads.
// 0 if no map is open
uint32_t MAPINFOView_CutsceneCount(void);
// The text of a cutscene of the list ("scex" or "loaded", then its label in the tree), NULL if out of range
const char* MAPINFOView_CutsceneText(uint32_t index);
// The references of the calls of the program of the open map (scnData.h), in their order. 0 if no map is open
uint32_t MAPINFOView_ProgramCount(void);
// The text of a reference: its kind, the ID of the function of the game, the calling function and the address of the
// call, then its number, value, name and folder when it
// has them. NULL if out of range
const char* MAPINFOView_ProgramText(uint32_t index);
// Plays a cutscene in the view of the cutscenes, as the play button: name is the number of a cutscene of the SCEX chunk,
// or the name of one that the program loads (in folder if not NULL nor empty, the first found otherwise). Returns false
// if there is no such cutscene or it can't be loaded
bool MAPINFOView_PlayCutscene(const char* name, const char* folder);
// The same with its index in the list
bool MAPINFOView_PlayCutsceneAt(uint32_t index);
// The index of the cutscene shown by the view of the cutscenes, -1 if none is of this map
int MAPINFOView_PlayingCutscene(void);
// Adds its actions to the toolbar (Enter: play the selected cutscene, P: show the scene program, see programView.h)
void MAPINFOView_Toolbar(void);
// Path of the open mapinfo.bin, NULL if the view isn't open
const char* MapScene_Path(MapScene* scene);
// The scene of the open map (game/mapScene.h), NULL if the view isn't open
MapScene* MAPINFOView_Scene(void);

// The view, for views.c
extern const View MAPINFOView_View;

#endif
