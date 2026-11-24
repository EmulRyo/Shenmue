#include <math.h>
#include <string.h>
#include "core/bytes.h"
#include "scenario/scnSky.h"
#include "scenario/scnVm.h"
#include "scenario/scnWeather.h"

// The default parameters of the particles, set when the game starts (0x0C1BC36C, values at 0x0C2AFEE8)
void SCNWeather_Defaults(SCNWeather* out) {
    static const uint32_t colors[SCNMAP_PARTICLES] = { 0x15B7B9BB, 0xE8CDC8D1, 0xA0FFFFFF };
    static const float sizes[SCNMAP_PARTICLES][2] = { { 0.0035f, 0.15f }, { 0.08f, 0.0f }, { 0.15f, 0.0f } };
    static const float velocities[2][3] = { { 0.0f, -0.28f, 0.0f }, { 0.0f, -0.095f, 0.0f } };
    static const float randomVelocities[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.013f, 0.02f, 0.013f } };
    memcpy(out->colors, colors, sizeof(colors));
    memcpy(out->sizes, sizes, sizeof(sizes));
    memcpy(out->velocities, velocities, sizeof(velocities));
    memcpy(out->randomVelocities, randomVelocities, sizeof(randomVelocities));
    static const float farSizes[2][2] = { { 0.002f, 0.2f }, { 0.05f, 0.0f } };
    static const float farVelocities[2][3] = { { 0.0f, -0.18f, 0.0f }, { 0.0f, -0.05f, 0.0f } };
    static const float farRandomVelocities[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.032f, 0.02f, 0.032f } };
    memcpy(out->farSizes, farSizes, sizeof(farSizes));
    memcpy(out->farVelocities, farVelocities, sizeof(farVelocities));
    memcpy(out->farRandomVelocities, farRandomVelocities, sizeof(farRandomVelocities));
    static const float densities[SCNMAP_PARTICLES] = { 1.5f, 1.15f, 0.95f };
    memcpy(out->densities, densities, sizeof(densities));
}

// The value of a curve of WEATHER.BIN at the date for a level (the ripples follow the rain, the clouds CLUD)
static float Curve(const WEATHER_File* weather, const WEATHER_Date* date, SCNMap_LevelKind kind) {
    static const WEATHER_Curve curves[SCNMAP_LEVELS] = { WEATHER_CLOUDS, WEATHER_RAIN, WEATHER_SNOW, WEATHER_RAIN };
    return weather != NULL ? WEATHER_Intensity(weather, curves[kind], date) : 0.0f;
}

static float LevelAt(const SCNMap_Level* level, const WEATHER_File* weather, const WEATHER_Date* date,
    SCNMap_LevelKind kind, int32_t frame) {
    float curve = Curve(weather, date, kind);
    if (level->set == SCNMAP_UNSET)
        return curve;
    float to = level->toCurve ? curve : level->to;
    if (level->frames <= 0 || level->start == INT32_MIN || frame == INT32_MIN)
        return to;
    float t = (float)((int64_t)frame - level->start) / (float)level->frames;
    if (t >= 1.0f)
        return to;
    float from = level->fromCurve ? curve : level->from;
    return t <= 0.0f ? from : from + (to - from) * t;
}

void SCNWeather_At(const SCNMap_State* state, const WEATHER_File* weather, const WEATHER_Date* date, int32_t frame,
    SCNWeather* out) {
    memset(out, 0, sizeof(*out));
    SCNWeather_Defaults(out);
    if (state == NULL || state->weather != SCNMAP_SET || !state->weatherOn)
        return;
    out->enabled = true;
    for (int l = 0; l < SCNMAP_LEVELS; l++)
        out->levels[l] = LevelAt(&state->levels[l], weather, date, (SCNMap_LevelKind)l, frame);
    // The colors of the tables of the hours, given every frame while the program lets the module give them
    if (state->tableColors == SCNMAP_UNSET || (state->tableColors == SCNMAP_SET && state->tableColorsOn)) {
        SCNSky_Air air;
        SCNSky_AirAt(weather, date, &air);
        memcpy(out->colors, air.particles, sizeof(out->colors));
    }
    // The layers of the objects around the camera (the first one unless it was taken out, and those of the program),
    // and the boxes
    uint8_t cameraLayers = state->defaultOff ? 0 : (uint8_t)~state->particlesRemoved;
    for (int a = 0; a < SCNMAP_AREAS; a++) {
        const SCNMap_Area* area = &state->areas[a];
        if (area->handle == 0 || area->layers == 0)
            continue;
        if (!area->box)
            cameraLayers |= area->layers;
        else
            out->boxes[out->boxCount++] = *area;
    }
    static const float caps[SCNMAP_PARTICLES] = { 2.5f, 4.0f, 4.0f };
    for (int p = 0; p < SCNMAP_PARTICLES; p++) {
        if (state->densitySet & (1u << p))
            out->densities[p] = state->densities[p] < 0.0f ? 0.0f : state->densities[p] > caps[p] ? caps[p] : state->densities[p];
    }
    for (int p = 0; p < SCNMAP_PARTICLES; p++) {
        out->shown[p] = (cameraLayers & (1u << p)) != 0;
        if (state->colorSet & (1u << p))
            out->colors[p] = state->colors[p];
        if (state->sizeSet & (1u << p)) {
            out->sizes[p][0] = state->sizes[p][0];
            if (p == SCNMAP_PARTICLE_RAIN)
                out->sizes[p][1] = state->sizes[p][1];
            if (p < 2)
                memcpy(out->farSizes[p], out->sizes[p], sizeof(out->farSizes[p]));
        }
    }
    for (int p = 0; p < 2; p++) {
        if (state->motionSet & (1u << p)) {
            memcpy(out->velocities[p], state->velocities[p], sizeof(out->velocities[p]));
            memcpy(out->randomVelocities[p], state->randomVelocities[p], sizeof(out->randomVelocities[p]));
            memcpy(out->farVelocities[p], state->velocities[p], sizeof(out->farVelocities[p]));
            memcpy(out->farRandomVelocities[p], state->randomVelocities[p], sizeof(out->farRandomVelocities[p]));
        }
    }
}

bool SCNWeather_TableEntry(const BC_Program* program, const SCNMap_VolumeTable* table, uint32_t index, SCNMap_Volume* volume,
    float center[3], float* radius) {
    if (program == NULL || table->address == 0 || index >= table->count)
        return false;
    int64_t offset = VM_DataOffset(program, table->address);
    if (offset < 0)
        return false;
    const SCN_Header* header = &program->scn->header;
    uint64_t start = (uint64_t)header->dataStart + (uint64_t)offset + (uint64_t)index * SCNWEATHER_VOLUME_SIZE;
    uint32_t end = header->end < header->size ? header->end : header->size;
    if (start + SCNWEATHER_VOLUME_SIZE > end)
        return false;
    const uint8_t* entry = program->scn->data + start;
    float values[SCNWEATHER_VOLUME_SIZE / 4];
    for (uint32_t v = 0; v < SCNWEATHER_VOLUME_SIZE / 4; v++) {
        uint32_t bits = Bytes_ReadU32(entry + v * 4);
        memcpy(&values[v], &bits, sizeof(float));
    }
    volume->set = SCNMAP_SET;
    memcpy(volume->points, values, sizeof(volume->points));
    volume->bottom = values[8];
    volume->top = values[9];
    memcpy(center, &values[10], 3 * sizeof(float));
    *radius = values[13];
    return true;
}

static float Dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// The test of the view of the game (0x0C093FF0): the sphere in front of the camera up to the far distance, and inside
// the angles of the view
static bool InView(const float center[3], float radius, const float camera[3], const float forward[3], const float up[3],
    float tanX, float tanY) {
    float d[3] = { center[0] - camera[0], center[1] - camera[1], center[2] - camera[2] };
    float right[3] = { forward[1] * up[2] - forward[2] * up[1], forward[2] * up[0] - forward[0] * up[2],
        forward[0] * up[1] - forward[1] * up[0] };
    float rightLength = sqrtf(Dot(right, right));
    if (rightLength <= 0.0f)
        return false;
    for (int c = 0; c < 3; c++)
        right[c] /= rightLength;
    float trueUp[3] = { right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
        right[0] * forward[1] - right[1] * forward[0] };
    float depth = Dot(d, forward), x = Dot(d, right), y = Dot(d, trueUp);
    if (depth + radius < 0.0f || depth - radius > SCNWEATHER_VOLUME_FAR)
        return false;
    float depthRadius = depth + radius;
    return fabsf(x) <= tanX * depthRadius + radius && fabsf(y) <= tanY * depthRadius + radius;
}

uint32_t SCNWeather_Volumes(const SCNMap_State* state, const BC_Program* program, const float camera[3],
    const float forward[3], const float up[3], float tanX, float tanY, SCNMap_Volume volumes[SCNMAP_VOLUMES]) {
    uint32_t count = 0;
    for (int v = 0; v < SCNMAP_VOLUMES; v++) {
        volumes[v] = state->volumes[v];
        const SCNMap_VolumeTable* table = &state->tables[v];
        if (table->address != 0 && program != NULL) {
            // Every frame, the nearest entry in view, or none
            volumes[v].set = SCNMAP_UNSET;
            float best = 1e30f;
            for (uint32_t e = 0; table->enabled && e < table->count; e++) {
                SCNMap_Volume volume;
                float center[3], radius;
                if ((table->disabled[e / 32] & (1u << (e % 32))) || !SCNWeather_TableEntry(program, table, e, &volume, center, &radius) ||
                    !InView(center, radius, camera, forward, up, tanX, tanY))
                    continue;
                float dx = center[0] - camera[0], dz = center[2] - camera[2], distance = dx * dx + dz * dz;
                if (distance < best) {
                    best = distance;
                    volumes[v] = volume;
                }
            }
        }
        if (volumes[v].set == SCNMAP_SET) {
            // The game widens the heights by 0.1 (0x0C1BD394)
            volumes[v].bottom -= 0.1f;
            volumes[v].top += 0.1f;
            count++;
        }
    }
    return count;
}

bool SCNWeather_Inside(const SCNMap_Volume* volume, float x, float y, float z) {
    if (volume->set != SCNMAP_SET || y < volume->bottom || y > volume->top)
        return false;
    // Inside the quadrilateral: the crossings of a horizontal ray, for any order of its points
    bool inside = false;
    for (int i = 0, j = 3; i < 4; j = i++) {
        float xi = volume->points[i * 2], zi = volume->points[i * 2 + 1];
        float xj = volume->points[j * 2], zj = volume->points[j * 2 + 1];
        if ((zi > z) != (zj > z) && x < (xj - xi) * (z - zi) / (zj - zi) + xi)
            inside = !inside;
    }
    return inside;
}
