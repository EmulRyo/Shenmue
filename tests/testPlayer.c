#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "audio/audioLimiter.h"
#include "audio/audioOutput.h"
#include "audio/sndSynth.h"
#include "core/fileSystem.h"
#include "core/path.h"
#include "formats/archive/afs.h"
#include "formats/archive/pks.h"
#include "formats/animation/motn.h"
#include "render/mt5Pose.h"
#include "render/mt5Render.h"
#include "render/scene3D.h"
#include "core/thread.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutscenePlayer.h"
#include "cutscene/cutsceneSounds.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"
#include "game/mapScene.h"
#include "game/waterWaves.h"
#include "core/file.h"
#include "test.h"

// The playing of the cutscenes (cutscene/cutscenePlayer.h) and the maps at a date (game/mapScene.h) as the views show
// them, without the views. Their models are loaded to the GPU: a hidden window gives the tests an OpenGL context

static bool OpenWindow(void) {
    if (IsWindowReady())
        return true;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(160, 90, "ShenmueTests");
    // The sounds and the music of the cutscenes open the audio device when they need it: it is opened now, muted,
    // so the tests are never heard
    AudioOutput_Open();
    if (IsAudioDeviceReady())
        SetMasterVolume(0.0f);
    return IsWindowReady();
}

static bool IsFiniteMatrix(Matrix m) {
    const float* v = &m.m0;
    for (int i = 0; i < 16; i++) {
        if (!isfinite(v[i]))
            return false;
    }
    return true;
}

// The date emulation of the map runs in a thread: waits for the display of the last request
static void WaitDate(void) {
    for (int i = 0; i < 12000; i++) {
        MapDate_Display();
        if (MapDate_Current() && !MapDate_Busy())
            return;
        WaitTime(0.01);
    }
}

// The models of the map of a package (e.g. "MAP2", a variant that the program loads at a date): shown and hidden
static void PackageModels(MapScene* scene, const char* package, uint32_t* shown, uint32_t* hidden) {
    *shown = *hidden = 0;
    for (uint32_t i = 0; i < scene->mapModelCount; i++) {
        if (scene->mapModelPackages == NULL || !TextIsEqual(TextToUpper(scene->mapModelPackages[i]), package))
            continue;
        if (MapSceneDate_IsHidden(scene, i))
            (*hidden)++;
        else
            (*shown)++;
    }
}

// The variants of scene/01/d000 at the dates of the display test (the program loads MAP0, MAP1 with snow, MAP2 at
// Christmas and MAP3 on New Year), shown by the models of their packages; its sky by the hour; its shops by the hour
// scene/03/mc5q plays the slot 1 without loading it: MEND loads seqdata1.bin of CHAIAUTH there (Shenmue1Slots.tsv),
// given as a load at the call that plays it, and found in the package of MEND, with the sounds of the program of MEND
static void CheckSlotCutscenes(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/mc5q/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/03/mc5q/mapinfo.bin");
        return;
    }
    SD_Data program = { 0 }, slots = { 0 };
    bool read = MapProgram_Read(path, &file, &program) && MapProgram_ReadSlotCutscenes(path, &program, &slots);
    const SD_Reference* sequence = slots.count == 1 ? &slots.references[0] : NULL;
    CHECK(read && sequence != NULL && sequence->number == 1 && strcmp(sequence->name, "seqdata1.bin") == 0 &&
        strcmp(sequence->folder, "scene/03/MEND/CHAIAUTH") == 0, "mc5q: the slot 1 filled by MEND (%u)", slots.count);
    size_t size = 0;
    uint8_t* data = sequence != NULL ? MapProgram_LoadSequence(path, sequence, &size) : NULL;
    CHECK(data != NULL && size > 0, "mc5q: seqdata1.bin found in CHAIAUTH of MEND (%zu bytes)", size);
    free(data);
    // Its sounds are in the banks that the program of MEND loads with CHAIAUTH
    char mapinfo[1024] = "";
    if (sequence != NULL)
        MapProgram_SequenceMapinfo(path, sequence, mapinfo, sizeof(mapinfo));
    CHECK(strstr(mapinfo, "scene/03/mend/mapinfo.bin") != NULL, "mc5q: the sounds of the slot 1 from %s", mapinfo);
    SD_FreeData(&slots);
    SD_FreeData(&program);
    MAPINFO_Free(&file);
}

void Test_MapScene(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/01/d000/mapinfo.bin");
        return;
    }
    if (!OpenWindow()) {
        CHECK(false, "no OpenGL context");
        MAPINFO_Free(&file);
        return;
    }
    MapScene_Options options = { .lights = true, .date = true, .sky = true, .weather = true };
    MapScene scene;
    if (!MapScene_Load(&scene, path, &file, &options)) {
        CHECK(false, "d000: loaded");
        return;
    }
    CHECK(scene.hasDate, "d000: its program is emulated at a date");
    CHECK(scene.mapModelCount > 0 && scene.modelCount >= scene.mapModelCount, "d000: %u map models, %u models",
        scene.mapModelCount, scene.modelCount);
    static const struct {
        WEATHER_Date    date;
        const char*     shown;
        const char*     hidden;
    } days[] = {
        { { 1986, 12, 3, 0, 0 }, "MAP0", "MAP2" },
        { { 1986, 12, 11, 0, 0 }, "MAP1", "MAP0" },
        { { 1986, 12, 20, 0, 0 }, "MAP2", "MAP3" },
        { { 1987, 1, 1, 0, 0 }, "MAP3", "MAP2" },
    };
    options.hour = 1;   // 10:00
    for (uint32_t d = 0; d < sizeof(days) / sizeof(days[0]); d++) {
        MapSceneDate_Set(&scene, days[d].date);
        WaitDate();
        const char* date = TextFormat("%d-%02d-%02d", days[d].date.year, days[d].date.month, days[d].date.day);
        CHECK(MapDate_Display() != NULL, "d000 %s: display", date);
        uint32_t shown, hidden;
        PackageModels(&scene, days[d].shown, &shown, &hidden);
        CHECK(shown > 0 && hidden == 0, "d000 %s: %s shown (%u shown, %u hidden)", date, days[d].shown, shown, hidden);
        PackageModels(&scene, days[d].hidden, &shown, &hidden);
        CHECK(shown == 0, "d000 %s: %s hidden (%u shown, %u hidden)", date, days[d].hidden, shown, hidden);
    }
    // The shops seen from the street (the SHF2 block of cycleman.bin): their shutters and their insides, sleeping and
    // without position in the package shuki, placed with their models (e.g. the pharmacy BN06, open from 10:00 to 20:00)
    uint32_t shutters = 0, insides = 0, modelled = 0;
    bool pharmacy = false;
    for (uint32_t i = 0; i < scene.characterCount; i++) {
        const MapCharacter* character = &scene.characters[i];
        if (character->shop < 0)
            continue;
        shutters += character->shutter;
        insides += !character->shutter;
        modelled += character->model >= 0 && character->shown;
        const CYCLEMAN_Shop* shop = &scene.cycleman.shops[character->shop];
        pharmacy |= strcmp(character->info.id, "BN06") == 0 && shop->opens == 600 && shop->closes == 1200 &&
            fabsf(character->info.position[0] + 92.3f) < 0.01f && character->info.angle[1] == 0.0f &&
            fabsf(shop->angle - 15.2f) < 0.01f;
    }
    CHECK(scene.cycleman.shopCount == 16 && shutters == 16 && insides == 13 && modelled == 29,
        "d000: %u shops, %u shutters and %u insides placed, %u with their model", scene.cycleman.shopCount, shutters, insides,
        modelled);
    CHECK(pharmacy, "d000: the inside of the pharmacy BN06 at (-92.3, 0, 59.9), not turned (the shutter by 15.2), open from 10:00 to 20:00");
    // The hour: the sky of the weather module, the doors of the shops (open from 8:30 to 18:30) and the shops seen from
    // the street (open at 10:00, closed at 23:00)
    char sky[2][64];
    uint32_t closed[2] = { 0 }, shownShutters[2] = { 0 }, shownInsides[2] = { 0 };
    for (int h = 0; h < 2; h++) {
        options.hour = h == 0 ? 1 : 5;  // 10:00, 23:00
        MapSceneDate_Set(&scene, days[0].date);
        WaitDate();
        const char* file = MapSceneDate_SkyFile(&scene);
        snprintf(sky[h], sizeof(sky[h]), "%s", file != NULL ? file : "");
        for (uint32_t i = 0; i < scene.file.doorCount; i++)
            closed[h] += MapSceneDate_IsDoorClosed(&scene, i);
        for (uint32_t i = 0; i < scene.characterCount; i++) {
            if (scene.characters[i].shop >= 0 && !MapSceneDate_IsCharacterHidden(&scene, i)) {
                shownShutters[h] += scene.characters[i].shutter;
                shownInsides[h] += !scene.characters[i].shutter;
            }
        }
    }
    CHECK(sky[0][0] != '\0' && sky[1][0] != '\0' && strcmp(sky[0], sky[1]) != 0, "d000: sky %s at 10:00, %s at 23:00",
        sky[0], sky[1]);
    CHECK(closed[0] != closed[1], "d000: %u doors closed at 10:00, %u at 23:00", closed[0], closed[1]);
    CHECK(shownShutters[0] == 0 && shownInsides[0] == 13 && shownShutters[1] == 16 && shownInsides[1] == 0,
        "d000: %u shutters and %u insides of shops shown at 10:00, %u and %u at 23:00", shownShutters[0], shownInsides[0],
        shownShutters[1], shownInsides[1]);
    Test_Info("d000: %u map models, %u doors (%u closed at 10:00, %u at 23:00), sky %s at 10:00, %s at 23:00",
        scene.mapModelCount, scene.file.doorCount, closed[0], closed[1], sky[0], sky[1]);
    MapScene_Free(&scene);
    CheckSlotCutscenes(context);
}

// Poses the characters of the cutscene every second: their transforms and the matrices of their nodes are finite.
// Returns the poses checked
static uint32_t CheckPoses(CutscenePlayer* player, const char* name) {
    uint32_t poses = 0, bad = 0;
    for (uint32_t frame = 0; frame < player->sequence.duration; frame += 30) {
        player->time = frame / AUTH_FRAME_RATE;
        for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
            if (player->characterModels[c].model < 0)
                continue;
            CutscenePose_PoseCharacter(player, c);
            const CutscenePlayer_Model* model = &player->models[player->characterModels[c].model];
            const Matrix* world = CutscenePose_BodyWorld(player, c);
            bool ok = IsFiniteMatrix(CutscenePose_CharacterTransform(player, c));
            for (uint32_t n = 0; world != NULL && n < model->model.mesh.nodeCount; n++)
                ok &= IsFiniteMatrix(world[n]);
            bad += !ok;
            poses++;
        }
    }
    CHECK(poses > 0 && bad == 0, "%s: %u poses, %u not finite", name, poses, bad);
    return poses;
}

// The cutscene 24 of scene/01/op00: the program plays it after the cutscene 21 (the hands and the music go on from
// there) and the cutscene 26 after it
static void CheckOp00(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    if (!CutscenePlayer_LoadMapCutscene(path, 24, &sequence)) {
        CHECK(false, "op00: cutscene 24");
        return;
    }
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_Open(&player, &sequence, path, 24, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op00 cutscene 24: opened");
        return;
    }
    const SCNCutscene* program = &player.program;
    CHECK(ran && program->found, "op00 cutscene 24: played by the program");
    CHECK(program->previous == 21, "op00 cutscene 24: after the cutscene %d, expected 21", program->previous);
    CHECK_EQ(program->carriedFrames, 10641, "op00 cutscene 24: frames of the cutscenes before");
    CHECK(program->next == 26, "op00 cutscene 24: the cutscene %d next, expected 26", program->next);
    uint32_t poses = CheckPoses(&player, "op00 cutscene 24");
    Test_Info("op00 cutscene 24: %u frames, %u characters, %u poses", sequence.duration, sequence.characterCount, poses);
    CutscenePlayer_Close(&player);
}

// The pond of the garden of scene/01/op00 in its cutscene 1: the surface of water that the program creates (Water,
// 0x163), as the state of the map at the cutscene has it
static void CheckPond(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 1, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 1, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op00: cutscene 1 opened");
        return;
    }
    SCNMap_State state;
    bool pond = false;
    if (player.hasMapSetup && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 60, &state)) {
        for (int w = 0; w < SCNMAP_WATERS; w++) {
            const SCNMap_Water* water = &state.waters[w];
            pond |= water->present && !water->hidden && strstr(water->texture, "trlake") != NULL;
            if (water->present)
                Test_Info("op00 pond: repeat %d %d, shift %d %d, angle 0x%X, waves %g %g, speeds %g %g, lit %u", water->repeat[0],
                    water->repeat[1], water->shift[0], water->shift[1], water->angle, water->waves[0], water->waves[1],
                    water->speeds[0], water->speeds[1], water->lit);
        }
    }
    CHECK(pond, "op00 cutscene 1: the pond shown");
    CutscenePlayer_Close(&player);
}

// The hawk of the cutscene 0 of scene/01/op02 beats its wings: the program plays the sampled motion 0xE002 of M_TORI on
// it in a loop (ObjectMotion), the AUTH file has no motion
static void CheckHawk(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op02/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 0, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 0, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op02: cutscene 0 opened");
        return;
    }
    int32_t hawk = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "HAWK") == 0 && player.characterModels[c].model >= 0)
            hawk = (int32_t)c;
    }
    CHECK(ran && hawk >= 0, "op02 cutscene 0: the hawk HAWK with its model");
    if (hawk < 0) {
        CutscenePlayer_Close(&player);
        return;
    }
    // The tips of the wings move up and down between the frames
    const CutscenePlayer_Model* model = &player.models[player.characterModels[hawk].model];
    uint32_t posed = 0;
    float low = INFINITY, high = -INFINITY;
    for (uint32_t frame = 180; frame < 200; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)hawk);
        posed += model->posed;
        const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)hawk);
        float y = world[model->model.mesh.nodeCount - 1].m13 - world[0].m13;
        low = fminf(low, y);
        high = fmaxf(high, y);
    }
    CHECK(posed == 20 && high - low > 0.01f, "op02 cutscene 0: wings of the hawk posed %u/20, moved %.3f", posed, high - low);
    CutscenePlayer_Close(&player);
}

static int32_t LastNode(const MT5Mesh* mesh, uint32_t id) {
    int32_t found = -1;
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        if ((mesh->nodes[i].id & 0xFFFF) == id)
            found = (int32_t)i;
    }
    return found;
}

// The world position of the tip of the braid and of the vertices of the first cloth panel of a character
typedef struct {
    Vector3     tip;
    uint32_t    count;
    Vector3     vertices[64];
} ClothShape;

static void PoseCloth(CutscenePlayer* player, uint32_t c, uint32_t frame, int32_t tip, ClothShape* shape) {
    player->time = frame / AUTH_FRAME_RATE;
    CutscenePose_PoseCharacter(player, c);
    const Matrix* world = CutscenePose_BodyWorld(player, c);
    Matrix transform = CutscenePose_CharacterTransform(player, c);
    shape->tip = Vector3Transform(Vector3Zero(), MatrixMultiply(world[tip], transform));
    const MT5Mesh_Replaced* replaced;
    shape->count = 0;
    if (ClothSim_Replaced(player->cloth[c].sim, &replaced) > 0) {
        Matrix node = MatrixMultiply(world[replaced[0].node], transform);
        for (uint32_t v = 0; v < replaced[0].count && v < 64; v++) {
            const float* p = &replaced[0].positions[v * 3];
            shape->vertices[shape->count++] = Vector3Transform((Vector3) { p[0], p[1], p[2] }, node);
        }
    }
}

static bool SameShape(const ClothShape* a, const ClothShape* b) {
    if (a->count != b->count || Vector3Distance(a->tip, b->tip) > 1e-5f)
        return false;
    for (uint32_t v = 0; v < a->count; v++) {
        if (Vector3Distance(a->vertices[v], b->vertices[v]) > 1e-5f)
            return false;
    }
    return true;
}

// The sea of scene/03/mend (SEA3.PVR) is shown in a state of the map
static bool SeaShown(const SCNMap_State* state) {
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        if (state->waters[w].present && !state->waters[w].hidden && strstr(state->waters[w].texture, "SEA3.PVR") != NULL)
            return true;
    }
    return false;
}

// The living particles of the emitters shown at the frame of the player, their highest point and their center
static uint32_t LivingParticles(CutscenePlayer* player, uint32_t frame, float* top, float center[3]) {
    player->time = (float)frame / AUTH_FRAME_RATE;
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(player, &state);
    uint32_t living = 0;
    *top = -INFINITY;
    center[0] = center[1] = center[2] = 0.0f;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        const Particles_System* system = &particles->systems[e];
        if (!state->emitters[e].present || state->emitters[e].hidden || system->handle != state->emitters[e].handle)
            continue;
        for (uint32_t i = 0; i < system->count; i++) {
            const Particle* particle = &system->particles[i];
            if (particle->state != PARTICLE_ALIVE)
                continue;
            living++;
            *top = fmaxf(*top, particle->position[1]);
            for (int v = 0; v < 3; v++)
                center[v] += particle->position[v];
        }
    }
    for (int v = 0; v < 3 && living > 0; v++)
        center[v] /= (float)living;
    return living;
}

// The splash of Chai falling into the sea in seqdata4.bin of CHAIAUTH (ParticleSpray, 0x114): the program shows the emitter
// at the frame 5 and gives it a rate for 8 frames, the drops rise and fall into the sea; the second emitter bursts 18
// frames later
// The waves of the sea of scene/03/mend: the amplitudes (Water 13), the speeds of TRWTBL1.BIN (15), the light (11). Its
// points rise and fall by tenths of a meter, change from a frame to the next, are lit by the light and the luminance of
// the ambient color without shine (lighting 0), and the same at a frame computed after the one before or alone
static void CheckSeaWaves(const TestContext* context, const SCNMap_Water* sea) {
    CHECK(fabsf(sea->waves[0] - 0.0902f) < 1e-4f && fabsf(sea->waves[1] - 1.96f) < 1e-3f && strstr(sea->speedFile, "TRWTBL1") != NULL &&
        sea->lit && sea->lighting == 0, "mend sea: waves %g %g, speeds of \"%s\", lit %u, lighting %u", sea->waves[0],
        sea->waves[1], sea->speedFile, sea->lit, sea->lighting);
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", context->content, sea->speedFile);
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryEx(path, &size);
    float speeds[128];
    CHECK(data != NULL && size == sizeof(speeds), "mend sea: %s of %u bytes", path, (unsigned)size);
    if (data == NULL || size != sizeof(speeds)) {
        free(data);
        return;
    }
    memcpy(speeds, data, sizeof(speeds));
    free(data);
    static WaterWaves waves, alone;
    static WaterWaves_Grid grid, next, single;
    const float ambient[3] = { 0.2f, 0.3f, 0.4f };
    WaterWaves_Init(&waves, sea, speeds);
    alone = waves;
    WaterWaves_Compute(&waves, sea, 99, ambient, &grid);
    WaterWaves_Compute(&waves, sea, 100, ambient, &next);
    WaterWaves_Compute(&alone, sea, 100, ambient, &single);
    float low = 0.0f, high = 0.0f, moved = 0.0f, apart = 0.0f;
    uint8_t dark = 255, bright = 0;
    for (int p = 0; p < WATERWAVES_POINTS; p++) {
        low = fminf(low, next.height[p]);
        high = fmaxf(high, next.height[p]);
        moved = fmaxf(moved, fabsf(next.height[p] - grid.height[p]));
        apart = fmaxf(apart, fabsf(next.height[p] - single.height[p]));
        dark = next.color[p][1] < dark ? next.color[p][1] : dark;
        bright = next.color[p][1] > bright ? next.color[p][1] : bright;
    }
    Test_Info("mend sea waves: heights %g to %g, moved up to %g in a frame, green %u to %u, apart %g", low, high, moved,
        dark, bright, apart);
    CHECK(low < -0.05f && high > 0.05f && high - low < 2.0f && moved > 0.001f, "mend sea: the waves rise and move");
    CHECK(dark < bright && bright <= 255 && !next.hasOffset, "mend sea: the points lit apart, without shine");
    CHECK(apart < 0.01f, "mend sea: the same heights at a frame alone (%g apart)", apart);
    // The edges repeat each other
    CHECK(next.height[16] == next.height[0] && next.height[16 * WATERWAVES_SIDE] == next.height[0], "mend sea: edges repeated");
}

static void CheckSplash(const TestContext* context, CutscenePlayer* player) {
    float top, center[3];
    uint32_t before = LivingParticles(player, 3, &top, center);
    CHECK(before == 0, "mend splash: %u particles before the fall", before);
    uint32_t rising = LivingParticles(player, 14, &top, center);
    Test_Info("mend splash: frame 14, %u particles up to %g around %g %g %g", rising, top, center[0], center[1], center[2]);
    CHECK(rising > 100 && top > center[1], "mend splash: %u particles at the frame 14", rising);
    // Moved again from the frame 0 for an earlier frame: the same
    float top2, center2[3];
    LivingParticles(player, 40, &top2, center2);
    uint32_t again = LivingParticles(player, 14, &top2, center2);
    CHECK(again == rising && top2 == top, "mend splash: the frame 14 again, %u particles up to %g", again, top2);
    uint32_t after = LivingParticles(player, 90, &top, center);
    CHECK(after == 0, "mend splash: %u particles left at the frame 90", after);
    // The foam of the sea (Water 401, 8 frames after the splash): it rises at the center of the tile, where Chai falls,
    // then falls back to the alpha of the rest
    uint8_t alpha[3][SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS];
    const uint32_t frames[3] = { 10, 40, 400 };
    const int middle = (SCNMAP_FOAM_POINTS / 2) * (SCNMAP_FOAM_POINTS + 1);
    for (int f = 0; f < 3; f++) {
        SCNMap_State state;
        bool foam = false;
        if (SCNCutscene_MapAt(&player->program, &player->mapSetup, frames[f], &state)) {
            for (int w = 0; w < SCNMAP_WATERS && !foam; w++) {
                foam = SCNMap_FoamAlpha(&state.waters[w], (int32_t)frames[f], alpha[f]);
                // The coordinates of the texture of the sea: 8 times across the tile (Water 21), sliding by -1/256
                // along U every frame (Water 16), the tile turned a quarter (Water 12)
                const SCNMap_Water* sea = &state.waters[w];
                if (foam && f == 1) {
                    CHECK(sea->repeat[0] == 8 && sea->repeat[1] == 8 && sea->shift[0] == -1 && sea->shift[1] == 0 &&
                        sea->angle == 0x4000, "mend sea: repeat %d %d, shift %d %d, angle 0x%X", sea->repeat[0],
                        sea->repeat[1], sea->shift[0], sea->shift[1], sea->angle);
                    CheckSeaWaves(context, sea);
                }
            }
        }
        CHECK(foam == (f > 0), "mend foam: %s at the frame %u", f > 0 ? "shown" : "not shown", frames[f]);
        if (!foam)
            memset(alpha[f], 0, sizeof(alpha[f]));
    }
    Test_Info("mend foam: at the center %u at the frame 40, %u at the frame 400, %u at a corner", alpha[1][middle],
        alpha[2][middle], alpha[1][0]);
    CHECK(alpha[1][middle] > 100 && alpha[1][0] == SCNMAP_FOAM_REST &&
        alpha[2][middle] == SCNMAP_FOAM_REST, "mend foam: rises at the center, then rests");
}

// The cutscene of seqdata1.bin of TERY in scene/03/mfbt: the detailed hands of Terry (acs_m.mt5) replace the nodes 0xFFBE
// and 0xFFBF, not the ends of his sleeves (0xC and 7) over them, and the program lights it with the group 6, chosen
// before the cutscene
static void CheckTerry(const TestContext* context) {
    char path[1024], package[SD_NAME_SIZE];
    snprintf(path, sizeof(path), "%s/scene/03/mfbt/mapinfo.bin", context->content);
    MAPINFO_File file;
    SD_Data program;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/03/mfbt/mapinfo.bin");
        return;
    }
    if (!MapProgram_Read(path, &file, &program)) {
        CHECK(false, "mfbt: program read");
        MAPINFO_Free(&file);
        return;
    }
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program.count && reference == NULL; i++) {
        if (program.references[i].kind == SD_SEQUENCE && strcmp(program.references[i].name, "seqdata1.bin") == 0 &&
            strcmp(program.references[i].folder, "TERY") == 0)
            reference = &program.references[i];
    }
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
        !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
        CHECK(false, "mfbt: seqdata1.bin of TERY opened");
    } else {
        SCNMap_State state;
        CHECK(player.hasMapSetup && SCNCutscene_MapAt(&player.program, &player.mapSetup, 405, &state) && state.lightGroup == 6,
            "mfbt: the group of lights 6");
        int checked = 0;
        for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
            if (strcmp(player.sequence.characters[c].id, "TERY") != 0 || player.characterModels[c].model < 0 || player.hands == NULL)
                continue;
            const MT5Mesh* body = &player.models[player.characterModels[c].model].model.mesh;
            for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
                const CutscenePlayer_Hand* hand = &player.hands[c].hands[side];
                CHECK(hand->loaded && (body->nodes[hand->node].id & 0xFFFF) == (side == 0 ? 0xFFBEu : 0xFFBFu) &&
                    (body->nodes[hand->arm].id & 0xFFFF) == (side == 0 ? 0x0Cu : 0x07u), "mfbt: the hand %d of TERY", side);
                checked++;
            }
        }
        CHECK_EQ(checked, 2, "mfbt: hands of TERY");
        CutscenePlayer_Close(&player);
    }
    SD_FreeData(&program);
    MAPINFO_Free(&file);
}

// The planes that blend Shenhua with the night sky in seqdataE.bin of ENDAUTH: SCRT, with a hole in its alpha, and CVGF,
// which the program only shows and fades, far from the map, scaled to a half before the first cutscene of the ending
static void CheckMask(const char* path, const SD_Data* program) {
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program->count && reference == NULL; i++) {
        if (program->references[i].kind == SD_SEQUENCE && strcmp(program->references[i].name, "seqdataE.bin") == 0 &&
            strcmp(program->references[i].folder, "ENDAUTH") == 0)
            reference = &program->references[i];
    }
    AUTH_Sequence sequence;
    CutscenePlayer player;
    char package[SD_NAME_SIZE];
    bool ran;
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
        !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
        CHECK(false, "mend mask: seqdataE.bin of ENDAUTH opened");
        return;
    }
    // In front of Shenhua from the frame 420, at a half of their size, with the second one fading out over her
    static const char* const planes[2] = { "SCRT", "CVGF" };
    const uint32_t frame = 500;
    player.time = frame / AUTH_FRAME_RATE;
    for (int p = 0; p < 2; p++) {
        const CutscenePlayer_Placed* placed = NULL;
        for (uint32_t i = 0; i < player.placedCount && placed == NULL; i++) {
            if (memcmp(&player.placed[i].idValue, planes[p], 4) == 0)
                placed = &player.placed[i];
        }
        Matrix transform;
        CHECK(placed != NULL && placed->shownOnly && placed->model >= 0, "mend mask: %s only shown, with its model", planes[p]);
        if (placed == NULL || placed->model < 0)
            continue;
        bool shown = false;
        CHECK(SCNCutscene_ShownAt(&player.program, placed->idValue, frame, &shown) && shown, "mend mask: %s shown", planes[p]);
        float opacity = 0.0f;
        CHECK(SCNCutscene_OpacityAt(&player.program, placed->idValue, frame, &opacity) &&
            (p == 0 ? opacity == 1.0f : opacity > 0.0f && opacity < 1.0f), "mend mask: opacity %g of %s", opacity, planes[p]);
        bool drawn = CutscenePose_ProgramTransform(&player, placed, &transform);
        float scale = drawn ? Vector3Length((Vector3) { transform.m0, transform.m1, transform.m2 }) : 0.0f;
        CHECK(fabsf(scale - 0.5f) < 0.001f, "mend mask: scale %g of %s, not 0.5", scale, planes[p]);
    }
    CutscenePlayer_Close(&player);
}

// In seqdata7.bin of ENDAUTH the ship is a character of the cutscene, which sails 70 m: the emitter goes every frame to its
// place at that frame plus the offset of a funnel (-4, 16.5, 0 or 5.7, 16.2, -0.7), where the newest puffs are born
static void CheckSmokeShip(const char* path, const SD_Data* program) {
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program->count && reference == NULL; i++) {
        if (program->references[i].kind == SD_SEQUENCE && strcmp(program->references[i].name, "seqdata7.bin") == 0 &&
            strcmp(program->references[i].folder, "ENDAUTH") == 0)
            reference = &program->references[i];
    }
    AUTH_Sequence sequence;
    CutscenePlayer player;
    char package[SD_NAME_SIZE];
    bool ran;
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
        !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
        CHECK(false, "mend smoke: seqdata7.bin of ENDAUTH opened");
        return;
    }
    int ship = -1;
    for (uint32_t i = 0; i < player.sequence.characterCount && ship < 0; i++) {
        if (player.sequence.characters[i].idValue == 0x50494853)   // 'SHIP'
            ship = (int)i;
    }
    uint32_t frame = player.sequence.duration * 2 / 3;
    float top, center[3];
    LivingParticles(&player, frame, &top, center);
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(&player, &state);
    static const float offsets[2][3] = { { -4.0f, 16.5f, 0.0f }, { 5.7f, 16.2f, -0.7f } };
    Vector3 place = ship >= 0 ? CutscenePose_CurvePosition(&player, (uint32_t)ship, frame) : (Vector3) { 0 };
    Vector3 start = ship >= 0 ? CutscenePose_CurvePosition(&player, (uint32_t)ship, 0) : (Vector3) { 0 };
    uint32_t newest = 0, near = 0;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        if (!state->emitters[e].smoke)
            continue;
        for (uint32_t i = 0; i < particles->systems[e].count; i++) {
            const Particle* puff = &particles->systems[e].particles[i];
            if (puff->state != PARTICLE_ALIVE || puff->scale > state->emitters[e].startScale + 4.0f * state->emitters[e].growth)
                continue;
            newest++;
            for (int f = 0; f < 2; f++) {
                float dx = puff->position[0] - place.x - offsets[f][0], dz = puff->position[2] - place.z - offsets[f][2];
                if (sqrtf(dx * dx + dz * dz) < 1.0f && fabsf(puff->position[1] - place.y - offsets[f][1]) < 1.0f)
                    near++;
            }
        }
    }
    Test_Info("mend smoke: seqdata7.bin, ship from %g %g %g to %g %g %g at the frame %u, %u newest puffs, %u at the funnels",
        start.x, start.y, start.z, place.x, place.y, place.z, frame, newest, near);
    CHECK(ship >= 0 && newest > 0 && near == newest && Vector3Distance(start, place) > 1.0f,
        "mend smoke: the newest puffs at the funnels of the ship that sails (%u of %u)", near, newest);
    CutscenePlayer_Close(&player);
}

// The smoke of the funnels of the ship that leaves the harbor in seqdataT.bin of ENDAUTH (Smoke, 0x100): the program
// creates the emitter and shows it before the cutscene, with puffs of 10 x 7.29 that grow by 0.0047 and fade by 0.7745.
// They rise above the emitter, at most at the alpha 128. A thread started before the cutscene puts the emitter every
// frame over one funnel then over the other, from the position of the ship: two columns of smoke
static void CheckSmoke(const char* path, const SD_Data* program) {
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program->count && reference == NULL; i++) {
        if (program->references[i].kind == SD_SEQUENCE && strcmp(program->references[i].name, "seqdataT.bin") == 0 &&
            strcmp(program->references[i].folder, "ENDAUTH") == 0)
            reference = &program->references[i];
    }
    AUTH_Sequence sequence;
    CutscenePlayer player;
    char package[SD_NAME_SIZE];
    bool ran;
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
        !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
        CHECK(false, "mend smoke: seqdataT.bin of ENDAUTH opened");
        return;
    }
    const SCNMap_Emitter* emitter = NULL;
    for (int e = 0; e < SCNMAP_EMITTERS && emitter == NULL; e++) {
        if (player.program.mapStart.emitters[e].present && player.program.mapStart.emitters[e].smoke)
            emitter = &player.program.mapStart.emitters[e];
    }
    CHECK(emitter != NULL && !emitter->hidden && emitter->count == 180 && emitter->size == 10.0f &&
        fabsf(emitter->growth - 0.0047f) < 1e-4f && fabsf(emitter->fade - 0.7745f) < 1e-4f && emitter->color[1] == 0x17,
        "mend smoke: the emitter shown at the start (count %u, size %g, growth %g, fade %g)", emitter ? emitter->count : 0,
        emitter ? emitter->size : 0.0f, emitter ? emitter->growth : 0.0f, emitter ? emitter->fade : 0.0f);
    float top, center[3];
    uint32_t living = LivingParticles(&player, 300, &top, center);
    // The thread of the program moves the emitter every frame to one funnel then to the other: puffs over both
    uint32_t funnels[2] = { 0 };
    const SCNMap_State* placed = NULL;
    const Particles* puffs = CutscenePlayer_Particles(&player, &placed);
    for (int e = 0; puffs != NULL && e < SCNMAP_EMITTERS; e++) {
        for (uint32_t i = 0; i < puffs->systems[e].count; i++) {
            const Particle* puff = &puffs->systems[e].particles[i];
            if (puff->state == PARTICLE_ALIVE && puff->position[1] < 25.0f)
                funnels[puff->position[0] < 100.0f ? 0 : 1]++;
        }
    }
    CHECK(funnels[0] > 5 && funnels[1] > 5, "mend smoke: puffs over the two funnels (%u, %u)", funnels[0], funnels[1]);
    Test_Info("mend smoke: frame 300, %u puffs up to %g around %g %g %g", living, top, center[0], center[1], center[2]);
    if (emitter != NULL)
        Test_Info("mend smoke: emitter at %g %g %g, spread %g %g %g, velocity %g %g %g", emitter->position[0], emitter->position[1],
            emitter->position[2], emitter->spread[0], emitter->spread[1], emitter->spread[2], emitter->velocity[0],
            emitter->velocity[1], emitter->velocity[2]);
    CHECK(emitter != NULL && living > 20 && top > emitter->position[1] + 1.0f, "mend smoke: %u puffs at the frame 300", living);
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(&player, &state);
    uint8_t highest = 0;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        for (uint32_t i = 0; i < particles->systems[e].count; i++) {
            if (particles->systems[e].particles[i].state == PARTICLE_ALIVE && particles->systems[e].particles[i].alpha > highest)
                highest = particles->systems[e].particles[i].alpha;
        }
    }
    CHECK(highest > 0 && highest <= 128, "mend smoke: alpha of the puffs up to %u", highest);
    CutscenePlayer_Close(&player);
    CheckSmokeShip(path, program);
    CheckMask(path, program);
}

// The spray at the bow of the ship that sails in seqdata5.bin of ENDAUTH (Water 200 and 210, started before the
// cutscenes of the ship on the sea that moves with it): particles from its frame 0, in the frame of the sea, at the stem
// of the ship (about 40 m ahead of it: the offset 0, 0, 26 of Water 23, then 13.7 m from the emitters) and around the
// height of the sea, as white as the spray and no more opaque than its alpha 62
static void CheckSpray(const char* path, const SD_Data* program) {
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program->count && reference == NULL; i++) {
        if (program->references[i].kind == SD_SEQUENCE && strcmp(program->references[i].name, "seqdata5.bin") == 0 &&
            strcmp(program->references[i].folder, "ENDAUTH") == 0)
            reference = &program->references[i];
    }
    AUTH_Sequence sequence;
    CutscenePlayer player;
    char package[SD_NAME_SIZE];
    bool ran;
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
        !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
        CHECK(false, "mend spray: seqdata5.bin of ENDAUTH opened");
        return;
    }
    const SCNMap_Water* sea = NULL;
    for (int w = 0; w < SCNMAP_WATERS && sea == NULL; w++) {
        if (player.program.mapStart.waters[w].present && player.program.mapStart.waters[w].sprayHandle != 0)
            sea = &player.program.mapStart.waters[w];
    }
    CHECK(sea != NULL && strcmp(sea->spray, "model/object/shibu.pvr") == 0 && sea->sprayColor[0] == 62 &&
        sea->sprayColor[1] == 255 && sea->offset[2] == 26.0f, "mend spray: started before the cutscene (%s, color %u %u %u %u, at %g %g %g)",
        sea ? sea->spray : "", sea ? sea->sprayColor[0] : 0, sea ? sea->sprayColor[1] : 0, sea ? sea->sprayColor[2] : 0,
        sea ? sea->sprayColor[3] : 0, sea ? sea->sprayPosition[0] : 0.0f, sea ? sea->sprayPosition[1] : 0.0f,
        sea ? sea->sprayPosition[2] : 0.0f);
    // The wake behind it (func_61A3): siranami.pvr, the alpha of ALPHTBL2.BIN, shifted by (0, -3), repeated 4 times
    CHECK(sea != NULL && strcmp(sea->wake, "model/object/siranami.pvr") == 0 &&
        strcmp(sea->wakeAlpha, "model/object/ALPHTBL2.BIN") == 0 && sea->wakeShift[0] == 0 && sea->wakeShift[1] == -3 &&
        sea->wakeRepeat[0] == 4 && sea->wakeRepeat[1] == 4 && sea->tiles[3] == 1,
        "mend wake: %s with %s, shift %d %d, repeat %d %d, tiles before %d", sea ? sea->wake : "",
        sea ? sea->wakeAlpha : "", sea ? sea->wakeShift[0] : 0, sea ? sea->wakeShift[1] : 0,
        sea ? sea->wakeRepeat[0] : 0, sea ? sea->wakeRepeat[1] : 0, sea ? sea->tiles[3] : 0);
    uint32_t living[2] = { 0 }, ahead = 0;
    float lowest = 1e9f, highest = -1e9f;
    uint8_t opaque = 0;
    for (int f = 0; f < 2; f++) {
        player.time = (f == 0 ? 0.0f : 60.0f) / AUTH_FRAME_RATE;
        const SCNMap_State* state = NULL;
        const Particles* particles = CutscenePlayer_Particles(&player, &state);
        for (int w = 0; particles != NULL && w < SCNMAP_WATERS; w++) {
            for (int e = 0; e < PARTICLES_SPRAY; e++) {
                const Particles_System* system = &particles->sprays[w].systems[e];
                for (uint32_t i = 0; i < system->count; i++) {
                    const Particle* particle = &system->particles[i];
                    if (particle->state != PARTICLE_ALIVE)
                        continue;
                    living[f]++;
                    if (f == 0)
                        continue;
                    ahead += sea != NULL && particle->position[2] + sea->offset[2] > 28.0f;
                    lowest = fminf(lowest, particle->position[1]);
                    highest = fmaxf(highest, particle->position[1]);
                    opaque = particle->alpha > opaque ? particle->alpha : opaque;
                }
            }
        }
    }
    Test_Info("mend spray: %u then %u particles, %u ahead, heights %g to %g, alpha up to %u, position %g %g %g, offset %g %g %g",
        living[0], living[1], ahead, lowest, highest, opaque, sea ? sea->sprayPosition[0] : 0.0f, sea ? sea->sprayPosition[1] : 0.0f,
        sea ? sea->sprayPosition[2] : 0.0f, sea ? sea->offset[0] : 0.0f, sea ? sea->offset[1] : 0.0f, sea ? sea->offset[2] : 0.0f);
    CHECK(living[0] > 100 && living[1] > 100 && ahead == living[1] && lowest > -1.5f && highest < 3.0f && opaque <= 62,
        "mend spray: particles at the bow from the frame 0 (%u, %u)", living[0], living[1]);
    CutscenePlayer_Close(&player);
}

// seqdataC.bin and seqdataF.bin of ENDAUTH of scene/03/mend, which the program never plays (Shenmue1Unused.tsv), start as
// seqdataE.bin, in whose place they are played: with the same sea and the same sky at night. Emulated from their
// function alone, they had the sky of the day and no sea
static void CheckUnused(const char* path, const SD_Data* program) {
    static const char* const names[] = { "seqdataE.bin", "seqdataC.bin", "seqdataF.bin" };
    SCNMap_State expected = { 0 };
    for (int n = 0; n < 3; n++) {
        const SD_Reference* reference = NULL;
        for (uint32_t i = 0; i < program->count && reference == NULL; i++) {
            if (program->references[i].kind == SD_SEQUENCE && strcmp(program->references[i].name, names[n]) == 0 &&
                strcmp(program->references[i].folder, "ENDAUTH") == 0)
                reference = &program->references[i];
        }
        AUTH_Sequence sequence;
        CutscenePlayer player;
        char package[SD_NAME_SIZE];
        bool ran;
        if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
            !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
            CHECK(false, "mend unused: %s of ENDAUTH opened", names[n]);
            continue;
        }
        SCNMap_State state;
        bool followed = SCNCutscene_MapAt(&player.program, &player.mapSetup, 60, &state);
        uint32_t seas = 0;
        for (int w = 0; followed && w < SCNMAP_WATERS; w++)
            seas += state.waters[w].present && state.waters[w].wake[0] != '\0' && state.waters[w].sprayHandle != 0;
        Test_Info("mend %s: played after %d, sky %d (fading to %d), %u seas with wake", names[n], player.program.previous,
            followed ? state.scroll : 0, followed ? state.fadeScroll : 0, seas);
        CHECK(followed && seas == 1 && player.program.previous == 10, "mend %s: after seqdataB.bin, over the sea", names[n]);
        if (n == 0)
            expected = state;
        CHECK(followed && state.scroll == expected.scroll && state.fading == expected.fading &&
            (!state.fading || state.fadeScroll == expected.fadeScroll), "mend %s: the sky of seqdataE.bin", names[n]);
        CutscenePlayer_Close(&player);
    }
}

// The cutscenes of the fight with Chai (CHAIAUTH of scene/03/mend): the program plays the slots 0 to 10 in the fight
// before them, filled with the files of M0W0, not with those of the ending that it loads in the same slots later. That
// of the slot 5 moves the MAP models 78.5 m away, which isn't carried to them (Ryo was inside a container in seqdata0.bin).
// The cutscene of NZOM is another seqdata0.bin of the slot 0, played by another function of the program. The emulation
// from the entry point got lost in the fight, where the slots 2 and 3 have files of M0W0, before seqdata5.bin and
// seqdata6.bin; seqdata1.bin is played by a thread of the QTE battle, which didn't get the state of the map
// (the harbor). The three showed only the sky
static void CheckSlotFiles(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/mend/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/03/mend/mapinfo.bin");
        return;
    }
    SD_Data program = { 0 };
    CHECK(MapProgram_Read(path, &file, &program), "mend: program read");
    static const struct {
        const char* name;
        const char* folder;
        uint32_t    address;    // Of the call that plays it
    } files[] = { { "seqdata3.bin", "CHAIAUTH", 0x1702 }, { "seqdata0.bin", "CHAIAUTH", 0x3816 }, { "seqdata4.bin", "CHAIAUTH", 0x1B15 },
        { "seqdata0.bin", "NZOM", 0x43B0 }, { "seqdata1.bin", "CHAIAUTH", 0x1386D }, { "seqdata5.bin", "CHAIAUTH", 0x3F4F },
        { "seqdata6.bin", "CHAIAUTH", 0x40AF } };
    for (int n = 0; n < 7; n++) {
        const SD_Reference* reference = NULL;
        for (uint32_t i = 0; i < program.count && reference == NULL; i++) {
            if (program.references[i].kind == SD_SEQUENCE && strcmp(program.references[i].name, files[n].name) == 0 &&
                strcmp(program.references[i].folder, files[n].folder) == 0)
                reference = &program.references[i];
        }
        AUTH_Sequence sequence;
        CutscenePlayer player;
        char package[SD_NAME_SIZE];
        bool ran;
        if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package) ||
            !CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran)) {
            CHECK(false, "mend: %s of %s opened", files[n].name, files[n].folder);
            continue;
        }
        SCNMap_State state;
        bool found = player.hasMapSetup && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 100, &state);
        CHECK(found && player.program.address == files[n].address, "mend: %s of %s played by the program at 0x%X (expected 0x%X)",
            files[n].name, files[n].folder, player.program.address, files[n].address);
        // The sea of the harbor (Water, 0x163), created on the way to the fight, after the first frame of the map. The
        // program of seqdata4.bin hides it from the frame 39 to the frame 121
        if (found && strcmp(files[n].folder, "CHAIAUTH") == 0) {
            bool hides = strcmp(files[n].name, "seqdata4.bin") == 0;
            CHECK(SeaShown(&state) == !hides, "mend: %s of %s, the sea %s at the frame 100", files[n].name, files[n].folder,
                hides ? "hidden" : "shown");
            SCNMap_State later;
            CHECK(!hides || (SCNCutscene_MapAt(&player.program, &player.mapSetup, 130, &later) && SeaShown(&later)),
                "mend: %s of %s, the sea shown at the frame 130", files[n].name, files[n].folder);
        }
        // The harbor (or the shrine of NZOM): its MAP models loaded and shown
        CHECK(!found || (state.slotPackages[0] < SCNMAP_SLOT_UNKNOWN && (state.shown & state.displaySet & 1) != 0),
            "mend: %s of %s, the MAP model 0 loaded (package %u) and shown (%08X of %08X)", files[n].name, files[n].folder,
            state.slotPackages[0], state.shown, state.displaySet);
        if (found && strcmp(files[n].name, "seqdata4.bin") == 0)
            CheckSplash(context, &player);
        for (int slot = 0; found && slot < 8; slot++) {
            float translation[3] = { 0 }, angle = 0.0f;
            bool placed = SCNMap_SlotPlace(&state, slot, translation, &angle);
            CHECK(!placed || (translation[0] == 0.0f && translation[2] == 0.0f), "mend: %s of %s, the MAP model %d at its place (%g %g)",
                files[n].name, files[n].folder, slot, translation[0], translation[2]);
        }
        // Several banks loaded by the program have the sequences of the effects of seqdata3.bin: they are those of the
        // bank in the slots at its start
        if (n == 0) {
            CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, package, &player.sequence, &player.program);
            CutsceneSounds_Info info;
            CutsceneSounds_GetInfo(&info);
            if (IsAudioDeviceReady())
                CHECK(info.effects == 28 && strcmp(info.bank, "a1_saib.snd") == 0, "mend: %s of %s, %u of %u effects in %s",
                    files[n].name, files[n].folder, info.effects, info.effectCommands, info.bank);
            CutsceneSounds_Free();
        }
        CutscenePlayer_Close(&player);
    }
    CheckSmoke(path, &program);
    CheckSpray(path, &program);
    CheckUnused(path, &program);
    SD_FreeData(&program);
    MAPINFO_Free(&file);
}

// The banks of the effects of cutscenes of the SCEX chunk that only the lengths of the sound commands tell, without what
// the program does: several banks have their sequences, or (s1_sekai.snd) no program names the bank
static void CheckEffectBanks(const TestContext* context) {
    static const struct {
        const char* scene;
        const char* map;
        uint32_t    cutscene;
        const char* bank;   // Empty if no bank has its sounds
    } cutscenes[] = { { "01", "tatq", 0, "a1_tatt3.snd" }, { "02", "dski", 0, "s1_sekai.snd" }, { "03", "jomo", 8, "a1_kawak.snd" },
        { "03", "jomo", 21, "a1_kawat.snd" }, { "03", "jomo", 38, "" }, { "03", "ydma", 1, "a1_tabid.snd" } };
    for (size_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]) && IsAudioDeviceReady(); n++) {
        char sceneFolder[1024], path[1024];
        snprintf(sceneFolder, sizeof(sceneFolder), "%s/scene/%s", context->content, cutscenes[n].scene);
        snprintf(path, sizeof(path), "%s/%s/mapinfo.bin", sceneFolder, cutscenes[n].map);
        AUTH_Sequence sequence;
        if (!CutscenePlayer_LoadMapCutscene(path, cutscenes[n].cutscene, &sequence)) {
            CHECK(false, "%s cutscene %u: loaded for its effects", cutscenes[n].map, cutscenes[n].cutscene);
            continue;
        }
        CutsceneSounds_Load(sceneFolder, path, cutscenes[n].map, &sequence, NULL);
        CutsceneSounds_Info info;
        CutsceneSounds_GetInfo(&info);
        CHECK(strcmp(info.bank, cutscenes[n].bank) == 0 && info.effects == (info.bank[0] != '\0' ? info.effectCommands : 0),
            "%s cutscene %u: %u of %u effects in \"%s\", expected \"%s\"", cutscenes[n].map, cutscenes[n].cutscene, info.effects,
            info.effectCommands, info.bank, cutscenes[n].bank);
        CutsceneSounds_Free();
        AUTH_Free(&sequence);
    }
}

// Lan Di (SORY, kok_m.mt5) in a cutscene of scene/01/op00: his braid (14 nodes 0x78), the nodes 0x79 and his sleeves
// (0x81) and his robe (the panels 0xFFB8 and 0xFFB9) move with his body as the game simulates them; the robe stays
// mostly outside the spheres of his legs, a seek gives what the playing gives, and the characters without these nodes
// aren't changed
static void CheckCloth(const TestContext* context, uint32_t cutscene) {
    char path[1024], what[64];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    snprintf(what, sizeof(what), "op00 cutscene %u", cutscene);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, cutscene, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, (int)cutscene, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "%s: opened", what);
        return;
    }
    int32_t sory = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "SORY") == 0 && player.characterModels[c].model >= 0)
            sory = (int32_t)c;
    }
    ClothSim* sim = sory >= 0 ? player.cloth[sory].sim : NULL;
    CHECK(sim != NULL, "%s: Lan Di with his hair and clothes", what);
    if (sim == NULL) {
        CutscenePlayer_Close(&player);
        return;
    }
    CHECK(ClothSim_ChainNodes(sim) == 22 && ClothSim_Panels(sim) == 2, "%s: %u nodes of chains (expected 22), %u panels (2)",
        what, ClothSim_ChainNodes(sim), ClothSim_Panels(sim));
    const MT5Mesh* mesh = &player.models[player.characterModels[sory].model].model.mesh;
    int32_t tip = LastNode(mesh, 0x78), head = LastNode(mesh, 0xFFBD);
    uint32_t frames = player.sequence.duration < 240 ? player.sequence.duration : 240;
    ClothShape rest, shape, played[2];
    const uint32_t kept[2] = { frames - 1, frames > 40 ? frames - 37 : 0 };
    PoseCloth(&player, (uint32_t)sory, 0, tip, &rest);
    // The vertices of the panel at the frame 0 (at rest), in the space of its node
    Vector3 restLocal[64];
    uint32_t restLocalCount = 0;
    const MT5Mesh_Replaced* first;
    if (ClothSim_Replaced(sim, &first) > 0) {
        for (uint32_t v = 0; v < first[0].count && v < 64; v++, restLocalCount++)
            restLocal[v] = (Vector3) { first[0].positions[v * 3], first[0].positions[v * 3 + 1], first[0].positions[v * 3 + 2] };
    }
    float braid = 0.0f, robe = 0.0f, deepest = 0.0f;
    uint32_t inside = 0, vertices = 0, others = 0;
    Vector3 restTip = Vector3Zero();
    for (uint32_t frame = 0; frame < frames; frame++) {
        PoseCloth(&player, (uint32_t)sory, frame, tip, &shape);
        for (int k = 0; k < 2; k++) {
            if (frame == kept[k])
                played[k] = shape;
        }
        // The tip of the braid in the space of the head
        const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)sory);
        Vector3 local = Vector3Transform(Vector3Transform(Vector3Zero(), world[tip]), MatrixInvert(world[head]));
        if (frame == 0)
            restTip = local;
        braid = fmaxf(braid, Vector3Distance(local, restTip));
        // The robe below its first row, out of the spheres
        Vector4 spheres[32];
        uint32_t sphereCount = ClothSim_Spheres(sim, spheres, 32);
        for (uint32_t v = 0; v < shape.count && frame > 1; v++) {
            if (shape.vertices[v].y >= rest.vertices[v].y - 1e-4f && Vector3Distance(shape.vertices[v], rest.vertices[v]) < 1e-4f)
                continue;
            float depth = 0.0f;
            for (uint32_t s = 0; s < sphereCount; s++)
                depth = fmaxf(depth, spheres[s].w - Vector3Distance(shape.vertices[v], (Vector3) { spheres[s].x, spheres[s].y, spheres[s].z }));
            deepest = fmaxf(deepest, depth);
            inside += depth > 0.02f;
            vertices++;
        }
        // The robe moves in the space of the pelvis, from where its mesh puts it
        const MT5Mesh_Replaced* replaced;
        if (frame > 1 && ClothSim_Replaced(sim, &replaced) > 0) {
            for (uint32_t v = 0; v < replaced[0].count && v < restLocalCount; v++) {
                const float* p = &replaced[0].positions[v * 3];
                robe = fmaxf(robe, Vector3Distance((Vector3) { p[0], p[1], p[2] }, restLocal[v]));
            }
        }
        // The other characters keep their pose
        for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
            if ((int32_t)c == sory || player.characterModels[c].model < 0 || player.cloth[c].sim != NULL)
                continue;
            CutscenePose_PoseCharacter(&player, c);
            others += player.models[player.characterModels[c].model].clothPosed;
        }
    }
    CHECK(braid > 0.05f, "%s: the tip of the braid moves %.3f from its first place in the space of the head", what, braid);
    CHECK(robe > 0.02f, "%s: the robe moves %.3f in the space of the pelvis", what, robe);
    CHECK(vertices > 0 && inside * 10 < vertices, "%s: %u of %u vertices of the robe deeper than 2 cm in the spheres (deepest %.3f)",
        what, inside, vertices, deepest);
    CHECK(others == 0, "%s: %u poses of the other characters changed", what, others);
    PoseCloth(&player, (uint32_t)sory, kept[0], tip, &shape);
    float headY = MatrixMultiply(CutscenePose_BodyWorld(&player, (uint32_t)sory)[head],
        CutscenePose_CharacterTransform(&player, (uint32_t)sory)).m13;
    float groundY = CutscenePose_CharacterTransform(&player, (uint32_t)sory).m13;
    // Seeks back and forth give the frames played
    for (int k = 1; k >= 0; k--) {
        PoseCloth(&player, (uint32_t)sory, 0, tip, &shape);
        PoseCloth(&player, (uint32_t)sory, kept[k], tip, &shape);
        CHECK(SameShape(&shape, &played[k]), "%s: frame %u reached by a seek as played", what, kept[k]);
    }
    Test_Info("%s: braid tip moves up to %.3f, robe %.3f, %u of %u robe vertices deeper than 2 cm in the spheres (deepest %.3f), "
        "tip at (%.2f, %.2f, %.2f) at the frame %u, %.2f below the head, ground %.2f", what, braid, robe, inside, vertices,
        deepest, played[0].tip.x, played[0].tip.y, played[0].tip.z, kept[0], headY - played[0].tip.y, groundY);
    CutscenePlayer_Close(&player);
}

// The world positions of the vertices of a replaced node of a character
static uint32_t ReplacedWorld(CutscenePlayer* player, uint32_t c, const MT5Mesh_Replaced* replaced, Vector3* out, uint32_t max) {
    const Matrix* world = CutscenePose_BodyWorld(player, c);
    Matrix node = MatrixMultiply(world[replaced->node], CutscenePose_CharacterTransform(player, c));
    uint32_t count = 0;
    for (; count < replaced->count && count < max; count++) {
        const float* p = &replaced->positions[count * 3];
        out[count] = Vector3Transform((Vector3) { p[0], p[1], p[2] }, node);
    }
    return count;
}

// Ryo (AKIR, ykb_m.mt5) in the first cutscene of scene/01/op00 where he is: the two halves of the bottom of his jacket
// (the panels 0xFFB6 and 0xFFB7, under the torso) move with his body, sewn together along their last column
static void CheckJacket(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    int32_t cutscene = -1;
    for (uint32_t n = 0; n < 40 && cutscene < 0; n++) {
        if (!CutscenePlayer_LoadMapCutscene(path, n, &sequence))
            continue;
        for (uint32_t c = 0; c < sequence.characterCount && cutscene < 0; c++) {
            if (strcmp(sequence.characters[c].id, "AKIR") == 0)
                cutscene = (int32_t)n;
        }
        AUTH_Free(&sequence);
    }
    CutscenePlayer player;
    bool ran;
    if (cutscene < 0 || !CutscenePlayer_LoadMapCutscene(path, (uint32_t)cutscene, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, cutscene, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op00: a cutscene with Ryo (%d) opened", cutscene);
        return;
    }
    char what[64];
    snprintf(what, sizeof(what), "op00 cutscene %d", cutscene);
    int32_t ryo = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "AKIR") == 0 && player.characterModels[c].model >= 0)
            ryo = (int32_t)c;
    }
    ClothSim* sim = ryo >= 0 ? player.cloth[ryo].sim : NULL;
    CHECK(sim != NULL && ClothSim_ChainNodes(sim) == 0 && ClothSim_Panels(sim) == 2, "%s: Ryo with the 2 panels of his jacket",
        what);
    if (sim == NULL) {
        CutscenePlayer_Close(&player);
        return;
    }
    const MT5Mesh* mesh = &player.models[player.characterModels[ryo].model].model.mesh;
    // The program leaves the jacket at rest up to the frame 280 of the cutscene 0 (ClothFlags)
    uint32_t frames = player.sequence.duration < 520 ? player.sequence.duration : 520, restFrames = 0;
    float restMoved = 0.0f;
    Vector3 rest[2][64], shape[2][64], restLocal[2][64];
    uint32_t counts[2] = { 0, 0 }, restSewn = 0, sewnMin = UINT32_MAX;
    float moved = 0.0f;
    for (uint32_t frame = 0; frame < frames; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
        uint8_t set, cleared;
        SCNCutscene_ClothFlagsAt(&player.program, player.sequence.characters[ryo].idValue, frame > 0 ? frame - 1 : 0, &set, &cleared);
        bool still = set & SCNCUTSCENE_CLOTH_REST;
        restFrames += still;
        const MT5Mesh_Replaced* replaced;
        uint32_t count = ClothSim_Replaced(sim, &replaced), panels = 0;
        for (uint32_t r = 0; r < count && panels < 2; r++) {
            uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
            if (id != 0xFFB6 && id != 0xFFB7)
                continue;
            counts[panels] = ReplacedWorld(&player, (uint32_t)ryo, &replaced[r], frame == 0 ? rest[panels] : shape[panels], 64);
            // The jacket moves in the space of the torso, from where its mesh puts it
            for (uint32_t v = 0; v < counts[panels]; v++) {
                Vector3 p = { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
                if (frame == 0)
                    restLocal[panels][v] = p;
                else if (still)
                    restMoved = fmaxf(restMoved, Vector3Distance(p, restLocal[panels][v]));
                else if (frame > 1)
                    moved = fmaxf(moved, Vector3Distance(p, restLocal[panels][v]));
            }
            panels++;
        }
        if (panels < 2)
            continue;
        // The vertices of a half at the place of a vertex of the other one
        uint32_t sewn = 0;
        const Vector3(*s)[64] = frame == 0 ? rest : shape;
        for (uint32_t a = 0; a < counts[0]; a++) {
            for (uint32_t b = 0; b < counts[1]; b++)
                sewn += Vector3Distance(s[0][a], s[1][b]) < 1e-4f;
        }
        if (frame == 0) {
            restSewn = sewn;
            continue;
        }
        if (frame > 1)
            sewnMin = sewn < sewnMin ? sewn : sewnMin;
    }
    CHECK(moved > 0.01f, "%s: the jacket moves %.3f in the space of the torso", what, moved);
    CHECK(cutscene != 0 || (restFrames >= 280 && restFrames <= 282 && restMoved == 0.0f),
        "%s: the jacket at rest in %u frames (expected 281), moves %.3f", what, restFrames, restMoved);
    // 3 rows of 6 in each half: the first row is fixed, the other two are sewn
    CHECK(sewnMin != UINT32_MAX && restSewn == 3 && sewnMin == restSewn,
        "%s: %u vertices of the halves of the jacket stay together while it moves (%u at rest, expected 3)", what, sewnMin, restSewn);
    Test_Info("%s: %u frames, jacket moves up to %.3f, %u+%u vertices, %u sewn at rest, at least %u while moving", what, frames,
        moved, counts[0], counts[1], restSewn, sewnMin);
    CutscenePlayer_Close(&player);
}

// The skirt of Nozomi (0xFFBA, a panel closed around her hips, and its inside 0x5A) and her hair (nodes 0x79) in the
// first cutscene of scene/01/dnoz where she is: the skirt moves and its rows stay closed without stretching, the hair
// sways a little
// The hair and the sleeves of Shenhua (body MGR, character SINF) in the cutscenes of op02: her braids 0x78 fall with the
// parameters of her body, her locks 0x79 and her sleeves 0x81 sway
static void CheckBraids(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op02/mapinfo.bin", context->content);
    CutscenePlayer player;
    int32_t shenhua = -1;
    uint32_t cutscene = 0;
    for (; cutscene < 7 && shenhua < 0; cutscene++) {
        AUTH_Sequence sequence;
        bool ran;
        if (!CutscenePlayer_LoadMapCutscene(path, cutscene, &sequence) ||
            !CutscenePlayer_Open(&player, &sequence, path, (int)cutscene, NULL, NULL, NULL, NULL, &ran))
            continue;
        for (uint32_t c = 0; c < player.sequence.characterCount && shenhua < 0; c++) {
            if (strcmp(player.sequence.characters[c].id, "SINF") == 0 && player.characterModels[c].model >= 0 &&
                player.cloth[c].sim != NULL && player.sequence.duration >= 100)
                shenhua = (int32_t)c;
        }
        if (shenhua < 0)
            CutscenePlayer_Close(&player);
    }
    if (shenhua < 0) {
        CHECK(false, "op02: a cutscene of 100 frames with the hair of Shenhua opened");
        return;
    }
    ClothSim* sim = player.cloth[shenhua].sim;
    const MT5Mesh* mesh = &player.models[player.characterModels[shenhua].model].model.mesh;
    // 14 nodes 0x78, 29 nodes 0x79 and 8 nodes 0x81
    CHECK(ClothSim_ChainNodes(sim) == 51, "op02: %u nodes of chains of Shenhua (expected 51)", ClothSim_ChainNodes(sim));
    int32_t braidTip = LastNode(mesh, 0x78), lockTip = LastNode(mesh, 0x79), sleeveTip = LastNode(mesh, 0x81), head = -1;
    int32_t forearm = sleeveTip >= 0 ? mesh->nodes[sleeveTip].parent : -1;
    while (forearm >= 0 && (mesh->nodes[forearm].id & 0xFFFF) == 0x81)
        forearm = mesh->nodes[forearm].parent;
    for (uint32_t i = 0; i < mesh->nodeCount && head < 0; i++)
        head = (mesh->nodes[i].id & 0xFFFF) == 0xFFBD ? (int32_t)i : -1;
    uint32_t frames = player.sequence.duration < 300 ? player.sequence.duration : 300;
    Vector3 braidFirst = Vector3Zero(), lockFirst = Vector3Zero();
    Matrix sleeveFirst = MatrixIdentity();
    float braid = 0.0f, lock = 0.0f, farthest = 0.0f, sleeve = 0.0f;
    bool finite = true;
    for (uint32_t frame = 0; frame < frames && braidTip >= 0 && lockTip >= 0 && forearm >= 0 && head >= 0; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)shenhua);
        const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)shenhua);
        Matrix toHead = MatrixInvert(world[head]);
        Vector3 b = Vector3Transform(Vector3Transform(Vector3Zero(), world[braidTip]), toHead);
        Vector3 l = Vector3Transform(Vector3Transform(Vector3Zero(), world[lockTip]), toHead);
        finite = finite && isfinite(b.x) && isfinite(b.y) && isfinite(b.z) && isfinite(l.x) && isfinite(l.y) && isfinite(l.z);
        // The turn of the last node of a sleeve in the space of its forearm (degrees)
        Matrix s = MatrixMultiply(world[sleeveTip], MatrixInvert(world[forearm]));
        if (frame == 0) {
            braidFirst = b;
            lockFirst = l;
            sleeveFirst = s;
        }
        braid = fmaxf(braid, Vector3Distance(b, braidFirst));
        lock = fmaxf(lock, Vector3Distance(l, lockFirst));
        farthest = fmaxf(farthest, Vector3Length(b));
        Vector3 up = Vector3Normalize((Vector3) { s.m4, s.m5, s.m6 }), upFirst = Vector3Normalize((Vector3) { sleeveFirst.m4, sleeveFirst.m5, sleeveFirst.m6 });
        sleeve = fmaxf(sleeve, acosf(fminf(Vector3DotProduct(up, upFirst), 1.0f)) * RAD2DEG);
    }
    printf("  op02 cutscene %u: %u frames, braid tip moves up to %.3f from the head (at most %.2f from it), lock %.4f, "
        "sleeve turns up to %.2f degrees\n", cutscene - 1, frames, braid, farthest, lock, sleeve);
    CHECK(sleeve > 0.5f && sleeve < 30.0f, "op02: the sleeves of Shenhua sway a little (%.2f degrees)", sleeve);
    CHECK(finite, "op02: the hair of Shenhua stays finite");
    CHECK(braid > 0.01f, "op02: the braid of Shenhua moves (%.3f)", braid);
    CHECK(farthest < 1.5f, "op02: the braid of Shenhua stays near her head (%.2f)", farthest);
    CHECK(lock > 0.0001f, "op02: the locks of Shenhua sway (%.4f)", lock);
    CutscenePlayer_Close(&player);
}

// The other chains (0x7A to 0x7E, 0x83): bodies walking forwards and bouncing in their pose at rest, the head nodding,
// from the files of the characters. Each moves the nodes of its chains, which stay finite and near the body; the head
// pushes the vertices of the mesh of 0x83
// The first model of an entry of scene/01/stream/humans.afs that has a node with the ID
static bool LoadStreamModel(const TestContext* context, uint32_t entry, uint16_t id, MT5_Model* model) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/stream/humans.afs", context->content);
    size_t size = 0;
    uint32_t count = 0;
    uint8_t* data = AFS_LoadEntry(path, entry, &size, &count);
    bool found = false;
    for (size_t at = 0; data != NULL && at + 4 <= size && !found; at += 4) {
        if (memcmp(&data[at], "HRCM", 4) != 0 || !MT5_LoadFromMemory(&data[at], size - at, "humans.afs", model))
            continue;
        for (uint32_t i = 0; i < model->nodeCount && !found; i++)
            found = (model->nodes[i].id & 0xFFFF) == id;
        if (!found)
            MT5_Free(model);
    }
    free(data);
    return found;
}

static void CheckChains(const TestContext* context) {
    static const struct {
        const char* file;       // Of scene/01/model/chara, else the model is in an entry of humans.afs
        int32_t     entry;
        uint16_t    id;
        uint32_t    nodes;
        bool        moves;      // 0x83 keeps its pose and pushes the vertices of its mesh out of the head
        const char* body;       // Simulated as this body, if not NULL (REN has no model in Shenmue I)
    } models[] = {
        { "fub_m", -1, 0x7A, 6, true }, { "ZZEL", 461, 0x7B, 6, true }, { "TOSL", 659, 0x7B, 10, true },
        { "bww_l", -1, 0x7C, 6, true }, { "FLML", 201, 0x7C, 4, true }, { "acs_m", -1, 0x7D, 6, true },
        { "kaz_l", -1, 0x7D, 2, true }, { "MCZL", 661, 0x7D, 5, true }, { "TATM", 251, 0x7E, 4, true },
        { "syu_m", -1, 0x83, 1, false }, { "SYPM", 585, 0x8D, 16, true }, { "kok_m", -1, 0x78, 8, true, "REN" },
    };
    for (size_t m = 0; m < sizeof(models) / sizeof(models[0]); m++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/scene/01/model/chara/%s.mt5", context->content, models[m].file);
        MT5_Model model;
        MT5Mesh mesh = { 0 };
        if (models[m].entry >= 0 ? !LoadStreamModel(context, (uint32_t)models[m].entry, models[m].id, &model) :
            !MT5_Load(path, &model)) {
            CHECK(false, "%s.mt5 loaded", models[m].file);
            continue;
        }
        if (!MT5Mesh_Build(&model, &mesh)) {
            CHECK(false, "%s.mt5 built", models[m].file);
            MT5_Free(&model);
            continue;
        }
        char body[4] = { 0 };
        for (int i = 0; i < 3; i++)
            body[i] = (char)toupper((unsigned char)(models[m].body != NULL ? models[m].body : models[m].file)[i]);
        // The name of the root node, which names the body, replaced
        if (models[m].body != NULL && model.nodeCount > 0)
            model.nodes[0].name = 0;
        ClothSim* sim = ClothSim_Create(&model, &mesh, body, 0, 1);
        Matrix* world = malloc(mesh.nodeCount * sizeof(Matrix));
        int32_t tip = LastNode(&mesh, models[m].id), head = LastNode(&mesh, 0xFFBD);
        uint32_t nodes = sim != NULL ? ClothSim_ChainNodes(sim) : 0;
        CHECK(nodes >= models[m].nodes, "%s: %u nodes of chains (expected at least %u)", models[m].file, nodes,
            models[m].nodes);
        float moved = 0.0f, farthest = 0.0f;
        uint32_t pushed = 0;
        bool finite = true;
        for (uint32_t frame = 0; frame < 120 && sim != NULL && world != NULL && tip >= 0; frame++) {
            for (uint32_t i = 0; i < mesh.nodeCount; i++)
                world[i] = mesh.pose[i];
            // The head nods and turns around its origin, up to 60 degrees
            if (head >= 0) {
                Vector3 o = Vector3Transform(Vector3Zero(), world[head]);
                Matrix turn = MatrixMultiply(MatrixMultiply(MatrixTranslate(-o.x, -o.y, -o.z),
                    MatrixRotateXYZ((Vector3) { 1.0f * sinf(frame * 0.1f), 0.0f, 1.0f * sinf(frame * 0.07f) })),
                    MatrixTranslate(o.x, o.y, o.z));
                world[head] = MatrixMultiply(world[head], turn);
            }
            // A point 10 cm from the origin of the last node, that also shows its turns
            const Vector3 point = { 0.1f, 0.1f, 0.1f };
            Vector3 rest = Vector3Transform(point, world[tip]);
            Matrix placement = MatrixTranslate(0.05f * frame, 0.03f * sinf(frame * 0.6f), 0.0f);
            ClothSim_Step(sim, &mesh, world, placement, -10.0f);
            ClothSim_Apply(sim, &mesh, world);
            Vector3 p = Vector3Transform(point, world[tip]);
            finite = finite && isfinite(p.x) && isfinite(p.y) && isfinite(p.z);
            moved = fmaxf(moved, Vector3Distance(p, rest));
            farthest = fmaxf(farthest, Vector3Length(p));
            // The vertices of the mesh of the node pushed out of the head (0x83)
            const MT5Mesh_Replaced* replaced = NULL;
            uint32_t replacedCount = ClothSim_Replaced(sim, &replaced), count = 0;
            for (uint32_t i = 0; i < replacedCount; i++) {
                if (replaced[i].node != (uint32_t)tip)
                    continue;
                for (uint32_t v = 0; v < replaced[i].count && v < model.nodes[tip].vertexCount; v++) {
                    const float* a = &replaced[i].positions[v * 3];
                    const float* b = model.nodes[tip].vertices[v].position;
                    count += fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) > 0.001f;
                }
            }
            pushed = count > pushed ? count : pushed;
        }
        const MT5Mesh_Replaced* replaced = NULL;
        uint32_t replacedCount = sim != NULL ? ClothSim_Replaced(sim, &replaced) : 0;
        printf("  %s: %u nodes of chains, last node 0x%02X moves up to %.3f, at most %.2f from the origin, %u meshes "
            "replaced, %u vertices pushed\n", models[m].file, nodes, models[m].id, moved, farthest, replacedCount, pushed);
        CHECK(finite, "%s: the chains stay finite", models[m].file);
        CHECK(farthest < 3.0f, "%s: the chains stay near the body (%.2f)", models[m].file, farthest);
        if (models[m].moves)
            CHECK(moved > 0.001f, "%s: the chains 0x%02X move (%.4f)", models[m].file, models[m].id, moved);
        else
            CHECK(pushed > 0, "%s: the head turning pushes vertices of the node 0x%02X (%u)", models[m].file, models[m].id,
                pushed);
        free(world);
        ClothSim_Free(sim);
        MT5Mesh_Free(&mesh);
        MT5_Free(&model);
    }
}

// A body that isn't in the table of the cloth (KVE) takes the entry that ends it, as in the game
static void CheckDefaultCloth(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kve_l.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kve_l.mt5 loaded");
        return;
    }
    if (MT5Mesh_Build(&model, &mesh)) {
        ClothSim* sim = ClothSim_Create(&model, &mesh, "KVE", 0, 0);
        CHECK(sim != NULL && ClothSim_Panels(sim) == 1, "kve_l: the skirt 0xFFBA of a body without entry is simulated");
        ClothSim_Free(sim);
        MT5Mesh_Free(&mesh);
    } else {
        CHECK(false, "kve_l.mt5 built");
    }
    MT5_Free(&model);
}

// The flags of the panels (ClothFlags) on the robe of Lan Di, falling on a ground at 30 cm: the ground stops it, at rest it
// has the shape of its mesh, still it keeps the last one, and without ground it goes through it
static void CheckClothFlags(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kok_m.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kok_m.mt5 loaded");
        return;
    }
    ClothSim* sim = MT5Mesh_Build(&model, &mesh) ? ClothSim_Create(&model, &mesh, "KOK", 0, 0) : NULL;
    CHECK(sim != NULL, "kok_m: the robe simulated");
    Matrix* world = malloc((mesh.nodeCount + 1) * sizeof(Matrix));
    if (sim != NULL && world != NULL) {
        memcpy(world, mesh.pose, mesh.nodeCount * sizeof(Matrix));
        const struct { uint8_t set, cleared; } steps[] = { { 0, 0 }, { SCNCUTSCENE_CLOTH_STILL, 0 },
            { SCNCUTSCENE_CLOTH_REST, SCNCUTSCENE_CLOTH_STILL }, { SCNCUTSCENE_CLOTH_NO_GROUND, SCNCUTSCENE_CLOTH_REST },
            { 0, SCNCUTSCENE_CLOTH_NO_GROUND } };
        float lowest[5], changed[5] = { 0 }, fromRest[5];
        Vector3 last = { 0 };
        for (int s = 0; s < 5; s++) {
            ClothSim_SetFlags(sim, steps[s].set, steps[s].cleared);
            for (int frame = 0; frame < 60; frame++) {
                ClothSim_Step(sim, &mesh, world, MatrixTranslate(0.02f * sinf((s * 60 + frame) * 0.3f), 1.0f, 0.0f), 0.3f);
                const MT5Mesh_Replaced* replaced;
                uint32_t count = ClothSim_Replaced(sim, &replaced);
                lowest[s] = 10.0f;
                fromRest[s] = 0.0f;
                for (uint32_t r = 0; r < count; r++) {
                    uint32_t id = mesh.nodes[replaced[r].node].id & 0xFFFF;
                    if (id != 0xFFB8 && id != 0xFFB9)
                        continue;
                    const MT5_Node* node = &model.nodes[replaced[r].node];
                    for (uint32_t v = 0; v < replaced[r].count; v++) {
                        Vector3 p = { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
                        Vector3 rest = { node->vertices[v].position[0], node->vertices[v].position[1], node->vertices[v].position[2] };
                        lowest[s] = fminf(lowest[s], Vector3Transform(p, world[replaced[r].node]).y + 1.0f);
                        fromRest[s] = fmaxf(fromRest[s], Vector3Distance(p, rest));
                        if (v == replaced[r].count - 1 && id == 0xFFB8) {
                            if (s > 0)
                                changed[s] = fmaxf(changed[s], Vector3Distance(p, last));
                            last = p;
                        }
                    }
                }
            }
        }
        Test_Info("kok_m: lowest %.3f, %.3f, %.3f, %.3f, %.3f; from rest %.3f, %.3f, %.3f, %.3f, %.3f", lowest[0], lowest[1],
            lowest[2], lowest[3], lowest[4], fromRest[0], fromRest[1], fromRest[2], fromRest[3], fromRest[4]);
        CHECK(lowest[0] > 0.29f && lowest[4] > 0.29f, "the ground stops the robe (%.3f, %.3f)", lowest[0], lowest[4]);
        CHECK(changed[1] == 0.0f && fromRest[1] > 0.01f, "still, the robe keeps its last shape (%f)", changed[1]);
        CHECK(fromRest[2] == 0.0f, "at rest, the robe has the shape of its mesh (%f)", fromRest[2]);
        CHECK(lowest[3] < 0.28f, "without ground, the robe goes through it (%.3f)", lowest[3]);
    }
    free(world);
    ClothSim_Free(sim);
    MT5Mesh_Free(&mesh);
    MT5_Free(&model);
}

// OsageReset: two robes of Lan Di that have moved in different ways have the same shape at the next frame
static void CheckClothReset(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kok_m.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kok_m.mt5 loaded");
        return;
    }
    bool built = MT5Mesh_Build(&model, &mesh);
    float apart[2] = { 0 };
    for (int reset = 0; built && reset < 2; reset++) {
        ClothSim* sims[2];
        const MT5Mesh_Replaced* replaced[2] = { NULL, NULL };
        uint32_t count = 0;
        for (int s = 0; s < 2; s++) {
            sims[s] = ClothSim_Create(&model, &mesh, "KOK", 0, 0);
            CHECK(sims[s] != NULL, "kok_m: the robe simulated");
            if (sims[s] == NULL)
                continue;
            for (int frame = 0; frame < 30; frame++)
                ClothSim_Step(sims[s], &mesh, mesh.pose, MatrixTranslate((s == 0 ? 0.04f : -0.04f) * (frame - 30), 0.0f, 0.0f), -10.0f);
            if (reset)
                ClothSim_Reset(sims[s]);
            ClothSim_Step(sims[s], &mesh, mesh.pose, MatrixIdentity(), -10.0f);
            count = ClothSim_Replaced(sims[s], &replaced[s]);
        }
        for (uint32_t r = 0; replaced[0] != NULL && replaced[1] != NULL && r < count; r++) {
            for (uint32_t v = 0; v < replaced[0][r].count * 3; v++)
                apart[reset] = fmaxf(apart[reset], fabsf(replaced[0][r].positions[v] - replaced[1][r].positions[v]));
        }
        ClothSim_Free(sims[0]);
        ClothSim_Free(sims[1]);
    }
    CHECK(apart[0] > 0.02f && apart[1] < 1e-4f, "the robe starts again: %.4f apart without the reset, %.4f with it", apart[0],
        apart[1]);
    MT5Mesh_Free(&mesh);
    MT5_Free(&model);
}

// Lan Di on the ship (YARN of scene/03/mend), which goes 0.46 m per frame: the program gives the type 9 to his robe, which
// stays with him instead of flying up behind, and his body doesn't move back and forth between two frames (2.5 mm)
static void CheckShipRobe(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/mend/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/03/mend/mapinfo.bin");
        return;
    }
    SD_Data data = { 0 };
    bool read = MapProgram_Read(path, &file, &data), ran, opened = false;
    MAPINFO_Free(&file);
    CutscenePlayer player;
    for (uint32_t i = 0; read && i < data.count && !opened; i++) {
        const SD_Reference* reference = &data.references[i];
        AUTH_Sequence sequence;
        char package[SD_NAME_SIZE];
        if (reference->kind == SD_SEQUENCE && strcmp(reference->folder, "YARN") == 0 &&
            CutscenePlayer_LoadMapSequence(path, reference, &sequence, package))
            opened = CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference, NULL, NULL, &ran);
    }
    if (read)
        SD_FreeData(&data);
    CHECK(opened, "mend: the cutscene of YARN opened");
    if (!opened)
        return;
    int32_t sory = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "SORY") == 0 && player.characterModels[c].model >= 0)
            sory = (int32_t)c;
    }
    ClothSim* sim = sory >= 0 ? player.cloth[sory].sim : NULL;
    CHECK(sim != NULL && ClothSim_Panels(sim) == 2, "YARN: Lan Di with the 2 panels of his robe");
    if (sim != NULL) {
        int32_t type = SCNCutscene_ClothTypeAt(&player.program, player.sequence.characters[sory].idValue, 0);
        CHECK(type == 9, "YARN: type %d of the robe of Lan Di (expected 9)", type);
        const MT5Mesh* mesh = &player.models[player.characterModels[sory].model].model.mesh;
        Vector3 roots[3] = { 0 };
        float shake = 0.0f, highest = -10.0f;
        for (uint32_t frame = 600; frame < 900; frame++) {
            player.time = frame / AUTH_FRAME_RATE;
            CutscenePose_PoseCharacter(&player, (uint32_t)sory);
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)sory);
            roots[0] = roots[1];
            roots[1] = roots[2];
            roots[2] = (Vector3) { world[0].m12, world[0].m13, world[0].m14 };
            if (frame >= 602)
                shake = fmaxf(shake, Vector3Distance(roots[1], Vector3Lerp(roots[0], roots[2], 0.5f)));
            const MT5Mesh_Replaced* replaced;
            uint32_t count = ClothSim_Replaced(sim, &replaced);
            for (uint32_t r = 0; r < count; r++) {
                uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
                if (id != 0xFFB8 && id != 0xFFB9)
                    continue;
                for (uint32_t v = 0; v < replaced[r].count; v++)
                    highest = fmaxf(highest, Vector3Transform((Vector3) { replaced[r].positions[v * 3],
                        replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] }, world[replaced[r].node]).y);
            }
        }
        Test_Info("YARN: the body shakes %.2f mm, the robe up to %.2f m", shake * 1000.0f, highest);
        CHECK(shake < 0.0005f, "YARN: the body of Lan Di shakes %.2f mm between frames", shake * 1000.0f);
        CHECK(highest < 1.2f, "YARN: the robe of Lan Di hangs from his waist (up to %.2f m)", highest);
    }
    CutscenePlayer_Close(&player);
}

static void CheckSkirt(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/dnoz/mapinfo.bin", context->content);
    // The cutscenes that the program of the map loads
    MAPINFO_File file;
    SD_Data data;
    if (!MAPINFO_Load(path, &file)) {
        CHECK(false, "dnoz: mapinfo.bin");
        return;
    }
    bool read = MapProgram_Read(path, &file, &data);
    MAPINFO_Free(&file);
    CutscenePlayer player;
    int32_t nozomi = -1;
    char what[64] = "dnoz";
    for (uint32_t i = 0; read && i < data.count && nozomi < 0; i++) {
        const SD_Reference* reference = &data.references[i];
        AUTH_Sequence sequence;
        char package[SD_NAME_SIZE], motionBank[1024];
        bool ran;
        if (reference->kind != SD_SEQUENCE || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package))
            continue;
        bool hasBank = MapProgram_SequenceMotionBank(path, &data, reference, motionBank, sizeof(motionBank));
        if (!CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference,
            hasBank ? motionBank : NULL, NULL, &ran))
            continue;
        for (uint32_t c = 0; c < player.sequence.characterCount && nozomi < 0; c++) {
            if (player.characterModels[c].model >= 0 && player.cloth[c].sim != NULL &&
                ClothSim_Panels(player.cloth[c].sim) == 1)
                nozomi = (int32_t)c;
        }
        if (nozomi < 0)
            CutscenePlayer_Close(&player);
        else
            snprintf(what, sizeof(what), "dnoz %s of %s", reference->name, reference->folder);
    }
    if (read)
        SD_FreeData(&data);
    if (nozomi < 0) {
        CHECK(false, "dnoz: a cutscene with the skirt of Nozomi opened");
        return;
    }
    ClothSim* sim = player.cloth[nozomi].sim;
    const MT5Mesh* mesh = &player.models[player.characterModels[nozomi].model].model.mesh;
    uint32_t frames = player.sequence.duration < 300 ? player.sequence.duration : 300;
    Vector3 rest[64], shape[64], restLocal[64], hairFirst = Vector3Zero();
    uint32_t count = 0, twins = 0;
    float moved = 0.0f, stretch = 0.0f, hair = 0.0f;
    bool finite = true;
    // The head: the first node 0xFFBD (the last one is an empty node under the root)
    int32_t hairTip = LastNode(mesh, 0x79), head = -1;
    for (uint32_t i = 0; i < mesh->nodeCount && head < 0; i++)
        head = (mesh->nodes[i].id & 0xFFFF) == 0xFFBD ? (int32_t)i : -1;
    for (uint32_t frame = 0; frame < frames; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)nozomi);
        // The tip of the last lock of the hair in the space of the head
        if (hairTip >= 0 && head >= 0) {
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)nozomi);
            Vector3 local = Vector3Transform(Vector3Transform(Vector3Zero(), world[hairTip]), MatrixInvert(world[head]));
            if (frame == 0)
                hairFirst = local;
            hair = fmaxf(hair, Vector3Distance(local, hairFirst));
        }
        const MT5Mesh_Replaced* replaced;
        uint32_t n = ClothSim_Replaced(sim, &replaced);
        for (uint32_t r = 0; r < n; r++) {
            uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
            twins += frame == 0 && id == 0x5A;
            if (id != 0xFFBA)
                continue;
            count = ReplacedWorld(&player, (uint32_t)nozomi, &replaced[r], frame == 0 ? rest : shape, 64);
            for (uint32_t v = 0; v < count * 3; v++)
                finite = finite && isfinite(replaced[r].positions[v]);
            for (uint32_t v = 0; frame == 0 && v < count; v++)
                restLocal[v] = (Vector3) { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
        }
        if (frame < 2)
            continue;
        // In the space of the hips: from where its mesh puts it, and the distance to the nearest other vertex
        for (uint32_t v = 0; v < count; v++) {
            float nearest = INFINITY, nearestRest = INFINITY;
            for (uint32_t w = 0; w < count; w++) {
                if (w == v)
                    continue;
                nearest = fminf(nearest, Vector3Distance(shape[v], shape[w]));
                nearestRest = fminf(nearestRest, Vector3Distance(rest[v], rest[w]));
            }
            stretch = fmaxf(stretch, nearest - nearestRest);
        }
        for (uint32_t i = 0; i < n; i++) {
            if ((mesh->nodes[replaced[i].node].id & 0xFFFF) != 0xFFBA)
                continue;
            for (uint32_t v = 0; v < count; v++) {
                Vector3 p = { replaced[i].positions[v * 3], replaced[i].positions[v * 3 + 1], replaced[i].positions[v * 3 + 2] };
                moved = fmaxf(moved, Vector3Distance(p, restLocal[v]));
            }
        }
    }
    CHECK(count == 40 && twins == 1, "%s: the 40 vertices of the skirt and its inside are replaced (%u, %u)", what, count, twins);
    // 4 locks of 2 nodes and 4 of 4 under the head
    CHECK(ClothSim_ChainNodes(sim) == 24, "%s: the 24 nodes 0x79 of the hair sway (%u)", what, ClothSim_ChainNodes(sim));
    CHECK(finite, "%s: the skirt stays finite", what);
    CHECK(moved > 0.01f, "%s: the skirt moves %.3f from its first frame", what, moved);
    CHECK(stretch < 0.05f, "%s: the vertices of the skirt stay near each other (%.3f more than at rest)", what, stretch);
    // The hair sways by a degree or so at each of its nodes
    CHECK(hair > 0.0005f && hair < 0.02f, "%s: the tip of a lock of hair sways %.4f in the space of the head", what, hair);
    Test_Info("%s: %u frames, skirt moves up to %.3f, stretches up to %.3f, hair sways %.4f", what, frames, moved, stretch,
        hair);
    CutscenePlayer_Close(&player);
}

// The next cutscene of a chain, prepared in another thread as the cutscene view does while the previous one plays
typedef struct {
    const char*             path;
    uint32_t                cutscene;
    CutscenePlayer          player;
    bool                    prepared;
    CutsceneSounds_Loaded*  sounds;
} PreparedCutscene;

static void PrepareCutscene(void* arg) {
    PreparedCutscene* next = arg;
    AUTH_Sequence sequence;
    next->prepared = CutscenePlayer_LoadMapCutscene(next->path, next->cutscene, &sequence) &&
        CutscenePlayer_Prepare(&next->player, &sequence, next->path, (int)next->cutscene, NULL, NULL, NULL);
    if (!next->prepared)
        return;
    char folder[1024];
    Path_Directory(next->player.path, folder, sizeof(folder));
    next->sounds = CutsceneSounds_LoadApart(next->player.sceneFolder, next->player.mapinfoPath, Path_LastComponent(folder),
        &next->player.sequence, next->player.program.found ? &next->player.program : NULL);
}

// The cutscene 21 of scene/01/op00, prepared in another thread while the cutscene 20 plays, is the same as opened on
// its own, and the streamed music OPEN2 of the cutscene 20 goes on into it
static void CheckChain(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer current;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 20, &sequence) ||
        !CutscenePlayer_Open(&current, &sequence, path, 20, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op00 cutscene 20: opened");
        return;
    }
    CHECK(current.program.next == 21, "op00 cutscene 20: the cutscene %d next, expected 21", current.program.next);
    CutsceneSounds_Load(current.sceneFolder, current.mapinfoPath, "op00", &current.sequence, &current.program);
    PreparedCutscene* next = calloc(1, sizeof(PreparedCutscene));
    if (next != NULL) {
        next->path = path;
        next->cutscene = 21;
    }
    Thread thread = next != NULL ? Thread_Create(PrepareCutscene, next) : NULL;
    // The cutscene 20 plays while the thread prepares the next one
    float duration = current.sequence.duration / AUTH_FRAME_RATE;
    for (float time = 0.0f; time <= duration; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, time == 0.0f);
    if (thread != NULL)
        Thread_Join(thread);
    if (next == NULL || thread == NULL || !next->prepared) {
        CHECK(false, "op00 cutscene 21: prepared in a thread");
        free(next);
        CutsceneSounds_Free();
        CutscenePlayer_Close(&current);
        return;
    }
    CHECK(CutscenePlayer_Finish(&next->player, NULL), "op00 cutscene 21: finished");
    CutscenePlayer alone;
    if (CutscenePlayer_LoadMapCutscene(path, 21, &sequence) &&
        CutscenePlayer_Open(&alone, &sequence, path, 21, NULL, NULL, NULL, NULL, &ran)) {
        const SCNCutscene* a = &next->player.program;
        const SCNCutscene* b = &alone.program;
        CHECK(next->player.ran == ran && a->found == b->found && a->previous == b->previous && a->next == b->next &&
            a->carriedFrames == b->carriedFrames && a->nodeCount == b->nodeCount && a->soundCount == b->soundCount &&
            a->bankCount == b->bankCount && next->player.modelCount == alone.modelCount,
            "op00 cutscene 21: prepared in a thread as opened alone");
        CutscenePlayer_Close(&alone);
    } else
        CHECK(false, "op00 cutscene 21: opened alone");
    // The current cutscene is closed before the next one plays, as in the view
    CutscenePlayer_Close(&current);
    CutsceneSounds_Use(next->sounds, &next->player.program, true);
    CutsceneMusic_Info info;
    CutsceneMusic_GetInfo(&info);
    if (IsAudioDeviceReady())
        CHECK(info.carried == 1, "op00 cutscene 21: %u music going on from the cutscene 20, expected 1 (OPEN2)", info.carried);
    Test_Info("op00 cutscene 21 after 20: %u music, %u found, %u going on", info.music, info.found, info.carried);
    for (float time = 0.0f; time <= 1.0f; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, false);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&next->player);
    free(next);
}

// The loudest sample that a synthesizer renders in some seconds
static int RenderPeak(SND_Synth* synth, float seconds) {
    int16_t buffer[2048];
    int peak = 0;
    for (int b = 0; b < (int)(seconds * SND_SYNTH_RATE / 1024.0f); b++) {
        SND_SynthRender(synth, buffer, 1024);
        for (int i = 0; i < 2048; i++)
            peak = abs(buffer[i]) > peak ? abs(buffer[i]) : peak;
    }
    return peak;
}

// The reverb of the DSP of the sound banks: it starts silent, goes on when the music stops and dies away. tsm009.snd
// sounds mostly through it. The volume of the slot lowers the music
static void CheckReverb(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/sound/tsm009.snd", context->content);
    static SND_Bank bank;
    if (!SND_Load(path, &bank)) {
        CHECK(false, "tsm009.snd: loaded");
        return;
    }
    SND_Synth* synth = SND_SynthCreate(&bank);
    if (synth != NULL) {
        int silent = RenderPeak(synth, 2.0f);
        SND_SynthPlaySequence(synth, 0);
        int music = RenderPeak(synth, 10.0f);
        SND_SynthStop(synth);
        int tail = RenderPeak(synth, 0.2f);
        RenderPeak(synth, 10.0f);
        int end = RenderPeak(synth, 1.0f);
        SND_SynthSetVolume(synth, 64);
        SND_SynthPlaySequence(synth, 0);
        int low = RenderPeak(synth, 10.0f);
        Test_Info("tsm009.snd: peak %d before, %d playing, %d stopped, %d at the end, %d at the volume 64", silent, music, tail,
            end, low);
        CHECK(silent <= 8, "tsm009.snd: silent before it plays (%d)", silent);
        CHECK(tail > 100, "tsm009.snd: reverb after the music (%d)", tail);
        CHECK(end <= 8, "tsm009.snd: the reverb dies away (%d)", end);
        CHECK(low > 0 && low < music / 2, "tsm009.snd: quieter with the volume of the slot (%d, %d at the full one)", low, music);
        SND_SynthDestroy(synth);
    }
    SND_Free(&bank);
}

// The limiter of the output raises the quiet sounds and keeps the peaks of the loud ones: the gains of a tone of 440 Hz
// measured in the effect of Microsoft that the PC version uses
static void CheckLimiter(void) {
    static const struct {
        float level, gain;  // dB
    } TONES[] = { { -60.0f, 26.02f }, { -36.0f, 18.67f }, { -18.0f, 11.01f }, { -6.0f, 5.74f }, { 6.0f, -6.0f } };
    enum { RATE = 48000 };
    float* samples = malloc(RATE * 2 * 2 * sizeof(float));
    for (int t = 0; samples != NULL && t < (int)(sizeof(TONES) / sizeof(TONES[0])); t++) {
        AudioLimiter* limiter = AudioLimiter_Create(RATE);
        if (limiter == NULL)
            break;
        float level = powf(10.0f, TONES[t].level / 20.0f);
        for (int i = 0; i < RATE * 2; i++)
            samples[i * 2] = samples[i * 2 + 1] = level * (float)sin(i * 2.0 * PI * 440.0 / RATE);
        AudioLimiter_Process(limiter, samples, RATE * 2);
        double sum = 0.0;
        for (int i = RATE * 2; i < RATE * 4; i++)
            sum += samples[i] * samples[i];
        float gain = (float)(10.0 * log10(sum / RATE)) - TONES[t].level;
        CHECK(fabsf(gain - TONES[t].gain) < 0.05f, "Limiter: %.2f dB at %.0f dB, expected %.2f", gain, TONES[t].level,
            TONES[t].gain);
        AudioLimiter_Destroy(limiter);
    }
    free(samples);
}

// The ambient sound of scene/03/dxms (AmbientControl and AmbientSource, the birds of amb021.snd) sounds in its cutscene 0
// next to the music (tsm009.snd), although the program starts both before it. Each source sounds by its distance to the
// camera, its hours and the weather: the birds sing by day, and not in the rain
static void CheckAmbientSound(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/dxms/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 0, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 0, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "dxms cutscene 0: opened");
        return;
    }
    const SCNCutscene* program = &player.program;
    bool ambient = false, music = false;
    for (uint32_t s = 0; s < program->soundCount; s++) {
        ambient |= program->sounds[s].ambient && program->sounds[s].command == 0x5DA8;
        music |= program->sounds[s].command == 0x1BA8;
    }
    CHECK(ambient && music, "dxms cutscene 0: ambient sound 0x5DA8 and music 0x1BA8");
    CHECK(program->sourceCount == 13, "dxms cutscene 0: %u sources of the ambient sound, expected 13", program->sourceCount);

    static const struct { int hour; float rain; const char* name; } listeners[] = {
        { 10, 0.0f, "10:00" }, { 10, 1.0f, "10:00 in the rain" }, { 22, 0.0f, "22:00" } };
    uint32_t sounding[3] = { 0 };
    for (uint32_t l = 0; l < 3; l++)
        for (float time = 0.0f; time < player.sequence.duration / AUTH_FRAME_RATE; time += 5.0f) {
            Camera3D camera = Scene3D_CurveCamera(player.sequence.camera, time, SCENE3D_FOVY);
            SCNCutscene_Listener listener = { .position = { camera.position.x, camera.position.y, camera.position.z },
                .forward = { camera.target.x - camera.position.x, 0.0f, camera.target.z - camera.position.z },
                .hour = listeners[l].hour, .clouds = listeners[l].rain, .rain = listeners[l].rain };
            int volumes[SCNCUTSCENE_SOURCES], pans[SCNCUTSCENE_SOURCES];
            SCNCutscene_SourcesAt(program, time * AUTH_FRAME_RATE, &listener, volumes, pans);
            char text[256] = "";
            for (int s = 0; s < SCNCUTSCENE_SOURCES; s++) {
                sounding[l] += volumes[s] > 0;
                if (volumes[s] > 0)
                    snprintf(text + strlen(text), sizeof(text) - strlen(text), " %d:%d(%d)", s + 1, volumes[s], pans[s]);
            }
            Test_Info("dxms cutscene 0 at %s, %.0f s:%s", listeners[l].name, time, text);
        }
    CHECK(sounding[0] > 0, "dxms cutscene 0: ambient sound by day");

    CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "dxms", &player.sequence, program);
    CutsceneMusic_Info info;
    CutsceneMusic_GetInfo(&info);
    if (IsAudioDeviceReady())
        CHECK(info.music == 2 && info.found == 2, "dxms cutscene 0: %u of %u music found, expected 2", info.found, info.music);
    SCNCutscene_Listener listener = { .hour = 10 };
    CutsceneMusic_SetListener(player.sequence.camera, &listener);
    for (float time = 0.0f; time <= 1.0f; time += 1.0f / 60.0f)
        CutsceneSounds_Update(time, true, time == 0.0f);
    CutsceneMusic_SetListener(NULL, NULL);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
}

// A cutscene that the program of scene/01/d000 loads (the file name and package of its SD_SEQUENCE reference): the
// characters that the program places in it (placed, count of them) have their model, and those that it attaches to a
// character of the cutscene stay near it
// Opens a cutscene that the program of a map loads by its name and folder (e.g. seqdata1.bin of D0W0), at the date of map
// (NULL for none)
static bool OpenMapSequence(const char* path, const char* name, const char* folder, const char* what, MapScene* map,
    AUTH_Sequence* sequence, CutscenePlayer* player, bool* ran) {
    MAPINFO_File file;
    SD_Data data;
    if (!MAPINFO_Load(path, &file)) {
        CHECK(false, "%s: mapinfo.bin", what);
        return false;
    }
    bool read = MapProgram_Read(path, &file, &data);
    MAPINFO_Free(&file);
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; read && i < data.count && reference == NULL; i++) {
        const SD_Reference* r = &data.references[i];
        if (r->kind == SD_SEQUENCE && TextIsEqual(TextToLower(r->name), name) && TextIsEqual(TextToUpper(r->folder), folder))
            reference = r;
    }
    char package[SD_NAME_SIZE], motionBank[1024];
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, sequence, package)) {
        CHECK(false, "%s: loaded by the program", what);
        if (read)
            SD_FreeData(&data);
        return false;
    }
    bool hasBank = MapProgram_SequenceMotionBank(path, &data, reference, motionBank, sizeof(motionBank));
    bool opened = CutscenePlayer_Open(player, sequence, path, reference->number, package, reference,
        hasBank ? motionBank : NULL, map, ran);
    SD_FreeData(&data);
    CHECK(opened, "%s: opened", what);
    return opened;
}

static bool OpenProgramSequence(const char* path, const char* name, const char* folder, const char* what,
    AUTH_Sequence* sequence, CutscenePlayer* player, bool* ran) {
    return OpenMapSequence(path, name, folder, what, NULL, sequence, player, ran);
}

// The kitten of the cutscene seqdata1.bin of CATA1 in scene/01/ju00 lies in its box and eats a dried fish
// (KCT_YOKOTAWARU_TABERU): a keyframe motion of the cats (type 20), with their own skeleton
static void CheckKitten(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/ju00/mapinfo.bin", context->content);
    const char* what = "ju00 seqdata1.bin of CATA1";
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!OpenProgramSequence(path, "seqdata1.bin", "CATA1", what, &sequence, &player, &ran))
        return;
    int32_t kitten = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "CATM") == 0 && player.characterModels[c].model >= 0)
            kitten = (int32_t)c;
    }
    const CutscenePlayer_Model* model = kitten >= 0 ? &player.models[player.characterModels[kitten].model] : NULL;
    CHECK(model != NULL && model->body, "%s: the kitten CATM with the body of a cat", what);
    if (model == NULL || !model->body) {
        CutscenePlayer_Close(&player);
        return;
    }
    // Lying: the torso low, the head down to the fish on the floor, the paws on the floor and the hind legs folded
    const MT5Pose_Body* body = &model->bodyNodes;
    uint32_t posed = 0, lying = 0;
    float headHigh = -INFINITY, pawHigh = -INFINITY, legLong = 0.0f;
    for (uint32_t frame = 520; frame < 560; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)kitten);
        if (!model->posed)
            continue;
        posed++;
        const Matrix* pose = model->pose;
        lying += pose[body->torso].m13 < 0.08f;
        headHigh = fmaxf(headHigh, pose[body->head].m13);
        for (int side = 0; side < 2; side++) {
            pawHigh = fmaxf(pawHigh, pose[body->arms[side][3]].m13);
            Vector3 thigh = { pose[body->legs[side][0]].m12, pose[body->legs[side][0]].m13, pose[body->legs[side][0]].m14 };
            Vector3 foot = { pose[body->legs[side][2]].m12, pose[body->legs[side][2]].m13, pose[body->legs[side][2]].m14 };
            legLong = fmaxf(legLong, Vector3Distance(thigh, foot));
        }
    }
    CHECK(posed == 40 && lying == 40, "%s: kitten posed %u/40, lying %u/40", what, posed, lying);
    CHECK(headHigh < 0.06f && pawHigh < 0.03f && legLong < 0.05f,
        "%s: head at most %.3f high, paws %.3f, hind legs %.3f long (folded: 0.066 stretched)", what, headHigh, pawHigh, legLong);
    Test_Info("%s: kitten head at most %.3f high, paws %.3f, hind legs %.3f", what, headHigh, pawHigh, legLong);
    CutscenePlayer_Close(&player);
}

// The pedals of the bicycles of scene/03/dxms (the node 1 of CHA1 and CHA2) turn with the feet of their riders, who
// repeat a turn of 35 frames: the program reads the frame of their motion (MotionFrame) to put the pedals back at their
// start each time that it starts again. In the cutscene 2, it stops them at the frame 211 to follow another rider
static void CheckPedals(const TestContext* context) {
    static const struct { int32_t cutscene; const char* bicycle; const char* rider; } bicycles[] = {
        { 1, "CHA1", "ETB1" }, { 2, "CHA1", "ETB1" }, { 3, "CHA1", "ETB4" }, { 4, "CHA1", "ETB2" }, { 4, "CHA2", "ETB5" },
    };
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/dxms/mapinfo.bin", context->content);
    for (int b = 0; b < (int)(sizeof(bicycles) / sizeof(bicycles[0])); b++) {
        AUTH_Sequence sequence;
        CutscenePlayer player;
        bool ran;
        if (!CutscenePlayer_LoadMapCutscene(path, bicycles[b].cutscene, &sequence) ||
            !CutscenePlayer_Open(&player, &sequence, path, bicycles[b].cutscene, NULL, NULL, NULL, NULL, &ran)) {
            CHECK(false, "dxms cutscene %d: opened", bicycles[b].cutscene);
            continue;
        }
        uint32_t bicycle, rider, turns = 0;
        memcpy(&bicycle, bicycles[b].bicycle, sizeof(bicycle));
        memcpy(&rider, bicycles[b].rider, sizeof(rider));
        for (uint32_t i = 0; i < player.sequence.commandCount; i++) {
            const AUTH_Command* command = &player.sequence.commands[i];
            if (command->opcode != AUTH_COMMAND_MOTION || Arg(command, 0) != rider || command->frame == 0)
                continue;
            for (uint32_t k = 0; k < 35 && command->frame + k < player.sequence.duration; k++) {
                if (bicycles[b].cutscene == 2 && command->frame + k == 211)
                    continue;
                SCNCutscene_Transform transform = { 0 };
                bool moved = SCNCutscene_NodeAt(&player.program, bicycle, 1, command->frame + k - SCNCUTSCENE_PROGRAM_DELAY,
                    &transform);
                CHECK(moved && transform.rotation[0] == -1875 * (int32_t)k, "dxms cutscene %d: pedals of %s at %d at the frame %u, "
                    "expected %d", bicycles[b].cutscene, bicycles[b].bicycle, transform.rotation[0], command->frame + k,
                    -1875 * (int32_t)k);
            }
            turns++;
        }
        CHECK(turns > 8, "dxms cutscene %d: %u turns of the pedals of %s", bicycles[b].cutscene, turns, bicycles[b].bicycle);
        CutscenePlayer_Close(&player);
    }
}

static Vector3 NodePosition(const Matrix* pose, int32_t node) {
    return (Vector3) { pose[node].m12, pose[node].m13, pose[node].m14 };
}

// When Ryo gets off the bus in scene/03/mend, his right hand, with the bag BAG0, is on his shoulder: the program plays the
// motion 657 of the left arm mirrored on the right one (PartMotion, last argument)
static void CheckMirroredPart(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/mend/mapinfo.bin", context->content);
    const char* what = "mend seqdataB.bin of BUSAUTH";
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!OpenProgramSequence(path, "seqdatab.bin", "BUSAUTH", what, &sequence, &player, &ran))
        return;
    int32_t ryo = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "AKIR") == 0 && player.characterModels[c].model >= 0)
            ryo = (int32_t)c;
    }
    const CutscenePlayer_Model* model = ryo >= 0 ? &player.models[player.characterModels[ryo].model] : NULL;
    CHECK(model != NULL && model->body, "%s: Ryo", what);
    if (model != NULL && model->body) {
        player.time = 108.0f / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
        float shoulder = NodePosition(model->pose, model->bodyNodes.arms[1][1]).y;
        float right = NodePosition(model->pose, model->bodyNodes.arms[1][3]).y;
        float left = NodePosition(model->pose, model->bodyNodes.arms[0][3]).y;
        CHECK(fabsf(right - shoulder) < 0.2f && left < shoulder - 0.4f, "%s: hands at %.3f and %.3f, shoulder at %.3f", what,
            left, right, shoulder);
        Test_Info("%s: right hand at %.3f, left one at %.3f, shoulder at %.3f", what, right, left, shoulder);
    }
    CutscenePlayer_Close(&player);
}

// At the end of the cutscene 5 of scene/03/dxms, Ryo turns to his right with the turn to the left AKI_AKI_WALK090_L
// mirrored (last argument of the command at the frame 1072), and goes on walking from where it leaves him at 1090
static void CheckMirroredTurn(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/dxms/mapinfo.bin", context->content);
    const char* what = "dxms cutscene 4";
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 4, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 4, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "%s: opened", what);
        return;
    }
    int32_t ryo = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "AKIR") == 0 && player.characterModels[c].model >= 0)
            ryo = (int32_t)c;
    }
    const CutscenePlayer_Model* model = ryo >= 0 ? &player.models[player.characterModels[ryo].model] : NULL;
    const MOTN_Motion* turn = CutsceneMotions_Find(&player, 0x25C);
    MOTN_Motion mirrored;
    CHECK(model != NULL && model->body && turn != NULL, "%s: Ryo and his turn", what);
    if (model == NULL || !model->body || turn == NULL || !MT5Pose_Mirror(turn, &mirrored)) {
        CHECK(false, "%s: turn mirrored", what);
        CutscenePlayer_Close(&player);
        return;
    }

    // The body goes where it would go seen in a mirror, its left and right changed
    const MT5Mesh* mesh = &model->model.mesh;
    const MT5Pose_Body* body = &model->bodyNodes;
    Matrix* straight = malloc(mesh->nodeCount * sizeof(Matrix));
    Matrix* other = malloc(mesh->nodeCount * sizeof(Matrix));
    float worst = 0.0f;
    for (uint32_t frame = 0; straight != NULL && other != NULL && frame <= turn->frames; frame++) {
        CHECK(MT5Pose_Compute(mesh, body, turn, (float)frame, straight) &&
            MT5Pose_Compute(mesh, body, &mirrored, (float)frame, other), "%s: turn at %u", what, frame);
        int32_t pairs[][2] = {
            { body->torso, body->torso }, { body->head, body->head },
            { body->legs[0][0], body->legs[1][0] }, { body->legs[0][1], body->legs[1][1] }, { body->legs[0][2], body->legs[1][2] },
            { body->arms[0][1], body->arms[1][1] }, { body->arms[0][2], body->arms[1][2] }, { body->arms[0][3], body->arms[1][3] },
        };
        for (size_t i = 0; i < 2 * sizeof(pairs) / sizeof(pairs[0]); i++) {
            const int32_t* pair = pairs[i / 2];
            Vector3 expected = NodePosition(straight, pair[i % 2]);
            expected.x = -expected.x;
            worst = fmaxf(worst, Vector3Distance(expected, NodePosition(other, pair[1 - i % 2])));
        }
    }
    CHECK(worst < 0.02f, "%s: joints of the turn at %.3f of their mirror image", what, worst);

    // AKI_AKI_WALK090_R has the data of AKI_AKI_WALK090_L and the attribute of the motions that are played mirrored. The
    // walk 0x2DF also has it, but the commands ignore it
    MOTN_Bank bank;
    MOTN_Motion right;
    snprintf(path, sizeof(path), "%s/motion/motion.bin", context->content);
    bool loaded = MOTN_Load(path, &bank);
    bool read = loaded && MT5Pose_ReadMotion(&bank, (uint32_t)MOTN_FindMotion(&bank, 0x260), &right);
    CHECK(read && right.mirrored && !turn->mirrored, "%s: attribute of the mirrored motions", what);
    for (uint32_t frame = 0; read && straight != NULL && other != NULL && frame <= right.frames; frame++) {
        MT5Pose_Compute(mesh, body, &right, (float)frame, straight);
        MT5Pose_Compute(mesh, body, &mirrored, (float)frame, other);
        CHECK(memcmp(straight, other, mesh->nodeCount * sizeof(Matrix)) == 0, "%s: turn to the right at %u", what, frame);
    }
    for (uint32_t i = 0; i < player.sequence.commandCount; i++) {
        const AUTH_Command* command = &player.sequence.commands[i];
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 1) == 0x2DF) {
            const MOTN_Motion* walk = CutsceneMotions_FindOfCommand(&player, command);
            CHECK(walk != NULL && walk->mirrored && walk != CutsceneMotions_Find(&player, 0x2DF), "%s: walk at %u", what,
                command->frame);
        }
    }
    if (read)
        MOTN_FreeMotion(&right);
    if (loaded)
        MOTN_Free(&bank);
    free(straight);
    free(other);
    MOTN_FreeMotion(&mirrored);

    // Where his body is before and after the jump of his curves to his next walk
    Vector3 places[2];
    for (int i = 0; i < 2; i++) {
        player.time = (1089.5f + i * 0.5f) / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
        places[i] = Vector3Transform(NodePosition(model->pose, body->torso), CutscenePose_CharacterTransform(&player, (uint32_t)ryo));
    }
    float jump = Vector3Distance(places[0], places[1]);
    CHECK(jump < 0.2f, "%s: Ryo jumps %.3f at the end of his turn", what, jump);
    Test_Info("%s: turn mirrored within %.4f, Ryo moves %.3f at its end", what, worst, jump);
    CutscenePlayer_Close(&player);
}

// The dog DOG_ of the cutscene 5 of scene/03/dxms walks: the program plays on it DOG_DOG_WALK3_LP (PlayMotion 0xEA05, of
// the MOTN of xmas.pks) at 0.4 times its speed, without any motion command; its model DG1_M has no shoulders
static void CheckWalkingDog(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/03/dxms/mapinfo.bin", context->content);
    const char* what = "dxms cutscene 4";
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 4, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 4, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "%s: opened", what);
        return;
    }
    int32_t dog = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (strcmp(player.sequence.characters[c].id, "DOG_") == 0 && player.characterModels[c].model >= 0)
            dog = (int32_t)c;
    }
    const CutscenePlayer_Model* model = dog >= 0 ? &player.models[player.characterModels[dog].model] : NULL;
    CHECK(model != NULL && model->body, "%s: the dog DOG_ with the body of a dog", what);
    if (model == NULL || !model->body) {
        CutscenePlayer_Close(&player);
        return;
    }
    // The front paws move along the body (the motion lasts 31 frames, 78 frames of the cutscene at 0.4)
    const MT5Pose_Body* body = &model->bodyNodes;
    uint32_t posed = 0;
    float least = INFINITY, most = -INFINITY;
    for (uint32_t frame = 400; frame < 480; frame += 4) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)dog);
        if (!model->posed)
            continue;
        posed++;
        const Matrix* pose = model->pose;
        Vector3 paw = Vector3Subtract((Vector3) { pose[body->arms[0][3]].m12, pose[body->arms[0][3]].m13, pose[body->arms[0][3]].m14 },
            (Vector3) { pose[body->torso].m12, pose[body->torso].m13, pose[body->torso].m14 });
        float along = Vector3Length((Vector3) { paw.x, 0.0f, paw.z });
        least = fminf(least, along);
        most = fmaxf(most, along);
    }
    CHECK(posed == 20 && most - least > 0.03f, "%s: dog posed %u/20, front paw from %.3f to %.3f of the torso", what, posed,
        least, most);
    Test_Info("%s: front paw of the dog from %.3f to %.3f of the torso", what, least, most);
    CutscenePlayer_Close(&player);
}

// The models that the programs give to the characters (CharacterImage): the hawk of the cutscene 1 of scene/01/op02 is
// KAKU from the frame 152 to 281, and the man ETC1 of the cutscene 1 of scene/03/dxms Santa Claus at Christmas. The
// program of scene/01/jomo creates the letter of its cutscene 18 and its envelope (ItemModel), which no script declares
static void CheckImages(const TestContext* context) {
    static const struct {
        const char* map;
        int         cutscene;
        const char* character;
        WEATHER_Date date;
        uint32_t    frame;
        const char* model;
    } images[] = {
        { "01/op02", 1, "HAWK", { 1986, 12, 3, 0, 0 }, 100, "TAK02M7G" },
        { "01/op02", 1, "HAWK", { 1986, 12, 3, 0, 0 }, 200, "TAK02M8G" },
        { "01/op02", 1, "HAWK", { 1986, 12, 3, 0, 0 }, 300, "TAK02M7G" },
        { "03/dxms", 1, "ETC1", { 1986, 12, 3, 0, 0 }, 0, "SCA_L" },
        { "03/dxms", 1, "ETC1", { 1986, 12, 20, 0, 0 }, 0, "SNT_L" },
        { "01/jomo", 18, "MAIL", { 1986, 12, 3, 0, 0 }, 720, "MALS501G" },
        { "01/jomo", 18, "TTMI", { 1986, 12, 3, 0, 0 }, 720, "TTMS246G" },
    };
    for (uint32_t i = 0; i < sizeof(images) / sizeof(images[0]); i++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/scene/%s/mapinfo.bin", context->content, images[i].map);
        MAPINFO_File file;
        MapScene_Options options = { .date = true, .hour = 1 };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            CHECK(false, "%s: map loaded", images[i].map);
            continue;
        }
        MapSceneDate_Set(&scene, images[i].date);
        WaitDate();
        AUTH_Sequence sequence;
        CutscenePlayer player;
        bool ran;
        if (!CutscenePlayer_LoadMapCutscene(path, images[i].cutscene, &sequence) ||
            !CutscenePlayer_Open(&player, &sequence, path, images[i].cutscene, NULL, NULL, NULL, &scene, &ran)) {
            CHECK(false, "%s: cutscene %d opened", images[i].map, images[i].cutscene);
            MapScene_Free(&scene);
            continue;
        }
        player.time = images[i].frame / AUTH_FRAME_RATE;
        CutsceneModels_Update(&player);
        const char* model = "";
        for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
            if (strcmp(player.sequence.characters[c].id, images[i].character) == 0 && player.characterModels[c].model >= 0)
                model = GetFileNameWithoutExt(player.models[player.characterModels[c].model].path);
        }
        CHECK(Text_EqualsIgnoreCase(model, images[i].model), "%s, frame %u, %d December: %s is %s, expected %s", images[i].map,
            images[i].frame, images[i].date.day, images[i].character, model, images[i].model);
        CutscenePlayer_Close(&player);
        MapScene_Free(&scene);
    }
}

// The doors that move in the cutscenes of the house (jomo): characters that the program creates (dor0 to dor9), with the
// model of the door of a record of the door table, at its place in the table. The program doesn't play the cutscenes 38
// and 39 of scene/03/jomo: their doors are told by their place
static void CheckDoors(const TestContext* context) {
    static const struct {
        const char* map;
        int         cutscene;
        const char* character;
        uint32_t    record;
        const char* model;
    } doors[] = { { "scene/01/jomo", 35, "dor0", 11, "DR01_015" }, { "scene/02/jomo", 40, "dor0", 11, "DR01_015" },
        { "scene/03/jomo", 41, "dor0", 11, "DR01_015" }, { "scene/03/jomo", 38, "dor0", 11, "DR01_015" },
        { "scene/03/jomo", 39, "dor4", 2, "DR15_026" } };
    for (uint32_t d = 0; d < sizeof(doors) / sizeof(doors[0]); d++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s/mapinfo.bin", context->content, doors[d].map);
        AUTH_Sequence sequence;
        CutscenePlayer player;
        MAPINFO_File mapinfo;
        bool ran;
        if (!CutscenePlayer_LoadMapCutscene(path, doors[d].cutscene, &sequence) ||
            !CutscenePlayer_Open(&player, &sequence, path, doors[d].cutscene, NULL, NULL, NULL, NULL, &ran)) {
            CHECK(false, "%s: cutscene %d opened", doors[d].map, doors[d].cutscene);
            continue;
        }
        uint32_t c = 0;
        while (c < player.sequence.characterCount && strcmp(player.sequence.characters[c].id, doors[d].character) != 0)
            c++;
        const SCNCutscene_Image* image = c < player.sequence.characterCount ?
            SCNCutscene_ImageAt(&player.program, player.sequence.characters[c].idValue, 0) : NULL;
        CHECK(image != NULL && image->door, "%s cutscene %d: %s is a door", doors[d].map, doors[d].cutscene, doors[d].character);
        if (image != NULL && image->door) {
            CHECK(image->record == doors[d].record && strcmp(image->name, doors[d].model) == 0,
                "%s cutscene %d: %s is %s of the record %u, expected %s of %u", doors[d].map, doors[d].cutscene,
                doors[d].character, image->name, image->record, doors[d].model, doors[d].record);
            CHECK(player.characterModels[c].model >= 0, "%s cutscene %d: model %s of %s loaded", doors[d].map, doors[d].cutscene,
                image->name, doors[d].character);
            bool loaded = MAPINFO_Load(path, &mapinfo);
            for (uint32_t i = 0; loaded && i < mapinfo.doorCount; i++) {
                const MAPINFO_Door* door = &mapinfo.doors[i];
                if (door->record != (int32_t)image->record)
                    continue;
                player.time = 0.0f;
                Matrix transform = CutscenePose_CharacterTransform(&player, c);
                float distance = hypotf(transform.m12 - door->position[0], transform.m14 - door->position[2]);
                printf("  %s cutscene %d: %s is %s of the record %u, scale %g %g %g, %.3f m from its place\n", doors[d].map,
                    doors[d].cutscene, doors[d].character, image->name, image->record, door->scale[0], door->scale[1],
                    door->scale[2], distance);
                CHECK(distance < 0.1f, "%s cutscene %d: %s at %g m from its place", doors[d].map, doors[d].cutscene,
                    doors[d].character, distance);
            }
            if (loaded)
                MAPINFO_Free(&mapinfo);
        }
        CutscenePlayer_Close(&player);
    }
}

// The two quilts of the bed of Ryo in scene/01/jomo, both hidden by their script (Flags without DISP): FUT2, of the made
// bed, is in the lists of the rooms of the program, and FUT1 is a prop of the scene where he wakes up, not drawn in the
// cutscenes that don't show it, e.g. 16 (Ryo lies dressed on the bed, and the program puts FUT2 under the ground)
static void CheckProps(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/jomo/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, 16, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, 16, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "jomo: cutscene 16 opened");
        return;
    }
    // The furniture of the list of the room (the clock TOKE) stays
    static const struct {
        const char* id;
        bool        hidden;
    } characters[] = { { "FUT1", true }, { "FUT2", false }, { "TOKE", false } };
    for (uint32_t i = 0; i < sizeof(characters) / sizeof(characters[0]); i++) {
        CHRT_Character character = { .flags = true };
        snprintf(character.id, sizeof(character.id), "%s", characters[i].id);
        CHECK(CutscenePose_MapCharacterHidden(&player, &character) == characters[i].hidden, "jomo cutscene 16: %s %s",
            characters[i].id, characters[i].hidden ? "hidden" : "not hidden");
        character.display = true;
        CHECK(!CutscenePose_MapCharacterHidden(&player, &character), "jomo cutscene 16: %s drawn if its script shows it",
            characters[i].id);
    }
    float position[3] = { 0 }, angle[3] = { 0 };
    uint32_t quilt;
    memcpy(&quilt, "FUT2", 4);
    CHECK(SCNCutscene_PlaceAt(&player.program, quilt, 0, position, angle) && position[1] == -10.0f,
        "jomo cutscene 16: FUT2 at y %g, expected -10", position[1]);
    CutscenePlayer_Close(&player);
}

static Vector3 ChannelPosition(const MOTN_Motion* motion, uint32_t bone, float frame, bool* found) {
    float values[3] = { 0 };
    *found = false;
    for (int axis = 0; axis < 3; axis++) {
        const MOTN_Channel* channel = MOTN_FindChannel(motion, bone, (MOTN_Axis)(MOTN_POSITION_X + axis));
        if (channel != NULL) {
            values[axis] = MOTN_ChannelValue(channel, frame);
            *found = true;
        }
    }
    return (Vector3) { values[0], values[1], values[2] };
}

// Every motion of a dog or a cat in a MOTN file poses its model: the feet and the paws end at the positions of the
// motion when they are within reach (bones 8 and 14 the hind feet, 35 and 41 the front paws, numbered as in the
// skeleton of the type, whose first hind leg is on the +Z side of the dogs and on the -Z side of the cats)
static void CheckAnimalMotions(const TestContext* context, const char* motions, const char* package, const char* modelName,
    uint32_t type) {
    char path[1024];
    const char* what = TextFormat("%s on %s", motions, modelName);
    char title[128];
    snprintf(title, sizeof(title), "%s", what);
    MT5Render_Model model = { 0 };
    MT5Pose_Body body;
    bool loaded, isBody = false;
    IPAC_FileList files = { 0 };
    if (package != NULL) {
        // The first model of the package with a whole body (the packages of the dogs also have one without paws)
        snprintf(path, sizeof(path), "%s/scene/01/%s", context->content, package);
        loaded = false;
        if (PKS_LoadFiles(path, &files)) {
            for (uint32_t i = 0; i < files.count && !isBody; i++) {
                if (strcmp(files.files[i].type, "CHRM") != 0 || !MT5Render_LoadPackedModel(&files.files[i], &files, &model))
                    continue;
                isBody = MT5Pose_FindBody(&model.mesh, &body);
                if (isBody)
                    snprintf(title, sizeof(title), "%s on %s", motions, files.files[i].filename);
                else
                    MT5Render_FreeModel(&model);
            }
            loaded = isBody;
        }
    }
    else {
        snprintf(path, sizeof(path), "%s/scene/01/%s", context->content, modelName);
        loaded = MT5Render_LoadModel(path, &model);
        isBody = loaded && MT5Pose_FindBody(&model.mesh, &body);
    }
    IPAC_FreeFiles(&files);
    CHECK(isBody && body.neck >= 0 && body.hips[0] >= 0 && body.hips[1] >= 0 && body.tail[2] >= 0,
        "%s: the model has the body of an animal", title);
    MOTN_Bank bank;
    snprintf(path, sizeof(path), "%s/%s", context->content, motions);
    if (!isBody || !MOTN_Load(path, &bank)) {
        CHECK(isBody, "%s: motions", title);
        if (loaded)
            MT5Render_FreeModel(&model);
        return;
    }
    Matrix* world = malloc((model.mesh.nodeCount + 1) * sizeof(Matrix));
    // The ends of the legs: the hind feet of the body (legs, +Z side first) and the front paws (arms, -Z side first)
    const uint32_t ends[4] = { type == 18 ? 8u : 14u, type == 18 ? 14u : 8u, 35, 41 };
    int32_t nodes[4] = { body.legs[0][2], body.legs[1][2], body.arms[0][3], body.arms[1][3] };
    uint32_t count = 0, posed = 0, reached = 0, targets = 0;
    float worst = 0.0f;
    for (uint32_t m = 0; m < bank.count && world != NULL; m++) {
        MOTN_Motion motion;
        if (!MOTN_ReadMotion(&bank, m, &motion))
            continue;
        if (motion.type == type && motion.kind == MOTN_KEYFRAME) {
            count++;
            bool all = MT5Pose_CanPose(&motion);
            for (int k = 0; k <= 4 && all; k++) {
                float frame = motion.frames * k / 4.0f;
                all = MT5Pose_Compute(&model.mesh, &body, &motion, frame, world);
                for (int e = 0; e < 4 && all; e++) {
                    bool found;
                    Vector3 target = ChannelPosition(&motion, ends[e], frame, &found);
                    if (!found)
                        continue;
                    float distance = Vector3Distance(target, (Vector3) { world[nodes[e]].m12, world[nodes[e]].m13, world[nodes[e]].m14 });
                    targets++;
                    reached += distance < 0.005f;
                    worst = fmaxf(worst, distance);
                }
            }
            posed += all;
        }
        MOTN_FreeMotion(&motion);
    }
    free(world);
    MOTN_Free(&bank);
    MT5Render_FreeModel(&model);
    // Out of reach, the leg points to its target: a few feet stop short
    CHECK(count > 0 && posed == count && reached >= targets * 9 / 10, "%s: %u/%u motions posed, %u/%u ends of the legs at their "
        "target (at most %.3f away)", title, posed, count, reached, targets, worst);
    Test_Info("%s: %u motions posed, %u/%u ends of the legs at their target (at most %.3f away)", title, posed, reached,
        targets, worst);
}

static void CheckD000(const TestContext* context, const char* name, const char* folder, const char* const* placed,
    int count) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    const char* title = TextFormat("d000 %s of %s", name, folder);
    char what[128];
    snprintf(what, sizeof(what), "%s", title);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!OpenProgramSequence(path, name, folder, what, &sequence, &player, &ran))
        return;
    CHECK(ran && player.program.found, "%s: played by the program", what);
    for (int p = 0; p < count; p++) {
        bool found = false;
        for (uint32_t i = 0; i < player.placedCount && !found; i++)
            found = memcmp(&player.placed[i].idValue, placed[p], 4) == 0 && player.placed[i].model >= 0;
        CHECK(found, "%s: %s placed by the program, with its model", what, placed[p]);
    }
    // The attached ones near the bone of the pose of the character that holds them: its hands (bones 11 and 12 left, 17
    // and 18 right) or its head (4 to 6)
    uint32_t attached = 0, far = 0;
    float farthest = 0.0f;
    for (uint32_t frame = 0; frame < player.sequence.duration; frame += 10) {
        player.time = frame / AUTH_FRAME_RATE;
        for (uint32_t i = 0; i < player.placedCount; i++) {
            const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player.program, player.placed[i].idValue, frame);
            int parent = -1;
            for (uint32_t c = 0; attach != NULL && attach->parent != 0 && c < player.sequence.characterCount; c++) {
                if (player.sequence.characters[c].idValue == attach->parent && player.characterModels[c].model >= 0)
                    parent = (int)c;
            }
            Matrix transform;
            if (parent < 0 || !CutscenePose_ProgramTransform(&player, &player.placed[i], &transform))
                continue;
            const CutscenePlayer_Model* model = &player.models[player.characterModels[parent].model];
            int bone = attach->node;
            int node = !model->body || model->pose == NULL ? -1 : bone == 11 || bone == 12 ? model->bodyNodes.arms[0][3] :
                bone == 17 || bone == 18 ? model->bodyNodes.arms[1][3] : bone >= 4 && bone <= 6 ? model->bodyNodes.head : -1;
            if (node < 0)
                continue;
            Matrix holder = MatrixMultiply(model->pose[node], CutscenePose_CharacterTransform(&player, (uint32_t)parent));
            float distance = Vector3Distance((Vector3) { transform.m12, transform.m13, transform.m14 },
                (Vector3) { holder.m12, holder.m13, holder.m14 });
            farthest = fmaxf(farthest, distance);
            far += !(distance < 0.5f);
            attached++;
        }
    }
    CHECK(far == 0, "%s: %u attached poses, %u farther than 0.5 from the bone that holds them", what, attached, far);
    uint32_t poses = CheckPoses(&player, what);
    Test_Info("%s: %u frames, %u placed, %u attached poses (at most %.2f from the bone), %u poses", what,
        sequence.duration, player.placedCount, attached, farthest, poses);
    CutscenePlayer_Close(&player);
}

// Wang Guang Ji has no detailed face: in the cutscene seqdata7.bin of DJHN_07 of scene/01/d000 his voices open and close
// the jaw of his body (KHI_L.chrm), which is closed again at the end
static void CheckJaws(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    const char* what = "d000 seqdata7.bin of DJHN_07";
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!OpenProgramSequence(path, "seqdata7.bin", "DJHN_07", what, &sequence, &player, &ran))
        return;
    CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "d000", &player.sequence, player.program.found ? &player.program : NULL);
    int32_t wang = -1, ryo = -1;
    for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
        if (memcmp(&player.sequence.characters[c].idValue, "YKHI", 4) == 0)
            wang = (int32_t)c;
        if (memcmp(&player.sequence.characters[c].idValue, "AKIR", 4) == 0)
            ryo = (int32_t)c;
    }
    CHECK(wang >= 0 && player.faces[wang].jawCount > 0 && !player.faces[wang].loaded, "%s: jaws of the body of YKHI", what);
    CHECK(ryo >= 0 && player.faces[ryo].loaded && player.faces[ryo].jawCount == 0, "%s: detailed face of AKIR, no jaws", what);
    uint32_t open = 0, moved = 0, changes = 0;
    float last = 0.0f;
    for (uint32_t frame = 0; wang >= 0 && player.faces[wang].jawCount > 0 && frame <= player.sequence.duration; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        const MT5Mesh_Replaced* replaced = NULL;
        uint32_t count = CutsceneFaces_Jaw(&player, (uint32_t)wang, &replaced, 0);
        float jaw = player.faces[wang].jawOpen;
        open += jaw > 0.99f;
        moved += count == 1 && replaced != NULL && replaced[0].node == player.faces[wang].jaw;
        changes += (jaw > 0.5f) != (last > 0.5f);
        last = jaw;
    }
    CHECK(open > 20 && changes > 20 && moved > open, "%s: YKHI jaw open at %u frames, %u changes, moved at %u", what, open,
        changes, moved);
    CHECK(last == 0.0f, "%s: YKHI jaw closed at the end (%.2f open)", what, last);
    Test_Info("%s: YKHI jaw open at %u of %u frames, %u changes, moved at %u", what, open, sequence.duration, changes, moved);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
}

// Counts the changes of the subtitle of a cutscene of scene/01/op00, frame by frame, and finds a text
static uint32_t CountSubtitles(const TestContext* context, uint32_t cutscene, const char* find, uint32_t* start, uint32_t* end,
    bool* foundRyo) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    AUTH_Sequence sequence;
    CutscenePlayer player;
    bool ran;
    if (!CutscenePlayer_LoadMapCutscene(path, cutscene, &sequence) ||
        !CutscenePlayer_Open(&player, &sequence, path, (int)cutscene, NULL, NULL, NULL, NULL, &ran)) {
        CHECK(false, "op00 cutscene %u: opened for its subtitles", cutscene);
        return 0;
    }
    CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, "op00", &player.sequence, NULL);
    uint32_t count = 0;
    const char* last = NULL;
    *start = *end = 0;
    for (uint32_t frame = 0; frame <= player.sequence.duration; frame++) {
        bool ryo = false;
        const char* text = CutsceneSubtitles_At(&player, frame / AUTH_FRAME_RATE, &ryo);
        if (text != last && last != NULL && strcmp(last, find) == 0)
            *end = frame;
        if (text != last && text != NULL) {
            count++;
            Test_Info("op00 cutscene %u, frame %u: %s%s", cutscene, frame, ryo ? "Ryo: " : "", text);
            if (strcmp(text, find) == 0) {
                *start = frame;
                *foundRyo = ryo;
            }
        }
        last = text;
    }
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
    return count;
}

// The subtitles of the cutscenes: the lines of a text, its image with the fonts of the game, and the time it is shown
static void CheckSubtitles(const TestContext* context) {
    CutsceneSubtitles_Layout layout;
    CutsceneSubtitles_LayOut("No=@ Father!\xA1\xF5NO!!!", &layout);
    CHECK_EQ(layout.lineCount, 2, "subtitle: lines");
    CHECK_EQ(layout.lengths[0], 12, "subtitle: columns of the first line");
    CHECK_EQ(layout.lengths[1], 5, "subtitle: columns of the second line");
    CutsceneSubtitles_LayOut("You have managed to learn it rather quickly I see=@", &layout);
    CHECK_EQ(layout.lengths[0], 45, "subtitle: columns of a line too long");
    CHECK_EQ(layout.lengths[1], 6, "subtitle: the rest of a line too long");
    CutsceneSubtitles_LayOut("\xA4\xA2" "A", &layout);
    CHECK(layout.codes[0][0] == 0x2422 && layout.codes[0][1] == 0 && layout.codes[0][2] == 'A', "subtitle: a kana takes two columns");

    char path[1024];
    snprintf(path, sizeof(path), "%s/misc/dc_kana.fon", context->content);
    FON_Font kana, kanji = { 0 };
    if (!FON_Load(path, &kana)) {
        CHECK(false, "subtitle: dc_kana.fon");
        return;
    }
    static uint16_t pixels[CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT];
    CutsceneSubtitles_LayOut("I", &layout);
    for (int ryo = 0; ryo < 2; ryo++) {
        CutsceneSubtitles_Render(&layout, &kana, &kanji, ryo != 0, pixels);
        uint32_t ink = 0, text = 0, border = 0;
        for (uint32_t y = 0; y < kana.height; y++) {
            for (uint32_t x = 0; x < kana.width; x++)
                ink += FON_Pixel(&kana, 'I', x, y);
        }
        for (uint32_t i = 0; i < CUTSCENESUBTITLES_WIDTH * CUTSCENESUBTITLES_HEIGHT; i++) {
            text += pixels[i] == 0xFDDD;
            border += pixels[i] >> 12 != 0 && (pixels[i] & 0xFFF) == (ryo ? 0x007 : 0x631);
        }
        CHECK_EQ(text, ink, "subtitle: pixels of the text");
        CHECK(border > ink, "subtitle: %u pixels of the border", border);
    }
    FON_Free(&kana);

    uint32_t start, end;
    bool ryo = false;
    CHECK_EQ(CountSubtitles(context, 21, "No=@ Father!=@ NO!!!", &start, &end, &ryo), 7, "op00 cutscene 21: subtitles");
    CHECK(start == 1327 && ryo, "op00 cutscene 21: subtitle of Ryo at the frame %u, expected 1327", start);
    CHECK_EQ(CountSubtitles(context, 5, "Now then=@", &start, &end, &ryo), 2, "op00 cutscene 5: subtitles");
    CHECK(start == 32 && end > start && end < 120 && !ryo, "op00 cutscene 5: subtitle of Lan Di at the frames %u to %u", start, end);
}

// The two cutscenes of the sailors of scene/01/d000, loaded by their number in the package (DRAUTH without file): they are
// played by their own functions, one after the other, and not by that of seqdata1.bin of YQ14, which plays the same slot
static void CheckPackageNumbers(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    static const char* const files[] = { "seqdata1.bin", "seqdata2.bin" };
    for (int n = 0; n < 2; n++) {
        AUTH_Sequence sequence;
        CutscenePlayer player;
        bool ran;
        if (!OpenProgramSequence(path, files[n], "DRAUTH", "d000 DRAUTH", &sequence, &player, &ran))
            continue;
        CHECK(ran && player.program.found, "d000 %s of DRAUTH: played by the program", files[n]);
        if (n == 0)
            CHECK(player.program.next == 1 && strcmp(player.nextFile, files[1]) == 0 && strcmp(player.nextFolder, "DRAUTH") == 0,
                "d000 %s of DRAUTH: then %d, %s of %s", files[n], player.program.next, player.nextFile, player.nextFolder);
        else
            CHECK(player.program.previous == 0, "d000 %s of DRAUTH: after %d", files[n], player.program.previous);
        CutscenePlayer_Close(&player);
    }
}

// The map of the cutscenes played by functions that the program starts later, whose paths don't load it: the ground MAPN of
// scene/01/jd00, loaded by the entry point after its first frame, and the practice with Chen of scene/03/mend, with the
// map of the cutscene before it. And that which the path loads itself (seqdata2.bin of M0W0), from the slot 0
static void CheckLoadedMaps(const TestContext* context) {
    // The hour at which the game plays some cutscenes (the index of the cutscenes): from 19:00 on (the first hour of the
    // view after it), set by the path (GBTM of mfsy, 23:30 in the battle of mfbt, which starts at the 22:00 set by mfsy),
    // or any
    SD_Reference night = { .kind = SD_SEQUENCE, .name = "seqdata0.bin", .folder = "NIGHT" };
    SD_Reference sunset = { .kind = SD_SEQUENCE, .name = "seqdata0.bin", .folder = "GBTM" };
    SD_Reference battle = { .kind = SD_SEQUENCE, .name = "seqdata0.bin", .folder = "tery" };
    SD_Reference day = { .kind = SD_SEQUENCE, .name = "seqdata1.bin", .folder = "D0W0" };
    SD_Reference evening = { .kind = SD_SEQUENCE, .name = "seqdata3.bin", .folder = "YORU" };
    CHECK(MapProgram_CutsceneHour("content/scene/02/mksg/mapinfo.bin", -1, &night) == 19 * 60 + 30 &&
        MapProgram_CutsceneHour("content/scene/01/d000/mapinfo.bin", -1, &evening) == 19 * 60 + 30 &&
        MapProgram_CutsceneHour("content/scene/02/mfsy/mapinfo.bin", -1, &(SD_Reference){ .kind = SD_SEQUENCE,
            .name = "SEQDATA4.BIN", .folder = "NIGHT" }) == 19 * 60 + 30 &&
        MapProgram_CutsceneHour("content/scene/03/mfsy/mapinfo.bin", -1, &sunset) == 17 * 60 &&
        MapProgram_CutsceneHour("content/scene/03/mfbt/mapinfo.bin", -1, &battle) == 23 * 60 + 30 &&
        MapProgram_CutsceneHour("content/scene/01/d000/mapinfo.bin", -1, &day) == -1 &&
        MapProgram_CutsceneHour("content/scene/03/mfbt/mapinfo.bin", -1, NULL) == -1, "hours of the cutscenes");
    static const struct {
        const char* map;
        const char* name;
        const char* folder;
        const char* package;
        const char* model;
        int         slot;
    } cutscenes[] = { { "01/jd00", "seqdata2.bin", "JDYA", "mapn", "MAP08", 8 }, { "01/jd00", "seqdata4.bin", "EVSN", "mapn", "MAP10", 9 },
        { "03/mend", "seqdata2.bin", "M0W0", "map", "MAP01", 0 }, { "03/mend", "seqdata3.bin", "M0W0", "map", "MAP01", 0 },
        { "03/mend", "seqdata9.bin", "M0W0", "map", "MAP12", 8 } };
    for (int n = 0; n < 5; n++) {
        char path[1024], what[64];
        snprintf(path, sizeof(path), "%s/scene/%s/mapinfo.bin", context->content, cutscenes[n].map);
        snprintf(what, sizeof(what), "%s %s of %s", cutscenes[n].map, cutscenes[n].name, cutscenes[n].folder);
        MAPINFO_File file;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
            Test_Info("No %s", path);
            continue;
        }
        MapScene_Options options = { .lights = true, .date = true, .sky = true, .weather = true };
        MapScene scene;
        if (!MapScene_Load(&scene, path, &file, &options)) {
            CHECK(false, "%s: map loaded", what);
            continue;
        }
        AUTH_Sequence sequence;
        CutscenePlayer player;
        bool ran;
        if (OpenMapSequence(path, cutscenes[n].name, cutscenes[n].folder, what, &scene, &sequence, &player, &ran)) {
            SCNMap_State state;
            int slot = -2;
            if (ran && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state))
                slot = SCNMap_SlotOf(&player.mapSetup, &state, SCNMap_FindPackage(&player.mapSetup, cutscenes[n].package),
                    cutscenes[n].model);
            CHECK(slot == cutscenes[n].slot, "%s: %s of %s in the slot %d", what, cutscenes[n].model, cutscenes[n].package, slot);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

void Test_CutscenePlayer(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    if (!FS_FileExists(path)) {
        Test_Info("No scene/01/op00/mapinfo.bin");
        return;
    }
    if (!OpenWindow()) {
        CHECK(false, "no OpenGL context");
        return;
    }
    CheckOp00(context);
    CheckPond(context);
    CheckTerry(context);
    CheckHawk(context);
    CheckKitten(context);
    CheckPackageNumbers(context);
    CheckLoadedMaps(context);
    CheckPedals(context);
    CheckMirroredTurn(context);
    CheckMirroredPart(context);
    CheckWalkingDog(context);
    CheckImages(context);
    CheckProps(context);
    CheckDoors(context);
    CheckAnimalMotions(context, "scene/01/free/m_kct.bin", NULL, "model/chara/kc1_m.mt5", 20);
    CheckAnimalMotions(context, "scene/01/dnoz/m_01ski.bin", NULL, "model/chara/kc1_m.mt5", 20);
    CheckAnimalMotions(context, "scene/01/free/m_free.bin", "stream/humans.afs/DOGA.pks", "", 18);
    CheckAnimalMotions(context, "scene/01/djaz/m_mobj.bin", "stream/humans.afs/DOGA.pks", "", 18);
    CheckChain(context);
    CheckLimiter();
    CheckReverb(context);
    CheckAmbientSound(context);
    CheckCloth(context, 19);
    CheckCloth(context, 8);
    CheckJacket(context);
    CheckSkirt(context);
    CheckClothFlags(context);
    CheckClothReset(context);
    CheckShipRobe(context);
    CheckDefaultCloth(context);
    CheckBraids(context);
    CheckChains(context);
    CheckSubtitles(context);
    CheckSlotFiles(context);
    CheckEffectBanks(context);
    CheckJaws(context);
    // The phone books of the cutscene of auth.pks, the vending machine and the can of the slot 22, the letter of the slot
    // 24 (see cutscenePlayer.h)
    static const char* const books[] = { "TBK1", "TBK2" };
    static const char* const vending[] = { "JIHN", "CAN1" };
    static const char* const letter[] = { "MALS" };
    CheckD000(context, "seqdata0.bin", "AUTH", books, 2);
    CheckD000(context, "seqdata3.bin", "DJHN_03", vending, 2);
    CheckD000(context, "seqdata5.bin", "DJHN_05", letter, 1);
}
