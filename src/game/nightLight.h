#ifndef __NIGHTLIGHT_H__
#define __NIGHTLIGHT_H__

#include <stdbool.h>
#include <raylib.h>
#include "game/mapScene.h"
#include "render/mt5Render.h"
#include "scenario/scnMap.h"

// The night of the exteriors of the cutscenes, lit by the lamps of a group of lights (LGHT) of mode 3 that the program
// chooses with LightGroup. The game lights every frame the characters, and the map if its lamps aren't baked, with the
// lamps nearest to the camera (0x0C0EBB20), over the ambient light of the weather module, or that of the group if the
// module doesn't set it. The program can also bake the lamps in the MAP models (0x170): every lamp of the group with the
// bit 8 of its flags is added once to their vertices, over the ambient light of the group, and no other light is added to
// them later. As the lights of the shader are also computed by vertex, the baked models are drawn with all those lamps
#define NIGHTLIGHT_LAMPS    16      // Lit at the same time
#define NIGHTLIGHT_DISTANCE 60.0f   // From the camera to a lamp lit

typedef struct {
    uint32_t            capacity;
    MT5Render_Light*    lamps;      // Those of the group baked in the map
    uint16_t*           ids;
    MT5Render_Light     nearest[NIGHTLIGHT_LAMPS];
    MT5Render_Lighting  lighting;   // Of the characters and of what isn't baked
    MT5Render_Lighting  baked;
} NightLight;

// Fills the lights of a state of the map seen from a point. Returns false if it isn't a night lit by lamps: a group of an
// interior, the light of the sun in its place, or no call to LightGroup (scene/01/jomo)
bool NightLight_Fill(NightLight* night, MapScene* scene, const SCNMap_State* state, Vector3 camera);
void NightLight_Free(NightLight* night);

#endif // __NIGHTLIGHT_H__
