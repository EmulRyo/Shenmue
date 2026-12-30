#ifndef __SHADOWRENDER_H__
#define __SHADOWRENDER_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "render/fog.h"

// Drawing of the shadows of the characters over what is already drawn, in a 3D mode, with the stencil of the scene buffer
// (sceneBuffer.h): each pixel is darkened once, whatever the shadows and the lights over it. The bit 0x80 marks the pixels
// that aren't darkened (more), the others count the faces of a volume. Nothing is drawn if there is no scene buffer

// Before drawing the opaque models: whether the ones that follow are left out of the volumes, as the game leaves the
// persons, until ShadowRender_EndMarks
void ShadowRender_Mark(bool unshadowed);
void ShadowRender_EndMarks(void);
// Darkens what is inside of closed volumes: their triangles, counter-clockwise from outside, in world space. opacity: how much
// (0.5: to half). depth: that of the shadow from the camera, for its fog
void ShadowRender_DrawVolume(const Vector3* vertices, uint32_t count, float opacity, const Fog_Settings* fog, float depth);
// Draws black triangles, of any side, as a single silhouette
void ShadowRender_DrawFlat(const Vector3* vertices, uint32_t count, float opacity, const Fog_Settings* fog);

#endif
