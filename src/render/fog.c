#include <math.h>
#include <string.h>
#include "render/fog.h"

#define FOG_ENTRIES     128 // Of the table, 16 for each doubling of the depth

void Fog_Values(const Fog_Settings* fog, float values[4]) {
    memset(values, 0, 4 * sizeof(float));
    if (fog == NULL || !fog->on || !(fog->farDistance > fog->nearDistance) || !(fog->farDistance > 0.0f) ||
        (fog->color[0] == 0.0f && fog->color[1] == 0.0f && fog->color[2] == 0.0f))
        return;
    // The scale as the register of the hardware keeps it, with a mantissa of 8 bits
    int exponent;
    float mantissa = frexpf(fog->scale > 0.0f ? fog->scale : fog->farDistance, &exponent);
    float scale = ldexpf(floorf(mantissa * 256.0f), exponent - 8);
    values[0] = fog->nearDistance;
    values[1] = scale / (fog->farDistance - fog->nearDistance);
    values[2] = FOG_ENTRIES;
    if (fog->nearDistance > fog->farDistance / 256.0f) {
        // The entries from the end to the start
        mantissa = frexpf(fog->farDistance / fog->nearDistance, &exponent);
        int entries = ((exponent - 1) * 16) | ((int)(mantissa * 32.0f) - 16);
        values[2] = entries > 0 ? (float)entries : 0.001f;
    }
    values[3] = fog->density;
}

float Fog_Part(const Fog_Settings* fog, float depth) {
    float values[4];
    Fog_Values(fog, values);
    if (values[3] <= 0.0f)
        return 0.0f;
    float scaled = fminf(fmaxf((depth - values[0]) * values[1], 1.0f), 255.9999f);
    float doublings = floorf(log2f(scaled));
    float entry = 16.0f * (doublings + scaled / exp2f(doublings) - 1.0f);
    return fminf(fmaxf((values[2] - 127.0f + entry) / values[2], 0.0f), 1.0f) * values[3];
}

// The default attributes of raylib; the W of the clip position is the depth from the camera
static const char* g_vertexShader =
    "#version 330\n"
    "in vec3 vertexPosition;\n"
    "in vec2 vertexTexCoord;\n"
    "in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec2 fragTexCoord;\n"
    "out vec4 fragColor;\n"
    "out float fragFog;\n"
    FOG_GLSL_VERTEX
    "void main() {\n"
    "    fragTexCoord = vertexTexCoord;\n"
    "    fragColor = vertexColor;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "    fragFog = fogPart(gl_Position.w);\n"
    "}\n";

static const char* g_fragmentShader =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "in vec4 fragColor;\n"
    "in float fragFog;\n"
    "uniform sampler2D texture0;\n"
    "uniform vec4 colDiffuse;\n"
    FOG_GLSL_FRAGMENT
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec4 color = texture(texture0, fragTexCoord) * fragColor * colDiffuse;\n"
    "    finalColor = vec4(fogged(color.rgb, fragFog), color.a);\n"
    "}\n";

void Fog_Begin(const Fog_Settings* fog, bool offset) {
    static Shader s_shader;             // Kept until the end of the application
    static int s_fogLoc, s_colorLoc;
    if (s_shader.id == 0) {
        s_shader = LoadShaderFromMemory(g_vertexShader, g_fragmentShader);
        s_fogLoc = GetShaderLocation(s_shader, "fog");
        s_colorLoc = GetShaderLocation(s_shader, "fogColor");
    }
    float values[4], color[3] = { 0.0f, 0.0f, 0.0f };
    Fog_Values(fog, values);
    if (fog != NULL && !offset)
        memcpy(color, fog->color, sizeof(color));
    SetShaderValue(s_shader, s_fogLoc, values, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_shader, s_colorLoc, color, SHADER_UNIFORM_VEC3);
    BeginShaderMode(s_shader);
}

void Fog_End(void) {
    EndShaderMode();
}
