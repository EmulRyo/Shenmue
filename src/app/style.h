#ifndef __STYLE_H__
#define __STYLE_H__

#include <raylib.h>

// The font of the texts that the views draw with raylib, the one of the panels, loaded at the pixels of the screen

// Loads the font, scaled by the DPI of the window
void Style_Init(void);
// Reloads the font if the DPI of the window has changed (moved to another monitor)
void Style_Update(void);
void Style_Shutdown(void);
// Drawn at STYLE_FONT_SIZE logical pixels, without spacing
Font Style_Font(void);
#define STYLE_FONT_SIZE 16.0f

#endif
