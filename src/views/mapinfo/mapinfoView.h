#ifndef __MAPINFOVIEW_H__
#define __MAPINFOVIEW_H__

#include <stdbool.h>
#include <raylib.h>
#include "formats/map/mapinfo.h"
#include "render/mt5Render.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnMap.h"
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
// Plays a cutscene in the view of the cutscenes, as the play button: name is the number of a cutscene of the SCEX chunk,
// or the name of one that the program loads (in folder if not NULL nor empty, the first found otherwise). Returns false
// if there is no such cutscene or it can't be loaded
bool MAPINFOView_PlayCutscene(const char* name, const char* folder);
// Adds its actions to the toolbar (Enter: play the selected cutscene, P: show the scene program, see programView.h)
void MAPINFOView_Toolbar(void);
// Path of the open mapinfo.bin, NULL if the view isn't open
const char* MAPINFOView_Path(void);
// What another view changes of the map it draws (the program of the map during a cutscene). Each function can be NULL
typedef struct {
    // Fade of a character (MT5Render_Instance.fade): 0 drawn as the map draws it, 1 not drawn
    float   (*characterFade)(const char* id);
    // The MAP model of a slot (MapModelDisplay): changes shown, whether the map shows it at its date, and sets its fade
    void    (*mapModel)(int slot, bool* shown, float* fade);
    // The slot of a MAP model of a package of the map (the name of the package, e.g. "op99#026", and of the model without
    // extension, e.g. "OMADO"), as the packages loaded by the program give them: false if not known (the slot of the
    // view is kept, and its display at the date); slot -1 if the model isn't loaded (not drawn)
    bool    (*mapModelSlot)(const char* package, const char* model, int* slot);
    // The fog instead of the one of the map (present false: none), NULL to keep it
    const MAPINFO_Fog* fog;
    // The lights of the characters, instead of those of the group 0 of the map (the Lights toggle); NULL: from the camera
    const MT5Render_Lighting* lighting;
    // The frame of the game (1/30 s) at which the characters that follow a path and the water are drawn, instead of the
    // time of the view
    float   frame;
} MAPINFOView_Changes;

// Whether the characters are lit by the lights of the map (the Lights toggle), else from the camera (always for the
// exteriors)
bool MAPINFOView_LightsShown(void);
// Number of lights of the open map (of all its groups), 0 if the view isn't open
uint32_t MAPINFOView_LightCount(void);
// Whether a group of lights of the open map lights an exterior, which the game also lights by the hour and the weather
// (not known, so not lit by its lights)
bool MAPINFOView_IsOutdoorGroup(uint32_t group);
// The switched-on lights of a group of lights of the open map (its LGHT chunk of that number) as the view has them (they
// can be edited), into lights, with their IDs into ids (if not NULL), up to max, and its ambient color. Returns their
// number
uint32_t MAPINFOView_GroupLights(uint32_t group, float ambient[3], MT5Render_Light* lights, uint16_t* ids, uint32_t max);
// The light that the game gives to each person of the map (MAPINFOVIEW_CHARACTER_LIGHT, a white light switched off in
// most groups), from the camera: the gray that the game gives it times its intensity into color. Returns false if the
// group hasn't it
#define MAPINFOVIEW_CHARACTER_LIGHT 31
#define MAPINFOVIEW_CHARACTER_LIGHT_COLOR 0.3f
bool MAPINFOView_CharacterLight(uint32_t group, float color[3]);

// Draws the visible models of the map, of the doors and of the characters, as the view shows them (its layers and the
// eyes of its tree), from camera, inside a 3D mode begun by another view (the cutscenes of the map), with the changes of
// that view (NULL for none). Does nothing if the view isn't open
void MAPINFOView_DrawMap(Camera3D camera, const MAPINFOView_Changes* changes);
// The fog that the last call to MAPINFOView_DrawMap gave to the models (off if it drew none or the sky is hidden): the
// game fogs the people and the objects of the cutscenes as the map, with the same fog table of the frame
const MT5Render_Fog* MAPINFOView_Fog(void);
// The transform of a character (its ID, e.g. 'KOI0') that follows a path given by the program of the map (lineWalk.h),
// at a height and at a frame of the game (1/30 s): from the first point of the path at the frame 0. Returns false if
// the program gives it no path, or no speed. The paths of the persons (e.g. Ryo, AKIR, in scene/01/d000) are given by
// the programs for their events: the callers don't move them
bool MAPINFOView_WalkTransform(uint32_t id, float y, float frame, Matrix* transform);
// Draws the sky of the open map seen from camera in area (pixels of the screen, with the aspect ratio of the camera), as
// the view shows it (its Sky toggle and its date), before a 3D mode begun by another view. Does nothing if the view isn't
// open or the map has no sky
void MAPINFOView_DrawSky(Camera3D camera, Rectangle area);
// The emulation of the program of the map at the date of the view (scnDisplay.h: its date, and the state of the map at
// its first frame), for a setup of the same packages as the view (setup: what the map loads at its start). NULL if the
// view isn't open, has no date or doesn't follow the state of the map
const SCNDisplay* MAPINFOView_DateDisplay(const SCNMap_Setup* setup);
// The same with the sky of a state of the map at a frame (scnMap.h): its scroll, a crossfade, the colors of the
// background and the clear color, or the sky of the view if its scroll isn't known
void MAPINFOView_DrawSkyState(Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame);
// Draws the rain and the snow of a state of the map at a frame (scnWeather.h) seen from camera in area, inside a 3D mode
// begun by another view, the particles moved by a number of frames of the game since the previous draw (0 when paused),
// as the view shows them (its Weather toggle and its date). Does nothing if the view isn't open
void MAPINFOView_DrawWeather(Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame, float frames);

#endif
