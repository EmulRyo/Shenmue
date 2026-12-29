#ifndef __DYNA_H__
#define __DYNA_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// DYNA: the paths of the objects moved by the programs of the maps (e.g. the keys of the motorbike in bike.pks of
// scene/03/jd00), read by the function 0x08A of the game: chunks with a name of 4 characters ("DAT0"), each one with a list
// of objects, whose position and rotation are curves with keys on frames joined by straight lines. In the files of type
// DYNA of the PKS files and in the DYNA chunks of the mapinfo.bin files

typedef struct {
    char            name[5];
    const uint8_t*  data;   // Its objects, in the memory of the DYNA chunk
    size_t          size;
} DYNA_Paths;

typedef struct {
    uint32_t        count;
    DYNA_Paths*     paths;
} DYNA_List;

// Adds the chunks of a DYNA chunk (its header included), which must be kept while the list is used. Returns false on memory
// error
bool DYNA_Add(DYNA_List* list, const uint8_t* data, size_t size);
void DYNA_Free(DYNA_List* list);
// The first chunk with the name, NULL if there is none
const DYNA_Paths* DYNA_Find(const DYNA_List* list, const char* name);
uint32_t DYNA_ObjectCount(const DYNA_Paths* paths);
// The place of an object at a frame, as the game computes it (0x0C0B562A): the line of the first two keys goes on before the
// first one, and the last value stays after the last one. angles: 0x10000 = 360 degrees. Returns false if the chunk
// doesn't have the object
bool DYNA_At(const DYNA_Paths* paths, uint32_t object, int32_t frame, float position[3], int32_t angles[3]);

#endif
