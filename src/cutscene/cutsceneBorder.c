// The border of the memories, as 1ST_READ.BIN (PAL v1.001) draws it (0x0C17FA50): the texture and the place of its four
// quads by its kind
#include <string.h>
#include "cutscene/cutscenePlayer.h"

#define SCREEN_WIDTH    640.0f  // Of the game
#define SCREEN_HEIGHT   480.0f
#define KINDS           20
// The part of the texture drawn: from 0.1 to 0.9
#define TEXTURE_START   0.1f
#define TEXTURE_SIZE    0.8f

// The centres of the quads of the left and of the right, of those of the top and of the bottom, and their size, in the
// pixels of the screen (0x0C2AAFAC, that of the PAL and VGA screens)
typedef struct {
    float       x[2];
    float       y[2];
    float       width;
    float       height;
} Layout;

static const Layout g_layouts[] = {
    { { 160.0f, 480.0f }, { 120.0f, 360.0f }, 320.0f, 240.0f }, // The whole screen
    { { 120.0f, 520.0f }, { 80.0f, 400.0f }, 240.0f, 160.0f },
    { { 120.0f, 520.0f }, { 100.0f, 380.0f }, 280.0f, 200.0f },
};

// The kinds 9 and 10, a dark oval around (176, 164), aren't drawn: only seqdataC.bin of ENDAUTH of scene/03/mend, that the
// game never plays, uses the first, and it covers half of the face of Shenhua (its view had to be another one)
static const Layout* LayoutOf(uint32_t kind) {
    if (kind == 9 || kind == 10)
        return NULL;
    if (kind == 2 || kind == 3)
        return &g_layouts[1];
    if (kind == 4 || kind == 5)
        return &g_layouts[2];
    return &g_layouts[0];
}

void CutsceneBorder_Draw(CutscenePlayer* player, uint32_t frame, Rectangle view) {
    uint32_t kind;
    uint8_t opacity;
    if (view.width <= 0.0f || view.height <= 0.0f || !SCNCutscene_BorderAt(&player->program, frame, &kind, &opacity) ||
        kind >= KINDS)
        return;
    const Layout* layout = LayoutOf(kind);
    if (layout == NULL)
        return;
    CutsceneBorder* border = &player->border;
    if (!border->read) {
        border->read = true;
        CutscenePlayer_LoadSprite(player, "memories.spr", border->textures, CUTSCENEBORDER_TEXTURES);
    }
    Texture texture = border->textures[kind < 6 ? kind : kind - 2];
    if (texture.id == 0)
        return;
    float scaleX = view.width / SCREEN_WIDTH, scaleY = view.height / SCREEN_HEIGHT;
    BeginScissorMode((int)view.x, (int)view.y, (int)view.width, (int)view.height);
    for (int i = 0; i < 4; i++) {
        int right = i & 1, bottom = i >> 1;
        // The corner of the texture is that of the bottom left: mirrored (a negative size) at the right and at the top
        Rectangle source = { texture.width * TEXTURE_START, texture.height * TEXTURE_START,
            texture.width * (right ? -TEXTURE_SIZE : TEXTURE_SIZE), texture.height * (bottom ? TEXTURE_SIZE : -TEXTURE_SIZE) };
        Rectangle target = { view.x + (layout->x[right] - layout->width * 0.5f) * scaleX,
            view.y + (layout->y[bottom] - layout->height * 0.5f) * scaleY, layout->width * scaleX, layout->height * scaleY };
        DrawTexturePro(texture, source, target, (Vector2) { 0.0f, 0.0f }, 0.0f, (Color) { 255, 255, 255, opacity });
    }
    EndScissorMode();
}

void CutsceneBorder_Free(CutsceneBorder* border) {
    for (int i = 0; i < CUTSCENEBORDER_TEXTURES; i++) {
        if (border->textures[i].id != 0)
            UnloadTexture(border->textures[i]);
    }
    memset(border, 0, sizeof(*border));
}
