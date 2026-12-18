#ifndef __CUTSCENEPOEM_H__
#define __CUTSCENEPOEM_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// The poem of the letter, in Japanese, that the program of the ending (scene/03/mend) moves over the screen during its
// last cutscenes (Poem, 0x152, scnCutscene.h): the 3 textures of sprite/endmoji0.spr side by side, as the game draws them
// (0x0C17FD64 of 1ST_READ.BIN). The voice that reads it in the streamed music (END) has subtitles in the PC version
// only: the texts ENDSQ001 to ENDSQ010 of its .sub files (tex/assets/subs), each one shown from a time after the poem
// is loaded until the next one (0x1401D675A of its Shenmue.exe)

#define CUTSCENEPOEM_TEXTURES   3
#define CUTSCENEPOEM_LINES      10

// Of a player (zeroed before the first use): the textures, loaded when the poem is first drawn, and the English texts
typedef struct {
    bool        read;       // Tried, found or not
    Texture     textures[CUTSCENEPOEM_TEXTURES];
    bool        linesRead;
    char*       lines[CUTSCENEPOEM_LINES];  // NULL if not found
} CutscenePoem;

struct CutscenePlayer;

// Draws the poem at a frame of the program over a view, on the 4:3 screen of the game centred in it, with what goes out
// of its sides inside the view (as the PC version shows it in 16:9)
void CutscenePoem_Draw(struct CutscenePlayer* player, uint32_t frame, Rectangle view);
// Loads the English texts of the subtitles of the voice that reads the poem, once (if the program draws the poem)
void CutscenePoem_LoadLines(struct CutscenePlayer* player);
// The subtitle of the voice that reads the poem at a frame of the program, in the encoding of the subtitles of the voices
// (A1F5 for the line breaks), NULL if none or if its texts aren't loaded
const char* CutscenePoem_Line(const struct CutscenePlayer* player, uint32_t frame);
// The text is one of those subtitles
bool CutscenePoem_IsLine(const CutscenePoem* poem, const char* text);
void CutscenePoem_Free(CutscenePoem* poem);

#endif
