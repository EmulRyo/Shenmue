#ifndef __SHELLMODEL_H__
#define __SHELLMODEL_H__

#include <stdbool.h>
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

typedef struct {
    bool*       sky;
    bool*       weather;
    bool*       date;
    bool*       lights;
} ShellModel_Options;

// Reads the open map if it has changed since the last call. Returns false if no map is open
bool                    ShellModel_Update(void);
// Grows each time that another map is read
uint32_t                ShellModel_Version(void);
const char*             ShellModel_MapName(void);
const char*             ShellModel_MapArea(void);
const ShellModel_Item*  ShellModel_Cutscenes(uint32_t* count);
const ShellModel_Item*  ShellModel_Characters(uint32_t* count);
// The options of the drawing of the open map, false if none
bool                    ShellModel_MapOptions(ShellModel_Options* options);
// Opens a cutscene and plays it. Returns false if it can't be loaded
bool                    ShellModel_PlayCutscene(uint32_t index);
// Draws the open view in the window: the maps and the cutscenes in all of it, without their panels, and the others under
// the title bar, of the given height (logical pixels). bottomInset: what the playback bar covers of the scene. Returns
// false if none is open
bool                    ShellModel_DrawView(float titleHeight, float bottomInset);
// Moves the free camera of the map to a character
void                    ShellModel_LookAtCharacter(uint32_t index);

#ifdef __cplusplus
}
#endif

#endif
