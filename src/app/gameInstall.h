#ifndef __GAME_INSTALL_H__
#define __GAME_INSTALL_H__

#include <stdbool.h>
#include <stddef.h>
#include "core/hashTable.h"

// The files of Shenmue I: those of the game installed by Steam, whose archives are read without extracting them, or a
// folder with the extracted files. The content folder is the one that contains the folder scene: for the installed game, the
// one of its TAD files (sm1/archives/dx11/data), on which they are mounted (tadMount.h)

#define GAMEINSTALL_PATH_SIZE 1024

// Content folder of a folder chosen by the user: that folder, or the one inside it if it is the folder of Steam or any of
// those of the game (SMLaunch, sm1...). Returns false if it has neither the archives nor the extracted files of a game
bool GameInstall_Resolve(const char* folder, char* content, size_t size);
// Content folder of the game installed in any of the libraries of the Steam folder. Returns false if it isn't installed
bool GameInstall_FindInSteam(const char* steam, char* content, size_t size);
// The same with the Steam of this computer
bool GameInstall_FindSteam(char* content, size_t size);
// Folder of Steam. Returns false if it isn't installed
bool GameInstall_SteamFolder(char* folder, size_t size);

// Uses the files of a content folder, mounting its archives with the names of filenameDB (see FilenameDB_Load). No file of
// the previous game can be in use. Returns false if they aren't those of Shenmue I: the previous game is then kept
bool GameInstall_Open(const char* content, HashTable filenameDB);
void GameInstall_Close(void);
// Content folder of the open game, NULL if none
const char* GameInstall_Folder(void);

#endif
