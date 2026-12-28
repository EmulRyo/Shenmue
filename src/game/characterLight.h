#ifndef __CHARACTERLIGHT_H__
#define __CHARACTERLIGHT_H__

#include <stdbool.h>
#include <raylib.h>
#include "render/mt5Render.h"
#include "scenario/scnMap.h"

// The light that the game gives to each character while it draws it (code at 0x0C145296 of 1ST_READ.BIN PAL): the light 31,
// off in most groups of lights, which it starts again (0x0C0EB8B4: intensity 1, whatever the group gives it), sets with the
// color and the mode of the character (0x0C1450E0, SCNMap_CharacterLight) and switches off after it

// Adds it to the lighting of a character (lighting, a copy of the one of the scene, with characterLights). pose has
// the world matrix of each node of its model (NULL: its rest pose), and transform places the model
void CharacterLight_Add(MT5Render_Lighting* lighting, const SCNMap_Light* light, const MT5Mesh* mesh, const Matrix* pose, Matrix transform,
    Camera3D camera);

#endif // __CHARACTERLIGHT_H__
