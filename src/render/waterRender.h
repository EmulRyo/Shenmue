#ifndef __WATERRENDER_H__
#define __WATERRENDER_H__

#include <stdbool.h>
#include <raylib.h>
#include "scenario/scnDisplay.h"

// Drawing of the surface of water that a program creates with the module 0x163 (scnDisplay.h, e.g. the pond of the
// garden of scene/01/op00, the sea of the harbor of scene/03/ma00): a flat surface centered on its position, of
// WATERRENDER_TILES by WATERRENDER_TILES tiles of the side of its model, a grid of 17 by 17 points spaced by its scale
// (trsea025.mt6 and grid025.bin by 0.25, TRSEA4.MT6 by 4), with its texture (e.g. trlake1.pvr, translucent) repeated
// on each tile, tinted by the red, green and blue of its color, and moved slowly. The map hides it where its ground is
// above it. The game makes waves on the grid and draws textures that it generates every frame: not done here

#define WATERRENDER_TILES   8       // Per side (the table of 8 by 8 of the module, 0x0C18B958)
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
