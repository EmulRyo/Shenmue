#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "scenario/scnMapInternal.h"

// The components that are known of the vector pointed by a call
static void SetPointedVector(const SCNMap_Call* call, float vector[3]) {
    for (int v = 0; v < 3; v++) {
        if (call->pointedKnown & (1 << v))
            vector[v] = Bytes_FloatFromBits(call->pointed[v]);
    }
}

// The file given by a call, if known
static void SetPath(char path[SCNMAP_WATER_NAME], const char* given) {
    if (given[0] != '\0')
        snprintf(path, SCNMAP_WATER_NAME, "%s", given);
}

// The color (alpha, R, G, B) of the arguments 2 to 5
static void SetColor(const SCNMap_Call* call, uint8_t color[4]) {
    for (int i = 0; i < 4 && KnownAll(call, 2, 4); i++)
        color[i] = (uint8_t)call->values[2 + i];
}

static void CreateWater(SCNMap_State* state, const SCNMap_Call* call) {
    if ((call->pointedKnown & 7) != 7 || !Known(call, 6) || call->texture[0] == '\0' || call->model[0] == '\0')
        return;
    uint32_t handle = ObjectHandle(HANDLE_WATER, call->address);
    int index = NewHandleIndex(HANDLES(state->waters, SCNMAP_WATERS), handle);
    if (index < 0)
        return;
    SCNMap_Water* water = &state->waters[index];
    SCNMap_WaterDefaults(water);
    water->scale = Bytes_FloatFromBits(call->values[6]);
    water->handle = handle;
    SetPointedVector(call, water->position);
    SetPath(water->texture, call->texture);
    SetPath(water->model, call->model);
}

// Water (0x163): the surfaces created, shown, hidden, deleted, their tiles, their color, their waves, their light and
// their foam. The others (e.g. the grid of 17, the heights of 18) don't change what is drawn here
void MapEffects_WaterCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_WATER_CREATE) {
        CreateWater(state, call);
        return;
    }
    int index = CallHandleIndex(HANDLES(state->waters, SCNMAP_WATERS), call);
    if (index < 0)
        return;
    SCNMap_Water* water = &state->waters[index];
    switch (call->values[0]) {
    case SCNMAP_WATER_SHOW:
    case SCNMAP_WATER_HIDE:
        water->hidden = call->values[0] == SCNMAP_WATER_HIDE;
        break;
    case SCNMAP_WATER_DELETE:
        *water = (SCNMap_Water) { 0 };
        break;
    // Moved (0x0C18A500), e.g. every frame under the ship that leaves in the ending at the harbor (scene/03/mend), to
    // the position of the ship and the height of the sea
    case SCNMAP_WATER_POSITION:
        SetPointedVector(call, water->position);
        water->follows[0] = call->follows;
        break;
    // Turned as a character of the cutscene, by its angle that the emulation doesn't know
    case SCNMAP_WATER_ANGLE:
        water->follows[1] = call->follows;
        if (call->follows == 0)
            SCNMap_WaterOperation(water, call->values, call->count, call->known);
        break;
    case SCNMAP_WATER_SPEED_FILE:
        SetPath(water->speedFile, call->texture);
        break;
    // The texture of the wake (its model is the grid of the water), and the file of the alpha of its points
    case SCNMAP_WATER_WAKE:
        SetPath(water->wake, call->texture);
        break;
    case SCNMAP_WATER_WAKE_ALPHA:
        SetPath(water->wakeAlpha, call->texture);
        break;
    case SCNMAP_WATER_FOAM:
        SetPath(water->foam, call->texture);
        if (call->texture[0] != '\0')
            water->foamShown = 0;
        break;
    case SCNMAP_WATER_FOAM_START:
        water->foamShown = 1;
        water->foamFrame = call->frame;
        break;
    case SCNMAP_WATER_FOAM_STOP:
    case SCNMAP_WATER_FOAM_FREE:
        water->foamShown = 0;
        break;
    // The spray at the bow of the ship (0x0C18CC60): its position, its texture, and the color of the start (0x0C18CCFC)
    case SCNMAP_WATER_SPRAY:
    case SCNMAP_WATER_SPRAY_SHIBU:
        if ((call->pointedKnown & 7) != 7 || call->texture[0] == '\0')
            break;
        SetPointedVector(call, water->sprayPosition);
        SetPath(water->spray, call->texture);
        memcpy(water->sprayColor, (uint8_t[4]) { 0x3E, 0xC6, 0xF8, 0xF6 }, sizeof(water->sprayColor));
        water->sprayHandle = ObjectHandle(HANDLE_WATER, call->address);
        break;
    case SCNMAP_WATER_SPRAY_STOP:
    case SCNMAP_WATER_SPRAY_FREE:
        water->spray[0] = '\0';
        water->sprayHandle = 0;
        break;
    case SCNMAP_WATER_OFFSET:
        SetPointedVector(call, water->offset);
        break;
    // 0x0C18D55C: of the particles born from then
    case SCNMAP_WATER_SPRAY_COLOR:
        SetColor(call, water->sprayColor);
        break;
    default:
        SCNMap_WaterOperation(water, call->values, call->count, call->known);
        break;
    }
}

void SCNMap_WaterDefaults(SCNMap_Water* water) {
    *water = (SCNMap_Water) { .present = true, .spacing = { 16.0f, 16.0f }, .color = { 255, 255, 255, 255 },
        .shift = { 0, 10 }, .waves = { 0.3f, 2.76f }, .speeds = { -0.06f, -0.06f }, .wakeShift = { 0, -2 },
        .wakeRepeat = { 4, 4 } };
}

void SCNMap_WaterOperation(SCNMap_Water* water, const uint32_t* values, uint32_t count, uint32_t known) {
    // The values from the third one that the operation needs, all known
    static const struct { uint32_t operation, values; } s_needs[] = {
        { SCNMAP_WATER_TILES, 6 }, { SCNMAP_WATER_LIGHT, 3 }, { SCNMAP_WATER_ANGLE, 1 }, { SCNMAP_WATER_WAVES, 2 },
        { SCNMAP_WATER_SPEEDS, 2 }, { SCNMAP_WATER_SHIFT, 2 }, { SCNMAP_WATER_REPEAT, 2 }, { SCNMAP_WATER_LIGHTING, 2 },
        { SCNMAP_WATER_COLOR, 4 }, { SCNMAP_WATER_WAKE_SHIFT, 2 }, { SCNMAP_WATER_WAKE_REPEAT, 2 },
    };
    uint32_t needed = 0;
    for (uint32_t i = 0; i < sizeof(s_needs) / sizeof(s_needs[0]) && count > 0 && (known & 1); i++) {
        if (s_needs[i].operation == values[0])
            needed = s_needs[i].values;
    }
    uint32_t mask = ((1u << needed) - 1u) << 2;
    if (needed == 0 || count < 2 + needed || (known & mask) != mask)
        return;
    switch (values[0]) {
    case SCNMAP_WATER_TILES:
        FloatsFromBits(water->spacing, values + 2, 2);
        for (int i = 0; i < 4; i++)
            water->tiles[i] = (int32_t)values[4 + i];
        break;
    case SCNMAP_WATER_LIGHT:
        FloatsFromBits(water->light, values + 2, 3);
        water->lit = 1;
        break;
    case SCNMAP_WATER_ANGLE:
        water->angle = (uint16_t)values[2];
        break;
    // The second value of the amplitudes is kept 10 times bigger (0x0C18A5C2), as the default one
    case SCNMAP_WATER_WAVES:
        water->waves[0] = Bytes_FloatFromBits(values[2]);
        water->waves[1] = Bytes_FloatFromBits(values[3]) * 10.0f;
        break;
    case SCNMAP_WATER_SPEEDS:
        FloatsFromBits(water->speeds, values + 2, 2);
        break;
    case SCNMAP_WATER_SHIFT:
    case SCNMAP_WATER_REPEAT:
    case SCNMAP_WATER_WAKE_SHIFT:
    case SCNMAP_WATER_WAKE_REPEAT: {
        int16_t* pair = values[0] == SCNMAP_WATER_SHIFT ? water->shift : values[0] == SCNMAP_WATER_REPEAT ?
            water->repeat : values[0] == SCNMAP_WATER_WAKE_SHIFT ? water->wakeShift : water->wakeRepeat;
        pair[0] = (int16_t)values[2];
        pair[1] = (int16_t)values[3];
        break;
    }
    // The type 3 (another bit) isn't a lighting
    case SCNMAP_WATER_LIGHTING: {
        uint8_t bit = values[2] == 1 ? SCNMAP_WATER_LIGHTING_1 : values[2] == 2 ? SCNMAP_WATER_LIGHTING_2 : 0;
        if (values[3] == 1)
            water->lighting |= bit;
        else if (values[3] == 2)
            water->lighting &= (uint8_t)~bit;
        else if (values[3] == 3)
            water->lighting ^= bit;
        break;
    }
    case SCNMAP_WATER_COLOR:
        for (int i = 0; i < 4; i++)
            water->color[i] = (uint8_t)values[2 + i];
        break;
    default:
        break;
    }
}

// The phases of a point of the grid of the foam: the function that the game gives it
typedef enum {
    FOAM_START,     // 0x0C18BEF0: its top and its speed by its distance
    FOAM_RISE,      // 0x0C18BEA0
    FOAM_TURN,      // 0x0C18BE12: how it falls by its distance
    FOAM_FALL,      // 0x0C18BDF2: every frame
    FOAM_FALL_SLOW, // 0x0C18BDCA: every other frame (an even count of the updates, 0x0C227064)
    FOAM_REST,      // 0x0C18BDC4
} FoamPhase;

#define FOAM_FRAMES     400     // Updates after which every point rests

bool SCNMap_FoamAlpha(const SCNMap_Water* water, int32_t frame, uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS]) {
    if (!water->present || !water->foamShown || water->foam[0] == '\0')
        return false;
    // Updated at the frame of the operation 401 and at each one after it; started before the cutscene: at rest
    int64_t updates = water->foamFrame == INT32_MIN ? FOAM_FRAMES : (int64_t)frame - water->foamFrame + 1;
    updates = updates < 0 ? 0 : updates > FOAM_FRAMES ? FOAM_FRAMES : updates;
    const int half = SCNMAP_FOAM_POINTS / 2;
    for (int i = 0; i < SCNMAP_FOAM_POINTS; i++) {
        for (int j = 0; j < SCNMAP_FOAM_POINTS; j++) {
            float x = (float)(i - half) * water->scale, z = (float)(j - half) * water->scale, d2 = x * x + z * z;
            int value = SCNMAP_FOAM_REST, speed = 1, top = SCNMAP_FOAM_REST;
            FoamPhase phase = FOAM_START;
            for (int64_t u = 0; u < updates && phase != FOAM_REST; u++) {
                switch (phase) {
                case FOAM_START:
                    // The tops and the speeds by the square of the distance (0x0C18BFF0 to 0x0C18C004)
                    if (d2 < 2.0f) { top = 128; speed = 7; }
                    else if (d2 < 4.0f) { top = 107; speed = 6; }
                    else if (d2 < 8.0f) { top = 50; speed = 4; }
                    else if (d2 < 12.0f) { top = 30; speed = 3; }
                    else if (d2 < 19.0f) { top = 16; speed = 2; }
                    else if (d2 < 42.0f) { top = 5; speed = 1; }
                    phase = FOAM_RISE;
                    break;
                case FOAM_RISE:
                    if (top >= value + speed)
                        value += speed;
                    else
                        phase = FOAM_TURN;
                    break;
                case FOAM_TURN:
                    speed = 1;
                    phase = d2 < 4.0f ? FOAM_FALL : d2 < 19.0f ? FOAM_FALL_SLOW : FOAM_REST;
                    break;
                case FOAM_FALL_SLOW:
                    if ((u & 1) != 0)
                        break;
                    // Fall through
                case FOAM_FALL:
                    if (value - speed < SCNMAP_FOAM_REST) {
                        value = SCNMAP_FOAM_REST;
                        phase = FOAM_REST;
                    } else
                        value -= speed;
                    break;
                default:
                    break;
                }
            }
            alpha[j * SCNMAP_FOAM_POINTS + i] = (uint8_t)(phase == FOAM_REST ? SCNMAP_FOAM_REST : value);
        }
    }
    return true;
}

// The two vectors pointed by a call to ParticleSpray or Smoke (SCNMap_ReadCall), if both are known
static bool SetPointedVectors(const SCNMap_Call* call, float first[3], float second[3]) {
    if ((call->mirrorKnown & 0x3F) != 0x3F)
        return false;
    FloatsFromBits(first, call->mirror, 3);
    FloatsFromBits(second, call->mirror + 3, 3);
    return true;
}

// An emitter created hidden, white, with its position, its spread, its count and its rate, and the values of start
static void CreateEmitter(SCNMap_State* state, const SCNMap_Call* call, SCNMap_Emitter start) {
    uint32_t handle = ObjectHandle(HANDLE_EMITTER, call->address);
    if (!KnownAll(call, 3, 2) || !SetPointedVectors(call, start.position, start.spread))
        return;
    int index = NewHandleIndex(HANDLES(state->emitters, SCNMAP_EMITTERS), handle);
    if (index < 0)
        return;
    start.handle = handle;
    start.count = (uint16_t)(call->values[3] < 0xFFFF ? call->values[3] : 0xFFFF);
    start.rate = Bytes_FloatFromBits(call->values[4]);
    memset(start.color, 255, sizeof(start.color));
    start.present = 1;
    start.hidden = 1;
    state->emitters[index] = start;
}

// The operations that ParticleSpray and Smoke share: false for another one
static bool EmitterOperation(SCNMap_Emitter* emitter, const SCNMap_Call* call) {
    switch (call->values[0]) {
    case SCNMAP_PARTICLES_SHOW:
    case SCNMAP_PARTICLES_HIDE:
        emitter->hidden = call->values[0] == SCNMAP_PARTICLES_HIDE;
        return true;
    case SCNMAP_PARTICLES_DELETE:
        *emitter = (SCNMap_Emitter) { 0 };
        return true;
    case SCNMAP_PARTICLES_VELOCITY:
        SetPointedVectors(call, emitter->velocity, emitter->velocityRandom);
        return true;
    case SCNMAP_PARTICLES_RATE:
        if (Known(call, 2))
            emitter->rate = Bytes_FloatFromBits(call->values[2]);
        return true;
    default:
        return false;
    }
}

// ParticleSpray (0x114): the emitters created (0x0C0B8D94, hidden by it), shown, hidden, deleted, and their velocity, rate,
// size and color
void MapEffects_ParticlesCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_PARTICLES_CREATE) {
        // The velocity, its random part and the size given by the game (0x0C26C958, 0x0C26C964, 0x0C0B8F14)
        if (KnownAll(call, 5, 2))
            CreateEmitter(state, call, (SCNMap_Emitter) { .velocity = { 0.001f, 0.1f, 0.001f },
                .velocityRandom = { 0.001f, 0.001f, 0.001f }, .size = 0.02f,
                .floor = Bytes_FloatFromBits(call->values[6]), .mode = (uint8_t)((call->values[5] >> 8) & 0xF) });
        return;
    }
    int index = CallHandleIndex(HANDLES(state->emitters, SCNMAP_EMITTERS), call);
    if (index < 0 || EmitterOperation(&state->emitters[index], call))
        return;
    SCNMap_Emitter* emitter = &state->emitters[index];
    if (call->values[0] == SCNMAP_PARTICLES_SIZE && Known(call, 2))
        emitter->size = Bytes_FloatFromBits(call->values[2]);
    else if (call->values[0] == SCNMAP_PARTICLES_COLOR)
        SetColor(call, emitter->color);
}

// Smoke (0x100): the emitters of the type 0 created (0x0C0B7838, hidden), with the velocity, the size, the scale, the
// growth and the fade given by the game (0x0C26C928, 0x0C26C934, 0x0C0B797C to 0x0C0B798C); then the operations of
// ParticleSpray with other numbers, and those of the puffs (0x0C0B5B44 to 0x0C0B6014)
void MapEffects_SmokeCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == SCNMAP_SMOKE_CREATE) {
        if (Known(call, 6) && call->values[6] == 0)
            CreateEmitter(state, call, (SCNMap_Emitter) { .velocity = { 0.0f, 0.008f, 0.0f },
                .velocityRandom = { 0.013f, 0.004f, 0.013f }, .size = 3.0f, .height = 3.0f, .startScale = 0.1f,
                .growth = Bytes_FloatFromBits(0x3BC5E49Au), .fade = 1.2f, .cloud = 128, .contrast = 128, .smoke = 1 });
        return;
    }
    int index = CallHandleIndex(HANDLES(state->emitters, SCNMAP_EMITTERS), call);
    if (index < 0 || !state->emitters[index].smoke || EmitterOperation(&state->emitters[index], call))
        return;
    SCNMap_Emitter* emitter = &state->emitters[index];
    if (call->values[0] == SCNMAP_SMOKE_PLACE) {
        if (SetPointedVectors(call, emitter->position, emitter->spread))
            emitter->follows = call->follows;
        return;
    }
    // The others are given one value or more
    if (!Known(call, 2))
        return;
    float value = Bytes_FloatFromBits(call->values[2]);
    uint8_t byte = (uint8_t)(call->values[2] < 255 ? call->values[2] : 255);
    switch (call->values[0]) {
    case SCNMAP_SMOKE_SIZE:
        if (Known(call, 3)) {
            emitter->size = value;
            emitter->height = Bytes_FloatFromBits(call->values[3]);
        }
        break;
    // Alpha, R and G: the blue is not given (a word of the stack of the game), taken as the green
    case SCNMAP_SMOKE_COLOR:
        if (KnownAll(call, 2, 3)) {
            for (int i = 0; i < 3; i++)
                emitter->color[i] = (uint8_t)call->values[2 + i];
            emitter->color[3] = emitter->color[2];
        }
        break;
    case SCNMAP_SMOKE_SCALE:
        emitter->startScale = value;
        break;
    case SCNMAP_SMOKE_GROWTH:
        emitter->cloud = byte;
        emitter->growth = (float)call->values[2] / 255.0f * 0.02f - 0.004f;
        break;
    case SCNMAP_SMOKE_FADE:
        emitter->contrast = byte;
        emitter->fade = (float)call->values[2] / 255.0f + 0.7f;
        break;
    case SCNMAP_SMOKE_PHASE:
        emitter->phase = value;
        break;
    default:
        break;
    }
}
