#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "render/particlesRender.h"

#define TEXTURE_ALPHA   (7.0f / 15.0f)  // Of the texels of the texture made by the game (0x7FFF in ARGB 4444)
#define CHUNK           1024            // Particles per batch of quads
#define CLOUD_SIDE      16              // Texels of the side of the cloud of the puffs of smoke
#define CLOUD_TABLE     8               // Amplitudes of the side of the spectrum (0x0C1C9100)

// The cloud of the puffs of smoke for the operations 11 and 12 of their emitter: the spectrum of the game, summed with
// phases of a generator of its own, then faded towards the border of the square
static void MakeCloud(uint8_t cloud, uint8_t contrast, Color* texels) {
    float s = ((float)cloud * 10.0f / 255.0f - 2.0f) / 2.0f, k = (float)contrast * 100.0f / 255.0f;
    float amplitude[CLOUD_TABLE][CLOUD_TABLE], phase[CLOUD_SIDE][CLOUD_SIDE];
    for (int i = 0; i < CLOUD_TABLE; i++) {
        for (int j = 0; j < CLOUD_TABLE; j++) {
            float r = sqrtf((float)(i * i + j * j));
            amplitude[i][j] = i == 0 && j == 0 ? 0.0f : (i == 0 || j == 0 ? 100.0f : 25.0f) / powf(r, s) * k;
        }
    }
    uint32_t seed = 1;
    for (int u = 0; u < CLOUD_SIDE; u++) {
        for (int v = 0; v < CLOUD_SIDE; v++) {
            seed = seed * 1103515245u + 12345u;
            phase[u][v] = (float)((seed >> 16) & 0xFFFF) * (2.0f * PI / 65536.0f);
        }
    }
    float values[CLOUD_SIDE * CLOUD_SIDE], largest = 0.0f;
    for (int y = 0; y < CLOUD_SIDE; y++) {
        for (int x = 0; x < CLOUD_SIDE; x++) {
            float sum = 0.0f;
            // Each frequency with its opposite (the same amplitude, the opposite phase): a real sum of cosines
            for (int u = 0; u < CLOUD_SIDE; u++) {
                for (int v = 0; v < CLOUD_SIDE; v++) {
                    int fu = u < CLOUD_SIDE - u ? u : CLOUD_SIDE - u, fv = v < CLOUD_SIDE - v ? v : CLOUD_SIDE - v;
                    if (fu >= CLOUD_TABLE || fv >= CLOUD_TABLE)
                        continue;
                    bool first = u < (CLOUD_SIDE - u) % CLOUD_SIDE || (u == (CLOUD_SIDE - u) % CLOUD_SIDE && v <= (CLOUD_SIDE - v) % CLOUD_SIDE);
                    float p = first ? phase[u][v] : -phase[(CLOUD_SIDE - u) % CLOUD_SIDE][(CLOUD_SIDE - v) % CLOUD_SIDE];
                    sum += amplitude[fu][fv] * cosf(2.0f * PI * (float)(u * x + v * y) / CLOUD_SIDE + p);
                }
            }
            values[y * CLOUD_SIDE + x] = sum;
            largest = fmaxf(largest, fabsf(sum));
        }
    }
    float half = (CLOUD_SIDE - 1) * 0.5f, strength = k / 16.0f;
    for (int y = 0; y < CLOUD_SIDE; y++) {
        for (int x = 0; x < CLOUD_SIDE; x++) {
            float dx = ((float)x - half) / (half + 1.0f), dy = ((float)y - half) / (half + 1.0f);
            float edge = Clamp(1.0f - sqrtf(dx * dx + dy * dy), 0.0f, 1.0f);
            float value = largest > 0.0f ? values[y * CLOUD_SIDE + x] / largest : 0.0f;
            float alpha = Clamp(0.5f + value * strength, 0.0f, 1.0f) * edge * (2.0f - edge);
            texels[y * CLOUD_SIDE + x] = (Color) { 255, 255, 255, (unsigned char)lroundf(alpha * 255.0f) };
        }
    }
}

// The puffs of an emitter of Smoke, turned by their angle, over the cloud
static void DrawSmoke(const SCNMap_Emitter* emitter, const Particles_System* system, Vector3 right, Vector3 up) {
    static Color texels[CLOUD_SIDE * CLOUD_SIDE];
    static int made = -1;
    int key = emitter->cloud << 8 | emitter->contrast;
    if (made != key) {
        MakeCloud(emitter->cloud, emitter->contrast, texels);
        made = key;
    }
    Image image = { texels, CLOUD_SIDE, CLOUD_SIDE, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D texture = LoadTextureFromImage(image);
    SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
    for (uint32_t start = 0; start < system->count; start += CHUNK) {
        uint32_t end = start + CHUNK < system->count ? start + CHUNK : system->count;
        rlCheckRenderBatchLimit((int)(end - start) * 4);
        rlSetTexture(texture.id);
        rlBegin(RL_QUADS);
        for (uint32_t i = start; i < end; i++) {
            const Particle* particle = &system->particles[i];
            if (particle->state != PARTICLE_ALIVE)
                continue;
            float angle = (float)particle->angle * (2.0f * PI / PARTICLES_TURN), c = cosf(angle), s = sinf(angle);
            float w = emitter->size * 0.5f * particle->scale, h = emitter->height * 0.5f * particle->scale;
            Vector3 r = Vector3Add(Vector3Scale(right, c * w), Vector3Scale(up, s * w));
            Vector3 u = Vector3Add(Vector3Scale(right, -s * h), Vector3Scale(up, c * h));
            const float* p = particle->position;
            rlColor4ub(emitter->color[1], emitter->color[2], emitter->color[3], particle->alpha);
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
    rlDrawRenderBatchActive();
    UnloadTexture(texture);
}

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
        if (emitter->smoke) {
            DrawSmoke(emitter, system, right, up);
            continue;
        }
        uint8_t alpha =(uint8_t)lroundf(emitter->color[0] * TEXTURE_ALPHA);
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
