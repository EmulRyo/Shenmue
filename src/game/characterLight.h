#ifndef __CHARACTERLIGHT_H__
#define __CHARACTERLIGHT_H__

#include <stdbool.h>
#include <raylib.h>
#include "game/mapScene.h"
#include "render/mt5Render.h"
#include "scenario/scnMap.h"

// The light that the game gives to each character while it draws it (code at 0x0C145296 of 1ST_READ.BIN PAL): the light 31,
// off in most groups of lights, which it starts again (0x0C0EB8B4: intensity 1, whatever the group gives it), sets with the
// color and the mode of the character (0x0C1450E0, SCNMap_CharacterLight) and switches off after it

// Adds it to the lighting of a character (lighting, a copy of the one of the scene, with characterLights). pose has
// the world matrix of each node of its model (NULL: its rest pose), and transform places the model
void CharacterLight_Add(MT5Render_Lighting* lighting, const SCNMap_Light* light, const MT5Mesh* mesh, const Matrix* pose, Matrix transform,
    Camera3D camera);

// The light of the sun for the persons (0x1C9, CharacterSun; code at 0x0C0A4198): when the program switches it on for the
// player or for the others, the game draws them with the light 0 and their own light only, instead of the lights of the
// group, with the ambient light of the scene by CHARACTERLIGHT_SUN_AMBIENT. The light 0 is a mix of its own, which comes
// down from beyond the character towards the camera, and of the nearest lamp
#define CHARACTERLIGHT_SUN_AMBIENT      1.25f
#define CHARACTERLIGHT_SUN_INTENSITY    1.5f

// Whether a character has it in a state of the map (NULL: no)
bool CharacterLight_HasSun(const SCNMap_State* state, uint32_t character, bool human);
// Changes the lighting of a character placed at position (a copy of the one of the scene, with its lamps) to it. color and
// intensity are those of the light 0 (MapScene_SunColor)
void CharacterLight_Sun(MT5Render_Lighting* lighting, const float color[3], float intensity, Vector3 position, Camera3D camera);

#endif // __CHARACTERLIGHT_H__
