// The scene of the cutscene: its camera, its characters, the map around them with what its program changes, and what is
// drawn over it (the poem, the fades of the screen, the border, the labels and the subtitles)
#include "app/gameDB.h"
#include "core/growArray.h"
#include "game/characterLight.h"
#include "game/nightLight.h"
#include "render/mt5Render.h"
#include "render/particlesRender.h"
#include "render/scene3D.h"
#include "scenario/scnCutscene.h"
#include "views/auth/authView.h"
#include "views/auth/authViewInternal.h"
#include "views/mapinfo/mapinfoView.h"
#include "views/views.h"

#define AUTHVIEW_NEAR           0.05    // Planes of the camera of the cutscene, and of the free camera with the map
#define AUTHVIEW_FAR            2000.0
#define AUTHVIEW_SHADOW_DISTANCE 100.0f // Where the shadows on the ground end in the maps without fog
#define AUTHVIEW_CAMERA_FOV     55.4f   // Horizontal, of the cameras without a valid field of view (the usual one)

// The camera of the cutscene at a time, with its roll, and shaken by the program of the map (CameraShake, e.g.
// by the lightning of the cutscene 24 of scene/01/op00): the game moves the view in the space of the camera
static Camera3D CameraAt(float time) {
    // At the frame that the program and the commands take, as the characters (CutscenePose_CharacterTransform): the time can
    // be just before the frame of a cut, which then would come after what the program changes at it (e.g. the letter MALS
    // shown at the frame 701 of seqdata3.bin of DJHN_03 in scene/01/d000)
    Camera3D camera = Scene3D_CurveCamera(g_auth.player.sequence.camera, time + 0.001f / AUTH_FRAME_RATE,
        AUTHVIEW_CAMERA_FOV);
    float shake[2];
    if (SCNCutscene_ShakeAt(&g_auth.player.program, SCNCutscene_ProgramFrame((uint32_t)(time * AUTH_FRAME_RATE + 0.001f)), shake)) {
        Vector3 forward, right, up;
        Scene3D_CameraAxes(camera, &forward, &right, &up);
        Vector3 move = Vector3Add(Vector3Scale(right, -shake[0]), Vector3Scale(up, -shake[1]));
        camera.position = Vector3Add(camera.position, move);
        camera.target = Vector3Add(camera.target, move);
    }
    return camera;
}

Camera3D AUTHDraw_Camera(void) {
    return CameraAt(g_auth.player.time);
}

// Aspect ratio of the screen of the camera of the cutscene in a view
static float ScreenAspect(Rectangle area) {
    switch (g_authOptions.screen) {
    case AUTHVIEW_SCREEN_WIDE: return 16.0f / 9.0f;
    case AUTHVIEW_SCREEN_FILL: return area.height > 0.0f ? area.width / area.height : SCENE3D_GAME_ASPECT;
    default: return SCENE3D_GAME_ASPECT;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// What the program of the map changes in the map

// The fade that the program of the map gives to a character at the current frame (CharacterOpacity): 0 if none
static float ProgramFade(uint32_t idValue) {
    float opacity = 1.0f;
    return SCNCutscene_OpacityAt(&g_auth.player.program, idValue, CutscenePlayer_ProgramFrame(&g_auth.player), &opacity) ? 1.0f - opacity : 0.0f;
}

// The characters of the map that are in the cutscene aren't drawn with the map: the cutscene places them; nor those that
// the program of the map has placed at the current frame, drawn by the cutscene, nor those that it hides or puts to
// sleep (e.g. the machine VM_0 of scene/01/d000, replaced by JIHN for the cutscene 22 of its vending machine), nor the
// props of other scenes (e.g. the quilt FUT1 of scene/01/jomo, over Ryo on his bed in the cutscene 16). The
// others are drawn with the opacity that the program gives them (e.g. the picture GAKU and the doors DOOR and DOR2 of
// scene/02/toki, which fade out from the frame 1800 to 1900 of the cutscene of seqdata0.bin)
static float MapCharacterFade(const CHRT_Character* character) {
    const char* id = character->id;
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        if (strcmp(g_auth.player.sequence.characters[i].id, id) == 0)
            return 1.0f;
    }
    uint32_t idValue = 0;
    memcpy(&idValue, id, strlen(id) < 4 ? strlen(id) : 4);
    if (CutscenePose_MapCharacterHidden(&g_auth.player, character))
        return 1.0f;
    for (uint32_t i = 0; i < g_auth.player.placedCount; i++) {
        if (strcmp(g_auth.player.placed[i].id, id) == 0 && g_auth.player.placed[i].model >= 0 && CutscenePose_PlacedDrawn(&g_auth.player, &g_auth.player.placed[i], CutscenePlayer_ProgramFrame(&g_auth.player)))
            return 1.0f;
    }
    return ProgramFade(idValue);
}

// Whether a character is the door at a frame
static bool IsDoor(uint32_t idValue, const MAPINFO_Door* door, uint32_t frame) {
    const SCNCutscene_Image* image = SCNCutscene_ImageAt(&g_auth.player.program, idValue, frame);
    return image != NULL && image->door && image->record == (uint32_t)door->record;
}

// The door that a character of the cutscene is at the current frame (e.g. dor0 in the cutscene 35 of scene/01/jomo), or
// one whose nodes the program moves (that of the cutscene 36 of scene/02/jomo), or that the program hides (that of
// seqdata3.bin of CTERMO1 in scene/02/d000, replaced by its two leaves). None is left without the house (the dreams of the
// jomo maps)
static bool MapDoorHidden(const MAPINFO_Door* door) {
    uint32_t frame = CutscenePlayer_ProgramFrame(&g_auth.player);
    if (g_auth.player.program.mapFreed)
        return true;
    if (door->record < 0)
        return false;
    if (g_auth.player.program.hiddenDoor == (uint32_t)door->record + 1)
        return true;
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        if (g_auth.player.characterModels[i].model >= 0 && IsDoor(g_auth.player.sequence.characters[i].idValue, door, frame))
            return true;
    }
    for (uint32_t i = 0; i < g_auth.player.placedCount; i++) {
        const CutscenePlayer_Placed* placed = &g_auth.player.placed[i];
        if (placed->model >= 0 && IsDoor(placed->idValue, door, frame) && CutscenePose_PlacedDrawn(&g_auth.player, placed, frame))
            return true;
    }
    return false;
}

// The MAP models that the program of the map shows or hides (MapModelDisplay) and fades (MapModelOpacity) up to the
// current frame (e.g. map.mt5 of scene/02/toki, faded out from the frame 1800 to 1900 of the cutscene of seqdata0.bin,
// hidden until 2520 and faded in up to 2580)
static void MapModelChange(int slot, bool* shown, float* fade) {
    float opacity = 1.0f - *fade;
    SCNMap_State state;
    if (AUTHView_MapState(&state)) {
        // As the path of the program to the cutscene and the cutscene leave it (scnMap.h): the slots it doesn't set
        // are as the map shows them
        uint32_t bit = 1u << slot;
        if ((state.displaySet & bit) && !(state.displayVaries & bit))
            *shown = (state.shown & bit) != 0;
        if (state.opacitySet & bit)
            *fade = 1.0f - state.opacity[slot];
        return;
    }
    if (SCNCutscene_MapModelAt(&g_auth.player.program, (uint32_t)slot, CutscenePlayer_ProgramFrame(&g_auth.player), shown, &opacity))
        *fade = 1.0f - opacity;
}

// The place of a MAP model (MapModelPosition) as the path of the program to the cutscene and the cutscene leave it
static void MapModelPlace(int slot, bool* placed, float translation[3], float* angle) {
    SCNMap_State state;
    if (AUTHView_MapState(&state))
        *placed = SCNMap_SlotPlace(&state, slot, translation, angle);
}

// The slot of a MAP model of a package that the program loads, as the state of the map at the current frame has it
static bool MapModelSlot(const char* package, const char* model, int* slot) {
    SCNMap_State state;
    if (!AUTHView_MapState(&state))
        return false;
    int index = SCNMap_FindPackage(&g_auth.player.mapSetup, package);
    if (index < 0 || SCNMap_ModelIndex(&g_auth.player.mapSetup, index, model) < 0)
        return false;
    *slot = SCNMap_SlotOf(&g_auth.player.mapSetup, &state, index, model);
    return true;
}

// Whether a package of the map is loaded, as the state of the map at the current frame has it
static bool PackageLoaded(const char* package, bool* loaded) {
    SCNMap_State state;
    return AUTHView_MapState(&state) && SCNMap_IsPackageKnown(&g_auth.player.mapSetup, &state, package, loaded);
}

// Whether the program frees a package of the map and it isn't loaded at the current frame. That of the cutscene is always
// loaded: the emulation can start after the program loads it (e.g. YQ14 of scene/01/d000)
static bool PackageFreed(const char* package) {
    bool loaded;
    if (Text_EqualsIgnoreCase(GetFileNameWithoutExt(Path_Folder(g_auth.player.path)), package))
        return false;
    int index = g_auth.player.hasMapSetup ? SCNMap_FindPackage(&g_auth.player.mapSetup, package) : -1;
    return index >= 0 && (g_auth.player.freedPackages[index / 32] & (1u << (index % 32))) != 0 &&
        PackageLoaded(package, &loaded) && !loaded;
}

static MapScene_Changes g_mapChanges = { .characterFade = MapCharacterFade, .mapModel = MapModelChange, .mapModelPlace = MapModelPlace,
    .mapModelSlot = MapModelSlot, .packageLoaded = PackageLoaded, .packageFreed = PackageFreed,
    .doorHidden = MapDoorHidden };

// ---------------------------------------------------------------------------------------------------------------------
// The lights

// The lights of the map at the current frame, as the program of the map changes them
static struct {
    uint32_t            capacity;
    MT5Render_Light*    lights;
    MT5Render_Lighting  lighting;
    NightLight          night;
    MT5Render_Lighting  sun;        // Of the slots of the map lit by the sun (0x1AD)
    uint32_t            lampCapacity;
    MT5Render_Light*    lampLights; // Those of the scene and that of the tail lamp of the motorbike
    MT5Render_Lighting  lamp;
    // The same for each character, with its own light, and for those reflected in the mirror
    uint32_t            characterCapacity, characterCount;
    MT5Render_Lighting* characters;
} g_lights;

// Room for the lightings of the characters drawn in a frame, before drawing them: the instances point to them
static void ResetCharacterLights(uint32_t count) {
    g_lights.characterCount = 0;
    if (count <= g_lights.characterCapacity)
        return;
    MT5Render_Lighting* characters = realloc(g_lights.characters, count * sizeof(MT5Render_Lighting));
    if (characters == NULL)
        return;
    g_lights.characters = characters;
    g_lights.characterCapacity = count;
}

// The lighting of a character of the cutscene: the one of the scene, or that of the sun if the program chooses it for the
// persons (0x1C9), with its own light, as its script (RefBoard) and the program leave it (e.g. dim blue at night in
// scene/01/op00). The objects without RefBoard (e.g. the constellations SEZ1 and SEZ2 of the cutscene of seqdata0.bin of
// scene/02/toki) don't have it
static const MT5Render_Lighting* CharacterLighting(uint32_t idValue, bool refBoard, bool human, const MT5Mesh* mesh, const Matrix* pose,
    Matrix transform, Camera3D camera) {
    const MT5Render_Lighting* lighting = g_mapChanges.lighting;
    SCNMap_Light light;
    if (lighting == NULL || g_lights.characterCount >= g_lights.characterCapacity)
        return lighting;
    bool lit = lighting->characterLights && SCNMap_CharacterLight(g_mapChanges.state, idValue, refBoard, human, &light);
    bool sun = lighting->lights != NULL && CharacterLight_HasSun(g_mapChanges.state, idValue, human);
    if (!lit && !sun)
        return lighting;
    MT5Render_Lighting* own = &g_lights.characters[g_lights.characterCount++];
    *own = *lighting;
    if (sun) {
        float color[3], intensity;
        MapScene_SunColor(MAPINFOView_Scene(), g_mapChanges.state, color, &intensity);
        CharacterLight_Sun(own, color, intensity, (Vector3) { transform.m12, transform.m13, transform.m14 }, camera);
    }
    if (lit)
        CharacterLight_Add(own, &light, mesh, pose, transform, camera);
    return own;
}

// The lights that light the characters at the current frame, NULL if from the camera (the Lights toggle is off, the
// map has no lights, or it is an exterior where the program puts neither the light of the sun nor the lamps): the light of
// the weather module (MapScene_StateAirLighting), the lamps of the night (nightLight.h, which also gives the lights of the
// slots of the map where they are baked), or else the group of lights of the map chosen by the last call to LightGroup,
// before the cutscene (e.g. the group 6 of scene/03/mfbt for those of TERY) or in it, with the ambient color and the lights
// that the program changes after it (e.g. the blue light 4 of the group 1 of scene/02/toki, which fades out from the frame
// 2501 to 2530 of the cutscene of seqdata0.bin)
static const MT5Render_Lighting* CutsceneLighting(Camera3D camera) {
    g_mapChanges.bakedLighting = NULL;
    g_mapChanges.bakedSlots = 0;
    g_mapChanges.sunSlots = 0;
    uint32_t total = MapScene_LightCount(MAPINFOView_Scene());
    if (!g_authOptions.lights || !AUTHView_UsesMap())
        return NULL;
    // As the path of the program to the cutscene and the cutscene leave them. A map without lights can have those that the
    // program sets after LightsReset (the ones of the lightning in scene/01/op00)
    SCNMap_State mapState;
    bool hasState = AUTHView_MapState(&mapState);
    if (total == 0 && !(hasState && mapState.sun == SCNMAP_SET && !mapState.lamps))
        return NULL;
    total += SCNMAP_LIGHTS;
    if (total > g_lights.capacity) {
        MT5Render_Light* lights = realloc(g_lights.lights, total * sizeof(MT5Render_Light));
        if (lights != NULL)
            g_lights.lights = lights;
        else
            return NULL;
        g_lights.capacity = total;
    }
    uint32_t group = hasState ? mapState.lightGroup : 0;
    // The slots lit by the sun whatever the group (0x1AD). The game adds no light to those with the lamps baked
    if (hasState && (mapState.slotSun & ~mapState.baked) != 0 && MapScene_SunLighting(MAPINFOView_Scene(), &g_lights.sun)) {
        g_mapChanges.sunLighting = &g_lights.sun;
        g_mapChanges.sunSlots = mapState.slotSun & ~mapState.baked;
    }
    const MT5Render_Lighting* air = MapScene_StateAirLighting(MAPINFOView_Scene(), hasState ? &mapState : NULL);
    if (air == NULL && hasState && NightLight_Fill(&g_lights.night, MAPINFOView_Scene(), &mapState, camera.position)) {
        g_mapChanges.bakedLighting = &g_lights.night.baked;
        g_mapChanges.bakedSlots = mapState.baked;
        return &g_lights.night.lighting;
    }
    if (air != NULL)
        return air;
    // In an exterior, only if the program has put its own lights after LightsReset (e.g. before DNOZ in scene/01/jd00)
    if (MapScene_IsOutdoorGroup(MAPINFOView_Scene(), group) && !(hasState && mapState.sun == SCNMAP_SET && !mapState.lamps))
        return NULL;
    MapScene_GroupLighting(MAPINFOView_Scene(), group, 0, hasState ? &mapState : NULL, &g_lights.lighting, g_lights.lights, total);
    return &g_lights.lighting;
}

// The lighting of the characters with the red light of the tail lamp of the motorbike (CutsceneLamp_Light), if it is on. The
// models of the map, with their lamps baked, don't have it
static const MT5Render_Lighting* LampLighting(const MT5Render_Lighting* lighting) {
    MT5Render_Light light;
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount && lighting != NULL; i++) {
        if (g_auth.player.characterModels[i].model < 0 || !AUTHDraw_IsCharacterShown(i) || !CutsceneLamp_Light(&g_auth.player, i, &light))
            continue;
        uint32_t count = lighting->lightCount + 1;
        if (count > g_lights.lampCapacity) {
            MT5Render_Light* lights = realloc(g_lights.lampLights, count * sizeof(MT5Render_Light));
            if (lights == NULL)
                return lighting;
            g_lights.lampLights = lights;
            g_lights.lampCapacity = count;
        }
        if (count > 1)
            memcpy(g_lights.lampLights, lighting->lights, (count - 1) * sizeof(MT5Render_Light));
        g_lights.lampLights[count - 1] = light;
        g_lights.lamp = *lighting;
        g_lights.lamp.lights = g_lights.lampLights;
        g_lights.lamp.lightCount = count;
        return &g_lights.lamp;
    }
    return lighting;
}

static bool ShowsMap(void) {
    return g_authOptions.map && AUTHView_UsesMap();
}

// ---------------------------------------------------------------------------------------------------------------------
// The characters

// With movement, shown in the tree, and not hidden nor put to sleep by the program of the map at the current frame (e.g.
// SINF, HOSI, SEZ1, SEZ2 and PNXM, hidden at the frame 1 of the cutscene of seqdata0.bin of scene/02/toki), nor made
// invisible by it (CharacterOpacity 0)
bool AUTHDraw_IsCharacterShown(uint32_t character) {
    const AUTH_Character* c = &g_auth.player.sequence.characters[character];
    bool shown = g_auth.player.characterModels[character].displayed;
    SCNCutscene_ShownAt(&g_auth.player.program, c->idValue, CutscenePlayer_ProgramFrame(&g_auth.player), &shown);
    return HasMovement(c) && g_authOptions.charactersShown && g_auth.shownCharacters[character] && shown &&
        ProgramFade(c->idValue) < 1.0f;
}

// Direction a character faces: rotation Y of 0 faces -Z
static Vector3 CharacterForward(const AUTH_Character* character) {
    float yaw = AUTH_CurveValue(&character->curves[AUTH_CHARACTER_ROTATION_Y], g_auth.player.time, 0.0f) * DEG2RAD;
    return (Vector3) { -sinf(yaw), 0.0f, -cosf(yaw) };
}

// Copies of instances moved by the transform of the mirror, with another lighting, added to *reflected
static void Reflect(const MT5Render_Instance* instances, uint32_t count, Matrix mirror, const MT5Render_Lighting* lighting,
    MT5Render_Instance** reflected, uint32_t* reflectedCount) {
    for (uint32_t i = 0; i < count; i++) {
        MT5Render_Instance copy = instances[i];
        copy.transform = MatrixMultiply(copy.transform, mirror);
        copy.center = Vector3Transform(copy.center, mirror);
        copy.lighting = lighting;
        if (!GROWARRAY_PUSH(*reflected, *reflectedCount, 16, copy))
            return;
    }
}

// The glow of the tail lamp of a motorbike, added to the instances: the copies left in the last frames, which the game keeps in
// the space of the camera of their frame. Where the motorbike was, with the free camera. Returns their number
static uint32_t AddLamp(uint32_t character, float fade, const MT5Render_Lighting* lighting, Camera3D camera, MT5Render_Instance* instances) {
    CutscenePlayer_LampCopy copies[CUTSCENEPLAYER_LAMP_COPIES];
    uint32_t count = CutsceneLamp_Copies(&g_auth.player, character, copies);
    Matrix now = MatrixInvert(MatrixLookAt(camera.position, camera.target, camera.up));
    for (uint32_t i = 0; i < count; i++) {
        MT5Render_Model* model = &g_auth.player.models[g_auth.player.characterModels[character].lamp].model;
        Matrix place = copies[i].place;
        if (g_authOptions.cutsceneCamera) {
            Camera3D then = CameraAt(copies[i].time);
            place = MatrixMultiply(MatrixMultiply(place, MatrixLookAt(then.position, then.target, then.up)), now);
        }
        instances[i] = (MT5Render_Instance) { model, place, Vector3Transform(model->mesh.center, place), 0,
            1.0f - copies[i].opacity * (1.0f - fade), lighting };
    }
    return count;
}

// The trail of a part of the body of a character, added to the instances, with the lights of the character. Returns their number
static uint32_t AddBlur(uint32_t character, float fade, const MT5Render_Lighting* lighting, MT5Render_Instance* instances) {
    Matrix places[CUTSCENEPLAYER_BLUR_MODELS];
    uint32_t count = CutsceneBlur_Pose(&g_auth.player, character, places);
    for (uint32_t i = 0; i < count; i++) {
        MT5Render_Model* model = &g_auth.player.models[g_auth.player.characterModels[character].blur + i].model;
        instances[i] = (MT5Render_Instance) { model, places[i], Vector3Transform(model->mesh.center, places[i]), 0, fade, lighting };
    }
    return count;
}

static void DrawShadows(void* context) {
    CutsceneShadow_Draw(&g_auth.player, *(const Camera3D*)context, MapScene_Fog(MAPINFOView_Scene()));
}

// The lights of the map that cast the shadows of the persons. Returns false without them: without the map, or with the lights off
static bool ShadowLights(Camera3D camera, const SCNMap_State* mapState, CutscenePlayer_ShadowLights* lights) {
    CutsceneShadow_Clear(&g_auth.player);
    if (!ShowsMap() || !g_authOptions.lights)
        return false;
    lights->nearest = MapScene_ShadowLights(MAPINFOView_Scene(), mapState, lights->lights);
    lights->camera = camera;
    const Fog_Settings* fog = MapScene_Fog(MAPINFOView_Scene());
    lights->viewDistance = fog->on && fog->farDistance > 0.0f ? fog->farDistance : AUTHVIEW_SHADOW_DISTANCE;
    return true;
}

// With their model, or as cylinders with a line to the direction they face if it wasn't found; then the characters placed
// or attached by the program, from the first call that places or attaches them. With the mirror of the map (Mirror), those
// without the NOTMIRRORED flag drawn again reflected in it, as the game draws each character a second time with the
// transform of the mirror after its own (code at 0x0C11D9DA)
static void DrawCharacters(Camera3D camera, const SCNMap_State* mapState) {
    uint32_t count = 0;
    CutscenePlayer_ShadowLights shadowLights;
    bool shadows = ShadowLights(camera, mapState, &shadowLights);
    Matrix mirror;
    bool reflects = MapScene_MirrorTransform(mapState, &mirror);
    MT5Render_Instance* reflected = NULL;
    uint32_t reflectedCount = 0;
    ResetCharacterLights(2 * (g_auth.player.sequence.characterCount + g_auth.player.placedCount));
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        uint32_t first = count;
        int model = g_auth.player.characterModels[i].model;
        if (!AUTHDraw_IsCharacterShown(i) || model < 0)
            continue;
        CutscenePose_PoseCharacter(&g_auth.player, i);
        Matrix transform = CutscenePose_CharacterTransform(&g_auth.player, i);
        MT5Render_Model* instanced = &g_auth.player.models[model].model;
        Vector3 center = Vector3Transform(instanced->mesh.center, transform);
        float fade = ProgramFade(g_auth.player.sequence.characters[i].idValue);
        const CutscenePlayer_CharacterModel* characterModel = &g_auth.player.characterModels[i];
        uint32_t idValue = g_auth.player.sequence.characters[i].idValue;
        const Matrix* pose = CutscenePose_BodyWorld(&g_auth.player, i);
        const MT5Render_Lighting* lighting = CharacterLighting(idValue, characterModel->refBoard, characterModel->human, &instanced->mesh,
            pose, transform, camera);
        g_auth.player.instances[count++] = (MT5Render_Instance) { instanced, transform, center, 0, fade, lighting };
        MT5Render_Model* face = CutsceneFaces_Pose(&g_auth.player, i, CutscenePose_BodyWorld(&g_auth.player, i), transform);
        if (face != NULL)
            g_auth.player.instances[count++] = (MT5Render_Instance) { face, transform, center, 0, fade, lighting };
        MT5Render_Model* hands[CUTSCENEPLAYER_HAND_SIDES];
        uint32_t handCount = CutsceneHands_Pose(&g_auth.player, i, CutscenePose_BodyWorld(&g_auth.player, i), hands);
        for (uint32_t h = 0; h < handCount; h++)
            g_auth.player.instances[count++] = (MT5Render_Instance) { hands[h], transform, center, 0, fade, lighting };
        for (uint32_t k = first; k < count; k++)
            g_auth.player.instances[k].unshadowed = characterModel->unshadowed;
        if (shadows && characterModel->human)
            CutsceneShadow_Add(&g_auth.player, &shadowLights, &(CutscenePlayer_ShadowBody) { idValue, characterModel->shadow,
                characterModel->shadowKind, &instanced->mesh, pose != NULL ? pose : instanced->mesh.pose, transform,
                AUTH_CurveValue(&g_auth.player.sequence.characters[i].curves[AUTH_CHARACTER_Y], g_auth.player.time, transform.m13), 1.0f - fade });
        if (reflects && characterModel->mirrored)
            Reflect(g_auth.player.instances + first, count - first, mirror, CharacterLighting(idValue, characterModel->refBoard,
                characterModel->human, &instanced->mesh, pose, MatrixMultiply(transform, mirror), camera), &reflected, &reflectedCount);
        count += AddLamp(i, fade, lighting, camera, g_auth.player.instances + count);
        count += AddBlur(i, fade, lighting, g_auth.player.instances + count);
    }
    for (uint32_t i = 0; i < g_auth.player.placedCount && g_authOptions.charactersShown; i++) {
        const CutscenePlayer_Placed* placed = &g_auth.player.placed[i];
        bool shown = placed->displayed;
        Matrix transform;
        SCNCutscene_ShownAt(&g_auth.player.program, placed->idValue, CutscenePlayer_ProgramFrame(&g_auth.player), &shown);
        // One that the program only shows is drawn with the map, unless its script places it out of the map
        if (placed->shownOnly && MapScene_HasCharacter(MAPINFOView_Scene(), placed->id))
            continue;
        if (placed->model < 0 || !shown ||
            !CutscenePose_ProgramTransform(&g_auth.player, placed, &transform))
            continue;
        float fade = ProgramFade(placed->idValue);
        if (fade >= 1.0f)
            continue;
        // Along the path that the program gives it, at the height where it places it (e.g. the carps of scene/01/op00)
        if (!placed->human)
            MapScene_WalkTransform(placed->idValue, transform.m13, g_auth.player.time * AUTH_FRAME_RATE, &transform);
        CutscenePose_PosePlaced(&g_auth.player, placed);
        const CutscenePlayer_Model* model = &g_auth.player.models[placed->model];
        MT5Render_Model* instanced = &g_auth.player.models[placed->model].model;
        const Matrix* pose = model->posed || model->programPosed ? model->pose : NULL;
        g_auth.player.instances[count++] = (MT5Render_Instance) { instanced, transform, Vector3Transform(instanced->mesh.center, transform), 0,
            fade, CharacterLighting(placed->idValue, placed->refBoard, placed->human, &instanced->mesh, pose, transform, camera) };
        g_auth.player.instances[count - 1].unshadowed = placed->unshadowed;
        if (shadows && placed->human)
            CutsceneShadow_Add(&g_auth.player, &shadowLights, &(CutscenePlayer_ShadowBody) { placed->idValue, placed->shadow,
                placed->shadowKind, &instanced->mesh, pose != NULL ? pose : instanced->mesh.pose, transform, transform.m13, 1.0f - fade });
        if (reflects && placed->mirrored)
            Reflect(g_auth.player.instances + count - 1, 1, mirror, CharacterLighting(placed->idValue, placed->refBoard, placed->human,
                &instanced->mesh, pose, MatrixMultiply(transform, mirror), camera), &reflected, &reflectedCount);
    }
    // Fogged as the map: the game draws every model with the fog of its polygons (the fog table of the frame)
    MT5Render_SetFog(&g_auth.player.render, ShowsMap() ? MapScene_Fog(MAPINFOView_Scene()) : NULL);
    MT5Render_DrawInstancesWith(&g_auth.player.render, g_auth.player.instances, count, camera, DrawShadows, &camera);
    if (reflectedCount > 0)
        MT5Render_DrawReflected(&g_auth.player.render, reflected, reflectedCount, camera);
    free(reflected);

    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        const AUTH_Character* character = &g_auth.player.sequence.characters[i];
        if (!AUTHDraw_IsCharacterShown(i) || g_auth.player.characterModels[i].model >= 0)
            continue;
        Color color = AUTHTimeline_CharacterColor((int)i);
        Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time);
        DrawCylinder(position, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_HEIGHT, 12, Fade(color, 0.6f));
        DrawCylinderWires(position, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_RADIUS, SCENE3D_CHARACTER_HEIGHT, 12, color);
        Vector3 eyes = Vector3Add(position, (Vector3) { 0.0f, SCENE3D_CHARACTER_HEIGHT * 0.9f, 0.0f });
        Vector3 front = Vector3Add(eyes, Vector3Scale(CharacterForward(character), 0.6f));
        DrawLine3D(eyes, front, color);
        DrawSphere(front, 0.06f, color);
    }
}

// Name, sound and motion of the characters, over the 3D view
static void DrawCharacterLabels(Camera3D camera, Rectangle area, Font font, float fontSize) {
    for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
        const AUTH_Character* character = &g_auth.player.sequence.characters[i];
        if (!AUTHDraw_IsCharacterShown(i))
            continue;
        Vector3 head = Vector3Add(CurvePoint(&character->curves[AUTH_CHARACTER_X], g_auth.player.time), (Vector3) { 0.0f, CutscenePose_CharacterHeight(&g_auth.player, i) + 0.15f, 0.0f });
        Vector2 point;
        if (!Scene3D_ScreenPoint(camera, area, head, &point))
            continue;

        const char* lines[3] = { GameDB_CharacterDisplay(character->id), AUTHTimeline_CharacterSound(character->idValue), NULL };
        const AUTH_Command* motion = AUTHTimeline_CharacterMotion(character->idValue);
        if (motion != NULL) {
            const char* name = AUTHTimeline_MotionName(Arg(motion, 1));
            lines[2] = name != NULL ? name : TextFormat("motion 0x%X", Arg(motion, 1));
        }
        // Stacked upwards, from a line over the head
        Vector2 bottom = { point.x, point.y - fontSize * 0.2f };
        for (int l = 0; l < 3; l++) {
            if (lines[l] == NULL)
                continue;
            Scene3D_DrawLabel(bottom, lines[l], font, fontSize, l == 0 ? AUTHTimeline_CharacterColor((int)i) : l == 1 ? AUTHVIEW_VOICE_COLOR : LIGHTGRAY);
            bottom.y -= fontSize * 1.2f;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The scene

// Time of the first jump (a key with the same time as the next one) of the three curves after a time, INFINITY if none
static float NextJump(const AUTH_Curve* curves, float after) {
    float next = INFINITY;
    for (int c = 0; c < 3; c++) {
        for (uint32_t k = 0; k + 1 < curves[c].count; k++) {
            if (curves[c].times[k] == curves[c].times[k + 1] && curves[c].times[k] > after) {
                next = fminf(next, curves[c].times[k]);
                break;
            }
        }
    }
    return next;
}

// Path of a position over the whole cutscene, one point per frame, broken at the jumps
static void DrawPath(const AUTH_Curve* curves, Color color) {
    if (curves[0].count == 0)
        return;
    float step = 1.0f / AUTH_FRAME_RATE;
    Vector3 previous = CurvePoint(curves, 0.0f);
    float jump = NextJump(curves, 0.0f);
    for (float time = step; time <= Duration() + step * 0.5f; time += step) {
        Vector3 point = CurvePoint(curves, time);
        if (time >= jump)
            jump = NextJump(curves, time);
        else
            DrawLine3D(previous, point, color);
        previous = point;
    }
}

static void DrawCameraGizmo(float aspect) {
    Camera3D camera = AUTHDraw_Camera();
    Scene3D_DrawCameraGizmo(camera, fmaxf(g_auth.radius * 0.15f, 0.5f), aspect, true, AUTHVIEW_CAMERA_COLOR);
    DrawLine3D(camera.position, camera.target, Fade(AUTHVIEW_CAMERA_COLOR, 0.3f));
    DrawSphere(camera.target, 0.05f, AUTHVIEW_CAMERA_COLOR);
}

static void DrawGround(void) {
    int half = (int)ceilf(g_auth.radius) + 2;
    float x0 = floorf(g_auth.center.x), z0 = floorf(g_auth.center.z);
    Color color = { 70, 70, 75, 255 };
    for (int i = -half; i <= half; i++) {
        DrawLine3D((Vector3) { x0 + i, 0.0f, z0 - half }, (Vector3) { x0 + i, 0.0f, z0 + half }, color);
        DrawLine3D((Vector3) { x0 - half, 0.0f, z0 + i }, (Vector3) { x0 + half, 0.0f, z0 + i }, color);
    }
}

// Over the scene: the poem, the color of the screen, its border, the labels of the characters and the subtitles. view: the
// scene inside area, with the letterbox of the camera of the cutscene
static void DrawOverlay(Rectangle area, Camera3D camera, Rectangle view, Font font, float fontSize) {
    // The poem that the program of the ending moves over the screen, and the color it puts over it (Fade), seen with
    // the camera of the cutscene
    if (g_authOptions.cutsceneCamera)
        CutscenePoem_Draw(&g_auth.player, ProgramFrame(), view);
    uint8_t color[4];
    if (g_authOptions.cutsceneCamera && SCNCutscene_ScreenAt(&g_auth.player.program, ProgramFrame(), color))
        DrawRectangleRec(view, (Color) { color[1], color[2], color[3], color[0] });
    // The game draws the border of the memories over that color (0x0C17FBC4: 1 in front of 0)
    if (g_authOptions.cutsceneCamera)
        CutsceneBorder_Draw(&g_auth.player, ProgramFrame(), view);
    if (g_authOptions.labels) {
        // Clipped to the rendered view, inside the letterbox of the cutscene camera
        BeginScissorMode((int)view.x, (int)view.y, (int)view.width, (int)view.height);
        DrawCharacterLabels(camera, view, font, fontSize);
        EndScissorMode();
    }
    if (g_authOptions.subtitles) {
        // Over the panel at the bottom of the window, if it reaches them
        float covered = view.y + view.height - (area.y + area.height - Views_BottomInset());
        Rectangle shown = view;
        shown.y -= fmaxf(covered, 0.0f);
        float left = area.x + Views_LeftInset(), right = area.x + area.width - Views_RightInset();
        CutsceneSubtitles_Draw(&g_auth.player, g_auth.player.time + g_auth.after, shown, left, right);
    }
}

void AUTHDraw_Scene(Rectangle area, Font font, float fontSize) {
    DrawRectangleRec(area, (Color) { 45, 45, 48, 255 });
    CutsceneModels_Update(&g_auth.player);
    Camera3D camera;
    Rectangle view = area;
    bool map = ShowsMap();
    // The sky of the map behind it, as the game draws it in the cutscenes (e.g. the night sky of the vision of the
    // cutscene of seqdata0.bin of scene/02/toki, where the program fades the room out)
    // The sky, the colors of the background and the fog as the program of the map leaves them at the current frame
    SCNMap_State mapState;
    bool hasState = map && AUTHView_MapState(&mapState);
    MAPINFO_Fog fog = { 0 };
    g_mapChanges.fog = NULL;
    if (hasState && mapState.fogEnabled == SCNMAP_SET && (!mapState.fogOn || mapState.fog == SCNMAP_SET)) {
        fog = (MAPINFO_Fog) { mapState.fogOn != 0, mapState.fogValues[0], mapState.fogValues[1], mapState.fogValues[2],
            mapState.fogColor };
        g_mapChanges.fog = &fog;
    }
    if (g_authOptions.cutsceneCamera) {
        camera = AUTHDraw_Camera();
        view = Scene3D_Letterbox(area, ScreenAspect(area));
        if (hasState)
            MapScene_DrawSkyState(MAPINFOView_Scene(), camera, view, &mapState, CutscenePlayer_ProgramFrame(&g_auth.player));
        else if (map)
            MapScene_DrawSky(MAPINFOView_Scene(), camera, view);
        FreeCamera_BeginCamera3D(camera, view, AUTHVIEW_NEAR, AUTHVIEW_FAR);
    }
    else if (map) {
        // The planes of the free camera are those of the cutscene, which can be much smaller than the map
        camera = FreeCamera_Camera3D(&g_auth.camera);
        if (hasState)
            MapScene_DrawSkyState(MAPINFOView_Scene(), camera, view, &mapState, CutscenePlayer_ProgramFrame(&g_auth.player));
        else
            MapScene_DrawSky(MAPINFOView_Scene(), camera, view);
        FreeCamera_BeginCamera3D(camera, view, AUTHVIEW_NEAR, AUTHVIEW_FAR);
    }
    else
        camera = FreeCamera_Begin3D(&g_auth.camera, view);

    g_mapChanges.lighting = CutsceneLighting(camera);
    g_mapChanges.state = hasState ? &mapState : NULL;
    g_mapChanges.frame = CutscenePlayer_ProgramTime(&g_auth.player);
    if (map) {
        // The water as the program leaves it (e.g. the sea of the harbor of scene/03/mend, created on the way to the fight
        // with Chai, after the first frame of the map), under the ship that leaves in the ending
        if (hasState)
            CutscenePlayer_PlaceWaters(&g_auth.player, &mapState);
        g_mapChanges.waters = hasState ? mapState.waters : NULL;
        g_mapChanges.waterAfter = true;
        MapScene_DrawMap(MAPINFOView_Scene(), camera, &g_mapChanges);
        // The rain and the snow move with the time of the cutscene (not while it is paused), 60 frames of the game per second
        static float lastTime = -1.0f;
        float frames = lastTime < 0.0f ? 0.0f : (g_auth.player.time + g_auth.after - lastTime) * AUTH_FRAME_RATE;
        lastTime = g_auth.player.time + g_auth.after;
        MapScene_DrawWeather(MAPINFOView_Scene(), camera, view, hasState ? &mapState : NULL, CutscenePlayer_ProgramFrame(&g_auth.player), frames < 0.0f || frames > 10.0f ? 0.0f : frames);
    }
    else
        DrawGround();
    if (!g_authOptions.cutsceneCamera) {
        DrawPath(&g_auth.player.sequence.camera[AUTH_CAMERA_X], Fade(AUTHVIEW_CAMERA_COLOR, 0.5f));
        for (uint32_t i = 0; i < g_auth.player.sequence.characterCount; i++) {
            if (AUTHDraw_IsCharacterShown(i))
                DrawPath(&g_auth.player.sequence.characters[i].curves[AUTH_CHARACTER_X], Fade(AUTHTimeline_CharacterColor((int)i), 0.5f));
        }
        DrawCameraGizmo(ScreenAspect(area));
    }
    g_mapChanges.lighting = LampLighting(g_mapChanges.lighting);
    DrawCharacters(camera, hasState ? &mapState : NULL);
    // The water of the map over the characters under it, before the particles over it
    if (map) {
        MapScene_DrawWater(MAPINFOView_Scene(), &g_mapChanges);
        g_mapChanges.waters = NULL;
    }
    // The particles of the program (e.g. the splash of Chai falling into the sea of scene/03/mend), over the characters
    const SCNMap_State* particleState = NULL;
    const Particles* particles = map ? CutscenePlayer_Particles(&g_auth.player, &particleState) : NULL;
    if (particles != NULL)
        ParticlesRender_Draw(particles, particleState, camera);
    FreeCamera_End3D();
    DrawOverlay(area, camera, view, font, fontSize);
}
