#ifndef __FOG_H__
#define __FOG_H__

#include <stdbool.h>
#include <raylib.h>

// The fog of the game, from a start, an end, a density and a color, as the vertex shaders of the Steam version compute it
// (uniforms set at 0x14026CF70 and 0x140250FB0 of Shenmue.exe). They redo the fog table that the Dreamcast version
// fills (0x0C0BEC2C in 1ST_READ.BIN PAL), of 128 entries, 16 for each doubling of the depth, but look in it for the depth
// from the start, scaled to go from 0 to the end (1 to 256 at most), instead of the end divided by the depth:
// - The last entry has the whole fog, and the entries go down linearly to none at the first one, or, when the start is
//   over 1 / 256 of the end, as many entries before the last one as from the end to the start
// - The fog is computed at the vertices, and multiplied by the density without limit: over 1 the color goes past the
//   one of the fog (e.g. the far sea of the ending of scene/03/mend, of density 1.3, lighter than its fog)
// - A black fog isn't drawn

typedef struct {
    bool        on;
    float       nearDistance;
    float       farDistance;
    float       density;
    float       color[3];
    float       scale;              // What the depth is scaled to, 0 for farDistance
} Fog_Settings;

// The GLSL of the vertex shaders: the part of the fog at a depth from the camera, with the uniform "fog", the values of
// Fog_Values. It must be interpolated between the vertices
#define FOG_GLSL_VERTEX \
    "uniform vec4 fog;\n" \
    "float fogPart(float depth) {\n" \
    "    if (fog.w <= 0.0) return 0.0;\n" \
    "    float scaled = clamp((depth - fog.x) * fog.y, 1.0, 255.9999);\n" \
    "    float doublings = floor(log2(scaled));\n" \
    "    float entry = 16.0 * (doublings + scaled / exp2(doublings) - 1.0);\n" \
    "    return clamp((fog.z - 127.0 + entry) / fog.z, 0.0, 1.0) * fog.w;\n" \
    "}\n"
// The GLSL of the fragment shaders: the color with a part of the fog, with the uniform "fogColor"
#define FOG_GLSL_FRAGMENT \
    "uniform vec3 fogColor;\n" \
    "vec3 fogged(vec3 color, float part) {\n" \
    "    return clamp(color * (1.0 - part) + fogColor * part, 0.0, 1.0);\n" \
    "}\n"

// The uniform "fog": the start, the scale of the depth, the entries of the table with fog and the density, all 0 without
// fog (NULL, off or black)
void Fog_Values(const Fog_Settings* fog, float values[4]);
// The part of the fog at a depth, as the shaders compute it: 0 for none, 1 for its color alone, more past it
float Fog_Part(const Fog_Settings* fog, float depth);

// Between both, what is drawn with the batch of rlgl (in world coordinates, in a 3D mode) takes the fog.
// offset: for a color added to the one drawn before (additive blending), which the fog only fades
void Fog_Begin(const Fog_Settings* fog, bool offset);
void Fog_End(void);

#endif
