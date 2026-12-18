#ifndef __SUB_H__
#define __SUB_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Subtitle files of the PC version (tex/assets/subs/<language>.<hash>.sub): the texts of the interface and of the
// voices of a language, each one by its key (e.g. "ENDSQ003")

#define SUB_KEY_SIZE    12

typedef struct {
    uint8_t*    data;       // The whole file, with a 0 after it
    size_t      size;
    uint32_t    count;      // Entries
    size_t      texts;      // Offset of the texts
} SUB_File;

// Loads a .sub file. Returns false if it isn't one
bool SUB_Load(const char* filepath, SUB_File* file);
// The text of a key (UTF-8, with the bytes A1 F5 for the line breaks), NULL if the file has none
const char* SUB_Find(const SUB_File* file, const char* key);
void SUB_Free(SUB_File* file);

#endif
