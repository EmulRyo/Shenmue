#ifndef __SHELL_H__
#define __SHELL_H__

#include <stdbool.h>
#include <stddef.h>

// The interface: a window with its own title bar, the menu of the application, and the actions of the open view in panels
// with animated controls, of glass over the scene of the maps and of the cutscenes. The views draw their own lists and
// properties with the same controls (shellUi.h)

#ifdef __cplusplus
extern "C" {
#endif

// After InitWindow, and before the headless mode takes the input of the window
bool Shell_Init(void);
// Binds the appearance, the panels and the place of the window to the settings (app/settings.h), once they are loaded
void Shell_BindSettings(void);
// The window is created hidden: shows it where it was the last time
void Shell_ShowWindow(void);
// Draws the open view and the interface over it
void Shell_Draw(void);
void Shell_Shutdown(void);

// The home screen (shown without an open file), for the headless mode. Shell_Home closes the open file and shows a kind of
// items of the catalog ("maps", "files"): returns the number shown, -1 if the kind is unknown or there is no game folder.
// Shell_HomeItemKind shows the items of a kind of "maps" (GameDB_Map.kind, or "all") or of "cutscenes" ("used", "unused" or
// "all"): returns their number, -1 if the kind is unknown or there is no game folder. Shell_HomeSelect selects the first item of the kind whose title or detail is text, or else
// that contains it (showing those of its kind): returns its title, NULL if none. Shell_HomeOpen opens the selected item
// at the next frame: returns false if none
int Shell_Home(const char* kind);
int Shell_HomeItemKind(const char* tabKind, const char* kind);
const char* Shell_HomeSelect(const char* text);
bool Shell_HomeOpen(void);
// Selects the first entry of the selected archive (Music & sounds) whose name contains text: returns its name, NULL if
// none
const char* Shell_HomeEntry(const char* text);
// The pictures of the items that are loaded, and their size in the graphics card
int Shell_HomePictures(size_t* bytes);

#ifdef __cplusplus
}
#endif

#endif
