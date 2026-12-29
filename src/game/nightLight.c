#include <stdlib.h>
#include <string.h>
#include "game/nightLight.h"
#include <raymath.h>

#define NIGHTLIGHT_BAKED    0x8     // Flag of the lamps that 0x170 adds to the map

static bool Reserve(NightLight* night, uint32_t count) {
    if (count <= night->capacity)
        return true;
    MT5Render_Light* lamps = realloc(night->lamps, count * sizeof(MT5Render_Light));
    if (lamps != NULL)
        night->lamps = lamps;
    uint16_t* ids = realloc(night->ids, count * sizeof(uint16_t));
    if (ids != NULL)
        night->ids = ids;
    if (lamps == NULL || ids == NULL)
        return false;
    night->capacity = count;
    return true;
}

// The lamps nearest to the camera, in the order of their distances. Returns their number
static uint32_t Nearest(const MT5Render_Light* lamps, uint32_t lampCount, Vector3 camera, MT5Render_Light* nearest) {
    float distances[NIGHTLIGHT_LAMPS];
    uint32_t count = 0;
    for (uint32_t i = 0; i < lampCount; i++) {
        float distance = Vector3Distance(camera, (Vector3) { lamps[i].position[0], lamps[i].position[1], lamps[i].position[2] });
        if (distance > NIGHTLIGHT_DISTANCE || (count == NIGHTLIGHT_LAMPS && distance >= distances[count - 1]))
            continue;
        uint32_t j = count < NIGHTLIGHT_LAMPS ? count++ : count - 1;
        for (; j > 0 && distances[j - 1] > distance; j--) {
            nearest[j] = nearest[j - 1];
            distances[j] = distances[j - 1];
        }
        nearest[j] = lamps[i];
        distances[j] = distance;
    }
    return count;
}

bool NightLight_Fill(NightLight* night, MapScene* scene, const SCNMap_State* state, Vector3 camera) {
    if (state == NULL || !state->lamps || !MapScene_IsOutdoorGroup(scene, state->lightGroup) ||
        !Reserve(night, MapScene_LightCount(scene)))
        return false;
    MT5Render_Lighting* lighting = &night->lighting;
    *lighting = (MT5Render_Lighting) { .lights = night->nearest };
    uint32_t count = MapScene_GroupLights(scene, state->lightGroup, 0, lighting->ambient, night->lamps, night->ids, night->capacity);
    for (uint32_t l = 0; l < count; l++) {
        if (night->ids[l] < SCNMAP_LIGHTS && (state->intensitySet & (1u << night->ids[l])))
            night->lamps[l].intensity = state->intensities[night->ids[l]];
    }
    lighting->lightCount = Nearest(night->lamps, count, camera, night->nearest);
    lighting->characterLights = MapScene_HasCharacterLights(scene, state->lightGroup);
    if (state->ambientSet == SCNMAP_SET)
        memcpy(lighting->ambient, state->ambient, sizeof(lighting->ambient));
    MapScene_AirAmbient(scene, state, lighting->ambient);
    // With the intensities of the file: LightGroup reads them again just before each call to 0x170 of these maps
    night->baked = (MT5Render_Lighting) { .lights = night->lamps };
    night->baked.lightCount = MapScene_GroupLights(scene, state->bakedGroup, NIGHTLIGHT_BAKED, night->baked.ambient, night->lamps, NULL,
        night->capacity);
    return true;
}

void NightLight_Free(NightLight* night) {
    free(night->lamps);
    free(night->ids);
    memset(night, 0, sizeof(*night));
}
