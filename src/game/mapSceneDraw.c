#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/text.h"
#include "game/characterLight.h"
#include "game/lineWalk.h"
#include "game/mapDate.h"
#include "game/mapScene.h"
#include "render/skyRender.h"
#include "render/waterRender.h"
#include "render/weatherRender.h"
#include "scenario/scnDisplay.h"

#define MAPSCENEDRAW_PATH_SIZE  1200

static SkyRender g_skyRender;   // The sky drawn, kept from a map to the next (its shader is created at the first draw)
static SkyRender g_fadeRender;  // The sky that appears in a crossfade
static bool g_skyRenderInit;
static WeatherRender g_weatherRender;   // The particles of the rain and the snow, kept from a map to the next
static WaterRender g_waterRenders[SCNMAP_WATERS]; // The surfaces of water of the program
static WaterRender g_foamRenders[SCNMAP_WATERS];  // Their foam
static WaterRender g_wakeRenders[SCNMAP_WATERS];  // Their wake
// The alpha of the points of their wake: the file read, its layers (0 if it can't be read)
static struct {
    char        path[1024];
    uint8_t     alpha[SCNMAP_WAKE_LAYERS * WATERWAVES_SIDE * WATERWAVES_SIDE];
    uint32_t    layers;
} g_wakeAlpha[SCNMAP_WATERS];
static WaterWaves g_waves[SCNMAP_WATERS];           // Their waves
static SCNMap_Water g_wavesOf[SCNMAP_WATERS];       // The surface whose waves they are
static LineWalk g_walks[SCNDISPLAY_WALKS];          // Of the characters that follow a path, by path of the display
static SCNDisplay_Walk g_walkPaths[SCNDISPLAY_WALKS]; // Their path, to start again when it changes
static bool g_weatherRenderInit;

bool MapScene_WalkTransform(uint32_t id, float y, float frame, Matrix* transform) {
    const SCNDisplay* display = MapDate_Display();
    for (uint32_t i = 0; display != NULL && i < display->walkCount; i++) {
        const SCNDisplay_Walk* path = &display->walks[i];
        if (path->character != id || path->speed <= 0.0f)
            continue;
        // From the start again for another path (another map or date)
        LineWalk* walk = &g_walks[i];
        if (memcmp(&g_walkPaths[i], path, sizeof(*path)) != 0) {
            g_walkPaths[i] = *path;
            LineWalk_Start(walk, path, y);
        }
        LineWalk_Advance(walk, path, frame > 0.0f ? (uint32_t)frame : 0);
        float angles[3], position[3] = { walk->position[0], y, walk->position[2] };
        LineWalk_Angles(walk, angles);
        *transform = Scene3D_PlaceTransform(0.0f, angles, position);
        return true;
    }
    return false;
}

// The instance of a character of the map that follows a path of the program, at the height of its script
static void WalkInstance(const MapCharacter* character, float frame, MT5Render_Instance* instance) {
    const char* id = character->info.id;
    if (strlen(id) != 4 || character->info.human)
        return;
    uint32_t idValue = (uint32_t)(uint8_t)id[0] | (uint32_t)(uint8_t)id[1] << 8 | (uint32_t)(uint8_t)id[2] << 16 |
        (uint32_t)(uint8_t)id[3] << 24;
    if (MapScene_WalkTransform(idValue, character->info.position[1], frame, &instance->transform))
        instance->center = Vector3Transform(instance->model->mesh.center, instance->transform);
}

// The waves of a surface at a frame, made again for another surface or other waves (with its file of speeds)
static void ComputeWaves(uint32_t w, const SCNMap_Water* water, const char* content, int32_t frame, const float ambient[3],
    WaterWaves_Grid* grid) {
    SCNMap_Water* of = &g_wavesOf[w];
    if (!of->present || of->handle != water->handle || of->scale != water->scale || strcmp(of->speedFile, water->speedFile) != 0 ||
        memcmp(of->waves, water->waves, sizeof(of->waves)) != 0 || memcmp(of->speeds, water->speeds, sizeof(of->speeds)) != 0) {
        *of = *water;
        float speeds[WATERWAVES_COUNT * WATERWAVES_COUNT * 2];
        size_t size = 0;
        uint8_t* data = water->speedFile[0] != '\0' ? File_LoadToMemoryEx(TextFormat("%s/%s", content, water->speedFile), &size) : NULL;
        if (data != NULL && size >= sizeof(speeds))
            memcpy(speeds, data, sizeof(speeds));
        else if (water->speedFile[0] != '\0')
            Log_Warning("The speeds of the waves %s can't be read\n", water->speedFile);
        WaterWaves_Init(&g_waves[w], water, data != NULL && size >= sizeof(speeds) ? speeds : NULL);
        free(data);
    }
    WaterWaves_Compute(&g_waves[w], water, frame, ambient, grid);
}

// The alpha of the points of the wake of a surface, read again for another file. False if it has no layer
static bool WakeAlpha(uint32_t w, const char* content, const SCNMap_Water* water) {
    const char* path = TextFormat("%s/%s", content, water->wakeAlpha);
    if (strcmp(g_wakeAlpha[w].path, path) != 0) {
        snprintf(g_wakeAlpha[w].path, sizeof(g_wakeAlpha[w].path), "%s", path);
        g_wakeAlpha[w].layers = 0;
        size_t size = 0;
        uint8_t* data = File_LoadToMemoryEx(path, &size);
        const size_t layer = WATERWAVES_SIDE * WATERWAVES_SIDE;
        if (data != NULL && size >= layer) {
            g_wakeAlpha[w].layers = (uint32_t)(size / layer > SCNMAP_WAKE_LAYERS ? SCNMAP_WAKE_LAYERS : size / layer);
            memcpy(g_wakeAlpha[w].alpha, data, g_wakeAlpha[w].layers * layer);
        } else
            Log_Warning("The alpha of the wake %s can't be read\n", water->wakeAlpha);
        free(data);
    }
    return g_wakeAlpha[w].layers > 0;
}

// The surfaces of water of the program: those of another view (a cutscene), else the one of the map at its date, lit by
// an ambient color (NULL: white)
static void DrawWater(MapScene* scene, float frame, const MapScene_Changes* changes, const float ambient[3]) {
    const SCNDisplay* display = MapDate_Display();
    const SCNMap_Water* waters = changes != NULL && changes->waters != NULL ? changes->waters :
        display != NULL ? &display->water : NULL;
    uint32_t count = changes != NULL && changes->waters != NULL ? SCNMAP_WATERS : 1;
    char content[1024];
    if (waters == NULL || !MapProgram_ContentFolder(scene->filename, content, sizeof(content)))
        return;
    for (uint32_t w = 0; w < count; w++) {
        if (!waters[w].present || waters[w].hidden ||
            !WaterRender_Load(&g_waterRenders[w], TextFormat("%s/%s", content, waters[w].texture)))
            continue;
        static WaterWaves_Grid s_grid;
        ComputeWaves(w, &waters[w], content, (int32_t)floorf(frame), ambient, &s_grid);
        WaterRender_Draw(&g_waterRenders[w], &waters[w], &s_grid, frame, &scene->fog);
        // The foam started by the program (e.g. where Chai falls into the sea of scene/03/mend)
        uint8_t alpha[SCNMAP_FOAM_POINTS * SCNMAP_FOAM_POINTS];
        if (SCNMap_FoamAlpha(&waters[w], (int32_t)frame, alpha) &&
            WaterRender_Load(&g_foamRenders[w], TextFormat("%s/%s", content, waters[w].foam)))
            WaterRender_DrawFoam(&g_foamRenders[w], &waters[w], &s_grid, alpha,
                waters[w].foamFrame == INT32_MIN ? frame : frame - (float)waters[w].foamFrame + 1.0f, &scene->fog);
        // The wake behind a ship (e.g. the one that leaves the harbor in the ending of scene/03/mend), once the alpha
        // of its points is loaded
        if (waters[w].wake[0] != '\0' && waters[w].wakeAlpha[0] != '\0' && WakeAlpha(w, content, &waters[w]) &&
            WaterRender_Load(&g_wakeRenders[w], TextFormat("%s/%s", content, waters[w].wake)))
            WaterRender_DrawWake(&g_wakeRenders[w], &waters[w], &s_grid, g_wakeAlpha[w].alpha, g_wakeAlpha[w].layers,
                frame, &scene->fog);
    }
}

// The visible instances: the models of the map, the doors and the characters (only the visible ones have an instance),
// with the changes of another view if it isn't NULL
// A character left to the cutscene (MapSceneModels_HasInstance) whose package the program of the cutscene has loaded
static bool PackageLoadedBy(MapScene* scene, const MapScene_Changes* changes, uint32_t character) {
    bool loaded = false;
    return changes != NULL && changes->packageLoaded != NULL &&
        changes->packageLoaded(scene->packages[scene->characters[character].package].name, &loaded) && loaded;
}

// A character whose package the program frees, not loaded in the cutscene
static bool PackageFreedBy(MapScene* scene, const MapScene_Changes* changes, uint32_t character) {
    int package = scene->characters[character].package;
    return changes != NULL && changes->packageFreed != NULL && package >= 0 && scene->packages[package].byProgram &&
        changes->packageFreed(scene->packages[package].name);
}

// A character left to the cutscene is drawn if its package is loaded, and no character with its ID is drawn before it
static bool CutsceneLoads(MapScene* scene, const MapScene_Changes* changes, uint32_t character) {
    if (!PackageLoadedBy(scene, changes, character))
        return false;
    for (uint32_t c = 0; c < character; c++) {
        bool left;
        if (strcmp(scene->characters[c].info.id, scene->characters[character].info.id) == 0 &&
            MapSceneModels_HasInstance(scene, c, &left) && (!left || PackageLoadedBy(scene, changes, c)))
            return false;
    }
    return true;
}

// The lighting of a character of the map: the one of the scene, with its own light if it has it
static const MT5Render_Lighting* CharacterLighting(MapScene* scene, uint32_t index, const MT5Render_Instance* instance,
    const MT5Render_Lighting* lighting, const SCNMap_State* state, Camera3D camera) {
    const CHRT_Character* info = &scene->characters[index].info;
    SCNMap_Light light;
    uint32_t idValue = 0;
    memcpy(&idValue, info->id, strlen(info->id) < 4 ? strlen(info->id) : 4);
    if (lighting == NULL || scene->characterLighting == NULL)
        return lighting;
    bool lit = lighting->characterLights && SCNMap_CharacterLight(state, idValue, info->refBoard, info->human, &light);
    bool sun = lighting->lights != NULL && CharacterLight_HasSun(state, idValue, info->human);
    if (!lit && !sun)
        return lighting;
    MT5Render_Lighting* own = &scene->characterLighting[index];
    *own = *lighting;
    if (sun) {
        float color[3], intensity;
        MapScene_SunColor(scene, state, color, &intensity);
        CharacterLight_Sun(own, color, intensity, (Vector3) { instance->transform.m12, instance->transform.m13, instance->transform.m14 }, camera);
    }
    if (lit)
        CharacterLight_Add(own, &light, &instance->model->mesh, NULL, instance->transform, camera);
    return own;
}

static void DrawModels(MapScene* scene, Camera3D camera, const MapScene_Changes* changes) {
    if (scene->visibleInstances == NULL)
        return;
    // The fog of the weather module or of the FOG chunk, and the light of the weather module, with the sky
    SCNSky_Air air = { 0 };
    bool hasAir = scene->options->sky && MapSceneDate_Air(scene, &air);
    MAPINFO_Fog source = { 0 };
    Fog_Settings fog = { 0 };
    bool hasFog = changes != NULL && changes->fog != NULL ? changes->fog->present : MapSceneDate_Fog(scene, &source);
    if (changes != NULL && changes->fog != NULL)
        source = *changes->fog;
    if (scene->options->sky && hasFog)
        fog = (Fog_Settings) { true, source.nearDistance, source.farDistance, source.density, { ((source.color >> 16) & 0xFF) / 255.0f,
            ((source.color >> 8) & 0xFF) / 255.0f, (source.color & 0xFF) / 255.0f } };
    // The Steam version replaces this fog of MFSY (0x14026CF70)
    if (fog.on && fog.nearDistance == 40.0f && fog.farDistance == 60.0f && scene->filename != NULL &&
        Text_EqualsIgnoreCase(GetFileName(GetDirectoryPath(scene->filename)), "mfsy")) {
        fog.nearDistance = 20.25f;
        fog.farDistance = 200.0f;
        fog.scale = 800.0f;
    }
    MT5Render_SetFog(&scene->render, &fog);
    scene->fog = fog;
    // The characters lit by the lights of the other view, by the weather module (its ambient light and the intensity of
    // its light 0, shown with the direction and the color of its tables, which the game doesn't set), or by the map.
    // The models of the map and the doors are lit by the lights of the interiors too, else from the camera: only their
    // triangles without vertex colors, as in the game (e.g. most of the room of scene/02/toki). Each character with a
    // light has its own besides (CharacterLighting)
    const MT5Render_Lighting* lighting = NULL;
    const MT5Render_Lighting* mapLighting = NULL;
    const SCNMap_State* state = changes != NULL ? changes->state : MapSceneDate_MapState(scene, false);
    if (changes != NULL) {
        lighting = changes->lighting;
        mapLighting = lighting;
    }
    else if (scene->options->lights && hasAir && (scene->sky.air & SCNSKY_AIR_LIGHT))
        lighting = MapScene_AirLighting(scene, 0);
    else if (scene->options->lights && scene->renderLights != NULL && !MapScene_IsOutdoorGroup(scene, 0)) {
        MapScene_GroupLighting(scene, 0, 0, NULL, &scene->lighting, scene->renderLights, scene->file.lightCount);
        lighting = &scene->lighting;
        mapLighting = lighting;
    }
    uint32_t count = 0;
    for (uint32_t i = 0; i < scene->mapModelCount && MapScene_Visible(scene, MAPSCENE_MAP_MODEL, -1); i++) {
        bool hidden = MapSceneDate_IsHidden(scene, i), loaded;
        if (!MapScene_Visible(scene, MAPSCENE_MAP_MODEL, (int32_t)i) && !(scene->visibleHidesDate && hidden && changes != NULL))
            continue;
        bool shown = !hidden || (scene->visibleHidesDate && changes == NULL);
        float fade = 0.0f;
        int slot = MapSceneDate_ModelSlot(scene, i, &loaded);
        // The slot of the model in the state of the other view
        if (changes != NULL && changes->mapModelSlot != NULL && scene->mapModelFiles != NULL &&
            changes->mapModelSlot(scene->mapModelPackages[i], scene->mapModelFiles[i], &slot)) {
            if (slot < 0)
                continue;
            shown = !MapSceneDate_IsSlotHidden(scene, slot);
        }
        if (changes != NULL && changes->mapModel != NULL && slot >= 0)
            changes->mapModel(slot, &shown, &fade);
        if (!shown || fade >= 1.0f)
            continue;
        // The place that the program gives to the slot (MapModelPosition): turned, then translated
        float translation[3] = { 0 }, angle = 0.0f;
        bool placed = SCNMap_SlotPlace(MapSceneDate_MapState(scene, false), slot, translation, &angle);
        if (changes != NULL && changes->mapModelPlace != NULL && slot >= 0)
            changes->mapModelPlace(slot, &placed, translation, &angle);
        scene->visibleInstances[count] = scene->instances[i];
        if (placed)
            scene->visibleInstances[count].transform = MatrixMultiply(scene->instances[i].transform,
                MatrixMultiply(MatrixRotateY(angle), MatrixTranslate(translation[0], translation[1], translation[2])));
        bool baked = changes != NULL && slot >= 0 && slot < SCNMAP_SLOTS && (changes->bakedSlots & (1u << slot)) != 0;
        bool sun = changes != NULL && slot >= 0 && slot < SCNMAP_SLOTS && (changes->sunSlots & (1u << slot)) != 0;
        scene->visibleInstances[count].lighting = baked ? changes->bakedLighting : sun ? changes->sunLighting : mapLighting;
        scene->visibleInstances[count].fade = fade;
        // Those out of the view aren't drawn, nor their translucent triangles sorted
        if (MT5Render_InView(scene->visibleInstances[count].model, scene->visibleInstances[count].transform))
            count++;
    }
    for (uint32_t i = 0; i < scene->file.doorCount && MapScene_Visible(scene, MAPSCENE_DOOR, -1); i++) {
        if (changes != NULL && changes->doorHidden != NULL && changes->doorHidden(&scene->file.doors[i]))
            continue;
        if (scene->doorInstances[i] >= 0 && MapScene_Visible(scene, MAPSCENE_DOOR, (int32_t)i) &&
            MT5Render_InView(scene->instances[scene->doorInstances[i]].model, scene->instances[scene->doorInstances[i]].transform)) {
            scene->visibleInstances[count] = scene->instances[scene->doorInstances[i]];
            scene->visibleInstances[count].frame = MapSceneDate_IsDoorClosed(scene, i) ? MT5MESH_FRAME_CLOSE : MT5MESH_FRAME_OPEN;
            scene->visibleInstances[count++].lighting = mapLighting;
        }
    }
    // In the order of MapSceneModels_ShowCharacters, which gives an instance to the shown characters with a model; those
    // that follow a path placed at the frame
    float frame = changes != NULL ? changes->frame : scene->time * 30.0f;
    uint32_t instance = scene->characterInstances;
    for (uint32_t i = 0; i < scene->characterCount && instance < scene->instanceCount && MapScene_Visible(scene, MAPSCENE_CHARACTER, -1); i++) {
        const MapCharacter* character = &scene->characters[i];
        bool leftToCutscene;
        if (!MapSceneModels_HasInstance(scene, i, &leftToCutscene))
            continue;
        // The shutters and the insides of the shops by the hour of the date
        float fade = !scene->visibleHidesDate && MapSceneDate_IsCharacterHidden(scene, i) ? 1.0f : 0.0f;
        // A package that the program loads, which the map hides at the date: drawn if the program of the cutscene has
        // loaded it, unless a character with its ID is drawn before it
        if (leftToCutscene && !CutsceneLoads(scene, changes, i))
            fade = 1.0f;
        if (!leftToCutscene && PackageFreedBy(scene, changes, i))
            fade = 1.0f;
        if (changes != NULL && changes->characterFade != NULL && fade < 1.0f)
            fade = changes->characterFade(&character->info);
        if (fade < 1.0f) {
            scene->visibleInstances[count] = scene->instances[instance];
            WalkInstance(character, frame, &scene->visibleInstances[count]);
            // The objects without RefBoard (e.g. the doors DOOR and DOR2 of scene/02/toki) are lit as the map
            scene->visibleInstances[count].lighting = CharacterLighting(scene, i, &scene->visibleInstances[count], lighting, state, camera);
            uint32_t images = scene->visibleInstances[count].model->mesh.frameCount;
            if (images > 0 && changes != NULL && changes->characterImage != NULL) {
                uint32_t image = changes->characterImage(&character->info);
                scene->visibleInstances[count].frame = image < images ? image : 0;
            }
            scene->visibleInstances[count++].fade = fade;
        }
        instance++;
    }
    if (count > 0)
        MT5Render_DrawInstances(&scene->render, scene->visibleInstances, count, camera);
    if (MapScene_Visible(scene, MAPSCENE_MAP_MODEL, -1) && (changes == NULL || !changes->waterAfter))
        DrawWater(scene, frame, changes, lighting != NULL ? lighting->ambient : NULL);
}

void MapScene_DrawWater(MapScene* scene, const MapScene_Changes* changes) {
    if (scene == NULL || !MapScene_Visible(scene, MAPSCENE_MAP_MODEL, -1))
        return;
    // Lit and at the frame as DrawModels gives them
    const MT5Render_Lighting* lighting = changes != NULL ? changes->lighting : NULL;
    DrawWater(scene, changes != NULL ? changes->frame : scene->time * 30.0f, changes,
        lighting != NULL ? lighting->ambient : NULL);
}

uint32_t MapScene_LightCount(MapScene* scene) {
    return scene != NULL ? scene->file.lightCount : 0;
}

// Whether the weather module sets the ambient light and the intensity of the light 0 in a state of the map (NULL: as at its
// start)
static bool AirSetsLight(MapScene* scene, const SCNMap_State* state) {
    return (scene->sky.air & SCNSKY_AIR_LIGHT) != 0 && !(state != NULL && (state->airStopped ||
        (state->airLight == SCNMAP_SET && !state->airLightOn)));
}

// Whether the lights are those that the program sets after LightsReset with the module stopped, which would write over them
static bool ProgramSetsSun(const SCNMap_State* state) {
    return state != NULL && state->airStopped && state->sun == SCNMAP_SET && !state->lamps;
}

// The tables of the weather module at the date. The module keeps the ambient light and the intensity even if the program
// doesn't let it set them in the scene (0x0C1BBD64, 0x0C1BBD70). Without its direction and its color, the light 0 has those
// that LightGroup and LightsReset give it (0x0C0EB8B4): white and downwards
static SCNSky_Air SunAt(MapScene* scene) {
    SCNSky_Air air = { .ambient = 1.0f, .intensity = 1.0f };
    if (scene->sky.source == SCNSKY_WEATHER)
        SCNSky_AirAt(MapDate_Weather(), &scene->options->gameDate, &air);
    if ((scene->sky.air & SCNSKY_AIR_SUN) != SCNSKY_AIR_SUN) {
        for (int c = 0; c < 3; c++) {
            air.light[c] = 1.0f;
            air.direction[c] = c == 1 ? -1.0f : 0.0f;
        }
    }
    return air;
}

// The light 0, directional, with the ambient light and the intensity of the weather module
static void FillSun(MapScene* scene, MT5Render_Lighting* lighting) {
    SCNSky_Air air = SunAt(scene);
    Vector3 direction = Vector3Normalize((Vector3) { air.direction[0], air.direction[1], -air.direction[2] });
    *lighting = (MT5Render_Lighting) { { air.ambient, air.ambient, air.ambient }, 0, NULL, { direction.x, direction.y, direction.z },
        { air.light[0] * air.intensity, air.light[1] * air.intensity, air.light[2] * air.intensity } };
}

// The light that the weather module sets at the date, every frame, over the one of the group of lights (the ambient light
// and the intensity of the light 0, shown with the direction and the color of its tables), with the one of the characters of
// a group
static const MT5Render_Lighting* FillAirLighting(MapScene* scene, uint32_t group) {
    FillSun(scene, &scene->airLighting);
    scene->airLighting.characterLights = MapScene_HasCharacterLights(scene, group);
    return &scene->airLighting;
}

bool MapScene_SunLighting(MapScene* scene, MT5Render_Lighting* lighting) {
    if (scene == NULL || scene->sky.source != SCNSKY_WEATHER)
        return false;
    FillSun(scene, lighting);
    return true;
}

void MapScene_SunColor(MapScene* scene, const SCNMap_State* state, float color[3], float* intensity) {
    SCNSky_Air air = SunAt(scene);
    memcpy(color, air.light, sizeof(air.light));
    *intensity = AirSetsLight(scene, state) ? air.intensity : 1.0f;
    if (ProgramSetsSun(state)) {
        memcpy(color, state->lights[0].color, sizeof(state->lights[0].color));
        *intensity = state->lights[0].intensity;
    }
}

const MT5Render_Lighting* MapScene_AirLighting(MapScene* scene, uint32_t group) {
    return scene != NULL && (scene->sky.air & SCNSKY_AIR_LIGHT) != 0 ? FillAirLighting(scene, group) : NULL;
}

const MT5Render_Lighting* MapScene_StateAirLighting(MapScene* scene, const SCNMap_State* state) {
    uint32_t group = state != NULL ? state->lightGroup : 0;
    if (ProgramSetsSun(state) || (state != NULL && state->airLight == SCNMAP_SET && !state->airLightOn))
        return NULL;
    // The module starts on in every map: the flags of the whole program (scene->sky.air) have it off in scene/01/jd00,
    // which only switches it off for the cutscenes of DNOZ
    if (MapScene_IsOutdoorGroup(scene, group))
        return MapSceneDate_SunLight(scene, state) ? FillAirLighting(scene, group) : NULL;
    // Only while the light 0 is the sun: LightGroup switches it off, but in its groups of mode 1, and puts its lamps
    if (state != NULL && state->sun == SCNMAP_SET && !state->sunOn)
        return NULL;
    return MapScene_AirLighting(scene, group);
}

bool MapScene_AirAmbient(MapScene* scene, const SCNMap_State* state, float ambient[3]) {
    if (scene == NULL || !AirSetsLight(scene, state))
        return false;
    SCNSky_Air air = { 0 };
    SCNSky_AirAt(MapDate_Weather(), &scene->options->gameDate, &air);
    for (int c = 0; c < 3; c++)
        ambient[c] = air.ambient;
    return true;
}

bool MapScene_IsOutdoorGroup(MapScene* scene, uint32_t group) {
    return scene != NULL && group < scene->file.lightGroupCount && scene->file.lightGroups[group].mode == MAPINFO_LIGHTS_OUTDOOR;
}

// A light that is on, among those of the lighting
static void AddLight(MT5Render_Lighting* lighting, const SCNMap_LightState* light, MT5Render_Light* lights, uint32_t max) {
    if (!light->on)
        return;
    if (light->type == SCNMAP_LIGHT_DIRECTIONAL) {
        Vector3 color = { light->color[0] * light->intensity, light->color[1] * light->intensity, light->color[2] * light->intensity };
        Vector3 other = { lighting->sunColor[0], lighting->sunColor[1], lighting->sunColor[2] };
        if (Vector3LengthSqr(color) <= Vector3LengthSqr(other))
            return;
        Vector3 direction = Vector3Normalize((Vector3) { light->direction[0], light->direction[1], light->direction[2] });
        memcpy(lighting->sunColor, &color, sizeof(lighting->sunColor));
        memcpy(lighting->sunDirection, &direction, sizeof(lighting->sunDirection));
    } else if ((light->type == SCNMAP_LIGHT_POINT || light->type == SCNMAP_LIGHT_SPOT) && lighting->lightCount < max) {
        MT5Render_Light* l = &lights[lighting->lightCount++];
        memcpy(l->position, light->position, sizeof(l->position));
        memcpy(l->color, light->color, sizeof(l->color));
        l->intensity = light->intensity;
        l->fullRange = light->range * light->full;
        l->range = light->range;
        l->spot = light->type == SCNMAP_LIGHT_SPOT;
        Vector3 to = Vector3Normalize((Vector3) { -light->direction[0], -light->direction[1], -light->direction[2] });
        memcpy(l->direction, &to, sizeof(l->direction));
        l->cone = cosf((float)(light->angle & 0xFFFF) * 2.0f * PI / 65536.0f);
    }
}

// The light, with what the program changes of it
static void ChangeLight(SCNMap_LightState* light, const SCNMap_LightState* changes) {
    if (changes->set & SCNMAP_LIGHT_ON)
        light->on = changes->on;
    if (changes->set & (1u << SCNMAP_LIGHT_TYPE_OP))
        light->type = changes->type;
    if (changes->set & (1u << SCNMAP_LIGHT_COLOR_OP))
        memcpy(light->color, changes->color, sizeof(light->color));
    if (changes->set & (1u << SCNMAP_LIGHT_INTENSITY_OP))
        light->intensity = changes->intensity;
    if (changes->set & (1u << SCNMAP_LIGHT_RANGE_OP))
        light->range = changes->range;
    if (changes->set & (1u << SCNMAP_LIGHT_FULL_OP))
        light->full = changes->full;
    if (changes->set & (1u << SCNMAP_LIGHT_POSITION_OP))
        memcpy(light->position, changes->position, sizeof(light->position));
    if (changes->set & (1u << SCNMAP_LIGHT_DIRECTION_OP))
        memcpy(light->direction, changes->direction, sizeof(light->direction));
    if (changes->set & (1u << SCNMAP_LIGHT_ANGLE_OP))
        light->angle = changes->angle;
}

// What the weather module writes every frame in the light 0, whatever it is, unless the program has stopped it (e.g. for
// the ending of scene/03/mend, which sets its own)
static void ChangeBySun(MapScene* scene, const SCNMap_State* state, SCNMap_LightState* light) {
    if (scene->sky.source != SCNSKY_WEATHER || state->airStopped)
        return;
    SCNSky_Air air = { 0 };
    SCNSky_AirAt(MapDate_Weather(), &scene->options->gameDate, &air);
    if ((scene->sky.air & SCNSKY_AIR_SUN) == SCNSKY_AIR_SUN) {
        memcpy(light->color, air.light, sizeof(light->color));
        for (int c = 0; c < 3; c++)
            light->direction[c] = c == 2 ? -air.direction[c] : air.direction[c];
    }
    if (AirSetsLight(scene, state))
        light->intensity = air.intensity;
}

// Where the lights of a group go: to a lighting, or to a table by ID (table not NULL)
typedef struct {
    MT5Render_Lighting* lighting;
    MT5Render_Light*    lights;
    uint32_t            max;
    SCNMap_LightState*  table;
} LightTarget;

static void GiveLight(const LightTarget* target, uint32_t id, const SCNMap_LightState* light) {
    if (target->table == NULL)
        AddLight(target->lighting, light, target->lights, target->max);
    else if (id < SCNMAP_LIGHTS)
        target->table[id] = *light;
}

// The lights of a group as the program leaves them. one: only the light 0; reset: the program has replaced those of the group
static void GiveGroupLights(MapScene* scene, uint32_t group, uint16_t flags, const SCNMap_State* state, bool one, bool reset,
    const LightTarget* target) {
    const MAPINFO_File* file = &scene->file;
    uint32_t found = 0;
    for (uint32_t i = 0; i < file->lightCount && !reset; i++) {
        const MAPINFO_Light* light = &file->lights[i];
        if (light->group != group || (light->flags & flags) != flags || (one && light->id != 0))
            continue;
        SCNMap_LightState l = { SCNMAP_LIGHT_ALL, light->on != 0, light->flags & 7, { light->color[0], light->color[1], light->color[2] },
            light->intensity != 0.0f ? light->intensity : 1.0f, light->range, light->full,
            { light->position[0], light->position[1], light->position[2] },
            { light->direction[0], light->direction[1], light->direction[2] }, (uint32_t)roundf(light->angle * 65536.0f / 360.0f) };
        if (state != NULL && light->id < SCNMAP_LIGHTS) {
            ChangeLight(&l, &state->lights[light->id]);
            found |= 1u << light->id;
        }
        if (state != NULL && light->id == 0)
            ChangeBySun(scene, state, &l);
        GiveLight(target, light->id, &l);
    }
    // Those that the group doesn't have: with the default values, but what the program has set
    for (uint32_t l = 0; l < (one ? 1u : SCNMAP_LIGHTS) && state != NULL && flags == 0; l++) {
        if ((found & (1u << l)) != 0 || state->lights[l].set == 0)
            continue;
        SCNMap_LightState light;
        SCNMap_ResetLight(&light);
        ChangeLight(&light, &state->lights[l]);
        if (l == 0)
            ChangeBySun(scene, state, &light);
        GiveLight(target, l, &light);
    }
}

static bool IsReset(const SCNMap_State* state) {
    return state != NULL && state->sun == SCNMAP_SET && !state->lamps;
}

// The scene only has the light 0
static bool IsOneLight(const MapScene* scene, uint32_t group, const SCNMap_State* state) {
    const MAPINFO_File* file = &scene->file;
    return IsReset(state) ? state->sunOn != 0 : group < file->lightGroupCount && file->lightGroups[group].mode == MAPINFO_LIGHTS_ONE;
}

bool MapScene_ShadowLights(MapScene* scene, const SCNMap_State* state, SCNMap_LightState lights[SCNMAP_LIGHTS]) {
    memset(lights, 0, SCNMAP_LIGHTS * sizeof(*lights));
    if (scene == NULL)
        return false;
    uint32_t group = state != NULL ? state->lightGroup : 0;
    const MT5Render_Lighting* air = MapScene_StateAirLighting(scene, state);
    if (air != NULL) {
        lights[0] = (SCNMap_LightState) { .set = SCNMAP_LIGHT_ALL, .on = 1, .type = SCNMAP_LIGHT_DIRECTIONAL };
        memcpy(lights[0].direction, air->sunDirection, sizeof(lights[0].direction));
        return false;
    }
    LightTarget target = { .table = lights };
    GiveGroupLights(scene, group, 0, state, IsOneLight(scene, group, state), IsReset(state), &target);
    return !IsReset(state) && MapScene_IsOutdoorGroup(scene, group);
}

void MapScene_GroupLighting(MapScene* scene, uint32_t group, uint16_t flags, const SCNMap_State* state, MT5Render_Lighting* lighting,
    MT5Render_Light* lights, uint32_t max) {
    // The ambient color is the last 3 values of the group
    *lighting = (MT5Render_Lighting) { { 1.0f, 1.0f, 1.0f }, 0, lights };
    if (scene == NULL)
        return;
    const MAPINFO_File* file = &scene->file;
    bool reset = IsReset(state), one = IsOneLight(scene, group, state);
    for (int c = 0; c < 3 && group < file->lightGroupCount; c++)
        lighting->ambient[c] = file->lightGroups[group].ambient[c + 1];
    if (state != NULL && state->ambientSet == SCNMAP_SET)
        memcpy(lighting->ambient, state->ambient, sizeof(lighting->ambient));
    if (state != NULL)
        MapScene_AirAmbient(scene, state, lighting->ambient);
    GiveGroupLights(scene, group, flags, state, one, reset, &(LightTarget) { lighting, lights, max });
    lighting->characterLights = reset || MapScene_HasCharacterLights(scene, group);
    if (one)
        lighting->lights = NULL;
}

bool MapScene_HasCharacterLights(MapScene* scene, uint32_t group) {
    if (scene == NULL)
        return false;
    const MAPINFO_File* file = &scene->file;
    for (uint32_t i = 0; i < file->lightCount; i++) {
        const MAPINFO_Light* light = &file->lights[i];
        if (light->group == group && light->id == MAPSCENE_CHARACTER_LIGHT && light->on)
            return false;
    }
    return true;
}

const char* MapScene_Path(MapScene* scene) {
    return scene != NULL ? scene->filename : NULL;
}

void MapScene_DrawMap(MapScene* scene, Camera3D camera, const MapScene_Changes* changes) {
    if (scene == NULL)
        return;
    scene->fog = (Fog_Settings) { 0 };
    DrawModels(scene, camera, changes);
}

const Fog_Settings* MapScene_Fog(MapScene* scene) {
    static const Fog_Settings off = { 0 };
    return scene != NULL ? &scene->fog : &off;
}

const SCNDisplay* MapScene_DateDisplay(MapScene* scene, const SCNMap_Setup* setup) {
    const SCNMap_Setup* own = scene != NULL ? MapDate_Map() : NULL;
    if (own == NULL || setup == NULL || own->packageCount != setup->packageCount)
        return NULL;
    // The slots of the state give the packages by their index
    for (uint32_t i = 0; i < own->packageCount; i++) {
        if (strcmp(own->packages[i].name, setup->packages[i].name) != 0)
            return NULL;
    }
    // Not the previous date while the map opened from a cutscene computes its own: the state of the map at the start of
    // the cutscene would lack the packages that the program loads at the date (e.g. the street of map0 by the park of
    // scene/01/d000)
    const SCNDisplay* display = scene->hasDate ? MapDate_WaitDisplay() : NULL;
    return display != NULL && display->mapFollowed ? display : NULL;
}

static bool FindSky(MapScene* scene, const char* name, char* path, size_t size) {
    char lower[SCNSKY_FILE_SIZE];
    snprintf(lower, sizeof(lower), "%s", TextToLower(name));
    snprintf(path, size, "%s/%s", GetDirectoryPath(scene->filename), lower);
    if (FS_FileExists(path))
        return true;
    char content[1024];
    if (!MapProgram_ContentFolder(scene->filename, content, sizeof(content)))
        return false;
    snprintf(path, size, "%s/sprite/%s", content, lower);
    return FS_FileExists(path);
}

// The file of a sky: in the folder of the map (e.g. scroll69.spr of scene/03/mend), else in the sprite folder of the
// content folder. Returns false if it isn't found. The last ones found are kept: it is asked at each frame drawn
static bool SkyPath(MapScene* scene, const char* name, char* path, size_t size) {
    static struct {
        char    map[MAPSCENEDRAW_PATH_SIZE];
        char    name[SCNSKY_FILE_SIZE];
        char    path[MAPSCENEDRAW_PATH_SIZE];
    } found[4];
    static uint32_t next;
    for (int i = 0; i < 4; i++) {
        if (strcmp(found[i].name, name) == 0 && strcmp(found[i].map, scene->filename) == 0) {
            snprintf(path, size, "%s", found[i].path);
            return true;
        }
    }
    if (!FindSky(scene, name, path, size))
        return false;
    if (strlen(name) < sizeof(found[0].name) && strlen(scene->filename) < sizeof(found[0].map)) {
        snprintf(found[next].map, sizeof(found[next].map), "%s", scene->filename);
        snprintf(found[next].name, sizeof(found[next].name), "%s", name);
        snprintf(found[next].path, sizeof(found[next].path), "%s", path);
        next = (next + 1) % 4;
    }
    return true;
}

// The file of a scroll of a state of the map (scnMap.h): SCROLLnn.SPR, or the one of the weather at the date. NULL for
// none or if not known
static const char* ScrollFile(MapScene* scene, int scroll) {
    if (scroll >= 0)
        return TextFormat("SCROLL%02d.SPR", scroll);
    if (scroll == SCNMAP_SCROLL_WEATHER)
        return SCNSky_WeatherFile(SCNSky_WeatherSky(MapDate_Weather(), &scene->options->gameDate));
    return NULL;
}

// The map shows no scroll: in a state of the map, its scroll is none; without one, the map has no SCRL, SCLM nor SENT
// chunk and its program never calls ScrollSprite (0x0B4) nor SkyWeather (0x175) (e.g. scene/01/yd8s). The game then
// clears the screen with the clear color of the scroll module, which every map starts at 0 (0x0C099A58, called by
// 0x0C09A022) and only the scrolls (their first pixel) and BackColors (0x06F, with its flag) change (0x0C09A288)
static bool HasNoScroll(const MapScene* scene, const SCNMap_State* state) {
    if (state != NULL)
        return state->scroll == SCNMAP_SCROLL_NONE;
    uint32_t value;
    if (scene->sky.source != SCNSKY_NONE || (MAPINFO_ChunkValue(&scene->file, "SCRL", &value) && (int32_t)value >= 0) ||
        MAPINFO_FindChunk(&scene->file, "SCLM") != NULL || MAPINFO_FindChunk(&scene->file, "SENT") != NULL)
        return false;
    for (uint32_t i = 0; i < scene->program.count; i++) {
        if (scene->program.references[i].game == SCNGAME_SCROLL || scene->program.references[i].game == SCNGAME_SKY_WEATHER)
            return false;
    }
    return true;
}

// The sky of the map seen from the camera, in the view, if it is shown: as a state of the map leaves it at a frame (the
// scroll shown and its angles, and the one that appears in a crossfade over it), or as found in the program and the chunks of the map
// (state NULL, or its scroll not known). Over it the colors of the background that the weather module sets every frame,
// unless the state stopped it or switched them off, or else those of the state; below it, the clear color of the state if its flag is set. Without a scroll, the view is
// cleared as the game does (HasNoScroll)
static void DrawSky(MapScene* scene, Camera3D camera, Rectangle view, const SCNMap_State* state, int32_t frame) {
    if (!scene->options->sky || (state != NULL && state->skyHidden == SCNMAP_SET))
        return;
    bool clear = state != NULL && state->clear == SCNMAP_SET && state->clearFlag && state->clearColorSet == SCNMAP_SET;
    const char* name = state != NULL ? ScrollFile(scene, state->scroll) : NULL;
    if (name == NULL)
        name = MapSceneDate_SkyFile(scene);
    if (name == NULL && HasNoScroll(scene, state)) {
        uint32_t color = clear ? state->clearColor : 0;
        DrawRectangleRec(view, (Color) { (uint8_t)(color >> 16), (uint8_t)(color >> 8), (uint8_t)color, 255 });
        return;
    }
    char path[MAPSCENEDRAW_PATH_SIZE];
    if (name == NULL || !SkyPath(scene, name, path, sizeof(path)))
        return;
    if (!g_skyRenderInit) {
        SkyRender_Init(&g_skyRender);
        SkyRender_Init(&g_fadeRender);
        g_skyRenderInit = true;
    }
    SCNSky_Air air;
    uint32_t top = 0, bottom = 0;
    bool airOff = state != NULL && (state->airStopped || (state->airBack == SCNMAP_SET && !state->airBackOn));
    if ((scene->sky.air & SCNSKY_AIR_BACK) && !airOff && MapSceneDate_Air(scene, &air)) {
        top = air.fog.top;
        bottom = air.fog.bottom;
    } else if (state != NULL && state->back == SCNMAP_SET) {
        top = state->backColors[0];
        bottom = state->backColors[2];
    }
    float pitch = scene->sky.offset, yaw = 0.0f;
    if (state != NULL && (state->scrollAnglesSet & 1))
        pitch = (float)state->scrollAngles[0] * 360.0f / 65536.0f;
    if (state != NULL && (state->scrollAnglesSet & 2))
        yaw = (float)state->scrollAngles[1] * 360.0f / 65536.0f;
    if (!SkyRender_Load(&g_skyRender, path))
        return;
    SkyRender_Draw(&g_skyRender, camera, view, pitch, yaw, top, bottom, 1.0f, clear ? &state->clearColor : NULL);
    const char* fade = state != NULL && state->fading ? ScrollFile(scene, state->fadeScroll) : NULL;
    if (fade != NULL && SkyPath(scene, fade, path, sizeof(path)) && SkyRender_Load(&g_fadeRender, path))
        SkyRender_Draw(&g_fadeRender, camera, view, pitch, yaw, top, bottom, SCNMap_FadeAlpha(state, frame),
            clear ? &state->clearColor : NULL);
}

// The rain and the snow of a state of the map at a frame (NULL, INT32_MIN: those of the program at the date), seen from
// camera in a view of an aspect ratio, inside the 3D mode, the particles moved by a number of frames
static void DrawWeather(MapScene* scene, Camera3D camera, float aspect, const SCNMap_State* state, int32_t frame, float frames) {
    SCNWeather weather;
    if (!scene->options->weather || !MapSceneDate_Weather(scene, state, frame, &weather))
        return;
    SCNMap_State merged;
    state = MapSceneDate_WeatherState(scene, state, &merged);
    if (!g_weatherRenderInit) {
        WeatherRender_Init(&g_weatherRender);
        g_weatherRenderInit = true;
    }
    char path[MAPSCENEDRAW_PATH_SIZE];
    if (SkyPath(scene, "W_SNOW.PVR", path, sizeof(path)))
        WeatherRender_LoadSnow(&g_weatherRender, path);
    // The volumes without particles, in the coordinates of the game (those of the scene)
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    float position[3] = { camera.position.x, camera.position.y, camera.position.z };
    float look[3] = { forward.x, forward.y, forward.z }, up[3] = { camera.up.x, camera.up.y, camera.up.z };
    float tanY = tanf(camera.fovy * DEG2RAD * 0.5f);
    SCNMap_Volume volumes[SCNMAP_VOLUMES];
    uint32_t count = SCNWeather_Volumes(state, MapDate_Program(), position, look, up, tanY * aspect, tanY, volumes);
    SCNMap_Volume set[SCNMAP_VOLUMES];
    uint32_t setCount = 0;
    for (int v = 0; v < SCNMAP_VOLUMES && count > 0; v++) {
        if (volumes[v].set == SCNMAP_SET)
            set[setCount++] = volumes[v];
    }
    WeatherRender_Update(&g_weatherRender, &weather, frames);
    WeatherRender_Draw(&g_weatherRender, camera, &weather, set, setCount);
}

void MapScene_DrawWeather(MapScene* scene, Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame, float frames) {
    if (scene != NULL)
        DrawWeather(scene, camera, area.height > 0.0f ? area.width / area.height : 1.0f, state, (int32_t)frame, frames);
}

void MapScene_DrawSky(MapScene* scene, Camera3D camera, Rectangle area) {
    if (scene != NULL)
        DrawSky(scene, camera, area, MapSceneDate_MapState(scene, false), INT32_MIN);
}

void MapScene_DrawSkyState(MapScene* scene, Camera3D camera, Rectangle area, const SCNMap_State* state, uint32_t frame) {
    if (scene != NULL)
        DrawSky(scene, camera, area, state, (int32_t)frame);
}

// As the game builds it (0x0C0F4AC6): the reflection in the plane (0x0C1D38B0: x - 2 (n.x - n.p) n, with the normal as
// given), then, if the angles are given, turned around the point of the plane by X, Y and Z
bool MapScene_MirrorTransform(const SCNMap_State* state, Matrix* transform) {
    if (state == NULL || state->mirror != SCNMAP_SET)
        return false;
    const float* p = state->mirrorPlane;
    const float* n = state->mirrorPlane + 3;
    float d = 2.0f * (n[0] * p[0] + n[1] * p[1] + n[2] * p[2]);
    Matrix reflect = {
        1.0f - 2.0f * n[0] * n[0], -2.0f * n[0] * n[1], -2.0f * n[0] * n[2], d * n[0],
        -2.0f * n[1] * n[0], 1.0f - 2.0f * n[1] * n[1], -2.0f * n[1] * n[2], d * n[1],
        -2.0f * n[2] * n[0], -2.0f * n[2] * n[1], 1.0f - 2.0f * n[2] * n[2], d * n[2],
        0.0f, 0.0f, 0.0f, 1.0f
    };
    if (state->mirrorTurned) {
        const float units = 2.0f * PI / 65536.0f;
        Matrix turn = MatrixMultiply(MatrixTranslate(-p[0], -p[1], -p[2]), MatrixRotateX((float)state->mirrorAngles[0] * units));
        turn = MatrixMultiply(turn, MatrixRotateY((float)state->mirrorAngles[1] * units));
        turn = MatrixMultiply(turn, MatrixRotateZ((float)state->mirrorAngles[2] * units));
        reflect = MatrixMultiply(reflect, MatrixMultiply(turn, MatrixTranslate(p[0], p[1], p[2])));
    }
    *transform = reflect;
    return true;
}

