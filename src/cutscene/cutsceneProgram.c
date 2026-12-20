#include "core/log.h"
#include "cutscene/cutscenePlayer.h"

const SD_Reference* CutsceneProgram_SlotSequence(const SD_Data* data, uint32_t slot) {
    const SD_Reference* found = NULL;
    for (uint32_t i = 0; data != NULL && i < data->count; i++) {
        const SD_Reference* reference = &data->references[i];
        if (reference->kind != SD_SEQUENCE || reference->number != (int32_t)slot)
            continue;
        if (found != NULL && (strcmp(found->name, reference->name) != 0 || strcmp(found->folder, reference->folder) != 0))
            return NULL;
        found = reference;
    }
    return found;
}

CutsceneProgram_Next CutsceneProgram_FindNext(const SD_Data* data, int32_t slot, const char* nextFile, const char* nextFolder,
    bool inMap) {
    CutsceneProgram_Next none = { -1, -1 };
    if (slot < 0)
        return none;
    for (uint32_t i = 0; nextFile[0] != '\0' && i < data->count; i++) {
        const SD_Reference* reference = &data->references[i];
        if (reference->kind == SD_SEQUENCE && reference->number == slot && strcmp(reference->name, nextFile) == 0 &&
            strcmp(reference->folder, nextFolder) == 0)
            return (CutsceneProgram_Next) { slot, (int32_t)i };
    }
    if (inMap)
        return (CutsceneProgram_Next) { slot, -1 };
    const SD_Reference* only = CutsceneProgram_SlotSequence(data, (uint32_t)slot);
    return only != NULL ? (CutsceneProgram_Next) { slot, (int32_t)(only - data->references) } : none;
}

// The slots of the table of cutscenes of a map: those of its SCEX chunk and those that its program loads (data, NULL
// for none)
#define SLOTS_MAX 256
static uint32_t SlotCount(const MAPINFO_File* mapinfo, const SD_Data* data) {
    uint32_t count = mapinfo->cutsceneCount;
    for (uint32_t i = 0; data != NULL && i < data->count; i++) {
        const SD_Reference* reference = &data->references[i];
        if (reference->kind == SD_SEQUENCE && reference->number >= 0 && reference->number < SLOTS_MAX &&
            (uint32_t)reference->number >= count)
            count = (uint32_t)reference->number + 1;
    }
    return count;
}

// The cutscene of a slot of the table: that of the SCEX chunk, or else the only AUTH file that the program loads there
// (*file: its load, NULL for the SCEX chunk). Returns false if none
static bool SlotCutscene(const char* mapinfoPath, const MAPINFO_File* mapinfo, const SD_Data* data, uint32_t slot,
    AUTH_Sequence* sequence, const SD_Reference** file) {
    *file = NULL;
    if (slot < mapinfo->cutsceneCount && mapinfo->cutscenes[slot].size > 0) {
        char name[CUTSCENEPLAYER_PATH_SIZE + 16];
        snprintf(name, sizeof(name), "%s #%u", mapinfoPath, slot);
        return AUTH_LoadFromMemory(mapinfo->data + mapinfo->cutscenes[slot].offset, mapinfo->cutscenes[slot].size, name,
            sequence);
    }
    const SD_Reference* reference = CutsceneProgram_SlotSequence(data, slot);
    char package[SD_NAME_SIZE];
    if (reference == NULL || !CutscenePlayer_LoadMapSequence(mapinfoPath, reference, sequence, package))
        return false;
    *file = reference;
    return true;
}

// The frames of the cutscenes of the slots of the table of the map (SlotCutscene), 0 for the empty ones, and the loads
// of their files (files: slotCount of them, NULL for those of the SCEX chunk and the empty ones; they point into data)
static uint32_t* CutsceneFrames(const char* mapinfoPath, const MAPINFO_File* mapinfo, const SD_Data* data,
    uint32_t slotCount, const SD_Reference** files) {
    uint32_t* frames = calloc(slotCount + 1, sizeof(uint32_t));
    for (uint32_t i = 0; frames != NULL && i < slotCount; i++) {
        AUTH_Sequence sequence;
        if (SlotCutscene(mapinfoPath, mapinfo, data, i, &sequence, &files[i])) {
            frames[i] = sequence.duration;
            AUTH_Free(&sequence);
        }
    }
    return frames;
}

// The frames of the AUTH files of all the loads of the program (data, NULL for none), 0 for the others, given to the
// chain (SCNCutscene_ChainLoads). NULL on memory error
static uint32_t* LoadFrames(const char* mapinfoPath, const SD_Data* data, SCNCutscene_Chain* chain) {
    uint32_t count = data != NULL ? data->count : 0;
    uint32_t* frames = calloc(count + 1, sizeof(uint32_t));
    for (uint32_t i = 0; frames != NULL && i < count; i++) {
        const SD_Reference* reference = &data->references[i];
        if (reference->kind != SD_SEQUENCE)
            continue;
        // The same file loaded again
        for (uint32_t j = 0; j < i && frames[i] == 0; j++) {
            if (frames[j] != 0 && strcmp(data->references[j].name, reference->name) == 0 &&
                strcmp(data->references[j].folder, reference->folder) == 0)
                frames[i] = frames[j];
        }
        AUTH_Sequence sequence;
        char package[SD_NAME_SIZE];
        if (frames[i] == 0 && CutscenePlayer_LoadMapSequence(mapinfoPath, reference, &sequence, package)) {
            frames[i] = sequence.duration;
            AUTH_Free(&sequence);
        }
    }
    if (frames != NULL && chain != NULL)
        SCNCutscene_ChainLoads(chain, count > 0 ? data->references : NULL, frames, count);
    return frames;
}

// What a cutscene tells of the game: Ryo where it starts, its characters, which it moves, and their motions. characters
// and motions: room for the characters and for the commands of the sequence
static void SequenceScene(const AUTH_Sequence* sequence, uint32_t* characters, SCNCutscene_MotionCommand* motions,
    SCNCutscene_Scene* scene) {
    scene->characters = characters;
    scene->characterCount = 0;
    scene->motions = motions;
    scene->motionCount = 0;
    scene->ryo = false;
    for (uint32_t i = 0; motions != NULL && i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        if (command->opcode == AUTH_COMMAND_MOTION)
            motions[scene->motionCount++] = (SCNCutscene_MotionCommand) { command->frame, Arg(command, 0), Arg(command, 2),
                Arg(command, 3) };
    }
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

CutsceneProgram_Next* CutsceneProgram_NextCutscenes(const char* mapinfoPath, uint32_t* count) {
    *count = 0;
    MAPINFO_File mapinfo;
    if (!MAPINFO_Load(mapinfoPath, &mapinfo))
        return calloc(1, sizeof(CutsceneProgram_Next));
    SD_Data data = { 0 };
    bool read = MapProgram_Read(mapinfoPath, &mapinfo, &data);
    uint32_t total = mapinfo.cutsceneCount + (read ? data.count : 0);
    uint32_t slotCount = SlotCount(&mapinfo, read ? &data : NULL);
    CutsceneProgram_Next* next = malloc((total + 1) * sizeof(CutsceneProgram_Next));
    for (uint32_t i = 0; next != NULL && i < total; i++)
        next[i] = (CutsceneProgram_Next) { -1, -1 };
    MapBytecode bytecode;
    bool ok = next != NULL;
    if (ok && MapProgram_LoadBytecode(mapinfoPath, &mapinfo, &bytecode)) {
        SCNMap_Setup setup;
        bool hasSetup = SCNMap_LoadSetup(mapinfoPath, &mapinfo, &bytecode.program, &setup);
        const SD_Reference** files = calloc(slotCount + 1, sizeof(SD_Reference*));
        uint32_t* frames = files != NULL ? CutsceneFrames(mapinfoPath, &mapinfo, read ? &data : NULL, slotCount, files) : NULL;
        // One chain for all, which keeps the runs of the cutscenes played before each one
        SCNCutscene_Chain* chain = frames != NULL ? SCNCutscene_NewChain(&bytecode.program, hasSetup ? &setup : NULL, frames,
            files, slotCount) : NULL;
        uint32_t* loadFrames = LoadFrames(mapinfoPath, read ? &data : NULL, chain);
        ok = frames != NULL && chain != NULL && loadFrames != NULL;
        for (uint32_t i = 0; ok && i < total; i++) {
            const SD_Reference* file = i >= mapinfo.cutsceneCount ? &data.references[i - mapinfo.cutsceneCount] : NULL;
            uint32_t slot = file != NULL ? (uint32_t)file->number : i;
            if (file != NULL ? file->kind != SD_SEQUENCE || file->number < 0 || slot >= slotCount ||
                loadFrames[i - mapinfo.cutsceneCount] == 0 : frames[i] == 0 || files[i] != NULL)
                continue;
            // The same file loaded again in the slot
            uint32_t same = mapinfo.cutsceneCount;
            while (file != NULL && same < i) {
                const SD_Reference* other = &data.references[same - mapinfo.cutsceneCount];
                if (other->kind == SD_SEQUENCE && other->number == file->number && strcmp(other->name, file->name) == 0 &&
                    strcmp(other->folder, file->folder) == 0)
                    break;
                same++;
            }
            if (file != NULL && same < i) {
                next[i] = next[same];
                continue;
            }
            AUTH_Sequence sequence;
            char package[SD_NAME_SIZE];
            const SD_Reference* none;
            if (file != NULL ? !CutscenePlayer_LoadMapSequence(mapinfoPath, file, &sequence, package) :
                !SlotCutscene(mapinfoPath, &mapinfo, NULL, i, &sequence, &none))
                continue;
            uint32_t* characters = malloc((sequence.characterCount + 1) * sizeof(uint32_t));
            SCNCutscene_MotionCommand* motions = malloc((sequence.commandCount + 1) * sizeof(SCNCutscene_MotionCommand));
            SCNCutscene_Scene scene = { 0 };
            SequenceScene(&sequence, characters, motions, &scene);
            scene.map = hasSetup ? &setup : NULL;
            scene.chain = chain;
            scene.next = true;
            scene.folder = file != NULL ? file->folder : NULL;
            SCNCutscene program;
            ok = characters != NULL && motions != NULL && SCNCutscene_Run(&bytecode.program, slot,
                file != NULL ? file->name : NULL, sequence.duration, &scene, &program);
            if (ok && program.found)
                next[i] = CutsceneProgram_FindNext(&data, program.next, program.nextFile != NULL ? program.nextFile->name : "",
                    program.nextFile != NULL ? program.nextFile->folder : "", program.next >= 0 &&
                    (uint32_t)program.next < mapinfo.cutsceneCount && mapinfo.cutscenes[program.next].size > 0);
            if (ok)
                SCNCutscene_Free(&program);
            free(characters);
            free(motions);
            AUTH_Free(&sequence);
        }
        SCNCutscene_FreeChain(chain);
        free(loadFrames);
        free(frames);
        free(files);
        if (hasSetup)
            SCNMap_FreeSetup(&setup);
        MapProgram_FreeBytecode(&bytecode);
    }
    if (read)
        SD_FreeData(&data);
    *count = mapinfo.cutsceneCount;
    MAPINFO_Free(&mapinfo);
    if (!ok) {
        free(next);
        return NULL;
    }
    return next;
}

// Runs the program of the map for a cutscene of its table: the slot cutscene, loaded from file (NULL for a cutscene of
// the SCEX chunk), after those that the program plays before it (their hands, music and map go on in it)
bool CutsceneProgram_Run(CutscenePlayer* player, int cutscene, const SD_Reference* file, MapScene* map, bool* ran) {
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
        SCNCutscene_MotionCommand* motions = malloc((sequence->commandCount + 1) * sizeof(SCNCutscene_MotionCommand));
        SCNCutscene_Scene scene = { 0 };
        SequenceScene(sequence, characters, motions, &scene);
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
        // The cutscenes of the slots, also those that the program loads (e.g. scene/03/TERY plays seqdata2.bin to
        // seqdataB.bin of BIKE one after the other)
        SD_Data data = { 0 };
        bool read = MapProgram_Read(player->mapinfoPath, &mapinfo, &data);
        if (read && MapProgram_PlaceUnused(player->mapinfoPath, &data, file, &bytecode))
            Log_Info("[AUTHView_Open]: the game never plays %s of %s: played in the place of another one\n", file->name,
                file->folder);
        uint32_t slotCount = SlotCount(&mapinfo, read ? &data : NULL);
        const SD_Reference** files = calloc(slotCount + 1, sizeof(SD_Reference*));
        uint32_t* frames = files != NULL ? CutsceneFrames(player->mapinfoPath, &mapinfo, read ? &data : NULL, slotCount, files) : NULL;
        scene.chain = frames != NULL ? SCNCutscene_NewChain(&bytecode.program, scene.map, frames, files, slotCount) : NULL;
        uint32_t* loadFrames = LoadFrames(player->mapinfoPath, read ? &data : NULL, scene.chain);
        scene.next = true;
        scene.folder = file != NULL ? file->folder : NULL;
        ok = characters != NULL && motions != NULL && SCNCutscene_Run(&bytecode.program, (uint32_t)cutscene,
            file != NULL ? file->name : NULL, sequence->duration, &scene, &player->program);
        SCNCutscene_FreeChain(scene.chain);
        free(loadFrames);
        free(frames);
        free(files);
        // The names are kept: the data of the program is freed
        const SD_Reference* nextFile = ok ? player->program.nextFile : NULL;
        snprintf(player->nextFile, sizeof(player->nextFile), "%s", nextFile != NULL ? nextFile->name : "");
        snprintf(player->nextFolder, sizeof(player->nextFolder), "%s", nextFile != NULL ? nextFile->folder : "");
        player->program.nextFile = NULL;
        if (read)
            SD_FreeData(&data);
        free(characters);
        free(motions);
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
        for (uint32_t i = 0; ok && i < program->imageCount; i++) {
            const SCNCutscene_Image* image = &program->images[i];
            Log_Info("[AUTHView_Open]: the program changes the model of %s to %s at the frame %u%s\n", IDText(image->character),
                image->name, image->frame, image->carried ? " (before the cutscene)" : "");
        }
        if (ok && program->found && program->next >= 0)
            Log_Info("[AUTHView_Open]: the cutscene %d is played next%s%s%s%s\n", program->next, player->nextFile[0] != '\0' ?
                ", " : "", player->nextFile, player->nextFile[0] != '\0' ? " of " : "", player->nextFolder);
        else if (ok && !program->found)
            Log_Info("[AUTHView_Open]: the program of the map doesn't play the cutscene %d\n", cutscene);
        MapProgram_FreeBytecode(&bytecode);
    }
    MAPINFO_Free(&mapinfo);
    return ok;
}
