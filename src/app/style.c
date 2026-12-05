#include <stddef.h>
#include <raylib.h>
#include "app/style.h"

// The font of the interface (resources/fonts)
extern const unsigned char g_interRegular[];
extern const size_t g_interRegularSize;

static Font g_font;
static float g_fontScale;

// Loads the font with the pixels of the screen at the given scale, so it isn't scaled when drawn
static void LoadScaledFont(float scale) {
    const char* utf8Chars =
        "abcdefghijklmnopqrstuvwxyz"
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "1234567890"
        "?¿!¡ ()[]{};,.:-_'\"#+-*=%&<>@/\\^";

    int numCodepoints = 0;
    int* codePoints = LoadCodepoints(utf8Chars, &numCodepoints);
    Font font = LoadFontFromMemory(".ttf", g_interRegular, (int)g_interRegularSize, (int)(STYLE_FONT_SIZE * scale), codePoints, numCodepoints);
    UnloadCodepoints(codePoints);
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    Style_Shutdown();
    g_font = font;
    g_fontScale = scale;
}

void Style_Init(void) {
    LoadScaledFont(GetWindowScaleDPI().y);
}

void Style_Update(void) {
    float scale = GetWindowScaleDPI().y;
    if (scale != g_fontScale)
        LoadScaledFont(scale);
}

void Style_Shutdown(void) {
    if (g_font.texture.id > 0 && g_font.texture.id != GetFontDefault().texture.id)
        UnloadFont(g_font);
    g_font = (Font) { 0 };
}

Font Style_Font(void) {
    return g_font.texture.id > 0 ? g_font : GetFontDefault();
}
