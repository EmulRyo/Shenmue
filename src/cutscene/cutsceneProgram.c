#include "core/growArray.h"
#include "core/log.h"
#include "core/thread.h"
#include "cutscene/cutscenePlayer.h"

#define DOOR_DISTANCE   0.1f    // At most, from the start of the curves of a door to its place in the door table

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

// The frames of the AUTH file that the program loads, 0 if it isn't found
static uint32_t SequenceFrames(MapPackages* packages, const char* mapinfoPath, const SD_Reference* reference) {
    char name[CUTSCENEPLAYER_PATH_SIZE + 16];
    snprintf(name, sizeof(name), "%s #%d", mapinfoPath, reference->number);
    size_t size = 0;
    AUTH_Sequence sequence;
    uint8_t* data = MapProgram_LoadSequenceFrom(packages, mapinfoPath, reference, &size);
    uint32_t frames = 0;
    if (data != NULL && AUTH_LoadFromMemory(data, size, name, &sequence)) {
        frames = sequence.duration;
        AUTH_Free(&sequence);
    }
    free(data);
    return frames;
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
static uint32_t* CutsceneFrames(MapPackages* packages, const char* mapinfoPath, const MAPINFO_File* mapinfo, const SD_Data* data,
    uint32_t slotCount, const SD_Reference** files) {
    uint32_t* frames = calloc(slotCount + 1, sizeof(uint32_t));
    for (uint32_t i = 0; frames != NULL && i < slotCount; i++) {
        if (i < mapinfo->cutsceneCount && mapinfo->cutscenes[i].size > 0) {
            AUTH_Sequence sequence;
            if (SlotCutscene(mapinfoPath, mapinfo, data, i, &sequence, &files[i])) {
                frames[i] = sequence.duration;
                AUTH_Free(&sequence);
            }
            continue;
        }
        const SD_Reference* reference = CutsceneProgram_SlotSequence(data, i);
        frames[i] = reference != NULL ? SequenceFrames(packages, mapinfoPath, reference) : 0;
        files[i] = frames[i] != 0 ? reference : NULL;
    }
    return frames;
}

// The frames of the AUTH files of all the loads of the program (data, NULL for none), 0 for the others, given to the
// chain (SCNCutscene_ChainLoads). NULL on memory error
static uint32_t* LoadFrames(MapPackages* packages, const char* mapinfoPath, const SD_Data* data, SCNCutscene_Chain* chain) {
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
        if (frames[i] == 0)
            frames[i] = SequenceFrames(packages, mapinfoPath, reference);
    }
    if (frames != NULL && chain != NULL)
        SCNCutscene_ChainLoads(chain, count > 0 ? data->references : NULL, frames, count);
    return frames;
}

// The cutscenes of the map in its session, read once: their slots, their frames and the chain of those played before
// others. Returns false on memory error
static bool ReadCutscenes(MapSession* session) {
    if (session->cutscenesRead)
        return true;
    const SD_Data* data = session->hasData ? &session->data : NULL;
    session->slotCount = SlotCount(&session->mapinfo, data);
    session->files = calloc(session->slotCount + 1, sizeof(SD_Reference*));
    session->frames = session->files != NULL ? CutsceneFrames(&session->packages, session->path, &session->mapinfo, data,
        session->slotCount, session->files) : NULL;
    session->chain = session->frames != NULL ? SCNCutscene_NewChain(&session->bytecode.program, session->hasSetup ?
        &session->setup : NULL, session->frames, session->files, session->slotCount) : NULL;
    session->loadFrames = session->chain != NULL ? LoadFrames(&session->packages, session->path, data, session->chain) : NULL;
    // Not needed any more
    MapProgram_FreePackages(&session->packages);
    session->cutscenesRead = session->loadFrames != NULL;
    if (!session->cutscenesRead) {
        SCNCutscene_FreeChain(session->chain);
        free((void*)session->files);
        free(session->frames);
        session->chain = NULL;
        session->files = NULL;
        session->frames = NULL;
    }
    return session->cutscenesRead;
}

// What a cutscene tells of the game: Ryo where it starts, its characters, which it moves, and their motions. characters
// and motions: room for the characters and for the commands of the sequence
static void SequenceScene(const AUTH_Sequence* sequence, uint32_t* characters, SCNCutscene_MotionCommand* motions,
    SCNCutscene_Scene* scene) {
    scene->characters = characters;
    scene->sequence = characters != NULL ? sequence : NULL;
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

#define MAX_HOURS 8    // MapSceneDate_HourCount

// A search of the cutscene at an hour, run in a thread
typedef struct {
    const BC_Program*   program;
    uint32_t            slot;
    const char*         file;
    uint32_t            frames;
    SCNCutscene_Scene   scene;
    SCNDisplay_Time     time;
    bool                ok;
    int                 score;      // From further up, else through the date (0 if not found)
} HourRun;

static void RunAtHour(void* arg) {
    HourRun* r = arg;
    r->scene.time = &r->time;
    SCNCutscene run;
    r->ok = SCNCutscene_Run(r->program, r->slot, r->file, r->frames, &r->scene, &run);
    if (r->ok) {
        r->score = run.found ? 1 + (int)run.levels * 2 + run.asksDate : 0;
        SCNCutscene_Free(&run);
    }
}

// The first hour of the view of the maps at which the program gets to the cutscene from the furthest function up, and
// then on a path that asks for the date, when it doesn't get there the same way at all of them: at the other hours a
// condition on the hour stops the path, and the emulation gets to the cutscene from a function further down (e.g. NIGHT
// of scene/03/mfsy, from the function that calls it only from 19:00 on), or without the date (NIGHT of scene/02/mksg,
// played if the hour is 19 or more). CUTSCENEPROGRAM_ANY_HOUR if it gets there the same way at all of them
static int BestHour(const HourRun* runs, int count) {
    int best = -1;
    bool same = true;
    for (int h = 0; h < count; h++) {
        same &= runs[h].score == runs[0].score;
        if (runs[h].score > 0 && (best < 0 || runs[h].score > runs[best].score))
            best = h;
    }
    return !same && best >= 0 ? MapSceneDate_HourMinutes(best) : CUTSCENEPROGRAM_ANY_HOUR;
}

// The hour as the emulation follows the conditions, else with those joined with & false by one of them
// (VM_Environment.knownOperands): the emulation often leaves the condition on the hour aside, by another value of the
// condition that it doesn't know (YORU of scene/01/d000, played if var_106 == 0 & ... & hour >= 19), but sometimes
// knows wrong a value that is 0 at the start of the program and not in the game, which then stops the path at all hours
// (NIGHT of scene/02/mksg, by a local variable). The searches run in threads, at an ordinary day without events (the
// date of the view without weather). Returns false on memory error
static bool HourByDate(const BC_Program* program, uint32_t slot, const char* file, uint32_t frames,
    const SCNCutscene_Scene* scene, int* hour) {
    int count = MapSceneDate_HourCount() < MAX_HOURS ? MapSceneDate_HourCount() : MAX_HOURS;
    SCNCutscene_Way* way = SCNCutscene_FindWay(program, slot, file, scene->folder);
    bool ok = way != NULL;
    *hour = CUTSCENEPROGRAM_ANY_HOUR;
    for (int pass = 0; pass < 2 && ok && *hour == CUTSCENEPROGRAM_ANY_HOUR; pass++) {
        HourRun runs[MAX_HOURS];
        Thread threads[MAX_HOURS] = { 0 };
        for (int h = 0; h < count; h++) {
            int minutes = MapSceneDate_HourMinutes(h);
            HourRun* r = &runs[h];
            *r = (HourRun){ program, slot, file, frames, *scene, { 1986, 12, 2, minutes / 60, minutes % 60 }, false, 0 };
            r->scene.chain = NULL;
            r->scene.next = false;
            r->scene.knownOperands = pass == 1;
            r->scene.way = way;
        }
        // The last one in this thread
        for (int h = 0; h < count; h++) {
            threads[h] = h + 1 < count ? Thread_Create(RunAtHour, &runs[h]) : NULL;
            if (threads[h] == NULL)
                RunAtHour(&runs[h]);
        }
        for (int h = 0; h < count; h++) {
            if (threads[h] != NULL)
                Thread_Join(threads[h]);
            ok &= runs[h].ok;
        }
        *hour = BestHour(runs, count);
    }
    SCNCutscene_FreeWay(way);
    return ok;
}

#define DATE_CALLER_LEVELS 4    // Of the functions that call the function from which the path gets to the cutscene

// A function that calls the function start of the program, up to DATE_CALLER_LEVELS levels up, asks for the date: a
// condition on the hour there can decide whether the program gets to the cutscene, from a function further up than the
// emulation got (e.g. NIGHT of scene/02/mfsy, played by func(-1) from the loop of the map from 19:00 on)
static bool CallersAskDate(const BC_Program* program, uint32_t start) {
    int first = BC_FunctionAt(program, start);
    bool* seen = calloc(program->functionCount + 1, sizeof(bool));
    if (seen == NULL || first < 0) {
        free(seen);
        return false;
    }
    seen[first] = true;
    bool asks = false;
    for (int level = 0; level < DATE_CALLER_LEVELS && !asks; level++) {
        bool* next = calloc(program->functionCount + 1, sizeof(bool));
        if (next == NULL)
            break;
        for (uint32_t c = 0; c < program->callCount; c++) {
            const SH4_Call* call = &program->calls[c];
            int target = call->kind == SH4_CALL_LOCAL ? BC_FunctionAt(program, call->target) : -1;
            int caller = BC_FunctionAt(program, call->address);
            if (target >= 0 && caller >= 0 && seen[target] && program->functions[target] == call->target && !seen[caller])
                next[caller] = true;
        }
        for (uint32_t c = 0; c < program->callCount && !asks; c++) {
            const SH4_Call* call = &program->calls[c];
            int caller = BC_FunctionAt(program, call->address);
            asks = caller >= 0 && next[caller] && call->kind == SH4_CALL_GAME && call->id == SCNGAME_GET_DATE;
        }
        for (uint32_t f = 0; f < program->functionCount; f++)
            seen[f] |= next[f];
        free(next);
    }
    free(seen);
    return asks;
}

CutsceneProgram_Next* CutsceneProgram_NextCutscenes(const char* mapinfoPath, int arrivalHour, int** hours, uint32_t* count) {
    *count = 0;
    *hours = NULL;
    MAPINFO_File mapinfo;
    if (!MAPINFO_Load(mapinfoPath, &mapinfo)) {
        *hours = calloc(1, sizeof(int));
        return calloc(1, sizeof(CutsceneProgram_Next));
    }
    SD_Data data = { 0 };
    bool read = MapProgram_Read(mapinfoPath, &mapinfo, &data);
    uint32_t total = mapinfo.cutsceneCount + (read ? data.count : 0);
    uint32_t slotCount = SlotCount(&mapinfo, read ? &data : NULL);
    CutsceneProgram_Next* next = malloc((total + 1) * sizeof(CutsceneProgram_Next));
    *hours = malloc((total + 1) * sizeof(int));
    for (uint32_t i = 0; next != NULL && *hours != NULL && i < total; i++) {
        next[i] = (CutsceneProgram_Next) { -1, -1 };
        (*hours)[i] = CUTSCENEPROGRAM_ANY_HOUR;
    }
    MapBytecode bytecode;
    bool ok = next != NULL && *hours != NULL;
    if (ok && MapProgram_LoadBytecode(mapinfoPath, &mapinfo, &bytecode)) {
        SCNMap_Setup setup;
        bool hasSetup = SCNMap_LoadSetup(mapinfoPath, &mapinfo, &bytecode.program, &setup);
        const SD_Reference** files = calloc(slotCount + 1, sizeof(SD_Reference*));
        MapPackages packages = { 0 };
        uint32_t* frames = files != NULL ? CutsceneFrames(&packages, mapinfoPath, &mapinfo, read ? &data : NULL, slotCount, files) : NULL;
        // One chain for all, which keeps the runs of the cutscenes played before each one
        SCNCutscene_Chain* chain = frames != NULL ? SCNCutscene_NewChain(&bytecode.program, hasSetup ? &setup : NULL, frames,
            files, slotCount) : NULL;
        uint32_t* loadFrames = LoadFrames(&packages, mapinfoPath, read ? &data : NULL, chain);
        MapProgram_FreePackages(&packages);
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
                (*hours)[i] = (*hours)[same];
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
            scene.hasArrivalHour = arrivalHour >= 0;
            scene.arrivalHour = arrivalHour;
            SCNCutscene program;
            ok = characters != NULL && motions != NULL && SCNCutscene_Run(&bytecode.program, slot,
                file != NULL ? file->name : NULL, sequence.duration, &scene, &program);
            if (ok && program.found)
                next[i] = CutsceneProgram_FindNext(&data, program.next, program.nextFile != NULL ? program.nextFile->name : "",
                    program.nextFile != NULL ? program.nextFile->folder : "", program.next >= 0 &&
                    (uint32_t)program.next < mapinfo.cutsceneCount && mapinfo.cutscenes[program.next].size > 0);
            bool byDate = ok && program.found && program.hour < 0 &&
                (program.asksDate || CallersAskDate(&bytecode.program, program.start));
            if (ok && program.found)
                (*hours)[i] = program.hour;
            if (ok)
                SCNCutscene_Free(&program);
            if (byDate)
                ok = HourByDate(&bytecode.program, slot, file != NULL ? file->name : NULL, sequence.duration, &scene,
                    &(*hours)[i]);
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
        free(*hours);
        *hours = NULL;
        return NULL;
    }
    return next;
}

// The doors of a cutscene (dor0 to dor9) to which the program gives no model, as it doesn't play the cutscene (38 and 39 of
// scene/03/jomo): the one of the door table where the curves of the character start, whose position they repeat (dor4 of
// the cutscene 39 exactly, dor0 of 38 at 0.03 m, with the values of the cutscene 41, whose program gives that door). The ID
// doesn't tell it: the code of the doors gives each door near Ryo the first free character. Returns false on memory error
static bool FindDoors(CutscenePlayer* player, const MAPINFO_File* mapinfo) {
    SCNCutscene* program = &player->program;
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        const AUTH_Character* character = &player->sequence.characters[c];
        const AUTH_Curve* x = &character->curves[AUTH_CHARACTER_X];
        const AUTH_Curve* z = &character->curves[AUTH_CHARACTER_Z];
        bool given = strncmp(character->id, "dor", 3) != 0 || character->id[3] < '0' || character->id[3] > '9' || x->count == 0 ||
            z->count == 0;
        for (uint32_t i = 0; i < program->imageCount && !given; i++)
            given = program->images[i].character == character->idValue;
        const MAPINFO_Door* found = NULL;
        float nearest = DOOR_DISTANCE;
        for (uint32_t d = 0; d < mapinfo->doorCount && !given; d++) {
            const MAPINFO_Door* door = &mapinfo->doors[d];
            float distance = hypotf(x->values[0] - door->position[0], z->values[0] - door->position[2]);
            if (door->type == MAPINFO_DOOR_DOOR && door->record >= 0 && distance < nearest) {
                nearest = distance;
                found = door;
            }
        }
        if (found == NULL)
            continue;
        SCNCutscene_Image image = { .character = character->idValue, .door = true, .record = (uint32_t)found->record };
        snprintf(image.name, sizeof(image.name), "%s", found->model);
        if (!GROWARRAY_PUSH(program->images, program->imageCount, 8, image))
            return false;
        // The images are in the order of their frames
        memmove(program->images + 1, program->images, (program->imageCount - 1) * sizeof(*program->images));
        program->images[0] = image;
        Log_Info("[AUTHView_Open]: %s is the door %s of the record %d, %.3f m from its place\n", character->id, image.name,
            found->record, nearest);
    }
    return true;
}

// The paths of the objects of a cutscene: those of the PKS file of its package (files, to free after them), then those of the
// mapinfo.bin of its map
static bool LoadPaths(const char* mapinfoPath, const SD_Reference* file, const MAPINFO_File* mapinfo, IPAC_FileList* files,
    DYNA_List* paths) {
    bool ok = true;
    if (file != NULL) {
        char folder[CUTSCENEPLAYER_PATH_SIZE];
        Path_Directory(mapinfoPath, folder, sizeof(folder));
        const char* name = strrchr(file->folder, '/');
        char path[CUTSCENEPLAYER_PATH_SIZE + SD_NAME_SIZE];
        snprintf(path, sizeof(path), "%s/%s.pks", folder, name != NULL ? name + 1 : file->folder);
        if (FS_FileExists(path))
            PKS_LoadFiles(path, files);
    }
    for (uint32_t i = 0; i < files->count && ok; i++)
        ok = DYNA_Add(paths, files->files[i].data, files->files[i].size);
    const MAPINFO_Chunk* chunk = MAPINFO_FindChunk(mapinfo, "DYNA");
    return ok && (chunk == NULL || DYNA_Add(paths, mapinfo->data + chunk->offset, chunk->size));
}

// Runs the program of the map for a cutscene of its table: the slot cutscene, loaded from file (NULL for a cutscene of
// the SCEX chunk), after those that the program plays before it (their hands, music and map go on in it)
bool CutsceneProgram_Run(CutscenePlayer* player, int cutscene, const SD_Reference* file, MapScene* map,
    const SCNDisplay* display, bool* ran) {
    *ran = false;
    if (cutscene < 0 || !player->hasMapinfo)
        return true;
    // The session of the open map; its own one without the map, or if the bytecode is changed for the cutscene
    MapSession* own = NULL;
    MapSession* session = map != NULL && MapProgram_IsSession(map->session, player->mapinfoPath) &&
        !MapProgram_IsPlaced(player->mapinfoPath, file) ? map->session : NULL;
    if (session == NULL)
        session = own = MapProgram_OpenSession(player->mapinfoPath);
    if (session == NULL)
        return true;
    *ran = true;
    bool ok = true;
    if (session->bytecode.loaded) {
        const BC_Program* bytecode = &session->bytecode.program;
        // What the cutscene tells of the game: Ryo where it starts, and its characters, which it moves
        const AUTH_Sequence* sequence = &player->sequence;
        uint32_t* characters = malloc((sequence->characterCount + 1) * sizeof(uint32_t));
        SCNCutscene_MotionCommand* motions = malloc((sequence->commandCount + 1) * sizeof(SCNCutscene_MotionCommand));
        SCNCutscene_Scene scene = { 0 };
        SequenceScene(sequence, characters, motions, &scene);
        // What the map loads at its start, for the state of the map (its MAP models, its sky)
        if (player->hasMapSetup)
            SCNMap_FreeSetup(&player->mapSetup);
        player->hasMapSetup = session->hasSetup && SCNMap_CopySetup(&session->setup, &player->mapSetup);
        if (player->hasMapSetup) {
            SCNMap_FindUnloaded(&player->mapSetup, &session->bytecode.program, player->freedPackages);
            scene.map = &session->setup;
            if (display == NULL || map == NULL || !MapProgram_IsSession(map->session, player->mapinfoPath))
                display = MapScene_DateDisplay(map, scene.map);
            else if (!display->mapFollowed)
                display = NULL;
            scene.mapStart = display != NULL ? &display->map : NULL;
            scene.mapLoaded = display != NULL ? &display->loadedMap : NULL;
            scene.time = display != NULL ? &display->time : NULL;
        }
        double start = GetTime();
        // The cutscenes of the slots, also those that the program loads (e.g. scene/03/TERY plays seqdata2.bin to
        // seqdataB.bin of BIKE one after the other)
        if (own != NULL && session->hasData && MapProgram_PlaceUnused(player->mapinfoPath, &session->data, file, &session->bytecode))
            Log_Info("[AUTHView_Open]: the game never plays %s of %s: played in the place of another one\n", file->name,
                file->folder);
        scene.chain = ReadCutscenes(session) ? session->chain : NULL;
        if (scene.chain != NULL)
            SCNCutscene_RestartChain(scene.chain);
        double cutscenes = GetTime();
        scene.next = true;
        scene.folder = file != NULL ? file->folder : NULL;
        IPAC_FileList files = { 0 };
        DYNA_List paths = { 0 };
        ok = LoadPaths(player->mapinfoPath, file, &session->mapinfo, &files, &paths);
        scene.paths = &paths;
        ok = ok && characters != NULL && motions != NULL && SCNCutscene_Run(bytecode, (uint32_t)cutscene,
            file != NULL ? file->name : NULL, sequence->duration, &scene, &player->program);
        DYNA_Free(&paths);
        IPAC_FreeFiles(&files);
        ok = ok && (!player->program.found || SCNCutscene_ReadProps(bytecode, &player->program)) &&
            FindDoors(player, &session->mapinfo);
        for (uint32_t i = 0; i < sequence->characterCount && ok && player->program.found; i++)
            ok = SCNCutscene_ReadFurniture(bytecode, &player->program, sequence->characters[i].idValue);
        Log_Info("[Timing]: cutscene: files %.0f ms, program %.0f ms\n", (cutscenes - start) * 1000.0, (GetTime() - cutscenes) * 1000.0);
        // The names are kept: the data of the program is freed
        const SD_Reference* nextFile = ok ? player->program.nextFile : NULL;
        snprintf(player->nextFile, sizeof(player->nextFile), "%s", nextFile != NULL ? nextFile->name : "");
        snprintf(player->nextFolder, sizeof(player->nextFolder), "%s", nextFile != NULL ? nextFile->folder : "");
        player->program.nextFile = NULL;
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
    }
    MapProgram_CloseSession(own);
    return ok;
}
