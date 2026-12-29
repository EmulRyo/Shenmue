#ifndef __CUTSCENESUBTITLES_H__
#define __CUTSCENESUBTITLES_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "formats/font/fon.h"

// Subtitles of a cutscene, as the game draws them: the text of the lip-sync record of the voice that is heard, with the
// fonts of the game (misc/dc_kana.fon, and misc/dc_kanji.fon for the Japanese texts), in two lines of up to 46 columns
// centred at the bottom of its 640x480 screen. The text is white, with a soft border, blue for Ryo and brown for the
// others. The subtitles that only the PC version has (the voice that reads the poem of the ending, cutscenePoem.h) are
// drawn the same way, in their lines, as the texts that the program puts on the screen (Text, scnCutscene.h: the song of
// scene/03/nbik), blue or brown

#define CUTSCENESUBTITLES_LINES     2
#define CUTSCENESUBTITLES_COLUMNS   56      // 46 in the game; the lines of the PC version have up to 53
#define CUTSCENESUBTITLES_WIDTH     738     // Pixels of the image of the text, drawn twice as high on the screen (608 in
                                            // the game, for 46 columns)
#define CUTSCENESUBTITLES_HEIGHT    38

// The characters of a text in its lines: each column has a single-byte code, or the first one of two has a JIS X 0208 code
typedef struct {
    uint32_t    lineCount;  // Lines with characters
    uint32_t    lengths[CUTSCENESUBTITLES_LINES];   // Columns
    uint16_t    codes[CUTSCENESUBTITLES_LINES][CUTSCENESUBTITLES_COLUMNS]; // 0 for the second column of a JIS code
} CutsceneSubtitles_Layout;

// Of a player (zeroed before the first use): the fonts and the last text drawn
typedef struct {
    bool        fontsRead;  // Tried, found or not
    FON_Font    kana;
    FON_Font    kanji;
    const char* text;       // Drawn in the texture, NULL if none
    bool        ryo;
    int         scaleX;     // Pixels of the texture per pixel of the image of the text
    int         scaleY;
    CutsceneSubtitles_Layout layout;
    Texture     texture;
} CutsceneSubtitles;

struct CutscenePlayer;

// Lays out a text in EUC-JP, with its line breaks (the character A1F5)
void CutsceneSubtitles_LayOut(const char* text, CutsceneSubtitles_Layout* layout);
// The same, only at its line breaks if not wrap (a text of the PC version, broken for its font)
void CutsceneSubtitles_LayOutLines(const char* text, bool wrap, CutsceneSubtitles_Layout* layout);
// The image of a text as the game makes it: pixels in ARGB4444, CUTSCENESUBTITLES_WIDTH x CUTSCENESUBTITLES_HEIGHT.
// kanji: without data if it isn't known
void CutsceneSubtitles_Render(const CutsceneSubtitles_Layout* layout, const FON_Font* kana, const FON_Font* kanji, bool ryo,
    uint16_t* pixels);
// The text shown at a time of the cutscene (seconds) and whether Ryo says it, NULL if none: the text of the last voice with
// one, from its start until the end of the last voice, else that of the poem or of the program
const char* CutsceneSubtitles_At(const struct CutscenePlayer* player, float time, bool* ryo);
// Draws the subtitle of a time over a view, on the 4:3 screen of the game centred in it. If
// the text goes out of left and right (x, what isn't covered), it is moved between them, and made smaller if it doesn't fit
void CutsceneSubtitles_Draw(struct CutscenePlayer* player, float time, Rectangle view, float left, float right);
void CutsceneSubtitles_Free(CutsceneSubtitles* subtitles);

#endif
