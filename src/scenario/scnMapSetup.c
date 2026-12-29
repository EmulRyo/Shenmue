#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/path.h"
#include "core/text.h"
#include "formats/archive/afs.h"
#include "scenario/scnMapInternal.h"

#define SCNMAP_CHUNK_DATA   8       // Size of the header of a chunk

// A word of the data of a chunk (NULL: none): false after its end
static bool ChunkWord(const MAPINFO_File* file, const MAPINFO_Chunk* chunk, uint32_t index, int32_t* value) {
    if (chunk == NULL || SCNMAP_CHUNK_DATA + (index + 1) * 4 > chunk->size)
        return false;
    *value = (int32_t)Bytes_ReadU32(file->data + chunk->offset + SCNMAP_CHUNK_DATA + index * 4);
    return true;
}

uint32_t SCNMap_HiddenSlots(const MAPINFO_File* file) {
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "MAPD");
    uint32_t slots = 0;
    int32_t slot;
    for (uint32_t i = 0; ChunkWord(file, chunk, i, &slot) && slot != -1; i++) {
        if (slot >= 0 && slot < SCNMAP_SLOTS)
            slots |= 1u << slot;
    }
    return slots;
}

void SCNMap_SetupFromMapinfo(const MAPINFO_File* file, SCNMap_Setup* setup) {
    memset(setup, 0, sizeof(*setup));
    // MAPR: 0 without it, at most 31, -1 for none (0x0C130EE2)
    uint32_t value;
    int32_t mapModels = MAPINFO_ChunkValue(file, "MAPR", &value) ? (int32_t)value : 0;
    setup->mapModels = mapModels > 31 ? 31 : mapModels < 0 ? -1 : mapModels;
    setup->mapPackages = MAPINFO_ChunkValue(file, "MAPT", &value) && value != 0;
    setup->hiddenSlots = SCNMap_HiddenSlots(file);
    for (uint32_t g = 0; g < file->lightGroupCount && g < MAPINFO_LIGHT_GROUPS; g++)
        setup->outdoorGroups |= file->lightGroups[g].mode == MAPINFO_LIGHTS_OUTDOOR ? 1u << g : 0;
    for (uint32_t l = 0; l < file->lightCount; l++) {
        const MAPINFO_Light* light = &file->lights[l];
        if (light->group < MAPINFO_LIGHT_GROUPS && light->id < SCNMAP_LIGHTS)
            memcpy(setup->lightPositions[light->group][light->id], light->position, sizeof(light->position));
    }
    // MAPE: the model of each slot until -1 (0x0C1309D0)
    const MAPINFO_Chunk* table = MAPINFO_FindChunk(file, "MAPE");
    int32_t model;
    while (setup->mapTableCount < SCNMAP_SLOTS && ChunkWord(file, table, setup->mapTableCount, &model) && model != -1)
        setup->mapTable[setup->mapTableCount++] = model;
    // The scroll shown (0x0C09A022) and those of the slots (0x0C09B406)
    setup->scroll = MAPINFO_ChunkValue(file, "SCRL", &value) && (int32_t)value >= 0 && (int32_t)value <= 99 ?
        (int32_t)value : SCNMAP_SCROLL_NONE;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        setup->preloads[s] = SCNMAP_SCROLL_NONE;
    const MAPINFO_Chunk* preloads = MAPINFO_FindChunk(file, "SCLM");
    int32_t slot, scroll;
    for (uint32_t i = 0; i < SCNMAP_SCROLL_SLOTS && ChunkWord(file, preloads, i * 2, &slot) && slot != -1 &&
         ChunkWord(file, preloads, i * 2 + 1, &scroll); i++) {
        if (slot >= 0 && slot < SCNMAP_SCROLL_SLOTS && scroll >= 0 && scroll <= 99)
            setup->preloads[slot] = scroll;
    }
    setup->fogSetCount = file->fogSetCount < MAPINFO_FOG_SETS ? file->fogSetCount : MAPINFO_FOG_SETS;
    memcpy(setup->fogSets, file->fogSets, sizeof(setup->fogSets));
}

bool SCNMap_AddPackage(SCNMap_Setup* setup, const char* name, const char (*models)[SCNMAP_NAME_SIZE], uint32_t count,
    uint32_t hidden, const int8_t* scrolls) {
    if (setup->packageCount == SCNMAP_PACKAGES)
        return false;
    SCNMap_Package* packages = realloc(setup->packages, (setup->packageCount + 1) * sizeof(SCNMap_Package));
    if (packages == NULL)
        return false;
    setup->packages = packages;
    SCNMap_Package* package = &packages[setup->packageCount];
    memset(package, 0, sizeof(*package));
    SCNMap_PackageName(name, package->name, sizeof(package->name));
    package->models = count > 0 ? malloc(count * sizeof(*package->models)) : NULL;
    if (count > 0 && package->models == NULL)
        return false;
    if (count > 0)
        memcpy(package->models, models, count * sizeof(*package->models));
    package->modelCount = count;
    package->hiddenModels = hidden;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        package->scrolls[s] = scrolls != NULL ? scrolls[s] : SCNMAP_SCROLL_NONE;
    setup->packageCount++;
    return true;
}

void SCNMap_FreeSetup(SCNMap_Setup* setup) {
    for (uint32_t i = 0; i < setup->packageCount; i++)
        free(setup->packages[i].models);
    free(setup->packages);
    memset(setup, 0, sizeof(*setup));
}

bool SCNMap_CopySetup(const SCNMap_Setup* setup, SCNMap_Setup* copy) {
    *copy = *setup;
    copy->packageCount = 0;
    copy->packages = malloc((setup->packageCount + 1) * sizeof(SCNMap_Package));
    bool ok = copy->packages != NULL;
    for (uint32_t i = 0; i < setup->packageCount && ok; i++) {
        SCNMap_Package* package = &copy->packages[copy->packageCount++];
        *package = setup->packages[i];
        if (package->modelCount == 0)
            continue;
        package->models = malloc(package->modelCount * sizeof(*package->models));
        ok = package->models != NULL;
        if (ok)
            memcpy(package->models, setup->packages[i].models, package->modelCount * sizeof(*package->models));
    }
    if (!ok)
        SCNMap_FreeSetup(copy);
    return ok;
}

int SCNMap_FindPackage(const SCNMap_Setup* setup, const char* name) {
    for (uint32_t i = 0; setup != NULL && i < setup->packageCount; i++) {
        if (Text_EqualsIgnoreCase(setup->packages[i].name, name))
            return (int)i;
    }
    return -1;
}

// "OP99.afs#002#003" (the name of a pair of entries of an AFS file, as the game names the package) is "op99#002"
void SCNMap_PackageName(const char* program, char* name, size_t size) {
    if (size == 0)
        return;
    size_t length = 0;
    const char* hash = strchr(program, '#');
    const char* end = hash != NULL ? hash : program + strlen(program);
    if (hash != NULL) {
        // The name of the AFS file without its extension
        const char* dot = NULL;
        for (const char* p = program; p < hash; p++) {
            if (*p == '.')
                dot = p;
        }
        if (dot != NULL)
            end = dot;
    }
    for (const char* p = program; p < end && length + 1 < size; p++)
        name[length++] = (char)tolower((unsigned char)*p);
    if (hash != NULL) {
        int entry = atoi(hash + 1);
        length += (size_t)snprintf(name + length, size - length, "#%03d", entry);
        if (length >= size)
            length = size - 1;
    }
    name[length] = '\0';
}

int SCNMap_ModelIndex(const SCNMap_Setup* setup, int package, const char* model) {
    if (setup == NULL || package < 0 || (uint32_t)package >= setup->packageCount)
        return -1;
    const SCNMap_Package* p = &setup->packages[package];
    for (uint32_t i = 0; i < p->modelCount; i++) {
        if (Text_EqualsIgnoreCase(p->models[i], model))
            return (int)i;
    }
    return -1;
}

// The packages of the folder of the map

// What a package loads in the state of the map: its MAP models and the scrolls of its slots
typedef struct {
    char        models[SCNMAP_SLOTS][SCNMAP_NAME_SIZE];
    uint32_t    count;
    uint32_t    hidden;         // Bit m: the model m is of type MAPD
    int8_t      scrolls[SCNMAP_SCROLL_SLOTS];
} PackageContents;

static void ClearContents(PackageContents* contents) {
    contents->count = 0;
    contents->hidden = 0;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        contents->scrolls[s] = SCNMAP_SCROLL_NONE;
}

static bool HasContents(const PackageContents* contents) {
    bool scrolls = false;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        scrolls |= contents->scrolls[s] != SCNMAP_SCROLL_NONE;
    return contents->count > 0 || scrolls;
}

static bool AddContents(SCNMap_Setup* setup, const char* name, const PackageContents* contents) {
    return SCNMap_AddPackage(setup, name, (const char (*)[SCNMAP_NAME_SIZE])contents->models, contents->count,
        contents->hidden, contents->scrolls);
}

int8_t MapSetup_ScrollOfName(const char* name) {
    if (name[0] == '\0')
        return SCNMAP_SCROLL_UNKNOWN;
    if (strlen(name) == 12 && Text_EqualsIgnoreCase(name + 8, ".SPR") && toupper((unsigned char)name[0]) == 'S' &&
        isdigit((unsigned char)name[6]) && isdigit((unsigned char)name[7])) {
        char prefix[7];
        memcpy(prefix, name, 6);
        prefix[6] = '\0';
        if (Text_EqualsIgnoreCase(prefix, "SCROLL"))
            return (int8_t)((name[6] - '0') * 10 + (name[7] - '0'));
    }
    return SCNMAP_SCROLL_OTHER;
}

// The models of types MAPM and MAPD (loaded hidden) and the scrolls of the types SCR0 and SCR1 (loaded in the slots 0 and
// 1 by the loader of the packages 0x0C138374) of the IPAC block of a PKF or PKS file in memory (its
// dictionary: 8 characters of name, 4 of type), added to contents in order
static void AddPackageContents(const uint8_t* data, size_t size, PackageContents* contents) {
    if (size < 8 || (memcmp(data, "PAKF", 4) != 0 && memcmp(data, "PAKS", 4) != 0))
        return;
    uint32_t ipac = Bytes_ReadU32(data + 4);
    if (ipac > size || size - ipac < 16 || memcmp(data + ipac, "IPAC", 4) != 0)
        return;
    const uint8_t* block = data + ipac;
    size_t blockSize = size - ipac;
    uint32_t dictionary = Bytes_ReadU32(block + 4), entries = Bytes_ReadU32(block + 8);
    for (uint32_t i = 0; i < entries; i++) {
        size_t entry = (size_t)dictionary + (size_t)i * 20;
        if (entry + 20 > blockSize)
            return;
        char name[SCNMAP_NAME_SIZE];
        size_t length = 0;
        for (; length < 8 && block[entry + length] != '\0' && block[entry + length] != ' '; length++)
            name[length] = (char)toupper(block[entry + length]);
        name[length] = '\0';
        const uint8_t* type = block + entry + 8;
        bool hidden = memcmp(type, "MAPD", 4) == 0;
        if ((memcmp(type, "MAPM", 4) == 0 || hidden) && contents->count < SCNMAP_SLOTS) {
            if (hidden)
                contents->hidden |= 1u << contents->count;
            memcpy(contents->models[contents->count++], name, sizeof(name));
        }
        else if (memcmp(type, "SCR0", 4) == 0 || memcmp(type, "SCR1", 4) == 0) {
            strcat(name, ".SPR");
            contents->scrolls[type[3] - '0'] = MapSetup_ScrollOfName(name);
        }
    }
}

// The contents of a PKF or PKS file
static void AddFileContents(const char* folder, const char* name, const char* extension, PackageContents* contents) {
    char path[1400];
    snprintf(path, sizeof(path), "%s/%s.%s", folder, name, extension);
    size_t size = 0;
    uint8_t* data = FS_FileExists(path) ? File_LoadToMemoryDecompressed(path, &size) : NULL;
    if (data != NULL)
        AddPackageContents(data, size, contents);
    free(data);
}

// The contents of the PKF of a name of a folder, then those of its PKS
static void LoadContents(const char* folder, const char* name, PackageContents* contents) {
    ClearContents(contents);
    AddFileContents(folder, name, "pkf", contents);
    AddFileContents(folder, name, "pks", contents);
}

// The packages of the PKF/PKS files of the folder: each name once, its PKF then its PKS. Those without MAP models nor
// scrolls are kept in empty (at most SCNMAP_PACKAGES), *emptyCount of them
static bool AddFolderPackages(const char* folder, SCNMap_Setup* setup, char (*empty)[SCNMAP_NAME_SIZE], uint32_t* emptyCount) {
    FilePathList files = FS_ListFilesEx(folder, ".pkf;.pks", false);
    PackageContents* contents = malloc(sizeof(PackageContents));
    bool ok = contents != NULL;
    *emptyCount = 0;
    for (unsigned int i = 0; i < files.count && ok; i++) {
        char name[SCNMAP_NAME_SIZE];
        Path_BaseName(files.paths[i], name, sizeof(name));
        // The PKF and the PKS of a name once
        bool seen = false;
        for (unsigned int j = 0; j < i && !seen; j++) {
            char other[SCNMAP_NAME_SIZE];
            Path_BaseName(files.paths[j], other, sizeof(other));
            seen = Text_EqualsIgnoreCase(other, name);
        }
        if (seen)
            continue;
        LoadContents(folder, name, contents);
        if (HasContents(contents))
            ok = AddContents(setup, name, contents);
        else if (*emptyCount < SCNMAP_PACKAGES)
            snprintf(empty[(*emptyCount)++], SCNMAP_NAME_SIZE, "%s", name);
    }
    free(contents);
    FS_FreeList(files);
    return ok;
}

// The package of the entries of an AFS file from a PKF, if it has something, named <AFS>#<entry of the PKF>
static bool AddEntryPackage(SCNMap_Setup* setup, const char* afs, uint32_t entry, const PackageContents* contents) {
    if (!HasContents(contents))
        return true;
    char name[SCNMAP_NAME_SIZE];
    snprintf(name, sizeof(name), "%s#%03u", afs, entry);
    return AddContents(setup, name, contents);
}

// The packages of the AFS files of the folder without IDX file (e.g. scene/01/op00/op99.afs): a PKF entry and the PKS
// entry after it
static bool AddArchivePackages(const char* folder, SCNMap_Setup* setup) {
    FilePathList files = FS_ListFilesEx(folder, ".afs", false);
    PackageContents* contents = malloc(sizeof(PackageContents));
    bool ok = contents != NULL;
    for (unsigned int i = 0; i < files.count && ok; i++) {
        char idx[1200], base[SCNMAP_NAME_SIZE];
        Path_BaseName(files.paths[i], base, sizeof(base));
        snprintf(idx, sizeof(idx), "%s/%s.idx", folder, base);
        if (FS_FileExists(idx))
            continue;
        uint32_t entries = 1, pair = 0;
        bool hasPair = false;
        ClearContents(contents);
        for (uint32_t e = 0; e < entries && ok; e++) {
            size_t size = 0;
            uint8_t* data = AFS_LoadEntry(files.paths[i], e, &size, &entries);
            if (data != NULL && File_IsGzip(data, size)) {
                size_t decompressedSize = 0;
                uint8_t* decompressed = File_GzipDecompress(data, size, &decompressedSize);
                free(data);
                data = decompressed;
                size = decompressedSize;
            }
            bool pkf = data != NULL && size >= 4 && memcmp(data, "PAKF", 4) == 0;
            // A PKF starts a package: the previous one is complete
            if (pkf || data == NULL) {
                if (hasPair)
                    ok = AddEntryPackage(setup, base, pair, contents);
                hasPair = pkf;
                pair = e;
                ClearContents(contents);
            }
            if (data != NULL && hasPair)
                AddPackageContents(data, size, contents);
            free(data);
        }
        if (ok && hasPair)
            ok = AddEntryPackage(setup, base, pair, contents);
    }
    free(contents);
    FS_FreeList(files);
    return ok;
}

void MapSetup_DataText(const BC_Program* program, uint32_t offset, char* text, size_t size) {
    const SCN_Header* header = &program->scn->header;
    const uint8_t* data = program->scn->data;
    uint32_t end = header->end < header->size ? header->end : header->size;
    size_t length = 0;
    text[0] = 0;
    for (uint32_t i = header->dataStart + offset; i < end && data[i] != 0 && length + 1 < size; i++) {
        if (data[i] < 0x20 || data[i] > 0x7E) {
            length = 0;
            break;
        }
        text[length++] = (char)data[i];
    }
    text[length] = 0;
}

bool MapSetup_IsPackageCall(const SH4_Call* call, uint32_t operation, uint32_t names) {
    const SH4_Value* a = call->arguments;
    if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_PACKAGE || call->argumentCount < 2 + names ||
        a[0].kind != SH4_VALUE_CONSTANT || a[0].value != 0 || a[1].kind != SH4_VALUE_CONSTANT || a[1].value != operation)
        return false;
    for (uint32_t n = 0; n < names; n++) {
        if (a[2 + n].kind != SH4_VALUE_DATA)
            return false;
    }
    return true;
}

// The packages of other folders that the program loads by constant names (e.g. ALLMAP and PK_BOX of scene/03/ma00, loaded
// by scene/03/m3fb, whose models take slots before those of its own package M3FB): from the content folder (that of the
// scene folders)
static bool AddProgramPackages(const char* mapinfoPath, const BC_Program* program, SCNMap_Setup* setup) {
    char content[1200];
    Path_Directory(mapinfoPath, content, sizeof(content));
    Path_ToSlashes(content);
    for (int level = 0; level < 3; level++)
        Path_ToParent(content);
    PackageContents* contents = malloc(sizeof(PackageContents));
    bool ok = contents != NULL;
    for (uint32_t i = 0; program != NULL && i < program->callCount && ok; i++) {
        const SH4_Call* call = &program->calls[i];
        if (!MapSetup_IsPackageCall(call, 0, 2))
            continue;
        char folderText[64], nameText[SCNMAP_NAME_SIZE];
        MapSetup_DataText(program, call->arguments[2].value, folderText, sizeof(folderText));
        MapSetup_DataText(program, call->arguments[3].value, nameText, sizeof(nameText));
        const char* folder = folderText;
        const char* name = nameText;
        char lower[SCNMAP_NAME_SIZE];
        if (folder[0] == 0 || name[0] == '\0')
            continue;
        SCNMap_PackageName(name, lower, sizeof(lower));
        if (SCNMap_FindPackage(setup, lower) >= 0)
            continue;
        while (*folder == '/' || *folder == '\\')
            folder++;
        char path[1300], lowerName[SCNMAP_NAME_SIZE];
        Text_Lower(name, lowerName, sizeof(lowerName));
        snprintf(path, sizeof(path), "%s/%s", content, folder);
        LoadContents(path, lowerName, contents);
        if (HasContents(contents))
            ok = AddContents(setup, lower, contents);
    }
    free(contents);
    return ok;
}

bool SCNMap_LoadSetup(const char* mapinfoPath, const MAPINFO_File* file, const BC_Program* program, SCNMap_Setup* setup) {
    SCNMap_SetupFromMapinfo(file, setup);
    char folder[1200];
    Path_Directory(mapinfoPath, folder, sizeof(folder));
    char (*empty)[SCNMAP_NAME_SIZE] = malloc(SCNMAP_PACKAGES * SCNMAP_NAME_SIZE);
    uint32_t emptyCount = 0;
    bool ok = empty != NULL && AddFolderPackages(folder, setup, empty, &emptyCount) && AddArchivePackages(folder, setup) &&
        AddProgramPackages(mapinfoPath, program, setup);
    // The packages of the folder without MAP models nor scrolls, after the others and as many as there is room for: the
    // state knows whether they are loaded (e.g. MODELS of scene/03/mend, whose CHRT script has the gangway TRAP)
    for (uint32_t i = 0; ok && i < emptyCount && setup->packageCount < SCNMAP_PACKAGES; i++) {
        if (SCNMap_FindPackage(setup, empty[i]) < 0)
            ok = SCNMap_AddPackage(setup, empty[i], NULL, 0, 0, NULL);
    }
    free(empty);
    if (!ok) {
        SCNMap_FreeSetup(setup);
        return false;
    }
    return true;
}
