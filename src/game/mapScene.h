#ifndef __MAPSCENE_H__
#define __MAPSCENE_H__

// A map loaded from its mapinfo.bin: the models of the map, of its doors and of its characters, what its program does at
// a date (the models shown, the sky, the fog, the weather, the water and the paths of the characters) and its lights,
// drawn by the view of the maps and under the cutscenes of the map. Its files: mapSceneModels.c (loading), mapSceneDate.c
// (the date) and mapSceneDraw.c (drawing). The program at the date is emulated by mapDate.h

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "app/gameDB.h"
#include "core/text.h"
#include "formats/animation/auth.h"
#include "formats/map/cycleman.h"
#include "formats/map/mapinfo.h"
#include "formats/map/weather.h"
#include "formats/script/chrt.h"
#include "game/mapDate.h"
#include "game/mapFiles.h"
#include "game/mapProgram.h"
#include "render/bounds.h"
#include "render/mt5Render.h"
#include "render/scene3D.h"
#include "scenario/scnData.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnSky.h"
#include "scenario/scnWeather.h"

#define MAPSCENE_LABEL_SIZE   160

// A CHRT script of a package of the map, with the characters of a situation of the map (e.g. the furniture of the Hazuki
// house in common01 of scene/01/jomo, the night in yoru of scene/01/d000). A package with a character ID of a previous
// one is a variant of it (e.g. dcb0 to dcb4 of scene/01/dcbn): the program loads one of them
typedef struct {
    uint32_t            script;         // In the scripts of the scene
    char                name[IPAC_FILENAME_SIZE]; // Of its PKF/PKS files or of their extracted folder
    uint32_t            characterCount;
    int                 variantOf;      // Previous package with one of its character IDs, -1 if none
    bool                shown;          // Its characters are shown; at first, those of the packages that aren't variants
    bool                expanded;       // In the tree; collapsed at first
    bool                byProgram;      // The program loads it (e.g. mpm1 of scene/01/jhd0, for a cutscene at 19:00):
                                        // its characters are hidden at a date when it doesn't
} MapPackage;

// A character of the CHRD chunk or of a CHRT script of a package of the map. The displayed ones (positioned in the scene,
// not an arm of Ryo, with an image) that are in the map are drawn with their model, sleeping or not, if they are shown
typedef struct {
    CHRT_Character      info;           // Its image points into the buffer of its script. Its position and angle can be
                                        // edited
    CHRT_Character      original;       // As read from the script, to restore the edits
    uint32_t            script;         // In the scripts of the scene
    int                 package;        // In the packages of the scene, -1 for the CHRD chunk
    int                 model;          // In the models of the scene, -1 if it isn't drawn with a model
    int                 shop;           // A shutter or the inside of a shop of cycleman.bin (its index in cycleman.shops),
                                        // placed there and shown by the hours of the shop; -1 if not
    bool                shutter;        // With shop: the shutter, else the inside
    bool                shown;          // The CHRD chunk or a shown package, and no character shown before has its ID. Drawn
                                        // if it is visible in the tree too, and for a shop if the hour shows it
    const char*         error;          // Why the model of a displayed character couldn't be loaded, NULL otherwise
} MapCharacter;

#define MAPSCENE_CUTSCENE_IDS 5 // Characters of a cutscene named in the tree

// A cutscene of the SCEX chunk (a TRCK chunk), played by the view of the cutscenes
typedef struct {
    bool                valid;          // An AUTH cutscene, not an empty chunk
    uint32_t            duration;       // Frames
    uint32_t            characterCount;
    uint32_t            commandCount;
    uint32_t            motions;        // Commands of each kind
    uint32_t            voices;
    uint32_t            sounds;
    char                ids[MAPSCENE_LABEL_SIZE]; // Of the characters, separated by spaces
} MapCutscene;

// The options of the drawing, kept by the user of the scene from a map to the next
typedef struct {
    bool                lights;                 // The characters are lit by the lights of the group 0 of the LGHT chunk
    bool                date;                   // The models of the map are those that the program shows at the date
    bool                sky;                    // The sky of the map is drawn behind it
    bool                weather;                // The rain and the snow of the weather module are drawn
    bool                dateSet;                // The date is set (at the first map with weather)
    WEATHER_Date        gameDate;               // Its hour is one of g_hours
    int                 hour;                   // In g_hours
} MapScene_Options;

// What the scene draws, that its user can hide
typedef enum {
    MAPSCENE_MAP_MODEL,
    MAPSCENE_DOOR,
    MAPSCENE_CHARACTER,
} MapScene_Kind;

typedef struct {
    char                filename[1024]; // Path of the open file
    MapCutscene*        cutscenes;      // file.cutsceneCount of them
    MAPINFO_File        file;           // Its doors are those of doorMap if it has no door table and doorMap has them
    MAPINFO_File        doorMap;        // The same map in another folder, whose doors are taken: the names of their models
                                        // point into it. Empty if none
    char                doorSource[64]; // Scene folder of doorMap (e.g. "scene/01/jd00"), empty if none
    MapSession*         session;        // What is read of the program of the map (mapProgram.h)
    SD_Data             program;        // What the program of the map does with it: the data of the session, empty if none
    SD_Data             slotCutscenes;  // The cutscenes that the program plays from slots that another map fills, as loads
                                        // (MapProgram_ReadSlotCutscenes), empty if none
    uint32_t            sequenceCount;
    uint32_t*           sequences;      // The cutscenes that the program loads in the table of cutscenes: their first
                                        // reference (SD_SEQUENCE) in program, one per slot, file and package, then those
                                        // of slotCutscenes (program.count + their index)
    bool*               sequenceFound;  // Of each one: its AUTH file is in the game files (e.g. scene/01/JHD0/seqdataD.bin
                                        // isn't)
    uint32_t            flagCount;
    int32_t*            flags;          // The flags (0 to 1023) and the bytes (SD_FLAGS + 0 to 31) used by the program, sorted
    uint32_t            scriptCount;
    CHRT_Script*        scripts;        // The CHRD chunk, then the CHRT files of the map
    uint32_t            packageCount;
    MapPackage*         packages;       // The base package first, then those with more characters
    uint32_t            characterCount;
    MapCharacter*       characters;     // Of the CHRD chunk, then of each package
    uint32_t            modelledCharacters; // Shown with their model
    CYCLEMAN_File       cycleman;       // The cycleman.bin of the folder (its shops), empty if none
    MT5Render           render;
    uint32_t            modelCount;
    MT5Render_Model*    models;         // The models of the map, then the models of the doors and of the characters
    uint32_t            mapModelCount;
    char                (*mapModelNames)[MAPSCENE_LABEL_SIZE]; // File and package of each model of the map
    int*                mapModelSlots;  // Slot of each model of the map for the program (MapModelDisplay, 0x098: 0 for
                                        // MAP.MT5, n for MAPnn.MT5), -1 if none
    char                (*mapModelPackages)[IPAC_FILENAME_SIZE]; // Package of each model of the map, empty if none
    char                (*mapModelFiles)[SCNMAP_NAME_SIZE]; // Name of the file of each model of the map, without its
                                        // extension, in upper case (e.g. "OMADO", "MAP01")
    bool*               mapModelVariants; // The program loads the package of the model: a variant of the map
    bool*               mapModelUnloaded; // The game doesn't load the model: MAPnn.MT5 with nn above the MAPR chunk (0+)
    bool*               mapModelHidden; // Of type MAPD in its package: loaded hidden, until the program shows it
                                        // (e.g. map01.mt5 of scene/02/toki, whose MAPR is 0), hidden in the tree
    bool                hasDate;        // The program can be emulated at a date (mapDate.h)
    SCNSky_Map          sky;            // Where the sky of the map comes from, and what the weather module sets
    MT5Render_Lighting  airLighting;    // The light of the weather module for the characters, filled before drawing them
    uint32_t            instanceCount;
    MT5Render_Instance* instances;      // Each model of the map (mapModelCount), then each door with its model
                                        // (loadedDoors), then the shown characters with their model (from
                                        // characterInstances)
    uint32_t            loadedDoors;    // Doors with their model
    uint32_t            characterInstances;
    MT5Render_Instance* visibleInstances; // The instances drawn, filled before drawing them
    MT5Render_Light*    renderLights;   // The lights of the group 0 for the characters, filled before drawing them
    MT5Render_Lighting  lighting;
    MT5Render_Lighting* characterLighting; // The same for each character, with its own light, filled before drawing them
    Fog_Settings        fog;            // The fog of the models drawn last
    int32_t*            doorInstances;  // Instance of each door, -1 if its model couldn't be loaded
    const char**        doorErrors;     // Why the model of each door couldn't be loaded, NULL if it was
    MAPINFO_Door*       originalDoors;  // The doors and the lights as read from the file, to restore the edits
    MAPINFO_Light*      originalLights;
    float               time;           // Seconds, for the animated cameras
    // Set by the user of the scene: its options, and whether an element of a kind is drawn (index -1: any of the kind),
    // NULL to draw them all
    MapScene_Options*   options;
    bool                (*isVisible)(void* context, MapScene_Kind kind, int32_t index);
    void*               visibleContext;
    // isVisible already hides what the map hides at the date (MapSceneDate_IsHidden, MapSceneDate_IsCharacterHidden),
    // and shows it if the user wants: drawn as it says. With the changes of a cutscene, the MAP models that it hides
    // because of the date are left to the cutscene
    bool                visibleHidesDate;
} MapScene;

static inline bool MapScene_Visible(const MapScene* scene, MapScene_Kind kind, int32_t index) {
    return scene->isVisible == NULL || scene->isVisible(scene->visibleContext, kind, index);
}

// mapSceneModels.c
// Loads the map of a mapinfo.bin (file, already read, then owned by the scene) with its models, its program and the
// emulation of the program at the date of options (game/mapDate.h, a single map at a time). Returns false on memory
// error, with the scene freed
bool MapScene_Load(MapScene* scene, const char* filepath, const MAPINFO_File* file, MapScene_Options* options);
void MapScene_Free(MapScene* scene);
const char* MapSceneModels_PackageName(MapScene* scene, int package);
Vector3 MapSceneModels_CharacterPosition(const CHRT_Character* character);
// Gives an instance to the shown characters with a model that are visible, and, in a view that hides what the map hides
// at the date (visibleHidesDate), to those of a package that the program loads, hidden as a variant of another package
// or not loaded at the date: those are left to the changes of a cutscene (packageLoaded)
void MapSceneModels_ShowCharacters(MapScene* scene);
// The character has an instance (MapSceneModels_ShowCharacters); *leftToCutscene: drawn only if a cutscene loads its
// package
bool MapSceneModels_HasInstance(MapScene* scene, uint32_t character, bool* leftToCutscene);
Matrix MapSceneModels_DoorTransform(const MAPINFO_Door* door);
void MapSceneModels_Load(MapScene* scene, const char* folder);

// mapSceneDate.c
// The references of the program of the map (mapProgram.h) of a kind, with a number (any if negative) and a name (any if
// NULL), the names compared ignoring the case: whether one matches, and how many
bool MapScene_ProgramMatches(const SD_Reference* reference, SD_Kind kind, int32_t number, const char* name);
uint32_t MapScene_ProgramCount(const MapScene* scene, SD_Kind kind, int32_t number, const char* name);
// The names of the day of the week of a date, of a month (1 to 12), and the events of a day (WEATHER_EVENT bits),
// separated by commas, with their short names or not
const char* MapSceneDate_WeekdayName(const WEATHER_Date* date);
const char* MapSceneDate_MonthName(int month);
const char* MapSceneDate_EventsText(uint8_t events, bool shortNames);
void MapSceneDate_FindVariants(MapScene* scene);
void MapSceneDate_Set(MapScene* scene, WEATHER_Date date);
// Sets the date and its hour (the last hour of the view at or before it, the first one if none)
void MapSceneDate_SetWithHour(MapScene* scene, WEATHER_Date date);
// The hours of the view (MapScene_Options.hour), and one of them in minutes since midnight
int MapSceneDate_HourCount(void);
int MapSceneDate_HourMinutes(int hour);
// The hour of the view (MapScene_Options.hour) nearest to one in minutes since midnight
int MapSceneDate_NearestHour(int minutes);
// Changes the hour of the date of the options; a scene shows it once its date is set (MapSceneDate_Set)
void MapSceneDate_SetOptionsHour(MapScene_Options* options, int hour);
// Back to the date of the first map (MapSceneDate_Init), as at the start
void MapSceneDate_Reset(MapScene* scene);
void MapSceneDate_Init(MapScene* scene);
void MapSceneDate_Move(MapScene* scene, int days);
void MapSceneDate_NextHour(MapScene* scene);
const char* MapSceneDate_Hours(void);
void MapSceneDate_NextEvents(MapScene* scene);
const char* MapSceneDate_Text(const WEATHER_Date* date);
const char* MapSceneDate_DayEvents(const WEATHER_Date* date);
bool MapSceneDate_IsHidden(MapScene* scene, uint32_t model);
bool MapSceneDate_IsSlotHidden(MapScene* scene, int slot);
const SCNMap_State* MapSceneDate_MapState(MapScene* scene, bool atDate);
int MapSceneDate_ModelSlot(MapScene* scene, uint32_t model, bool* loaded);
// The program closes the door at the date: its sign shows CLOSE (else OPEN)
bool MapSceneDate_IsDoorClosed(MapScene* scene, uint32_t door);
// The state of the door at the date, NULL if it has no record of the program
const char* MapSceneDate_DoorText(MapScene* scene, uint32_t door);
// A shutter or the inside of a shop (MapCharacter.shop) that the hour of the date hides: the shutter while the shop is
// open, the inside while it is closed. Without the date, the shops are open
bool MapSceneDate_IsCharacterHidden(MapScene* scene, uint32_t character);
// The character is of a package that the program loads, but not at the start of the map at the date: only later, for
// an event (e.g. mpm1 of scene/01/jhd0 at 19:00, hihy for a cutscene)
bool MapSceneDate_IsPackageUnloaded(MapScene* scene, uint32_t character);
// The hours of the shop of a character and whether the hour shows it, NULL if it isn't one
const char* MapSceneDate_CharacterText(MapScene* scene, uint32_t character);
const char* MapSceneDate_MapModelText(MapScene* scene, uint32_t model);
const char* MapSceneDate_SkyFile(MapScene* scene);
const char* MapSceneDate_SkyText(MapScene* scene);
bool MapSceneDate_Air(MapScene* scene, SCNSky_Air* air);
// Whether the light 0 of an exterior, the sun, is on in a state of the map (NULL: as at its start): by day, if the program
// called LightsReset last, or if it calls neither it nor LightGroup before that state but does at the start of the map
bool MapSceneDate_SunLight(MapScene* scene, const SCNMap_State* state);
// The rain and the snow that the weather module draws at the date for a state of the map at a frame (scnWeather.h;
// state NULL: the one of the program at the date). Returns false if the program doesn't enable the module
bool MapSceneDate_Weather(MapScene* scene, const SCNMap_State* state, int32_t frame, SCNWeather* weather);
// The state of the map for the weather module (state NULL: the one of the program at the date), with what the emulation
// finds the program does at any time: it enables the module, and gives its tables of volumes without particles (e.g. in
// a thread started after the first frame). Returns state, merged (filled) or NULL
const SCNMap_State* MapSceneDate_WeatherState(MapScene* scene, const SCNMap_State* state, SCNMap_State* merged);
bool MapSceneDate_Fog(MapScene* scene, MAPINFO_Fog* fog);

// mapSceneDraw.c. The functions that take a scene do nothing (or return nothing) when it is NULL (no map open)
// What another view changes of the map it draws (the program of the map during a cutscene). Each function can be NULL
typedef struct {
    // Fade of a character (MT5Render_Instance.fade): 0 drawn as the map draws it, 1 not drawn
    float   (*characterFade)(const CHRT_Character* character);
    // The image of a character with an animated model (MT5Render_Instance.frame)
    uint32_t (*characterImage)(const CHRT_Character* character);
    // Whether a door isn't drawn with the map: the other view draws it
    bool    (*doorHidden)(const MAPINFO_Door* door);
    // The MAP model of a slot (MapModelDisplay): changes shown, whether the map shows it at its date, and sets its fade
    void    (*mapModel)(int slot, bool* shown, float* fade);
    // Its place (MapModelPosition): changes whether it is moved, its translation and its angle around Y in radians, as
    // the map places it at its start
    void    (*mapModelPlace)(int slot, bool* placed, float translation[3], float* angle);
    // The slot of a MAP model of a package of the map (the name of the package, e.g. "op99#026", and of the model without
    // extension, e.g. "OMADO"), as the packages loaded by the program give them: false if not known (the slot of the
    // view is kept, and its display at the date); slot -1 if the model isn't loaded (not drawn)
    bool    (*mapModelSlot)(const char* package, const char* model, int* slot);
    // Whether a package of the map (e.g. "models") is loaded at the frame, as the program loads it: false if not known.
    // The characters of a package that the map doesn't load at its date are drawn only if it is (e.g. the gangway TRAP
    // of MODELS in scene/03/mend, loaded by the program for the fight with Chai)
    bool    (*packageLoaded)(const char* package, bool* loaded);
    // Whether the program frees a package of the map somewhere and it isn't loaded at the frame: its characters aren't drawn
    // (e.g. the parked motorbike IBIK of scene/03/jd00, freed before the cutscene that has its own)
    bool    (*packageFreed)(const char* package);
    // The fog instead of the one of the map (present false: none), NULL to keep it
    const MAPINFO_Fog* fog;
    // The surfaces of water (SCNMAP_WATERS, those present and not hidden are drawn) instead of the one of the map at its
    // date, NULL to keep it
    const SCNMap_Water* waters;
    // The water isn't drawn with the map: the other view draws it with MapScene_DrawWater after its characters, which
    // the water (drawn without writing the depth) would not hide else (e.g. the hull of the ship SHIP under the sea in
    // the ending of scene/03/mend)
    bool    waterAfter;
    // The lights of the characters, instead of those of the group 0 of the map (the Lights toggle); NULL: from the camera
    const MT5Render_Lighting* lighting;
    // The lights of the MAP models of some slots instead (bit s: the slot s), those of the lamps baked in them (nightLight.h)
    const MT5Render_Lighting* bakedLighting;
    uint32_t bakedSlots;
    // The same for the slots lit by the sun (0x1AD, MapScene_SunLighting), but those with the lamps baked
    const MT5Render_Lighting* sunLighting;
    uint32_t sunSlots;
    // The state of the map at the frame, for the light of each character; NULL: as at the start of the map
    const SCNMap_State* state;
    // The frame of the game (1/30 s) at which the characters that follow a path and the water are drawn, instead of the
    // time of the scene
    float   frame;
} MapScene_Changes;

// Number of lights of the open map (of all its groups), 0 if scene is NULL
uint32_t MapScene_LightCount(MapScene* scene);
// Whether a group of lights of the open map is of an exterior: its lamps at night, which the game also adds to the colors
// of the models of the map (0x170, nightLight.h, only in the cutscenes). By day it has the light of the sun in their place
bool MapScene_IsOutdoorGroup(MapScene* scene, uint32_t group);
// The light of the weather module, with the one of the characters of a group. NULL if it doesn't set it
const MT5Render_Lighting* MapScene_AirLighting(MapScene* scene, uint32_t group);
// The same in a state of the map (NULL: as at its start): the module sets its light over the one of the group at every
// frame (e.g. the day of the harbor of scene/03/mend, whose groups are of the night). NULL if the program switched it off
// (e.g. the night of the shrine of the cutscene of seqdata0.bin of NZOM there) or stopped the module and put its own lights
// (the ending there), or if the group is of an exterior and the
// sun isn't in its place (MapSceneDate_SunLight)
const MT5Render_Lighting* MapScene_StateAirLighting(MapScene* scene, const SCNMap_State* state);
// The light of the slots of the map that the program lights with the sun whatever the group of lights (0x1AD): the light 0,
// with the ambient light and the intensity of the weather module, also when the program keeps it from setting them in the
// scene. Returns false if the program of the map doesn't start the module
bool MapScene_SunLighting(MapScene* scene, MT5Render_Lighting* lighting);
// The color and the intensity of the light 0 in a state of the map: those that the weather module sets every frame, or the
// ones that LightGroup gives it (white, 1) if the program doesn't let the module set them, or those of the program if it
// has stopped the module
void MapScene_SunColor(MapScene* scene, const SCNMap_State* state, float color[3], float* intensity);
// The ambient light that the weather module sets every frame in a state of the map, also over the lamps of an exterior at
// night. Returns false, without changing it, if it doesn't set it
bool MapScene_AirAmbient(MapScene* scene, const SCNMap_State* state, float ambient[3]);
// The light of a group of lights of the open map (its LGHT chunk of that number) as the scene has it (it can be edited), with
// the lamps that are on into lights, up to max (MapScene_LightCount + SCNMAP_LIGHTS for all of them). Only the lights with
// all the bits of flags (0: all of them). With a state, as the program has changed it after LightGroup or LightsReset, and
// the weather module changes the light 0 and the ambient light every frame. The groups of mode 1 only have the light 0. Of
// the directional lights, the strongest one: the program and the groups only have one
#define MAPSCENE_LIGHT_BAKED    0x8     // Of flags: the lamps that 0x170 adds to the map
void MapScene_GroupLighting(MapScene* scene, uint32_t group, uint16_t flags, const SCNMap_State* state, MT5Render_Lighting* lighting,
    MT5Render_Light* lights, uint32_t max);
// The lights that cast the shadows of the characters in a state of the map, by ID: those of GroupLighting that are on, or only
// the light 0 while it is the one of the weather module (MapScene_StateAirLighting). Returns whether the group is of an
// exterior at night, where the game only takes the two nearest ones of the first MAPSCENE_NEAR_LIGHTS for the shadows on
// the ground
#define MAPSCENE_NEAR_LIGHTS    7
bool MapScene_ShadowLights(MapScene* scene, const SCNMap_State* state, SCNMap_LightState lights[SCNMAP_LIGHTS]);

// Whether the game gives a light to each character with a group (MAPSCENE_CHARACTER_LIGHT, see game/characterLight.h):
// unless the group has it switched on, which lights then the whole scene as the others
#define MAPSCENE_CHARACTER_LIGHT 31
bool MapScene_HasCharacterLights(MapScene* scene, uint32_t group);

// Draws the visible models of the map, of the doors and of the characters (MapScene_Visible), from camera, inside a 3D
// mode begun by the caller, with the changes of another view (the cutscenes of the map; NULL for none). Does nothing if
// scene is NULL
void MapScene_DrawMap(MapScene* scene, Camera3D camera, const MapScene_Changes* changes);
// Draws the surfaces of water of the changes (or of the map at its date if they have none), inside the 3D mode, for
// changes with waterAfter, after the characters of the other view
void MapScene_DrawWater(MapScene* scene, const MapScene_Changes* changes);
// The fog that the last call to MapScene_DrawMap gave to the models (off if it drew none or the sky is hidden): the
// game fogs the people and the objects of the cutscenes as the map, with the same fog table of the frame
const Fog_Settings* MapScene_Fog(MapScene* scene);
// The transform of a character (its ID, e.g. 'KOI0') that follows a path given by the program of the map (lineWalk.h),
// at a height and at a frame of the game (1/30 s): from the first point of the path at the frame 0. Returns false if
// the program gives it no path, or no speed. The paths of the persons (e.g. Ryo, AKIR, in scene/01/d000) are given by
// the programs for their events: the callers don't move them
bool MapScene_WalkTransform(uint32_t id, float y, float frame, Matrix* transform);

// Whether a character of the map or of one of its packages, shown or not, has a model in the map: those that their script
// places out of it have none
bool MapScene_HasCharacter(const MapScene* scene, const char* id);
// Draws the sky of the open map seen from camera in area (pixels of the screen, with the aspect ratio of the camera), as
// the options show it (sky and date), before a 3D mode begun by the caller. Does nothing if scene is NULL or
// the map has no sky
void MapScene_DrawSky(MapScene* scene, Camera3D camera, Rectangle area);
// The emulation of the program of the map at the date of the options (scnDisplay.h: its date, and the state of the map at
// its first frame), for a setup of the same packages as the scene (setup: what the map loads at its start), waiting for it
// while it is computed. NULL if scene is NULL, has no date or doesn't follow the state of the map
const SCNDisplay* MapScene_DateDisplay(MapScene* scene, const SCNMap_Setup* setup);
// The same with the sky of a state of the map at a frame (scnMap.h): its scroll, a crossfade, the colors of the
// background and the clear color, or the sky of the scene if its scroll isn't known
void MapScene_DrawSkyState(MapScene* scene, Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame);
// The transform of the mirror of a state of the map (Mirror, 0x10E), to apply after the transform of a character to draw
// it reflected (e.g. Ryo, Xia Xiu Yu and the letter in the mirror of the cutscene of scene/01/toki). False if none
bool MapScene_MirrorTransform(const SCNMap_State* state, Matrix* transform);
// Draws the rain and the snow of a state of the map at a frame (scnWeather.h) seen from camera in area, inside a 3D mode
// begun by the caller, the particles moved by a number of frames of the game since the previous draw (0 when paused),
// as the options show them (weather and date). Does nothing if scene is NULL
void MapScene_DrawWeather(MapScene* scene, Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame, float frames);

#endif
