#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <raylib.h>
#include "scenario/scnMapInternal.h"
#include "scenario/scnSky.h"

static bool IsLoaded(const SCNMap_State* state, int package) {
    return (state->loaded[package / 32] >> (package % 32)) & 1;
}

// The scrolls of a package replace those of their slots (0x0C09BAB0), and its models take the first free slots, in
// order (0x0C13895E): those of type MAPM shown or hidden as their slot is, those of type MAPD hidden
static void LoadPackage(const SCNMap_Setup* setup, SCNMap_State* state, int package) {
    if (package < 0 || IsLoaded(state, package))
        return;
    state->loaded[package / 32] |= 1u << (package % 32);
    state->freed[package / 32] &= ~(1u << (package % 32));
    const SCNMap_Package* p = &setup->packages[package];
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++) {
        if (p->scrolls[s] != SCNMAP_SCROLL_NONE)
            state->preloads[s] = p->scrolls[s];
    }
    for (uint32_t m = 0; m < p->modelCount; m++) {
        int slot = 0;
        while (slot < SCNMAP_SLOTS && state->slotPackages[slot] != SCNMAP_SLOT_FREE)
            slot++;
        if (slot == SCNMAP_SLOTS)
            return;
        state->slotPackages[slot] = (uint8_t)package;
        state->slotModels[slot] = (uint8_t)m;
        if (p->hiddenModels & (1u << m)) {
            state->displaySet |= 1u << slot;
            state->shown &= ~(1u << slot);
            state->displayVaries &= ~(1u << slot);
        }
    }
}

// A slot freed: emptied, shown, opaque and in place (0x0C1308FE, 0x0C130704)
static void FreeSlot(SCNMap_State* state, int slot) {
    uint32_t bit = 1u << slot;
    state->slotPackages[slot] = SCNMAP_SLOT_FREE;
    state->slotModels[slot] = 0;
    state->displaySet |= bit;
    state->shown |= bit;
    state->displayVaries &= ~bit;
    state->opacitySet |= bit;
    state->opacity[slot] = 1.0f;
    state->placeSet &= ~bit;
    state->placeVaries &= ~bit;
    memset(state->translations[slot], 0, sizeof(state->translations[slot]));
    state->angles[slot] = 0;
}

// MapModelPosition (0x0C16521E): the translation pointed by the argument 1 (in pointed) and the angle
static void PlaceCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= SCNMAP_SLOTS)
        return;
    int slot = (int)call->values[0];
    uint32_t bit = 1u << slot;
    state->placeSet |= bit;
    state->placeVaries &= ~bit;
    if ((call->pointedKnown & 7) != 7 || !Known(call, 2))
        state->placeVaries |= bit;
    FloatsFromBits(state->translations[slot], call->pointed, 3);
    state->angles[slot] = Known(call, 2) ? (int32_t)call->values[2] : 0;
}

bool SCNMap_SlotPlace(const SCNMap_State* state, int slot, float translation[3], float* angle) {
    if (state == NULL || slot < 0 || slot >= SCNMAP_SLOTS)
        return false;
    uint32_t bit = 1u << slot;
    if (!(state->placeSet & bit) || (state->placeVaries & bit))
        return false;
    memcpy(translation, state->translations[slot], sizeof(state->translations[slot]));
    *angle = (float)(uint16_t)state->angles[slot] * (2.0f * PI / 65536.0f);
    return true;
}

static void FreePackage(SCNMap_State* state, int package) {
    if (package < 0)
        return;
    state->freed[package / 32] |= 1u << (package % 32);
    if (!IsLoaded(state, package))
        return;
    state->loaded[package / 32] &= ~(1u << (package % 32));
    for (int s = 0; s < SCNMAP_SLOTS; s++) {
        if (state->slotPackages[s] == (uint8_t)package)
            FreeSlot(state, s);
    }
}

void SCNMap_Init(const SCNMap_Setup* setup, SCNMap_State* state) {
    memset(state, 0, sizeof(*state));
    state->marker = SCNMAP_MARKER;
    memset(state->slotPackages, SCNMAP_SLOT_FREE, sizeof(state->slotPackages));
    for (int s = 0; s < SCNMAP_SLOTS; s++)
        state->opacity[s] = 1.0f;
    state->scroll = (int8_t)setup->scroll;
    for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
        state->preloads[s] = (int8_t)setup->preloads[s];
    state->fadeScroll = SCNMAP_SCROLL_NONE;
    // The models of the map (0x0C130B40)
    if (setup->mapTableCount > 0) {
        for (uint32_t s = 0; s < setup->mapTableCount; s++) {
            state->slotPackages[s] = SCNMAP_SLOT_MAP;
            state->slotModels[s] = (uint8_t)setup->mapTable[s];
        }
    } else if (setup->mapModels >= 0 && setup->mapPackages) {
        int count = setup->mapModels > 0 ? setup->mapModels : 1;
        for (int n = 0; n < count; n++) {
            char name[16];
            snprintf(name, sizeof(name), "mpk%02d", n);
            LoadPackage(setup, state, SCNMap_FindPackage(setup, name));
        }
    } else if (setup->mapModels >= 0) {
        for (int s = 0; s <= setup->mapModels; s++) {
            state->slotPackages[s] = SCNMAP_SLOT_MAP;
            state->slotModels[s] = (uint8_t)s;
        }
    }
    // Then the slots of MAPD are hidden (0x0C130FC4)
    state->displaySet |= setup->hiddenSlots;
    state->shown &= ~setup->hiddenSlots;
}

// The bits of a slot of the MAP models, of all of them if -1
static uint32_t SlotBits(uint32_t slot) {
    return slot == UINT32_MAX ? UINT32_MAX : slot < SCNMAP_SLOTS ? 1u << slot : 0;
}

bool SCNMap_Changes(int32_t id) {
    switch (id) {
    case SCNGAME_PACKAGE: case SCNGAME_MAP_DISPLAY: case SCNGAME_MAP_OPACITY: case SCNGAME_MAP_POSITION: case SCNGAME_SCROLL:
    case SCNGAME_SKY_WEATHER:
    case SCNGAME_BACK_COLORS: case SCNGAME_SKY_SHOWN: case SCNGAME_FOG: case SCNGAME_FOG_ENABLE: case SCNGAME_FOG_SET:
    case SCNGAME_WEATHER_ENABLE: case SCNGAME_WEATHER: case SCNGAME_RAIN_SNOW: case SCNGAME_WEATHER_AREA: case SCNGAME_MIRROR:
    case SCNGAME_WATER: case SCNGAME_PARTICLE_SPRAY: case SCNGAME_SMOKE:
    case SCNGAME_LIGHT_GROUP: case SCNGAME_LIGHTS_RESET: case SCNGAME_LIGHT: case SCNGAME_AMBIENT:
    case SCNGAME_LIGHT_RESET: case SCNGAME_LIGHT_ENABLE: case SCNGAME_DIRECTIONAL_LIGHT: case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT: case SCNGAME_LIGHT_SETUP:
    case SCNGAME_CHARACTER_LIGHTS: case SCNGAME_CHARACTER_LIGHT_COLOR: case SCNGAME_OWN_LIGHT: case SCNGAME_OWN_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT_MODE: case SCNGAME_ITEM_MODEL: case SCNGAME_BAKE_LIGHTS: case SCNGAME_SLOT_SUN:
    case SCNGAME_CHARACTER_SUN:
        return true;
    default:
        return false;
    }
}

// The end of a crossfade (0x0C09B5F8): the scroll that appeared is shown, and its slot is emptied if asked
static void EndFade(SCNMap_State* state) {
    if (!state->fading)
        return;
    state->scroll = state->fadeScroll;
    if (state->fadeFree == SCNMAP_SET)
        state->preloads[state->fadeSlot] = SCNMAP_SCROLL_NONE;
    else if (state->fadeFree == SCNMAP_VARIES)
        state->preloads[state->fadeSlot] = SCNMAP_SCROLL_UNKNOWN;
    state->fading = 0;
    state->fadeScroll = SCNMAP_SCROLL_NONE;
}

// The game counts the frames of a crossfade down every frame before it draws the sky, and ends it when the count goes
// below 0 (0x0C09B6FA): frames + 1 frames after the call. A crossfade started before the run with time has ended
void SCNMap_Advance(SCNMap_State* state, int32_t frame) {
    if (!state->fading || frame == INT32_MIN)
        return;
    if (state->fadeStart == INT32_MIN || (int64_t)frame - state->fadeStart > state->fadeFrames)
        EndFade(state);
}

float SCNMap_FadeAlpha(const SCNMap_State* state, int32_t frame) {
    if (!state->fading || state->fadeStart == INT32_MIN || state->fadeFrames <= 0)
        return 0.0f;
    float alpha = (float)((int64_t)frame - state->fadeStart) / (float)state->fadeFrames;
    return alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
}

// ScrollSprite (0x0B4, handler 0x0C16B98E)
static void ScrollCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    uint32_t operation = call->values[0];
    bool slotKnown = operation == 1 ? Known(call, 3) : Known(call, 2);
    uint32_t slot = operation == 1 ? call->values[3] : call->values[2];
    switch (operation) {
    case 0:     // (folder, file): the scroll shown (0x0C099E06), after the end of a crossfade
        EndFade(state);
        state->scroll = MapSetup_ScrollOfName(call->name);
        break;
    case 1:     // (folder, file, slot): a slot (0x0C099EDE)
        if (!slotKnown) {
            for (int s = 0; s < SCNMAP_SCROLL_SLOTS; s++)
                state->preloads[s] = SCNMAP_SCROLL_UNKNOWN;
        } else if (slot < SCNMAP_SCROLL_SLOTS)
            state->preloads[slot] = MapSetup_ScrollOfName(call->name);
        break;
    case 2:     // (free, slot): shows the scroll of the slot if it has one (0x0C099F94), and empties it if free
        EndFade(state);
        if (!slotKnown)
            state->scroll = SCNMAP_SCROLL_UNKNOWN;
        else if (slot < SCNMAP_SCROLL_SLOTS && state->preloads[slot] != SCNMAP_SCROLL_NONE) {
            state->scroll = state->preloads[slot];
            if (!Known(call, 1))
                state->preloads[slot] = SCNMAP_SCROLL_UNKNOWN;
            else if (call->values[1] != 0)
                state->preloads[slot] = SCNMAP_SCROLL_NONE;
        }
        break;
    case 3:     // (free, slot, frames): crossfades to the scroll of the slot, unless one is going on (0x0C09B50E)
        if (state->fading)
            break;
        if (!slotKnown)
            state->scroll = SCNMAP_SCROLL_UNKNOWN;
        else if (slot < SCNMAP_SCROLL_SLOTS && state->preloads[slot] != SCNMAP_SCROLL_NONE) {
            state->fading = 1;
            state->fadeScroll = state->preloads[slot];
            state->fadeSlot = (uint8_t)slot;
            state->fadeFree = !Known(call, 1) ? SCNMAP_VARIES : call->values[1] == 1 ? SCNMAP_SET : SCNMAP_UNSET;
            state->fadeStart = call->frame;
            state->fadeFrames = Known(call, 3) ? (int32_t)call->values[3] : 0;
        }
        break;
    case 4:     // (angle): shorts added to the angles of the camera (0x0C1F8DD8, where the map starts with its SCOF chunk,
    case 5:     // and 0x0C1F8DDC), that the skies loaded later keep
        if (Known(call, 1)) {
            state->scrollAngles[operation - 4] = (int16_t)call->values[1];
            state->scrollAnglesSet |= (uint8_t)(1u << (operation - 4));
        }
        break;
    default:
        break;
    }
}

// Mirror (0x0C0F4AC6): a NULL plane removes the reflection; else the reflection in the plane, turned around its point if
// the angles aren't NULL
static void MirrorCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0)) {
        state->mirror = SCNMAP_VARIES;
        return;
    }
    if (call->values[0] == 0) {
        state->mirror = SCNMAP_UNSET;
        return;
    }
    bool turned = !Known(call, 1) || call->values[1] != 0;
    uint16_t needed = turned ? 0x1FF : 0x3F;
    state->mirror = Known(call, 1) && (call->mirrorKnown & needed) == needed ? SCNMAP_SET : SCNMAP_VARIES;
    state->mirrorTurned = turned;
    FloatsFromBits(state->mirrorPlane, call->mirror, 6);
    for (int v = 0; v < 3; v++)
        state->mirrorAngles[v] = turned ? (int32_t)call->mirror[6 + v] : 0;
}

// FogSet (0x128, handler 0x0C16BA1A): the fog of the set and its enable flag, the colors of the background, the clear
// color (0x0C09B366, which also sets the flag) and the flag (0x0C09B376, the value at 0x18 of the BACK chunk)
static void FogSetCall(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= setup->fogSetCount)
        return;
    const MAPINFO_Fog* set = &setup->fogSets[call->values[0]];
    state->fog = SCNMAP_SET;
    state->fogValues[0] = set->nearDistance;
    state->fogValues[1] = set->farDistance;
    state->fogValues[2] = set->density;
    state->fogColor = set->color;
    state->fogEnabled = SCNMAP_SET;
    state->fogOn = set->enabled;
    if (set->hasBack) {
        state->back = SCNMAP_SET;
        memcpy(state->backColors, set->back, sizeof(state->backColors));
        state->clearColorSet = SCNMAP_SET;
        state->clearColor = set->clear;
        state->clear = SCNMAP_SET;
        state->clearFlag = set->clearFlag != 0;
    }
}

// Package: a package of the map loaded (0, 8 from an AFS file) or freed (6)
static void PackageCall(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call) {
    if (!KnownAll(call, 0, 2) || call->values[0] != 0)
        return;
    bool loads = call->values[1] == 0 || call->values[1] == 8;
    if (loads && call->name[0] == '\0')
        state->unknownLoads++;
    else if (loads)
        LoadPackage(setup, state, SCNMap_FindPackage(setup, call->name));
    else if (call->values[1] == 6 && call->name[0] != '\0')
        FreePackage(state, SCNMap_FindPackage(setup, call->name));
}

static void DisplayCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= SCNMAP_SLOTS)
        return;
    uint32_t bit = 1u << call->values[0];
    state->displaySet |= bit;
    state->displayVaries &= ~bit;
    state->shown &= ~bit;
    if (!Known(call, 1))
        state->displayVaries |= bit;
    else if (call->values[1] != 0)
        state->shown |= bit;
}

// SkyWeather (0x175): the weather module of the sky started or stopped, the scroll that it chooses, and what it sets
static void SkyWeatherCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    switch (call->values[0]) {
    case SCNSKY_START:
    case SCNSKY_CHOOSE:
        if (call->values[0] == SCNSKY_START)
            state->airStopped = 0;
        EndFade(state);
        state->scroll = SCNMAP_SCROLL_WEATHER;
        break;
    case SCNSKY_STOP:
        state->airStopped = 1;
        break;
    case 15:
        // Whether the module gives the colors of its tables to the particles every frame (0x0C1BCB68)
        SetFlag(call, 1, &state->tableColors, &state->tableColorsOn);
        break;
    case SCNSKY_AIR_LIGHT_OP:
        // The light of the weather module switched off (e.g. before the night of the shrine of the cutscene of
        // seqdata0.bin of NZOM in scene/03/mend, lit by the group of lights) or on
        SetFlag(call, 1, &state->airLight, &state->airLightOn);
        break;
    case SCNSKY_AIR_BACK_OP:
        // Its colors of the background switched off (e.g. before the last cutscenes of scene/03/mend, which set others)
        // or on
        SetFlag(call, 1, &state->airBack, &state->airBackOn);
        break;
    case SCNSKY_AIR_SET_OP:
    case SCNSKY_AIR_CLEAR_OP: {
        if (!Known(call, 1)) {
            state->airLight = state->airBack = SCNMAP_VARIES;
            break;
        }
        bool on = call->values[0] == SCNSKY_AIR_SET_OP;
        if (call->values[1] & SCNSKY_AIR_LIGHT) {
            state->airLight = SCNMAP_SET;
            state->airLightOn = on;
        }
        if (call->values[1] & SCNSKY_AIR_BACK) {
            state->airBack = SCNMAP_SET;
            state->airBackOn = on;
        }
        break;
    }
    default:
        break;
    }
}

// BackColors: the colors of the background (0), the clear color, which also sets its flag (2), and the flag (4)
static void BackColorsCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->values[0] == 0) {
        state->back = call->pointedKnown == 0xF ? SCNMAP_SET : SCNMAP_VARIES;
        memcpy(state->backColors, call->pointed, sizeof(state->backColors));
    } else if (call->values[0] == 2) {
        state->clear = SCNMAP_SET;
        state->clearFlag = 1;
        state->clearColorSet = Known(call, 1) ? SCNMAP_SET : SCNMAP_VARIES;
        state->clearColor = call->values[1];
    } else if (call->values[0] == 4)
        SetFlag(call, 1, &state->clear, &state->clearFlag);
}

static SCNMap_OwnLight* FindOwnLight(SCNMap_State* state, uint32_t character) {
    for (uint8_t i = 0; i < state->ownLightCount; i++) {
        if (state->ownLights[i].character == character)
            return &state->ownLights[i];
    }
    return NULL;
}

static void DefaultLightColor(const SCNMap_State* state, float color[3]) {
    for (int c = 0; c < 3; c++)
        color[c] = state != NULL && state->characterLightColorSet ? state->characterLightColor[c] : SCNMAP_CHARACTER_LIGHT_COLOR;
}

// The calls that set the light of the characters (0x0C144A7C to 0x0C144B5E of 1ST_READ.BIN PAL, on the component REFB of
// a character): any of those of a character gives it its own color, which is black until the program gives it, except
// after a call that sets first its mode, which leaves it the color of the others. ItemModel creates the character with it
// (operation 5)
static void CharacterLightCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0))
        return;
    if (call->id == SCNGAME_CHARACTER_LIGHTS) {
        state->characterLightsOff = call->values[0] == 0;
        return;
    }
    bool color = (call->pointedKnown & 0xE) == 0xE;
    if (call->id == SCNGAME_CHARACTER_LIGHT_COLOR) {
        if (color) {
            state->characterLightColorSet = 1;
            FloatsFromBits(state->characterLightColor, call->pointed + 1, 3);
        }
        return;
    }
    if (call->id == SCNGAME_ITEM_MODEL && (call->values[0] != SCNMAP_ITEM_LIT || !Known(call, 1)))
        return;
    if (call->id == SCNGAME_OWN_LIGHT_COLOR ? !color : !Known(call, 1))
        return;
    int32_t angle = (call->pointedKnown & 1) ? (int32_t)call->pointed[0] : 0;
    if (call->id == SCNGAME_OWN_LIGHT_MODE && call->values[0] == 0) {
        state->characterLightMode = (uint8_t)call->values[1];
        state->characterLightAngle = angle;
        return;
    }
    uint32_t character = call->id == SCNGAME_ITEM_MODEL ? call->values[1] : call->values[0];
    SCNMap_OwnLight* light = FindOwnLight(state, character);
    if (light == NULL) {
        if (state->ownLightCount == SCNMAP_OWN_LIGHTS)
            return;
        light = &state->ownLights[state->ownLightCount++];
        *light = (SCNMap_OwnLight) { .character = character };
    }
    switch (call->id) {
    case SCNGAME_ITEM_MODEL:
        *light = (SCNMap_OwnLight) { .character = character, .created = 1, .switched = 1, .on = 1 };
        break;
    case SCNGAME_OWN_LIGHT:
        light->switched = 1;
        light->on = call->values[1] == 1;
        light->own = 1;
        break;
    case SCNGAME_OWN_LIGHT_COLOR:
        light->own = 1;
        light->copied = 0;
        FloatsFromBits(light->color, call->pointed + 1, 3);
        break;
    default:
        if (!light->own) {
            light->own = 1;
            light->copied = 1;
            DefaultLightColor(state, light->color);
        }
        light->mode = (uint8_t)call->values[1];
        light->angle = angle;
        break;
    }
}

bool SCNMap_CharacterLight(const SCNMap_State* state, uint32_t character, bool refBoard, bool human, SCNMap_Light* light) {
    *light = (SCNMap_Light) { 0 };
    const SCNMap_OwnLight* own = state != NULL ? FindOwnLight((SCNMap_State*)state, character) : NULL;
    bool created = own != NULL && own->created;
    if ((state != NULL && state->characterLightsOff) || (!refBoard && !human && !created) ||
        !(own != NULL && own->switched ? own->on : refBoard))
        return false;
    // Those of the persons without RefBoard are created with their own color
    bool ownFromStart = human && !refBoard && !created;
    if (ownFromStart || (own != NULL && own->own)) {
        if (own != NULL) {
            if (!(ownFromStart && own->copied))
                memcpy(light->color, own->color, sizeof(light->color));
            light->mode = own->mode;
            light->angle = own->angle;
        }
        return true;
    }
    DefaultLightColor(state, light->color);
    if (state != NULL) {
        light->mode = state->characterLightMode;
        light->angle = state->characterLightAngle;
    }
    return true;
}

static bool IsOutdoorGroup(const SCNMap_Setup* setup, uint32_t group) {
    return (setup->outdoorGroups & (1u << group)) != 0;
}

// The lights

// The default values of a light (0x0C0EB8B4), switched off
void SCNMap_ResetLight(SCNMap_LightState* light) {
    *light = (SCNMap_LightState) { SCNMAP_LIGHT_ALL, 0, 0, { 1.0f, 1.0f, 1.0f }, 1.0f, 2.0f, 0.25f, { 0.0f }, { 0.0f, -1.0f, 0.0f },
        SCNMAP_LIGHT_ANGLE_DEFAULT };
}

// The components of a color below 0.00001 are 0 (0x0C0EB0FC)
static void SetLightColor(SCNMap_LightState* light, const uint32_t bits[3]) {
    FloatsFromBits(light->color, bits, 3);
    for (int c = 0; c < 3; c++)
        light->color[c] = light->color[c] < 1e-5f ? 0.0f : light->color[c];
    light->set |= 1u << SCNMAP_LIGHT_COLOR_OP;
}

// LightControl (0x066). The game doesn't let the range nor its part be below 0.01
static void LightControlCall(SCNMap_LightState* light, const SCNMap_Call* call) {
    uint32_t operation = call->values[1];
    bool vector = (call->pointedKnown & 7) == 7;
    float value = Bytes_FloatFromBits(call->values[2]);
    switch (operation) {
    case SCNMAP_LIGHT_TYPE_OP:
        if (!Known(call, 2) || call->values[2] > SCNMAP_LIGHT_SPOT)
            return;
        light->type = (uint8_t)call->values[2];
        break;
    case SCNMAP_LIGHT_COLOR_OP:
        if ((call->pointedKnown & 0xE) == 0xE)
            SetLightColor(light, call->pointed + 1);
        return;
    case SCNMAP_LIGHT_INTENSITY_OP:
        if (!Known(call, 2))
            return;
        light->intensity = value;
        break;
    case SCNMAP_LIGHT_RANGE_OP:
        if (!Known(call, 2))
            return;
        light->range = fmaxf(value, 0.01f);
        break;
    case SCNMAP_LIGHT_ANGLE_OP:
        if (!Known(call, 2))
            return;
        light->angle = call->values[2];
        break;
    case SCNMAP_LIGHT_FULL_OP:
        if ((call->pointedKnown & 1) == 0)
            return;
        light->full = fmaxf(Bytes_FloatFromBits(call->pointed[0]), 0.01f);
        break;
    case SCNMAP_LIGHT_POSITION_OP:
        if (!vector)
            return;
        FloatsFromBits(light->position, call->pointed, 3);
        break;
    case SCNMAP_LIGHT_DIRECTION_OP:
        if (!vector)
            return;
        FloatsFromBits(light->direction, call->pointed, 3);
        break;
    default:
        return;
    }
    light->set |= (uint16_t)(1u << operation);
}

// LightSetup (0x112): the color, the intensity, then the direction, the position, the range and its part, or the direction,
// the position and, after 4 bytes unused, the part of the range and the angle
static void LightSetupCall(SCNMap_LightState* light, const SCNMap_Call* call) {
    static const uint16_t words[3] = { 0x7F, 0x1FF, 0x1BFF };
    uint32_t type = call->values[1];
    SCNMap_ResetLight(light);
    light->on = 1;
    light->type = type <= SCNMAP_LIGHT_SPOT ? (uint8_t)type : 0;
    if (type < SCNMAP_LIGHT_DIRECTIONAL || type > SCNMAP_LIGHT_SPOT ||
        (call->mirrorKnown & words[type - SCNMAP_LIGHT_DIRECTIONAL]) != words[type - SCNMAP_LIGHT_DIRECTIONAL])
        return;
    SetLightColor(light, call->mirror);
    light->intensity = Bytes_FloatFromBits(call->mirror[3]);
    FloatsFromBits(type == SCNMAP_LIGHT_POINT ? light->position : light->direction, call->mirror + 4, 3);
    if (type == SCNMAP_LIGHT_POINT) {
        light->range = fmaxf(Bytes_FloatFromBits(call->mirror[7]), 0.01f);
        light->full = fmaxf(Bytes_FloatFromBits(call->mirror[8]), 0.01f);
    } else if (type == SCNMAP_LIGHT_SPOT) {
        FloatsFromBits(light->position, call->mirror + 7, 3);
        light->full = fmaxf(Bytes_FloatFromBits(call->mirror[11]), 0.01f);
        light->angle = call->mirror[12];
    }
}

static void LightCall(SCNMap_State* state, const SCNMap_Call* call) {
    if (!Known(call, 0) || call->values[0] >= SCNMAP_LIGHTS)
        return;
    SCNMap_LightState* light = &state->lights[call->values[0]];
    switch (call->id) {
    case SCNGAME_LIGHT_RESET:
        SCNMap_ResetLight(light);
        break;
    case SCNGAME_LIGHT_ENABLE:
        // -1 asks for its state
        if (Known(call, 1) && call->values[1] <= 1) {
            light->on = (uint8_t)call->values[1];
            light->set |= SCNMAP_LIGHT_ON;
        }
        break;
    case SCNGAME_LIGHT:
        if (Known(call, 1))
            LightControlCall(light, call);
        break;
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT:
        SCNMap_ResetLight(light);
        light->on = 1;
        light->type = call->id == SCNGAME_DIRECTIONAL_LIGHT ? SCNMAP_LIGHT_DIRECTIONAL : call->id == SCNGAME_POINT_LIGHT ?
            SCNMAP_LIGHT_POINT : SCNMAP_LIGHT_SPOT;
        if ((call->pointedKnown & 7) == 7)
            FloatsFromBits(call->id == SCNGAME_DIRECTIONAL_LIGHT ? light->direction : light->position, call->pointed, 3);
        if (call->id == SCNGAME_SPOT_LIGHT && (call->mirrorKnown & 7) == 7)
            FloatsFromBits(light->direction, call->mirror, 3);
        break;
    case SCNGAME_LIGHT_SETUP:
        if (Known(call, 1))
            LightSetupCall(light, call);
        break;
    default:
        break;
    }
}

bool SCNMap_LightPosition(const SCNMap_Setup* setup, const SCNMap_State* state, uint32_t light, float position[3]) {
    if (light >= SCNMAP_LIGHTS || state->lightGroup >= MAPINFO_LIGHT_GROUPS)
        return false;
    bool set = (state->lights[light].set & (1u << SCNMAP_LIGHT_POSITION_OP)) != 0;
    memcpy(position, set ? state->lights[light].position : setup->lightPositions[state->lightGroup][light], 3 * sizeof(float));
    return true;
}

void SCNMap_Apply(const SCNMap_Setup* setup, SCNMap_State* state, const SCNMap_Call* call) {
    SCNMap_Advance(state, call->frame);
    switch (call->id) {
    case SCNGAME_PACKAGE:
        PackageCall(setup, state, call);
        break;
    case SCNGAME_MAP_DISPLAY:
        DisplayCall(state, call);
        break;
    case SCNGAME_MAP_OPACITY:
        if (KnownAll(call, 0, 2) && call->values[0] < SCNMAP_SLOTS) {
            float opacity = Bytes_FloatFromBits(call->values[1]);
            state->opacitySet |= 1u << call->values[0];
            state->opacity[call->values[0]] = opacity > 1.0f ? 1.0f : opacity;
        }
        break;
    case SCNGAME_MAP_POSITION:
        PlaceCall(state, call);
        break;
    case SCNGAME_SCROLL:
        ScrollCall(state, call);
        break;
    case SCNGAME_SKY_WEATHER:
        SkyWeatherCall(state, call);
        break;
    case SCNGAME_WEATHER_ENABLE:
        if (Known(call, 0) && call->values[0] == 1)
            SetFlag(call, 1, &state->weather, &state->weatherOn);
        break;
    case SCNGAME_LIGHT_GROUP:
        if (Known(call, 0) && call->values[0] < MAPINFO_LIGHT_GROUPS) {
            // The programs only choose lamps of an exterior over others for the cutscenes that they play when the night
            // falls with the map open (YORU in d000, NIGHT in mksg). The emulation starts the map at the hour of the
            // cutscene, already at night, but in the game it started by day: without what a start at night does
            if (state->lamps && IsOutdoorGroup(setup, state->lightGroup) && IsOutdoorGroup(setup, call->values[0])) {
                state->baked = 0;
                memset(state->characterSun, SCNMAP_UNSET, sizeof(state->characterSun));
            }
            state->lightGroup = (uint8_t)call->values[0];
            state->ambientSet = SCNMAP_UNSET;
            memset(state->lights, 0, sizeof(state->lights));
            state->sun = SCNMAP_SET;
            state->sunOn = 0;
            state->lamps = 1;
        }
        break;
    case SCNGAME_LIGHTS_RESET:
        // The light 0 is the only one on in the mode 1 (0x0C0EB920), and the weather module gives it the values of the hour
        state->sun = SCNMAP_SET;
        state->sunOn = Known(call, 0) && call->values[0] == SCNMAP_LIGHTS_SUN;
        state->lamps = 0;
        for (int l = 0; l < SCNMAP_LIGHTS; l++)
            SCNMap_ResetLight(&state->lights[l]);
        state->lights[0].on = state->sunOn;
        state->lights[0].type = state->sunOn ? SCNMAP_LIGHT_DIRECTIONAL : 0;
        state->ambientSet = SCNMAP_SET;
        for (int c = 0; c < 3; c++)
            state->ambient[c] = 0.3f;
        break;
    case SCNGAME_BAKE_LIGHTS:
        if (KnownAll(call, 0, 2) && call->values[1] <= 1) {
            uint32_t slots = SlotBits(call->values[0]);
            state->baked = call->values[1] == 1 ? state->baked | slots : state->baked & ~slots;
            if (call->values[1] == 1)
                state->bakedGroup = state->lightGroup;
        }
        break;
    case SCNGAME_SLOT_SUN:
        if (KnownAll(call, 0, 2))
            state->slotSun = call->values[1] != 0 ? state->slotSun | SlotBits(call->values[0]) :
                state->slotSun & ~SlotBits(call->values[0]);
        break;
    case SCNGAME_CHARACTER_SUN:
        if (KnownAll(call, 0, 2) && call->values[0] < 2)
            state->characterSun[call->values[0]] = call->values[1] != 0 ? 2 : 1;
        break;
    case SCNGAME_AMBIENT:
        // The first value is replaced by the luminance of the color
        if ((call->pointedKnown & 0xE) == 0xE) {
            state->ambientSet = SCNMAP_SET;
            FloatsFromBits(state->ambient, call->pointed + 1, 3);
        }
        break;
    case SCNGAME_LIGHT:
    case SCNGAME_LIGHT_RESET:
    case SCNGAME_LIGHT_ENABLE:
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
    case SCNGAME_SPOT_LIGHT:
    case SCNGAME_LIGHT_SETUP:
        LightCall(state, call);
        break;
    case SCNGAME_CHARACTER_LIGHTS:
    case SCNGAME_CHARACTER_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT:
    case SCNGAME_OWN_LIGHT_COLOR:
    case SCNGAME_OWN_LIGHT_MODE:
    case SCNGAME_ITEM_MODEL:
        CharacterLightCall(state, call);
        break;
    case SCNGAME_WEATHER:
        MapWeather_WeatherCall(state, call);
        break;
    case SCNGAME_RAIN_SNOW:
        MapWeather_RainSnowCall(state, call);
        break;
    case SCNGAME_WEATHER_AREA:
        MapWeather_AreaCall(state, call);
        break;
    case SCNGAME_BACK_COLORS:
        BackColorsCall(state, call);
        break;
    case SCNGAME_SKY_SHOWN:
        state->skyHidden = !Known(call, 0) ? SCNMAP_VARIES : call->values[0] == 0 ? SCNMAP_SET : SCNMAP_UNSET;
        break;
    case SCNGAME_FOG:
        state->fog = call->pointedKnown == 0xF ? SCNMAP_SET : SCNMAP_VARIES;
        FloatsFromBits(state->fogValues, call->pointed, 3);
        state->fogColor = call->pointed[3];
        state->fogEnabled = SCNMAP_SET;
        state->fogOn = 1;
        break;
    case SCNGAME_FOG_ENABLE:
        SetFlag(call, 0, &state->fogEnabled, &state->fogOn);
        break;
    case SCNGAME_FOG_SET:
        FogSetCall(setup, state, call);
        break;
    case SCNGAME_MIRROR:
        MirrorCall(state, call);
        break;
    case SCNGAME_WATER:
        MapEffects_WaterCall(state, call);
        break;
    case SCNGAME_PARTICLE_SPRAY:
        MapEffects_ParticlesCall(state, call);
        break;
    case SCNGAME_SMOKE:
        MapEffects_SmokeCall(state, call);
        break;
    default:
        break;
    }
}

bool SCNMap_IsPackageKnown(const SCNMap_Setup* setup, const SCNMap_State* state, const char* name, bool* loaded) {
    int package = SCNMap_FindPackage(setup, name);
    if (package < 0)
        return false;
    *loaded = IsLoaded(state, package);
    return true;
}

int SCNMap_SlotOf(const SCNMap_Setup* setup, const SCNMap_State* state, int package, const char* model) {
    int index = SCNMap_ModelIndex(setup, package, model);
    for (int s = 0; index >= 0 && s < SCNMAP_SLOTS; s++) {
        if (state->slotPackages[s] == (uint8_t)package && state->slotModels[s] == (uint8_t)index)
            return s;
    }
    return -1;
}

// The emulation

// The words (at most 6) pointed by an argument: returns their known bits (bit i: words[i])
static uint32_t ReadWords(const VM_Call* call, uint32_t argument, VM_Memory* memory, uint32_t* words, uint32_t count) {
    uint8_t bytes[24];
    uint32_t known = 0, knownWords = 0;
    if (memory == NULL || !VM_Known(call, argument) ||
        !VM_ReadMemory(memory, call->values[argument], count * 4, bytes, &known))
        return 0;
    memcpy(words, bytes, count * 4);
    for (uint32_t w = 0; w < count; w++) {
        if (((known >> (w * 4)) & 0xF) == 0xF)
            knownWords |= 1u << w;
    }
    return knownWords;
}

static void ReadPointed(const VM_Call* call, uint32_t argument, VM_Memory* memory, SCNMap_Call* out) {
    out->pointedKnown = (uint8_t)ReadWords(call, argument, memory, out->pointed, 4);
}

// The words pointed by an argument into out->mirror from first, unless it is NULL
static void ReadMirrorWords(const VM_Call* call, uint32_t argument, VM_Memory* memory, uint32_t first, uint32_t count,
    SCNMap_Call* out) {
    if (VM_Known(call, argument) && call->values[argument] != 0)
        out->mirrorKnown |= (uint16_t)(ReadWords(call, argument, memory, out->mirror + first, count) << first);
}

// The values of LightSetup: the last words are only read by some types
static void ReadLightSetup(const VM_Call* call, VM_Memory* memory, SCNMap_Call* out) {
    if (!VM_Known(call, 2))
        return;
    VM_Call last = *call;
    last.values[2] += 6 * sizeof(uint32_t);
    ReadMirrorWords(call, 2, memory, 0, 6, out);
    ReadMirrorWords(&last, 2, memory, 6, 6, out);
    last.values[2] += 6 * sizeof(uint32_t);
    ReadMirrorWords(&last, 2, memory, 12, 1, out);
}

// The folder and the name of a file given by two arguments
static void ReadPath(const BC_Program* program, const VM_Call* call, uint32_t first, char path[SCNMAP_WATER_NAME]) {
    char folder[SCNMAP_WATER_NAME], name[SCNMAP_WATER_NAME];
    VM_DataString(program, call->values[first], folder, sizeof(folder));
    VM_DataString(program, call->values[first + 1], name, sizeof(name));
    snprintf(path, SCNMAP_WATER_NAME, "%s/%s", folder, name);
}

static void ReadPackage(const BC_Program* program, const VM_Call* call, SCNMap_Call* out) {
    if (!VM_KnownAll(call, 0, 2) || call->values[0] != 0)
        return;
    char text[SCNMAP_NAME_SIZE];
    uint32_t operation = call->values[1], name = operation == 0 ? 3 : 2;
    if ((operation == 0 || operation == 6) && VM_Known(call, name)) {
        VM_DataString(program, call->values[name], text, sizeof(text));
        SCNMap_PackageName(text, out->name, sizeof(out->name));
    } else if (operation == 8 && VM_KnownAll(call, 2, 2)) {
        // The AFS file, by the address of its name (SCNMap_Answer), and the entry of the PKF
        VM_DataString(program, call->values[2], text, sizeof(text));
        if (text[0] != '\0') {
            char afs[SCNMAP_NAME_SIZE + 8];
            snprintf(afs, sizeof(afs), "%s#%03u", text, call->values[3]);
            SCNMap_PackageName(afs, out->name, sizeof(out->name));
        }
    }
}

static void ReadWater(const BC_Program* program, const VM_Call* call, VM_Memory* memory, SCNMap_Call* out) {
    switch (call->values[0]) {
    // The new position or the offset of the spray, 3 floats pointed by argument 2
    case SCNMAP_WATER_POSITION:
    case SCNMAP_WATER_OFFSET:
        ReadPointed(call, 2, memory, out);
        break;
    case SCNMAP_WATER_CREATE:
        if (call->count >= 7 && VM_KnownAll(call, 2, 4)) {
            ReadPointed(call, 1, memory, out);
            ReadPath(program, call, 2, out->texture);
            ReadPath(program, call, 4, out->model);
        }
        break;
    // The texture of the foam or of the wake, the file of the speeds of the waves or of the alpha of the wake
    case SCNMAP_WATER_FOAM:
    case SCNMAP_WATER_SPEED_FILE:
    case SCNMAP_WATER_WAKE:
    case SCNMAP_WATER_WAKE_ALPHA:
        if (VM_KnownAll(call, 2, 2))
            ReadPath(program, call, 2, out->texture);
        break;
    // The spray: its position pointed by argument 2, its texture (folder and name, or shibu.pvr for 201)
    case SCNMAP_WATER_SPRAY:
    case SCNMAP_WATER_SPRAY_SHIBU:
        ReadPointed(call, 2, memory, out);
        if (call->values[0] == SCNMAP_WATER_SPRAY_SHIBU)
            snprintf(out->texture, sizeof(out->texture), "model/object/shibu.pvr");
        else if (VM_KnownAll(call, 3, 2))
            ReadPath(program, call, 3, out->texture);
        break;
    default:
        break;
    }
}

// The two vectors of the creation of an emitter (position, spread), of its velocity (velocity, random part) and of the
// place of a smoke
static void ReadEmitter(const VM_Call* call, VM_Memory* memory, SCNMap_Call* out) {
    bool smoke = call->id == SCNGAME_SMOKE;
    uint32_t operation = call->values[0];
    bool create = operation == (smoke ? SCNMAP_SMOKE_CREATE : SCNMAP_PARTICLES_CREATE);
    if (!create && operation != SCNMAP_PARTICLES_VELOCITY && !(smoke && operation == SCNMAP_SMOKE_PLACE))
        return;
    uint32_t first = create ? 1 : 2;
    for (uint32_t v = 0; v < 2; v++)
        ReadMirrorWords(call, first + v, memory, v * 3, 3, out);
}

bool SCNMap_ReadCall(const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame, SCNMap_Call* out) {
    if (!SCNMap_Changes(call->id))
        return false;
    memset(out, 0, sizeof(*out));
    out->frame = frame;
    out->address = call->address;
    out->id = call->id;
    out->count = call->count < VM_MAX_ARGUMENTS ? call->count : VM_MAX_ARGUMENTS;
    memcpy(out->values, call->values, out->count * sizeof(uint32_t));
    out->known = (uint16_t)(call->known & ((1u << out->count) - 1));
    bool known = VM_Known(call, 0);
    switch (call->id) {
    case SCNGAME_PACKAGE:
        ReadPackage(program, call, out);
        break;
    case SCNGAME_SCROLL:
        if (known && call->values[0] <= 1 && VM_Known(call, 2))
            VM_DataString(program, call->values[2], out->name, sizeof(out->name));
        break;
    case SCNGAME_BACK_COLORS:
        if (known && call->values[0] == 0)
            ReadPointed(call, 1, memory, out);
        break;
    case SCNGAME_FOG:
    case SCNGAME_AMBIENT:
    case SCNGAME_CHARACTER_LIGHT_COLOR:
        ReadPointed(call, 0, memory, out);
        break;
    case SCNGAME_OWN_LIGHT_MODE:
        // No angle: 0
        if (VM_Known(call, 2) && call->values[2] == 0)
            out->pointedKnown = 1;
        else
            ReadPointed(call, 2, memory, out);
        break;
    case SCNGAME_MAP_POSITION:
    case SCNGAME_OWN_LIGHT_COLOR:
    case SCNGAME_DIRECTIONAL_LIGHT:
    case SCNGAME_POINT_LIGHT:
        ReadPointed(call, 1, memory, out);
        break;
    case SCNGAME_SPOT_LIGHT:
        ReadPointed(call, 1, memory, out);
        if (VM_Known(call, 2))
            ReadMirrorWords(call, 2, memory, 0, 3, out);
        break;
    case SCNGAME_LIGHT:
        ReadPointed(call, 2, memory, out);
        break;
    case SCNGAME_LIGHT_SETUP:
        ReadLightSetup(call, memory, out);
        break;
    case SCNGAME_MIRROR:
        // The plane and its angles
        ReadMirrorWords(call, 0, memory, 0, 6, out);
        if (known && call->values[0] != 0)
            ReadMirrorWords(call, 1, memory, 6, 3, out);
        break;
    case SCNGAME_WATER:
        if (known)
            ReadWater(program, call, memory, out);
        break;
    case SCNGAME_PARTICLE_SPRAY:
    case SCNGAME_SMOKE:
        if (known)
            ReadEmitter(call, memory, out);
        break;
    default:
        break;
    }
    return true;
}

bool SCNMap_Answer(const VM_Call* call, VM_Answer* answer) {
    if (!VM_Known(call, 0))
        return false;
    uint32_t operation = call->values[0], value;
    if (call->id == SCNGAME_WEATHER_AREA && (operation == 1 || operation == 6 || operation == 8))
        value = ObjectHandle(HANDLE_AREA, call->address);
    else if (call->id == SCNGAME_WATER && operation == SCNMAP_WATER_CREATE)
        value = ObjectHandle(HANDLE_WATER, call->address);
    else if ((call->id == SCNGAME_PARTICLE_SPRAY && operation == SCNMAP_PARTICLES_CREATE) ||
        (call->id == SCNGAME_SMOKE && operation == SCNMAP_SMOKE_CREATE))
        value = ObjectHandle(HANDLE_EMITTER, call->address);
    else if (call->id == SCNGAME_PACKAGE && operation == 1 && VM_Known(call, 1) && call->values[1] == 0 && VM_Known(call, 3))
        value = call->values[3];
    else
        return false;
    *answer = (VM_Answer) { .known = true, .value = value };
    return true;
}

// The state kept, or else that of the start of the map (returns false)
static bool CheckState(const SCNMap_Setup* setup, bool known, SCNMap_State* state) {
    if (known && state->marker == SCNMAP_MARKER)
        return true;
    SCNMap_Init(setup, state);
    return false;
}

bool SCNMap_Load(const SCNMap_Setup* setup, VM_Memory* memory, SCNMap_State* state) {
    return CheckState(setup, VM_LoadGame(memory, VM_GAME_BASE + SCNMAP_GAME_OFFSET, sizeof(*state), state), state);
}

bool SCNMap_FromSnapshot(const SCNMap_Setup* setup, const VM_Snapshot* snapshot, SCNMap_State* state) {
    return CheckState(setup, VM_LoadSnapshotGame(snapshot, VM_GAME_BASE + SCNMAP_GAME_OFFSET, sizeof(*state), state), state);
}

void SCNMap_Store(VM_Memory* memory, const SCNMap_State* state) {
    VM_StoreGame(memory, VM_GAME_BASE + SCNMAP_GAME_OFFSET, sizeof(*state), state);
}

bool SCNMap_Run(const SCNMap_Setup* setup, const BC_Program* program, const VM_Call* call, VM_Memory* memory, int32_t frame,
    SCNMap_Call* out) {
    if (setup == NULL || !SCNMap_ReadCall(program, call, memory, frame, out))
        return false;
    SCNMap_State state;
    SCNMap_Load(setup, memory, &state);
    SCNMap_Apply(setup, &state, out);
    SCNMap_Store(memory, &state);
    return true;
}

static void CopyBit(uint32_t* to, uint32_t from, uint32_t bit) {
    *to = (*to & ~bit) | (from & bit);
}

void SCNMap_AddPackages(const SCNMap_State* start, SCNMap_State* state) {
    for (uint32_t s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t p = start->slotPackages[s];
        if (p >= SCNMAP_PACKAGES || state->slotPackages[s] != SCNMAP_SLOT_FREE || IsLoaded(state, p) || !IsLoaded(start, p))
            continue;
        // Freed on the path: not one that it doesn't follow. E.g. MPK00, the whole house of the jomo maps, during the dreams
        if ((state->freed[p / 32] >> (p % 32)) & 1)
            continue;
        uint32_t bit = 1u << s;
        state->slotPackages[s] = p;
        state->slotModels[s] = start->slotModels[s];
        CopyBit(&state->displaySet, start->displaySet, bit);
        CopyBit(&state->shown, start->shown, bit);
        CopyBit(&state->displayVaries, start->displayVaries, bit);
        CopyBit(&state->opacitySet, start->opacitySet, bit);
        state->opacity[s] = start->opacity[s];
        CopyBit(&state->placeSet, start->placeSet, bit);
        CopyBit(&state->placeVaries, start->placeVaries, bit);
        memcpy(state->translations[s], start->translations[s], sizeof(state->translations[s]));
        state->angles[s] = start->angles[s];
    }
    // Once all its models are placed
    for (uint32_t s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t p = state->slotPackages[s];
        if (p < SCNMAP_PACKAGES && IsLoaded(start, p))
            state->loaded[p / 32] |= 1u << (p % 32);
    }
}

bool SCNMap_IsFreed(const SCNMap_State* start, const SCNMap_State* state) {
    bool models = false;
    for (uint32_t s = 0; s < SCNMAP_SLOTS; s++) {
        uint8_t p = start->slotPackages[s];
        if (p == SCNMAP_SLOT_FREE)
            continue;
        if (p >= SCNMAP_PACKAGES || !((state->freed[p / 32] >> (p % 32)) & 1))
            return false;
        models = true;
    }
    return models;
}

void SCNMap_FindUnloaded(const SCNMap_Setup* setup, const BC_Program* program, uint32_t unloaded[SCNMAP_PACKAGE_WORDS]) {
    memset(unloaded, 0, SCNMAP_PACKAGE_WORDS * sizeof(uint32_t));
    for (uint32_t i = 0; i < program->callCount; i++) {
        const SH4_Call* call = &program->calls[i];
        if (!MapSetup_IsPackageCall(call, 6, 1))
            continue;
        char text[SCNMAP_NAME_SIZE], name[SCNMAP_NAME_SIZE];
        MapSetup_DataText(program, call->arguments[2].value, text, sizeof(text));
        SCNMap_PackageName(text, name, sizeof(name));
        int32_t package = SCNMap_FindPackage(setup, name);
        if (package >= 0)
            unloaded[package / 32] |= 1u << (package % 32);
    }
}
