#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "app/headless.h"
#include "app/pictureFile.h"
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

// The window of the hidden instance, in logical pixels: small, for its buffers with samples, but larger than the pictures,
// which are scaled down
#define WINDOW_SIZE "768x480"

// Changes when the pictures change, so that those of an older version are made again
#define THUMBNAILS_VERSION "3"

static struct {
    char    root[1024];     // The catalog of the folder
    char    folder[1024];   // Of its pictures, empty if there is none
    bool    started;        // For the catalog
    unsigned version;       // Changes with a picture (Thumbnails_Changed)
    int     batch;          // The next one to run, of batches
    int     batches;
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
        if (item->cutscene == NULL || Catalog_FirstScene(item) < 0)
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
    snprintf(path, size, "%s/%s.dds", g_thumbs.folder, name);
    return true;
}

static bool Exists(const char* path) {
    struct stat info;
    return stat(path, &info) == 0;
}

// The PNG file that an older version of the application made instead of a picture
static bool OldPath(const char* path, char* png, size_t size) {
    size_t length = strlen(path);
    if (length < 4 || length >= size)
        return false;
    memcpy(png, path, length - 4);
    memcpy(png + length - 4, ".png", 5);
    return true;
}

bool Thumbnails_Convert(const char* path) {
    char png[1200];
    return OldPath(path, png, sizeof(png)) && Exists(png) && PictureFile_Convert(png, path);
}

// The scripts being written. The pictures are made in batches, each by an instance of its own: the driver keeps the
// memory of the maps that an instance closed, so one that opened all of them would take more than 1 GB
#define BATCH_PICTURES  20
typedef struct {
    FILE*       file;       // Of the last batch, NULL before the first one
    int         batches;
    uint32_t    pictures;   // Of the last batch
    const char* lastMap;    // Open for the cutscenes, NULL if none
    bool        failed;
} Scripts;

static void BatchPath(int batch, char* path, size_t size) {
    snprintf(path, size, "%s/make%d.txt", g_thumbs.folder, batch);
}

// Before an item that opens a file: closes the one before, or starts another batch if the last one has enough pictures.
// Returns false if the script can't be written
static bool StartGroup(Scripts* scripts) {
    if (scripts->file != NULL && scripts->pictures < BATCH_PICTURES) {
        fprintf(scripts->file, "close\n");
        return true;
    }
    if (scripts->file != NULL)
        fclose(scripts->file);
    char path[1100];
    BatchPath(scripts->batches, path, sizeof(path));
    scripts->file = fopen(path, "w");
    if (scripts->file == NULL) {
        Log_Error("[Thumbnails]: Can't write %s\n", path);
        scripts->failed = true;
        return false;
    }
    scripts->batches++;
    scripts->pictures = 0;
    // The shapes of the collisions would hide the maps
    fprintf(scripts->file, "layer off Shapes\n");
    return true;
}

// Adds the commands that make the picture of an item. Returns false if it has one or can't have one
static bool AddItem(Scripts* scripts, CatalogKind kind, const CatalogItem* item) {
    char path[1200], old[1200];
    if (!Thumbnails_Path(kind, item, path, sizeof(path)) || Exists(path))
        return false;
    // It is converted when it is shown
    if (OldPath(path, old, sizeof(old)) && Exists(old))
        return false;
    int scene = Catalog_FirstScene(item);
    if (kind == CATALOG_CHARACTERS && scene < 0)
        return false;
    // The map stays open for its next cutscenes
    const char* mapinfo = kind == CATALOG_CUTSCENES ? item->scenes[scene] : NULL;
    bool open = mapinfo == NULL || scripts->lastMap == NULL || strcmp(scripts->lastMap, mapinfo) != 0;
    if (open && !StartGroup(scripts))
        return false;
    scripts->lastMap = mapinfo;
    scripts->pictures++;
    FILE* script = scripts->file;
    if (kind == CATALOG_MAPS) {
        // Its chosen view and date, else the view of the whole map at the date of the start
        fprintf(script, "open %s\nframes 4\n", item->path);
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
        fprintf(script, "thumb %d %d %s\n", THUMBNAILS_WIDTH, THUMBNAILS_HEIGHT, path);
    }
    else if (kind == CATALOG_CHARACTERS) {
        // The portrait is fitted beside the list, which slides in with the first model of an instance
        int frames = scripts->pictures == 1 ? 40 : 0;
        fprintf(script, "character %s %s\nframes %d\nportrait\nframes 2\nthumb %d %d %s\n", item->id, item->scenes[scene], frames,
            THUMBNAILS_WIDTH, THUMBNAILS_HEIGHT, path);
    }
    else {
        if (open)
            fprintf(script, "open %s\nframes 2\n", mapinfo);
        fprintf(script, "cutscene %s%s%s\nseek %u\nframes 3\nthumb %d %d %s\n", item->id, item->folder[0] != '\0' ? " " : "",
            item->folder, item->cutscene->duration / 3, THUMBNAILS_CUTSCENE_WIDTH, THUMBNAILS_CUTSCENE_HEIGHT, path);
    }
    return true;
}

// Writes the scripts of the missing pictures of the kinds, at most count of the first one: the batches to run. Returns how
// many pictures
static uint32_t WriteScripts(const CatalogKind* kinds, int kindCount, uint32_t count) {
    Scripts scripts = { 0 };
    uint32_t asked = 0;
    for (int k = 0; k < kindCount; k++) {
        uint32_t itemCount;
        const CatalogItem* items = Catalog_Items(kinds[k], &itemCount);
        for (uint32_t i = 0; i < itemCount && i < count && !scripts.failed; i++)
            asked += AddItem(&scripts, kinds[k], &items[i]);
    }
    if (scripts.file != NULL)
        fclose(scripts.file);
    g_thumbs.batch = 0;
    g_thumbs.batches = scripts.batches;
    return asked;
}

// Starts the hidden instance of the application on the script
static bool Spawn(const char* script) {
#ifdef _WIN32
    wchar_t exe[MAX_PATH];
    if (GetModuleFileNameW(NULL, exe, MAX_PATH) == 0)
        return false;
    char arguments[3072];
    snprintf(arguments, sizeof(arguments), " --size " WINDOW_SIZE " --game \"%s\" --headless \"%s\"", g_thumbs.root, script);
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
    char* argv[] = { exe, "--size", WINDOW_SIZE, "--game", g_thumbs.root, "--headless", (char*)script, NULL };
    return posix_spawn(&g_thumbs.process, exe, NULL, NULL, argv, environ) == 0;
#endif
}

// Starts the next batch, if there is one left
static bool SpawnNext(void) {
    if (g_thumbs.batch >= g_thumbs.batches)
        return false;
    char script[1100];
    BatchPath(g_thumbs.batch++, script, sizeof(script));
    if (Spawn(script))
        return true;
    Log_Error("[Thumbnails]: Can't start the application that makes the pictures\n");
    g_thumbs.batches = 0;
    return false;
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
    g_thumbs.batch = g_thumbs.batches = 0;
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
    if (Headless_IsActive() || !Folder() || Thumbnails_Busy())
        return;
    if (g_thumbs.started) {
        SpawnNext();
        return;
    }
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
    uint32_t asked = WriteScripts(kinds, count, UINT32_MAX);
    if (SpawnNext())
        Log_Info("[Thumbnails]: Making %u pictures in %s, in %d batches\n", asked, g_thumbs.folder, g_thumbs.batches);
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
    uint32_t asked = WriteScripts(&kind, 1, count);
    int batches = g_thumbs.batches;
    for (int i = 0; i < batches; i++) {
        if (!SpawnNext())
            return -1;
#ifdef _WIN32
        WaitForSingleObject(g_thumbs.process, INFINITE);
#else
        waitpid(g_thumbs.process, NULL, 0);
        g_thumbs.process = 0;
#endif
        Thumbnails_Busy();
    }
    return (int)asked;
}
