#include "scenario/scnMapInternal.h"

// A level goes in frames from where the previous change takes it to the curve of the date or to a value
static void SetLevel(SCNMap_State* state, SCNMap_LevelKind kind, const SCNMap_Call* call, bool toCurve, float value,
    bool known, int32_t frames) {
    SCNMap_Level* level = &state->levels[kind];
    bool fromCurve = level->set == SCNMAP_UNSET || level->toCurve;
    float from = level->to;
    *level = (SCNMap_Level) { known ? SCNMAP_SET : SCNMAP_VARIES, fromCurve, toCurve, 0, from,
        value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value, call->frame, frames < 0 ? 0 : frames };
}

// An override of 0x176 13 of a level, or its end (back to the curve of the date)
static void OverrideLevel(SCNMap_State* state, SCNMap_LevelKind kind, const SCNMap_Call* call, bool back, float value,
    bool known, int32_t frames) {
    SetLevel(state, kind, call, back, value, known, frames);
    if (back)
        state->levelsOverridden &= (uint8_t)~(1u << kind);
    else
        state->levelsOverridden |= (uint8_t)(1u << kind);
}

// Weather (0x176): operation 1 makes the levels follow the date of the game (argument 0: they take at once the curves at
// the date, 0x0C1BC556) or stop following it (1); 2 makes them go in frames to the curves (0x0C1BC640, the rain without
// the ripples); 13 (kind, back, frames, value) overrides one (0x0C1BBDB2): 0 the clouds, 1 the rain and the ripples, 2 the
// snowfall, 3 the rain and the snowfall, to the value or, with back, to the curve. While a level is overridden, the
// module sets it again every frame to the value of the override (0x0C1BC836, flags at 0x0C228020), so that following the
// date does not change it: d000 removes the rain (13, 1, 0, 1, 0) just before following the date again
void MapWeather_WeatherCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == 1 && Known(call, 1) && call->values[1] <= 1) {
        // Stop following it: the levels stay as they are. The two programs that call it, op00 (the prologue, played when
        // the game starts) and msbs, call it at their start, where the levels are still those of the start of the game, 0
        bool follow = call->values[1] == 0;
        for (int l = 0; l < SCNMAP_LEVELS; l++) {
            if (state->levelsOverridden & (1u << l))
                continue;
            if (follow)
                state->levels[l] = (SCNMap_Level) { 0 };
            else if (state->levels[l].set == SCNMAP_UNSET)
                state->levels[l] = (SCNMap_Level) { SCNMAP_SET, 0, 0, 0, 0.0f, 0.0f, call->frame, 0 };
        }
    } else if (call->values[0] == 2 && Known(call, 1) && call->values[1] == 0) {
        int32_t frames = Known(call, 2) ? (int32_t)call->values[2] : 0;
        static const SCNMap_LevelKind kinds[] = { SCNMAP_CLOUDS, SCNMAP_RAIN, SCNMAP_SNOW };
        for (int k = 0; k < 3; k++) {
            if ((state->levelsOverridden & (1u << kinds[k])) == 0)
                SetLevel(state, kinds[k], call, true, 0.0f, true, frames);
        }
    } else if (call->values[0] == 13 && Known(call, 1) && call->values[1] <= 3) {
        bool back = Known(call, 2) && call->values[2] != 0;
        bool known = Known(call, 2) && (back || Known(call, 4));
        int32_t frames = Known(call, 3) ? (int32_t)call->values[3] : 0;
        float value = Known(call, 4) ? Bytes_FloatFromBits(call->values[4]) : 0.0f;
        uint32_t kind = call->values[1];
        if (kind == 0)
            OverrideLevel(state, SCNMAP_CLOUDS, call, back, value, known, frames);
        if (kind == 1 || kind == 3) {
            OverrideLevel(state, SCNMAP_RAIN, call, back, value, known, frames);
            OverrideLevel(state, SCNMAP_RIPPLES, call, back, value, known, frames);
        }
        if (kind == 2 || kind == 3)
            OverrideLevel(state, SCNMAP_SNOW, call, back, value, known, frames);
    }
}

// The operations of RainSnow on the layers of a kind of particles: 0 / 1 add / remove the layers, 2 sets the level at
// once, 3 in frames, 5 the color, 7 the size
static void LayerOperation(SCNMap_State* state, const SCNMap_Call* call, SCNMap_ParticleKind particle, uint32_t operation) {
    static const SCNMap_LevelKind levels[] = { SCNMAP_RAIN, SCNMAP_SNOW, SCNMAP_RIPPLES };
    uint8_t bit = (uint8_t)(1u << particle);
    bool known = Known(call, 1);
    float value = known ? Bytes_FloatFromBits(call->values[1]) : 0.0f;
    switch (operation) {
    case 0:
        // Added to every object in the module, with a density (0x0C1BD320)
        state->particlesRemoved &= (uint8_t)~bit;
        for (int a = 0; a < SCNMAP_AREAS; a++) {
            if (state->areas[a].handle != 0)
                state->areas[a].layers |= bit;
        }
        if (known) {
            state->densitySet |= bit;
            state->densities[particle] = value;
        }
        break;
    case 1:
        state->particlesRemoved |= bit;
        for (int a = 0; a < SCNMAP_AREAS; a++)
            state->areas[a].layers &= (uint8_t)~bit;
        break;
    case 2:
    case 3:
        // An override sets the level again at the next frame
        if ((state->levelsOverridden & (1u << levels[particle])) == 0) {
            int32_t frames = operation == 3 && Known(call, 2) ? (int32_t)call->values[2] : 0;
            SetLevel(state, levels[particle], call, false, value, known, frames);
        }
        break;
    case 5:
        if (known) {
            state->colorSet |= bit;
            state->colors[particle] = call->values[1];
        }
        break;
    case 7:
        if (known) {
            state->sizeSet |= bit;
            state->sizes[particle][0] = value;
            state->sizes[particle][1] = Known(call, 2) ? Bytes_FloatFromBits(call->values[2]) : 0.0f;
        }
        break;
    default:
        break;
    }
}

// The operations of RainSnow on a table of volumes: 0 sets it, 1 deletes it, 2 enables it, 3 enables an entry
static void VolumeTableOperation(SCNMap_VolumeTable* table, const SCNMap_Call* call, uint32_t operation) {
    switch (operation) {
    case 0:
        *table = (SCNMap_VolumeTable) { 0 };
        if (KnownAll(call, 1, 2) && call->values[2] > 0) {
            table->address = call->values[1];
            table->count = (uint16_t)(call->values[2] < SCNMAP_VOLUME_ENTRIES ? call->values[2] : SCNMAP_VOLUME_ENTRIES);
            table->enabled = 1;
        }
        break;
    case 1:
        *table = (SCNMap_VolumeTable) { 0 };
        break;
    case 2:
        table->enabled = !Known(call, 1) || call->values[1] != 0;
        break;
    case 3:
        if (Known(call, 1) && call->values[1] < SCNMAP_VOLUME_ENTRIES) {
            uint32_t e = call->values[1];
            if (Known(call, 2) && call->values[2] == 0)
                table->disabled[e / 32] |= 1u << (e % 32);
            else
                table->disabled[e / 32] &= ~(1u << (e % 32));
        }
        break;
    default:
        break;
    }
}

// RainSnow (0x179, handler 0x0C173638): the operations of the rain (2 to 9), those of the snowfall 9 after them (11 to 18)
// and those of the ripples 18 after them (20 to 27); 36 / 37 the velocity and its random part of the rain / the snowfall;
// 38 / 43 a volume without particles, 39 / 44 a table of them (40 / 45 deletes it, 41 / 46 enables it, 42 / 47 an entry)
void MapWeather_RainSnowCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    uint32_t op = call->values[0];
    if (op >= 2 && op <= 27)
        LayerOperation(state, call, (SCNMap_ParticleKind)((op - 2) / 9), (op - 2) % 9);
    else if ((op == 36 || op == 37) && KnownAll(call, 1, 6)) {
        int p = op == 36 ? 0 : 1;
        state->motionSet |= (uint8_t)(1u << p);
        FloatsFromBits(state->velocities[p], call->values + 1, 3);
        FloatsFromBits(state->randomVelocities[p], call->values + 4, 3);
    } else if (op == 38 || op == 43) {
        SCNMap_Volume* volume = &state->volumes[op == 38 ? 0 : 1];
        volume->set = KnownAll(call, 1, 10) ? SCNMAP_SET : SCNMAP_VARIES;
        FloatsFromBits(volume->points, call->values + 1, 8);
        volume->bottom = Bytes_FloatFromBits(call->values[9]);
        volume->top = Bytes_FloatFromBits(call->values[10]);
    } else if (op >= 39 && op <= 42)
        VolumeTableOperation(&state->tables[0], call, op - 39);
    else if (op >= 44 && op <= 47)
        VolumeTableOperation(&state->tables[1], call, op - 44);
}

// WeatherArea (0x178, handler 0x0C173504): 1 and 8 create an object of the particles around the camera (0x0C1C3398,
// 0x0C1C33C4), 6 one in a fixed box (objects GBLS, 0x0C1C0704: center and full sides), 7 deletes one; 9 deletes the
// first object (0x0C1BDCC0), 10 takes it out of the module (0x0C1BDD4E), 11 puts it back if it is out (0x0C1BDD10), which
// adds the three layers with their default densities to every object (0x0C1BC322). The new objects have no layer
void MapWeather_AreaCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    switch (call->values[0]) {
    case 1:
    case 6:
    case 8: {
        bool box = call->values[0] == 6;
        if (box && !KnownAll(call, 1, 6))
            return;
        uint32_t handle = ObjectHandle(HANDLE_AREA, call->address);
        int index = NewHandleIndex(HANDLES(state->areas, SCNMAP_AREAS), handle);
        if (index < 0)
            break;
        SCNMap_Area* area = &state->areas[index];
        *area = (SCNMap_Area) { .handle = handle, .box = box };
        if (box) {
            FloatsFromBits(area->center, call->values + 1, 3);
            FloatsFromBits(area->size, call->values + 4, 3);
        }
        break;
    }
    case 7: {
        int index = CallHandleIndex(HANDLES(state->areas, SCNMAP_AREAS), call);
        if (index >= 0)
            state->areas[index] = (SCNMap_Area) { 0 };
        break;
    }
    case 9:
    case 10:
        state->defaultOff = 1;
        break;
    case 11:
        if (state->defaultOff) {
            state->defaultOff = 0;
            state->particlesRemoved = 0;
            state->densitySet = 0;
            for (int a = 0; a < SCNMAP_AREAS; a++) {
                if (state->areas[a].handle != 0)
                    state->areas[a].layers = (1u << SCNMAP_PARTICLES) - 1;
            }
        }
        break;
    default:
        break;
    }
}
