#ifndef __CUTSCENEBORDER_H__
#define __CUTSCENEBORDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// The border of the memories that the programs put over the screen (Border, 0x156, scnCutscene.h), as the game draws it
// (0x0C17FA50 of 1ST_READ.BIN): a texture of sprite/memories.spr at the four corners of the screen, mirrored

#define CUTSCENEBORDER_TEXTURES 18

// Of a player (zeroed before the first use): the textures, loaded when the border is first drawn
typedef struct {
    bool        read;       // Tried, found or not
    Texture     textures[CUTSCENEBORDER_TEXTURES];
} CutsceneBorder;

struct CutscenePlayer;

// Draws the border at a frame of the program over a view, stretched to it (the screen of the game is 4:3)
void CutsceneBorder_Draw(struct CutscenePlayer* player, uint32_t frame, Rectangle view);
void CutsceneBorder_Free(CutsceneBorder* border);

#endif
