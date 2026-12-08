#include "core/log.h"
#include "cutscene/cutscenePlayer.h"

// The frames of the cutscenes of the table of the map (the TRCK chunks of its SCEX chunk), 0 for the empty ones
static uint32_t* CutsceneFrames(const char* mapinfoPath, const MAPINFO_File* mapinfo) {
    uint32_t* frames = calloc(mapinfo->cutsceneCount + 1, sizeof(uint32_t));
    for (uint32_t i = 0; frames != NULL && i < mapinfo->cutsceneCount; i++) {
        char name[CUTSCENEPLAYER_PATH_SIZE + 16];
        snprintf(name, sizeof(name), "%s #%u", mapinfoPath, i);
        AUTH_Sequence sequence;
        if (mapinfo->cutscenes[i].size > 0 && AUTH_LoadFromMemory(mapinfo->data + mapinfo->cutscenes[i].offset,
            mapinfo->cutscenes[i].size, name, &sequence)) {
            frames[i] = sequence.duration;
            AUTH_Free(&sequence);
        }
    }
    return frames;
}

// What a cutscene tells of the game: Ryo where it starts, and its characters, which it moves. characters: room for those
// of the sequence
static void SequenceScene(const AUTH_Sequence* sequence, uint32_t* characters, SCNCutscene_Scene* scene) {
    scene->characters = characters;
    scene->characterCount = 0;
    scene->ryo = false;
    for (uint32_t i = 0; characters != NULL && i < sequence->characterCount; i++) {
        const AUTH_Character* character = &sequence->characters[i];
        characters[scene->characterCount++] = character->idValue;
        if (character->idValue != SCNCUTSCENE_RYO || character->curves[AUTH_CHARACTER_X].count == 0)
            continue;
        scene->ryo = true;
        for (int v = 0; v < 3; v++) {
            scene->ryoPosition[v] = AUTH_CurveValue(&character->curves[AUTH_CHARACTER_X + v], 0.0f, 0.0f);
            scene->ryoAngle[v] = AUTH_CurveValue(&character->curves[AUTH_CHARACTER_ROTATION_X + v], 0.0f, 0.0f);
        }
    }
}

bool CutsceneProgram_NextCutscenes(const char* mapinfoPath, int32_t* next, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        next[i] = -1;
    MAPINFO_File mapinfo;
    if (!MAPINFO_Load(mapinfoPath, &mapinfo))
        return true;
    MapBytecode bytecode;
    bool ok = true;
    if (MapProgram_LoadBytecode(mapinfoPath, &mapinfo, &bytecode)) {
        SCNMap_Setup setup;
        bool hasSetup = SCNMap_LoadSetup(mapinfoPath, &mapinfo, &bytecode.program, &setup);
        uint32_t* frames = CutsceneFrames(mapinfoPath, &mapinfo);
        // One chain for all, which keeps the runs of the cutscenes played before each one
        SCNCutscene_Chain* chain = frames != NULL ? SCNCutscene_NewChain(&bytecode.program, hasSetup ? &setup : NULL, frames,
            mapinfo.cutsceneCount) : NULL;
        ok = frames != NULL && chain != NULL;
        for (uint32_t i = 0; ok && i < mapinfo.cutsceneCount && i < count; i++) {
            AUTH_Sequence sequence;
            if (frames[i] == 0 || !AUTH_LoadFromMemory(mapinfo.data + mapinfo.cutscenes[i].offset, mapinfo.cutscenes[i].size,
                mapinfoPath, &sequence))
                continue;
            uint32_t* characters = malloc((sequence.characterCount + 1) * sizeof(uint32_t));
            SCNCutscene_Scene scene = { 0 };
            SequenceScene(&sequence, characters, &scene);
            scene.map = hasSetup ? &setup : NULL;
            scene.chain = chain;
            scene.next = true;
            SCNCutscene program;
            ok = characters != NULL && SCNCutscene_Run(&bytecode.program, i, NULL, sequence.duration, &scene, &program);
            if (ok && program.found)
                next[i] = program.next;
            if (ok)
                SCNCutscene_Free(&program);
            free(characters);
            AUTH_Free(&sequence);
        }
        SCNCutscene_FreeChain(chain);
        free(frames);
        if (hasSetup)
            SCNMap_FreeSetup(&setup);
        MapProgram_FreeBytecode(&bytecode);
    }
    MAPINFO_Free(&mapinfo);
    return ok;
}

// Runs the program of the map for a cutscene of its table: the slot cutscene, loaded from file (NULL for a cutscene of
// the SCEX chunk), after those that the program plays before it (their hands, music and map go on in it)
bool CutsceneProgram_Run(CutscenePlayer* player, int cutscene, const char* file, MapScene* map, bool* ran) {
    *ran = false;
    if (cutscene < 0 || !player->hasMapinfo)
        return true;
    MAPINFO_File mapinfo;
    if (!MAPINFO_Load(player->mapinfoPath, &mapinfo))
        return true;
    *ran = true;
    MapBytecode bytecode;
    bool ok = true;
    if (MapProgram_LoadBytecode(player->mapinfoPath, &mapinfo, &bytecode)) {
        // What the cutscene tells of the game: Ryo where it starts, and its characters, which it moves
        const AUTH_Sequence* sequence = &player->sequence;
        uint32_t* characters = malloc((sequence->characterCount + 1) * sizeof(uint32_t));
        SCNCutscene_Scene scene = { 0 };
        SequenceScene(sequence, characters, &scene);
        // What the map loads at its start, for the state of the map (its MAP models, its sky)
        if (player->hasMapSetup)
            SCNMap_FreeSetup(&player->mapSetup);
        player->hasMapSetup = SCNMap_LoadSetup(player->mapinfoPath, &mapinfo, &bytecode.program, &player->mapSetup);
        if (player->hasMapSetup) {
            scene.map = &player->mapSetup;
            const SCNDisplay* display = MapScene_DateDisplay(map, scene.map);
            scene.mapStart = display != NULL ? &display->map : NULL;
            scene.time = display != NULL ? &display->time : NULL;
        }
        double start = GetTime();
        uint32_t* frames = CutsceneFrames(player->mapinfoPath, &mapinfo);
        scene.chain = frames != NULL ? SCNCutscene_NewChain(&bytecode.program, scene.map, frames, mapinfo.cutsceneCount) : NULL;
        scene.next = true;
        ok = characters != NULL && SCNCutscene_Run(&bytecode.program, (uint32_t)cutscene, file, sequence->duration, &scene,
            &player->program);
        SCNCutscene_FreeChain(scene.chain);
        free(frames);
        free(characters);
        const SCNCutscene* program = &player->program;
        if (ok && program->found)
            Log_Info("[AUTHView_Open]: program of the map: cutscene played at 0x%X (function 0x%X, emulated from 0x%X, %u levels "
                "up), %u threads, %u frames, %u node calls, %u place calls, %u display calls, %u sound commands in %.2f s\n",
                program->address, program->function, program->start, program->levels, program->run.threads,
                program->run.frames, program->nodeCount, program->placeCount, program->displayCount, program->soundCount,
                GetTime() - start);
        if (ok && program->found && program->previous >= 0)
            Log_Info("[AUTHView_Open]: played after the cutscene %d (%u frames of cutscenes before)\n", program->previous,
                program->carriedFrames);
        if (ok && program->found && program->next >= 0)
            Log_Info("[AUTHView_Open]: the cutscene %d is played next\n", program->next);
        else if (ok)
            Log_Info("[AUTHView_Open]: the program of the map doesn't play the cutscene %d\n", cutscene);
        MapProgram_FreeBytecode(&bytecode);
    }
    MAPINFO_Free(&mapinfo);
    return ok;
}
