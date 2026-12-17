#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "core/file.h"
#include "game/particles.h"

#define RANDOM_FACTOR   0x41C64E6Du     // Of the generator of the births (0x0C1ED204)
#define RANDOM_MASK     0x7FFFu         // 15 bits (0x0C1ED208)
#define RANDOM_SCALE    3.0517569e-5f   // A sum of 6 numbers of 15 bits to 0 to 6 (0x0C1ED20C), then 3 taken
#define RATE_SCALE      32767.0f        // Of the rate to the 15 bits compared (0x0C1CBD88)
#define SHRINK_LIMIT    0.1f            // The scale shrinks by SHRINK_FAST above it (0x0C0B8BA4)
#define SHRINK_FAST     0.01f
#define SHRINK_SLOW     0.001f          // And by SHRINK_SLOW above SHRINK_SLOW (0x0C0B8BA0)
#define SPRAY_ORIGIN_X  -96.0f          // Added to the offsets of the emitters of a spray (0x0C18CA60 to 0x0C18CA68)
#define SPRAY_ORIGIN_Z  -89.0f
#define SPRAY_WIDEN     0.05f           // Of the width at the stem each frame (0x0C18CADC), from 0.6 (0x0C18CD14)
#define SPRAY_WIDEST    1.3f            // Between these (0x0C18CAE0, 0x0C18CA70)
#define SPRAY_NARROWEST -0.6f
#define SPRAY_START     0.6f
#define SPRAY_SHRINK    0.04f           // Of the scale of a particle each frame (0x0C18C880), dead below 0.1 (0x0C18C88C)
#define SPRAY_FADE      0.01f           // Of the alpha (0 to 1) each frame (0x0C18C898), dead below 0.05 (0x0C18C89C)
#define SPRAY_LEAST     0.05f
#define SPRAY_PREROLL   60              // Frames moved before the frame 0 for a spray started before the cutscene

// 0x0C2AB888: 2 at the stem, then 2 and 2 along the sides, each pair mirrored
const Particles_SprayEmitter g_particlesSpray[PARTICLES_SPRAY] = {
    { { 96.2f, 0.01f, 109.91f }, { 0.4f, 0.3f, 0.4f }, { 0.2f, 0.06f, -0.15f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.73f, 1.65f }, 100 },
    { { 95.5f, 0.01f, 109.91f }, { 0.4f, 0.3f, 0.4f }, { -0.2f, 0.06f, -0.15f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.73f, 1.65f }, 100 },
    { { 98.9f, 0.0f, 107.7f }, { 0.4f, 0.3f, 0.4f }, { 0.15f, 0.03f, -0.18f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.49f, 1.02f }, 75 },
    { { 92.6f, 0.0f, 107.7f }, { 0.4f, 0.3f, 0.4f }, { -0.15f, 0.03f, -0.18f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.49f, 1.02f }, 75 },
    { { 100.8f, 0.0f, 105.0f }, { 0.4f, 0.3f, 0.4f }, { 0.09f, 0.03f, -0.22f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.1f, 0.86f }, 50 },
    { { 90.5f, 0.0f, 105.0f }, { 0.4f, 0.3f, 0.4f }, { -0.09f, 0.03f, -0.22f }, { 0.002f, 0.01f, 0.002f }, 0.6f, { 1.1f, 0.86f }, 50 },
};

void Particles_Init(Particles* particles) {
    memset(particles, 0, sizeof(*particles));
    Particles_Reset(particles);
}

static void FreeSystem(Particles_System* system) {
    free(system->particles);
    memset(system, 0, sizeof(*system));
}

static void FreeSpray(Particles_Spray* spray) {
    for (int e = 0; e < PARTICLES_SPRAY; e++)
        FreeSystem(&spray->systems[e]);
    spray->handle = 0;
}

void Particles_Free(Particles* particles) {
    for (int e = 0; e < SCNMAP_EMITTERS; e++)
        FreeSystem(&particles->systems[e]);
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        FreeSpray(&particles->sprays[w]);
        particles->sprays[w].wavesOf.present = false;
    }
}

void Particles_Reset(Particles* particles) {
    Particles_Free(particles);
    particles->seed = 1;
    particles->angleSeed = 1;
    particles->frame = -1;
}

float Particles_SprayWidth(const Particles* particles, int w, int e) {
    return g_particlesSpray[e].size[0] + (e < 2 ? particles->sprays[w].widen[e] : 0.0f);
}

// A random number from -3 to 3, nearly normal: the sum of 6 numbers of 15 bits of the next value of the generator
static float RandomPart(Particles* particles) {
    uint32_t s = particles->seed *= RANDOM_FACTOR;
    int32_t sum = (int32_t)(((s >> 16) & RANDOM_MASK) + ((s >> 1) & RANDOM_MASK) + ((s >> 2) & RANDOM_MASK) +
        ((s >> 3) & RANDOM_MASK) + ((s >> 4) & RANDOM_MASK) + ((s >> 5) & RANDOM_MASK));
    return (float)sum * RANDOM_SCALE - 3.0f;
}

// 0x0C1ED000: born with the chance of the rate
static void BirthAt(Particles* particles, float rate, const float position[3], const float spread[3], const float velocity[3],
    const float velocityRandom[3], Particle* particle) {
    uint32_t s = particles->seed *= RANDOM_FACTOR;
    if ((int32_t)((s >> 16) & RANDOM_MASK) >= (int32_t)(rate * RATE_SCALE))
        return;
    for (int v = 0; v < 3; v++)
        particle->position[v] = position[v] + RandomPart(particles) * spread[v];
    for (int v = 0; v < 3; v++)
        particle->velocity[v] = velocity[v] + RandomPart(particles) * velocityRandom[v];
    particle->state = PARTICLE_BORN;
}

static void Birth(Particles* particles, const SCNMap_Emitter* emitter, Particle* particle) {
    BirthAt(particles, emitter->rate, emitter->position, emitter->spread, emitter->velocity, emitter->velocityRandom, particle);
}

// The function of the mode, the first frame of the life (0x0C0B8AFE, 0x0C0B8B08, 0x0C0B8B12, 0x0C0B8B8C)
static void Start(Particles* particles, const SCNMap_Emitter* emitter, Particle* particle) {
    particle->state = PARTICLE_ALIVE;
    // A puff of smoke (0x0C0B61F4): the angle from another generator of the game, here the one of the rings
    if (emitter->smoke) {
        particles->angleSeed = particles->angleSeed * 1103515245u + 12345u;
        particle->angle = (uint16_t)(particles->angleSeed >> 16);
        particle->scale = emitter->startScale;
        particle->alpha = emitter->color[0];
        particle->fading = 0;
        return;
    }
    if (emitter->mode != 2)
        return;
    // A ring: the X of the velocity its radius, the Z the speed away from the position, at a random angle
    particles->angleSeed = particles->angleSeed * 1103515245u + 12345u;
    float angle = (float)((particles->angleSeed >> 16) & 0xFFFF) * (2.0f * 3.14159265f / 65536.0f);
    float s = sinf(angle), c = cosf(angle), radius = particle->velocity[0], speed = particle->velocity[2];
    particle->position[0] += radius * s;
    particle->position[2] += radius * c;
    particle->velocity[0] = speed * s;
    particle->velocity[2] = speed * c;
}

// A puff of smoke: 0x0C0B6134 while its alpha rises, then 0x0C0B60BE
static void MoveSmoke(const SCNMap_Emitter* emitter, Particle* particle) {
    for (int v = 0; v < 3; v++)
        particle->position[v] += particle->velocity[v];
    particle->angle = (uint16_t)(particle->angle + PARTICLES_SPIN);
    particle->scale += emitter->growth;
    float left = 1.0f - emitter->fade * particle->scale;
    if (particle->fading) {
        if (left < 0.0f)
            particle->state = PARTICLE_DEAD;
        else
            particle->alpha = (uint8_t)(left * 128.0f);
        return;
    }
    int alpha = particle->alpha + 6;
    float limit = left * 128.0f;
    if (limit > (float)alpha)
        particle->alpha = (uint8_t)alpha;
    else {
        particle->alpha = (uint8_t)(int)limit;
        particle->fading = 1;
    }
}

// 0x0C0B8A1A (the modes 1 and 2) and 0x0C0B89CC (0, without shrinking). The mode 3 (0x0C0B8A96) is moved as the mode 1
static void Move(const SCNMap_Emitter* emitter, Particle* particle) {
    if (emitter->floor > particle->position[1])
        particle->state = PARTICLE_DEAD;
    else {
        for (int v = 0; v < 3; v++)
            particle->position[v] += particle->velocity[v];
        particle->velocity[1] -= PARTICLES_GRAVITY;
    }
    if (emitter->mode == 0 || particle->scale <= SHRINK_SLOW)
        return;
    particle->scale -= particle->scale > SHRINK_LIMIT ? SHRINK_FAST : SHRINK_SLOW;
}

// The waves of the surface made again for another surface or other waves (with its file of speeds, read in the content
// folder)
static void SprayWaves(Particles* particles, Particles_Spray* spray, const SCNMap_Water* water) {
    SCNMap_Water* of = &spray->wavesOf;
    if (of->present && of->handle == water->handle && of->scale == water->scale && strcmp(of->speedFile, water->speedFile) == 0 &&
        memcmp(of->waves, water->waves, sizeof(of->waves)) == 0 && memcmp(of->speeds, water->speeds, sizeof(of->speeds)) == 0)
        return;
    *of = *water;
    float speeds[WATERWAVES_COUNT * WATERWAVES_COUNT * 2];
    size_t size = 0;
    uint8_t* data = NULL;
    if (water->speedFile[0] != '\0' && particles->content[0] != '\0') {
        char path[sizeof(particles->content) + SCNMAP_WATER_NAME + 2];
        snprintf(path, sizeof(path), "%s/%s", particles->content, water->speedFile);
        data = File_LoadToMemoryEx(path, &size);
    }
    bool read = data != NULL && size >= sizeof(speeds);
    if (read)
        memcpy(speeds, data, sizeof(speeds));
    free(data);
    WaterWaves_Init(&spray->waves, water, read ? speeds : NULL);
}

// A particle of a spray, born (the callback 0x0C18C79A): the alpha of the spray, the scale 1
static void StartSpray(const SCNMap_Water* water, Particle* particle) {
    particle->state = PARTICLE_ALIVE;
    particle->alpha = water->sprayColor[0];
    particle->scale = 1.0f;
}

// 0x0C18C6F0: dies at a scale below 0.1 or an alpha below 0.05 (in 0 to 1, from the alpha less 0.01 truncated to 255)
static void MoveSpray(Particle* particle) {
    for (int v = 0; v < 3; v++)
        particle->position[v] += particle->velocity[v];
    particle->velocity[1] -= PARTICLES_GRAVITY;
    particle->scale -= SPRAY_SHRINK;
    if (SHRINK_LIMIT > particle->scale)
        particle->state = PARTICLE_DEAD;
    float alpha = (float)particle->alpha / 255.0f - SPRAY_FADE;
    if (SPRAY_LEAST > alpha)
        particle->state = PARTICLE_DEAD;
    particle->alpha = (uint8_t)(int)(alpha * 255.0f);
}

// One frame of the spray of a surface: the task of the spray (0x0C18C7B4), only while the surface is shown, then the
// particles of its emitters
static void StepSprayFrame(Particles* particles, Particles_Spray* spray, const SCNMap_Water* water, int32_t frame) {
    float positions[PARTICLES_SPRAY][3];
    if (!water->hidden) {
        SprayWaves(particles, spray, water);
        const float* heights = WaterWaves_Heights(&spray->waves, frame);
        for (int e = 0; e < PARTICLES_SPRAY; e++) {
            spray->heights[e] = WaterWaves_HeightAt(heights, water, g_particlesSpray[e].offset[0] + water->sprayPosition[0] +
                SPRAY_ORIGIN_X, g_particlesSpray[e].offset[2] + water->sprayPosition[2] + SPRAY_ORIGIN_Z);
        }
        for (int e = 0; e < 2; e++) {
            float widen = spray->widen[e] + (spray->heights[e] < 0.0f ? -SPRAY_WIDEN : SPRAY_WIDEN);
            spray->widen[e] = widen > SPRAY_WIDEST ? SPRAY_WIDEST : widen < SPRAY_NARROWEST ? SPRAY_NARROWEST : widen;
        }
    }
    for (int e = 0; e < PARTICLES_SPRAY; e++) {
        positions[e][0] = g_particlesSpray[e].offset[0] + water->sprayPosition[0] + SPRAY_ORIGIN_X;
        positions[e][1] = spray->heights[e] + water->sprayPosition[1];
        positions[e][2] = g_particlesSpray[e].offset[2] + water->sprayPosition[2] + SPRAY_ORIGIN_Z;
    }
    for (int e = 0; e < PARTICLES_SPRAY; e++) {
        const Particles_SprayEmitter* emitter = &g_particlesSpray[e];
        Particles_System* system = &spray->systems[e];
        for (uint32_t i = 0; i < system->count; i++) {
            Particle* particle = &system->particles[i];
            switch (particle->state) {
            case PARTICLE_DEAD:
                BirthAt(particles, emitter->rate, positions[e], emitter->spread, emitter->velocity, emitter->velocityRandom,
                    particle);
                break;
            case PARTICLE_BORN:
                StartSpray(water, particle);
                break;
            default:
                MoveSpray(particle);
                break;
            }
        }
    }
}

// The spray of a surface: started (0x0C18CC60) with its emitters, each at the height of the table and the width at the
// stem 0.6, then moved. Started before the cutscene, it has moved for a while at its frame 0
static void StepSpray(Particles* particles, int w, const SCNMap_Water* water) {
    Particles_Spray* spray = &particles->sprays[w];
    if (!water->present || water->spray[0] == '\0' || water->sprayHandle == 0) {
        if (spray->handle != 0)
            FreeSpray(spray);
        return;
    }
    int32_t first = particles->frame;
    if (spray->handle != water->sprayHandle) {
        FreeSpray(spray);
        for (int e = 0; e < PARTICLES_SPRAY; e++) {
            Particles_System* system = &spray->systems[e];
            system->particles = calloc(g_particlesSpray[e].count, sizeof(Particle));
            if (system->particles == NULL) {
                FreeSpray(spray);
                return;
            }
            system->count = g_particlesSpray[e].count;
            spray->heights[e] = g_particlesSpray[e].offset[1];
        }
        spray->widen[0] = spray->widen[1] = SPRAY_START;
        spray->handle = water->sprayHandle;
        if (particles->frame == 0)
            first = -SPRAY_PREROLL;
    }
    for (int32_t frame = first; frame <= particles->frame; frame++)
        StepSprayFrame(particles, spray, water, frame);
}

void Particles_Step(Particles* particles, const SCNMap_State* state) {
    particles->frame++;
    for (int w = 0; w < SCNMAP_WATERS; w++)
        StepSpray(particles, w, &state->waters[w]);
    for (int e = 0; e < SCNMAP_EMITTERS; e++) {
        const SCNMap_Emitter* emitter = &state->emitters[e];
        Particles_System* system = &particles->systems[e];
        if (!emitter->present) {
            if (system->handle != 0)
                FreeSystem(system);
            continue;
        }
        // Created: all dead, at the scale 1 of the template of the library (0x0C2B0518)
        if (system->handle != emitter->handle) {
            FreeSystem(system);
            uint32_t count = emitter->count < PARTICLES_MAX ? emitter->count : PARTICLES_MAX;
            system->particles = calloc(count > 0 ? count : 1, sizeof(Particle));
            if (system->particles == NULL)
                continue;
            system->handle = emitter->handle;
            system->count = count;
            for (uint32_t i = 0; i < count; i++)
                system->particles[i].scale = 1.0f;
        }
        if (emitter->hidden)
            continue;
        for (uint32_t i = 0; i < system->count; i++) {
            Particle* particle = &system->particles[i];
            switch (particle->state) {
            case PARTICLE_DEAD:
                Birth(particles, emitter, particle);
                break;
            case PARTICLE_BORN:
                Start(particles, emitter, particle);
                break;
            default:
                if (emitter->smoke)
                    MoveSmoke(emitter, particle);
                else
                    Move(emitter, particle);
                break;
            }
        }
    }
}

bool Particles_Any(const Particles* particles, const SCNMap_State* state) {
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        const Particles_Spray* spray = &particles->sprays[w];
        if (spray->handle == 0 || spray->handle != state->waters[w].sprayHandle)
            continue;
        for (int e = 0; e < PARTICLES_SPRAY; e++) {
            for (uint32_t i = 0; i < spray->systems[e].count; i++) {
                if (spray->systems[e].particles[i].state == PARTICLE_ALIVE)
                    return true;
            }
        }
    }
    for (int e = 0; e < SCNMAP_EMITTERS; e++) {
        const Particles_System* system = &particles->systems[e];
        if (!state->emitters[e].present || state->emitters[e].hidden || system->handle != state->emitters[e].handle)
            continue;
        for (uint32_t i = 0; i < system->count; i++) {
            if (system->particles[i].state == PARTICLE_ALIVE)
                return true;
        }
    }
    return false;
}
