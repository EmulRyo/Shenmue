#ifndef __SKYRENDER_H__
#define __SKYRENDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// Drawing of the sky of the maps behind them: the textures of a SCROLLnn.SPR file as the game places them on its screen of
// 640x480 pixels (0x0C09A31C in 1ST_READ.BIN PAL, with the quads of the table at 0x0C28F4B8), scaled by the field of view.
// The angles are linear on the screen. The first texture is repeated every 90 degrees around the vertical axis (960 pixels
// with a field of view of 60 degrees), upside down (its first row at the bottom), over 480 pixels high, that is 46.8
// degrees, its first row 60 pixels (5.9 degrees) below the horizon. The second texture of the files with two (a band of
// clouds or stars) goes on above it, over 1255.5 pixels, repeated 9 times, upside down too. Below the first texture, the
// color of its first pixel fills the screen, as the game clears it with; above the textures, the color of the last pixel
// of the top one (the game keeps it, but clears with the first one). The game draws over them a quad with the 4 colors of
// the background at its corners (0 and 1 at the top, 2 and 3 at the bottom), a gradient with their alpha: from the top of
// the band, whether there is one or not, to the bottom of the first texture or the line 620 of the screen

typedef struct {
    Shader      shader;
    int         axisLoc;
    int         scaleLoc;
    int         turnLoc;
    int         riseLoc;
    int         rowsLoc;
    int         belowLoc;
    int         aboveLoc;
    int         backTopLoc;
    int         backBottomLoc;
    int         bandLoc;
    int         hasBandLoc;
    int         alphaLoc;
    Texture     texture;        // id 0 if none is loaded
    Texture     band;           // The second texture, id 0 if none
    float       below[3];       // Color of the first pixel of the first texture
    float       above[3];       // Color of the last pixel of the top texture
    char        path[1024];     // Of the file loaded, or of the last one that failed
    bool        failed;
} SkyRender;

void SkyRender_Init(SkyRender* sky);
void SkyRender_Free(SkyRender* sky);
// Loads the textures of an SPR file, unless it is the one loaded. Returns false if the first one can't be loaded (the sky
// is then empty)
bool SkyRender_Load(SkyRender* sky, const char* path);
void SkyRender_Unload(SkyRender* sky);
// Draws the sky seen from the camera in area (pixels of the screen, with the aspect ratio of the camera), in 2D: before
// the scene. pitch and yaw (degrees) are added to the angles of the camera: from the horizon (the SCOF chunk of the map or
// the operation 4 of ScrollSprite: negative values raise the sky) and around the vertical axis (its operation 5).
// backTop and backBottom are the ARGB colors of the background at the top and the bottom (alpha 0: none). alpha: the opacity of the sky over what is drawn before it (1, or that of
// the sky that appears in a crossfade). clear: the color the screen is cleared with instead of the first pixel of the
// texture (RGB, the high byte ignored), NULL for none
void SkyRender_Draw(const SkyRender* sky, Camera3D camera, Rectangle area, float pitch, float yaw,
    uint32_t backTop, uint32_t backBottom, float alpha, const uint32_t* clear);

#endif
