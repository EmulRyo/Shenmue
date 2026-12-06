#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "core/dir.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/text.h"
#include "formats/archive/idx.h"
#include "formats/archive/afs.h"

#define AFS_PATH_SIZE 1024
#define AFS_FILENAME_SIZE 64

typedef struct {
    uint32_t    offset;
    uint32_t    size;
} AFS_Entry;

typedef struct {
    char        id[4]; // "AFS\0"
    uint32_t    count;
    AFS_Entry   entries[];
} AFS_Header;

// Path of the IDX file with the same name as the AFS file
static void IdxPath(const char* filepath, char* idxPath, size_t size) {
    const char* lastDot = strrchr(filepath, '.');
    int baseLength = (int)(lastDot != NULL && lastDot > File_GetFilename(filepath) ? lastDot - filepath : strlen(filepath));
    snprintf(idxPath, size, "%.*s.idx", baseLength, filepath);
}

// Loads the entry names from the IDX file with the same name as the AFS file, if it exists
static void LoadEntryNames(const char* filepath, char (*names)[IDX_NAME_SIZE], uint32_t count) {
    char idxPath[AFS_PATH_SIZE];
    IdxPath(filepath, idxPath, sizeof(idxPath));
    if (!FS_FileExists(idxPath)) {
        Log_Debug("  No IDX file found, the files will be named by index\n");
        return;
    }

    if (IDX_LoadEntryNames(idxPath, names, count))
        Log_Debug("  Filenames loaded from: %s\n", idxPath);
}

// Without a name, a PKS takes the index of the unnamed PKF just before it (its textures), so both share a folder
static uint32_t GetEntryIndexName(char (*filenames)[AFS_FILENAME_SIZE], char (*names)[IDX_NAME_SIZE], uint32_t entryID,
    const char* ext) {
    if (entryID == 0 || strcmp(ext, "pks") != 0 || names[entryID - 1][0] != '\0')
        return entryID;
    char pkfFilename[AFS_FILENAME_SIZE];
    snprintf(pkfFilename, sizeof(pkfFilename), "%04u.pkf", entryID - 1);
    return strcmp(filenames[entryID - 1], pkfFilename) == 0 ? entryID - 1 : entryID;
}

static void GetEntryFilename(char (*filenames)[AFS_FILENAME_SIZE], char (*names)[IDX_NAME_SIZE], uint32_t entryID,
    const char* ext) {
    char* filename = filenames[entryID];
    const char* name = names[entryID];
    if (name[0] != '\0')
        snprintf(filename, AFS_FILENAME_SIZE, "%s.%s", name, ext);
    else
        snprintf(filename, AFS_FILENAME_SIZE, "%04u.%s", GetEntryIndexName(filenames, names, entryID, ext), ext);

    // Avoid overwriting a previous entry with the same name
    for (uint32_t i = 0; i < entryID; i++) {
        if (strcmp(filenames[i], filename) == 0) {
            snprintf(filename, AFS_FILENAME_SIZE, "%s_%04u.%s", name[0] != '\0' ? name : "file", entryID, ext);
            break;
        }
    }
}

static bool SaveEntry(FS_File* afsFile, AFS_Entry* entry, const char* outputFilename) {
    uint8_t* buffer = (uint8_t*)malloc(entry->size);
    if (buffer == NULL) {
        Log_Error("[AFS_SaveEntry]: Memory error\n");
        return false;
    }
    FS_Seek(afsFile, entry->offset);
    FS_Read(afsFile, buffer, entry->size);

    FILE* file = fopen(outputFilename, "wb");
    if (file == NULL) {
        Log_Error("[AFS_SaveEntry]: Error creating file %s\n", outputFilename);
        free(buffer);
        return false;
    }
    fwrite(buffer, 1, entry->size, file);
    fclose(file);
    free(buffer);
    return true;
}

static const char* GetEntryExtension(FS_File* afsFile, const AFS_Entry* entry) {
    uint8_t magic[12] = { 0 };
    FS_Seek(afsFile, entry->offset);
    size_t read = FS_Read(afsFile, magic, entry->size < sizeof(magic) ? entry->size : sizeof(magic));
    const char* ext = File_ExtensionFromMagic(magic, read);
    return ext != NULL ? ext : "bin";
}

void AFS_ExtractAllFiles(const char* filepath, const char* outputPath) {
    Log_Info("[AFS_ExtractAllFiles]: Extracting file: %s\n", filepath);
    FS_File* afsFile = FS_Open(filepath);
    if (afsFile == NULL) {
        Log_Error("[AFS_ExtractAllFiles]: Error opening file %s\n", filepath);
        return;
    }

    AFS_Header header;
    if (FS_Read(afsFile, &header, sizeof(AFS_Header)) != sizeof(AFS_Header) || memcmp(header.id, "AFS\0", 4) != 0) {
        Log_Error("[AFS_ExtractAllFiles]: Invalid AFS file %s\n", filepath);
        FS_Close(afsFile);
        return;
    }
    Log_Debug("AFS Header:\n");
    Log_Debug("  ID: %.4s\n", header.id);
    Log_Debug("  File Count: %u\n", header.count);

    AFS_Entry* entries = (AFS_Entry*)malloc(sizeof(AFS_Entry) * header.count);
    char (*names)[IDX_NAME_SIZE] = calloc(header.count, IDX_NAME_SIZE);
    char (*filenames)[AFS_FILENAME_SIZE] = calloc(header.count, AFS_FILENAME_SIZE);
    if (entries == NULL || names == NULL || filenames == NULL) {
        Log_Error("[AFS_ExtractAllFiles]: Memory error\n");
        free(entries);
        free(names);
        free(filenames);
        FS_Close(afsFile);
        return;
    }
    FS_Read(afsFile, entries, sizeof(AFS_Entry) * header.count);

    LoadEntryNames(filepath, names, header.count);

    char outputFolder[AFS_PATH_SIZE];
    File_GetOutputFolder(filepath, outputPath, outputFolder, sizeof(outputFolder));
    MakeDirs(outputFolder);
    Log_Debug("  Output folder: %s\n", outputFolder);

    uint32_t extracted = 0;
    for (uint32_t i = 0; i < header.count; i++) {
        AFS_Entry* entry = &entries[i];
        Log_Debug("  Entry %u: offset = 0x%04X, size = 0x%04X", i, entry->offset, entry->size);
        if (entry->size == 0) {
            Log_Debug(" (empty)\n");
            continue;
        }
        if ((uint64_t)entry->offset + entry->size > FS_Size(afsFile)) {
            Log_Debug(" (out of bounds)\n");
            continue;
        }

        GetEntryFilename(filenames, names, i, GetEntryExtension(afsFile, entry));
        Log_Debug(" -> %s\n", filenames[i]);

        char outputFilename[AFS_PATH_SIZE];
        snprintf(outputFilename, sizeof(outputFilename), "%s/%s", outputFolder, filenames[i]);
        if (SaveEntry(afsFile, entry, outputFilename))
            extracted++;
    }
    Log_Info("[AFS_ExtractAllFiles]: Extracted %u/%u files to %s\n", extracted, header.count, outputFolder);

    free(entries);
    free(names);
    free(filenames);
    FS_Close(afsFile);
}

// The header of the AFS file and its entries, with room for count of them (to be freed with free). NULL if it isn't a valid
// AFS file
static AFS_Entry* LoadEntries(FS_File* afsFile, uint32_t* count) {
    AFS_Header header;
    *count = 0;
    if (!FS_Seek(afsFile, 0) || FS_Read(afsFile, &header, sizeof(AFS_Header)) != sizeof(AFS_Header) || memcmp(header.id, "AFS\0", 4) != 0 ||
        (uint64_t)header.count * sizeof(AFS_Entry) > FS_Size(afsFile))
        return NULL;
    size_t size = sizeof(AFS_Entry) * header.count;
    AFS_Entry* entries = malloc(size > 0 ? size : 1);
    if (entries == NULL || FS_Read(afsFile, entries, size) != size) {
        free(entries);
        return NULL;
    }
    *count = header.count;
    return entries;
}

static bool IsValidEntry(const FS_File* afsFile, const AFS_Entry* entry) {
    return entry->size > 0 && (uint64_t)entry->offset + entry->size <= FS_Size(afsFile);
}

// The data of an entry (to be freed with free), NULL if it can't be read
static uint8_t* ReadEntry(FS_File* afsFile, const AFS_Entry* entry) {
    uint8_t* data = IsValidEntry(afsFile, entry) ? malloc(entry->size) : NULL;
    if (data != NULL && (!FS_Seek(afsFile, entry->offset) || FS_Read(afsFile, data, entry->size) != entry->size)) {
        free(data);
        data = NULL;
    }
    return data;
}

uint8_t* AFS_LoadEntry(const char* filepath, uint32_t index, size_t* size, uint32_t* count) {
    *count = 0;
    FS_File* afsFile = FS_Open(filepath);
    if (afsFile == NULL)
        return NULL;
    uint8_t* data = NULL;
    AFS_Entry* entries = LoadEntries(afsFile, count);
    if (entries != NULL && index < *count && (data = ReadEntry(afsFile, &entries[index])) != NULL)
        *size = entries[index].size;
    free(entries);
    FS_Close(afsFile);
    return data;
}

// Finds the entry with this name in the IDX file, and with the extension ext of its magic if it isn't NULL
static bool FindEntry(FS_File* afsFile, const char* filepath, const char* name, const char* ext, AFS_Entry* found) {
    uint32_t count;
    AFS_Entry* entries = LoadEntries(afsFile, &count);
    char (*names)[IDX_NAME_SIZE] = count > 0 ? calloc(count, IDX_NAME_SIZE) : NULL;
    char idxPath[AFS_PATH_SIZE];
    IdxPath(filepath, idxPath, sizeof(idxPath));
    bool ok = false;
    if (names != NULL && FS_FileExists(idxPath) && IDX_LoadEntryNames(idxPath, names, count)) {
        for (uint32_t i = 0; i < count && !ok; i++) {
            ok = Text_EqualsIgnoreCase(names[i], name) && IsValidEntry(afsFile, &entries[i]) &&
                (ext == NULL || Text_EqualsIgnoreCase(GetEntryExtension(afsFile, &entries[i]), ext));
            if (ok)
                *found = entries[i];
        }
    }
    free(entries);
    free(names);
    return ok;
}

bool AFS_FindFile(FS_File* afsFile, const char* filepath, const char* filename, uint32_t* offset, uint32_t* size) {
    const char* dot = strrchr(filename, '.');
    char name[AFS_FILENAME_SIZE];
    AFS_Entry entry;
    if (dot == NULL || dot == filename || dot - filename >= AFS_FILENAME_SIZE)
        return false;
    snprintf(name, sizeof(name), "%.*s", (int)(dot - filename), filename);
    if (!FindEntry(afsFile, filepath, name, dot + 1, &entry))
        return false;
    *offset = entry.offset;
    *size = entry.size;
    return true;
}

char* AFS_ListNames(const char* filepath, uint32_t* count) {
    *count = 0;
    FS_File* afsFile = FS_Open(filepath);
    if (afsFile == NULL)
        return NULL;
    uint32_t entryCount;
    AFS_Entry* entries = LoadEntries(afsFile, &entryCount);
    char (*names)[IDX_NAME_SIZE] = entryCount > 0 ? calloc(entryCount, IDX_NAME_SIZE) : NULL;
    char* list = entryCount > 0 ? calloc(entryCount, AFS_NAME_SIZE) : NULL;
    char idxPath[AFS_PATH_SIZE];
    IdxPath(filepath, idxPath, sizeof(idxPath));
    if (names != NULL && list != NULL && FS_FileExists(idxPath) && IDX_LoadEntryNames(idxPath, names, entryCount)) {
        for (uint32_t i = 0; i < entryCount; i++) {
            if (names[i][0] == '\0' || !IsValidEntry(afsFile, &entries[i]))
                continue;
            snprintf(list + (size_t)*count * AFS_NAME_SIZE, AFS_NAME_SIZE, "%.*s.%s", IDX_NAME_SIZE, names[i],
                GetEntryExtension(afsFile, &entries[i]));
            (*count)++;
        }
    }
    free(entries);
    free(names);
    FS_Close(afsFile);
    if (*count == 0) {
        free(list);
        return NULL;
    }
    return list;
}

uint8_t* AFS_LoadNamedEntry(const char* filepath, const char* name, size_t* size) {
    FS_File* afsFile = FS_Open(filepath);
    if (afsFile == NULL)
        return NULL;
    AFS_Entry entry;
    uint8_t* data = FindEntry(afsFile, filepath, name, NULL, &entry) ? ReadEntry(afsFile, &entry) : NULL;
    if (data != NULL)
        *size = entry.size;
    FS_Close(afsFile);
    return data;
}
