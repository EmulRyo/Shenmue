#ifndef __SCNMAP_H__
#define __SCNMAP_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/map/mapinfo.h"
#include "scenario/scnBytecode.h"
#include "scenario/scnVm.h"

// What the game keeps of the map that the scene programs change, as the emulations follow it (scnDisplay.h,
// scnCutscene.h), from what the map loads at its start:
// - The MAP models, in a table of 32 slots (0x60 bytes each at 0x0C21E328 in 1ST_READ.BIN PAL). At the start of the map
//   every slot is emptied and shown (0x0C130704), then the map loads its models (0x0C130B40): with the chunk MAPT, the
//   packages MPK00 to MPKnn (n + 1 the value of MAPR, at least MPK00); else, with MAPR at 0 or more, MAP.MT5 in the slot 0
//   and MAP01.MT5 to MAPnn.MT5 in the slots 1 to nn (nn = MAPR); with MAPR at -1, none. Each model of type MAPM of a
//   package (the IPAC dictionary of its PKF and PKS files, in order) takes the first free slot when the package is loaded
//   (0x0C13895E, 0x0C130888), whatever its name (e.g. JIMENHAL, NAIB, NIWAKAL and OMADO of the entries 26 and 27 of
//   scene/01/op00/op99.afs take the slots 0 to 3), and frees it when the package is freed (0x0C1387EC), which empties the
//   slot and shows it again. MapModelDisplay (0x098) shows or hides a slot, MapModelOpacity (0x1A3) sets its opacity,
//   MapModelPosition (0x0AE) its place: the model is turned around Y, then translated (e.g. MAP01.MT5 of scene/02/ydb1,
//   which would overlap MAP.MT5 where it is modelled)
// - The sky, of the scroll module (state at 0x0C1F8D90): the scroll shown (a SCROLLnn.SPR file of the sprite folder, that
//   of the SCRL chunk at the start) and 3 slots of scrolls loaded in advance (those of the SCLM chunk at the start, read
//   by 0x0C09B406: pairs of slot and scroll number, ended by -1). ScrollSprite (0x0B4) loads the scroll shown (0), loads
//   a slot (1), shows a slot (2) or crossfades to it (3); SkyWeather (0x175) operation 27 shows the scroll of the hour
//   and the weather, as its operation 1 when it starts the weather module (scnSky.h). The 4 colors of the background
//   drawn over the scroll (BackColors 0x06F, operation 0), the color the screen is cleared with instead of the first
//   pixel of the scroll (operation 2, used if the flag of operation 4 is set), and whether the sky is drawn (0x073)
// - The fog: Fog (0x049) sets it and enables it, FogEnable (0x04B) enables or disables it, and FogSet (0x128) applies a
//   set of the FOG chunk of the map: its fog, its 4 colors of the background and its clear color
// - The rain and the snow of the weather module (state at 0x0C227F50, see scnWeather.h): WeatherEnable (0x174) enables
//   it; Weather (0x176) makes the levels follow the date (operation 1) or overrides one (13); RainSnow (0x179) sets the
//   levels, the colors, the sizes and the velocities of the particles, and the volumes without particles; SkyWeather
//   (0x175) operation 15 stops or lets the module give the colors of its tables of the hours to the particles

#define SCNMAP_SLOTS            32
#define SCNMAP_SCROLL_SLOTS     3
#define SCNMAP_NAME_SIZE        32
#define SCNMAP_PACKAGES         64      // Packages of a map with MAP models, at most
#define SCNMAP_GAME_OFFSET      0x1000  // Of the state in the memory of the game of the emulation (VM_GAME_BASE)

// Scrolls: a number nn of SCROLLnn.SPR, or one of these
#define SCNMAP_SCROLL_NONE      (-1)
#define SCNMAP_SCROLL_UNKNOWN   (-2)    // Loaded from a name or a slot that the emulation doesn't know
#define SCNMAP_SCROLL_WEATHER   (-3)    // Chosen by the weather module by the hour and the weather (0x175, 27)
#define SCNMAP_SCROLL_OTHER     (-4)    // A file not named SCROLLnn.SPR

// The package of a slot of MAP model: an index in SCNMap_Setup.packages, or one of these
#define SCNMAP_SLOT_FREE        0xFF
#define SCNMAP_SLOT_MAP         0xFE    // MAP.MT5 or MAPnn.MT5 of the folder of the map, loaded in its slot (model: the slot)
#define SCNMAP_SLOT_UNKNOWN     0xFD    // A model that the emulation doesn't know

// Values of the flags of the state that can be set, not set or unknown
#define SCNMAP_UNSET            0
#define SCNMAP_SET              1
#define SCNMAP_VARIES           2       // Set to a value that the emulation doesn't know

// The levels of the weather module (0 to 1)
typedef enum {
    SCNMAP_CLOUDS,
    SCNMAP_RAIN,
    SCNMAP_SNOW,
    SCNMAP_RIPPLES,     // Of the rain on the ground
    SCNMAP_LEVELS,
} SCNMap_LevelKind;

// The particles of the weather module (the layers of rain, snowfall and ripples)
typedef enum {
    SCNMAP_PARTICLE_RAIN,
    SCNMAP_PARTICLE_SNOW,
    SCNMAP_PARTICLE_RIPPLES,
    SCNMAP_PARTICLES,
} SCNMap_ParticleKind;

#define SCNMAP_VOLUMES          2       // Volumes without particles of the first object of the weather module
#define SCNMAP_VOLUME_ENTRIES   128     // Entries of a table of volumes followed, at most

// A level as the program leaves it: it goes in frames from a source to a target, each the curve of WEATHER.BIN at the
// date (curve true) or a value
typedef struct {
    uint8_t     set;            // SCNMAP_UNSET: the curve, as the game follows the date (or SCNMAP_SET, SCNMAP_VARIES)
    uint8_t     fromCurve;
    uint8_t     toCurve;
    uint8_t     pad;
    float       from;
    float       to;
    int32_t     start;          // Frame of the call, INT32_MIN before the run with time
    int32_t     frames;         // 0: at once
} SCNMap_Level;

// A volume without particles: a quadrilateral of 4 points (x, z) between two heights, in the coordinates of the game
typedef struct {
    uint8_t     set;            // SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     pad[3];
    float       points[8];
    float       bottom;
    float       top;
} SCNMap_Volume;

// A table of volumes of the data of the program (0x38 bytes each: the 4 points, the bottom, the top, the center and the
// radius of a sphere); every frame the game takes the enabled entry nearest to the camera whose sphere is in view
typedef struct {
    uint32_t    address;        // Of the entries in the program (its value for VM_DataOffset), 0 for none
    uint16_t    count;
    uint8_t     enabled;        // The whole table (0x179, operation 41 / 46)
    uint8_t     pad;
    uint32_t    disabled[SCNMAP_VOLUME_ENTRIES / 32]; // Bit e: entry e disabled (operation 42 / 47 with 0)
} SCNMap_VolumeTable;

#define SCNMAP_AREAS            6       // Objects of the particles created by the program (0x178 1, 6 and 8), at most

// An object of the particles created by the program: around the camera, or in a fixed box
typedef struct {
    uint32_t    handle;         // Returned to the program (SCNMap_Answer), 0 if free
    uint8_t     box;            // Fixed box (0x178 6, objects GBLS), else around the camera (1 and 8)
    uint8_t     layers;         // Bit p: it has the layer of the particles p (0x179 2 / 11 / 20 add it to every object)
    uint8_t     pad[2];
    float       center[3];      // Of the box, in the coordinates of the game
    float       size[3];        // Its full sides
} SCNMap_Area;

// A package of the folder of a map with MAP models, as the programs name it (the PKF/PKS files, or the pair of entries
// of an AFS file named <AFS>#<index of the PKF>, e.g. "op99#026"), in lower case
typedef struct {
    char        name[SCNMAP_NAME_SIZE];
    uint32_t    modelCount;
    char        (*models)[SCNMAP_NAME_SIZE]; // Names of its models of types MAPM and MAPD (e.g. "OMADO"), in the order of
                                             // the IPAC dictionaries, in upper case
    uint32_t    hiddenModels;   // Bit m: the model m is of type MAPD, loaded hidden (0x0C13895E), e.g. the warehouses
                                // SOUKOnn of scene/02/mfsy
    int8_t      scrolls[SCNMAP_SCROLL_SLOTS]; // The scrolls of its entries of type SCR0 and SCR1 (e.g. SCROLL67 in the
                                              // package SHDR of scene/01/op02), loaded in the slots 0 and 1 with the
                                              // package (0x0C09BAB0), SCNMAP_SCROLL_NONE for none
} SCNMap_Package;

// What the map loads at its start, from its mapinfo.bin and its files
typedef struct {
    int32_t         mapModels;      // MAPR (0 without it, at most 31): MAP.MT5 to MAPnn.MT5 loaded in the slots 0 to nn,
                                    // -1 for none
    bool            mapPackages;    // MAPT (not 0): the packages MPK00 to MPKnn instead (n = MAPR - 1, MPK00 for 0)
    uint32_t        hiddenSlots;    // MAPD: bit s, the slot s hidden once the models are loaded (SCNMap_HiddenSlots)
    uint32_t        mapTableCount;  // MAPE: the models of the slots 0, 1...: 0 for MAP.MT5, n for MAPnn.MT5, instead
    int32_t         mapTable[SCNMAP_SLOTS];
    int32_t         scroll;         // SCRL: the scroll shown, SCNMAP_SCROLL_NONE for none
    int32_t         preloads[SCNMAP_SCROLL_SLOTS]; // SCLM: the scrolls of the slots
    uint32_t        fogSetCount;
    MAPINFO_Fog     fogSets[MAPINFO_FOG_SETS];  // Of the FOG chunk
    uint32_t        packageCount;
    SCNMap_Package* packages;
} SCNMap_Setup;

// The state, as the program has changed it. It fits in the memory of the game of the emulation, whose bytes it uses
// all known (its fields say what isn't known)
typedef struct {
    uint32_t    marker;                         // SCNMAP_MARKER once set
    // MAP models
    uint8_t     slotPackages[SCNMAP_SLOTS];     // SCNMAP_SLOT_* or the index of the package
    uint8_t     slotModels[SCNMAP_SLOTS];       // Index of the model in its package
    uint32_t    displaySet;                     // Bit s: the display of the slot s is set by the path (else: as at the
                                                // start of the map, shown, unless another thread changes it)
    uint32_t    shown;                          // Bit s: shown, if set
    uint32_t    displayVaries;                  // Bit s: set to a value that the emulation doesn't know
    uint32_t    opacitySet;
    float       opacity[SCNMAP_SLOTS];
    uint32_t    placeSet;                       // Bit s: the place of the slot s set by MapModelPosition (else none)
    uint32_t    placeVaries;                    // Bit s: set to values that the emulation doesn't know
    float       translations[SCNMAP_SLOTS][3];
    int32_t     angles[SCNMAP_SLOTS];           // Around Y, 0x10000 per turn
    uint32_t    loaded[(SCNMAP_PACKAGES + 31) / 32]; // Bit p: the package p is loaded
    uint32_t    unknownLoads;                   // Packages loaded whose name the emulation doesn't know
    // Sky
    int8_t      scroll;                         // Shown: SCNMAP_SCROLL_* or its number
    int8_t      preloads[SCNMAP_SCROLL_SLOTS];
    int8_t      fadeScroll;                     // Crossfade (fading true): the scroll that appears
    uint8_t     fadeSlot;
    uint8_t     fadeFree;                       // The slot is emptied at the end
    uint8_t     fading;
    int32_t     fadeStart;                      // Frame of the call, INT32_MIN before the run with time
    int32_t     fadeFrames;
    uint8_t     skyHidden;                      // SCNMAP_UNSET (drawn), SCNMAP_SET (0x073 with 0), SCNMAP_VARIES
    uint8_t     back;                           // The colors of the background: SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     clear;                          // The flag of the clear color: as back
    uint8_t     clearFlag;                      // Its value, if set
    uint32_t    backColors[4];                  // ARGB: 0 and 1 at the top, 2 and 3 at the bottom
    uint32_t    clearColor;                     // RGB, the color the screen is cleared with when clearFlag is 1
    uint8_t     clearColorSet;                  // SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    // Fog
    uint8_t     fog;                            // The values: SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     fogEnabled;                     // SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     fogOn;                          // Its value, if set
    uint8_t     pad;
    float       fogValues[3];                   // Near, far, density
    uint32_t    fogColor;
    // Weather module
    uint8_t     weather;                        // 0x174: SCNMAP_UNSET (not called), SCNMAP_SET, SCNMAP_VARIES
    uint8_t     weatherOn;                      // Its value, if set
    uint8_t     tableColors;                    // 0x175, 15: SCNMAP_UNSET (the colors of the tables are given), SCNMAP_SET
    uint8_t     tableColorsOn;                  // (0 with 15, 0) or SCNMAP_VARIES
    SCNMap_Level levels[SCNMAP_LEVELS];
    uint8_t     levelsOverridden;               // Bit l: the level l overridden by 0x176 13 (the game sets it again every
                                                // frame, so that following the date or 0x179 do not change it)
    uint8_t     pad2[3];
    uint8_t     particlesRemoved;              // Bit p: the layers of the particles p removed (0x179, 3 / 12 / 21)
    uint8_t     colorSet;                       // Bit p: the color of the particles p set (7 / 16 / 25)
    uint8_t     sizeSet;                        // Bit p: the size set (9 / 18 / 27)
    uint8_t     motionSet;                      // Bit p: the velocity set (36 / 37)
    uint32_t    colors[SCNMAP_PARTICLES];       // ARGB
    float       sizes[SCNMAP_PARTICLES][2];     // The rain has two (width and length of a drop), the others one
    float       velocities[2][3];               // Of the rain and the snowfall, per frame
    float       randomVelocities[2][3];
    SCNMap_Volume volumes[SCNMAP_VOLUMES];
    SCNMap_VolumeTable tables[SCNMAP_VOLUMES];
    // The objects of the particles (0x178): the first one, around the camera from the start of the map, is taken out of
    // the module by 10 (it keeps no layer then) and put back by 11, with the three layers in every object; particlesRemoved
    // above are those of this first object
    uint8_t     defaultOff;
    uint8_t     densitySet;                     // Bit p: the density of the particles p given by 0x179 2 / 11 / 20
    uint8_t     pad3[2];
    float       densities[SCNMAP_PARTICLES];    // Particles per cube of the volume of a layer, as given (capped when used)
    SCNMap_Area areas[SCNMAP_AREAS];
    // Mirror (0x10E): the characters drawn again reflected in a plane
    uint8_t     mirror;                         // SCNMAP_UNSET (none), SCNMAP_SET, SCNMAP_VARIES
    uint8_t     mirrorTurned;                   // The reflection turned by mirrorAngles around the point
    uint8_t     pad4[2];
    float       mirrorPlane[6];                 // A point of the plane and its normal
    int32_t     mirrorAngles[3];                // Around X, Y and Z, 0x10000 per turn
} SCNMap_State;

#define SCNMAP_MARKER           0x4D50414Du     // "MAPM"

// A call that changes the state, with its arguments read from the program (strings) and from the memory (colors, fog)
typedef struct {
    int32_t     frame;                          // Of the run with time, INT32_MIN before it
    uint32_t    address;
    int32_t     id;
    uint32_t    count;
    uint32_t    values[VM_MAX_ARGUMENTS];
    uint16_t    known;                          // Bit i: values[i] is known
    uint8_t     pointedKnown;                   // Bit i: pointed[i] is known
    uint32_t    pointed[4];                     // The 4 colors of BackColors (0), the 4 values of Fog
    uint16_t    mirrorKnown;                    // Bit i: mirror[i] is known
    uint32_t    mirror[9];                      // Of Mirror: the 6 floats of the plane, then the 3 angles
    char        name[SCNMAP_NAME_SIZE];         // The package (lower case, e.g. "op99#026", "map0") or the file (e.g.
                                                // "SCROLL07.SPR")
} SCNMap_Call;

// The slots that the chunk MAPD of a mapinfo.bin hides at the start of the map, after its models are loaded (0x0C130FC4,
// called by 0x0C0F258A after 0x0C130B40): a list of slots ended by -1 (e.g. the slot 1 of scene/02/mkyu). Bit s for
// the slot s
uint32_t SCNMap_HiddenSlots(const MAPINFO_File* file);
// The setup of a map, from its mapinfo.bin (MAPR, MAPT, MAPD, SCRL, SCLM, FOG), without packages
void SCNMap_SetupFromMapinfo(const MAPINFO_File* file, SCNMap_Setup* setup);
// Adds a package, its MAP models (names in upper case, without extension; bit m of hidden: the model m is loaded hidden)
// and the scrolls of its slots (NULL for none). Returns false on memory error or if there are SCNMAP_PACKAGES already
bool SCNMap_AddPackage(SCNMap_Setup* setup, const char* name, const char (*models)[SCNMAP_NAME_SIZE], uint32_t count,
    uint32_t hidden, const int8_t* scrolls);
// The setup of a map from its mapinfo.bin and the MAP models (type MAPM) and the scrolls (types SCR0 and SCR1) of the
// packages of its folder: its PKF/PKS files
// and the pairs of PKF and PKS entries of its AFS files without IDX file; and of the packages of other folders that its
// program (NULL if none) loads with constant names. Returns false on memory error
bool SCNMap_LoadSetup(const char* mapinfoPath, const MAPINFO_File* file, const BC_Program* program, SCNMap_Setup* setup);
void SCNMap_FreeSetup(SCNMap_Setup* setup);
// Index of a package (name compared ignoring the case), -1 if none
int SCNMap_FindPackage(const SCNMap_Setup* setup, const char* name);
// The name of a package as the setup names them, from what the program gives: "OP99.afs#002#003" is "op99#002", "MPK00"
// is "mpk00"
void SCNMap_PackageName(const char* program, char* name, size_t size);

// The state at the start of the map
void SCNMap_Init(const SCNMap_Setup* setup, SCNMap_State* state);
// Whether a function of the game changes the state
bool SCNMap_Changes(int32_t id);
// Applies a call to the state, at its frame
void SCNMap_Apply(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call);
// Ends the crossfade of the sky if its frames have passed at the frame
void SCNMap_Advance(SCNMap_State* state, int32_t frame);
// The alpha (0 to 1) of the scroll that appears in a crossfade at a frame (the game adds 255 / frames to it every frame)
float SCNMap_FadeAlpha(const SCNMap_State* state, int32_t frame);
// The slot of a MAP model of a package of the setup, -1 if it isn't loaded
int SCNMap_SlotOf(const SCNMap_Setup* setup, const SCNMap_State* state, int package, const char* model);
// The place that MapModelPosition gives to a slot (state NULL: none): its translation and its angle around Y in radians
// (the model is turned, then translated). False if not placed, or placed by values that the emulation doesn't know
bool SCNMap_SlotPlace(const SCNMap_State* state, int slot, float translation[3], float* angle);
// The index of a model in a package (name without extension, compared ignoring the case), -1 if none
int SCNMap_ModelIndex(const SCNMap_Setup* setup, int package, const char* model);

// The emulation: a call of the program as a call that changes the state (false if it doesn't), with the strings of the
// program and the values that it points to in the memory
bool SCNMap_ReadCall(const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame, SCNMap_Call* out);
// The answer of the game that the emulation knows: Package (1, 0, ?, AFS) opens an AFS file and returns a handle that
// the program gives back to the operation 8, here the address of the name of the AFS; WeatherArea (1 / 6 / 8) creates
// an object of the particles that the program deletes with 7, here a handle made of the address of the call. Returns
// false if none
bool SCNMap_Answer(const VM_Call* call, VM_Answer* answer);
// The state in the memory of the game of a path (that at the start of the map if it isn't set: returns false), and its
// update
bool SCNMap_Load(const SCNMap_Setup* setup, VM_Memory* memory, SCNMap_State* state);
void SCNMap_Store(VM_Memory* memory, const SCNMap_State* state);
// Applies a call of the program to the state in the memory, if it changes it. Returns true if it does (out: the call)
bool SCNMap_Run(const SCNMap_Setup* setup, const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame,
    SCNMap_Call* out);
// Adds to a state the packages loaded in another one (start) that it hasn't loaded, in their slots and as start shows
// them, where its slots are free
void SCNMap_AddPackages(const SCNMap_State* start, SCNMap_State* state);
// The state kept in a snapshot (that at the start of the map if it isn't set: returns false)
bool SCNMap_FromSnapshot(const SCNMap_Setup* setup, const VM_Snapshot* snapshot, SCNMap_State* state);

#endif
