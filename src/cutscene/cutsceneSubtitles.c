// The subtitles of the cutscenes, as 1ST_READ.BIN (PAL v1.001) draws them: the text in its lines (0x0C1538B0), the image of
// the text (0x0C1C7988, 0x0C1C869C and 0x0C1C883C), its place on the screen (0x0C1C7822), and when it is shown
// (0x0C0B48EC and 0x0C0B49E4)
#include "core/fileSystem.h"
#include "core/log.h"
#include "cutscene/cutscenePlayer.h"

#define SCREEN_WIDTH        640.0f  // Of the game
#define SCREEN_HEIGHT       480.0f
#define COLUMN_WIDTH        13      // Pixels of the image
#define HALF_COLUMN         6
#define LINE_HEIGHT         17
#define TOP_ONE_LINE        410.0f  // Of the image on the screen
#define TOP_TWO_LINES       376.0f
#define WRAP_COLUMN         44      // A character after this column goes to the next line
#define CODE_LINE_BREAK     0x2175  // JIS X 0208 of the character A1F5
#define CODE_OPEN_QUOTE     0x2156  // The quotes around the texts start a line and aren't drawn
#define CODE_CLOSE_QUOTE    0x2157
#define COLOR_TEXT          0xFDDD  // ARGB4444
#define COLOR_BORDER_RYO    0x0007
#define COLOR_BORDER        0x0631

#define KERNEL_WIDTH        13
#define KERNEL_HEIGHT       7

// What a pixel of a glyph adds (or) to the pixels around it, which is then the index of the color: 0x80 is the text, and
// the others the border, more opaque the higher the bit (0x0C28DEAB)
static const uint8_t g_kernel[KERNEL_HEIGHT][KERNEL_WIDTH] = {
    { 0x00, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x01, 0x00 },
    { 0x01, 0x02, 0x02, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x02, 0x02, 0x01 },
    { 0x01, 0x02, 0x04, 0x08, 0x08, 0x10, 0x10, 0x10, 0x08, 0x08, 0x04, 0x02, 0x01 },
    { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x80, 0x40, 0x10, 0x08, 0x04, 0x02, 0x01 },
    { 0x01, 0x02, 0x04, 0x08, 0x08, 0x10, 0x10, 0x40, 0x40, 0x08, 0x04, 0x02, 0x01 },
    { 0x01, 0x02, 0x02, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x02, 0x02, 0x01 },
    { 0x00, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x04, 0x02, 0x01, 0x00 },
};

void CutsceneSubtitles_LayOut(const char* text, CutsceneSubtitles_Layout* layout) {
    CutsceneSubtitles_LayOutLines(text, true, layout);
}

void CutsceneSubtitles_LayOutLines(const char* text, bool wrap, CutsceneSubtitles_Layout* layout) {
    memset(layout, 0, sizeof(*layout));
    uint32_t wrapColumn = wrap ? WRAP_COLUMN : CUTSCENESUBTITLES_COLUMNS - 2;
    uint32_t line = 0, column = 0;
    for (const uint8_t* c = (const uint8_t*)text; *c != 0 && line < CUTSCENESUBTITLES_LINES;) {
        bool wide = c[0] >= 0xA1 && c[1] >= 0xA1;
        uint16_t code = wide ? (uint16_t)((c[0] << 8 | c[1]) & 0x7F7F) : c[0];
        c += wide ? 2 : 1;
        if (wide && (code == CODE_LINE_BREAK || code == CODE_OPEN_QUOTE || code == CODE_CLOSE_QUOTE)) {
            // An empty line is only left at the top
            if (line == 0 || column > 0) {
                line += code == CODE_LINE_BREAK || column > 0;
                column = 0;
            }
            continue;
        }
        if (column > wrapColumn || (wide && column == wrapColumn)) {
            line++;
            column = 0;
            if (line == CUTSCENESUBTITLES_LINES)
                break;
        }
        layout->codes[line][column] = code;
        column += wide ? 2 : 1;
        layout->lengths[line] = column;
    }
    for (uint32_t l = 0; l < CUTSCENESUBTITLES_LINES; l++)
        layout->lineCount += layout->lengths[l] > 0;
}

// Adds a glyph to the indices of the colors, with the left of its border at x
static void AddGlyph(uint8_t* indices, const FON_Font* font, uint32_t glyph, int x, int y) {
    if (font->data == NULL || glyph >= font->count)
        return;
    for (uint32_t v = 0; v < font->height; v++) {
        for (uint32_t u = 0; u < font->width; u++) {
            if (!FON_Pixel(font, glyph, u, v))
                continue;
            for (int ky = 0; ky < KERNEL_HEIGHT; ky++) {
                for (int kx = 0; kx < KERNEL_WIDTH; kx++) {
                    int px = x + (int)u + kx, py = y + (int)v + ky;
                    if (px < CUTSCENESUBTITLES_WIDTH && py < CUTSCENESUBTITLES_HEIGHT)
                        indices[py * CUTSCENESUBTITLES_WIDTH + px] |= g_kernel[ky][kx];
                }
            }
        }
    }
}

// The color of an index: the alpha of the border is given by its highest bit
static uint16_t IndexColor(uint32_t index, uint16_t border) {
    if (index >= 0x80)
        return COLOR_TEXT;
    if (index >= 0x40)
        return 0xF000 | border;
    if (index >= 0x20)
        return 0xC000 | border;
    if (index >= 0x10)
        return 0x8000 | border;
    return (uint16_t)(((index << 11) & 0x7000) | border);
}

void CutsceneSubtitles_Render(const CutsceneSubtitles_Layout* layout, const FON_Font* kana, const FON_Font* kanji, bool ryo,
    uint16_t* pixels) {
    static uint8_t indices[CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT];
    memset(indices, 0, sizeof(indices));
    uint32_t longest = layout->lengths[0] > layout->lengths[1] ? layout->lengths[0] : layout->lengths[1];
    for (uint32_t l = 0; l < CUTSCENESUBTITLES_LINES; l++) {
        for (uint32_t c = 0; c < layout->lengths[l]; c++) {
            uint16_t code = layout->codes[l][c];
            if (code == 0)
                continue;
            // The shortest line is centred, in half columns
            uint32_t half = c * 2 + longest - layout->lengths[l];
            int x = (int)(half / 2 * COLUMN_WIDTH + half % 2 * HALF_COLUMN);
            if (code < 0x100)
                AddGlyph(indices, kana, code, x, (int)l * LINE_HEIGHT);
            else
                AddGlyph(indices, kanji, ((code >> 8) - 0x21u) * 94 + (code & 0xFF) - 0x21, x, (int)l * LINE_HEIGHT);
        }
    }
    for (uint32_t i = 0; i < CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT; i++)
        pixels[i] = IndexColor(indices[i], ryo ? COLOR_BORDER_RYO : COLOR_BORDER);
}

// Ryo and his other characters (0x0C159678)
static bool IsRyo(const char* id) {
    return memcmp(id, "AKIR", 4) == 0 || memcmp(id, "AKID", 4) == 0 || memcmp(id, "JAKR", 4) == 0 || memcmp(id, "AKI_", 4) == 0;
}

const char* CutsceneSubtitles_At(const CutscenePlayer* player, float time, bool* ryo) {
    const char* text = NULL;
    float end = 0.0f;   // Of the last voice
    for (uint32_t i = 0; i < player->sequence.commandCount; i++) {
        const AUTH_Command* command = &player->sequence.commands[i];
        float start = command->frame / AUTH_FRAME_RATE;
        if (command->opcode != AUTH_COMMAND_VOICE || start > time + 0.001f)
            continue;
        const LIPSYNC_Record* voice = CutsceneSounds_Voice(i);
        if (voice == NULL)
            continue;
        if (start >= end)
            text = NULL;
        end = start + (voice->duration > 0 ? voice->duration / LIPSYNC_FRAME_RATE : AUTH_ArgFloat(command, 4));
        // A voice without text leaves the previous one
        if (voice->text == NULL)
            continue;
        text = voice->text;
        char id[4];
        uint32_t idValue = Arg(command, 0);
        memcpy(id, &idValue, 4);
        *ryo = IsRyo(idValue != 0 && memcmp(id, "null", 4) != 0 ? id : voice->speaker);
    }
    if (time < end)
        return text;
    // Else the voice that reads the poem of the ending, in the streamed music
    *ryo = false;
    uint32_t frame = SCNCutscene_ProgramFrame((uint32_t)(time * AUTH_FRAME_RATE + 0.01f));
    const char* line = CutscenePoem_Line(player, frame);
    if (line != NULL)
        return line;
    // Or the text that the program keeps on the screen (0x0C174076)
    const SCNCutscene_Text* shown = SCNCutscene_TextAt(&player->program, frame);
    *ryo = shown != NULL && shown->blue;
    return shown != NULL ? shown->text : NULL;
}

static void LoadFonts(CutscenePlayer* player) {
    CutsceneSubtitles* subtitles = &player->subtitles;
    if (subtitles->fontsRead)
        return;
    subtitles->fontsRead = true;
    // Next to the scene folder (.../scene/01)
    char root[CUTSCENEPLAYER_PATH_SIZE], path[CUTSCENEPLAYER_PATH_SIZE + 32];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(path, sizeof(path), "%s/misc/dc_kana.fon", root);
    if (!FS_FileExists(path) || !FON_Load(path, &subtitles->kana))
        Log_Warning("[CutsceneSubtitles_Draw]: Font not found: %s\n", path);
    snprintf(path, sizeof(path), "%s/misc/dc_kanji.fon", root);
    if (FS_FileExists(path))
        FON_Load(path, &subtitles->kanji);
}

// The image of the text with each pixel repeated, so that it is scaled down to the view with even pixels
static bool UpdateImage(CutsceneSubtitles* subtitles, const char* text, bool wrap, bool ryo, int scaleX, int scaleY) {
    if (subtitles->texture.id != 0 && subtitles->text == text && subtitles->ryo == ryo && subtitles->scaleX == scaleX &&
        subtitles->scaleY == scaleY)
        return true;
    if (subtitles->texture.id != 0)
        UnloadTexture(subtitles->texture);
    subtitles->texture = (Texture) { 0 };
    static uint16_t pixels[CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT];
    CutsceneSubtitles_LayOutLines(text, wrap, &subtitles->layout);
    CutsceneSubtitles_Render(&subtitles->layout, &subtitles->kana, &subtitles->kanji, ryo, pixels);
    int width = CUTSCENESUBTITLES_WIDTH * scaleX, height = CUTSCENESUBTITLES_HEIGHT * scaleY;
    Color* colors = malloc((size_t)width * height * sizeof(Color));
    if (colors == NULL)
        return false;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint16_t p = pixels[y / scaleY * CUTSCENESUBTITLES_WIDTH + x / scaleX];
            colors[y * width + x] = (Color) { (p >> 8 & 15) * 17, (p >> 4 & 15) * 17, (p & 15) * 17, (p >> 12) * 17 };
        }
    }
    subtitles->texture = LoadTextureFromImage((Image) { colors, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 });
    free(colors);
    if (subtitles->texture.id == 0)
        return false;
    SetTextureFilter(subtitles->texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(subtitles->texture, TEXTURE_WRAP_CLAMP);
    subtitles->text = text;
    subtitles->ryo = ryo;
    subtitles->scaleX = scaleX;
    subtitles->scaleY = scaleY;
    return true;
}

#define SIDE_MARGIN 12.0f   // To what covers the sides
#define SMALLEST    0.6f    // Of the size of the game

void CutsceneSubtitles_Draw(CutscenePlayer* player, float time, Rectangle view, float left, float right) {
    CutscenePoem_LoadLines(player);
    bool ryo = false;
    const char* text = CutsceneSubtitles_At(player, time, &ryo);
    if (text == NULL || view.width <= 0.0f || view.height <= 0.0f)
        return;
    LoadFonts(player);
    CutsceneSubtitles* subtitles = &player->subtitles;
    float scale = fminf(view.width / SCREEN_WIDTH, view.height / SCREEN_HEIGHT);
    // The texts of the PC version are broken for its font, at most 53 columns
    bool wrap = !CutscenePoem_IsLine(&player->poem, text);
    if (subtitles->kana.data == NULL || !UpdateImage(subtitles, text, wrap, ryo, (int)ceilf(scale), (int)ceilf(scale * 2.0f)))
        return;
    const CutsceneSubtitles_Layout* layout = &subtitles->layout;
    uint32_t longest = layout->lengths[0] > layout->lengths[1] ? layout->lengths[0] : layout->lengths[1];
    float start = SCREEN_WIDTH * 0.5f - (float)(longest * 27 / 4);
    // Between left and right, smaller if there is no room
    float width = (SCREEN_WIDTH - 2.0f * start) * scale, center = view.x + view.width * 0.5f;
    if (center - width * 0.5f < left || center + width * 0.5f > right) {
        float room = fmaxf(right - left - 2.0f * SIDE_MARGIN, 0.0f);
        if (width > room) {
            float smaller = fmaxf(room / width, SMALLEST);
            scale *= smaller;
            width *= smaller;
        }
        center = width > room ? (left + right) * 0.5f : fminf(fmaxf(center, left + SIDE_MARGIN + width * 0.5f), right - SIDE_MARGIN - width * 0.5f);
    }
    float top = layout->lengths[1] > 0 ? TOP_TWO_LINES : TOP_ONE_LINE;
    Rectangle source = { 0.0f, 0.0f, (float)subtitles->texture.width, (float)subtitles->texture.height };
    Rectangle target = { center + (start - SCREEN_WIDTH * 0.5f) * scale,
        view.y + view.height - (SCREEN_HEIGHT - top) * scale, CUTSCENESUBTITLES_WIDTH * scale, CUTSCENESUBTITLES_HEIGHT * 2.0f * scale };
    // The game draws the whole image once per line, which makes the border of two lines more opaque
    for (uint32_t l = 0; l < layout->lineCount; l++)
        DrawTexturePro(subtitles->texture, source, target, (Vector2) { 0.0f, 0.0f }, 0.0f, WHITE);
}

void CutsceneSubtitles_Free(CutsceneSubtitles* subtitles) {
    if (subtitles->texture.id != 0)
        UnloadTexture(subtitles->texture);
    FON_Free(&subtitles->kana);
    FON_Free(&subtitles->kanji);
    memset(subtitles, 0, sizeof(*subtitles));
}
