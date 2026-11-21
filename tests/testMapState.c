#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "corpus.h"
#include "formats/map/mapinfo.h"
#include "formats/script/scn.h"
#include "scenario/scnCutscene.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnMap.h"
#include "test.h"

// The state of the maps that the scene programs change (scnMap.h): the MAP models of the packages take the first free
// slots when the programs load them, whatever their names (the models of the packages of scene/01/op00/op99.afs, ALLMAP
// of scene/03/ma00 loaded by scene/03/m3fb before its own package, SOKO_01 of scene/03/mksg after MPK00), the scrolls of
// the slots of the SCLM chunk (SCROLL07 shown by scene/01/op00), and the cutscenes of scene/01/op00: OMADO hidden in the
// cutscene 4, the colors of the background, OMO in the slot 5 in the cutscene 28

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

static void CheckOp00Cutscenes(const BC_Program* program, const SCNMap_Setup* setup) {
    SCNCutscene_Scene scene = { 0 };
    scene.map = setup;
    SCNCutscene cutscene;
    SCNMap_State state;
    // Cutscene 4, in the dojo: JIMENHAL and OMADO hidden, NAIB and NIWAKAL shown, the sky SCROLL07 with the colors of the
    // background of the program
    if (SCNCutscene_Run(program, 4, NULL, 400, &scene, &cutscene) && cutscene.found &&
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
    // Cutscene 28: OMO, loaded while the slots 0 to 4 were taken, stays in the slot 5
    if (SCNCutscene_Run(program, 28, NULL, 300, &scene, &cutscene) && cutscene.found &&
        SCNCutscene_MapAt(&cutscene, setup, 0, &state)) {
        CHECK_EQ(SCNMap_SlotOf(setup, &state, SCNMap_FindPackage(setup, "op99#024"), "OMO"), 5, "op00 cutscene 28: slot of OMO");
        CHECK(state.clear == SCNMAP_SET && state.clearFlag && state.clearColor == 0, "op00 cutscene 28: clear color black");
    } else
        CHECK(false, "op00: cutscene 28 not run");
    SCNCutscene_Free(&cutscene);
}

void Test_MapState(const TestContext* context) {
    SetTraceLogLevel(LOG_WARNING);  // The decompression of the PKF/PKS files
    CorpusList list = Corpus_ScnFiles(context->content);
    uint32_t maps = 0, withPackages = 0, models = 0, loaded = 0, renamed = 0, withScroll = 0, backs = 0;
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
            CheckOp00Cutscenes(&program, &setup);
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
        SCNMap_FreeSetup(&setup);
        MAPINFO_Free(&mapinfo);
        BC_FreeProgram(&program);
        free(data);
    }
    free(display);
    Corpus_Free(&list);
    CHECK_EQ(maps, 136, "maps emulated");
    Test_Info("%u sets of FOG chunks with their BACK chunk", backs);
    Test_Info("%u maps, %u with packages of MAP models: %u models, %u loaded by the programs or the maps, %u in a slot "
        "other than the number of their name; %u programs show a scroll", maps, withPackages, models, loaded, renamed,
        withScroll);
}
