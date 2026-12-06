#ifndef __MT5VIEW_H__
#define __MT5VIEW_H__

#include <stdbool.h>
#include <raylib.h>
#include "views/views.h"

// 3D viewer of MT5/CHRM models. The textures of CHRM files are searched in the folder of the model, where the PKF of
// the scene is extracted (tex_<index>_<texture ID>.pvr files)

// Loads a model to show it, replacing the current one, with the same options (wireframe, back faces, fly mode). Returns
// false if the file is not a valid model
bool MT5View_Open(const char* filepath);
// The same with the model of a character of the folder of a scene (e.g. .../scene/01), found as the cutscenes find it
// (cutscene/cutscenePlayer.h, CutsceneModels_Human). Returns false if it has none
bool MT5View_OpenCharacter(const char* sceneFolder, const char* id);
// Frames the head and the shoulders of the open model, from its front (a portrait). Returns false if none is open
bool MT5View_Portrait(void);
void MT5View_Close(void);
bool MT5View_IsOpen(void);
// Handles the camera input (left drag: rotate, right/middle drag: pan, wheel: zoom, R: reset, W: wireframe, C: draw the
// back faces) and the animation frames (space: play/pause, left/right: previous/next frame), and draws the model inside
// area
void MT5View_Draw(Rectangle area);
// Fills the texts of the status bar
void MT5View_Status(ViewStatus* status);
// Adds its actions to the toolbar
void MT5View_Toolbar(void);
// Asks where to export the model as shown (glTF binary or OBJ, see MT5Export_Save), at the current animation frame,
// suggesting a name from the model and the folder and format of the last export (or the folder of the model)
void MT5View_ExportDialog(void);

// The view, for views.c
extern const View MT5View_View;

#endif
