#ifndef __MVS_H__
#define __MVS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Shadow volume (magic "MVSD"): simple closed bodies, each attached to a node of the model of a character, that the game
// stretches away from a light to darken what is inside (1ST_READ.BIN PAL, 0x0C12DC40)

typedef struct {
    uint16_t    vertices[3];    // Counter-clockwise from outside
    uint16_t    edges[3];       // Between the first and the second, the second and the third, the third and the first
} MVS_Triangle;

typedef struct {
    uint16_t        node;       // ID of the node of the character
    uint32_t        vertexCount;
    float*          vertices;   // 3 floats each, in the space of the node
    uint32_t        edgeCount;
    uint32_t        triangleCount;
    MVS_Triangle*   triangles;
} MVS_Part;

typedef struct {
    uint32_t    partCount;
    MVS_Part*   parts;
} MVS_Volume;

// Returns false if data isn't a valid file; name is printed in the error
bool MVS_LoadFromMemory(const uint8_t* data, size_t size, const char* name, MVS_Volume* volume);
void MVS_Free(MVS_Volume* volume);

#endif
