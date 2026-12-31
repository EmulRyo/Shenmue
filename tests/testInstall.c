#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/filenameDB.h"
#include "app/gameInstall.h"
#include "app/settings.h"
#include "core/dir.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/thread.h"
#include "test.h"
#ifdef _WIN32
#include <share.h>
#endif

// The files of the installed game read from its archives are the extracted ones, with the same names in the same order, also
// from several threads. And the search of the game: in the libraries of Steam, and from the folder that a user chooses

#define THREADS         4
#define WHOLE_SIZE      (1 << 20)   // The bigger files are compared only at their start and at their end
#define PART_SIZE       (64 << 10)

static struct {
    FilePathList    files;          // Of the mount
    size_t          rootLength;
    const char*     content;
    AtomicInt       next;
    AtomicInt       compared;
    AtomicInt       missing;        // Not in the extracted files
    AtomicInt       different;
} s_compare;

static bool SamePart(FS_File* a, FS_File* b, uint64_t position, uint64_t size, uint8_t* bufferA, uint8_t* bufferB) {
    return FS_Seek(a, position) && FS_Seek(b, position) && FS_Read(a, bufferA, (size_t)size) == size &&
        FS_Read(b, bufferB, (size_t)size) == size && memcmp(bufferA, bufferB, (size_t)size) == 0;
}

static void CompareFiles(void* arg) {
    (void)arg;
    uint8_t* bufferA = malloc(WHOLE_SIZE);
    uint8_t* bufferB = malloc(WHOLE_SIZE);
    long i;
    while ((i = Atomic_FetchIncrement(&s_compare.next)) < (long)s_compare.files.count) {
        const char* path = s_compare.files.paths[i];
        char extracted[1024];
        snprintf(extracted, sizeof(extracted), "%s%s", s_compare.content, path + s_compare.rootLength);
        FS_File* b = FS_Open(extracted);
        if (b == NULL) {
            Atomic_FetchIncrement(&s_compare.missing);
            continue;
        }
        FS_File* a = FS_Open(path);
        bool same = a != NULL && FS_Size(a) == FS_Size(b);
        uint64_t size = same ? FS_Size(a) : 0;
        if (same && size <= WHOLE_SIZE)
            same = SamePart(a, b, 0, size, bufferA, bufferB);
        else if (same)
            same = SamePart(a, b, 0, PART_SIZE, bufferA, bufferB) && SamePart(a, b, size - PART_SIZE, PART_SIZE, bufferA, bufferB);
        FS_Close(a);
        FS_Close(b);
        Atomic_FetchIncrement(&s_compare.compared);
        if (!same) {
            fprintf(stderr, "Different: %s\n", extracted);
            Atomic_FetchIncrement(&s_compare.different);
        }
    }
    free(bufferA);
    free(bufferB);
}

// The extracted files of a folder with the extensions are listed in the archives with the same names in the same order. The
// archives can have more: those without a name when the files were extracted
static void CompareLists(const char* installed, const char* content, const char* folder, const char* extensions) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", installed, folder);
    FilePathList a = FS_ListFilesEx(path, extensions, false);
    snprintf(path, sizeof(path), "%s/%s", content, folder);
    FilePathList b = FS_ListFilesEx(path, extensions, false);
    CHECK(b.count > 0, "%s: no files", folder);
    unsigned int found = 0;
    for (unsigned int i = 0; i < a.count && found < b.count; i++)
        found += strcmp(File_GetFilename(a.paths[i]), File_GetFilename(b.paths[found])) == 0;
    CHECK(found == b.count, "%s: %s isn't in the archives, or not in its order", folder, found < b.count ? b.paths[found] : "");
    FS_FreeList(a);
    FS_FreeList(b);
}

static void CheckPaths(const char* installed) {
    char path[1024];
    static const struct { const char* path; bool file, folder; } paths[] = {
        { "scene/01/d000/mapinfo.bin", true, false },
        { "SCENE\\01\\D000\\MAPINFO.BIN", true, false },
        { "scene/01/d000/../../../misc/motion.bin", true, false },
        { "scene/01//./d000/", true, true },
        { "scene/01/d00", false, false },
        { "scene/01/stream/humans.afs/AKMI.pks", true, false },
        { "scene/01/stream/humans.afs/akmi.pkf", true, false },
        { "scene/01/stream/humans.afs/AKMI.xwm", false, false },
        { "scene/01/stream/humans", false, false },
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", installed, paths[i].path);
        // As in raylib, a folder also exists as a file
        CHECK(FS_FileExists(path) == paths[i].file, "%s: exists", paths[i].path);
        CHECK(FS_DirectoryExists(path) == paths[i].folder, "%s: is a folder", paths[i].path);
        // Nothing is written in the folder of the game, whether the path exists or not
        CHECK(FS_IsMounted(path), "%s: is mounted", paths[i].path);
    }
}

void Test_TADMount(const TestContext* context) {
    char installed[GAMEINSTALL_PATH_SIZE];
    if (FS_IsMounted(context->content)) {
        Test_Info("The content folder is the one of the archives: nothing to compare");
        return;
    }
    if (!GameInstall_FindSteam(installed, sizeof(installed))) {
        Test_Info("The game isn't installed");
        return;
    }
    HashTable filenameDB = FilenameDB_Load();
    CHECK(GameInstall_Open(installed, filenameDB), "%s: not Shenmue I", installed);
    HT_Destroy(filenameDB);
    if (GameInstall_Folder() == NULL)
        return;
    CheckPaths(installed);
    CompareLists(installed, context->content, "scene/01/d000", ".mt5;.bin;.pkf;.pks");
    CompareLists(installed, context->content, "scenario", ".scn");
    CompareLists(installed, context->content, "scene/01/stream/pc/eng", ".afs;.idx");

    s_compare.files = FS_ListFilesEx(installed, "FILES*", true);
    s_compare.rootLength = strlen(installed);
    s_compare.content = context->content;
    Thread threads[THREADS];
    for (int i = 0; i < THREADS; i++)
        threads[i] = Thread_Create(CompareFiles, NULL);
    for (int i = 0; i < THREADS; i++) {
        if (threads[i] != NULL)
            Thread_Join(threads[i]);
    }
    CHECK_EQ(Atomic_Load(&s_compare.different), 0, "files different from the extracted ones");
    CHECK(Atomic_Load(&s_compare.compared) > 8000, "%ld files compared", Atomic_Load(&s_compare.compared));
    Test_Info("%u files in the archives, %ld compared, %ld not extracted", s_compare.files.count, Atomic_Load(&s_compare.compared),
        Atomic_Load(&s_compare.missing));
    FS_FreeList(s_compare.files);
    GameInstall_Close();
    CHECK(!FS_IsMounted(installed), "still mounted");
}

static void WriteText(const char* root, const char* name, const char* text) {
    char path[1024], folder[1024];
    snprintf(path, sizeof(path), "%s/%s", root, name);
    snprintf(folder, sizeof(folder), "%.*s", (int)(File_GetFilename(path) - path - 1), path);
    MakeDirs(folder);
    CHECK(File_Save(path, (const uint8_t*)text, strlen(text)), "%s: not written", path);
}

// The content folder found from a folder of root, NULL if none is expected
static void CheckResolve(const char* root, const char* folder, const char* expected) {
    char path[1024], content[GAMEINSTALL_PATH_SIZE], full[1024];
    snprintf(path, sizeof(path), "%s/%s", root, folder);
    snprintf(full, sizeof(full), "%s/%s", root, expected != NULL ? expected : "");
    bool found = GameInstall_Resolve(path, content, sizeof(content));
    CHECK(found == (expected != NULL), "%s: found", folder);
    CHECK(!found || expected == NULL || strcmp(content, full) == 0, "%s: %s, expected %s", folder, content, full);
}

#ifdef _WIN32
static void CloseLater(void* arg) {
    Thread_Sleep(200);
    fclose(arg);
}

// A file that another program has for an instant without sharing it is waited for, and one that doesn't exist isn't
static void CheckLocked(const char* root) {
    char path[1024];
    WriteText(root, "locked/file.bin", "read");
    snprintf(path, sizeof(path), "%s/locked/file.bin", root);
    FILE* owner = _fsopen(path, "rb", _SH_DENYRW);
    CHECK(owner != NULL, "%s: not locked", path);
    if (owner == NULL)
        return;
    FILE* other = fopen(path, "rb");
    CHECK(other == NULL, "a locked file can't be opened");
    if (other != NULL)
        fclose(other);
    Thread thread = Thread_Create(CloseLater, owner);
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryEx(path, &size);
    CHECK(data != NULL && size == 4 && memcmp(data, "read", 4) == 0, "a file locked for an instant is read");
    free(data);
    Thread_Join(thread);
    snprintf(path, sizeof(path), "%s/locked/nothing.bin", root);
    CHECK(FS_Open(path) == NULL, "a file that doesn't exist");
}
#endif

void Test_GameInstall(const TestContext* context) {
    (void)context;
    const char* temp = getenv("TEMP") != NULL ? getenv("TEMP") : "/tmp";
    char root[512], content[GAMEINSTALL_PATH_SIZE], text[2048];
    snprintf(root, sizeof(root), "%s/ShenmueTests-install", temp);
    for (char* c = root; *c != '\0'; c++) {
        if (*c == '\\')
            *c = '/';
    }

#ifdef _WIN32
    CheckLocked(root);
#endif

    // Steam with two libraries: the game is in the second one, whose path has escaped separators
    #define TEST_DATA "library/steamapps/common/SMLaunch/sm1/archives/dx11/data"
    WriteText(root, TEST_DATA "/common_1234.tad", "");
    WriteText(root, TEST_DATA "/disk_1234.tad", "");
    WriteText(root, "library/steamapps/appmanifest_758330.acf",
        "\"AppState\"\n{\n\t\"appid\"\t\t\"758330\"\n\t\"name\"\t\t\"Shenmue I & II\"\n\t\"installdir\"\t\t\"SMLaunch\"\n}\n");
    char escaped[1024];
    size_t length = 0;
    for (const char* c = root; *c != '\0'; c++) {
        if (*c == '/')
            escaped[length++] = '\\';
        escaped[length++] = *c == '/' ? '\\' : *c;
    }
    escaped[length] = '\0';
    snprintf(text, sizeof(text), "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"%s\\\\steam\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"228980\"\t\t\"1\"\n"
        "\t\t}\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"%s\\\\library\"\n\t}\n}\n", escaped, escaped);
    WriteText(root, "steam/steamapps/libraryfolders.vdf", text);
    char steam[600], expected[700];
    snprintf(steam, sizeof(steam), "%s/steam", root);
    snprintf(expected, sizeof(expected), "%s/" TEST_DATA, root);
    bool found = GameInstall_FindInSteam(steam, content, sizeof(content));
    CHECK(found, "not found in the second library");
    CHECK(!found || strcmp(content, expected) == 0, "found in %s, expected %s", content, expected);
    snprintf(steam, sizeof(steam), "%s/nothing", root);
    CHECK(!GameInstall_FindInSteam(steam, content, sizeof(content)), "found without Steam");

    // Any folder that a user can choose
    WriteText(root, "extracted/scene/01/d000/mapinfo.bin", "");
    CheckResolve(root, TEST_DATA, TEST_DATA);
    CheckResolve(root, TEST_DATA "/", TEST_DATA);
    CheckResolve(root, "library/steamapps/common/SMLaunch/sm1", TEST_DATA);
    CheckResolve(root, "library/steamapps/common/SMLaunch", TEST_DATA);
    CheckResolve(root, "library/steamapps/common", TEST_DATA);
    CheckResolve(root, "library/steamapps", TEST_DATA);
    CheckResolve(root, "library", TEST_DATA);
    CheckResolve(root, "extracted", "extracted");
    CheckResolve(root, "steam", NULL);
    CheckResolve(root, "nothing", NULL);
    #undef TEST_DATA

    // The settings are read back, with any character after the first equals sign
    char path[600];
    snprintf(path, sizeof(path), "%s/settings/settings.ini", root);
    remove(path);
    Settings_Load(path);
    CHECK(Settings_Get(SETTINGS_GAME) == NULL, "a setting without a file");
    CHECK(Settings_Set(SETTINGS_GAME, "C:/a=b/c d"), "not saved");
    Settings_Load(NULL);
    CHECK(Settings_Get(SETTINGS_GAME) == NULL, "a setting of another file");
    Settings_Load(path);
    const char* value = Settings_Get(SETTINGS_GAME);
    CHECK(value != NULL && strcmp(value, "C:/a=b/c d") == 0, "read back: %s", value != NULL ? value : "nothing");
    Settings_Load(NULL);
}
