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
// - The group of lights that LightGroup (0x10F) chooses (e.g. the group 6 of scene/03/mfbt, before the cutscenes of
//   TERY), and what the program changes of them after it: the ambient color (0x064) and the lights, switched on and off
//   (0x065), moved, colored... (SCNMap_LightState)
// - The surfaces of water of Water (0x163, SCNMap_Water), e.g. the sea of the harbor of scene/03/mend, created on the
//   way to the fight with Chai
// - The emitters of particles of ParticleSpray (0x114, SCNMap_Emitter), e.g. the splash of Chai falling into that sea

#define SCNMAP_SLOTS            32
#define SCNMAP_SCROLL_SLOTS     3
#define SCNMAP_OWN_LIGHTS       32      // Characters whose light the program sets
#define SCNMAP_LIGHTS           32      // IDs of the lights of a group
#define SCNMAP_LIGHTS_SUN       1       // Mode of LightsReset (0x062)
#define SCNMAP_NAME_SIZE        32
#define SCNMAP_PACKAGES         64      // Packages of a map with MAP models, at most
#define SCNMAP_PACKAGE_WORDS    ((SCNMAP_PACKAGES + 31) / 32) // Of a bit per package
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

#define SCNMAP_WATERS           2       // Surfaces of water (0x163), at most: the table of the game has 2 (0x0C227030)
#define SCNMAP_WATER_NAME       32

// A surface of water of the module Water (0x163, handler 0x0C160B5C, its operations at 0x0C18A410 to 0x0C18D600): the
// operation 0 creates it (&position, folder, texture, folder, model, scale of its grid of 17 x 17 points, flags), drawn
// as a single tile of its model centered on the position unless 10 gives the spacing of the tiles and how many are drawn
// around it (handle, spacing X, spacing Z, after X, before X, after Z, before Z), 24 gives its color (handle, ?, R, G,
// B); *probably* 1 shows it and 2 hides it (the sea SEA2 of scene/03/mend is hidden right after it is created, the map
// gives 1 to SEA3 right after creating it), and 3 deletes it (before the program leaves the place).
// The coordinates of the texture: the points of the model (17 x 17, TRSEA4.MT6) have none; 21 (handle, a, b) gives
// them (0x0C1C9CE0) in 1/256 of the texture, 16 a units per column and 16 b per row, so the texture repeats a and b
// times across the tile; 16 (handle, u, v) adds u and v to them every frame (0x0C1CB1E0, from 0 and 10); 12 (handle,
// angle) turns the tile around Y.
// The waves (0x0C1C9800 to 0x0C1CB630): the heights of the 17 x 17 points of a tile are the real part of the inverse
// Fourier transform (16 x 16, then repeated at the edges) of 8 x 8 waves, each with an amplitude, two phases and two
// speeds. 13 (handle, a, b) gives the amplitudes (0x0C1C9880 and 0x0C1C9930: 100 a / sqrt(i^2 + j^2)^(5 b), 0 for the
// first), 0.3 and 0.276 when the water is created; 14 (handle, s, t) the speeds of all of them (-0.06 and -0.06), 15
// (handle, folder, name) reads them from a file instead (TRWTBL1.BIN: 64 pairs of floats). The phases start at random
// (0x0C1CA6E0) and advance by the speeds every frame. Each point then takes a color (0x0C1CA7F0) from the normal of the
// grid there and the light: 11 (handle, x, y, z) gives the direction of the light (flag 0x04000000), and 22 (handle,
// type, action) sets (1), clears (2) or toggles (3) the type 1 (0x08000000) or 2 (0x02000000) of lighting.
// The foam (0x0C18C09E to 0x0C18C1AC): 400 loads its texture (handle, folder, name, folder and name of the model of
// the grid), 401 starts it (handle; e.g. where Chai falls into the sea of scene/03/mend), 402 stops it, 403 frees it.
// Started, the 17 x 17 points of the grid of the tile at the position (spaced by the scale) take an alpha that rises
// then falls by their distance to the position (SCNMap_FoamAlpha), drawn as the alpha of the foam over the water
// The spray at the bow of a ship (0x0C18CC60 to 0x0C18D600, e.g. the ship that leaves the harbor in the ending of
// scene/03/mend): 200 starts it (handle, &position, folder, name of its texture, e.g. shibu.pvr), 201 the same with
// model/object/shibu.pvr, 202 and 203 stop it, 210 gives its color (handle, alpha, R, G, B; 62, 198, 248, 246 when
// started). The particles themselves (game/particles.h) move in the frame of the surface, which the game draws them in
// (0x0C0BAC2A, 0x0C0BA62E): on its position, turned by its angle, then moved by the offset that 23 gives (handle,
// &offset; 0x0C18A7C0)
// The wake behind a ship (drawn by 0x0C18C4E8 after the tiles, e.g. the ship that leaves the harbor in the ending of
// scene/03/mend): 300 loads its texture (0x0C18C43C: handle, folder, name, folder and name of the model of the grid,
// e.g. siranami.pvr on trsea4.mt6), 310 the alpha of its points (0x0C18C3B4: handle, folder, name, e.g. ALPHTBL2.BIN:
// 4 layers of 17 x 17 bytes), 311 the shift of the coordinates of its texture every frame (0x0C18C3F8: handle, u, v;
// 0 and -2 when the water is created) and 312 their repeat across the tile (0x0C18C408: handle, a, b; 4 and 4, also
// those of the foam). Drawn once the alpha is loaded (+0x74): on the position 0.01 higher, turned by the angle, moved
// by the offset of 23, a tile on the waves, white with the alpha of the first layer, then each next layer (up to 4,
// the tiles drawn before the first along Z by the operation 10, plus one) a tile further back by the spacing along Z
#define SCNMAP_WATER_CREATE     0
#define SCNMAP_WATER_SHOW       1
#define SCNMAP_WATER_HIDE       2
#define SCNMAP_WATER_DELETE     3
#define SCNMAP_WATER_POSITION   5
#define SCNMAP_WATER_TILES      10
#define SCNMAP_WATER_LIGHT      11
#define SCNMAP_WATER_ANGLE      12
#define SCNMAP_WATER_WAVES      13
#define SCNMAP_WATER_SPEEDS     14
#define SCNMAP_WATER_SPEED_FILE 15
#define SCNMAP_WATER_SHIFT      16
#define SCNMAP_WATER_REPEAT     21
#define SCNMAP_WATER_LIGHTING   22
#define SCNMAP_WATER_OFFSET     23
#define SCNMAP_WATER_COLOR      24
#define SCNMAP_WATER_SPRAY      200
#define SCNMAP_WATER_SPRAY_SHIBU 201
#define SCNMAP_WATER_SPRAY_STOP 202
#define SCNMAP_WATER_SPRAY_FREE 203
#define SCNMAP_WATER_SPRAY_COLOR 210
#define SCNMAP_WATER_WAKE       300
#define SCNMAP_WATER_WAKE_ALPHA 310
#define SCNMAP_WATER_WAKE_SHIFT 311
#define SCNMAP_WATER_WAKE_REPEAT 312
#define SCNMAP_WAKE_LAYERS      4       // Of the alpha of the wake, at most
#define SCNMAP_WATER_LIGHTING_1 1      // The bits of lighting: the type 1 of the operation 22, then the type 2
#define SCNMAP_WATER_LIGHTING_2 2
#define SCNMAP_WATER_FOAM       400
#define SCNMAP_WATER_FOAM_START 401
#define SCNMAP_WATER_FOAM_STOP  402
#define SCNMAP_WATER_FOAM_FREE  403
#define SCNMAP_FOAM_POINTS      17      // Per side of the grid of the foam
#define SCNMAP_FOAM_REST        5       // The alpha of the points before and after their rise
typedef struct {
    bool        present;
    float       position[3];
    char        texture[SCNMAP_WATER_NAME]; // e.g. "model/object/trlake1.pvr"
    char        model[SCNMAP_WATER_NAME];   // e.g. "model/object/trsea025.mt6"
    float       scale;
    float       spacing[2]; // Between the tiles along X and Z: 16 if not given
    int32_t     tiles[4];   // Tiles drawn after and before the one at the position along X, then along Z: 0 if
                            // not given (a single tile, as the pond of scene/01/op00)
    uint8_t     color[4];   // ?, R, G, B (255, 169, 190, 125 for the pond of scene/01/op00, 0 then the color of the
                            // sea for the harbor); 255 if not given
    uint32_t    handle;     // Returned to the program (SCNMap_Answer), 0 if not known
    uint8_t     hidden;     // By the operation 2
    uint8_t     foamShown;  // The foam started by the operation 401, stopped by 402 and 403
    uint8_t     pad[2];
    char        foam[SCNMAP_WATER_NAME];    // The texture of the foam given by the operation 400 (e.g.
                                            // "model/object/SIRANAMI.PVR"), "" if none
    int32_t     foamFrame;  // Of the operation 401 that started it (INT32_MIN: before the cutscene)
    int16_t     repeat[2];  // Of the texture across a tile, along U then V (the operation 21): 0 if not given (the
                            // points of the model have no coordinates of texture: all take the same texel)
    int16_t     shift[2];   // Of the coordinates of the texture every frame along U then V, in 1/256 of the texture
                            // (the operation 16): (0, 10) if not given
    uint16_t    angle;      // The tile turned around Y (the operation 12, 0x10000 a turn)
    uint8_t     lit;        // The direction of the light is given (the operation 11)
    uint8_t     lighting;   // SCNMAP_WATER_LIGHTING_1 and _2 (the operation 22)
    float       light[3];   // The direction of the light (from it), if lit
    float       waves[2];   // a and 10 b of the amplitudes of the waves (the operation 13): 0.3 and 2.76 if not given
    float       speeds[2];  // Of the two phases of all the waves (the operation 14): -0.06 and -0.06 if not given
    char        speedFile[SCNMAP_WATER_NAME]; // The file of the speeds of each wave (the operation 15, e.g.
                                              // "model/object/TRWTBL1.BIN"), "" if none
    uint32_t    follows[2]; // The ID of the character of the cutscene where the program puts the water (the operation 5,
                            // X and Z) and as which it turns it (12), every frame, 0 if none: the sea under the ship
                            // SHIP that leaves in the ending of scene/03/mend
    char        spray[SCNMAP_WATER_NAME];   // The texture of the spray started by the operation 200 or 201 (e.g.
                                            // "model/object/shibu.pvr"), "" if none or stopped
    float       sprayPosition[3];           // Its position given (added to the offsets of its emitters)
    float       offset[3];                  // Of the frame of the spray once turned (the operation 23), 0 if not given
    uint8_t     sprayColor[4];              // Alpha, R, G, B of its particles when born (the operation 210)
    uint32_t    sprayHandle;                // Of the operation that started it, to start it again: 0 if none
    char        wake[SCNMAP_WATER_NAME];    // The texture of the wake (the operation 300, e.g.
                                            // "model/object/siranami.pvr"), "" if none
    char        wakeAlpha[SCNMAP_WATER_NAME]; // The file of the alpha of its points (the operation 310, e.g.
                                              // "model/object/ALPHTBL2.BIN"), "" if none: the wake isn't drawn
    int16_t     wakeShift[2];   // Of the coordinates of its texture every frame along U then V, in 1/256 of the
                                // texture (the operation 311)
    int16_t     wakeRepeat[2];  // Of its texture and of the foam across a tile, along U then V (the operation 312)
} SCNMap_Water;

// A surface of water as the operation 0 creates it, before the other operations
void SCNMap_WaterDefaults(SCNMap_Water* water);
// Applies an operation that changes a value of the surface (10 to 24, not the files), of the values of its call
// (values[0] the operation, values[1] the handle) of which those of the bits of known are known
void SCNMap_WaterOperation(SCNMap_Water* water, const uint32_t* values, uint32_t count, uint32_t known);

#define SCNMAP_EMITTERS         4       // Emitters of particles (0x114) followed, at most: the game has 16
// The emitters of particles of ParticleSpray (0x114, handler 0x0C160438, records of 0x68 bytes at 0x0C2040A0): the operation
// 10 creates one hidden (&position, &spread, count, rate, flags, floor, texture width, height), 1 shows it, 2 hides it, 3
// deletes it, 6 gives its velocity and the random part of it (&velocity, &random), 7 its rate, 8 the size of its
// particles, 11 their color (alpha, R, G, B). The particles themselves (game/particles.h) move every frame while the
// emitter is shown
#define SCNMAP_PARTICLES_SHOW       1
#define SCNMAP_PARTICLES_HIDE       2
#define SCNMAP_PARTICLES_DELETE     3
#define SCNMAP_PARTICLES_VELOCITY   6
#define SCNMAP_PARTICLES_RATE       7
#define SCNMAP_PARTICLES_SIZE       8
#define SCNMAP_PARTICLES_CREATE     10
#define SCNMAP_PARTICLES_COLOR      11
// Smoke (0x100, handler 0x0C15FF40) drives the same library (records of 0x68 bytes at 0x0C20400C) with other numbers:
// 0 creates one hidden (&position, &spread, count, rate, flags, type) and returns its index, 1 shows it, 2 hides it, 3
// deletes it, 5 its position and its spread (&position, &spread), 6 its velocity (as ParticleSpray 6), 7 its rate, 8
// the width and the height of the puffs, 9 their color (alpha, R, G), 10 their scale when born, 11 their growth (0 to
// 255), 12 their fade (0 to 255), 16 the phase of the texture. The type 0 is the one followed: the funnels of the ship
// that leaves the harbor of scene/03/mend, where a thread of the program moves the emitter every frame, from one funnel
// to the other, at the position of the ship plus their offset
#define SCNMAP_SMOKE_CREATE         0
#define SCNMAP_SMOKE_PLACE          5
#define SCNMAP_SMOKE_SIZE           8
#define SCNMAP_SMOKE_COLOR          9
#define SCNMAP_SMOKE_SCALE          10
#define SCNMAP_SMOKE_GROWTH         11
#define SCNMAP_SMOKE_FADE           12
#define SCNMAP_SMOKE_PHASE          16

typedef struct {
    float       position[3];        // Where the particles are born: the position plus a random part of the spread
    float       spread[3];
    float       velocity[3];        // Their velocity when born, plus a random part of the second vector: (0.001, 0.1,
    float       velocityRandom[3];  // 0.001) and 0.001 if not given. In the mode 2 the X of the velocity is the radius
                                    // of a ring around the position and its Z the speed away from it
    float       rate;               // Chance per frame that a dead particle is born again
    float       size;               // Of the side of the square of a particle: 0.02 if not given
    float       floor;              // The particles die below this height (the mode 2)
    uint32_t    handle;             // Returned to the program (SCNMap_Answer)
    uint16_t    count;              // Particles
    uint8_t     color[4];           // Alpha, R, G, B of the particles: 255 if not given
    uint8_t     mode;               // Bits 8 to 11 of the flags: how the particles move (2: a ring that falls)
    uint8_t     present;
    uint8_t     hidden;             // Created hidden, shown by the operation 1: the particles move only when shown
    uint8_t     smoke;              // Created by Smoke (0x100): puffs that rise, turn, grow and fade (game/particles.h)
    // Smoke: the height of a puff (size is its width), its scale when born, what it grows by each frame, and the fade
    // (its alpha is at most 128 times 1 - fade times the scale, and it dies at 0). cloud and contrast are the
    // operations 11 and 12 (0 to 255) that shape the texture of the puffs too, phase the operation 16
    float       height;
    float       startScale;
    float       growth;
    float       fade;
    float       phase;
    uint32_t    follows;            // The ID of a character of the cutscene: position is then from its position
    uint8_t     cloud;
    uint8_t     contrast;
    uint8_t     pad[2];
} SCNMap_Emitter;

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
// of an AFS file named <AFS>#<index of the PKF>, e.g. "op99#026"), in lower case. The PKF/PKS files of the folder
// without MAP models nor scrolls follow the others, so that the state tells whether they are loaded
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
    uint32_t        outdoorGroups;  // Bit g: the group of lights g is of an exterior
    float           lightPositions[MAPINFO_LIGHT_GROUPS][SCNMAP_LIGHTS][3]; // Of the lights of each group, by ID
    uint32_t        packageCount;
    SCNMap_Package* packages;
} SCNMap_Setup;

// The light of a character: how it is oriented, the modes 3 to 5 being those of 0 to 2 with a point light near its head
typedef enum {
    SCNMAP_LIGHT_CAMERA,            // Directional, from the camera to the head of the character
    SCNMAP_LIGHT_ANGLE,             // From the camera turned by the angle around the point it looks at
    SCNMAP_LIGHT_FACING,            // The same, turned by an angle from where the character faces
    SCNMAP_LIGHT_CAMERA_POINT,
    SCNMAP_LIGHT_ANGLE_POINT,
    SCNMAP_LIGHT_FACING_POINT
} SCNMap_LightMode;

#define SCNMAP_CHARACTER_LIGHT_COLOR 0.3f   // Gray of the light of the characters at the start (set at 0x0C144A34)
#define SCNMAP_ITEM_LIT         5       // Operation of ItemModel that creates a character with the light

typedef struct {
    float       color[3];
    uint8_t     mode;       // SCNMap_LightMode
    int32_t     angle;      // 0x10000 per turn
} SCNMap_Light;

// What the program sets of the light of a character
typedef struct {
    uint32_t    character;
    uint8_t     created;    // By ItemModel, with the light
    uint8_t     switched;   // on is given
    uint8_t     on;
    uint8_t     own;        // It has its own color, mode and angle, instead of those of the others
    uint8_t     copied;     // The color is the one the others had when its mode was set
    uint8_t     mode;
    uint8_t     pad[2];
    float       color[3];
    int32_t     angle;
} SCNMap_OwnLight;

// What the program changes of a light of the table of the game (0x44 bytes each at 0x0C299110), which LightGroup fills with
// the group and LightsReset with the default values
#define SCNMAP_LIGHT_TYPE_OP        0       // The operations of LightControl (0x066)
#define SCNMAP_LIGHT_COLOR_OP       2       // &(1, red, green, blue)
#define SCNMAP_LIGHT_INTENSITY_OP   4
#define SCNMAP_LIGHT_RANGE_OP       5
#define SCNMAP_LIGHT_FULL_OP        6       // &part of the range
#define SCNMAP_LIGHT_POSITION_OP    7       // &position
#define SCNMAP_LIGHT_DIRECTION_OP   8       // &direction
#define SCNMAP_LIGHT_ANGLE_OP       10
#define SCNMAP_LIGHT_ON             0x200   // Of SCNMap_LightState.set, with a bit per operation above
#define SCNMAP_LIGHT_ALL            0x7F5
#define SCNMAP_LIGHT_ANGLE_DEFAULT  0x71C   // 10 degrees
#define SCNMAP_LIGHT_DIRECTIONAL    2       // Types
#define SCNMAP_LIGHT_POINT          3
#define SCNMAP_LIGHT_SPOT           4

typedef struct {
    uint16_t    set;            // The values changed: bit SCNMAP_LIGHT_*_OP and SCNMAP_LIGHT_ON
    uint8_t     on;
    uint8_t     type;
    float       color[3];
    float       intensity;
    float       range;
    float       full;           // Part of the range that it lights fully
    float       position[3];
    float       direction[3];   // Where a directional light goes, but where a spot light comes from
    uint32_t    angle;          // Of a spot light, from its axis to its border (0x10000: 360 degrees)
} SCNMap_LightState;

// A light with the default values, switched off
void SCNMap_ResetLight(SCNMap_LightState* light);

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
    uint32_t    loaded[SCNMAP_PACKAGE_WORDS]; // Bit p: the package p is loaded
    uint32_t    freed[SCNMAP_PACKAGE_WORDS];  // Bit p: the program has freed the package p, and hasn't loaded it again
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
    int32_t     scrollAngles[2];                // Added to those of the camera, 0x10000 per turn: from the horizon
                                                // (0x0B4, 4: instead of the SCOF chunk) and around the vertical axis (5)
    uint32_t    clearColor;                     // RGB, the color the screen is cleared with when clearFlag is 1
    uint8_t     clearColorSet;                  // SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    // Fog
    uint8_t     fog;                            // The values: SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     fogEnabled;                     // SCNMAP_UNSET, SCNMAP_SET, SCNMAP_VARIES
    uint8_t     fogOn;                          // Its value, if set
    uint8_t     scrollAnglesSet;                // Bit n: scrollAngles[n] set by the program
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
    uint8_t     airLight;                       // 0x175, 25 (or 20 and 21 with its bits): whether the module sets the ambient
    uint8_t     airLightOn;                     // light and the light 0, SCNMAP_UNSET (as at the start of the map),
                                                // SCNMAP_SET or SCNMAP_VARIES; its value, if set
    uint8_t     airBack;                        // The same with 0x175, 24 for the colors of the background of the sky
    uint8_t     airBackOn;
    uint8_t     airStopped;                     // The module is stopped (0x175, 2), until it starts again (1)
    uint8_t     particlesRemoved;             // Bit p: the layers of the particles p removed (0x179, 3 / 12 / 21)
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
    // Water (0x163)
    SCNMap_Water waters[SCNMAP_WATERS];
    // ParticleSpray (0x114)
    SCNMap_Emitter emitters[SCNMAP_EMITTERS];
    // Lights: the group of LightGroup (0x10F), 0 at the start of the map, and what AmbientColor (0x064) and LightControl
    // (0x066) change of it until the next LightGroup, which reads it again. LightsReset (0x062) with 1 puts the light of
    // the sun in its place, until the next LightGroup or LightsReset. The game function 0x170 bakes the lamps of the group
    // of the moment in the models of the slots, which keep them whatever is called later
    uint8_t     lightGroup;
    uint8_t     ambientSet;                     // SCNMAP_UNSET (the ambient color of the group) or SCNMAP_SET
    uint8_t     sun;                            // SCNMAP_UNSET (neither has been called) or SCNMAP_SET
    uint8_t     sunOn;                          // The last one was LightsReset(1): the day of the exteriors
    float       ambient[3];
    SCNMap_LightState lights[SCNMAP_LIGHTS];    // By ID. LightsReset sets all their values
    uint32_t    baked;                          // Bit s: the lamps of bakedGroup baked in the slot s
    uint32_t    slotSun;                        // Bit s: the slot s lit by the sun (0x1AD)
    uint8_t     bakedGroup;
    uint8_t     lamps;                          // The last of LightGroup and LightsReset was LightGroup
    uint8_t     characterSun[2];                // 0x1C9: of the player, of the others: SCNMAP_UNSET, or 1 + its value
    // The light of each character (SCNMap_CharacterLight): the one of those without their own, and what the program sets of
    // each one, in the order of the first calls
    uint8_t     characterLightsOff;             // 0x105 with 0
    uint8_t     characterLightColorSet;         // 0x10B
    uint8_t     characterLightMode;             // 0x1A0 with character 0
    uint8_t     ownLightCount;
    float       characterLightColor[3];
    int32_t     characterLightAngle;
    SCNMap_OwnLight ownLights[SCNMAP_OWN_LIGHTS];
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
    uint32_t    pointed[4];                     // The 4 colors of BackColors (0), the 4 values of Fog and AmbientColor
    uint16_t    mirrorKnown;                    // Bit i: mirror[i] is known
    uint32_t    mirror[13];                     // Of LightSetup: its values. Of Mirror: the 6 floats of the plane, then
                                                // the 3 angles. Of
                                                // ParticleSpray 10 and 6: the two vectors pointed (position and spread,
                                                // velocity and its random part)
    char        name[SCNMAP_NAME_SIZE];         // The package (lower case, e.g. "op99#026", "map0") or the file (e.g.
                                                // "SCROLL07.SPR")
    char        texture[SCNMAP_WATER_NAME];     // Water (0x163) 0: its texture and its model, folder and name; its
    char        model[SCNMAP_WATER_NAME];       // position in pointed
    uint32_t    follows;                        // Water 5 and 12, Smoke 5: the ID of the character of the cutscene whose
                                                // position or angle (GetPosition, GetAngle) the program gives, 0 if
                                                // none or known
} SCNMap_Call;

// The slots that the chunk MAPD of a mapinfo.bin hides at the start of the map, after its models are loaded (0x0C130FC4,
// called by 0x0C0F258A after 0x0C130B40): a list of slots ended by -1 (e.g. the slot 1 of scene/02/mkyu). Bit s for
// the slot s
uint32_t SCNMap_HiddenSlots(const MAPINFO_File* file);
// The position of a light in a state, as LightPosition (0x119) writes it. Returns false if there is no such light
bool SCNMap_LightPosition(const SCNMap_Setup* setup, const SCNMap_State* state, uint32_t light, float position[3]);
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
// Returns false on memory error (copy is then empty)
bool SCNMap_CopySetup(const SCNMap_Setup* setup, SCNMap_Setup* copy);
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
// Whether a package of the setup (name compared ignoring the case) is loaded in a state: false if the setup hasn't it
bool SCNMap_IsPackageKnown(const SCNMap_Setup* setup, const SCNMap_State* state, const char* name, bool* loaded);
// The slot of a MAP model of a package of the setup, -1 if it isn't loaded
int SCNMap_SlotOf(const SCNMap_Setup* setup, const SCNMap_State* state, int package, const char* model);
// The place that MapModelPosition gives to a slot (state NULL: none): its translation and its angle around Y in radians
// (the model is turned, then translated). False if not placed, or placed by values that the emulation doesn't know
bool SCNMap_SlotPlace(const SCNMap_State* state, int slot, float translation[3], float* angle);
// The light that lights a character (state NULL: as at the start of the map). refBoard: it has the command RefBoard in its
// script, which switches it on. human: it is a person, whose light is off without RefBoard until the program switches it on
// (the game also does it alone, with a fade, for those of a list of up to 3 characters of the module of 0x0C0C3508, which
// moves the camera by itself outside the cutscenes). The other characters without RefBoard can't have it. Returns false if off
bool SCNMap_CharacterLight(const SCNMap_State* state, uint32_t character, bool refBoard, bool human, SCNMap_Light* light);
// The index of a model in a package (name without extension, compared ignoring the case), -1 if none
int SCNMap_ModelIndex(const SCNMap_Setup* setup, int package, const char* model);

// The emulation: a call of the program as a call that changes the state (false if it doesn't), with the strings of the
// program and the values that it points to in the memory
bool SCNMap_ReadCall(const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame, SCNMap_Call* out);
// The answer of the game that the emulation knows: Package (1, 0, ?, AFS) opens an AFS file and returns a handle that
// the program gives back to the operation 8, here the address of the name of the AFS; WeatherArea (1 / 6 / 8) creates
// an object of the particles that the program deletes with 7, Water (0) a surface of water and ParticleSpray (10) an emitter
// that the program gives to their other operations, here handles made of the address of the call. Returns false if none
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
// The packages of all the models of the start of the map have been freed in the state
bool SCNMap_IsFreed(const SCNMap_State* start, const SCNMap_State* state);
// The packages that the program unloads somewhere by their name (bits, as SCNMap_State.loaded): the models of an event (e.g.
// SOUKMBUI of scene/02/mfsy), not of the map
void SCNMap_FindUnloaded(const SCNMap_Setup* setup, const BC_Program* program, uint32_t unloaded[SCNMAP_PACKAGE_WORDS]);
// The state kept in a snapshot (that at the start of the map if it isn't set: returns false)
bool SCNMap_FromSnapshot(const SCNMap_Setup* setup, const VM_Snapshot* snapshot, SCNMap_State* state);
// The alpha of the foam of a surface of water at each point of its grid (SCNMAP_FOAM_POINTS along X, then along Z) at a
// frame, as the game moves it every frame from the operation 401 (0x0C18BEF0 and after): each point rises from 5 by a
// speed to a top, 128 by 7 at the position, 107 by 6 within 2, 50 by 4 within 2.83, 30 by 3 within 3.46, 16 by 2
// within 4.36 (squares of the distance below 2, 4, 8, 12 and 19), else 5 by 1; then falls by 1 to 5 every frame within
// 2, every other frame within 4.36, else at once. False if the foam isn't shown
bool SCNMap_FoamAlpha(const SCNMap_Water* water, int32_t frame, uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS]);

#endif
