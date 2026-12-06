#ifndef __HOME_H__
#define __HOME_H__

#include <cstddef>
#include "imgui.h"

// The home screen, shown without an open file: the catalog of the game folder (game/catalog.h) by kind, with a filter, and
// the card of the selected item with the button that opens it. Without a game folder, how to choose one. What it shows is
// kept while a file is open, to be found again when coming back

enum HomeRequest {
    HOME_NONE,
    HOME_OPEN,          // Open the chosen item, with Home_Open
    HOME_CHOOSE_GAME,   // Choose the game folder
    HOME_OPEN_DIALOG,   // Choose a file to open
};

// In the whole window under the title bar, which ends at top (pixels). Returns what the user asked for
HomeRequest Home_Draw(ImVec2 display, float top);
// Opens the item asked by HOME_OPEN: the file of a map or a sound, the model of a character, a cutscene with its map, or an
// entry of an archive. Returns false if it couldn't be opened
bool Home_Open(void);
// Waits for the catalog being read in a thread, before the files of the game folder change (another one is mounted) or the
// application ends
void Home_Wait(void);
// Stops making the pictures of the items and unloads them, at the end of the application
void Home_Unload(void);

#endif
