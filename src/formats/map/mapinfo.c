#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "core/bytes.h"
#include "core/file.h"
#include "core/log.h"
#include "core/text.h"
#include "formats/map/mapinfo.h"

// Every chunk starts with its ID and its size, header included. Some chunks contain inner chunks or blocks with the same
// header (LGHT, FOG, SCEX) or with a 4-digit ID and a size (ECAM, COLS). The curves and the shapes are read in place
#define MAPINFO_HEADER_SIZE     8
#define MAPINFO_END_OF_SHAPE    0xFFFFFFFF
#define MAPINFO_LIGHT_SIZE      32
#define MAPINFO_SCN_CODE_START  0x30
#define MAPINFO_DOOR_MAX_TYPE   64  // Of the model list of the door table, the types seen are 0 to 37
#define MAPINFO_DOOR_MODEL_SIZE 16  // Entry of the model list of the door table
#define MAPINFO_DOOR_SIZE       36  // Placement of the door table

static const char* g_groupNames[MAPINFO_GROUP_COUNT] = { "COLI", "HGHT", "EVNT", "UNDU", "SOND", "PROP" };
// Size of the prefix of the records of each group
static const uint32_t g_prefixSizes[MAPINFO_GROUP_COUNT] = { 4, 4, 4, 16, 4, 20 };

const char* MAPINFO_GroupName(MAPINFO_Group group) {
    return group < MAPINFO_GROUP_COUNT ? g_groupNames[group] : "?";
}

static void CopyID(char id[MAPINFO_ID_SIZE], const uint8_t* p) {
    memcpy(id, p, 4);
    id[4] = '\0';
}

static bool IsDigits(const uint8_t* p) {
    for (int i = 0; i < 4; i++) {
        if (p[i] < '0' || p[i] > '9')
            return false;
    }
    return true;
}

// Reads the curves of a camera from pos to end (6 to 8 curves, see MAPINFO_Camera). Returns false if they don't fit
static bool ReadCameraCurves(const MAPINFO_File* file, uint32_t pos, uint32_t end, MAPINFO_Camera* camera) {
    static const int present[AUTH_CAMERA_CURVES] = { 1, 1, 1, 1, 1, 1, 0x20, 0x40 }; // Flag of the optional curves
    memset(camera->curves, 0, sizeof(camera->curves));
    for (int c = 0; c < AUTH_CAMERA_CURVES; c++) {
        if (present[c] != 1 && !(camera->flags & present[c]))
            continue;
        if (pos + 4 > end || pos % 4 != 0)
            return false;
        uint32_t keys = Bytes_ReadU32(file->data + pos);
        if (keys > (end - pos - 4) / 12)
            return false;
        const float* floats = (const float*)(file->data + pos + 4);
        camera->curves[c] = (AUTH_Curve) { keys, floats, floats + keys, floats + 2 * keys };
        pos += 4 + keys * 12;
    }
    return pos == end;
}

// Reads the cameras of an ECAM chunk, or only checks and counts them if file->cameras is NULL
static bool ReadCameras(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    uint32_t end = chunk->offset + chunk->size;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos < end;) {
        if (pos + 12 > end)
            return false;
        uint32_t size = Bytes_ReadU32(file->data + pos + 4);
        if (size < 12 || size > end - pos)
            return false;
        MAPINFO_Camera camera;
        CopyID(camera.id, file->data + pos);
        camera.flags = Bytes_ReadU32(file->data + pos + 8);
        if (!ReadCameraCurves(file, pos + 12, pos + size, &camera))
            return false;
        if (file->cameras != NULL)
            file->cameras[file->cameraCount] = camera;
        file->cameraCount++;
        pos += size;
    }
    return true;
}

// Reads the lights of the inner LGHT chunks, or only counts them if file->lights is NULL. The space after the lights of
// an inner chunk, and after the inner chunks, is unused
static bool ReadLights(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    uint32_t end = chunk->offset + chunk->size;
    uint32_t group = 0;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos + 0x18 <= end && memcmp(file->data + pos, "LGHT", 4) == 0; group++) {
        uint32_t size = Bytes_ReadU32(file->data + pos + 4);
        uint32_t count = Bytes_ReadU16(file->data + pos + 0x0C);
        if (size < 0x18 || size > end - pos || count > (size - 0x18) / MAPINFO_LIGHT_SIZE)
            return false;
        if (file->lights != NULL && file->lightGroupCount < MAPINFO_LIGHT_GROUPS) {
            MAPINFO_LightGroup* lights = &file->lightGroups[file->lightGroupCount++];
            lights->unknown = Bytes_ReadF32(file->data + pos + 0x08);
            lights->mode = Bytes_ReadU16(file->data + pos + 0x0E);
            for (int c = 0; c < 4; c++)
                lights->ambient[c] = Bytes_ReadF16(file->data + pos + 0x10 + c * 2);
        }
        for (uint32_t i = 0; i < count && file->lights != NULL; i++) {
            const uint8_t* p = file->data + pos + 0x18 + i * MAPINFO_LIGHT_SIZE;
            MAPINFO_Light* light = &file->lights[file->lightCount + i];
            light->group = group;
            light->id = Bytes_ReadU16(p);
            light->on = Bytes_ReadU16(p + 2);
            light->flags = Bytes_ReadU16(p + 4);
            for (int c = 0; c < 3; c++) {
                light->color[c] = Bytes_ReadF16(p + 0x06 + c * 2);
                light->position[c] = Bytes_ReadF16(p + 0x12 + c * 2);
                light->direction[c] = Bytes_ReadF16(p + 0x18 + c * 2);
            }
            light->intensity = Bytes_ReadF16(p + 0x0C);
            light->range = Bytes_ReadF16(p + 0x0E);
            light->full = Bytes_ReadF16(p + 0x10);
            light->angle = Bytes_ReadU16(p + 0x1E) * 360.0f / 65536.0f;
        }
        file->lightCount += count;
        pos += size;
    }
    return true;
}

// Size of the coordinates of a shape at pos, and their count. Returns false if the type is unknown or it doesn't fit
static bool ShapeValues(const uint8_t* data, uint32_t pos, uint32_t end, uint32_t type, uint32_t* offset, uint32_t* count) {
    *offset = 4;
    switch (type) {
    case MAPINFO_SHAPE_POINT:     *count = 2; break;
    case MAPINFO_SHAPE_SEGMENT:   *count = 4; break;
    case MAPINFO_SHAPE_CIRCLE:    *count = 3; break;
    case MAPINFO_SHAPE_TRIANGLE:  *count = 6; break;
    case MAPINFO_SHAPE_RECTANGLE: *count = 6; break;
    case MAPINFO_SHAPE_POLYLINE:
    case MAPINFO_SHAPE_POLYGON:
        if (pos + 8 > end)
            return false;
        *offset = 8;
        *count = Bytes_ReadU32(data + pos + 4);
        if (*count > (end - pos) / 8)
            return false;
        *count *= 2;
        break;
    default:
        return false;
    }
    return pos + *offset + *count * 4 + 4 <= end && Bytes_ReadU32(data + pos + *offset + *count * 4) == MAPINFO_END_OF_SHAPE;
}

// Reads the records of a group, or only counts them if file->shapes is NULL
static bool ReadGroup(MAPINFO_File* file, MAPINFO_Group group, uint32_t block, uint32_t pos, uint32_t end) {
    while (pos < end) {
        uint32_t prefix = g_prefixSizes[group];
        if (pos + prefix + 4 > end)
            return false;
        const uint8_t* p = file->data + pos;
        uint32_t type = Bytes_ReadU32(p + prefix);
        uint32_t offset, count;
        if (!ShapeValues(file->data, pos + prefix, end, type, &offset, &count))
            return false;
        if (file->shapes != NULL) {
            MAPINFO_Shape* shape = &file->shapes[file->shapeCount];
            memset(shape, 0, sizeof(*shape));
            shape->group = (uint8_t)group;
            shape->type = (uint8_t)type;
            shape->block = block;
            shape->valueCount = count;
            shape->values = (const float*)(p + prefix + offset);
            if (group == MAPINFO_GROUP_PROP) {
                CopyID(shape->property, p);
                shape->value = Bytes_ReadU32(p + 4);
            }
            else if (group == MAPINFO_GROUP_HGHT)
                shape->height = Bytes_ReadF32(p);
            else if (group == MAPINFO_GROUP_UNDU) {
                for (int i = 0; i < 4; i++)
                    shape->heights[i] = Bytes_ReadF32(p + i * 4);
            }
            else
                shape->value = Bytes_ReadU32(p);
        }
        file->shapeCount++;
        pos += prefix + offset + count * 4 + 4;
    }
    return true;
}

// Reads the shapes of the blocks of a COLS chunk, or only counts them if file->shapes is NULL. Each block has the 6
// groups, whose size doesn't include their header, followed by the grids of the groups (not read)
static bool ReadCollisions(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    uint32_t end = chunk->offset + chunk->size;
    uint32_t block = 0;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos + 8 <= end && IsDigits(file->data + pos); block++) {
        uint32_t size = Bytes_ReadU32(file->data + pos + 4);
        if (size < 8 || size > end - pos)
            return false;
        uint32_t groupPos = pos + 8;
        for (int g = 0; g < MAPINFO_GROUP_COUNT; g++) {
            if (groupPos + 8 > pos + size || memcmp(file->data + groupPos, g_groupNames[g], 4) != 0)
                return false;
            uint32_t groupSize = Bytes_ReadU32(file->data + groupPos + 4);
            if (groupSize > pos + size - groupPos - 8)
                return false;
            if (!ReadGroup(file, (MAPINFO_Group)g, block, groupPos + 8, groupPos + 8 + groupSize))
                return false;
            groupPos += 8 + groupSize;
        }
        pos += size;
    }
    return true;
}

// Commands of the SNDD chunk: 1 loads a bank in a slot (24 bytes), 2 and 3 are unknown (16 bytes), 0 ends the list.
// The conditions of other commands (MAPINFO_SlotBanks) stop the list. Only counts the banks if file->banks is NULL
static void ReadSoundBanks(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    uint32_t end = chunk->offset + chunk->size;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos + 4 <= end;) {
        uint32_t command = Bytes_ReadU32(file->data + pos);
        if (command == 1 && pos + 24 <= end) {
            if (file->banks != NULL) {
                MAPINFO_SoundBank* bank = &file->banks[file->bankCount];
                bank->slot = Bytes_ReadU32(file->data + pos + 4);
                memcpy(bank->name, file->data + pos + 8, 16);
                bank->name[16] = '\0';
            }
            file->bankCount++;
            pos += 24;
        }
        else if ((command == 2 || command == 3) && pos + 16 <= end)
            pos += 16;
        else
            break;
    }
}

static void ReadFog(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    uint32_t end = chunk->offset + chunk->size;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos + 8 <= end;) {
        uint32_t size = Bytes_ReadU32(file->data + pos + 4);
        if (size < 8 || size > end - pos)
            return;
        if (memcmp(file->data + pos, "FOG ", 4) == 0 && size >= 0x18 && file->fogSetCount < MAPINFO_FOG_SETS) {
            const uint8_t* p = file->data + pos + 8;
            file->fogSets[file->fogSetCount++] = (MAPINFO_Fog) { true, Bytes_ReadF32(p), Bytes_ReadF32(p + 4), Bytes_ReadF32(p + 8),
                Bytes_ReadU32(p + 12), Bytes_ReadU32(p + 16) != 0 };
            file->fog = file->fogSets[0];
        }
        // The BACK chunk after the FOG chunk of a set
        else if (memcmp(file->data + pos, "BACK", 4) == 0 && size >= 0x28 && file->fogSetCount > 0) {
            const uint8_t* p = file->data + pos + 8;
            MAPINFO_Fog* fog = &file->fogSets[file->fogSetCount - 1];
            fog->hasBack = true;
            for (int c = 0; c < 4; c++)
                fog->back[c] = Bytes_ReadU32(p + c * 4);
            fog->clear = Bytes_ReadU32(p + 0x10);
            fog->clearFlag = Bytes_ReadU32(p + 0x18);
            file->fog = file->fogSets[0];
        }
        pos += size;
    }
}

// The TRCK chunks of the SCEX chunk (the other chunks, MLWD, are skipped). With cutscenes NULL, only counts them
static uint32_t ReadCutscenes(const MAPINFO_File* file, const MAPINFO_Chunk* chunk, MAPINFO_Cutscene* cutscenes) {
    uint32_t end = chunk->offset + chunk->size;
    uint32_t count = 0;
    for (uint32_t pos = chunk->offset + MAPINFO_HEADER_SIZE; pos + 8 <= end;) {
        uint32_t size = Bytes_ReadU32(file->data + pos + 4);
        if (size < 8 || size > end - pos)
            break;
        if (memcmp(file->data + pos, "TRCK", 4) == 0) {
            if (cutscenes != NULL)
                cutscenes[count] = (MAPINFO_Cutscene) { pos, size };
            count++;
        }
        pos += size;
    }
    return count;
}

// Offset of a null terminated name of 1 to 15 letters, digits and underscores inside the chunk
static bool IsName(const uint8_t* chunk, uint32_t size, uint32_t offset) {
    if (offset < MAPINFO_HEADER_SIZE || offset >= size)
        return false;
    uint32_t length = 0;
    for (; offset + length < size && length < 16; length++) {
        uint8_t c = chunk[offset + length];
        if (c == '\0')
            return length > 0;
        if (!isalnum(c) && c != '_')
            return false;
    }
    return false;
}

// Placement of the door table: type, index of the model, scale, position and angle (1/65536 of a turn)
static bool IsDoorPlacement(const uint8_t* scn, uint32_t size, uint32_t pos, uint32_t models) {
    if (pos + MAPINFO_DOOR_SIZE > size || Bytes_ReadU32(scn + pos + 4) >= models)
        return false;
    for (int i = 0; i < 3; i++) {
        float scale = Bytes_ReadF32(scn + pos + 8 + i * 4), position = Bytes_ReadF32(scn + pos + 20 + i * 4);
        if (!(scale > 0.0f && scale < 10.0f) || !(fabsf(position) < 10000.0f))
            return false;
    }
    return true;
}

// Entry of the model list of the door table: offset of the name (relative to the chunk), type and 2 unknown words
static bool IsDoorModel(const uint8_t* scn, uint32_t size, uint32_t pos) {
    return pos + MAPINFO_DOOR_MODEL_SIZE <= size && IsName(scn, size, Bytes_ReadU32(scn + pos)) &&
        Bytes_ReadU32(scn + pos + 4) < MAPINFO_DOOR_MAX_TYPE;
}

static int32_t ReadI32(const uint8_t* scn, uint32_t pos) {
    return (int32_t)Bytes_ReadU32(scn + pos);
}

// The first word of a record: the start of its placements in the list, usually after a -1 (in scene/0x/dmaj the second
// record starts at the second placement of the first one)
static bool IsRecordStart(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t record) {
    int32_t first = ReadI32(scn, record);
    return first >= 0 && (uint32_t)first < table->listCount && ReadI32(scn, table->listOffset + (uint32_t)first * 4) >= 0;
}

// The door records before the table: the records end with a word -1 (alone, or the first word of a whole record),
// followed by the list of placements, which ends at the names of the models of the table. Walks back from the names: the
// list holds indices of placements and -1; the records before it start at the placements of their door, the first one at
// 0, in order
static void FindDoorRecords(const uint8_t* scn, uint32_t size, MAPINFO_DoorTable* table) {
    static const uint32_t ends[2] = { 4, MAPINFO_DOOR_RECORD_SIZE }; // Size of the end of the records
    uint32_t names = size;
    for (uint32_t m = 0; m < table->modelCount; m++) {
        uint32_t name = Bytes_ReadU32(scn + table->offset + m * MAPINFO_DOOR_MODEL_SIZE);
        if (name < names)
            names = name;
    }
    if (names % 4 != 0 || names >= table->offset || names < MAPINFO_SCN_CODE_START + 2 * MAPINFO_DOOR_RECORD_SIZE ||
        ReadI32(scn, names - 4) != -1)
        return;
    for (uint32_t start = names - 4; start >= MAPINFO_SCN_CODE_START + 2 * MAPINFO_DOOR_RECORD_SIZE; start -= 4) {
        int32_t value = ReadI32(scn, start);
        if (value < -1 || value >= (int32_t)table->placementCount)
            break;
        for (int e = 0; e < 2; e++) {
            if (ReadI32(scn, start - ends[e]) != -1)
                continue;
            MAPINFO_DoorTable candidate = *table;
            candidate.listOffset = start;
            candidate.listCount = (names - start) / 4;
            uint32_t first = start - ends[e], count = 0;
            int32_t next = INT32_MAX; // First word of the record after
            while (first >= MAPINFO_SCN_CODE_START + MAPINFO_DOOR_RECORD_SIZE &&
                IsRecordStart(scn, &candidate, first - MAPINFO_DOOR_RECORD_SIZE) &&
                ReadI32(scn, first - MAPINFO_DOOR_RECORD_SIZE) < next) {
                first -= MAPINFO_DOOR_RECORD_SIZE;
                next = ReadI32(scn, first);
                count++;
            }
            if (count > table->recordCount && next == 0) {
                *table = candidate;
                table->recordsOffset = first;
                table->recordCount = count;
            }
        }
    }
}

bool MAPINFO_FindDoorTable(const uint8_t* scn, uint32_t size, MAPINFO_DoorTable* table) {
    memset(table, 0, sizeof(*table));
    for (uint32_t offset = MAPINFO_SCN_CODE_START; offset + MAPINFO_DOOR_MODEL_SIZE <= size; offset += 4) {
        uint32_t models = 0;
        while (IsDoorModel(scn, size, offset + models * MAPINFO_DOOR_MODEL_SIZE))
            models++;
        uint32_t pos = offset + models * MAPINFO_DOOR_MODEL_SIZE;
        if (models == 0 || !IsDoorPlacement(scn, size, pos, models))
            continue;
        table->offset = offset;
        table->modelCount = models;
        for (; IsDoorPlacement(scn, size, pos, models); pos += MAPINFO_DOOR_SIZE)
            table->placementCount++;
        FindDoorRecords(scn, size, table);
        return true;
    }
    return false;
}

int32_t MAPINFO_DoorRecord(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t placement) {
    // The record that starts at the placement, else the first one that has it
    for (uint32_t r = 0; r < table->recordCount; r++) {
        uint32_t first = (uint32_t)ReadI32(scn, table->recordsOffset + r * MAPINFO_DOOR_RECORD_SIZE);
        if ((uint32_t)ReadI32(scn, table->listOffset + first * 4) == placement)
            return (int32_t)r;
    }
    for (uint32_t r = 0; r < table->recordCount; r++) {
        for (uint32_t i = (uint32_t)ReadI32(scn, table->recordsOffset + r * MAPINFO_DOOR_RECORD_SIZE);
            i < table->listCount && ReadI32(scn, table->listOffset + i * 4) >= 0; i++) {
            if ((uint32_t)ReadI32(scn, table->listOffset + i * 4) == placement)
                return (int32_t)r;
        }
    }
    return -1;
}

// A placement of the table, without its record
static void ReadDoor(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t placement, MAPINFO_Door* door) {
    uint32_t pos = table->offset + table->modelCount * MAPINFO_DOOR_MODEL_SIZE + placement * MAPINFO_DOOR_SIZE;
    door->model = (const char*)scn + Bytes_ReadU32(scn + table->offset + Bytes_ReadU32(scn + pos + 4) * MAPINFO_DOOR_MODEL_SIZE);
    door->type = Bytes_ReadU32(scn + pos);
    for (int i = 0; i < 3; i++) {
        door->scale[i] = Bytes_ReadF32(scn + pos + 8 + i * 4);
        door->position[i] = Bytes_ReadF32(scn + pos + 20 + i * 4);
    }
    door->angle = (int32_t)Bytes_ReadU32(scn + pos + 32) * 360.0f / 65536.0f;
    door->record = -1;
}

bool MAPINFO_FindRecordDoor(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t record, MAPINFO_Door* door) {
    for (uint32_t p = 0; record < table->recordCount && p < table->placementCount; p++) {
        ReadDoor(scn, table, p, door);
        if (door->type == MAPINFO_DOOR_DOOR && MAPINFO_DoorRecord(scn, table, p) == (int32_t)record) {
            door->record = (int32_t)record;
            return true;
        }
    }
    return false;
}

// The doors of the door table of the data of the scene program. Reads them, or only counts them if the array is NULL
static void ReadDoors(MAPINFO_File* file, const MAPINFO_Chunk* chunk) {
    const uint8_t* scn = file->data + chunk->offset;
    MAPINFO_DoorTable table;
    if (!MAPINFO_FindDoorTable(scn, chunk->size, &table))
        return;
    for (uint32_t p = 0; p < table.placementCount; p++) {
        if (file->doors != NULL) {
            MAPINFO_Door* door = &file->doors[file->doorCount];
            ReadDoor(scn, &table, p, door);
            door->record = door->type == MAPINFO_DOOR_DOOR ? MAPINFO_DoorRecord(scn, &table, p) : -1;
        }
        file->doorCount++;
    }
}

// Reads the chunks that have arrays, or only counts their items if the arrays are NULL
static void ReadArrays(MAPINFO_File* file, const char* filepath) {
    file->cameraCount = file->lightCount = file->shapeCount = file->bankCount = file->doorCount = file->lightGroupCount = 0;
    for (uint32_t i = 0; i < file->chunkCount; i++) {
        const MAPINFO_Chunk* chunk = &file->chunks[i];
        uint32_t cameras = file->cameraCount, lights = file->lightCount, shapes = file->shapeCount;
        bool valid = true;
        if (strcmp(chunk->id, "ECAM") == 0)
            valid = ReadCameras(file, chunk);
        else if (strcmp(chunk->id, "LGHT") == 0)
            valid = ReadLights(file, chunk);
        else if (strcmp(chunk->id, "COLS") == 0)
            valid = ReadCollisions(file, chunk);
        else if (strcmp(chunk->id, "SNDD") == 0)
            ReadSoundBanks(file, chunk);
        else if (strcmp(chunk->id, "SCN3") == 0)
            ReadDoors(file, chunk);
        if (!valid) {
            // Skips the whole chunk
            file->cameraCount = cameras;
            file->lightCount = lights;
            file->shapeCount = shapes;
            if (file->cameras == NULL)
                Log_Error("[MAPINFO_Load]: Invalid %s chunk at 0x%X in %s\n", chunk->id, chunk->offset, filepath);
        }
    }
}

void MAPINFO_Free(MAPINFO_File* file) {
    free(file->chunks);
    free(file->cameras);
    free(file->lights);
    free(file->shapes);
    free(file->banks);
    free(file->doors);
    free(file->cutscenes);
    free(file->data);
    memset(file, 0, sizeof(*file));
}

bool MAPINFO_Load(const char* filepath, MAPINFO_File* file) {
    memset(file, 0, sizeof(*file));
    file->data = File_LoadToMemoryDecompressed(filepath, &file->size);
    if (file->data == NULL)
        return false;

    // Chunks up to END, which has to be the last one
    bool valid = false;
    for (int pass = 0; pass < 2 && file->size <= UINT32_MAX; pass++) {
        uint32_t count = 0;
        for (uint32_t pos = 0; pos + MAPINFO_HEADER_SIZE <= file->size;) {
            uint32_t size = Bytes_ReadU32(file->data + pos + 4);
            if (size < MAPINFO_HEADER_SIZE || size > file->size - pos)
                break;
            if (file->chunks != NULL) {
                MAPINFO_Chunk* chunk = &file->chunks[count];
                CopyID(chunk->id, file->data + pos);
                chunk->offset = pos;
                chunk->size = size;
            }
            count++;
            pos += size;
            if (memcmp(file->data + pos - size, "END\0", 4) == 0) {
                valid = pos == file->size;
                break;
            }
        }
        if (!valid)
            break;
        file->chunkCount = count;
        if (pass == 0 && (file->chunks = malloc((count + 1) * sizeof(MAPINFO_Chunk))) == NULL)
            valid = false;
    }
    if (!valid) {
        Log_Error("[MAPINFO_Load]: Invalid mapinfo file %s\n", filepath);
        MAPINFO_Free(file);
        return false;
    }

    ReadArrays(file, filepath);
    file->cameras = calloc(file->cameraCount + 1, sizeof(MAPINFO_Camera));
    file->lights = calloc(file->lightCount + 1, sizeof(MAPINFO_Light));
    file->shapes = calloc(file->shapeCount + 1, sizeof(MAPINFO_Shape));
    file->banks = calloc(file->bankCount + 1, sizeof(MAPINFO_SoundBank));
    file->doors = calloc(file->doorCount + 1, sizeof(MAPINFO_Door));
    if (file->cameras == NULL || file->lights == NULL || file->shapes == NULL || file->banks == NULL || file->doors == NULL) {
        Log_Error("[MAPINFO_Load]: Memory error\n");
        MAPINFO_Free(file);
        return false;
    }
    ReadArrays(file, filepath);
    AUTH_Jumps jumps = AUTH_JumpsOfPath(filepath);
    for (uint32_t i = 0; i < file->cameraCount; i++)
        AUTH_SetCameraCurves(file->cameras[i].curves, jumps);

    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "FOG ");
    if (chunk != NULL)
        ReadFog(file, chunk);
    chunk = MAPINFO_FindChunk(file, "SCN3");
    if (chunk != NULL && chunk->size >= 12)
        file->scnVersion = Bytes_ReadU32(file->data + chunk->offset + 8);
    chunk = MAPINFO_FindChunk(file, "SCEX");
    if (chunk != NULL) {
        uint32_t count = ReadCutscenes(file, chunk, NULL);
        file->cutscenes = calloc(count + 1, sizeof(MAPINFO_Cutscene));
        if (file->cutscenes == NULL) {
            Log_Error("[MAPINFO_Load]: Memory error\n");
            MAPINFO_Free(file);
            return false;
        }
        file->cutsceneCount = ReadCutscenes(file, chunk, file->cutscenes);
    }
    // The CHRS block, followed by its STRG block, fills the chunk
    chunk = MAPINFO_FindChunk(file, "CHRD");
    if (chunk != NULL && chunk->size > 16 && memcmp(file->data + chunk->offset + 8, "CHRS", 4) == 0) {
        file->characters = file->data + chunk->offset + 8;
        file->charactersSize = chunk->size - 8;
    }
    return true;
}

const MAPINFO_Chunk* MAPINFO_FindChunk(const MAPINFO_File* file, const char* id) {
    for (uint32_t i = 0; i < file->chunkCount; i++) {
        if (memcmp(file->chunks[i].id, id, 4) == 0)
            return &file->chunks[i];
    }
    return NULL;
}

bool MAPINFO_ChunkValue(const MAPINFO_File* file, const char* id, uint32_t* value) {
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, id);
    if (chunk == NULL || chunk->size != 12)
        return false;
    *value = Bytes_ReadU32(file->data + chunk->offset + 8);
    return true;
}

bool MAPINFO_IsBankName(const char* name) {
    return strlen(name) > 4 && Text_EndsWithIgnoreCase(name, ".snd");
}

// Null-terminated string of the data of the SH-4 scene program loaded by the instruction at pc, if it is a
// mov.l @(disp,PC),Rn whose literal is the offset of a string from the start of the data (3 or more printable
// characters). NULL if none. The name of a bank can come right after a float, whose last byte can be printable (0x3F before
// "a1_tatt3.snd" in scene/01/tatq)
static const char* ProgramString(const uint8_t* scn, uint32_t size, uint32_t dataStart, uint32_t pc) {
    uint16_t op = Bytes_ReadU16(scn + pc);
    if ((op >> 12) != 0xD)
        return NULL;
    uint32_t address = (pc & ~3u) + 4 + (op & 0xFFu) * 4;
    if (address + 4 > dataStart)
        return NULL;
    uint32_t value = Bytes_ReadU32(scn + address);
    if (value >= size - dataStart)
        return NULL;
    const uint8_t* start = scn + dataStart + value;
    uint32_t length = 0;
    while (dataStart + value + length < size && isprint(start[length]))
        length++;
    if (length < 3 || dataStart + value + length >= size || start[length] != '\0')
        return NULL;
    if (value > 0 && isprint(start[-1]) && (!MAPINFO_IsBankName((const char*)start) || isalnum(start[-1]) || start[-1] == '_'))
        return NULL;
    return (const char*)start;
}

// The names of banks among the strings of a bytecode program: each "<letters, digits or _>.snd", ended by a 0 (the
// strings follow each other, right after the floats of the data, e.g. "a1_sokos.snd" of scene/01/yd8s)
static uint32_t BytecodeBanks(const uint8_t* scn, uint32_t size, const char** banks, uint32_t maxBanks) {
    uint32_t count = 0;
    for (uint32_t end = 5; end < size; end++) {
        if (scn[end] != '\0' || !Text_EqualsIgnoreCase((const char*)scn + end - 4, ".snd"))
            continue;
        uint32_t start = end - 4;
        while (start > 0 && (isalnum(scn[start - 1]) || scn[start - 1] == '_'))
            start--;
        const char* name = (const char*)scn + start;
        bool known = start == end - 4;
        for (uint32_t b = 0; b < count && !known; b++)
            known = Text_EqualsIgnoreCase(banks[b], name);
        if (!known && count < maxBanks)
            banks[count++] = name;
    }
    return count;
}

// The conditions of the SNDD chunk: SNDD_CONDITION, the condition, then SNDD_JUMP and the bytes from its size to the command
// to go on with if it is false. A jump without a condition is always done (at the end of the commands of a condition)
#define SNDD_CONDITION  0xFFFFFFFF
#define SNDD_JUMP       0xFFFFFFFE
#define SNDD_MONTH      19
#define SNDD_DAY        20
#define SNDD_NUMBER     16
#define SNDD_EQUAL      0
#define SNDD_UP_TO      1
#define SNDD_MORE       4

// A condition of count values: 1 true, 0 false, -1 not known
static int SoundCondition(const uint8_t* p, uint32_t count, int month, int day) {
    if (count != 4 || Bytes_ReadU32(p + 8) != SNDD_NUMBER)
        return -1;
    uint32_t kind = Bytes_ReadU32(p), operation = Bytes_ReadU32(p + 4);
    int value = kind == SNDD_MONTH ? month : kind == SNDD_DAY ? day : 0, number = (int)Bytes_ReadU32(p + 12);
    if (value == 0)
        return -1;
    return operation == SNDD_EQUAL ? value == number : operation == SNDD_UP_TO ? value <= number :
        operation == SNDD_MORE ? value > number : -1;
}

// Runs the commands of the SNDD chunk from pos to end. The jumps only go forward
static void RunSoundBanks(const uint8_t* data, uint32_t pos, uint32_t end, int month, int day,
    const char* slots[MAPINFO_SOUND_SLOTS]) {
    while (pos + 4 <= end) {
        uint32_t command = Bytes_ReadU32(data + pos);
        if (command == 1 && pos + 24 <= end) {
            uint32_t slot = Bytes_ReadU32(data + pos + 4);
            const char* name = (const char*)data + pos + 8;
            if (slot < MAPINFO_SOUND_SLOTS && memchr(name, '\0', 16) != NULL)
                slots[slot] = name;
            pos += 24;
        }
        else if ((command == 2 || command == 3) && pos + 16 <= end)
            pos += 16;
        else if (command == SNDD_CONDITION || command == SNDD_JUMP) {
            uint32_t jump = pos;
            while (jump + 8 <= end && Bytes_ReadU32(data + jump) != SNDD_JUMP)
                jump += 4;
            uint32_t size = jump + 8 <= end ? Bytes_ReadU32(data + jump + 4) : 0;
            if (size < 4 || size > end - (jump + 4))
                return;
            uint32_t next = jump + 8, other = jump + 4 + size;
            int condition = command == SNDD_JUMP ? 0 : SoundCondition(data + pos + 4, (jump - pos) / 4 - 1, month, day);
            if (condition < 0) {
                // Both ways: only what they have in common is known
                const char* second[MAPINFO_SOUND_SLOTS];
                memcpy(second, slots, sizeof(second));
                RunSoundBanks(data, next, end, month, day, slots);
                RunSoundBanks(data, other, end, month, day, second);
                for (int s = 0; s < MAPINFO_SOUND_SLOTS; s++) {
                    if (slots[s] != NULL && (second[s] == NULL || strcmp(slots[s], second[s]) != 0))
                        slots[s] = NULL;
                }
                return;
            }
            pos = condition > 0 ? next : other;
        }
        else
            return;
    }
}

void MAPINFO_SlotBanks(const MAPINFO_File* file, int month, int day, const char* slots[MAPINFO_SOUND_SLOTS]) {
    for (int s = 0; s < MAPINFO_SOUND_SLOTS; s++)
        slots[s] = NULL;
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "SNDD");
    if (chunk != NULL)
        RunSoundBanks(file->data, chunk->offset + MAPINFO_HEADER_SIZE, chunk->offset + chunk->size, month, day, slots);
}

uint32_t MAPINFO_ProgramBanks(const MAPINFO_File* file, const char* const* keys, uint32_t keyCount, const char** banks,
    uint32_t maxBanks) {
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(file, "SCN3");
    if (chunk != NULL && file->scnVersion != MAPINFO_SCN_SH4 && file->scnVersion != 0 && keys == NULL)
        return BytecodeBanks(file->data + chunk->offset, chunk->size, banks, maxBanks);
    if (chunk == NULL || file->scnVersion != MAPINFO_SCN_SH4 || chunk->size < 0x30)
        return 0;
    const uint8_t* scn = file->data + chunk->offset;
    uint32_t dataStart = Bytes_ReadU32(scn + 0x10);
    if (dataStart > chunk->size || dataStart < 0x30)
        return 0;
    // The functions end with an rts (0x000B): each instruction is in the function of the next rts
    uint32_t functionCount = 1;
    for (uint32_t pc = 0x30; pc + 2 <= dataStart; pc += 2)
        functionCount += Bytes_ReadU16(scn + pc) == 0x000B;
    bool* selected = calloc(functionCount, sizeof(bool));
    if (selected == NULL)
        return 0;
    uint32_t function = 0;
    for (uint32_t pc = 0x30; pc + 2 <= dataStart; pc += 2) {
        const char* string = ProgramString(scn, chunk->size, dataStart, pc);
        selected[function] |= keys == NULL;
        for (uint32_t k = 0; keys != NULL && string != NULL && k < keyCount; k++)
            selected[function] |= Text_EqualsIgnoreCase(string, keys[k]);
        function += Bytes_ReadU16(scn + pc) == 0x000B;
    }
    uint32_t count = 0;
    function = 0;
    for (uint32_t pc = 0x30; pc + 2 <= dataStart; pc += 2) {
        const char* string = selected[function] ? ProgramString(scn, chunk->size, dataStart, pc) : NULL;
        if (string != NULL && MAPINFO_IsBankName(string)) {
            bool known = false;
            for (uint32_t b = 0; b < count && !known; b++)
                known = Text_EqualsIgnoreCase(banks[b], string);
            if (!known && count < maxBanks)
                banks[count++] = string;
        }
        function += Bytes_ReadU16(scn + pc) == 0x000B;
    }
    free(selected);
    return count;
}
