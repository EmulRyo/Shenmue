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

// Where a view that plays something is
typedef struct {
    uint32_t    frame;
    uint32_t    duration;   // In frames
    float       rate;       // Frames per second
    bool        playing;
    bool        seekable;   // The position can be changed (not that of a sequence of a sound bank)
} ViewPlayback;

typedef struct View View;
struct View {
    const char*         name;
    uint32_t            formatCount;
    const ViewFormat*   formats;
    bool                scene;  // It shows a scene or an image, which takes the whole window under the panels (see
                                // Views_Draw)
    bool                sound;  // It plays sound: the playback bar has the volume
    void    (*close)(void);
    bool    (*isOpen)(void);
    void    (*draw)(Rectangle area);
    void    (*list)(Rectangle area); // Draws its lists and its properties in a panel, NULL if none
    bool    (*hasList)(void);   // If it has lists now, NULL if it always has them
    bool    (*playback)(ViewPlayback* playback); // Returns false if it plays nothing now, NULL if it never does
    // Called at each frame while it plays something: seeking tells whether the user drags the position, and then frame is
    // where to go; the view doesn't advance meanwhile. NULL if it has no playback
    void    (*seek)(uint32_t frame, bool seeking);
    // Draws its timeline inside area, under the position in the playback bar. Returns the part of area of the time, from
    // 0 to the duration. NULL if it has none
    Rectangle (*timeline)(Rectangle area);
    void    (*toolbar)(void);   // Adds the actions of the view to the toolbar, NULL if it has none
    void    (*settings)(void);  // Binds its options to the settings (app/settings.h), NULL if none is kept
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
// Draws the content of the open view inside area, without its lists, timeline and position: the panels (src/shell) draw
// them with Views_DrawList, Views_Playback and Views_DrawTimeline. The area of a view with a scene (View.scene) is the
// whole window, under the panels; that of the others, the room between them
void Views_Draw(Rectangle area);
// The open view has a scene
bool Views_IsScene(void);
// The open view plays sound
bool Views_HasSound(void);
// The open view has lists to draw with Views_DrawList
bool Views_HasList(void);
// The playback of the open view, false if none
bool Views_Playback(ViewPlayback* playback);
void Views_Seek(uint32_t frame, bool seeking);
// Returns an empty rectangle if the open view has no timeline
Rectangle Views_DrawTimeline(Rectangle area);
// The panel around the content of a view without a scene
void Views_DrawPanel(Rectangle area);
// A scroll panel inside that panel, without an edge and a background: the content (its size) is seen in view, moved by
// scroll (<= 0), which the wheel and the bars at its right and bottom change. Shift+wheel scrolls sideways
void Views_ScrollPanel(Rectangle area, Rectangle content, Vector2* scroll, Rectangle* view);
#define VIEWS_SCROLL_BAR 10.0f  // Width of its bars
// The part of the scene that the panels leave free, where an image is fitted (logical pixels, the whole area at first)
void Views_SetFreeArea(Rectangle area);
Rectangle Views_FreeArea(Rectangle area);
// Height at the bottom of the scene covered by a panel: the subtitles are drawn over it (logical pixels, 0 at first)
void Views_SetBottomInset(float height);
float Views_BottomInset(void);
// The same at the sides, at the height of the subtitles
void Views_SetSideInsets(float left, float right);
float Views_LeftInset(void);
float Views_RightInset(void);
// Draws the lists of the open view inside area, in a panel
void Views_DrawList(Rectangle area);
// Binds the options of the views to the settings: once, after they are loaded
void Views_BindSettings(void);
// Adds the actions of the open view to the toolbar, in its sections. Before Views_Draw, which uses their changes
void Views_Toolbar(void);
// Fills the status of the open view. Returns false if no view is open
bool Views_Status(ViewStatus* status);
// Moves the free camera of the open view to position, looking at target. Returns false if the view has no free camera
bool Views_Look(Vector3 position, Vector3 target);

// The name of the character and where it is found, if they are known
void Views_CharacterProperties(Properties* properties, const char* id);

#endif
