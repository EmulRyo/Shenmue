#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "cutscene/cutscenePlayer.h"
#include "formats/texture/spr.h"
#include "render/scene3D.h"
#include "scenario/scnGame.h"

#define CAMERA_FOV  55.4f   // Horizontal, of the cameras without a valid field of view (the usual one)

bool CutscenePlayer_LoadMapCutscene(const char* filepath, uint32_t cutscene, AUTH_Sequence* sequence) {
    char name[CUTSCENEPLAYER_PATH_SIZE + 16];
    snprintf(name, sizeof(name), "%s #%u", filepath, cutscene);
    MAPINFO_File file;
    if (!MAPINFO_Load(filepath, &file))
        return false;
    bool loaded = cutscene < file.cutsceneCount && AUTH_LoadFromMemory(file.data + file.cutscenes[cutscene].offset,
        file.cutscenes[cutscene].size, name, sequence);
    MAPINFO_Free(&file);
    return loaded;
}

bool CutscenePlayer_LoadMapSequence(const char* filepath, const SD_Reference* reference, AUTH_Sequence* sequence,
    char package[SD_NAME_SIZE]) {
    char sequenceName[CUTSCENEPLAYER_PATH_SIZE + 16];
    snprintf(sequenceName, sizeof(sequenceName), "%s #%d", filepath, reference->number);
    size_t size = 0;
    uint8_t* data = MapProgram_LoadSequence(filepath, reference, &size);
    bool ok = data != NULL && AUTH_LoadFromMemory(data, size, sequenceName, sequence);
    free(data);
    // The package, of the map (e.g. "BUSS") or the last folder of a scene folder (e.g. "SCENE/01/DNOZ")
    const char* name = reference->folder;
    for (const char* c = reference->folder; *c != '\0'; c++) {
        if ((*c == '/' || *c == '\\') && c[1] != '\0')
            name = c + 1;
    }
    snprintf(package, SD_NAME_SIZE, "%s", name);
    size_t length = strlen(package);
    if (length > 0 && (package[length - 1] == '/' || package[length - 1] == '\\'))
        package[length - 1] = '\0';
    return ok;
}

bool CutscenePlayer_Prepare(CutscenePlayer* player, const AUTH_Sequence* sequence, const char* filepath, int cutscene,
    const SD_Reference* file, const char* motionBank, MapScene* map, const SCNDisplay* display) {
    memset(player, 0, sizeof(*player));
    snprintf(player->path, sizeof(player->path), "%s", filepath);
    player->sequence = *sequence;
    player->cutscene = cutscene;
    Path_ToSlashes(player->path);
    snprintf(player->motionBank, sizeof(player->motionBank), "%s", motionBank != NULL ? motionBank : "");
    Path_ToSlashes(player->motionBank);
    // The map of an AUTH file is the parent folder of its folder (of its PKS)
    char mapFolder[CUTSCENEPLAYER_PATH_SIZE];
    Path_Directory(player->path, mapFolder, sizeof(mapFolder));
    if (cutscene < 0) {
        Path_ToParent(mapFolder);
        snprintf(player->mapinfoPath, sizeof(player->mapinfoPath), "%s/mapinfo.bin", mapFolder);
    } else
        snprintf(player->mapinfoPath, sizeof(player->mapinfoPath), "%s", player->path);
    player->hasMapinfo = FS_FileExists(player->mapinfoPath);
    Path_FindSceneFolder(player->path, player->sceneFolder, sizeof(player->sceneFolder));
    if (!CutsceneProgram_Run(player, cutscene, file, map, display, &player->ran)) {
        CutscenePlayer_Close(player);
        return false;
    }
    return true;
}

bool CutscenePlayer_Load(CutscenePlayer* player, const char* package) {
    double start = GetTime();
    const AUTH_Sequence* sequence = &player->sequence;
    char mapFolder[CUTSCENEPLAYER_PATH_SIZE];
    Path_Directory(player->path, mapFolder, sizeof(mapFolder));
    if (player->cutscene >= 0 && !MapFiles_Load(mapFolder, ".mt5;.chrm;.chrt;.motn;.bin", &player->mapFiles)) {
        CutscenePlayer_Close(player);
        return false;
    }
    CutsceneMotions_LoadBanks(player, player->path, package);
    Log_Info("%s%s: cutscene, %u frames, %u characters, %u commands, %u sounds, %u MOTN files\n", GetFileName(player->path),
        player->cutscene >= 0 ? Text_Format(" #%d", player->cutscene) : "", sequence->duration, sequence->characterCount,
        sequence->commandCount, sequence->soundCount, player->bankCount);
    UploadQueue_Begin(&player->uploads);
    bool ok = CutsceneMotions_Load(player) && CutsceneModels_LoadCharacters(player) &&
        (!player->ran || CutsceneModels_LoadPlaced(player));
    UploadQueue_End();
    if (!ok || player->uploads.failed) {
        CutscenePlayer_Close(player);
        return false;
    }
    player->loaded = true;
    Log_Info("[Timing]: cutscene: motions and models %.0f ms, %u uploads\n", (GetTime() - start) * 1000.0, player->uploads.count);
    return true;
}

bool CutscenePlayer_Upload(CutscenePlayer* player, double seconds) {
    return UploadQueue_Run(&player->uploads, seconds);
}

bool CutscenePlayer_Finish(CutscenePlayer* player, const char* package) {
    if (!player->loaded && !CutscenePlayer_Load(player, package))
        return false;
    UploadQueue_Run(&player->uploads, -1.0);
    UploadQueue_Free(&player->uploads);
    MT5Render_Init(&player->render);
    player->open = true;
    return true;
}

bool CutscenePlayer_Open(CutscenePlayer* player, const AUTH_Sequence* sequence, const char* filepath, int cutscene,
    const char* package, const SD_Reference* file, const char* motionBank, MapScene* map, bool* ran) {
    bool ok = CutscenePlayer_Prepare(player, sequence, filepath, cutscene, file, motionBank, map, NULL) &&
        CutscenePlayer_Finish(player, package);
    *ran = ok && player->ran;
    return ok;
}

void CutscenePlayer_LoadSprite(const CutscenePlayer* player, const char* name, Texture* textures, uint32_t count) {
    // Next to the scene folder (.../scene/03)
    char root[CUTSCENEPLAYER_PATH_SIZE], path[CUTSCENEPLAYER_PATH_SIZE + 64];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(path, sizeof(path), "%s/sprite/%s", root, name);
    SPR_File file;
    if (!FS_FileExists(path) || !SPR_Open(path, &file)) {
        Log_Warning("[CutscenePlayer_LoadSprite]: Textures not found: %s\n", path);
        return;
    }
    for (uint32_t i = 0; i < count && i < file.count; i++) {
        uint32_t* pixels = NULL;
        uint16_t width = 0, height = 0;
        if (!SPR_Decode(&file, i, &width, &height, &pixels))
            continue;
        textures[i] = LoadTextureFromImage((Image) { pixels, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 });
        free(pixels);
        if (textures[i].id != 0) {
            SetTextureFilter(textures[i], TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(textures[i], TEXTURE_WRAP_CLAMP);
        }
    }
    SPR_Close(&file);
}

// The dolly zoom of the program (CameraZoom): the distance to the target and the field of view at its call give those of every
// frame. The program runs before the cutscene advances, so they are those of the frame drawn before, even if the camera cuts
// to another shot at the next one, as in scene/02/arar. The ratio of the tangents is the same for the vertical field of view
static void ZoomCamera(const CutscenePlayer* player, const SCNCutscene_Zoom* zoom, float time, Camera3D* camera) {
    Camera3D first = Scene3D_CurveCamera(player->sequence.camera, (zoom->frame + 0.001f) / AUTH_FRAME_RATE, CAMERA_FOV);
    float start = tanf(first.fovy * 0.5f * DEG2RAD);
    float end = zoom->tangent / SCENE3D_GAME_ASPECT;
    float tangent = Lerp(start, end, Clamp((time * AUTH_FRAME_RATE - zoom->frame) / zoom->frames, 0.0f, 1.0f));
    tangent = fmaxf(tangent, start * 0.01f);
    Vector3 back = Vector3Normalize(Vector3Subtract(camera->position, camera->target));
    float distance = Vector3Distance(first.position, first.target) * start / tangent;
    camera->position = Vector3Add(camera->target, Vector3Scale(back, distance));
    camera->fovy = 2.0f * atanf(tangent) * RAD2DEG;
}

// The camera of the cutscene at a time, with its roll, and shaken by the program of the map (CameraShake, e.g.
// by the lightning of the cutscene 24 of scene/01/op00): the game moves the view in the space of the camera
Camera3D CutscenePlayer_CameraAt(const CutscenePlayer* player, float time) {
    // At the frame that the program and the commands take, as the characters (CutscenePose_CharacterTransform): the time can
    // be just before the frame of a cut, which then would come after what the program changes at it (e.g. the letter MALS
    // shown at the frame 701 of seqdata3.bin of DJHN_03 in scene/01/d000)
    Camera3D camera = Scene3D_CurveCamera(player->sequence.camera, time + 0.001f / AUTH_FRAME_RATE, CAMERA_FOV);
    uint32_t frame = SCNCutscene_ProgramFrame((uint32_t)(time * AUTH_FRAME_RATE + 0.001f));
    const SCNCutscene_Zoom* zoom = SCNCutscene_ZoomAt(&player->program, frame);
    if (zoom != NULL)
        ZoomCamera(player, zoom, time, &camera);
    float shake[2];
    if (SCNCutscene_ShakeAt(&player->program, frame, shake)) {
        Vector3 forward, right, up;
        Scene3D_CameraAxes(camera, &forward, &right, &up);
        Vector3 move = Vector3Add(Vector3Scale(right, -shake[0]), Vector3Scale(up, -shake[1]));
        camera.position = Vector3Add(camera.position, move);
        camera.target = Vector3Add(camera.target, move);
    }
    return camera;
}

void CutscenePlayer_Close(CutscenePlayer* player) {
    UploadQueue_Free(&player->uploads);
    for (uint32_t i = 0; i < player->modelCount; i++) {
        if (player->models[i].loaded)
            MT5Render_FreeModel(&player->models[i].model);
        free(player->models[i].pose);
    }
    for (uint32_t i = 0; i < player->motionCount; i++) {
        if (player->motions[i].valid)
            MOTN_FreeMotion(&player->motions[i].motion);
        if (player->motions[i].hasMirrored)
            MOTN_FreeMotion(&player->motions[i].mirrored);
    }
    free(player->motions);
    for (uint32_t i = 0; player->characterModels != NULL && i < player->sequence.characterCount; i++)
        free((char*)player->characterModels[i].source);
    for (uint32_t i = 0; player->humanFiles != NULL && i < player->sequence.characterCount; i++)
        IPAC_FreeFiles(&player->humanFiles[i]);
    CutsceneModels_FreeLooks(player);
    for (uint32_t i = 0; player->faces != NULL && i < player->sequence.characterCount; i++)
        CutsceneFaces_Free(player, i);
    free(player->faces);
    for (uint32_t i = 0; player->hands != NULL && i < player->sequence.characterCount; i++)
        CutsceneHands_Free(player, i);
    free(player->hands);
    for (uint32_t i = 0; player->cloth != NULL && i < player->sequence.characterCount; i++)
        CutsceneCloth_Free(player, i);
    free(player->cloth);
    CutsceneLookAt_Free(player);
    CutsceneArms_Free(player);
    CutsceneHands_FreeMotions(player);
    for (int i = 0; i < 2; i++) {
        if (player->talks[i] != NULL)
            TALK_Free(player->talks[i]);
        free(player->talks[i]);
    }
    free(player->humanFiles);
    for (uint32_t i = 0; i < player->placedCount; i++) {
        free((char*)player->placed[i].source);
        IPAC_FreeFiles(&player->placed[i].files);
    }
    free(player->placed);
    free(player->detached);
    free(player->detachedKnown);
    if (player->open)
        MT5Render_Free(&player->render);
    CutsceneSubtitles_Free(&player->subtitles);
    CutscenePoem_Free(&player->poem);
    CutsceneBorder_Free(&player->border);
    CutsceneShadow_Free(player);
    free(player->models);
    free(player->characterModels);
    free(player->instances);
    AUTH_Free(&player->sequence);
    for (uint32_t i = 0; i < player->bankCount; i++)
        MOTN_Free(&player->banks[i]);
    free(player->banks);
    SCNCutscene_Free(&player->program);
    Particles_Free(&player->particles);
    if (player->hasMapSetup)
        SCNMap_FreeSetup(&player->mapSetup);
    MapFiles_Free(&player->mapFiles);
    memset(player, 0, sizeof(*player));
}

// The program creates emitters of particles or starts the spray of a surface of water, before the cutscene or during it
static bool HasEmitters(const SCNCutscene* program) {
    for (int e = 0; e < SCNMAP_EMITTERS; e++) {
        if (program->mapStart.emitters[e].present)
            return true;
    }
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        if (program->mapStart.waters[w].present && program->mapStart.waters[w].sprayHandle != 0)
            return true;
    }
    for (uint32_t i = 0; i < program->mapCallCount; i++) {
        const SCNMap_Call* call = &program->mapCalls[i];
        if (call->id == SCNGAME_PARTICLE_SPRAY || call->id == SCNGAME_SMOKE || (call->id == SCNGAME_WATER &&
            (call->known & 1) && (call->values[0] == SCNMAP_WATER_SPRAY || call->values[0] == SCNMAP_WATER_SPRAY_SHIBU)))
            return true;
    }
    return false;
}

const Particles* CutscenePlayer_Particles(CutscenePlayer* player, const SCNMap_State** state) {
    const SCNCutscene* program = &player->program;
    if (!player->hasMapSetup || !program->mapFollowed || !HasEmitters(program))
        return NULL;
    int32_t frame = (int32_t)CutscenePlayer_Frame(player);
    if (!player->particlesReady || player->particles.frame > frame) {
        if (player->particlesReady)
            Particles_Reset(&player->particles);
        else
            Particles_Init(&player->particles);
        // The files of the surfaces of water (their waves under the spray)
        if (!MapProgram_ContentFolder(player->mapinfoPath, player->particles.content, sizeof(player->particles.content)))
            player->particles.content[0] = '\0';
        player->particlesReady = true;
        player->particleState = program->mapStart;
        player->particleCall = 0;
    }
    // Each frame: the calls of the program at it, then the particles move (the game runs the programs before drawing)
    while (player->particles.frame < frame) {
        int32_t next = player->particles.frame + 1;
        int32_t called = next > 0 ? (int32_t)SCNCutscene_ProgramFrame((uint32_t)next) : next;
        while (player->particleCall < program->mapCallCount && program->mapCalls[player->particleCall].frame <= called)
            SCNMap_Apply(&player->mapSetup, &player->particleState, &program->mapCalls[player->particleCall++]);
        // The emitters placed by the program at a character of the cutscene: at its place at that frame plus the offset
        float offsets[SCNMAP_EMITTERS][3];
        for (int e = 0; e < SCNMAP_EMITTERS; e++) {
            SCNMap_Emitter* emitter = &player->particleState.emitters[e];
            memcpy(offsets[e], emitter->position, sizeof(offsets[e]));
            int index = -1;
            for (uint32_t i = 0; i < player->sequence.characterCount && index < 0 && emitter->present &&
                emitter->follows != 0; i++) {
                if (player->sequence.characters[i].idValue == emitter->follows)
                    index = (int)i;
            }
            if (index < 0)
                continue;
            Vector3 place = CutscenePose_CurvePosition(player, (uint32_t)index, (uint32_t)next);
            emitter->position[0] += place.x;
            emitter->position[1] += place.y;
            emitter->position[2] += place.z;
        }
        Particles_Step(&player->particles, &player->particleState);
        for (int e = 0; e < SCNMAP_EMITTERS; e++)
            memcpy(player->particleState.emitters[e].position, offsets[e], sizeof(offsets[e]));
    }
    // The surfaces where the program puts them, at the frame drawn: the spray is drawn in their frame
    CutscenePlayer_PlaceWaters(player, &player->particleState);
    *state = &player->particleState;
    return &player->particles;
}

void CutscenePlayer_PlaceWaters(CutscenePlayer* player, SCNMap_State* state) {
    for (int w = 0; w < SCNMAP_WATERS; w++) {
        SCNMap_Water* water = &state->waters[w];
        for (int f = 0; f < 2 && water->present; f++) {
            int index = -1;
            for (uint32_t i = 0; i < player->sequence.characterCount && index < 0 && water->follows[f] != 0; i++) {
                if (player->sequence.characters[i].idValue == water->follows[f])
                    index = (int)i;
            }
            if (index < 0)
                continue;
            Matrix transform = CutscenePose_CharacterTransform(player, (uint32_t)index);
            if (f == 0) {
                water->position[0] = transform.m12;
                water->position[2] = transform.m14;
            } else {
                // The axis X of the character turned as the game turns the tiles: (cos, 0, -sin)
                float turn = atan2f(-transform.m2, transform.m0);
                water->angle = (uint16_t)(int32_t)lroundf(turn * 65536.0f / (2.0f * PI));
            }
        }
    }
}
