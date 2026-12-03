#ifndef __SETTINGS_H__
#define __SETTINGS_H__

#include <stdbool.h>
#include <stddef.h>

// What the application remembers between runs: a text file with a line <name>=<value> for each setting

#define SETTINGS_PATH_SIZE  1024
#define SETTINGS_GAME       "game"  // Folder of the game chosen by the user (see gameInstall.h)

// The file of the user: %APPDATA%/Shenmue/settings.ini in Windows. Returns false if its folder is unknown
bool Settings_DefaultPath(char* path, size_t size);
// Reads the settings of the file, which may not exist, and saves there the changes. Without it (the headless mode, so that
// the same commands always do the same) there are no settings, and they are lost at the end
void Settings_Load(const char* path);
// NULL if it isn't set. Valid until the settings change
const char* Settings_Get(const char* name);
// Changes the setting and saves the file. Returns false if it can't be saved
bool Settings_Set(const char* name, const char* value);

#endif
