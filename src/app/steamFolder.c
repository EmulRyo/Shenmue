// The folder of Steam, apart from gameInstall.c because windows.h and raylib.h have functions with the same names
#include <stdio.h>
#include <stdlib.h>
#include "app/gameInstall.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static bool ReadRegistry(HKEY root, const char* key, const char* name, char* value, size_t size) {
    DWORD length = (DWORD)size;
    return RegGetValueA(root, key, name, RRF_RT_REG_SZ, NULL, value, &length) == ERROR_SUCCESS && value[0] != '\0';
}

bool GameInstall_SteamFolder(char* folder, size_t size) {
    return ReadRegistry(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", folder, size) ||
        ReadRegistry(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Valve\\Steam", "InstallPath", folder, size);
}
#else
bool GameInstall_SteamFolder(char* folder, size_t size) {
    const char* home = getenv("HOME");
    if (home == NULL)
        return false;
#ifdef __APPLE__
    int length = snprintf(folder, size, "%s/Library/Application Support/Steam", home);
#else
    int length = snprintf(folder, size, "%s/.steam/steam", home);
#endif
    return length > 0 && length < (int)size;
}
#endif
