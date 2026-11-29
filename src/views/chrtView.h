#ifndef __CHRTVIEW_H__
#define __CHRTVIEW_H__

#include <stdbool.h>
#include <raylib.h>
#include "views/views.h"

// 3D view of the characters and objects of a CHRT script, each one with its model at its position and angle. The
// models are searched in the folder of the script (<name>.chrm or <name>.mt5), where the IPAC block that contains it
// is extracted, and their textures as in the MT5 viewer

// Loads a script and its models, replacing the current one, with the same options (labels, sleeping characters,
// wireframe, back faces, fly mode). Returns false if the script can't be loaded
bool CHRTView_Open(const char* filepath);
void CHRTView_Close(void);
bool CHRTView_IsOpen(void);
// Handles the input (left drag: rotate, right/middle drag: pan, wheel: zoom, R: reset, Tab/Shift+Tab or click on a
// label: look at the next/previous character, L: labels, S: sleeping characters, W: wireframe, C: back faces) and draws
// the scene inside area
void CHRTView_Draw(Rectangle area);
// Fills the texts of the status bar
void CHRTView_Status(ViewStatus* status);
// Adds its actions to the toolbar
void CHRTView_Toolbar(void);

// The view, for views.c
extern const View CHRTView_View;

#endif
