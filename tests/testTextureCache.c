#include <string.h>
#include <raylib.h>
#include "core/thread.h"
#include "render/gpuMemory.h"
#include "render/textureCache.h"
#include "render/uploadQueue.h"
#include "testPlayer.h"

// The textures shared by the models (render/textureCache.h): each one is there while something uses it, and no longer

#define DDS_SIZE    (0x80 + 8)  // A header and a block of 4x4 pixels
#define THREADS     4
#define TEXTURES    16

static void MakeTexture(uint8_t file[DDS_SIZE], uint8_t color) {
    static const struct {
        uint8_t offset;
        uint8_t value;
    } header[] = { { 0x04, 124 }, { 0x08, 0x07 }, { 0x09, 0x10 }, { 0x0A, 0x08 }, { 0x0C, 4 }, { 0x10, 4 }, { 0x14, 8 }, { 0x4C, 32 },
        { 0x50, 4 }, { 0x6D, 0x10 } };
    memset(file, 0, DDS_SIZE);
    memcpy(file, "DDS ", 4);
    memcpy(file + 0x54, "DXT1", 4);
    for (size_t i = 0; i < sizeof(header) / sizeof(header[0]); i++)
        file[header[i].offset] = header[i].value;
    file[0x80] = color;
}

static bool Has(uint32_t textures, uint32_t references) {
    uint32_t t, r;
    TextureCache_Count(&t, &r);
    if (t != textures || r != references)
        Test_Info("%u textures and %u references instead of %u and %u", t, r, textures, references);
    return t == textures && r == references;
}

static int UploadedTextures(void) {
    GpuMemory memory;
    GpuMemory_Get(&memory);
    return memory.textures;
}

static void CheckReferences(void) {
    uint8_t red[DDS_SIZE], blue[DDS_SIZE];
    MakeTexture(red, 1);
    MakeTexture(blue, 2);
    int uploaded = UploadedTextures();
    TextureCache_Entry* first = TextureCache_Get(red, DDS_SIZE);
    TextureCache_Entry* second = TextureCache_Get(red, DDS_SIZE);
    TextureCache_Entry* other = TextureCache_Get(blue, DDS_SIZE);
    CHECK(first != NULL && first == second && other != NULL && other != first, "the same file gives the same texture, another one doesn't");
    CHECK(first != NULL && first->texture.id > 0 && first->texture.width == 4, "uploaded at once without a queue");
    CHECK(Has(2, 3) && UploadedTextures() == uploaded + 2, "two textures, uploaded once each");
    TextureCache_Release(first);
    CHECK(Has(2, 2), "still there with a reference left");
    TextureCache_Release(second);
    TextureCache_Release(other);
    TextureCache_Release(NULL);
    CHECK(Has(0, 0) && UploadedTextures() == uploaded, "freed with the last reference");
    memcpy(red, "TEXT", 4);
    CHECK(TextureCache_Get(red, DDS_SIZE) == NULL && Has(0, 0), "a file that isn't a texture leaves nothing");
}

static void CheckQueues(void) {
    uint8_t red[DDS_SIZE];
    MakeTexture(red, 1);
    int uploaded = UploadedTextures();
    UploadQueue queue = { 0 };
    UploadQueue_Begin(&queue);
    TextureCache_Entry* waiting = TextureCache_Get(red, DDS_SIZE);
    UploadQueue_End();
    CHECK(waiting != NULL && waiting->texture.id == 0 && waiting->texture.width == 4, "it waits in the queue, with its size");
    // Another model needs it before the queue uploads it
    TextureCache_Entry* now = TextureCache_Get(red, DDS_SIZE);
    CHECK(now == waiting && now != NULL && now->texture.id > 0, "uploaded for another model that doesn't wait");
    UploadQueue_Run(&queue, -1.0);
    CHECK(UploadedTextures() == uploaded + 1, "the queue doesn't upload it again");
    UploadQueue_Free(&queue);
    TextureCache_Release(waiting);
    TextureCache_Release(now);
    CHECK(Has(0, 0) && UploadedTextures() == uploaded, "nothing left after the queue");

    // The queue of a load that is cancelled, with a model that waits in another one
    UploadQueue cancelled = { 0 };
    UploadQueue_Begin(&cancelled);
    waiting = TextureCache_Get(red, DDS_SIZE);
    UploadQueue_Begin(&queue);
    now = TextureCache_Get(red, DDS_SIZE);
    UploadQueue_End();
    UploadQueue_Free(&cancelled);
    TextureCache_Release(waiting);
    UploadQueue_Run(&queue, -1.0);
    CHECK(now != NULL && now->texture.id > 0, "uploaded by its queue after the other one was cancelled");
    UploadQueue_Free(&queue);
    TextureCache_Release(now);
    CHECK(Has(0, 0) && UploadedTextures() == uploaded, "nothing left after a cancelled queue");
}

static void ReleaseInThread(void* arg) {
    TextureCache_Release(arg);
}

// Takes and leaves the same textures as the other threads
static void UseInThread(void* arg) {
    UploadQueue* queue = arg;
    UploadQueue_Begin(queue);
    for (int i = 0; i < 2000; i++) {
        uint8_t file[DDS_SIZE];
        MakeTexture(file, (uint8_t)(i * 7 % TEXTURES));
        TextureCache_Release(TextureCache_Get(file, DDS_SIZE));
    }
    UploadQueue_End();
}

static void CheckThreads(void) {
    uint8_t red[DDS_SIZE];
    MakeTexture(red, 1);
    int uploaded = UploadedTextures();
    TextureCache_Entry* entry = TextureCache_Get(red, DDS_SIZE);
    Thread_Join(Thread_Create(ReleaseInThread, entry));
    CHECK(Has(1, 0) && UploadedTextures() == uploaded + 1, "released in a thread without the window, it waits to be freed");
    CHECK(TextureCache_Get(red, DDS_SIZE) == entry && Has(1, 1), "and can be used again");
    Thread_Join(Thread_Create(ReleaseInThread, entry));
    TextureCache_Release(TextureCache_Get(red, DDS_SIZE));
    CHECK(Has(0, 0) && UploadedTextures() == uploaded, "freed on the thread of the window");

    Thread threads[THREADS];
    UploadQueue queues[THREADS] = { 0 };
    for (int t = 0; t < THREADS; t++)
        threads[t] = Thread_Create(UseInThread, &queues[t]);
    // Meanwhile, on the thread of the window
    for (int i = 0; i < 2000; i++) {
        MakeTexture(red, (uint8_t)(i % TEXTURES));
        TextureCache_Release(TextureCache_Get(red, DDS_SIZE));
    }
    for (int t = 0; t < THREADS; t++)
        Thread_Join(threads[t]);
    for (int t = 0; t < THREADS; t++) {
        if (t % 2 == 0)
            UploadQueue_Run(&queues[t], -1.0);
        UploadQueue_Free(&queues[t]);
    }
    CHECK(Has(0, 0) && UploadedTextures() == uploaded, "nothing left after %d threads", THREADS);
}

static void LoadInThread(void* arg) {
    CutscenePlayer_Load(arg, NULL);
}

// A map, a cutscene over it and another one whose load is cancelled: each one leaves the textures as it found them
static void CheckMap(const TestContext* context, const char* map, uint32_t cutscene) {
    char path[1024];
    TestPlayer_MapPath(context, map, path);
    int uploaded = UploadedTextures();
    MAPINFO_File file;
    MapScene_Options options = { .lights = true, .date = true, .sky = true, .weather = true };
    MapScene scene;
    if (!MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
        CHECK(false, "%s: loaded", map);
        return;
    }
    uint32_t textures, references, wanted = 0, missing = 0;
    TextureCache_Count(&textures, &references);
    for (uint32_t m = 0; m < scene.modelCount; m++) {
        for (uint32_t t = 0; t < scene.models[m].textureCount; t++) {
            const Texture* texture = MT5Render_Texture(&scene.models[m], t);
            wanted += texture != NULL;
            missing += texture != NULL && texture->id == 0;
        }
    }
    CHECK(textures > 0 && references == wanted && textures < references, "%s: %u textures used %u times by the models (%u)", map,
        textures, references, wanted);
    CHECK(missing == 0, "%s: all the textures of the models are uploaded (%u aren't)", map, missing);

    CutscenePlayer player;
    if (TestPlayer_OpenCutscene(context, map, cutscene, &scene, &player)) {
        uint32_t more, used;
        TextureCache_Count(&more, &used);
        CHECK(used > references && more >= textures, "%s #%u: %u textures used %u times", map, cutscene, more, used);
        CutscenePlayer_Close(&player);
        CHECK(Has(textures, references), "%s #%u: closed, the textures of the map are left", map, cutscene);
    }
    AUTH_Sequence sequence;
    if (CutscenePlayer_LoadMapCutscene(path, cutscene, &sequence) &&
        CutscenePlayer_Prepare(&player, &sequence, path, (int)cutscene, NULL, NULL, &scene, NULL)) {
        Thread_Join(Thread_Create(LoadInThread, &player));
        CHECK(player.loaded && player.uploads.count > 0, "%s #%u: loaded in a thread", map, cutscene);
        CutscenePlayer_Upload(&player, 0.0);
        CutscenePlayer_Close(&player);
        CHECK(Has(textures, references), "%s #%u: cancelled, the textures of the map are left", map, cutscene);
    }
    MapScene_Free(&scene);
    CHECK(Has(0, 0), "%s: closed, no texture is left", map);
    Test_Info("%s: %d textures in the graphics card before, %d after", map, uploaded, UploadedTextures());
}

void Test_TextureCache(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckReferences();
    CheckQueues();
    CheckThreads();
    CheckMap(context, "01/jomo", 2);
    CheckMap(context, "01/jomo", 5);
}
