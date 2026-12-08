#ifndef __THUMBNAILS_H__
#define __THUMBNAILS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "game/catalog.h"

// The pictures of the items of the home screen: a map from its best camera (GameDB_Map.camera), without its characters;
// the head and the shoulders of a character; a frame of a cutscene at a third of its duration. They are made by a hidden
// instance of the application in the headless mode (app/headless.h), at a low priority, so that the interface doesn't
// stop while the maps load, and kept as PNG files in %APPDATA%/Shenmue/thumbs/<key>/, a folder per game folder (in the
// temporary folder in the headless mode). Nothing is written in the game folder

#define THUMBNAILS_WIDTH    480     // Of the maps and the characters (16:9)
#define THUMBNAILS_HEIGHT   270
#define THUMBNAILS_CUTSCENE_WIDTH  320  // 4:3, the screen of the game
#define THUMBNAILS_CUTSCENE_HEIGHT 240

// The PNG file of the picture of an item of the catalog (Catalog_Root), whether it exists or not. Returns false for the
// kinds without pictures
bool Thumbnails_Path(CatalogKind kind, const CatalogItem* item, char* path, size_t size);

// Starts making the pictures that are missing, those of the kind first, unless they are being made. Once per catalog,
// and again after Thumbnails_Changed
void Thumbnails_Start(CatalogKind first);
// The picture of an item changes (the view of a map was saved): the batch being made stops, the missing ones are made
// again at the next Thumbnails_Start, and Thumbnails_Version changes so that the pictures shown are loaded again
void Thumbnails_Changed(void);
unsigned Thumbnails_Version(void);
// The pictures are being made
bool Thumbnails_Busy(void);
// Stops making them, at the end of the application or before the catalog changes
void Thumbnails_Stop(void);

// Makes the pictures missing of the first count items of a kind and waits for them (the headless mode). Returns how many
// were asked, -1 if the hidden instance couldn't be started
int Thumbnails_Make(CatalogKind kind, uint32_t count);

#endif
