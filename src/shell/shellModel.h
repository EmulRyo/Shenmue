#ifndef __SHELLMODEL_H__
#define __SHELLMODEL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the panels of the new interface show of the open map and of its cutscene, without the headers of the engine, which
// are C: the interface is C++

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char        title[64];
    char        detail[128];
    char        note[16];   // At the right: the duration of a cutscene, the ID of a character
    uint32_t    index;      // Of the cutscene or of the character in the map
} ShellModel_Item;

// Reads the open map if it has changed since the last call. Returns false if no map is open
bool                    ShellModel_Update(void);
// Grows each time that another map is read
uint32_t                ShellModel_Version(void);
const char*             ShellModel_MapName(void);
const char*             ShellModel_MapArea(void);
const ShellModel_Item*  ShellModel_Cutscenes(uint32_t* count);
const ShellModel_Item*  ShellModel_Characters(uint32_t* count);
// The open view, only to know whether it changes. NULL if none
const void*             ShellModel_OpenView(void);
// The open view has a scene (a map, a cutscene, a model, motions, an image): it takes all the window, and the panels are
// over it
bool                    ShellModel_IsScene(void);
// It plays sound
bool                    ShellModel_HasSound(void);
// It has lists for the panel at the left
bool                    ShellModel_HasList(void);
bool                    ShellModel_IsCutscene(void);
// The open view is the map or a cutscene (with or without a map)
bool                    ShellModel_ShowsMap(void);
// What the open view plays
typedef struct {
    uint32_t    frame, duration;
    float       rate;       // Frames per second
    bool        playing;
    bool        seekable;
    bool        timeline;   // The view has a timeline
} ShellModel_Position;

// Returns false if it plays nothing
bool                    ShellModel_Playback(ShellModel_Position* position);
// At each frame while it plays: seeking, the user drags the position to frame
void                    ShellModel_Seek(uint32_t frame, bool seeking);
// The name of the open file and what it contains. Returns false if none is open
bool                    ShellModel_Status(char* file, size_t fileSize, char* info, size_t infoSize);
// The index of the cutscene shown, -1 if none of the open map
int                     ShellModel_PlayingCutscene(void);
// Opens a cutscene and plays it. Returns false if it can't be loaded
bool                    ShellModel_PlayCutscene(uint32_t index);
// The lists of the open map or cutscene, in the area (logical pixels) of the current panel
void                    ShellModel_DrawList(float x, float y, float width, float height);
// The timeline of the open view, in the same way. Returns where its time starts, and its width
float                   ShellModel_DrawTimeline(float x, float y, float width, float height, float* timeWidth);

// What the panels cover of the window (logical pixels)
typedef struct {
    float       title;
    float       left;           // The list; of a scene, at the height of the subtitles
    float       sceneRight;
    float       right;          // The room that the other views leave for the options
    float       bottom;
    float       gap;            // Between them and what is fitted
} ShellModel_Insets;

// Draws the content of the open view, without its lists and position: a scene in the whole window, the others in the room
// left by the title bar and by the panels. Returns false if none is open
bool                    ShellModel_DrawView(const ShellModel_Insets* insets);
// Moves the free camera of the map to a character
void                    ShellModel_LookAtCharacter(uint32_t index);

#ifdef __cplusplus
}
#endif

#endif
