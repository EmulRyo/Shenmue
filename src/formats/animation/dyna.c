#include "formats/animation/dyna.h"
#include <stdlib.h>
#include <string.h>
#include "core/bytes.h"
#include "core/growArray.h"

#define HEADER_SIZE 8   // Of a chunk: its name and its size, itself included
#define KEY_SIZE    8   // Frame and value
#define CURVES      6   // Of an object: X, Y and Z of its position, and then of its rotation in degrees

bool DYNA_Add(DYNA_List* list, const uint8_t* data, size_t size) {
    if (size < HEADER_SIZE || memcmp(data, "DYNA", 4) != 0)
        return true;
    size_t end = Bytes_ReadU32(data + 4);
    if (end > size)
        end = size;
    for (size_t offset = HEADER_SIZE; offset + HEADER_SIZE <= end;) {
        size_t chunk = Bytes_ReadU32(data + offset + 4);
        if (chunk < HEADER_SIZE || chunk > end - offset)
            break;
        DYNA_Paths paths = { { 0 }, data + offset + HEADER_SIZE, chunk - HEADER_SIZE };
        memcpy(paths.name, data + offset, 4);
        if (!GROWARRAY_PUSH(list->paths, list->count, 8, paths))
            return false;
        offset += chunk;
    }
    return true;
}

void DYNA_Free(DYNA_List* list) {
    free(list->paths);
    memset(list, 0, sizeof(*list));
}

const DYNA_Paths* DYNA_Find(const DYNA_List* list, const char* name) {
    for (uint32_t i = 0; i < list->count; i++)
        if (strcmp(list->paths[i].name, name) == 0)
            return &list->paths[i];
    return NULL;
}

// The object after the one at an offset, 0 if it isn't valid
static size_t NextObject(const DYNA_Paths* paths, size_t offset) {
    if (offset + 4 > paths->size)
        return 0;
    size_t size = Bytes_ReadU32(paths->data + offset);
    return size >= 4 && size <= paths->size - offset ? offset + size : 0;
}

uint32_t DYNA_ObjectCount(const DYNA_Paths* paths) {
    uint32_t count = 0;
    for (size_t offset = 0; (offset = NextObject(paths, offset)) != 0;)
        count++;
    return count;
}

static float ValueAt(const uint8_t* keys, uint32_t count, int32_t frame) {
    uint32_t next = 1;
    while (next < count && (int32_t)Bytes_ReadU32(keys + next * KEY_SIZE) <= frame)
        next++;
    if (next >= count)
        return Bytes_ReadF32(keys + (count - 1) * KEY_SIZE + 4);
    const uint8_t* from = keys + (next - 1) * KEY_SIZE;
    const uint8_t* to = keys + next * KEY_SIZE;
    int32_t start = (int32_t)Bytes_ReadU32(from);
    int32_t frames = (int32_t)Bytes_ReadU32(to) - start;
    float value = Bytes_ReadF32(from + 4);
    return frames != 0 ? value + (float)(frame - start) * (Bytes_ReadF32(to + 4) - value) / (float)frames : value;
}

bool DYNA_At(const DYNA_Paths* paths, uint32_t object, int32_t frame, float position[3], int32_t angles[3]) {
    size_t offset = 0;
    for (uint32_t i = 0; i < object; i++)
        if ((offset = NextObject(paths, offset)) == 0)
            return false;
    size_t end = NextObject(paths, offset);
    if (end == 0)
        return false;
    offset += 4;
    for (int curve = 0; curve < CURVES; curve++) {
        if (offset + 4 > end)
            return false;
        uint32_t count = Bytes_ReadU32(paths->data + offset);
        offset += 4;
        if (count == 0 || count > (end - offset) / KEY_SIZE)
            return false;
        float value = ValueAt(paths->data + offset, count, frame);
        if (curve < 3)
            position[curve] = value;
        else
            angles[curve - 3] = (int32_t)(value / 360.0f * 65536.0f);
        offset += (size_t)count * KEY_SIZE;
    }
    return true;
}
