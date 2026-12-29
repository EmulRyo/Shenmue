// The telephones that the program of the map puts in the hand of a character (Phone, 0x0F1): the receiver, the switch of
// the base and the cord, as the module TELM of the game draws them (0x0C16C504)
#include "cutscene/cutscenePlayer.h"

#define PHONE_RECEIVER      3       // Nodes of the model (e.g. TELS514G): the receiver
#define PHONE_SWITCH        0       // The switch under the receiver
#define PHONE_CORD_BASE     0xFC    // A link of the cord, at its end in the base
#define PHONE_CORD_HOOK     0xFD    // The end of the cord in the receiver on the hook
#define PHONE_LINKS         30      // Links of the cord
#define PHONE_LINK_LENGTH   0.02f   // Meters, not stretched
#define PHONE_CORD_LENGTH   0.2f    // Of the arc of the cord while its ends are nearer than that

static int32_t FindNode(const MT5Mesh* mesh, uint32_t id) {
    return MT5Mesh_FindNode(mesh, id, MT5MESH_ANY_PARENT);
}

bool CutscenePhone_LoadModel(const char* path, const IPAC_File* packed, const IPAC_FileList* textures, MT5Render_Model* model) {
    return MT5Render_LoadRepeating(path, packed, textures, PHONE_CORD_BASE, PHONE_LINKS - 1, model);
}

// The rotation around X, then Y, then Z of the angles of the game (0x10000 = 360 degrees)
static Matrix Rotation(const int32_t angles[3]) {
    const float units = 2.0f * PI / 65536.0f;
    return MatrixMultiply(MatrixMultiply(MatrixRotateX((float)angles[0] * units), MatrixRotateY((float)angles[1] * units)),
        MatrixRotateZ((float)angles[2] * units));
}

// The receiver in the hand of its holder, in the world: at a fixed place of the hand, moved by the program from there.
// Returns false if the holder isn't drawn with a body
static bool HeldReceiver(CutscenePlayer* player, const SCNCutscene_PhoneState* state, Matrix* receiver) {
    int holder = -1;
    for (uint32_t i = 0; i < player->sequence.characterCount && holder < 0; i++) {
        if (player->sequence.characters[i].idValue == state->holder && player->characterModels[i].model >= 0)
            holder = (int)i;
    }
    if (holder < 0)
        return false;
    const CutscenePlayer_Model* body = &player->models[player->characterModels[holder].model];
    int32_t hand = FindNode(&body->model.mesh, state->side == SCNCUTSCENE_PHONE_LEFT ? 0xFFBE : 0xFFBF);
    if (hand < 0)
        return false;
    if (!(player->characterDrawn != NULL && player->characterDrawn(player->drawnContext, (uint32_t)holder)))
        CutscenePose_PoseCharacter(player, (uint32_t)holder);
    Matrix world = MatrixMultiply(CutscenePose_BodyWorld(player, (uint32_t)holder)[hand], CutscenePose_CharacterTransform(player, (uint32_t)holder));
    Matrix fixed = MatrixMultiply(MatrixRotateZ(PI / 2.0f), MatrixTranslate(0.075f, 0.025f, 0.0f));
    Matrix moved = MatrixMultiply(Rotation(state->angles), MatrixTranslate(state->position[0], state->position[1], state->position[2]));
    *receiver = MatrixMultiply(MatrixMultiply(moved, fixed), world);
    return true;
}

// The places in the world of the links of the cord between two points: along an arc that hangs down, wider the nearer the
// points are, with the links stretched if they don't reach (0x0C0F4F50; its swinging isn't drawn by the game)
static void PlaceLinks(Vector3 start, Vector3 end, Matrix links[PHONE_LINKS]) {
    float length = Vector3Distance(start, end);
    Vector3 along = Vector3Normalize(Vector3Subtract(end, start));
    Vector3 side = Vector3Normalize(Vector3CrossProduct(along, (Vector3) { 0.0f, -1.0f, 0.0f }));
    Vector3 down = Vector3CrossProduct(side, along);
    float turn, radius;
    if (length < PHONE_CORD_LENGTH) {
        // The angle whose arc of that length has the points at its ends, from the first terms of the sine
        turn = sqrtf(24.0f - 120.0f * length);
        radius = PHONE_CORD_LENGTH / turn;
    } else {
        float degrees = 85.0f - 80.0f * length / (PHONE_LINKS * PHONE_LINK_LENGTH * 8.0f);
        turn = Clamp(degrees, 5.0f, 85.0f) * DEG2RAD;
        radius = length / (2.0f * sinf(turn / 2.0f));
    }
    Vector3 middle = Vector3Lerp(start, end, 0.5f);
    Matrix arc = { along.x, down.x, side.x, middle.x, along.y, down.y, side.y, middle.y, along.z, down.z, side.z, middle.z,
        0.0f, 0.0f, 0.0f, 1.0f };
    arc = MatrixMultiply(MatrixTranslate(0.0f, -radius * cosf(turn / 2.0f), 0.0f), arc);
    float spacing = 2.0f * radius * sinf(turn / PHONE_LINKS / 2.0f);
    Matrix link = MatrixMultiply(MatrixScale(fmaxf(spacing / PHONE_LINK_LENGTH, 1.0f), 1.0f, 1.0f), MatrixTranslate(0.0f, radius, 0.0f));
    for (int i = 0; i < PHONE_LINKS; i++)
        links[i] = MatrixMultiply(MatrixMultiply(link, MatrixRotateZ(turn * i / PHONE_LINKS - turn / 2.0f)), arc);
}

bool CutscenePhone_Pose(CutscenePlayer* player, uint32_t character, Matrix transform, CutscenePlayer_Model* model) {
    const MT5Mesh* mesh = &model->model.mesh;
    SCNCutscene_PhoneState state;
    int32_t receiver = FindNode(mesh, PHONE_RECEIVER);
    if (receiver < 0 || !SCNCutscene_PhoneAt(&player->program, character, CutscenePlayer_ProgramFrame(player), &state))
        return false;
    if (model->pose == NULL && (model->pose = malloc((mesh->nodeCount + 1) * sizeof(Matrix))) == NULL)
        return false;
    memcpy(model->pose, mesh->pose, mesh->nodeCount * sizeof(Matrix));
    Matrix inverse = MatrixInvert(transform);

    int32_t base = FindNode(mesh, PHONE_CORD_BASE), hook = FindNode(mesh, PHONE_CORD_HOOK);
    Vector3 end = hook >= 0 ? Vector3Transform(Vector3Transform(Vector3Zero(), mesh->pose[hook]), transform) : Vector3Zero();
    Matrix held;
    bool off = state.holder != 0 && HeldReceiver(player, &state, &held);
    if (off) {
        model->pose[receiver] = MatrixMultiply(held, inverse);
        end = Vector3Transform((Vector3) { -0.08f, -0.01f, 0.0f }, held);
    }
    int32_t button = FindNode(mesh, PHONE_SWITCH);
    if (button >= 0)
        model->pose[button].m13 += state.lift;

    // Every node of the links, the one of the file and its copies
    if (base >= 0 && (hook >= 0 || off)) {
        Matrix links[PHONE_LINKS];
        PlaceLinks(Vector3Transform(Vector3Transform(Vector3Zero(), mesh->pose[base]), transform), end, links);
        int link = 0;
        for (uint32_t i = 0; i < mesh->nodeCount && link < PHONE_LINKS; i++) {
            if ((mesh->nodes[i].id & 0xFFFF) == PHONE_CORD_BASE)
                model->pose[i] = MatrixMultiply(links[link++], inverse);
        }
    }
    MT5Render_Pose(&model->model, model->pose);
    return true;
}
