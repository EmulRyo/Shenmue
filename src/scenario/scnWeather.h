#ifndef __SCNWEATHER_H__
#define __SCNWEATHER_H__

#include <stdbool.h>
#include <stdint.h>
#include "formats/map/weather.h"
#include "scenario/scnBytecode.h"
#include "scenario/scnMap.h"

// The rain and the snow of the weather module of the game (state at 0x0C227F50 in 1ST_READ.BIN PAL, run every frame at
// 0x0C1BC794), as a state of the map leaves them (scnMap.h): the module runs only in the maps whose program enables it
// (WeatherEnable, 0x174), and draws particles around the camera in layers (objects RINP, SNWP and RPLP of an object
// CARA): the rain near the camera and farther, the snowfall near and farther, and the ripples of the rain on the ground.
// Their number follows three levels from 0 to 1: the rain, the snowfall and the ripples, which follow the curves RAIN
// and SNOW of WEATHER.BIN at the date and the minute of the game (the ripples RAIN), unless the program overrides them
// (Weather 0x176 operation 13, or RainSnow 0x179). The particles are not drawn inside two volumes, quadrilaterals between
// two heights that keep the rooms and the places under roofs dry (RainSnow 38 / 43, or the entries of a table of volumes
// nearest to the camera, 39 / 44)

#define SCNWEATHER_VOLUME_FAR   32.0f   // Distance up to which the sphere of an entry of a table of volumes is in view
#define SCNWEATHER_VOLUME_SIZE  0x38    // Bytes of an entry of a table of volumes in the program

// What the module draws at a date and a frame
typedef struct {
    bool        enabled;                        // The program enables the module (and its state is known)
    float       levels[SCNMAP_LEVELS];          // 0 to 1
    bool        shown[SCNMAP_PARTICLES];        // The layers of the particles exist (not removed by the program)
    uint32_t    colors[SCNMAP_PARTICLES];       // ARGB
    float       sizes[SCNMAP_PARTICLES][2];     // Rain: width and length of a drop (probably); the others: the size
    float       velocities[2][3];               // Of the rain and the snowfall, per frame of the game (1/30 s)
    float       randomVelocities[2][3];         // The random part of the velocity (from -half to +half of it)
    // The same for the farther layers of the rain and the snowfall, which have their own defaults (0x0C2AFF10 and
    // 0x0C2AFF5C: thinner, smaller and slower); the values set by the program are given to both layers (probably)
    float       farSizes[2][2];
    float       farVelocities[2][3];
    float       farRandomVelocities[2][3];
    // The particles created per cube of the volume of a layer: 1.5, 1.15 and 0.95 when the map starts (0x0C1BC322), or
    // those given by the program, at most 2.5 for the rain and 4 for the snowfall (0x0C1BF324)
    float       densities[SCNMAP_PARTICLES];
    // The fixed boxes of particles (0x178 6), with the parameters of the near layers; shown above are the layers around
    // the camera
    uint32_t    boxCount;
    SCNMap_Area boxes[SCNMAP_AREAS];
} SCNWeather;

// The weather of a state of the map (NULL: none, the module isn't enabled) at a date and a frame of a run with time
// (INT32_MIN: once the changes of the program have ended). The colors of the particles are those of the tables of the
// hours of the module (scnSky.h, mixed by the weather) unless the program sets them or stops the module from giving them
void SCNWeather_At(const SCNMap_State* state, const WEATHER_File* weather, const WEATHER_Date* date, int32_t frame,
    SCNWeather* out);
// The default parameters of the particles (0x0C2AFEE8): colors, sizes and velocities, of the near and far layers
void SCNWeather_Defaults(SCNWeather* out);

// An entry of a table of volumes of a program: its volume and its sphere. Returns false if it can't be read
bool SCNWeather_TableEntry(const BC_Program* program, const SCNMap_VolumeTable* table, uint32_t index, SCNMap_Volume* volume,
    float center[3], float* radius);
// The volumes without particles in the coordinates of the game, seen from a camera (position, unit direction it looks to
// and up, tangents of the half angles of the view): those that the program sets, or the enabled entry of each table of
// volumes nearest to the camera in x and z among those whose sphere is in view (0x0C1BDEC0 and 0x0C1BDFAE, the test of
// the view 0x0C093FF0). program: to read the tables (NULL: not read). Returns the number of volumes set in volumes
uint32_t SCNWeather_Volumes(const SCNMap_State* state, const BC_Program* program, const float camera[3],
    const float forward[3], const float up[3], float tanX, float tanY, SCNMap_Volume volumes[SCNMAP_VOLUMES]);
// Whether a point (game coordinates) is inside a volume
bool SCNWeather_Inside(const SCNMap_Volume* volume, float x, float y, float z);

#endif
