#ifndef __PROCESSMEMORY_H__
#define __PROCESSMEMORY_H__

#include <stdbool.h>
#include <stddef.h>

// The memory of this process, in bytes. With an integrated graphics card it has the textures and the buffers of OpenGL
typedef struct {
    size_t  resident;       // In RAM
    size_t  peak;           // The most in RAM since the start
    size_t  allocated;      // Private: in RAM or in the page file
    size_t  heap;           // Asked with malloc and not freed, of the allocated memory
} ProcessMemory;

// Walks the heap: slow, only to measure. Returns false if the system doesn't tell it (only Windows does here)
bool ProcessMemory_Get(ProcessMemory* memory);

#endif
