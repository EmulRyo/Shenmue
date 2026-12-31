// The twist of the arms. The motions turn the arm around its length from the shoulder: the game leaves a share of that turn
// out of the upper half of the arm (ArmTwist, 0x14F), so that the sleeve doesn't wring at the shoulder. The motion module
// (0x0C10E74E of 1ST_READ.BIN) goes to it little by little: at each frame the share of a character goes 0.05 to that of the
// program if it is nearer than 10 m from the camera, else to 0, and the angle 2 % of the way to that share of the twist
#include "core/growArray.h"
#include "cutscene/cutscenePlayer.h"

#define DISTANCE    10.0f   // From the camera to the hips
#define SHARE_STEP  0.05f
#define ANGLE_STEP  0.02f
#define INTERVAL    5       // Frames between the poses looked at: the angle needs about 50 to go most of the way

typedef struct {
    float   share;
    float   angles[2];
} ArmState;

struct CutscenePlayer_Arms {
    uint32_t    count;      // States known, at the frames 0, INTERVAL...
    ArmState*   states;
};

// The state INTERVAL frames after a frame, from the pose at that frame
static ArmState Next(CutscenePlayer* player, uint32_t character, uint32_t frame, ArmState state) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    player->time = (float)frame / AUTH_FRAME_RATE;
    CutscenePose_ComputeBody(player, character);
    if (!model->posed)
        return (ArmState) { 0 };
    const AUTH_Curve* camera = &player->sequence.camera[AUTH_CAMERA_X];
    Vector3 eye = { AUTH_CurveValue(&camera[0], player->time, 0.0f), AUTH_CurveValue(&camera[1], player->time, 0.0f),
        AUTH_CurveValue(&camera[2], player->time, 0.0f) };
    Matrix torso = MatrixMultiply(model->pose[model->bodyNodes.torso], CutscenePose_CharacterTransform(player, character));
    bool near = Vector3Distance(eye, (Vector3) { torso.m12, torso.m13, torso.m14 }) < DISTANCE;
    float twists[2];
    for (int side = 0; side < 2; side++)
        twists[side] = MT5Pose_ArmTwist(&model->model.mesh, &model->bodyNodes, side, model->pose);
    for (uint32_t f = frame; f < frame + INTERVAL; f++) {
        float most = SCNCutscene_ArmTwistAt(&player->program, SCNCutscene_ProgramFrame(f));
        state.share = near ? fminf(state.share + SHARE_STEP, most) : fmaxf(state.share - SHARE_STEP, 0.0f);
        for (int side = 0; side < 2; side++)
            state.angles[side] = state.share > 0.0f ? state.angles[side] + (twists[side] * state.share - state.angles[side]) * ANGLE_STEP : 0.0f;
    }
    return state;
}

bool CutsceneArms_Twist(CutscenePlayer* player, uint32_t character, float angles[2]) {
    if (player->armsBusy || player->gazeBusy)
        return false;
    if (player->arms == NULL && (player->arms = calloc(player->sequence.characterCount, sizeof(*player->arms))) == NULL)
        return false;
    CutscenePlayer_Arms* arms = &player->arms[character];
    float at = fmaxf(player->time * AUTH_FRAME_RATE, 0.0f) / INTERVAL;
    uint32_t first = (uint32_t)at;
    float time = player->time;
    player->armsBusy = true;
    while (arms->count < first + 2) {
        ArmState state = arms->count > 0 ? Next(player, character, (arms->count - 1) * INTERVAL, arms->states[arms->count - 1]) :
            (ArmState) { 0 };
        if (!GROWARRAY_PUSH(arms->states, arms->count, 64, state))
            break;
    }
    player->armsBusy = false;
    player->time = time;
    if (arms->count < first + 2)
        return false;
    for (int side = 0; side < 2; side++)
        angles[side] = Lerp(arms->states[first].angles[side], arms->states[first + 1].angles[side], at - first);
    return angles[0] != 0.0f || angles[1] != 0.0f;
}

void CutsceneArms_Free(CutscenePlayer* player) {
    for (uint32_t i = 0; player->arms != NULL && i < player->sequence.characterCount; i++)
        free(player->arms[i].states);
    free(player->arms);
    player->arms = NULL;
}
