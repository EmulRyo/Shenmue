#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "core/bytes.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/path.h"
#include "core/text.h"
#include "formats/archive/afs.h"
#include "scenario/scnMap.h"
#include "scenario/scnSky.h"

#define SCNMAP_CHUNK_DATA   8       // Size of the header of a chunk

// The setup

uint32_t SCNMap_HiddenSlots(const MAPINFO_File* file) {
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "MAPD");
    uint32_t slots = 0;
    for (uint32_t pos = chunk != NULL ? chunk->offset + SCNMAP_CHUNK_DATA : 0;
         chunk != NULL && pos + 4 <= chunk->offset + chunk->size; pos += 4) {
        int32_t slot = (int32_t)Bytes_ReadU32(file->data + pos);
        if (slot == -1)
            break;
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
    // MAPE: the model of each slot until -1 (0x0C1309D0)
    const MAPINFO_Chunk* table = MAPINFO_FindChunk(file, "MAPE");
    for (uint32_t pos = table != NULL ? table->offset + SCNMAP_CHUNK_DATA : 0;
         table != NULL && pos + 4 <= table->offset + table->size && setup->mapTableCount < SCNMAP_SLOTS; pos += 4) {
        int32_t model = (int32_t)Bytes_ReadU32(file->data + pos);
        if (model == -1)
            break;
        setup->mapTable[setup->mapTableCount++] = model;
    }
    // The scroll shown (0x0C09A022) and those of the slots (0x0C09B406)
    setup->scroll = MAPINFO_ChunkValue(file, "SCRL", &value) && (int32_t)value >= 0 && (int32_t)value <= 99 ?
        (int32_t)value : SCNMAP_SCROLL_NONE;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        setup->preloads[s] = SCNMAP_SCROLL_NONE;
    const MAPINFO_Chunk* preloads = MAPINFO_FindChunk(file, "SCLM");
    for (uint32_t pos = preloads != NULL ? preloads->offset + SCNMAP_CHUNK_DATA : 0, i = 0;
         preloads != NULL && pos + 8 <= preloads->offset + preloads->size && i < SCNMAP_SCROLL_SLOTS; pos += 8, i++) {
        int32_t slot = (int32_t)Bytes_ReadU32(file->data + pos), scroll = (int32_t)Bytes_ReadU32(file->data + pos + 4);
        if (slot == -1)
            break;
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

static bool SameName(const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
            return false;
    }
    return *a == *b;
}

int SCNMap_FindPackage(const SCNMap_Setup* setup, const char* name) {
    for (uint32_t i = 0; setup != NULL && i < setup->packageCount; i++) {
        if (SameName(setup->packages[i].name, name))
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
        if (SameName(p->models[i], model))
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

static int8_t ScrollOfName(const char* name);

// The models of types MAPM and MAPD (loaded hidden) and the scrolls of the types SCR0 and SCR1 (loaded in the slots 0 and
// 1 by the loader of the packages 0x0C138374) of the IPAC block of a PKF or PKS file in memory (its dictionary: 8 characters of name, 4 of type),
// added to contents in order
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
            contents->scrolls[type[3] - '0'] = ScrollOfName(name);
        }
    }
}

// The contents of a PKF or PKS file of the folder
static void AddFileContents(const char* path, PackageContents* contents) {
    size_t size = 0;
    uint8_t* data = FS_FileExists(path) ? File_LoadToMemoryDecompressed(path, &size) : NULL;
    if (data != NULL)
        AddPackageContents(data, size, contents);
    free(data);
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
            seen = SameName(other, name);
        }
        if (seen)
            continue;
        ClearContents(contents);
        char path[1200];
        snprintf(path, sizeof(path), "%s/%s.pkf", folder, name);
        AddFileContents(path, contents);
        snprintf(path, sizeof(path), "%s/%s.pks", folder, name);
        AddFileContents(path, contents);
        if (HasContents(contents))
            ok = AddContents(setup, name, contents);
        else if (*emptyCount < SCNMAP_PACKAGES)
            snprintf(empty[(*emptyCount)++], SCNMAP_NAME_SIZE, "%s", name);
    }
    free(contents);
    FS_FreeList(files);
    return ok;
}

// The packages of the AFS files of the folder without IDX file (e.g. scene/01/op00/op99.afs): a PKF entry and the PKS
// entry after it, named <AFS>#<entry of the PKF>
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
                if (hasPair && HasContents(contents)) {
                    char name[SCNMAP_NAME_SIZE];
                    snprintf(name, sizeof(name), "%s#%03u", base, pair);
                    ok = AddContents(setup, name, contents);
                }
                hasPair = pkf;
                pair = e;
                ClearContents(contents);
            }
            if (data != NULL && hasPair)
                AddPackageContents(data, size, contents);
            free(data);
        }
        if (ok && hasPair && HasContents(contents)) {
            char name[SCNMAP_NAME_SIZE];
            snprintf(name, sizeof(name), "%s#%03u", base, pair);
            ok = AddContents(setup, name, contents);
        }
    }
    free(contents);
    FS_FreeList(files);
    return ok;
}

// The string at an offset of the data of a program, empty if none
static void DataText(const BC_Program* program, uint32_t offset, char* text, size_t size) {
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
        const SH4_Value* a = call->arguments;
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_PACKAGE || call->argumentCount < 4 ||
            a[0].kind != SH4_VALUE_CONSTANT || a[0].value != 0 || a[1].kind != SH4_VALUE_CONSTANT || a[1].value != 0 ||
            a[2].kind != SH4_VALUE_DATA || a[3].kind != SH4_VALUE_DATA)
            continue;
        char folderText[64], nameText[SCNMAP_NAME_SIZE];
        DataText(program, a[2].value, folderText, sizeof(folderText));
        DataText(program, a[3].value, nameText, sizeof(nameText));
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
        ClearContents(contents);
        char path[1400], lowerName[SCNMAP_NAME_SIZE];
        Text_Lower(name, lowerName, sizeof(lowerName));
        snprintf(path, sizeof(path), "%s/%s/%s.pkf", content, folder, lowerName);
        AddFileContents(path, contents);
        snprintf(path, sizeof(path), "%s/%s/%s.pks", content, folder, lowerName);
        AddFileContents(path, contents);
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

// The state

static bool IsLoaded(const SCNMap_State* state, int package) {
    return (state->loaded[package / 32] >> (package % 32)) & 1;
}

// The scrolls of a package replace those of their slots (0x0C09BAB0), and its models take the first free slots, in
// order (0x0C13895E): those of type MAPM shown or hidden as their slot is, those of type MAPD hidden
static void LoadPackage(const SCNMap_Setup* setup, SCNMap_State* state, int package) {
    if (package < 0 || IsLoaded(state, package))
        return;
    state->loaded[package / 32] |= 1u << (package % 32);
    const SCNMap_Package* p = &setup->packages[package];
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++) {
        if (p->scrolls[s] != SCNMAP_SCROLL_NONE)
            state->preloads[s] = p->scrolls[s];
    }
    for (uint32_t m = 0; m < p->modelCount; m++) {
        int slot = 0;
        while (slot < SCNMAP_SLOTS && state->slotPackages[slot] != SCNMAP_SLOT_FREE)
            slot++;
        if (slot == SCNMAP_SLOTS)
            return;
        state->slotPackages[slot] = (uint8_t)package;
        state->slotModels[slot] = (uint8_t)m;
        if (p->hiddenModels & (1u << m)) {
            state->displaySet |= 1u << slot;
            state->shown &= ~(1u << slot);
            state->displayVaries &= ~(1u << slot);
        }
    }
}

static bool Known(const SCNMap_Call* call, uint32_t argument) {
    return argument < call->count && (call->known & (1u << argument));
}

// A slot freed: emptied, shown, opaque and in place (0x0C1308FE, 0x0C130704)
static void FreeSlot(SCNMap_State* state, int slot) {
    uint32_t bit = 1u << slot;
    state->slotPackages[slot] = SCNMAP_SLOT_FREE;
    state->slotModels[slot] = 0;
    state->displaySet |= bit;
    state->shown |= bit;
    state->displayVaries &= ~bit;
    state->opacitySet |= bit;
    state->opacity[slot] = 1.0f;
    state->placeSet &= ~bit;
    state->placeVaries &= ~bit;
    memset(state->translations[slot], 0, sizeof(state->translations[slot]));
    state->angles[slot] = 0;
}

// MapModelPosition (0x0C16521E): the translation pointed by the argument 1 (in pointed) and the angle
static void PlaceCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= SCNMAP_SLOTS)
        return;
    int slot = (int)call->values[0];
    uint32_t bit = 1u << slot;
    state->placeSet |= bit;
    state->placeVaries &= ~bit;
    if ((call->pointedKnown & 7) != 7 || !Known(call, 2))
        state->placeVaries |= bit;
    for (int c = 0; c < 3; c++)
        state->translations[slot][c] = Bytes_FloatFromBits(call->pointed[c]);
    state->angles[slot] = Known(call, 2) ? (int32_t)call->values[2] : 0;
}

bool SCNMap_SlotPlace(const SCNMap_State* state, int slot, float translation[3], float* angle) {
    if (state == NULL || slot < 0 || slot >= SCNMAP_SLOTS)
        return false;
    uint32_t bit = 1u << slot;
    if (!(state->placeSet & bit) || (state->placeVaries & bit))
        return false;
    memcpy(translation, state->translations[slot], sizeof(state->translations[slot]));
    *angle = (float)(uint16_t)state->angles[slot] * (2.0f * PI / 65536.0f);
    return true;
}

static void FreePackage(SCNMap_State* state, int package) {
    if (package < 0 || !IsLoaded(state, package))
        return;
    state->loaded[package / 32] &= ~(1u << (package % 32));
    for (int s = 0; s < SCNMAP_SLOTS; s++) {
        if (state->slotPackages[s] == (uint8_t)package)
            FreeSlot(state, s);
    }
}

void SCNMap_Init(const SCNMap_Setup* setup, SCNMap_State* state) {
    memset(state, 0, sizeof(*state));
    state->marker = SCNMAP_MARKER;
    memset(state->slotPackages, SCNMAP_SLOT_FREE, sizeof(state->slotPackages));
    for (int s = 0; s < SCNMAP_SLOTS; s++)
        state->opacity[s] = 1.0f;
    state->scroll = (int8_t)setup->scroll;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        state->preloads[s] = (int8_t)setup->preloads[s];
    state->fadeScroll = SCNMAP_SCROLL_NONE;
    // The models of the map (0x0C130B40)
    if (setup->mapTableCount > 0) {
        for (uint32_t s = 0; s < setup->mapTableCount; s++) {
            state->slotPackages[s] = SCNMAP_SLOT_MAP;
            state->slotModels[s] = (uint8_t)setup->mapTable[s];
        }
    } else if (setup->mapModels >= 0 && setup->mapPackages) {
        int count = setup->mapModels > 0 ? setup->mapModels : 1;
        for (int n = 0; n < count; n++) {
            char name[16];
            snprintf(name, sizeof(name), "mpk%02d", n);
            LoadPackage(setup, state, SCNMap_FindPackage(setup, name));
        }
    } else if (setup->mapModels >= 0) {
        for (int s = 0; s <= setup->mapModels; s++) {
            state->slotPackages[s] = SCNMAP_SLOT_MAP;
            state->slotModels[s] = (uint8_t)s;
        }
    }
    // Then the slots of MAPD are hidden (0x0C130FC4)
    state->displaySet |= setup->hiddenSlots;
    state->shown &= ~setup->hiddenSlots;
}

bool SCNMap_Changes(int32_t id) {
    switch (id) {
    case SCNGAME_PACKAGE: case SCNGAME_MAP_DISPLAY: case SCNGAME_MAP_OPACITY: case SCNGAME_MAP_POSITION: case SCNGAME_SCROLL:
    case SCNGAME_SKY_WEATHER:
    case SCNGAME_BACK_COLORS: case SCNGAME_SKY_SHOWN: case SCNGAME_FOG: case SCNGAME_FOG_ENABLE: case SCNGAME_FOG_SET:
    case SCNGAME_WEATHER_ENABLE: case SCNGAME_WEATHER: case SCNGAME_RAIN_SNOW: case SCNGAME_WEATHER_AREA: case SCNGAME_MIRROR:
    case SCNGAME_WATER: case SCNGAME_PARTICLE_SPRAY: case SCNGAME_SMOKE:
    case SCNGAME_LIGHT_GROUP: case SCNGAME_LIGHT: case SCNGAME_AMBIENT:
        return true;
    default:
        return false;
    }
}


// The end of a crossfade (0x0C09B5F8): the scroll that appeared is shown, and its slot is emptied if asked
static void EndFade(SCNMap_State* state) {
    if (!state->fading)
        return;
    state->scroll = state->fadeScroll;
    if (state->fadeFree == SCNMAP_SET)
        state->preloads[state->fadeSlot] = SCNMAP_SCROLL_NONE;
    else if (state->fadeFree == SCNMAP_VARIES)
        state->preloads[state->fadeSlot] = SCNMAP_SCROLL_UNKNOWN;
    state->fading = 0;
    state->fadeScroll = SCNMAP_SCROLL_NONE;
}

// The game counts the frames of a crossfade down every frame before it draws the sky, and ends it when the count goes
// below 0 (0x0C09B6FA): frames + 1 frames after the call. A crossfade started before the run with time has ended
void SCNMap_Advance(SCNMap_State* state, int32_t frame) {
    if (!state->fading || frame == INT32_MIN)
        return;
    if (state->fadeStart == INT32_MIN || (int64_t)frame - state->fadeStart > state->fadeFrames)
        EndFade(state);
}

float SCNMap_FadeAlpha(const SCNMap_State* state, int32_t frame) {
    if (!state->fading || state->fadeStart == INT32_MIN || state->fadeFrames <= 0)
        return 0.0f;
    float alpha = (float)((int64_t)frame - state->fadeStart) / (float)state->fadeFrames;
    return alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
}

// SCROLLnn.SPR: nn, SCNMAP_SCROLL_OTHER for another file, SCNMAP_SCROLL_UNKNOWN if the name isn't known
static int8_t ScrollOfName(const char* name) {
    if (name[0] == '\0')
        return SCNMAP_SCROLL_UNKNOWN;
    if (strlen(name) == 12 && SameName(name + 8, ".SPR") && toupper((unsigned char)name[0]) == 'S' &&
        isdigit((unsigned char)name[6]) && isdigit((unsigned char)name[7])) {
        char prefix[7];
        memcpy(prefix, name, 6);
        prefix[6] = '\0';
        if (SameName(prefix, "SCROLL"))
            return (int8_t)((name[6] - '0') * 10 + (name[7] - '0'));
    }
    return SCNMAP_SCROLL_OTHER;
}

// ScrollSprite (0x0B4, handler 0x0C16B98E)
static void ScrollCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    uint32_t operation = call->values[0];
    bool slotKnown = operation == 1 ? Known(call, 3) : Known(call, 2);
    uint32_t slot = operation == 1 ? call->values[3] : call->values[2];
    switch (operation) {
    case 0:     // (folder, file): the scroll shown (0x0C099E06), after the end of a crossfade
        EndFade(state);
        state->scroll = ScrollOfName(call->name);
        break;
    case 1:     // (folder, file, slot): a slot (0x0C099EDE)
        if (!slotKnown) {
            for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
                state->preloads[s] = SCNMAP_SCROLL_UNKNOWN;
        } else if (slot < SCNMAP_SCROLL_SLOTS)
            state->preloads[slot] = ScrollOfName(call->name);
        break;
    case 2:     // (free, slot): shows the scroll of the slot if it has one (0x0C099F94), and empties it if free
        EndFade(state);
        if (!slotKnown)
            state->scroll = SCNMAP_SCROLL_UNKNOWN;
        else if (slot < SCNMAP_SCROLL_SLOTS && state->preloads[slot] != SCNMAP_SCROLL_NONE) {
            state->scroll = state->preloads[slot];
            if (!Known(call, 1))
                state->preloads[slot] = SCNMAP_SCROLL_UNKNOWN;
            else if (call->values[1] != 0)
                state->preloads[slot] = SCNMAP_SCROLL_NONE;
        }
        break;
    case 3:     // (free, slot, frames): crossfades to the scroll of the slot, unless one is going on (0x0C09B50E)
        if (state->fading)
            break;
        if (!slotKnown)
            state->scroll = SCNMAP_SCROLL_UNKNOWN;
        else if (slot < SCNMAP_SCROLL_SLOTS && state->preloads[slot] != SCNMAP_SCROLL_NONE) {
            state->fading = 1;
            state->fadeScroll = state->preloads[slot];
            state->fadeSlot = (uint8_t)slot;
            state->fadeFree = !Known(call, 1) ? SCNMAP_VARIES : call->values[1] == 1 ? SCNMAP_SET : SCNMAP_UNSET;
            state->fadeStart = call->frame;
            state->fadeFrames = Known(call, 3) ? (int32_t)call->values[3] : 0;
        }
        break;
    case 4:     // (angle): shorts added to the angles of the camera (0x0C1F8DD8, where the map starts with its SCOF chunk,
    case 5:     // and 0x0C1F8DDC), that the skies loaded later keep
        if (Known(call, 1)) {
            state->scrollAngles[operation - 4] = (int16_t)call->values[1];
            state->scrollAnglesSet |= (uint8_t)(1u << (operation - 4));
        }
        break;
    default:
        break;
    }
}

// FogSet (0x128, handler 0x0C16BA1A): the fog of the set and its enable flag, the colors of the background, the clear
// color (0x0C09B366, which also sets the flag) and the flag (0x0C09B376, the value at 0x18 of the BACK chunk)
// Mirror (0x0C0F4AC6): a NULL plane removes the reflection; else the reflection in the plane, turned around its point if
// the angles aren't NULL
static void MirrorCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0)) {
        state->mirror = SCNMAP_VARIES;
        return;
    }
    if (call->values[0] == 0) {
        state->mirror = SCNMAP_UNSET;
        return;
    }
    bool turned = !Known(call, 1) || call->values[1] != 0;
    uint16_t needed = turned ? 0x1FF : 0x3F;
    state->mirror = Known(call, 1) && (call->mirrorKnown & needed) == needed ? SCNMAP_SET : SCNMAP_VARIES;
    state->mirrorTurned = turned;
    for (int v = 0; v < 6; v++)
        state->mirrorPlane[v] = Bytes_FloatFromBits(call->mirror[v]);
    for (int v = 0; v < 3; v++)
        state->mirrorAngles[v] = turned ? (int32_t)call->mirror[6 + v] : 0;
}

static void FogSetCall(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= setup->fogSetCount)
        return;
    const MAPINFO_Fog* set = &setup->fogSets[call->values[0]];
    state->fog = SCNMAP_SET;
    state->fogValues[0] = set->nearDistance;
    state->fogValues[1] = set->farDistance;
    state->fogValues[2] = set->density;
    state->fogColor = set->color;
    state->fogEnabled = SCNMAP_SET;
    state->fogOn = set->enabled;
    if (set->hasBack) {
        state->back = SCNMAP_SET;
        memcpy(state->backColors, set->back, sizeof(state->backColors));
        state->clearColorSet = SCNMAP_SET;
        state->clearColor = set->clear;
        state->clear = SCNMAP_SET;
        state->clearFlag = set->clearFlag != 0;
    }
}

// A level goes in frames from where the previous change takes it to the curve of the date or to a value
static void SetLevel(SCNMap_State* state, SCNMap_LevelKind kind, const SCNMap_Call* call, bool toCurve, float value,
    bool known, int32_t frames) {
    SCNMap_Level* level = &state->levels[kind];
    bool fromCurve = level->set == SCNMAP_UNSET || level->toCurve;
    float from = level->to;
    *level = (SCNMap_Level) { known ? SCNMAP_SET : SCNMAP_VARIES, fromCurve, toCurve, 0, from,
        value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value, call->frame, frames < 0 ? 0 : frames };
}

// An override of 0x176 13 of a level, or its end (back to the curve of the date)
static void OverrideLevel(SCNMap_State* state, SCNMap_LevelKind kind, const SCNMap_Call* call, bool back, float value,
    bool known, int32_t frames) {
    SetLevel(state, kind, call, back, value, known, frames);
    if (back)
        state->levelsOverridden &= (uint8_t)~(1u << kind);
    else
        state->levelsOverridden |= (uint8_t)(1u << kind);
}

// Weather (0x176): operation 1 makes the levels follow the date of the game (argument 0: they take at once the curves at
// the date, 0x0C1BC556) or stop following it (1); 2 makes them go in frames to the curves (0x0C1BC640, the rain without
// the ripples); 13 (kind, back, frames, value) overrides one (0x0C1BBDB2): 0 the clouds, 1 the rain and the ripples, 2 the
// snowfall, 3 the rain and the snowfall, to the value or, with back, to the curve. While a level is overridden, the
// module sets it again every frame to the value of the override (0x0C1BC836, flags at 0x0C228020), so that following the
// date does not change it: d000 removes the rain (13, 1, 0, 1, 0) just before following the date again
static void WeatherCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == 1 && Known(call, 1) && call->values[1] <= 1) {
        // Stop following it: the levels stay as they are. The two programs that call it, op00 (the prologue, played when
        // the game starts) and msbs, call it at their start, where the levels are still those of the start of the game, 0
        bool follow = call->values[1] == 0;
        for (int l = 0; l < SCNMAP_LEVELS; l++) {
            if (state->levelsOverridden & (1u << l))
                continue;
            if (follow)
                state->levels[l] = (SCNMap_Level) { 0 };
            else if (state->levels[l].set == SCNMAP_UNSET)
                state->levels[l] = (SCNMap_Level) { SCNMAP_SET, 0, 0, 0, 0.0f, 0.0f, call->frame, 0 };
        }
    } else if (call->values[0] == 2 && Known(call, 1) && call->values[1] == 0) {
        int32_t frames = Known(call, 2) ? (int32_t)call->values[2] : 0;
        static const SCNMap_LevelKind kinds[] = { SCNMAP_CLOUDS, SCNMAP_RAIN, SCNMAP_SNOW };
        for (int k = 0; k < 3; k++) {
            if ((state->levelsOverridden & (1u << kinds[k])) == 0)
                SetLevel(state, kinds[k], call, true, 0.0f, true, frames);
        }
    } else if (call->values[0] == 13 && Known(call, 1) && call->values[1] <= 3) {
        bool back = Known(call, 2) && call->values[2] != 0;
        bool known = Known(call, 2) && (back || Known(call, 4));
        int32_t frames = Known(call, 3) ? (int32_t)call->values[3] : 0;
        float value = Known(call, 4) ? Bytes_FloatFromBits(call->values[4]) : 0.0f;
        uint32_t kind = call->values[1];
        if (kind == 0)
            OverrideLevel(state, SCNMAP_CLOUDS, call, back, value, known, frames);
        if (kind == 1 || kind == 3) {
            OverrideLevel(state, SCNMAP_RAIN, call, back, value, known, frames);
            OverrideLevel(state, SCNMAP_RIPPLES, call, back, value, known, frames);
        }
        if (kind == 2 || kind == 3)
            OverrideLevel(state, SCNMAP_SNOW, call, back, value, known, frames);
    }
}

// RainSnow (0x179, handler 0x0C173638): the operations of the rain, those of the snowfall 9 after them (11 to 18) and those
// of the ripples 18 after them (20 to 27): 2 / 3 add / remove the layers, 4 sets the level at once, 5 in frames, 7 the
// color, 9 the size; 36 / 37 the velocity and its random part of the rain / the snowfall; 38 / 43 a volume without
// particles, 39 / 44 a table of them (40 / 45 deletes it, 41 / 46 enables it, 42 / 47 an entry)
static void RainSnowCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    uint32_t op = call->values[0];
    if (op >= 2 && op <= 27 && (op - 2) % 9 <= 7) {
        SCNMap_ParticleKind particle = (SCNMap_ParticleKind)((op - 2) / 9);
        static const SCNMap_LevelKind levels[] = { SCNMAP_RAIN, SCNMAP_SNOW, SCNMAP_RIPPLES };
        uint8_t bit = (uint8_t)(1u << particle);
        switch ((op - 2) % 9) {
        case 0:
            // Added to every object in the module, with a density (0x0C1BD320)
            state->particlesRemoved &= (uint8_t)~bit;
            for (int a = 0; a < SCNMAP_AREAS; a++) {
                if (state->areas[a].handle != 0)
                    state->areas[a].layers |= bit;
            }
            if (Known(call, 1)) {
                state->densitySet |= bit;
                state->densities[particle] = Bytes_FloatFromBits(call->values[1]);
            }
            break;
        case 1:
            state->particlesRemoved |= bit;
            for (int a = 0; a < SCNMAP_AREAS; a++)
                state->areas[a].layers &= (uint8_t)~bit;
            break;
        case 2:
        case 3: {
            if (state->levelsOverridden & (1u << levels[particle]))
                break;      // The override sets the level again at the next frame
            bool timed = (op - 2) % 9 == 3;
            int32_t frames = timed && Known(call, 2) ? (int32_t)call->values[2] : 0;
            SetLevel(state, levels[particle], call, false, Known(call, 1) ? Bytes_FloatFromBits(call->values[1]) : 0.0f, Known(call, 1),
                frames);
            break;
        }
        case 5:
            if (Known(call, 1)) {
                state->colorSet |= bit;
                state->colors[particle] = call->values[1];
            }
            break;
        case 7:
            if (Known(call, 1)) {
                state->sizeSet |= bit;
                state->sizes[particle][0] = Bytes_FloatFromBits(call->values[1]);
                state->sizes[particle][1] = Known(call, 2) ? Bytes_FloatFromBits(call->values[2]) : 0.0f;
            }
            break;
        default:
            break;
        }
    } else if ((op == 36 || op == 37) && (call->known & 0x7E) == 0x7E) {
        int p = op == 36 ? 0 : 1;
        state->motionSet |= (uint8_t)(1u << p);
        for (int c = 0; c < 3; c++) {
            state->velocities[p][c] = Bytes_FloatFromBits(call->values[1 + c]);
            state->randomVelocities[p][c] = Bytes_FloatFromBits(call->values[4 + c]);
        }
    } else if (op == 38 || op == 43) {
        SCNMap_Volume* volume = &state->volumes[op == 38 ? 0 : 1];
        volume->set = (call->known & 0x7FE) == 0x7FE ? SCNMAP_SET : SCNMAP_VARIES;
        for (int v = 0; v < 8; v++)
            volume->points[v] = Bytes_FloatFromBits(call->values[1 + v]);
        volume->bottom = Bytes_FloatFromBits(call->values[9]);
        volume->top = Bytes_FloatFromBits(call->values[10]);
    } else if (op >= 39 && op <= 47 && op != 43) {
        SCNMap_VolumeTable* table = &state->tables[op < 43 ? 0 : 1];
        switch (op < 43 ? op - 39 : op - 44) {
        case 0:
            *table = (SCNMap_VolumeTable) { 0 };
            if (Known(call, 1) && Known(call, 2) && call->values[2] > 0) {
                table->address = call->values[1];
                table->count = (uint16_t)(call->values[2] < SCNMAP_VOLUME_ENTRIES ? call->values[2] : SCNMAP_VOLUME_ENTRIES);
                table->enabled = 1;
            }
            break;
        case 1:
            *table = (SCNMap_VolumeTable) { 0 };
            break;
        case 2:
            table->enabled = !Known(call, 1) || call->values[1] != 0;
            break;
        case 3:
            if (Known(call, 1) && call->values[1] < SCNMAP_VOLUME_ENTRIES) {
                uint32_t e = call->values[1];
                if (Known(call, 2) && call->values[2] == 0)
                    table->disabled[e / 32] |= 1u << (e % 32);
                else
                    table->disabled[e / 32] &= ~(1u << (e % 32));
            }
            break;
        default:
            break;
        }
    }
}

// The handle of the object of the particles created by a call to WeatherArea
static uint32_t AreaHandle(uint32_t address) {
    return 0x8C000000u | (address & 0x00FFFFFFu);
}

// WeatherArea (0x178, handler 0x0C173504): 1 and 8 create an object of the particles around the camera (0x0C1C3398,
// 0x0C1C33C4), 6 one in a fixed box (objects GBLS, 0x0C1C0704: center and full sides), 7 deletes one; 9 deletes the
// first object (0x0C1BDCC0), 10 takes it out of the module (0x0C1BDD4E), 11 puts it back if it is out (0x0C1BDD10), which
// adds the three layers with their default densities to every object (0x0C1BC322). The new objects have no layer
static void WeatherAreaCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    switch (call->values[0]) {
    case 1:
    case 6:
    case 8: {
        bool box = call->values[0] == 6;
        if (box && (call->known & 0x7E) != 0x7E)
            return;
        // A call that creates an object again replaces the one it created: the calls of a cutscene played before are
        // applied again over those of the path of the program, which may have run them (e.g. the camera object of the
        // cutscenes 0 to 2 of scene/01/op00, which a second copy would keep after its deletion, in the dojo)
        uint32_t handle = AreaHandle(call->address);
        int slot = -1;
        for (int a = 0; a < SCNMAP_AREAS; a++) {
            if (state->areas[a].handle == handle) {
                slot = a;
                break;
            }
            if (slot < 0 && state->areas[a].handle == 0)
                slot = a;
        }
        if (slot < 0)
            break;
        SCNMap_Area* area = &state->areas[slot];
        *area = (SCNMap_Area) { .handle = handle, .box = box };
        for (int c = 0; box && c < 3; c++) {
            area->center[c] = Bytes_FloatFromBits(call->values[1 + c]);
            area->size[c] = Bytes_FloatFromBits(call->values[4 + c]);
        }
        break;
    }
    case 7:
        for (int a = 0; a < SCNMAP_AREAS && Known(call, 1); a++) {
            if (state->areas[a].handle == call->values[1]) {
                state->areas[a] = (SCNMap_Area) { 0 };
                break;
            }
        }
        break;
    case 9:
    case 10:
        state->defaultOff = 1;
        break;
    case 11:
        if (state->defaultOff) {
            state->defaultOff = 0;
            state->particlesRemoved = 0;
            state->densitySet = 0;
            for (int a = 0; a < SCNMAP_AREAS; a++) {
                if (state->areas[a].handle != 0)
                    state->areas[a].layers = (1u << SCNMAP_PARTICLES) - 1;
            }
        }
        break;
    default:
        break;
    }
}

// The handle of the surface of water created by a call to Water
static uint32_t WaterHandle(uint32_t address) {
    return 0x8D000000u | (address & 0x00FFFFFFu);
}

// Water (0x163): the surfaces created, shown, hidden, deleted, their tiles, their color, their waves, their light and
// their foam. The others (e.g. the grid of 17, the heights of 18) don't change what is drawn here
static void WaterCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_WATER_CREATE) {
        if ((call->pointedKnown & 7) != 7 || !Known(call, 6) || call->texture[0] == '\0' || call->model[0] == '\0')
            return;
        // Created again by the same call (a cutscene played before, applied again over its path): replaced
        uint32_t handle = WaterHandle(call->address);
        int slot = -1;
        for (int w = 0; w < SCNMAP_WATERS; w++) {
            if (state->waters[w].present && state->waters[w].handle == handle) {
                slot = w;
                break;
            }
            if (slot < 0 && !state->waters[w].present)
                slot = w;
        }
        if (slot < 0)
            return;
        SCNMap_Water* water = &state->waters[slot];
        SCNMap_WaterDefaults(water);
        water->scale = Bytes_FloatFromBits(call->values[6]);
        water->handle = handle;
        for (int v = 0; v < 3; v++)
            water->position[v] = Bytes_FloatFromBits(call->pointed[v]);
        snprintf(water->texture, sizeof(water->texture), "%s", call->texture);
        snprintf(water->model, sizeof(water->model), "%s", call->model);
        return;
    }
    SCNMap_Water* water = NULL;
    for (int w = 0; w < SCNMAP_WATERS && Known(call, 1) && water == NULL; w++) {
        if (state->waters[w].present && state->waters[w].handle == call->values[1])
            water = &state->waters[w];
    }
    if (water == NULL)
        return;
    switch (call->values[0]) {
    case SCNMAP_WATER_SHOW:
    case SCNMAP_WATER_HIDE:
        water->hidden = call->values[0] == SCNMAP_WATER_HIDE;
        break;
    case SCNMAP_WATER_DELETE:
        *water = (SCNMap_Water) { 0 };
        break;
    // Moved (0x0C18A500), e.g. every frame under the ship that leaves in the ending at the harbor (scene/03/mend), to
    // the position of the ship and the height of the sea
    case SCNMAP_WATER_POSITION:
        for (int v = 0; v < 3; v++) {
            if (call->pointedKnown & (1 << v))
                water->position[v] = Bytes_FloatFromBits(call->pointed[v]);
        }
        water->follows[0] = call->follows;
        break;
    // Turned as a character of the cutscene, by its angle that the emulation doesn't know
    case SCNMAP_WATER_ANGLE:
        water->follows[1] = call->follows;
        if (call->follows == 0)
            SCNMap_WaterOperation(water, call->values, call->count, call->known);
        break;
    case SCNMAP_WATER_SPEED_FILE:
        if (call->texture[0] != '\0')
            snprintf(water->speedFile, sizeof(water->speedFile), "%s", call->texture);
        break;
    // The texture of the wake (its model is the grid of the water), and the file of the alpha of its points
    case SCNMAP_WATER_WAKE:
        if (call->texture[0] != '\0')
            snprintf(water->wake, sizeof(water->wake), "%s", call->texture);
        break;
    case SCNMAP_WATER_WAKE_ALPHA:
        if (call->texture[0] != '\0')
            snprintf(water->wakeAlpha, sizeof(water->wakeAlpha), "%s", call->texture);
        break;
    case SCNMAP_WATER_FOAM:
        if (call->texture[0] != '\0') {
            snprintf(water->foam, sizeof(water->foam), "%s", call->texture);
            water->foamShown = 0;
        }
        break;
    case SCNMAP_WATER_FOAM_START:
        water->foamShown = 1;
        water->foamFrame = call->frame;
        break;
    case SCNMAP_WATER_FOAM_STOP:
    case SCNMAP_WATER_FOAM_FREE:
        water->foamShown = 0;
        break;
    // The spray at the bow of the ship (0x0C18CC60): its position, its texture, and the color of the start (0x0C18CCFC)
    case SCNMAP_WATER_SPRAY:
    case SCNMAP_WATER_SPRAY_SHIBU:
        if ((call->pointedKnown & 7) != 7 || call->texture[0] == '\0')
            break;
        for (int v = 0; v < 3; v++)
            water->sprayPosition[v] = Bytes_FloatFromBits(call->pointed[v]);
        snprintf(water->spray, sizeof(water->spray), "%s", call->texture);
        memcpy(water->sprayColor, (uint8_t[4]) { 0x3E, 0xC6, 0xF8, 0xF6 }, sizeof(water->sprayColor));
        water->sprayHandle = WaterHandle(call->address);
        break;
    case SCNMAP_WATER_SPRAY_STOP:
    case SCNMAP_WATER_SPRAY_FREE:
        water->spray[0] = '\0';
        water->sprayHandle = 0;
        break;
    case SCNMAP_WATER_OFFSET:
        for (int v = 0; v < 3; v++) {
            if (call->pointedKnown & (1 << v))
                water->offset[v] = Bytes_FloatFromBits(call->pointed[v]);
        }
        break;
    // 0x0C18D55C: (alpha, R, G, B), of the particles born from then
    case SCNMAP_WATER_SPRAY_COLOR:
        if (call->count >= 6 && (call->known & 0x3C) == 0x3C) {
            for (int i = 0; i < 4; i++)
                water->sprayColor[i] = (uint8_t)call->values[2 + i];
        }
        break;
    default:
        SCNMap_WaterOperation(water, call->values, call->count, call->known);
        break;
    }
}

void SCNMap_WaterDefaults(SCNMap_Water* water) {
    *water = (SCNMap_Water) { .present = true, .spacing = { 16.0f, 16.0f }, .color = { 255, 255, 255, 255 },
        .shift = { 0, 10 }, .waves = { 0.3f, 2.76f }, .speeds = { -0.06f, -0.06f }, .wakeShift = { 0, -2 },
        .wakeRepeat = { 4, 4 } };
}

void SCNMap_WaterOperation(SCNMap_Water* water, const uint32_t* values, uint32_t count, uint32_t known) {
    // The values from the third one that the operation needs, all known
    static const struct { uint32_t operation, values; } s_needs[] = {
        { SCNMAP_WATER_TILES, 6 }, { SCNMAP_WATER_LIGHT, 3 }, { SCNMAP_WATER_ANGLE, 1 }, { SCNMAP_WATER_WAVES, 2 },
        { SCNMAP_WATER_SPEEDS, 2 }, { SCNMAP_WATER_SHIFT, 2 }, { SCNMAP_WATER_REPEAT, 2 }, { SCNMAP_WATER_LIGHTING, 2 },
        { SCNMAP_WATER_COLOR, 4 }, { SCNMAP_WATER_WAKE_SHIFT, 2 }, { SCNMAP_WATER_WAKE_REPEAT, 2 },
    };
    uint32_t needed = 0;
    for (uint32_t i = 0; i < sizeof(s_needs) / sizeof(s_needs[0]) && count > 0 && (known & 1); i++) {
        if (s_needs[i].operation == values[0])
            needed = s_needs[i].values;
    }
    uint32_t mask = ((1u << needed) - 1u) << 2;
    if (needed == 0 || count < 2 + needed || (known & mask) != mask)
        return;
    switch (values[0]) {
    case SCNMAP_WATER_TILES:
        for (int i = 0; i < 2; i++)
            water->spacing[i] = Bytes_FloatFromBits(values[2 + i]);
        for (int i = 0; i < 4; i++)
            water->tiles[i] = (int32_t)values[4 + i];
        break;
    case SCNMAP_WATER_LIGHT:
        for (int i = 0; i < 3; i++)
            water->light[i] = Bytes_FloatFromBits(values[2 + i]);
        water->lit = 1;
        break;
    case SCNMAP_WATER_ANGLE:
        water->angle = (uint16_t)values[2];
        break;
    // The second value of the amplitudes is kept 10 times bigger (0x0C18A5C2), as the default one
    case SCNMAP_WATER_WAVES:
        water->waves[0] = Bytes_FloatFromBits(values[2]);
        water->waves[1] = Bytes_FloatFromBits(values[3]) * 10.0f;
        break;
    case SCNMAP_WATER_SPEEDS:
        for (int i = 0; i < 2; i++)
            water->speeds[i] = Bytes_FloatFromBits(values[2 + i]);
        break;
    case SCNMAP_WATER_SHIFT:
    case SCNMAP_WATER_REPEAT:
    case SCNMAP_WATER_WAKE_SHIFT:
    case SCNMAP_WATER_WAKE_REPEAT: {
        int16_t* pair = values[0] == SCNMAP_WATER_SHIFT ? water->shift : values[0] == SCNMAP_WATER_REPEAT ?
            water->repeat : values[0] == SCNMAP_WATER_WAKE_SHIFT ? water->wakeShift : water->wakeRepeat;
        pair[0] = (int16_t)values[2];
        pair[1] = (int16_t)values[3];
        break;
    }
    // The type 3 (another bit) isn't a lighting
    case SCNMAP_WATER_LIGHTING: {
        uint8_t bit = values[2] == 1 ? SCNMAP_WATER_LIGHTING_1 : values[2] == 2 ? SCNMAP_WATER_LIGHTING_2 : 0;
        if (values[3] == 1)
            water->lighting |= bit;
        else if (values[3] == 2)
            water->lighting &= (uint8_t)~bit;
        else if (values[3] == 3)
            water->lighting ^= bit;
        break;
    }
    case SCNMAP_WATER_COLOR:
        for (int i = 0; i < 4; i++)
            water->color[i] = (uint8_t)values[2 + i];
        break;
    default:
        break;
    }
}

// The phases of a point of the grid of the foam: the function that the game gives it
typedef enum {
    FOAM_START,     // 0x0C18BEF0: its top and its speed by its distance
    FOAM_RISE,      // 0x0C18BEA0
    FOAM_TURN,      // 0x0C18BE12: how it falls by its distance
    FOAM_FALL,      // 0x0C18BDF2: every frame
    FOAM_FALL_SLOW, // 0x0C18BDCA: every other frame (an even count of the updates, 0x0C227064)
    FOAM_REST,      // 0x0C18BDC4
} FoamPhase;

#define FOAM_FRAMES     400     // Updates after which every point rests

bool SCNMap_FoamAlpha(const SCNMap_Water* water, int32_t frame, uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS]) {
    if (!water->present || !water->foamShown || water->foam[0] == '\0')
        return false;
    // Updated at the frame of the operation 401 and at each one after it; started before the cutscene: at rest
    int64_t updates = water->foamFrame == INT32_MIN ? FOAM_FRAMES : (int64_t)frame - water->foamFrame + 1;
    updates = updates < 0 ? 0 : updates > FOAM_FRAMES ? FOAM_FRAMES : updates;
    const int half = SCNMAP_FOAM_POINTS / 2;
    for (int i = 0; i < SCNMAP_FOAM_POINTS; i++) {
        for (int j = 0; j < SCNMAP_FOAM_POINTS; j++) {
            float x = (float)(i - half) * water->scale, z = (float)(j - half) * water->scale, d2 = x * x + z * z;
            int value = SCNMAP_FOAM_REST, speed = 1, top = SCNMAP_FOAM_REST;
            FoamPhase phase = FOAM_START;
            for (int64_t u = 0; u < updates && phase != FOAM_REST; u++) {
                switch (phase) {
                case FOAM_START:
                    // The tops and the speeds by the square of the distance (0x0C18BFF0 to 0x0C18C004)
                    if (d2 < 2.0f) { top = 128; speed = 7; }
                    else if (d2 < 4.0f) { top = 107; speed = 6; }
                    else if (d2 < 8.0f) { top = 50; speed = 4; }
                    else if (d2 < 12.0f) { top = 30; speed = 3; }
                    else if (d2 < 19.0f) { top = 16; speed = 2; }
                    else if (d2 < 42.0f) { top = 5; speed = 1; }
                    phase = FOAM_RISE;
                    break;
                case FOAM_RISE:
                    if (top >= value + speed)
                        value += speed;
                    else
                        phase = FOAM_TURN;
                    break;
                case FOAM_TURN:
                    speed = 1;
                    phase = d2 < 4.0f ? FOAM_FALL : d2 < 19.0f ? FOAM_FALL_SLOW : FOAM_REST;
                    break;
                case FOAM_FALL_SLOW:
                    if ((u & 1) != 0)
                        break;
                    // Fall through
                case FOAM_FALL:
                    if (value - speed < SCNMAP_FOAM_REST) {
                        value = SCNMAP_FOAM_REST;
                        phase = FOAM_REST;
                    } else
                        value -= speed;
                    break;
                default:
                    break;
                }
            }
            alpha[j * SCNMAP_FOAM_POINTS + i] = (uint8_t)(phase == FOAM_REST ? SCNMAP_FOAM_REST : value);
        }
    }
    return true;
}

// The handle of the emitter of particles created by a call to Particles (the game returns its index)
static uint32_t EmitterHandle(uint32_t address) {
    return 0x8E000000u | (address & 0x00FFFFFFu);
}

// A vector of 3 floats read from the words pointed by an argument (SCNMap_ReadCall), if known
static bool PointedVector(const SCNMap_Call* call, uint32_t first, float vector[3]) {
    if (((call->mirrorKnown >> first) & 7) != 7)
        return false;
    for (int v = 0; v < 3; v++)
        vector[v] = Bytes_FloatFromBits(call->mirror[first + v]);
    return true;
}

// ParticleSpray (0x114): the emitters created (0x0C0B8D94, hidden by it), shown, hidden, deleted, and their velocity, rate,
// size and color
static void ParticlesCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_PARTICLES_CREATE) {
        float position[3], spread[3];
        if (call->count < 7 || (call->known & 0x78) != 0x78 || !PointedVector(call, 0, position) ||
            !PointedVector(call, 3, spread))
            return;
        uint32_t handle = EmitterHandle(call->address);
        int slot = -1;
        for (int e = 0; e < SCNMAP_EMITTERS; e++) {
            if (state->emitters[e].present && state->emitters[e].handle == handle) {
                slot = e;
                break;
            }
            if (slot < 0 && !state->emitters[e].present)
                slot = e;
        }
        if (slot < 0)
            return;
        SCNMap_Emitter* emitter = &state->emitters[slot];
        // The velocity, its random part and the size given by the game (0x0C26C958, 0x0C26C964, 0x0C0B8F14)
        *emitter = (SCNMap_Emitter) { .velocity = { 0.001f, 0.1f, 0.001f }, .velocityRandom = { 0.001f, 0.001f, 0.001f },
            .rate = Bytes_FloatFromBits(call->values[4]), .size = 0.02f, .floor = Bytes_FloatFromBits(call->values[6]),
            .handle = handle, .count = (uint16_t)(call->values[3] < 0xFFFF ? call->values[3] : 0xFFFF),
            .color = { 255, 255, 255, 255 }, .mode = (uint8_t)((call->values[5] >> 8) & 0xF), .present = 1, .hidden = 1 };
        memcpy(emitter->position, position, sizeof(position));
        memcpy(emitter->spread, spread, sizeof(spread));
        return;
    }
    SCNMap_Emitter* emitter = NULL;
    for (int e = 0; e < SCNMAP_EMITTERS && Known(call, 1) && emitter == NULL; e++) {
        if (state->emitters[e].present && state->emitters[e].handle == call->values[1])
            emitter = &state->emitters[e];
    }
    if (emitter == NULL)
        return;
    switch (call->values[0]) {
    case SCNMAP_PARTICLES_SHOW:
    case SCNMAP_PARTICLES_HIDE:
        emitter->hidden = call->values[0] == SCNMAP_PARTICLES_HIDE;
        break;
    case SCNMAP_PARTICLES_DELETE:
        *emitter = (SCNMap_Emitter) { 0 };
        break;
    case SCNMAP_PARTICLES_VELOCITY: {
        float velocity[3], random[3];
        if (PointedVector(call, 0, velocity) && PointedVector(call, 3, random)) {
            memcpy(emitter->velocity, velocity, sizeof(velocity));
            memcpy(emitter->velocityRandom, random, sizeof(random));
        }
        break;
    }
    case SCNMAP_PARTICLES_RATE:
        if (Known(call, 2))
            emitter->rate = Bytes_FloatFromBits(call->values[2]);
        break;
    case SCNMAP_PARTICLES_SIZE:
        if (Known(call, 2))
            emitter->size = Bytes_FloatFromBits(call->values[2]);
        break;
    case SCNMAP_PARTICLES_COLOR:
        if (call->count >= 6 && (call->known & 0x3C) == 0x3C) {
            for (int i = 0; i < 4; i++)
                emitter->color[i] = (uint8_t)call->values[2 + i];
        }
        break;
    default:
        break;
    }
}

// Smoke (0x100): the emitters of the type 0 created (0x0C0B7838, hidden), with the velocity, the size, the scale, the
// growth and the fade given by the game (0x0C26C928, 0x0C26C934, 0x0C0B797C to 0x0C0B798C); then the operations of
// ParticleSpray with other numbers, and those of the puffs (0x0C0B5B44 to 0x0C0B6014)
static void SmokeCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_SMOKE_CREATE) {
        float position[3], spread[3];
        if (call->count < 7 || (call->known & 0x58) != 0x58 || call->values[6] != 0 || !PointedVector(call, 0, position) ||
            !PointedVector(call, 3, spread))
            return;
        uint32_t handle = EmitterHandle(call->address);
        int slot = -1;
        for (int e = 0; e < SCNMAP_EMITTERS; e++) {
            if (state->emitters[e].present && state->emitters[e].handle == handle) {
                slot = e;
                break;
            }
            if (slot < 0 && !state->emitters[e].present)
                slot = e;
        }
        if (slot < 0)
            return;
        SCNMap_Emitter* emitter = &state->emitters[slot];
        *emitter = (SCNMap_Emitter) { .velocity = { 0.0f, 0.008f, 0.0f }, .velocityRandom = { 0.013f, 0.004f, 0.013f },
            .rate = Bytes_FloatFromBits(call->values[4]), .size = 3.0f, .height = 3.0f, .startScale = 0.1f,
            .growth = Bytes_FloatFromBits(0x3BC5E49Au), .fade = 1.2f, .cloud = 128, .contrast = 128, .handle = handle,
            .count = (uint16_t)(call->values[3] < 0xFFFF ? call->values[3] : 0xFFFF), .color = { 255, 255, 255, 255 },
            .smoke = 1, .present = 1, .hidden = 1 };
        memcpy(emitter->position, position, sizeof(position));
        memcpy(emitter->spread, spread, sizeof(spread));
        return;
    }
    SCNMap_Emitter* emitter = NULL;
    for (int e = 0; e < SCNMAP_EMITTERS && Known(call, 1) && emitter == NULL; e++) {
        if (state->emitters[e].present && state->emitters[e].smoke && state->emitters[e].handle == call->values[1])
            emitter = &state->emitters[e];
    }
    if (emitter == NULL)
        return;
    bool known2 = call->count > 2 && Known(call, 2);
    float value = Bytes_FloatFromBits(call->values[2]);
    uint8_t byte = (uint8_t)(call->values[2] < 255 ? call->values[2] : 255);
    switch (call->values[0]) {
    case SCNMAP_PARTICLES_SHOW:
    case SCNMAP_PARTICLES_HIDE:
        emitter->hidden = call->values[0] == SCNMAP_PARTICLES_HIDE;
        break;
    case SCNMAP_PARTICLES_DELETE:
        *emitter = (SCNMap_Emitter) { 0 };
        break;
    case SCNMAP_PARTICLES_VELOCITY: {
        float velocity[3], random[3];
        if (PointedVector(call, 0, velocity) && PointedVector(call, 3, random)) {
            memcpy(emitter->velocity, velocity, sizeof(velocity));
            memcpy(emitter->velocityRandom, random, sizeof(random));
        }
        break;
    }
    case SCNMAP_SMOKE_PLACE: {
        float position[3], spread[3];
        if (PointedVector(call, 0, position) && PointedVector(call, 3, spread)) {
            memcpy(emitter->position, position, sizeof(position));
            memcpy(emitter->spread, spread, sizeof(spread));
            emitter->follows = call->follows;
        }
        break;
    }
    case SCNMAP_PARTICLES_RATE:
        if (known2)
            emitter->rate = value;
        break;
    case SCNMAP_SMOKE_SIZE:
        if (known2 && call->count > 3 && Known(call, 3)) {
            emitter->size = value;
            emitter->height = Bytes_FloatFromBits(call->values[3]);
        }
        break;
    // Alpha, R and G: the blue is not given (a word of the stack of the game), taken as the green
    case SCNMAP_SMOKE_COLOR:
        if (call->count >= 5 && (call->known & 0x1C) == 0x1C) {
            for (int i = 0; i < 3; i++)
                emitter->color[i] = (uint8_t)call->values[2 + i];
            emitter->color[3] = emitter->color[2];
        }
        break;
    case SCNMAP_SMOKE_SCALE:
        if (known2)
            emitter->startScale = value;
        break;
    case SCNMAP_SMOKE_GROWTH:
        if (known2) {
            emitter->cloud = byte;
            emitter->growth = (float)call->values[2] / 255.0f * 0.02f - 0.004f;
        }
        break;
    case SCNMAP_SMOKE_FADE:
        if (known2) {
            emitter->contrast = byte;
            emitter->fade = (float)call->values[2] / 255.0f + 0.7f;
        }
        break;
    case SCNMAP_SMOKE_PHASE:
        if (known2)
            emitter->phase = value;
        break;
    default:
        break;
    }
}

void SCNMap_Apply(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call) {
    SCNMap_Advance(state, call->frame);
    switch (call->id) {
    case SCNGAME_PACKAGE:
        if (!Known(call, 0) || !Known(call, 1) || call->values[0] != 0)
            break;
        if (call->values[1] == 0 || call->values[1] == 8) {
            if (call->name[0] == '\0')
                state->unknownLoads++;
            else
                LoadPackage(setup, state, SCNMap_FindPackage(setup, call->name));
        } else if (call->values[1] == 6 && call->name[0] != '\0')
            FreePackage(state, SCNMap_FindPackage(setup, call->name));
        break;
    case SCNGAME_MAP_DISPLAY:
        if (Known(call, 0) && call->values[0] < SCNMAP_SLOTS) {
            uint32_t bit = 1u << call->values[0];
            state->displaySet |= bit;
            state->displayVaries &= ~bit;
            state->shown &= ~bit;
            if (!Known(call, 1))
                state->displayVaries |= bit;
            else if (call->values[1] != 0)
                state->shown |= bit;
        }
        break;
    case SCNGAME_MAP_OPACITY:
        if (Known(call, 0) && Known(call, 1) && call->values[0] < SCNMAP_SLOTS) {
            float opacity = Bytes_FloatFromBits(call->values[1]);
            state->opacitySet |= 1u << call->values[0];
            state->opacity[call->values[0]] = opacity > 1.0f ? 1.0f : opacity;
        }
        break;
    case SCNGAME_MAP_POSITION:
        PlaceCall(state, call);
        break;
    case SCNGAME_SCROLL:
        ScrollCall(state, call);
        break;
    case SCNGAME_SKY_WEATHER:
        if (Known(call, 0) && (call->values[0] == SCNSKY_START || call->values[0] == SCNSKY_STOP))
            state->airStopped = call->values[0] == SCNSKY_STOP;
        if (Known(call, 0) && (call->values[0] == SCNSKY_START || call->values[0] == SCNSKY_CHOOSE)) {
            EndFade(state);
            state->scroll = SCNMAP_SCROLL_WEATHER;
        } else if (Known(call, 0) && call->values[0] == 15) {
            // Whether the module gives the colors of its tables to the particles every frame (0x0C1BCB68)
            state->tableColors = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->tableColorsOn = Known(call, 1) && call->values[1] != 0;
        } else if (Known(call, 0) && call->values[0] == SCNSKY_AIR_LIGHT_OP) {
            // The light of the weather module switched off (e.g. before the night of the shrine of the cutscene of
            // seqdata0.bin of NZOM in scene/03/mend, lit by the group of lights) or on
            state->airLight = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->airLightOn = Known(call, 1) && call->values[1] != 0;
        } else if (Known(call, 0) && call->values[0] == SCNSKY_AIR_BACK_OP) {
            // Its colors of the background switched off (e.g. before the last cutscenes of scene/03/mend, which set others)
            // or on
            state->airBack = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->airBackOn = Known(call, 1) && call->values[1] != 0;
        } else if (Known(call, 0) && (call->values[0] == SCNSKY_AIR_SET_OP || call->values[0] == SCNSKY_AIR_CLEAR_OP)) {
            if (!Known(call, 1))
                state->airLight = state->airBack = SCNMAP_VARIES;
            if (Known(call, 1) && (call->values[1] & SCNSKY_AIR_LIGHT)) {
                state->airLight = SCNMAP_SET;
                state->airLightOn = call->values[0] == SCNSKY_AIR_SET_OP;
            }
            if (Known(call, 1) && (call->values[1] & SCNSKY_AIR_BACK)) {
                state->airBack = SCNMAP_SET;
                state->airBackOn = call->values[0] == SCNSKY_AIR_SET_OP;
            }
        }
        break;
    case SCNGAME_WEATHER_ENABLE:
        if (Known(call, 0) && call->values[0] == 1) {
            state->weather = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->weatherOn = Known(call, 1) && call->values[1] != 0;
        }
        break;
    case SCNGAME_LIGHT_GROUP:
        if (Known(call, 0) && call->values[0] < MAPINFO_LIGHT_GROUPS) {
            state->lightGroup = (uint8_t)call->values[0];
            state->ambientSet = SCNMAP_UNSET;
            state->intensitySet = 0;
        }
        break;
    case SCNGAME_AMBIENT:
        // The first value is replaced by the luminance of the color
        if ((call->pointedKnown & 0xE) == 0xE) {
            state->ambientSet = SCNMAP_SET;
            for (int c = 0; c < 3; c++)
                state->ambient[c] = Bytes_FloatFromBits(call->pointed[c + 1]);
        }
        break;
    case SCNGAME_LIGHT:
        if (Known(call, 0) && Known(call, 1) && Known(call, 2) && call->values[0] < SCNMAP_LIGHTS &&
            call->values[1] == SCNMAP_LIGHT_INTENSITY) {
            state->intensitySet |= 1u << call->values[0];
            state->intensities[call->values[0]] = Bytes_FloatFromBits(call->values[2]);
        }
        break;
    case SCNGAME_WEATHER:
        WeatherCall(state, call);
        break;
    case SCNGAME_RAIN_SNOW:
        RainSnowCall(state, call);
        break;
    case SCNGAME_WEATHER_AREA:
        WeatherAreaCall(state, call);
        break;
    case SCNGAME_BACK_COLORS:
        if (!Known(call, 0))
            break;
        if (call->values[0] == 0) {
            state->back = call->pointedKnown == 0xF ? SCNMAP_SET : SCNMAP_VARIES;
            memcpy(state->backColors, call->pointed, sizeof(state->backColors));
        } else if (call->values[0] == 2) {
            state->clear = SCNMAP_SET;
            state->clearFlag = 1;
            state->clearColorSet = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->clearColor = call->values[1];
        } else if (call->values[0] == 4) {
            state->clear = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
            state->clearFlag = Known(call, 1) && call->values[1] != 0;
        }
        break;
    case SCNGAME_SKY_SHOWN:
        state->skyHidden = !Known(call, 0) ? SCNMAP_VARIES : call->values[0] == 0 ? SCNMAP_SET : SCNMAP_UNSET;
        break;
    case SCNGAME_FOG:
        state->fog = call->pointedKnown == 0xF ? SCNMAP_SET : SCNMAP_VARIES;
        for (int v = 0; v < 3; v++)
            state->fogValues[v] = Bytes_FloatFromBits(call->pointed[v]);
        state->fogColor = call->pointed[3];
        state->fogEnabled = SCNMAP_SET;
        state->fogOn = 1;
        break;
    case SCNGAME_FOG_ENABLE:
        state->fogEnabled = Known(call, 0) ? SCNMAP_SET : SCNMAP_VARIES;
        state->fogOn = Known(call, 0) && call->values[0] != 0;
        break;
    case SCNGAME_FOG_SET:
        FogSetCall(setup, state, call);
        break;
    case SCNGAME_MIRROR:
        MirrorCall(state, call);
        break;
    case SCNGAME_WATER:
        WaterCall(state, call);
        break;
    case SCNGAME_PARTICLE_SPRAY:
        ParticlesCall(state, call);
        break;
    case SCNGAME_SMOKE:
        SmokeCall(state, call);
        break;
    default:
        break;
    }
}

bool SCNMap_IsPackageKnown(const SCNMap_Setup* setup, const SCNMap_State* state, const char* name, bool* loaded) {
    int package = SCNMap_FindPackage(setup, name);
    if (package < 0)
        return false;
    *loaded = IsLoaded(state, package);
    return true;
}

int SCNMap_SlotOf(const SCNMap_Setup* setup, const SCNMap_State* state, int package, const char* model) {
    int index = SCNMap_ModelIndex(setup, package, model);
    for (int s = 0; index >= 0 && s < SCNMAP_SLOTS; s++) {
        if (state->slotPackages[s] == (uint8_t)package && state->slotModels[s] == (uint8_t)index)
            return s;
    }
    return -1;
}

// The emulation

// The 4 words pointed by an argument
static void ReadPointed(const VM_Call* call, uint32_t argument, VM_Memory* memory, SCNMap_Call* out) {
    if (argument >= call->count || !(call->known & (1u << argument)) || memory == NULL)
        return;
    uint8_t bytes[16];
    uint32_t known = 0;
    if (!VM_ReadMemory(memory, call->values[argument], sizeof(bytes), bytes, &known))
        return;
    for (int v = 0; v < 4; v++) {
        memcpy(&out->pointed[v], bytes + v * 4, 4);
        if (((known >> (v * 4)) & 0xF) == 0xF)
            out->pointedKnown |= (uint8_t)(1 << v);
    }
}

// The words pointed by an argument of Mirror into out->mirror from first
static void ReadMirrorWords(const VM_Call* call, uint32_t argument, VM_Memory* memory, uint32_t first, uint32_t count,
    SCNMap_Call* out) {
    uint8_t bytes[24];
    uint32_t known = 0;
    if (memory == NULL || !VM_ReadMemory(memory, call->values[argument], count * 4, bytes, &known))
        return;
    for (uint32_t v = 0; v < count; v++) {
        memcpy(&out->mirror[first + v], bytes + v * 4, 4);
        if (((known >> (v * 4)) & 0xF) == 0xF)
            out->mirrorKnown |= (uint16_t)(1u << (first + v));
    }
}

// The plane of Mirror and its angles, when they aren't NULL
static void ReadMirror(const VM_Call* call, VM_Memory* memory, SCNMap_Call* out) {
    if (call->count < 1 || !(call->known & 1) || call->values[0] == 0)
        return;
    ReadMirrorWords(call, 0, memory, 0, 6, out);
    if (call->count > 1 && (call->known & 2) && call->values[1] != 0)
        ReadMirrorWords(call, 1, memory, 6, 3, out);
}

bool SCNMap_ReadCall(const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame, SCNMap_Call* out) {
    if (!SCNMap_Changes(call->id))
        return false;
    memset(out, 0, sizeof(*out));
    out->frame = frame;
    out->address = call->address;
    out->id = call->id;
    out->count = call->count < VM_MAX_ARGUMENTS ? call->count : VM_MAX_ARGUMENTS;
    memcpy(out->values, call->values, out->count * sizeof(uint32_t));
    out->known = (uint16_t)(call->known & ((1u << out->count) - 1));
    bool known0 = (call->known & 1) != 0, known1 = (call->known & 2) != 0;
    char text[SCNMAP_NAME_SIZE];
    switch (call->id) {
    case SCNGAME_PACKAGE:
        if (!known0 || !known1 || call->values[0] != 0)
            return true;
        if ((call->values[1] == 0 && call->count > 3 && (call->known & 8)) || (call->values[1] == 6 && call->count > 2 && (call->known & 4))) {
            VM_DataString(program, call->values[call->values[1] == 0 ? 3 : 2], text, sizeof(text));
            SCNMap_PackageName(text, out->name, sizeof(out->name));
        } else if (call->values[1] == 8 && call->count > 3 && (call->known & 0xC) == 0xC) {
            // The AFS file, by the address of its name (SCNMap_Answer), and the entry of the PKF
            VM_DataString(program, call->values[2], text, sizeof(text));
            if (text[0] != '\0') {
                char afs[SCNMAP_NAME_SIZE + 8];
                snprintf(afs, sizeof(afs), "%s#%03u", text, call->values[3]);
                SCNMap_PackageName(afs, out->name, sizeof(out->name));
            }
        }
        break;
    case SCNGAME_SCROLL:
        if (known0 && (call->values[0] == 0 || call->values[0] == 1) && call->count > 2 && (call->known & 4))
            VM_DataString(program, call->values[2], out->name, sizeof(out->name));
        break;
    case SCNGAME_BACK_COLORS:
        if (known0 && call->values[0] == 0)
            ReadPointed(call, 1, memory, out);
        break;
    case SCNGAME_FOG:
        ReadPointed(call, 0, memory, out);
        break;
    case SCNGAME_MAP_POSITION:
        ReadPointed(call, 1, memory, out);
        break;
    case SCNGAME_AMBIENT:
        ReadPointed(call, 0, memory, out);
        break;
    case SCNGAME_MIRROR:
        ReadMirror(call, memory, out);
        break;
    case SCNGAME_WATER:
        // The new position or the offset of the spray, 3 floats pointed by argument 2
        if (known0 && (call->values[0] == SCNMAP_WATER_POSITION || call->values[0] == SCNMAP_WATER_OFFSET))
            ReadPointed(call, 2, memory, out);
        if (known0 && call->values[0] == SCNMAP_WATER_CREATE && call->count >= 7 && (call->known & 0x3C) == 0x3C) {
            ReadPointed(call, 1, memory, out);
            char folder[SCNMAP_WATER_NAME], name[SCNMAP_WATER_NAME];
            VM_DataString(program, call->values[2], folder, sizeof(folder));
            VM_DataString(program, call->values[3], name, sizeof(name));
            snprintf(out->texture, sizeof(out->texture), "%s/%s", folder, name);
            VM_DataString(program, call->values[4], folder, sizeof(folder));
            VM_DataString(program, call->values[5], name, sizeof(name));
            snprintf(out->model, sizeof(out->model), "%s/%s", folder, name);
        }
        // The texture of the foam or of the wake, the file of the speeds of the waves or of the alpha of the wake: their
        // folder and their name
        if (known0 && (call->values[0] == SCNMAP_WATER_FOAM || call->values[0] == SCNMAP_WATER_SPEED_FILE ||
            call->values[0] == SCNMAP_WATER_WAKE || call->values[0] == SCNMAP_WATER_WAKE_ALPHA) &&
            call->count >= 4 && (call->known & 0xC) == 0xC) {
            char folder[SCNMAP_WATER_NAME], name[SCNMAP_WATER_NAME];
            VM_DataString(program, call->values[2], folder, sizeof(folder));
            VM_DataString(program, call->values[3], name, sizeof(name));
            snprintf(out->texture, sizeof(out->texture), "%s/%s", folder, name);
        }
        // The spray: its position pointed by argument 2, its texture (folder and name, or shibu.pvr for 201)
        if (known0 && (call->values[0] == SCNMAP_WATER_SPRAY || call->values[0] == SCNMAP_WATER_SPRAY_SHIBU) &&
            call->count >= 3 && (call->known & 4)) {
            ReadPointed(call, 2, memory, out);
            if (call->values[0] == SCNMAP_WATER_SPRAY_SHIBU)
                snprintf(out->texture, sizeof(out->texture), "model/object/shibu.pvr");
            else if (call->count >= 5 && (call->known & 0x18) == 0x18) {
                char folder[SCNMAP_WATER_NAME], name[SCNMAP_WATER_NAME];
                VM_DataString(program, call->values[3], folder, sizeof(folder));
                VM_DataString(program, call->values[4], name, sizeof(name));
                snprintf(out->texture, sizeof(out->texture), "%s/%s", folder, name);
            }
        }
        break;
    case SCNGAME_PARTICLE_SPRAY:
    case SCNGAME_SMOKE: {
        // The two vectors of the creation (position, spread) and of the velocity (velocity, random part)
        uint32_t create = call->id == SCNGAME_SMOKE ? SCNMAP_SMOKE_CREATE : SCNMAP_PARTICLES_CREATE;
        if (known0 && (call->values[0] == create || call->values[0] == SCNMAP_PARTICLES_VELOCITY ||
            (call->id == SCNGAME_SMOKE && call->values[0] == SCNMAP_SMOKE_PLACE))) {
            uint32_t first = call->values[0] == create ? 1 : 2;
            for (uint32_t v = 0; v < 2; v++) {
                if (first + v < call->count && (call->known & (1u << (first + v))) && call->values[first + v] != 0)
                    ReadMirrorWords(call, first + v, memory, v * 3, 3, out);
            }
        }
        break;
    }
    default:
        break;
    }
    return true;
}

bool SCNMap_Answer(const VM_Call* call, VM_Answer* answer) {
    if (call->id == SCNGAME_WEATHER_AREA && call->count > 0 && (call->known & 1) &&
        (call->values[0] == 1 || call->values[0] == 6 || call->values[0] == 8)) {
        *answer = (VM_Answer) { .known = true, .value = AreaHandle(call->address) };
        return true;
    }
    if (call->id == SCNGAME_WATER && call->count > 0 && (call->known & 1) && call->values[0] == SCNMAP_WATER_CREATE) {
        *answer = (VM_Answer) { .known = true, .value = WaterHandle(call->address) };
        return true;
    }
    if (((call->id == SCNGAME_PARTICLE_SPRAY && call->values[0] == SCNMAP_PARTICLES_CREATE) ||
        (call->id == SCNGAME_SMOKE && call->values[0] == SCNMAP_SMOKE_CREATE)) && call->count > 0 && (call->known & 1)) {
        *answer = (VM_Answer) { .known = true, .value = EmitterHandle(call->address) };
        return true;
    }
    if (call->id != SCNGAME_PACKAGE || call->count < 4 || (call->known & 0xB) != 0xB || call->values[0] != 1 ||
        call->values[1] != 0)
        return false;
    *answer = (VM_Answer) { .known = true, .value = call->values[3] };
    return true;
}

#define SCNMAP_CHUNK    32      // Bytes read or written at once in the memory of the emulation

bool SCNMap_Load(const SCNMap_Setup* setup, VM_Memory* memory, SCNMap_State* state) {
    uint8_t* bytes = (uint8_t*)state;
    bool known = true;
    for (uint32_t offset = 0; offset < sizeof(*state) && known; offset += SCNMAP_CHUNK) {
        uint32_t size = sizeof(*state) - offset < SCNMAP_CHUNK ? (uint32_t)(sizeof(*state) - offset) : SCNMAP_CHUNK, bits = 0;
        known = VM_ReadMemory(memory, VM_GAME_BASE + SCNMAP_GAME_OFFSET + offset, size, bytes + offset, &bits) &&
            bits == (size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
    if (known && state->marker == SCNMAP_MARKER)
        return true;
    SCNMap_Init(setup, state);
    return false;
}

void SCNMap_Store(VM_Memory* memory, const SCNMap_State* state) {
    const uint8_t* bytes = (const uint8_t*)state;
    for (uint32_t offset = 0; offset < sizeof(*state); offset += SCNMAP_CHUNK) {
        uint32_t size = sizeof(*state) - offset < SCNMAP_CHUNK ? (uint32_t)(sizeof(*state) - offset) : SCNMAP_CHUNK;
        VM_WriteMemory(memory, VM_GAME_BASE + SCNMAP_GAME_OFFSET + offset, size, bytes + offset,
            size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
}

bool SCNMap_Run(const SCNMap_Setup* setup, const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame,
    SCNMap_Call* out) {
    if (setup == NULL ||!SCNMap_ReadCall(program, call, memory, frame, out))
        return false;
    SCNMap_State state;
    SCNMap_Load(setup, memory, &state);
    SCNMap_Apply(setup, &state, out);
    SCNMap_Store(memory, &state);
    return true;
}

void SCNMap_AddPackages(const SCNMap_State* start, SCNMap_State* state) {
    for (uint32_t s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t p = start->slotPackages[s];
        if (p >= SCNMAP_PACKAGES || state->slotPackages[s] != SCNMAP_SLOT_FREE || (state->loaded[p / 32] & (1u << (p % 32))) ||
            !(start->loaded[p / 32] & (1u << (p % 32))))
            continue;
        uint32_t bit = 1u << s;
        state->slotPackages[s] = p;
        state->slotModels[s] = start->slotModels[s];
        state->displaySet = (state->displaySet & ~bit) | (start->displaySet & bit);
        state->shown = (state->shown & ~bit) | (start->shown & bit);
        state->displayVaries = (state->displayVaries & ~bit) | (start->displayVaries & bit);
        state->opacitySet = (state->opacitySet & ~bit) | (start->opacitySet & bit);
        state->opacity[s] = start->opacity[s];
        state->placeSet = (state->placeSet & ~bit) | (start->placeSet & bit);
        state->placeVaries = (state->placeVaries & ~bit) | (start->placeVaries & bit);
        memcpy(state->translations[s], start->translations[s], sizeof(state->translations[s]));
        state->angles[s] = start->angles[s];
    }
    // Once all its models are placed
    for (uint32_t s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t p = state->slotPackages[s];
        if (p < SCNMAP_PACKAGES && (start->loaded[p / 32] & (1u << (p % 32))))
            state->loaded[p / 32] |= 1u << (p % 32);
    }
}

void SCNMap_ForgetUnloaded(const SCNMap_Setup* setup, const BC_Program* program, SCNMap_State* state) {
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        const SH4_Value* a = call->arguments;
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_PACKAGE || call->argumentCount < 3 ||
            a[0].kind != SH4_VALUE_CONSTANT || a[0].value != 0 || a[1].kind != SH4_VALUE_CONSTANT || a[1].value != 6 ||
            a[2].kind != SH4_VALUE_DATA)
            continue;
        char text[SCNMAP_NAME_SIZE], name[SCNMAP_NAME_SIZE];
        DataText(program, a[2].value, text, sizeof(text));
        SCNMap_PackageName(text, name, sizeof(name));
        int32_t package = SCNMap_FindPackage(setup, name);
        if (package >= 0)
            state->loaded[package / 32] &= ~(1u << (package % 32));
    }
}

bool SCNMap_FromSnapshot(const SCNMap_Setup* setup, const VM_Snapshot* snapshot, SCNMap_State* state) {
    uint8_t* bytes = (uint8_t*)state;
    bool known = true;
    for (uint32_t offset = 0; offset < sizeof(*state) && known; offset += SCNMAP_CHUNK) {
        uint32_t size = sizeof(*state) - offset < SCNMAP_CHUNK ? (uint32_t)(sizeof(*state) - offset) : SCNMAP_CHUNK, bits = 0;
        known = VM_ReadSnapshotGame(snapshot, VM_GAME_BASE + SCNMAP_GAME_OFFSET + offset, size, bytes + offset, &bits) &&
            bits == (size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
    if (known && state->marker == SCNMAP_MARKER)
        return true;
    SCNMap_Init(setup, state);
    return false;
}
