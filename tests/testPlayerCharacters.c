#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "core/fileSystem.h"
#include "core/text.h"
#include "cutscene/cutsceneSounds.h"
#include "formats/animation/motn.h"
#include "formats/archive/pks.h"
#include "game/characterLight.h"
#include "game/nightLight.h"
#include "render/mt5Pose.h"
#include "render/mt5Render.h"
#include "render/sceneBuffer.h"
#include "testPlayer.h"

// The characters of the cutscenes: their models, their motions and what the programs do with them

// The light of a character of a cutscene at a frame of the program, as its script and the program leave it
static bool LightAt(const CutscenePlayer* player, const char* id, uint32_t frame, SCNMap_Light* light) {
    SCNMap_State state;
    *light = (SCNMap_Light) { 0 };
    if (!player->hasMapSetup || !SCNCutscene_MapAt(&player->program, &player->mapSetup, frame, &state))
        return false;
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        const CutscenePlayer_CharacterModel* model = &player->characterModels[c];
        if (strcmp(player->sequence.characters[c].id, id) == 0)
            return SCNMap_CharacterLight(&state, player->sequence.characters[c].idValue, model->refBoard, model->human, light);
    }
    return false;
}

static bool IsColor(const SCNMap_Light* light, float red, float green, float blue) {
    return fabsf(light->color[0] - red) < 0.001f && fabsf(light->color[1] - green) < 0.001f && fabsf(light->color[2] - blue) < 0.001f;
}

// The light that the game gives to each character: its color, its mode and whether it is on, set by the programs
static void CheckCharacterLights(const TestContext* context) {
    CutscenePlayer player;
    SCNMap_Light light;
    // The night of the dojo: blue, and near the head of Iwao, from the camera until the frame 177 and then by where he looks
    if (TestPlayer_OpenCutscene(context, "01/op00", 23, NULL, &player)) {
        CHECK(LightAt(&player, "IWAO", 100, &light) && IsColor(&light, 0.16f, 0.12f, 0.2f) && light.mode == SCNMAP_LIGHT_CAMERA_POINT,
            "op00 23: the light of IWAO at 100, mode %d", light.mode);
        CHECK(LightAt(&player, "IWAO", 200, &light) && IsColor(&light, 0.16f, 0.12f, 0.2f) && light.mode == SCNMAP_LIGHT_FACING_POINT,
            "op00 23: the light of IWAO at 200, mode %d", light.mode);
        CutscenePlayer_Close(&player);
    }
    // The alarm clock, an object with RefBoard, and Ryo's light 0.5; the persons without RefBoard have none
    if (TestPlayer_OpenCutscene(context, "01/jomo", 20, NULL, &player)) {
        CHECK(LightAt(&player, "TOKE", 60, &light) && IsColor(&light, 0.5f, 0.5f, 0.5f), "jomo 20: the light of the alarm clock, %.2f",
            light.color[0]);
        CHECK(!LightAt(&player, "FUKU", 60, &light), "jomo 20: no light for FUKU");
        CutscenePlayer_Close(&player);
    }
    // Fuku-san hasn't RefBoard either, and the program gives him the light in one of these
    if (TestPlayer_OpenSequence(context, "01/jhd0", "SEQDATK2.bin", "KAKG", NULL, &player)) {
        CHECK(LightAt(&player, "FUKU", 10, &light) && IsColor(&light, 0.3f, 0.3f, 0.3f), "jhd0 KAKG 2: the light of FUKU, %.2f",
            light.color[0]);
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenSequence(context, "01/jhd0", "SEQDATK0.bin", "KAKG", NULL, &player)) {
        CHECK(!LightAt(&player, "FUKU", 10, &light), "jhd0 KAKG 0: no light for FUKU");
        CutscenePlayer_Close(&player);
    }
}

// Where each mode puts the light of a character without head node at (0, 1, 0), facing -Z, seen from (0, 1, z)
static void CheckLightModes(void) {
    MT5Mesh mesh = { 0 };
    Matrix place = MatrixTranslate(0.0f, 1.0f, 0.0f);
    Camera3D camera = { .position = { 0.0f, 1.0f, -3.0f }, .target = { 0.0f, 1.0f, 0.0f }, .up = { 0.0f, 1.0f, 0.0f } };
    SCNMap_Light light = { { 0.5f, -0.2f, 0.25f }, SCNMAP_LIGHT_CAMERA, 0x4000 };
    MT5Render_Lighting lighting = { 0 };
    CharacterLight_Add(&lighting, &light, &mesh, NULL, place, camera);
    CHECK(!lighting.hasPoint && fabsf(lighting.characterDirection[2] - 1.0f) < 0.001f, "the light from the camera, %.3f",
        lighting.characterDirection[2]);
    CHECK(lighting.characterColor[0] == 0.5f && lighting.characterColor[1] == 0.0f && lighting.characterColor[2] == 0.25f,
        "the color of the light, not negative");
    // A quarter of a turn around the target
    light.mode = SCNMAP_LIGHT_ANGLE;
    lighting = (MT5Render_Lighting) { 0 };
    CharacterLight_Add(&lighting, &light, &mesh, NULL, place, camera);
    CHECK(fabsf(fabsf(lighting.characterDirection[0]) - 1.0f) < 0.001f, "the light turned a quarter, %.3f", lighting.characterDirection[0]);
    // The character faces the camera: from the camera, 0.4 before it
    light.mode = SCNMAP_LIGHT_FACING_POINT;
    lighting = (MT5Render_Lighting) { 0 };
    CharacterLight_Add(&lighting, &light, &mesh, NULL, place, camera);
    CHECK(lighting.hasPoint && fabsf(lighting.point.position[2] + 0.4f) < 0.001f && fabsf(lighting.point.position[0]) < 0.001f,
        "the point light before the head, %.3f", lighting.point.position[2]);
    // Seen from its side, 45 degrees from the camera away from where it looks, behind it
    camera.position = (Vector3) { 3.0f, 1.0f, 0.0f };
    light.mode = SCNMAP_LIGHT_FACING;
    lighting = (MT5Render_Lighting) { 0 };
    CharacterLight_Add(&lighting, &light, &mesh, NULL, place, camera);
    CHECK(fabsf(lighting.characterDirection[0] + 0.7071f) < 0.001f && fabsf(lighting.characterDirection[2] + 0.7071f) < 0.001f,
        "the light away from where the character looks, %.3f %.3f", lighting.characterDirection[0], lighting.characterDirection[2]);
}

// The light of the sun (LightsReset) in the cutscenes of the exteriors by day: put by the path of the program (GOROCOOP in
// scene/03/mfsy), or by another thread at the start of the map (D0W0 in scene/01/d000; EVSN in scene/01/jd00, whose program
// switches off the weather module for other cutscenes). Not in the night of YORU, whose path chooses the lamps (LightGroup)
static void CheckSun(const TestContext* context) {
    static const struct { const char* map, * name, * folder; int sun; bool lit; } cutscenes[] = {
        { "03/mfsy", "SEQDATA1.BIN", "GOROCOOP", 1, true },
        { "01/d000", "seqdata1.bin", "D0W0", -1, true },
        { "01/jd00", "seqdata1.bin", "EVSN", -1, true },
        { "01/d000", "seqdata3.bin", "YORU", 0, false },
    };
    for (uint32_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]); n++) {
        char path[1024];
        TestPlayer_MapPath(context, cutscenes[n].map, path);
        MAPINFO_File file;
        MapScene_Options options = { .lights = true, .date = true, .hour = 1 };    // 10:00
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            Test_Info("No %s", path);
            continue;
        }
        TestPlayer_WaitDate();
        CutscenePlayer player;
        if (TestPlayer_OpenSequence(context, cutscenes[n].map, cutscenes[n].name, cutscenes[n].folder, &scene, &player)) {
            SCNMap_State state;
            CHECK(player.hasMapSetup && SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state), "%s %s: state of the map",
                cutscenes[n].map, cutscenes[n].folder);
            int sun = state.sun == SCNMAP_SET ? state.sunOn : -1;
            bool lit = MapScene_StateAirLighting(&scene, &state) != NULL;
            CHECK(MapScene_IsOutdoorGroup(&scene, state.lightGroup) && sun == cutscenes[n].sun && lit == cutscenes[n].lit,
                "%s %s: the sun %d, lit by it %d, group %u", cutscenes[n].map, cutscenes[n].folder, sun, lit, state.lightGroup);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

// A call of the program with two known arguments, over a state of the map
static void ApplyCall(const SCNMap_Setup* setup, SCNMap_State* state, int32_t id, uint32_t first, uint32_t second) {
    SCNMap_Call call = { .frame = INT32_MIN, .id = id, .count = 2, .values = { first, second }, .known = 3 };
    SCNMap_Apply(setup, state, &call);
}

// The lamps baked in the slots (0x170), and the light of the sun for a slot (0x1AD) and for the characters (0x1C9). The
// start of a map at night is undone by the cutscene that the program plays when the night falls, which chooses its lamps
static void CheckNightCalls(void) {
    SCNMap_Setup setup = { .outdoorGroups = 3 };
    SCNMap_State state = { 0 };
    ApplyCall(&setup, &state, SCNGAME_LIGHT_GROUP, 1, 0);
    ApplyCall(&setup, &state, SCNGAME_BAKE_LIGHTS, UINT32_MAX, 1);
    ApplyCall(&setup, &state, SCNGAME_BAKE_LIGHTS, 2, 0);
    ApplyCall(&setup, &state, SCNGAME_SLOT_SUN, 4, 1);
    ApplyCall(&setup, &state, SCNGAME_CHARACTER_SUN, 1, 1);
    CHECK(state.lamps && state.baked == ~4u && state.bakedGroup == 1 && state.slotSun == 0x10 && state.characterSun[0] == SCNMAP_UNSET &&
        state.characterSun[1] == 2, "the calls of the night: baked %08X of the group %u, slots %X", state.baked, state.bakedGroup, state.slotSun);
    SCNMap_State shop = state;
    ApplyCall(&setup, &shop, SCNGAME_LIGHT_GROUP, 2, 0);
    CHECK(shop.baked == ~4u && shop.characterSun[1] == 2, "the group of an interior keeps the lamps baked");
    ApplyCall(&setup, &state, SCNGAME_LIGHT_GROUP, 0, 0);
    CHECK(state.lamps && state.baked == 0 && state.characterSun[1] == SCNMAP_UNSET, "the night that falls with the map open");
    ApplyCall(&setup, &state, SCNGAME_LIGHTS_RESET, 1, 0);
    CHECK(!state.lamps && state.sunOn, "the sun switches off the lamps");
}

// The night of the exteriors. The lamps of scene/03/nbik are baked in its map (0x170), with the ambient light of their
// group: its program doesn't start the weather module. The cutscenes of YORU in scene/01/d000 and of NIGHT in
// scene/03/mksg, played when the night falls with the map open, light a map without baked lamps, with the ambient light
// of the weather module; NIGHT switches on its lamps one by one. The program of scene/01/jomo doesn't choose lamps
static void CheckNight(const TestContext* context) {
    static const struct { const char* map, * name, * folder; int hour; bool night, baked; uint32_t lamps; } cutscenes[] = {
        { "03/nbik", NULL, NULL, 1, true, true, 123 },
        { "01/d000", "seqdata3.bin", "YORU", 4, true, false, 0 },
        { "03/mksg", "seqdata0.bin", "NIGHT", 4, true, false, 0 },
        { "01/jomo", NULL, NULL, 1, false, false, 0 },
    };
    for (uint32_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]); n++) {
        const char* map = cutscenes[n].map;
        char path[1024];
        TestPlayer_MapPath(context, map, path);
        MAPINFO_File file;
        MapScene_Options options = { .lights = true, .date = true, .hour = cutscenes[n].hour };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            Test_Info("No %s", path);
            continue;
        }
        TestPlayer_WaitDate();
        CutscenePlayer player;
        if (cutscenes[n].name != NULL ? TestPlayer_OpenSequence(context, map, cutscenes[n].name, cutscenes[n].folder, &scene, &player) :
            TestPlayer_OpenCutscene(context, map, 2, &scene, &player)) {
            SCNMap_State state;
            NightLight night = { 0 };
            CHECK(player.hasMapSetup && SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state), "%s: state of the map", map);
            bool filled = false;
            if (scene.file.lightCount > 0) {
                const float* lamp = scene.file.lights[0].position;
                filled = NightLight_Fill(&night, &scene, &state, (Vector3) { lamp[0], lamp[1], lamp[2] });
            }
            CHECK(filled == cutscenes[n].night, "%s: lit by lamps %d", map, filled);
            if (filled) {
                float ambient = night.lighting.ambient[0], air[3] = { -1.0f, -1.0f, -1.0f };
                bool weather = MapScene_AirAmbient(&scene, &state, air);
                CHECK(state.characterSun[0] != 2 && state.characterSun[1] != 2 && state.slotSun == 0, "%s: no light of the sun", map);
                CHECK((state.baked == UINT32_MAX) == cutscenes[n].baked && (state.baked == 0) == !cutscenes[n].baked,
                    "%s: slots with the lamps baked %08X", map, state.baked);
                CHECK(weather == !cutscenes[n].baked && ambient == (weather ? air[0] : night.baked.ambient[0]),
                    "%s: ambient light %.3f, of the weather module %.3f", map, ambient, air[0]);
                CHECK(night.lighting.lightCount > 0 && night.lighting.lightCount <= NIGHTLIGHT_LAMPS && night.lighting.characterLights,
                    "%s: %u lamps lit at once", map, night.lighting.lightCount);
                if (cutscenes[n].baked)
                    CHECK(night.baked.lightCount == cutscenes[n].lamps, "%s: %u lamps baked", map, night.baked.lightCount);
                else {
                    // Far from the lamps, none
                    NightLight_Fill(&night, &scene, &state, (Vector3) { 0.0f, 5000.0f, 0.0f });
                    CHECK(night.lighting.lightCount == 0, "%s: %u lamps far from the camera", map, night.lighting.lightCount);
                }
            }
            if (strcmp(map, "03/mksg") == 0) {
                SCNMap_State end;
                uint32_t last = (uint32_t)player.sequence.duration - 1;
                CHECK(state.lights[5].intensity == 0.0f && SCNCutscene_MapAt(&player.program, &player.mapSetup, last, &end) &&
                    end.lights[5].intensity > 0.9f, "mksg: intensity of the lamp 5 from %.2f to %.2f", state.lights[5].intensity,
                    end.lights[5].intensity);
            }
            NightLight_Free(&night);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

// The light of the sun for a person (0x1C9): the nearest lamp up to its full range, the light 0 (coming down towards the
// camera) from its range, and a mix between them
static void CheckSunMix(void) {
    SCNMap_State state = { .characterSun = { 1, 2 } };
    CHECK(!CharacterLight_HasSun(&state, SCNCUTSCENE_RYO, true) && CharacterLight_HasSun(&state, 0x41524D54, true) &&
        !CharacterLight_HasSun(&state, 0x41524D54, false) && !CharacterLight_HasSun(NULL, 0x41524D54, true),
        "the light of the sun for the others, not for the player nor for the objects");
    MT5Render_Light lamps[2] = {
        { { 0.0f, 10.0f, 0.0f }, { 1.0f, 0.5f, 0.0f }, 2.0f, 2.0f, 6.0f },
        { { 50.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, 1.0f, 2.0f, 6.0f },
    };
    const float color[3] = { 0.2f, 0.4f, 0.6f };
    Camera3D camera = { .position = { 0.0f, 0.0f, 10.0f } };   // Towards -Z
    static const struct { float height, part; } places[] = { { 8.5f, 1.0f }, { 6.0f, 0.0625f }, { 0.0f, 0.0f } };
    for (uint32_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
        MT5Render_Lighting lighting = { .ambient = { 0.4f, 0.4f, 0.4f }, .lights = lamps, .lightCount = 2 };
        CharacterLight_Sun(&lighting, color, 0.8f, (Vector3) { 0.0f, places[i].height, 0.0f }, camera);
        float part = places[i].part, strength = 1.2f * (1.0f - part) + 2.0f * part;
        float down = -0.7071f * (1.0f - part) - part, back = 0.7071f * (1.0f - part), length = sqrtf(down * down + back * back);
        CHECK(lighting.lightCount == 0 && fabsf(lighting.ambient[0] - 0.5f) < 0.001f &&
            fabsf(lighting.sunColor[0] - (0.2f * (1.0f - part) + part) * strength) < 0.001f &&
            fabsf(lighting.sunColor[2] - 0.6f * (1.0f - part) * strength) < 0.001f &&
            fabsf(lighting.sunDirection[1] - down / length) < 0.001f && fabsf(lighting.sunDirection[2] - back / length) < 0.001f,
            "at %.1f m of the lamp: color %.3f %.3f %.3f, direction %.3f %.3f", 10.0f - places[i].height, lighting.sunColor[0],
            lighting.sunColor[1], lighting.sunColor[2], lighting.sunDirection[1], lighting.sunDirection[2]);
    }
}

// The cutscenes in interiors whose program lights with the sun some slots of the map (0x1AD) or the persons (0x1C9)
static void CheckSunCalls(const TestContext* context) {
    static const struct { const char* map, * name, * folder; int number, hour; uint32_t slots; bool player, others; } cutscenes[] = {
        { "01/jomo", NULL, NULL, 5, 1, 2, false, false },
        { "01/jomo", "seqdata1.bin", "BEBF", 0, 1, 2, false, false },
        { "01/tatq", NULL, NULL, 0, 1, 2, false, false },
        { "02/ms08", "SEQDATA0.BIN", "MS08", 0, 1, 0x10, false, false },
        { "03/ms08", "SEQDATA5.BIN", "MS08", 0, 1, 2, false, false },
        { "03/m3fb", "seqdata2.bin", "M3FB", 0, 1, 0x61A, false, false },
        { "02/jhd0", "seqdataD.bin", "HOUO", 0, 1, 0xA, false, false },
        { "03/mfsy", "seqdata0.bin", "MARU", 0, 2, 0x1FFFF, false, true },
        { "03/tery", "seqdataC", "TER2", 0, 1, 0, true, true },
    };
    for (uint32_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]); n++) {
        const char* map = cutscenes[n].map;
        char path[1024];
        TestPlayer_MapPath(context, map, path);
        MAPINFO_File file;
        MapScene_Options options = { .lights = true, .date = true };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            Test_Info("No %s", path);
            continue;
        }
        if (scene.hasDate && options.hour != cutscenes[n].hour) {
            MapSceneDate_SetOptionsHour(&options, cutscenes[n].hour);
            MapSceneDate_Set(&scene, options.gameDate);
        }
        TestPlayer_WaitDate();
        CutscenePlayer player;
        if (cutscenes[n].name != NULL ? TestPlayer_OpenSequence(context, map, cutscenes[n].name, cutscenes[n].folder, &scene, &player) :
            TestPlayer_OpenCutscene(context, map, cutscenes[n].number, &scene, &player)) {
            SCNMap_State state = { 0 };
            CHECK(player.hasMapSetup && SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state), "%s: state of the map", map);
            CHECK(state.slotSun == cutscenes[n].slots && (state.characterSun[0] == 2) == cutscenes[n].player &&
                (state.characterSun[1] == 2) == cutscenes[n].others, "%s: slots %X lit by the sun, baked %08X, player %d, others %d",
                map, state.slotSun, state.baked, state.characterSun[0], state.characterSun[1]);
            MT5Render_Lighting sun;
            CHECK(MapScene_SunLighting(&scene, &sun) || state.slotSun == 0, "%s: the weather module gives the light of the sun", map);
            // LightGroup gives the intensity 1 to the light 0, and the weather module its color, but in m3fb
            float color[3], intensity;
            MapScene_SunColor(&scene, &state, color, &intensity);
            if (state.airLight == SCNMAP_SET && !state.airLightOn)
                CHECK(intensity == 1.0f, "%s: intensity %.2f of the light 0 without the module", map, intensity);
            bool white = color[0] == 1.0f && color[1] == 1.0f && color[2] == 1.0f;
            CHECK(white == (strcmp(map, "03/m3fb") == 0), "%s: color %.2f %.2f %.2f of the light 0", map, color[0], color[1], color[2]);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

// The cutscene of seqdata1.bin of TERY in scene/03/mfbt: the detailed hands of Terry (acs_m.mt5) replace the nodes 0xFFBE
// and 0xFFBF, not the ends of his sleeves (0xC and 7) over them, and the program lights it with the group 6, chosen
// before the cutscene
// A call of the state of the map, with its values and those that it points to
static SCNMap_Call LightCall(int32_t id, uint32_t light, uint32_t value, uint32_t third, const float* pointed, uint32_t count) {
    SCNMap_Call call = { .id = id, .count = 3, .values = { light, value, third }, .known = 7 };
    memcpy(id == SCNGAME_LIGHT_SETUP ? call.mirror : call.pointed, pointed, count * sizeof(float));
    call.mirrorKnown = id == SCNGAME_LIGHT_SETUP ? (uint16_t)((1u << count) - 1) : 0;
    call.pointedKnown = id == SCNGAME_LIGHT_SETUP ? 0 : (uint8_t)((1u << count) - 1);
    return call;
}

// The lights that the program switches and sets by themselves (0x063 to 0x06A, 0x112), over those of a group
static void CheckLightCalls(const TestContext* context) {
    char path[1024];
    TestPlayer_MapPath(context, "02/toki", path);
    MAPINFO_File file;
    MapScene_Options options = { .lights = true };
    MapScene scene;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
        Test_Info("No %s", path);
        return;
    }
    SCNMap_Setup setup;
    SCNMap_SetupFromMapinfo(&scene.file, &setup);
    SCNMap_State state;
    SCNMap_Init(&setup, &state);
    MT5Render_Light lights[256];
    MT5Render_Lighting lighting;
    const float none[4] = { 0.0f };
    SCNMap_Call call = LightCall(SCNGAME_LIGHT_GROUP, 0, 0, 0, none, 0);
    SCNMap_Apply(&setup, &state, &call);
    MapScene_GroupLighting(&scene, 0, 0, &state, &lighting, lights, 256);
    uint32_t lamps = lighting.lightCount;
    CHECK(lamps > 1 && lighting.sunColor[0] == 0.0f, "%u lamps in the group 0", lamps);
    call = LightCall(SCNGAME_LIGHT_ENABLE, 1, 0, 0, none, 0);
    SCNMap_Apply(&setup, &state, &call);
    MapScene_GroupLighting(&scene, 0, 0, &state, &lighting, lights, 256);
    CHECK(lighting.lightCount == lamps - 1, "%u without the lamp 1", lighting.lightCount);
    const float position[3] = { 1.0f, 2.0f, 3.0f }, direction[3] = { 0.0f, -2.0f, 0.0f }, color[4] = { 1.0f, 0.5f, 0.25f, 0.0f };
    call = LightCall(SCNGAME_LIGHT, 1, SCNMAP_LIGHT_POSITION_OP, 0, position, 3);
    SCNMap_Apply(&setup, &state, &call);
    float at[3] = { 0.0f };
    CHECK(SCNMap_LightPosition(&setup, &state, 1, at) && at[2] == 3.0f, "the lamp 1 moved to %.1f %.1f %.1f", at[0], at[1], at[2]);
    CHECK(SCNMap_LightPosition(&setup, &state, 2, at) && Vector3Length((Vector3) { at[0], at[1], at[2] }) > 0.0f,
        "the lamp 2 at its place in the file, %.1f %.1f %.1f", at[0], at[1], at[2]);
    // Only the lights of the program after LightsReset
    call = LightCall(SCNGAME_LIGHTS_RESET, 2, 0, 0, none, 0);
    SCNMap_Apply(&setup, &state, &call);
    MapScene_GroupLighting(&scene, 0, 0, &state, &lighting, lights, 256);
    CHECK(lighting.lightCount == 0 && lighting.ambient[0] == 0.3f, "%u lamps after LightsReset, ambient light %.2f", lighting.lightCount,
        lighting.ambient[0]);
    call = LightCall(SCNGAME_POINT_LIGHT, 3, 0, 0, position, 3);
    SCNMap_Apply(&setup, &state, &call);
    call = LightCall(SCNGAME_DIRECTIONAL_LIGHT, 0, 0, 0, direction, 3);
    SCNMap_Apply(&setup, &state, &call);
    call = LightCall(SCNGAME_LIGHT, 0, SCNMAP_LIGHT_COLOR_OP, 0, color, 4);
    SCNMap_Apply(&setup, &state, &call);
    MapScene_GroupLighting(&scene, 0, 0, &state, &lighting, lights, 256);
    CHECK(lighting.lightCount == 1 && lights[0].position[1] == 2.0f && lights[0].range == 2.0f && lights[0].fullRange == 0.5f,
        "a point light of range %.2f, %.2f fully", lights[0].range, lights[0].fullRange);
    CHECK(lighting.sunColor[0] == 0.5f && lighting.sunDirection[1] == -1.0f, "a directional light of color %.2f %.2f %.2f",
        lighting.sunColor[0], lighting.sunColor[1], lighting.sunColor[2]);
    float values[13] = { 1.0f, 1.0f, 0.5f, 3.0f, 0.0f, 2.0f, 0.0f, 4.0f, 5.0f, 6.0f, 0.0f, 0.5f };
    const uint32_t angle = 0x2000;
    memcpy(&values[12], &angle, sizeof(angle));
    call = LightCall(SCNGAME_LIGHT_SETUP, 3, SCNMAP_LIGHT_SPOT, 0, values, 13);
    SCNMap_Apply(&setup, &state, &call);
    MapScene_GroupLighting(&scene, 0, 0, &state, &lighting, lights, 256);
    CHECK(lighting.lightCount == 1 && lights[0].position[0] == 4.0f && lights[0].intensity == 3.0f && lights[0].fullRange == 1.0f,
        "a spot light of intensity %.1f at %.1f", lights[0].intensity, lights[0].position[0]);
    CHECK(lights[0].spot && lights[0].direction[1] == -1.0f && fabsf(lights[0].cone - sqrtf(0.5f)) < 0.001f,
        "it lights downwards, 45 degrees around: %.2f, cosine %.3f", lights[0].direction[1], lights[0].cone);
    SCNMap_FreeSetup(&setup);
    MapScene_Free(&scene);
}

static Vector3 NodePlace(const CutscenePlayer_Model* model, int32_t node, Matrix transform) {
    return Vector3Transform(Vector3Transform(Vector3Zero(), model->pose[node]), transform);
}

// The receiver of the telephone of the house, at the ear of who holds it while the program puts it in their hand, with the
// links of its cord one after the other up to the base; on the hook before and after
static void CheckPhones(const TestContext* context) {
    static const struct { const char* map; uint32_t number, frame; const char* holder; } calls[] = {
        { "01/jomo", 44, 20, NULL }, { "01/jomo", 44, 240, "AKIR" }, { "01/jomo", 44, 450, "AKIR" }, { "01/jomo", 44, 680, NULL },
        { "02/jomo", 4, 100, NULL }, { "02/jomo", 4, 486, "FUKU" }, { "02/jomo", 4, 813, "AKIR" }, { "02/jomo", 4, 1200, NULL },
        { "03/jomo", 14, 900, NULL }, { "03/jomo", 14, 1766, "AKIR" }, { "03/jomo", 14, 2200, NULL },
        { "03/jomo", 46, 700, NULL }, { "03/jomo", 46, 1612, "AKIR" }, { "03/jomo", 46, 2100, NULL },
    };
    CutscenePlayer player;
    bool open = false;
    for (uint32_t n = 0; n < sizeof(calls) / sizeof(calls[0]); n++) {
        if (n == 0 || calls[n].number != calls[n - 1].number) {
            if (open)
                CutscenePlayer_Close(&player);
            open = TestPlayer_OpenCutscene(context, calls[n].map, calls[n].number, NULL, &player);
        }
        if (!open)
            continue;
        const char* map = calls[n].map;
        uint32_t frame = calls[n].frame;
        int32_t phone = TestPlayer_FindCharacter(&player, "TEL_");
        CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, phone);
        bool visible = model != NULL && player.characterModels[phone].displayed;
        SCNCutscene_ShownAt(&player.program, player.sequence.characters[phone >= 0 ? phone : 0].idValue, frame, &visible);
        CHECK(model != NULL && visible, "%s %u: the telephone is shown", map, calls[n].number);
        if (model == NULL)
            continue;
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)phone);
        const MT5Mesh* mesh = &model->model.mesh;
        int32_t receiver = MT5Mesh_FindNode(mesh, 3, MT5MESH_ANY_PARENT), base = MT5Mesh_FindNode(mesh, 0xFC, MT5MESH_ANY_PARENT);
        CHECK(model->programPosed && receiver >= 0 && base >= 0, "%s %u: its receiver and its cord", map, calls[n].number);
        if (!model->programPosed || receiver < 0 || base < 0)
            continue;
        Matrix transform = CutscenePose_CharacterTransform(&player, (uint32_t)phone);
        Vector3 place = NodePlace(model, receiver, transform);
        float moved = Vector3Distance(place, Vector3Transform(Vector3Transform(Vector3Zero(), mesh->pose[receiver]), transform));
        int32_t holder = calls[n].holder != NULL ? TestPlayer_FindCharacter(&player, calls[n].holder) : -1;
        CutscenePlayer_Model* body = TestPlayer_ModelOf(&player, holder);
        if (body != NULL) {
            int32_t head = MT5Mesh_FindNode(&body->model.mesh, 0xFFBD, MT5MESH_ANY_PARENT);
            Vector3 ear = head >= 0 ? Vector3Transform(Vector3Transform(Vector3Zero(), CutscenePose_BodyWorld(&player, (uint32_t)holder)[head]),
                CutscenePose_CharacterTransform(&player, (uint32_t)holder)) : Vector3Zero();
            CHECK(moved > 0.3f && Vector3Distance(place, ear) < 0.25f, "%s %u at %u: the receiver %.3f m from the head of %s", map,
                calls[n].number, frame, Vector3Distance(place, ear), calls[n].holder);
        } else {
            CHECK(calls[n].holder == NULL && moved < 0.0001f, "%s %u at %u: the receiver on the hook (%.3f m)", map, calls[n].number,
                frame, moved);
        }
        // From the receiver to the base, a link after the other
        Vector3 last = Vector3Zero();
        uint32_t links = 0;
        float shortest = 1000.0f, longest = 0.0f, first = 0.0f;
        for (uint32_t i = 0; i < mesh->nodeCount; i++) {
            if ((mesh->nodes[i].id & 0xFFFF) != 0xFC)
                continue;
            Vector3 link = NodePlace(model, (int32_t)i, transform);
            if (links++ == 0) {
                first = Vector3Distance(link, place);
            } else {
                shortest = fminf(shortest, Vector3Distance(link, last));
                longest = fmaxf(longest, Vector3Distance(link, last));
            }
            last = link;
        }
        Vector3 end = Vector3Transform(Vector3Transform(Vector3Zero(), mesh->pose[base]), transform);
        // On the hook the ends are near, and the arc of the game (from the first terms of the sine) goes 1 cm past them
        float gap = calls[n].holder != NULL ? 0.001f : 0.01f;
        CHECK(links == 30 && first < 0.12f && longest - shortest < 0.001f && fabsf(Vector3Distance(last, end) - longest) < gap,
            "%s %u at %u: %u links of the cord, %.4f m apart, the last one %.4f m from the base", map, calls[n].number, frame, links,
            longest, Vector3Distance(last, end));
    }
    if (open)
        CutscenePlayer_Close(&player);
    // Neither shown nor hidden by the program in the path to them: the letter of the father of Ryo, and Ryo without his
    // jacket. The lightning bolts are only shown for some frames, by the program
    static const struct { const char* map; uint32_t number; const char* id; bool displayed; } shown[] = {
        { "01/jomo", 7, "TEGA", true }, { "01/jomo", 21, "AKID", true }, { "03/jomo", 47, "AKID", true },
        { "01/op00", 24, "THN1", false }, { "01/op00", 24, "THN2", false }, { "01/op00", 24, "THN3", false },
        { "01/op00", 24, "THN4", false },
    };
    for (uint32_t n = 0; n < sizeof(shown) / sizeof(shown[0]); n++) {
        if (!TestPlayer_OpenCutscene(context, shown[n].map, shown[n].number, NULL, &player))
            continue;
        int32_t character = TestPlayer_FindCharacter(&player, shown[n].id);
        CHECK(character >= 0 && player.characterModels[character].displayed == shown[n].displayed, "%s %u: %s is %s at the start", shown[n].map,
            shown[n].number, shown[n].id, shown[n].displayed ? "shown" : "hidden");
        CutscenePlayer_Close(&player);
    }
}

// The lights of the cutscenes at a frame: the lamps on, the spot lights of them, the red of the directional light and of the
// ambient light. None of them depends on the hour
static void CheckLightsSet(const TestContext* context) {
    static const struct { const char* map, * name, * folder; int number; uint32_t frame, lamps, spots; float sun, ambient; } cutscenes[] = {
        // A flash of lightning takes the lamps and lights with the light 0 at a single frame
        { "01/op00", NULL, NULL, 21, 1500, 4, 0, 0.59f, 0.27f },
        { "01/op00", NULL, NULL, 21, 1507, 0, 0, 9.90f, 0.27f },
        { "01/op00", NULL, NULL, 21, 1508, 4, 0, 0.59f, 0.27f },
        // LightsReset(1), then its own color of the light 0
        { "01/op00", NULL, NULL, 0, 100, 0, 0, 0.82f, 0.30f },
        // The same with the weather module stopped, which doesn't write over it
        { "03/mend", "seqdata9.bin", "ENDAUTH", 0, 100, 0, 0, 0.90f, 0.40f },
        { "03/mend", "seqdataE.bin", "ENDAUTH", 0, 500, 0, 0, 0.60f, 0.30f },
        // The light 0 of a group of mode 1, directional
        { "01/op02", NULL, NULL, 1, 175, 0, 0, 2.10f, 0.18f },
        // The room of Ryo, with spot lights, one of them taking light away
        { "01/jomo", NULL, NULL, 27, 19, 3, 3, 0.0f, -1.0f },
        // A spot light set by LightSetup, and a lamp by PointLight where LightPosition says
        { "02/ms08", "SEQDATA0.BIN", "MS08", 0, 10, 2, 1, 0.0f, 0.10f },
        { "02/ms08", "SEQDATA0.BIN", "MS08", 0, 100, 3, 1, 0.0f, 0.30f },
        { "03/mfbt", "seqdata1.bin", "TLYA", 0, 700, 7, 0, 0.0f, 0.23f },
        { "03/mfbt", "seqdata1.bin", "TLYA", 0, 1200, 8, 0, 0.0f, 0.23f },
    };
    for (uint32_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]); n++) {
        const char* map = cutscenes[n].map;
        char path[1024];
        TestPlayer_MapPath(context, map, path);
        MAPINFO_File file;
        MapScene_Options options = { .lights = true, .date = true };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            Test_Info("No %s", path);
            continue;
        }
        TestPlayer_WaitDate();
        CutscenePlayer player;
        if (cutscenes[n].name != NULL ? TestPlayer_OpenSequence(context, map, cutscenes[n].name, cutscenes[n].folder, &scene, &player) :
            TestPlayer_OpenCutscene(context, map, cutscenes[n].number, &scene, &player)) {
            SCNMap_State state = { 0 };
            CHECK(SCNCutscene_MapAt(&player.program, &player.mapSetup, cutscenes[n].frame, &state), "%s: state of the map", map);
            MT5Render_Light lights[256];
            MT5Render_Lighting lighting;
            MapScene_GroupLighting(&scene, state.lightGroup, 0, &state, &lighting, lights, 256);
            uint32_t spots = 0;
            for (uint32_t l = 0; l < lighting.lightCount; l++)
                spots += lights[l].spot;
            CHECK(lighting.lightCount == cutscenes[n].lamps && spots == cutscenes[n].spots, "%s at %u: %u lamps, %u spot lights", map,
                cutscenes[n].frame, lighting.lightCount, spots);
            CHECK(fabsf(lighting.sunColor[0] - cutscenes[n].sun) < 0.01f, "%s at %u: directional light %.2f %.2f %.2f", map,
                cutscenes[n].frame, lighting.sunColor[0], lighting.sunColor[1], lighting.sunColor[2]);
            CHECK(cutscenes[n].ambient < 0.0f || fabsf(lighting.ambient[0] - cutscenes[n].ambient) < 0.01f,
                "%s at %u: ambient light %.2f %.2f %.2f", map, cutscenes[n].frame, lighting.ambient[0], lighting.ambient[1], lighting.ambient[2]);
            CutscenePlayer_Close(&player);
        }
        MapScene_Free(&scene);
    }
}

static void CheckTerry(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "03/mfbt", "seqdata1.bin", "TERY", NULL, &player))
        return;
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

// The pipe of the fight with Terry in scene/03/mfbt: the program chooses the point by which it is held (Grip, 0x00C), which
// goes to the hand instead of its origin
static void CheckGrip(const TestContext* context) {
    static const struct {
        const char* name;
        const char* holder;
        uint32_t    frame;
        float       grip;       // Along the pipe
    } expected[] = { { "seqdata0.bin", "TERY", 50, 0.1f }, { "seqdata0.bin", "TERY", 380, 0.1f },
        // From the cutscene before, then from the hand of Terry to that of Ryo
        { "seqdata1.bin", "TERY", 100, 0.1f }, { "seqdata1.bin", "AKIR", 150, 0.3f } };
    const uint32_t pipeID = 0x45504950; // PIPE
    for (size_t n = 0; n < sizeof(expected) / sizeof(expected[0]); n++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, "03/mfbt", expected[n].name, "TERY", NULL, &player))
            continue;
        player.time = (float)expected[n].frame / AUTH_FRAME_RATE;
        int32_t holder = TestPlayer_FindCharacter(&player, expected[n].holder);
        const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player.program, pipeID, expected[n].frame - 1);
        int32_t pipe = TestPlayer_FindCharacter(&player, "PIPE");
        bool found = holder >= 0 && pipe >= 0 && attach != NULL && attach->parent == player.sequence.characters[holder].idValue;
        float held = INFINITY, origin = 0.0f;
        if (found) {
            const CutscenePlayer_Model* model = &player.models[player.characterModels[holder].model];
            Matrix place = CutscenePose_CharacterTransform(&player, (uint32_t)pipe);
            CutscenePose_PoseCharacter(&player, (uint32_t)holder);
            Matrix bone = MatrixMultiply(CutscenePose_BodyWorld(&player, (uint32_t)holder)[CutscenePose_BoneNode(model, attach->node)],
                CutscenePose_CharacterTransform(&player, (uint32_t)holder));
            Vector3 offset;
            memcpy(&offset, attach->position, sizeof(offset));
            Vector3 hand = Vector3Transform(offset, bone);
            held = Vector3Distance(hand, Vector3Transform((Vector3) { 0.0f, expected[n].grip, 0.0f }, place));
            origin = Vector3Distance(hand, Vector3Transform((Vector3) { 0.0f, 0.0f, 0.0f }, place));
        }
        CHECK(held < 0.001f && fabsf(origin - expected[n].grip) < 0.001f,
            "mfbt %s, frame %u: the pipe held by %s at %.3f m from its origin (%.4f m away)", expected[n].name, expected[n].frame,
            expected[n].holder, origin, held);
        CutscenePlayer_Close(&player);
    }
}

// The motorbike of seqdata1.bin of BIKE in scene/03/jd00 is drawn whole: its nodes without ID (0xFFFF), one without mesh
// (the parent of the front) and one with it, aren't alternative meshes of each other. The program frees the parked one
// (IBIK, with its own helmet) for the cutscene
static void CheckMotorbike(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "03/jd00", "seqdata1.bin", "BIKE", NULL, &player))
        return;
    int32_t bike = TestPlayer_FindCharacter(&player, "BIKE");
    CHECK(bike >= 0 && player.models[player.characterModels[bike].model].model.mesh.hiddenNodes == 0,
        "jd00 BIKE: the motorbike without hidden nodes");
    SCNMap_State state;
    bool loaded = true;
    int parked = player.hasMapSetup ? SCNMap_FindPackage(&player.mapSetup, "ibik") : -1;
    CHECK(parked >= 0 && (player.freedPackages[parked / 32] & (1u << (parked % 32))) != 0 &&
        SCNCutscene_MapAt(&player.program, &player.mapSetup, 0, &state) &&
        SCNMap_IsPackageKnown(&player.mapSetup, &state, "ibik", &loaded) && !loaded,
        "jd00 BIKE: the package of the parked motorbike is freed");
    CutscenePlayer_Close(&player);
}

// The hawk of the cutscene 0 of scene/01/op02 beats its wings: the program plays the sampled motion 0xE002 of M_TORI on
// it in a loop (ObjectMotion), the AUTH file has no motion
static void CheckHawk(const TestContext* context) {
    // The loop shows both the first and the last frames, then goes on from the one after the first, as the game
    SCNCutscene_ObjectState state = { 0xE002, 0.0f, SCNCUTSCENE_OBJECT_SPEED, 0.0f, 1.0f, SCNCUTSCENE_OBJECT_LOOP, 10 };
    CHECK(SCNCutscene_ObjectFrame(&state, 10.0f, 48.0f) == 0.0f && SCNCutscene_ObjectFrame(&state, 57.0f, 48.0f) == 47.0f &&
        SCNCutscene_ObjectFrame(&state, 58.0f, 48.0f) == 48.0f && SCNCutscene_ObjectFrame(&state, 59.0f, 48.0f) == 1.0f &&
        SCNCutscene_ObjectFrame(&state, 106.0f, 48.0f) == 48.0f && SCNCutscene_ObjectFrame(&state, 107.0f, 48.0f) == 1.0f,
        "object motions: frames of a loop");
    state.speed = -1.0f;
    CHECK(SCNCutscene_ObjectFrame(&state, 11.0f, 48.0f) == 47.0f && SCNCutscene_ObjectFrame(&state, 58.0f, 48.0f) == 0.0f,
        "object motions: frames of a loop backwards");
    state.speed = 1.0f;
    state.flags = 0;
    CHECK(SCNCutscene_ObjectFrame(&state, 59.0f, 48.0f) == 48.0f, "object motions: stopped at the last frame without the loop");
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op02", 0, NULL, &player))
        return;
    int32_t hawk = TestPlayer_FindCharacter(&player, "HAWK");
    CHECK(player.ran && hawk >= 0, "op02 cutscene 0: the hawk HAWK with its model");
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

// The kitten of the cutscene seqdata1.bin of CATA1 in scene/01/ju00 lies in its box and eats a dried fish
// (KCT_YOKOTAWARU_TABERU): a keyframe motion of the cats (type 20), with their own skeleton
static void CheckKitten(const TestContext* context) {
    const char* what = "ju00 seqdata1.bin of CATA1";
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "01/ju00", "seqdata1.bin", "CATA1", NULL, &player))
        return;
    int32_t kitten = TestPlayer_FindCharacter(&player, "CATM");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, kitten);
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
    for (int b = 0; b < (int)(sizeof(bicycles) / sizeof(bicycles[0])); b++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, "03/dxms", bicycles[b].cutscene, NULL, &player))
            continue;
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

// The angle in degrees that a node turns from its parent in a pose
static float NodeTurn(const CutscenePlayer_Model* model, int32_t node) {
    Matrix local = MatrixMultiply(model->pose[node], MatrixInvert(model->pose[model->model.mesh.nodes[node].parent]));
    return acosf(Clamp((local.m0 + local.m5 + local.m10 - 1.0f) / 2.0f, -1.0f, 1.0f)) * RAD2DEG;
}

// The middle of the vertices drawn around the hand of a side, in the space of its bone
static Vector3 DrawnHand(const CutscenePlayer_Model* model, int side) {
    int32_t hand = model->bodyNodes.arms[side][3];
    Matrix toHand = MatrixInvert(model->pose[hand]);
    Vector3 sum = Vector3Zero();
    float count = 0.0f;
    for (uint32_t m = 0; m < model->model.mesh.groupCount; m++) {
        const Mesh* mesh = &model->model.mesh.groups[m].mesh;
        for (int v = 0; v < mesh->vertexCount; v++) {
            Vector3 point = Vector3Transform((Vector3) { mesh->vertices[v * 3], mesh->vertices[v * 3 + 1], mesh->vertices[v * 3 + 2] }, toHand);
            if (Vector3Length(point) < 0.12f) {
                sum = Vector3Add(sum, point);
                count++;
            }
        }
    }
    return Vector3Scale(sum, count > 0.0f ? 1.0f / count : 0.0f);
}

// The hands of the body posed with the angles of the program (BodyHandPose): the hands of Megumi in CATA1 of scene/01/ju00,
// turned after their motion only to draw them, and those of Iwao at the table of the cutscene 2 of scene/01/jomo
static void CheckHandAngles(const TestContext* context) {
    CutscenePlayer player;
    if (TestPlayer_OpenSequence(context, "01/ju00", "seqdata0.bin", "CATA1", NULL, &player)) {
        int32_t megumi = TestPlayer_FindCharacter(&player, "MEGM");
        CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, megumi);
        CHECK(model != NULL && model->body, "ju00: Megumi");
        if (model != NULL && model->body) {
            // The call of the frame 560 turns the hand 0xFFBF by (4369, 2548, 0) in 10 frames, by 436 and 254 each one, and
            // is drawn a frame later
            static const struct { float frame; float x, y; } steps[] = { { 559.0f, 0.0f, 0.0f }, { 565.0f, 1744.0f, 1016.0f },
                { 700.0f, 4369.0f, 2548.0f } };
            for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
                player.time = steps[i].frame / AUTH_FRAME_RATE;
                CutscenePose_PoseCharacter(&player, (uint32_t)megumi);
                const float* angles = model->handAngles[1];
                float x = steps[i].x, y = steps[i].y;
                CHECK(fabsf(angles[0] - x) < 1.0f && fabsf(angles[1] - y) < 1.0f && fabsf(angles[2]) < 1.0f,
                    "ju00: the hand of Megumi at %.0f is turned (%.0f %.0f %.0f)", steps[i].frame, angles[0], angles[1], angles[2]);
            }
            int32_t hand = model->bodyNodes.arms[1][3];
            int32_t finger = MT5Mesh_FindNode(&model->model.mesh, 0x1C, MT5MESH_ANY_PARENT);
            CHECK(finger >= 0 && fabsf(NodeTurn(model, finger) - 14.0f) < 0.5f, "ju00: her fingers bend %.1f degrees",
                finger >= 0 ? NodeTurn(model, finger) : -1.0f);
            // Without the angles of the hand: the same bone, drawn elsewhere
            Matrix bone = model->pose[hand];
            Vector3 turned = DrawnHand(model, 1);
            for (uint32_t h = 0; h < player.program.handCount; h++) {
                SCNCutscene_Hand* call = &player.program.hands[h];
                if (call->function == SCNGAME_BODY_HAND_POSE)
                    memset(call->pose[0], 0, sizeof(call->pose[0]));
            }
            CutscenePose_PoseCharacter(&player, (uint32_t)megumi);
            float moved = Vector3Distance(DrawnHand(model, 1), turned);
            CHECK(memcmp(&bone, &model->pose[hand], sizeof(bone)) == 0 && moved > 0.005f && moved < 0.1f,
                "ju00: the angles move her drawn hand %.3f m, not its bone", moved);
        }
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenCutscene(context, "01/jomo", 2, NULL, &player)) {
        int32_t iwao = TestPlayer_FindCharacter(&player, "IWAO");
        CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, iwao);
        CHECK(model != NULL && model->body, "jomo 2: Iwao");
        if (model != NULL && model->body) {
            // At once, both hands
            player.time = 502.0f / AUTH_FRAME_RATE;
            CutscenePose_PoseCharacter(&player, (uint32_t)iwao);
            CHECK(model->handAngles[1][0] == -8192.0f && model->handAngles[0][0] == -4552.0f && model->handAngles[0][1] == 2184.0f,
                "jomo 2: the hands of Iwao are turned %.0f and (%.0f %.0f)", model->handAngles[1][0], model->handAngles[0][0],
                model->handAngles[0][1]);
        }
        CutscenePlayer_Close(&player);
    }
}

// The detailed hands of Lan Di in the cutscenes 7 and 8 of scene/01/op00, posed by HandPose: his fist, and the hand that he
// takes away from the face of Ryo. If one isn't loaded, the open hand of his body is drawn instead
static void CheckDetailedHands(const TestContext* context) {
    static const struct { uint32_t cutscene; float frame; int side; } cases[] = { { 7, 40.0f, 1 }, { 8, 150.0f, 0 } };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, "01/op00", cases[i].cutscene, NULL, &player))
            continue;
        int32_t character = TestPlayer_FindCharacter(&player, "SORY");
        CHECK(character >= 0 && player.hands != NULL, "op00 %u: Lan Di", cases[i].cutscene);
        if (character >= 0 && player.hands != NULL) {
            const CutscenePlayer_Hands* hands = &player.hands[character];
            CHECK(hands->loaded && hands->hands[0].loaded && hands->hands[1].loaded, "op00 %u: the detailed hands of Lan Di",
                cases[i].cutscene);
            player.time = cases[i].frame / AUTH_FRAME_RATE;
            CutscenePose_PoseCharacter(&player, (uint32_t)character);
            CutsceneHands_HiddenNodes(&player, (uint32_t)character, NULL);
            const CutscenePlayer_Hand* hand = &hands->hands[cases[i].side];
            CHECK(hand->shown && hand->posed, "op00 %u: his hand %d at %.0f is the detailed one, in the pose of the program",
                cases[i].cutscene, cases[i].side, cases[i].frame);
        }
        CutscenePlayer_Close(&player);
    }
}

// The motions of the packages with the name of a .bin file of the folder of the map: those of CHAIAUTH in scene/03/mend
static void CheckPackageMotions(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "03/mend", "seqdata5.bin", "CHAIAUTH", NULL, &player))
        return;
    bool found[2] = { false, false };
    for (uint32_t b = 0; b < player.bankCount; b++) {
        for (int i = 0; i < 2; i++)
            found[i] |= MOTN_FindMotion(&player.banks[b], 0x1047 + i) >= 0;
    }
    CHECK(found[0] && found[1], "mend seqdata5.bin of CHAIAUTH: the motions 0x1047 and 0x1048 of Ryo and Chai (%d, %d)", found[0], found[1]);
    CutscenePlayer_Close(&player);
}

// The motions that the programs play on the detailed hands (PlayHandMotion), two frames of them per frame, and how they stop
// or change them (HandControl): Lan Di in scene/01/op00 (20 times faster for two frames, then paused), and Tom in
// scene/03/mfsy and the boy of scene/01/jomo, whose motions are in a package
static void CheckHandMotions(const TestContext* context) {
    static const struct {
        const char* map;
        int32_t     cutscene;
        const char* file;
        const char* folder;
        const char* character;
        int         side;
        uint32_t    frame;      // Of the program
        const char* motion;
        float       motionFrame;
    } cases[] = {
        { "01/op00", 9, NULL, NULL, "SORY", 1, 212, "HMN_KOK_ENGETU_R", 40.0f },
        { "01/op00", 9, NULL, NULL, "SORY", 1, 213, "HMN_KOK_ENGETU_R", 80.0f },
        { "01/op00", 9, NULL, NULL, "SORY", 1, 226, "HMN_KOK_ENGETU_R", 80.0f },
        { "01/op00", 19, NULL, NULL, "SORY", 1, 100, "HMN_KOK_SHOUDA_R_0101", 80.0f },
        { "01/jomo", 2, NULL, NULL, "JAKR", 0, 740, "HMN_WHO_NINJIN_0122", 40.0f - 10.0f },
        { "03/mfsy", -1, "seqdata1.bin", "TOMOGORI", "TOM_", 1, 651, "HMN_YKB_LOOK_TOM", 0.0f },
        { "03/mfsy", -1, "seqdata1.bin", "TOMOGORI", "TOM_", 1, 660, "HMN_YKB_LOOK_TOM", 16.0f },
        { "03/mfsy", -1, "seqdata1.bin", "TOMOGORI", "TOM_", 1, 740, "HMN_YKB_LOOK_TOM", 116.0f },
        { "03/mfsy", -1, "seqdataA.bin", "M0W1", "TOM_", 0, 2610, "HMN_YKB_COFF_TOM", 22.0f },
        { "03/mfsy", -1, "seqdataA.bin", "M0W1", "TOM_", 0, 2750, "HMN_YKB_COFF_TOM", 38.0f },
    };
    CutscenePlayer player;
    bool open = false;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        bool same = i > 0 && cases[i].map == cases[i - 1].map && cases[i].cutscene == cases[i - 1].cutscene &&
            cases[i].file == cases[i - 1].file;
        if (!same) {
            if (open)
                CutscenePlayer_Close(&player);
            open = cases[i].cutscene >= 0 ? TestPlayer_OpenCutscene(context, cases[i].map, (uint32_t)cases[i].cutscene, NULL, &player) :
                TestPlayer_OpenSequence(context, cases[i].map, cases[i].file, cases[i].folder, NULL, &player);
        }
        if (!open)
            continue;
        int32_t character = TestPlayer_FindCharacter(&player, cases[i].character);
        bool loaded = character >= 0 && player.hands != NULL && player.hands[character].loaded;
        CHECK(loaded, "%s %s: the hands of %s", cases[i].map, cases[i].file != NULL ? cases[i].file : "", cases[i].character);
        if (!loaded)
            continue;
        player.time = SCNCutscene_DrawnFrame(cases[i].frame) / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)character);
        CutsceneHands_HiddenNodes(&player, (uint32_t)character, NULL);
        const CutscenePlayer_Hand* hand = &player.hands[character].hands[cases[i].side];
        CHECK(hand->shown && hand->motion != NULL && strcmp(hand->motion->name, cases[i].motion) == 0 &&
            fabsf(hand->motionFrame - cases[i].motionFrame) < 0.1f, "%s %d %s: %s at %u: %s, frame %.1f", cases[i].map, cases[i].cutscene,
            cases[i].file != NULL ? cases[i].file : "", cases[i].character, cases[i].frame, hand->motion != NULL ? hand->motion->name :
            "no motion", hand->motionFrame);
        // A pause that the program repeats every frame is kept once
        uint32_t controls = 0;
        for (uint32_t h = 0; h < player.program.handCount; h++)
            controls += player.program.hands[h].function == SCNGAME_HAND_CONTROL;
        CHECK(controls <= 12, "%s: %u HandControl calls", cases[i].map, controls);
    }
    if (open)
        CutscenePlayer_Close(&player);
}

// Degrees between where the face of a character looks and a point of the world, at a frame
static float LookError(CutscenePlayer* player, int32_t character, Vector3 point, uint32_t frame) {
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, character);
    player->time = frame / AUTH_FRAME_RATE;
    CutscenePose_PoseCharacter(player, (uint32_t)character);
    Matrix head = MatrixMultiply(CutscenePose_BodyWorld(player, (uint32_t)character)[model->bodyNodes.head],
        CutscenePose_CharacterTransform(player, (uint32_t)character));
    Vector3 to = Vector3Subtract(point, (Vector3) { head.m12, head.m13, head.m14 });
    return Vector3Angle((Vector3) { head.m0, head.m1, head.m2 }, to) * RAD2DEG;
}

// The same to the head of another character
static float LookErrorTo(CutscenePlayer* player, int32_t character, int32_t other, uint32_t frame) {
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, other);
    player->time = frame / AUTH_FRAME_RATE;
    CutscenePose_PoseCharacter(player, (uint32_t)other);
    return LookError(player, character, Vector3Transform(NodePosition(CutscenePose_BodyWorld(player, (uint32_t)other), model->bodyNodes.head),
        CutscenePose_CharacterTransform(player, (uint32_t)other)), frame);
}

// The heads that the program turns to a point (LookAt, LookAtStart)
static void CheckLooks(const TestContext* context) {
    CutscenePlayer player;
    // Ryo looks at the head of KISY from the frame 760 to the 1141, drawn one later
    if (TestPlayer_OpenSequence(context, "02/jd00", "seqdata1.bin", "KSBT", NULL, &player)) {
        int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR"), kisy = TestPlayer_FindCharacter(&player, "KISY");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ryo), * other = TestPlayer_ModelOf(&player, kisy);
        CHECK(model != NULL && model->body && other != NULL && other->body, "jd00 KSBT: Ryo and KISY");
        if (model != NULL && model->body && other != NULL && other->body) {
            float there = LookErrorTo(&player, ryo, kisy, 1000);
            Matrix pose = model->pose[model->bodyNodes.head];
            // The turn doesn't depend on the frames drawn before
            float last = LookErrorTo(&player, ryo, kisy, 1130);
            float again = LookErrorTo(&player, ryo, kisy, 1000);
            CHECK(there < 1.0f && last < 1.0f && again == there && memcmp(&pose, &model->pose[model->bodyNodes.head], sizeof(pose)) == 0,
                "jd00 KSBT: Ryo looks at KISY, off by %.2f and %.2f degrees", there, last);
            float before = LookErrorTo(&player, ryo, kisy, 760), first = LookErrorTo(&player, ryo, kisy, 761);
            CHECK(before > 10.0f && fabsf(first - before) < 2.0f, "jd00 KSBT: his head starts from %.1f degrees off, then %.1f", before, first);
            uint32_t end = player.sequence.duration - 1;
            player.gazeBusy = true; // As the motions say
            float motion = LookErrorTo(&player, ryo, kisy, 1000), after = LookErrorTo(&player, ryo, kisy, end);
            player.gazeBusy = false;
            CHECK(motion > 30.0f, "jd00 KSBT: the motion alone looks %.1f degrees off", motion);
            float back = LookErrorTo(&player, ryo, kisy, end);
            CHECK(fabsf(back - after) < 0.01f, "jd00 KSBT: then it is back to the motion (%.2f degrees)", back - after);
        }
        CutscenePlayer_Close(&player);
    }
    // LookAtStart called every frame starts again every time: the turn of YKHI to the letter is slow
    if (TestPlayer_OpenSequence(context, "01/d000", "seqdata3.bin", "DJHN_03", NULL, &player)) {
        int32_t ykhi = TestPlayer_FindCharacter(&player, "YKHI");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ykhi);
        CHECK(model != NULL && model->body && player.program.lookCount == 307, "d000 DJHN_03: %u calls turn the head of YKHI",
            player.program.lookCount);
        if (model != NULL && model->body) {
            Vector3 first = { 0 }, last = { 0 }, now;
            float fastest = 0.0f;
            bool looks = true;
            for (uint32_t frame = 680; frame <= 780; frame++) {
                player.time = frame / AUTH_FRAME_RATE;
                looks &= CutsceneLookAt_Direction(&player, (uint32_t)ykhi, &now);
                if (frame == 680)
                    first = now;
                else
                    fastest = fmaxf(fastest, Vector3Angle(last, now) * RAD2DEG);
                last = now;
            }
            float turned = Vector3Angle(first, last) * RAD2DEG;
            CHECK(looks && fastest > 0.03f && fastest < 0.3f && turned > 3.0f, "d000 DJHN_03: YKHI turns %.1f degrees in 100 frames, %.2f in a frame",
                turned, fastest);
        }
        CutscenePlayer_Close(&player);
    }
    // The thread that turns the head of Ryo has ended before the cutscene: the program sets its variable to 0
    if (TestPlayer_OpenSequence(context, "01/ju00", "seqdata2.bin", "CATA1", NULL, &player)) {
        CHECK(player.program.lookCount == 0, "ju00 CATA1: %u calls turn a head", player.program.lookCount);
        CutscenePlayer_Close(&player);
    }
}

// The pitch of the head of a character from its torso at a frame, in degrees, positive down
static float HeadPitch(CutscenePlayer* player, int32_t character, uint32_t frame, bool motionOnly) {
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, character);
    player->time = frame / AUTH_FRAME_RATE;
    player->gazeBusy = motionOnly;
    CutscenePose_ComputeBody(player, (uint32_t)character);
    player->gazeBusy = false;
    Matrix torso = model->pose[model->bodyNodes.torso], head = model->pose[model->bodyNodes.head];
    return Vector3Angle((Vector3) { torso.m0, torso.m1, torso.m2 }, (Vector3) { head.m0, head.m1, head.m2 }) * RAD2DEG - 90.0f;
}

// How far the motions turn the heads: up to the reach of the neck, unless the program frees it (Neck)
static void CheckNecks(const TestContext* context) {
    CutscenePlayer player;
    // Nothing frees the neck of Fuku-san when he bows in the cutscene 0 of scene/03/ydma
    if (TestPlayer_OpenCutscene(context, "03/ydma", 0, NULL, &player)) {
        int32_t fuku = TestPlayer_FindCharacter(&player, "FUKU");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, fuku);
        CHECK(model != NULL && model->body, "ydma cutscene 0: Fuku-san");
        if (model != NULL && model->body) {
            float motion = HeadPitch(&player, fuku, 617, true), head = HeadPitch(&player, fuku, 617, false);
            CHECK(motion > 45.0f && fabsf(head - 22.5f) < 0.1f, "ydma cutscene 0: the motion bends the head of Fuku-san %.1f degrees, the neck %.1f",
                motion, head);
            float last = HeadPitch(&player, fuku, 500, false), fastest = 0.0f, lowest = last;
            for (uint32_t frame = 501; frame < 800; frame++) {
                float now = HeadPitch(&player, fuku, frame, false);
                fastest = fmaxf(fastest, fabsf(now - last));
                lowest = fmaxf(lowest, now);
                last = now;
            }
            CHECK(fastest < 5.7f && lowest < 22.6f, "ydma cutscene 0: his head turns %.2f degrees in a frame at most, %.1f down", fastest, lowest);
            CHECK(HeadPitch(&player, fuku, 617, false) == head, "ydma cutscene 0: the same after other frames");
        }
        CutscenePlayer_Close(&player);
    }
    // Neck(IWAO, -1) is called before the cutscene 10 of scene/01/op00
    if (TestPlayer_OpenCutscene(context, "01/op00", 10, NULL, &player)) {
        int32_t iwao = TestPlayer_FindCharacter(&player, "IWAO");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, iwao);
        CHECK(model != NULL && model->body && player.program.neckCount > 0 && player.program.necks[0].value == SCNCUTSCENE_NECK_FREE,
            "op00 cutscene 10: the necks are free");
        if (model != NULL && model->body) {
            float motion = HeadPitch(&player, iwao, 239, true), head = HeadPitch(&player, iwao, 239, false);
            CHECK(motion > 60.0f && motion == head, "op00 cutscene 10: the head of Iwao goes %.1f degrees down, as its motion says %.1f", head, motion);
        }
        CutscenePlayer_Close(&player);
    }
    CHECK(CutsceneLookAt_NeckSide(-1) == 0.0f && fabsf(CutsceneLookAt_NeckSide(0) - 61.875f) < 0.001f &&
        fabsf(CutsceneLookAt_NeckSide(2) - 78.75f) < 0.001f, "the neck turns up to 61.9 degrees with 0 and 78.8 with 2");
}

// The pose of a character at a frame, in the space of the map. Free the returned array with free
static Matrix* PoseAt(CutscenePlayer* player, int32_t character, uint32_t frame, bool blended) {
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, character);
    SCNCutscene_MotionBlend off = { .character = player->sequence.characters[character].idValue }, *blends = player->program.blends;
    uint32_t count = player->program.blendCount;
    if (!blended) {
        player->program.blends = &off;
        player->program.blendCount = 1;
    }
    player->time = frame / AUTH_FRAME_RATE;
    CutscenePose_ComputeBody(player, (uint32_t)character);
    player->program.blends = blends;
    player->program.blendCount = count;
    Matrix* pose = malloc((model->model.mesh.nodeCount + 1) * sizeof(Matrix));
    Matrix place = CutscenePose_CharacterTransform(player, (uint32_t)character);
    for (uint32_t i = 0; pose != NULL && i < model->model.mesh.nodeCount; i++)
        pose[i] = MatrixMultiply(model->pose[i], place);
    return pose;
}

// How far the part of the body that moves most from the torso goes between two frames, with the motions blended or not
static float PoseStep(CutscenePlayer* player, int32_t character, uint32_t frame, bool blended, uint32_t to, bool toBlended) {
    Matrix* a = PoseAt(player, character, frame, blended), *b = PoseAt(player, character, to, toBlended);
    const MT5Pose_Body* body = &TestPlayer_ModelOf(player, character)->bodyNodes;
    int32_t torso = body->torso, parts[] = { body->head, body->arms[0][1], body->arms[0][2], body->arms[0][3], body->arms[1][1],
        body->arms[1][2], body->arms[1][3], body->legs[0][1], body->legs[0][2], body->legs[1][1], body->legs[1][2] };
    float most = 0.0f;
    for (uint32_t i = 0; a != NULL && b != NULL && torso >= 0 && i < sizeof(parts) / sizeof(parts[0]); i++) {
        if (parts[i] < 0)
            continue;
        Matrix from = a[parts[i]], to = b[parts[i]];
        most = fmaxf(most, Vector3Distance((Vector3) { from.m12 - a[torso].m12, from.m13 - a[torso].m13, from.m14 - a[torso].m14 },
            (Vector3) { to.m12 - b[torso].m12, to.m13 - b[torso].m13, to.m14 - b[torso].m14 }));
    }
    free(a);
    free(b);
    return most;
}

// The motions start from the last pose of the one before, in 5 frames
static void CheckMotionBlend(const TestContext* context) {
    CutscenePlayer player;
    // The motion 0x101A of ITOH starts at the frame 620, without a cut of the camera
    if (TestPlayer_OpenSequence(context, "03/jd00", "seqdata1.bin", "BIKE", NULL, &player)) {
        int32_t itoh = TestPlayer_FindCharacter(&player, "ITOH");
        CHECK(itoh >= 0 && TestPlayer_ModelOf(&player, itoh)->body, "jd00 BIKE: Ito");
        if (itoh >= 0) {
            float jump = PoseStep(&player, itoh, 619, false, 620, false), most = 0.0f;
            for (uint32_t frame = 620; frame < 626; frame++)
                most = fmaxf(most, PoseStep(&player, itoh, frame - 1, true, frame, true));
            CHECK(jump > 0.3f && most < jump * 0.5f, "jd00 BIKE: Ito goes to his next motion by %.3f m a frame at most, not %.3f at once", most, jump);
            CHECK(PoseStep(&player, itoh, 619, true, 619, false) == 0.0f && PoseStep(&player, itoh, 623, true, 623, false) > 0.001f &&
                PoseStep(&player, itoh, 624, true, 624, false) == 0.0f, "jd00 BIKE: from the frame 620 to the 623");
        }
        CutscenePlayer_Close(&player);
    }
    // MotionFlags(AKIR, 2, 0x40) is called before seqdata1.bin of D0W0 in scene/01/d000
    if (TestPlayer_OpenSequence(context, "01/d000", "seqdata1.bin", "D0W0", NULL, &player)) {
        int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
        CHECK(ryo >= 0 && !SCNCutscene_BlendsMotionsAt(&player.program, player.sequence.characters[ryo].idValue, 10) &&
            SCNCutscene_BlendsMotionsAt(&player.program, 0, 10), "d000 seqdata1: the motions of Ryo aren't blended, those of the others are");
        CutscenePlayer_Close(&player);
    }
    // The motions that start at a cut of the camera aren't blended
    if (TestPlayer_OpenSequence(context, "02/ms8a", "seqdata7.bin", "MS8A", NULL, &player)) {
        uint32_t cuts = 0, blended = 0, wrong = 0;
        for (uint32_t i = 0; i < player.sequence.commandCount; i++) {
            const AUTH_Command* command = &player.sequence.commands[i];
            int32_t character = -1;
            for (uint32_t c = 0; command->opcode == AUTH_COMMAND_MOTION && c < player.sequence.characterCount; c++)
                if (player.sequence.characters[c].idValue == Arg(command, 0))
                    character = TestPlayer_FindCharacter(&player, player.sequence.characters[c].id);
            if (character < 0 || !TestPlayer_ModelOf(&player, character)->body || command->frame == 0)
                continue;
            bool cut = AUTH_IsCut(&player.sequence.camera[AUTH_CAMERA_X], command->frame);
            bool same = PoseStep(&player, character, command->frame, true, command->frame, false) == 0.0f;
            cuts += cut;
            blended += !same;
            wrong += cut && !same;
        }
        CHECK(cuts > 0 && blended > 0 && wrong == 0, "ms8a seqdata7: %u motions start at a cut, %u are blended, %u of them at a cut", cuts, blended, wrong);
        CutscenePlayer_Close(&player);
    }
}

// The share of the twist of the arms that their upper halves leave out (ArmTwist)
static void CheckArmTwist(const TestContext* context) {
    CutscenePlayer player;
    // The arms of TAIJ are twisted about 70 degrees through seqdata7.bin of MS8A, near the camera
    if (TestPlayer_OpenSequence(context, "02/ms8a", "seqdata7.bin", "MS8A", NULL, &player)) {
        int32_t taij = TestPlayer_FindCharacter(&player, "TAIJ");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, taij);
        CHECK(model != NULL && model->body, "ms8a seqdata7: Taijin");
        if (model != NULL && model->body) {
            float angles[2] = { 0 }, first[2] = { 0 }, again[2] = { 0 };
            player.time = 10.0f / AUTH_FRAME_RATE;
            CutsceneArms_Twist(&player, (uint32_t)taij, first);
            player.time = 600.0f / AUTH_FRAME_RATE;
            CHECK(CutsceneArms_Twist(&player, (uint32_t)taij, angles), "ms8a seqdata7: his arms turn back");
            player.armsBusy = true;
            Matrix* motion = PoseAt(&player, taij, 600, true);
            player.armsBusy = false;
            Matrix* drawn = PoseAt(&player, taij, 600, true);
            for (int side = 0; motion != NULL && drawn != NULL && side < 2; side++) {
                const int32_t* arm = model->bodyNodes.arms[side];
                float twist = MT5Pose_ArmTwist(&model->model.mesh, &model->bodyNodes, side, motion);
                Matrix turn = MatrixMultiply(drawn[arm[1]], MatrixInvert(motion[arm[1]]));
                CHECK(fabsf(twist) * RAD2DEG > 60.0f && fabsf(angles[side] / twist - 0.5f) < 0.05f && fabsf(first[side]) < fabsf(angles[side]) * 0.3f,
                    "ms8a seqdata7: the motion twists the arm %d %.0f degrees, half goes little by little: %.0f", side, twist * RAD2DEG,
                    angles[side] * RAD2DEG);
                CHECK(fabsf(atan2f(turn.m6, turn.m5) + angles[side]) < 0.01f && turn.m0 > 0.999f,
                    "ms8a seqdata7: the upper arm turns %.0f degrees around its length", atan2f(turn.m6, turn.m5) * RAD2DEG);
                CHECK(memcmp(&motion[arm[2]], &drawn[arm[2]], sizeof(Matrix)) == 0 && memcmp(&motion[arm[3]], &drawn[arm[3]], sizeof(Matrix)) == 0,
                    "ms8a seqdata7: the forearm and the hand stay");
            }
            free(motion);
            free(drawn);
            player.time = 10.0f / AUTH_FRAME_RATE;
            CutsceneArms_Twist(&player, (uint32_t)taij, again);
            CHECK(again[0] == first[0] && again[1] == first[1], "ms8a seqdata7: the same going back");
        }
        CutscenePlayer_Close(&player);
    }
    // ArmTwist(0) at the start of seqdata1.bin of CATA1 in scene/01/ju00
    if (TestPlayer_OpenSequence(context, "01/ju00", "seqdata1.bin", "CATA1", NULL, &player)) {
        float angles[2];
        int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
        player.time = 100.0f / AUTH_FRAME_RATE;
        CHECK(ryo >= 0 && SCNCutscene_ArmTwistAt(&player.program, 100) == 0.0f && !CutsceneArms_Twist(&player, (uint32_t)ryo, angles),
            "ju00 CATA1: the arms as the motions say");
        CutscenePlayer_Close(&player);
    }
}

// The call of EyesLook of a character at a frame of the program, NULL if none
static const SCNCutscene_Face* EyesCallAt(const CutscenePlayer* player, const char* id, uint32_t frame) {
    for (uint32_t i = 0; i < player->program.faceCount; i++) {
        const SCNCutscene_Face* call = &player->program.faces[i];
        if (call->function == SCNGAME_EYES && call->frame == frame && memcmp(&call->character, id, 4) == 0)
            return call;
    }
    return NULL;
}

// The points where the eyes look that the program takes from another character (GetPosition), in the cutscene 0 of
// scene/02/gmct
static void CheckEyesPoints(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "02/gmct", 0, NULL, &player))
        return;
    int32_t jimmy = TestPlayer_FindCharacter(&player, "JIMY");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, jimmy);
    const SCNCutscene_Face* hand = EyesCallAt(&player, "AKIR", 380), * end = EyesCallAt(&player, "AKIR", 1193);
    CHECK(model != NULL && model->body && hand != NULL && end != NULL, "gmct cutscene 0: Jimmy and the calls of the eyes of Ryo");
    if (model != NULL && model->body && hand != NULL && end != NULL) {
        Vector3 point = { 0 };
        player.time = 900 / AUTH_FRAME_RATE;
        bool known = CutsceneLookAt_EyesPoint(&player, hand, &point);
        player.time = SCNCutscene_DrawnFrame(380) / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)jimmy);
        Vector3 there = Vector3Transform(NodePosition(CutscenePose_BodyWorld(&player, (uint32_t)jimmy), model->bodyNodes.arms[1][3]),
            CutscenePose_CharacterTransform(&player, (uint32_t)jimmy));
        CHECK(known && Vector3Distance(point, there) < 0.001f && Vector3Length(point) > 1.0f,
            "gmct cutscene 0: Ryo looks at where the hand of Jimmy was at 380, %.3f m from it", Vector3Distance(point, there));
        // X and Z are constants of the program, Y that of his arm
        known = CutsceneLookAt_EyesPoint(&player, end, &point);
        CHECK(known && fabsf(point.x - 3.76f) < 0.001f && fabsf(point.z + 3.17f) < 0.001f && point.y > 1.0f && point.y < 1.6f,
            "gmct cutscene 0: at the end he looks at (%.2f, %.2f, %.2f)", point.x, point.y, point.z);
    }
    CutscenePlayer_Close(&player);
}

// Where the program places a character with SetPosition and SetAngle at a frame of it, without where it is attached
static bool ProgramPlace(CutscenePlayer* player, const char* id, uint32_t frame, float position[3], float angle[3]) {
    uint32_t idValue;
    memcpy(&idValue, id, 4);
    memset(position, 0, 3 * sizeof(float));
    memset(angle, 0, 3 * sizeof(float));
    return SCNCutscene_PlaceAt(&player->program, idValue, frame, position, angle);
}

// What the programs place where they read that another character is (GetPosition, then SetPosition): the copies of the
// mirror that turns in seqdata1.bin of KKYB of scene/02/jomo, each one where it was a frame before the previous one, and
// the can that falls from the hand of Yukihisa in DJHN_04 of scene/01/d000, from where it was in it
static void CheckPlacedFromReads(const TestContext* context) {
    CutscenePlayer player;
    if (TestPlayer_OpenSequence(context, "02/jomo", "seqdata1.bin", "KKYB", NULL, &player)) {
        int32_t mirror = TestPlayer_FindCharacter(&player, "HOMR");
        CHECK(mirror >= 0, "jomo KKYB: the mirror HOMR");
        float worst = 0.0f, worstAngle = 0.0f, moved = 0.0f;
        for (int copy = 1; copy <= 9 && mirror >= 0; copy++) {
            float position[3], angle[3];
            char id[5];
            snprintf(id, sizeof(id), "HBL%d", copy);
            bool placed = ProgramPlace(&player, id, 700, position, angle);
            CHECK(placed, "jomo KKYB: %s placed", id);
            uint32_t frame = SCNCutscene_DrawnFrame((uint32_t)(701 - copy));
            Vector3 there = CutscenePose_CurvePosition(&player, (uint32_t)mirror, frame);
            float turn = AUTH_CurveValue(&player.sequence.characters[mirror].curves[AUTH_CHARACTER_ROTATION_X],
                frame / AUTH_FRAME_RATE, 0.0f);
            worst = fmaxf(worst, Vector3Distance(there, (Vector3) { position[0], position[1], position[2] }));
            worstAngle = fmaxf(worstAngle, fabsf(remainderf(turn - angle[0], 360.0f)));
            moved = fmaxf(moved, fabsf(position[1] - CutscenePose_CurvePosition(&player, (uint32_t)mirror, 701).y));
        }
        CHECK(worst < 0.001f && worstAngle < 0.02f && moved > 0.1f,
            "jomo KKYB: the copies at %.4f m and %.3f degrees of the mirror at the frames before, up to %.3f m behind it", worst,
            worstAngle, moved);
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenSequence(context, "01/d000", "seqdata4.bin", "DJHN_04", NULL, &player)) {
        const CutscenePlayer_Placed* can = TestPlayer_FindPlaced(&player, "CAN1");
        CHECK(can != NULL, "d000 DJHN_04: the can CAN1");
        Matrix hand, first, last;
        bool known = can != NULL;
        const uint32_t frames[3] = { 1106, 1107, 1119 };
        Matrix* transforms[3] = { &hand, &first, &last };
        for (int i = 0; i < 3 && known; i++) {
            player.time = SCNCutscene_DrawnFrame(frames[i]) / AUTH_FRAME_RATE;
            known = CutscenePose_ProgramTransform(&player, can, transforms[i]);
        }
        CHECK(known, "d000 DJHN_04: the can is placed");
        // Its speed grows 0.007 per frame, from the frame 1107: 0.007 * (1 + 2 + ... + 13)
        if (known)
            CHECK(fabsf(first.m13 - last.m13 - 0.007f * 90.0f) < 0.002f && fabsf(first.m12 - last.m12) < 0.001f &&
                fabsf(first.m14 - last.m14) < 0.001f && fabsf(hand.m13 - first.m13) < 0.05f && hand.m13 > 0.9f,
                "d000 DJHN_04: the can falls from %.3f (%.3f in the hand) to %.3f", first.m13, hand.m13, last.m13);
        CutscenePlayer_Close(&player);
    }
}

// When Ryo gets off the bus in scene/03/mend, his right hand, with the bag BAG0, is on his shoulder: the program plays the
// motion 657 of the left arm mirrored on the right one (PartMotion, last argument)
static void CheckMirroredPart(const TestContext* context) {
    const char* what = "mend seqdataB.bin of BUSAUTH";
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "03/mend", "seqdatab.bin", "BUSAUTH", NULL, &player))
        return;
    int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ryo);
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

// When Ryo leaves the ship in scene/03/mend, the program plays at 30 the motion 657 on his right arm, which takes its place
// in 5 frames, from the frame 31 to 35, instead of at once
static void CheckPartBlend(const TestContext* context) {
    const char* what = "mend seqdata1.bin of TRAPAUTH";
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "03/mend", "seqdata1.bin", "TRAPAUTH", NULL, &player))
        return;
    int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ryo);
    CHECK(model != NULL && model->body, "%s: Ryo", what);
    if (model != NULL && model->body) {
        Vector3 hands[8], first = Vector3Zero();
        float most = 0.0f, total = 0.0f;
        for (int i = 0; i < 8; i++) {
            player.time = (29.0f + i) / AUTH_FRAME_RATE;
            CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
            // From the torso, as he walks
            Matrix torso = MatrixInvert(model->pose[model->bodyNodes.torso]);
            hands[i] = Vector3Transform(NodePosition(model->pose, model->bodyNodes.arms[1][3]), torso);
            float moved = i > 0 ? Vector3Distance(hands[i], hands[i - 1]) : 0.0f;
            most = fmaxf(most, moved);
            Test_Info("%s: the right hand moves %.3f at %d", what, moved, 29 + i);
        }
        first = hands[1];
        total = Vector3Distance(hands[6], first);
        CHECK(total > 0.1f && most < total * 0.4f, "%s: the right hand moves %.3f, up to %.3f in a frame", what, total, most);
    }
    // The weights: up at each frame from the call, then down from where it is, and the motion called meanwhile after it
    SCNCutscene_PartMotion calls[] = {
        { .frame = 10, .character = 1, .motion = 5 }, { .frame = 13, .character = 1 },
        { .frame = 20, .character = 1, .motion = 6 }, { .frame = 40, .character = 1, .motion = 7 },
        { .frame = 0, .character = 2, .motion = 8, .before = 30, .carried = true },
    };
    SCNCutscene program = { .partMotions = calls, .partMotionCount = 4 };
    const struct { float time; uint32_t motion; float current, weight; } expected[] = {
        { 9.0f, 0, 0.0f, 0.0f }, { 10.0f, 5, 0.0f, 0.2f }, { 12.0f, 5, 2.0f, 0.6f }, { 13.0f, 5, 3.0f, 0.6f }, { 15.0f, 5, 5.0f, 0.2f },
        { 16.0f, 0, 0.0f, 0.0f }, { 20.0f, 6, 0.0f, 0.2f }, { 24.0f, 6, 4.0f, 1.0f }, { 39.0f, 6, 19.0f, 1.0f },
        { 40.0f, 6, 20.0f, 1.0f }, { 44.0f, 6, 24.0f, 0.2f }, { 45.0f, 7, 0.0f, 0.2f }, { 49.0f, 7, 4.0f, 1.0f },
    };
    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        float current = 0.0f, weight = 0.0f;
        const SCNCutscene_PartMotion* part = SCNCutscene_PartMotionAt(&program, 1, expected[i].time, &current, &weight);
        CHECK((part != NULL ? part->motion : 0) == expected[i].motion && fabsf(current - expected[i].current) < 1e-3f &&
            fabsf(weight - expected[i].weight) < 1e-3f, "Part motion at %.0f: %u, frame %.1f, weight %.2f", expected[i].time,
            part != NULL ? part->motion : 0, current, weight);
    }
    program = (SCNCutscene) { .partMotions = &calls[4], .partMotionCount = 1 };
    float current = 0.0f, weight = 0.0f;
    CHECK(SCNCutscene_PartMotionAt(&program, 2, 0.0f, &current, &weight) != NULL && current == 30.0f && weight == 1.0f,
        "Part motion from before the cutscene: frame %.1f, weight %.2f", current, weight);
    CutscenePlayer_Close(&player);
}

// At the end of the cutscene 5 of scene/03/dxms, Ryo turns to his right with the turn to the left AKI_AKI_WALK090_L
// mirrored (last argument of the command at the frame 1072), and goes on walking from where it leaves him at 1090
static void CheckMirroredTurn(const TestContext* context) {
    const char* what = "dxms cutscene 4";
    char path[1024];
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "03/dxms", 4, NULL, &player))
        return;
    int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ryo);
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
    const char* what = "dxms cutscene 4";
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "03/dxms", 4, NULL, &player))
        return;
    int32_t dog = TestPlayer_FindCharacter(&player, "DOG_");
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, dog);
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
        TestPlayer_MapPath(context, images[i].map, path);
        MAPINFO_File file;
        MapScene_Options options = { .date = true, .hour = 1 };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            CHECK(false, "%s: map loaded", images[i].map);
            continue;
        }
        MapSceneDate_Set(&scene, images[i].date);
        TestPlayer_WaitDate();
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, images[i].map, images[i].cutscene, &scene, &player)) {
            MapScene_Free(&scene);
            continue;
        }
        player.time = images[i].frame / AUTH_FRAME_RATE;
        CutsceneModels_Update(&player);
        const CutscenePlayer_Model* loaded = TestPlayer_ModelOf(&player, TestPlayer_FindCharacter(&player, images[i].character));
        const char* model = loaded != NULL ? GetFileNameWithoutExt(loaded->path) : "";
        CHECK(Text_EqualsIgnoreCase(model, images[i].model), "%s, frame %u, %d December: %s is %s, expected %s", images[i].map,
            images[i].frame, images[i].date.day, images[i].character, model, images[i].model);
        CutscenePlayer_Close(&player);
        MapScene_Free(&scene);
    }
}

// The door that the program searches by a position in the cutscene 36 of scene/02/jomo: it leaves it open for Ryo, who
// comes in through it, and closes it from the frame 1140 to 1195
static void CheckOpenDoor(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "02/jomo", 36, NULL, &player))
        return;
    const CutscenePlayer_Placed* door = NULL;
    for (uint32_t i = 0; i < player.placedCount && door == NULL; i++) {
        if (strncmp(player.placed[i].id, "dor", 3) == 0 && player.placed[i].model >= 0)
            door = &player.placed[i];
    }
    CHECK(door != NULL, "02/jomo cutscene 36: a door placed by the program");
    if (door != NULL) {
        const SCNCutscene_Image* image = SCNCutscene_ImageAt(&player.program, door->idValue, 0);
        CHECK(image != NULL && image->door && strcmp(image->name, "DR15_026") == 0, "02/jomo cutscene 36: %s is the door %s of the record %d",
            door->id, image != NULL ? image->name : "", image != NULL ? (int)image->record : -1);
        float position[3] = { 0 }, angle[3] = { 0 };
        CHECK(SCNCutscene_PlaceAt(&player.program, door->idValue, 0, position, angle) &&
            hypotf(position[0] - 4.0f, position[2] + 2.2f) < 1.0f, "02/jomo cutscene 36: %s at %g, %g", door->id, position[0], position[2]);
        static const struct {
            uint32_t    frame;
            float       least, most;
        } moves[] = { { 0, 0.75f, 0.75f }, { 1100, 0.75f, 0.75f }, { 1170, 0.1f, 0.65f }, { 1210, 0.0f, 0.0f } };
        for (uint32_t i = 0; i < sizeof(moves) / sizeof(moves[0]); i++) {
            SCNCutscene_Transform leaf = { 0 };
            CHECK(SCNCutscene_NodeAt(&player.program, door->idValue, 7, moves[i].frame, &leaf) &&
                leaf.position[0] >= moves[i].least && leaf.position[0] <= moves[i].most,
                "02/jomo cutscene 36, frame %u: the leaf of %s moved %g m", moves[i].frame, door->id, leaf.position[0]);
        }
    }
    CutscenePlayer_Close(&player);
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
    } doors[] = { { "01/jomo", 35, "dor0", 11, "DR01_015" }, { "02/jomo", 40, "dor0", 11, "DR01_015" },
        { "03/jomo", 41, "dor0", 11, "DR01_015" }, { "03/jomo", 38, "dor0", 11, "DR01_015" },
        { "03/jomo", 39, "dor4", 2, "DR15_026" } };
    for (uint32_t d = 0; d < sizeof(doors) / sizeof(doors[0]); d++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenCutscene(context, doors[d].map, doors[d].cutscene, NULL, &player))
            continue;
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
            MAPINFO_File mapinfo;
            bool loaded = MAPINFO_Load(player.path, &mapinfo);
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

// The door of the travel agency of scene/02/d000 (the record 25) in seqdata3.bin of CTERMO1: a thread of the program hides
// it while it is the door near Ryo, and the cutscene moves its two leaves, DOR1 and DOR2. In the other cutscenes of the
// same event Ryo is far from it
static void CheckHiddenDoor(const TestContext* context) {
    static const struct {
        const char* name;
        uint32_t    hidden;     // Record plus 1
    } cutscenes[] = { { "seqdata1.bin", 0 }, { "seqdata2.bin", 0 }, { "seqdata3.bin", 26 } };
    for (uint32_t n = 0; n < sizeof(cutscenes) / sizeof(cutscenes[0]); n++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, "02/d000", cutscenes[n].name, "CTERMO1", NULL, &player))
            continue;
        CHECK_EQ(player.program.hiddenDoor, cutscenes[n].hidden, "02/d000 CTERMO1: door hidden by the program");
        MAPINFO_File mapinfo;
        if (cutscenes[n].hidden > 0 && MAPINFO_Load(player.path, &mapinfo)) {
            int32_t leaves[2] = { TestPlayer_FindCharacter(&player, "DOR1"), TestPlayer_FindCharacter(&player, "DOR2") };
            CHECK(leaves[0] >= 0 && leaves[1] >= 0, "02/d000 %s: models of DOR1 and DOR2", cutscenes[n].name);
            for (uint32_t i = 0; i < mapinfo.doorCount && leaves[0] >= 0 && leaves[1] >= 0; i++) {
                const MAPINFO_Door* door = &mapinfo.doors[i];
                if (door->record + 1 != (int32_t)cutscenes[n].hidden)
                    continue;
                player.time = 0.0f;
                Matrix left = CutscenePose_CharacterTransform(&player, (uint32_t)leaves[0]);
                Matrix right = CutscenePose_CharacterTransform(&player, (uint32_t)leaves[1]);
                float distance = hypotf((left.m12 + right.m12) * 0.5f - door->position[0],
                    (left.m14 + right.m14) * 0.5f - door->position[2]);
                CHECK(distance < 0.05f, "02/d000 %s: the leaves at %g m from the door %s", cutscenes[n].name, distance, door->model);
            }
            MAPINFO_Free(&mapinfo);
        }
        CutscenePlayer_Close(&player);
    }
}

// The two quilts of the bed of Ryo in scene/01/jomo, both hidden by their script (Flags without DISP): FUT2, of the made
// bed, is in the lists of the rooms of the program, and FUT1 is a prop of the scene where he wakes up, not drawn in the
// cutscenes that don't show it, e.g. 16 (Ryo lies dressed on the bed, and the program puts FUT2 under the ground)
static void CheckProps(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/jomo", 16, NULL, &player))
        return;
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

// The dreams of Ryo are played without the house, whose package MPK00 the program frees before them, nor its furniture; the
// other cutscenes of the map have both
static void CheckDreams(const TestContext* context) {
    static const struct {
        const char* map;
        const char* name;
        const char* folder;
        bool        house;
    } cutscenes[] = {
        { "02/jomo", "seqdata1.bin", "KKYB", false }, { "02/jomo", "seqdata2.bin", "KKYC", false },
        { "03/jomo", "seqdata0.bin", "KKYA", false }, { "03/jomo", "seqdata3.bin", "KKYD", false },
        { "03/jomo", "seqdata4.bin", "KKYE", false }, { "03/jomo", "seqdata5.bin", "KKYF", false },
        { "02/jomo", "seqdata0.bin", "BEBF", true },
    };
    for (uint32_t i = 0; i < sizeof(cutscenes) / sizeof(cutscenes[0]); i++) {
        // The scene gives the packages with which the map starts
        char path[1024];
        MAPINFO_File file;
        TestPlayer_MapPath(context, cutscenes[i].map, path);
        MapScene_Options options = { .date = true };
        MapScene scene;
        if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
            CHECK(false, "%s: map loaded", cutscenes[i].map);
            continue;
        }
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, cutscenes[i].map, cutscenes[i].name, cutscenes[i].folder, &scene, &player)) {
            MapScene_Free(&scene);
            continue;
        }
        // The tree, the ship and the cave of three of them are models of their own packages
        int house = SCNMap_FindPackage(&player.mapSetup, "MPK00");
        uint32_t slots = 0;
        for (int s = 0; s < SCNMAP_SLOTS; s++)
            slots += player.program.mapStart.slotPackages[s] == house;
        CHECK(house >= 0 && (slots > 0) == cutscenes[i].house && player.program.mapFreed == !cutscenes[i].house,
            "%s of %s: %u models of the house", cutscenes[i].name, cutscenes[i].folder, slots);
        static const char* const furniture[] = { "FUT1", "TOKE", "TEL_" };
        for (uint32_t c = 0; c < 3; c++) {
            // The script of the clock has no flags
            CHRT_Character character = { .flags = c != 1 };
            snprintf(character.id, sizeof(character.id), "%s", furniture[c]);
            // FUT1, the quilt of another scene, is a prop
            CHECK((cutscenes[i].house && c == 0) || CutscenePose_MapCharacterHidden(&player, &character) == !cutscenes[i].house,
                "%s of %s: %s", cutscenes[i].name, cutscenes[i].folder, furniture[c]);
        }
        CutscenePlayer_Close(&player);
        MapScene_Free(&scene);
    }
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

// Wang Guang Ji has no detailed face: in the cutscene seqdata7.bin of DJHN_07 of scene/01/d000 his voices open and close
// the jaw of his body (KHI_L.chrm), which is closed again at the end
static void CheckJaws(const TestContext* context) {
    const char* what = "d000 seqdata7.bin of DJHN_07";
    CutscenePlayer player;
    if (!TestPlayer_OpenSequence(context, "01/d000", "seqdata7.bin", "DJHN_07", NULL, &player))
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
    Test_Info("%s: YKHI jaw open at %u of %u frames, %u changes, moved at %u", what, open, player.sequence.duration, changes, moved);
    CutsceneSounds_Free();
    CutscenePlayer_Close(&player);
}

// What the program does at a frame is drawn at the next one of the cutscene (SCNCUTSCENE_PROGRAM_DELAY), where the camera
// cuts: a frame before, in the last one of the shot, everything is as it was
typedef struct {
    const char* map;
    int         cutscene;       // Of the SCEX chunk, -1 for file and folder
    const char* file;
    const char* folder;
    const char* object;         // Placed, attached, shown or hidden by the call
    const char* holder;         // The character with the hand
    int         side;           // The hand that the program changes too, -1 for none
    uint32_t    frame;          // Of the call, in frames of the program
} ProgramCut;

typedef struct {
    bool                shown;
    Vector3             place;      // Of the object from the hand
    bool                handShown;
    bool                handPosed;
    const HMOT_Motion*  handMotion;
    Vector3             camera;
} ProgramCut_State;

static ProgramCut_State StateAt(CutscenePlayer* player, const ProgramCut* cut, int32_t holder, uint32_t frame) {
    ProgramCut_State state = { 0 };
    player->time = frame / AUTH_FRAME_RATE;
    state.camera = Scene3D_CurveCamera(player->sequence.camera, (frame + 0.001f) / AUTH_FRAME_RATE, 45.0f).position;
    CutsceneModels_Update(player);
    CutscenePose_PoseCharacter(player, (uint32_t)holder);
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, holder);
    int node = model->body ? model->bodyNodes.arms[cut->side < 0 ? 0 : cut->side][3] : -1;
    Matrix world = CutscenePose_CharacterTransform(player, (uint32_t)holder);
    if (node >= 0)
        world = MatrixMultiply(CutscenePose_BodyWorld(player, (uint32_t)holder)[node], world);
    const CutscenePlayer_Placed* object = TestPlayer_FindPlaced(player, cut->object);
    Matrix transform;
    if (object != NULL) {
        state.shown = object->displayed;
        SCNCutscene_ShownAt(&player->program, object->idValue, CutscenePlayer_ProgramFrame(player), &state.shown);
        if (CutscenePose_ProgramTransform(player, object, &transform))
            state.place = Vector3Transform((Vector3) { transform.m12, transform.m13, transform.m14 }, MatrixInvert(world));
    }
    if (cut->side >= 0) {
        CutsceneHands_HiddenNodes(player, (uint32_t)holder, NULL);
        const CutscenePlayer_Hand* hand = &player->hands[holder].hands[cut->side];
        state.handShown = hand->shown;
        state.handPosed = hand->posed;
        state.handMotion = hand->motion;
    }
    return state;
}

static void CheckProgramCuts(const TestContext* context) {
    CHECK(SCNCutscene_ProgramFrame(0) == 0 && SCNCutscene_ProgramFrame(1) == 0 && SCNCutscene_ProgramFrame(121) == 120 &&
        SCNCutscene_DrawnFrame(0) == 0 && SCNCutscene_DrawnFrame(120) == 121 && SCNCutscene_ProgramTime(1.5f) == 0.5f &&
        SCNCutscene_ProgramTime(0.5f) == 0.0f, "the frames of the program are drawn a frame later");
    static const ProgramCut cuts[] = {
        { "01/jomo", 2, NULL, NULL, "HSR1", "JAKR", 0, 120 },                       // The chopsticks and the hand
        { "02/ms08", -1, "SEQDATA0.BIN", "MS08", "SARC", "AKIR", -1, 90 },          // The shard
        { "02/dkty", -1, "seqdata0.bin", "PACK", "HOUO", "AKIR", 0, 2909 },         // The mirror
        { "02/mfsy", -1, "seqdata3.bin", "FSJH", "CAN1", "SYZU", -1, 150 },         // The can
    };
    for (uint32_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        const ProgramCut* cut = &cuts[i];
        CutscenePlayer player;
        if (!(cut->cutscene >= 0 ? TestPlayer_OpenCutscene(context, cut->map, (uint32_t)cut->cutscene, NULL, &player) :
            TestPlayer_OpenSequence(context, cut->map, cut->file, cut->folder, NULL, &player)))
            continue;
        int32_t holder = TestPlayer_FindCharacter(&player, cut->holder);
        bool ready = holder >= 0 && TestPlayer_FindPlaced(&player, cut->object) != NULL && (cut->side < 0 ||
            (player.hands != NULL && player.hands[holder].loaded));
        CHECK(ready, "%s: %s and %s in the cutscene", cut->map, cut->object, cut->holder);
        if (ready) {
            ProgramCut_State s[3];
            for (uint32_t k = 0; k < 3; k++)
                s[k] = StateAt(&player, cut, holder, cut->frame - 1 + k);
            float camera[2], place[2];
            bool changes[2], hand[2];
            for (int k = 0; k < 2; k++) {
                camera[k] = Vector3Distance(s[k].camera, s[k + 1].camera);
                place[k] = s[k].shown && s[k + 1].shown ? Vector3Distance(s[k].place, s[k + 1].place) : 0.0f;
                changes[k] = s[k].shown != s[k + 1].shown || place[k] > 0.05f;
                hand[k] = s[k].handShown != s[k + 1].handShown || s[k].handPosed != s[k + 1].handPosed ||
                    s[k].handMotion != s[k + 1].handMotion;
            }
            CHECK(camera[0] < 0.1f && camera[1] > 0.1f, "%s: the camera cuts at %u (%.3f, then %.3f m)", cut->map, cut->frame + 1,
                camera[0], camera[1]);
            CHECK(!changes[0] && changes[1], "%s: %s changes at the cut (%.3f m a frame before, %.3f at it)", cut->map, cut->object,
                place[0], place[1]);
            CHECK(cut->side < 0 || (!hand[0] && hand[1]), "%s: the hand of %s changes at the cut (%d a frame before, %d at it)",
                cut->map, cut->holder, hand[0], hand[1]);
        }
        CutscenePlayer_Close(&player);
    }
}

// The characters that the program creates with an image (CreateCharacter), which no script declares: the box where Goro
// sits in scene/03/mfsy and the steel beam of the crane in scene/03/mend
static void CheckCreated(const TestContext* context) {
    static const struct {
        const char* map;
        const char* file;
        const char* folder;
        const char* character;
        const char* image;
        const char* model;
    } created[] = {
        { "03/mfsy", "SEQDATA0.BIN", "MGOR", "HAKO", "GORO_HAKO", "mpk00/B49M2B1G.chrm" },
        { "03/mend", "seqdata0.bin", "M0W0", "TETU", "TEKKOTU", "models/TEKS500G.chrm" },
    };
    for (uint32_t i = 0; i < sizeof(created) / sizeof(created[0]); i++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenSequence(context, created[i].map, created[i].file, created[i].folder, NULL, &player))
            continue;
        int32_t character = TestPlayer_FindCharacter(&player, created[i].character);
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, character);
        const char* path = model != NULL ? model->path : "none";
        size_t length = strlen(path), expected = strlen(created[i].model);
        CHECK(model != NULL && Text_EqualsIgnoreCase(player.characterModels[character].image, created[i].image) &&
            length >= expected && Text_EqualsIgnoreCase(path + length - expected, created[i].model), "%s: %s is %s (%s)",
            created[i].map, created[i].character, created[i].image, path);
        CutscenePlayer_Close(&player);
    }
}

// The threads that the program starts before a cutscene run while its path waits: what they do before it isn't done again
// in it, but the characters and the screen are as they have left them
static void CheckThreadsBefore(const TestContext* context) {
    CutscenePlayer player;
    // The thread of the fade to black before this one of scene/02/jd00 turns Ryo for 60 frames and plays him the motion
    // 903: during the cutscene he walks towards the camera without stopping
    if (TestPlayer_OpenSequence(context, "02/jd00", "seqdata0.bin", "KSBT", NULL, &player)) {
        int32_t ryo = TestPlayer_FindCharacter(&player, "AKIR");
        const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, ryo);
        CHECK(model != NULL && model->body, "jd00 KSBT: Ryo");
        float farthest = 0.0f;
        Vector3 last = { 0 };
        for (uint32_t frame = 55; frame <= 65 && model != NULL && model->body; frame++) {
            player.time = frame / AUTH_FRAME_RATE;
            CutsceneModels_Update(&player);
            CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
            Vector3 hand = Vector3Transform(NodePosition(CutscenePose_BodyWorld(&player, (uint32_t)ryo), model->bodyNodes.arms[0][1]),
                CutscenePose_CharacterTransform(&player, (uint32_t)ryo));
            if (frame > 55)
                farthest = fmaxf(farthest, Vector3Distance(last, hand));
            last = hand;
        }
        CHECK(farthest < 0.1f, "jd00 KSBT: Ryo moves at most %.3f m from a frame to the next one", farthest);
        CutscenePlayer_Close(&player);
    }
    // That of scene/02/jhd0 hides the characters of the dojo while the screen is covered
    if (TestPlayer_OpenSequence(context, "02/jhd0", "seqdataD.bin", "HOUO", NULL, &player)) {
        bool hidden = false;
        for (uint32_t i = 0; i < player.program.displayCount; i++)
            hidden |= player.program.displays[i].frame == 0 && player.program.displays[i].address == 0x10A3D;
        CHECK(hidden, "jhd0 HOUO: POK2 hidden before the cutscene");
        CutscenePlayer_Close(&player);
    }
    // That of scene/03/mend with BUSAUTH fades in from black for 80 frames, from the frame before the cutscene
    if (TestPlayer_OpenSequence(context, "03/mend", "seqdataB.bin", "BUSAUTH", NULL, &player)) {
        const SCNCutscene* program = &player.program;
        const SCNCutscene_Screen* first = program->screenCount > 0 ? &program->screens[0] : NULL;
        CHECK(first != NULL && first->frame == 0 && first->frames == 79 && first->from[0] > 240 && first->from[0] < 255 &&
            first->to[0] == 0, "mend BUSAUTH: fade in of %u frames, from %u", first != NULL ? first->frames : 0,
            first != NULL ? first->from[0] : 0);
        CutscenePlayer_Close(&player);
    }
}

// The shadow of a character of a cutscene at a frame, with the lights that the program leaves and the camera above it. NULL if it
// casts none
static const CutscenePlayer_Shadow* ShadowOf(CutscenePlayer* player, MapScene* scene, const char* id, uint32_t frame) {
    CutsceneShadow_Clear(player);
    int32_t character = TestPlayer_FindCharacter(player, id);
    const CutscenePlayer_Model* model = TestPlayer_ModelOf(player, character);
    SCNMap_State state;
    player->time = frame / AUTH_FRAME_RATE;
    if (model == NULL || !model->body || !SCNCutscene_MapAt(&player->program, &player->mapSetup, CutscenePlayer_ProgramFrame(player), &state))
        return NULL;
    CutscenePose_PoseCharacter(player, (uint32_t)character);
    Matrix transform = CutscenePose_CharacterTransform(player, (uint32_t)character);
    CutscenePlayer_ShadowLights lights = { .viewDistance = 1000.0f };
    lights.nearest = MapScene_ShadowLights(scene, &state, lights.lights);
    lights.camera.position = (Vector3) { transform.m12, transform.m13 + 3.0f, transform.m14 + 1.0f };
    const CutscenePlayer_CharacterModel* info = &player->characterModels[character];
    CutsceneShadow_Add(player, &lights, &(CutscenePlayer_ShadowBody) { player->sequence.characters[character].idValue, info->shadow,
        info->shadowKind, &model->model.mesh, CutscenePose_BodyWorld(player, (uint32_t)character), transform, transform.m13, 1.0f });
    return player->shadows.count > 0 ? &player->shadows.items[0] : NULL;
}

// 6 times the volume enclosed by the triangles of a shadow, seen from its center so that the floats are enough: positive if
// they go counter-clockwise from outside. open: the sum of their normals, 0 if they are closed
static float Enclosed(const CutscenePlayer_Shadow* shadow, float* open) {
    float volume = 0.0f;
    Vector3 sum = { 0 };
    for (uint32_t v = 0; v + 2 < shadow->vertexCount; v += 3) {
        Vector3 a = Vector3Subtract(shadow->vertices[v], shadow->position), b = Vector3Subtract(shadow->vertices[v + 1], shadow->position);
        Vector3 c = Vector3Subtract(shadow->vertices[v + 2], shadow->position);
        volume += Vector3DotProduct(a, Vector3CrossProduct(b, c));
        sum = Vector3Add(sum, Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)));
    }
    *open = Vector3Length(sum);
    return volume;
}

static float HeightRange(const CutscenePlayer_Shadow* shadow) {
    float low = 1e9f, high = -1e9f;
    for (uint32_t v = 0; v < shadow->vertexCount; v++) {
        low = fminf(low, shadow->vertices[v].y);
        high = fmaxf(high, shadow->vertices[v].y);
    }
    return high - low;
}

static uint32_t ShadowCalls(const CutscenePlayer* player, uint32_t address) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < player->program.shadowCount; i++)
        count += player->program.shadows[i].address == address && !player->program.shadows[i].carried;
    return count;
}

// The shadows of the persons, with the kind and the lights that the program chooses (0x121, 0x118)
static void CheckShadows(const TestContext* context) {
    char path[1024];
    MAPINFO_File file;
    MapScene_Options options = { .lights = true, .date = true, .hour = 1 };
    MapScene scene;
    TestPlayer_MapPath(context, "01/jd00", path);
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file) || !MapScene_Load(&scene, path, &file, &options)) {
        Test_Info("No %s", path);
        return;
    }
    TestPlayer_WaitDate();
    CutscenePlayer player;
    // On the ground until the frame 309, then a volume (drawn one frame later)
    if (TestPlayer_OpenSequence(context, "01/jd00", "seqdata3.bin", "EVSN", &scene, &player)) {
        CHECK(ShadowCalls(&player, 0x2D076) == 1 && ShadowCalls(&player, 0x2CD45) == 1, "jd00 EVSN: the calls of the shadows of Ryo, %u in all",
            player.program.shadowCount);
        const CutscenePlayer_Shadow* shadow = ShadowOf(&player, &scene, "AKIR", 309);
        CHECK(shadow != NULL && player.shadows.count == 1 && !shadow->volume && shadow->vertexCount == 330 && shadow->lights == 1 &&
            HeightRange(shadow) < 0.001f, "jd00 EVSN: his shadow on the ground, %u vertices", shadow != NULL ? shadow->vertexCount : 0);
        shadow = ShadowOf(&player, &scene, "AKIR", 310);
        float open = 1.0f, volume = shadow != NULL ? Enclosed(shadow, &open) : 0.0f;
        CHECK(shadow != NULL && player.shadows.count == 1 && shadow->volume && shadow->lights == 1 && shadow->opacity == 0.5f && volume > 0.0f,
            "jd00 EVSN: then a volume of %.3f, %.4f open", volume / 6.0f, open);
        CHECK(open < 0.01f, "jd00 EVSN: the volume is closed (%.4f)", open);
        // Without lights, or without shadow
        SCNCutscene_ShadowState state = { .on = true, .kind = 4, .lights = SCNCUTSCENE_SHADOW_LIGHTS, .reach = SCNCUTSCENE_SHADOW_REACH };
        SCNCutscene_ShadowAt(&player.program, player.sequence.characters[TestPlayer_FindCharacter(&player, "AKIR")].idValue, 310, &state);
        CHECK(state.on && state.kind == 4 && state.lights == 1, "jd00 EVSN: only the light 0 (%X)", state.lights);
        for (uint32_t i = 0; i < player.program.shadowCount; i++) {
            if (player.program.shadows[i].operation == SCNCUTSCENE_SHADOW_FIRST_OP)
                player.program.shadows[i].value = 0;
        }
        CHECK(ShadowOf(&player, &scene, "AKIR", 310) == NULL, "jd00 EVSN: no shadow without lights");
        CutscenePlayer_Close(&player);
    }
    MapScene_Free(&scene);
}

static Color DrawShadowPixel(const CutscenePlayer* shadows, bool person) {
    Camera3D camera = { .position = { 0.0f, 5.0f, 0.01f }, .target = { 0 }, .up = { 0.0f, 0.0f, -1.0f }, .fovy = 45.0f };
    BeginDrawing();
    SceneBuffer_Begin(BLACK);
    BeginMode3D(camera);
    SceneBuffer_Begin3D(0.4 * GetScreenWidth() / GetScreenHeight(), 0.4, 0.1, 100.0);
    ShadowRender_Mark(person);
    DrawPlane((Vector3) { 0 }, (Vector2) { 20.0f, 20.0f }, WHITE);
    ShadowRender_EndMarks();
    CutsceneShadow_Draw(shadows, camera, NULL);
    EndMode3D();
    SceneBuffer_End3D();
    SceneBuffer_End();
    rlDrawRenderBatchActive();
    Image image = LoadImageFromScreen();
    Color color = GetImageColor(image, image.width / 2, image.height / 2);
    UnloadImage(image);
    EndDrawing();
    return color;
}

// A pixel is darkened once by all the volumes, or by a silhouette of several layers, and a person isn't by the volumes
static void CheckShadowPixels(void) {
    // A box around the center of the floor, twice, and two layers of a silhouette
    static const Vector3 corners[8] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
    static const uint8_t faces[36] = { 0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 3, 6, 2, 3, 7, 6, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5 };
    Vector3 box[72], flat[12];
    for (int i = 0; i < 72; i++)
        box[i] = corners[faces[i % 36]];
    static const Vector3 square[6] = { { -1, 0.01f, -1 }, { -1, 0.01f, 1 }, { 1, 0.01f, 1 }, { -1, 0.01f, -1 }, { 1, 0.01f, 1 }, { 1, 0.01f, -1 } };
    for (int i = 0; i < 12; i++)
        flat[i] = square[i % 6];
    CutscenePlayer_Shadow items[2] = { { .volume = true, .opacity = 0.5f, .vertexCount = 72, .vertices = box },
        { .volume = true, .opacity = 0.5f, .vertexCount = 36, .vertices = box } };
    CutscenePlayer* player = calloc(1, sizeof(CutscenePlayer));
    if (player == NULL)
        return;
    SceneBuffer_SetStencil(true);
    Color none = DrawShadowPixel(player, false);
    player->shadows.items = items;
    player->shadows.count = 2;
    Color volume = DrawShadowPixel(player, false), person = DrawShadowPixel(player, true);
    items[0] = (CutscenePlayer_Shadow) { .opacity = 0.5f, .vertexCount = 12, .vertices = flat };
    player->shadows.count = 1;
    Color silhouette = DrawShadowPixel(player, false);
    CHECK(none.r == 255 && abs(volume.r - 128) <= 1, "shadows: the floor %u, inside of three volumes %u", none.r, volume.r);
    CHECK(person.r == 255, "shadows: a person inside of them %u", person.r);
    CHECK(abs(silhouette.r - 128) <= 1, "shadows: a silhouette of two layers %u", silhouette.r);
    SceneBuffer_SetStencil(false);
    CHECK(DrawShadowPixel(player, false).r == 255, "shadows: none without the stencil");
    free(player);
}
void Test_PlayerCharacters(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckTerry(context);
    CheckCharacterLights(context);
    CheckSun(context);
    CheckNightCalls();
    CheckNight(context);
    CheckSunMix();
    CheckSunCalls(context);
    CheckLightCalls(context);
    CheckLightsSet(context);
    CheckLightModes();
    CheckPhones(context);
    CheckHandAngles(context);
    CheckDetailedHands(context);
    CheckHandMotions(context);
    CheckPackageMotions(context);
    CheckLooks(context);
    CheckNecks(context);
    CheckMotionBlend(context);
    CheckArmTwist(context);
    CheckEyesPoints(context);
    CheckPlacedFromReads(context);
    CheckShadows(context);
    CheckShadowPixels();
    CheckGrip(context);
    CheckMotorbike(context);
    CheckHawk(context);
    CheckKitten(context);
    CheckPedals(context);
    CheckProgramCuts(context);
    CheckMirroredTurn(context);
    CheckMirroredPart(context);
    CheckPartBlend(context);
    CheckWalkingDog(context);
    CheckImages(context);
    CheckCreated(context);
    CheckThreadsBefore(context);
    CheckProps(context);
    CheckDreams(context);
    CheckDoors(context);
    CheckOpenDoor(context);
    CheckHiddenDoor(context);
    CheckAnimalMotions(context, "scene/01/free/m_kct.bin", NULL, "model/chara/kc1_m.mt5", 20);
    CheckAnimalMotions(context, "scene/01/dnoz/m_01ski.bin", NULL, "model/chara/kc1_m.mt5", 20);
    CheckAnimalMotions(context, "scene/01/free/m_free.bin", "stream/humans.afs/DOGA.pks", "", 18);
    CheckAnimalMotions(context, "scene/01/djaz/m_mobj.bin", "stream/humans.afs/DOGA.pks", "", 18);
    CheckJaws(context);
}
