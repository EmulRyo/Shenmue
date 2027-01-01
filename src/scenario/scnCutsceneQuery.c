#include "scenario/scnCutsceneInternal.h"

// Goes over the calls of an array of the cutscene (sorted by frame) up to a frame, or a time in frames
#define CALLS_UNTIL(call, type, calls, count, time) \
    for (const type* call = cutscene->calls, * end = call + cutscene->count; call < end && call->frame <= (time); call++)

uint32_t SCNCutscene_ImageNumberAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    uint32_t number = 0;
    CALLS_UNTIL(call, SCNCutscene_ImageNumber, imageNumbers, imageNumberCount, frame) {
        if (call->character == character)
            number = call->number;
    }
    return number;
}

const SCNCutscene_Zoom* SCNCutscene_ZoomAt(const SCNCutscene* cutscene, uint32_t frame) {
    const SCNCutscene_Zoom* last = NULL;
    CALLS_UNTIL(call, SCNCutscene_Zoom, zooms, zoomCount, frame)
        last = call;
    return last != NULL && last->on ? last : NULL;
}

bool SCNCutscene_ShakeAt(const SCNCutscene* cutscene, uint32_t frame, float offset[2]) {
    const SCNCutscene_Shake* shake = NULL;
    CALLS_UNTIL(call, SCNCutscene_Shake, shakes, shakeCount, frame)
        shake = call;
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
        float moveY = y * (1.0f + (0.5f - SCNGame_RandomFloat(&random)) / 2.0f);
        float moveX = x * (1.0f + (0.5f - SCNGame_RandomFloat(&random)) / 2.0f);
        if (k == frame) {
            offset[0] = moveX;
            offset[1] = moveY;
            return true;
        }
        x *= shake->damping;
        y *= -shake->damping;
        if (y == 0.0f || (SCNGame_Random(&random) & 1))
            x = -x;
    }
}

bool SCNCutscene_PoemAt(const SCNCutscene* cutscene, uint32_t frame, float place[2]) {
    // The program loads the textures before the cutscene (the ending of scene/03/mend), so a move draws it too
    bool drawn = false;
    place[0] = -256.0f;
    place[1] = 0.0f;
    CALLS_UNTIL(poem, SCNCutscene_Poem, poems, poemCount, frame) {
        if (poem->operation == 0) {
            place[0] = -256.0f;
            place[1] = 0.0f;
        }
        else if (poem->operation == 2)
            drawn = false;
        else if (poem->operation == 3) {
            place[0] = poem->x;
            place[1] = poem->y;
        }
        drawn |= poem->operation == 1 || poem->operation == 3;
    }
    return drawn;
}

// The opacity that the game adds or takes away every frame, from the one of the call (0x0C17F9AC)
static uint32_t BorderSteps(const SCNCutscene_Border* call, uint32_t frame) {
    return 256 / ((int32_t)call->frames > 0 ? call->frames : 1) * (frame - call->frame + call->before + 1);
}

bool SCNCutscene_BorderAt(const SCNCutscene* cutscene, uint32_t frame, uint32_t* kind, uint8_t* opacity) {
    const SCNCutscene_Border* shown = NULL;
    const SCNCutscene_Border* hidden = NULL;
    CALLS_UNTIL(call, SCNCutscene_Border, borders, borderCount, frame) {
        if (!call->shown)
            hidden = shown != NULL ? call : NULL;
        else if (shown == NULL || (hidden != NULL && BorderSteps(hidden, call->frame) >= 255)) {
            shown = call;
            hidden = NULL;
        }
    }
    if (shown == NULL)
        return false;
    uint32_t steps = BorderSteps(hidden != NULL ? hidden : shown, frame);
    steps = steps < 255 ? steps : 255;
    *kind = shown->kind;
    *opacity = (uint8_t)(hidden != NULL ? 255 - steps : steps);
    return *opacity != 0;
}

void SCNCutscene_ApplyShadow(SCNCutscene_ShadowState* state, const SCNCutscene_Shadow* call) {
    uint32_t bit = call->value < 32 ? 1u << call->value : 0;
    switch (call->operation) {
    case SCNCUTSCENE_SHADOW_REMOVE_OP:
        state->lights &= ~bit;
        break;
    case SCNCUTSCENE_SHADOW_ADD_OP:
        state->lights |= bit;
        break;
    case SCNCUTSCENE_SHADOW_FIRST_OP:
        state->lights = bit - 1u;
        break;
    case SCNCUTSCENE_SHADOW_REACH_OP:
        state->reach = Bytes_FloatFromBits(call->value);
        break;
    case SCNCUTSCENE_SHADOW_ON_OP:
        state->set |= SCNCUTSCENE_SHADOW_ON;
        state->on = call->value != 0;
        break;
    case SCNCUTSCENE_SHADOW_KIND_OP:
        state->set |= SCNCUTSCENE_SHADOW_KIND;
        state->kind = (uint8_t)call->value;
        break;
    case SCNCUTSCENE_SHADOW_GROUND_OP:
        state->set |= SCNCUTSCENE_SHADOW_GROUND;
        state->fixed = call->value != 0;
        state->ground = call->ground;
        break;
    case SCNCUTSCENE_SHADOW_STATE_OP:
        state->set |= call->state.set;
        if (call->state.set & SCNCUTSCENE_SHADOW_ON)
            state->on = call->state.on;
        if (call->state.set & SCNCUTSCENE_SHADOW_KIND)
            state->kind = call->state.kind;
        if (call->state.set & SCNCUTSCENE_SHADOW_GROUND) {
            state->fixed = call->state.fixed;
            state->ground = call->state.ground;
        }
        state->lights = call->state.lights;
        state->reach = call->state.reach;
        break;
    }
}

void SCNCutscene_ShadowAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, SCNCutscene_ShadowState* state) {
    CALLS_UNTIL(call, SCNCutscene_Shadow, shadows, shadowCount, frame) {
        if (call->character == character)
            SCNCutscene_ApplyShadow(state, call);
    }
}

bool SCNCutscene_LampAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    bool on = false;
    CALLS_UNTIL(call, SCNCutscene_Lamp, lamps, lampCount, frame) {
        if (call->character == character)
            on = call->on;
    }
    return on;
}

const SCNCutscene_Grip* SCNCutscene_GripAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    const SCNCutscene_Grip* last = NULL;
    CALLS_UNTIL(call, SCNCutscene_Grip, grips, gripCount, frame) {
        if (call->character == character)
            last = call;
    }
    return last != NULL && last->held ? last : NULL;
}

bool SCNCutscene_BlurAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, SCNCutscene_Blur* blur) {
    *blur = (SCNCutscene_Blur) { .character = character };
    CALLS_UNTIL(call, SCNCutscene_Blur, blurs, blurCount, frame) {
        if (call->character != character)
            continue;
        if (call->sized) {
            blur->copies = call->copies;
            blur->steps = call->steps;
        } else
            blur->part = call->part;
    }
    return blur->part != 0;
}

const SCNCutscene_Text* SCNCutscene_TextAt(const SCNCutscene* cutscene, uint32_t frame) {
    const SCNCutscene_Text* last = NULL;
    CALLS_UNTIL(text, SCNCutscene_Text, texts, textCount, frame)
        last = text;
    return last != NULL && last->shown ? last : NULL;
}

int32_t SCNCutscene_StreamAt(const SCNCutscene* cutscene, uint32_t frame, const char** name) {
    const SCNCutscene_Bank* stream = NULL;
    CALLS_UNTIL(bank, SCNCutscene_Bank, banks, bankCount, frame) {
        if (bank->slot == SCNCUTSCENE_STREAM_SLOT)
            stream = bank;
    }
    if (stream == NULL)
        return -1;
    if (name != NULL)
        *name = stream->name;
    return (int32_t)(frame - stream->frame + stream->before);
}

bool SCNCutscene_ScreenAt(const SCNCutscene* cutscene, uint32_t frame, uint8_t color[4]) {
    const SCNCutscene_Screen* screen = NULL;
    CALLS_UNTIL(call, SCNCutscene_Screen, screens, screenCount, frame)
        screen = call;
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
    CALLS_UNTIL(call, SCNCutscene_Reach, reaches, reachCount, frame) {
        if (call->character == character && call->bone == bone)
            last = call;
    }
    return last;
}

const SCNCutscene_Attach* SCNCutscene_AttachAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    const SCNCutscene_Attach* last = NULL;
    CALLS_UNTIL(call, SCNCutscene_Attach, attaches, attachCount, frame) {
        if (call->character == character)
            last = call;
    }
    return last;
}

// How far the switch goes up without the receiver, and its speed (0x0C16C6CC)
#define PHONE_LIFT          0.011247f
#define PHONE_LIFT_SPEED    0.002f  // Per frame

static float PhoneLift(const SCNCutscene_PhoneState* state, uint32_t frames) {
    float moved = PHONE_LIFT_SPEED * frames;
    return state->holder != 0 ? fminf(state->lift + moved, PHONE_LIFT) : fmaxf(state->lift - moved, 0.0f);
}

bool SCNCutscene_PhoneAt(const SCNCutscene* cutscene, uint32_t phone, uint32_t frame, SCNCutscene_PhoneState* state) {
    *state = (SCNCutscene_PhoneState) { 0 };
    bool taken = false;
    for (uint32_t i = 0; i < cutscene->phoneCount && !taken; i++)
        taken = cutscene->phones[i].phone == phone && cutscene->phones[i].operation == SCNCUTSCENE_PHONE_TAKE;
    if (!taken)
        return false;
    uint32_t since = 0;
    CALLS_UNTIL(call, SCNCutscene_Phone, phones, phoneCount, frame) {
        if (call->phone != phone)
            continue;
        switch (call->operation) {
        case SCNCUTSCENE_PHONE_TAKE:
        case SCNCUTSCENE_PHONE_HANG:
            state->lift = PhoneLift(state, call->frame - since);
            since = call->frame;
            state->holder = call->holder;
            state->side = call->side;
            break;
        case SCNCUTSCENE_PHONE_POSITION:
            for (int v = 0; v < 3; v++) {
                if (call->known & (1 << v))
                    memcpy(&state->position[v], &call->values[v], sizeof(float));
            }
            break;
        case SCNCUTSCENE_PHONE_ANGLES:
            for (int v = 0; v < 3; v++) {
                if (call->known & (1 << v))
                    state->angles[v] = (int32_t)call->values[v];
            }
            break;
        }
    }
    // The game moves it when it draws the telephone, from the frame of the call
    state->lift = PhoneLift(state, frame - since + 1);
    return true;
}

const SCNCutscene_Package* SCNCutscene_PackageOf(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->packageCount; i++) {
        if (cutscene->packages[i].character == character)
            return &cutscene->packages[i];
    }
    return NULL;
}

bool SCNCutscene_IsShownFurniture(const SCNCutscene* cutscene, uint32_t character) {
    bool shown;
    for (uint32_t i = 0; i < cutscene->furnitureCount; i++) {
        if (cutscene->furniture[i] == character)
            return !SCNCutscene_ShownAt(cutscene, character, UINT32_MAX, &shown);
    }
    return false;
}

bool SCNCutscene_IsProp(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->propCount; i++) {
        if (cutscene->props[i] == character)
            return true;
    }
    return false;
}

bool SCNCutscene_DisplaysCharacter(const SCNCutscene* cutscene, uint32_t character) {
    for (uint32_t i = 0; i < cutscene->displayCount; i++) {
        if (cutscene->displays[i].character == character)
            return true;
    }
    return false;
}

bool SCNCutscene_ShownAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, bool* shown) {
    bool found = false;
    CALLS_UNTIL(d, SCNCutscene_Display, displays, displayCount, frame) {
        if (d->character != character || d->active)
            continue;
        found = true;
        *shown = d->on;
    }
    return found;
}

bool SCNCutscene_OpacityAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float* opacity) {
    bool found = false;
    CALLS_UNTIL(f, SCNCutscene_Fade, fades, fadeCount, frame) {
        if (f->kind == SCNCUTSCENE_FADE_CHARACTER && f->target == character) {
            *opacity = f->value;
            found = true;
        }
    }
    return found;
}

int32_t SCNCutscene_ClothTypeAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    int32_t type = -1;
    CALLS_UNTIL(call, SCNCutscene_ClothType, clothTypes, clothTypeCount, frame) {
        if (call->character == character)
            type = call->type;
    }
    return type;
}

void SCNCutscene_ClothFlagsAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, uint8_t* set, uint8_t* cleared) {
    *set = *cleared = 0;
    const SCNCutscene_Image* image = frame >= SCNCUTSCENE_CLOTH_SETUP ?
        SCNCutscene_ImageAt(cutscene, character, frame - SCNCUTSCENE_CLOTH_SETUP) : NULL;
    uint32_t from = image != NULL && !image->carried ? image->frame + SCNCUTSCENE_CLOTH_SETUP : 0;
    CALLS_UNTIL(call, SCNCutscene_ClothFlags, clothFlags, clothFlagCount, frame) {
        if (call->character != character || call->frame < from)
            continue;
        *set = call->on ? *set | call->bits : *set & ~call->bits;
        *cleared = call->on ? *cleared & ~call->bits : *cleared | call->bits;
    }
}

bool SCNCutscene_ClothResetAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    CALLS_UNTIL(call, SCNCutscene_ClothReset, clothResets, clothResetCount, frame) {
        if (call->character == character && call->frame == frame)
            return true;
    }
    return false;
}

bool SCNCutscene_ScaleAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, float scale[3]) {
    bool found = false;
    CALLS_UNTIL(call, SCNCutscene_Scale, scales, scaleCount, frame) {
        if (call->character == character) {
            memcpy(scale, call->scale, sizeof(call->scale));
            found = true;
        }
    }
    return found;
}

bool SCNCutscene_ObjectMotionAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame,
    SCNCutscene_ObjectState* state) {
    bool found = false;
    CALLS_UNTIL(call, SCNCutscene_ObjectMotion, objectMotions, objectMotionCount, frame) {
        if (call->character != character || (!found && call->motion == 0))
            continue;
        if (found)
            state->current += (float)(call->frame - state->frame) * state->speed;
        state->frame = call->frame;
        if (call->motion != 0)
            *state = (SCNCutscene_ObjectState) { call->motion, 0.0f, SCNCUTSCENE_OBJECT_SPEED, 0.0f, 1.0f, 0, call->frame };
        found = true;
        if (call->first >= 0.0f)
            state->first = call->first;
        if (call->last >= 0.0f)
            state->last = call->last;
        if (call->current >= 0.0f)
            state->current = call->current;
        if (call->speed < SCNCUTSCENE_OBJECT_SPEED)
            state->speed = call->speed;
        if (call->flags >= 0)
            state->flags = call->flags == 0 ? 0 : state->flags | (uint32_t)call->flags;
    }
    return found;
}

float SCNCutscene_ObjectFrame(const SCNCutscene_ObjectState* state, float time, float frames) {
    float first = fminf(fmaxf(state->first, 0.0f), frames), last = fminf(fmaxf(state->last, 0.0f), frames);
    float current = state->current + (time - (float)state->frame) * state->speed;
    if ((state->flags & SCNCUTSCENE_OBJECT_LOOP) && last > first) {
        // Only past the last frame, or before the first one: they are different frames of the loop
        float span = last - first;
        if (current > last)
            current -= span * ceilf((current - last) / span);
        else if (current < first)
            current += span * ceilf((first - current) / span);
        return fminf(fmaxf(current, first), last);
    }
    return fminf(fmaxf(current, fminf(first, last)), last);
}

bool SCNCutscene_PlayMotionAt(const SCNCutscene* cutscene, uint32_t character, float time, uint32_t* motion,
    uint32_t* start, float* current) {
    bool found = false;
    float speed = 1.0f;
    uint32_t from = 0;
    CALLS_UNTIL(call, SCNCutscene_PlayMotion, playMotions, playMotionCount, time) {
        if (call->character != character || (!found && call->motion == 0))
            continue;
        if (call->motion != 0) {
            *motion = call->motion;
            *start = call->frame;
            *current = 0.0f;
        } else
            *current += (float)(call->frame - from) * speed;
        from = call->frame;
        speed = call->speed;
        found = true;
    }
    if (found)
        *current += (time - (float)from) * speed;
    return found;
}

#define SOURCE_FIRST_HALF_HOUR  14      // The first factor of the hours is for 7:00
#define SOURCE_FULL_VOLUME      127.0f
#define SOURCE_QUIET_VOLUME     50.0f   // The quieter sounds are silent
#define SOURCE_MAX_PAN          40

// As 0x0C17BFF8 in 1ST_READ.BIN (PAL)
static float SourceVolume(const SCNCutscene_Source* source, const SCNCutscene_Listener* listener) {
    float x = source->position[0] - listener->position[0], z = source->position[2] - listener->position[2];
    float distance = sqrtf(x * x + z * z), volume;
    if (distance > source->fullDistance + source->range)
        volume = 0.0f;
    else if (distance < source->fullDistance || source->range <= 0.0f)
        volume = SOURCE_FULL_VOLUME;
    else
        volume = SOURCE_FULL_VOLUME / source->range * (source->range - distance + source->fullDistance);
    // Between the factors of the two half hours
    int half = listener->hour * 2 + (listener->minute >= 30 ? 1 : 0) - SOURCE_FIRST_HALF_HOUR;
    if (half < 0)
        half = SCNCUTSCENE_SOURCE_HOURS - 1;
    int next = half + 1 < SCNCUTSCENE_SOURCE_HOURS ? half + 1 : SCNCUTSCENE_SOURCE_HOURS - 1;
    float between = (float)(listener->minute % 30) / 30.0f;
    volume *= source->hours[half] + (source->hours[next] - source->hours[half]) * between;
    if (volume <= 0.0f)
        return 0.0f;
    if (source->weather == SCNCUTSCENE_SOURCE_CLOUDS)
        volume -= volume * listener->clouds;
    else if (source->weather == SCNCUTSCENE_SOURCE_DRY) {
        float wet = fmaxf(listener->rain, listener->snow);
        volume -= volume * (wet > 0.01f ? wet + 1.0f : listener->clouds) * 0.45f;
    } else if (source->weather == SCNCUTSCENE_SOURCE_RAIN)
        volume = fminf(volume * listener->rain + 32.0f, SOURCE_FULL_VOLUME);
    return volume < SOURCE_QUIET_VOLUME ? 0.0f : fminf(volume, SOURCE_FULL_VOLUME);
}

// As 0x0C17BF40: the angle from the direction of the camera, the same in front of it and behind
static int SourcePan(const SCNCutscene_Source* source, const SCNCutscene_Listener* listener) {
    if (source->centered && source->volume >= 1.0f)
        return 0;
    float x = source->position[0] - listener->position[0], z = source->position[2] - listener->position[2];
    float ahead = x * listener->forward[0] + z * listener->forward[2];
    float right = z * listener->forward[0] - x * listener->forward[2];
    int pan = (int)(atan2f(right, fabsf(ahead)) * 64.0f / 1.57079633f);
    return pan > SOURCE_MAX_PAN ? SOURCE_MAX_PAN : pan < -SOURCE_MAX_PAN ? -SOURCE_MAX_PAN : pan;
}

void SCNCutscene_SourcesAt(const SCNCutscene* cutscene, float time, const SCNCutscene_Listener* listener,
    int volumes[SCNCUTSCENE_SOURCES], int pans[SCNCUTSCENE_SOURCES]) {
    const SCNCutscene_Source* sources[SCNCUTSCENE_SOURCES] = { NULL };
    CALLS_UNTIL(call, SCNCutscene_Source, sources, sourceCount, time)
        sources[call->source - 1] = call;
    for (int s = 0; s < SCNCUTSCENE_SOURCES; s++) {
        bool active = sources[s] != NULL && sources[s]->active;
        volumes[s] = active ? (int)SourceVolume(sources[s], listener) : 0;
        pans[s] = active ? SourcePan(sources[s], listener) : 0;
    }
}

// The motion of a part of the body of a character as the game keeps it in its motion module
typedef struct {
    const SCNCutscene_PartMotion*   playing;
    const SCNCutscene_PartMotion*   next;       // Starts when the one that plays has left its place
    float                           start;      // Of the one that plays
    float                           end;        // When it has left its place, if leaving
    bool                            leaving;
} PartState;

static void StartPart(PartState* state, const SCNCutscene_PartMotion* part, float start) {
    *state = (PartState) { .playing = part, .start = start };
}

static void EndPart(PartState* state, float time) {
    if (state->playing != NULL && state->leaving && time >= state->end)
        StartPart(state, state->next, state->end);
}

// The weight goes up by 1/5 at each frame, from 1/5 at the one of the call, and when the motion is stopped or changed, down
// from where it is (code at 0x0C11016C and 0x0C10DA66 of 1ST_READ.BIN)
const SCNCutscene_PartMotion* SCNCutscene_PartMotionAt(const SCNCutscene* cutscene, uint32_t character, float time,
    float* current, float* weight) {
    PartState state = { 0 };
    CALLS_UNTIL(call, SCNCutscene_PartMotion, partMotions, partMotionCount, time) {
        if (call->character != character)
            continue;
        EndPart(&state, (float)call->frame);
        if (state.playing == NULL) {
            StartPart(&state, call->motion != 0 ? call : NULL, (float)call->frame - (float)call->before);
            continue;
        }
        if (call->motion != 0)
            state.next = call;
        if (!state.leaving) {
            state.leaving = true;
            state.end = (float)call->frame + fminf((float)call->frame - state.start, SCNCUTSCENE_PART_BLEND);
        }
        EndPart(&state, (float)call->frame);
    }
    EndPart(&state, time);
    if (state.playing == NULL)
        return NULL;
    *current = state.playing->first + (time - state.start);
    *weight = fminf((state.leaving ? state.end - time : time - state.start + 1.0f) / SCNCUTSCENE_PART_BLEND, 1.0f);
    return state.playing;
}

bool SCNCutscene_BlendsMotionsAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    bool on = true;
    CALLS_UNTIL(call, SCNCutscene_MotionBlend, blends, blendCount, frame) {
        if (call->character == character)
            on = call->on;
    }
    return on;
}

float SCNCutscene_HairSpeedAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    float speed = 1.0f;
    CALLS_UNTIL(call, SCNCutscene_HairSpeed, hairSpeeds, hairSpeedCount, frame) {
        if (call->character == character)
            speed = call->speed;
    }
    return speed;
}

float SCNCutscene_HairValueAt(const SCNCutscene* cutscene, uint32_t kind, uint32_t frame) {
    float value = 0.0f;
    CALLS_UNTIL(call, SCNCutscene_HairValue, hairValues, hairValueCount, frame) {
        if (call->kind == kind)
            value = call->value;
    }
    return value;
}

float SCNCutscene_ArmTwistAt(const SCNCutscene* cutscene, uint32_t frame) {
    float share = SCNCUTSCENE_ARM_TWIST;
    CALLS_UNTIL(call, SCNCutscene_ArmTwist, twists, twistCount, frame)
        share = call->share;
    return share;
}

const SCNCutscene_Image* SCNCutscene_ImageAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    const SCNCutscene_Image* last = NULL;
    CALLS_UNTIL(call, SCNCutscene_Image, images, imageCount, frame) {
        if (call->character == character)
            last = call;
    }
    return last;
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
    CALLS_UNTIL(f, SCNCutscene_Fade, fades, fadeCount, frame) {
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
    return SCNCutscene_PlaceFrom(cutscene, character, 0, frame, position, angle) != 0;
}

int SCNCutscene_PlaceFrom(const SCNCutscene* cutscene, uint32_t character, uint32_t first, uint32_t frame, float position[3],
    float angle[3]) {
    int placed = 0;
    CALLS_UNTIL(p, SCNCutscene_Place, places, placeCount, frame) {
        if (p->character != character || p->frame < first)
            continue;
        placed |= p->angle ? SCNCUTSCENE_PLACED_ANGLE : SCNCUTSCENE_PLACED_POSITION;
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
    CALLS_UNTIL(n, SCNCutscene_Node, nodes, nodeCount, frame) {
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
