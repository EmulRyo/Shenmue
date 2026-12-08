#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "app/headless.h"
#include "app/settings.h"
#include "app/thumbnails.h"
#include "core/dir.h"
#include "core/log.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

// Changes when the pictures change, so that those of an older version are made again
#define THUMBNAILS_VERSION "2"

static struct {
    char    root[1024];     // The catalog of the folder
    char    folder[1024];   // Of its pictures, empty if there is none
    bool    started;        // For the catalog
    unsigned version;       // Changes with a picture (Thumbnails_Changed)
#ifdef _WIN32
    HANDLE  process;
#else
    pid_t   process;
#endif
} g_thumbs;

// The folder of the pictures of the catalog, created. Returns false if there is none
static bool Folder(void) {
    const char* root = Catalog_Root();
    if (root == NULL)
        return false;
    if (strcmp(root, g_thumbs.root) == 0 && g_thumbs.folder[0] != '\0')
        return true;
    Thumbnails_Stop();
    snprintf(g_thumbs.root, sizeof(g_thumbs.root), "%s", root);
    g_thumbs.folder[0] = '\0';
    g_thumbs.started = false;
    // FNV-1a of the folder of the game and of the version
    uint32_t hash = 2166136261u;
    for (const char* c = root; *c != '\0'; c++)
        hash = (hash ^ (uint8_t)*c) * 16777619u;
    for (const char* c = THUMBNAILS_VERSION; *c != '\0'; c++)
        hash = (hash ^ (uint8_t)*c) * 16777619u;
    char base[1024];
    if (Headless_IsActive()) {
        // Not those of the user: the same images at every run
        const char* temp = getenv("TEMP");
        snprintf(base, sizeof(base), "%s/ShenmueHeadless", temp != NULL ? temp : ".");
    }
    else {
        char settings[1024];
        if (!Settings_DefaultPath(settings, sizeof(settings)))
            return false;
        char* slash = strrchr(settings, '/');
        if (slash != NULL)
            *slash = '\0';
        snprintf(base, sizeof(base), "%s", settings);
    }
    snprintf(g_thumbs.folder, sizeof(g_thumbs.folder), "%s/thumbs/%08x", base, hash);
    for (char* c = g_thumbs.folder; *c != '\0'; c++)
        *c = *c == '\\' ? '/' : *c;
    if (MakeDirs(g_thumbs.folder) != 0) {
        Log_Error("[Thumbnails]: Can't create %s\n", g_thumbs.folder);
        g_thumbs.folder[0] = '\0';
        return false;
    }
    return true;
}

// A name of file from text: letters, digits, '-' and '.', the rest as '_'
static void Append(char* name, size_t size, const char* text) {
    size_t length = strlen(name);
    for (const char* c = text; *c != '\0' && length + 1 < size; c++) {
        char k = *c;
        bool keep = (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9') || k == '-' || k == '.';
        name[length++] = keep ? k : '_';
    }
    name[length] = '\0';
}

static int FirstScene(const CatalogItem* item) {
    for (int s = 0; s < CATALOG_SCENES; s++) {
        if (item->scenes[s] != NULL)
            return s;
    }
    return -1;
}

bool Thumbnails_Path(CatalogKind kind, const CatalogItem* item, char* path, size_t size) {
    if (!Folder())
        return false;
    char name[256] = "";
    const char* root = g_thumbs.root;
    size_t rootLength = strlen(root);
    switch (kind) {
    case CATALOG_MAPS:
        // Its folder in the game, e.g. scene_01_d000_mapinfo.bin
        Append(name, sizeof(name), "map_");
        Append(name, sizeof(name), strncmp(item->path, root, rootLength) == 0 ? item->path + rootLength + 1 : item->path);
        // Made again when its view or its date changes
        if (item->map != NULL && item->map->hasView) {
            const GameDB_Map* map = item->map;
            const WEATHER_Date* date = &map->date;
            int dateValues[6] = { map->viewDate, 0, 0, 0, 0, 0 };
            if (map->viewDate == GAMEDB_DATE_AT) {
                int values[5] = { date->year, date->month, date->day, date->hour, date->minute };
                memcpy(dateValues + 1, values, sizeof(values));
            }
            uint32_t hash = 2166136261u;
            const uint8_t* bytes = (const uint8_t*)map->view;
            for (size_t b = 0; b < sizeof(map->view); b++)
                hash = (hash ^ bytes[b]) * 16777619u;
            bytes = (const uint8_t*)dateValues;
            for (size_t b = 0; b < sizeof(dateValues); b++)
                hash = (hash ^ bytes[b]) * 16777619u;
            snprintf(name + strlen(name), sizeof(name) - strlen(name), "_%08x", hash);
        }
        break;
    case CATALOG_CHARACTERS:
        Append(name, sizeof(name), "chr_");
        Append(name, sizeof(name), item->id);
        break;
    case CATALOG_CUTSCENES:
        if (item->cutscene == NULL || FirstScene(item) < 0)
            return false;
        Append(name, sizeof(name), "cut_");
        Append(name, sizeof(name), item->cutscene->map);
        Append(name, sizeof(name), "_");
        Append(name, sizeof(name), item->cutscene->scenes);
        Append(name, sizeof(name), "_");
        Append(name, sizeof(name), item->id);
        Append(name, sizeof(name), "_");
        Append(name, sizeof(name), item->folder);
        break;
    default:
        return false;
    }
    snprintf(path, size, "%s/%s.png", g_thumbs.folder, name);
    return true;
}

static bool Exists(const char* path) {
    struct stat info;
    return stat(path, &info) == 0;
}

// Adds the commands that make the picture of an item. Returns false if it has one or can't have one
static bool AddItem(FILE* script, CatalogKind kind, const CatalogItem* item, const char** lastMap) {
    char png[1024];
    if (!Thumbnails_Path(kind, item, png, sizeof(png)) || Exists(png))
        return false;
    int scene = FirstScene(item);
    if (kind == CATALOG_MAPS) {
        // Its chosen view and date, else the view of the whole map at the date of the start
        fprintf(script, "close\nopen %s\nframes 4\n", item->path);
        const GameDB_Map* map = item->map;
        GameDB_MapDate viewDate = map != NULL && map->hasView ? map->viewDate : GAMEDB_DATE_DEFAULT;
        if (viewDate == GAMEDB_DATE_AT)
            fprintf(script, "date %04d-%02d-%02d %02d:%02d\n", map->date.year, map->date.month, map->date.day, map->date.hour,
                map->date.minute);
        else
            fprintf(script, "date %s\n", viewDate == GAMEDB_DATE_OFF ? "off" : "default");
        if (map != NULL && map->hasView) {
            const float* view = map->view;
            fprintf(script, "camera %.3f %.3f %.3f %.3f %.3f %.3f\n", view[0], view[1], view[2], view[3], view[4], view[5]);
        }
        fprintf(script, "frames 2\n");
        fprintf(script, "thumb %d %d %s\n", THUMBNAILS_WIDTH, THUMBNAILS_HEIGHT, png);
        *lastMap = NULL;
    }
    else if (kind == CATALOG_CHARACTERS) {
        if (scene < 0)
            return false;
        fprintf(script, "close\ncharacter %s %s\nportrait\nframes 2\nthumb %d %d %s\n", item->id, item->scenes[scene],
            THUMBNAILS_WIDTH, THUMBNAILS_HEIGHT, png);
        *lastMap = NULL;
    }
    else {
        // The map stays open for its next cutscenes
        const char* mapinfo = item->scenes[scene];
        if (*lastMap == NULL || strcmp(*lastMap, mapinfo) != 0)
            fprintf(script, "close\nopen %s\nframes 2\n", mapinfo);
        *lastMap = mapinfo;
        fprintf(script, "cutscene %s%s%s\nseek %u\nframes 3\nthumb %d %d %s\n", item->id, item->folder[0] != '\0' ? " " : "",
            item->folder, item->cutscene->duration / 3, THUMBNAILS_CUTSCENE_WIDTH, THUMBNAILS_CUTSCENE_HEIGHT, png);
    }
    return true;
}

// Writes the script of the missing pictures of the kinds, at most count of the first one. Returns how many
static uint32_t WriteScript(const char* path, const CatalogKind* kinds, int kindCount, uint32_t count) {
    FILE* script = fopen(path, "w");
    if (script == NULL) {
        Log_Error("[Thumbnails]: Can't write %s\n", path);
        return 0;
    }
    // The shapes of the collisions would hide the maps
    fprintf(script, "layer off Shapes\n");
    uint32_t asked = 0;
    const char* lastMap = NULL;
    for (int k = 0; k < kindCount; k++) {
        uint32_t itemCount;
        const CatalogItem* items = Catalog_Items(kinds[k], &itemCount);
        for (uint32_t i = 0; i < itemCount && i < count; i++)
            asked += AddItem(script, kinds[k], &items[i], &lastMap);
    }
    fclose(script);
    return asked;
}

// Starts the hidden instance of the application on the script
static bool Spawn(const char* script) {
#ifdef _WIN32
    wchar_t exe[MAX_PATH];
    if (GetModuleFileNameW(NULL, exe, MAX_PATH) == 0)
        return false;
    char arguments[3072];
    snprintf(arguments, sizeof(arguments), " --game \"%s\" --headless \"%s\"", g_thumbs.root, script);
    wchar_t wide[4096];
    int length = swprintf(wide, 4096, L"\"%ls\"", exe);
    if (length < 0 || MultiByteToWideChar(CP_UTF8, 0, arguments, -1, wide + length, 4096 - length) == 0)
        return false;
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION info;
    if (!CreateProcessW(exe, wide, NULL, NULL, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &startup, &info))
        return false;
    CloseHandle(info.hThread);
    g_thumbs.process = info.hProcess;
    return true;
#else
    char exe[1024];
    ssize_t length = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (length <= 0)
        return false;
    exe[length] = '\0';
    char* argv[] = { exe, "--game", g_thumbs.root, "--headless", (char*)script, NULL };
    return posix_spawn(&g_thumbs.process, exe, NULL, NULL, argv, environ) == 0;
#endif
}

bool Thumbnails_Busy(void) {
#ifdef _WIN32
    if (g_thumbs.process != NULL && WaitForSingleObject(g_thumbs.process, 0) != WAIT_TIMEOUT) {
        CloseHandle(g_thumbs.process);
        g_thumbs.process = NULL;
    }
    return g_thumbs.process != NULL;
#else
    if (g_thumbs.process > 0 && waitpid(g_thumbs.process, NULL, WNOHANG) != 0)
        g_thumbs.process = 0;
    return g_thumbs.process > 0;
#endif
}

void Thumbnails_Stop(void) {
    if (!Thumbnails_Busy())
        return;
#ifdef _WIN32
    TerminateProcess(g_thumbs.process, 0);
    WaitForSingleObject(g_thumbs.process, 5000);
    CloseHandle(g_thumbs.process);
    g_thumbs.process = NULL;
#else
    kill(g_thumbs.process, SIGTERM);
    waitpid(g_thumbs.process, NULL, 0);
    g_thumbs.process = 0;
#endif
}

void Thumbnails_Start(CatalogKind first) {
    if (Headless_IsActive() || !Folder() || g_thumbs.started || Thumbnails_Busy())
        return;
    g_thumbs.started = true;
    CatalogKind kinds[3] = { first, CATALOG_MAPS, CATALOG_CHARACTERS };
    int count = 1;
    static const CatalogKind all[] = { CATALOG_MAPS, CATALOG_CHARACTERS, CATALOG_CUTSCENES };
    for (int k = 0; k < 3; k++) {
        if (all[k] != first)
            kinds[count++] = all[k];
    }
    if (count > 3)
        count = 3;
    char script[1100];
    snprintf(script, sizeof(script), "%s/make.txt", g_thumbs.folder);
    uint32_t asked = WriteScript(script, kinds, count, UINT32_MAX);
    if (asked == 0)
        return;
    if (Spawn(script))
        Log_Info("[Thumbnails]: Making %u pictures in %s\n", asked, g_thumbs.folder);
    else
        Log_Error("[Thumbnails]: Can't start the application that makes the pictures\n");
}

void Thumbnails_Changed(void) {
    // The batch being made would make it only at its end: it starts again with the pictures still missing, those of
    // the tab shown first
    Thumbnails_Stop();
    g_thumbs.started = false;
    g_thumbs.version++;
}

unsigned Thumbnails_Version(void) {
    return g_thumbs.version;
}

int Thumbnails_Make(CatalogKind kind, uint32_t count) {
    if (!Folder() || Thumbnails_Busy())
        return -1;
    char script[1100];
    snprintf(script, sizeof(script), "%s/make.txt", g_thumbs.folder);
    uint32_t asked = WriteScript(script, &kind, 1, count);
    if (asked == 0)
        return 0;
    if (!Spawn(script))
        return -1;
#ifdef _WIN32
    WaitForSingleObject(g_thumbs.process, INFINITE);
#else
    waitpid(g_thumbs.process, NULL, 0);
    g_thumbs.process = 0;
#endif
    Thumbnails_Busy();
    return (int)asked;
}
