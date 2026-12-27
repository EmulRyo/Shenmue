#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "core/growArray.h"
#include "core/thread.h"
#include "render/uploadQueue.h"

static THREAD_LOCAL UploadQueue* s_queue;

void UploadQueue_Begin(UploadQueue* queue) {
    s_queue = queue;
}

void UploadQueue_End(void) {
    s_queue = NULL;
}

static void Add(UploadQueue* queue, UploadQueue_Item item) {
    if (GROWARRAY_PUSH(queue->items, queue->count, 64, item))
        return;
    queue->failed = true;
    TextureCache_Release(item.texture);
}

void UploadQueue_Mesh(Mesh* mesh) {
    if (s_queue != NULL)
        Add(s_queue, (UploadQueue_Item) { .mesh = mesh });
    else
        UploadMesh(mesh, false);
}

void UploadQueue_Texture(TextureCache_Entry* texture) {
    if (s_queue == NULL) {
        TextureCache_Upload(texture);
        return;
    }
    // The queue keeps it until it is uploaded, even if its model is freed before
    TextureCache_Retain(texture);
    Add(s_queue, (UploadQueue_Item) { .texture = texture });
}

void UploadQueue_ForgetMesh(const Mesh* mesh) {
    for (uint32_t i = 0; s_queue != NULL && i < s_queue->count; i++) {
        if (s_queue->items[i].mesh == mesh)
            s_queue->items[i].mesh = NULL;
    }
}

static void Upload(const UploadQueue_Item* item) {
    if (item->mesh != NULL)
        UploadMesh(item->mesh, false);
    if (item->texture != NULL) {
        TextureCache_Upload(item->texture);
        TextureCache_Release(item->texture);
    }
}

bool UploadQueue_Run(UploadQueue* queue, double seconds) {
    double start = GetTime();
    while (queue->next < queue->count) {
        Upload(&queue->items[queue->next++]);
        if (seconds >= 0.0 && GetTime() - start >= seconds)
            break;
    }
    return queue->next >= queue->count;
}

void UploadQueue_Free(UploadQueue* queue) {
    for (uint32_t i = queue->next; i < queue->count; i++)
        TextureCache_Release(queue->items[i].texture);
    free(queue->items);
    memset(queue, 0, sizeof(*queue));
}
