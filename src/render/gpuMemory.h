#ifndef __GPUMEMORY_H__
#define __GPUMEMORY_H__

#include <stddef.h>

// What the objects of OpenGL take, as they were asked: the driver adds its own copies, alignments and free memory
typedef struct {
    int     textures;
    size_t  textureBytes;       // With their mipmaps
    int     buffers;            // Of vertices and indices
    size_t  bufferBytes;
    int     renderbuffers;      // The buffers where the scenes are drawn, with their samples
    size_t  renderbufferBytes;
} GpuMemory;

// Asks OpenGL about each object: slow, only to measure
void GpuMemory_Get(GpuMemory* memory);

#endif
