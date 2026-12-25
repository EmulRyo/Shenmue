// The items of the tree of the view of the maps and their texts: the information, the cutscenes, the cutscenes that the
// program loads and the flags of the game that it uses
#include "views/mapinfo/mapinfoViewInternal.h"

static const char* g_shapeTypes[] = { "point", "segment", "polyline", "circle", "triangle", "rectangle", "polygon" };

static void AddItem(ItemKind kind, uint32_t index, const char* text, bool failed) {
    uint32_t item = g_map.itemCount++;
    g_map.items[item] = (Item) { kind, index };
    snprintf(g_map.labels[item], MAPSCENE_LABEL_SIZE, "%s", text);
    g_map.failedItems[item] = failed;
    g_map.visibleItems[item] = true;
}

uint32_t MAPINFOItems_ProgramCount(SD_Kind kind, int32_t number, const char* name) {
    return MapScene_ProgramCount(&g_map.scene, kind, number, name);
}

bool MAPINFOItems_SameReference(const SD_Reference* a, const SD_Reference* b) {
    return a->kind == b->kind && a->number == b->number && Text_EqualsIgnoreCase(a->name, b->name) &&
        Text_EqualsIgnoreCase(a->folder, b->folder);
}

// The references of a kind, each number, name and folder counted once
static uint32_t ProgramDistinct(SD_Kind kind) {
    uint32_t count = 0;
    const SD_Reference* references = g_map.scene.program.references;
    for (uint32_t i = 0; i < g_map.scene.program.count; i++) {
        bool first = references[i].kind == kind;
        for (uint32_t j = 0; j < i && first; j++)
            first = !MAPINFOItems_SameReference(&references[j], &references[i]);
        count += first;
    }
    return count;
}

// "no", or the number of calls of the program and their addresses (up to MAPINFOVIEW_PROGRAM_CALLS of them)
#define MAPINFOVIEW_PROGRAM_CALLS 6
const char* MAPINFOItems_ProgramCalls(SD_Kind kind, int32_t number, const char* name) {
    static char text[MAPSCENE_LABEL_SIZE];
    uint32_t count = MAPINFOItems_ProgramCount(kind, number, name), shown = 0;
    if (count == 0)
        return "no";
    int length = snprintf(text, sizeof(text), "%u call%s at", count, count == 1 ? "" : "s");
    for (uint32_t i = 0; i < g_map.scene.program.count && length < (int)sizeof(text); i++) {
        const SD_Reference* reference = &g_map.scene.program.references[i];
        if (!MapScene_ProgramMatches(reference, kind, number, name))
            continue;
        if (shown++ == MAPINFOVIEW_PROGRAM_CALLS) {
            snprintf(text + length, sizeof(text) - length, " ...");
            break;
        }
        length += snprintf(text + length, sizeof(text) - length, " 0x%X", reference->address);
    }
    return text;
}

// The distinct cutscenes that the program loads in the table of cutscenes, and whether their AUTH file is found.
// Returns false on memory error
bool MAPINFOItems_FindSequences(void) {
    // Then those of the slots that another map fills
    uint32_t total = g_map.scene.program.count + g_map.scene.slotCutscenes.count;
    g_map.scene.sequences = calloc(total + 1, sizeof(uint32_t));
    g_map.scene.sequenceFound = calloc(total + 1, sizeof(bool));
    if (g_map.scene.sequences == NULL || g_map.scene.sequenceFound == NULL)
        return false;
    for (uint32_t i = 0; i < total; i++) {
        const SD_Reference* reference = MAPINFOItems_Reference(i);
        bool found = reference->kind != SD_SEQUENCE;
        for (uint32_t j = 0; j < g_map.scene.sequenceCount && !found; j++)
            found = MAPINFOItems_SameReference(MAPINFOItems_Sequence(j), reference);
        if (found)
            continue;
        size_t size = 0;
        uint8_t* data = g_map.scene.session != NULL ? MapProgram_LoadSequenceFrom(&g_map.scene.session->packages,
            g_map.scene.filename, reference, &size) : MapProgram_LoadSequence(g_map.scene.filename, reference, &size);
        g_map.scene.sequenceFound[g_map.scene.sequenceCount] = data != NULL;
        free(data);
        g_map.scene.sequences[g_map.scene.sequenceCount++] = i;
    }
    return true;
}

// A reference of the program, or of the slots filled by another map after them (MapScene.sequences)
const SD_Reference* MAPINFOItems_Reference(uint32_t index) {
    uint32_t count = g_map.scene.program.count;
    return index < count ? &g_map.scene.program.references[index] : &g_map.scene.slotCutscenes.references[index - count];
}

const SD_Reference* MAPINFOItems_Sequence(uint32_t index) {
    return MAPINFOItems_Reference(g_map.scene.sequences[index]);
}

const GameDB_SlotCutscene* MAPINFOItems_SequenceSlot(uint32_t index) {
    if (g_map.scene.sequences[index] < g_map.scene.program.count)
        return NULL;
    const SD_Reference* sequence = MAPINFOItems_Sequence(index);
    size_t count = 0;
    const GameDB_SlotCutscene* slots = GameDB_SlotCutscenes(&count);
    for (size_t i = 0; i < count; i++) {
        if (slots[i].slot == sequence->number && Text_EqualsIgnoreCase(slots[i].file, sequence->name) &&
            strcmp(TextFormat("scene/%s/%s/%s", slots[i].scene, slots[i].source, slots[i].package), sequence->folder) == 0)
            return &slots[i];
    }
    return NULL;
}

// Its slot, its file and its package (or folder)
// The number of a camera ID ("2019": 2019), -1 if it isn't 4 digits
int32_t MAPINFOItems_CameraNumber(const char* id) {
    for (int i = 0; i < 4; i++) {
        if (id[i] < '0' || id[i] > '9')
            return -1;
    }
    return id[4] == '\0' ? atoi(id) : -1;
}

// The characters with which the program shows a camera, separated by commas (each one once), empty if none
const char* MAPINFOItems_CameraCharacters(int32_t number) {
    static char text[MAPSCENE_LABEL_SIZE];
    int length = 0;
    text[0] = '\0';
    for (uint32_t i = 0; i < g_map.scene.program.count && number >= 0; i++) {
        const SD_Reference* reference = &g_map.scene.program.references[i];
        const char* ids[2] = { reference->name, reference->folder };
        for (int c = 0; c < 2 && reference->kind == SD_CAMERA && reference->number == number; c++) {
            if (ids[c][0] != '\0' && strstr(text, ids[c]) == NULL && length < (int)sizeof(text))
                length += snprintf(text + length, sizeof(text) - length, "%s%s", length > 0 ? ", " : "", ids[c]);
        }
    }
    return text;
}

// Its ID, and whether the program shows it and with which characters
static const char* CameraText(uint32_t index) {
    const char* id = g_map.scene.file.cameras[index].id;
    int32_t number = MAPINFOItems_CameraNumber(id);
    if (number < 0 || MAPINFOItems_ProgramCount(SD_CAMERA, number, NULL) == 0)
        return id;
    const char* characters = MAPINFOItems_CameraCharacters(number);
    return characters[0] != '\0' ? TextFormat("%s  (shown, with %s)", id, characters) : TextFormat("%s  (shown)", id);
}

static const char* SequenceText(uint32_t index) {
    const SD_Reference* sequence = MAPINFOItems_Sequence(index);
    const GameDB_SlotCutscene* slot = MAPINFOItems_SequenceSlot(index);
    const char* found = g_map.scene.sequenceFound[index] ? "" : " (not found)";
    if (slot != NULL)
        return TextFormat("%3d  %s of %s, loaded by %s%s", sequence->number, sequence->name, slot->package, slot->source, found);
    return TextFormat("%3d  %s of %s%s", sequence->number, sequence->name, sequence->folder, found);
}

// The flags and the bytes of the game used by the program: SD_FLAG_READ and SD_FLAG_SET give a flag, SD_BYTE_READ and
// SD_BYTE_SET a byte (stored as SD_FLAGS + its number)
static bool IsFlagKind(uint8_t kind) {
    return kind == SD_FLAG_READ || kind == SD_FLAG_SET || kind == SD_BYTE_READ || kind == SD_BYTE_SET;
}

int32_t MAPINFOItems_FlagKey(const SD_Reference* reference) {
    return (reference->kind == SD_BYTE_READ || reference->kind == SD_BYTE_SET ? SD_FLAGS : 0) + reference->number;
}

static int CompareFlags(const void* a, const void* b) {
    return *(const int32_t*)a - *(const int32_t*)b;
}

// Returns false on memory error
bool MAPINFOItems_FindFlags(void) {
    g_map.scene.flags = calloc(g_map.scene.program.count + 1, sizeof(int32_t));
    if (g_map.scene.flags == NULL)
        return false;
    for (uint32_t i = 0; i < g_map.scene.program.count; i++) {
        const SD_Reference* reference = &g_map.scene.program.references[i];
        if (!IsFlagKind(reference->kind))
            continue;
        int32_t key = MAPINFOItems_FlagKey(reference);
        bool found = false;
        for (uint32_t f = 0; f < g_map.scene.flagCount && !found; f++)
            found = g_map.scene.flags[f] == key;
        if (!found)
            g_map.scene.flags[g_map.scene.flagCount++] = key;
    }
    qsort(g_map.scene.flags, g_map.scene.flagCount, sizeof(int32_t), CompareFlags);
    return true;
}

const char* MAPINFOItems_FlagName(uint32_t index) {
    int32_t key = g_map.scene.flags[index];
    return key >= SD_FLAGS ? TextFormat("Byte %d", key - SD_FLAGS) : TextFormat("Flag %d", key);
}

// The calls of the program that read or set the flag of an item, by kind
static uint32_t FlagCalls(uint32_t index, bool set) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < g_map.scene.program.count; i++) {
        const SD_Reference* reference = &g_map.scene.program.references[i];
        count += IsFlagKind(reference->kind) && MAPINFOItems_FlagKey(reference) == g_map.scene.flags[index] &&
            (reference->kind == SD_FLAG_SET || reference->kind == SD_BYTE_SET) == set;
    }
    return count;
}

static const char* FlagText(uint32_t index) {
    uint32_t reads = FlagCalls(index, false), sets = FlagCalls(index, true);
    return TextFormat("%s  (%s%s%s)", MAPINFOItems_FlagName(index), reads > 0 ? TextFormat("read %u", reads) : "",
        reads > 0 && sets > 0 ? ", " : "", sets > 0 ? TextFormat("set %u", sets) : "");
}

// Name of the subgroup of the characters of a package in the tree
const char* MAPINFOItems_PackageText(const MapPackage* package) {
    const char* loaded = MAPINFOItems_ProgramCount(SD_PACKAGE, -1, package->name) > 0 ? ", loaded by the program" : "";
    return package->variantOf >= 0 ? TextFormat("%s, variant of %s%s", package->name, g_map.scene.packages[package->variantOf].name,
        loaded) : TextFormat("%s%s", package->name, loaded);
}

// The center of the points of a shape (see DrawShape)
Vector3 MAPINFOItems_ShapeCenter(const MAPINFO_Shape* shape) {
    const float* v = shape->values;
    if (shape->type == MAPINFO_SHAPE_CIRCLE && shape->valueCount >= 3)
        return ShapePoint(v[1], ShapeHeight(shape, 0), v[2]);
    if (shape->type == MAPINFO_SHAPE_RECTANGLE && shape->valueCount >= 2)
        return ShapePoint(v[0], ShapeHeight(shape, 0), v[1]);
    Vector3 sum = Vector3Zero();
    uint32_t count = shape->valueCount / 2;
    for (uint32_t i = 0; i < count; i++)
        sum = Vector3Add(sum, ShapePoint(v[i * 2], ShapeHeight(shape, i), v[i * 2 + 1]));
    return count > 0 ? Vector3Scale(sum, 1.0f / count) : sum;
}

const char* MAPINFOItems_ShapeType(const MAPINFO_Shape* shape) {
    return shape->type < sizeof(g_shapeTypes) / sizeof(g_shapeTypes[0]) ? g_shapeTypes[shape->type] : "unknown";
}

static const char* ScnText(uint32_t version) {
    return version == 0x20000 ? "SH-4 code" : version == 0x100 ? "bytecode" : "unknown version";
}

static void AddInfoItems(void) {
    const MAPINFO_File* file = &g_map.scene.file;
    const GameDB_Map* map = GameDB_MapOfFile(g_map.scene.filename);
    if (map != NULL)
        AddItem(ITEM_INFO, 0, map->area[0] != '\0' ? TextFormat("Map: %s (%s)", map->name, map->area) : TextFormat("Map: %s", map->name), false);
    const MAPINFO_Chunk* scn = MAPINFO_FindChunk(file, "SCN3");
    if (scn != NULL)
        AddItem(ITEM_INFO, 0, TextFormat("SCN3: %s (0x%X), 0x%X bytes", ScnText(file->scnVersion), file->scnVersion, scn->size), false);
    for (uint32_t i = 0; i < file->fogSetCount; i++) {
        const MAPINFO_Fog* fog = &file->fogSets[i];
        const char* use = (g_map.scene.sky.air & SCNSKY_AIR_FOG) ? "" : g_map.scene.sky.fogSet == (int)i ? ", applied by the program" : "";
        AddItem(ITEM_INFO, 0, TextFormat("Fog %u: %g to %g, density %g, color #%06X%s", i, fog->nearDistance, fog->farDistance,
            fog->density, fog->color & 0xFFFFFF, use), false);
    }
    if (g_map.scene.sky.source == SCNSKY_WEATHER)
        AddItem(ITEM_INFO, 0, "Sky: chosen by the hour and the weather (SCROLL60 to SCROLL66)", false);
    else if (g_map.scene.sky.source != SCNSKY_NONE)
        AddItem(ITEM_INFO, 0, TextFormat("Sky: %s", MapSceneDate_SkyText(&g_map.scene)), false);
    uint32_t cutscenes = 0;
    for (uint32_t i = 0; i < file->cutsceneCount; i++)
        cutscenes += g_map.scene.cutscenes[i].valid;
    if (file->cutsceneCount > 0)
        AddItem(ITEM_INFO, 0, TextFormat("SCEX: %u cutscenes, %u empty", cutscenes, file->cutsceneCount - cutscenes), false);
    if (g_map.scene.program.count > 0) {
        AddItem(ITEM_INFO, 0, TextFormat("Program: loads %u packages and %u cutscenes, plays %u cutscenes",
            ProgramDistinct(SD_PACKAGE) + ProgramDistinct(SD_AFS_PACKAGE), ProgramDistinct(SD_SEQUENCE),
            ProgramDistinct(SD_CUTSCENE)), false);
        AddItem(ITEM_INFO, 0, TextFormat("Program: wakes %u characters, puts %u to sleep", ProgramDistinct(SD_WAKE),
            ProgramDistinct(SD_SLEEP)), false);
        AddItem(ITEM_INFO, 0, TextFormat("Program: reads %u flags of the game and sets %u", ProgramDistinct(SD_FLAG_READ),
            ProgramDistinct(SD_FLAG_SET)), false);
    }
    for (uint32_t i = 0; i < file->bankCount; i++) {
        if (strcmp(file->banks[i].name, "FREE") != 0)
            AddItem(ITEM_INFO, 0, TextFormat("Sound bank %u: %s", file->banks[i].slot, file->banks[i].name), false);
    }
    // The chunks of a single value, by the probable meaning of their IDs: number of MAP models (MAP01...), MAP Type,
    // DIRecTion, SCRoLl
    const char* values[][2] = {
        { "MAPR", "Map models" }, { "MAPT", "Map type" }, { "DIRT", "Direction" }, { "SCRL", "Scroll" },
    };
    for (int i = 0; i < 4; i++) {
        uint32_t value;
        if (MAPINFO_ChunkValue(file, values[i][0], &value))
            AddItem(ITEM_INFO, 0, TextFormat("%s (%s): %d", values[i][1], values[i][0], (int32_t)value), false);
    }
    const char* floats[] = { "SCOF", "BLKS" };
    for (int i = 0; i < 2; i++) {
        uint32_t value;
        float f;
        if (MAPINFO_ChunkValue(file, floats[i], &value)) {
            memcpy(&f, &value, sizeof(f));
            AddItem(ITEM_INFO, 0, TextFormat("%s: %g", floats[i], f), false);
        }
    }
}

// What the cutscenes of the SCEX chunk contain. Returns false on memory error
bool MAPINFOItems_ReadCutscenes(void) {
    const MAPINFO_File* file = &g_map.scene.file;
    g_map.scene.cutscenes = calloc(file->cutsceneCount + 1, sizeof(MapCutscene));
    if (g_map.scene.cutscenes == NULL)
        return false;
    for (uint32_t i = 0; i < file->cutsceneCount; i++) {
        MapCutscene* cutscene = &g_map.scene.cutscenes[i];
        AUTH_Sequence sequence;
        // The empty chunks are only a header
        if (file->cutscenes[i].size <= 8 || !AUTH_LoadFromMemory(file->data + file->cutscenes[i].offset, file->cutscenes[i].size,
            TextFormat("%s #%u", g_map.scene.filename, i), &sequence))
            continue;
        cutscene->valid = true;
        cutscene->duration = sequence.duration;
        cutscene->characterCount = sequence.characterCount;
        cutscene->commandCount = sequence.commandCount;
        for (uint32_t c = 0; c < sequence.commandCount; c++) {
            uint8_t opcode = sequence.commands[c].opcode;
            cutscene->motions += opcode == AUTH_COMMAND_MOTION;
            cutscene->voices += opcode == AUTH_COMMAND_VOICE;
            cutscene->sounds += opcode == AUTH_COMMAND_SOUND;
        }
        int length = 0;
        for (uint32_t c = 0; c < sequence.characterCount && length < (int)sizeof(cutscene->ids); c++)
            length += snprintf(cutscene->ids + length, sizeof(cutscene->ids) - length, "%s%s", c > 0 ? " " : "", sequence.characters[c].id);
        AUTH_Free(&sequence);
    }
    return true;
}

// The names of the characters of a cutscene (their ID for those without a name), separated by commas, up to max of
// them (followed by "..." if it has more)
const char* MAPINFOItems_CutsceneNames(const MapCutscene* cutscene, int max) {
    static char names[MAPSCENE_LABEL_SIZE * 2];
    names[0] = '\0';
    int length = 0, count = 0;
    for (const char* id = cutscene->ids; *id != '\0' && length < (int)sizeof(names);) {
        const char* end = strchr(id, ' ');
        size_t size = end != NULL ? (size_t)(end - id) : strlen(id);
        if (count == max) {
            snprintf(names + length, sizeof(names) - length, ", ...");
            break;
        }
        char text[16];
        snprintf(text, sizeof(text), "%.*s", (int)size, id);
        length += snprintf(names + length, sizeof(names) - length, "%s%s", count > 0 ? ", " : "", GameDB_CharacterDisplay(text));
        count++;
        id += size;
        while (*id == ' ')
            id++;
    }
    return names;
}

// Its number and up to MAPSCENE_CUTSCENE_IDS of its characters
static const char* CutsceneText(uint32_t index) {
    const MapCutscene* cutscene = &g_map.scene.cutscenes[index];
    if (!cutscene->valid)
        return TextFormat("%3u  empty", index);
    return TextFormat("%3u  %s%s", index, MAPINFOItems_CutsceneNames(cutscene, MAPSCENE_CUTSCENE_IDS),
        MAPINFOItems_ProgramCount(SD_CUTSCENE, (int32_t)index, NULL) > 0 ? "  (played)" : "");
}

// The items of each kind, in ItemKind order
bool MAPINFOItems_Create(void) {
    const MAPINFO_File* file = &g_map.scene.file;
    uint32_t count = 16 + file->bankCount + g_map.scene.mapModelCount + file->doorCount + file->cameraCount + file->lightCount +
        file->shapeCount + g_map.scene.characterCount + file->cutsceneCount + g_map.scene.sequenceCount + g_map.scene.flagCount;
    g_map.items = malloc(count * sizeof(Item));
    g_map.labels = malloc(count * sizeof(*g_map.labels));
    g_map.failedItems = malloc(count * sizeof(bool));
    bool* visibleItems = malloc(count * sizeof(bool));
    g_map.dateHiddenItems = calloc(count, sizeof(bool));
    if (g_map.items == NULL || g_map.labels == NULL || g_map.failedItems == NULL || visibleItems == NULL || g_map.dateHiddenItems == NULL) {
        free(visibleItems);
        return false;
    }
    // Set at the end: all the items are visible before
    g_map.visibleItems = visibleItems;

    g_map.firstItems[ITEM_INFO] = g_map.itemCount;
    AddInfoItems();
    g_map.firstItems[ITEM_MAP_MODEL] = g_map.itemCount;
    for (uint32_t i = 0; i < g_map.scene.mapModelCount; i++) {
        bool unloaded = g_map.scene.mapModelUnloaded != NULL && g_map.scene.mapModelUnloaded[i];
        AddItem(ITEM_MAP_MODEL, i, TextFormat("%s%s", g_map.scene.mapModelNames[i], unloaded ? "  (not loaded by the game)" : ""), false);
        // Hidden, as in the game, until its eye is clicked
        g_map.visibleItems[g_map.itemCount - 1] = !unloaded;
    }
    g_map.firstItems[ITEM_DOOR] = g_map.itemCount;
    for (uint32_t i = 0; i < file->doorCount; i++) {
        const MAPINFO_Door* door = &file->doors[i];
        const char* error = g_map.scene.doorErrors != NULL ? g_map.scene.doorErrors[i] : NULL;
        AddItem(ITEM_DOOR, i, door->model, error != NULL);
    }
    g_map.firstItems[ITEM_CAMERA] = g_map.itemCount;
    for (uint32_t i = 0; i < file->cameraCount; i++) {
        AddItem(ITEM_CAMERA, i, CameraText(i), false);
    }
    g_map.firstItems[ITEM_LIGHT] = g_map.itemCount;
    for (uint32_t i = 0; i < file->lightCount; i++) {
        AddItem(ITEM_LIGHT, i, TextFormat("%u.%u", file->lights[i].group, file->lights[i].id), false);
    }
    g_map.firstItems[ITEM_SHAPE] = g_map.itemCount;
    for (uint32_t i = 0; i < file->shapeCount; i++)
        AddItem(ITEM_SHAPE, i, TextFormat("%u  %s", i, MAPINFOItems_ShapeType(&file->shapes[i])), false);
    g_map.firstItems[ITEM_CHARACTER] = g_map.itemCount;
    for (uint32_t i = 0; i < g_map.scene.characterCount; i++)
        AddItem(ITEM_CHARACTER, i, GameDB_CharacterLabel(g_map.scene.characters[i].info.id), g_map.scene.characters[i].error != NULL);
    g_map.firstItems[ITEM_CUTSCENE] = g_map.itemCount;
    for (uint32_t i = 0; i < file->cutsceneCount; i++)
        AddItem(ITEM_CUTSCENE, i, CutsceneText(i), false);
    g_map.firstItems[ITEM_SEQUENCE] = g_map.itemCount;
    for (uint32_t i = 0; i < g_map.scene.sequenceCount; i++)
        AddItem(ITEM_SEQUENCE, i, SequenceText(i), false);
    g_map.firstItems[ITEM_FLAG] = g_map.itemCount;
    for (uint32_t i = 0; i < g_map.scene.flagCount; i++)
        AddItem(ITEM_FLAG, i, FlagText(i), false);
    return true;
}
