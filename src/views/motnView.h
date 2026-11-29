#ifndef __MOTNVIEW_H__
#define __MOTNVIEW_H__

#include <stdbool.h>
#include <raylib.h>
#include "views/views.h"

// Player of the motions of a MOTN file on the body of a character. The files don't say which character a motion is
// for: the body is one of the models (MT5/CHRM) of the folder of the file, or Ryo (model/chara/ykb_m.mt5 of the scene,
// or of the first scene found from the root of the game files for a file outside the scenes, e.g. motion/motion.bin)
// for his motions (AKI_*) and when the folder has none. Any other model can be loaded by hand from the toolbar

bool MOTNView_Open(const char* filepath);
void MOTNView_Close(void);
bool MOTNView_IsOpen(void);
// Handles the camera, the tree of the motions and models and the timeline, and draws them inside area
void MOTNView_Draw(Rectangle area);
void MOTNView_Status(ViewStatus* status);
void MOTNView_Toolbar(void);
// Whether a model is loaded to export
bool MOTNView_CanExport(void);
// Asks where to export the model (glTF binary) with its skeleton and, if it is a body, with every motion of the file
// that can pose it as an animation (see MT5Export_Save)
void MOTNView_ExportDialog(void);

// The view, for views.c
extern const View MOTNView_View;

#endif
