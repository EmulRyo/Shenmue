#include <stdlib.h>
#include <string.h>
#include "external/glad.h"
#include "core/file.h"
#include "core/thread.h"
#include "formats/texture/pvr.h"
#include "render/textureCache.h"
#include "render/uploadQueue.h"

#define BUCKETS 1024    // Power of 2

static Mutex g_mutex;   // Of all the following and of the entries
static TextureCache_Entry* g_buckets[BUCKETS];
static uint32_t g_unused;   // Uploaded entries without references, released in a thread without the window

// This thread has uploaded textures: it is that of the window
static THREAD_LOCAL bool s_hasWindow;

static uint64_t Hash(const uint8_t* data, size_t size) {
    uint64_t hash = 0xCBF29CE484222325u ^ size;
    size_t i = 0;
    for (; i + 8 <= size; i += 8) {
        uint64_t word;
        memcpy(&word, data + i, 8);
        hash = (hash ^ word) * 0x9E3779B97F4A7C15u;
        hash ^= hash >> 32;     // The multiplication only spreads the bits upwards
    }
    for (; i < size; i++) {
        hash = (hash ^ data[i]) * 0x9E3779B97F4A7C15u;
        hash ^= hash >> 32;
    }
    return hash;
}

// PVR or DDS texture. Its data is NULL if it isn't valid
static Image Decode(const uint8_t* data, size_t size) {
    Image image = { 0 };
    const char* ext = File_ExtensionFromMagic(data, size);
    if (ext != NULL && strcmp(ext, "pvr") == 0) {
        uint32_t* pixels = NULL;
        uint16_t width = 0, height = 0;
        if (PVR_LoadFromMemory((uint8_t*)data, &width, &height, &pixels))
            image = (Image) { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    }
    else if (ext != NULL && strcmp(ext, "dds") == 0)
        image = LoadImageFromMemory(".dds", data, (int)size);
    return image;
}

// With the mutex
static TextureCache_Entry* Find(uint64_t hash, size_t size) {
    for (TextureCache_Entry* entry = g_buckets[hash % BUCKETS]; entry != NULL; entry = entry->next) {
        if (entry->hash == hash && entry->size == size)
            return entry;
    }
    return NULL;
}

// With the mutex. The entry was found without references: another thread left it to be freed
static void Reference(TextureCache_Entry* entry) {
    if (entry->references++ == 0)
        g_unused--;
}

// With the mutex. Takes the entry out of its bucket and frees it
static void Free(TextureCache_Entry* entry) {
    TextureCache_Entry** link = &g_buckets[entry->hash % BUCKETS];
    while (*link != entry)
        link = &(*link)->next;
    *link = entry->next;
    if (entry->texture.id > 0)
        UnloadTexture(entry->texture);
    if (entry->image.data != NULL)
        UnloadImage(entry->image);
    free(entry);
}

// With the mutex, on the thread of the window
static void FreeUnused(void) {
    for (uint32_t b = 0; b < BUCKETS && g_unused > 0; b++) {
        TextureCache_Entry* next;
        for (TextureCache_Entry* entry = g_buckets[b]; entry != NULL; entry = next) {
            next = entry->next;
            if (entry->references == 0) {
                Free(entry);
                g_unused--;
            }
        }
    }
}

TextureCache_Entry* TextureCache_Get(const uint8_t* data, size_t size) {
    uint64_t hash = Hash(data, size);
    Mutex_Lock(&g_mutex);
    TextureCache_Entry* entry = Find(hash, size);
    if (entry != NULL)
        Reference(entry);
    Mutex_Unlock(&g_mutex);

    if (entry == NULL) {
        Image image = Decode(data, size);
        if (image.data == NULL)
            return NULL;
        TextureCache_Entry* added = calloc(1, sizeof(TextureCache_Entry));
        if (added == NULL) {
            UnloadImage(image);
            return NULL;
        }
        *added = (TextureCache_Entry) { .texture = { 0, image.width, image.height, image.mipmaps, image.format }, .image = image,
            .references = 1, .hash = hash, .size = size };
        Mutex_Lock(&g_mutex);
        // Another thread can have added it meanwhile
        entry = Find(hash, size);
        if (entry != NULL)
            Reference(entry);
        else {
            entry = added;
            entry->next = g_buckets[hash % BUCKETS];
            g_buckets[hash % BUCKETS] = entry;
        }
        Mutex_Unlock(&g_mutex);
        if (entry != added) {
            UnloadImage(image);
            free(added);
        }
    }

    // Also if it waits in the queue of another thread, which can take longer or be cancelled
    Mutex_Lock(&g_mutex);
    bool uploaded = entry->uploaded;
    Mutex_Unlock(&g_mutex);
    if (!uploaded)
        UploadQueue_Texture(entry);
    return entry;
}

void TextureCache_Retain(TextureCache_Entry* entry) {
    Mutex_Lock(&g_mutex);
    Reference(entry);
    Mutex_Unlock(&g_mutex);
}

void TextureCache_Release(TextureCache_Entry* entry) {
    if (entry == NULL)
        return;
    Mutex_Lock(&g_mutex);
    if (--entry->references == 0) {
        if (entry->texture.id == 0 || s_hasWindow)
            Free(entry);
        else
            g_unused++;
    }
    if (s_hasWindow)
        FreeUnused();
    Mutex_Unlock(&g_mutex);
}

// Uploads an image of R8G8B8A8 with its mipmaps, made by the graphics card. The space of all the levels is asked at once:
// if they are added later to a texture of one level (LoadTextureFromImage, then GenTextureMipmaps), the driver allocates
// it again and keeps the memory of the first one
static void UploadMipmapped(Texture* texture, const Image* image) {
    int levels = 1;
    while ((image->width >> levels) > 0 || (image->height >> levels) > 0)
        levels++;
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // OpenGL 4.2 or GL_ARB_texture_storage
    if (glTexStorage2D != NULL)
        glTexStorage2D(GL_TEXTURE_2D, levels, GL_RGBA8, image->width, image->height);
    else {
        for (int i = 0; i < levels; i++) {
            int width = image->width >> i, height = image->height >> i;
            glTexImage2D(GL_TEXTURE_2D, i, GL_RGBA8, width > 0 ? width : 1, height > 0 ? height : 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        }
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image->width, image->height, GL_RGBA, GL_UNSIGNED_BYTE, image->data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    *texture = (Texture) { id, image->width, image->height, levels, image->format };
}

void TextureCache_Upload(TextureCache_Entry* entry) {
    Mutex_Lock(&g_mutex);
    s_hasWindow = true;
    if (!entry->uploaded) {
        if (entry->image.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
            UploadMipmapped(&entry->texture, &entry->image);
            SetTextureFilter(entry->texture, TEXTURE_FILTER_TRILINEAR);
        }
        else {
            entry->texture = LoadTextureFromImage(entry->image);
            SetTextureFilter(entry->texture, TEXTURE_FILTER_BILINEAR);
        }
        UnloadImage(entry->image);
        entry->image = (Image) { 0 };
        entry->uploaded = true;
    }
    FreeUnused();
    Mutex_Unlock(&g_mutex);
}

void TextureCache_Count(uint32_t* textures, uint32_t* references) {
    *textures = *references = 0;
    Mutex_Lock(&g_mutex);
    for (uint32_t b = 0; b < BUCKETS; b++) {
        for (const TextureCache_Entry* entry = g_buckets[b]; entry != NULL; entry = entry->next) {
            (*textures)++;
            *references += entry->references;
        }
    }
    Mutex_Unlock(&g_mutex);
}
