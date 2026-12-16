#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game/particles.h"

#define RANDOM_FACTOR   0x41C64E6Du     // Of the generator of the births (0x0C1ED204)
#define RANDOM_MASK     0x7FFFu         // 15 bits (0x0C1ED208)
#define RANDOM_SCALE    3.0517569e-5f   // A sum of 6 numbers of 15 bits to 0 to 6 (0x0C1ED20C), then 3 taken
#define RATE_SCALE      32767.0f        // Of the rate to the 15 bits compared (0x0C1CBD88)
#define SHRINK_LIMIT    0.1f            // The scale shrinks by SHRINK_FAST above it (0x0C0B8BA4)
#define SHRINK_FAST     0.01f
#define SHRINK_SLOW     0.001f          // And by SHRINK_SLOW above SHRINK_SLOW (0x0C0B8BA0)

void Particles_Init(Particles* particles) {
    memset(particles, 0, sizeof(*particles));
    Particles_Reset(particles);
}

static void FreeSystem(Particles_System* system) {
    free(system->particles);
    memset(system, 0, sizeof(*system));
}

void Particles_Free(Particles* particles) {
    for (int e = 0; e < SCNMAP_EMITTERS; e++)
        FreeSystem(&particles->systems[e]);
}

void Particles_Reset(Particles* particles) {
    Particles_Free(particles);
    particles->seed = 1;
    particles->angleSeed = 1;
    particles->frame = -1;
}

// A random number from -3 to 3, nearly normal: the sum of 6 numbers of 15 bits of the next value of the generator
static float RandomPart(Particles* particles) {
    uint32_t s = particles->seed *= RANDOM_FACTOR;
    int32_t sum = (int32_t)(((s >> 16) & RANDOM_MASK) + ((s >> 1) & RANDOM_MASK) + ((s >> 2) & RANDOM_MASK) +
        ((s >> 3) & RANDOM_MASK) + ((s >> 4) & RANDOM_MASK) + ((s >> 5) & RANDOM_MASK));
    return (float)sum * RANDOM_SCALE - 3.0f;
}

// 0x0C1ED000: born with the chance of the rate
static void Birth(Particles* particles, const SCNMap_Emitter* emitter, Particle* particle) {
    uint32_t s = particles->seed *= RANDOM_FACTOR;
    if ((int32_t)((s >> 16) & RANDOM_MASK) >= (int32_t)(emitter->rate * RATE_SCALE))
        return;
    for (int v = 0; v < 3; v++)
        particle->position[v] = emitter->position[v] + RandomPart(particles) * emitter->spread[v];
    for (int v = 0; v < 3; v++)
        particle->velocity[v] = emitter->velocity[v] + RandomPart(particles) * emitter->velocityRandom[v];
    particle->state = PARTICLE_BORN;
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

void Particles_Step(Particles* particles, const SCNMap_State* state) {
    particles->frame++;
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
