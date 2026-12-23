#ifndef __CATALOG_H__
#define __CATALOG_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "app/gameDB.h"

// What the game folder contains, by kind, with the names of the databases (app/gameDB.h): the list of the home screen.
// The items of a kind are sorted by group, and by title in each group, so the items of a group follow each other

typedef enum {
    CATALOG_MAPS,
    CATALOG_CHARACTERS,
    CATALOG_CUTSCENES,  // Of the index of the database (GameDB_Cutscenes), of the maps found
    CATALOG_SOUNDS,     // Music, sound banks and voices
    CATALOG_FILES,
    CATALOG_KINDS
} CatalogKind;

#define CATALOG_SCENES 3    // Scenes (discs) of Shenmue I: scene/01 to scene/03

typedef struct {
    const char* group;      // Title of its group
    int         rank;       // Of its group: the groups are sorted by rank, then by title
    const char* title;      // For a cutscene, its subtitle between quotes, or "No dialogue"
    const char* detail;     // e.g. the ID of a map, or the names of the characters of a cutscene; empty if none
    const char* note;       // e.g. the discs of a map, empty if none
    const char* path;       // The file it opens: for a map, its mapinfo.bin of the first scene that has it; for a
                            // character, the folder of the first scene that has its model (e.g. .../scene/01)
    uint32_t    order;      // In its group, before the title (the cutscenes in the order of their map)
    const char* id;         // For a character, its ID; for a cutscene, the number of its SCEX chunk or its file (see
                            // GameDB_Cutscene); empty otherwise
    const char* folder;     // For a cutscene loaded by the program, its package; empty otherwise
    const GameDB_Cutscene* cutscene; // For a cutscene, NULL otherwise: the first of those that the program plays one
                                     // after the other (GameDB_Cutscene.next), which are a single item
    const char* characters; // For a cutscene, the IDs of the characters of all of them with a name, separated by spaces
    const char* subtitle;   // For a cutscene, the first line of their subtitles, empty if none
    const char* chain;      // For a cutscene, their numbers (or files), separated by commas
    uint32_t    chainCount; // For a cutscene, how many
    bool        archive;    // An AFS archive of streamed music or voices, whose entries are opened (formats/archive/afs.h,
                            // AFS_ListNames, and <path>/<name> as core/fileSystem.h opens them)
    const GameDB_Map* map;  // For a map in the database, NULL otherwise
    const GameDB_Character* character; // For a character, NULL otherwise
    const char* scenes[CATALOG_SCENES]; // For a map or a cutscene, the mapinfo.bin in each scene (scene/01 to
                                        // scene/03), and for a character the folder of the scenes with its model; NULL
                                        // if none
} CatalogItem;

typedef struct {
    const char* title;
    uint32_t    first;      // Index of its first item
    uint32_t    count;
} CatalogGroup;

// Lists the files of the game folder root (on disk or mounted, core/fileSystem.h). Replaces the previous catalog.
// Returns false if the folder has no file
bool Catalog_Build(const char* root);
void Catalog_Free(void);
// The folder of the catalog, NULL if none
const char* Catalog_Root(void);

const CatalogItem* Catalog_Items(CatalogKind kind, uint32_t* count);
const CatalogGroup* Catalog_Groups(CatalogKind kind, uint32_t* count);
// The first scene that has the item (its index in scenes), -1 if none
int Catalog_FirstScene(const CatalogItem* item);

#endif
