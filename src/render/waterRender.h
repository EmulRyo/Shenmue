#ifndef __WATERRENDER_H__
#define __WATERRENDER_H__

#include <stdbool.h>
#include <raylib.h>
#include "game/waterWaves.h"
#include "render/fog.h"
#include "scenario/scnDisplay.h"

// Drawing of the surface of water that a program creates with the module 0x163 (scnDisplay.h, e.g. the pond of the
// garden of scene/01/op00, the sea of the harbor of scene/03/ma00): tiles of its model, a grid of 17 by 17 points
// spaced by its scale (trsea025.mt6 and grid025.bin by 0.25, TRSEA4.MT6 by 4), the first one centered on its position
// and the others around it as the program gives them, with its texture (e.g. trlake1.pvr) on each tile, moved slowly.
// The points of every tile take the heights and the colors of the waves (waterWaves.h). The surface, its foam and its wake
// take the fog of the scene: the game makes their polygons (0x0C1C9A80) with the fog bits of the TSP at 0, as the models

#define WATERRENDER_TILES   64      // At most around the first tile, along each direction
#define WATERRENDER_POINTS  17      // Per side of the grid of a tile

typedef struct {
    Texture     texture;            // id 0 if none
    char        path[1024];         // Of the texture loaded, or of the last one that failed
    bool        failed;
} WaterRender;

void WaterRender_Free(WaterRender* render);
// Loads the texture, unless it is the one loaded. Returns false if it can't be loaded
bool WaterRender_Load(WaterRender* render, const char* path);
// Draws the surface in a 3D mode, after the opaque models, with the points of its waves at a frame of the game and the
// fog of the scene (NULL for none, also in the next functions)
void WaterRender_Draw(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid, float frame,
    const Fog_Settings* fog);
// Draws the foam over the tile at the position of the surface (render: its texture, e.g. SIRANAMI.PVR), on its waves,
// white with the alpha of the points of its grid (SCNMap_FoamAlpha), in two layers that slide from the operation 401
// (updates: the frames since it, counting its own)
void WaterRender_DrawFoam(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid,
    const uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS], float updates, const Fog_Settings* fog);
// Draws the wake behind a ship (render: its texture, e.g. siranami.pvr), white on the waves of the surface with the
// alpha of the points of each layer (layers of 17 x 17 bytes, rows from the front to the back, each from X = 8 scale
// down), a tile per layer from the offset of the surface back along Z, its texture shifted at a frame of the game
void WaterRender_DrawWake(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid,
    const uint8_t* alpha, uint32_t layers, float frame, const Fog_Settings* fog);

#endif
