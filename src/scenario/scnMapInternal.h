#ifndef __SCNMAPINTERNAL_H__
#define __SCNMAPINTERNAL_H__

// The state of a map that its program changes (scnMap.h), shared by its files: scnMapSetup.c (what the map loads at its
// start and the contents of its packages), scnMap.c (the state: its slots, its sky, its fog, its mirror and its lights, and
// its place in the memory of the emulation), scnMapWeather.c (the levels of the weather, the rain and the snow) and
// scnMapEffects.c (the water, its foam, the sprays and the smoke)

#include <stddef.h>
#include "core/bytes.h"
#include "scenario/scnMap.h"

// The arguments of the calls

static inline bool Known(const SCNMap_Call* call, uint32_t argument) {
    return argument < call->count && (call->known & (1u << argument));
}

// count arguments from first are known
static inline bool KnownAll(const SCNMap_Call* call, uint32_t first, uint32_t count) {
    uint32_t mask = ((1u << count) - 1) << first;
    return first + count <= call->count && (call->known & mask) == mask;
}

static inline void FloatsFromBits(float* values, const uint32_t* bits, int count) {
    for (int v = 0; v < count; v++)
        values[v] = Bytes_FloatFromBits(bits[v]);
}

// A flag of the state set by an argument (0 or not), or to a value that the emulation doesn't know
static inline void SetFlag(const SCNMap_Call* call, uint32_t argument, uint8_t* set, uint8_t* on) {
    *set = Known(call, argument) ? SCNMAP_SET : SCNMAP_VARIES;
    *on = Known(call, argument) && call->values[argument] != 0;
}

// The objects that the programs create (areas of particles, waters, emitters) are in arrays of the state, each one with
// the handle that its creation returns to the program (SCNMap_Answer), 0 if the entry is free: made from the address of
// the call, so that the same call gives the same handle in every run
typedef enum {
    HANDLE_AREA = 0x8C,
    HANDLE_WATER = 0x8D,
    HANDLE_EMITTER = 0x8E,
} HandleKind;

static inline uint32_t ObjectHandle(HandleKind kind, uint32_t address) {
    return ((uint32_t)kind << 24) | (address & 0x00FFFFFFu);
}

// The index of the entry of a handle (0: the first free one) in an array of objects of stride bytes, -1 if none
static inline int HandleIndex(const uint32_t* handles, size_t stride, int count, uint32_t handle) {
    for (int i = 0; i < count; i++) {
        if (*(const uint32_t*)((const uint8_t*)handles + i * stride) == handle)
            return i;
    }
    return -1;
}

// The entry of a new object: that of the same handle, or else the first free one. A call that creates an object again
// replaces the one it created: the calls of a cutscene played before are applied again over those of the path of the
// program, which may have run them (e.g. the camera object of the cutscenes 0 to 2 of scene/01/op00, which a second copy
// would keep after its deletion, in the dojo)
static inline int NewHandleIndex(const uint32_t* handles, size_t stride, int count, uint32_t handle) {
    int index = HandleIndex(handles, stride, count, handle);
    return index >= 0 ? index : HandleIndex(handles, stride, count, 0);
}

// The entry of the object whose handle is the argument 1 of a call
static inline int CallHandleIndex(const uint32_t* handles, size_t stride, int count, const SCNMap_Call* call) {
    return Known(call, 1) && call->values[1] != 0 ? HandleIndex(handles, stride, count, call->values[1]) : -1;
}

// The first arguments of the functions above for an array of objects
#define HANDLES(objects, count) &(objects)[0].handle, sizeof((objects)[0]), count

// scnMapSetup.c

// SCROLLnn.SPR: nn, SCNMAP_SCROLL_OTHER for another file, SCNMAP_SCROLL_UNKNOWN if the name isn't known
int8_t MapSetup_ScrollOfName(const char* name);
// The string at an offset of the data of a program, empty if none
void MapSetup_DataText(const BC_Program* program, uint32_t offset, char* text, size_t size);
// A call of the program to an operation of Package on the state of the map (its first argument 0), with constant names
bool MapSetup_IsPackageCall(const SH4_Call* call, uint32_t operation, uint32_t names);

// scnMapWeather.c: the calls to Weather, RainSnow and WeatherArea

void MapWeather_WeatherCall(SCNMap_State* state, const SCNMap_Call* call);
void MapWeather_RainSnowCall(SCNMap_State* state, const SCNMap_Call* call);
void MapWeather_AreaCall(SCNMap_State* state, const SCNMap_Call* call);

// scnMapEffects.c: the calls to Water, ParticleSpray and Smoke

void MapEffects_WaterCall(SCNMap_State* state, const SCNMap_Call* call);
void MapEffects_ParticlesCall(SCNMap_State* state, const SCNMap_Call* call);
void MapEffects_SmokeCall(SCNMap_State* state, const SCNMap_Call* call);

#endif
