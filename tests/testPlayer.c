#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "core/path.h"
#include "core/thread.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutscenePlayer.h"
#include "cutscene/cutsceneSounds.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"
#include "game/mapScene.h"
#include "test.h"

// The playing of the cutscenes (cutscene/cutscenePlayer.h) and the maps at a date (game/mapScene.h) as the views show
// them, without the views. Their models are loaded to the GPU: a hidden window gives the tests an OpenGL context

static bool OpenWindow(void) {
    if (IsWindowReady())
        return true;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(160, 90, "ShenmueTests");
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
void Test_MapScene(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FileExists(path) || !MAPINFO_Load(path, &file)) {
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
    // The hour: the sky of the weather module and the doors of the shops (open from 8:30 to 18:30)
    char sky[2][64];
    uint32_t closed[2] = { 0 };
    for (int h = 0; h < 2; h++) {
        options.hour = h == 0 ? 1 : 5;  // 10:00, 23:00
        MapSceneDate_Set(&scene, days[0].date);
        WaitDate();
        const char* file = MapSceneDate_SkyFile(&scene);
        snprintf(sky[h], sizeof(sky[h]), "%s", file != NULL ? file : "");
        for (uint32_t i = 0; i < scene.file.doorCount; i++)
            closed[h] += MapSceneDate_IsDoorClosed(&scene, i);
    }
    CHECK(sky[0][0] != '\0' && sky[1][0] != '\0' && strcmp(sky[0], sky[1]) != 0, "d000: sky %s at 10:00, %s at 23:00",
        sky[0], sky[1]);
    CHECK(closed[0] != closed[1], "d000: %u doors closed at 10:00, %u at 23:00", closed[0], closed[1]);
    Test_Info("d000: %u map models, %u doors (%u closed at 10:00, %u at 23:00), sky %s at 10:00, %s at 23:00",
        scene.mapModelCount, scene.file.doorCount, closed[0], closed[1], sky[0], sky[1]);
    MapScene_Free(&scene);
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

// A cutscene that the program of scene/01/d000 loads (the file name and package of its SD_SEQUENCE reference): the
// characters that the program places in it (placed, count of them) have their model, and those that it attaches to a
// character of the cutscene stay near it
static void CheckD000(const TestContext* context, const char* name, const char* folder, const char* const* placed,
    int count) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    const char* title = TextFormat("d000 %s of %s", name, folder);
    char what[128];
    snprintf(what, sizeof(what), "%s", title);
    MAPINFO_File file;
    SD_Data data;
    if (!MAPINFO_Load(path, &file)) {
        CHECK(false, "%s: mapinfo.bin", what);
        return;
    }
    bool read = MapProgram_Read(path, &file, &data);
    MAPINFO_Free(&file);
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; read && i < data.count && reference == NULL; i++) {
        const SD_Reference* r = &data.references[i];
        if (r->kind == SD_SEQUENCE && TextIsEqual(TextToLower(r->name), name) && TextIsEqual(TextToUpper(r->folder), folder))
            reference = r;
    }
    AUTH_Sequence sequence;
    char package[SD_NAME_SIZE], motionBank[1024];
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package)) {
        CHECK(false, "%s: loaded by the program", what);
        if (read)
            SD_FreeData(&data);
        return;
    }
    bool hasBank = MapProgram_SequenceMotionBank(path, &data, reference, motionBank, sizeof(motionBank));
    CutscenePlayer player;
    bool ran;
    bool opened = CutscenePlayer_Open(&player, &sequence, path, reference->number, package, reference->name,
        hasBank ? motionBank : NULL, NULL, &ran);
    SD_FreeData(&data);
    if (!opened) {
        CHECK(false, "%s: opened", what);
        return;
    }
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

void Test_CutscenePlayer(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/op00/mapinfo.bin", context->content);
    if (!FileExists(path)) {
        Test_Info("No scene/01/op00/mapinfo.bin");
        return;
    }
    if (!OpenWindow()) {
        CHECK(false, "no OpenGL context");
        return;
    }
    CheckOp00(context);
    CheckChain(context);
    // The phone books of the cutscene of auth.pks, the vending machine and the can of the slot 22, the letter of the slot
    // 24 (see cutscenePlayer.h)
    static const char* const books[] = { "TBK1", "TBK2" };
    static const char* const vending[] = { "JIHN", "CAN1" };
    static const char* const letter[] = { "MALS" };
    CheckD000(context, "seqdata0.bin", "AUTH", books, 2);
    CheckD000(context, "seqdata3.bin", "DJHN_03", vending, 2);
    CheckD000(context, "seqdata5.bin", "DJHN_05", letter, 1);
}
