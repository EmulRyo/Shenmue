#include <stdlib.h>
#include <string.h>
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

static void Upload(UploadQueue_Item* item) {
    if (item->mesh != NULL)
        UploadMesh(item->mesh, false);
    if (item->texture == NULL)
        return;
    *item->texture = LoadTextureFromImage(item->image);
    if (item->image.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        GenTextureMipmaps(item->texture);
        SetTextureFilter(*item->texture, TEXTURE_FILTER_TRILINEAR);
    }
    else
        SetTextureFilter(*item->texture, TEXTURE_FILTER_BILINEAR);
    UnloadImage(item->image);
}

static void Add(UploadQueue_Item item) {
    if (s_queue == NULL)
        Upload(&item);
    else if (!GROWARRAY_PUSH(s_queue->items, s_queue->count, 64, item)) {
        s_queue->failed = true;
        if (item.texture != NULL)
            UnloadImage(item.image);
    }
}

void UploadQueue_Mesh(Mesh* mesh) {
    Add((UploadQueue_Item) { .mesh = mesh });
}

void UploadQueue_Texture(Texture* texture, Image image) {
    *texture = (Texture) { 0, image.width, image.height, image.mipmaps, image.format };
    Add((UploadQueue_Item) { .texture = texture, .image = image });
}

void UploadQueue_Forget(const void* item) {
    for (uint32_t i = 0; s_queue != NULL && i < s_queue->count; i++) {
        UploadQueue_Item* queued = &s_queue->items[i];
        if (item == NULL || (queued->mesh != item && queued->texture != item))
            continue;
        if (queued->texture != NULL)
            UnloadImage(queued->image);
        *queued = (UploadQueue_Item) { 0 };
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
    for (uint32_t i = queue->next; i < queue->count; i++) {
        if (queue->items[i].texture != NULL)
            UnloadImage(queue->items[i].image);
    }
    free(queue->items);
    memset(queue, 0, sizeof(*queue));
}
