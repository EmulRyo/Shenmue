#include "scenario/scnCutsceneInternal.h"

#define SCNCUTSCENE_MAX_STARTS  16      // Functions from which the emulation looks for the call that plays the slot
#define SCNCUTSCENE_MAX_CALLERS 8       // Functions tried at each level up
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
    cutscene->scaleCount = 0;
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

// The functions (indexes) that call a function of the program, or start it as a thread. Up to max
static uint32_t Callers(const BC_Program* program, uint32_t function, uint32_t* callers, uint32_t max) {
    uint32_t count = 0;
    for (uint32_t c = 0; c < program->callCount && count < max; c++) {
        const SH4_Call* call = &program->calls[c];
        bool calls = call->kind == SH4_CALL_LOCAL && call->target == function;
        bool starts = call->kind == SH4_CALL_GAME && call->id == SCNGAME_START_THREAD && call->argumentCount >= 1 &&
            call->arguments[0].kind == SH4_VALUE_CONSTANT && call->arguments[0].value == function;
        int caller = calls || starts ? BC_FunctionAt(program, call->address) : -1;
        bool seen = caller < 0 || program->functions[caller] == function;
        for (uint32_t i = 0; i < count && !seen; i++)
            seen = callers[i] == (uint32_t)caller;
        if (!seen)
            callers[count++] = (uint32_t)caller;
    }
    return count;
}

bool SCNCutscene_Run(const BC_Program* program, uint32_t slot, const char* file, uint32_t frames,
    const SCNCutscene_Scene* scene, SCNCutscene* cutscene) {
    memset(cutscene, 0, sizeof(*cutscene));
    cutscene->previous = -1;
    cutscene->next = -1;
    Context context = { .program = program, .slot = slot, .file = file, .frames = frames, .scene = scene,
        .cutscene = cutscene, .ok = true };
    context.map = scene != NULL ? scene->map : NULL;
    uint32_t* parameters = SCNGoal_SlotParameters(program);
    uint32_t* distances = parameters != NULL ? SCNGoal_Distances(program, parameters, slot) : NULL;
    if (distances == NULL) {
        free(parameters);
        return false;
    }
    VM_Environment environment = { &context, CutsceneCalls_OnCall, NULL, CutsceneCalls_OnCapture, true, distances, SCNCUTSCENE_MAX_WAITS, CutsceneCalls_Initialize, 0, NULL };
    context.fromEntry = true;
    VM_Snapshot* snapshot = VM_Capture(program, &environment);
    context.fromEntry = false;
    int start = snapshot != NULL ? BC_FunctionAt(program, program->scn->header.entry) : -1;
    context.startMap = snapshot == NULL && scene != NULL && scene->mapStart != NULL;
    // From the functions that give the slot as a constant to a call that plays it, when the emulation from the entry
    // point doesn't get to it (a call deep in the loops of the map, e.g. the cutscene 16 of scene/01/d000, played by
    // func(16) when Ryo takes the bus)
    int last = -1;
    for (uint32_t c = 0, tried = 0; c < program->callCount && snapshot == NULL && context.ok; c++) {
        int function = BC_FunctionAt(program, program->calls[c].address);
        if (function < 0 || function == last || !SCNGoal_PlaysSlot(program, &program->calls[c], parameters, slot))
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
    if (snapshot == NULL) {
        free(context.setters);
        free(context.poolHands);
        free(context.poolSounds);
        free(context.poolBanks);
        free(context.poolAttaches);
        free(context.poolParts);
    free(context.poolImages);
        free(context.poolSources);
        return context.ok;
    }
    cutscene->found = true;
    cutscene->start = start >= 0 ? program->functions[start] : program->scn->header.entry;
    cutscene->address = VM_SnapshotAddress(snapshot);
    int function = BC_FunctionAt(program, cutscene->address);
    cutscene->function = function >= 0 ? program->functions[function] : cutscene->address;
    // From the start of the function, so that what it does before the cutscene is kept (e.g. the doors of the bus
    // opened); from the call if the run doesn't reach it that way
    VM_TimedEnvironment timed = { &context, CutsceneCalls_OnTimedCall };
    CutsceneCalls_FindLoaders(&context);
    CutsceneCalls_AddSnapshotCharacters(&context, snapshot);
    // The state of the map when the program plays the cutscene, as its path to the call leaves it
    if (context.map != NULL) {
        cutscene->mapFollowed = true;
        if (!SCNMap_FromSnapshot(context.map, snapshot, &cutscene->mapStart) && context.startMap)
            cutscene->mapStart = *scene->mapStart;
        // With the packages that the start of the map loads on the paths not followed to the cutscene (e.g. the ground
        // of map0 of scene/01/d000, loaded before the first frame on a path other than that to its cutscene 2)
        if (scene->mapStart != NULL)
            SCNMap_AddPackages(scene->mapStart, &cutscene->mapStart);
    }
    // What the cutscenes played before and the path carry to it, before its calls (those of the start of the function
    // are run again)
    Carry carry;
    bool carrying = scene != NULL && scene->chain != NULL;
    if (carrying) {
        CutsceneCarry_Load(NULL, snapshot, &carry);
        CutsceneCarry_Add(&context, &carry, cutscene->function, cutscene->address);
    }
    // Past its end, to find the cutscene played next
    uint32_t runFrames = frames + (scene != NULL && scene->next ? SCNCUTSCENE_NEXT_FRAMES : 0);
    bool ok = VM_RunTimed(program, snapshot, true, runFrames, &timed, &cutscene->run);
    if (ok && context.ok && !cutscene->run.started) {
        ClearCalls(cutscene);
        cutscene->function = cutscene->address;
        CutsceneCalls_AddSnapshotCharacters(&context, snapshot);
        if (carrying)
            CutsceneCarry_Add(&context, &carry, 0, 0);
        cutscene->next = -1;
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
    free(context.poolSources);
    if (!ok || !context.ok) {
        SCNCutscene_Free(cutscene);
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
    free(cutscene->scales);
    free(cutscene->objectMotions);
    free(cutscene->playMotions);
    free(cutscene->partMotions);
    free(cutscene->images);
    free(cutscene->sources);
    free(cutscene->screens);
    free(cutscene->mapCalls);
    memset(cutscene, 0, sizeof(*cutscene));
}
