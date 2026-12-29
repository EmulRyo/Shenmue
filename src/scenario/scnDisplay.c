#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/bytes.h"
#include "core/text.h"
#include "formats/map/mapinfo.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnVm.h"

// The display of the slots by the calls of a path
typedef struct {
    uint32_t    set;        // Bit s: the slot s was shown or hidden
    uint32_t    shown;      // Bit s: the last call showed it
    uint32_t    computed;   // Bit s: the last call gave a value that isn't known
} SlotBits;

// The state of a path: the last display of each slot before its first yield, then after it while the screen stays
// covered, and the last state written of each door
typedef struct {
    SlotBits    first;
    SlotBits    covered;
    bool        isCovered;  // The path covered the screen with an opaque color at once, and started no fade since
    uint8_t     doors[SCNDISPLAY_DOORS / 4]; // 2 bits per door: SCNDisplay_Door
} PathSlots;

_Static_assert(sizeof(PathSlots) <= VM_PATH_SIZE, "The state of a path must fit in the path");

// Per thread (VM_MAX_THREADS), bit s: the slot s is shown or hidden on a path, or not set by one (missing)
typedef struct {
    uint32_t*   shown;
    uint32_t*   hidden;
    uint32_t*   missing;
    uint32_t    last;       // Highest thread with a path that sets a slot + 1
} ThreadSlots;

typedef struct {
    const BC_Program*       program;
    const SCNDisplay_Time*  time;
    const SCNMap_Setup*     map;
    SCNDisplay*             display;
    ThreadSlots             first;      // On the settled paths, before their first yield
    ThreadSlots             covered;    // At the end of the paths, after their first yield while the screen is covered
    int64_t                 records;    // Offset of the door records in the data, -1 if none
    uint8_t                 doorStates[SCNDISPLAY_DOORS]; // Per door: bit SCNDisplay_Door, at the end of a path
    uint32_t                unloaded[SCNMAP_PACKAGE_WORDS]; // SCNMap_FindUnloaded
    bool                    mapEnded;   // The state of the map is the one at the end of the thread of the entry point
    bool                    mapSeen;    // The first path of the thread of the entry point showed the screen, or stopped
} Context;

static void SetSlot(SlotBits* bits, const VM_Call* call) {
    uint32_t bit = 1u << call->values[0];
    bits->set |= bit;
    bits->shown &= ~bit;
    bits->computed &= ~bit;
    if (!VM_Known(call, 1))
        bits->computed |= bit;
    else if (call->values[1] != 0)
        bits->shown |= bit;
}

static void AddSlots(ThreadSlots* threads, uint32_t thread, const SlotBits* bits) {
    if (thread >= VM_MAX_THREADS)
        return;
    threads->missing[thread] |= ~bits->set;
    if (bits->set == 0)
        return;
    threads->shown[thread] |= bits->shown | bits->computed;
    threads->hidden[thread] |= (bits->set & ~bits->shown) | bits->computed;
    if (thread + 1 > threads->last)
        threads->last = thread + 1;
}

// The display of a slot by the last thread that shows or hides it. With all false, a slot that a path of that thread
// doesn't set is unset
static uint8_t ThreadSlot(const ThreadSlots* threads, uint32_t slot, bool all) {
    uint32_t bit = 1u << slot;
    for (uint32_t t = threads->last; t-- > 0;) {
        bool shown = (threads->shown[t] & bit) != 0, hidden = (threads->hidden[t] & bit) != 0;
        if (!shown && !hidden)
            continue;
        if (!all && (threads->missing[t] & bit))
            return SCNDISPLAY_UNSET;
        return shown && hidden ? SCNDISPLAY_VARIES : shown ? SCNDISPLAY_SHOWN : SCNDISPLAY_HIDDEN;
    }
    return SCNDISPLAY_UNSET;
}

static bool NewThreadSlots(ThreadSlots* threads) {
    memset(threads, 0, sizeof(*threads));
    threads->shown = calloc(VM_MAX_THREADS, sizeof(uint32_t));
    threads->hidden = calloc(VM_MAX_THREADS, sizeof(uint32_t));
    threads->missing = calloc(VM_MAX_THREADS, sizeof(uint32_t));
    return threads->shown != NULL && threads->hidden != NULL && threads->missing != NULL;
}

static void FreeThreadSlots(ThreadSlots* threads) {
    free(threads->shown);
    free(threads->hidden);
    free(threads->missing);
}

static SCNDisplay_Door PathDoor(const PathSlots* slots, uint32_t door) {
    return (SCNDisplay_Door)((slots->doors[door / 4] >> (door % 4 * 2)) & 3);
}

static void SetPathDoor(PathSlots* slots, uint32_t door, SCNDisplay_Door state) {
    slots->doors[door / 4] = (uint8_t)((slots->doors[door / 4] & ~(3 << (door % 4 * 2))) | (state << (door % 4 * 2)));
}

// ArrayAccess on the door records: reads and writes the words in the memory of the path, and keeps the state written
static void AccessRecords(Context* c, const VM_Call* call, uint8_t* path, VM_Memory* memory, VM_Answer* answer) {
    if (c->records < 0 || call->count < 3 || (call->known & 7) != 7 || VM_DataOffset(c->program, call->values[0]) != c->records)
        return;
    uint32_t operation = call->values[1], index = call->values[2], address = call->values[0] + index * 4;
    uint8_t bytes[4];
    uint32_t known = 0;
    if (index >= c->display->doorCount * (MAPINFO_DOOR_RECORD_SIZE / 4))
        return;
    if (operation == SCNDISPLAY_READ_WORD) {
        if (VM_ReadMemory(memory, address, 4, bytes, &known) && known == 0xF)
            *answer = (VM_Answer) { .known = true, .value = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
                (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24 };
    } else if (operation == SCNDISPLAY_WRITE_WORD && call->count >= 4) {
        bool valueKnown = (call->known & 8) != 0;
        uint32_t value = call->values[3];
        for (int i = 0; i < 4; i++)
            bytes[i] = (uint8_t)(value >> (i * 8));
        VM_WriteMemory(memory, address, 4, bytes, valueKnown ? 0xF : 0);
        if (index % (MAPINFO_DOOR_RECORD_SIZE / 4) == MAPINFO_DOOR_STATE_WORD) {
            PathSlots slots;
            memcpy(&slots, path, sizeof(slots));
            SetPathDoor(&slots, index / (MAPINFO_DOOR_RECORD_SIZE / 4), !valueKnown ? SCNDISPLAY_DOOR_VARIES :
                (value & MAPINFO_DOOR_OPEN) ? SCNDISPLAY_DOOR_OPEN : SCNDISPLAY_DOOR_CLOSED);
            memcpy(path, &slots, sizeof(slots));
            c->display->doorWrites++;
        }
    }
}

static void AddPackage(SCNDisplay* display, const char* name) {
    if (name[0] == '\0' || SCNDisplay_Loads(display, name) || display->packageCount == SCNDISPLAY_PACKAGES)
        return;
    snprintf(display->packages[display->packageCount++], SCNDISPLAY_NAME_SIZE, "%s", name);
}

// The slots that the models of the packages take the first time they are loaded, and the first scroll shown
static void NoteState(const SCNMap_Setup* map, const SCNMap_State* state, SCNDisplay* display) {
    for (int s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t package = state->slotPackages[s];
        if (package < map->packageCount && package < SCNMAP_PACKAGES && state->slotModels[s] < SCNMAP_SLOTS &&
            display->modelSlots[package][state->slotModels[s]] < 0)
            display->modelSlots[package][state->slotModels[s]] = (int8_t)s;
    }
    if (display->firstScroll == SCNMAP_SCROLL_UNKNOWN && (state->scroll >= 0 || state->scroll == SCNMAP_SCROLL_WEATHER))
        display->firstScroll = state->scroll;
    display->weatherLater |= state->weather == SCNMAP_SET && state->weatherOn;
    for (int t = 0; t < SCNMAP_VOLUMES; t++) {
        if (display->volumeTables[t].count == 0 && state->tables[t].count > 0)
            display->volumeTables[t] = state->tables[t];
        if (display->volumes[t].set != SCNMAP_SET && state->volumes[t].set == SCNMAP_SET)
            display->volumes[t] = state->volumes[t];
    }
}

static uint32_t WordAt(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

const SCNDisplay_Walk* SCNDisplay_FindWalk(const SCNDisplay* display, uint32_t character) {
    for (uint32_t i = 0; i < display->walkCount; i++) {
        if (display->walks[i].character == character)
            return &display->walks[i];
    }
    return NULL;
}

static bool IsConstantArgument(const SH4_Call* call, uint32_t index) {
    return index < call->argumentCount && call->arguments[index].kind == SH4_VALUE_CONSTANT;
}

// The paths given to the characters by the calls with constant arguments, the first one of each character, with the
// points of its list in the data up to its end (a point of another type than the next one). Read from the calls
// rather than from the emulation, whose limits may leave the threads that give them unrun (e.g. the thread of the
// carps of scene/01/op00, started after the packages of op99.afs are loaded)
static void ReadWalks(const BC_Program* program, SCNDisplay* display) {
    const SCN_Header* header = &program->scn->header;
    if (header->end <= header->dataStart || header->end > header->size)
        return;
    const uint8_t* data = program->scn->data + header->dataStart;
    uint32_t size = header->end - header->dataStart;
    for (uint32_t c = 0; c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_LINE_WALK || !IsConstantArgument(call, 0) ||
            call->arguments[0].value != SCNDISPLAY_WALK_START || !IsConstantArgument(call, 1) || call->argumentCount < 3 ||
            call->arguments[2].kind != SH4_VALUE_DATA || display->walkCount >= SCNDISPLAY_WALKS ||
            SCNDisplay_FindWalk(display, call->arguments[1].value) != NULL)
            continue;
        SCNDisplay_Walk path = { call->arguments[1].value, 0, { { 0 } }, false, 0.0f };
        bool ended = false;
        for (uint32_t i = 0, offset = call->arguments[2].value; i <= SCNDISPLAY_WALK_POINTS && offset + 4 <= size;
            i++, offset += SCNDISPLAY_WALK_POINT_SIZE) {
            uint32_t type = (uint32_t)data[offset + 2] | (uint32_t)data[offset + 3] << 8;
            if (type != SCNDISPLAY_WALK_NEXT) {
                path.loops = type == SCNDISPLAY_WALK_LOOP;
                ended = type == SCNDISPLAY_WALK_LOOP || type == SCNDISPLAY_WALK_STOP;
                break;
            }
            if (i == SCNDISPLAY_WALK_POINTS || offset + SCNDISPLAY_WALK_POINT_SIZE > size)
                break;
            for (int v = 0; v < 3; v++)
                path.points[i][v] = Bytes_FloatFromBits(WordAt(data + offset + 4 + v * 4));
            path.pointCount++;
        }
        if (ended && path.pointCount > 0)
            display->walks[display->walkCount++] = path;
    }
    for (uint32_t c = 0; c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        if (call->kind != SH4_CALL_GAME || call->id != SCNGAME_LINE_WALK || !IsConstantArgument(call, 0) ||
            call->arguments[0].value != SCNDISPLAY_WALK_SPEED || !IsConstantArgument(call, 1) || !IsConstantArgument(call, 2))
            continue;
        SCNDisplay_Walk* walk = (SCNDisplay_Walk*)SCNDisplay_FindWalk(display, call->arguments[1].value);
        if (walk != NULL && walk->speed == 0.0f)
            walk->speed = Bytes_FloatFromBits(call->arguments[2].value);
    }
}

static void Water(Context* c, const VM_Call* call, const VM_Memory* memory) {
    SCNDisplay_Water* water = &c->display->water;
    if (!VM_Known(call, 0))
        return;
    if (call->values[0] == SCNDISPLAY_WATER_CREATE && !water->present && call->count >= 8 && (call->known & 0x7E) == 0x7E) {
        uint8_t bytes[12];
        uint32_t known = 0;
        if (!VM_ReadMemory(memory, call->values[1], sizeof(bytes), bytes, &known) || known != 0xFFF)
            return;
        char folder[SCNDISPLAY_WATER_NAME], name[SCNDISPLAY_WATER_NAME];
        SCNMap_WaterDefaults(water);
        water->scale = Bytes_FloatFromBits(call->values[6]);
        for (int v = 0; v < 3; v++)
            water->position[v] = Bytes_FloatFromBits(WordAt(bytes + v * 4));
        VM_DataString(c->program, call->values[2], folder, sizeof(folder));
        VM_DataString(c->program, call->values[3], name, sizeof(name));
        snprintf(water->texture, sizeof(water->texture), "%s/%s", folder, name);
        VM_DataString(c->program, call->values[4], folder, sizeof(folder));
        VM_DataString(c->program, call->values[5], name, sizeof(name));
        snprintf(water->model, sizeof(water->model), "%s/%s", folder, name);
    } else if (call->values[0] == SCNMAP_WATER_SPEED_FILE && water->present && call->count >= 4 && (call->known & 0xC) == 0xC) {
        char folder[SCNDISPLAY_WATER_NAME], name[SCNDISPLAY_WATER_NAME];
        VM_DataString(c->program, call->values[2], folder, sizeof(folder));
        VM_DataString(c->program, call->values[3], name, sizeof(name));
        snprintf(water->speedFile, sizeof(water->speedFile), "%s/%s", folder, name);
    } else if (water->present) {
        SCNMap_WaterOperation(water, call->values, call->count, call->known);
    }
}

static void NoteMap(Context* c, VM_Memory* memory) {
    SCNMap_State state;
    SCNMap_Load(c->map, memory, &state);
    NoteState(c->map, &state, c->display);
}

// The thread of the entry point that covers the screen goes on loading its map after its first frame, and often doesn't
// get to its end: it plays the events of the map (scene/01/jd00 loads its ground MAPN then) or the whole map
// (scene/03/mend loads all its models then). Then loadedMap has the packages loaded by its first path until it stops
// covering the screen, or before its first cutscene. The models that were already there stay as they were: the path
// changes them for an event (scene/03/mfsy shows its slot 16 for RYUSATSU), nor does it have the packages loaded for an
// event (SCNMap_FindUnloaded). The threads are run one after the other, the
// first one before
static void CoveredMap(Context* c, const VM_Call* call, bool yielded, const uint8_t* path, VM_Memory* memory) {
    if (c->mapSeen || !yielded)
        return;
    PathSlots slots;
    memcpy(&slots, path, sizeof(slots));
    if (!slots.isCovered || (call->id == SCNGAME_CUTSCENE && VM_Known(call, 0) && (int32_t)call->values[0] >= 0)) {
        c->mapSeen = true;
        return;
    }
    SCNMap_State state;
    SCNMap_Load(c->map, memory, &state);
    for (int w = 0; w < SCNMAP_PACKAGE_WORDS; w++)
        state.loaded[w] &= ~c->unloaded[w];
    c->display->loadedMap = c->display->map;
    SCNMap_AddPackages(&state, &c->display->loadedMap);
}

// The clock: hour, minute, 1 if set (else 0), 1 if the path has asked for the date (else 0)
static void ReadClock(VM_Memory* memory, uint8_t clock[SCNDISPLAY_CLOCK_SIZE]) {
    uint32_t known = 0;
    if (!VM_ReadMemory(memory, VM_GAME_BASE + SCNDISPLAY_CLOCK_OFFSET, SCNDISPLAY_CLOCK_SIZE, clock, &known) ||
        (known & 0xF) != 0xF)
        memset(clock, 0, SCNDISPLAY_CLOCK_SIZE);
}

static void WriteClock(VM_Memory* memory, const uint8_t clock[SCNDISPLAY_CLOCK_SIZE]) {
    VM_WriteMemory(memory, VM_GAME_BASE + SCNDISPLAY_CLOCK_OFFSET, SCNDISPLAY_CLOCK_SIZE, clock, 0xF);
}

void SCNDisplay_SetClock(VM_Memory* memory, int minutes) {
    uint8_t clock[SCNDISPLAY_CLOCK_SIZE];
    ReadClock(memory, clock);
    clock[0] = (uint8_t)(minutes / 60 % 24);
    clock[1] = (uint8_t)(minutes % 60);
    clock[2] = 1;
    WriteClock(memory, clock);
}

int SCNDisplay_SnapshotClock(const VM_Snapshot* snapshot, bool* asked) {
    uint8_t clock[SCNDISPLAY_CLOCK_SIZE];
    uint32_t known = 0;
    if (!VM_ReadSnapshotGame(snapshot, VM_GAME_BASE + SCNDISPLAY_CLOCK_OFFSET, SCNDISPLAY_CLOCK_SIZE, clock, &known) ||
        (known & 0xF) != 0xF)
        memset(clock, 0, sizeof(clock));
    if (asked != NULL)
        *asked = clock[3] != 0;
    return clock[2] != 0 ? clock[0] * 60 + clock[1] : -1;
}

bool SCNDisplay_AnswerTime(const SCNDisplay_Time* time, VM_Memory* memory, const VM_Call* call, VM_Answer* answer) {
    // The hour and the minute that the program sets: those of the clock until it sets them again; a value that the
    // emulation doesn't know (e.g. 20 minutes later than an hour not known) leaves the clock unset
    if (call->id == SCNGAME_SET_DATE && VM_Known(call, 0) && memory != NULL) {
        uint8_t clock[SCNDISPLAY_CLOCK_SIZE], date[7];
        uint32_t known = 0;
        ReadClock(memory, clock);
        bool set = VM_ReadMemory(memory, call->values[0], sizeof(date), date, &known) && (known & 0x30) == 0x30 &&
            date[4] < 24 && date[5] < 60;
        clock[0] = set ? date[4] : 0;
        clock[1] = set ? date[5] : 0;
        clock[2] = set;
        WriteClock(memory, clock);
        return false;
    }
    if (call->id == SCNGAME_GET_DATE && VM_Known(call, 0)) {
        uint8_t clock[SCNDISPLAY_CLOCK_SIZE] = { 0 };
        if (memory != NULL) {
            ReadClock(memory, clock);
            clock[3] = 1;
            WriteClock(memory, clock);
        }
        if (time == NULL && !clock[2])
            return false;
        const uint8_t bytes[7] = { time != NULL ? (uint8_t)(time->year - 1900) : 0, time != NULL ? (uint8_t)time->month : 0,
            time != NULL ? (uint8_t)time->day : 0, 0, clock[2] ? clock[0] : (uint8_t)time->hour,
            clock[2] ? clock[1] : (uint8_t)time->minute, 0 };
        answer->address = call->values[0];
        answer->size = sizeof(bytes);
        memcpy(answer->bytes, bytes, sizeof(bytes));
        // The day of the week isn't given
        answer->knownBytes = time != NULL ? 0x77 : 0x30;
        return true;
    }
    if (time == NULL)
        return false;
    if (call->id == SCNGAME_WEATHER && VM_Known(call, 0) && VM_Known(call, 1) && call->values[0] == SCNDISPLAY_EVENTS_OP &&
        call->values[1] <= 5) {
        uint32_t n = call->values[1];
        answer->known = true;
        answer->value = n == 0 ? time->events : n == 1 ? time->events == 0 : (time->events >> (n - 2)) & 1;
        return true;
    }
    return false;
}

static void OnCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory,
    VM_Answer* answer) {
    Context* c = context;
    switch (call->id) {
    case SCNGAME_SET_DATE:
        SCNDisplay_AnswerTime(c->time, memory, call, answer);
        break;
    case SCNGAME_GET_DATE:
        if (SCNDisplay_AnswerTime(c->time, memory, call, answer))
            c->display->dateQueries++;
        break;
    case SCNGAME_WEATHER:
        if (SCNDisplay_AnswerTime(c->time, memory, call, answer))
            c->display->eventQueries++;
        break;
    case SCNGAME_MAP_DISPLAY:
        if (VM_Known(call, 0) && call->values[0] < SCNDISPLAY_SLOTS) {
            PathSlots slots;
            memcpy(&slots, path, sizeof(slots));
            if (!yielded || slots.isCovered) {
                SetSlot(yielded ? &slots.covered : &slots.first, call);
                memcpy(path, &slots, sizeof(slots));
                c->display->slotCalls++;
            }
        }
        break;
    case SCNGAME_SCREEN_FADE:
    case SCNGAME_SCREEN_FADE_KEPT:
        // The map isn't seen while the screen is covered: a fade of 0 frames keeps its first color (0x0C1745B8), and
        // a program that covers the screen with it often goes on setting up its map after a frame, before it fades the
        // screen in (e.g. scene/02/ms08 hides MAP.MT5 and MAP01.MT5 then)
        if (VM_Known(call, 0) && (int32_t)call->values[0] >= 0) {
            PathSlots slots;
            memcpy(&slots, path, sizeof(slots));
            uint32_t alpha = call->id == SCNGAME_SCREEN_FADE_KEPT ? 2 : 1;
            slots.isCovered = call->values[0] == 0 && VM_Known(call, alpha) && call->values[alpha] == 255;
            memcpy(path, &slots, sizeof(slots));
        }
        break;
    case SCNGAME_PACKAGE:
        // As at the start of the map: no package of the program is loaded, and a load is accepted and finishes at once
        // (the programs wait for it in loops), so that the branches of the loads follow only one way
        if (VM_Known(call, 0) && VM_Known(call, 1) && call->values[0] == 0) {
            if (call->values[1] == 0 && VM_Known(call, 3)) {
                char name[SCNDISPLAY_NAME_SIZE];
                VM_DataString(c->program, call->values[3], name, sizeof(name));
                AddPackage(c->display, name);
                *answer = (VM_Answer) { .known = true, .value = 1 };
            } else if (call->values[1] == 2 || call->values[1] == 5)
                *answer = (VM_Answer) { .known = true, .value = 0 };
        }
        break;
    case SCNGAME_ARRAY_ACCESS:
        AccessRecords(c, call, path, memory, answer);
        break;
    case SCNGAME_ARRIVAL_POINT:
        if (c->time->hasArrival)
            *answer = (VM_Answer) { .known = true, .value = c->time->arrival };
        break;
    case SCNGAME_WATER:
        Water(c, call, memory);
        break;
    case SCNGAME_LIGHTS_RESET:
        c->display->sunLight |= VM_Known(call, 0) && call->values[0] == SCNMAP_LIGHTS_SUN;
        break;
    default:
        break;
    }
    if (c->map != NULL) {
        SCNMap_Answer(call, answer);
        SCNMap_Call mapCall;
        if (SCNMap_Run(c->map, c->program, call, memory, INT32_MIN, &mapCall) &&
            (call->id == SCNGAME_PACKAGE || call->id == SCNGAME_SCROLL || call->id == SCNGAME_SKY_WEATHER ||
            call->id == SCNGAME_WEATHER_ENABLE || call->id == SCNGAME_RAIN_SNOW))
            NoteMap(c, memory);
        CoveredMap(c, call, yielded, path, memory);
    }
}

// The state of the map at the first frame of the thread of the entry point: that of its first path. The thread often
// goes on loading the map after it (e.g. scene/01/ju00 waits for the fade of the screen, then loads its ground MAPN and
// starts the thread that plays its cutscenes), so when the thread ends, the state at its end (OnEnded) replaces it
static void SettleMap(Context* c, VM_Memory* memory) {
    SCNDisplay* display = c->display;
    if (display->mapFollowed)
        return;
    display->mapFollowed = true;
    SCNMap_Load(c->map, memory, &display->map);
    display->loadedMap = display->map;
}

static void OnSettled(void* context, uint32_t thread, const uint8_t* path, VM_Memory* memory) {
    Context* c = context;
    if (thread == 0 && c->map != NULL)
        SettleMap(c, memory);
    if (thread >= VM_MAX_THREADS)
        return;
    PathSlots slots;
    memcpy(&slots, path, sizeof(slots));
    AddSlots(&c->first, thread, &slots.first);
}

// The doors are opened and closed after the first frame, and only those of the area of the map where Ryo is (e.g.
// scene/01/d000 checks the hours every minute, by areas): the state of a door is the one at the end of the paths, open
// if a path opens it (the paths of the other areas leave it as it starts, closed)
static void OnEnded(void* context, uint32_t thread, const uint8_t* path, bool returned, VM_Memory* memory) {
    Context* c = context;
    c->mapSeen = true;
    if (thread == 0 && returned && c->map != NULL && !c->mapEnded) {
        c->mapEnded = true;
        c->display->mapFollowed = true;
        SCNMap_Load(c->map, memory, &c->display->map);
        c->display->loadedMap = c->display->map;
    }
    PathSlots slots;
    memcpy(&slots, path, sizeof(slots));
    AddSlots(&c->covered, thread, &slots.covered);
    for (uint32_t d = 0; d < c->display->doorCount; d++)
        c->doorStates[d] |= (uint8_t)(1 << PathDoor(&slots, d));
}

bool SCNDisplay_Run(const BC_Program* program, const SCNDisplay_Time* time, const SCNMap_Setup* map, SCNDisplay* display) {
    memset(display, 0, sizeof(*display));
    display->time = *time;
    memset(display->modelSlots, -1, sizeof(display->modelSlots));
    display->firstScroll = SCNMAP_SCROLL_UNKNOWN;
    // The models and the scroll of the start of the map, before the program
    if (map != NULL) {
        SCNMap_State start;
        SCNMap_Init(map, &start);
        start.scroll = SCNMAP_SCROLL_UNKNOWN;
        NoteState(map, &start, display);
    }
    Context context = { program, time, map, display };
    context.records = -1;
    if (map != NULL)
        SCNMap_FindUnloaded(map, program, context.unloaded);
    bool ok = NewThreadSlots(&context.first) && NewThreadSlots(&context.covered);
    const SCN_Program* scn = program->scn;
    MAPINFO_DoorTable doors;
    if (MAPINFO_FindDoorTable(scn->data, scn->header.size, &doors) && doors.recordCount > 0 &&
        doors.recordsOffset >= scn->header.dataStart) {
        context.records = doors.recordsOffset - scn->header.dataStart;
        display->doorCount = doors.recordCount < SCNDISPLAY_DOORS ? doors.recordCount : SCNDISPLAY_DOORS;
    }
    VM_Environment environment = { &context, OnCall, OnSettled, .ended = OnEnded };
    VM_Result result;
    ok = ok && VM_RunEnvironment(program, &environment, &result);
    if (ok) {
        display->threads = result.threads;
        display->skipped = result.skipped;
        display->truncated = result.truncated;
        VM_Free(&result);
        // The last thread that shows or hides each slot at its first frame. A slot that none sets then: as the paths of
        // the last thread that sets it while the screen is covered all leave it (the other paths of the program, such as
        // those of the events played with the screen covered, don't change it at the start)
        for (uint32_t s = 0; s < SCNDISPLAY_SLOTS; s++) {
            display->slots[s] = ThreadSlot(&context.first, s, true);
            if (display->slots[s] == SCNDISPLAY_UNSET)
                display->slots[s] = ThreadSlot(&context.covered, s, false);
        }
        for (uint32_t d = 0; d < display->doorCount; d++) {
            uint8_t states = context.doorStates[d];
            display->doors[d] = (states & (1 << SCNDISPLAY_DOOR_OPEN)) ? SCNDISPLAY_DOOR_OPEN :
                (states & (1 << SCNDISPLAY_DOOR_VARIES)) ? SCNDISPLAY_DOOR_VARIES :
                (states & (1 << SCNDISPLAY_DOOR_CLOSED)) ? SCNDISPLAY_DOOR_CLOSED : SCNDISPLAY_DOOR_UNSET;
        }
    }
    FreeThreadSlots(&context.first);
    FreeThreadSlots(&context.covered);
    ReadWalks(program, display);
    return ok;
}

bool SCNDisplay_Loads(const SCNDisplay* display, const char* package) {
    for (uint32_t i = 0; i < display->packageCount; i++) {
        if (Text_EqualsIgnoreCase(display->packages[i], package))
            return true;
    }
    return false;
}

int SCNDisplay_SlotOfFile(const char* name) {
    const char* base = name;
    for (const char* p = name; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\')
            base = p + 1;
    }
    if (toupper((unsigned char)base[0]) != 'M' || toupper((unsigned char)base[1]) != 'A' || toupper((unsigned char)base[2]) != 'P')
        return -1;
    const char* p = base + 3;
    int slot = 0, digits = 0;
    for (; isdigit((unsigned char)*p) && digits < 3; p++, digits++)
        slot = slot * 10 + (*p - '0');
    if (*p != '.' || toupper((unsigned char)p[1]) != 'M' || toupper((unsigned char)p[2]) != 'T' || p[3] != '5' || p[4] != '\0')
        return -1;
    return slot < SCNDISPLAY_SLOTS ? slot : -1;
}

#define MAP_CHANGES 256

typedef struct {
    SCNDisplay_MapChange    changes[MAP_CHANGES];
    uint32_t                count;
} MapChanges;

static void OnMapChangeCall(void* context, const VM_Call* call, bool yielded, uint8_t* path, VM_Memory* memory,
    VM_Answer* answer) {
    (void)yielded;
    (void)path;
    MapChanges* c = context;
    if (call->id == SCNGAME_SET_DATE || call->id == SCNGAME_GET_DATE) {
        SCNDisplay_AnswerTime(NULL, memory, call, answer);
        return;
    }
    if (call->id != SCNGAME_MAP_CHANGE || !VM_Known(call, 1))
        return;
    uint8_t clock[SCNDISPLAY_CLOCK_SIZE];
    ReadClock(memory, clock);
    SCNDisplay_MapChange change = { call->values[1], clock[2] ? clock[0] * 60 + clock[1] : -1 };
    for (uint32_t i = 0; i < c->count; i++) {
        if (c->changes[i].map == change.map && c->changes[i].minutes == change.minutes)
            return;
    }
    if (c->count < MAP_CHANGES)
        c->changes[c->count++] = change;
}

#define MAP_CHANGE_WAITS 64     // Of a path from a function (the loops that wait for the player give way)

bool SCNDisplay_MapChanges(const BC_Program* program, SCNDisplay_MapChange** changes, uint32_t* count) {
    *changes = NULL;
    *count = 0;
    MapChanges* context = calloc(1, sizeof(MapChanges));
    // The functions that change the map (e.g. func(kind, map, point) of scene/03/mfsy), and those that call them: the
    // events, which the emulation from the entry point doesn't get to, give them the map and set the hour before
    bool* changers = calloc(program->functionCount + 1, sizeof(bool));
    bool* starts = calloc(program->functionCount + 1, sizeof(bool));
    bool ok = context != NULL && changers != NULL && starts != NULL;
    for (uint32_t c = 0; ok && c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        int function = BC_FunctionAt(program, call->address);
        if (function >= 0 && call->kind == SH4_CALL_GAME && call->id == SCNGAME_MAP_CHANGE)
            changers[function] = starts[function] = true;
    }
    for (uint32_t c = 0; ok && c < program->callCount; c++) {
        const SH4_Call* call = &program->calls[c];
        int function = BC_FunctionAt(program, call->address);
        int target = call->kind == SH4_CALL_LOCAL ? BC_FunctionAt(program, call->target) : -1;
        if (function >= 0 && target >= 0 && program->functions[target] == call->target && changers[target])
            starts[function] = true;
    }
    VM_Environment environment = { context, OnMapChangeCall };
    VM_Result result;
    ok = ok && VM_RunEnvironment(program, &environment, &result);
    if (ok)
        VM_Free(&result);
    environment.maxWaits = MAP_CHANGE_WAITS;
    for (uint32_t f = 0; ok && f < program->functionCount; f++) {
        if (!starts[f])
            continue;
        ok = VM_RunFrom(program, program->functions[f], &environment, &result);
        if (ok)
            VM_Free(&result);
    }
    free(changers);
    free(starts);
    if (ok) {
        *changes = malloc((context->count + 1) * sizeof(SCNDisplay_MapChange));
        ok = *changes != NULL;
    }
    if (ok) {
        memcpy(*changes, context->changes, context->count * sizeof(SCNDisplay_MapChange));
        *count = context->count;
    }
    free(context);
    return ok;
}
