#ifndef __WEATHERRENDER_H__
#define __WEATHERRENDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "scenario/scnWeather.h"

// Drawing of the rain and the snowfall of the weather module of the game (scnWeather.h) around the camera: layers of
// particles in boxes centered on the camera, which keep their particles in them by wrapping them around as the camera
// moves, as the game draws them in its layers (objects RINP and SNWP): the rain in boxes of sides 2.8 and 6 times twice
// the tangent of half the horizontal field of view (of the 4:3 screen), the snowfall in spheres of radii 2.8 and 7.8
// times 1.5 that tangent (0x0C1C27C2, 0x0C1C2938; here the flakes of boxes around them, drawn in them). The game creates
// in each the density (1.5 for the rain, 1.15 for the snowfall, 0x0C1BC332, or that of the program) times the volume:
// the cube of the side, times 0.4727 for the farther rain; 2.7 pi and 1.1 pi times the cube of the radius for the
// snowfall (0x0C1BFE10), at most 1100 drops and 3000 flakes. The fixed boxes of the program (objects GBLS) have the
// density times their volume (0x0C1C0AA8, 0x0C1C0B76), with the parameters of the near layers. The number drawn is that times the level (how the level acts isn't known). Each particle moves by its velocity every frame of the game (1/30 s), plus a random part chosen
// when it appears. The drops are lines along their velocity, of the length of the game, the flakes squares of the
// texture sprite/w_snow.pvr facing the camera; neither is drawn inside the volumes without particles. The ripples of the
// rain on the ground (w_hamon.pvr) aren't drawn: their height needs the ground of the map

typedef enum {
    WEATHERRENDER_RAIN_NEAR,
    WEATHERRENDER_RAIN_FAR,
    WEATHERRENDER_SNOW_NEAR,
    WEATHERRENDER_SNOW_FAR,
    WEATHERRENDER_LAYERS,
} WeatherRender_Layer;

typedef struct {
    float       position[3];    // In the scene (the coordinates of the game)
    float       random[3];      // -0.5 to 0.5: the part of the random velocity of the layer added to the particle
} WeatherRender_Particle;

// The particles of a fixed box of the program (0x178 6), spread in it and wrapped around in it
typedef struct {
    SCNMap_Area area;                           // Handle 0: free
    WeatherRender_Particle* particles[2];       // Of the rain and of the snowfall
    uint32_t    counts[2];                      // Allocated
} WeatherRender_Box;

typedef struct {
    WeatherRender_Particle* particles[WEATHERRENDER_LAYERS];
    uint32_t    counts[WEATHERRENDER_LAYERS];   // Allocated (the most the game creates)
    float       halfSizes[WEATHERRENDER_LAYERS];// Of the boxes, from the field of view of the last camera drawn
    bool        placed;                         // The particles are spread in the boxes of the camera
    WeatherRender_Box boxes[SCNMAP_AREAS];
    Texture     snow;                           // w_snow.pvr, id 0 if none
    char        snowPath[1024];                 // Of the texture loaded, or of the last one that failed
    bool        snowFailed;
    uint32_t    seed;
} WeatherRender;

void WeatherRender_Init(WeatherRender* render);
void WeatherRender_Free(WeatherRender* render);
// Loads the texture of the flakes, unless it is the one loaded. Returns false if it can't be loaded
bool WeatherRender_LoadSnow(WeatherRender* render, const char* path);
// Moves the particles by a number of frames of the game (1/30 s each) with the velocities of the weather
void WeatherRender_Update(WeatherRender* render, const SCNWeather* weather, float frames);
// Draws the particles in a 3D mode, seen from camera, outside the volumes (count of them, in game coordinates)
void WeatherRender_Draw(WeatherRender* render, Camera3D camera, const SCNWeather* weather, const SCNMap_Volume* volumes,
    uint32_t volumeCount);

#endif
