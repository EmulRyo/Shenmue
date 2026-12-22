#include "scenario/scnCutsceneInternal.h"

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
    for (uint32_t i = 0; i < cutscene->poemCount && cutscene->poems[i].frame <= frame; i++) {
        const SCNCutscene_Poem* poem = &cutscene->poems[i];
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

int32_t SCNCutscene_StreamAt(const SCNCutscene* cutscene, uint32_t frame, const char** name) {
    const SCNCutscene_Bank* stream = NULL;
    for (uint32_t i = 0; i < cutscene->bankCount && cutscene->banks[i].frame <= frame; i++) {
        if (cutscene->banks[i].slot == SCNCUTSCENE_STREAM_SLOT)
            stream = &cutscene->banks[i];
    }
    if (stream == NULL)
        return -1;
    if (name != NULL)
        *name = stream->name;
    return (int32_t)(frame - stream->frame + stream->before);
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
    for (uint32_t i = 0; i < cutscene->displayCount && cutscene->displays[i].frame <= frame; i++) {
        const SCNCutscene_Display* d = &cutscene->displays[i];
        if (d->character != character || d->active)
            continue;
        found = true;
        *shown = d->on;
    }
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

int32_t SCNCutscene_ClothTypeAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    int32_t type = -1;
    for (uint32_t i = 0; i < cutscene->clothTypeCount && cutscene->clothTypes[i].frame <= frame; i++) {
        if (cutscene->clothTypes[i].character == character)
            type = cutscene->clothTypes[i].type;
    }
    return type;
}

void SCNCutscene_ClothFlagsAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame, uint8_t* set, uint8_t* cleared) {
    *set = *cleared = 0;
    const SCNCutscene_Image* image = frame >= SCNCUTSCENE_CLOTH_SETUP ?
        SCNCutscene_ImageAt(cutscene, character, frame - SCNCUTSCENE_CLOTH_SETUP) : NULL;
    uint32_t from = image != NULL && !image->carried ? image->frame + SCNCUTSCENE_CLOTH_SETUP : 0;
    for (uint32_t i = 0; i < cutscene->clothFlagCount && cutscene->clothFlags[i].frame <= frame; i++) {
        const SCNCutscene_ClothFlags* call = &cutscene->clothFlags[i];
        if (call->character != character || call->frame < from)
            continue;
        *set = call->on ? *set | call->bits : *set & ~call->bits;
        *cleared = call->on ? *cleared & ~call->bits : *cleared | call->bits;
    }
}

bool SCNCutscene_ClothResetAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    for (uint32_t i = 0; i < cutscene->clothResetCount && cutscene->clothResets[i].frame <= frame; i++) {
        if (cutscene->clothResets[i].character == character && cutscene->clothResets[i].frame == frame)
            return true;
    }
    return false;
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

bool SCNCutscene_ObjectMotionAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame,
    SCNCutscene_ObjectState* state) {
    bool found = false;
    for (uint32_t i = 0; i < cutscene->objectMotionCount && cutscene->objectMotions[i].frame <= frame; i++) {
        const SCNCutscene_ObjectMotion* call = &cutscene->objectMotions[i];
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

bool SCNCutscene_PlayMotionAt(const SCNCutscene* cutscene, uint32_t character, float time, uint32_t* motion,
    uint32_t* start, float* current) {
    bool found = false;
    float speed = 1.0f;
    uint32_t from = 0;
    for (uint32_t i = 0; i < cutscene->playMotionCount && (float)cutscene->playMotions[i].frame <= time; i++) {
        const SCNCutscene_PlayMotion* call = &cutscene->playMotions[i];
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
    for (uint32_t i = 0; i < cutscene->sourceCount && (float)cutscene->sources[i].frame <= time; i++)
        sources[cutscene->sources[i].source - 1] = &cutscene->sources[i];
    for (int s = 0; s < SCNCUTSCENE_SOURCES; s++) {
        bool active = sources[s] != NULL && sources[s]->active;
        volumes[s] = active ? (int)SourceVolume(sources[s], listener) : 0;
        pans[s] = active ? SourcePan(sources[s], listener) : 0;
    }
}

const SCNCutscene_PartMotion* SCNCutscene_PartMotionAt(const SCNCutscene* cutscene, uint32_t character, float time,
    float* current) {
    const SCNCutscene_PartMotion* last = NULL;
    for (uint32_t i = 0; i < cutscene->partMotionCount && (float)cutscene->partMotions[i].frame <= time; i++) {
        if (cutscene->partMotions[i].character == character)
            last = &cutscene->partMotions[i];
    }
    if (last == NULL || last->motion == 0)
        return NULL;
    *current = last->first + (float)last->before + (time - (float)last->frame);
    return last;
}

const SCNCutscene_Image* SCNCutscene_ImageAt(const SCNCutscene* cutscene, uint32_t character, uint32_t frame) {
    const SCNCutscene_Image* last = NULL;
    for (uint32_t i = 0; i < cutscene->imageCount && cutscene->images[i].frame <= frame; i++) {
        if (cutscene->images[i].character == character)
            last = &cutscene->images[i];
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
    return SCNCutscene_PlaceFrom(cutscene, character, 0, frame, position, angle) != 0;
}

int SCNCutscene_PlaceFrom(const SCNCutscene* cutscene, uint32_t character, uint32_t first, uint32_t frame, float position[3],
    float angle[3]) {
    int placed = 0;
    for (uint32_t i = 0; i < cutscene->placeCount && cutscene->places[i].frame <= frame; i++) {
        const SCNCutscene_Place* p = &cutscene->places[i];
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
