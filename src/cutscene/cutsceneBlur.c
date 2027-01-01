// The trail that a part of the body of a character leaves in the fights of the cutscenes (the component FIGP of 1ST_READ.BIN
// PAL, drawn at 0x0C09BD36), that the program of the map switches on and off (Blur, 0x0C8, and BlurCopies, 0x110): the
// poses of the last frames, and others between them, drawn with a translucent model of the body
#include "cutscene/cutscenePlayer.h"

#define BLUR_NODES  15
#define BLUR_KEYS   (SCNCUTSCENE_BLUR_COPIES + 1)

// The nodes whose matrices the game keeps (0x0C28F598)
static const uint8_t g_nodes[BLUR_NODES] = { 1, 3, 5, 6, 8, 10, 11, 13, 14, 16, 17, 18, 21, 22, 23 };

// The nodes drawn of each part, with those under them, without those under another one (0x0C28F538). 0 for none
static const struct {
    uint8_t     nodes[2];
    uint8_t     without;
} g_parts[SCNCUTSCENE_BLUR_PARTS + 1] = { { { 0 } }, { { 1 } }, { { 1 }, 14 }, { { 14 } }, { { 5 } }, { { 10 } }, { { 16 } }, { { 21 } },
    { { 5, 10 } } };

typedef struct {
    Matrix      nodes[BLUR_NODES];  // In the world
} Key;

uint32_t CutsceneBlur_Most(const SCNCutscene* program, uint32_t idValue) {
    uint32_t most = 0;
    for (uint32_t i = 0; i < program->blurCount; i++) {
        SCNCutscene_Blur blur;
        if (program->blurs[i].character != idValue || !SCNCutscene_BlurAt(program, idValue, program->blurs[i].frame, &blur))
            continue;
        uint32_t count = (blur.copies + 1u) * (blur.steps + 1u) - 1;
        most = count > most ? count : most;
    }
    return most;
}

static bool BlurAt(const CutscenePlayer* player, uint32_t character, uint32_t frame, SCNCutscene_Blur* blur) {
    return SCNCutscene_BlurAt(&player->program, player->sequence.characters[character].idValue, SCNCutscene_ProgramFrame(frame), blur);
}

// The frame when the trail of the current frame was switched on, and how many of its keys the game has by now: all of
// them at its start, in the pose of that frame, and when the program asks for more, one more each frame
static uint32_t StartOf(const CutscenePlayer* player, uint32_t character, uint32_t frame, uint32_t* keys) {
    SCNCutscene_Blur blur;
    uint32_t start = frame;
    while (start > 0 && BlurAt(player, character, start - 1, &blur))
        start--;
    BlurAt(player, character, start, &blur);
    *keys = blur.copies + 1u;
    uint32_t steps = blur.steps + 1u;
    for (uint32_t f = start + 1; f <= frame; f++) {
        BlurAt(player, character, f, &blur);
        // The poses are kept one after another: with more steps, those there are give fewer keys
        *keys = *keys * steps / (blur.steps + 1u) + 1;
        *keys = *keys < blur.copies + 1u ? *keys : blur.copies + 1u;
        steps = blur.steps + 1u;
    }
    return start;
}

// The matrices of the nodes of the body at a time. Returns false without a motion there. Changes the pose of the model
static bool KeyAt(CutscenePlayer* player, uint32_t character, const int32_t* nodes, float time, Key* key) {
    player->time = time;
    CutscenePose_ComputeBody(player, character);
    const CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    if (!model->posed)
        return false;
    Matrix transform = CutscenePose_CharacterTransform(player, character);
    for (int q = 0; q < BLUR_NODES; q++) {
        if (nodes[q] >= 0)
            key->nodes[q] = MatrixMultiply(model->pose[nodes[q]], transform);
    }
    return true;
}

// The keys of the trail, the newest first, without simulating the hair and the clothes. Returns their number
static uint32_t ReadKeys(CutscenePlayer* player, uint32_t character, const int32_t* nodes, uint32_t count, float start, Key* keys) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    size_t size = model->model.mesh.nodeCount * sizeof(Matrix);
    Matrix* pose = malloc(size);
    if (pose == NULL)
        return 0;
    memcpy(pose, model->pose, size);
    const bool posed = model->posed, programPosed = model->programPosed, clothPosed = model->clothPosed, busy = player->clothBusy;
    const uint32_t type = model->motionType;
    float angles[2][3];
    memcpy(angles, model->handAngles, sizeof(angles));
    const float now = player->time;
    player->clothBusy = true;
    uint32_t read = 0;
    for (; read < count; read++) {
        float time = now - (float)read / AUTH_FRAME_RATE;
        if (time < start && read > 0 && now - (float)(read - 1) / AUTH_FRAME_RATE <= start)
            keys[read] = keys[read - 1];
        else if (!KeyAt(player, character, nodes, time > start ? time : start, &keys[read]))
            break;
    }
    player->time = now;
    player->clothBusy = busy;
    memcpy(model->pose, pose, size);
    free(pose);
    model->posed = posed;
    model->programPosed = programPosed;
    model->clothPosed = clothPosed;
    model->motionType = type;
    memcpy(model->handAngles, angles, sizeof(angles));
    return read;
}

// The matrix of a node between two keys, each of its numbers on its own as the game does
static Matrix Between(const Matrix* to, const Matrix* from, float amount) {
    Matrix result;
    const float* a = (const float*)to;
    const float* b = (const float*)from;
    for (int i = 0; i < 16; i++)
        ((float*)&result)[i] = a[i] + amount * (b[i] - a[i]);
    return result;
}

// Poses a model of the trail between two keys. Returns where it is: its pose is from there
static Matrix PoseModel(MT5Render_Model* model, const int32_t* nodes, int part, const Key* to, const Key* from, float amount) {
    const MT5Mesh* mesh = &model->mesh;
    Matrix* world = malloc(mesh->nodeCount * sizeof(Matrix));
    bool* hidden = malloc(mesh->nodeCount * sizeof(bool));
    Matrix torso = Between(&to->nodes[0], &from->nodes[0], amount);
    Vector3 place = { torso.m12, torso.m13, torso.m14 };
    for (uint32_t n = 0; n < mesh->nodeCount && world != NULL && hidden != NULL; n++) {
        const MT5Mesh_Node* node = &mesh->nodes[n];
        uint32_t id = node->id & 0xFFFF;
        int q = 0;
        while (q < BLUR_NODES && g_nodes[q] != id)
            q++;
        if (q < BLUR_NODES && nodes[q] >= 0) {
            world[n] = Between(&to->nodes[q], &from->nodes[q], amount);
            world[n].m12 -= place.x;
            world[n].m13 -= place.y;
            world[n].m14 -= place.z;
        } else
            world[n] = node->parent >= 0 ? MatrixMultiply(MT5Mesh_NodeMatrix(node), world[node->parent]) : MT5Mesh_NodeMatrix(node);
        // Shown from a node of the part, until the one without which it is drawn
        hidden[n] = node->parent < 0 || hidden[node->parent];
        if (id != 0 && (id == g_parts[part].nodes[0] || id == g_parts[part].nodes[1]))
            hidden[n] = false;
        else if (id != 0 && id == g_parts[part].without)
            hidden[n] = true;
    }
    if (world != NULL && hidden != NULL)
        MT5Render_PoseWith(model, world, &(MT5Mesh_PoseOptions) { .hiddenNodes = hidden });
    free(world);
    free(hidden);
    return MatrixTranslate(place.x, place.y, place.z);
}

uint32_t CutsceneBlur_Pose(CutscenePlayer* player, uint32_t character, Matrix places[CUTSCENEPLAYER_BLUR_MODELS]) {
    const CutscenePlayer_CharacterModel* characterModel = &player->characterModels[character];
    uint32_t frame = CutscenePlayer_Frame(player);
    SCNCutscene_Blur blur;
    if (characterModel->blur < 0 || characterModel->model < 0 || !player->models[characterModel->model].body ||
        player->models[characterModel->model].pose == NULL || !BlurAt(player, character, frame, &blur))
        return 0;
    int32_t nodes[BLUR_NODES];
    for (int q = 0; q < BLUR_NODES; q++)
        nodes[q] = MT5Mesh_FindNode(&player->models[characterModel->model].model.mesh, g_nodes[q], MT5MESH_ANY_PARENT);
    uint32_t keyCount;
    uint32_t start = StartOf(player, character, frame, &keyCount);
    Key keys[BLUR_KEYS];
    keyCount = ReadKeys(player, character, nodes, keyCount, (float)start / AUTH_FRAME_RATE, keys);
    if (nodes[0] < 0 || keyCount == 0)
        return 0;
    // The first poses are those of the current frame, then from each key to the next one: the last of them is the key
    uint32_t count = 0;
    const uint32_t steps = blur.steps + 1u;
    for (uint32_t k = 0; k < keyCount; k++) {
        for (uint32_t j = k == 0 ? 1 : 0; j < steps && count < characterModel->blurCount; j++) {
            float amount = (float)(steps - 1 - j) / (float)steps;
            places[count] = PoseModel(&player->models[characterModel->blur + (int)count].model, nodes, blur.part, &keys[k],
                &keys[k == 0 ? 0 : k - 1], amount);
            count++;
        }
    }
    return count;
}
