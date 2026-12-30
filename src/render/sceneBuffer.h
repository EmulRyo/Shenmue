#ifndef __SCENEBUFFER_H__
#define __SCENEBUFFER_H__

#include <stdbool.h>
#include <raylib.h>

// The framebuffer where the views draw their scene, then copied to the window: its depth is a 32-bit float one, with 1 at
// the near plane and 0 at the far one (reversed), as in the PC version of the game. The floats are the densest near 0,
// where the far objects are, so the layers that the models have less than a millimeter apart (e.g. the letters of the
// signs of the shops) don't flicker from afar, as they do with the 24-bit depth of the window. It is multisampled for the
// antialiasing of what the views draw, and the window isn't.

// Starts drawing in it, cleared to the color, at the size of the window. If it can't be created, the scene is drawn in the
// window
void SceneBuffer_Begin(Color background);
// Copies it to the window, where the rest is drawn
void SceneBuffer_End(void);
// Between them, begins drawing in 3D with the perspective of the half angles whose tangents are right and top: sets the
// projection of rlgl and the depth test
void SceneBuffer_Begin3D(double right, double top, double nearPlane, double farPlane);
void SceneBuffer_End3D(void); // After EndMode3D
// Keeps a copy of the depth of a part of the viewport, and writes it back. area: its left, bottom, right and top, from -1 to
// 1 as in the clip space (NULL: all of it, much slower: about half a millisecond each copy in a big window). Save returns
// false if there is no scene buffer
bool SceneBuffer_SaveDepth(const float area[4]);
void SceneBuffer_RestoreDepth(void);
// Whether the next ones have a stencil of 8 bits, for the shadows (shadowRender.h). Only when it is needed: with it a frame
// takes about a millisecond more
void SceneBuffer_SetStencil(bool stencil);
// Between Begin and End, it has the stencil, 0 at the start
bool SceneBuffer_HasStencil(void);
void SceneBuffer_Unload(void);

#endif
