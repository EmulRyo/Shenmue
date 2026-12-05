#ifndef __APPACTIONS_H__
#define __APPACTIONS_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// The actions of the application, whatever interface shows them

// At the start: the database of the names of the files and, if folder is given, the game inside it. Without folder, the
// game is searched in the folder that the user chose, then where Steam installed it, if search is true
void AppActions_Init(const char* folder, bool search);
// Asks for the folder of the game, and remembers it. Closes the views, which can be using the files of the previous one
void AppActions_ChooseGame(void);
// The last folder chosen by the user has no game
bool AppActions_IsGameNotFound(void);
// Asks for TAD archives, and extracts them
void AppActions_ExtractTAD(void);
// What the open view exports, for the tooltips. NULL if nothing
const char* AppActions_ExportName(void);
// Asks for the file of the export of the open view
void AppActions_Export(void);

#ifdef __cplusplus
}
#endif

#endif
