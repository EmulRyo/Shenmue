#include <math.h>
#include <stdio.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "audio/audioOutput.h"
#include "core/fileSystem.h"
#include "core/text.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"
#include "testPlayer.h"

bool TestPlayer_OpenWindow(void) {
    if (!IsWindowReady()) {
        SetTraceLogLevel(LOG_WARNING);
        SetConfigFlags(FLAG_WINDOW_HIDDEN);
        InitWindow(160, 90, "ShenmueTests");
        // The sounds and the music of the cutscenes open the audio device when they need it: it is opened now, muted,
        // so the tests are never heard
        AudioOutput_Open();
        if (IsAudioDeviceReady())
            SetMasterVolume(0.0f);
    }
    if (!IsWindowReady())
        CHECK(false, "no OpenGL context");
    return IsWindowReady();
}

bool TestPlayer_Start(const TestContext* context) {
    char path[1024];
    TestPlayer_MapPath(context, "01/op00", path);
    if (!FS_FileExists(path)) {
        Test_Info("No scene/01/op00/mapinfo.bin");
        return false;
    }
    return TestPlayer_OpenWindow();
}

void TestPlayer_MapPath(const TestContext* context, const char* map, char path[1024]) {
    snprintf(path, 1024, "%s/scene/%s/mapinfo.bin", context->content, map);
}

void TestPlayer_WaitDate(void) {
    for (int i = 0; i < 12000; i++) {
        MapDate_Display();
        if (MapDate_Current() && !MapDate_Busy())
            return;
        WaitTime(0.01);
    }
}

bool TestPlayer_ReadProgram(const TestContext* context, const char* map, TestProgram* program) {
    memset(program, 0, sizeof(*program));
    TestPlayer_MapPath(context, map, program->path);
    MAPINFO_File file;
    bool loaded = MAPINFO_Load(program->path, &file);
    bool read = loaded && MapProgram_Read(program->path, &file, &program->data);
    if (loaded)
        MAPINFO_Free(&file);
    CHECK(read, "%s: program read", map);
    return read;
}

void TestPlayer_FreeProgram(TestProgram* program) {
    SD_FreeData(&program->data);
}

bool TestPlayer_TryCutscene(const TestContext* context, const char* map, uint32_t cutscene, MapScene* scene,
    CutscenePlayer* player) {
    char path[1024];
    AUTH_Sequence sequence;
    bool ran;
    TestPlayer_MapPath(context, map, path);
    return CutscenePlayer_LoadMapCutscene(path, cutscene, &sequence) &&
        CutscenePlayer_Open(player, &sequence, path, (int)cutscene, NULL, NULL, NULL, scene, &ran);
}

bool TestPlayer_OpenCutscene(const TestContext* context, const char* map, uint32_t cutscene, MapScene* scene,
    CutscenePlayer* player) {
    bool opened = TestPlayer_TryCutscene(context, map, cutscene, scene, player);
    if (!opened)
        CHECK(false, "%s: cutscene %u opened", map, cutscene);
    return opened;
}

bool TestPlayer_TryReference(const TestProgram* program, const SD_Reference* reference, MapScene* scene, CutscenePlayer* player) {
    AUTH_Sequence sequence;
    char package[SD_NAME_SIZE], motionBank[1024];
    bool ran;
    if (!CutscenePlayer_LoadMapSequence(program->path, reference, &sequence, package))
        return false;
    bool hasBank = MapProgram_SequenceMotionBank(program->path, &program->data, reference, motionBank, sizeof(motionBank));
    return CutscenePlayer_Open(player, &sequence, program->path, reference->number, package, reference,
        hasBank ? motionBank : NULL, scene, &ran);
}

bool TestPlayer_OpenLoaded(const TestProgram* program, const char* name, const char* folder, MapScene* scene,
    CutscenePlayer* player) {
    const SD_Reference* reference = NULL;
    for (uint32_t i = 0; i < program->data.count && reference == NULL; i++) {
        const SD_Reference* r = &program->data.references[i];
        if (r->kind == SD_SEQUENCE && Text_EqualsIgnoreCase(r->name, name) && Text_EqualsIgnoreCase(r->folder, folder))
            reference = r;
    }
    bool opened = reference != NULL && TestPlayer_TryReference(program, reference, scene, player);
    if (!opened)
        CHECK(false, "%s: %s of %s %s", program->path, name, folder, reference == NULL ? "loaded by the program" : "opened");
    return opened;
}

bool TestPlayer_OpenSequence(const TestContext* context, const char* map, const char* name, const char* folder,
    MapScene* scene, CutscenePlayer* player) {
    TestProgram program;
    if (!TestPlayer_ReadProgram(context, map, &program))
        return false;
    bool opened = TestPlayer_OpenLoaded(&program, name, folder, scene, player);
    TestPlayer_FreeProgram(&program);
    return opened;
}

int32_t TestPlayer_FindCharacter(const CutscenePlayer* player, const char* id) {
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        if (strcmp(player->sequence.characters[c].id, id) == 0 && player->characterModels[c].model >= 0)
            return (int32_t)c;
    }
    return -1;
}

const CutscenePlayer_Placed* TestPlayer_FindPlaced(const CutscenePlayer* player, const char* id) {
    for (uint32_t i = 0; i < player->placedCount; i++) {
        if (memcmp(&player->placed[i].idValue, id, 4) == 0)
            return &player->placed[i];
    }
    return NULL;
}

CutscenePlayer_Model* TestPlayer_ModelOf(CutscenePlayer* player, int32_t character) {
    return character >= 0 ? &player->models[player->characterModels[character].model] : NULL;
}

// How the programs play the cutscenes

static bool IsFiniteMatrix(Matrix m) {
    const float* v = &m.m0;
    for (int i = 0; i < 16; i++) {
        if (!isfinite(v[i]))
            return false;
    }
    return true;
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
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op00", 24, NULL, &player))
        return;
    const SCNCutscene* program = &player.program;
    CHECK(player.ran && program->found, "op00 cutscene 24: played by the program");
    CHECK(program->previous == 21, "op00 cutscene 24: after the cutscene %d, expected 21", program->previous);
    CHECK_EQ(program->carriedFrames, 10641, "op00 cutscene 24: frames of the cutscenes before");
    CHECK(program->next == 26, "op00 cutscene 24: the cutscene %d next, expected 26", program->next);
    uint32_t poses = CheckPoses(&player, "op00 cutscene 24");
    Test_Info("op00 cutscene 24: %u frames, %u characters, %u poses", player.sequence.duration, player.sequence.characterCount, poses);
    CutscenePlayer_Close(&player);
}

// A cutscene that the program of scene/01/d000 loads (the file name and package of its SD_SEQUENCE reference): the
// characters that the program places in it (placed, count of them) have their model, and those that it attaches to a
// character of the cutscene stay near it
static void CheckD000(const TestContext* context, const char* name, const char* folder, const char* const* placed,
    int count) {
    const char* title = TextFormat("d000 %s of %s", name, folder);
    char what[128];
    snprintf(what, sizeof(what), "%s", title);
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "01/d000", name, folder, NULL, &player))
        return;
    CHECK(player.ran && player.program.found, "%s: played by the program", what);
    for (int p = 0; p < count; p++) {
        const CutscenePlayer_Placed* character = TestPlayer_FindPlaced(&player, placed[p]);
        CHECK(character != NULL && character->model >= 0, "%s: %s placed by the program, with its model", what, placed[p]);
    }
    // The attached ones near the bone of the pose of the character that holds them: its hands (bones 11 and 12 left, 17
    // and 18 right) or its head (4 to 6)
    uint32_t attached = 0, far = 0;
    float farthest = 0.0f;
    for (uint32_t frame = 0; frame < player.sequence.duration; frame += 10) {
        player.time = frame / AUTH_FRAME_RATE;
        for (uint32_t i = 0; i < player.placedCount; i++) {
            const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player.program, player.placed[i].idValue,
                CutscenePlayer_ProgramFrame(&player));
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
        player.sequence.duration, player.placedCount, attached, farthest, poses);
    CutscenePlayer_Close(&player);
}

// The flashback of SAKR of scene/01/yd01: from white to the color of an old picture in 60 frames, which stays over the
// screen, and to white again in 50 from its frame 1440
static void CheckFadeToWhite(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "01/yd01", "seqdata0.bin", "SAKR", NULL, &player))
        return;
    uint8_t color[4][4] = { 0 };
    static const uint32_t frames[4] = { 0, 1430, 1465, 1495 };
    for (int i = 0; i < 4; i++)
        SCNCutscene_ScreenAt(&player.program, frames[i], color[i]);
    CHECK(color[0][0] > 250 && color[0][3] > 245, "yd01 SAKR: starts in white (alpha %u, blue %u)", color[0][0], color[0][3]);
    CHECK(color[1][0] == 150 && color[1][1] == 68 && color[1][2] == 50 && color[1][3] == 0,
        "yd01 SAKR: %u %u %u %u over the screen at %u", color[1][0], color[1][1], color[1][2], color[1][3], frames[1]);
    CHECK(color[2][0] > 195 && color[2][0] < 210 && color[2][3] > 115 && color[2][3] < 140,
        "yd01 SAKR: half way to white at %u (alpha %u, blue %u)", frames[2], color[2][0], color[2][3]);
    CHECK(color[3][0] == 255 && color[3][1] == 255 && color[3][2] == 255 && color[3][3] == 255,
        "yd01 SAKR: white at %u (alpha %u, blue %u)", frames[3], color[3][0], color[3][3]);
    CutscenePlayer_Close(&player);
}

// The place of a node of a character at a frame. Returns false if the program doesn't move it
static bool NodePlace(const CutscenePlayer* player, const char* character, uint16_t node, uint32_t frame,
    SCNCutscene_Transform* place) {
    uint32_t id = 0;
    memcpy(&id, character, 4);
    memset(place, 0, sizeof(*place));
    return SCNCutscene_NodeAt(&player->program, id, node, frame, place);
}

// The objects moved by the paths of the DYNA chunks of the package (0x08A): the plate that Ryo drops in ms08, whole until
// it breaks on the floor, the bottle that Tom kicks in mfsy, and the keys of the motorbike in jd00, thrown to Ryo
static void CheckPaths(const TestContext* context) {
    CutscenePlayer player;
    SCNCutscene_Transform first, second;
    if (TestPlayer_OpenSequence(context, "02/ms08", "SEQDATA0.BIN", "MS08", NULL, &player)) {
        CHECK(!NodePlace(&player, "SARC", 0x98, 89, &first), "ms08: the plate isn't moved before the frame 90");
        bool moved = NodePlace(&player, "SARC", 0x98, 90, &first) && NodePlace(&player, "SARC", 0x99, 90, &second);
        CHECK(moved && fabsf(first.position[1] - 1.3159f) < 0.001f && memcmp(first.rotation, second.rotation, sizeof(first.rotation)) == 0,
            "ms08: the plate falls whole from %.3f m", first.position[1]);
        moved = NodePlace(&player, "SARC", 0x98, 150, &first) && NodePlace(&player, "SARC", 0x99, 150, &second);
        CHECK(moved && first.position[1] < 0.1f && second.position[1] < 0.1f &&
            memcmp(first.rotation, second.rotation, sizeof(first.rotation)) != 0,
            "ms08: its pieces are apart on the floor, at %.3f and %.3f m", first.position[1], second.position[1]);
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenSequence(context, "03/mfsy", "seqdata5.bin", "M0W1", NULL, &player)) {
        // From the frame 570, the pieces keep the place that they have in the model until the kick
        bool moved = NodePlace(&player, "BTL2", 0x98, 575, &first) && NodePlace(&player, "BTL2", 0xA5, 650, &second);
        CHECK(moved && second.rotation[0] != 0 && second.position[0] != 0.0f, "mfsy: the pieces of the bottle fly at 650 (%.2f %.2f %.2f)",
            second.position[0], second.position[1], second.position[2]);
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenSequence(context, "03/jd00", "seqdata1.bin", "BIKE", NULL, &player)) {
        bool moved = NodePlace(&player, "KEY_", 0x98, 857, &first);
        CHECK(moved && fabsf(first.position[0] + 0.023686f) < 0.0001f && first.rotation[0] == -4762,
            "jd00: the keys at 857 are at %.4f, turned %d", first.position[0], first.rotation[0]);
        // The path ends at its key 289
        CHECK(NodePlace(&player, "KEY_", 0x99, 1055, &first) && NodePlace(&player, "KEY_", 0x99, 1555, &second) &&
            memcmp(&first, &second, sizeof(first)) == 0 && first.rotation[0] == -58306, "jd00: the keys stay at the end of their path");
        CutscenePlayer_Close(&player);
    }
}

// The border of the memories: over the flashback of yd01 from its start, taken away with the fade to white, and over the
// dream of the cutscene 2 of jomo, whose program puts it, and fades from white, just before it
static void CheckBorder(const TestContext* context) {
    CutscenePlayer player;
    uint32_t kind = 0;
    uint8_t opacity = 0;
    if (TestPlayer_OpenSequence(context, "01/yd01", "seqdata0.bin", "SAKR", NULL, &player)) {
        // 256 / 60 = 4 every frame, then 256 / 50 = 5
        static const struct { uint32_t frame; uint8_t opacity; } steps[] = { { 0, 4 }, { 30, 124 }, { 100, 255 },
            { 1439, 255 }, { 1440, 250 }, { 1465, 125 }, { 1495, 0 } };
        for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
            bool shown = SCNCutscene_BorderAt(&player.program, steps[i].frame, &kind, &opacity);
            CHECK(shown == (steps[i].opacity != 0) && (!shown || (kind == 5 && opacity == steps[i].opacity)),
                "yd01 SAKR: border %u with the opacity %u at %u", kind, shown ? opacity : 0, steps[i].frame);
        }
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenCutscene(context, "01/jomo", 2, NULL, &player)) {
        uint8_t start[4] = { 0 }, end[4] = { 0 };
        bool shown = SCNCutscene_BorderAt(&player.program, 0, &kind, &opacity);
        CHECK(shown && kind == 5 && opacity == 4, "jomo 2: border %u with the opacity %u at the start", kind, opacity);
        SCNCutscene_ScreenAt(&player.program, 0, start);
        SCNCutscene_ScreenAt(&player.program, 600, end);
        CHECK(start[0] > 245 && start[3] > 245 && end[0] == 70 && end[1] == 211 && end[2] == 59 && end[3] == 0,
            "jomo 2: from white (alpha %u, blue %u) to %u %u %u %u", start[0], start[3], end[0], end[1], end[2], end[3]);
        CutscenePlayer_Close(&player);
    }
}

// The two cutscenes of the sailors of scene/01/d000, loaded by their number in the package (DRAUTH without file): they are
// played by their own functions, one after the other, and not by that of seqdata1.bin of YQ14, which plays the same slot
static void CheckPackageNumbers(const TestContext* context) {
    static const char* const files[] = { "seqdata1.bin", "seqdata2.bin" };
    for (int n = 0; n < 2; n++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, "01/d000", files[n], "DRAUTH", NULL, &player))
            continue;
        CHECK(player.ran && player.program.found, "d000 %s of DRAUTH: played by the program", files[n]);
        if (n == 0)
            CHECK(player.program.next == 1 && strcmp(player.nextFile, files[1]) == 0 && strcmp(player.nextFolder, "DRAUTH") == 0,
                "d000 %s of DRAUTH: then %d, %s of %s", files[n], player.program.next, player.nextFile, player.nextFolder);
        else
            CHECK(player.program.previous == 0, "d000 %s of DRAUTH: after %d", files[n], player.program.previous);
        // The program fades to black before the first one, and a thread fades it in in 60 frames after 15
        uint8_t start[4] = { 0 }, covered[4] = { 0 }, half[4] = { 0 }, end[4];
        SCNCutscene_ScreenAt(&player.program, 0, start);
        SCNCutscene_ScreenAt(&player.program, 14, covered);
        SCNCutscene_ScreenAt(&player.program, 44, half);
        bool clear = !SCNCutscene_ScreenAt(&player.program, 74, end);
        if (n == 0)
            CHECK(start[0] == 255 && start[1] == 0 && covered[0] == 255 && half[0] == 128 && clear,
                "d000 %s of DRAUTH: black until the frame 15, then faded in (alpha %u, %u, %u)", files[n], start[0], covered[0],
                half[0]);
        else
            CHECK(start[0] == 0, "d000 %s of DRAUTH: starts with the screen clear (alpha %u)", files[n], start[0]);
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
        TestPlayer_MapPath(context, cutscenes[n].map, path);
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
        CutscenePlayer player;
        if (TestPlayer_OpenSequence(context, cutscenes[n].map, cutscenes[n].name, cutscenes[n].folder, &scene, &player)) {
            SCNMap_State state;
            int slot = -2;
            if (player.ran && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state))
                slot = SCNMap_SlotOf(&player.mapSetup, &state, SCNMap_FindPackage(&player.mapSetup, cutscenes[n].package),
                    cutscenes[n].model);
            CHECK(slot == cutscenes[n].slot, "%s: %s of %s in the slot %d", what, cutscenes[n].model, cutscenes[n].package, slot);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

void Test_CutscenePlayer(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckOp00(context);
    CheckPackageNumbers(context);
    CheckFadeToWhite(context);
    CheckBorder(context);
    CheckPaths(context);
    CheckLoadedMaps(context);
    // The phone books of the cutscene of auth.pks, the vending machine and the can of the slot 22, the letter of the slot
    // 24 (see cutscenePlayer.h)
    static const char* const books[] = { "TBK1", "TBK2" };
    static const char* const vending[] = { "JIHN", "CAN1" };
    static const char* const letter[] = { "MALS" };
    CheckD000(context, "seqdata0.bin", "AUTH", books, 2);
    CheckD000(context, "seqdata3.bin", "DJHN_03", vending, 2);
    CheckD000(context, "seqdata5.bin", "DJHN_05", letter, 1);
}
