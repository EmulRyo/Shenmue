#ifndef __VIEWS_H__
#define __VIEWS_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "ui/properties.h"

// Views that show the opened file in the content area of the window. Only one of them is open at a time, except a view
// that keeps another one open behind it (keepsOpen): the view of the cutscenes over the view of the map of the cutscene,
// which plays the cutscenes of the map and draws the map around them, and the view of the program of the map over the
// map. The first open view of the list of views.c is the one shown, and the map is shown again when the cutscene is
// closed.
//
// A view is added by defining its View in its file (its functions and the formats of the files it opens), declaring it
// in its header and adding it to the list of views.c, before the views it keeps open. The formats are opened by
// fileOpen.c, which also lists them in the open dialog

// What the status bar shows of the open view
typedef struct {
    char    file[1024]; // Path of the open file
    char    info[512];  // What it contains, or the selected item
    char    hint[256];  // What the mouse does in the view
} ViewStatus;

// A format of the files that a view shows (or that fileOpen.c extracts or prints)
typedef struct {
    const char* name;       // e.g. "MT5", for the errors
    const char* extensions; // As IsFileExtension takes them (e.g. ".mt5;.chrm"), NULL if none
    const char* magic;      // Extension that File_ExtensionFromMagic gives to its files, to open those with a generic
                            // extension (e.g. ".bin") or gzipped, NULL if none
    const char* filename;   // Lowercase name of its files with a generic extension and no magic (e.g. "mapinfo.bin"),
                            // NULL if none
    bool        (*open)(const char* filepath); // Returns false if the file can't be loaded
    const char* category;   // Group of the open dialog (e.g. "Models", see fileOpen.c), NULL if it isn't listed
    const char* dialog;     // Extensions listed in that group, separated by commas without the dots (e.g. "mt5,chrm")
} ViewFormat;

typedef struct View View;
struct View {
    const char*         name;
    uint32_t            formatCount;
    const ViewFormat*   formats;
    void    (*close)(void);
    bool    (*isOpen)(void);
    void    (*draw)(Rectangle area);
    void    (*toolbar)(void);   // Adds the actions of the view to the toolbar, NULL if it has none
    void    (*status)(ViewStatus* status);
    bool    (*hasToolbar)(void); // If it adds actions now, NULL if it always does
    void    (*look)(Vector3 position, Vector3 target); // Moves the free camera, NULL if the view has none
    bool    (*keepsOpen)(const View* other); // The other view stays open behind this one, NULL if none does
};

// The views, in the order in which they are shown when several are open
const View* const* Views_List(uint32_t* count);
// Closes the views other than view, after view has opened a file, except those that it keeps open. NULL closes all of
// them
void Views_CloseOthers(const View* view);
void Views_CloseAll(void);
// Draws the open view inside area
void Views_Draw(Rectangle area);
// The views of the maps and of the cutscenes draw only their scene, in the whole area, without their lists, labels and
// timeline: the panels of the new interface (src/shell) are over it
void Views_SetSceneOnly(bool sceneOnly);
bool Views_IsSceneOnly(void);
// Height at the bottom of the scene covered by a panel: the subtitles are drawn over it (logical pixels, 0 at first)
void Views_SetBottomInset(float height);
float Views_BottomInset(void);
// Adds the actions of the open view to the toolbar, after a separator. Before Views_Draw, which uses their changes
void Views_Toolbar(void);
// Fills the status of the open view. Returns false if no view is open
bool Views_Status(ViewStatus* status);
// Moves the free camera of the open view to position, looking at target. Returns false if the view has no free camera
bool Views_Look(Vector3 position, Vector3 target);

// The name of the character and where it is found, if they are known
void Views_CharacterProperties(Properties* properties, const char* id);

#endif
