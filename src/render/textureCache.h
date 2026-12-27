#ifndef __TEXTURECACHE_H__
#define __TEXTURECACHE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <raylib.h>

// The textures of the models, shared by all those that have the same one: each model of the game carries its own copy
// (two of every three textures of scene/01/d000 are repeated). A texture is known by the bytes of its file, not by its
// name, and is freed when nothing uses it. Its wrapping is set at each drawing, as the models differ in it.
//
// The models can be loaded and freed in any thread; only the thread of the window uploads and frees in the graphics card

typedef struct TextureCache_Entry {
    Texture     texture;    // Its size from the start, its id once uploaded (0 before, or if it couldn't be)
    // Only for textureCache.c
    Image       image;      // To upload, no data once uploaded
    bool        uploaded;
    uint32_t    references;
    uint64_t    hash;       // Of the file
    size_t      size;
    struct TextureCache_Entry* next;    // Of the same bucket
} TextureCache_Entry;

// The texture of a PVR or DDS file, with a reference to release. It is decoded and uploaded only if no one has it: now, or
// later if the thread has a queue open (render/uploadQueue.h). NULL if the file isn't valid
TextureCache_Entry* TextureCache_Get(const uint8_t* data, size_t size);
void TextureCache_Retain(TextureCache_Entry* entry);
// Frees the texture with its last reference. In a thread without the window, an uploaded one waits for the next upload or
// release on the thread of the window. entry can be NULL
void TextureCache_Release(TextureCache_Entry* entry);
// Uploads the texture if it isn't yet, on the thread of the window
void TextureCache_Upload(TextureCache_Entry* entry);

// The textures in the cache and the references to them
void TextureCache_Count(uint32_t* textures, uint32_t* references);

#endif
