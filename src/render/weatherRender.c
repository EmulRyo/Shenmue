#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "formats/texture/pvr.h"
#include "render/weatherRender.h"

#define CHUNK   1000    // Particles drawn between two checks of the limit of the batch of raylib

// Of each layer: the size of the box at a tangent of half the horizontal field of view of 1 (the side for the rain, the
// half side for the snowfall: 0x0C1C27C2, 0x0C1C2938, 0x0C1C0FFE, 0x0C1BFDDA), the particles created per cube of it
// (the density of the game, 1.5 and 1.15, times the factor of the volume: 0x0C1C127C, 0x0C1BFE10), the most created
// (0x0C1C14E2, 0x0C1C04AC), and the particles and level of each layer
static const float g_sizes[WEATHERRENDER_LAYERS] = { 2.8f * 2.0f, 6.0f * 2.0f, 2.8f * 1.5f, 7.8f * 1.5f };
static const float g_densities[WEATHERRENDER_LAYERS] = { 1.5f, 1.5f * 0.472656f, 1.15f * 2.7f * PI, 1.15f * 1.1f * PI };
// The most created; for the snowfall, which the game creates in a sphere (0x0C1C5D7E), the particles of the same
// density in the box around it, of which those in the sphere are drawn
#define CUBE_PER_SPHERE (6.0f / PI)
static const uint32_t g_counts[WEATHERRENDER_LAYERS] = { 1100, 1100, 5730, 5730 };
static const SCNMap_ParticleKind g_kinds[WEATHERRENDER_LAYERS] = { SCNMAP_PARTICLE_RAIN, SCNMAP_PARTICLE_RAIN,
    SCNMAP_PARTICLE_SNOW, SCNMAP_PARTICLE_SNOW };
static const SCNMap_LevelKind g_levels[WEATHERRENDER_LAYERS] = { SCNMAP_RAIN, SCNMAP_RAIN, SCNMAP_SNOW, SCNMAP_SNOW };
static const bool g_far[WEATHERRENDER_LAYERS] = { false, true, false, true };

void WeatherRender_Init(WeatherRender* render) {
    memset(render, 0, sizeof(*render));
    render->seed = 0x2545F491u;
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++) {
        render->particles[l] = calloc(g_counts[l], sizeof(WeatherRender_Particle));
        render->counts[l] = render->particles[l] != NULL ? g_counts[l] : 0;
    }
}

void WeatherRender_Free(WeatherRender* render) {
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++)
        free(render->particles[l]);
    if (render->snow.id != 0)
        UnloadTexture(render->snow);
    memset(render, 0, sizeof(*render));
}

bool WeatherRender_LoadSnow(WeatherRender* render, const char* path) {
    if (strcmp(render->snowPath, path) == 0)
        return !render->snowFailed;
    if (render->snow.id != 0)
        UnloadTexture(render->snow);
    render->snow = (Texture) { 0 };
    snprintf(render->snowPath, sizeof(render->snowPath), "%s", path);
    uint32_t* pixels = NULL;
    uint16_t width = 0, height = 0;
    render->snowFailed = !PVR_Load(path, &width, &height, &pixels);
    if (render->snowFailed)
        return false;
    Image image = { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    render->snow = LoadTextureFromImage(image);
    SetTextureFilter(render->snow, TEXTURE_FILTER_BILINEAR);
    UnloadImage(image);
    return true;
}

// -1 to 1
static float Random(WeatherRender* render) {
    uint32_t x = render->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    render->seed = x;
    return (float)(x >> 8) / 8388608.0f - 1.0f;
}

static const float* Velocity(const SCNWeather* weather, int layer) {
    int p = g_kinds[layer] == SCNMAP_PARTICLE_RAIN ? 0 : 1;
    return g_far[layer] ? weather->farVelocities[p] : weather->velocities[p];
}

static const float* RandomVelocity(const SCNWeather* weather, int layer) {
    int p = g_kinds[layer] == SCNMAP_PARTICLE_RAIN ? 0 : 1;
    return g_far[layer] ? weather->farRandomVelocities[p] : weather->randomVelocities[p];
}

static const float* Size(const SCNWeather* weather, int layer) {
    int p = g_kinds[layer] == SCNMAP_PARTICLE_RAIN ? 0 : 1;
    return g_far[layer] ? weather->farSizes[p] : weather->sizes[p];
}

static void NewRandom(WeatherRender* render, WeatherRender_Particle* particle) {
    for (int a = 0; a < 3; a++)
        particle->random[a] = Random(render) * 0.5f;
}

void WeatherRender_Update(WeatherRender* render, const SCNWeather* weather, float frames) {
    if (frames <= 0.0f || !render->placed)
        return;
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++) {
        const float* velocity = Velocity(weather, l);
        const float* random = RandomVelocity(weather, l);
        for (uint32_t i = 0; i < render->counts[l]; i++) {
            WeatherRender_Particle* particle = &render->particles[l][i];
            for (int a = 0; a < 3; a++)
                particle->position[a] += (velocity[a] + random[a] * particle->random[a]) * frames;
        }
    }
}

// The particles of a layer kept in its box around the camera: what goes out of a side comes back by the other one, with
// a new random part of its velocity when it falls out of the bottom (as the game makes a new one at the top)
static void WrapLayer(WeatherRender* render, int layer, Vector3 center) {
    float half = render->halfSizes[layer], side = half * 2.0f;
    const float c[3] = { center.x, center.y, center.z };
    for (uint32_t i = 0; i < render->counts[layer]; i++) {
        WeatherRender_Particle* particle = &render->particles[layer][i];
        for (int a = 0; a < 3; a++) {
            float d = particle->position[a] - c[a] + half;
            if (d >= 0.0f && d < side)
                continue;
            d = fmodf(d, side);
            if (d < 0.0f)
                d += side;
            particle->position[a] = c[a] + d - half;
            if (a == 1)
                NewRandom(render, particle);
        }
    }
}

static void Place(WeatherRender* render, Vector3 center) {
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++) {
        float half = render->halfSizes[l];
        for (uint32_t i = 0; i < render->counts[l]; i++) {
            WeatherRender_Particle* particle = &render->particles[l][i];
            particle->position[0] = center.x + Random(render) * half;
            particle->position[1] = center.y + Random(render) * half;
            particle->position[2] = center.z + Random(render) * half;
            NewRandom(render, particle);
        }
    }
    render->placed = true;
}

static bool Outside(const float position[3], const SCNMap_Volume* volumes, uint32_t volumeCount) {
    for (uint32_t v = 0; v < volumeCount; v++) {
        if (SCNWeather_Inside(&volumes[v], position[0], position[1], position[2]))
            return false;
    }
    return true;
}

static Color ColorOf(uint32_t argb) {
    return (Color) { (unsigned char)(argb >> 16), (unsigned char)(argb >> 8), (unsigned char)argb, (unsigned char)(argb >> 24) };
}

// The particles drawn: those the game creates in the box of the layer, times the level
static uint32_t Active(const WeatherRender* render, const SCNWeather* weather, int layer) {
    float level = weather->levels[g_levels[layer]];
    if (!weather->shown[g_kinds[layer]] || level <= 0.0f)
        return 0;
    float half = render->halfSizes[layer];
    bool rain = g_kinds[layer] == SCNMAP_PARTICLE_RAIN;
    float created = g_densities[layer] * (rain ? 8.0f * half * half * half : half * half * half);
    created = rain ? fminf(created, 1100.0f) : fminf(created, 3000.0f) * CUBE_PER_SPHERE;
    return (uint32_t)lroundf((level > 1.0f ? 1.0f : level) * created);
}

// The drops: as in the game, quads centred on each particle, of twice the width and twice the length of a drop (the
// sizes are half sizes), along the velocity and facing the camera. A drop thinner than a pixel of the game screen
// (pixel: the size of that pixel at the distance 1) is drawn a pixel wide with its alpha reduced in proportion, the
// coverage it has on average in the game
static void DrawRain(WeatherRender* render, int layer, uint32_t count, Camera3D camera, float pixel, const SCNWeather* weather,
    const SCNMap_Volume* volumes, uint32_t volumeCount) {
    const float* v = Velocity(weather, layer);
    Vector3 direction = Vector3Normalize((Vector3) { v[0], v[1], v[2] });
    if (Vector3Length(direction) == 0.0f)
        direction = (Vector3) { 0.0f, -1.0f, 0.0f };
    Vector3 along = Vector3Scale(direction, Size(weather, layer)[1]);
    float halfWidth = Size(weather, layer)[0];
    Color color = ColorOf(weather->colors[SCNMAP_PARTICLE_RAIN]);
    for (uint32_t start = 0; start < count; start += CHUNK) {
        uint32_t end = start + CHUNK < count ? start + CHUNK : count;
        rlCheckRenderBatchLimit((int)(end - start) * 4);
        rlBegin(RL_QUADS);
        for (uint32_t i = start; i < end; i++) {
            const float* p = render->particles[layer][i].position;
            if (!Outside(p, volumes, volumeCount))
                continue;
            Vector3 position = { p[0], p[1], p[2] };
            Vector3 toCamera = Vector3Subtract(camera.position, position);
            float distance = Vector3Length(toCamera);
            Vector3 side = Vector3CrossProduct(direction, toCamera);
            float sideLength = Vector3Length(side);
            if (sideLength <= 0.0f || distance <= 0.0f)
                continue;
            float minimum = pixel * distance * 0.5f;
            float half = halfWidth;
            unsigned char alpha = color.a;
            if (half < minimum) {
                alpha = (unsigned char)lroundf(color.a * half / minimum);
                half = minimum;
            }
            rlColor4ub(color.r, color.g, color.b, alpha);
            side = Vector3Scale(side, half / sideLength);
            Vector3 a = Vector3Subtract(position, along), b = Vector3Add(position, along);
            rlVertex3f(b.x - side.x, b.y - side.y, b.z - side.z);
            rlVertex3f(a.x - side.x, a.y - side.y, a.z - side.z);
            rlVertex3f(a.x + side.x, a.y + side.y, a.z + side.z);
            rlVertex3f(b.x + side.x, b.y + side.y, b.z + side.z);
        }
        rlEnd();
    }
}

// The flakes: squares of the texture facing the camera
static void DrawSnow(WeatherRender* render, int layer, uint32_t count, Camera3D camera, const SCNWeather* weather,
    const SCNMap_Volume* volumes, uint32_t volumeCount) {
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
    Vector3 up = Vector3CrossProduct(right, forward);
    float half = Size(weather, layer)[0] * 0.5f;
    float radius2 = render->halfSizes[layer] * render->halfSizes[layer];
    Vector3 r = Vector3Scale(right, half), u = Vector3Scale(up, half);
    Color color = ColorOf(weather->colors[SCNMAP_PARTICLE_SNOW]);
    for (uint32_t start = 0; start < count; start += CHUNK) {
        uint32_t end = start + CHUNK < count ? start + CHUNK : count;
        rlCheckRenderBatchLimit((int)(end - start) * 4);
        rlSetTexture(render->snow.id);
        rlBegin(RL_QUADS);
        rlColor4ub(color.r, color.g, color.b, color.a);
        for (uint32_t i = start; i < end; i++) {
            const float* p = render->particles[layer][i].position;
            float dx = p[0] - camera.position.x, dy = p[1] - camera.position.y, dz = p[2] - camera.position.z;
            if (dx * dx + dy * dy + dz * dz > radius2 || !Outside(p, volumes, volumeCount))
                continue;
            rlTexCoord2f(0.0f, 0.0f);
            rlVertex3f(p[0] - r.x + u.x, p[1] - r.y + u.y, p[2] - r.z + u.z);
            rlTexCoord2f(0.0f, 1.0f);
            rlVertex3f(p[0] - r.x - u.x, p[1] - r.y - u.y, p[2] - r.z - u.z);
            rlTexCoord2f(1.0f, 1.0f);
            rlVertex3f(p[0] + r.x - u.x, p[1] + r.y - u.y, p[2] + r.z - u.z);
            rlTexCoord2f(1.0f, 0.0f);
            rlVertex3f(p[0] + r.x + u.x, p[1] + r.y + u.y, p[2] + r.z + u.z);
        }
        rlEnd();
        rlSetTexture(0);
    }
}

void WeatherRender_Draw(WeatherRender* render, Camera3D camera, const SCNWeather* weather, const SCNMap_Volume* volumes,
    uint32_t volumeCount) {
    if (!weather->enabled)
        return;
    // The boxes from the horizontal field of view of the game, that of the 4:3 screen
    float tangent = tanf(camera.fovy * DEG2RAD * 0.5f) * 4.0f / 3.0f;
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++)
        render->halfSizes[l] = g_kinds[l] == SCNMAP_PARTICLE_RAIN ? g_sizes[l] * tangent * 0.5f : g_sizes[l] * tangent;
    if (!render->placed)
        Place(render, camera.position);
    uint32_t active[WEATHERRENDER_LAYERS];
    bool any = false;
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++) {
        active[l] = Active(render, weather, l);
        any |= active[l] > 0;
    }
    if (!any)
        return;
    // The size of a pixel of the 480 lines of the game screen at the distance 1, so that the drops keep the thickness
    // they have in the game at any resolution
    float pixel = 2.0f * tanf(camera.fovy * DEG2RAD * 0.5f) / 480.0f;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    BeginBlendMode(BLEND_ALPHA);
    for (int l = 0; l < WEATHERRENDER_LAYERS; l++) {
        if (active[l] == 0)
            continue;
        WrapLayer(render, l, camera.position);
        if (g_kinds[l] == SCNMAP_PARTICLE_RAIN)
            DrawRain(render, l, active[l], camera, pixel, weather, volumes, volumeCount);
        else
            DrawSnow(render, l, active[l], camera, weather, volumes, volumeCount);
    }
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}
