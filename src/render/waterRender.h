#ifndef __WATERRENDER_H__
#define __WATERRENDER_H__

#include <stdbool.h>
#include <raylib.h>
#include "scenario/scnDisplay.h"

// Drawing of the surface of water that a program creates with the module 0x163 (scnDisplay.h, e.g. the pond of the
// garden of scene/01/op00, the sea of the harbor of scene/03/ma00): flat tiles of the side of its model, a grid of 17
// by 17 points spaced by its scale (trsea025.mt6 and grid025.bin by 0.25, TRSEA4.MT6 by 4), the first one centered on
// its position and the others around it as the program gives them, with its texture (e.g. trlake1.pvr, translucent)
// on each tile, tinted by the red, green and blue of its color, and moved slowly. The game makes waves on the grid and
// draws textures that it generates every frame: not done here

#define WATERRENDER_TILES   64      // At most around the first tile, along each direction
#define WATERRENDER_POINTS  17      // Per side of the grid of a tile
#define WATERRENDER_SCROLL  0.0004f // Of the texture, in tiles per frame of the game (1/30 s)

typedef struct {
    Texture     texture;            // id 0 if none
    char        path[1024];         // Of the texture loaded, or of the last one that failed
    bool        failed;
} WaterRender;

void WaterRender_Free(WaterRender* render);
// Loads the texture, unless it is the one loaded. Returns false if it can't be loaded
bool WaterRender_Load(WaterRender* render, const char* path);
// Draws the surface in a 3D mode, after the opaque models, at a frame of the game
void WaterRender_Draw(const WaterRender* render, const SCNDisplay_Water* water, float frame);

#endif
