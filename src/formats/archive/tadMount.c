#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <raylib.h>
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/hashTable.h"
#include "core/log.h"
#include "core/path.h"
#include "core/stringBuilder.h"
#include "core/text.h"
#include "formats/archive/tad.h"
#include "formats/archive/tadMount.h"

#define PATH_SIZE 1024
#define TAD_ENTRIES_OFFSET 0x3C
#define TAD_ENTRY_SIZE 0x20

typedef struct {
    uint8_t*    buffer;             // The TAD file
    char        tacPath[PATH_SIZE];
    uint64_t    tacSize;
    int64_t     timestamp;
    uint32_t    count;
} Archive;

static bool IsArchive(const char* path, const char* prefix) {
    return TextFindIndex(Text_ToLower(GetFileName(path)), prefix) == 0;
}

bool TADMount_HasArchives(const char* folder) {
    if (!DirectoryExists(folder))
        return false;
    FilePathList files = LoadDirectoryFilesEx(folder, ".tad", false);
    bool common = false, disk = false;
    for (unsigned int i = 0; i < files.count; i++) {
        common |= IsArchive(files.paths[i], "common_");
        disk |= IsArchive(files.paths[i], "disk_");
    }
    UnloadDirectoryFiles(files);
    return common && disk;
}

static bool LoadArchive(const char* path, Archive* archive) {
    memset(archive, 0, sizeof(*archive));
    snprintf(archive->tacPath, sizeof(archive->tacPath), "%.*stac", (int)strlen(path) - 3, path);
    FS_File* tac = FS_Open(archive->tacPath);
    if (tac == NULL) {
        Log_Warning("[TADMount]: %s has no TAC file\n", path);
        return false;
    }
    archive->tacSize = FS_Size(tac);
    FS_Close(tac);
    size_t size = 0;
    archive->buffer = File_LoadToMemoryEx(path, &size);
    if (archive->buffer == NULL)
        return false;
    const TADHeader* header = (const TADHeader*)archive->buffer;
    if (size < TAD_ENTRIES_OFFSET || header->fileCount > (size - TAD_ENTRIES_OFFSET) / TAD_ENTRY_SIZE) {
        Log_Error("[TADMount]: %s is too small for its entries\n", path);
        free(archive->buffer);
        return false;
    }
    archive->timestamp = (int64_t)header->timestamp;
    archive->count = (uint32_t)header->fileCount;
    return true;
}

// The newest one last, so its files are used: the updates of the game are archives with the new version of some files
static int CompareArchives(const void* a, const void* b) {
    const Archive* archiveA = a;
    const Archive* archiveB = b;
    if (archiveA->timestamp != archiveB->timestamp)
        return archiveA->timestamp < archiveB->timestamp ? -1 : 1;
    return strcmp(archiveA->tacPath, archiveB->tacPath);
}

// The path of an entry, as TAD_SaveEntry names its file: without an extension (the name is unknown), the one of its magic.
// Returns false if it can't be read
static bool EntryPath(FS_File* tac, TADFileEntry* entry, HashTable filenameDB, StringBuilder sb, char* path, size_t size) {
    SB_Clear(sb);
    size_t offset = TAD_GetEntryRelPath(entry, filenameDB, sb);
    const char* relative = SB_CStrOffset(sb, offset);
    while (*relative == '/')
        relative++;
    const char* ext = NULL;
    if (strrchr(Path_LastComponent(relative), '.') == NULL) {
        uint8_t magic[18] = { 0 };
        size_t length = entry->size < sizeof(magic) ? entry->size : sizeof(magic);
        if (!FS_Seek(tac, entry->offset) || FS_Read(tac, magic, length) != length)
            return false;
        ext = File_ExtensionFromMagic(magic, length);
    }
    int length = snprintf(path, size, "%s%s%s", relative, ext != NULL ? "." : "", ext != NULL ? ext : "");
    return length > 0 && length < (int)size;
}

// Adds the files of an archive to entries, with their paths in paths
static uint32_t AddEntries(Archive* archive, HashTable filenameDB, StringBuilder sb, FS_Entry* entries, char (*paths)[256]) {
    FS_File* tac = FS_Open(archive->tacPath);
    if (tac == NULL)
        return 0;
    uint32_t added = 0;
    for (uint32_t i = 0; i < archive->count; i++) {
        TADFileEntry* entry = TAD_GetEntry(archive->buffer, i);
        if (entry->size == 0 || (uint64_t)entry->offset + entry->size > archive->tacSize ||
            !EntryPath(tac, entry, filenameDB, sb, paths[added], sizeof(paths[added])))
            continue;
        entries[added] = (FS_Entry) { paths[added], archive->tacPath, entry->offset, entry->size };
        added++;
    }
    FS_Close(tac);
    return added;
}

bool TADMount_Mount(const char* folder, HashTable filenameDB) {
    FilePathList files = LoadDirectoryFilesEx(folder, ".tad", false);
    Archive* archives = calloc(files.count + 1, sizeof(Archive));
    uint32_t archiveCount = 0, total = 0;
    for (unsigned int i = 0; i < files.count && archives != NULL; i++) {
        if (!IsArchive(files.paths[i], "shaders_") && LoadArchive(files.paths[i], &archives[archiveCount]))
            total += archives[archiveCount++].count;
    }
    UnloadDirectoryFiles(files);

    FS_Entry* entries = malloc((total + 1) * sizeof(FS_Entry));
    char (*paths)[256] = malloc((total + 1) * sizeof(*paths));
    bool mounted = false;
    if (entries != NULL && paths != NULL) {
        if (archiveCount > 0)
            qsort(archives, archiveCount, sizeof(Archive), CompareArchives);
        StringBuilder sb = SB_Create(512);
        uint32_t count = 0;
        for (uint32_t i = 0; i < archiveCount; i++)
            count += AddEntries(&archives[i], filenameDB, sb, &entries[count], &paths[count]);
        SB_Destroy(sb);
        mounted = FS_Mount(folder, entries, count);
        if (mounted)
            Log_Info("Mounted %u files of %u TAD files of %s\n", count, archiveCount, folder);
    }
    for (uint32_t i = 0; i < archiveCount; i++)
        free(archives[i].buffer);
    free(archives);
    free(entries);
    free(paths);
    return mounted;
}
