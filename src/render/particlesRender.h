#ifndef __PARTICLESRENDER_H__
#define __PARTICLESRENDER_H__

#include <raylib.h>
#include "game/particles.h"

// The living particles of the emitters shown (game/particles.h), as the library of the game draws them (0x0C1ED6C0):
// squares facing the camera, of the size of the emitter times the scale of the particle, in the color of the emitter
// (alpha, R, G, B) modulated by a texture of 16 x 16 texels made by the game (0x0C0B9040), all 0x7FFF (white, alpha
// 7 / 15 in ARGB 4444), blended over the scene by their alpha.
// The puffs of Smoke (0x100) are turned by their angle, of the width and the height of the emitter times their scale, in
// the color of the emitter with their own alpha, over a cloud of 16 x 16 texels that the game makes with the operations
// 11 and 12 (the object PUFY, 0x0C1C9040): a spectrum of 8 x 8 amplitudes (0x0C1C9100: 100 / r^s on the axes, 25 / r^s
// inside, s = (11 * 10 / 255 - 2) / 2, times 12 * 100 / 255) with random phases (0x0C1C9710). How the game turns it into
// texels isn't known: here the spectrum is summed into a cloud, faded towards the border of the square.
// The spray of a surface of water (e.g. shibu.pvr at the bow of the ship that leaves the harbor of scene/03/mend) is
// drawn in the frame of the surface, over its texture
void ParticlesRender_Draw(const Particles* particles, const SCNMap_State* state, Camera3D camera);

#endif
