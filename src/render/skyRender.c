#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "formats/texture/spr.h"
#include "render/skyRender.h"

// The game draws quads on its screen of 640x480 pixels, so the angles are linear on the screen, not those of a perspective.
// p is the pixel from the center of that screen (the width stretched to the area, as the Steam version does in 16:9), and
// q the same one turned so that the vertical of the world is up (axis is that vertical on the screen). At the field of view
// of 60 degrees a quarter turn is 960 pixels; scale is the one of the field of view of the camera. With the camera at the
// angle 0, the left edge of a texture is at the left edge of the screen - 320 pixels from its center, 1/3 of the texture -
// and the horizon, 60 pixels above its bottom, at the center. v is 0 at the first row of the first texture and 1 at its
// last row (the textures are drawn upside down), then the band goes on over 1255.5 / 480 of that, repeated 9 times (the
// texture coordinates of its quad go to 9). The colors of the background go from the top of the band to the bottom of the
// first texture, or to the line 620 of the screen if it is above it: rise is how far the sky is moved down. The decoded
// textures have their rows from the last one (as OpenGL takes them), so the texture coordinate is 1 - v
static const char* const g_fragmentShader =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "uniform sampler2D texture0;\n"
    "uniform sampler2D band;\n"
    "uniform int hasBand;\n"
    "uniform vec2 axis;\n"
    "uniform vec2 scale;\n"
    "uniform float turn;\n"
    "uniform float rise;\n"
    "uniform vec2 rows;\n"
    "uniform vec3 below;\n"
    "uniform vec3 above;\n"
    "uniform vec4 backTop;\n"
    "uniform vec4 backBottom;\n"
    "uniform float alpha;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec2 p = vec2(fragTexCoord.x - 0.5, 0.5 - fragTexCoord.y) * vec2(640.0, 480.0);\n"
    "    vec2 q = vec2(p.x * axis.y - p.y * axis.x, dot(p, axis));\n"
    "    float u = 1.0 / 3.0 + turn + q.x / scale.x / 960.0;\n"
    "    float v = (60.0 + rise + q.y / scale.y) / 480.0;\n"
    "    vec3 color = below;\n"
    "    if (v >= 0.0 && v <= 1.0)\n"
    "        color = texture(texture0, vec2(u, 1.0 - clamp(v, 0.5 / rows.x, 1.0 - 0.5 / rows.x))).rgb;\n"
    "    else if (v > 1.0) {\n"
    "        float b = (v - 1.0) * 480.0 / 1255.5;\n"
    "        color = hasBand == 1 && b <= 1.0 ? texture(band, vec2(u, -b * 9.0)).rgb : above;\n"
    "    }\n"
    "    float top = 240.0 + (rise - 1435.5 - 240.0) * scale.y;\n"
    "    float bottom = max(240.0 + (rise + 300.0 - 240.0) * scale.y, 620.0);\n"
    "    float t = (bottom - (240.0 - q.y)) / (bottom - top);\n"
    "    if (t >= 0.0 && t <= 1.0) {\n"
    "        vec4 back = mix(backBottom, backTop, t);\n"
    "        color = mix(color, back.rgb, back.a);\n"
    "    }\n"
    "    finalColor = vec4(color, alpha);\n"
    "}\n";

void SkyRender_Init(SkyRender* sky) {
    memset(sky, 0, sizeof(*sky));
    sky->shader = LoadShaderFromMemory(NULL, g_fragmentShader);
    sky->axisLoc = GetShaderLocation(sky->shader, "axis");
    sky->scaleLoc = GetShaderLocation(sky->shader, "scale");
    sky->turnLoc = GetShaderLocation(sky->shader, "turn");
    sky->riseLoc = GetShaderLocation(sky->shader, "rise");
    sky->rowsLoc = GetShaderLocation(sky->shader, "rows");
    sky->belowLoc = GetShaderLocation(sky->shader, "below");
    sky->aboveLoc = GetShaderLocation(sky->shader, "above");
    sky->backTopLoc = GetShaderLocation(sky->shader, "backTop");
    sky->backBottomLoc = GetShaderLocation(sky->shader, "backBottom");
    sky->bandLoc = GetShaderLocation(sky->shader, "band");
    sky->hasBandLoc = GetShaderLocation(sky->shader, "hasBand");
    sky->alphaLoc = GetShaderLocation(sky->shader, "alpha");
}

void SkyRender_Unload(SkyRender* sky) {
    if (sky->texture.id > 0)
        UnloadTexture(sky->texture);
    if (sky->band.id > 0)
        UnloadTexture(sky->band);
    sky->texture = (Texture) { 0 };
    sky->band = (Texture) { 0 };
    sky->path[0] = '\0';
    sky->failed = false;
}

void SkyRender_Free(SkyRender* sky) {
    SkyRender_Unload(sky);
    if (sky->shader.id > 0 && sky->shader.id != rlGetShaderIdDefault())
        UnloadShader(sky->shader);
    memset(sky, 0, sizeof(*sky));
}

// The texture index of the file, with the colors of its first and its last pixels in the file (NULL to ignore them):
// the decoded rows start with the last one. id 0 if it can't be decoded
static Texture LoadSprTexture(const SPR_File* file, uint32_t index, float first[3], float last[3]) {
    uint32_t* pixels = NULL;
    uint16_t width = 0, height = 0;
    if (index >= file->count || !file->textures[index].pvr || !SPR_Decode(file, index, &width, &height, &pixels))
        return (Texture) { 0 };
    const uint8_t* firstPixel = (const uint8_t*)&pixels[(size_t)width * (height - 1)];
    const uint8_t* lastPixel = (const uint8_t*)&pixels[width - 1];
    for (int c = 0; c < 3; c++) {
        if (first != NULL)
            first[c] = firstPixel[c] / 255.0f;
        if (last != NULL)
            last[c] = lastPixel[c] / 255.0f;
    }
    Image image = { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture texture = LoadTextureFromImage(image);
    free(pixels);
    if (texture.id > 0) {
        SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
    }
    return texture;
}

bool SkyRender_Load(SkyRender* sky, const char* path) {
    if (strcmp(sky->path, path) == 0)
        return !sky->failed;
    SkyRender_Unload(sky);
    snprintf(sky->path, sizeof(sky->path), "%s", path);
    SPR_File file;
    if (SPR_Open(path, &file)) {
        uint32_t first = 0;
        while (first < file.count && !file.textures[first].pvr)
            first++;
        sky->texture = LoadSprTexture(&file, first, sky->below, sky->above);
        if (sky->texture.id > 0)
            sky->band = LoadSprTexture(&file, first + 1, NULL, sky->above);
        SPR_Close(&file);
    }
    sky->failed = sky->texture.id == 0;
    return !sky->failed;
}

// An ARGB color as red, green, blue and alpha
static void ColorValues(uint32_t color, float values[4]) {
    values[0] = ((color >> 16) & 0xFF) / 255.0f;
    values[1] = ((color >> 8) & 0xFF) / 255.0f;
    values[2] = (color & 0xFF) / 255.0f;
    values[3] = (color >> 24) / 255.0f;
}

void SkyRender_Draw(const SkyRender* sky, Camera3D camera, Rectangle area, float pitch, float yaw, uint32_t backTop,
    uint32_t backBottom, float alpha, const uint32_t* clear) {
    if (sky->texture.id == 0 || sky->shader.id == 0 || area.width <= 0.0f || area.height <= 0.0f)
        return;
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
    Vector3 up = Vector3CrossProduct(right, forward);
    // The vertical of the world on the screen (the game takes the roll of the camera)
    float length = sqrtf(right.y * right.y + up.y * up.y);
    float axis[2] = { length > 1e-6f ? right.y / length : 0.0f, length > 1e-6f ? up.y / length : 1.0f };
    // The scales: the 60 degrees, and the vertical angle that they give in 4:3, over those of the camera in 4:3
    float baseFovY = 2.0f * atanf(tanf(30.0f * DEG2RAD) * 0.75f) * RAD2DEG;
    float fovX = 2.0f * atanf(tanf(camera.fovy * 0.5f * DEG2RAD) / 0.75f) * RAD2DEG;
    float scale[2] = { 60.0f / fovX, baseFovY / camera.fovy };
    float turn = (atan2f(forward.x, -forward.z) * RAD2DEG + yaw) / 90.0f;
    turn -= floorf(turn);
    float rise = (atan2f(forward.y, sqrtf(forward.x * forward.x + forward.z * forward.z)) * RAD2DEG + pitch) * 480.0f / baseFovY;
    float rows[2] = { (float)sky->texture.height, sky->band.id > 0 ? (float)sky->band.height : 1.0f };
    int hasBand = sky->band.id > 0 ? 1 : 0;
    float top[4], bottom[4];
    ColorValues(backTop, top);
    ColorValues(backBottom, bottom);
    SetShaderValue(sky->shader, sky->axisLoc, axis, SHADER_UNIFORM_VEC2);
    SetShaderValue(sky->shader, sky->scaleLoc, scale, SHADER_UNIFORM_VEC2);
    SetShaderValue(sky->shader, sky->turnLoc, &turn, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sky->shader, sky->riseLoc, &rise, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sky->shader, sky->rowsLoc, rows, SHADER_UNIFORM_VEC2);
    float below[4];
    if (clear != NULL)
        ColorValues(*clear, below);
    SetShaderValue(sky->shader, sky->belowLoc, clear != NULL ? below : sky->below, SHADER_UNIFORM_VEC3);
    SetShaderValue(sky->shader, sky->alphaLoc, &alpha, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sky->shader, sky->aboveLoc, sky->above, SHADER_UNIFORM_VEC3);
    SetShaderValue(sky->shader, sky->backTopLoc, top, SHADER_UNIFORM_VEC4);
    SetShaderValue(sky->shader, sky->backBottomLoc, bottom, SHADER_UNIFORM_VEC4);
    SetShaderValue(sky->shader, sky->hasBandLoc, &hasBand, SHADER_UNIFORM_INT);
    BeginShaderMode(sky->shader);
    if (hasBand)
        SetShaderValueTexture(sky->shader, sky->bandLoc, sky->band);
    DrawTexturePro(sky->texture, (Rectangle) { 0.0f, 0.0f, (float)sky->texture.width, (float)sky->texture.height }, area,
        (Vector2) { 0.0f, 0.0f }, 0.0f, WHITE);
    EndShaderMode();
}
