#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "core/file.h"
#include "cutscene/cutsceneSounds.h"
#include "game/waterWaves.h"
#include "testPlayer.h"

// The state of the map in the cutscenes, and its effects: the water, the foam, the splash, the smoke and the spray

// The pond of the garden of scene/01/op00 in its cutscene 1: the surface of water that the program creates (Water,
// 0x163), as the state of the map at the cutscene has it
static void CheckPond(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op00", 1, NULL, &player))
        return;
    SCNMap_State state;
    bool pond = false;
    if (player.hasMapSetup && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 60, &state)) {
        for (int w = 0; w < SCNMAP_WATERS; w++) {
            const SCNMap_Water* water = &state.waters[w];
            pond |= water->present && !water->hidden && strstr(water->texture, "trlake") != NULL;
            if (water->present)
                Test_Info("op00 pond: repeat %d %d, shift %d %d, angle 0x%X, waves %g %g, speeds %g %g, lit %u", water->repeat[0],
                    water->repeat[1], water->shift[0], water->shift[1], water->angle, water->waves[0], water->waves[1],
                    water->speeds[0], water->speeds[1], water->lit);
        }
    }
    CHECK(pond, "op00 cutscene 1: the pond shown");
    CutscenePlayer_Close(&player);
}

// The sea of scene/03/mend (SEA3.PVR) is shown in a state of the map
static bool SeaShown(const SCNMap_State* state) {
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        if (state->waters[w].present && !state->waters[w].hidden && strstr(state->waters[w].texture, "SEA3.PVR") != NULL)
            return true;
    }
    return false;
}

// The living particles of the emitters shown at the frame of the player, their highest point and their center
static uint32_t LivingParticles(CutscenePlayer* player, uint32_t frame, float* top, float center[3]) {
    player->time = (float)frame / AUTH_FRAME_RATE;
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(player, &state);
    uint32_t living = 0;
    *top = -INFINITY;
    center[0] = center[1] = center[2] = 0.0f;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        const Particles_System* system = &particles->systems[e];
        if (!state->emitters[e].present || state->emitters[e].hidden || system->handle != state->emitters[e].handle)
            continue;
        for (uint32_t i = 0; i < system->count; i++) {
            const Particle* particle = &system->particles[i];
            if (particle->state != PARTICLE_ALIVE)
                continue;
            living++;
            *top = fmaxf(*top, particle->position[1]);
            for (int v = 0; v < 3; v++)
                center[v] += particle->position[v];
        }
    }
    for (int v = 0; v < 3 && living > 0; v++)
        center[v] /= (float)living;
    return living;
}

// The waves of the sea of scene/03/mend: the amplitudes (Water 13), the speeds of TRWTBL1.BIN (15), the light (11). Its
// points rise and fall by tenths of a meter, change from a frame to the next, are lit by the light and the luminance of
// the ambient color without shine (lighting 0), and the same at a frame computed after the one before or alone
static void CheckSeaWaves(const TestContext* context, const SCNMap_Water* sea) {
    CHECK(fabsf(sea->waves[0] - 0.0902f) < 1e-4f && fabsf(sea->waves[1] - 1.96f) < 1e-3f && strstr(sea->speedFile, "TRWTBL1") != NULL &&
        sea->lit && sea->lighting == 0, "mend sea: waves %g %g, speeds of \"%s\", lit %u, lighting %u", sea->waves[0],
        sea->waves[1], sea->speedFile, sea->lit, sea->lighting);
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", context->content, sea->speedFile);
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryEx(path, &size);
    float speeds[128];
    CHECK(data != NULL && size == sizeof(speeds), "mend sea: %s of %u bytes", path, (unsigned)size);
    if (data == NULL || size != sizeof(speeds)) {
        free(data);
        return;
    }
    memcpy(speeds, data, sizeof(speeds));
    free(data);
    static WaterWaves waves, alone;
    static WaterWaves_Grid grid, next, single;
    const float ambient[3] = { 0.2f, 0.3f, 0.4f };
    WaterWaves_Init(&waves, sea, speeds);
    alone = waves;
    WaterWaves_Compute(&waves, sea, 99, ambient, &grid);
    WaterWaves_Compute(&waves, sea, 100, ambient, &next);
    WaterWaves_Compute(&alone, sea, 100, ambient, &single);
    float low = 0.0f, high = 0.0f, moved = 0.0f, apart = 0.0f;
    uint8_t dark = 255, bright = 0;
    for (int p = 0; p < WATERWAVES_POINTS; p++) {
        low = fminf(low, next.height[p]);
        high = fmaxf(high, next.height[p]);
        moved = fmaxf(moved, fabsf(next.height[p] - grid.height[p]));
        apart = fmaxf(apart, fabsf(next.height[p] - single.height[p]));
        dark = next.color[p][1] < dark ? next.color[p][1] : dark;
        bright = next.color[p][1] > bright ? next.color[p][1] : bright;
    }
    Test_Info("mend sea waves: heights %g to %g, moved up to %g in a frame, green %u to %u, apart %g", low, high, moved,
        dark, bright, apart);
    CHECK(low < -0.05f && high > 0.05f && high - low < 2.0f && moved > 0.001f, "mend sea: the waves rise and move");
    CHECK(dark < bright && bright <= 255 && !next.hasOffset, "mend sea: the points lit apart, without shine");
    CHECK(apart < 0.01f, "mend sea: the same heights at a frame alone (%g apart)", apart);
    // The edges repeat each other
    CHECK(next.height[16] == next.height[0] && next.height[16 * WATERWAVES_SIDE] == next.height[0], "mend sea: edges repeated");
}

// The splash of Chai falling into the sea in seqdata4.bin of CHAIAUTH (ParticleSpray, 0x114): the program shows the emitter
// at the frame 5 and gives it a rate for 8 frames, the drops rise and fall into the sea; the second emitter bursts 18
// frames later
static void CheckSplash(const TestContext* context, CutscenePlayer* player) {
    float top, center[3];
    uint32_t before = LivingParticles(player, 3, &top, center);
    CHECK(before == 0, "mend splash: %u particles before the fall", before);
    uint32_t rising = LivingParticles(player, 14, &top, center);
    Test_Info("mend splash: frame 14, %u particles up to %g around %g %g %g", rising, top, center[0], center[1], center[2]);
    CHECK(rising > 100 && top > center[1], "mend splash: %u particles at the frame 14", rising);
    // Moved again from the frame 0 for an earlier frame: the same
    float top2, center2[3];
    LivingParticles(player, 40, &top2, center2);
    uint32_t again = LivingParticles(player, 14, &top2, center2);
    CHECK(again == rising && top2 == top, "mend splash: the frame 14 again, %u particles up to %g", again, top2);
    uint32_t after = LivingParticles(player, 90, &top, center);
    CHECK(after == 0, "mend splash: %u particles left at the frame 90", after);
    // The foam of the sea (Water 401, 8 frames after the splash): it rises at the center of the tile, where Chai falls,
    // then falls back to the alpha of the rest
    uint8_t alpha[3][SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS];
    const uint32_t frames[3] = { 10, 40, 400 };
    const int middle = (SCNMAP_FOAM_POINTS / 2) * (SCNMAP_FOAM_POINTS + 1);
    for (int f = 0; f < 3; f++) {
        SCNMap_State state;
        bool foam = false;
        if (SCNCutscene_MapAt(&player->program, &player->mapSetup, frames[f], &state)) {
            for (int w = 0; w < SCNMAP_WATERS && !foam; w++) {
                foam = SCNMap_FoamAlpha(&state.waters[w], (int32_t)frames[f], alpha[f]);
                // The coordinates of the texture of the sea: 8 times across the tile (Water 21), sliding by -1/256
                // along U every frame (Water 16), the tile turned a quarter (Water 12)
                const SCNMap_Water* sea = &state.waters[w];
                if (foam && f == 1) {
                    CHECK(sea->repeat[0] == 8 && sea->repeat[1] == 8 && sea->shift[0] == -1 && sea->shift[1] == 0 &&
                        sea->angle == 0x4000, "mend sea: repeat %d %d, shift %d %d, angle 0x%X", sea->repeat[0],
                        sea->repeat[1], sea->shift[0], sea->shift[1], sea->angle);
                    CheckSeaWaves(context, sea);
                }
            }
        }
        CHECK(foam == (f > 0), "mend foam: %s at the frame %u", f > 0 ? "shown" : "not shown", frames[f]);
        if (!foam)
            memset(alpha[f], 0, sizeof(alpha[f]));
    }
    Test_Info("mend foam: at the center %u at the frame 40, %u at the frame 400, %u at a corner", alpha[1][middle],
        alpha[2][middle], alpha[1][0]);
    CHECK(alpha[1][middle] > 100 && alpha[1][0] == SCNMAP_FOAM_REST &&
        alpha[2][middle] == SCNMAP_FOAM_REST, "mend foam: rises at the center, then rests");
}

// The cutscenes of the fight with Chai (CHAIAUTH of scene/03/mend): the program plays the slots 0 to 10 in the fight
// before them, filled with the files of M0W0, not with those of the ending that it loads in the same slots later. That
// of the slot 5 moves the MAP models 78.5 m away, which isn't carried to them (Ryo was inside a container in seqdata0.bin).
// The cutscene of NZOM is another seqdata0.bin of the slot 0, played by another function of the program. The emulation
// from the entry point got lost in the fight, where the slots 2 and 3 have files of M0W0, before seqdata5.bin and
// seqdata6.bin; seqdata1.bin is played by a thread of the QTE battle, which didn't get the state of the map
// (the harbor). The three showed only the sky
static void CheckSlotFiles(const TestContext* context, const TestProgram* program) {
    static const struct {
        const char* name;
        const char* folder;
        uint32_t    address;    // Of the call that plays it
    } files[] = { { "seqdata3.bin", "CHAIAUTH", 0x1702 }, { "seqdata0.bin", "CHAIAUTH", 0x3816 }, { "seqdata4.bin", "CHAIAUTH", 0x1B15 },
        { "seqdata0.bin", "NZOM", 0x43B0 }, { "seqdata1.bin", "CHAIAUTH", 0x1386D }, { "seqdata5.bin", "CHAIAUTH", 0x3F4F },
        { "seqdata6.bin", "CHAIAUTH", 0x40AF } };
    for (int n = 0; n < 7; n++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenLoaded(program, files[n].name, files[n].folder, NULL, &player))
            continue;
        SCNMap_State state;
        bool found = player.hasMapSetup && player.program.found && SCNCutscene_MapAt(&player.program, &player.mapSetup, 100, &state);
        CHECK(found && player.program.address == files[n].address, "mend: %s of %s played by the program at 0x%X (expected 0x%X)",
            files[n].name, files[n].folder, player.program.address, files[n].address);
        // The sea of the harbor (Water, 0x163), created on the way to the fight, after the first frame of the map. The
        // program of seqdata4.bin hides it from the frame 39 to the frame 121
        if (found && strcmp(files[n].folder, "CHAIAUTH") == 0) {
            bool hides = strcmp(files[n].name, "seqdata4.bin") == 0;
            CHECK(SeaShown(&state) == !hides, "mend: %s of %s, the sea %s at the frame 100", files[n].name, files[n].folder,
                hides ? "hidden" : "shown");
            SCNMap_State later;
            CHECK(!hides || (SCNCutscene_MapAt(&player.program, &player.mapSetup, 130, &later) && SeaShown(&later)),
                "mend: %s of %s, the sea shown at the frame 130", files[n].name, files[n].folder);
        }
        // The harbor (or the shrine of NZOM): its MAP models loaded and shown
        CHECK(!found || (state.slotPackages[0] < SCNMAP_SLOT_UNKNOWN && (state.shown & state.displaySet & 1) != 0),
            "mend: %s of %s, the MAP model 0 loaded (package %u) and shown (%08X of %08X)", files[n].name, files[n].folder,
            state.slotPackages[0], state.shown, state.displaySet);
        if (found && strcmp(files[n].name, "seqdata4.bin") == 0)
            CheckSplash(context, &player);
        for (int slot = 0; found && slot < 8; slot++) {
            float translation[3] = { 0 }, angle = 0.0f;
            bool placed = SCNMap_SlotPlace(&state, slot, translation, &angle);
            CHECK(!placed || (translation[0] == 0.0f && translation[2] == 0.0f), "mend: %s of %s, the MAP model %d at its place (%g %g)",
                files[n].name, files[n].folder, slot, translation[0], translation[2]);
        }
        // Several banks loaded by the program have the sequences of the effects of seqdata3.bin: they are those of the
        // bank in the slots at its start
        if (n == 0) {
            CutsceneSounds_Load(player.sceneFolder, player.mapinfoPath, files[n].folder, &player.sequence, &player.program);
            CutsceneSounds_Info info;
            CutsceneSounds_GetInfo(&info);
            if (IsAudioDeviceReady())
                CHECK(info.effects == 28 && strcmp(info.bank, "a1_saib.snd") == 0, "mend: %s of %s, %u of %u effects in %s",
                    files[n].name, files[n].folder, info.effects, info.effectCommands, info.bank);
            CutsceneSounds_Free();
        }
        CutscenePlayer_Close(&player);
    }
}

// The smoke of the funnels of the ship that leaves the harbor in seqdataT.bin of ENDAUTH (Smoke, 0x100): the program
// creates the emitter and shows it before the cutscene, with puffs of 10 x 7.29 that grow by 0.0047 and fade by 0.7745.
// They rise above the emitter, at most at the alpha 128. A thread started before the cutscene puts the emitter every
// frame over one funnel then over the other, from the position of the ship: two columns of smoke
static void CheckSmoke(const TestProgram* program) {
    CutscenePlayer player;
    if (!TestPlayer_OpenLoaded(program, "seqdataT.bin", "ENDAUTH", NULL, &player))
        return;
    const SCNMap_Emitter* emitter = NULL;
    for (int e = 0; e < SCNMAP_EMITTERS && emitter == NULL; e++) {
        if (player.program.mapStart.emitters[e].present && player.program.mapStart.emitters[e].smoke)
            emitter = &player.program.mapStart.emitters[e];
    }
    CHECK(emitter != NULL && !emitter->hidden && emitter->count == 180 && emitter->size == 10.0f &&
        fabsf(emitter->growth - 0.0047f) < 1e-4f && fabsf(emitter->fade - 0.7745f) < 1e-4f && emitter->color[1] == 0x17,
        "mend smoke: the emitter shown at the start (count %u, size %g, growth %g, fade %g)", emitter ? emitter->count : 0,
        emitter ? emitter->size : 0.0f, emitter ? emitter->growth : 0.0f, emitter ? emitter->fade : 0.0f);
    float top, center[3];
    uint32_t living = LivingParticles(&player, 300, &top, center);
    // The thread of the program moves the emitter every frame to one funnel then to the other: puffs over both
    uint32_t funnels[2] = { 0 };
    const SCNMap_State* placed = NULL;
    const Particles* puffs = CutscenePlayer_Particles(&player, &placed);
    for (int e = 0; puffs != NULL && e < SCNMAP_EMITTERS; e++) {
        for (uint32_t i = 0; i < puffs->systems[e].count; i++) {
            const Particle* puff = &puffs->systems[e].particles[i];
            if (puff->state == PARTICLE_ALIVE && puff->position[1] < 25.0f)
                funnels[puff->position[0] < 100.0f ? 0 : 1]++;
        }
    }
    CHECK(funnels[0] > 5 && funnels[1] > 5, "mend smoke: puffs over the two funnels (%u, %u)", funnels[0], funnels[1]);
    Test_Info("mend smoke: frame 300, %u puffs up to %g around %g %g %g", living, top, center[0], center[1], center[2]);
    if (emitter != NULL)
        Test_Info("mend smoke: emitter at %g %g %g, spread %g %g %g, velocity %g %g %g", emitter->position[0], emitter->position[1],
            emitter->position[2], emitter->spread[0], emitter->spread[1], emitter->spread[2], emitter->velocity[0],
            emitter->velocity[1], emitter->velocity[2]);
    CHECK(emitter != NULL && living > 20 && top > emitter->position[1] + 1.0f, "mend smoke: %u puffs at the frame 300", living);
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(&player, &state);
    uint8_t highest = 0;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        for (uint32_t i = 0; i < particles->systems[e].count; i++) {
            if (particles->systems[e].particles[i].state == PARTICLE_ALIVE && particles->systems[e].particles[i].alpha > highest)
                highest = particles->systems[e].particles[i].alpha;
        }
    }
    CHECK(highest > 0 && highest <= 128, "mend smoke: alpha of the puffs up to %u", highest);
    CutscenePlayer_Close(&player);
}

// In seqdata7.bin of ENDAUTH the ship is a character of the cutscene, which sails 70 m: the emitter goes every frame to its
// place at that frame plus the offset of a funnel (-4, 16.5, 0 or 5.7, 16.2, -0.7), where the newest puffs are born
static void CheckSmokeShip(const TestProgram* program) {
    CutscenePlayer player;
    if (!TestPlayer_OpenLoaded(program, "seqdata7.bin", "ENDAUTH", NULL, &player))
        return;
    int ship = -1;
    for (uint32_t i = 0; i < player.sequence.characterCount && ship < 0; i++) {
        if (player.sequence.characters[i].idValue == 0x50494853)   // 'SHIP'
            ship = (int)i;
    }
    uint32_t frame = player.sequence.duration * 2 / 3;
    float top, center[3];
    LivingParticles(&player, frame, &top, center);
    const SCNMap_State* state = NULL;
    const Particles* particles = CutscenePlayer_Particles(&player, &state);
    static const float offsets[2][3] = { { -4.0f, 16.5f, 0.0f }, { 5.7f, 16.2f, -0.7f } };
    Vector3 place = ship >= 0 ? CutscenePose_CurvePosition(&player, (uint32_t)ship, frame) : (Vector3) { 0 };
    Vector3 start = ship >= 0 ? CutscenePose_CurvePosition(&player, (uint32_t)ship, 0) : (Vector3) { 0 };
    uint32_t newest = 0, near = 0;
    for (int e = 0; particles != NULL && e < SCNMAP_EMITTERS; e++) {
        if (!state->emitters[e].smoke)
            continue;
        for (uint32_t i = 0; i < particles->systems[e].count; i++) {
            const Particle* puff = &particles->systems[e].particles[i];
            if (puff->state != PARTICLE_ALIVE || puff->scale > state->emitters[e].startScale + 4.0f * state->emitters[e].growth)
                continue;
            newest++;
            for (int f = 0; f < 2; f++) {
                float dx = puff->position[0] - place.x - offsets[f][0], dz = puff->position[2] - place.z - offsets[f][2];
                if (sqrtf(dx * dx + dz * dz) < 1.0f && fabsf(puff->position[1] - place.y - offsets[f][1]) < 1.0f)
                    near++;
            }
        }
    }
    Test_Info("mend smoke: seqdata7.bin, ship from %g %g %g to %g %g %g at the frame %u, %u newest puffs, %u at the funnels",
        start.x, start.y, start.z, place.x, place.y, place.z, frame, newest, near);
    CHECK(ship >= 0 && newest > 0 && near == newest && Vector3Distance(start, place) > 1.0f,
        "mend smoke: the newest puffs at the funnels of the ship that sails (%u of %u)", near, newest);
    CutscenePlayer_Close(&player);
}

// The planes that blend Shenhua with the night sky in seqdataE.bin of ENDAUTH: SCRT, with a hole in its alpha, and CVGF,
// which the program only shows and fades, far from the map, scaled to a half before the first cutscene of the ending
static void CheckMask(const TestProgram* program) {
    CutscenePlayer player;
    if (!TestPlayer_OpenLoaded(program, "seqdataE.bin", "ENDAUTH", NULL, &player))
        return;
    // In front of Shenhua from the frame 420, at a half of their size, with the second one fading out over her
    static const char* const planes[2] = { "SCRT", "CVGF" };
    const uint32_t frame = 500;
    player.time = frame / AUTH_FRAME_RATE;
    for (int p = 0; p < 2; p++) {
        const CutscenePlayer_Placed* placed = TestPlayer_FindPlaced(&player, planes[p]);
        Matrix transform;
        CHECK(placed != NULL && placed->shownOnly && placed->model >= 0, "mend mask: %s only shown, with its model", planes[p]);
        if (placed == NULL || placed->model < 0)
            continue;
        bool shown = false;
        CHECK(SCNCutscene_ShownAt(&player.program, placed->idValue, frame, &shown) && shown, "mend mask: %s shown", planes[p]);
        float opacity = 0.0f;
        CHECK(SCNCutscene_OpacityAt(&player.program, placed->idValue, frame, &opacity) &&
            (p == 0 ? opacity == 1.0f : opacity > 0.0f && opacity < 1.0f), "mend mask: opacity %g of %s", opacity, planes[p]);
        bool drawn = CutscenePose_ProgramTransform(&player, placed, &transform);
        float scale = drawn ? Vector3Length((Vector3) { transform.m0, transform.m1, transform.m2 }) : 0.0f;
        CHECK(fabsf(scale - 0.5f) < 0.001f, "mend mask: scale %g of %s, not 0.5", scale, planes[p]);
    }
    CutscenePlayer_Close(&player);
}

// The spray at the bow of the ship that sails in seqdata5.bin of ENDAUTH (Water 200 and 210, started before the
// cutscenes of the ship on the sea that moves with it): particles from its frame 0, in the frame of the sea, at the stem
// of the ship (about 40 m ahead of it: the offset 0, 0, 26 of Water 23, then 13.7 m from the emitters) and around the
// height of the sea, as white as the spray and no more opaque than its alpha 62
static void CheckSpray(const TestProgram* program) {
    CutscenePlayer player;
    if (!TestPlayer_OpenLoaded(program, "seqdata5.bin", "ENDAUTH", NULL, &player))
        return;
    const SCNMap_Water* sea = NULL;
    for (int w = 0; w < SCNMAP_WATERS && sea == NULL; w++) {
        if (player.program.mapStart.waters[w].present && player.program.mapStart.waters[w].sprayHandle != 0)
            sea = &player.program.mapStart.waters[w];
    }
    CHECK(sea != NULL && strcmp(sea->spray, "model/object/shibu.pvr") == 0 && sea->sprayColor[0] == 62 &&
        sea->sprayColor[1] == 255 && sea->offset[2] == 26.0f, "mend spray: started before the cutscene (%s, color %u %u %u %u, at %g %g %g)",
        sea ? sea->spray : "", sea ? sea->sprayColor[0] : 0, sea ? sea->sprayColor[1] : 0, sea ? sea->sprayColor[2] : 0,
        sea ? sea->sprayColor[3] : 0, sea ? sea->sprayPosition[0] : 0.0f, sea ? sea->sprayPosition[1] : 0.0f,
        sea ? sea->sprayPosition[2] : 0.0f);
    // The wake behind it (func_61A3): siranami.pvr, the alpha of ALPHTBL2.BIN, shifted by (0, -3), repeated 4 times
    CHECK(sea != NULL && strcmp(sea->wake, "model/object/siranami.pvr") == 0 &&
        strcmp(sea->wakeAlpha, "model/object/ALPHTBL2.BIN") == 0 && sea->wakeShift[0] == 0 && sea->wakeShift[1] == -3 &&
        sea->wakeRepeat[0] == 4 && sea->wakeRepeat[1] == 4 && sea->tiles[3] == 1,
        "mend wake: %s with %s, shift %d %d, repeat %d %d, tiles before %d", sea ? sea->wake : "",
        sea ? sea->wakeAlpha : "", sea ? sea->wakeShift[0] : 0, sea ? sea->wakeShift[1] : 0,
        sea ? sea->wakeRepeat[0] : 0, sea ? sea->wakeRepeat[1] : 0, sea ? sea->tiles[3] : 0);
    uint32_t living[2] = { 0 }, ahead = 0;
    float lowest = 1e9f, highest = -1e9f;
    uint8_t opaque = 0;
    for (int f = 0; f < 2; f++) {
        player.time = (f == 0 ? 0.0f : 60.0f) / AUTH_FRAME_RATE;
        const SCNMap_State* state = NULL;
        const Particles* particles = CutscenePlayer_Particles(&player, &state);
        for (int w = 0; particles != NULL && w < SCNMAP_WATERS; w++) {
            for (int e = 0; e < PARTICLES_SPRAY; e++) {
                const Particles_System* system = &particles->sprays[w].systems[e];
                for (uint32_t i = 0; i < system->count; i++) {
                    const Particle* particle = &system->particles[i];
                    if (particle->state != PARTICLE_ALIVE)
                        continue;
                    living[f]++;
                    if (f == 0)
                        continue;
                    ahead += sea != NULL && particle->position[2] + sea->offset[2] > 28.0f;
                    lowest = fminf(lowest, particle->position[1]);
                    highest = fmaxf(highest, particle->position[1]);
                    opaque = particle->alpha > opaque ? particle->alpha : opaque;
                }
            }
        }
    }
    Test_Info("mend spray: %u then %u particles, %u ahead, heights %g to %g, alpha up to %u, position %g %g %g, offset %g %g %g",
        living[0], living[1], ahead, lowest, highest, opaque, sea ? sea->sprayPosition[0] : 0.0f, sea ? sea->sprayPosition[1] : 0.0f,
        sea ? sea->sprayPosition[2] : 0.0f, sea ? sea->offset[0] : 0.0f, sea ? sea->offset[1] : 0.0f, sea ? sea->offset[2] : 0.0f);
    CHECK(living[0] > 100 && living[1] > 100 && ahead == living[1] && lowest > -1.5f && highest < 3.0f && opaque <= 62,
        "mend spray: particles at the bow from the frame 0 (%u, %u)", living[0], living[1]);
    CutscenePlayer_Close(&player);
}

// seqdataC.bin and seqdataF.bin of ENDAUTH of scene/03/mend, which the program never plays (GameDB_Cutscene.instead), start as
// seqdataE.bin, in whose place they are played: with the same sea and the same sky at night. Emulated from their
// function alone, they had the sky of the day and no sea
static void CheckUnused(const TestProgram* program) {
    static const char* const names[] = { "seqdataE.bin", "seqdataC.bin", "seqdataF.bin" };
    SCNMap_State expected = { 0 };
    for (int n = 0; n < 3; n++) {
        CutscenePlayer player;
        if (!TestPlayer_OpenLoaded(program, names[n], "ENDAUTH", NULL, &player))
            continue;
        SCNMap_State state;
        bool followed = SCNCutscene_MapAt(&player.program, &player.mapSetup, 60, &state);
        uint32_t seas = 0;
        for (int w = 0; followed && w < SCNMAP_WATERS; w++)
            seas += state.waters[w].present && state.waters[w].wake[0] != '\0' && state.waters[w].sprayHandle != 0;
        Test_Info("mend %s: played after %d, sky %d (fading to %d), %u seas with wake", names[n], player.program.previous,
            followed ? state.scroll : 0, followed ? state.fadeScroll : 0, seas);
        CHECK(followed && seas == 1 && player.program.previous == 10, "mend %s: after seqdataB.bin, over the sea", names[n]);
        if (n == 0)
            expected = state;
        CHECK(followed && state.scroll == expected.scroll && state.fading == expected.fading &&
            (!state.fading || state.fadeScroll == expected.fadeScroll), "mend %s: the sky of seqdataE.bin", names[n]);
        CutscenePlayer_Close(&player);
    }
}

// The cutscenes of the harbor and of the ending
static void CheckMend(const TestContext* context) {
    TestProgram program;
    if (!TestPlayer_ReadProgram(context, "03/mend", &program))
        return;
    CheckSlotFiles(context, &program);
    CheckSmoke(&program);
    CheckSmokeShip(&program);
    CheckMask(&program);
    CheckSpray(&program);
    CheckUnused(&program);
    TestPlayer_FreeProgram(&program);
}

// The copies of the tail lamp of the motorbike at a frame, and whether it lights
static uint32_t LampAt(CutscenePlayer* player, uint32_t frame, CutscenePlayer_LampCopy* copies, bool* lit) {
    MT5Render_Light light;
    int32_t bike = TestPlayer_FindCharacter(player, "BIKE");
    player->time = (float)frame / AUTH_FRAME_RATE;
    *lit = bike >= 0 && CutsceneLamp_Light(player, (uint32_t)bike, &light);
    return bike >= 0 ? CutsceneLamp_Copies(player, (uint32_t)bike, copies) : 0;
}

// The tail lamp of the motorbike (TailLamp, 0x16A): the program switches it on or off, drawn from the next frame, and it stays
// so through the next cutscenes. The trail goes on for 13 frames after it is switched off
static void CheckLamp(const TestContext* context) {
    static const struct {
        const char* map;
        const char* name;   // NULL for a cutscene of the table of the map
        uint32_t    cutscene;
        uint32_t    frame;
        uint32_t    copies;
        bool        lit;
    } expected[] = {
        { "03/tery", "seqdata2.bin", 0, 40, 14, true }, { "03/tery", "seqdata3.bin", 0, 5, 6, true },
        { "03/tery", "seqdata9.bin", 0, 25, 14, true }, { "03/tery", "seqdata9.bin", 0, 30, 9, false },
        { "03/tery", "seqdataA.bin", 0, 10, 0, false }, { "03/tery", "seqdataB.bin", 0, 100, 14, true },
        // Its light was reset by the LightGroup of the program
        { "03/nbik", NULL, 0, 696, 0, false }, { "03/nbik", NULL, 0, 720, 14, false }, { "03/nbik", NULL, 5, 60, 14, false },
    };
    for (size_t n = 0; n < sizeof(expected) / sizeof(expected[0]); n++) {
        CutscenePlayer player;
        const char* name = expected[n].name;
        if (!(name != NULL ? TestPlayer_OpenSequence(context, expected[n].map, name, "BIKE", NULL, &player) :
            TestPlayer_OpenCutscene(context, expected[n].map, expected[n].cutscene, NULL, &player)))
            continue;
        CutscenePlayer_LampCopy copies[CUTSCENEPLAYER_LAMP_COPIES];
        bool lit;
        uint32_t count = LampAt(&player, expected[n].frame, copies, &lit);
        CHECK(count == expected[n].copies && lit == expected[n].lit, "%s %s %u, frame %u: %u copies of the tail lamp, lit %d",
            expected[n].map, name != NULL ? name : "cutscene", expected[n].cutscene, expected[n].frame, count, lit);
        if (n == 0 && count == 14) {
            CHECK(fabsf(copies[0].opacity - 0.5f) < 0.001f && fabsf(copies[13].opacity - 0.0125f) < 0.001f,
                "tery seqdata2.bin: the lamp fades from %.4f to %.4f", copies[0].opacity, copies[13].opacity);
            Vector3 moved = { copies[0].place.m12 - copies[13].place.m12, 0.0f, copies[0].place.m14 - copies[13].place.m14 };
            CHECK(Vector3Length(moved) > 1.0f, "tery seqdata2.bin: the trail is %.2f m long", Vector3Length(moved));
        }
        CutscenePlayer_Close(&player);
    }
}

// The trail that a part of the body leaves (Blur, 0x0C8, and BlurCopies, 0x110): the poses of the last frames, and others
// between them, with the model of the command Blur of the script of the character. Without that command it leaves none
static void CheckBlur(const TestContext* context) {
    static const struct {
        const char* map;
        const char* name;   // NULL for a cutscene of the table of the map
        const char* folder;
        uint32_t    cutscene;
        const char* character;
        uint32_t    frame;
        uint32_t    poses;
    } expected[] = {
        // (copies + 1) * (steps + 1) - 1: the program asks for a copy more each frame, and for one less at the end
        { "01/op00", NULL, NULL, 3, "FUKU", 263, 0 }, { "01/op00", NULL, NULL, 3, "FUKU", 264, 3 },
        { "01/op00", NULL, NULL, 3, "FUKU", 290, 5 }, { "01/op00", NULL, NULL, 3, "FUKU", 300, 3 },
        { "01/op00", NULL, NULL, 3, "FUKU", 301, 0 }, { "01/op00", NULL, NULL, 12, "AKIR", 30, 7 },
        { "01/op00", NULL, NULL, 12, "AKIR", 64, 0 }, { "01/op00", NULL, NULL, 18, "SORY", 360, 5 },
        { "02/gmct", NULL, NULL, 1, "CHAI", 650, 5 }, { "02/gmct", NULL, NULL, 1, "CHAI", 655, 0 },
        { "02/gmct", NULL, NULL, 1, "CHAI", 1290, 5 }, { "02/ms8a", "seqdata0.bin", "MS8A", 0, "CHAI", 100, 6 },
        { "02/ms8a", "seqdata0.bin", "MS8A", 0, "CHAI", 162, 4 }, { "02/ms8a", "seqdata0.bin", "MS8A", 0, "CHAI", 167, 0 },
        // From 2 copies without steps to 3 with one in a frame: the poses kept give only 2 of the 4 keys, then one more each frame
        { "03/mend", "seqdata3.bin", "CHAIAUTH", 0, "CHAI", 107, 3 }, { "03/mend", "seqdata3.bin", "CHAIAUTH", 0, "CHAI", 200, 7 },
        { "03/mend", "seqdata3.bin", "CHAIAUTH", 0, "CHAI", 393, 0 }, { "03/tery", "seqdataE", "TER2", 0, "CHAI", 140, 7 },
        { "01/yd01", "seqdata0.bin", "SAKR", 0, "IWAO", 318, 5 },
        // The rest of the cutscenes that use it, but that of scene/03/mc5q: the seqdata1.bin of scene/03/mend
        { "01/betd", NULL, NULL, 2, "AKIR", 935, 3 },
        { "01/betd", NULL, NULL, 2, "SORY", 960, 9 },
        { "02/jd00", "seqdata1.bin", "KSBT", 0, "CHAI", 1910, 5 },
        { "03/mend", "seqdata1.bin", "CHAIAUTH", 0, "CHAI", 90, 5 },
        { "03/mend", "seqdata2.bin", "M0W0", 0, "AKIR", 20, 7 },
        { "03/mend", "seqdata4.bin", "CHAIAUTH", 0, "CHAI", 10, 2 },
        { "03/mend", "seqdata4.bin", "CHAIAUTH", 0, "AKIR", 20, 5 },
        // Without the command Blur in his script
        { "03/mend", "seqdata5.bin", "M0W0", 0, "KISY", 20, 0 },
        { "03/mend", "seqdata6.bin", "CHAIAUTH", 0, "CHAI", 60, 5 },
        { "03/mend", "seqdata6.bin", "CHAIAUTH", 0, "AKIR", 85, 5 },
        { "02/ms8a", "seqdata1.bin", "MS8A", 0, "CHAI", 8, 4 },
        { "02/ms8a", "seqdata2.bin", "MS8A", 0, "CHAI", 12, 5 },
        { "02/ms8a", "seqdata4.bin", "MS8A", 0, "CHAI", 30, 6 },
        { "01/op00", NULL, NULL, 19, "AKIR", 100, 7 },
        { "01/op00", NULL, NULL, 23, "SORY", 335, 5 },
    };
    for (size_t n = 0; n < sizeof(expected) / sizeof(expected[0]); n++) {
        CutscenePlayer player;
        const char* name = expected[n].name;
        if (!(name != NULL ? TestPlayer_OpenSequence(context, expected[n].map, name, expected[n].folder, NULL, &player) :
            TestPlayer_OpenCutscene(context, expected[n].map, expected[n].cutscene, NULL, &player)))
            continue;
        int32_t character = TestPlayer_FindCharacter(&player, expected[n].character);
        Matrix places[CUTSCENEPLAYER_BLUR_MODELS];
        uint32_t count = 0;
        float trail = 0.0f, changed = 0.0f;
        player.time = (float)expected[n].frame / AUTH_FRAME_RATE;
        if (character >= 0) {
            CutscenePose_PoseCharacter(&player, (uint32_t)character);
            const CutscenePlayer_Model* model = &player.models[player.characterModels[character].model];
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)character);
            uint32_t nodeCount = model->model.mesh.nodeCount;
            Matrix* before = malloc(nodeCount * sizeof(Matrix));
            if (before != NULL)
                memcpy(before, world, nodeCount * sizeof(Matrix));
            count = CutsceneBlur_Pose(&player, (uint32_t)character, places);
            for (uint32_t i = 0; before != NULL && i < nodeCount; i++)
                changed = fmaxf(changed, fabsf(world[i].m12 - before[i].m12) + fabsf(world[i].m13 - before[i].m13));
            free(before);
            if (count > 0) {
                Vector3 move = { places[0].m12 - places[count - 1].m12, places[0].m13 - places[count - 1].m13,
                    places[0].m14 - places[count - 1].m14 };
                trail = Vector3Length(move);
            }
        }
        CHECK(character >= 0 && count == expected[n].poses && changed == 0.0f && trail < 3.0f,
            "%s %s %u, %s at the frame %u: %u poses of its trail, %.3f m long", expected[n].map, name != NULL ? name : "cutscene",
            expected[n].cutscene, expected[n].character, expected[n].frame, count, trail);
        CutscenePlayer_Close(&player);
    }
}

// The flames of the candles of the dojo (ImageNumber, 0x08C): the four show the same one of their 6 images, which changes every
// frame between two that advance by one every two frames
static void CheckFlames(const TestContext* context) {
    static const struct {
        const char* map;
        const char* name;   // NULL for the cutscene number of the table of the map
        uint32_t    cutscene;
        uint32_t    from;
        uint32_t    to;
    } expected[] = { { "01/op00", NULL, 4, 4, 800 }, { "03/msbs", NULL, 0, 4, 1100 }, { "01/jhd0", "seqdata5.bin", 0, 90, 2150 } };
    static const char* const ids[] = { "FIR1", "FIR2", "FIR3", "FIR4" };
    for (size_t n = 0; n < sizeof(expected) / sizeof(expected[0]); n++) {
        CutscenePlayer player;
        if (!(expected[n].name != NULL ? TestPlayer_OpenSequence(context, expected[n].map, expected[n].name, "HIHY", NULL, &player) :
            TestPlayer_OpenCutscene(context, expected[n].map, expected[n].cutscene, NULL, &player)))
            continue;
        uint32_t wrong = 0, different = 0, seen = 0;
        for (uint32_t f = expected[n].from; f < expected[n].to; f++) {
            uint32_t images[4][3];
            for (int i = 0; i < 4; i++) {
                uint32_t idValue;
                memcpy(&idValue, ids[i], 4);
                for (int k = 0; k < 3; k++)
                    images[i][k] = SCNCutscene_ImageNumberAt(&player.program, idValue, f + k);
                different += memcmp(images[i], images[0], sizeof(images[i])) != 0;
            }
            wrong += images[0][0] >= 6 || images[0][1] == images[0][0] || images[0][2] != (images[0][0] + 1) % 6;
            seen |= 1u << (images[0][0] & 31);
        }
        CHECK(wrong == 0 && different == 0 && seen == 0x3F, "%s: the flames go through their 6 images (%u frames wrong, %u different, %X)",
            expected[n].map, wrong, different, seen);
        CutscenePlayer_Close(&player);
    }
}

// The dolly zoom of the cutscene 0 of scene/02/arar (CameraZoom, 0x189): from the frame 1824 the camera moves back and its
// field of view closes, so that what is at the target is seen with the same size as in the shot before, until the end
static void CheckZoom(const TestContext* context) {
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "02/arar", 0, NULL, &player))
        return;
    const SCNCutscene_Zoom* zoom = SCNCutscene_ZoomAt(&player.program, 1823);
    CHECK(SCNCutscene_ZoomAt(&player.program, 1822) == NULL && zoom != NULL && zoom->frames == 400 && zoom->tangent == 0.0f,
        "arar 0: dolly zoom of 400 frames from 1823");
    const uint32_t frames[] = { 1823, 1824, 1900, 2000, 2080 };
    float size = 0.0f, distance = 0.0f;
    for (size_t i = 0; i < sizeof(frames) / sizeof(frames[0]); i++) {
        Camera3D camera = CutscenePlayer_CameraAt(&player, (float)frames[i] / AUTH_FRAME_RATE);
        float away = Vector3Distance(camera.position, camera.target);
        float seen = away * tanf(camera.fovy * 0.5f * DEG2RAD);
        float ratio = 1.0f / (1.0f - (frames[i] - 1823) / 400.0f);
        if (i == 0) {
            size = seen;
            distance = away;
        }
        CHECK(fabsf(seen - size) < 0.01f * size && fabsf(away - distance * ratio) < 0.01f * away,
            "arar 0, frame %u: camera at %.2f m with %.1f degrees, %.3f of the size of the target at the start, %.2f times as far",
            frames[i], away, camera.fovy, seen / size, away / distance);
    }
    CutscenePlayer_Close(&player);
}

void Test_PlayerEffects(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckPond(context);
    CheckMend(context);
    CheckLamp(context);
    CheckBlur(context);
    CheckZoom(context);
    CheckFlames(context);
}
