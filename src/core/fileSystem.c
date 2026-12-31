#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/thread.h"
#include "formats/archive/afs.h"

#define PATH_SIZE 1024
#define LOCKED_WAIT 2000    // Milliseconds that a file in use by another program is waited for
#define LOCKED_STEP 10

struct FS_File {
    FILE*       file;       // The file, or the archive that contains it
    uint64_t    offset;     // Of its data in file
    uint64_t    size;
    uint64_t    position;
};

typedef struct {
    char*       path;
    uint32_t    archive;    // Index in g_mount.archives
    uint32_t    order;      // Index in the entries given to FS_Mount
    uint64_t    offset;
    uint64_t    size;
} Entry;

// The entries are sorted by path, so the files of a folder are together, in the order in which Windows lists them
static struct {
    char        root[PATH_SIZE]; // Normalized, empty without a mount
    uint32_t    count;
    Entry*      entries;
    uint32_t    archiveCount;
    char**      archives;
} g_mount;

// The order of the names in a folder: ignoring the case, and a folder before the names that start with its name
static int SortValue(char c) {
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 'A';
    return c == '/' ? 1 : (unsigned char)c;
}

static int ComparePaths(const char* a, const char* b) {
    while (*a != '\0' && SortValue(*a) == SortValue(*b)) {
        a++;
        b++;
    }
    return SortValue(*a) - SortValue(*b);
}

static bool StartsWith(const char* path, const char* prefix) {
    for (; *prefix != '\0'; path++, prefix++) {
        if (SortValue(*path) != SortValue(*prefix))
            return false;
    }
    return true;
}

// The path with / separators, and without empty components, "." and "..". Returns false if it doesn't fit
static bool Normalize(const char* path, char* out, size_t size) {
    size_t length = 0;
    if (*path == '/' || *path == '\\') {
        out[length++] = '/';
        if (path[1] == '/' || path[1] == '\\') // \\server\folder
            out[length++] = '/';
    }
    size_t start = length;
    while (*path != '\0') {
        size_t count = strcspn(path, "/\\");
        bool parent = count == 2 && path[0] == '.' && path[1] == '.';
        size_t last = length;
        while (last > start && out[last - 1] != '/')
            last--;
        bool canRemove = length > start && !(length - last == 2 && out[last] == '.' && out[last + 1] == '.');
        if (parent && canRemove)
            length = last > start ? last - 1 : start;
        else if (count > 0 && !(count == 1 && path[0] == '.')) {
            if (length + count + 2 > size)
                return false;
            if (length > start)
                out[length++] = '/';
            memcpy(out + length, path, count);
            length += count;
        }
        path += count;
        while (*path == '/' || *path == '\\')
            path++;
    }
    out[length] = '\0';
    return true;
}

// The path relative to the root of the mount (empty for the root), in buffer. NULL if it isn't inside it
static const char* MountPath(const char* path, char* buffer, size_t size) {
    if (g_mount.root[0] == '\0' || !Normalize(path, buffer, size) || !StartsWith(buffer, g_mount.root))
        return NULL;
    const char* relative = buffer + strlen(g_mount.root);
    return *relative == '/' ? relative + 1 : *relative == '\0' ? relative : NULL;
}

// Index of the first entry not before path
static uint32_t LowerBound(const char* path) {
    uint32_t first = 0, last = g_mount.count;
    while (first < last) {
        uint32_t middle = first + (last - first) / 2;
        if (ComparePaths(g_mount.entries[middle].path, path) < 0)
            first = middle + 1;
        else
            last = middle;
    }
    return first;
}

static const Entry* FindEntry(const char* relative) {
    uint32_t i = LowerBound(relative);
    return i < g_mount.count && ComparePaths(g_mount.entries[i].path, relative) == 0 ? &g_mount.entries[i] : NULL;
}

// The entries inside a folder: from first to last, not included. prefix is the folder with a separator at its end, empty
// for the root. Returns false if there are none
static bool FolderEntries(const char* relative, char* prefix, size_t size, uint32_t* first, uint32_t* last) {
    snprintf(prefix, size, "%s%s", relative, relative[0] != '\0' ? "/" : "");
    *first = LowerBound(prefix);
    uint32_t end = g_mount.count, start = *first;
    while (start < end) {
        uint32_t middle = start + (end - start) / 2;
        if (StartsWith(g_mount.entries[middle].path, prefix))
            start = middle + 1;
        else
            end = middle;
    }
    *last = start;
    return *last > *first;
}

static bool IsMountFolder(const char* relative) {
    char prefix[PATH_SIZE];
    uint32_t first, last;
    return FolderEntries(relative, prefix, sizeof(prefix), &first, &last);
}

static bool SeekFile(FILE* file, uint64_t position, int origin) {
#ifdef _WIN32
    return _fseeki64(file, (int64_t)position, origin) == 0;
#else
    return fseeko(file, (off_t)position, origin) == 0;
#endif
}

// The last fopen failed because another program has the file open without sharing it
static bool IsLocked(void) {
#ifdef _WIN32
    return _doserrno == 32 || _doserrno == 33;  // ERROR_SHARING_VIOLATION, ERROR_LOCK_VIOLATION
#else
    return false;
#endif
}

// Another program can have a file for an instant (an antivirus, a copy). What is loaded goes on without the files that can't
// be opened: e.g. a cutscene without kok_hm.bin draws the hands of the body of Lan Di instead of the detailed ones
static FILE* OpenShared(const char* path) {
    FILE* file = fopen(path, "rb");
    for (int waited = 0; file == NULL && IsLocked() && waited < LOCKED_WAIT; waited += LOCKED_STEP) {
        if (waited == 0)
            Log_Warning("[FS_Open]: In use by another program, waiting for it: %s\n", path);
        Thread_Sleep(LOCKED_STEP);
        file = fopen(path, "rb");
    }
    return file;
}

static FS_File* OpenRange(const char* path, uint64_t offset, uint64_t size, bool whole) {
    FS_File* file = calloc(1, sizeof(FS_File));
    if (file == NULL)
        return NULL;
    file->file = OpenShared(path);
    if (file->file == NULL) {
        free(file);
        return NULL;
    }
    file->offset = offset;
    file->size = size;
    if (whole && SeekFile(file->file, 0, SEEK_END)) {
#ifdef _WIN32
        int64_t end = _ftelli64(file->file);
#else
        int64_t end = (int64_t)ftello(file->file);
#endif
        file->size = end > 0 ? (uint64_t)end : 0;
    }
    if (!SeekFile(file->file, offset, SEEK_SET)) {
        FS_Close(file);
        return NULL;
    }
    return file;
}

// A file of the mount or of the disk
static FS_File* OpenFile(const char* path) {
    char buffer[PATH_SIZE];
    const char* relative = MountPath(path, buffer, sizeof(buffer));
    const Entry* entry = relative != NULL ? FindEntry(relative) : NULL;
    if (entry != NULL)
        return OpenRange(g_mount.archives[entry->archive], entry->offset, entry->size, false);
    return OpenRange(path, 0, 0, true);
}

// A file of an AFS archive: <archive>.afs/<name>.<extension>
static FS_File* OpenArchived(const char* path) {
    const char* slash = NULL;
    for (const char* c = path; *c != '\0'; c++) {
        if (*c == '/' || *c == '\\')
            slash = c;
    }
    if (slash == NULL || slash - path < 4 || slash - path >= PATH_SIZE || !StartsWith(slash - 4, ".afs"))
        return NULL;
    char archive[PATH_SIZE];
    snprintf(archive, sizeof(archive), "%.*s", (int)(slash - path), path);
    if (DirectoryExists(archive))
        return NULL;
    FS_File* file = OpenFile(archive);
    uint32_t offset, size;
    if (file == NULL)
        return NULL;
    if (!AFS_FindFile(file, archive, slash + 1, &offset, &size)) {
        FS_Close(file);
        return NULL;
    }
    file->offset += offset;
    file->size = size;
    FS_Seek(file, 0);
    return file;
}

FS_File* FS_Open(const char* path) {
    FS_File* file = OpenFile(path);
    return file != NULL ? file : OpenArchived(path);
}

void FS_Close(FS_File* file) {
    if (file == NULL)
        return;
    fclose(file->file);
    free(file);
}

uint64_t FS_Size(const FS_File* file) {
    return file->size;
}

bool FS_Seek(FS_File* file, uint64_t position) {
    if (position > file->size || !SeekFile(file->file, file->offset + position, SEEK_SET))
        return false;
    file->position = position;
    return true;
}

size_t FS_Read(FS_File* file, void* buffer, size_t size) {
    uint64_t left = file->size - file->position;
    size_t read = fread(buffer, 1, size < left ? size : (size_t)left, file->file);
    file->position += read;
    return read;
}

bool FS_IsMounted(const char* path) {
    char buffer[PATH_SIZE];
    return MountPath(path, buffer, sizeof(buffer)) != NULL;
}

bool FS_FileExists(const char* path) {
    char buffer[PATH_SIZE];
    const char* relative = MountPath(path, buffer, sizeof(buffer));
    if ((relative != NULL && (FindEntry(relative) != NULL || IsMountFolder(relative))) || FileExists(path))
        return true;
    FS_File* file = OpenArchived(path);
    FS_Close(file);
    return file != NULL;
}

bool FS_DirectoryExists(const char* path) {
    char buffer[PATH_SIZE];
    const char* relative = MountPath(path, buffer, sizeof(buffer));
    return (relative != NULL && IsMountFolder(relative)) || DirectoryExists(path);
}

// Adds a path to the list, with the memory of raylib: UnloadDirectoryFiles frees it, as those of the disk
static bool AddPath(FilePathList* list, uint32_t* capacity, const char* path) {
    if (list->count == *capacity) {
        uint32_t grown = *capacity > 0 ? *capacity * 2 : 64;
        char** paths = MemRealloc(list->paths, (unsigned int)(grown * sizeof(char*)));
        if (paths == NULL)
            return false;
        list->paths = paths;
        *capacity = grown;
    }
    size_t length = strlen(path) + 1;
    char* copy = MemAlloc((unsigned int)length);
    if (copy == NULL)
        return false;
    memcpy(copy, path, length);
    list->paths[list->count++] = copy;
    return true;
}

// Adds the files of a folder of the mount, whose paths start with folder as the caller wrote it
static void ListMount(const char* relative, const char* folder, const char* filter, bool recursive, FilePathList* list, uint32_t* capacity) {
    char prefix[PATH_SIZE];
    uint32_t i, last;
    if (!FolderEntries(relative, prefix, sizeof(prefix), &i, &last))
        return;
    size_t prefixLength = strlen(prefix);
    bool all = strstr(filter, "*.*") != NULL;
    while (i < last) {
        const char* name = g_mount.entries[i].path + prefixLength;
        size_t length = strcspn(name, "/");
        char path[PATH_SIZE];
        snprintf(path, sizeof(path), "%s\\%.*s", folder, (int)length, name);
        if (name[length] == '\0') {
            if (all || strstr(filter, "FILES*") != NULL || IsFileExtension(path, filter))
                AddPath(list, capacity, path);
            i++;
            continue;
        }
        if (all || strstr(filter, "DIRS*") != NULL)
            AddPath(list, capacity, path);
        char child[PATH_SIZE], childPrefix[PATH_SIZE];
        snprintf(child, sizeof(child), "%s%.*s", prefix, (int)length, name);
        if (recursive)
            ListMount(child, path, filter, recursive, list, capacity);
        uint32_t first;
        FolderEntries(child, childPrefix, sizeof(childPrefix), &first, &i);
    }
}

FilePathList FS_ListFilesEx(const char* folder, const char* filter, bool recursive) {
    char buffer[PATH_SIZE];
    const char* relative = MountPath(folder, buffer, sizeof(buffer));
    if (relative == NULL || !IsMountFolder(relative))
        return LoadDirectoryFilesEx(folder, filter, recursive);
    FilePathList list = { 0 };
    uint32_t capacity = 0;
    // Without a filter, raylib lists the files but not the folders
    ListMount(relative, folder, filter != NULL && filter[0] != '\0' ? filter : "FILES*", recursive, &list, &capacity);
    return list;
}

FilePathList FS_ListFiles(const char* folder) {
    return FS_ListFilesEx(folder, "*.*", false);
}

void FS_FreeList(FilePathList list) {
    UnloadDirectoryFiles(list);
}

static char* CopyString(const char* text) {
    size_t length = strlen(text) + 1;
    char* copy = malloc(length);
    return copy != NULL ? memcpy(copy, text, length) : NULL;
}

// Index of the archive in g_mount.archives, added if it is new. UINT32_MAX on memory error
static uint32_t AddArchive(const char* path) {
    for (uint32_t i = 0; i < g_mount.archiveCount; i++) {
        if (strcmp(g_mount.archives[i], path) == 0)
            return i;
    }
    char** archives = realloc(g_mount.archives, (g_mount.archiveCount + 1) * sizeof(char*));
    if (archives == NULL)
        return UINT32_MAX;
    g_mount.archives = archives;
    char* copy = CopyString(path);
    if (copy == NULL)
        return UINT32_MAX;
    archives[g_mount.archiveCount] = copy;
    return g_mount.archiveCount++;
}

static int CompareEntries(const void* a, const void* b) {
    const Entry* entryA = a;
    const Entry* entryB = b;
    int order = ComparePaths(entryA->path, entryB->path);
    return order != 0 ? order : entryA->order < entryB->order ? -1 : entryA->order > entryB->order;
}

bool FS_Mount(const char* root, const FS_Entry* entries, uint32_t count) {
    FS_Unmount();
    char normalized[PATH_SIZE];
    if (count == 0 || !Normalize(root, normalized, sizeof(normalized)))
        return false;
    g_mount.entries = calloc(count, sizeof(Entry));
    bool ok = g_mount.entries != NULL;
    for (uint32_t i = 0; i < count && ok; i++) {
        uint32_t archive = AddArchive(entries[i].archive);
        char* path = CopyString(entries[i].path);
        ok = archive != UINT32_MAX && path != NULL;
        g_mount.entries[g_mount.count++] = (Entry) { path, archive, i, entries[i].offset, entries[i].size };
    }
    if (!ok) {
        Log_Error("[FS_Mount]: Memory error\n");
        FS_Unmount();
        return false;
    }
    qsort(g_mount.entries, g_mount.count, sizeof(Entry), CompareEntries);
    // The last one of those with the same path
    uint32_t kept = 0;
    for (uint32_t i = 0; i < g_mount.count; i++) {
        if (kept > 0 && ComparePaths(g_mount.entries[kept - 1].path, g_mount.entries[i].path) == 0)
            free(g_mount.entries[--kept].path);
        g_mount.entries[kept++] = g_mount.entries[i];
    }
    g_mount.count = kept;
    snprintf(g_mount.root, sizeof(g_mount.root), "%s", normalized);
    return true;
}

void FS_Unmount(void) {
    for (uint32_t i = 0; i < g_mount.count; i++)
        free(g_mount.entries[i].path);
    free(g_mount.entries);
    for (uint32_t i = 0; i < g_mount.archiveCount; i++)
        free(g_mount.archives[i]);
    free(g_mount.archives);
    memset(&g_mount, 0, sizeof(g_mount));
}
