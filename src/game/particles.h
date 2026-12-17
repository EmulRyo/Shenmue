#ifndef __PARTICLES_H__
#define __PARTICLES_H__

#include <stdbool.h>
#include <stdint.h>
#include "game/waterWaves.h"
#include "scenario/scnMap.h"

// The particles of the emitters of the program (ParticleSpray, 0x114, SCNMap_Emitter), moved every frame as the library of
// the game does (1ST_READ.BIN PAL): its loop (0x0C1ED220) calls the function of each particle of the emitters shown, then
// draws the living ones as squares facing the camera.
// - A dead particle (0x0C1ED000) is born with the chance of the rate of its emitter: at the position of the emitter
//   plus a random part of the spread, with the velocity plus a random part of the random velocity, each random part a
//   sum of 6 random numbers of 15 bits from -3 to 3 (a generator of the game shared by the emitters, 0x41C64E6D times
//   the last value). It lives from the next frame.
// - Born, it takes a function by the mode of its emitter (bits 8 to 11 of the flags, 0x0C0B8AFE to 0x0C0B8B8C): in the
//   mode 2 (0x0C0B8B12), the X of its velocity is the radius of a ring around the position, at a random angle, and the
//   Z its speed away from it.
// - Living (0x0C0B8A1A), it dies below the floor of its emitter, else moves by its velocity, which falls by 0.005 each
//   frame; in the modes 1 and 2 its scale (1 at the start, never reset) shrinks by 0.01 above 0.1, then by 0.001
//   above 0.001.
// The angle of the ring comes from another generator of the game: here one of its own
// The puffs of Smoke (0x100, SCNMap_Emitter.smoke) are born the same way, then (0x0C0B61F4) take the scale of their
// emitter, a random angle and the alpha of its color. Each frame (0x0C0B6134) they move by their velocity without
// falling, turn by 80 / 0x10000 of a turn and grow by the growth of the emitter; their alpha rises by 6 until it reaches
// 128 times 1 - fade times the scale, then (0x0C0B60BE) follows it down, and they die when it is below 0
// The spray at the bow of a ship (the operation 200 of Water, scnMap.h) is 6 emitters of the same library (0x0C18CC60),
// fixed around the bow (a table of the game, 0x0C2AB888): each frame (0x0C18C7B4) the emitters take the height of the
// waves where they are, and the two at the stem widen when it is above 0 and narrow below it. Their particles, born with
// the color of the spray, move by their velocity (0x0C18C6F0), which falls by 0.005 each frame, shrink by 0.04 and lose 3
// of alpha each frame, and die at a scale below 0.1 or an alpha below 0.05. They live in the frame of the surface: the
// game draws them on its position, turned by its angle (0x0C0BAC2A)

#define PARTICLES_MAX       4096        // Of an emitter
#define PARTICLES_SPRAY     6           // Emitters of a spray
#define PARTICLES_GRAVITY   0.005f      // Taken from the vertical velocity each frame (0x0C0B8B9C)
#define PARTICLES_SPIN      80          // Of a puff of smoke each frame, in 0x10000 per turn (0x0C0B61F4)
#define PARTICLES_TURN      65536.0f

typedef enum {
    PARTICLE_DEAD,
    PARTICLE_BORN,      // Lives from the next frame
    PARTICLE_ALIVE,
} Particle_State;

typedef struct {
    float       position[3];
    float       velocity[3];
    float       scale;      // Of the size of the emitter
    uint8_t     state;      // Particle_State
    // A puff of smoke: its alpha, whether it fades, and its angle (in 0x10000 per turn)
    uint8_t     alpha;
    uint8_t     fading;
    uint16_t    angle;
} Particle;

typedef struct {
    uint32_t    handle;     // Of the emitter followed (SCNMap_Emitter), 0 if none
    uint32_t    count;
    Particle*   particles;
} Particles_System;

// The spray of a surface of water: its emitters, in the frame of the surface
typedef struct {
    uint32_t    handle;     // SCNMap_Water.sprayHandle of the spray followed, 0 if none
    Particles_System systems[PARTICLES_SPRAY];
    float       heights[PARTICLES_SPRAY];   // Of the waves under each emitter
    float       widen[2];   // Added to the width of the particles of the two emitters at the stem
    WaterWaves  waves;      // Of the surface
    SCNMap_Water wavesOf;   // The surface whose waves they are
} Particles_Spray;

typedef struct {
    Particles_System systems[SCNMAP_EMITTERS];  // Those of the emitters of the state, at the same index
    Particles_Spray sprays[SCNMAP_WATERS];      // Those of the surfaces of water of the state, at the same index
    char        content[1024];  // The content folder of the game, for the files of the surfaces: "" if not known
    uint32_t    seed;       // Of the generator of the births (0x0C1ED200), 1 at the start of the game
    uint32_t    angleSeed;
    int32_t     frame;      // Of the last frame moved, -1 if none
} Particles;

// The emitters of a spray (0x0C2AB888): the offset of its position (to which the game adds the position of the spray
// and -96, 0, -89), the spread, the velocity and its random part, the rate, the width and the height, the particles
typedef struct {
    float       offset[3];
    float       spread[3];
    float       velocity[3];
    float       velocityRandom[3];
    float       rate;
    float       size[2];
    uint32_t    count;
} Particles_SprayEmitter;
extern const Particles_SprayEmitter g_particlesSpray[PARTICLES_SPRAY];
// The width of the particles of an emitter of the spray of a surface
float Particles_SprayWidth(const Particles* particles, int w, int e);

void Particles_Init(Particles* particles);
void Particles_Free(Particles* particles);
// Back to the start: no particle, the generators at their first value
void Particles_Reset(Particles* particles);
// One frame of the game (1/30 s) with the emitters of the state of the map at that frame
void Particles_Step(Particles* particles, const SCNMap_State* state);
// The particles drawn: living, of an emitter present and shown
bool Particles_Any(const Particles* particles, const SCNMap_State* state);

#endif
