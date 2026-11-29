#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scenario/scnCutscene.h"
#include "scenario/scnGoal.h"

#define SCNCUTSCENE_MAX_STARTS  16      // Functions from which the emulation looks for the call that plays the slot
#define SCNCUTSCENE_MAX_CALLERS 8       // Functions tried at each level up
#define SCNCUTSCENE_MAX_WAITS   64      // Of a path of the capture
#define SCNCUTSCENE_MAX_SETTERS 8       // Functions run to know where a character is
#define SCNCUTSCENE_SETTER_STEPS 100000 // Of each one
#define START_INSTRUCTION       1       // BC_Program.starts
#define START_TARGET            2

// What the program has set of a character on a path, in the memory of the game (VM_GAME_BASE): the entries whose ID is
// known are used. The values are known where the calls have set known values
#define CHARACTER_SIZE          48
#define CHARACTER_COUNT         (SCNMAP_GAME_OFFSET / CHARACTER_SIZE) // Before the state of the map (scnMap.h)
#define CHARACTER_ID            0       // 4 bytes
#define CHARACTER_POSITION      4       // 3 floats
#define CHARACTER_ANGLE         16      // 3 integers, 0x10000 = 360 degrees
#define CHARACTER_POSITION_CALL 28      // Address of the last call that set the position
#define CHARACTER_ANGLE_CALL    32
#define CHARACTER_DISPLAY       36      // 1 byte: 1 shown, 0 hidden
#define CHARACTER_ACTIVE        37      // 1 byte: 1 awake, 0 asleep
#define CHARACTER_ATTACHED      38      // 1 byte, known when the character has been attached to another one
#define CHARACTER_DISPLAY_CALL  40
#define CHARACTER_ACTIVE_CALL   44

// Where the functions of the program that place a character put it, when they agree: the position and the angles that
// it has when the program reads them before it places it on the path (e.g. VM_0 of scene/01/d000, placed where Ryo is
// by the loop of the map before the event of the vending machine)
typedef struct {
    uint32_t    character;
    uint32_t    values[2][3];   // Position (floats), angles (integers)
    uint8_t     known[2];       // Bit i: values[i] is set by a function
    uint8_t     differ[2];      // Bit i: the functions set different values
} Setter;

// A GetPosition of a node of a character during the cutscene, at the address of the vector
#define NODE_READS  8

typedef struct {
    uint32_t    address;
    uint32_t    character;
    uint32_t    node;
} NodeRead;

typedef struct {
    const BC_Program*   program;
    uint32_t            slot;
    const char*         file;
    uint32_t            frames;
    const SCNCutscene_Scene* scene; // NULL if not known
    SCNCutscene*        cutscene;
    uint32_t            nodeCapacity;
    uint32_t            soundCapacity;
    uint32_t            placeCapacity;
    uint32_t            displayCapacity;
    bool                waitFirst;  // The call is captured after the first wait of its path
    uint32_t            setterCount;
    uint32_t            setterCapacity;
    Setter*             setters;
    bool                ok;
    uint32_t            attachCapacity;
    uint32_t            reachCapacity;
    NodeRead            nodeReads[NODE_READS]; // The last GetPosition of nodes during the cutscene
    uint32_t            nodeReadNext;
    uint32_t            packageCapacity;
    uint32_t            loaderCount;
    struct LoaderCall*  loaders;    // Calls to the functions that load the package of a character
    bool                packagesRead; // At the first call of the run with time
    uint32_t            bankCapacity;
    uint32_t            fadeCapacity;
    uint32_t            lightCapacity;
    uint32_t            faceCapacity;
    uint32_t            handCapacity;
    uint32_t            shakeCapacity;
    uint32_t            scaleCapacity;
    uint32_t            screenCapacity;
    uint32_t            random;     // State of the random numbers answered to FloatMath (0x009) 16
    const SCNMap_Setup* map;        // What the map loads at its start, NULL if the state of the map isn't followed
    uint32_t            mapCapacity;
    // The calls carried to the cutscene by the paths (their before: the clock at the call)
    uint32_t            poolHandCount;
    uint32_t            poolHandCapacity;
    SCNCutscene_Hand*   poolHands;
    uint32_t            poolSoundCount;
    uint32_t            poolSoundCapacity;
    SCNCutscene_Sound*  poolSounds;
    uint32_t            poolBankCount;
    uint32_t            poolBankCapacity;
    SCNCutscene_Bank*   poolBanks;
    bool                fromEntry;  // The capture runs from the entry point: the variables are 0 at the start
    bool                startMap;   // Found from a function of the program: the state of the map is that of its start
                                    // (SCNCutscene_Scene.mapStart) until the path sets it
} Context;

// A call to a function of the program that loads the package of a character (SCNCUTSCENE_PACKAGE until
// SCNCUTSCENE_EXISTS), with two variables of the program as the arguments of the character and of the name
typedef struct LoaderCall {
    uint32_t    address;
    uint32_t    character;  // Offsets of the variables
    uint32_t    name;
    uint32_t    folder;     // Offset in the data of the name of the folder
} LoaderCall;

static void Initialize(void* context, VM_Memory* memory);
static const Setter* SetterOf(Context* c, uint32_t character);
static void CarryCall(Context* c, const VM_Call* call, VM_Memory* memory);

// The state of a path for the capture: path[0], the AUTH file loaded in the slot; path[1], 1 once it has waited
enum {
    PATH_NOT_LOADED,
    PATH_FILE,          // The file
    PATH_OTHER,         // Another file, or a file not known
};

static bool Known(const VM_Call* call, uint32_t argument) {
    return argument < call->count && (call->known & (1u << argument));
}

// The random numbers of the game (0x0C1CFE80 of 1ST_READ.BIN): 15 bits
static uint32_t GameRandom(uint32_t* state) {
    *state = *state * 1103515245u + 12345u;
    return (*state >> 16) & 0x7FFF;
}

// A random float from 0 to 1 (0x0C1CFEA0)
static float GameRandomFloat(uint32_t* state) {
    return (float)GameRandom(state) * (1.0f / 32768.0f);
}

static float FloatOf(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

// Compares a string of the data of the program with a name, ignoring the case
static bool IsProgramString(const BC_Program* program, uint32_t value, const char* name) {
    int64_t offset = VM_DataOffset(program, value);
    if (offset < 0)
        return false;
    const SCN_Header* header = &program->scn->header;
    const uint8_t* data = program->scn->data;
    uint32_t end = header->end < header->size ? header->end : header->size;
    uint32_t i = header->dataStart + (uint32_t)offset;
    for (; i < end && *name != '\0'; i++, name++) {
        if (toupper(data[i]) != toupper((unsigned char)*name))
            return false;
    }
    return i < end && data[i] == '\0' && *name == '\0';
}

// The characters of the memory of the game

static uint32_t ReadWord(VM_Memory* memory, uint32_t address, bool* known) {
    uint8_t bytes[4] = { 0 };
    uint32_t bits = 0;
    *known = VM_ReadMemory(memory, address, 4, bytes, &bits) && bits == 0xF;
    uint32_t value;
    memcpy(&value, bytes, 4);
    return value;
}

static void WriteWord(VM_Memory* memory, uint32_t address, uint32_t value, bool known) {
    VM_WriteMemory(memory, address, 4, (const uint8_t*)&value, known ? 0xF : 0);
}

// Address of the entry of a character, 0 if it has none and it can't be added (create false, or no room)
static uint32_t CharacterEntry(VM_Memory* memory, uint32_t character, bool create) {
    uint32_t free = 0;
    for (uint32_t i = 0; i < CHARACTER_COUNT; i++) {
        uint32_t address = VM_GAME_BASE + i * CHARACTER_SIZE;
        bool known;
        uint32_t id = ReadWord(memory, address + CHARACTER_ID, &known);
        if (known && id == character)
            return address;
        if (!known && free == 0)
            free = address;
    }
    if (!create || free == 0)
        return 0;
    WriteWord(memory, free + CHARACTER_ID, character, true);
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

// SetPosition and SetAngle: the values of the vector selected by the flags, set or added
static void SetsVector(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 3 || !Known(call, 0) || !Known(call, 1) || !Known(call, 2))
        return;
    bool angle = call->id == SCNCUTSCENE_SET_ANGLE;
    uint8_t bytes[12];
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(bytes), bytes, &known))
        return;
    uint32_t entry = CharacterEntry(memory, call->values[0], true);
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
            uint32_t current = ReadWord(memory, field + v * 4, &currentKnown);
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
        WriteWord(memory, field + v * 4, value, valueKnown);
    }
    WriteWord(memory, entry + (angle ? CHARACTER_ANGLE_CALL : CHARACTER_POSITION_CALL), call->address, true);
}

// Attached to another character: its position and angles are relative to it, not known
static void Attaches(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 1 || !Known(call, 0))
        return;
    uint32_t entry = CharacterEntry(memory, call->values[0], true);
    for (int v = 0; entry != 0 && v < 3; v++) {
        WriteWord(memory, entry + CHARACTER_POSITION + v * 4, 0, false);
        WriteWord(memory, entry + CHARACTER_ANGLE + v * 4, 0, false);
    }
    uint8_t attached = 1;
    if (entry != 0)
        VM_WriteMemory(memory, entry + CHARACTER_ATTACHED, 1, &attached, 1);
}

// CharacterDisplay and CharacterActive. Returns the flag set (1 or 0), -1 if none
static int SetsDisplay(VM_Memory* memory, const VM_Call* call) {
    if (call->count < 2 || !Known(call, 0) || !Known(call, 1))
        return -1;
    bool active = call->id == SCNCUTSCENE_ACTIVE;
    uint32_t value = call->values[1];
    int on = active ? (value == 1 ? 1 : value == 0 ? 0 : -1) : (value == 1 ? 1 : value == 2 ? 0 : -1);
    uint32_t entry = on >= 0 ? CharacterEntry(memory, call->values[0], true) : 0;
    if (entry == 0)
        return -1;
    uint8_t byte = (uint8_t)on;
    VM_WriteMemory(memory, entry + (active ? CHARACTER_ACTIVE : CHARACTER_DISPLAY), 1, &byte, 1);
    WriteWord(memory, entry + (active ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL), call->address, true);
    return on;
}

// GetPosition and GetAngle write the vector that the program has set for the character: of Ryo at the start of the
// cutscene before it (timed false), or the one of the functions that place the character, unknown for the characters of
// the AUTH file during it and for the nodes
static void ReadsVector(Context* c, VM_Memory* memory, const VM_Call* call, bool timed, VM_Answer* answer) {
    bool angle = call->id == SCNCUTSCENE_GET_ANGLE;
    uint32_t argument = call->id == SCNCUTSCENE_GET_POSITION ? 2 : angle ? 1 : 0;
    if (argument == 0 || !Known(call, argument))
        return;
    answer->address = call->values[argument];
    answer->size = 12;
    answer->knownBytes = 0;
    if (timed && !angle && Known(call, 0) && Known(call, 1) && call->values[1] != 0xFFFFFFFF) {
        c->nodeReads[c->nodeReadNext] = (NodeRead) { call->values[argument], call->values[0], call->values[1] };
        c->nodeReadNext = (c->nodeReadNext + 1) % NODE_READS;
        memset(answer->bytes, 0, 12);
        answer->knownBytes = 0xFFF;
        return;
    }
    if (!Known(call, 0) || (!angle && (!Known(call, 1) || call->values[1] != 0xFFFFFFFF)))
        return;
    uint32_t character = call->values[0];
    if (timed && IsSceneCharacter(c, character))
        return;
    uint32_t entry = CharacterEntry(memory, character, false);
    bool ryo = !timed && character == SCNCUTSCENE_RYO && c->scene != NULL && c->scene->ryo;
    uint8_t byte;
    uint32_t attached = 0;
    if (entry != 0)
        VM_ReadMemory(memory, entry + CHARACTER_ATTACHED, 1, &byte, &attached);
    const Setter* setter = NULL;
    for (int v = 0; v < 3; v++) {
        bool known = false;
        uint32_t value = entry != 0 ? ReadWord(memory, entry + (angle ? CHARACTER_ANGLE : CHARACTER_POSITION) + v * 4,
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
                setter = SetterOf(c, character);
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
}

// What the calls to the game tell of the characters, before and during the cutscene
static void CharacterCall(Context* c, VM_Memory* memory, const VM_Call* call, bool timed, VM_Answer* answer) {
    switch (call->id) {
    case SCNCUTSCENE_GET_POSITION:
    case SCNCUTSCENE_GET_ANGLE:
        ReadsVector(c, memory, call, timed, answer);
        break;
    case SCNCUTSCENE_SET_POSITION:
    case SCNCUTSCENE_SET_ANGLE:
        SetsVector(memory, call);
        break;
    case SCNCUTSCENE_ATTACH:
        Attaches(memory, call);
        break;
    default:
        break;
    }
}

static bool OnCapture(void* context, const VM_Call* call, const uint8_t* path) {
    const Context* c = context;
    return call->id == SCNCUTSCENE_PLAY && Known(call, 0) && call->values[0] == c->slot && path[0] != PATH_OTHER &&
        (!c->waitFirst || path[1] != 0);
}

// The intro of scene/01/op00 can be skipped: a thread asks Cutscene(-10) every frame (1 when the player presses the
// button), then stops the cutscene (Cutscene(-6)) and sets a variable (var_2E) that the program tests after each
// cutscene to skip the next ones. The cutscenes are played as without skip: the variables that the function of a call
// Cutscene(-10) sets to a constant other than 0 after the call are 0 from the start (the other paths would skip the
// cutscenes played before)
#define SKIPPED     0xFFFFFFF6u     // Cutscene(-10)

static void NotSkipped(const BC_Program* program, VM_Memory* memory) {
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        int function = BC_FunctionAt(program, call->address);
        if (call->kind != SH4_CALL_GAME || call->id != SCNCUTSCENE_PLAY || call->argumentCount < 1 ||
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
static void Initialize(void* context, VM_Memory* memory) {
    const Context* c = context;
    static const uint8_t zeros[32] = { 0 };
    uint32_t size = c->fromEntry ? c->program->scn->header.variableSize : 0;
    for (uint32_t offset = 0; offset < size; offset += sizeof(zeros)) {
        uint32_t count = size - offset < sizeof(zeros) ? size - offset : sizeof(zeros);
        VM_WriteMemory(memory, VM_VARIABLES_BASE + offset, count, zeros, count == 32 ? 0xFFFFFFFFu : (1u << count) - 1);
    }
    NotSkipped(c->program, memory);
    if (c->scene == NULL || !c->scene->ryo)
        return;
    for (uint32_t i = 0; i < c->program->callCount; i++) {
        const SH4_Call* call = &c->program->calls[i];
        bool angle = call->id == SCNCUTSCENE_GET_ANGLE;
        uint32_t argument = angle ? 1 : 2;
        if (call->kind != SH4_CALL_GAME || (call->id != SCNCUTSCENE_GET_POSITION && !angle) ||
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
static void StartMap(const Context* c, VM_Memory* memory) {
    SCNMap_State state;
    if (c->startMap && c->map != NULL && c->scene->mapStart != NULL && !SCNMap_Load(c->map, memory, &state))
        SCNMap_Store(memory, c->scene->mapStart);
}

// The state of the map (scnMap.h): changed by the calls on the path and during the cutscene, whose calls are kept. The
// date of the game, for the variants of the map that the program loads by it
static void MapCall(Context* c, int32_t frame, const VM_Call* call, VM_Memory* memory, VM_Answer* answer) {
    if (c->scene != NULL && c->scene->time != NULL && SCNDisplay_AnswerTime(c->scene->time, call, answer))
        return;
    if (c->map == NULL)
        return;
    SCNMap_Answer(call, answer);
    StartMap(c, memory);
    SCNMap_Call mapCall;
    if (!SCNMap_Run(c->map, c->program, call, memory, frame, &mapCall) || frame == INT32_MIN)
        return;
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->mapCallCount == c->mapCapacity) {
        uint32_t capacity = c->mapCapacity > 0 ? c->mapCapacity * 2 : 32;
        SCNMap_Call* calls = realloc(cutscene->mapCalls, capacity * sizeof(SCNMap_Call));
        if (calls == NULL) {
            c->ok = false;
            return;
        }
        cutscene->mapCalls = calls;
        c->mapCapacity = capacity;
    }
    cutscene->mapCalls[cutscene->mapCallCount++] = mapCall;
}

static void OnCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory, VM_Answer* answer) {
    Context* c = context;
    if (yielded)
        path[1] = 1;
    CharacterCall(c, memory, call, false, answer);
    MapCall(c, INT32_MIN, call, memory, answer);
    CarryCall(c, call, memory);
    // The cutscenes played before end at once: their loops (while Cutscene(-1) returns 1) don't fork at every frame
    if (call->id == SCNCUTSCENE_PLAY && Known(call, 0) && call->values[0] == 0xFFFFFFFF)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    if (call->id == SCNCUTSCENE_DISPLAY || call->id == SCNCUTSCENE_ACTIVE)
        SetsDisplay(memory, call);
    if (c->file != NULL && call->id == SCNCUTSCENE_SEQUENCE && Known(call, 0) && Known(call, 1) && call->values[0] == 0 &&
        call->values[1] == c->slot)
        path[0] = Known(call, 2) && IsProgramString(c->program, call->values[2], c->file) ? PATH_FILE : PATH_OTHER;
}

static void AddNode(Context* c, const SCNCutscene_Node* node) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->nodeCount == c->nodeCapacity) {
        uint32_t capacity = c->nodeCapacity == 0 ? 64 : c->nodeCapacity * 2;
        SCNCutscene_Node* nodes = realloc(cutscene->nodes, capacity * sizeof(SCNCutscene_Node));
        if (nodes == NULL) {
            c->ok = false;
            return;
        }
        cutscene->nodes = nodes;
        c->nodeCapacity = capacity;
    }
    cutscene->nodes[cutscene->nodeCount++] = *node;
}

static void AddSound(Context* c, const SCNCutscene_Sound* sound) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->soundCount == c->soundCapacity) {
        uint32_t capacity = c->soundCapacity == 0 ? 16 : c->soundCapacity * 2;
        SCNCutscene_Sound* sounds = realloc(cutscene->sounds, capacity * sizeof(SCNCutscene_Sound));
        if (sounds == NULL) {
            c->ok = false;
            return;
        }
        cutscene->sounds = sounds;
        c->soundCapacity = capacity;
    }
    cutscene->sounds[cutscene->soundCount++] = *sound;
}

static void AddBank(Context* c, const SCNCutscene_Bank* bank) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->bankCount == c->bankCapacity) {
        uint32_t capacity = c->bankCapacity == 0 ? 8 : c->bankCapacity * 2;
        SCNCutscene_Bank* banks = realloc(cutscene->banks, capacity * sizeof(SCNCutscene_Bank));
        if (banks == NULL) {
            c->ok = false;
            return;
        }
        cutscene->banks = banks;
        c->bankCapacity = capacity;
    }
    cutscene->banks[cutscene->bankCount++] = *bank;
}

// Copies a string of the data of the program (a known argument). Returns false if it isn't one or doesn't fit
static bool ProgramString(const BC_Program* program, const VM_Call* call, uint32_t argument, char* text, size_t size) {
    int64_t offset = Known(call, argument) ? VM_DataOffset(program, call->values[argument]) : -1;
    if (offset < 0)
        return false;
    const SCN_Header* header = &program->scn->header;
    uint32_t end = header->end < header->size ? header->end : header->size;
    uint32_t start = header->dataStart + (uint32_t)offset;
    for (size_t i = 0; start + i < end; i++) {
        uint8_t byte = program->scn->data[start + i];
        if (byte == '\0') {
            text[i] = '\0';
            return i > 0;
        }
        if (i + 1 >= size || byte < 0x20 || byte >= 0x7F)
            return false;
        text[i] = (char)byte;
    }
    return false;
}

// SoundBank (0, slot, name, 0) and SoundBanks (8 names, 0 keeps the slot): the banks loaded; StreamMusic (name, 0): the
// streamed music clip. Returns their number
static uint32_t ReadBanks(const Context* c, uint32_t frame, const VM_Call* call, SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS]) {
    SCNCutscene_Bank bank = { frame, call->address, (uint32_t)call->id, 0, { 0 } };
    uint32_t count = 0;
    if (call->id == SCNCUTSCENE_STREAM) {
        // StreamMusic (name, 0): the clip in the slot of the streamed music
        if (ProgramString(c->program, call, 0, bank.name, sizeof(bank.name))) {
            bank.slot = SCNCUTSCENE_STREAM_SLOT;
            banks[count++] = bank;
        }
        return count;
    }
    if (call->id == SCNCUTSCENE_SOUND_BANK) {
        if (Known(call, 0) && call->values[0] == 0 && Known(call, 1) && call->values[1] < SCNCUTSCENE_SOUND_SLOTS &&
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

static void BankCall(Context* c, uint32_t frame, const VM_Call* call) {
    SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS];
    uint32_t count = ReadBanks(c, frame, call, banks);
    for (uint32_t i = 0; i < count; i++)
        AddBank(c, &banks[i]);
}

static void AddPlace(Context* c, const SCNCutscene_Place* place) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->placeCount == c->placeCapacity) {
        uint32_t capacity = c->placeCapacity == 0 ? 16 : c->placeCapacity * 2;
        SCNCutscene_Place* places = realloc(cutscene->places, capacity * sizeof(SCNCutscene_Place));
        if (places == NULL) {
            c->ok = false;
            return;
        }
        cutscene->places = places;
        c->placeCapacity = capacity;
    }
    cutscene->places[cutscene->placeCount++] = *place;
}

static void AddDisplay(Context* c, const SCNCutscene_Display* display) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->displayCount == c->displayCapacity) {
        uint32_t capacity = c->displayCapacity == 0 ? 16 : c->displayCapacity * 2;
        SCNCutscene_Display* displays = realloc(cutscene->displays, capacity * sizeof(SCNCutscene_Display));
        if (displays == NULL) {
            c->ok = false;
            return;
        }
        cutscene->displays = displays;
        c->displayCapacity = capacity;
    }
    cutscene->displays[cutscene->displayCount++] = *display;
}

static void AddShake(Context* c, const SCNCutscene_Shake* shake) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->shakeCount == c->shakeCapacity) {
        uint32_t capacity = c->shakeCapacity == 0 ? 8 : c->shakeCapacity * 2;
        SCNCutscene_Shake* shakes = realloc(cutscene->shakes, capacity * sizeof(SCNCutscene_Shake));
        if (shakes == NULL) {
            c->ok = false;
            return;
        }
        cutscene->shakes = shakes;
        c->shakeCapacity = capacity;
    }
    cutscene->shakes[cutscene->shakeCount++] = *shake;
}

// A call that fades the screen (Fade) with its arguments known, or that asks whether the last fade is going (-1)
static void ScreenCall(Context* c, uint32_t frame, const VM_Call* call, VM_Answer* answer) {
    SCNCutscene* cutscene = c->cutscene;
    if (!Known(call, 0))
        return;
    if (call->values[0] == 0xFFFFFFFF) {
        if (cutscene->screenCount > 0) {
            const SCNCutscene_Screen* last = &cutscene->screens[cutscene->screenCount - 1];
            *answer = (VM_Answer) { .known = true, .value = frame < last->frame + last->frames ? 1 : 0 };
        }
        return;
    }
    SCNCutscene_Screen screen = { frame, call->address, call->values[0], { 0 }, { 0 } };
    for (int i = 0; i < 8; i++) {
        if (!Known(call, 1 + i))
            return;
        (i < 4 ? screen.from : screen.to)[i & 3] = (uint8_t)call->values[1 + i];
    }
    if (cutscene->screenCount == c->screenCapacity) {
        uint32_t capacity = c->screenCapacity == 0 ? 8 : c->screenCapacity * 2;
        SCNCutscene_Screen* screens = realloc(cutscene->screens, capacity * sizeof(SCNCutscene_Screen));
        if (screens == NULL) {
            c->ok = false;
            return;
        }
        cutscene->screens = screens;
        c->screenCapacity = capacity;
    }
    cutscene->screens[cutscene->screenCount++] = screen;
}

// A call that scales a character with a known character and vector
static void ScaleCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Scale scale = { frame, call->address, call->values[0], { 0 } };
    uint32_t known;
    if (call->count < 2 || !Known(call, 0) || !Known(call, 1) ||
        !VM_ReadMemory(memory, call->values[1], 12, (uint8_t*)scale.scale, &known) || known != 0xFFF)
        return;
    for (uint32_t i = 0; i < 3; i++) {
        if (!isfinite(scale.scale[i]))
            return;
    }
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->scaleCount == c->scaleCapacity) {
        uint32_t capacity = c->scaleCapacity == 0 ? 8 : c->scaleCapacity * 2;
        SCNCutscene_Scale* scales = realloc(cutscene->scales, capacity * sizeof(SCNCutscene_Scale));
        if (scales == NULL) {
            c->ok = false;
            return;
        }
        cutscene->scales = scales;
        c->scaleCapacity = capacity;
    }
    cutscene->scales[cutscene->scaleCount++] = scale;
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
    if (cutscene->fadeCount == c->fadeCapacity) {
        uint32_t capacity = c->fadeCapacity == 0 ? 16 : c->fadeCapacity * 2;
        SCNCutscene_Fade* fades = realloc(cutscene->fades, capacity * sizeof(SCNCutscene_Fade));
        if (fades == NULL) {
            c->ok = false;
            return;
        }
        cutscene->fades = fades;
        c->fadeCapacity = capacity;
    }
    cutscene->fades[cutscene->fadeCount++] = *fade;
}

// CharacterOpacity, MapModelOpacity (at most 1, as the game keeps it) and MapModelDisplay with known arguments
static void FadeCall(Context* c, uint32_t frame, const VM_Call* call) {
    if (call->count < 2 || !Known(call, 0) || !Known(call, 1))
        return;
    SCNCutscene_Fade fade = { frame, call->address, SCNCUTSCENE_FADE_CHARACTER, call->values[0], 0.0f };
    if (call->id == SCNCUTSCENE_MAP_DISPLAY) {
        if (call->values[1] > 1)
            return;
        fade.kind = SCNCUTSCENE_SHOW_MAP_MODEL;
        fade.value = (float)call->values[1];
    } else {
        memcpy(&fade.value, &call->values[1], sizeof(fade.value));
        if (!isfinite(fade.value))
            return;
        fade.value = fminf(fmaxf(fade.value, 0.0f), 1.0f);
        if (call->id == SCNCUTSCENE_MAP_OPACITY)
            fade.kind = SCNCUTSCENE_FADE_MAP_MODEL;
    }
    AddFade(c, &fade);
}

// A call that changes the face of a character with a known character; the point of EyesLook is read from the memory
static void FaceCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 2 || !Known(call, 0))
        return;
    SCNCutscene_Face face = { frame, call->address, call->id, call->values[0], { 0 }, { 0 }, 0 };
    for (uint32_t a = 1; a < call->count && a <= 3; a++) {
        face.values[a - 1] = call->values[a];
        face.known |= Known(call, a) ? (uint8_t)(1 << (a - 1)) : 0;
    }
    if (call->id == SCNCUTSCENE_EYES && (face.known & 3) == 3 && face.values[0] == SCNCUTSCENE_EYES_POINT) {
        uint8_t bytes[12];
        uint32_t known;
        if (VM_ReadMemory(memory, face.values[1], sizeof(bytes), bytes, &known) && known == 0xFFF) {
            memcpy(face.point, bytes, sizeof(face.point));
            face.known |= isfinite(face.point[0]) && isfinite(face.point[1]) && isfinite(face.point[2]) ? 8 : 0;
        }
    }
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->faceCount == c->faceCapacity) {
        uint32_t capacity = c->faceCapacity == 0 ? 16 : c->faceCapacity * 2;
        SCNCutscene_Face* faces = realloc(cutscene->faces, capacity * sizeof(SCNCutscene_Face));
        if (faces == NULL) {
            c->ok = false;
            return;
        }
        cutscene->faces = faces;
        c->faceCapacity = capacity;
    }
    cutscene->faces[cutscene->faceCount++] = face;
}

// A call that changes a hand of a character, with all its arguments known
// HandMotion, PlayHandMotion, HandPose and HandTurn with all their arguments known (and the angles of the pose, or
// those that HandTurn uses)
static bool ReadHand(uint32_t frame, const VM_Call* call, VM_Memory* memory, SCNCutscene_Hand* out) {
    uint32_t count = call->id == SCNCUTSCENE_HAND_MOTION ? 9 : 4;
    if (call->id == SCNCUTSCENE_BODY_HAND && call->count >= 3 && Known(call, 1) && call->values[1] > 2)
        return false;   // -1 to -3: other operations
    if (call->count < count)
        return false;
    for (uint32_t a = 0; a < count; a++) {
        if (!Known(call, a))
            return false;
    }
    SCNCutscene_Hand hand = { frame, call->address, call->id, call->values[0], 1, 0, 0, 0, 0, 0, SCNCUTSCENE_HAND_LOOP, 1.0f };
    if (call->id == SCNCUTSCENE_HAND_POSE) {
        hand.side = call->values[1];
        hand.frames = (int32_t)call->values[3];
        for (uint32_t j = 0; j < SCNCUTSCENE_POSE_JOINTS; j++) {
            uint32_t known;
            if (!VM_ReadMemory(memory, call->values[2] + j * 12, 12, (uint8_t*)hand.pose[j], &known) || known != 0xFFF)
                return false;
        }
    }
    else if (call->id == SCNCUTSCENE_BODY_HAND) {
        // The hands of argument 1 (0 the hand 0xFFBF, 1 0xFFBE, 2 both) as for the detailed hands (side 1 for
        // 0xFFBF, 2 for both until the call is split)
        if (call->values[2] >= SCNCUTSCENE_BODY_SHAPES)
            return false;
        hand.side = call->values[1] == 0 ? 1 : call->values[1] == 1 ? 0 : 2;
        hand.motion = call->values[2];
        hand.frames = (int32_t)call->values[3];
    }
    else if (call->id == SCNCUTSCENE_HAND_TURN) {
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
    else if (call->id == SCNCUTSCENE_HAND) {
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
        if (!isfinite(hand.speed))
            return false;
    }
    *out = hand;
    return true;
}

static void AddHand(Context* c, const SCNCutscene_Hand* hand) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->handCount == c->handCapacity) {
        uint32_t capacity = c->handCapacity == 0 ? 16 : c->handCapacity * 2;
        SCNCutscene_Hand* hands = realloc(cutscene->hands, capacity * sizeof(SCNCutscene_Hand));
        if (hands == NULL) {
            c->ok = false;
            return;
        }
        cutscene->hands = hands;
        c->handCapacity = capacity;
    }
    cutscene->hands[cutscene->handCount++] = *hand;
}

// A BodyHand of both hands as two calls, one per hand. Returns the number of calls
static uint32_t SplitHands(const SCNCutscene_Hand* call, SCNCutscene_Hand calls[2]) {
    calls[0] = calls[1] = *call;
    if (call->function != SCNCUTSCENE_BODY_HAND || call->side != 2)
        return 1;
    calls[0].side = 0;
    calls[1].side = 1;
    return 2;
}

static void HandCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Hand hand, calls[2];
    if (!ReadHand(frame, call, memory, &hand))
        return;
    for (uint32_t i = 0; i < SplitHands(&hand, calls); i++)
        AddHand(c, &calls[i]);
}

// A call that changes the lights, unless the last one of the same function (and light and operation) leaves the same
// values
static void AddLight(Context* c, const SCNCutscene_Light* light) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = cutscene->lightCount; i-- > 0;) {
        const SCNCutscene_Light* last = &cutscene->lights[i];
        if (last->function == light->function && (light->function != SCNCUTSCENE_LIGHT ||
            (last->light == light->light && last->operation == light->operation))) {
            if (last->light == light->light && last->known == light->known &&
                memcmp(last->values, light->values, sizeof(light->values)) == 0)
                return;
            break;
        }
    }
    if (cutscene->lightCount == c->lightCapacity) {
        uint32_t capacity = c->lightCapacity == 0 ? 16 : c->lightCapacity * 2;
        SCNCutscene_Light* lights = realloc(cutscene->lights, capacity * sizeof(SCNCutscene_Light));
        if (lights == NULL) {
            c->ok = false;
            return;
        }
        cutscene->lights = lights;
        c->lightCapacity = capacity;
    }
    cutscene->lights[cutscene->lightCount++] = *light;
}

// LightGroup and LightControl with known arguments, AmbientColor with the values it points to
static void LightCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    SCNCutscene_Light light = { frame, call->address, (uint32_t)call->id, 0, 0, { 0.0f }, 0 };
    if (call->id == SCNCUTSCENE_LIGHT_GROUP && call->count >= 1 && Known(call, 0))
        light.light = call->values[0];
    else if (call->id == SCNCUTSCENE_LIGHT && call->count >= 3 && Known(call, 0) && Known(call, 1)) {
        light.light = call->values[0];
        light.operation = call->values[1];
        if (Known(call, 2)) {
            memcpy(&light.values[0], &call->values[2], sizeof(float));
            light.known = 1;
        }
    } else if (call->id == SCNCUTSCENE_AMBIENT && call->count >= 1 && Known(call, 0)) {
        for (int v = 0; v < 4; v++) {
            bool known;
            uint32_t value = ReadWord(memory, call->values[0] + 4 * (uint32_t)v, &known);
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
static void AddSnapshotCharacters(Context* c, const VM_Snapshot* snapshot) {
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

static void AddAttach(Context* c, const SCNCutscene_Attach* attach) {
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->attachCount == c->attachCapacity) {
        uint32_t capacity = c->attachCapacity == 0 ? 16 : c->attachCapacity * 2;
        SCNCutscene_Attach* attaches = realloc(cutscene->attaches, capacity * sizeof(SCNCutscene_Attach));
        if (attaches == NULL) {
            c->ok = false;
            return;
        }
        cutscene->attaches = attaches;
        c->attachCapacity = capacity;
    }
    cutscene->attaches[cutscene->attachCount++] = *attach;
}

static void AddPackage(Context* c, const SCNCutscene_Package* package) {
    SCNCutscene* cutscene = c->cutscene;
    for (uint32_t i = 0; i < cutscene->packageCount; i++) {
        if (cutscene->packages[i].character == package->character)
            return;     // The first call
    }
    if (cutscene->packageCount == c->packageCapacity) {
        uint32_t capacity = c->packageCapacity == 0 ? 4 : c->packageCapacity * 2;
        SCNCutscene_Package* packages = realloc(cutscene->packages, capacity * sizeof(SCNCutscene_Package));
        if (packages == NULL) {
            c->ok = false;
            return;
        }
        cutscene->packages = packages;
        c->packageCapacity = capacity;
    }
    cutscene->packages[cutscene->packageCount++] = *package;
}

// A Reach of a position of the map: the vector, and the node of the last GetPosition that wrote it during the cutscene
// (from (0, 0, 0), so the vector is then the move from the node)
static void ReachCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 4 || !Known(call, 0) || !Known(call, 1) || !Known(call, 2) || !Known(call, 3) ||
        !(call->values[3] & SCNCUTSCENE_REACH_WORLD))
        return;
    SCNCutscene_Reach reach = { frame, call->address, call->values[0], call->values[1], { 0 }, 0, 0 };
    uint32_t known;
    if (!VM_ReadMemory(memory, call->values[2], sizeof(reach.position), (uint8_t*)reach.position, &known) ||
        known != 0xFFF)
        return;
    for (int i = 0; i < NODE_READS; i++) {
        const NodeRead* read = &c->nodeReads[(c->nodeReadNext + NODE_READS - 1 - i) % NODE_READS];
        if (read->character != 0 && read->address == call->values[2]) {
            reach.source = read->character;
            reach.sourceNode = read->node;
            break;
        }
    }
    SCNCutscene* cutscene = c->cutscene;
    if (cutscene->reachCount == c->reachCapacity) {
        uint32_t capacity = c->reachCapacity == 0 ? 16 : c->reachCapacity * 2;
        SCNCutscene_Reach* reaches = realloc(cutscene->reaches, capacity * sizeof(SCNCutscene_Reach));
        if (reaches == NULL) {
            c->ok = false;
            return;
        }
        cutscene->reaches = reaches;
        c->reachCapacity = capacity;
    }
    cutscene->reaches[cutscene->reachCount++] = reach;
}

// Attach and Detach: the vectors of Attach, relative to the node
static void AttachCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (!Known(call, 0))
        return;
    SCNCutscene_Attach attach = { frame, call->address, call->values[0], 0, 0, { 0 }, { 0 }, 0 };
    if (call->id == SCNCUTSCENE_ATTACH) {
        if (call->count < 5 || !Known(call, 1) || !Known(call, 2) || call->values[1] == 0)
            return;
        attach.parent = call->values[1];
        attach.node = (uint16_t)call->values[2];
        for (int a = 0; a < 2; a++) {
            uint8_t bytes[12];
            uint32_t known = 0;
            if (!Known(call, 3 + a) || !VM_ReadMemory(memory, call->values[3 + a], sizeof(bytes), bytes, &known))
                continue;
            for (int v = 0; v < 3; v++) {
                if (((known >> (v * 4)) & 0xF) != 0xF)
                    continue;
                memcpy(a == 0 ? (void*)&attach.position[v] : (void*)&attach.angles[v], bytes + v * 4, 4);
                attach.known |= (uint8_t)(1 << (a * 3 + v));
            }
        }
    }
    AddAttach(c, &attach);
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
static void FindLoaders(Context* c) {
    const BC_Program* program = c->program;
    for (uint32_t i = 0; i < program->callCount && c->ok; i++) {
        const SH4_Call* load = &program->calls[i];
        if (load->kind != SH4_CALL_GAME || load->id != SCNCUTSCENE_PACKAGE || load->argumentCount < 4 ||
            load->arguments[0].kind != SH4_VALUE_CONSTANT || load->arguments[0].value != 0 ||
            load->arguments[1].kind != SH4_VALUE_CONSTANT || load->arguments[1].value != 0 ||
            load->arguments[2].kind != SH4_VALUE_DATA || load->arguments[3].kind != SH4_VALUE_PARAMETER)
            continue;
        // The character, in the same function
        int character = -1;
        for (uint32_t j = 0; j < program->callCount; j++) {
            const SH4_Call* exists = &program->calls[j];
            if (exists->function == load->function && exists->kind == SH4_CALL_GAME && exists->id == SCNCUTSCENE_EXISTS &&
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
            LoaderCall* loaders = realloc(c->loaders, (c->loaderCount + 1) * sizeof(LoaderCall));
            if (loaders == NULL) {
                c->ok = false;
                return;
            }
            c->loaders = loaders;
            c->loaders[c->loaderCount++] = (LoaderCall) { call->address, (uint32_t)characterVariable, (uint32_t)nameVariable,
                load->arguments[2].value };
        }
    }
}

// The packages of the calls to the functions that load the package of a character, with the values of the variables
static void ReadPackages(Context* c, VM_Memory* memory) {
    for (uint32_t i = 0; i < c->loaderCount; i++) {
        const LoaderCall* loader = &c->loaders[i];
        bool characterKnown, nameKnown;
        uint32_t character = ReadWord(memory, VM_VARIABLES_BASE + loader->character, &characterKnown);
        uint32_t name = ReadWord(memory, VM_VARIABLES_BASE + loader->name, &nameKnown);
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
    if (call->count < 3 || !Known(call, 0) || !Known(call, 1) || !Known(call, 2))
        return;
    SCNCutscene_Place place = { frame, call->address, call->values[0], call->id == SCNCUTSCENE_SET_ANGLE, call->values[1],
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

// A call to NodeTransform: the values set or added, or those read (when the calls have set them)
static void NodeCall(Context* c, uint32_t frame, const VM_Call* call, VM_Memory* memory) {
    if (call->count < 5 || !Known(call, 0) || !Known(call, 1) || !Known(call, 4))
        return;
    uint32_t mode = call->values[4];
    for (int argument = 2; argument <= 3; argument++) {
        if (!Known(call, argument) || call->values[argument] == 0)
            continue;
        uint8_t field = argument == 3 ? SCNCUTSCENE_ROTATION : mode == SCNCUTSCENE_NODE_SCALE ? SCNCUTSCENE_SCALE :
            SCNCUTSCENE_POSITION;
        if (argument == 3 && mode == SCNCUTSCENE_NODE_SCALE)
            continue;
        if (mode == SCNCUTSCENE_NODE_READ) {
            uint32_t values[3] = { 0 };
            uint8_t known = CurrentValue(c->cutscene, call->values[0], (uint16_t)call->values[1], field, values);
            uint32_t bytes = 0;
            for (int v = 0; v < 3; v++)
                bytes |= (known >> v & 1) ? 0xFu << (v * 4) : 0;
            VM_WriteMemory(memory, call->values[argument], sizeof(values), (const uint8_t*)values, bytes);
            continue;
        }
        if (mode > SCNCUTSCENE_NODE_SCALE)
            continue;
        SCNCutscene_Node node = { frame, call->address, call->values[0], (uint16_t)call->values[1], field,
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

static void OnTimedCall(void* context, uint32_t frame, uint32_t thread, const VM_Call* call, VM_Memory* memory,
    VM_Answer* answer) {
    (void)thread;
    Context* c = context;
    if (!c->packagesRead) {
        c->packagesRead = true;
        ReadPackages(c, memory);
    }
    // The packages are loaded (Package (0, 2) answers 0): the programs wait while it isn't 0, between the cutscenes (e.g.
    // op00 between its cutscenes 0 and 1) and during them (e.g. the thread of the cutscene 1 of op00 waits for a package
    // before it loads OOSAKI, the tree in front of the camera of the cutscene 2). The loads end at once
    bool loaded = call->id == SCNCUTSCENE_PACKAGE && Known(call, 0) && Known(call, 1) && call->values[0] == 0 &&
        call->values[1] == 2;
    // After its end, only the first cutscene played next (the calls aren't the cutscene's)
    if (frame >= c->frames) {
        CharacterCall(c, memory, call, true, answer);
        SCNMap_Answer(call, answer);
        if (loaded)
            *answer = (VM_Answer) { .known = true, .value = 0 };
        else if (call->id == SCNCUTSCENE_PLAY && Known(call, 0) && call->values[0] == 0xFFFFFFFF)
            *answer = (VM_Answer) { .known = true, .value = 0 };
        else if (call->id == SCNCUTSCENE_PLAY && Known(call, 0) && call->values[0] < 0x80000000 &&
            call->values[0] != c->slot && c->cutscene->next < 0)
            c->cutscene->next = (int32_t)call->values[0];
        // The fades of the screen until the next cutscene is played (e.g. the fade to black after the cutscene 24 of
        // scene/01/op00)
        else if (call->id == SCNCUTSCENE_SCREEN_FADE && c->cutscene->next < 0)
            ScreenCall(c, frame, call, answer);
        return;
    }
    CharacterCall(c, memory, call, true, answer);
    MapCall(c, (int32_t)frame, call, memory, answer);
    if (loaded)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    switch (call->id) {
    case SCNCUTSCENE_PLAY:
        if (Known(call, 0) && call->values[0] == 0xFFFFFFFF)
            *answer = (VM_Answer) { .known = true, .value = frame < c->frames ? 1 : 0 };
        break;
    case SCNCUTSCENE_NODE:
        NodeCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_SET_POSITION:
    case SCNCUTSCENE_SET_ANGLE:
        PlaceCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_REACH:
        ReachCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_ATTACH:
    case SCNCUTSCENE_DETACH:
        AttachCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_SOUND:
        if (Known(call, 0))
            AddSound(c, &(SCNCutscene_Sound) { frame, call->address, call->values[0], call->values[1], call->values[2],
                (uint8_t)((Known(call, 1) ? 1 : 0) | (Known(call, 2) ? 2 : 0)) });
        break;
    case SCNCUTSCENE_SOUND_BANK:
    case SCNCUTSCENE_SOUND_BANKS:
    case SCNCUTSCENE_STREAM:
        BankCall(c, frame, call);
        break;
    case SCNCUTSCENE_OPACITY:
    case SCNCUTSCENE_MAP_DISPLAY:
    case SCNCUTSCENE_MAP_OPACITY:
        FadeCall(c, frame, call);
        break;
    case SCNCUTSCENE_LIGHT_GROUP:
    case SCNCUTSCENE_LIGHT:
    case SCNCUTSCENE_AMBIENT:
        LightCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_FACE:
    case SCNCUTSCENE_EYELIDS:
    case SCNCUTSCENE_EYES:
    case SCNCUTSCENE_EXPRESSION:
        FaceCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_HAND:
    case SCNCUTSCENE_HAND_MOTION:
    case SCNCUTSCENE_HAND_POSE:
    case SCNCUTSCENE_HAND_TURN:
    case SCNCUTSCENE_BODY_HAND:
        HandCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_SHAKE:
        if (Known(call, 0) && Known(call, 1) && Known(call, 2))
            AddShake(c, &(SCNCutscene_Shake) { frame, call->address, FloatOf(call->values[0]), FloatOf(call->values[1]),
                FloatOf(call->values[2]) });
        break;
    case SCNCUTSCENE_CHARACTER_SCALE:
        ScaleCall(c, frame, call, memory);
        break;
    case SCNCUTSCENE_SCREEN_FADE:
        ScreenCall(c, frame, call, answer);
        break;
    case SCNCUTSCENE_FLOAT_MATH:
        // A random float from 0 to the maximum, from the generator of the game (its state in the game isn't known)
        if (Known(call, 0) && Known(call, 1) && call->values[0] == SCNCUTSCENE_RANDOM) {
            float value = GameRandomFloat(&c->random) * FloatOf(call->values[1]);
            uint32_t bits;
            memcpy(&bits, &value, sizeof(bits));
            *answer = (VM_Answer) { .known = true, .value = bits };
        }
        break;
    case SCNCUTSCENE_DISPLAY:
    case SCNCUTSCENE_ACTIVE: {
        int on = SetsDisplay(memory, call);
        if (on >= 0)
            AddDisplay(c, &(SCNCutscene_Display) { frame, call->address, call->values[0], call->id == SCNCUTSCENE_ACTIVE,
                on == 1 });
        break;
    }
    default:
        break;
    }
}

// The chain of the cutscenes of a program (scnCutscene.h): the run of each one, done once, when a path plays it
#define CHAIN_NONE      0
#define CHAIN_RUNNING   1
#define CHAIN_DONE      2

struct SCNCutscene_Chain {
    const BC_Program*   program;
    const SCNMap_Setup* map;
    const uint32_t*     frames;
    uint32_t            slotCount;
    uint8_t*            states;     // CHAIN_*
    SCNCutscene*        cutscenes;
    bool                ok;
};

SCNCutscene_Chain* SCNCutscene_NewChain(const BC_Program* program, const SCNMap_Setup* map, const uint32_t* frames,
    uint32_t slotCount) {
    SCNCutscene_Chain* chain = calloc(1, sizeof(SCNCutscene_Chain));
    if (chain == NULL)
        return NULL;
    *chain = (SCNCutscene_Chain) { program, map, frames, slotCount, calloc(slotCount + 1, 1),
        calloc(slotCount + 1, sizeof(SCNCutscene)), true };
    if (chain->states == NULL || chain->cutscenes == NULL) {
        SCNCutscene_FreeChain(chain);
        return NULL;
    }
    return chain;
}

void SCNCutscene_FreeChain(SCNCutscene_Chain* chain) {
    if (chain == NULL)
        return;
    for (uint32_t s = 0; chain->states != NULL && chain->cutscenes != NULL && s < chain->slotCount; s++) {
        if (chain->states[s] == CHAIN_DONE)
            SCNCutscene_Free(&chain->cutscenes[s]);
    }
    free(chain->states);
    free(chain->cutscenes);
    free(chain);
}

// The run of the cutscene of a slot played before, NULL if its frames aren't known, the program doesn't play it or it is
// being run (a path that plays it on the way to it)
static const SCNCutscene* ChainCutscene(SCNCutscene_Chain* chain, uint32_t slot) {
    if (slot >= chain->slotCount || chain->frames[slot] == 0 || chain->states[slot] == CHAIN_RUNNING)
        return NULL;
    SCNCutscene* cutscene = &chain->cutscenes[slot];
    if (chain->states[slot] == CHAIN_NONE) {
        chain->states[slot] = CHAIN_RUNNING;
        SCNCutscene_Scene scene = { 0 };
        scene.map = chain->map;
        scene.chain = chain;
        if (!SCNCutscene_Run(chain->program, slot, NULL, chain->frames[slot], &scene, cutscene)) {
            chain->ok = false;
            memset(cutscene, 0, sizeof(*cutscene));
        }
        chain->states[slot] = CHAIN_DONE;
    }
    return cutscene->found ? cutscene : NULL;
}

// What the path carries to the cutscene, in the memory of the game after the state of the map: the clock (the frames of
// the cutscenes played), the last music and volume commands, the bank of each slot, and the last calls for each hand.
// The calls are in the pools of the context (their before: the clock at the call)
#define CARRY_OFFSET    0x1400
#define CARRY_MARKER    0x59525243u     // "CRRY"
#define CARRY_HANDS     16
#define CARRY_SOUNDS    24
#define CARRY_BANKS     (SCNCUTSCENE_STREAM_SLOT + 1)
#define CARRY_CHUNK     32

typedef struct {
    uint32_t    character;      // 0 for a free entry
    uint32_t    side;
    int32_t     on;             // Index of the last HandMotion in the pool, -1 if none
    int32_t     last;           // Of the last call for the hand, but HandTurn
    int32_t     turn;           // Of a HandTurn that sets the angles of the wrist left by those before, -1 if none
    int32_t     shape;          // Of the last BodyHand, -1 if none
} CarryHand;

typedef struct {
    uint32_t    marker;
    int32_t     previous;       // The last cutscene played, -1 if none
    uint32_t    clock;
    uint32_t    soundCount;
    int32_t     sounds[CARRY_SOUNDS];   // The oldest first
    int32_t     banks[CARRY_BANKS];     // Of the slots, and the streamed music
    CarryHand   hands[CARRY_HANDS];
} Carry;

_Static_assert(SCNMAP_GAME_OFFSET + sizeof(SCNMap_State) <= CARRY_OFFSET, "the carried state after the state of the map");
_Static_assert(CARRY_OFFSET + sizeof(Carry) <= VM_GAME_SIZE, "the carried state in the memory of the game");

static void InitCarry(Carry* carry) {
    memset(carry, 0, sizeof(*carry));
    carry->marker = CARRY_MARKER;
    carry->previous = -1;
    for (int s = 0; s < CARRY_BANKS; s++)
        carry->banks[s] = -1;
    for (int h = 0; h < CARRY_HANDS; h++)
        carry->hands[h].on = carry->hands[h].last = carry->hands[h].turn = carry->hands[h].shape = -1;
}

static void LoadCarry(VM_Memory* memory, const VM_Snapshot* snapshot, Carry* carry) {
    uint8_t* bytes = (uint8_t*)carry;
    bool known = true;
    for (uint32_t offset = 0; offset < sizeof(*carry) && known; offset += CARRY_CHUNK) {
        uint32_t size = sizeof(*carry) - offset < CARRY_CHUNK ? (uint32_t)(sizeof(*carry) - offset) : CARRY_CHUNK, bits = 0;
        uint32_t address = VM_GAME_BASE + CARRY_OFFSET + offset;
        known = (snapshot != NULL ? VM_ReadSnapshotGame(snapshot, address, size, bytes + offset, &bits) :
            VM_ReadMemory(memory, address, size, bytes + offset, &bits)) && bits == (size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
    if (!known || carry->marker != CARRY_MARKER)
        InitCarry(carry);
}

static void StoreCarry(VM_Memory* memory, const Carry* carry) {
    const uint8_t* bytes = (const uint8_t*)carry;
    for (uint32_t offset = 0; offset < sizeof(*carry); offset += CARRY_CHUNK) {
        uint32_t size = sizeof(*carry) - offset < CARRY_CHUNK ? (uint32_t)(sizeof(*carry) - offset) : CARRY_CHUNK;
        VM_WriteMemory(memory, VM_GAME_BASE + CARRY_OFFSET + offset, size, bytes + offset,
            size == 32 ? 0xFFFFFFFFu : (1u << size) - 1);
    }
}

// Adds an element to a pool. Returns its index, -1 on memory error
static int32_t Pool(Context* c, void** pool, uint32_t* count, uint32_t* capacity, size_t size, const void* element) {
    if (*count == *capacity) {
        uint32_t grown = *capacity > 0 ? *capacity * 2 : 32;
        void* elements = realloc(*pool, grown * size);
        if (elements == NULL) {
            c->ok = false;
            return -1;
        }
        *pool = elements;
        *capacity = grown;
    }
    memcpy((uint8_t*)*pool + *count * size, element, size);
    return (int32_t)(*count)++;
}

// A call for a hand at a clock: the last one of the hand, the last HandMotion, and the angles of the wrist that the
// HandTurn calls leave (as a call that sets them)
static void CarryHandCall(Context* c, Carry* carry, const SCNCutscene_Hand* call, uint32_t clock) {
    SCNCutscene_Hand hand = *call;
    hand.before = clock;
    CarryHand* entry = NULL;
    for (int h = 0; h < CARRY_HANDS; h++) {
        CarryHand* candidate = &carry->hands[h];
        if (candidate->character == hand.character && candidate->side == hand.side) {
            entry = candidate;
            break;
        }
        if (candidate->character == 0 && entry == NULL)
            entry = candidate;
    }
    if (entry == NULL)
        return;
    if (hand.function == SCNCUTSCENE_HAND_TURN) {
        const SCNCutscene_Hand* previous = entry->turn >= 0 ? &c->poolHands[entry->turn] : NULL;
        for (int a = 0; a < 3; a++) {
            uint32_t flags = hand.flags >> (a * 2);
            int32_t angle = previous != NULL ? previous->pose[0][a] : 0;
            hand.pose[0][a] = ((flags & 1) ? hand.pose[0][a] : angle) + ((flags & 2) ? hand.pose[0][a] : 0);
        }
        hand.flags = SCNCUTSCENE_TURN_SET;
    }
    int32_t index = Pool(c, (void**)&c->poolHands, &c->poolHandCount, &c->poolHandCapacity, sizeof(hand), &hand);
    if (index < 0)
        return;
    entry->character = hand.character;
    entry->side = hand.side;
    if (hand.function == SCNCUTSCENE_HAND_TURN || hand.function == SCNCUTSCENE_BODY_HAND) {
        *(hand.function == SCNCUTSCENE_HAND_TURN ? &entry->turn : &entry->shape) = index;
        return;
    }
    if (hand.function == SCNCUTSCENE_HAND)
        entry->on = index;
    entry->last = index;
}

// A music command or a command of the value of a slot, at a clock
static void CarrySoundCall(Context* c, Carry* carry, const SCNCutscene_Sound* call, uint32_t clock) {
    uint32_t operation = call->command & 0xFF;
    if (operation != SCNCUTSCENE_SOUND_MUSIC && operation != SCNCUTSCENE_SOUND_SLOT)
        return;
    SCNCutscene_Sound sound = *call;
    sound.before = clock;
    int32_t index = Pool(c, (void**)&c->poolSounds, &c->poolSoundCount, &c->poolSoundCapacity, sizeof(sound), &sound);
    if (index < 0)
        return;
    if (carry->soundCount == CARRY_SOUNDS) {
        memmove(carry->sounds, carry->sounds + 1, (CARRY_SOUNDS - 1) * sizeof(int32_t));
        carry->soundCount--;
    }
    carry->sounds[carry->soundCount++] = index;
}

static void CarryBankCall(Context* c, Carry* carry, const SCNCutscene_Bank* call, uint32_t clock) {
    SCNCutscene_Bank bank = *call;
    bank.before = clock;
    int32_t index = Pool(c, (void**)&c->poolBanks, &c->poolBankCount, &c->poolBankCapacity, sizeof(bank), &bank);
    if (index >= 0 && bank.slot < CARRY_BANKS)
        carry->banks[bank.slot] = index;
}

// What a cutscene played before leaves: its calls change the carried state, the state of the map and the characters,
// and its frames pass
static void PlayedBefore(Context* c, uint32_t slot, VM_Memory* memory) {
    const SCNCutscene* played = ChainCutscene(c->scene->chain, slot);
    Carry carry;
    LoadCarry(memory, NULL, &carry);
    carry.previous = (int32_t)slot;
    uint32_t frames = slot < c->scene->chain->slotCount ? c->scene->chain->frames[slot] : 0;
    for (uint32_t i = 0; played != NULL && i < played->handCount; i++) {
        if (!played->hands[i].carried)
            CarryHandCall(c, &carry, &played->hands[i], carry.clock + played->hands[i].frame);
    }
    for (uint32_t i = 0; played != NULL && i < played->soundCount; i++) {
        if (!played->sounds[i].carried)
            CarrySoundCall(c, &carry, &played->sounds[i], carry.clock + played->sounds[i].frame);
    }
    for (uint32_t i = 0; played != NULL && i < played->bankCount; i++) {
        if (!played->banks[i].carried)
            CarryBankCall(c, &carry, &played->banks[i], carry.clock + played->banks[i].frame);
    }
    // The map: its calls at their frames before the end of the cutscene
    if (played != NULL && c->map != NULL && played->mapFollowed && played->mapCallCount > 0) {
        SCNMap_State state;
        StartMap(c, memory);
        SCNMap_Load(c->map, memory, &state);
        for (uint32_t i = 0; i < played->mapCallCount; i++) {
            SCNMap_Call call = played->mapCalls[i];
            call.frame = (int32_t)call.frame - (int32_t)frames;
            SCNMap_Apply(c->map, &state, &call);
        }
        SCNMap_Advance(&state, 0);
        SCNMap_Store(memory, &state);
    }
    // The characters: shown or hidden, woken or put to sleep, placed, attached
    const uint32_t selected[3] = { SCNCUTSCENE_PLACE_X, SCNCUTSCENE_PLACE_Y, SCNCUTSCENE_PLACE_Z };
    for (uint32_t i = 0; played != NULL && i < played->placeCount; i++) {
        const SCNCutscene_Place* place = &played->places[i];
        uint32_t entry = CharacterEntry(memory, place->character, true);
        if (entry == 0)
            continue;
        uint32_t field = entry + (place->angle ? CHARACTER_ANGLE : CHARACTER_POSITION);
        for (int v = 0; v < 3; v++) {
            if (!(place->flags & selected[v]))
                continue;
            uint32_t value = place->values[v];
            bool known = (place->known >> v) & 1;
            if (place->flags & SCNCUTSCENE_PLACE_ADD) {
                bool currentKnown;
                uint32_t current = ReadWord(memory, field + v * 4, &currentKnown);
                known &= currentKnown;
                if (place->angle)
                    value += current;
                else {
                    float a, b;
                    memcpy(&a, &current, 4);
                    memcpy(&b, &value, 4);
                    a += b;
                    memcpy(&value, &a, 4);
                }
            }
            WriteWord(memory, field + v * 4, value, known);
        }
        WriteWord(memory, entry + (place->angle ? CHARACTER_ANGLE_CALL : CHARACTER_POSITION_CALL), place->address, true);
    }
    for (uint32_t i = 0; played != NULL && i < played->displayCount; i++) {
        const SCNCutscene_Display* display = &played->displays[i];
        uint32_t entry = CharacterEntry(memory, display->character, true);
        if (entry == 0)
            continue;
        uint8_t byte = display->on ? 1 : 0;
        VM_WriteMemory(memory, entry + (display->active ? CHARACTER_ACTIVE : CHARACTER_DISPLAY), 1, &byte, 1);
        WriteWord(memory, entry + (display->active ? CHARACTER_ACTIVE_CALL : CHARACTER_DISPLAY_CALL), display->address, true);
    }
    for (uint32_t i = 0; played != NULL && i < played->attachCount; i++) {
        if (played->attaches[i].parent != 0)
            Attaches(memory, &(VM_Call) { .id = SCNCUTSCENE_ATTACH, .count = 1, .known = 1,
                .values = { played->attaches[i].character } });
    }
    carry.clock += frames;
    StoreCarry(memory, &carry);
}

// A call of the path (without time) that changes what is carried to the cutscene
static void CarryCall(Context* c, const VM_Call* call, VM_Memory* memory) {
    if (c->scene == NULL || c->scene->chain == NULL)
        return;
    switch (call->id) {
    case SCNCUTSCENE_PLAY:
        if (Known(call, 0) && call->values[0] != c->slot && call->values[0] < c->scene->chain->slotCount)
            PlayedBefore(c, call->values[0], memory);
        return;
    case SCNCUTSCENE_HAND:
    case SCNCUTSCENE_HAND_MOTION:
    case SCNCUTSCENE_HAND_POSE:
    case SCNCUTSCENE_HAND_TURN:
    case SCNCUTSCENE_BODY_HAND: {
        SCNCutscene_Hand hand, calls[2];
        if (!ReadHand(0, call, memory, &hand))
            return;
        Carry carry;
        LoadCarry(memory, NULL, &carry);
        for (uint32_t i = 0; i < SplitHands(&hand, calls); i++)
            CarryHandCall(c, &carry, &calls[i], carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNCUTSCENE_SOUND: {
        if (!Known(call, 0))
            return;
        SCNCutscene_Sound sound = { 0, call->address, call->values[0], call->values[1], call->values[2],
            (uint8_t)((Known(call, 1) ? 1 : 0) | (Known(call, 2) ? 2 : 0)) };
        Carry carry;
        LoadCarry(memory, NULL, &carry);
        CarrySoundCall(c, &carry, &sound, carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    case SCNCUTSCENE_SOUND_BANK:
    case SCNCUTSCENE_SOUND_BANKS:
    case SCNCUTSCENE_STREAM: {
        SCNCutscene_Bank banks[SCNCUTSCENE_SOUND_SLOTS];
        uint32_t count = ReadBanks(c, 0, call, banks);
        if (count == 0)
            return;
        Carry carry;
        LoadCarry(memory, NULL, &carry);
        for (uint32_t i = 0; i < count; i++)
            CarryBankCall(c, &carry, &banks[i], carry.clock);
        StoreCarry(memory, &carry);
        return;
    }
    default:
        return;
    }
}

// The carried state at the call, at the frame 0 before the calls of the cutscene. skipFrom to skipTo: the calls of the
// path that the run with time runs again (the start of the function of the call), not carried
static void AddCarried(Context* c, const Carry* carry, uint32_t skipFrom, uint32_t skipTo) {
    SCNCutscene* cutscene = c->cutscene;
    cutscene->previous = carry->previous;
    cutscene->carriedFrames = carry->clock;
    for (int s = 0; s < CARRY_BANKS; s++) {
        if (carry->banks[s] < 0)
            continue;
        SCNCutscene_Bank bank = c->poolBanks[carry->banks[s]];
        if (bank.address >= skipFrom && bank.address < skipTo)
            continue;
        bank.before = carry->clock - bank.before;
        bank.frame = 0;
        bank.carried = true;
        AddBank(c, &bank);
    }
    for (uint32_t i = 0; i < carry->soundCount; i++) {
        SCNCutscene_Sound sound = c->poolSounds[carry->sounds[i]];
        if (sound.address >= skipFrom && sound.address < skipTo)
            continue;
        sound.before = carry->clock - sound.before;
        sound.frame = 0;
        sound.carried = true;
        AddSound(c, &sound);
    }
    for (int h = 0; h < CARRY_HANDS; h++) {
        const CarryHand* entry = &carry->hands[h];
        int32_t calls[4] = { entry->on, entry->last != entry->on ? entry->last : -1, entry->turn, entry->shape };
        for (int k = 0; k < 4; k++) {
            if (entry->character == 0 || calls[k] < 0)
                continue;
            SCNCutscene_Hand hand = c->poolHands[calls[k]];
            if (hand.address >= skipFrom && hand.address < skipTo)
                continue;
            hand.before = carry->clock - hand.before;
            hand.frame = 0;
            hand.carried = true;
            AddHand(c, &hand);
        }
    }
}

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
    if (call->id == SCNCUTSCENE_PLAY && Known(call, 0) && call->values[0] == 0xFFFFFFFF)
        *answer = (VM_Answer) { .known = true, .value = 0 };
    bool angle = call->id == SCNCUTSCENE_SET_ANGLE;
    if ((call->id != SCNCUTSCENE_SET_POSITION && !angle) || call->count < 3 || !Known(call, 0) || !Known(call, 1) ||
        !Known(call, 2) || call->values[0] != setter->character || (call->values[1] & SCNCUTSCENE_PLACE_ADD))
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
    Initialize(((SetterRun*)context)->context, memory);
}

// Where the functions that place a character put it: those that call SetPosition or SetAngle with its ID, run from their
// start with Ryo's position known (e.g. the function of the loop of scene/01/d000 that places VM_0 and VM_1 by the zone
// where Ryo is). NULL on memory error
static const Setter* SetterOf(Context* c, uint32_t character) {
    for (uint32_t i = 0; i < c->setterCount; i++) {
        if (c->setters[i].character == character)
            return &c->setters[i];
    }
    if (c->setterCount == c->setterCapacity) {
        uint32_t capacity = c->setterCapacity == 0 ? 8 : c->setterCapacity * 2;
        Setter* setters = realloc(c->setters, capacity * sizeof(Setter));
        if (setters == NULL) {
            c->ok = false;
            return NULL;
        }
        c->setters = setters;
        c->setterCapacity = capacity;
    }
    Setter* setter = &c->setters[c->setterCount++];
    memset(setter, 0, sizeof(*setter));
    setter->character = character;
    const BC_Program* program = c->program;
    int functions[SCNCUTSCENE_MAX_SETTERS];
    uint32_t count = 0;
    for (uint32_t i = 0; i < program->callCount && count < SCNCUTSCENE_MAX_SETTERS; i++) {
        const SH4_Call* call = &program->calls[i];
        if (call->kind != SH4_CALL_GAME || (call->id != SCNCUTSCENE_SET_POSITION && call->id != SCNCUTSCENE_SET_ANGLE) ||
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
        if (call->kind == SH4_CALL_GAME && call->id == VM_START_THREAD && call->argumentCount >= 1 &&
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
        bool starts = call->kind == SH4_CALL_GAME && call->id == VM_START_THREAD && call->argumentCount >= 1 &&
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
    Context context = { program, slot, file, frames, scene, cutscene, 0, 0, 0, 0, false, 0, 0, NULL, true };
    context.map = scene != NULL ? scene->map : NULL;
    uint32_t* parameters = SCNGoal_SlotParameters(program);
    uint32_t* distances = parameters != NULL ? SCNGoal_Distances(program, parameters, slot) : NULL;
    if (distances == NULL) {
        free(parameters);
        return false;
    }
    VM_Environment environment = { &context, OnCall, NULL, OnCapture, true, distances, SCNCUTSCENE_MAX_WAITS, Initialize, 0, NULL };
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
        return context.ok;
    }
    cutscene->found = true;
    cutscene->start = start >= 0 ? program->functions[start] : program->scn->header.entry;
    cutscene->address = VM_SnapshotAddress(snapshot);
    int function = BC_FunctionAt(program, cutscene->address);
    cutscene->function = function >= 0 ? program->functions[function] : cutscene->address;
    // From the start of the function, so that what it does before the cutscene is kept (e.g. the doors of the bus
    // opened); from the call if the run doesn't reach it that way
    VM_TimedEnvironment timed = { &context, OnTimedCall };
    FindLoaders(&context);
    AddSnapshotCharacters(&context, snapshot);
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
        LoadCarry(NULL, snapshot, &carry);
        AddCarried(&context, &carry, cutscene->function, cutscene->address);
    }
    // Past its end, to find the cutscene played next
    uint32_t runFrames = frames + (scene != NULL && scene->next ? SCNCUTSCENE_NEXT_FRAMES : 0);
    bool ok = VM_RunTimed(program, snapshot, true, runFrames, &timed, &cutscene->run);
    if (ok && context.ok && !cutscene->run.started) {
        ClearCalls(cutscene);
        cutscene->function = cutscene->address;
        AddSnapshotCharacters(&context, snapshot);
        if (carrying)
            AddCarried(&context, &carry, 0, 0);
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
    free(cutscene->screens);
    free(cutscene->mapCalls);
    memset(cutscene, 0, sizeof(*cutscene));
}

bool SCNCutscene_ShakeAt(const SCNCutscene* cutscene, uint32_t frame, float offset[2]) {
    const SCNCutscene_Shake* shake = NULL;
    for (uint32_t i = 0; i < cutscene->shakeCount && cutscene->shakes[i].frame <= frame; i++)
        shake = &cutscene->shakes[i];
    if (shake == NULL || shake->damping <= 0.0f)
        return false;
    // The frames of the game since the call (0x0C09F586), with random numbers that depend only on the call
    float x = shake->x, y = shake->y;
    uint32_t random = shake->address * 31u + shake->frame;
    for (uint32_t k = shake->frame;; k++) {
        if (fabsf(x) < 0.003f)
            x = 0.0f;
        if (fabsf(y) < 0.003f)
            y = 0.0f;
        if (x == 0.0f && y == 0.0f)
            return false;
        float moveY = y * (1.0f + (0.5f - GameRandomFloat(&random)) / 2.0f);
        float moveX = x * (1.0f + (0.5f - GameRandomFloat(&random)) / 2.0f);
        if (k == frame) {
            offset[0] = moveX;
            offset[1] = moveY;
            return true;
        }
        x *= shake->damping;
        y *= -shake->damping;
        if (y == 0.0f || (GameRandom(&random) & 1))
            x = -x;
    }
}

bool SCNCutscene_ScreenAt(const SCNCutscene* cutscene, uint32_t frame, uint8_t color[4]) {
    const SCNCutscene_Screen* screen = NULL;
    for (uint32_t i = 0; i < cutscene->screenCount && cutscene->screens[i].frame <= frame; i++)
        screen = &cutscene->screens[i];
    if (screen == NULL)
        return false;
    // The game adds the step every frame from the one of the call (0x0C17451C), the second color at the last one
    uint32_t steps = frame - screen->frame + 1;
    for (int i = 0; i < 4; i++) {
        if (screen->frames == 0)
            color[i] = screen->from[i];
        else if (steps >= screen->frames)
            color[i] = screen->to[i];
        else
            color[i] = (uint8_t)(screen->from[i] + ((int32_t)screen->to[i] - screen->from[i]) * (int32_t)steps /
                (int32_t)screen->frames);
    }
    return color[0] != 0;
}

uint32_t SCNCutscene_ScreenEnd(const SCNCutscene* cutscene) {
    uint32_t end = 0;
    for (uint32_t i = 0; i < cutscene->screenCount; i++) {
        uint32_t last = cutscene->screens[i].frame + cutscene->screens[i].frames;
        end = last > end ? last : end;
    }
    return end;
}

bool SCNCutscene_AttachesCharacter(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->attachCount; i++) {
        if (cutscene->attaches[i].character == character && cutscene->attaches[i].parent != 0)
            return true;
    }
    return false;
}

const SCNCutscene_Reach* SCNCutscene_ReachAt(const SCNCutscene* cutscene, uint32_t character, uint32_t bone, uint32_t frame) {
    const SCNCutscene_Reach* last = NULL;
    for (uint32_t i = 0; i < cutscene->reachCount && cutscene->reaches[i].frame <= frame; i++) {
        if (cutscene->reaches[i].character == character && cutscene->reaches[i].bone == bone)
            last = &cutscene->reaches[i];
    }
    return last;
}

const SCNCutscene_Attach* SCNCutscene_AttachAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    const SCNCutscene_Attach* last = NULL;
    for (uint32_t i = 0; i < cutscene->attachCount && cutscene->attaches[i].frame <= frame; i++) {
        if (cutscene->attaches[i].character == character)
            last = &cutscene->attaches[i];
    }
    return last;
}

const SCNCutscene_Package* SCNCutscene_PackageOf(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->packageCount; i++) {
        if (cutscene->packages[i].character == character)
            return &cutscene->packages[i];
    }
    return NULL;
}

bool SCNCutscene_DisplaysCharacter(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->displayCount; i++) {
        if (cutscene->displays[i].character == character)
            return true;
    }
    return false;
}

bool SCNCutscene_ShownAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, bool* shown) {
    bool found = false, display = *shown, active = true;
    for (uint32_t i = 0; i < cutscene->displayCount && cutscene->displays[i].frame <= frame; i++) {
        const SCNCutscene_Display* d = &cutscene->displays[i];
        if (d->character != character)
            continue;
        found = true;
        if (d->active)
            active = d->on;
        else
            display = d->on;
    }
    if (found)
        *shown = display && active;
    return found;
}

bool SCNCutscene_OpacityAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float* opacity) {
    bool found = false;
    for (uint32_t i = 0; i < cutscene->fadeCount && cutscene->fades[i].frame <= frame; i++) {
        const SCNCutscene_Fade* f = &cutscene->fades[i];
        if (f->kind == SCNCUTSCENE_FADE_CHARACTER && f->target == character) {
            *opacity = f->value;
            found = true;
        }
    }
    return found;
}

bool SCNCutscene_ScaleAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float scale[3]) {
    bool found = false;
    for (uint32_t i = 0; i < cutscene->scaleCount && cutscene->scales[i].frame <= frame; i++) {
        if (cutscene->scales[i].character == character) {
            memcpy(scale, cutscene->scales[i].scale, sizeof(cutscene->scales[i].scale));
            found = true;
        }
    }
    return found;
}

bool SCNCutscene_MapAt(const SCNCutscene* cutscene, const SCNMap_Setup* setup, uint32_t frame, SCNMap_State* state) {
    if (!cutscene->mapFollowed || setup == NULL)
        return false;
    *state = cutscene->mapStart;
    for (uint32_t i = 0; i < cutscene->mapCallCount && cutscene->mapCalls[i].frame <= (int32_t)frame; i++)
        SCNMap_Apply(setup, state, &cutscene->mapCalls[i]);
    SCNMap_Advance(state, (int32_t)frame);
    return true;
}

bool SCNCutscene_MapModelAt(const SCNCutscene* cutscene, uint32_t slot, uint32_t frame, bool* shown, float* opacity) {
    bool found = false;
    for (uint32_t i = 0; i < cutscene->fadeCount && cutscene->fades[i].frame <= frame; i++) {
        const SCNCutscene_Fade* f = &cutscene->fades[i];
        if (f->kind == SCNCUTSCENE_FADE_CHARACTER || f->target != slot)
            continue;
        if (f->kind == SCNCUTSCENE_SHOW_MAP_MODEL)
            *shown = f->value != 0.0f;
        else
            *opacity = f->value;
        found = true;
    }
    return found;
}

bool SCNCutscene_MovesCharacter(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->nodeCount; i++) {
        if (cutscene->nodes[i].character == character)
            return true;
    }
    return false;
}

bool SCNCutscene_PlacesCharacter(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->placeCount; i++) {
        if (cutscene->places[i].character == character)
            return true;
    }
    return false;
}

bool SCNCutscene_PlaceAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float position[3], float angle[3]) {
    bool placed = false;
    for (uint32_t i = 0; i < cutscene->placeCount && cutscene->places[i].frame <= frame; i++) {
        const SCNCutscene_Place* p = &cutscene->places[i];
        if (p->character != character)
            continue;
        placed = true;
        bool add = (p->flags & SCNCUTSCENE_PLACE_ADD) != 0;
        for (int v = 0; v < 3; v++) {
            if (!(p->known & (1 << v)))
                continue;
            float value;
            if (p->angle)
                value = (int32_t)p->values[v] * 360.0f / 65536.0f;
            else
                memcpy(&value, &p->values[v], sizeof(value));
            float* target = p->angle ? &angle[v] : &position[v];
            *target = add ? *target + value : value;
        }
    }
    return placed;
}

bool SCNCutscene_NodeAt(const SCNCutscene* cutscene, uint32_t character, uint16_t node, uint32_t frame,
    SCNCutscene_Transform* transform) {
    bool moved = false;
    for (uint32_t i = 0; i < cutscene->nodeCount && cutscene->nodes[i].frame <= frame; i++) {
        const SCNCutscene_Node* n = &cutscene->nodes[i];
        if (n->character != character || n->node != node)
            continue;
        moved = true;
        for (int v = 0; v < 3; v++) {
            if (!(n->known & (1 << v)))
                continue;
            if (n->field == SCNCUTSCENE_ROTATION) {
                int32_t value = (int32_t)n->values[v];
                transform->rotation[v] = n->add ? transform->rotation[v] + value : value;
            } else {
                float value;
                memcpy(&value, &n->values[v], sizeof(value));
                float* target = n->field == SCNCUTSCENE_POSITION ? &transform->position[v] : &transform->scale[v];
                *target = n->add ? *target + value : value;
            }
        }
    }
    return moved;
}
