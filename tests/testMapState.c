#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "corpus.h"
#include "formats/animation/auth.h"
#include "formats/map/mapinfo.h"
#include "formats/script/scn.h"
#include "scenario/scnCutscene.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnMap.h"
#include "scenario/scnWeather.h"
#include "test.h"

// The state of the maps that the scene programs change (scnMap.h): the MAP models of the packages take the first free
// slots when the programs load them, whatever their names (the models of the packages of scene/01/op00/op99.afs, ALLMAP
// of scene/03/ma00 loaded by scene/03/m3fb before its own package, SOKO_01 of scene/03/mksg after MPK00), the scrolls of
// the slots of the SCLM chunk (SCROLL07 shown by scene/01/op00), and the cutscenes of scene/01/op00, played one after the
// other (a chain): their order without skip, the fog of the cutscene 0 (set by a thread that tests a variable, 0 at the
// start), OMADO hidden in the cutscene 4, the colors of the background, the right hand of Lan Di carried from the
// cutscene 19 to the 5, the streamed music OPEN1 going on in the cutscenes 0 to 3 and OPEN2 started before the 4, the
// music of bgm049.snd going on in the cutscenes 26, 27 and 25, OMO in the slot 5 in the
// cutscene 28, the music of tsm006.snd started before the 30 going on in the 31

static const SCNDisplay_Time g_time = { 1986, 12, 2, 10, 0, 0 };

// The slot that a model of a package takes the first time the program loads it, -1 if never, -2 if no such model
static int FirstSlot(const SCNMap_Setup* setup, const SCNDisplay* display, const char* package, const char* model) {
    int p = SCNMap_FindPackage(setup, package);
    int m = SCNMap_ModelIndex(setup, p, model);
    return p >= 0 && m >= 0 && p < SCNMAP_PACKAGES && m < SCNMAP_SLOTS ? display->modelSlots[p][m] : -2;
}

static bool LoadProgram(const CorpusFile* file, uint8_t** data, SCN_Program* scn, BC_Program* program) {
    uint32_t size;
    *data = Corpus_Load(file, &size);
    if (*data != NULL && SCN_Read(*data, size, scn) && BC_AnalyzeProgram(program, scn))
        return true;
    free(*data);
    *data = NULL;
    return false;
}

// The setup of the map of a program and the emulation of the start of the map
static bool RunMap(const char* content, const CorpusFile* scnFile, const BC_Program* program, MAPINFO_File* mapinfo,
    SCNMap_Setup* setup, SCNDisplay* display) {
    char path[CORPUS_PATH_SIZE * 2];
    snprintf(path, sizeof(path), "%s/scene/%02d/%s/mapinfo.bin", content, scnFile->disc, scnFile->map);
    if (!MAPINFO_Load(path, mapinfo))
        return false;
    if (!SCNMap_LoadSetup(path, mapinfo, program, setup)) {
        MAPINFO_Free(mapinfo);
        return false;
    }
    if (!SCNDisplay_Run(program, &g_time, setup, display)) {
        SCNMap_FreeSetup(setup);
        MAPINFO_Free(mapinfo);
        return false;
    }
    return true;
}

// The frames of the cutscenes of the table of a mapinfo.bin (0 for those not loaded)
static uint32_t* CutsceneFrames(const MAPINFO_File* mapinfo) {
    uint32_t* frames = calloc(mapinfo->cutsceneCount + 1, sizeof(uint32_t));
    for (uint32_t i = 0; frames != NULL && i < mapinfo->cutsceneCount; i++) {
        AUTH_Sequence sequence;
        if (AUTH_LoadFromMemory(mapinfo->data + mapinfo->cutscenes[i].offset, mapinfo->cutscenes[i].size, "cutscene",
            &sequence)) {
            frames[i] = sequence.duration;
            AUTH_Free(&sequence);
        }
    }
    return frames;
}

// The last call carried to a cutscene for a hand of a character, NULL if none
static const SCNCutscene_Hand* CarriedHand(const SCNCutscene* cutscene, uint32_t character, uint32_t side) {
    const SCNCutscene_Hand* last = NULL;
    for (uint32_t i = 0; i < cutscene->handCount; i++) {
        const SCNCutscene_Hand* hand = &cutscene->hands[i];
        if (hand->carried && hand->character == character && hand->side == side && hand->function == SCNGAME_HAND)
            last = hand;
    }
    return last;
}

// The frames since a music command at the start of a cutscene: carried to it, or called at its frame 0 (0). -1 if none
static int32_t CarriedMusic(const SCNCutscene* cutscene, uint32_t command) {
    int32_t before = -1;
    for (uint32_t i = 0; i < cutscene->soundCount; i++) {
        const SCNCutscene_Sound* sound = &cutscene->sounds[i];
        if (sound->command == command && (sound->carried || sound->frame == 0))
            before = sound->carried ? (int32_t)sound->before : 0;
    }
    return before;
}

// The bank of a slot at the start of a cutscene, carried to it or loaded at its frame 0, "" if none
static const char* CarriedBank(const SCNCutscene* cutscene, uint32_t slot) {
    const char* name = "";
    for (uint32_t i = 0; i < cutscene->bankCount; i++) {
        if ((cutscene->banks[i].carried || cutscene->banks[i].frame == 0) && cutscene->banks[i].slot == slot)
            name = cutscene->banks[i].name;
    }
    return name;
}

// The cutscenes of d000 with the ground MAP23 of map0, loaded by the start of the program at the date (no snow on the
// ground) in its slot: the 16, found from a function of the loop of the map, and the 2, found from the entry point on
// a path that doesn't load it
static void CheckD000Ground(const BC_Program* program, const SCNMap_Setup* setup, const SCNDisplay* display) {
    SCNCutscene_Scene scene = { 0 };
    scene.map = setup;
    scene.mapStart = display->mapFollowed ? &display->map : NULL;
    scene.time = &display->time;
    // seqdata0.bin of AUTH (890 frames) and seqdata1.bin of BUSS (325), loaded by the program in the slots 2 and 16
    const uint32_t slots[2] = { 2, 16 }, frames[2] = { 890, 325 };
    const char* files[2] = { "seqdata0.bin", "seqdata1.bin" };
    for (int i = 0; i < 2; i++) {
        SCNCutscene cutscene;
        SCNMap_State state;
        int slot = -2;
        if (SCNCutscene_Run(program, slots[i], files[i], frames[i], &scene, &cutscene)) {
            if (cutscene.found && SCNCutscene_MapAt(&cutscene, setup, 0, &state))
                slot = SCNMap_SlotOf(setup, &state, SCNMap_FindPackage(setup, "map0"), "MAP23");
            SCNCutscene_Free(&cutscene);
        }
        CHECK(slot == 23, "d000 cutscene %u: slot of the ground MAP23 of map0 (%d)", slots[i], slot);
    }
}

static void CheckOp00Cutscenes(const BC_Program* program, const SCNMap_Setup* setup, const MAPINFO_File* mapinfo) {
    uint32_t* frames = CutsceneFrames(mapinfo);
    if (frames == NULL || mapinfo->cutsceneCount != 47) {
        CHECK(false, "op00: frames of the cutscenes");
        free(frames);
        return;
    }
    SCNCutscene_Scene scene = { 0 };
    scene.map = setup;
    scene.chain = SCNCutscene_NewChain(program, setup, frames, NULL, mapinfo->cutsceneCount);
    SCNCutscene cutscene;
    SCNMap_State state;
    // The order of the cutscenes, as the program plays them without skip: 0 to 4, 18, 19, 5 to 13, 22, 23, 14 to 17, 20,
    // 21, 24, then 26, 27, 25, 28, 30 to 46 and 29
    const int32_t previous[47] = { -1, 0, 1, 2, 3, 19, 5, 6, 7, 8, 9, 10, 11, 12, 23, 14, 15, 16, 4, 18, 17, 20, 13, 22, 21,
        27, 24, 26, 25, 46, 28, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45 };
    // And the one played next: the cutscene played after it, none after the 29
    uint32_t chained = 0, followed = 0;
    scene.next = true;
    for (uint32_t slot = 0; slot < 47; slot++) {
        int32_t next = -1;
        for (uint32_t k = 0; k < 47; k++) {
            if (previous[k] == (int32_t)slot)
                next = (int32_t)k;
        }
        if (SCNCutscene_Run(program, slot, NULL, frames[slot], &scene, &cutscene) && cutscene.found) {
            chained += cutscene.previous == previous[slot];
            followed += cutscene.next == next;
            if (cutscene.next != next)
                printf("op00: cutscene %u played before %d, not %d\n", slot, cutscene.next, next);
            // The screen faded to black in 80 frames after the end of the cutscene 24 (500 frames), until the next one
            // is played; faded in from black in the first 80 frames of the cutscene 26
            uint8_t first[4] = { 0 }, half[4] = { 0 }, last[4] = { 0 };
            if (slot == 24) {
                bool clear = !SCNCutscene_ScreenAt(&cutscene, 499, first);
                CHECK(clear && SCNCutscene_ScreenAt(&cutscene, 539, half) && half[0] == 127 &&
                    SCNCutscene_ScreenAt(&cutscene, 579, last) && last[0] == 255 && last[1] == 0 &&
                    SCNCutscene_ScreenEnd(&cutscene) == 580, "op00 cutscene 24: screen faded to black from 500 to 580 "
                    "(alpha %u at 539, %u at 579, end %u)", half[0], last[0], SCNCutscene_ScreenEnd(&cutscene));
            } else if (slot == 26) {
                SCNCutscene_ScreenAt(&cutscene, 0, first);
                bool clear = !SCNCutscene_ScreenAt(&cutscene, 79, last);
                CHECK(first[0] >= 250 && first[1] == 0 && clear && SCNCutscene_ScreenEnd(&cutscene) == 80,
                    "op00 cutscene 26: screen faded in from black from 0 to 80 (alpha %u at 0, end %u)", first[0],
                    SCNCutscene_ScreenEnd(&cutscene));
            }
        } else
            CHECK(false, "op00: cutscene %u not run", slot);
        SCNCutscene_Free(&cutscene);
    }
    scene.next = false;
    CHECK_EQ(chained, 47, "op00: cutscenes played after the one before");
    CHECK_EQ(followed, 47, "op00: cutscenes played before the one after");
    // Cutscene 4, in the dojo: JIMENHAL and OMADO hidden, NAIB and NIWAKAL shown, the sky SCROLL07 with the colors of the
    // background of the program
    if (SCNCutscene_Run(program, 4, NULL, frames[4], &scene, &cutscene) && cutscene.found &&
        SCNCutscene_MapAt(&cutscene, setup, 0, &state)) {
        int omado = SCNMap_SlotOf(setup, &state, SCNMap_FindPackage(setup, "op99#026"), "OMADO");
        CHECK_EQ(omado, 3, "op00 cutscene 4: slot of OMADO");
        CHECK((state.displaySet & 0xF) == 0xF && (state.shown & 0xF) == 0x6, "op00 cutscene 4: slots 0 to 3 (0x%X, 0x%X)",
            state.displaySet, state.shown);
        CHECK_EQ(state.slotPackages[4], SCNMAP_SLOT_FREE, "op00 cutscene 4: slot 4 freed with op99#030");
        CHECK_EQ(state.scroll, 7, "op00 cutscene 4: scroll");
        CHECK(state.back == SCNMAP_SET && state.backColors[0] == 0xFF202622 && state.backColors[2] == 0xA7787C74,
            "op00 cutscene 4: colors of the background");
    } else
        CHECK(false, "op00: cutscene 4 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscene 24: the lightning bolts THN1 to THN5 (without the flag DISP in their script) shown by func_608A, a thread
    // started before it, only while the thunder is heard (THN1 at 308 to 311 and 317 to 319), in a map with more than
    // 42 characters; the camera shaken 6 frames after each bolt, with random values of FloatMath 16
    if (SCNCutscene_Run(program, 24, NULL, frames[24], &scene, &cutscene) && cutscene.found) {
        uint32_t bolt = 0x314E4854; // 'THN1'
        bool shown[4] = { true, true, true, true };
        const uint32_t at[4] = { 307, 308, 312, 317 };
        for (uint32_t i = 0; i < 4; i++) {
            shown[i] = false;
            SCNCutscene_ShownAt(&cutscene, bolt, at[i], &shown[i]);
        }
        CHECK(!shown[0] && shown[1] && !shown[2] && shown[3], "op00 cutscene 24: THN1 shown at 308 and 317 only");
        const uint32_t shakes[5] = { 144, 152, 298, 306, 323 };
        bool shaken = cutscene.shakeCount == 5;
        for (uint32_t i = 0; shaken && i < 5; i++)
            shaken = cutscene.shakes[i].frame == shakes[i] && cutscene.shakes[i].damping >= 0.35f &&
                cutscene.shakes[i].damping < 0.55f && fabsf(cutscene.shakes[i].x) <= 0.16f && fabsf(cutscene.shakes[i].y) <= 0.16f;
        float offset[2];
        CHECK(shaken && SCNCutscene_ShakeAt(&cutscene, 152, offset) && !SCNCutscene_ShakeAt(&cutscene, 143, offset) &&
            !SCNCutscene_ShakeAt(&cutscene, 200, offset), "op00 cutscene 24: camera shaken at 144, 152, 298, 306 and 323 (%u)",
            cutscene.shakeCount);
        float early[3], first[3], last[3];
        CHECK(!SCNCutscene_ScaleAt(&cutscene, bolt, 141, early) && SCNCutscene_ScaleAt(&cutscene, bolt, 310, first) &&
            SCNCutscene_ScaleAt(&cutscene, bolt, 317, last) && fabsf(first[0] - 3.6f) < 1e-5f &&
            fabsf(first[1] - 5.6f) < 1e-5f && fabsf(last[0] - 1.4f) < 1e-5f && fabsf(last[1] - 4.1f) < 1e-5f &&
            fabsf(last[2] - 2.0f) < 1e-5f, "op00 cutscene 24: THN1 scaled by 3.6, 5.6, 3.6 at 308 and 1.4, 4.1, 2 at 317");
    } else
        CHECK(false, "op00: cutscene 24 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscene 0: the fog of the snowy morning, set by func_2F29, a thread started before it
    // if var_4 (0 at the start) isn't 1
    if (SCNCutscene_Run(program, 0, NULL, frames[0], &scene, &cutscene) && cutscene.found &&
        SCNCutscene_MapAt(&cutscene, setup, 0, &state)) {
        CHECK(state.fog == SCNMAP_SET && state.fogEnabled == SCNMAP_SET && state.fogOn && state.fogValues[1] == 190.0f &&
            state.fogColor == 0xFF515767, "op00 cutscene 0: fog (%g to %g, #%08X)", state.fogValues[0], state.fogValues[1],
            state.fogColor);
    } else
        CHECK(false, "op00: cutscene 0 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscene 2: OOSAKI, the tree in front of the camera, loaded by the thread of the cutscene 1 (after a wait for a
    // package during the cutscene) in the slot 4 that JYUU left, shown
    if (SCNCutscene_Run(program, 2, NULL, frames[2], &scene, &cutscene) && cutscene.found &&
        SCNCutscene_MapAt(&cutscene, setup, 0, &state)) {
        CHECK_EQ(SCNMap_SlotOf(setup, &state, SCNMap_FindPackage(setup, "op99#028"), "OOSAKI"), 4,
            "op00 cutscene 2: slot of OOSAKI");
        CHECK((state.shown & 0x1F) == 0x11, "op00 cutscene 2: slots 0 and 4 shown (0x%X)", state.shown);
    } else
        CHECK(false, "op00: cutscene 2 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscene 5: the right hand of Lan Di (SORY), shown at the frame 65 of the cutscene 19, is still shown
    if (SCNCutscene_Run(program, 5, NULL, frames[5], &scene, &cutscene) && cutscene.found) {
        const SCNCutscene_Hand* hand = CarriedHand(&cutscene, 0x59524F53, 1);   // SORY
        CHECK(hand != NULL && hand->on == 1 && hand->frame == 0 && hand->before == frames[19] - 65,
            "op00 cutscene 5: right hand of SORY carried from the cutscene 19");
    } else
        CHECK(false, "op00: cutscene 5 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscenes 0 to 3: the streamed music OPEN1, played before the 0 (at its frame 0), goes on; OPEN2 before the 4
    for (uint32_t slot = 0; slot <= 4; slot++) {
        if (SCNCutscene_Run(program, slot, NULL, frames[slot], &scene, &cutscene) && cutscene.found) {
            uint32_t before = 0;
            for (uint32_t s = 0; s < slot && slot < 4; s++)
                before += frames[s];
            const char* expected = slot < 4 ? "OPEN1" : "OPEN2";
            const SCNCutscene_Bank* stream = NULL;
            for (uint32_t i = 0; i < cutscene.bankCount; i++) {
                const SCNCutscene_Bank* bank = &cutscene.banks[i];
                if (bank->function == SCNGAME_STREAM && bank->slot == SCNCUTSCENE_STREAM_SLOT &&
                    (bank->carried || bank->frame == 0))
                    stream = bank;
            }
            CHECK(stream != NULL && strcmp(stream->name, expected) == 0 && (stream->carried ? stream->before : 0) == before,
                "op00 cutscene %u: streamed music %s %u frames before, expected %s %u", slot, stream != NULL ? stream->name : "none",
                stream != NULL && stream->carried ? stream->before : 0, expected, before);
        } else
            CHECK(false, "op00: cutscene %u not run", slot);
        SCNCutscene_Free(&cutscene);
    }
    // Cutscenes 26, 27 and 25: the music of bgm049.snd (0x42A8), played before the 26 (at its frame 0: the run from the
    // start of its function gets past the loads), goes on
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t slots[3] = { 26, 27, 25 };
        const int32_t before[3] = { 0, (int32_t)frames[26], (int32_t)(frames[26] + frames[27]) };
        if (SCNCutscene_Run(program, slots[i], NULL, frames[slots[i]], &scene, &cutscene) && cutscene.found) {
            int32_t carried = CarriedMusic(&cutscene, 0x42A8);
            CHECK(carried == before[i], "op00 cutscene %u: frames of the music of bgm049.snd: %d, expected %d", slots[i],
                carried, before[i]);
            CHECK(strcmp(CarriedBank(&cutscene, 2), "bgm049.snd") == 0, "op00 cutscene %u: bank of the slot 2", slots[i]);
        } else
            CHECK(false, "op00: cutscene %u not run", slots[i]);
        SCNCutscene_Free(&cutscene);
    }
    // Cutscene 28: OMO, loaded while the slots 0 to 4 were taken by the packages of the cutscenes before, in the slot 5
    if (SCNCutscene_Run(program, 28, NULL, frames[28], &scene, &cutscene) && cutscene.found &&
        SCNCutscene_MapAt(&cutscene, setup, 0, &state)) {
        CHECK_EQ(SCNMap_SlotOf(setup, &state, SCNMap_FindPackage(setup, "op99#024"), "OMO"), 5, "op00 cutscene 28: slot of OMO");
        CHECK(state.clear == SCNMAP_SET && state.clearFlag && state.clearColor == 0, "op00 cutscene 28: clear color black");
    } else
        CHECK(false, "op00: cutscene 28 not run");
    SCNCutscene_Free(&cutscene);
    // Cutscenes 30 to 46: tsm006.snd (0x12A8), played before the 30
    if (SCNCutscene_Run(program, 31, NULL, frames[31], &scene, &cutscene) && cutscene.found) {
        CHECK_EQ(CarriedMusic(&cutscene, 0x12A8), (int32_t)frames[30], "op00 cutscene 31: frames of the music of tsm006.snd");
        CHECK(strcmp(CarriedBank(&cutscene, 2), "tsm006.snd") == 0, "op00 cutscene 31: bank of the slot 2");
    } else
        CHECK(false, "op00: cutscene 31 not run");
    SCNCutscene_Free(&cutscene);
    SCNCutscene_FreeChain(scene.chain);
    free(frames);
}

void Test_MapState(const TestContext* context) {
    SetTraceLogLevel(LOG_WARNING);  // The decompression of the PKF/PKS files
    CorpusList list = Corpus_ScnFiles(context->content);
    uint32_t maps = 0, withPackages = 0, models = 0, loaded = 0, renamed = 0, withScroll = 0, backs = 0;
    uint32_t withWeather = 0, withLater = 0, withVolume = 0, withTable = 0, entries = 0, withWalks = 0, walks = 0, withWater = 0;
    SCNDisplay* display = malloc(sizeof(SCNDisplay));
    for (uint32_t i = 0; i < list.count && display != NULL; i++) {
        uint8_t* data;
        SCN_Program scn;
        BC_Program program;
        if (!LoadProgram(&list.files[i], &data, &scn, &program))
            continue;
        MAPINFO_File mapinfo;
        SCNMap_Setup setup;
        if (!RunMap(context->content, &list.files[i], &program, &mapinfo, &setup, display)) {
            BC_FreeProgram(&program);
            free(data);
            continue;
        }
        maps++;
        withPackages += setup.packageCount > 0;
        // The BACK chunks of the sets of the FOG chunk: the clear color and its flag (the value at 0x18) are always 0
        for (uint32_t f = 0; f < mapinfo.fogSetCount; f++) {
            const MAPINFO_Fog* fog = &mapinfo.fogSets[f];
            backs += fog->hasBack;
            CHECK(fog->hasBack && fog->enabled && fog->clear == 0 && fog->clearFlag == 0, "%s: set %u of the FOG chunk",
                list.files[i].name, f);
        }
        withScroll += display->firstScroll != SCNMAP_SCROLL_UNKNOWN;
        withWalks += display->walkCount > 0;
        walks += display->walkCount;
        withWater += display->water.present;
        // The weather module at the first frame: enabled, its volumes without particles and its tables of them
        const SCNMap_State* state = &display->map;
        withWeather += display->mapFollowed && state->weather == SCNMAP_SET && state->weatherOn;
        withVolume += display->volumes[0].set == SCNMAP_SET;
        withLater += display->weatherLater;
        for (int t = 0; t < SCNMAP_VOLUMES; t++) {
            const SCNMap_VolumeTable* table = &display->volumeTables[t];
            withTable += table->count > 0;
            for (uint32_t e = 0; e < table->count; e++) {
                SCNMap_Volume volume;
                float center[3], radius;
                bool read = SCNWeather_TableEntry(&program, table, e, &volume, center, &radius);
                entries += read;
                CHECK(read && radius > 0.0f && volume.top > volume.bottom, "%s: entry %u of the table %d of volumes",
                    list.files[i].name, e, t);
            }
        }
        // The models whose slot isn't the number of their name (MAPnn)
        for (uint32_t p = 0; p < setup.packageCount && p < SCNMAP_PACKAGES; p++) {
            for (uint32_t m = 0; m < setup.packages[p].modelCount && m < SCNMAP_SLOTS; m++) {
                const char* name = setup.packages[p].models[m];
                int slot = display->modelSlots[p][m];
                int named = strcmp(name, "MAP") == 0 ? 0 : strncmp(name, "MAP", 3) == 0 && strlen(name) == 5 ? atoi(name + 3) : -1;
                models++;
                loaded += slot >= 0;
                renamed += slot >= 0 && slot != named;
            }
        }
        const char* name = list.files[i].name;
        if (strcmp(name, "scenario/act01_op00.scn") == 0) {
            CHECK(setup.preloads[0] == 7 && setup.preloads[1] == 28 && setup.preloads[2] == SCNMAP_SCROLL_NONE &&
                setup.scroll == SCNMAP_SCROLL_NONE && setup.mapModels == -1, "op00: SCRL, SCLM and MAPR");
            CHECK_EQ(setup.packageCount, 4, "op00: packages with MAP models");
            CHECK(FirstSlot(&setup, display, "op99#026", "JIMENHAL") == 0 && FirstSlot(&setup, display, "op99#026", "NAIB") == 1 &&
                FirstSlot(&setup, display, "op99#026", "NIWAKAL") == 2 && FirstSlot(&setup, display, "op99#026", "OMADO") == 3 &&
                FirstSlot(&setup, display, "op99#030", "JYUU") == 4 && FirstSlot(&setup, display, "op99#024", "OMO") == 5,
                "op00: slots of the models of op99.afs");
            CHECK_EQ(display->firstScroll, 7, "op00: first scroll shown (the slot 0 of SCLM)");
            // The carps KOI0 to KOI5 swim around the pond, in its water
            const SCNDisplay_Walk* koi = SCNDisplay_FindWalk(display, 0x30494F4B);  // 'KOI0'
            CHECK(display->walkCount == 6 && koi != NULL && koi->pointCount == 7 && koi->loops && koi->speed > 0.0079f &&
                koi->speed < 0.0081f && koi->points[0][0] == 9.2f && koi->points[0][1] == 7.2f && koi->points[0][2] == 0.4f,
                "op00: paths of the carps");
            const SCNDisplay_Water* water = &display->water;
            CHECK(water->present && strcmp(water->texture, "model/object/trlake1.pvr") == 0 &&
                strcmp(water->model, "model/object/trsea025.mt6") == 0 && water->position[0] == 9.3f &&
                water->position[1] == -0.08f && water->position[2] == 11.0f && water->scale == 0.25f && water->color[0] == 255 &&
                water->color[1] == 169 && water->color[2] == 190 && water->color[3] == 125, "op00: water of the pond");
            CHECK(water->spacing[0] == 4.0f && water->spacing[1] == 4.0f && water->tiles[0] == 0 && water->tiles[1] == 1 &&
                water->tiles[2] == 0 && water->tiles[3] == 1, "op00: tiles of the water of the pond");
            CheckOp00Cutscenes(&program, &setup, &mapinfo);
        }
        if (strcmp(name, "scenario/act03_m3fb.scn") == 0) {
            CHECK_EQ(FirstSlot(&setup, display, "allmap", "MAP_20"), 15, "m3fb: slot of MAP_20 of ALLMAP (scene/03/ma00)");
            CHECK_EQ(FirstSlot(&setup, display, "m3fb", "MAP_SOKO"), 16, "m3fb: slot of MAP_SOKO");
        }
        if (strcmp(name, "scenario/act03_mksg.scn") == 0)
            CHECK_EQ(FirstSlot(&setup, display, "soko_01", "MAP"), 9, "mksg: slot of MAP of SOKO_01, after MPK00");
        if (strcmp(name, "scenario/act03_mend.scn") == 0)
            CHECK_EQ(FirstSlot(&setup, display, "endmap", "MAP01"), 0, "mend: slot of MAP01 of ENDMAP");
        if (strcmp(name, "scenario/act03_msbs.scn") == 0)
            CHECK_EQ(setup.preloads[0], 99, "msbs: SCLM");
        if (strcmp(name, "scenario/act01_op02.scn") == 0) {
            // The skies of the slots come with the packages (types SCR0 and SCR1), the program shows the slot 0
            int shdr = SCNMap_FindPackage(&setup, "shdr"), shd2 = SCNMap_FindPackage(&setup, "shd2");
            CHECK(shdr >= 0 && shd2 >= 0 && setup.packages[shdr].scrolls[0] == 67 &&
                setup.packages[shd2].scrolls[1] == 53, "op02: SCROLL67 (SCR0) of SHDR and SCROLL53 (SCR1) of SHD2");
            CHECK_EQ(display->firstScroll, 67, "op02: first scroll shown (the slot 0 of SHDR)");
        }
        if (strcmp(name, "scenario/act01_dbyo.scn") == 0) {
            // The bar is kept dry: a point in the room, one outside
            CHECK(state->weather == SCNMAP_SET && state->weatherOn, "dbyo: weather module enabled");
            CHECK(SCNWeather_Inside(&state->volumes[0], 2.3f, 1.4f, -1.3f) && !SCNWeather_Inside(&state->volumes[0], 2.3f, 1.4f, 3.0f),
                "dbyo: volume without particles of the room");
        }
        if (strcmp(name, "scenario/act01_d000.scn") == 0) {
            CHECK(display->volumeTables[0].count == 85 && display->volumeTables[1].count == 14, "d000: tables of volumes (%u, %u)",
                display->volumeTables[0].count, display->volumeTables[1].count);
            CheckD000Ground(&program, &setup, display);
        }
        SCNMap_FreeSetup(&setup);
        MAPINFO_Free(&mapinfo);
        BC_FreeProgram(&program);
        free(data);
    }
    free(display);
    Corpus_Free(&list);
    CHECK_EQ(maps, 136, "maps emulated");
    Test_Info("%u maps enable the weather module at their first frame (%u at any time), %u set a volume without particles, "
        "%u give tables of volumes (%u entries)", withWeather, withLater, withVolume, withTable, entries);
    Test_Info("%u sets of FOG chunks with their BACK chunk", backs);
    Test_Info("%u maps give %u paths to characters, %u create a surface of water", withWalks, walks, withWater);
    Test_Info("%u maps, %u with packages of MAP models: %u models, %u loaded by the programs or the maps, %u in a slot "
        "other than the number of their name; %u programs show a scroll", maps, withPackages, models, loaded, renamed,
        withScroll);
}
