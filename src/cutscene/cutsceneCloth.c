// The hair and the clothes of the characters of a cutscene (render/clothSim.h): simulated frame by frame from the start of
// the cutscene, from the pose of the body at each frame, as the game does once per frame drawn. The ground is the floor
// of the character (its height in the AUTH file), where the game asks the collisions of the map
#include "cutscene/cutscenePlayer.h"

void CutsceneCloth_Load(CutscenePlayer* player, uint32_t character, const char* body, const IPAC_File* packed, int32_t cloth) {
    if (player->cloth == NULL || player->characterModels[character].model < 0)
        return;
    CutscenePlayer_Cloth* result = &player->cloth[character];
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    MT5_Model source;
    if (!model->body || !(packed != NULL ? MT5_LoadFromMemory(packed->data, packed->size, packed->filename, &source) :
        MT5_Load(body, &source)))
        return;
    char name[4];
    snprintf(name, sizeof(name), "%.3s", Text_ToUpper(GetFileName(body)));
    result->sim = ClothSim_Create(&source, &model->model.mesh, name, cloth, player->sequence.characters[character].idValue);
    result->frame = -1;
    MT5_Free(&source);
}

static void FreeCheckpoints(CutscenePlayer_Cloth* cloth) {
    for (uint32_t i = 0; i < cloth->checkpointCount; i++)
        free(cloth->checkpoints[i]);
    free(cloth->checkpoints);
    cloth->checkpoints = NULL;
    cloth->checkpointCount = 0;
}

void CutsceneCloth_Free(CutscenePlayer* player, uint32_t character) {
    CutscenePlayer_Cloth* cloth = &player->cloth[character];
    ClothSim_Free(cloth->sim);
    FreeCheckpoints(cloth);
    free(cloth->start);
    memset(cloth, 0, sizeof(*cloth));
}

// Keeps the state after a frame that is a multiple of the interval
static void KeepCheckpoint(CutscenePlayer_Cloth* cloth, int32_t frame) {
    if (frame % CUTSCENEPLAYER_CLOTH_INTERVAL != 0)
        return;
    uint32_t index = (uint32_t)frame / CUTSCENEPLAYER_CLOTH_INTERVAL;
    if (index >= cloth->checkpointCount) {
        uint8_t** checkpoints = realloc(cloth->checkpoints, (index + 1) * sizeof(uint8_t*));
        if (checkpoints == NULL)
            return;
        for (uint32_t i = cloth->checkpointCount; i <= index; i++)
            checkpoints[i] = NULL;
        cloth->checkpoints = checkpoints;
        cloth->checkpointCount = index + 1;
    }
    if (cloth->checkpoints[index] == NULL && (cloth->checkpoints[index] = malloc(ClothSim_StateSize(cloth->sim))) != NULL)
        ClothSim_SaveState(cloth->sim, cloth->checkpoints[index]);
}

// Back to the last state kept at or before the frame (or to the start)
static void GoBack(CutscenePlayer_Cloth* cloth, int32_t frame) {
    for (int32_t i = frame / CUTSCENEPLAYER_CLOTH_INTERVAL; i >= 0; i--) {
        if ((uint32_t)i < cloth->checkpointCount && cloth->checkpoints[i] != NULL) {
            ClothSim_LoadState(cloth->sim, cloth->checkpoints[i]);
            cloth->frame = i * CUTSCENEPLAYER_CLOTH_INTERVAL;
            return;
        }
    }
    if (cloth->start != NULL)
        ClothSim_LoadState(cloth->sim, cloth->start);
    else
        ClothSim_Restart(cloth->sim);
    cloth->frame = -1;
}

// What the program says of the hair and the sleeves at a frame of the program (OsageSpeed, OsageValue)
static void SetHair(CutscenePlayer* player, ClothSim* sim, uint32_t character, uint32_t called) {
    const SCNCutscene* program = &player->program;
    ClothSim_Hair hair = { .wind = SCNCutscene_HairValueAt(program, SCNCUTSCENE_HAIR_WIND, called),
        .hairWind = SCNCutscene_HairValueAt(program, SCNCUTSCENE_HAIR_WIND_NZM, called) };
    for (uint32_t side = 0; side < 2; side++) {
        hair.sleeveScales[side] = SCNCutscene_HairValueAt(program, SCNCUTSCENE_HAIR_SLEEVES + side, called);
        for (uint32_t axis = 0; axis < 3; axis++)
            hair.sleeveAngles[side][axis] = SCNCutscene_HairValueAt(program, SCNCUTSCENE_HAIR_ANGLES * (axis + 1) + side, called);
    }
    ClothSim_SetHair(sim, SCNCutscene_HairSpeedAt(program, character, called), &hair);
}

// Simulates the frames up to the current one, with the pose of the body at each one
static void Advance(CutscenePlayer* player, uint32_t character) {
    CutscenePlayer_Cloth* cloth = &player->cloth[character];
    int32_t frame = (int32_t)CutscenePlayer_Frame(player);
    if (cloth->frame == frame || player->clothBusy)
        return;
    if (cloth->frame > frame)
        GoBack(cloth, frame);
    const AUTH_Character* auth = &player->sequence.characters[character];
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    float time = player->time;
    player->clothBusy = true;
    for (int32_t f = cloth->frame + 1; f <= frame; f++) {
        player->time = (float)f / AUTH_FRAME_RATE;
        CutscenePose_ComputeBody(player, character);
        Matrix placement = CutscenePose_CharacterTransform(player, character);
        float ground = AUTH_CurveValue(&auth->curves[AUTH_CHARACTER_Y], player->time, placement.m13);
        uint32_t called = SCNCutscene_ProgramFrame((uint32_t)f);
        uint8_t set, cleared;
        SCNCutscene_ClothFlagsAt(&player->program, auth->idValue, called, &set, &cleared);
        ClothSim_SetType(cloth->sim, &model->model.mesh, SCNCutscene_ClothTypeAt(&player->program, auth->idValue, called));
        ClothSim_SetFlags(cloth->sim, set, cleared);
        SetHair(player, cloth->sim, auth->idValue, called);
        // The frame 0 of the program is drawn in the first one and only once
        if (f != SCNCUTSCENE_PROGRAM_DELAY && SCNCutscene_ClothResetAt(&player->program, auth->idValue, called))
            ClothSim_Reset(cloth->sim);
        ClothSim_Step(cloth->sim, &model->model.mesh, CutscenePose_BodyWorld(player, character), placement, ground);
        cloth->frame = f;
        KeepCheckpoint(cloth, f);
    }
    player->clothBusy = false;
    player->time = time;
    CutscenePose_ComputeBody(player, character);
}

uint32_t CutsceneCloth_Pose(CutscenePlayer* player, uint32_t character, const MT5Mesh_Replaced** replaced) {
    CutscenePlayer_Cloth* cloth = player->cloth != NULL ? &player->cloth[character] : NULL;
    if (cloth == NULL || cloth->sim == NULL)
        return 0;
    Advance(player, character);
    if (cloth->frame < 0)
        return 0;
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    const MT5Mesh* mesh = &model->model.mesh;
    if (model->pose == NULL)
        return 0;
    if (!model->posed && !model->programPosed)
        memcpy(model->pose, mesh->pose, mesh->nodeCount * sizeof(Matrix));
    ClothSim_Apply(cloth->sim, mesh, model->pose);
    model->clothPosed = true;
    return ClothSim_Replaced(cloth->sim, replaced);
}

CutscenePlayer_CarriedCloth* CutsceneCloth_Save(CutscenePlayer* player, uint32_t* count) {
    *count = 0;
    if (player->cloth == NULL)
        return NULL;
    CutscenePlayer_CarriedCloth* carried = calloc(player->sequence.characterCount + 1, sizeof(CutscenePlayer_CarriedCloth));
    for (uint32_t i = 0; carried != NULL && i < player->sequence.characterCount; i++) {
        const CutscenePlayer_Cloth* cloth = &player->cloth[i];
        if (cloth->sim == NULL || cloth->frame < 0)
            continue;
        CutscenePlayer_CarriedCloth* c = &carried[*count];
        c->size = ClothSim_StateSize(cloth->sim);
        if ((c->state = malloc(c->size)) == NULL)
            continue;
        ClothSim_SaveState(cloth->sim, c->state);
        c->idValue = player->sequence.characters[i].idValue;
        snprintf(c->model, sizeof(c->model), "%s", GetFileName(player->models[player->characterModels[i].model].path));
        (*count)++;
    }
    return carried;
}

void CutsceneCloth_Carry(CutscenePlayer* player, const CutscenePlayer_CarriedCloth* carried, uint32_t count) {
    for (uint32_t i = 0; player->cloth != NULL && i < player->sequence.characterCount; i++) {
        CutscenePlayer_Cloth* cloth = &player->cloth[i];
        if (cloth->sim == NULL)
            continue;
        const char* file = GetFileName(player->models[player->characterModels[i].model].path);
        for (uint32_t c = 0; c < count; c++) {
            if (carried[c].idValue != player->sequence.characters[i].idValue || TextIsEqual(carried[c].model, file) == false ||
                carried[c].size != ClothSim_StateSize(cloth->sim))
                continue;
            free(cloth->start);
            if ((cloth->start = malloc(carried[c].size)) != NULL)
                memcpy(cloth->start, carried[c].state, carried[c].size);
            FreeCheckpoints(cloth);
            GoBack(cloth, -1);
            break;
        }
    }
}

void CutsceneCloth_FreeCarried(CutscenePlayer_CarriedCloth* carried, uint32_t count) {
    for (uint32_t i = 0; carried != NULL && i < count; i++)
        free(carried[i].state);
    free(carried);
}
