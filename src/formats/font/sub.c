#include <stdlib.h>
#include <string.h>
#include "core/file.h"
#include "core/log.h"
#include "formats/font/sub.h"

#define SUB_VERSION     3
#define SUB_HEADER_SIZE 0x10
#define SUB_ENTRY_SIZE  28      // Key, another key, offset of the text

static uint32_t ReadU32(const uint8_t* data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

bool SUB_Load(const char* filepath, SUB_File* file) {
    memset(file, 0, sizeof(*file));
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryEx(filepath, &size);
    if (data == NULL)
        return false;
    uint32_t count = size >= SUB_HEADER_SIZE ? ReadU32(data + 4) : 0;
    if (size < SUB_HEADER_SIZE || ReadU32(data) != SUB_VERSION || count > (size - SUB_HEADER_SIZE) / SUB_ENTRY_SIZE) {
        Log_Warning("[SUB_Load]: Not a subtitle file: %s\n", filepath);
        free(data);
        return false;
    }
    // A 0 after the last text, if the file doesn't end with one
    uint8_t* ended = realloc(data, size + 1);
    if (ended == NULL) {
        free(data);
        return false;
    }
    ended[size] = 0;
    *file = (SUB_File) { ended, size, count, SUB_HEADER_SIZE + (size_t)count * SUB_ENTRY_SIZE };
    return true;
}

const char* SUB_Find(const SUB_File* file, const char* key) {
    size_t length = strlen(key);
    if (file->data == NULL || length > SUB_KEY_SIZE)
        return NULL;
    for (uint32_t i = 0; i < file->count; i++) {
        const uint8_t* entry = file->data + SUB_HEADER_SIZE + (size_t)i * SUB_ENTRY_SIZE;
        if (memcmp(entry, key, length) != 0 || (length < SUB_KEY_SIZE && entry[length] != 0))
            continue;
        size_t offset = file->texts + ReadU32(entry + 2 * SUB_KEY_SIZE);
        return offset < file->size ? (const char*)file->data + offset : NULL;
    }
    return NULL;
}

void SUB_Free(SUB_File* file) {
    free(file->data);
    memset(file, 0, sizeof(*file));
}
