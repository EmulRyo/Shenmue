#include <stdlib.h>
#include <string.h>
#include "game/nightLight.h"
#include <raymath.h>

static bool Reserve(NightLight* night, uint32_t count) {
    if (count <= night->capacity)
        return true;
    MT5Render_Light* lamps = realloc(night->lamps, count * sizeof(MT5Render_Light));
    if (lamps != NULL)
        night->lamps = lamps;
    if (lamps == NULL)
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
        !Reserve(night, MapScene_LightCount(scene) + SCNMAP_LIGHTS))
        return false;
    MT5Render_Lighting* lighting = &night->lighting;
    MapScene_GroupLighting(scene, state->lightGroup, 0, state, lighting, night->lamps, night->capacity);
    lighting->lightCount = Nearest(night->lamps, lighting->lightCount, camera, night->nearest);
    lighting->lights = night->nearest;
    // As the file has them: LightGroup reads them again just before each call to 0x170 of these maps
    MapScene_GroupLighting(scene, state->bakedGroup, MAPSCENE_LIGHT_BAKED, NULL, &night->baked, night->lamps, night->capacity);
    night->baked.characterLights = false;
    return true;
}

void NightLight_Free(NightLight* night) {
    free(night->lamps);
    memset(night, 0, sizeof(*night));
}
