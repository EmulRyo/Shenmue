#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "core/fileSystem.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"
#include "testPlayer.h"

// The maps at a date (game/mapScene.h), and the cutscenes that another map loads for them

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

// The variants of scene/01/d000 at the dates of the display test (the program loads MAP0, MAP1 with snow, MAP2 at
// Christmas and MAP3 on New Year), shown by the models of their packages; its sky by the hour; its shops by the hour; the
// light of the sun by day
void Test_MapScene(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    MAPINFO_File file;
    if (!FS_FileExists(path) || !MAPINFO_Load(path, &file)) {
        Test_Info("No scene/01/d000/mapinfo.bin");
        return;
    }
    if (!TestPlayer_OpenWindow()) {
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
        TestPlayer_WaitDate();
        const char* date = TextFormat("%d-%02d-%02d", days[d].date.year, days[d].date.month, days[d].date.day);
        CHECK(MapDate_Display() != NULL, "d000 %s: display", date);
        uint32_t shown, hidden;
        PackageModels(&scene, days[d].shown, &shown, &hidden);
        CHECK(shown > 0 && hidden == 0, "d000 %s: %s shown (%u shown, %u hidden)", date, days[d].shown, shown, hidden);
        PackageModels(&scene, days[d].hidden, &shown, &hidden);
        CHECK(shown == 0, "d000 %s: %s hidden (%u shown, %u hidden)", date, days[d].hidden, shown, hidden);
    }
    // The light of the sun, put by the thread that checks the hour (LightsReset) from 7:00 to 18:59, in the place of the
    // lamps of the group 0; not in a cutscene whose path chooses the lamps (LightGroup) or switches off the weather module
    static const struct { int hour; bool sun; } hours[] = { { 0, false }, { 1, true }, { 3, true }, { 4, false }, { 5, false } };
    CHECK(MapScene_IsOutdoorGroup(&scene, 0), "d000: the group 0 is of an exterior");
    for (uint32_t h = 0; h < sizeof(hours) / sizeof(hours[0]); h++) {
        options.hour = hours[h].hour;
        MapSceneDate_Set(&scene, days[0].date);
        TestPlayer_WaitDate();
        const MT5Render_Lighting* lighting = MapScene_StateAirLighting(&scene, NULL);
        CHECK((lighting != NULL) == hours[h].sun, "d000 %02d:%02d: light of the sun %s", options.gameDate.hour,
            options.gameDate.minute, lighting != NULL ? "on" : "off");
        if (lighting == NULL)
            continue;
        CHECK(lighting->characterLights && lighting->sunDirection[1] < 0.0f && lighting->sunColor[0] > 0.8f &&
            lighting->ambient[0] > 0.25f,
            "d000 %02d:%02d: from above, %.2f, ambient %.2f, with those of the characters", options.gameDate.hour,
            options.gameDate.minute, lighting->sunColor[0], lighting->ambient[0]);
        SCNMap_State state = { .sun = SCNMAP_SET };
        CHECK(MapScene_StateAirLighting(&scene, &state) == NULL, "d000: no sun after LightGroup");
        state.sunOn = 1;
        CHECK(MapScene_StateAirLighting(&scene, &state) != NULL, "d000: the sun after LightsReset");
        state.airLight = SCNMAP_SET;
        CHECK(MapScene_StateAirLighting(&scene, &state) == NULL, "d000: no sun without the weather module");
    }
    options.hour = 1;
    MapSceneDate_Set(&scene, days[3].date);
    TestPlayer_WaitDate();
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
        TestPlayer_WaitDate();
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
