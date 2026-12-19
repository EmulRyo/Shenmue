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

// The tile turned around Y by the angle of the water (0x10000 a turn), as the game turns it before placing the tiles
typedef struct {
    float   cosine, sine;
} Turn;

static Turn TurnOf(const SCNDisplay_Water* water) {
    float angle = (float)water->angle * (2.0f * PI / 65536.0f);
    return (Turn) { cosf(angle), sinf(angle) };
}

// A point of the frame of the tiles (X and Z from the position, before the turn) at a height
static void TurnedVertex(const SCNDisplay_Water* water, Turn turn, float x, float y, float z) {
    rlVertex3f(water->position[0] + x * turn.cosine + z * turn.sine, y,
        water->position[2] - x * turn.sine + z * turn.cosine);
}

// The coordinate of the texture at a point of a tile (along X for U, along Z for V, from the center of the tile): the
// game gives the column or row k (from X or Z = 8 scale down to -8 scale) 16 repeat k / 256, then adds the shift
static float TexCoord(float along, float scale, int16_t repeat, double shift) {
    return (float)repeat * (8.0f * scale - along) / (16.0f * scale) + (float)(fmod(shift, 256.0) / 256.0);
}

// The tiles of the grid, with the texture and the colors of the points, or without texture and with their offset
// colors
static void DrawTiles(const SCNDisplay_Water* water, const WaterWaves_Grid* grid, float frame, bool offset) {
    const int last = WATERWAVES_SIDE - 1;
    int32_t after[2] = { water->tiles[0], water->tiles[2] }, before[2] = { water->tiles[1], water->tiles[3] };
    for (int a = 0; a < 2; a++) {
        after[a] = after[a] < 0 ? 0 : after[a] > WATERRENDER_TILES ? WATERRENDER_TILES : after[a];
        before[a] = before[a] < 0 ? 0 : before[a] > WATERRENDER_TILES ? WATERRENDER_TILES : before[a];
    }
    // Every tile has the same coordinates of texture: those of the model, shifted every frame
    const double shift[2] = { (double)frame * water->shift[0], (double)frame * water->shift[1] };
    float u[WATERWAVES_SIDE], v[WATERWAVES_SIDE];
    for (int k = 0; k < WATERWAVES_SIDE; k++) {
        float along = (float)(8 - k) * water->scale;
        u[k] = TexCoord(along, water->scale, water->repeat[0], shift[0]);
        v[k] = TexCoord(along, water->scale, water->repeat[1], shift[1]);
    }
    Turn turn = TurnOf(water);
    for (int i = -before[1]; i <= after[1]; i++) {
        for (int j = -before[0]; j <= after[0]; j++) {
            float centerX = j * water->spacing[0], centerZ = i * water->spacing[1];
            // A strip of cells between two rows of points (along X), each with the points of two columns (along Z)
            for (int row = 0; row < last; row++) {
                rlCheckRenderBatchLimit(last * 4);
                rlBegin(RL_QUADS);
                for (int col = 0; col < last; col++) {
                    const int corners[4][2] = { { row, col }, { row, col + 1 }, { row + 1, col + 1 }, { row + 1, col } };
                    for (int c = 0; c < 4; c++) {
                        int r = corners[c][0], k = corners[c][1], point = r * WATERWAVES_SIDE + k;
                        const uint8_t* color = offset ? grid->offset[point] : grid->color[point];
                        rlColor4ub(color[0], color[1], color[2], 255);
                        rlTexCoord2f(u[r], v[k]);
                        TurnedVertex(water, turn, centerX + (float)(8 - r) * water->scale,
                            water->position[1] + grid->height[point], centerZ + (float)(8 - k) * water->scale);
                    }
                }
                rlEnd();
            }
        }
    }
}

void WaterRender_Draw(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid, float frame,
    const Fog_Settings* fog) {
    if (!water->present || render->texture.id == 0 || !(water->scale > 0.0f))
        return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    Fog_Begin(fog, false);
    rlSetTexture(render->texture.id);
    DrawTiles(water, grid, frame, false);
    rlSetTexture(0);
    Fog_End();
    // The offset colors added over the texture, as the shine of the light
    if (grid->hasOffset) {
        BeginBlendMode(BLEND_ADDITIVE);
        Fog_Begin(fog, true);
        DrawTiles(water, grid, frame, true);
        Fog_End();
        EndBlendMode();
    }
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}

void WaterRender_DrawFoam(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid,
    const uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS], float updates, const Fog_Settings* fog) {
    const int last = SCNMAP_FOAM_POINTS - 1;
    float side = last * water->scale, half = side * 0.5f;
    if (render->texture.id == 0 || !(side > 0.0f))
        return;
    Turn turn = TurnOf(water);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA);
    Fog_Begin(fog, false);
    rlSetTexture(render->texture.id);
    // Two layers (0x0C18C20C): 0.001 then 0.002 above the water, the first shifted along U by 2 every update, the
    // second along V by 4
    for (int layer = 0; layer < 2; layer++) {
        float y = water->position[1] + (layer == 0 ? 0.001f : 0.002f);
        double shift[2] = { layer == 0 ? 2.0 * updates : 0.0, layer == 0 ? 0.0 : 4.0 * updates };
        for (int j = 0; j < last; j++) {
            rlCheckRenderBatchLimit(last * 4);
            rlBegin(RL_QUADS);
            for (int i = 0; i < last; i++) {
                // The corners of the cell: (i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j), i along X and j along Z
                const int corners[4][2] = { { i, j }, { i, j + 1 }, { i + 1, j + 1 }, { i + 1, j } };
                for (int c = 0; c < 4; c++) {
                    int ci = corners[c][0], cj = corners[c][1];
                    float x = ci * water->scale - half, z = cj * water->scale - half;
                    rlColor4ub(255, 255, 255, alpha[cj * SCNMAP_FOAM_POINTS + ci]);
                    rlTexCoord2f(TexCoord(x, water->scale, water->wakeRepeat[0], shift[0]),
                        TexCoord(z, water->scale, water->wakeRepeat[1], shift[1]));
                    // On the waves: the point of the grid at the same place (rows from X = 8 scale down)
                    TurnedVertex(water, turn, x, y + grid->height[(last - ci) * WATERWAVES_SIDE + last - cj], z);
                }
            }
            rlEnd();
        }
    }
    rlSetTexture(0);
    Fog_End();
    EndBlendMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}

void WaterRender_DrawWake(const WaterRender* render, const SCNDisplay_Water* water, const WaterWaves_Grid* grid,
    const uint8_t* alpha, uint32_t layers, float frame, const Fog_Settings* fog) {
    const int last = WATERWAVES_SIDE - 1;
    // 0x0C18C4E8: the layers 0 to the tiles before the first along Z, 3 at most
    int32_t drawn = water->tiles[3] + 1;
    if (drawn > (int32_t)layers)
        drawn = (int32_t)layers;
    if (render->texture.id == 0 || !(water->scale > 0.0f) || drawn <= 0)
        return;
    // The coordinates of the texture of the model, shifted every frame (0x0C1CB1E0 by the first layer): the same for
    // all the layers
    float u[WATERWAVES_SIDE], v[WATERWAVES_SIDE];
    for (int k = 0; k < WATERWAVES_SIDE; k++) {
        float along = (float)(8 - k) * water->scale;
        u[k] = TexCoord(along, water->scale, water->wakeRepeat[0], (double)frame * water->wakeShift[0]);
        v[k] = TexCoord(along, water->scale, water->wakeRepeat[1], (double)frame * water->wakeShift[1]);
    }
    Turn turn = TurnOf(water);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA);
    Fog_Begin(fog, false);
    rlSetTexture(render->texture.id);
    for (int32_t layer = 0; layer < drawn; layer++) {
        const uint8_t* table = alpha + (size_t)layer * WATERWAVES_SIDE * WATERWAVES_SIDE;
        float back = (float)layer * water->spacing[1];
        for (int row = 0; row < last; row++) {
            rlCheckRenderBatchLimit(last * 4);
            rlBegin(RL_QUADS);
            for (int col = 0; col < last; col++) {
                const int corners[4][2] = { { row, col }, { row, col + 1 }, { row + 1, col + 1 }, { row + 1, col } };
                // The alpha of a point: row k (along Z) of the table, its byte r (along X)
                if ((table[col * WATERWAVES_SIDE + row] | table[(col + 1) * WATERWAVES_SIDE + row] |
                    table[col * WATERWAVES_SIDE + row + 1] | table[(col + 1) * WATERWAVES_SIDE + row + 1]) == 0)
                    continue;
                for (int c = 0; c < 4; c++) {
                    int r = corners[c][0], k = corners[c][1];
                    rlColor4ub(255, 255, 255, table[k * WATERWAVES_SIDE + r]);
                    rlTexCoord2f(u[r], v[k]);
                    TurnedVertex(water, turn, water->offset[0] + (float)(8 - r) * water->scale,
                        water->position[1] + 0.01f + water->offset[1] + grid->height[r * WATERWAVES_SIDE + k],
                        water->offset[2] + (float)(8 - k) * water->scale - back);
                }
            }
            rlEnd();
        }
    }
    rlSetTexture(0);
    Fog_End();
    EndBlendMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}
