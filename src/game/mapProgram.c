#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "app/gameDB.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/path.h"
#include "core/text.h"
#include "core/log.h"
#include "formats/archive/pks.h"
#include "formats/script/scn.h"
#include "scenario/scnBytecode.h"
#include "scenario/scnPair.h"
#include "sh4/sh4Program.h"
#include "game/mapProgram.h"

#define MAPPROGRAM_PATH_SIZE 1200

// Splits the last parts of a path: parts[0] is the last one. Returns false if it has fewer parts
static bool SplitPath(const char* path, char* root, size_t rootSize, const char** parts, int count) {
    snprintf(root, rootSize, "%s", path);
    for (int p = 0; p < count; p++) {
        char* separator = strrchr(root, '/');
        char* backslash = strrchr(root, '\\');
        if (backslash != NULL && (separator == NULL || backslash > separator))
            separator = backslash;
        if (separator == NULL)
            return false;
        *separator = '\0';
        parts[p] = separator + 1;
    }
    return true;
}

bool MapProgram_ScnPath(const char* mapinfoPath, char* name, size_t nameSize, char* path, size_t pathSize) {
    // The last 4 parts of the path: scene, NN, <map>, mapinfo.bin
    char root[MAPPROGRAM_PATH_SIZE];
    const char* parts[4] = { NULL };
    if (!SplitPath(mapinfoPath, root, sizeof(root), parts, 4) || strlen(parts[2]) != 2 || strlen(parts[1]) >= 16)
        return false;
    snprintf(name, nameSize, "act%s_%s.scn", parts[2], parts[1]);
    Text_Lower(name, name, nameSize);
    snprintf(path, pathSize, "%s/scenario/%s", root, name);
    return true;
}

bool MapProgram_Emulate(SD_Data* data, const SH4_Program* sh4, const BC_Program* bytecode, const SCN_Pair* pair) {
    VM_Result emulation;
    if (!VM_Run(bytecode, &emulation))
        return false;
    Log_Info("[MapProgram]: emulation: %u threads (%u not run), %llu instructions, %u calls\n", emulation.threads,
        emulation.skipped, (unsigned long long)emulation.steps, emulation.callCount);
    bool ok = SD_ReadEmulation(data, sh4, bytecode, pair, &emulation);
    VM_Free(&emulation);
    return ok;
}

void MapProgram_FreePackages(MapPackages* packages) {
    for (uint32_t i = 0; i < packages->count; i++)
        IPAC_FreeFiles(&packages->items[i].files);
    free(packages->items);
    memset(packages, 0, sizeof(*packages));
}

// The files of a PKS file, kept in packages. NULL if it isn't found or on memory error
static const IPAC_FileList* PackageFiles(MapPackages* packages, const char* path) {
    for (uint32_t i = 0; i < packages->count; i++) {
        if (strcmp(packages->items[i].path, path) == 0)
            return &packages->items[i].files;
    }
    MapPackageFiles* items = realloc(packages->items, (packages->count + 1) * sizeof(MapPackageFiles));
    if (items == NULL)
        return NULL;
    packages->items = items;
    MapPackageFiles* added = &items[packages->count++];
    memset(added, 0, sizeof(*added));
    snprintf(added->path, sizeof(added->path), "%s", path);
    if (FS_FileExists(path))
        PKS_LoadFiles(path, &added->files);
    return &added->files;
}

// The names of the AUTH files that the program loads by their number in a package of the folder of the map, as the
// programs write them ("seqdata1.bin" for SEQDATA1.AUTH)
static void NameSequences(MapPackages* packages, const char* mapinfoPath, SD_Data* data) {
    char mapFolder[MAPPROGRAM_PATH_SIZE], path[MAPPROGRAM_PATH_SIZE], lower[SD_NAME_SIZE];
    Path_Directory(mapinfoPath, mapFolder, sizeof(mapFolder));
    for (uint32_t i = 0; i < data->count; i++) {
        const SD_Reference* first = &data->references[i];
        bool done = first->kind != SD_SEQUENCE || first->name[0] != '#';
        for (uint32_t j = 0; j < i && !done; j++)
            done = data->references[j].kind == SD_SEQUENCE && data->references[j].name[0] == '#' &&
                strcmp(data->references[j].folder, first->folder) == 0;     // Not found before
        if (done)
            continue;
        char folder[SD_NAME_SIZE];
        snprintf(folder, sizeof(folder), "%s", first->folder);
        snprintf(lower, sizeof(lower), "%s", folder);
        Text_Lower(lower, lower, sizeof(lower));
        snprintf(path, sizeof(path), "%s/%s.pks", mapFolder, lower);
        const IPAC_FileList* list = PackageFiles(packages, path);
        int32_t number = 0;
        if (list != NULL) {
            for (uint32_t f = 0; f < list->count; f++) {
                if (strcmp(list->files[f].type, "AUTH") != 0)
                    continue;
                char base[SD_NAME_SIZE - 4];
                snprintf(base, sizeof(base), "%s", list->files[f].filename);
                char* extension = strchr(base, '.');
                if (extension != NULL)
                    *extension = '\0';
                for (int c = 0; c < 7 && strncmp(list->files[f].filename, "SEQDATA", 7) == 0; c++)
                    base[c] = (char)tolower((unsigned char)base[c]);
                for (uint32_t j = i; j < data->count; j++) {
                    SD_Reference* reference = &data->references[j];
                    if (reference->kind == SD_SEQUENCE && reference->name[0] == '#' && reference->number == number &&
                        strcmp(reference->folder, folder) == 0)
                        snprintf(reference->name, sizeof(reference->name), "%s.bin", base);
                }
                number++;
            }
        }
    }
}

// bytecode: that of the map (MapProgram_LoadBytecode), NULL if it has none
static bool ReadData(const MAPINFO_File* file, const BC_Program* bytecode, SD_Data* data) {
    memset(data, 0, sizeof(*data));
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "SCN3");
    SCN_Program scn;
    if (chunk == NULL || !SCN_Read(file->data + chunk->offset, chunk->size, &scn))
        return false;
    const bool* characterFunctions = GameDB_CharacterFunctions();
    bool read = false;
    if (!SCN_IsSH4(&scn))
        return bytecode != NULL && SD_ReadProgram(data, NULL, bytecode, NULL, characterFunctions) &&
            MapProgram_Emulate(data, NULL, bytecode, NULL);
    SH4_Program sh4;
    if (!SH4_AnalyzeProgram(&sh4, scn.data, scn.header.codeStart, scn.header.dataStart, scn.header.end, scn.header.entry))
        return false;
    // With the arguments of the bytecode of its SCN file if it is found
    SCN_Pair pair;
    if (bytecode != NULL && SCN_PairPrograms(&pair, &sh4, bytecode)) {
        read = SD_ReadProgram(data, &sh4, bytecode, &pair, characterFunctions) &&
            MapProgram_Emulate(data, &sh4, bytecode, &pair);
        SCN_FreePair(&pair);
    }
    if (!read)
        read = SD_ReadProgram(data, &sh4, NULL, NULL, characterFunctions);
    SH4_FreeProgram(&sh4);
    return read;
}

bool MapProgram_Read(const char* mapinfoPath, const MAPINFO_File* file, SD_Data* data) {
    MapBytecode bytecode;
    MapPackages packages = { 0 };
    bool loaded = MapProgram_LoadBytecode(mapinfoPath, file, &bytecode);
    bool read = ReadData(file, loaded ? &bytecode.program : NULL, data);
    if (read)
        NameSequences(&packages, mapinfoPath, data);
    MapProgram_FreePackages(&packages);
    if (loaded)
        MapProgram_FreeBytecode(&bytecode);
    return read;
}

bool MapProgram_LoadBytecode(const char* mapinfoPath, const MAPINFO_File* file, MapBytecode* bytecode) {
    memset(bytecode, 0, sizeof(*bytecode));
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "SCN3");
    if (chunk == NULL || !SCN_Read(file->data + chunk->offset, chunk->size, &bytecode->scn))
        return false;
    if (SCN_IsSH4(&bytecode->scn)) {
        char name[64], path[MAPPROGRAM_PATH_SIZE];
        size_t size = 0;
        if (!MapProgram_ScnPath(mapinfoPath, name, sizeof(name), path, sizeof(path)) || !FS_FileExists(path) ||
            (bytecode->data = File_LoadToMemoryDecompressed(path, &size)) == NULL ||
            !SCN_Read(bytecode->data, size, &bytecode->scn) || SCN_IsSH4(&bytecode->scn)) {
            MapProgram_FreeBytecode(bytecode);
            return false;
        }
    }
    if (!BC_AnalyzeProgram(&bytecode->program, &bytecode->scn)) {
        MapProgram_FreeBytecode(bytecode);
        return false;
    }
    bytecode->loaded = true;
    return true;
}

void MapProgram_FreeBytecode(MapBytecode* bytecode) {
    if (bytecode->loaded)
        BC_FreeProgram(&bytecode->program);
    free(bytecode->data);
    memset(bytecode, 0, sizeof(*bytecode));
}

MapSession* MapProgram_OpenSession(const char* mapinfoPath) {
    MapSession* session = calloc(1, sizeof(MapSession));
    if (session == NULL)
        return NULL;
    snprintf(session->path, sizeof(session->path), "%s", mapinfoPath);
    Path_ToSlashes(session->path);
    if (!MAPINFO_Load(mapinfoPath, &session->mapinfo)) {
        free(session);
        return NULL;
    }
    double start = GetTime();
    bool loaded = MapProgram_LoadBytecode(mapinfoPath, &session->mapinfo, &session->bytecode);
    const BC_Program* program = loaded ? &session->bytecode.program : NULL;
    double analyzed = GetTime();
    session->hasData = ReadData(&session->mapinfo, program, &session->data);
    double emulated = GetTime();
    if (session->hasData)
        NameSequences(&session->packages, mapinfoPath, &session->data);
    else
        SD_FreeData(&session->data);
    session->hasSetup = loaded && SCNMap_LoadSetup(mapinfoPath, &session->mapinfo, program, &session->setup);
    Log_Info("[Timing]: program of the map: bytecode %.0f ms, calls and emulation %.0f ms, packages %.0f ms\n",
        (analyzed - start) * 1000.0, (emulated - analyzed) * 1000.0, (GetTime() - emulated) * 1000.0);
    return session;
}

void MapProgram_CloseSession(MapSession* session) {
    if (session == NULL)
        return;
    SCNCutscene_FreeChain(session->chain);
    free((void*)session->files);
    free(session->frames);
    free(session->loadFrames);
    MapProgram_FreePackages(&session->packages);
    SD_FreeData(&session->data);
    if (session->hasSetup)
        SCNMap_FreeSetup(&session->setup);
    MapProgram_FreeBytecode(&session->bytecode);
    MAPINFO_Free(&session->mapinfo);
    free(session);
}

bool MapProgram_IsSession(const MapSession* session, const char* mapinfoPath) {
    char path[MAPPROGRAM_PATH_SIZE];
    snprintf(path, sizeof(path), "%s", mapinfoPath);
    Path_ToSlashes(path);
    return session != NULL && Text_EqualsIgnoreCase(session->path, path);
}

// The start of the only function of the program that plays the slot, given as a constant. Returns false if none or several
static bool SlotFunction(const BC_Program* program, int32_t slot, uint32_t* start) {
    int found = -1;
    for (uint32_t c = 0; c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_CUTSCENE || call->argumentCount < 1 ||
            call->arguments[0].kind != SH4_VALUE_CONSTANT || call->arguments[0].value != (uint32_t)slot)
            continue;
        int function = BC_FunctionAt(program, call->address);
        if (function < 0 || (found >= 0 && found != function))
            return false;
        found = function;
    }
    if (found < 0)
        return false;
    *start = program->functions[found];
    return true;
}

// The unused cutscene of the index played in the place of another one (GameDB_Cutscene.instead), NULL if it isn't one
static const GameDB_Cutscene* PlacedCutscene(const char* mapinfoPath, const SD_Reference* sequence) {
    char root[MAPPROGRAM_PATH_SIZE];
    const char* parts[4] = { NULL };
    if (sequence == NULL || !SplitPath(mapinfoPath, root, sizeof(root), parts, 4))
        return NULL;
    const GameDB_Cutscene* cutscene = GameDB_FindCutscene(parts[1], parts[2], sequence->name, sequence->folder);
    return cutscene != NULL && cutscene->instead[0] != '\0' ? cutscene : NULL;
}

bool MapProgram_IsPlaced(const char* mapinfoPath, const SD_Reference* sequence) {
    return PlacedCutscene(mapinfoPath, sequence) != NULL;
}

bool MapProgram_PlaceUnused(const char* mapinfoPath, const SD_Data* data, const SD_Reference* sequence, MapBytecode* bytecode) {
    const GameDB_Cutscene* unused = PlacedCutscene(mapinfoPath, sequence);
    if (unused == NULL)
        return false;
    for (uint32_t i = 0; i < data->count; i++) {
        const SD_Reference* instead = &data->references[i];
        uint32_t function, by;
        if (instead->kind == SD_SEQUENCE && Text_EqualsIgnoreCase(instead->folder, unused->folder) &&
            Text_EqualsIgnoreCase(instead->name, unused->instead))
            return SlotFunction(&bytecode->program, instead->number, &function) &&
                SlotFunction(&bytecode->program, sequence->number, &by) &&
                BC_ReplaceFunction(&bytecode->program, function, by) > 0;
    }
    return false;
}

int MapProgram_CutsceneHour(const char* mapinfoPath, int cutscene, const SD_Reference* sequence) {
    char root[MAPPROGRAM_PATH_SIZE], number[16];
    const char* parts[4] = { NULL };
    if ((sequence == NULL && cutscene < 0) || !SplitPath(mapinfoPath, root, sizeof(root), parts, 4))
        return -1;
    snprintf(number, sizeof(number), "%d", cutscene);
    const GameDB_Cutscene* found = GameDB_FindCutscene(parts[1], parts[2], sequence != NULL ? sequence->name : number,
        sequence != NULL ? sequence->folder : "");
    return found != NULL ? found->hour : -1;
}

bool MapProgram_ContentFolder(const char* mapinfoPath, char* folder, size_t size) {
    const char* parts[4] = { NULL };
    return SplitPath(mapinfoPath, folder, size, parts, 4) && strlen(parts[2]) == 2;
}

// The name without its extension, in uppercase (e.g. "seqdata1.bin": "SEQDATA1")
static void BaseName(const char* name, char* base, size_t size) {
    size_t i = 0;
    for (; name[i] != '\0' && name[i] != '.' && i + 1 < size; i++)
        base[i] = (char)toupper((unsigned char)name[i]);
    base[i] = '\0';
}

static bool SameBase(const char* filename, const char* base) {
    char other[64];
    BaseName(filename, other, sizeof(other));
    return strcmp(other, base) == 0;
}

// The AUTH file of the base name in a PKS file
static uint8_t* LoadPacked(MapPackages* packages, const char* pks, const char* base, size_t* size) {
    const IPAC_FileList* list = PackageFiles(packages, pks);
    uint8_t* data = NULL;
    if (list != NULL) {
        for (uint32_t i = 0; i < list->count && data == NULL; i++) {
            const IPAC_File* file = &list->files[i];
            if (strcmp(file->type, "AUTH") == 0 && SameBase(file->filename, base) && (data = malloc(file->size)) != NULL) {
                memcpy(data, file->data, file->size);
                *size = file->size;
            }
        }
    }
    return data;
}

// The AUTH file of the base name in the extracted folder of a package
static uint8_t* LoadExtracted(const char* folder, const char* base, size_t* size) {
    if (!FS_DirectoryExists(folder))
        return NULL;
    FilePathList files = FS_ListFiles(folder);
    uint8_t* data = NULL;
    for (uint32_t i = 0; i < files.count && data == NULL; i++) {
        if (IsFileExtension(files.paths[i], ".auth") && SameBase(GetFileName(files.paths[i]), base))
            data = File_LoadToMemoryDecompressed(files.paths[i], size);
    }
    FS_FreeList(files);
    return data;
}

uint8_t* MapProgram_LoadSequence(const char* mapinfoPath, const SD_Reference* sequence, size_t* size) {
    MapPackages packages = { 0 };
    uint8_t* data = MapProgram_LoadSequenceFrom(&packages, mapinfoPath, sequence, size);
    MapProgram_FreePackages(&packages);
    return data;
}

uint8_t* MapProgram_LoadSequenceFrom(MapPackages* packages, const char* mapinfoPath, const SD_Reference* sequence, size_t* size) {
    char root[MAPPROGRAM_PATH_SIZE], path[MAPPROGRAM_PATH_SIZE], base[64], lower[SD_NAME_SIZE * 2];
    const char* parts[4] = { NULL };
    if (sequence->kind != SD_SEQUENCE || !SplitPath(mapinfoPath, root, sizeof(root), parts, 4))
        return NULL;
    BaseName(sequence->name, base, sizeof(base));
    if (strchr(sequence->folder, '/') != NULL) {
        // A file of a scene folder, from the folder that contains scene/
        const char* folder = sequence->folder;
        while (*folder == '/')
            folder++;
        snprintf(lower, sizeof(lower), "%s/%s", folder, sequence->name);
        Text_Lower(lower, lower, sizeof(lower));
        snprintf(path, sizeof(path), "%s/%s", root, lower);
        if (FS_FileExists(path))
            return File_LoadToMemoryDecompressed(path, size);
        // Or a package of another map (MapProgram_ReadSlotCutscenes, e.g. "scene/03/MEND/CHAIAUTH")
        snprintf(lower, sizeof(lower), "%s", folder);
        Text_Lower(lower, lower, sizeof(lower));
        snprintf(path, sizeof(path), "%s/%s", root, lower);
        uint8_t* data = LoadExtracted(path, base, size);
        if (data == NULL) {
            snprintf(path, sizeof(path), "%s/%s.pks", root, lower);
            data = LoadPacked(packages, path, base, size);
        }
        return data;
    }
    // A package of the folder of the map
    snprintf(lower, sizeof(lower), "%s", sequence->folder);
    Text_Lower(lower, lower, sizeof(lower));
    char mapFolder[MAPPROGRAM_PATH_SIZE];
    Path_Directory(mapinfoPath, mapFolder, sizeof(mapFolder));
    snprintf(path, sizeof(path), "%s/%s", mapFolder, lower);
    uint8_t* data = LoadExtracted(path, base, size);
    if (data == NULL) {
        snprintf(path, sizeof(path), "%s/%s.pks", mapFolder, lower);
        data = LoadPacked(packages, path, base, size);
    }
    return data;
}

bool MapProgram_ReadSlotCutscenes(const char* mapinfoPath, const SD_Data* program, SD_Data* data) {
    memset(data, 0, sizeof(*data));
    char root[MAPPROGRAM_PATH_SIZE];
    const char* parts[4] = { NULL };
    if (!SplitPath(mapinfoPath, root, sizeof(root), parts, 4))
        return true;
    size_t count = 0;
    const GameDB_SlotCutscene* slots = GameDB_SlotCutscenes(&count);
    for (size_t i = 0; i < count; i++) {
        const GameDB_SlotCutscene* slot = &slots[i];
        if (!Text_EqualsIgnoreCase(slot->map, parts[1]) || strcmp(slot->scene, parts[2]) != 0)
            continue;
        // At the first call that plays the slot, if the program doesn't load it itself
        const SD_Reference* play = NULL;
        bool loaded = false;
        for (uint32_t r = 0; r < program->count; r++) {
            const SD_Reference* reference = &program->references[r];
            if (reference->number != slot->slot)
                continue;
            if (reference->kind == SD_CUTSCENE && play == NULL)
                play = reference;
            loaded |= reference->kind == SD_SEQUENCE;
        }
        if (play == NULL || loaded)
            continue;
        SD_Reference* references = realloc(data->references, (data->count + 1) * sizeof(SD_Reference));
        if (references == NULL) {
            SD_FreeData(data);
            return false;
        }
        data->references = references;
        SD_Reference* reference = &references[data->count++];
        *reference = (SD_Reference) { .kind = SD_SEQUENCE, .game = SCNGAME_SEQUENCE, .function = play->function,
            .address = play->address, .number = slot->slot, .value = SD_UNKNOWN };
        snprintf(reference->name, sizeof(reference->name), "%s", slot->file);
        snprintf(reference->folder, sizeof(reference->folder), "scene/%s/%s/%s", slot->scene, slot->source, slot->package);
    }
    return true;
}

void MapProgram_SequenceMapinfo(const char* mapinfoPath, const SD_Reference* sequence, char* path, size_t size) {
    snprintf(path, size, "%s", mapinfoPath);
    char root[MAPPROGRAM_PATH_SIZE], scene[8], map[SD_NAME_SIZE], package[SD_NAME_SIZE], lower[SD_NAME_SIZE * 2];
    const char* parts[4] = { NULL };
    const char* folder = sequence->folder;
    while (*folder == '/')
        folder++;
    // scene/NN/<map>/<package>
    if (sequence->kind != SD_SEQUENCE || !SplitPath(mapinfoPath, root, sizeof(root), parts, 4) ||
        sscanf(folder, "%*[sScCeEnN]/%7[^/]/%31[^/]/%31[^/]", scene, map, package) != 3)
        return;
    snprintf(lower, sizeof(lower), "scene/%s/%s", scene, map);
    Text_Lower(lower, lower, sizeof(lower));
    char candidate[MAPPROGRAM_PATH_SIZE];
    snprintf(candidate, sizeof(candidate), "%s/%s/mapinfo.bin", root, lower);
    if (FS_FileExists(candidate))
        snprintf(path, size, "%s", candidate);
}

// The motion files that the game loads from misc whatever the folder given (the objects and the doors)
static bool IsMiscMotionBank(const char* name) {
    return Text_EqualsIgnoreCase(name, "M_MOBJ.BIN") || Text_EqualsIgnoreCase(name, "M_MDOR.BIN");
}

bool MapProgram_SequenceMotionBank(const char* mapinfoPath, const SD_Data* data, const SD_Reference* sequence, char* path,
    size_t size) {
    char root[MAPPROGRAM_PATH_SIZE], lower[SD_NAME_SIZE * 2 + 1];
    const char* parts[4] = { NULL };
    if (sequence->kind != SD_SEQUENCE || !SplitPath(mapinfoPath, root, sizeof(root), parts, 4))
        return false;
    uint32_t best = UINT32_MAX;
    for (uint32_t i = 0; i < data->count; i++) {
        const SD_Reference* bank = &data->references[i];
        if (bank->kind != SD_FILE || bank->game != SCNGAME_MOTION_BANK || bank->folder[0] == '\0' ||
            bank->function != sequence->function || IsMiscMotionBank(bank->name))
            continue;
        uint32_t distance = bank->address > sequence->address ? bank->address - sequence->address :
            sequence->address - bank->address;
        if (distance >= best)
            continue;
        snprintf(lower, sizeof(lower), "%s/%s", bank->folder, bank->name);
        Text_Lower(lower, lower, sizeof(lower));
        char candidate[MAPPROGRAM_PATH_SIZE];
        snprintf(candidate, sizeof(candidate), "%s/%s", root, lower);
        if (!FS_FileExists(candidate))
            continue;
        best = distance;
        snprintf(path, size, "%s", candidate);
    }
    return best != UINT32_MAX;
}
