#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/gameInstall.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "core/text.h"
#include "formats/archive/tadMount.h"

#define STEAM_APP "758330"                  // Shenmue I & II
#define GAME_DATA "sm1/archives/dx11/data"  // Folder of the TAD files of Shenmue I, in the one of the game

static char g_folder[GAMEINSTALL_PATH_SIZE];

// The files of a game in the folder, in its archives or extracted
static bool HasContent(const char* folder) {
    char scene[GAMEINSTALL_PATH_SIZE];
    snprintf(scene, sizeof(scene), "%s/scene", folder);
    return TADMount_HasArchives(folder) || DirectoryExists(scene);
}

bool GameInstall_Resolve(const char* folder, char* content, size_t size) {
    static const char* const inside[] = {
        "", "/archives/dx11/data", "/" GAME_DATA, "/SMLaunch/" GAME_DATA, "/common/SMLaunch/" GAME_DATA,
        "/steamapps/common/SMLaunch/" GAME_DATA,
    };
    char base[GAMEINSTALL_PATH_SIZE];
    if (snprintf(base, sizeof(base), "%s", folder) >= (int)sizeof(base))
        return false;
    Path_ToSlashes(base);
    for (size_t length = strlen(base); length > 1 && base[length - 1] == '/'; length--)
        base[length - 1] = '\0';
    if (base[0] == '\0')
        return false;
    for (size_t i = 0; i < sizeof(inside) / sizeof(inside[0]); i++) {
        if (snprintf(content, size, "%s%s", base, inside[i]) < (int)size && HasContent(content))
            return true;
    }
    return false;
}

// The next quoted string of a VDF file (the text format of the files of Steam), from *text, which is moved after it.
// Returns false at the end
static bool NextString(const char** text, char* out, size_t size) {
    const char* c = strchr(*text, '"');
    if (c == NULL)
        return false;
    size_t length = 0;
    for (c++; *c != '\0' && *c != '"'; c++) {
        if (*c == '\\' && c[1] != '\0')
            c++;
        if (length + 1 < size)
            out[length++] = *c;
    }
    out[length] = '\0';
    *text = *c == '"' ? c + 1 : c;
    return true;
}

// The next value of a key, from *text. The keys and their values alternate in the files read here, but for the keys of the
// blocks, which have no value: any string equal to the key is taken as one
static bool NextValue(const char** text, const char* key, char* value, size_t size) {
    while (NextString(text, value, size)) {
        if (Text_EqualsIgnoreCase(value, key))
            return NextString(text, value, size);
    }
    return false;
}

// A text file, ended by a null (to be freed with free). NULL if it doesn't exist
static char* LoadText(const char* path) {
    if (!FS_FileExists(path))
        return NULL;
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryEx(path, &size);
    char* text = data != NULL ? realloc(data, size + 1) : NULL;
    if (text == NULL) {
        free(data);
        return NULL;
    }
    text[size] = '\0';
    return text;
}

static bool FindInLibrary(const char* library, char* content, size_t size) {
    char path[GAMEINSTALL_PATH_SIZE], folder[256];
    snprintf(path, sizeof(path), "%s/steamapps/appmanifest_" STEAM_APP ".acf", library);
    char* manifest = LoadText(path);
    if (manifest == NULL)
        return false;
    const char* text = manifest;
    bool found = NextValue(&text, "installdir", folder, sizeof(folder)) &&
        snprintf(content, size, "%s/steamapps/common/%s/" GAME_DATA, library, folder) < (int)size;
    free(manifest);
    if (!found)
        return false;
    Path_ToSlashes(content);
    return TADMount_HasArchives(content);
}

bool GameInstall_FindInSteam(const char* steam, char* content, size_t size) {
    if (FindInLibrary(steam, content, size))
        return true;
    char path[GAMEINSTALL_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/steamapps/libraryfolders.vdf", steam);
    char* libraries = LoadText(path);
    const char* text = libraries;
    bool found = false;
    while (text != NULL && !found && NextValue(&text, "path", path, sizeof(path)))
        found = FindInLibrary(path, content, size);
    free(libraries);
    return found;
}

bool GameInstall_FindSteam(char* content, size_t size) {
    char steam[GAMEINSTALL_PATH_SIZE];
    return GameInstall_SteamFolder(steam, sizeof(steam)) && GameInstall_FindInSteam(steam, content, size);
}

// Mounts the archives of the folder if it has them. Returns false if the files aren't those of Shenmue I, the only game
// with Dobuita (D000)
static bool Use(const char* content, HashTable filenameDB) {
    FS_Unmount();
    if (TADMount_HasArchives(content))
        TADMount_Mount(content, filenameDB);
    char map[GAMEINSTALL_PATH_SIZE + 32];
    snprintf(map, sizeof(map), "%s/scene/01/d000/mapinfo.bin", content);
    if (FS_FileExists(map))
        return true;
    FS_Unmount();
    return false;
}

bool GameInstall_Open(const char* content, HashTable filenameDB) {
    if (strlen(content) >= sizeof(g_folder))
        return false;
    if (!Use(content, filenameDB)) {
        Log_Warning("The files of %s aren't those of Shenmue I\n", content);
        if (g_folder[0] != '\0' && !Use(g_folder, filenameDB))
            g_folder[0] = '\0';
        return false;
    }
    snprintf(g_folder, sizeof(g_folder), "%s", content);
    return true;
}

void GameInstall_Close(void) {
    FS_Unmount();
    g_folder[0] = '\0';
}

const char* GameInstall_Folder(void) {
    return g_folder[0] != '\0' ? g_folder : NULL;
}
