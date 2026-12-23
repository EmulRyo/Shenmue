#include "scenario/scnCutsceneInternal.h"

#define SCNCUTSCENE_MAX_STARTS  16      // Functions from which the emulation looks for the call that plays the slot
#define SCNCUTSCENE_MAX_CALLERS 8       // Functions tried at each level up
#define SCNCUTSCENE_LOAD_CALLS  64      // Calls seen up from one that plays the slot, to find what is loaded in it
#define SCNCUTSCENE_MAX_WAITS   64      // Of a path of the capture
#define SCNCUTSCENE_MAX_SETTERS 8       // Functions run to know where a character is
#define SCNCUTSCENE_SETTER_STEPS 100000 // Of each one

static void ClearCalls(SCNCutscene* cutscene) {
    cutscene->nodeCount = 0;
    cutscene->soundCount = 0;
    cutscene->bankCount = 0;
    cutscene->placeCount = 0;
    cutscene->displayCount = 0;
    cutscene->attachCount = 0;
    cutscene->reachCount = 0;
    cutscene->fadeCount = 0;
    cutscene->lightCount = 0;
    cutscene->faceCount = 0;
    cutscene->handCount = 0;
    cutscene->shakeCount = 0;
    cutscene->poemCount = 0;
    cutscene->scaleCount = 0;
    cutscene->clothTypeCount = 0;
    cutscene->clothFlagCount = 0;
    cutscene->clothResetCount = 0;
    cutscene->objectMotionCount = 0;
    cutscene->playMotionCount = 0;
    cutscene->partMotionCount = 0;
    cutscene->imageCount = 0;
    cutscene->sourceCount = 0;
    cutscene->screenCount = 0;
    cutscene->mapCallCount = 0;
}

// The run of a function that places a character
typedef struct {
    Context*    context;
    Setter*     setter;
} SetterRun;

static void OnSetterCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory,
    VM_Answer* answer) {
    (void)yielded;
    (void)path;
    const SetterRun* run = context;
    Setter* setter = run->setter;
    if (call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    bool angle = call->id == SCNGAME_SET_ANGLE;
    if ((call->id != SCNGAME_SET_POSITION && !angle) || call->count < 3 || !VM_Known(call, 0) || !VM_Known(call, 1) ||
        !VM_Known(call, 2) || call->values[0] != setter->character || (call->values[1] & SCNCUTSCENE_PLACE_ADD))
        return;
    uint8_t bytes[12];
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(bytes), bytes, &known))
        return;
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (int v = 0; v < 3; v++) {
        if (!(call->values[1] & selected[v]) || ((known >> (v * 4)) & 0xF) != 0xF)
            continue;
        uint32_t value;
        memcpy(&value, bytes + v * 4, 4);
        if (!(setter->known[angle] >> v & 1)) {
            setter->values[angle][v] = value;
            setter->known[angle] |= (uint8_t)(1 << v);
        } else if (setter->values[angle][v] != value)
            setter->differ[angle] |= (uint8_t)(1 << v);
    }
}

static void InitializeSetter(void* context, VM_Memory* memory) {
    CutsceneCalls_Initialize(((SetterRun*)context)->context, memory);
}

// Where the functions that place a character put it: those that call SetPosition or SetAngle with its ID, run from their
// start with Ryo's position known (e.g. the function of the loop of scene/01/d000 that places VM_0 and VM_1 by the zone
// where Ryo is). NULL on memory error
const Setter* Cutscene_SetterOf(Context* c, uint32_t character) {
    for (uint32_t i = 0; i < c->setterCount; i++) {
        if (c->setters[i].character == character)
            return &c->setters[i];
    }
    if (!GROWARRAY_PUSH(c->setters, c->setterCount, 8, (Setter) { .character = character })) {
        c->ok = false;
        return NULL;
    }
    Setter* setter = &c->setters[c->setterCount - 1];
    const BC_Program* program = c->program;
    int functions[SCNCUTSCENE_MAX_SETTERS];
    uint32_t count = 0;
    for (uint32_t i = 0; i < program->callCount && count < SCNCUTSCENE_MAX_SETTERS; i++) {
        const SH4_Call* call = &program->calls[i];
        if (call->kind != SH4_CALL_GAME || (call->id != SCNGAME_SET_POSITION && call->id != SCNGAME_SET_ANGLE) ||
            call->argumentCount < 1 || call->arguments[0].kind != SH4_VALUE_CONSTANT || call->arguments[0].value != character)
            continue;
        int function = BC_FunctionAt(program, call->address);
        bool seen = function < 0;
        for (uint32_t f = 0; f < count && !seen; f++)
            seen = functions[f] == function;
        if (!seen)
            functions[count++] = function;
    }
    SetterRun run = { c, setter };
    VM_Environment environment = { &run, OnSetterCall, NULL, NULL, true, NULL, SCNCUTSCENE_MAX_WAITS, InitializeSetter,
        SCNCUTSCENE_SETTER_STEPS };
    for (uint32_t f = 0; f < count; f++) {
        VM_Result result;
        if (!VM_RunFrom(program, program->functions[functions[f]], &environment, &result)) {
            c->ok = false;
            return NULL;
        }
        VM_Free(&result);
    }
    return setter;
}

// The function is started as a thread
static bool IsThread(const BC_Program* program, uint32_t function) {
    for (uint32_t c = 0; c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        if (call->kind == SH4_CALL_GAME && call->id == SCNGAME_START_THREAD && call->argumentCount >= 1 &&
            call->arguments[0].kind == SH4_VALUE_CONSTANT && call->arguments[0].value == function)
            return true;
    }
    return false;
}

// A call to a function of the program, or that starts it as a thread
static bool CallsFunction(const SH4_Call* call, uint32_t function) {
    return (call->kind == SH4_CALL_LOCAL && call->target == function) ||
        (call->kind == SH4_CALL_GAME && call->id == SCNGAME_START_THREAD && call->argumentCount >= 1 &&
        call->arguments[0].kind == SH4_VALUE_CONSTANT && call->arguments[0].value == function);
}

// The functions (indexes) that call a function of the program, or start it as a thread. Up to max
static uint32_t Callers(const BC_Program* program, uint32_t function, uint32_t* callers, uint32_t max) {
    uint32_t count = 0;
    for (uint32_t c = 0; c < program->callCount && count < max; c++) {
        const SH4_Call* call = &program->calls[c];
        int caller = CallsFunction(call, function) ? BC_FunctionAt(program, call->address) : -1;
        bool seen = caller < 0 || program->functions[caller] == function;
        for (uint32_t i = 0; i < count && !seen; i++)
            seen = callers[i] == (uint32_t)caller;
        if (!seen)
            callers[count++] = (uint32_t)caller;
    }
    return count;
}

// What a call or a function loads in the slot of the cutscene, with a constant slot
typedef enum {
    LOADS_NONE,
    LOADS_OTHER,        // Other files, or files not known
    LOADS_FILE,         // The file of the cutscene, also with others
} Loaded;

static Loaded LoadedBy(const Context* c, const SH4_Call* call) {
    if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_SEQUENCE || call->argumentCount < 2 ||
        call->arguments[0].kind != SH4_VALUE_CONSTANT || call->arguments[0].value != 0 ||
        call->arguments[1].kind != SH4_VALUE_CONSTANT || call->arguments[1].value != c->slot)
        return LOADS_NONE;
    const char* strings[2] = { NULL, NULL };
    for (uint32_t s = 0; s < 2 && s + 2 < call->argumentCount; s++) {
        if (call->arguments[s + 2].kind == SH4_VALUE_DATA)
            strings[s] = BC_IsEmptyString(c->program, call->arguments[s + 2].value) ? "" :
                BC_DataString(c->program, call->arguments[s + 2].value);
    }
    return strings[0] != NULL && CutsceneCalls_IsFile(strings[0], strings[1], c->file, c->folder) ? LOADS_FILE : LOADS_OTHER;
}

// By the calls of a function (index)
static Loaded LoadedIn(const Context* c, uint32_t function) {
    const BC_Program* program = c->program;
    Loaded loaded = LOADS_NONE;
    for (uint32_t i = 0; i < program->callCount && loaded != LOADS_FILE; i++) {
        Loaded own = BC_FunctionAt(program, program->calls[i].address) == (int)function ? LoadedBy(c, &program->calls[i]) : LOADS_NONE;
        loaded = own > loaded ? own : loaded;
    }
    return loaded;
}

// What is in the slot at an address of a function (index), by the last load before it: of the function or of those that it
// calls
static Loaded LoadedBefore(const Context* c, uint32_t function, uint32_t address) {
    const BC_Program* program = c->program;
    Loaded loaded = LOADS_NONE;
    for (uint32_t i = 0; i < program->callCount && program->calls[i].address < address; i++) {
        const SH4_Call* call = &program->calls[i];
        if (BC_FunctionAt(program, call->address) != (int)function)
            continue;
        int callee = call->kind == SH4_CALL_LOCAL ? BC_FunctionAt(program, call->target) : -1;
        Loaded own = callee >= 0 ? LoadedIn(c, (uint32_t)callee) : LoadedBy(c, call);
        loaded = own != LOADS_NONE ? own : loaded;
    }
    return loaded;
}

// What is in the slot at a call of the program: what its function loads before it, else what the functions that call its
// function load before doing it, level by level up to the nearest ones that load something
static Loaded LoadedAt(const Context* c, const SH4_Call* call) {
    const BC_Program* program = c->program;
    uint32_t calls[SCNCUTSCENE_LOAD_CALLS] = { (uint32_t)(call - program->calls) };
    uint32_t count = 1;
    for (uint32_t first = 0, end = 1; first < end; first = end, end = count) {
        Loaded loaded = LOADS_NONE;
        for (uint32_t i = first; i < end; i++) {
            uint32_t address = program->calls[calls[i]].address;
            int function = BC_FunctionAt(program, address);
            Loaded own = function >= 0 ? LoadedBefore(c, (uint32_t)function, address) : LOADS_NONE;
            loaded = own > loaded ? own : loaded;
        }
        if (loaded != LOADS_NONE)
            return loaded;
        for (uint32_t i = first; i < end; i++) {
            int function = BC_FunctionAt(program, program->calls[calls[i]].address);
            for (uint32_t j = 0; j < program->callCount && function >= 0 && count < SCNCUTSCENE_LOAD_CALLS; j++) {
                bool seen = !CallsFunction(&program->calls[j], program->functions[function]);
                for (uint32_t k = 0; k < count && !seen; k++)
                    seen = calls[k] == j;
                if (!seen)
                    calls[count++] = j;
            }
        }
    }
    return LOADS_NONE;
}

bool SCNCutscene_Run(const BC_Program* program, uint32_t slot, const char* file, uint32_t frames,
    const SCNCutscene_Scene* scene, SCNCutscene* cutscene) {
    memset(cutscene, 0, sizeof(*cutscene));
    cutscene->previous = -1;
    cutscene->next = -1;
    cutscene->hour = -1;
    Context context = { .program = program, .slot = slot, .file = file, .frames = frames, .scene = scene,
        .cutscene = cutscene, .ok = true };
    context.map = scene != NULL ? scene->map : NULL;
    context.folder = scene != NULL ? scene->folder : NULL;
    uint32_t* parameters = SCNGoal_SlotParameters(program);
    // With the file: the calls that play the slot after a load of another file aren't on the way (the fight of
    // scene/03/mend plays the slots 2 and 3 with files of M0W0, where the emulation from the entry point got lost before
    // the calls that play seqdata5.bin and seqdata6.bin of CHAIAUTH)
    bool* skipped = parameters != NULL && file != NULL ? calloc(program->callCount + 1, sizeof(bool)) : NULL;
    for (uint32_t c = 0; skipped != NULL && c < program->callCount; c++)
        skipped[c] = SCNGoal_PlaysSlot(program, &program->calls[c], parameters, slot) &&
            LoadedAt(&context, &program->calls[c]) == LOADS_OTHER;
    uint32_t* distances = parameters != NULL && (file == NULL || skipped != NULL) ?
        SCNGoal_Distances(program, parameters, slot, skipped) : NULL;
    context.otherCalls = skipped;
    if (distances == NULL) {
        free(skipped);
        free(parameters);
        return false;
    }
    VM_Environment environment = { &context, CutsceneCalls_OnCall, NULL, CutsceneCalls_OnCapture, true, distances, SCNCUTSCENE_MAX_WAITS, CutsceneCalls_Initialize, 0, NULL,
        scene != NULL && scene->knownOperands, CutsceneCalls_OnService };
    context.fromEntry = true;
    VM_Snapshot* snapshot = VM_Capture(program, &environment);
    context.fromEntry = false;
    int start = snapshot != NULL ? BC_FunctionAt(program, program->scn->header.entry) : -1;
    context.startMap = snapshot == NULL && scene != NULL && scene->mapStart != NULL;
    // When the emulation from the entry point doesn't get to it: from the functions that load the file in the slot, on a
    // path that loads it (the program can play the slot with other files in other functions, e.g. seqdata0.bin of NZOM in
    // scene/03/mend, after those of BUSAUTH and CHAIAUTH). Then with the file of the same name of another folder loaded
    // over it (scene/03/mbqc loads seqdata0.bin of its folder, then that of BAT_MBQC, and plays it)
    for (int pass = 0; pass < 2 && file != NULL && snapshot == NULL; pass++) {
        context.loadFirst = true;
        context.replaced = pass == 1;
        for (uint32_t f = 0, tried = 0; f < program->functionCount && snapshot == NULL && context.ok &&
            tried < SCNCUTSCENE_MAX_STARTS; f++) {
            if (LoadedIn(&context, f) != LOADS_FILE)
                continue;
            tried++;
            snapshot = VM_CaptureFrom(program, program->functions[f], &environment);
            start = (int)f;
        }
    }
    if (snapshot == NULL)
        context.loadFirst = context.replaced = false;
    // Else from the functions that give the slot as a constant to a call that plays it (a call deep in the loops of the
    // map, e.g. the cutscene 16 of scene/01/d000, played by func(16) when Ryo takes the bus)
    int last = -1;
    for (uint32_t c = 0, tried = 0; c < program->callCount && snapshot == NULL && context.ok; c++) {
        int function = BC_FunctionAt(program, program->calls[c].address);
        if (function < 0 || function == last || !SCNGoal_PlaysSlot(program, &program->calls[c], parameters, slot))
            continue;
        // Not one that plays another file in the slot
        if (file != NULL && LoadedAt(&context, &program->calls[c]) == LOADS_OTHER)
            continue;
        last = function;    // The calls are sorted by address: those of a function follow each other
        snapshot = VM_CaptureFrom(program, program->functions[function], &environment);
        start = function;
        if (++tried == SCNCUTSCENE_MAX_STARTS)
            break;
    }
    // Then up, from the functions that call it, as long as they get to the call (e.g. the event of the vending machine
    // of scene/01/d000 that places JIHN, then the loop of the map that places VM_0 where Ryo is)
    for (uint32_t level = 0; snapshot != NULL && start >= 0 && start != BC_FunctionAt(program, program->scn->header.entry) &&
        level < SCNCUTSCENE_MAX_LEVELS && context.ok; level++) {
        uint32_t callers[SCNCUTSCENE_MAX_CALLERS];
        uint32_t count = Callers(program, program->functions[start], callers, SCNCUTSCENE_MAX_CALLERS);
        VM_Snapshot* up = NULL;
        for (uint32_t i = 0; i < count && up == NULL; i++) {
            // From a thread that loops frame after frame (the loop of the map), after it has run once (e.g. the loop of
            // scene/01/d000 calls the event of the vending machine, then places the machines VM_0 and VM_1 where Ryo is)
            context.waitFirst = IsThread(program, program->functions[callers[i]]);
            up = VM_CaptureFrom(program, program->functions[callers[i]], &environment);
            context.waitFirst = false;
            if (up != NULL)
                start = (int)callers[i];
        }
        if (up == NULL)
            break;
        VM_FreeSnapshot(snapshot);
        snapshot = up;
        cutscene->levels++;
    }
    free(parameters);
    free(distances);
    free(skipped);
    context.otherCalls = NULL;
    if (snapshot == NULL) {
        free(context.setters);
        free(context.poolHands);
        free(context.poolSounds);
        free(context.poolBanks);
        free(context.poolAttaches);
        free(context.poolParts);
    free(context.poolImages);
    free(context.poolScales);
    free(context.poolClothTypes);
    free(context.poolClothFlags);
    free(context.poolClothResets);
        free(context.poolSources);
        return context.ok;
    }
    cutscene->found = true;
    cutscene->start = start >= 0 ? program->functions[start] : program->scn->header.entry;
    cutscene->hour = SCNDisplay_SnapshotClock(snapshot, &cutscene->asksDate);
    cutscene->address = VM_SnapshotAddress(snapshot);
    int function = BC_FunctionAt(program, cutscene->address);
    cutscene->function = function >= 0 ? program->functions[function] : cutscene->address;
    // From the start of the function, so that what it does before the cutscene is kept (e.g. the doors of the bus
    // opened); from the call if the run doesn't reach it that way
    VM_TimedEnvironment timed = { &context, CutsceneCalls_OnTimedCall, CutsceneCalls_OnService };
    CutsceneCalls_FindLoaders(&context);
    CutsceneCalls_AddSnapshotCharacters(&context, snapshot);
    // The state of the map when the program plays the cutscene, as its path to the call leaves it
    if (context.map != NULL) {
        cutscene->mapFollowed = true;
        bool followed = SCNMap_FromSnapshot(context.map, snapshot, &cutscene->mapStart);
        if (!followed && context.startMap)
            cutscene->mapStart = *scene->mapStart;
        // The path loads no model of the map: those that the program goes on loading under the covered screen are there
        // (a path that loads its map starts without them, e.g. seqdata2 of M0W0 in scene/03/mend)
        bool loadedMap = context.startMap && scene->mapLoaded != NULL &&
            memcmp(cutscene->mapStart.slotPackages, scene->mapStart->slotPackages, sizeof(scene->mapStart->slotPackages)) == 0;
        // The path doesn't change the map
        SCNMap_State before;
        bool packageMap = context.startMap && memcmp(&cutscene->mapStart, scene->mapStart, sizeof(SCNMap_State)) == 0 &&
            CutsceneCarry_PackageMap(&context, &before);
        if (packageMap)
            cutscene->mapStart = before;
        // With the packages that the start of the map loads on the paths not followed to the cutscene (e.g. the ground
        // of map0 of scene/01/d000, loaded before the first frame on a path other than that to its cutscene 2)
        if (scene->mapStart != NULL && !packageMap)
            SCNMap_AddPackages(loadedMap ? scene->mapLoaded : scene->mapStart, &cutscene->mapStart);
    }
    // What the cutscenes played before and the path carry to it, before its calls (those of the start of the function
    // are run again)
    Carry carry;
    bool carrying = scene != NULL && scene->chain != NULL;
    if (carrying) {
        CutsceneCarry_Load(NULL, snapshot, &carry);
        CutsceneCarry_Add(&context, &carry, cutscene->function, cutscene->address);
        CutsceneCarry_SlotFiles(&context, &carry);
    }
    // Past its end, to find the cutscene played next
    uint32_t runFrames = frames + (scene != NULL && scene->next ? SCNCUTSCENE_NEXT_FRAMES : 0);
    bool ok = VM_RunTimed(program, snapshot, true, runFrames, &timed, &cutscene->run);
    if (ok && context.ok && !cutscene->run.started) {
        ClearCalls(cutscene);
        cutscene->function = cutscene->address;
        CutsceneCalls_AddSnapshotCharacters(&context, snapshot);
        if (carrying) {
            CutsceneCarry_Add(&context, &carry, 0, 0);
            CutsceneCarry_SlotFiles(&context, &carry);
        }
        cutscene->next = -1;
        cutscene->nextFile = NULL;
        context.frames = frames;
        ok = VM_RunTimed(program, snapshot, false, runFrames, &timed, &cutscene->run);
    }
    if (cutscene->run.frames > frames)
        cutscene->run.frames = frames;
    VM_FreeSnapshot(snapshot);
    free(context.setters);
    free(context.loaders);
    free(context.poolHands);
    free(context.poolSounds);
    free(context.poolBanks);
    free(context.poolAttaches);
    free(context.poolParts);
    free(context.poolImages);
    free(context.poolScales);
    free(context.poolClothTypes);
    free(context.poolClothFlags);
    free(context.poolClothResets);
    free(context.poolSources);
    if (!ok || !context.ok) {
        SCNCutscene_Free(cutscene);
        return false;
    }
    return true;
}

// The program shows (1) or hides (2) the character in a call with its ID
static bool DisplaysById(const BC_Program* program, uint32_t character, uint32_t value) {
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        if (call->kind == SH4_CALL_GAME && call->id == SCNGAME_CHARACTER_DISPLAY && call->argumentCount >= 2 &&
            call->arguments[0].kind == SH4_VALUE_CONSTANT && call->arguments[0].value == character &&
            call->arguments[1].kind == SH4_VALUE_CONSTANT && call->arguments[1].value == value)
            return true;
    }
    return false;
}

static bool IsInData(const BC_Program* program, uint32_t character) {
    const SCN_Header* header = &program->scn->header;
    for (uint32_t offset = header->dataStart; offset + 4 <= header->end; offset++) {
        if (memcmp(program->scn->data + offset, &character, 4) == 0)
            return true;
    }
    return false;
}

bool SCNCutscene_ReadProps(const BC_Program* program, SCNCutscene* cutscene) {
    cutscene->propCount = 0;
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_CHARACTER_DISPLAY || call->argumentCount < 2 ||
            call->arguments[0].kind != SH4_VALUE_CONSTANT || call->arguments[1].kind != SH4_VALUE_CONSTANT ||
            call->arguments[1].value != 1)
            continue;
        uint32_t character = call->arguments[0].value;
        if (SCNCutscene_IsProp(cutscene, character) || !DisplaysById(program, character, 2) || IsInData(program, character))
            continue;
        if (!GROWARRAY_PUSH(cutscene->props, cutscene->propCount, 16, character))
            return false;
    }
    return true;
}

void SCNCutscene_Free(SCNCutscene* cutscene) {
    free(cutscene->nodes);
    free(cutscene->sounds);
    free(cutscene->banks);
    free(cutscene->places);
    free(cutscene->displays);
    free(cutscene->attaches);
    free(cutscene->reaches);
    free(cutscene->packages);
    free(cutscene->fades);
    free(cutscene->lights);
    free(cutscene->faces);
    free(cutscene->hands);
    free(cutscene->shakes);
    free(cutscene->poems);
    free(cutscene->scales);
    free(cutscene->clothTypes);
    free(cutscene->clothFlags);
    free(cutscene->clothResets);
    free(cutscene->objectMotions);
    free(cutscene->playMotions);
    free(cutscene->partMotions);
    free(cutscene->images);
    free(cutscene->sources);
    free(cutscene->screens);
    free(cutscene->props);
    free(cutscene->mapCalls);
    memset(cutscene, 0, sizeof(*cutscene));
}
