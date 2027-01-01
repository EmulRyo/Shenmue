#include <float.h>
#include <math.h>
#include <stdio.h>
#include "core/text.h"
#include "formats/font/fon.h"
#include "formats/map/mapinfo.h"
#include "scenario/scnCutsceneInternal.h"

// The service of ctx[0x30] with the code of the doors: with (3, record, type), the placement of that type of the record
#define DOOR_SERVICE            1
#define DOOR_SERVICE_PLACEMENT  3
// With (5, &position), the index of the character (0 for dor0) of the door nearest to the position
#define DOOR_SERVICE_NEAREST    5
// With (4, angle), the same of the door near Ryo
#define DOOR_SERVICE_NEAR_RYO   4
#define OPERATOR_EQUAL          0x88    // Byte of the operator == of the bytecode
#define DOOR_CHARACTERS         10

#define START_INSTRUCTION       1       // BC_Program.starts
#define START_TARGET            2

// Adds a call to an array of the cutscene
#define ADD_CALL(c, calls, count, first, call) \
    ((c)->ok &= GROWARRAY_PUSH((c)->cutscene->calls, (c)->cutscene->count, first, call))

// A call to a function of the program that loads the package of a character (SCNGAME_PACKAGE until
// SCNGAME_EXISTS), with two variables of the program as the arguments of the character and of the name
typedef struct LoaderCall {
    uint32_t    address;
    uint32_t    character;  // Offsets of the variables
    uint32_t    name;
    uint32_t    folder;     // Offset in the data of the name of the folder
} LoaderCall;

// The state of a path for the capture: path[0], the AUTH file loaded in the slot; path[1], 1 once it has waited
enum {
    PATH_NOT_LOADED,
    PATH_FILE,          // The file
    PATH_OTHER,         // Another file, or a file not known
    PATH_REPLACED,      // Another file of the same name, over the file
};

// The characters of the memory of the game

uint32_t CutsceneCalls_ReadWord(VM_Memory* memory, uint32_t address, bool* known) {
    uint8_t bytes[4] = { 0 };
    uint32_t bits = 0;
    *known = VM_ReadMemory(memory, address, 4, bytes, &bits) && bits == 0xF;
    uint32_t value;
    memcpy(&value, bytes, 4);
    return value;
}

void CutsceneCalls_WriteWord(VM_Memory* memory, uint32_t address, uint32_t value, bool known) {
    VM_WriteMemory(memory, address, 4, (const uint8_t*)&value, known ? 0xF : 0);
}

// Address of the entry of a character, 0 if it has none and it can't be added (create false, or no room)
uint32_t CutsceneCalls_CharacterEntry(VM_Memory* memory, uint32_t character, bool create) {
    uint32_t free = 0;
    for (uint32_t i = 0; i < CHARACTER_COUNT; i++) {
        uint32_t address = VM_GAME_BASE + i * CHARACTER_SIZE;
        bool known;
        uint32_t id = CutsceneCalls_ReadWord(memory, address + CHARACTER_ID, &known);
        if (known && id == character)
            return address;
        if (!known && free == 0)
            free = address;
    }
    if (!create || free == 0)
        return 0;
    CutsceneCalls_WriteWord(memory, free + CHARACTER_ID, character, true);
    return free;
}

// The character is moved by the AUTH file during the cutscene
static bool IsSceneCharacter(const Context* c, uint32_t character) {
    for (uint32_t i = 0; c->scene != NULL && i < c->scene->characterCount; i++) {
        if (c->scene->characters[i] == character)
            return true;
    }
    return false;
}

// The position (floats) or the angles (integers) that the curves of the AUTH file give to a character of the cutscene
// when the program runs a frame. Returns false if they don't move it
static bool CurveVector(const Context* c, uint32_t character, bool angle, uint8_t bytes[12]) {
    const AUTH_Sequence* sequence = c->scene != NULL ? c->scene->sequence : NULL;
    for (uint32_t i = 0; sequence != NULL && i < sequence->characterCount; i++) {
        if (sequence->characters[i].idValue != character)
            continue;
        const AUTH_Curve* curves = &sequence->characters[i].curves[angle ? AUTH_CHARACTER_ROTATION_X : AUTH_CHARACTER_X];
        if (curves[0].count == 0 && curves[1].count == 0 && curves[2].count == 0)
            return false;
        // Past the jumps of that frame, as it is drawn
        float time = (SCNCutscene_DrawnFrame(c->callFrame) + 0.001f) / AUTH_FRAME_RATE;
        for (int v = 0; v < 3; v++) {
            float value = AUTH_CurveValue(&curves[v], time, 0.0f);
            uint32_t units = (uint32_t)(int32_t)lroundf(value * 65536.0f / 360.0f) & 0xFFFF;
            memcpy(bytes + v * 4, angle ? (const void*)&units : &value, 4);
        }
        return true;
    }
    return false;
}

// SetPosition and SetAngle: the values of the vector selected by the flags, set or added
static void SetsVector(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 3 || !VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2))
        return;
    bool angle = call->id == SCNGAME_SET_ANGLE;
    uint8_t bytes[12];
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(bytes), bytes, &known))
        return;
    uint32_t entry = CutsceneCalls_CharacterEntry(memory, call->values[0], true);
    if (entry == 0)
        return;
    uint32_t field = entry + (angle ? CHARACTER_ANGLE : CHARACTER_POSITION);
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    bool add = (call->values[1] & SCNCUTSCENE_PLACE_ADD) != 0;
    for (int v = 0; v < 3; v++) {
        if (!(call->values[1] & selected[v]))
            continue;
        uint32_t value;
        memcpy(&value, bytes + v * 4, 4);
        bool valueKnown = ((known >> (v * 4)) & 0xF) == 0xF;
        if (add) {
            bool currentKnown;
            uint32_t current = CutsceneCalls_ReadWord(memory, field + v * 4, &currentKnown);
            valueKnown &= currentKnown;
            if (angle)
                value += current;
            else {
                float a, b;
                memcpy(&a, &current, 4);
                memcpy(&b, &value, 4);
                a += b;
                memcpy(&value, &a, 4);
            }
        }
        CutsceneCalls_WriteWord(memory, field + v * 4, value, valueKnown);
    }
    CutsceneCalls_WriteWord(memory, entry + (angle ? CHARACTER_ANGLE_CALL : CHARACTER_POSITION_CALL), call->address, true);
}

// Attached to another character: its position and angles are relative to it, not known
void CutsceneCalls_Attaches(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 1 || !VM_Known(call, 0))
        return;
    uint32_t entry = CutsceneCalls_CharacterEntry(memory, call->values[0], true);
    for (int v = 0; entry != 0 && v < 3; v++) {
        CutsceneCalls_WriteWord(memory, entry + CHARACTER_POSITION + v * 4, 0, false);
        CutsceneCalls_WriteWord(memory, entry + CHARACTER_ANGLE + v * 4, 0, false);
    }
    uint8_t attached = 1;
    if (entry != 0)
        VM_WriteMemory(memory, entry + CHARACTER_ATTACHED, 1, &attached, 1);
}

// CharacterDisplay and CharacterActive. Returns the flag set (1 or 0), -1 if none
static int SetsDisplay(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 2 || !VM_Known(call, 0) || !VM_Known(call, 1))
        return -1;
    bool active = call->id == SCNGAME_ACTIVE;
    uint32_t value = call->values[1];
    int on = active ? (value == 1 ? 1 : value == 0 ? 0 : -1) : (value == 1 ? 1 : value == 2 ? 0 : -1);
    uint32_t entry = on >= 0 ? CutsceneCalls_CharacterEntry(memory, call->values[0], true) : 0;
    if (entry == 0)
        return -1;
    uint8_t byte = (uint8_t)on;
    VM_WriteMemory(memory, entry + (active ? CHARACTER_ACTIVE : CHARACTER_DISPLAY), 1, &byte, 1);
    CutsceneCalls_WriteWord(memory, entry + (active ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL), call->address, true);
    return on;
}

// A GetPosition during the cutscene whose vector isn't known, for the calls that take it (ReachCall, ReadLookAt)
static void NoteRead(Context* c, uint32_t address, uint32_t character, uint32_t node) {
    // In the place of the one that it overwrites, so that those of other vectors stay
    for (int i = 0; i < NODE_READS; i++) {
        if (c->nodeReads[i].address == address) {
            c->nodeReads[i] = (NodeRead) { address, character, node, c->callFrame };
            return;
        }
    }
    c->nodeReads[c->nodeReadNext] = (NodeRead) { address, character, node, c->callFrame };
    c->nodeReadNext = (c->nodeReadNext + 1) % NODE_READS;
}

// The last one that wrote an address, NULL if none
static const NodeRead* LastRead(const Context* c, uint32_t address) {
    for (int i = 0; i < NODE_READS; i++) {
        const NodeRead* read = &c->nodeReads[(c->nodeReadNext + NODE_READS - 1 - i) % NODE_READS];
        if (read->character != 0 && read->address == address)
            return read;
    }
    return NULL;
}

// A known vector is written at an address
static void ForgetReads(Context* c, uint32_t address) {
    for (int i = 0; i < NODE_READS; i++) {
        if (c->nodeReads[i].address == address)
            c->nodeReads[i].character = 0;
    }
}

// GetPosition and GetAngle write the vector that the program has set for the character: of Ryo at the start of the
// cutscene before it (timed false), or the one of the functions that place the character; during it, the one of the
// curves for the characters of the AUTH file, unknown for the nodes
static void ReadsVector(Context* c, VM_Memory* memory, const VM_Call* call, bool timed, VM_Answer* answer) {
    bool angle = call->id == SCNGAME_GET_ANGLE;
    uint32_t argument = call->id == SCNGAME_GET_POSITION ? 2 : angle ? 1 : 0;
    if (argument == 0 || !VM_Known(call, argument))
        return;
    answer->address = call->values[argument];
    answer->size = 12;
    answer->knownBytes = 0;
    if (timed && !angle && VM_Known(call, 0) && VM_Known(call, 1) && call->values[1] != 0xFFFFFFFF) {
        NoteRead(c, call->values[argument], call->values[0], call->values[1]);
        memset(answer->bytes, 0, 12);
        answer->knownBytes = 0xFFF;
        return;
    }
    if (!VM_Known(call, 0) || (!angle && (!VM_Known(call, 1) || call->values[1] != 0xFFFFFFFF)))
        return;
    uint32_t character = call->values[0];
    uint32_t entry = CutsceneCalls_CharacterEntry(memory, character, false);
    uint8_t byte;
    uint32_t attached = 0;
    if (entry != 0)
        VM_ReadMemory(memory, entry + CHARACTER_ATTACHED, 1, &byte, &attached);
    // E.g. the mirror that the cutscene 51 of the jomo programs gives a trail to, with its place at the frames before
    if (timed && !attached && IsSceneCharacter(c, character) && CurveVector(c, character, angle, answer->bytes)) {
        answer->knownBytes = 0xFFF;
        if (angle)
            c->angleRead = 0;
        else {
            c->positionRead = (NodeRead) { 0 };
            ForgetReads(c, call->values[argument]);
        }
        return;
    }
    if (timed && IsSceneCharacter(c, character)) {
        // Attached to another one, or not moved by the file. Kept for the Water and the Smoke that the program puts where the character is (MapCall). The position is
        // given as 0, so that what the program adds to it is known
        if (angle)
            c->angleRead = character;
        else {
            c->positionRead = (NodeRead) { call->values[argument], character, call->values[1], c->callFrame };
            NoteRead(c, call->values[argument], character, call->values[1]);
            memset(answer->bytes, 0, 12);
            answer->knownBytes = 0xFFF;
        }
        return;
    }
    bool ryo = !timed && character == SCNCUTSCENE_RYO && c->scene != NULL && c->scene->ryo;
    const Setter* setter = NULL;
    for (int v = 0; v < 3; v++) {
        bool known = false;
        uint32_t value = entry != 0 ? CutsceneCalls_ReadWord(memory, entry + (angle ? CHARACTER_ANGLE : CHARACTER_POSITION) + v * 4,
            &known) : 0;
        if (!known && ryo) {
            known = true;
            if (angle)
                value = (uint32_t)(int32_t)lroundf(c->scene->ryoAngle[v] * 65536.0f / 360.0f);
            else
                memcpy(&value, &c->scene->ryoPosition[v], 4);
        }
        // Not placed on the path, nor attached: where the program places it
        if (!known && !ryo && !attached && character != SCNCUTSCENE_RYO) {
            if (setter == NULL)
                setter = Cutscene_SetterOf(c, character);
            if (setter != NULL && ((setter->known[angle] & ~setter->differ[angle]) >> v & 1)) {
                known = true;
                value = setter->values[angle][v];
            }
        }
        if (!known)
            continue;
        if (angle)
            value &= 0xFFFF;
        memcpy(answer->bytes + v * 4, &value, 4);
        answer->knownBytes |= (uint16_t)(0xF << (v * 4));
    }
    // E.g. a thing in the hand of Ryo. Given as 0, so that what the program adds to it is known (PlaceCall)
    if (timed && !angle && answer->knownBytes != 0xFFF) {
        NoteRead(c, call->values[argument], character, call->values[1]);
        if (attached && answer->knownBytes == 0) {
            memset(answer->bytes, 0, 12);
            answer->knownBytes = 0xFFF;
        }
    }
    else if (!angle)
        ForgetReads(c, call->values[argument]);
}

// What the calls to the game tell of the characters, before and during the cutscene
static void CharacterCall(Context* c, VM_Memory* memory, const VM_Call* call, bool timed, VM_Answer* answer) {
    switch (call->id) {
    case SCNGAME_GET_POSITION:
    case SCNGAME_GET_ANGLE:
        ReadsVector(c, memory, call, timed, answer);
        break;
    case SCNGAME_SET_POSITION:
    case SCNGAME_SET_ANGLE:
        SetsVector(memory, call);
        break;
    case SCNGAME_ATTACH:
        CutsceneCalls_Attaches(memory, call);
        break;
    default:
        break;
    }
}

bool CutsceneCalls_OnCapture(void* context, const VM_Call* call, const uint8_t* path) {
    const Context* c = context;
    if (c->otherCalls != NULL && path[0] == PATH_NOT_LOADED) {
        const SH4_Call* own = BC_CallAt(c->program, call->address);
        if (own != NULL && c->otherCalls[own - c->program->calls])
            return false;
    }
    return call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && call->values[0] == c->slot && path[0] != PATH_OTHER &&
        (!c->waitFirst || path[1] != 0) && (c->loadFirst ? path[0] == PATH_FILE || (c->replaced && path[0] == PATH_REPLACED) :
        path[0] != PATH_REPLACED);
}

// The intro of scene/01/op00 can be skipped: a thread asks Cutscene(-10) every frame (1 when the player presses the
// button), then stops the cutscene (Cutscene(-6)) and sets a variable (var_2E) that the program tests after each
// cutscene to skip the next ones. The cutscenes are played as without skip: the variables that the function of a call
// Cutscene(-10) sets to a constant other than 0 after the call are 0 from the start (the other paths would skip the
// cutscenes played before)
#define SKIPPED     0xFFFFFFF6u     // Cutscene(-10)
#define STOPPED     0xFFFFFFFAu     // Cutscene(-6)
#define WAS_SKIPPED 0xFFFFFFF9u     // Cutscene(-7)

static void NotSkipped(const BC_Program* program, VM_Memory* memory) {
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        int function = BC_FunctionAt(program, call->address);
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_CUTSCENE || call->argumentCount < 1 ||
            call->arguments[0].kind != SH4_VALUE_CONSTANT || call->arguments[0].value != SKIPPED || function < 0)
            continue;
        // push &variable, push constant, store
        BC_Instruction last[2] = { { 0 }, { 0 } };
        uint32_t end = BC_FunctionEnd(program, (uint32_t)function);
        for (uint32_t pc = call->address; pc < end && pc < program->codeEnd;) {
            BC_Instruction ins;
            if (!BC_Decode(program->scn->data, program->codeEnd, pc, &ins)) {
                pc++;
                continue;
            }
            const char* name = ins.kind == BC_OPERATOR ? BC_OperatorName(ins.byte) : NULL;
            if (name != NULL && strncmp(name, "store", 5) == 0 && last[0].kind == BC_PUSH && last[0].area == BC_AREA_VARIABLE &&
                last[0].width == 0 && last[1].kind == BC_PUSH && last[1].area == BC_AREA_CONSTANT && last[1].operand != 0) {
                const uint8_t zeros[4] = { 0 };
                uint32_t size = strcmp(name, "store.b") == 0 ? 1 : strcmp(name, "store.w") == 0 ? 2 : 4;
                VM_WriteMemory(memory, VM_VARIABLES_BASE + (uint32_t)last[0].operand, size, zeros, (1u << size) - 1);
            }
            last[0] = last[1];
            last[1] = ins;
            pc += ins.size;
        }
    }
}

// The variables in which the program reads Ryo's position and angles (GetPosition and GetAngle of AKIR to a variable,
// e.g. var_D4 of scenario/act01_d000.scn, read by the thread of the loop of the game and used by that of the loop of
// the map to know where Ryo is): his position and angles at the start of the cutscene. From the entry point, the others
// are 0: the game clears the area of the variables when it loads the program of the map (in the work area of the scene,
// 0x0C0BAD94 of 1ST_READ.BIN)
void CutsceneCalls_Initialize(void* context, VM_Memory* memory) {
    const Context* c = context;
    static const uint8_t zeros[32] = { 0 };
    uint32_t size = c->fromEntry ? c->program->scn->header.variableSize : 0;
    for (uint32_t offset = 0; offset < size; offset += sizeof(zeros)) {
        uint32_t count = size - offset < sizeof(zeros) ? size - offset : sizeof(zeros);
        VM_WriteMemory(memory, VM_VARIABLES_BASE + offset, count, zeros, count == 32 ? 0xFFFFFFFFu : (1u << count) - 1);
    }
    NotSkipped(c->program, memory);
    if (c->scene != NULL && c->scene->hasArrivalHour)
        SCNDisplay_SetClock(memory, c->scene->arrivalHour);
    if (c->scene == NULL || !c->scene->ryo)
        return;
    for (uint32_t i = 0; i < c->program->callCount; i++) {
        const SH4_Call* call = &c->program->calls[i];
        bool angle = call->id == SCNGAME_GET_ANGLE;
        uint32_t argument = angle ? 1 : 2;
        if (call->kind != SH4_CALL_GAME || (call->id != SCNGAME_GET_POSITION && !angle) ||
            call->argumentCount <= argument || call->arguments[0].kind != SH4_VALUE_CONSTANT ||
            call->arguments[0].value != SCNCUTSCENE_RYO || call->arguments[argument].kind != SH4_VALUE_VARIABLE ||
            (!angle && (call->arguments[1].kind != SH4_VALUE_CONSTANT || call->arguments[1].value != 0xFFFFFFFF)))
            continue;
        uint32_t values[3];
        for (int v = 0; v < 3; v++) {
            if (angle)
                values[v] = (uint32_t)(int32_t)lroundf(c->scene->ryoAngle[v] * 65536.0f / 360.0f) & 0xFFFF;
            else
                memcpy(&values[v], &c->scene->ryoPosition[v], 4);
        }
        VM_WriteMemory(memory, VM_VARIABLES_BASE + call->arguments[argument].value, sizeof(values), (const uint8_t*)values,
            0xFFF);
    }
}

// The state of the map at the start of the program, on a path that hasn't set it yet, for a cutscene found from a
// function of the program (the paths from it don't run the start of the map, which loads the packages of the variants)
void CutsceneCalls_StartMap(const Context* c, VM_Memory* memory) {
    SCNMap_State state;
    if (c->startMap && c->map != NULL && c->scene->mapStart != NULL && !SCNMap_Load(c->map, memory, &state))
        SCNMap_Store(memory, c->scene->mapStart);
}

// The state of the map (scnMap.h): changed by the calls on the path and during the cutscene, whose calls are kept. The
// date of the game, for the variants of the map that the program loads by it
static void MapCall(Context* c, int32_t frame, const VM_Call* call, VM_Memory* memory, VM_Answer* answer) {
    if (SCNDisplay_AnswerTime(c->scene != NULL ? c->scene->time : NULL, memory, call, answer))
        return;
    if (c->map == NULL)
        return;
    SCNMap_Answer(call, answer);
    CutsceneCalls_StartMap(c, memory);
    if (call->id == SCNGAME_LIGHT_POSITION) {
        SCNMap_State state;
        float position[3];
        SCNMap_Load(c->map, memory, &state);
        if (call->count >= 2 && VM_KnownAll(call, 0, 2) && SCNMap_LightPosition(c->map, &state, call->values[0], position)) {
            answer->address = call->values[1];
            answer->size = sizeof(position);
            memcpy(answer->bytes, position, sizeof(position));
            answer->knownBytes = 0xFFF;
        }
        return;
    }
    SCNMap_Call mapCall;
    if (!SCNMap_Run(c->map, c->program, call, memory, frame, &mapCall) || frame == INT32_MIN)
        return;
    // The position and the angle of a character of the cutscene that the program reads and gives to Water, which the
    // emulation doesn't know: the view takes them from the character
    if (mapCall.id == SCNGAME_WATER && (mapCall.known & 1) && mapCall.count >= 3) {
        if (mapCall.values[0] == SCNMAP_WATER_POSITION && (mapCall.known & 4) && c->positionRead.character != 0 &&
            c->positionRead.address == mapCall.values[2])
            mapCall.follows = c->positionRead.character;
        else if (mapCall.values[0] == SCNMAP_WATER_ANGLE && !(mapCall.known & 4))
            mapCall.follows = c->angleRead;
        if (mapCall.values[0] == SCNMAP_WATER_ANGLE)
            c->angleRead = 0;
    }
    // The same for the place of an emitter of Smoke: the position read (0 here) plus what the program adds to it, e.g.
    // the funnels of the ship of scene/03/mend
    if (mapCall.id == SCNGAME_SMOKE && (mapCall.known & 5) == 5 && mapCall.count >= 4 &&
        mapCall.values[0] == SCNMAP_SMOKE_PLACE && c->positionRead.character != 0 &&
        c->positionRead.address == mapCall.values[2])
        mapCall.follows = c->positionRead.character;
    // Used once: a later vector of constants at the same address isn't the character's
    if (mapCall.follows != 0 && mapCall.follows == c->positionRead.character && mapCall.values[0] ==
        (mapCall.id == SCNGAME_WATER ? SCNMAP_WATER_POSITION : SCNMAP_SMOKE_PLACE))
        c->positionRead = (NodeRead) { 0 };
    ADD_CALL(c, mapCalls, mapCallCount, 32, mapCall);
}

// The last folder of a path, without the slash at its end
static void LastFolder(const char* path, char* name, size_t size) {
    size_t end = strlen(path);
    while (end > 0 && (path[end - 1] == '/' || path[end - 1] == '\\'))
        end--;
    size_t start = end;
    while (start > 0 && path[start - 1] != '/' && path[start - 1] != '\\')
        start--;
    snprintf(name, size, "%.*s", (int)(end - start), path + start);
}

bool CutsceneCalls_IsFile(const char* loaded, const char* loadedFolder, const char* file, const char* folder) {
    // A package without file: its AUTH file number slot, so the one of that package in the slot
    if (loadedFolder != NULL && loadedFolder[0] == '\0')
        return folder != NULL && Text_EqualsIgnoreCase(loaded, folder);
    if (!Text_EqualsIgnoreCase(loaded, file) || folder == NULL || loadedFolder == NULL)
        return Text_EqualsIgnoreCase(loaded, file);
    char name[64], expected[64];
    LastFolder(loadedFolder, name, sizeof(name));
    LastFolder(folder, expected, sizeof(expected));
    return Text_EqualsIgnoreCase(name, expected);
}

bool CutsceneCalls_LoadsFile(const BC_Program* program, const VM_Call* call, const char* file, const char* folder) {
    char loaded[64], path[64];
    return VM_Known(call, 2) && VM_DataString(program, call->values[2], loaded, sizeof(loaded)) &&
        CutsceneCalls_IsFile(loaded, VM_Known(call, 3) && VM_DataString(program, call->values[3], path, sizeof(path)) ? path : NULL,
            file, folder);
}

void CutsceneCalls_OnCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory, VM_Answer* answer) {
    Context* c = context;
    if (yielded)
        path[1] = 1;
    CharacterCall(c, memory, call, false, answer);
    MapCall(c, INT32_MIN, call, memory, answer);
    // The frames of a cutscene played before pass for the threads started before it
    answer->frames = CutsceneCarry_Call(c, call, memory);
    // The cutscenes played before end at once: their loops (while Cutscene(-1) returns 1) don't fork at every frame
    if (call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    if (call->id == SCNGAME_CHARACTER_DISPLAY || call->id == SCNGAME_ACTIVE)
        SetsDisplay(memory, call);
    if (c->file != NULL && call->id == SCNGAME_SEQUENCE && VM_Known(call, 0) && VM_Known(call, 1) && call->values[0] == 0 &&
        call->values[1] == c->slot)
        path[0] = CutsceneCalls_LoadsFile(c->program, call, c->file, c->folder) ? PATH_FILE :
            (path[0] == PATH_FILE || path[0] == PATH_REPLACED) && CutsceneCalls_LoadsFile(c->program, call, c->file, NULL) ?
            PATH_REPLACED : PATH_OTHER;
}

static void AddNode(Context* c, const SCNCutscene_Node* node) {
    ADD_CALL(c, nodes, nodeCount, 64, *node);
}

// Sound: false if its command isn't known
bool CutsceneCalls_ReadSound(uint32_t frame, const VM_Call* call, SCNCutscene_Sound* sound) {
    if (!VM_Known(call, 0))
        return false;
    *sound = (SCNCutscene_Sound) { frame, call->address, call->values[0], call->values[1], call->values[2],
        (uint8_t)((VM_Known(call, 1) ? 1 : 0) | (VM_Known(call, 2) ? 2 : 0)) };
    return true;
}

void CutsceneCalls_AddSound(Context* c, const SCNCutscene_Sound* sound) {
    ADD_CALL(c, sounds, soundCount, 16, *sound);
}

void CutsceneCalls_AddBank(Context* c, const SCNCutscene_Bank* bank) {
    ADD_CALL(c, banks, bankCount, 8, *bank);
}

// Copies a string of the data of the program (a known argument). Returns false if it isn't one or doesn't fit
static bool ProgramString(const BC_Program* program, const VM_Call* call, uint32_t argument, char* text, size_t size) {
    return VM_Known(call, argument) && VM_DataString(program, call->values[argument], text, size) && text[0] != '\0';
}

// SoundBank (0, slot, name, 0) and SoundBanks (8 names, 0 keeps the slot): the banks loaded; StreamMusic (name, 0) and
// DiscTrack (1, track, repeat): the streamed music clip. Returns their number
uint32_t CutsceneCalls_ReadBanks(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS]) {
    SCNCutscene_Bank bank = { frame, call->address, (uint32_t)call->id, 0, { 0 } };
    uint32_t count = 0;
    if (call->id == SCNGAME_STREAM) {
        // StreamMusic (name, 0): the clip in the slot of the streamed music
        if (ProgramString(c->program, call, 0, bank.name, sizeof(bank.name))) {
            bank.slot = SCNCUTSCENE_STREAM_SLOT;
            banks[count++] = bank;
        }
        return count;
    }
    if (call->id == SCNGAME_DISC_TRACK) {
        if (VM_Known(call, 0) && call->values[0] != 0) {
            bank.slot = SCNCUTSCENE_STREAM_SLOT;
            snprintf(bank.name, sizeof(bank.name), "%s", SCNCUTSCENE_DISC_CLIP);
            banks[count++] = bank;
        }
        return count;
    }
    if (call->id == SCNGAME_SOUND_BANK) {
        if (VM_Known(call, 0) && call->values[0] == 0 && VM_Known(call, 1) && call->values[1] < SCNCUTSCENE_SOUND_SLOTS &&
            ProgramString(c->program, call, 2, bank.name, sizeof(bank.name))) {
            bank.slot = call->values[1];
            banks[count++] = bank;
        }
        return count;
    }
    for (uint32_t slot = 0; slot < SCNCUTSCENE_SOUND_SLOTS; slot++) {
        if (ProgramString(c->program, call, slot, bank.name, sizeof(bank.name))) {
            bank.slot = slot;
            banks[count++] = bank;
        }
    }
    return count;
}

static void SoundCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Sound sound;
    if (!CutsceneCalls_ReadSound(frame, call, &sound))
        return;
    if ((sound.command & 0xFF) == SCNCUTSCENE_SOUND_SHOT)
        sound.shot = (sound.known & 1) && sound.slot < CUTSCENE_SHOT_CHANNELS && (c->shotsTaken >> sound.slot & 1) ?
            c->shots[sound.slot] : -1;
    CutsceneCalls_AddSound(c, &sound);
}

// Shot: (1, shot) takes the first free channel and answers it, -1 if there is none; (0, channel) frees it
static void ShotCall(Context* c, const VM_Call* call, VM_Answer* answer) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1))
        return;
    if (call->values[0] == 0) {
        if (call->values[1] < CUTSCENE_SHOT_CHANNELS)
            c->shotsTaken &= (uint16_t)~(1u << call->values[1]);
        return;
    }
    int32_t channel = 0;
    while (channel < CUTSCENE_SHOT_CHANNELS && (c->shotsTaken >> channel & 1))
        channel++;
    if (channel == CUTSCENE_SHOT_CHANNELS)
        channel = -1;
    else {
        c->shotsTaken |= (uint16_t)(1u << channel);
        c->shots[channel] = (int32_t)call->values[1];
    }
    *answer = (VM_Answer) { .known = true, .value = channel };
}

static void BankCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS];
    uint32_t count = CutsceneCalls_ReadBanks(c, frame, call, banks);
    for (uint32_t i = 0; i < count; i++)
        CutsceneCalls_AddBank(c, &banks[i]);
}

// AmbientControl (0, command): the game fades the bank of the slot 1 in (0x9A0) and plays the command (0x0C16BAC8)
uint32_t CutsceneCalls_AmbientSounds(uint32_t frame, const VM_Call* call, SCNCutscene_Sound sounds[2]) {
    if (call->id != SCNGAME_AMBIENT_CONTROL || !VM_Known(call, 0) || call->values[0] != 0 || !VM_Known(call, 1))
        return 0;
    sounds[0] = (SCNCutscene_Sound) { frame, call->address, 0x9A0, 1, 25, 3, true };
    sounds[1] = (SCNCutscene_Sound) { frame, call->address, call->values[1], 0, 0, 3, true };
    return 2;
}

bool CutsceneCalls_ReadSource(uint32_t frame, const VM_Call* call, VM_Memory* memory, uint32_t source,
    const SCNCutscene_Source* previous, SCNCutscene_Source* out) {
    if (call->id == SCNGAME_AMBIENT_CONTROL) {
        // (2, source) stops a source, or all of them over 16, and (3, source) sounds it again if it was set (0x0C17C312)
        if (previous == NULL || !VM_Known(call, 0) || !VM_Known(call, 1) || (call->values[0] != 2 && call->values[0] != 3) ||
            (call->values[1] != source && (call->values[0] != 2 || call->values[1] <= SCNCUTSCENE_SOURCES)))
            return false;
        *out = *previous;
        out->frame = frame;
        out->address = call->address;
        out->active = call->values[0] == 3;
        return out->active != previous->active;
    }
    for (uint32_t i = 0; i < 8; i++) {
        if (call->count < 8 || !VM_Known(call, i))
            return false;
    }
    if (call->values[0] != source)
        return false;
    *out = (SCNCutscene_Source) { .frame = frame, .address = call->address, .source = source, .active = true,
        .centered = call->values[1] != 0, .fullDistance = Bytes_FloatFromBits(call->values[3]),
        .range = Bytes_FloatFromBits(call->values[4]), .volume = Bytes_FloatFromBits(call->values[5]),
        .weather = call->values[6] };
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(out->position), (uint8_t*)out->position, &known) || known != 0xFFF)
        return false;
    for (uint32_t h = 0; h < SCNCUTSCENE_SOURCE_HOURS; h++) {
        if (!VM_ReadMemory(memory, call->values[7] + h * 4, 4, (uint8_t*)&out->hours[h], &known) || known != 0xF ||
            !isfinite(out->hours[h]))
            return false;
    }
    return isfinite(out->position[0]) && isfinite(out->position[2]) && isfinite(out->fullDistance) && isfinite(out->range) &&
        isfinite(out->volume);
}

void CutsceneCalls_AddSource(Context* c, const SCNCutscene_Source* source) {
    ADD_CALL(c, sources, sourceCount, 16, *source);
}

static void AmbientCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Sound sounds[2];
    for (uint32_t i = 0; i < CutsceneCalls_AmbientSounds(frame, call, sounds); i++)
        CutsceneCalls_AddSound(c, &sounds[i]);
    for (uint32_t s = 1; s <= SCNCUTSCENE_SOURCES; s++) {
        const SCNCutscene* cutscene = c->cutscene;
        const SCNCutscene_Source* previous = NULL;
        for (uint32_t i = 0; i < cutscene->sourceCount; i++) {
            if (cutscene->sources[i].source == s)
                previous = &cutscene->sources[i];
        }
        SCNCutscene_Source source;
        if (CutsceneCalls_ReadSource(frame, call, memory, s, previous, &source))
            CutsceneCalls_AddSource(c, &source);
    }
}

static void AddPlace(Context* c, const SCNCutscene_Place* place) {
    ADD_CALL(c, places, placeCount, 16, *place);
}

static void AddDisplay(Context* c, const SCNCutscene_Display* display) {
    ADD_CALL(c, displays, displayCount, 16, *display);
}

static void ShakeCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2))
        return;
    SCNCutscene_Shake shake = { frame, call->address, Bytes_FloatFromBits(call->values[0]), Bytes_FloatFromBits(call->values[1]),
        Bytes_FloatFromBits(call->values[2]) };
    ADD_CALL(c, shakes, shakeCount, 8, shake);
}

// The program can call it several times in a frame for the same object, one per element of a table: only the last one is seen
static void ImageNumberCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1))
        return;
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = cutscene->imageNumberCount; i > 0 && cutscene->imageNumbers[i - 1].frame == frame; i--) {
        if (cutscene->imageNumbers[i - 1].character == call->values[0]) {
            cutscene->imageNumbers[i - 1].number = call->values[1];
            return;
        }
    }
    SCNCutscene_ImageNumber number = { frame, call->address, call->values[0], call->values[1] };
    ADD_CALL(c, imageNumbers, imageNumberCount, 64, number);
}

static void ZoomCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (!VM_Known(call, 0) || (call->values[0] != 0 && call->values[0] != 2))
        return;
    SCNCutscene_Zoom zoom = { .frame = frame, .address = call->address, .on = call->values[0] == 2 };
    if (zoom.on) {
        if (!VM_Known(call, 1) || !VM_Known(call, 2) || (int32_t)call->values[2] < 2)
            return;
        // The game halves the integer and takes the sine and the cosine of its low 16 bits
        zoom.tangent = tanf((float)((uint32_t)((int32_t)call->values[1] / 2) & 0xFFFF) * 3.14159265f / 32768.0f);
        zoom.frames = call->values[2] / 2;
    }
    ADD_CALL(c, zooms, zoomCount, 2, zoom);
}

// A call of the poem of the ending (Poem) with its arguments known
static void PoemCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (!VM_Known(call, 0) || call->values[0] > 3 || (call->values[0] == 3 && (!VM_Known(call, 1) || !VM_Known(call, 2))))
        return;
    SCNCutscene_Poem poem = { frame, call->address, call->values[0], 0.0f, 0.0f };
    if (poem.operation == 3) {
        poem.x = Bytes_FloatFromBits(call->values[1]);
        poem.y = Bytes_FloatFromBits(call->values[2]);
    }
    ADD_CALL(c, poems, poemCount, 16, poem);
}

// A call that puts the border of the memories over the screen or takes it away: false if its arguments aren't known
bool CutsceneCalls_ReadBorder(uint32_t frame, const VM_Call* call, SCNCutscene_Border* border) {
    if (!VM_Known(call, 0) || call->values[0] > 1 || !VM_Known(call, 1) || !VM_Known(call, 2))
        return false;
    *border = (SCNCutscene_Border) { .frame = frame, .address = call->address, .shown = call->values[0] == 0,
        .kind = call->values[1], .frames = call->values[2] };
    return true;
}

void CutsceneCalls_AddBorder(Context* c, const SCNCutscene_Border* border) {
    ADD_CALL(c, borders, borderCount, 4, *border);
}

static void BorderCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Border border;
    if (CutsceneCalls_ReadBorder(frame, call, &border))
        CutsceneCalls_AddBorder(c, &border);
}

// A call that switches the tail lamp of a motorbike on or off: false if its arguments aren't known
bool CutsceneCalls_ReadLamp(uint32_t frame, const VM_Call* call, SCNCutscene_Lamp* lamp) {
    if (!VM_Known(call, 0) || call->values[0] != 0 || !VM_Known(call, 1) || !VM_Known(call, 2))
        return false;
    *lamp = (SCNCutscene_Lamp) { .frame = frame, .address = call->address, .character = call->values[1], .on = call->values[2] != 0 };
    return true;
}

void CutsceneCalls_AddLamp(Context* c, const SCNCutscene_Lamp* lamp) {
    ADD_CALL(c, lamps, lampCount, 4, *lamp);
}

static void LampCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Lamp lamp;
    if (CutsceneCalls_ReadLamp(frame, call, &lamp))
        CutsceneCalls_AddLamp(c, &lamp);
}

// A call that changes the trail of a character: false if its arguments aren't known
bool CutsceneCalls_ReadBlur(uint32_t frame, const VM_Call* call, SCNCutscene_Blur* blur) {
    bool sized = call->id == SCNGAME_BLUR_COPIES;
    if (!VM_Known(call, 0) || call->values[0] == 0 || !VM_Known(call, 1) || (sized && !VM_Known(call, 2)))
        return false;
    *blur = (SCNCutscene_Blur) { .frame = frame, .address = call->address, .character = call->values[0], .sized = sized };
    if (sized) {
        blur->copies = (uint8_t)(call->values[1] < SCNCUTSCENE_BLUR_COPIES ? call->values[1] : SCNCUTSCENE_BLUR_COPIES);
        blur->steps = (uint8_t)(call->values[2] < SCNCUTSCENE_BLUR_STEPS ? call->values[2] : SCNCUTSCENE_BLUR_STEPS);
    } else if (call->values[1] <= SCNCUTSCENE_BLUR_PARTS)
        blur->part = (uint8_t)call->values[1];
    return true;
}

void CutsceneCalls_AddBlur(Context* c, const SCNCutscene_Blur* blur) {
    ADD_CALL(c, blurs, blurCount, 8, *blur);
}

static void BlurCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Blur blur;
    if (CutsceneCalls_ReadBlur(frame, call, &blur))
        CutsceneCalls_AddBlur(c, &blur);
}

// A call that changes the shadow of a character: false if its arguments aren't known, or if it changes nothing followed
bool CutsceneCalls_ReadShadow(uint32_t frame, const VM_Call* call, SCNCutscene_Shadow* shadow) {
    if (!VM_Known(call, 0) || call->values[0] == 0 || !VM_Known(call, 1))
        return false;
    *shadow = (SCNCutscene_Shadow) { .frame = frame, .address = call->address, .character = call->values[0],
        .value = call->values[1] };
    if (call->id == SCNGAME_SHADOW) {
        shadow->operation = SCNCUTSCENE_SHADOW_ON_OP;
        return true;
    }
    if (call->id == SCNGAME_SHADOW_KIND) {
        shadow->operation = SCNCUTSCENE_SHADOW_KIND_OP;
        if (call->values[1] <= 10)
            return true;
        // The place of the models shared by the characters (100) isn't followed
        if (call->values[1] != 101 || !VM_Known(call, 2) || (call->values[2] != 0 && !VM_Known(call, 3)))
            return false;
        shadow->operation = SCNCUTSCENE_SHADOW_GROUND_OP;
        shadow->value = call->values[2];
        shadow->ground = call->values[2] != 0 ? Bytes_FloatFromBits(call->values[3]) : 0.0f;
        return isfinite(shadow->ground);
    }
    if (call->values[1] > SCNCUTSCENE_SHADOW_REACH_OP || !VM_Known(call, 2))
        return false;
    shadow->operation = (uint8_t)call->values[1];
    shadow->value = call->values[2];
    return true;
}

void CutsceneCalls_AddShadow(Context* c, const SCNCutscene_Shadow* shadow) {
    ADD_CALL(c, shadows, shadowCount, 16, *shadow);
}

static void ShadowCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Shadow shadow;
    if (CutsceneCalls_ReadShadow(frame, call, &shadow))
        CutsceneCalls_AddShadow(c, &shadow);
}

// A call that turns the head of a character: the point, and the character whose position read at that same frame it is
// from. False if the call doesn't tell the character nor the mode
bool CutsceneCalls_ReadLookAt(const Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_LookAt* look,
    bool* known) {
    if (call->count < 3 || !VM_Known(call, 0) || !VM_Known(call, 1))
        return false;
    *look = (SCNCutscene_LookAt) { .frame = frame, .address = call->address, .character = call->values[0],
        .restart = call->id == SCNGAME_LOOK_AT_START, .mode = (int32_t)call->values[1] };
    uint32_t bytes = 0;
    *known = look->mode < 0 || (VM_Known(call, 2) && VM_ReadMemory(memory, call->values[2], sizeof(look->point),
        (uint8_t*)look->point, &bytes) && bytes == 0xFFF);
    const NodeRead* read = look->mode < 0 || !VM_Known(call, 2) ? NULL : LastRead(c, call->values[2]);
    if (read != NULL && read->frame == c->callFrame) {
        look->source = read->character;
        look->sourceNode = read->node;
        // The position itself, when the read didn't answer it
        if (!*known)
            memset(look->point, 0, sizeof(look->point));
        *known = true;
    }
    return true;
}

void CutsceneCalls_AddLookAt(Context* c, const SCNCutscene_LookAt* look) {
    ADD_CALL(c, looks, lookCount, 16, *look);
}

static void LookAtCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_LookAt look;
    bool known;
    if (CutsceneCalls_ReadLookAt(c, frame, call, memory, &look, &known) && known)
        CutsceneCalls_AddLookAt(c, &look);
}

// A call that changes how far the head of a character turns: false if its arguments aren't known
bool CutsceneCalls_ReadNeck(uint32_t frame, const VM_Call* call, SCNCutscene_Neck* neck) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1))
        return false;
    int32_t value = (int32_t)call->values[1];
    // The handler takes any other value as -1
    *neck = (SCNCutscene_Neck) { .frame = frame, .address = call->address, .character = call->values[0],
        .value = value >= 0 && value <= 3 ? value : SCNCUTSCENE_NECK_FREE };
    return true;
}

void CutsceneCalls_AddNeck(Context* c, const SCNCutscene_Neck* neck) {
    ADD_CALL(c, necks, neckCount, 16, *neck);
}

static void NeckCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Neck neck;
    if (CutsceneCalls_ReadNeck(frame, call, &neck))
        CutsceneCalls_AddNeck(c, &neck);
}

// A call that changes whether the motions of a character are blended: false if it changes other bits, or if its arguments
// aren't known
bool CutsceneCalls_ReadBlend(uint32_t frame, const VM_Call* call, SCNCutscene_MotionBlend* blend) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2) || call->values[1] < 1 || call->values[1] > 2 ||
        (call->values[2] & SCNCUTSCENE_MOTION_BLEND) == 0)
        return false;
    *blend = (SCNCutscene_MotionBlend) { .frame = frame, .address = call->address, .character = call->values[0],
        .on = call->values[1] == 1 };
    return true;
}

void CutsceneCalls_AddBlend(Context* c, const SCNCutscene_MotionBlend* blend) {
    ADD_CALL(c, blends, blendCount, 16, *blend);
}

static void BlendCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_MotionBlend blend;
    if (CutsceneCalls_ReadBlend(frame, call, &blend))
        CutsceneCalls_AddBlend(c, &blend);
}

// A call that sets the twist of the arms: false if its value isn't known
bool CutsceneCalls_ReadTwist(uint32_t frame, const VM_Call* call, SCNCutscene_ArmTwist* twist) {
    if (!VM_Known(call, 0))
        return false;
    *twist = (SCNCutscene_ArmTwist) { .frame = frame, .address = call->address, .share = Bytes_FloatFromBits(call->values[0]) };
    return true;
}

void CutsceneCalls_AddTwist(Context* c, const SCNCutscene_ArmTwist* twist) {
    ADD_CALL(c, twists, twistCount, 4, *twist);
}

static void TwistCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_ArmTwist twist;
    if (CutsceneCalls_ReadTwist(frame, call, &twist))
        CutsceneCalls_AddTwist(c, &twist);
}

// A call that sets the speed of the time of the hair of a character: false if its arguments aren't known
bool CutsceneCalls_ReadHairSpeed(uint32_t frame, const VM_Call* call, SCNCutscene_HairSpeed* speed) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1))
        return false;
    *speed = (SCNCutscene_HairSpeed) { .frame = frame, .address = call->address, .character = call->values[0],
        .speed = Bytes_FloatFromBits(call->values[1]) };
    return true;
}

void CutsceneCalls_AddHairSpeed(Context* c, const SCNCutscene_HairSpeed* speed) {
    ADD_CALL(c, hairSpeeds, hairSpeedCount, 8, *speed);
}

static void HairSpeedCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_HairSpeed speed;
    if (CutsceneCalls_ReadHairSpeed(frame, call, &speed))
        CutsceneCalls_AddHairSpeed(c, &speed);
}

// A call that sets one of the values of the hair: false if its arguments aren't known, or for a value that doesn't exist
bool CutsceneCalls_ReadHairValue(uint32_t frame, const VM_Call* call, SCNCutscene_HairValue* value) {
    uint32_t kind = call->values[0];
    if (!VM_Known(call, 0) || !VM_Known(call, 1) || !(kind < 4 || (kind >= 10 && kind < 40 && kind % 10 < 2)))
        return false;
    *value = (SCNCutscene_HairValue) { .frame = frame, .address = call->address, .kind = kind,
        .value = Bytes_FloatFromBits(call->values[1]) };
    return true;
}

void CutsceneCalls_AddHairValue(Context* c, const SCNCutscene_HairValue* value) {
    ADD_CALL(c, hairValues, hairValueCount, 8, *value);
}

static void HairValueCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_HairValue value;
    if (CutsceneCalls_ReadHairValue(frame, call, &value))
        CutsceneCalls_AddHairValue(c, &value);
}

#define JIS_COLOR   0x217C  // The character that starts a color, one of the next two
#define JIS_BLUE    0x4044
#define JIS_RED     0x4056  // Of the brown border

// A call that puts a text on the screen, in Shift-JIS, or that takes it away: false if the text isn't known
bool CutsceneCalls_ReadText(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Text* out) {
    *out = (SCNCutscene_Text) { .frame = frame, .address = call->address, .shown = call->id == SCNGAME_TEXT };
    if (!out->shown)
        return true;
    int64_t offset = VM_Known(call, 0) ? VM_DataOffset(c->program, call->values[0]) : -1;
    if (offset < 0)
        return false;
    const uint8_t* data = c->program->scn->data;
    const SCN_Header* header = &c->program->scn->header;
    uint32_t end = header->end < header->size ? header->end : header->size, length = 0;
    bool color = false;
    for (uint32_t at = header->dataStart + (uint32_t)offset; at < end && data[at] != 0 && length + 2 < SCNCUTSCENE_TEXT_SIZE;) {
        uint16_t jis = at + 1 < end ? FON_ShiftJISToJIS((uint16_t)(data[at] << 8 | data[at + 1])) : 0;
        if (jis == 0)
            out->text[length++] = (char)data[at];
        else if (color && (jis == JIS_BLUE || jis == JIS_RED))
            out->blue = jis == JIS_BLUE;
        else if (jis != JIS_COLOR) {
            out->text[length++] = (char)(jis >> 8 | 0x80);
            out->text[length++] = (char)(jis | 0x80);
        }
        color = jis == JIS_COLOR;
        at += jis == 0 ? 1 : 2;
    }
    return true;
}

void CutsceneCalls_AddText(Context* c, const SCNCutscene_Text* text) {
    ADD_CALL(c, texts, textCount, 8, *text);
}

static void TextCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Text text;
    if (CutsceneCalls_ReadText(c, frame, call, &text))
        CutsceneCalls_AddText(c, &text);
}

// A call that fades the screen: false if its arguments aren't known, or if it asks whether the last fade is going (-1)
bool CutsceneCalls_ReadScreen(uint32_t frame, const VM_Call* call, SCNCutscene_Screen* screen) {
    if (!VM_Known(call, 0) || call->values[0] == 0xFFFFFFFF)
        return false;
    *screen = (SCNCutscene_Screen) { .frame = frame, .address = call->address, .function = call->id,
        .frames = call->values[0] };
    // FadeKept has its mode before the colors
    uint32_t colors = call->id == SCNGAME_SCREEN_FADE_KEPT ? 2 : 1;
    for (uint32_t i = 0; i < 8; i++) {
        if (!VM_Known(call, colors + i))
            return false;
        (i < 4 ? screen->from : screen->to)[i & 3] = (uint8_t)call->values[colors + i];
    }
    return true;
}

// A call that fades the screen (Fade) with its arguments known, or that asks whether the last fade is going (-1)
static void ScreenCall(Context* c, uint32_t frame, const VM_Call* call, VM_Answer* answer) {
    SCNCutscene* cutscene = c->cutscene;
    if (VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF) {
        if (cutscene->screenCount > 0) {
            const SCNCutscene_Screen* last = &cutscene->screens[cutscene->screenCount - 1];
            *answer = (VM_Answer) { .known = true, .value = frame < last->frame + last->frames ? 1 : 0 };
        }
        return;
    }
    SCNCutscene_Screen screen;
    if (CutsceneCalls_ReadScreen(frame, call, &screen))
        ADD_CALL(c, screens, screenCount, 8, screen);
}

// The same before frames before the cutscene: what is left of the fade at the frame 0, or its last color
static void ScreenCallBefore(Context* c, uint32_t before, const VM_Call* call, VM_Answer* answer) {
    if (VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF) {
        *answer = (VM_Answer) { .known = true, .value = -(int32_t)before < c->screenEnd ? 1 : 0 };
        return;
    }
    SCNCutscene_Screen screen;
    if (!CutsceneCalls_ReadScreen(0, call, &screen))
        return;
    c->screenEnd = (int32_t)screen.frames - (int32_t)before;
    if (screen.frames > 0) {
        float amount = before < screen.frames ? (float)before / (float)screen.frames : 1.0f;
        for (int i = 0; i < 4; i++)
            screen.from[i] = (uint8_t)((float)screen.from[i] + ((float)screen.to[i] - (float)screen.from[i]) * amount + 0.5f);
        screen.frames = c->screenEnd > 0 ? (uint32_t)c->screenEnd : 0;
    }
    ADD_CALL(c, screens, screenCount, 8, screen);
}

// Whether the last fade of the screen ends with it covered (opaque)
static bool ScreenCovered(const SCNCutscene* cutscene) {
    return cutscene->screenCount > 0 && cutscene->screens[cutscene->screenCount - 1].to[0] == 255;
}

// A call that scales a character: false if the character or the vector aren't known
bool CutsceneCalls_ReadScale(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Scale* scale) {
    *scale = (SCNCutscene_Scale) { .frame = frame, .address = call->address, .character = call->values[0] };
    uint32_t known;
    if (call->count < 2 || !VM_Known(call, 0) || !VM_Known(call, 1) ||
        !VM_ReadMemory(memory, call->values[1], 12, (uint8_t*)scale->scale, &known) || known != 0xFFF)
        return false;
    return isfinite(scale->scale[0]) && isfinite(scale->scale[1]) && isfinite(scale->scale[2]);
}

void CutsceneCalls_AddScale(Context* c, const SCNCutscene_Scale* scale) {
    ADD_CALL(c, scales, scaleCount, 8, *scale);
}

static void ScaleCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Scale scale;
    if (CutsceneCalls_ReadScale(frame, call, memory, &scale))
        CutsceneCalls_AddScale(c, &scale);
}

// A call that chooses how the cloth panels of a character move: false if its arguments aren't known
bool CutsceneCalls_ReadClothType(uint32_t frame, const VM_Call* call, SCNCutscene_ClothType* cloth) {
    if (call->count < 2 || !VM_Known(call, 0) || !VM_Known(call, 1))
        return false;
    *cloth = (SCNCutscene_ClothType) { .frame = frame, .address = call->address, .character = call->values[0],
        .type = (uint8_t)call->values[1] };
    return true;
}

void CutsceneCalls_AddClothType(Context* c, const SCNCutscene_ClothType* cloth) {
    ADD_CALL(c, clothTypes, clothTypeCount, 8, *cloth);
}

static void ClothTypeCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_ClothType cloth;
    if (CutsceneCalls_ReadClothType(frame, call, &cloth))
        CutsceneCalls_AddClothType(c, &cloth);
}

// A call that sets or clears flags of the cloth panels of a character: false if its arguments aren't known
bool CutsceneCalls_ReadClothFlags(uint32_t frame, const VM_Call* call, SCNCutscene_ClothFlags* cloth) {
    if (call->count < 3 || !VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2))
        return false;
    *cloth = (SCNCutscene_ClothFlags) { .frame = frame, .address = call->address, .character = call->values[0],
        .bits = (uint8_t)call->values[1], .on = call->values[2] != 0 };
    return true;
}

void CutsceneCalls_AddClothFlags(Context* c, const SCNCutscene_ClothFlags* cloth) {
    ADD_CALL(c, clothFlags, clothFlagCount, 8, *cloth);
}

static void ClothFlagsCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_ClothFlags cloth;
    if (CutsceneCalls_ReadClothFlags(frame, call, &cloth))
        CutsceneCalls_AddClothFlags(c, &cloth);
}

// A call that starts again the hair and the cloth of a character: false if the character isn't known
bool CutsceneCalls_ReadClothReset(uint32_t frame, const VM_Call* call, SCNCutscene_ClothReset* reset) {
    if (call->count < 1 || !VM_Known(call, 0))
        return false;
    *reset = (SCNCutscene_ClothReset) { .frame = frame, .address = call->address, .character = call->values[0] };
    return true;
}

void CutsceneCalls_AddClothReset(Context* c, const SCNCutscene_ClothReset* reset) {
    SCNCutscene* cutscene = c->cutscene;
    if (SCNCutscene_ClothResetAt(cutscene, reset->character, reset->frame))
        return;
    ADD_CALL(c, clothResets, clothResetCount, 8, *reset);
}

static void ClothResetCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_ClothReset reset;
    if (CutsceneCalls_ReadClothReset(frame, call, &reset))
        CutsceneCalls_AddClothReset(c, &reset);
}

// A call that plays a sampled motion on a character, with all its arguments known
static void ObjectMotionCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (call->count < 7)
        return;
    for (uint32_t i = 0; i < 7; i++) {
        if (!VM_Known(call, i))
            return;
    }
    float values[4];
    for (int i = 0; i < 4; i++) {
        values[i] = Bytes_FloatFromBits(call->values[2 + i]);
        if (!isfinite(values[i]))
            return;
    }
    SCNCutscene_ObjectMotion motion = { frame, call->address, call->values[0], call->values[1], values[0], values[1],
        values[2], values[3], (int32_t)call->values[6] };
    ADD_CALL(c, objectMotions, objectMotionCount, 8, motion);
}

// A call that plays a motion of the banks on a character (PlayMotion), or that changes its speed (MotionSpeed), with the
// character and the motion known. The speed is argument 5 of PlayMotion (the game keeps it in the motion module)
static void PlayMotionCall(Context* c, uint32_t frame, const VM_Call* call) {
    bool play = call->id == SCNGAME_PLAY_MOTION;
    uint32_t speedArgument = play ? 5 : 1;
    if (call->count <= speedArgument || !VM_Known(call, 0) || !VM_Known(call, 1) || (play && call->values[1] == 0))
        return;
    float speed = VM_Known(call, speedArgument) ? Bytes_FloatFromBits(call->values[speedArgument]) : 1.0f;
    if (!isfinite(speed))
        speed = 1.0f;
    SCNCutscene_PlayMotion motion = { frame, call->address, call->values[0], play ? call->values[1] : 0, speed };
    ADD_CALL(c, playMotions, playMotionCount, 8, motion);
}

// MotionFrame: the frame of the motion that the cutscene plays on a character. At each frame, the game poses the
// character at the frame of its motion, then moves it to the next one, up to the last one (code at 0x0C10DB04 and
// 0x0C093274 of 1ST_READ.BIN): the program, run before, reads the frame that it is about to draw, or the last one again
// when the next command is about to run. E.g. the bicycles of scene/03/dxms, whose riders play the frames 1 to 35 every
// 35 frames: the program reads 34 twice in each turn, and puts the pedals back at their start the second time, when the
// motion starts again. The program counts a frame less than the cutscene (SCNCUTSCENE_PROGRAM_DELAY), and the commands
// of the frame 0 run at the frame 1. Not known for the motions that the program plays
static void MotionFrameCall(const Context* c, uint32_t frame, const VM_Call* call, VM_Answer* answer) {
    if (c->scene == NULL || call->count < 1 || !VM_Known(call, 0))
        return;
    const SCNCutscene_MotionCommand* command = NULL;
    uint32_t start = 0;
    for (uint32_t i = 0; i < c->scene->motionCount; i++) {
        const SCNCutscene_MotionCommand* motion = &c->scene->motions[i];
        uint32_t at = motion->frame > 0 ? motion->frame : 1;
        if (motion->character == call->values[0] && at < frame + SCNCUTSCENE_PROGRAM_DELAY) {
            command = motion;
            start = at;
        }
    }
    if (command == NULL || command->first == 0 || command->last < command->first)
        return;
    for (uint32_t i = 0; i < c->cutscene->playMotionCount; i++) {
        const SCNCutscene_PlayMotion* played = &c->cutscene->playMotions[i];
        if (played->character == command->character && played->motion != 0 && played->frame >= command->frame)
            return;
    }
    uint32_t current = command->first - 1 + (frame + SCNCUTSCENE_PROGRAM_DELAY - start), last = command->last - 1;
    float value = (float)(current < last ? current : last);
    *answer = (VM_Answer) { .known = true };
    memcpy(&answer->value, &value, sizeof(value));
}

// A call that plays a motion on a part of the body of a character (PartMotion) or that stops it (PartMotionStop), with
// the character, the motion and the bone known. False if it doesn't tell them
bool CutsceneCalls_ReadPartMotion(uint32_t frame, const VM_Call* call, SCNCutscene_PartMotion* part) {
    if (call->count < 1 || !VM_Known(call, 0))
        return false;
    *part = (SCNCutscene_PartMotion) { frame, call->address, call->values[0], 0, 0, 0.0f, false, 0, false };
    if (call->id == SCNGAME_PART_MOTION_STOP)
        return true;
    if (call->count < 4 || !VM_Known(call, 1) || !VM_Known(call, 3) || call->values[1] == 0)
        return false;
    part->motion = call->values[1] & 0xFFFF;
    part->bone = call->values[3] & 0xFFFF;
    float first = VM_Known(call, 2) ? Bytes_FloatFromBits(call->values[2]) : 0.0f;
    part->first = isfinite(first) && first > 0.0f ? first : 0.0f;
    part->mirrored = call->count > 4 && VM_Known(call, 4) && call->values[4] != 0;
    return true;
}

bool CutsceneCalls_SamePartMotion(const SCNCutscene_PartMotion* a, const SCNCutscene_PartMotion* b) {
    return a->motion == b->motion && a->bone == b->bone && a->first == b->first && a->mirrored == b->mirrored;
}

// Unless the same motion already plays there: the game doesn't play it again (0x0C10D700)
void CutsceneCalls_AddPartMotion(Context* c, const SCNCutscene_PartMotion* part) {
    SCNCutscene* cutscene = c->cutscene;
    const SCNCutscene_PartMotion* last = NULL;
    for (uint32_t i = 0; i < cutscene->partMotionCount; i++) {
        if (cutscene->partMotions[i].character == part->character)
            last = &cutscene->partMotions[i];
    }
    if (part->motion != 0 && last != NULL && CutsceneCalls_SamePartMotion(last, part))
        return;
    ADD_CALL(c, partMotions, partMotionCount, 8, *part);
}

static void PartMotionCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_PartMotion part;
    if (CutsceneCalls_ReadPartMotion(frame, call, &part))
        CutsceneCalls_AddPartMotion(c, &part);
}

// A call that changes the model of a character (CharacterImage): its image, a string of the data of the program. False if
// the call doesn't tell them, or only removes the model (0), as the programs do just before setting another one
static bool ReadImage(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Image* image) {
    if (call->count < 2 || !VM_Known(call, 0) || !VM_Known(call, 1))
        return false;
    *image = (SCNCutscene_Image) { .frame = frame, .address = call->address, .character = call->values[0] };
    return ProgramString(c->program, call, 1, image->name, sizeof(image->name));
}

// A call that creates a character with an image (CreateCharacter)
static bool ReadCreated(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Image* image) {
    if (call->count < 3 || !VM_Known(call, 1) || !VM_Known(call, 2) || call->values[2] == 0)
        return false;
    *image = (SCNCutscene_Image) { .frame = frame, .address = call->address, .character = call->values[2], .created = true };
    return ProgramString(c->program, call, 1, image->name, sizeof(image->name));
}

// The names of the list follow each other, up to an empty one
static bool ReadItem(const Context* c, uint32_t frame, const VM_Call* call, uint32_t list, SCNCutscene_Image* image) {
    if (list == 0 || call->count < 3 || !VM_Known(call, 0) || (call->values[0] != 1 && call->values[0] != 5) || !VM_Known(call, 1) ||
        !VM_Known(call, 2))
        return false;
    *image = (SCNCutscene_Image) { .frame = frame, .address = call->address, .character = call->values[1], .item = true };
    for (uint32_t i = 0;; i++) {
        if (!VM_DataString(c->program, list, image->name, sizeof(image->name)) || image->name[0] == '\0')
            return false;
        if (i == call->values[2])
            return true;
        list += (uint32_t)strlen(image->name) + 1;
    }
}

// Of the calls for a character at a frame only the last one is kept
void CutsceneCalls_AddImage(Context* c, const SCNCutscene_Image* image) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = cutscene->imageCount; i > 0 && cutscene->images[i - 1].frame == image->frame; i--) {
        if (cutscene->images[i - 1].character == image->character) {
            cutscene->images[i - 1] = *image;
            return;
        }
    }
    ADD_CALL(c, images, imageCount, 8, *image);
}

// The record of the door nearest to a position, plus 1, 0 if none. The game (0x0C15F91A) searches it only among the doors
// near Ryo, which have a character
static uint32_t NearestDoor(const SCN_Program* scn, const float position[3]) {
    MAPINFO_DoorTable table;
    if (!MAPINFO_FindDoorTable(scn->data, scn->header.size, &table))
        return 0;
    uint32_t found = 0;
    float nearest = FLT_MAX;
    for (uint32_t r = 0; r < table.recordCount; r++) {
        MAPINFO_Door door;
        if (!MAPINFO_FindRecordDoor(scn->data, &table, r, &door))
            continue;
        float x = door.position[0] - position[0], y = door.position[1] - position[1], z = door.position[2] - position[2];
        float distance = x * x + y * y + z * z;
        if (distance < nearest) {
            nearest = distance;
            found = r + 1;
        }
    }
    return found;
}

// The record of the door that a function hides when it is the one near Ryo, plus 1, 0 if none: it searches the door
// (DOOR_SERVICE_NEAR_RYO), compares its record with a constant and hides its character with CharacterDisplay. The emulation
// doesn't know the record nor the character, which are in the variables of the code of the doors
static uint32_t DoorHiddenBy(const BC_Program* program, uint32_t function) {
    int index = BC_FunctionAt(program, function);
    bool searched = false;
    uint32_t record = 0;
    for (uint32_t i = 0; i < program->callCount && index >= 0; i++) {
        const SH4_Call* call = &program->calls[i];
        if (BC_FunctionAt(program, call->address) != index)
            continue;
        if (call->kind == SH4_CALL_SERVICE30 && call->id == DOOR_SERVICE) {
            searched = call->argumentCount >= 1 && call->arguments[0].kind == SH4_VALUE_CONSTANT &&
                call->arguments[0].value == DOOR_SERVICE_NEAR_RYO;
            record = 0;
            // The constant compared: the last one before the next call
            uint32_t end = i + 1 < program->callCount ? program->calls[i + 1].address : program->codeEnd;
            BC_Instruction ins, previous = { .kind = BC_INVALID };
            for (uint32_t pc = call->address; searched && pc < end &&
                BC_Decode(program->scn->data, program->codeEnd, pc, &ins) && ins.size > 0; pc += ins.size) {
                if (ins.kind == BC_OPERATOR && ins.byte == OPERATOR_EQUAL && previous.kind == BC_PUSH &&
                    previous.area == BC_AREA_CONSTANT && previous.operand >= 0)
                    record = (uint32_t)previous.operand + 1;
                previous = ins;
            }
        } else if (searched && record > 0 && call->kind == SH4_CALL_GAME && call->id == SCNGAME_CHARACTER_DISPLAY &&
            call->argumentCount >= 2 && call->arguments[0].kind != SH4_VALUE_CONSTANT &&
            call->arguments[1].kind == SH4_VALUE_CONSTANT && call->arguments[1].value == 2)
            return record;
    }
    return 0;
}

void CutsceneCalls_FindHiddenDoor(Context* c, const VM_Snapshot* snapshot) {
    if (c->scene == NULL || !c->scene->ryo)
        return;
    for (uint32_t i = 0; i < VM_SnapshotThreadCount(snapshot); i++) {
        uint32_t record = DoorHiddenBy(c->program, VM_SnapshotThread(snapshot, i));
        if (record > 0 && NearestDoor(c->program->scn, c->scene->ryoPosition) == record)
            c->cutscene->hiddenDoor = record;
    }
}

// NearestDoor of a position of the memory
static uint32_t NearestDoorAt(const SCN_Program* scn, VM_Memory* memory, uint32_t address) {
    float position[3];
    uint32_t known;
    if (!VM_ReadMemory(memory, address, sizeof(position), (uint8_t*)position, &known) || (known & 0xFFF) != 0xFFF)
        return 0;
    return NearestDoor(scn, position);
}

void CutsceneCalls_OnService(void* context, const VM_Call* call, VM_Memory* memory) {
    const Context* c = context;
    if (call->id != DOOR_SERVICE)
        return;
    if (call->count >= 2 && VM_Known(call, 0) && call->values[0] == DOOR_SERVICE_NEAREST)
        CutsceneCarry_SetNearDoor(memory, VM_Known(call, 1) ? NearestDoorAt(c->program->scn, memory, call->values[1]) : 0);
    else
        CutsceneCarry_SetDoor(memory, call->count >= 3 && (call->known & 7) == 7 && call->values[0] == DOOR_SERVICE_PLACEMENT &&
            call->values[2] == MAPINFO_DOOR_DOOR ? call->values[1] + 1 : 0);
}

// CharacterImage with the model of a door (the image isn't known), and the scale of the door: its character is 0 if it is 1.
// False if the program hasn't asked for a door before. The program reads the model and the scale from the door table
// through the variables that the code of the doors sets at the start of the map, with the placement that the service has
// given it
static bool ReadDoorImage(const Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory,
    SCNCutscene_Image* image, SCNCutscene_Scale* scale) {
    if (call->count < 2 || !VM_Known(call, 0) || VM_Known(call, 1))
        return false;
    uint32_t asked = CutsceneCarry_TakeDoor(memory);
    const SCN_Program* scn = c->program->scn;
    MAPINFO_DoorTable table;
    MAPINFO_Door door;
    if (asked == 0 || !MAPINFO_FindDoorTable(scn->data, scn->header.size, &table) ||
        !MAPINFO_FindRecordDoor(scn->data, &table, asked - 1, &door))
        return false;
    *image = (SCNCutscene_Image) { .frame = frame, .address = call->address, .character = call->values[0], .door = true,
        .record = asked - 1 };
    snprintf(image->name, sizeof(image->name), "%s", door.model);
    *scale = (SCNCutscene_Scale) { .frame = frame, .address = call->address };
    memcpy(scale->scale, door.scale, sizeof(scale->scale));
    if (door.scale[0] != 1.0f || door.scale[1] != 1.0f || door.scale[2] != 1.0f)
        scale->character = call->values[0];
    return true;
}

bool CutsceneCalls_ReadModel(const Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory,
    SCNCutscene_Image* image, SCNCutscene_Scale* scale) {
    *scale = (SCNCutscene_Scale) { 0 };
    if (call->id == SCNGAME_ITEM_MODEL)
        return ReadItem(c, frame, call, CutsceneCarry_ItemList(call, memory), image);
    if (call->id == SCNGAME_CREATE_CHARACTER)
        return ReadCreated(c, frame, call, image);
    return ReadImage(c, frame, call, image) || ReadDoorImage(c, frame, call, memory, image, scale);
}

static void ModelCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Image image;
    SCNCutscene_Scale scale;
    if (!CutsceneCalls_ReadModel(c, frame, call, memory, &image, &scale))
        return;
    CutsceneCalls_AddImage(c, &image);
    if (scale.character != 0)
        CutsceneCalls_AddScale(c, &scale);
}

// A call that sets an opacity or shows a MAP model, unless the last call for the same target leaves the same value
static void AddFade(Context* c, const SCNCutscene_Fade* fade) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = cutscene->fadeCount; i-- > 0;) {
        const SCNCutscene_Fade* last = &cutscene->fades[i];
        if (last->target == fade->target && last->kind == fade->kind) {
            if (last->value == fade->value)
                return;
            break;
        }
    }
    ADD_CALL(c, fades, fadeCount, 16, *fade);
}

// CharacterOpacity, MapModelOpacity (at most 1, as the game keeps it) and MapModelDisplay with known arguments
static void FadeCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (call->count < 2 || !VM_Known(call, 0) || !VM_Known(call, 1))
        return;
    SCNCutscene_Fade fade = { frame, call->address, SCNCUTSCENE_FADE_CHARACTER, call->values[0], 0.0f };
    if (call->id == SCNGAME_MAP_DISPLAY) {
        if (call->values[1] > 1)
            return;
        fade.kind = SCNCUTSCENE_SHOW_MAP_MODEL;
        fade.value = (float)call->values[1];
    } else {
        memcpy(&fade.value, &call->values[1], sizeof(fade.value));
        if (!isfinite(fade.value))
            return;
        fade.value = fminf(fmaxf(fade.value, 0.0f), 1.0f);
        if (call->id == SCNGAME_MAP_OPACITY)
            fade.kind = SCNCUTSCENE_FADE_MAP_MODEL;
    }
    AddFade(c, &fade);
}

// The values of the vector of a call that the program sets to constants just before it, after a GetPosition of the same
// vector: bit i, the value i. E.g. X and Z of the point where the eyes of Ryo look at the end of the cutscene 0 of
// scene/02/gmct, whose Y is that of his hand
static uint8_t StoredValues(const BC_Program* program, uint32_t address) {
    int function = BC_FunctionAt(program, address);
    if (function < 0)
        return 0;
    BC_Instruction last[4] = { { 0 }, { 0 }, { 0 }, { 0 } }; // From the oldest
    struct { uint8_t area; int32_t at; } stored[8], vector = { 0 };
    uint32_t count = 0;
    for (uint32_t pc = (uint32_t)function; pc < address;) {
        BC_Instruction ins;
        if (!BC_Decode(program->scn->data, program->codeEnd, pc, &ins)) {
            pc++;
            continue;
        }
        if (program->starts[pc] == 2 || (ins.kind != BC_PUSH && ins.kind != BC_OPERATOR))
            count = 0;      // Another path, a jump or a call
        const char* name = ins.kind == BC_OPERATOR ? BC_OperatorName(ins.byte) : NULL;
        if (name != NULL && strcmp(name, "store.l") == 0 && last[3].kind == BC_PUSH && last[3].area == BC_AREA_CONSTANT) {
            // push &vector, push constant, store.l, or push &vector, push 4 or 8, +, push constant, store.l
            bool moved = last[2].kind == BC_OPERATOR && strcmp(BC_OperatorName(last[2].byte), "+") == 0 && last[1].kind == BC_PUSH &&
                last[1].area == BC_AREA_CONSTANT;
            const BC_Instruction* to = moved ? &last[0] : &last[2];
            if (to->kind == BC_PUSH && to->area != BC_AREA_CONSTANT && to->width == 0 && count < sizeof(stored) / sizeof(stored[0])) {
                stored[count].area = to->area;
                stored[count++].at = to->operand + (moved ? last[1].operand : 0);
            }
        }
        if (ins.kind == BC_PUSH && ins.area != BC_AREA_CONSTANT && ins.width == 0) {
            vector.area = ins.area;
            vector.at = ins.operand;
        }
        memmove(last, last + 1, 3 * sizeof(last[0]));
        last[3] = ins;
        pc += ins.size;
    }
    uint8_t values = 0;
    for (uint32_t i = 0; i < count; i++) {
        for (int v = 0; v < 3; v++)
            values |= stored[i].area == vector.area && stored[i].at == vector.at + v * 4 ? (uint8_t)(1 << v) : 0;
    }
    return values;
}

// A call that changes the face of a character with a known character; the point of EyesLook is read from the memory
static void FaceCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 2 || !VM_Known(call, 0))
        return;
    SCNCutscene_Face face = { .frame = frame, .address = call->address, .function = call->id, .character = call->values[0] };
    for (uint32_t a = 1; a < call->count && a <= 3; a++) {
        face.values[a - 1] = call->values[a];
        face.known |= VM_Known(call, a) ? (uint8_t)(1 << (a - 1)) : 0;
    }
    if (call->id == SCNGAME_EYES && (face.known & 3) == 3 && face.values[0] == SCNCUTSCENE_EYES_POINT) {
        uint8_t bytes[12];
        uint32_t known;
        if (VM_ReadMemory(memory, face.values[1], sizeof(bytes), bytes, &known) && known == 0xFFF) {
            memcpy(face.point, bytes, sizeof(face.point));
            face.known |= isfinite(face.point[0]) && isfinite(face.point[1]) && isfinite(face.point[2]) ? 8 : 0;
        }
        const NodeRead* read = LastRead(c, face.values[1]);
        uint8_t fixed = read != NULL ? StoredValues(c->program, call->address) : 0;
        if (read != NULL && fixed != 7) {
            face.source = read->character;
            face.sourceNode = read->node;
            face.sourceFrame = read->frame;
            face.fixed = fixed;
            // The position itself, when the read didn't answer it
            for (int v = 0; v < 3 && !(face.known & 8); v++)
                face.point[v] = fixed & (1 << v) ? face.point[v] : 0.0f;
            face.known |= 8;
        }
    }
    ADD_CALL(c, faces, faceCount, 16, face);
}

// A call that changes a hand of a character, with all its arguments known
// HandMotion, PlayHandMotion, HandPose and HandTurn with all their arguments known (and the angles of the pose, or
// those that HandTurn uses)
bool CutsceneCalls_ReadHand(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Hand* out) {
    uint32_t count = call->id == SCNGAME_HAND_MOTION ? 9 : 4;
    if (call->id == SCNGAME_HAND_CONTROL && call->count > 4 && VM_Known(call, 2) && call->values[2] == 0)
        count = 5;
    bool body = call->id == SCNGAME_BODY_HAND || call->id == SCNGAME_BODY_HAND_POSE;
    if (body && call->count >= 3 && VM_Known(call, 1) && call->values[1] > 2)
        return false;   // -1 to -3: other operations
    if (call->count < count)
        return false;
    for (uint32_t a = 0; a < count; a++) {
        if (!VM_Known(call, a))
            return false;
    }
    SCNCutscene_Hand hand = { frame, call->address, call->id, call->values[0], 1, 0, 0, 0, 0, 0, SCNCUTSCENE_HAND_LOOP, 1.0f };
    if (call->id == SCNGAME_HAND_POSE) {
        hand.side = call->values[1];
        hand.frames = (int32_t)call->values[3];
        for (uint32_t j = 0; j < SCNCUTSCENE_POSE_JOINTS; j++) {
            uint32_t known;
            if (!VM_ReadMemory(memory, call->values[2] + j * 12, 12, (uint8_t*)hand.pose[j], &known) || known != 0xFFF)
                return false;
        }
    }
    else if (body) {
        // The hands of argument 1 (0 the hand 0xFFBF, 1 0xFFBE, 2 both) as for the detailed hands (side 1 for
        // 0xFFBF, 2 for both until the call is split)
        if (call->id == SCNGAME_BODY_HAND_POSE) {
            for (uint32_t v = 0; v < SCNCUTSCENE_SHAPE_VALUES; v++) {
                uint32_t known;
                if (!VM_ReadMemory(memory, call->values[2] + v * 4, 4, (uint8_t*)&hand.pose[v / 3][v % 3], &known) || known != 0xF)
                    return false;
            }
        }
        else if (call->values[2] >= SCNCUTSCENE_BODY_SHAPES)
            return false;
        hand.side = call->values[1] == 0 ? 1 : call->values[1] == 1 ? 0 : 2;
        hand.motion = call->id == SCNGAME_BODY_HAND ? call->values[2] : 0;
        hand.frames = (int32_t)call->values[3];
    }
    else if (call->id == SCNGAME_HAND_TURN) {
        // The game reads the angle of an axis only when a flag sets it or adds it (code at 0x0C165AF2 of 1ST_READ.BIN)
        hand.side = call->values[1];
        hand.flags = call->values[2] & 0x3F;
        uint32_t known;
        if (!VM_ReadMemory(memory, call->values[3], 12, (uint8_t*)hand.pose[0], &known))
            return false;
        for (int a = 0; a < 3; a++) {
            if ((hand.flags >> (a * 2)) & 3) {
                if (((known >> (a * 4)) & 0xF) != 0xF)
                    return false;
            }
            else
                hand.pose[0][a] = 0;
        }
    }
    else if (call->id == SCNGAME_HAND_CONTROL) {
        hand.side = call->values[1];
        hand.flags = 0;
        if (count == 5) {
            hand.on = (call->values[3] & 0xFFFF) != 0;
            hand.flags = call->values[4] & 0xFF;
        }
        else {
            memcpy(&hand.speed, &call->values[3], sizeof(float));
            if (call->values[2] != 1 || !isfinite(hand.speed) || hand.speed <= 0.0f)
                return false;   // The game does nothing
        }
    }
    else if (call->id == SCNGAME_HAND) {
        hand.on = (int32_t)call->values[1];
        hand.side = call->values[2];
        hand.motion = call->values[3];
    }
    else {
        hand.side = call->values[1];
        hand.motion = call->values[2];
        hand.first = (int32_t)call->values[3];
        hand.last = (int32_t)call->values[4];
        hand.current = (int32_t)call->values[5];
        hand.flags = call->values[6];
        memcpy(&hand.speed, &call->values[7], sizeof(float));
        hand.frames = (int16_t)call->values[8];
        if (!isfinite(hand.speed))
            return false;
    }
    *out = hand;
    return true;
}

void CutsceneCalls_AddHand(Context* c, const SCNCutscene_Hand* hand) {
    ADD_CALL(c, hands, handCount, 16, *hand);
}

// A BodyHand or a BodyHandPose of both hands as two calls, one per hand. Returns the number of calls
uint32_t CutsceneCalls_SplitHands(const SCNCutscene_Hand* call, SCNCutscene_Hand calls[2]) {
    calls[0] = calls[1] = *call;
    if ((call->function != SCNGAME_BODY_HAND && call->function != SCNGAME_BODY_HAND_POSE) || call->side != 2)
        return 1;
    calls[0].side = 0;
    calls[1].side = 1;
    return 2;
}

bool CutsceneCalls_SameHandControl(const SCNCutscene_Hand* a, const SCNCutscene_Hand* b) {
    return a->function == b->function && a->character == b->character && a->side == b->side && a->flags == b->flags &&
        (a->flags != 0 ? a->on == b->on : a->speed == b->speed);
}

// A HandControl that the program repeats every frame (e.g. a pause), after which nothing has changed the hand
static bool IsRepeatedControl(const SCNCutscene* cutscene, const SCNCutscene_Hand* hand) {
    for (uint32_t i = cutscene->handCount; hand->function == SCNGAME_HAND_CONTROL && i-- > 0;) {
        const SCNCutscene_Hand* last = &cutscene->hands[i];
        if (last->character == hand->character && last->side == hand->side && last->function != SCNGAME_HAND_TURN)
            return CutsceneCalls_SameHandControl(last, hand);
    }
    return false;
}

static void HandCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Hand hand, calls[2];
    if (!CutsceneCalls_ReadHand(frame, call, memory, &hand))
        return;
    for (uint32_t i = 0; i < CutsceneCalls_SplitHands(&hand, calls); i++) {
        if (!IsRepeatedControl(c->cutscene, &calls[i]))
            CutsceneCalls_AddHand(c, &calls[i]);
    }
}

// A call that changes the lights, unless the last one of the same function (and light and operation) leaves the same
// values
static void AddLight(Context* c, const SCNCutscene_Light* light) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = cutscene->lightCount; i-- > 0;) {
        const SCNCutscene_Light* last = &cutscene->lights[i];
        // LightGroup and LightsReset undo each other
        bool group = light->function == SCNGAME_LIGHT_GROUP || light->function == SCNGAME_LIGHTS_RESET;
        if (group && last->function != light->function &&
            (last->function == SCNGAME_LIGHT_GROUP || last->function == SCNGAME_LIGHTS_RESET))
            break;
        if (last->function == light->function && (group || last->light == light->light) &&
            (light->function != SCNGAME_LIGHT || last->operation == light->operation)) {
            if (last->light == light->light && last->operation == light->operation && last->known == light->known &&
                memcmp(last->values, light->values, sizeof(light->values)) == 0)
                return;
            break;
        }
    }
    ADD_CALL(c, lights, lightCount, 16, *light);
}

int SCNCutscene_LightValues(const SCNCutscene_Light* light) {
    switch (light->function) {
    case SCNGAME_AMBIENT:
    case SCNGAME_CHARACTER_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT_COLOR:
        return 4;
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT:
        return 3;
    case SCNGAME_LIGHT:
        return light->operation == SCNMAP_LIGHT_COLOR_OP ? 4 : light->operation == SCNMAP_LIGHT_POSITION_OP ||
            light->operation == SCNMAP_LIGHT_DIRECTION_OP ? 3 : light->operation == SCNMAP_LIGHT_TYPE_OP ||
            light->operation == SCNMAP_LIGHT_INTENSITY_OP || light->operation == SCNMAP_LIGHT_RANGE_OP ||
            light->operation == SCNMAP_LIGHT_FULL_OP ? 1 : 0;
    default:
        return 0;
    }
}

// LightGroup, LightsReset, the baking of the lamps and LightControl with known arguments, AmbientColor with the values it
// points to, and those of the light of the characters
static void LightCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Light light = { frame, call->address, (uint32_t)call->id, 0, 0, { 0.0f }, 0 };
    if ((call->id == SCNGAME_LIGHT_GROUP || call->id == SCNGAME_LIGHTS_RESET) && call->count >= 1 && VM_Known(call, 0))
        light.light = call->values[0];
    else if (call->id == SCNGAME_LIGHT && call->count >= 3 && VM_Known(call, 0) && VM_Known(call, 1)) {
        light.light = call->values[0];
        light.operation = call->values[1];
        int values = SCNCutscene_LightValues(&light);
        for (int v = 0; v < values && light.operation != SCNMAP_LIGHT_TYPE_OP && VM_Known(call, 2); v++) {
            bool known = true;
            bool pointed = light.operation != SCNMAP_LIGHT_INTENSITY_OP && light.operation != SCNMAP_LIGHT_RANGE_OP;
            uint32_t value = pointed ? CutsceneCalls_ReadWord(memory, call->values[2] + 4 * (uint32_t)v, &known) : call->values[2];
            if (known) {
                memcpy(&light.values[v], &value, sizeof(float));
                light.known |= (uint8_t)(1 << v);
            }
        }
        if (light.operation == SCNMAP_LIGHT_TYPE_OP && VM_Known(call, 2)) {
            light.values[0] = (float)call->values[2];
            light.known = 1;
        }
    } else if (call->id == SCNGAME_LIGHT_RESET && call->count >= 1 && VM_Known(call, 0))
        light.light = call->values[0];
    else if ((call->id == SCNGAME_LIGHT_ENABLE || call->id == SCNGAME_LIGHT_SETUP) && call->count >= 2 && VM_KnownAll(call, 0, 2)) {
        light.light = call->values[0];
        light.operation = call->values[1];
        // -1 asks for its state
        if (call->id == SCNGAME_LIGHT_ENABLE && light.operation > 1)
            return;
    } else if ((call->id == SCNGAME_DIRECTIONAL_LIGHT || call->id == SCNGAME_POINT_LIGHT || call->id == SCNGAME_SPOT_LIGHT) &&
        call->count >= 2 && VM_KnownAll(call, 0, 2)) {
        light.light = call->values[0];
        for (int v = 0; v < 3; v++) {
            bool known;
            uint32_t value = CutsceneCalls_ReadWord(memory, call->values[1] + 4 * (uint32_t)v, &known);
            if (known) {
                memcpy(&light.values[v], &value, sizeof(float));
                light.known |= (uint8_t)(1 << v);
            }
        }
    } else if (call->id == SCNGAME_BAKE_LIGHTS && call->count >= 2 && VM_KnownAll(call, 0, 2)) {
        light.light = call->values[0];
        light.operation = call->values[1];
    } else if (call->id == SCNGAME_CHARACTER_LIGHTS && call->count >= 1 && VM_Known(call, 0))
        light.operation = call->values[0];
    else if ((call->id == SCNGAME_OWN_LIGHT || call->id == SCNGAME_OWN_LIGHT_MODE) && call->count >= 2 && VM_KnownAll(call, 0, 2)) {
        light.light = call->values[0];
        light.operation = call->values[1];
    } else if (((call->id == SCNGAME_AMBIENT || call->id == SCNGAME_CHARACTER_LIGHT_COLOR) && call->count >= 1 && VM_Known(call, 0)) ||
        (call->id == SCNGAME_OWN_LIGHT_COLOR && call->count >= 2 && VM_KnownAll(call, 0, 2))) {
        bool own = call->id == SCNGAME_OWN_LIGHT_COLOR;
        light.light = own ? call->values[0] : 0;
        for (int v = 0; v < 4; v++) {
            bool known;
            uint32_t value = CutsceneCalls_ReadWord(memory, call->values[own ? 1 : 0] + 4 * (uint32_t)v, &known);
            if (known) {
                memcpy(&light.values[v], &value, sizeof(float));
                light.known |= (uint8_t)(1 << v);
            }
        }
    } else
        return;
    AddLight(c, &light);
}

// What the program has set of its characters before the cutscene, kept in the memory of the game of the snapshot: the
// places and the flags at the frame 0
void CutsceneCalls_AddSnapshotCharacters(Context* c, const VM_Snapshot* snapshot) {
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (uint32_t i = 0; i < CHARACTER_COUNT; i++) {
        uint8_t entry[CHARACTER_SIZE];
        uint32_t known[2];
        if (!VM_ReadSnapshotGame(snapshot, VM_GAME_BASE + i * CHARACTER_SIZE, 32, entry, &known[0]) ||
            !VM_ReadSnapshotGame(snapshot, VM_GAME_BASE + i * CHARACTER_SIZE + 32, CHARACTER_SIZE - 32, entry + 32, &known[1]))
            continue;
        uint64_t bits = known[0] | (uint64_t)known[1] << 32;
        if ((bits & 0xF) != 0xF)
            continue;
        uint32_t character, address;
        memcpy(&character, entry + CHARACTER_ID, 4);
        for (int a = 0; a < 2; a++) {
            uint32_t field = a ? CHARACTER_ANGLE : CHARACTER_POSITION;
            uint32_t call = a ? CHARACTER_ANGLE_CALL : CHARACTER_POSITION_CALL;
            SCNCutscene_Place place = { 0, 0, character, a == 1, 0, { 0 }, 0 };
            for (int v = 0; v < 3; v++) {
                if (((bits >> (field + v * 4)) & 0xF) != 0xF)
                    continue;
                memcpy(&place.values[v], entry + field + v * 4, 4);
                place.known |= (uint8_t)(1 << v);
                place.flags |= selected[v];
            }
            if (((bits >> call) & 0xF) == 0xF) {
                memcpy(&address, entry + call, 4);
                place.address = address;
            }
            if (place.known != 0)
                AddPlace(c, &place);
        }
        for (int a = 0; a < 2; a++) {
            uint32_t field = a ? CHARACTER_ACTIVE : CHARACTER_DISPLAY;
            uint32_t call = a ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL;
            if (!((bits >> field) & 1))
                continue;
            SCNCutscene_Display display = { 0, 0, character, a == 1, entry[field] != 0 };
            if (((bits >> call) & 0xF) == 0xF) {
                memcpy(&address, entry + call, 4);
                display.address = address;
            }
            AddDisplay(c, &display);
        }
    }
}

void CutsceneCalls_AddAttach(Context* c, const SCNCutscene_Attach* attach) {
    ADD_CALL(c, attaches, attachCount, 16, *attach);
}

static void AddPackage(Context* c, const SCNCutscene_Package* package) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = 0; i < cutscene->packageCount; i++) {
        if (cutscene->packages[i].character == package->character)
            return;     // The first call
    }
    ADD_CALL(c, packages, packageCount, 4, *package);
}

// A Reach of a position of the map: the vector, and the node of the last GetPosition that wrote it during the cutscene
// (from (0, 0, 0), so the vector is then the move from the node)
static void ReachCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 4 || !VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2) || !VM_Known(call, 3) ||
        !(call->values[3] & SCNCUTSCENE_REACH_WORLD))
        return;
    SCNCutscene_Reach reach = { frame, call->address, call->values[0], call->values[1], { 0 }, 0, 0 };
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(reach.position), (uint8_t*)reach.position, &known) ||
        known != 0xFFF)
        return;
    const NodeRead* read = LastRead(c, call->values[2]);
    if (read != NULL) {
        reach.source = read->character;
        reach.sourceNode = read->node;
    }
    ADD_CALL(c, reaches, reachCount, 16, reach);
}

// Attach and Detach: the vectors of Attach, relative to the node. False if the call doesn't tell the characters
bool CutsceneCalls_ReadAttach(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Attach* attach) {
    if (!VM_Known(call, 0))
        return false;
    *attach = (SCNCutscene_Attach) { frame, call->address, call->values[0], 0, 0, { 0 }, { 0 }, 0, false };
    if (call->id == SCNGAME_ATTACH) {
        if (call->count < 5 || !VM_Known(call, 1) || !VM_Known(call, 2) || call->values[1] == 0)
            return false;
        attach->parent = call->values[1];
        attach->node = (uint16_t)call->values[2];
        for (int a = 0; a < 2; a++) {
            uint8_t bytes[12];
            uint32_t known = 0;
            if (!VM_Known(call, 3 + a) || !VM_ReadMemory(memory, call->values[3 + a], sizeof(bytes), bytes, &known))
                continue;
            for (int v = 0; v < 3; v++) {
                if (((known >> (v * 4)) & 0xF) != 0xF)
                    continue;
                memcpy(a == 0 ? (void*)&attach->position[v] : (void*)&attach->angles[v], bytes + v * 4, 4);
                attach->known |= (uint8_t)(1 << (a * 3 + v));
            }
        }
    }
    return true;
}

bool CutsceneCalls_ReadGrip(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Grip* grip) {
    if (!VM_Known(call, 0))
        return false;
    *grip = (SCNCutscene_Grip) { .frame = frame, .address = call->address, .character = call->values[0] };
    if (call->id == SCNGAME_DETACH)
        return true;
    uint32_t position, angles;
    grip->held = true;
    return call->count >= 4 && VM_Known(call, 1) && call->values[1] == 0 && VM_Known(call, 2) && VM_Known(call, 3) &&
        VM_ReadMemory(memory, call->values[2], sizeof(grip->position), (uint8_t*)grip->position, &position) && position == 0xFFF &&
        VM_ReadMemory(memory, call->values[3], sizeof(grip->angles), (uint8_t*)grip->angles, &angles) && angles == 0xFFF;
}

void CutsceneCalls_AddGrip(Context* c, const SCNCutscene_Grip* grip) {
    ADD_CALL(c, grips, gripCount, 4, *grip);
}

static void GripCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Grip grip;
    if (CutsceneCalls_ReadGrip(frame, call, memory, &grip) && (grip.held || c->cutscene->gripCount > 0))
        CutsceneCalls_AddGrip(c, &grip);
}

static void AttachCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Attach attach;
    if (CutsceneCalls_ReadAttach(frame, call, memory, &attach))
        CutsceneCalls_AddAttach(c, &attach);
}

static void PhoneCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1))
        return;
    SCNCutscene_Phone phone = { frame, call->address, call->values[1], call->values[0] };
    switch (phone.operation) {
    case SCNCUTSCENE_PHONE_TAKE:
        if (!VM_Known(call, 2) || !VM_Known(call, 3))
            return;
        phone.holder = call->values[2];
        phone.side = call->values[3];
        break;
    case SCNCUTSCENE_PHONE_HANG:
        break;
    case SCNCUTSCENE_PHONE_POSITION:
    case SCNCUTSCENE_PHONE_ANGLES: {
        uint32_t known = 0;
        if (!VM_Known(call, 2) || !VM_ReadMemory(memory, call->values[2], sizeof(phone.values), (uint8_t*)phone.values, &known))
            return;
        for (int v = 0; v < 3; v++) {
            if (((known >> (v * 4)) & 0xF) == 0xF)
                phone.known |= (uint8_t)(1 << v);
        }
        break;
    }
    default:
        return;
    }
    ADD_CALL(c, phones, phoneCount, 8, phone);
}

// The variable pushed as an argument of a call just before it (0: the last push), -1 if it isn't one
static int64_t PushedVariable(const BC_Program* program, uint32_t address, uint32_t argument) {
    uint32_t pc = address;
    BC_Instruction ins = { 0 };
    for (uint32_t i = 0; i <= argument; i++) {
        // The flow can't come between the pushes
        if (pc == 0 || (program->starts[pc] & START_TARGET))
            return -1;
        uint32_t previous = pc - 1;
        while (previous > 0 && !(program->starts[previous] & START_INSTRUCTION))
            previous--;
        if (!BC_Decode(program->scn->data, program->codeEnd, previous, &ins) || previous + ins.size != pc ||
            ins.kind != BC_PUSH)
            return -1;
        pc = previous;
    }
    return ins.area == BC_AREA_VARIABLE && ins.width == 4 && ins.operand >= 0 ? ins.operand : -1;
}

// The calls to the functions that load the package of a character (e.g. func(var_118, var_11C) of
// scenario/act01_d000.scn, whose function loads the package of /scene/01/stream/ of its argument 1 until the character of
// its argument 0 exists)
void CutsceneCalls_FindLoaders(Context* c) {
    const BC_Program* program = c->program;
    for (uint32_t i = 0; i < program->callCount && c->ok; i++) {
        const SH4_Call* load = &program->calls[i];
        if (load->kind != SH4_CALL_GAME || load->id != SCNGAME_PACKAGE || load->argumentCount < 4 ||
            load->arguments[0].kind != SH4_VALUE_CONSTANT || load->arguments[0].value != 0 ||
            load->arguments[1].kind != SH4_VALUE_CONSTANT || load->arguments[1].value != 0 ||
            load->arguments[2].kind != SH4_VALUE_DATA || load->arguments[3].kind != SH4_VALUE_PARAMETER)
            continue;
        // The character, in the same function
        int character = -1;
        for (uint32_t j = 0; j < program->callCount; j++) {
            const SH4_Call* exists = &program->calls[j];
            if (exists->function == load->function && exists->kind == SH4_CALL_GAME && exists->id == SCNGAME_EXISTS &&
                exists->argumentCount >= 2 && exists->arguments[0].kind == SH4_VALUE_CONSTANT && exists->arguments[0].value == 1 &&
                exists->arguments[1].kind == SH4_VALUE_PARAMETER && exists->arguments[1].value != load->arguments[3].value)
                character = (int)exists->arguments[1].value;
        }
        if (character < 0)
            continue;
        uint32_t start = program->functions[load->function];
        for (uint32_t j = 0; j < program->callCount; j++) {
            const SH4_Call* call = &program->calls[j];
            if (call->kind != SH4_CALL_LOCAL || call->target != start)
                continue;
            int64_t characterVariable = PushedVariable(program, call->address, (uint32_t)character);
            int64_t nameVariable = PushedVariable(program, call->address, load->arguments[3].value);
            if (characterVariable < 0 || nameVariable < 0)
                continue;
            if (!GROWARRAY_PUSH(c->loaders, c->loaderCount, 8, ((LoaderCall) { call->address,
                (uint32_t)characterVariable, (uint32_t)nameVariable, load->arguments[2].value }))) {
                c->ok = false;
                return;
            }
        }
    }
}

// The packages of the calls to the functions that load the package of a character, with the values of the variables
static void ReadPackages(Context* c, VM_Memory* memory) {
    for (uint32_t i = 0; i < c->loaderCount; i++) {
        const LoaderCall* loader = &c->loaders[i];
        bool characterKnown, nameKnown;
        uint32_t character = CutsceneCalls_ReadWord(memory, VM_VARIABLES_BASE + loader->character, &characterKnown);
        uint32_t name = CutsceneCalls_ReadWord(memory, VM_VARIABLES_BASE + loader->name, &nameKnown);
        int64_t offset = nameKnown ? VM_DataOffset(c->program, name) : -1;
        const char* text = offset >= 0 ? BC_DataString(c->program, (uint32_t)offset) : NULL;
        const char* folder = BC_DataString(c->program, loader->folder);
        if (!characterKnown || character == 0 || text == NULL || folder == NULL || text[0] == '\0' ||
            strlen(text) >= SCNCUTSCENE_NAME_SIZE || strlen(folder) >= SCNCUTSCENE_FOLDER_SIZE)
            continue;
        SCNCutscene_Package package = { character, loader->address, { 0 }, { 0 } };
        memcpy(package.folder, folder, strlen(folder) + 1);
        memcpy(package.name, text, strlen(text) + 1);
        AddPackage(c, &package);
    }
}

// A call to SetPosition or SetAngle: the values of the vector selected by the flags
static void PlaceCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 3 || !VM_Known(call, 0) || !VM_Known(call, 1) || !VM_Known(call, 2))
        return;
    SCNCutscene_Place place = { frame, call->address, call->values[0], call->id == SCNGAME_SET_ANGLE, call->values[1],
        { 0 }, 0 };
    uint8_t bytes[12];
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(bytes), bytes, &known))
        return;
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (int v = 0; v < 3; v++) {
        memcpy(&place.values[v], bytes + v * 4, 4);
        if ((place.flags & selected[v]) && ((known >> (v * 4)) & 0xF) == 0xF)
            place.known |= (uint8_t)(1 << v);
    }
    // From where the character is, which isn't known (it was in a hand): moved. E.g. the can CAN1 that falls from the hand of
    // YKHI in DJHN_04 of scene/01/d000
    const NodeRead* read = place.angle ? NULL : LastRead(c, call->values[2]);
    if (read != NULL && read->character == place.character && read->node == 0xFFFFFFFF && read->frame == frame &&
        place.known == 7 && StoredValues(c->program, call->address) == 0) {
        uint32_t entry = CutsceneCalls_CharacterEntry(memory, place.character, false);
        uint8_t byte;
        uint32_t attached = 0;
        if (entry != 0)
            VM_ReadMemory(memory, entry + CHARACTER_ATTACHED, 1, &byte, &attached);
        if (attached) {
            place.flags |= SCNCUTSCENE_PLACE_ADD;
            for (int v = 0; v < 3; v++)
                CutsceneCalls_WriteWord(memory, entry + CHARACTER_POSITION + v * 4, 0, false);
        }
    }
    if (place.known != 0)
        AddPlace(c, &place);
}

// The value of a field of a node set by the calls so far: bit i of the result, values[i] is known (set by a call)
static uint8_t CurrentValue(const SCNCutscene* cutscene, uint32_t character, uint16_t node, uint8_t field, uint32_t* values) {
    uint8_t known = 0;
    for (uint32_t i = 0; i < cutscene->nodeCount; i++) {
        const SCNCutscene_Node* n = &cutscene->nodes[i];
        if (n->character != character || n->node != node || n->field != field)
            continue;
        for (int v = 0; v < 3; v++) {
            if (!(n->known & (1 << v)))
                continue;
            if (!n->add) {
                values[v] = n->values[v];
                known |= (uint8_t)(1 << v);
            } else if (field == SCNCUTSCENE_ROTATION)
                values[v] += n->values[v];
            else {
                float a, b;
                memcpy(&a, &values[v], 4);
                memcpy(&b, &n->values[v], 4);
                a += b;
                memcpy(&values[v], &a, 4);
            }
        }
    }
    return known;
}

// The character of the door that the program has searched by a position (e.g. the sliding door that Ryo has left open in
// the cutscene 36 of scene/02/jomo), 0 if none: the one that has its model, else the first free one, with the model, the
// place and the scale that the code of the doors gives it. The game takes it from the list of the characters of that code,
// which depends on the doors where Ryo has been
static uint32_t NearDoorCharacter(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    uint32_t record = CutsceneCarry_NearDoor(memory);
    const SCN_Program* scn = c->program->scn;
    const SCNCutscene* cutscene = c->cutscene;
    MAPINFO_DoorTable table;
    MAPINFO_Door door;
    if (record == 0 || !MAPINFO_FindDoorTable(scn->data, scn->header.size, &table) ||
        !MAPINFO_FindRecordDoor(scn->data, &table, record - 1, &door))
        return 0;
    uint32_t used = 0, character = 0;
    for (uint32_t i = 0; i < cutscene->imageCount; i++) {
        const SCNCutscene_Image* image = &cutscene->images[i];
        if (!image->door)
            continue;
        if (image->record == record - 1)
            character = image->character;
        used |= 1u << ((image->character >> 24) - '0');
    }
    if (character == 0) {
        uint32_t index = 0;
        while (index < DOOR_CHARACTERS && (used & (1u << index)))
            index++;
        if (index == DOOR_CHARACTERS)
            return 0;
        memcpy(&character, "dor0", 4);
        character += index << 24;
        SCNCutscene_Image image = { .frame = frame, .address = call->address, .character = character, .door = true,
            .record = record - 1 };
        snprintf(image.name, sizeof(image.name), "%s", door.model);
        CutsceneCalls_AddImage(c, &image);
        SCNCutscene_Scale scale = { .frame = frame, .address = call->address, .character = character };
        memcpy(scale.scale, door.scale, sizeof(scale.scale));
        if (door.scale[0] != 1.0f || door.scale[1] != 1.0f || door.scale[2] != 1.0f)
            CutsceneCalls_AddScale(c, &scale);
    }
    // Its place, which the program reads from the table too: the emulation doesn't know the values of those calls
    for (uint32_t i = 0; i < cutscene->placeCount; i++) {
        if (cutscene->places[i].character == character && !cutscene->places[i].angle && cutscene->places[i].known == 7)
            return character;
    }
    SCNCutscene_Place place = { .frame = frame, .address = call->address, .character = character,
        .flags = SCNCUTSCENE_PLACE_X | SCNCUTSCENE_PLACE_Y | SCNCUTSCENE_PLACE_Z, .known = 7 };
    memcpy(place.values, door.position, sizeof(place.values));
    AddPlace(c, &place);
    place.angle = true;
    place.values[0] = place.values[2] = 0;
    place.values[1] = (uint32_t)(int32_t)lroundf(door.angle * 65536.0f / 360.0f);
    AddPlace(c, &place);
    return character;
}

// A call to NodeTransform: the values set or added, or those read (when the calls have set them)
static void NodeCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 5 || !VM_Known(call, 1) || !VM_Known(call, 4))
        return;
    uint32_t character = VM_Known(call, 0) ? call->values[0] : NearDoorCharacter(c, frame, call, memory);
    if (character == 0)
        return;
    uint32_t mode = call->values[4];
    for (int argument = 2; argument <= 3; argument++) {
        if (!VM_Known(call, argument) || call->values[argument] == 0)
            continue;
        uint8_t field = argument == 3 ? SCNCUTSCENE_ROTATION : mode == SCNCUTSCENE_NODE_SCALE ? SCNCUTSCENE_SCALE :
            SCNCUTSCENE_POSITION;
        if (argument == 3 && mode == SCNCUTSCENE_NODE_SCALE)
            continue;
        if (mode == SCNCUTSCENE_NODE_READ) {
            uint32_t values[3] = { 0 };
            uint8_t known = CurrentValue(c->cutscene, character, (uint16_t)call->values[1], field, values);
            uint32_t bytes = 0;
            for (int v = 0; v < 3; v++)
                bytes |= (known >> v & 1) ? 0xFu << (v * 4) : 0;
            VM_WriteMemory(memory, call->values[argument], sizeof(values), (const uint8_t*)values, bytes);
            continue;
        }
        if (mode > SCNCUTSCENE_NODE_SCALE)
            continue;
        SCNCutscene_Node node = { frame, call->address, character, (uint16_t)call->values[1], field,
            mode == SCNCUTSCENE_NODE_ADD, { 0 }, 0 };
        uint8_t bytes[12];
        uint32_t known;
        if (!VM_ReadMemory(memory, call->values[argument], sizeof(bytes), bytes, &known))
            continue;
        for (int v = 0; v < 3; v++) {
            memcpy(&node.values[v], bytes + v * 4, 4);
            if (((known >> (v * 4)) & 0xF) == 0xF)
                node.known |= (uint8_t)(1 << v);
        }
        if (node.known != 0)
            AddNode(c, &node);
    }
}

// ArrayAccess: reads or writes an element of an array of the memory of the program (0x0C17412C), e.g. the nodes that it
// moves one by one
static void ArrayCall(const VM_Call* call, VM_Memory* memory, VM_Answer* answer) {
    // The size of the element of each operation: those that read it, then those that write argument 3
    static const uint8_t reads[] = { [1] = 1, [2] = 2, [4] = 4, [5] = 4 };
    static const uint8_t writes[] = { [0x0B] = 1, [0x0C] = 2, [0x0E] = 4, [0x0F] = 4, [0x12] = 4 };
    if (call->count < 3 || !VM_KnownAll(call, 0, 3))
        return;
    uint32_t operation = call->values[1];
    uint32_t size = operation < sizeof(reads) ? reads[operation] : 0;
    uint8_t bytes[4] = { 0 };
    if (size > 0) {
        uint32_t known = 0;
        if (VM_ReadMemory(memory, call->values[0] + call->values[2] * size, size, bytes, &known) && known == (1u << size) - 1)
            *answer = (VM_Answer) { .known = true, .value = Bytes_ReadU32(bytes) };
        return;
    }
    size = operation < sizeof(writes) ? writes[operation] : 0;
    if (size == 0 || call->count < 4)
        return;
    memcpy(bytes, &call->values[3], sizeof(bytes));
    VM_WriteMemory(memory, call->values[0] + call->values[2] * size, size, bytes, VM_Known(call, 3) ? (1u << size) - 1 : 0);
}

// The place of an object at a frame, that the program then gives to a node of a character (e.g. the keys KEY_ of the
// motorbike in seqdata1.bin of BIKE in scene/03/jd00). The position is that of the file: the program multiplies it
static void PathCall(Context* c, const VM_Call* call, VM_Memory* memory) {
    char name[8];
    if (c->scene == NULL || c->scene->paths == NULL || call->count < 5 || !VM_KnownAll(call, 0, 5) ||
        !VM_DataString(c->program, call->values[4], name, sizeof(name)))
        return;
    const DYNA_Paths* paths = DYNA_Find(c->scene->paths, name);
    float position[3];
    int32_t angles[3];
    if (paths == NULL || !DYNA_At(paths, call->values[0], (int32_t)call->values[1], position, angles))
        return;
    VM_WriteMemory(memory, call->values[2], sizeof(position), (const uint8_t*)position, 0xFFF);
    VM_WriteMemory(memory, call->values[3], sizeof(angles), (const uint8_t*)angles, 0xFFF);
}

static void DisplayCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    int on = SetsDisplay(memory, call);
    if (on >= 0)
        AddDisplay(c, &(SCNCutscene_Display) { frame, call->address, call->values[0], call->id == SCNGAME_ACTIVE, on == 1 });
}

// A random float from 0 to the maximum, from the generator of the game (its state in the game isn't known)
static void RandomCall(Context* c, const VM_Call* call, VM_Answer* answer) {
    if (!VM_Known(call, 0) || !VM_Known(call, 1) || call->values[0] != SCNCUTSCENE_RANDOM)
        return;
    float value = SCNGame_RandomFloat(&c->random) * Bytes_FloatFromBits(call->values[1]);
    *answer = (VM_Answer) { .known = true };
    memcpy(&answer->value, &value, sizeof(value));
}

// The program plays another cutscene after this one, or over it before its end: the first one is the next one, unless the
// program leaves the map before
static bool PlaysNext(Context* c, const VM_Call* call) {
    if (call->id != SCNGAME_CUTSCENE || !VM_Known(call, 0) || call->values[0] >= 0x80000000)
        return false;
    uint32_t slot = call->values[0];
    const SD_Reference* file = slot < CARRY_SLOTS ? c->slotFiles[slot] : NULL;
    // The same slot can have several files (e.g. 4 in the slot 0 of scene/03/mend)
    if (slot == c->slot && !(c->reloaded && file != NULL))
        return false;
    // One played before it: the program goes round a loop (e.g. the menu to try the cutscenes of scene/02/ms08)
    if (slot < CARRY_SLOTS && (c->played[slot / 32] & (1u << (slot % 32))))
        c->left = true;
    if (c->cutscene->next < 0 && !c->left) {
        c->cutscene->next = (int32_t)slot;
        c->cutscene->nextFile = file != NULL ? file : CutsceneCarry_PackageFile(c, slot);
    }
    return true;
}

static struct {
    SCNCutscene_Observer    function;
    void*                   context;
} g_observer;

void SCNCutscene_SetObserver(SCNCutscene_Observer observer, void* context) {
    g_observer.function = observer;
    g_observer.context = context;
}

// A thread of the path still running has left the characters, the map and the screen as they are at the frame 0 (e.g. that
// of the slot 0 of scene/02/jhd0 with seqdataD.bin, which places KAK1 and hides POK2 while the screen is covered). What
// has already happened, as its sounds, its motions and its effects, isn't of the cutscene
void CutsceneCalls_OnCallBefore(void* context, uint32_t before, const VM_Call* call, VM_Memory* memory, VM_Answer* answer) {
    switch (call->id) {
    case SCNGAME_SCREEN_FADE:
    case SCNGAME_SCREEN_FADE_KEPT:
        ScreenCallBefore(context, before, call, answer);
        break;
    case SCNGAME_NODE:
    case SCNGAME_SET_POSITION:
    case SCNGAME_GET_POSITION:
    case SCNGAME_SET_ANGLE:
    case SCNGAME_GET_ANGLE:
    case SCNGAME_ATTACH:
    case SCNGAME_DETACH:
    case SCNGAME_CHARACTER_OPACITY:
    case SCNGAME_CHARACTER_DISPLAY:
    case SCNGAME_ACTIVE:
    case SCNGAME_CHARACTER_SCALE:
    case SCNGAME_CHARACTER_IMAGE:
    case SCNGAME_CREATE_CHARACTER:
    case SCNGAME_ITEM_MODEL:
    case SCNGAME_CLOTH_TYPE:
    case SCNGAME_CLOTH_FLAGS:
    case SCNGAME_MAP_DISPLAY:
    case SCNGAME_MAP_OPACITY:
    case SCNGAME_LIGHT_GROUP:
    case SCNGAME_LIGHTS_RESET:
    case SCNGAME_BAKE_LIGHTS:
    case SCNGAME_LIGHT:
    case SCNGAME_LIGHT_RESET:
    case SCNGAME_LIGHT_ENABLE:
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT:
    case SCNGAME_LIGHT_SETUP:
    case SCNGAME_AMBIENT:
    case SCNGAME_CHARACTER_LIGHTS:
    case SCNGAME_CHARACTER_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT:
    case SCNGAME_OWN_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT_MODE:
    case SCNGAME_FACE:
    case SCNGAME_EYELIDS:
    case SCNGAME_EYES:
    case SCNGAME_EXPRESSION:
    case SCNGAME_HAND:
    case SCNGAME_HAND_MOTION:
    case SCNGAME_HAND_POSE:
    case SCNGAME_HAND_CONTROL:
    case SCNGAME_HAND_TURN:
    case SCNGAME_BODY_HAND:
    case SCNGAME_BODY_HAND_POSE:
    case SCNGAME_PATH:
    case SCNGAME_ARRAY_ACCESS:
    case SCNGAME_FLOAT_MATH:
    case SCNGAME_GET_DATE:
        CutsceneCalls_OnTimedCall(context, 0, 0, call, memory, answer);
        break;
    default:
        break;
    }
}

void CutsceneCalls_OnTimedCall(void* context, uint32_t frame, uint32_t thread, const VM_Call* call, VM_Memory* memory,
    VM_Answer* answer) {
    (void)thread;
    Context* c = context;
    c->callFrame = frame;
    if (g_observer.function != NULL && frame < c->frames)
        g_observer.function(g_observer.context, c->cutscene, frame, call);
    if (!c->packagesRead) {
        c->packagesRead = true;
        ReadPackages(c, memory);
    }
    // The packages are loaded (Package (0, 2) answers 0): the programs wait while it isn't 0, between the cutscenes (e.g.
    // op00 between its cutscenes 0 and 1) and during them (e.g. the thread of the cutscene 1 of op00 waits for a package
    // before it loads OOSAKI, the tree in front of the camera of the cutscene 2). The loads end at once
    bool loaded = call->id == SCNGAME_PACKAGE && VM_Known(call, 0) && VM_Known(call, 1) && call->values[0] == 0 &&
        call->values[1] == 2;
    if (call->id == SCNGAME_SEQUENCE)
        CutsceneCarry_LoadSlot(c, frame, call);
    // The map is loaded again or is another one: what the emulation plays after it isn't played (e.g. the program of
    // scene/03/mend goes on with the start of the map after its ending)
    if (call->id == SCNGAME_MAP_CHANGE && frame > 0)
        c->left = true;
    // The player hasn't skipped the cutscene: the programs play the next ones only then (e.g. those of SEQDATA6.BIN,
    // SEQDATA1.BIN and SEQDATA3.BIN in scene/02/ms08)
    if (call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && call->values[0] == WAS_SKIPPED) {
        *answer = (VM_Answer) { .known = true, .value = 0 };
        return;
    }
    // After its end, or after the program stops it, only the first cutscene played next (the calls aren't the cutscene's)
    if (frame >= c->frames) {
        CharacterCall(c, memory, call, true, answer);
        SCNMap_Answer(call, answer);
        if (loaded)
            *answer = (VM_Answer) { .known = true, .value = 0 };
        else if (call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF)
            *answer = (VM_Answer) { .known = true, .value = 0 };
        else if (PlaysNext(c, call))
            return;
        // The fades of the screen until the next cutscene is played (e.g. the fade to black after the cutscene 24 of
        // scene/01/op00), and only until the screen is covered: the fades after it show the map again, out of the
        // cutscene (e.g. the cutscene 25 of scene/01/d000 fades to black before its end and the program shows the map
        // after it)
        else if ((call->id == SCNGAME_SCREEN_FADE || call->id == SCNGAME_SCREEN_FADE_KEPT) && c->cutscene->next < 0 &&
            (!VM_Known(call, 0) || call->values[0] == 0xFFFFFFFF || !ScreenCovered(c->cutscene)))
            ScreenCall(c, frame, call, answer);
        return;
    }
    CharacterCall(c, memory, call, true, answer);
    MapCall(c, (int32_t)frame, call, memory, answer);
    if (loaded)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    switch (call->id) {
    case SCNGAME_CUTSCENE:
        if (VM_Known(call, 0) && call->values[0] == 0xFFFFFFFF)
            *answer = (VM_Answer) { .known = true, .value = 1 };
        // Stopped before the end of its file: what the program does next isn't the cutscene's. E.g. that of the slot 13
        // of scene/03/mend (1045 frames) fades to black in 60 frames from the frame 950 and is stopped, then the program
        // puts the sky of the day and shows the screen again. At the frame 0, it stops the one played before
        else if (VM_Known(call, 0) && call->values[0] == STOPPED && frame > 0)
            c->frames = frame;
        // Or another one played over it (e.g. that of YARN, in the last frame of seqdata0.bin of CHAIAUTH of
        // scene/03/mend)
        else if (frame > 0 && PlaysNext(c, call))
            c->frames = frame;
        break;
    case SCNGAME_NODE:
        NodeCall(c, frame, call, memory);
        break;
    case SCNGAME_SET_POSITION:
    case SCNGAME_SET_ANGLE:
        PlaceCall(c, frame, call, memory);
        break;
    case SCNGAME_REACH:
        ReachCall(c, frame, call, memory);
        break;
    case SCNGAME_ATTACH:
    case SCNGAME_DETACH:
        AttachCall(c, frame, call, memory);
        if (call->id == SCNGAME_DETACH)
            GripCall(c, frame, call, memory);
        break;
    case SCNGAME_GRIP:
        GripCall(c, frame, call, memory);
        break;
    case SCNGAME_PHONE:
        PhoneCall(c, frame, call, memory);
        break;
    case SCNGAME_SOUND:
        SoundCall(c, frame, call);
        break;
    case SCNGAME_SHOT:
        ShotCall(c, call, answer);
        break;
    case SCNGAME_SOUND_BANK:
    case SCNGAME_SOUND_BANKS:
    case SCNGAME_STREAM:
    case SCNGAME_DISC_TRACK:
        BankCall(c, frame, call);
        break;
    case SCNGAME_AMBIENT_CONTROL:
    case SCNGAME_AMBIENT_SOURCE:
        AmbientCall(c, frame, call, memory);
        break;
    case SCNGAME_CHARACTER_OPACITY:
    case SCNGAME_MAP_DISPLAY:
    case SCNGAME_MAP_OPACITY:
        FadeCall(c, frame, call);
        break;
    case SCNGAME_LIGHT_GROUP:
    case SCNGAME_LIGHTS_RESET:
    case SCNGAME_BAKE_LIGHTS:
    case SCNGAME_LIGHT:
    case SCNGAME_LIGHT_RESET:
    case SCNGAME_LIGHT_ENABLE:
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT:
    case SCNGAME_LIGHT_SETUP:
    case SCNGAME_AMBIENT:
    case SCNGAME_CHARACTER_LIGHTS:
    case SCNGAME_CHARACTER_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT:
    case SCNGAME_OWN_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT_MODE:
        LightCall(c, frame, call, memory);
        break;
    case SCNGAME_FACE:
    case SCNGAME_EYELIDS:
    case SCNGAME_EYES:
    case SCNGAME_EXPRESSION:
        FaceCall(c, frame, call, memory);
        break;
    case SCNGAME_HAND:
    case SCNGAME_HAND_MOTION:
    case SCNGAME_HAND_POSE:
    case SCNGAME_HAND_CONTROL:
    case SCNGAME_HAND_TURN:
    case SCNGAME_BODY_HAND:
    case SCNGAME_BODY_HAND_POSE:
        HandCall(c, frame, call, memory);
        break;
    case SCNGAME_IMAGE_NUMBER:
        ImageNumberCall(c, frame, call);
        break;
    case SCNGAME_CAMERA_ZOOM:
        ZoomCall(c, frame, call);
        break;
    case SCNGAME_SHAKE:
        ShakeCall(c, frame, call);
        break;
    case SCNGAME_CHARACTER_SCALE:
        ScaleCall(c, frame, call, memory);
        break;
    case SCNGAME_CLOTH_TYPE:
        ClothTypeCall(c, frame, call);
        break;
    case SCNGAME_CLOTH_FLAGS:
        ClothFlagsCall(c, frame, call);
        break;
    case SCNGAME_CLOTH_RESET:
        ClothResetCall(c, frame, call);
        break;
    case SCNGAME_OBJECT_MOTION:
        ObjectMotionCall(c, frame, call);
        break;
    case SCNGAME_PLAY_MOTION:
    case SCNGAME_MOTION_SPEED:
        PlayMotionCall(c, frame, call);
        break;
    case SCNGAME_MOTION_FRAME:
        MotionFrameCall(c, frame, call, answer);
        break;
    case SCNGAME_PART_MOTION:
    case SCNGAME_PART_MOTION_STOP:
        PartMotionCall(c, frame, call);
        break;
    case SCNGAME_CHARACTER_IMAGE:
    case SCNGAME_CREATE_CHARACTER:
    case SCNGAME_ITEM_MODEL:
        ModelCall(c, frame, call, memory);
        break;
    case SCNGAME_SCREEN_FADE:
    case SCNGAME_SCREEN_FADE_KEPT:
        ScreenCall(c, frame, call, answer);
        break;
    case SCNGAME_BORDER:
        BorderCall(c, frame, call);
        break;
    case SCNGAME_TAIL_LAMP:
        LampCall(c, frame, call);
        break;
    case SCNGAME_BLUR:
    case SCNGAME_BLUR_COPIES:
        BlurCall(c, frame, call);
        break;
    case SCNGAME_SHADOW:
    case SCNGAME_SHADOW_LIGHTS:
    case SCNGAME_SHADOW_KIND:
        ShadowCall(c, frame, call);
        break;
    case SCNGAME_LOOK_AT:
    case SCNGAME_LOOK_AT_START:
        LookAtCall(c, frame, call, memory);
        break;
    case SCNGAME_MOTION_FLAGS:
        BlendCall(c, frame, call);
        break;
    case SCNGAME_OSAGE_SPEED:
        HairSpeedCall(c, frame, call);
        break;
    case SCNGAME_OSAGE_VALUE:
        HairValueCall(c, frame, call);
        break;
    case SCNGAME_ARM_TWIST:
        TwistCall(c, frame, call);
        break;
    case SCNGAME_NECK:
        NeckCall(c, frame, call);
        break;
    case SCNGAME_TEXT:
    case SCNGAME_TEXT_HIDE:
        TextCall(c, frame, call);
        break;
    case SCNGAME_POEM:
        PoemCall(c, frame, call);
        break;
    case SCNGAME_PATH:
        PathCall(c, call, memory);
        break;
    case SCNGAME_ARRAY_ACCESS:
        ArrayCall(call, memory, answer);
        break;
    case SCNGAME_FLOAT_MATH:
        RandomCall(c, call, answer);
        break;
    case SCNGAME_CHARACTER_DISPLAY:
    case SCNGAME_ACTIVE:
        DisplayCall(c, frame, call, memory);
        break;
    default:
        break;
    }
}
