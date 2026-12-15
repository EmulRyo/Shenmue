#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "render/particlesRender.h"

#define TEXTURE_ALPHA   (7.0f / 15.0f)  // Of the texels of the texture made by the game (0x7FFF in ARGB 4444)
#define CHUNK           1024            // Particles per batch of quads

void ParticlesRender_Draw(const Particles* particles, const SCNMap_State* state, Camera3D camera) {
    if (!Particles_Any(particles, state))
        return;
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
    Vector3 up = Vector3CrossProduct(right, forward);
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    BeginBlendMode(BLEND_ALPHA);
    for (int e = 0; e < SCNMAP_EMITTERS; e++) {
        const SCNMap_Emitter* emitter = &state->emitters[e];
        const Particles_System* system = &particles->systems[e];
        if (!emitter->present || emitter->hidden || system->handle != emitter->handle)
            continue;
        uint8_t alpha = (uint8_t)lroundf(emitter->color[0] * TEXTURE_ALPHA);
        for (uint32_t start = 0; start < system->count; start += CHUNK) {
            uint32_t end = start + CHUNK < system->count ? start + CHUNK : system->count;
            rlCheckRenderBatchLimit((int)(end - start) * 4);
            rlBegin(RL_QUADS);
            rlColor4ub(emitter->color[1], emitter->color[2], emitter->color[3], alpha);
            for (uint32_t i = start; i < end; i++) {
                const Particle* particle = &system->particles[i];
                if (particle->state != PARTICLE_ALIVE)
                    continue;
                // Half of the side (the library keeps the size halved, 0x0C1CB8C0)
                float half = emitter->size * 0.5f * particle->scale;
                Vector3 r = Vector3Scale(right, half), u = Vector3Scale(up, half);
                const float* p = particle->position;
                rlVertex3f(p[0] - r.x + u.x, p[1] - r.y + u.y, p[2] - r.z + u.z);
                rlVertex3f(p[0] - r.x - u.x, p[1] - r.y - u.y, p[2] - r.z - u.z);
                rlVertex3f(p[0] + r.x - u.x, p[1] + r.y - u.y, p[2] + r.z - u.z);
                rlVertex3f(p[0] + r.x + u.x, p[1] + r.y + u.y, p[2] + r.z + u.z);
            }
            rlEnd();
        }
    }
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}
