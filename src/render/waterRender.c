#include <math.h>
#include <stdio.h>
#include <string.h>
#include "render/waterRender.h"
#include <rlgl.h>
#include "formats/texture/pvr.h"

void WaterRender_Free(WaterRender* render) {
    if (render->texture.id != 0)
        UnloadTexture(render->texture);
    memset(render, 0, sizeof(*render));
}

bool WaterRender_Load(WaterRender* render, const char* path) {
    if (strcmp(render->path, path) == 0)
        return !render->failed;
    if (render->texture.id != 0)
        UnloadTexture(render->texture);
    render->texture = (Texture) { 0 };
    snprintf(render->path, sizeof(render->path), "%s", path);
    uint32_t* pixels = NULL;
    uint16_t width = 0, height = 0;
    render->failed = !PVR_Load(path, &width, &height, &pixels);
    if (render->failed)
        return false;
    Image image = { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    render->texture = LoadTextureFromImage(image);
    SetTextureFilter(render->texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(render->texture, TEXTURE_WRAP_REPEAT);
    UnloadImage(image);
    return true;
}

void WaterRender_Draw(const WaterRender* render, const SCNDisplay_Water* water, float frame) {
    float side = (WATERRENDER_POINTS - 1) * water->scale, half = side * 0.5f;
    if (!water->present || render->texture.id == 0 || !(side > 0.0f))
        return;
    int32_t after[2] = { water->tiles[0], water->tiles[2] }, before[2] = { water->tiles[1], water->tiles[3] };
    for (int a = 0; a < 2; a++) {
        after[a] = after[a] < 0 ? 0 : after[a] > WATERRENDER_TILES ? WATERRENDER_TILES : after[a];
        before[a] = before[a] < 0 ? 0 : before[a] > WATERRENDER_TILES ? WATERRENDER_TILES : before[a];
    }
    float y = water->position[1], scroll = fmodf(frame * WATERRENDER_SCROLL, 1.0f);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    rlSetTexture(render->texture.id);
    for (int i = -before[1]; i <= after[1]; i++) {
        for (int j = -before[0]; j <= after[0]; j++) {
            float x = water->position[0] + j * water->spacing[0] - half, z = water->position[2] + i * water->spacing[1] - half;
            float s = side;
            rlCheckRenderBatchLimit(4);
            rlBegin(RL_QUADS);
            rlColor4ub(water->color[1], water->color[2], water->color[3], 255);
            rlTexCoord2f(scroll, scroll * 0.5f);
            rlVertex3f(x, y, z);
            rlTexCoord2f(scroll, 1.0f + scroll * 0.5f);
            rlVertex3f(x, y, z + s);
            rlTexCoord2f(1.0f + scroll, 1.0f + scroll * 0.5f);
            rlVertex3f(x + s, y, z + s);
            rlTexCoord2f(1.0f + scroll, scroll * 0.5f);
            rlVertex3f(x + s, y, z);
            rlEnd();
        }
    }
    rlSetTexture(0);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}
