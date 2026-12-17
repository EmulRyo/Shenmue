#ifndef __WATERWAVES_H__
#define __WATERWAVES_H__

#include <stdbool.h>
#include <stdint.h>
#include "scenario/scnMap.h"

// The waves of a surface of water of the module 0x163 (scnMap.h), as the game computes them every frame for the 17 x 17
// points of its grid (0x0C1C9800 to 0x0C1CB630): 8 x 8 waves give the spectrum, whose inverse Fourier transform gives
// the heights of the points, then the normal of the grid at each point and the light give its color.
// The rows of the grid go along X and its columns along Z: the point (row, column) of a tile is at X = (8 - row) scale
// and Z = (8 - column) scale from its center, as the points of its model (TRSEA4.MT6).
// The phases start at random in the game (from the generator shared by the whole game): here from its first numbers

#define WATERWAVES_SIDE     17      // Points per side of the grid
#define WATERWAVES_POINTS   (WATERWAVES_SIDE * WATERWAVES_SIDE)
#define WATERWAVES_COUNT    8       // Waves per side of the spectrum

typedef struct {
    float       amplitude[WATERWAVES_COUNT * WATERWAVES_COUNT];
    float       phase[WATERWAVES_COUNT * WATERWAVES_COUNT][2];  // At the frame 0
    float       speed[WATERWAVES_COUNT * WATERWAVES_COUNT][2];
    float       real[WATERWAVES_POINTS], imaginary[WATERWAVES_POINTS]; // The spectrum, then the heights (real part)
    int32_t     frame;      // Of the heights, INT32_MIN if none
} WaterWaves;

// The points of the grid at a frame: their height, their color and their offset color (added after the texture)
typedef struct {
    float       height[WATERWAVES_POINTS];
    uint8_t     color[WATERWAVES_POINTS][3];    // Red, green, blue
    uint8_t     offset[WATERWAVES_POINTS][3];
    bool        hasOffset;  // Some offset color isn't black
} WaterWaves_Grid;

// The waves of the surface; speeds: the 64 pairs of its file of speeds (water->speedFile), NULL if none
void WaterWaves_Init(WaterWaves* waves, const SCNMap_Water* water, const float* speeds);
// The heights of the points at a frame of the game (30 per second), as rows of WATERWAVES_SIDE
const float* WaterWaves_Heights(WaterWaves* waves, int32_t frame);
// The height of the waves at a point in the frame of the tiles of the surface (X and Z from its position, before its
// angle), between the 4 points of the grid around it. How the game finds it (0x0C18A7FC, through the tile that holds
// the point and 0x0C18A90C) isn't known in detail
float WaterWaves_HeightAt(const float* heights, const SCNMap_Water* water, float x, float z);
// The points at a frame of the game (30 per second), lit by the ambient color (red, green, blue; NULL: white) and by the
// light of the surface (else from above)
void WaterWaves_Compute(WaterWaves* waves, const SCNMap_Water* water, int32_t frame, const float ambient[3],
    WaterWaves_Grid* grid);

#endif
