#ifndef __UPLOADQUEUE_H__
#define __UPLOADQUEUE_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// The meshes and the textures of the models loaded in a thread, to upload them later to the graphics card on the thread of
// the window, a few at each frame. Without a queue open in the thread, they are uploaded at once

typedef struct {
    Mesh*       mesh;       // NULL for a texture
    Texture*    texture;
    Image       image;
} UploadQueue_Item;

typedef struct {
    uint32_t            count;
    uint32_t            next;   // The first one not uploaded
    bool                failed; // Memory error: something isn't in the queue
    UploadQueue_Item*   items;
} UploadQueue;

// The next models that this thread loads leave their uploads in the queue, until UploadQueue_End
void UploadQueue_Begin(UploadQueue* queue);
void UploadQueue_End(void);
// Uploads a mesh, or a texture from an image, which it frees: now, or later if the thread has a queue open. The texture has
// its size at once. mesh and texture must stay where they are until then, or be forgotten
void UploadQueue_Mesh(Mesh* mesh);
void UploadQueue_Texture(Texture* texture, Image image);
// Of the queue open in the thread, if any: the mesh or the texture is freed without being uploaded
void UploadQueue_Forget(const void* item);
// Uploads for some seconds (at least one item), or all of them if seconds is negative. Returns true once none is left. On
// the thread of the window
bool UploadQueue_Run(UploadQueue* queue, double seconds);
void UploadQueue_Free(UploadQueue* queue);

#endif
