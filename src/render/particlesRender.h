#ifndef __PARTICLESRENDER_H__
#define __PARTICLESRENDER_H__

#include <raylib.h>
#include "game/particles.h"

// The living particles of the emitters shown (game/particles.h), as the library of the game draws them (0x0C1ED6C0):
// squares facing the camera, of the size of the emitter times the scale of the particle, in the color of the emitter
// (alpha, R, G, B) modulated by a texture of 16 x 16 texels made by the game (0x0C0B9040), all 0x7FFF (white, alpha
// 7 / 15 in ARGB 4444), blended over the scene by their alpha
void ParticlesRender_Draw(const Particles* particles, const SCNMap_State* state, Camera3D camera);

#endif
