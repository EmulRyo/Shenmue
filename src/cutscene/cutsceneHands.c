// The detailed hands of the characters of a cutscene: the hand models (_TL, _TR) of a character replace the hands of its
// body (nodes 0xFFBE and 0xFFBF) while the program of the map shows them (HandMotion, 0x0DF), and their skin (HM file)
// is posed with the motions of the HMOT files of the map and of its packages, or at rest
#include "core/fileSystem.h"
#include "core/log.h"
#include "cutscene/cutscenePlayer.h"

#define CUTSCENEHANDS_FOLDER    "model/hand"
#define CUTSCENEHANDS_UNITS     182.04445f      // Angles of the game per degree (0x10000 = 360 degrees)

static const char* g_handSuffixes[CUTSCENEPLAYER_HAND_SIDES] = { "tl", "tr" };
// The joints posed by HandPose, in the order of its angles (table at 0x0C296FB4)
static const uint8_t g_poseJoints[SCNCUTSCENE_POSE_JOINTS] = {
    31, 30, 29, 35, 34, 33, 32, 39, 38, 37, 36, 43, 42, 41, 40, 47, 46, 45, 44,
};

// An HMOT file, by its name: in memory (packed), or on disk
static void AddMotions(CutscenePlayer* player, const char* name, const char* path, const IPAC_File* packed) {
    if (!IsFileExtension(name, ".bin") || !Text_EqualsIgnoreCase(Text_Part(name, 0, 4), "hmot"))
        return;
    HMOT_File* grown = realloc(player->handMotions, (player->handMotionCount + 1) * sizeof(HMOT_File));
    if (grown == NULL)
        return;
    player->handMotions = grown;
    HMOT_File* file = &player->handMotions[player->handMotionCount];
    if (packed != NULL ? HMOT_LoadFromMemory(packed->data, packed->size, name, file) : HMOT_Load(path, file))
        Log_Debug("    hand motions %s: %u\n", name, player->handMotions[player->handMotionCount++].motionCount);
}

static void AddFolderMotions(CutscenePlayer* player, const char* folder) {
    FilePathList files = FS_ListFilesEx(folder, ".bin", false);
    for (unsigned int i = 0; i < files.count; i++)
        AddMotions(player, GetFileName(files.paths[i]), files.paths[i], NULL);
    FS_FreeList(files);
}

// The HMOT files of the folder of the map and of its packages (e.g. HMOT_YKB of scene/03/mfsy/m0w1.pks, the hands of Tom);
// for an AUTH file, those of its folder and of the folder of its map
static void LoadMotions(CutscenePlayer* player) {
    if (player->handMotionsLoaded)
        return;
    player->handMotionsLoaded = true;
    if (player->cutscene < 0) {
        AddFolderMotions(player, Path_Folder(player->path));
        AddFolderMotions(player, Path_Folder(player->mapinfoPath));
        return;
    }
    for (uint32_t i = 0; i < player->mapFiles.count; i++) {
        const MapFile* file = &player->mapFiles.files[i];
        AddMotions(player, file->name, file->path, file->packed);
    }
}

void CutsceneHands_FreeMotions(CutscenePlayer* player) {
    for (uint32_t i = 0; i < player->handMotionCount; i++)
        HMOT_Free(&player->handMotions[i]);
    free(player->handMotions);
    player->handMotions = NULL;
    player->handMotionCount = 0;
    player->handMotionsLoaded = false;
}

static const HMOT_Motion* FindMotion(CutscenePlayer* player, uint32_t id) {
    for (uint32_t i = 0; i < player->handMotionCount; i++) {
        const HMOT_Motion* motion = HMOT_Find(&player->handMotions[i], id);
        if (motion != NULL)
            return motion;
    }
    return NULL;
}

// A hand model of the character, which replaces a node of the body (the parent of node is the node of the body whose
// mesh its negative vertex indices use)
static bool LoadHand(CutscenePlayer_Hand* hand, const char* path, const MT5_Model* body, int32_t node) {
    int32_t arm = (uint32_t)node < body->nodeCount ? MT5_ParentMeshNode(body, body->nodes[node].parent) : -1;
    MT5_Model source;
    if (arm < 0 || !FS_FileExists(path) || !MT5_Load(path, &source))
        return false;
    bool loaded = source.nodeCount > 0 && source.nodes[0].vertexCount > 0;
    if (loaded) {
        hand->vertexCount = source.nodes[0].vertexCount;
        hand->positions = malloc(hand->vertexCount * 3 * sizeof(float));
        hand->offsets = calloc(hand->vertexCount * 3, sizeof(float));
        loaded = hand->positions != NULL && hand->offsets != NULL;
        for (uint32_t v = 0; loaded && v < hand->vertexCount; v++)
            memcpy(&hand->positions[v * 3], source.nodes[0].vertices[v].position, 3 * sizeof(float));
    }
    MT5_Free(&source);
    loaded = loaded && MT5Render_LoadPart(path, &body->nodes[arm], &hand->model);
    if (loaded) {
        hand->pose = malloc((hand->model.mesh.nodeCount + 2) * sizeof(Matrix));
        loaded = hand->pose != NULL;
    }
    if (!loaded) {
        if (hand->model.mesh.nodeCount > 0)
            MT5Render_FreeModel(&hand->model);
        free(hand->positions);
        free(hand->offsets);
        free(hand->pose);
        memset(hand, 0, sizeof(*hand));
        return false;
    }
    hand->loaded = true;
    hand->node = node;
    hand->arm = arm;
    return true;
}

// The node of the body that the detailed hand replaces: the game hides the nodes 0xFFBE and 0xFFBF (0x0C0DF2B4). In the
// bodies with both hands (e.g. acs_m.mt5, Terry), they are under the node 0xC or 7, whose mesh is the end of the forearm
// or of the sleeve and stays
static int32_t HandNode(const MT5_Model* body, int32_t hand, int side) {
    uint32_t id = side == 0 ? 0xFFBE : 0xFFBF;
    for (uint32_t i = 0; hand >= 0 && i < body->nodeCount; i++) {
        if (body->nodes[i].parent == hand && (body->nodes[i].id & 0xFFFF) == id)
            return (int32_t)i;
    }
    return hand;
}

bool CutsceneHands_Load(CutscenePlayer* player, uint32_t character, const char* hand, const char* body, const IPAC_File* packed) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    CutscenePlayer_Hands* result = &player->hands[character];
    if (!model->body || body == NULL || strlen(GetFileName(body)) < 3 || player->sceneFolder[0] == '\0')
        return false;
    char name[4], path[CUTSCENEPLAYER_PATH_SIZE];
    snprintf(name, sizeof(name), "%.3s", Text_ToLower(GetFileName(body)));
    snprintf(path, sizeof(path), "%s/%s/%s_hm.bin", player->sceneFolder, CUTSCENEHANDS_FOLDER, name);
    if (!FS_FileExists(path) && strlen(hand) >= 3) {
        // e.g. Ryo without shoes (YKC_M), with the hands YKB_TL and YKB_TR
        snprintf(name, sizeof(name), "%.3s", Text_ToLower(hand));
        snprintf(path, sizeof(path), "%s/%s/%s_hm.bin", player->sceneFolder, CUTSCENEHANDS_FOLDER, name);
    }
    if (!FS_FileExists(path))
        return false;
    // From here on the character has detailed hands: without them those of its body are drawn, in another pose
    if (!HM_Load(path, &result->skin)) {
        Log_Error("[CutsceneHands_Load]: Detailed hands not loaded: %s\n", path);
        return false;
    }
    MT5_Model source;
    if (!(packed != NULL ? MT5_LoadFromMemory(packed->data, packed->size, packed->filename, &source) : MT5_Load(body, &source))) {
        Log_Error("[CutsceneHands_Load]: Detailed hands not loaded, without the body %s\n", body);
        HM_Free(&result->skin);
        return false;
    }
    for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
        snprintf(path, sizeof(path), "%s/%s/%s_%s.mt5", player->sceneFolder, CUTSCENEHANDS_FOLDER, name, g_handSuffixes[side]);
        int32_t node = HandNode(&source, model->bodyNodes.arms[side][3], side);
        if (node >= 0 && !LoadHand(&result->hands[side], path, &source, node) && FS_FileExists(path))
            Log_Error("[CutsceneHands_Load]: Detailed hand not loaded: %s\n", path);
    }
    MT5_Free(&source);
    result->hidden = calloc(model->model.mesh.nodeCount + 1, sizeof(bool));
    if (result->hidden == NULL || (!result->hands[0].loaded && !result->hands[1].loaded)) {
        CutsceneHands_Free(player, character);
        return false;
    }
    result->loaded = true;
    snprintf(result->name, sizeof(result->name), "%s", name);
    LoadMotions(player);
    Log_Debug("    hands %s%s%s\n", name, result->hands[0].loaded ? " left" : "", result->hands[1].loaded ? " right" : "");
    return true;
}

void CutsceneHands_Free(CutscenePlayer* player, uint32_t character) {
    CutscenePlayer_Hands* hands = &player->hands[character];
    for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
        CutscenePlayer_Hand* hand = &hands->hands[side];
        if (hand->loaded)
            MT5Render_FreeModel(&hand->model);
        free(hand->positions);
        free(hand->offsets);
        free(hand->pose);
    }
    HM_Free(&hands->skin);
    free(hands->hidden);
    memset(hands, 0, sizeof(*hands));
}

// Whether a call changes what a detailed hand shows (not HandControl, HandTurn nor BodyHand)
static bool Detailed(const SCNCutscene_Hand* call) {
    return call->function == SCNGAME_HAND || call->function == SCNGAME_HAND_MOTION ||
        call->function == SCNGAME_HAND_POSE;
}

// The frames that a hand takes to reach a pose or the first one of a motion
static float BlendFrames(const SCNCutscene_Hand* call) {
    if (call->function != SCNGAME_HAND_POSE && call->frames <= 0)
        return 0.0f;
    return (float)(call->frames > 3 ? call->frames >> 1 : 1);
}

#define MOTION_STEP 2.0f  // Frames of a motion per frame at the speed 1 (0x0C0DE01C)

// The frame of a motion played by a call at a frame of the program (code at 0x0C0DEADA and 0x0C0DDEFC of 1ST_READ.BIN):
// from the current frame of the call between its first and last ones, in a loop or stopping at the end, once the hand has
// reached the first one. The HandControl calls that follow stop it, take it out of the loop or change its speed
static float MotionFrame(CutscenePlayer* player, const SCNCutscene_Hand* call, const HMOT_Motion* motion, float frame) {
    int32_t frames = motion->frames > 0 ? motion->frames : 1;
    int32_t first = call->first - 1, last = call->last - 1, current = call->current - 1;
    first = first < 0 ? 0 : first >= frames ? frames - 1 : first;
    last = last < 0 || last >= frames ? frames - 1 : last;
    if (first > last)
        first = last = 0;
    if (current < first || current > last)
        current = (call->flags & SCNCUTSCENE_HAND_BACK) ? last : first;
    float m = (float)current, speed = call->speed, span = (float)(last - first + 1);
    float at = (float)call->frame - (float)call->before + BlendFrames(call);
    uint32_t flags = call->flags;
    const SCNCutscene* program = &player->program;
    for (const SCNCutscene_Hand* next = call + 1; ; next++) {
        // Up to the next HandControl of the hand
        bool ends = next >= program->hands + program->handCount || (float)next->frame > frame;
        if (!ends && (next->function != SCNGAME_HAND_CONTROL || next->character != call->character || next->side != call->side))
            continue;
        float until = ends ? frame : (float)next->frame - (float)next->before;
        if (until > at) {
            if (!(flags & SCNCUTSCENE_HAND_PAUSE))
                m += (until - at) * MOTION_STEP * speed * ((flags & SCNCUTSCENE_HAND_BACK) ? -1.0f : 1.0f);
            at = until;
            if (flags & SCNCUTSCENE_HAND_LOOP)
                m = (float)first + fmodf(fmodf(m - (float)first, span) + span, span);
            else
                m = Clamp(m, (float)first, (float)last);
        }
        if (ends)
            return fminf(m, (float)last);
        if (next->flags == 0)
            speed = next->speed;
        else
            flags = next->on > 0 ? flags | next->flags : flags & ~next->flags;
    }
}

// Whether a hand of a character is shown at a frame, and the last call for it (NULL if none)
static bool HandAt(CutscenePlayer* player, uint32_t idValue, uint32_t side, float frame, const SCNCutscene_Hand** lastCall) {
    const SCNCutscene* program = &player->program;
    bool shown = false;
    *lastCall = NULL;
    for (uint32_t i = 0; i < program->handCount && (float)program->hands[i].frame <= frame; i++) {
        const SCNCutscene_Hand* call = &program->hands[i];
        if (call->character != idValue || call->side != side || !Detailed(call))
            continue;
        if (call->function == SCNGAME_HAND)
            shown = call->on > 0;
        *lastCall = call;
    }
    return shown;
}

// The angles of the nodes of a hand at a frame by a call for it (NULL: the rest), from those at the frame of the call
// for a pose, or for a motion that the hand reaches little by little
static void CallAngles(CutscenePlayer* player, const CutscenePlayer_Hands* hands, const SCNCutscene_Hand* call,
    const float from[HM_NODES][3], float frame, float angles[HM_NODES][3]) {
    const float units = CUTSCENEHANDS_UNITS * RAD2DEG;
    const HMOT_Motion* motion = call != NULL && call->function != SCNGAME_HAND_POSE ? FindMotion(player, call->motion) : NULL;
    float motionFrame = motion != NULL ? MotionFrame(player, call, motion, frame) : 0.0f;
    for (int n = 0; n < HM_NODES; n++) {
        for (int a = 0; a < 3; a++) {
            float rest = hands->skin.nodes[n].angles[a] * units;
            angles[n][a] = motion == NULL ? rest :
                HMOT_Value(motion, (uint32_t)(n * 3 + a), motionFrame, rest / CUTSCENEHANDS_UNITS) * CUTSCENEHANDS_UNITS;
        }
    }
    float blend = call != NULL ? BlendFrames(call) : 0.0f;
    if (blend <= 0.0f)
        return;
    float t = Clamp((frame - (float)call->frame + (float)call->before + 1.0f) / blend, 0.0f, 1.0f);
    if (t >= 1.0f && call->function != SCNGAME_HAND_POSE)
        return;
    for (int n = 0; n < HM_NODES; n++) {
        const int32_t* pose = NULL;
        for (int k = 0; call->function == SCNGAME_HAND_POSE && k < SCNCUTSCENE_POSE_JOINTS && pose == NULL; k++) {
            if (hands->skin.nodes[n].joint == g_poseJoints[k])
                pose = call->pose[k];
        }
        for (int a = 0; a < 3; a++) {
            float target = angles[n][a] + (pose != NULL ? (float)pose[a] : 0.0f);
            float d = fmodf(target - from[n][a], 65536.0f);
            d = d >= 32768.0f ? d - 65536.0f : d < -32768.0f ? d + 65536.0f : d;
            angles[n][a] = from[n][a] + d * t;
        }
    }
}

// The angles (0x10000 = 360 degrees) of the nodes of a hand at a frame, by the calls of the program for it (code at
// 0x0C0DDEFC of 1ST_READ.BIN): those of the motion of the last call that plays one (or of the rest), or those of a pose
// of HandPose. A pose gives the angles of 19 joints of the fingers, from the rest, and puts the others at rest; the hand
// goes to it in max(frames / 2, 1) frames, the same part of the way for every joint, from the angles of the frame of the
// call (the difference wrapped to half a turn), and keeps it until another motion. The calls are followed in their
// order, a pose from where the previous call left the hand at its frame, and a motion with frames to reach it too
static void HandAngles(CutscenePlayer* player, const CutscenePlayer_Hands* hands, uint32_t idValue, uint32_t side, float frame,
    float angles[HM_NODES][3]) {
    const SCNCutscene* program = &player->program;
    const SCNCutscene_Hand* last = NULL;
    float from[HM_NODES][3] = { 0 };
    for (uint32_t i = 0; i < program->handCount && (float)program->hands[i].frame <= frame; i++) {
        const SCNCutscene_Hand* call = &program->hands[i];
        if (call->character != idValue || call->side != side || !Detailed(call))
            continue;
        if (BlendFrames(call) > 0.0f) {
            float at[HM_NODES][3];
            CallAngles(player, hands, last, from, (float)call->frame, at);
            memcpy(from, at, sizeof(at));
        }
        last = call;
    }
    CallAngles(player, hands, last, from, frame, angles);
}

// The turn of a hand at the wrist at a frame, by the HandTurn calls before it (code at 0x0C165AF2 and 0x0C0DE4F6 of
// 1ST_READ.BIN): the game keeps their angles (0x10000 = 360 degrees) as the rotation of the root node of the model of
// the detailed hand, which it draws in the space of the wrist turned by them around X, then Y, then Z
static Matrix WristTurn(CutscenePlayer* player, uint32_t idValue, uint32_t side, float frame) {
    const SCNCutscene* program = &player->program;
    int32_t angles[3] = { 0, 0, 0 };
    for (uint32_t i = 0; i < program->handCount && (float)program->hands[i].frame <= frame; i++) {
        const SCNCutscene_Hand* call = &program->hands[i];
        if (call->character != idValue || call->side != side || call->function != SCNGAME_HAND_TURN)
            continue;
        for (int a = 0; a < 3; a++) {
            uint32_t flags = call->flags >> (a * 2);
            angles[a] = ((flags & 1) ? call->pose[0][a] : angles[a]) + ((flags & 2) ? call->pose[0][a] : 0);
        }
    }
    // After the turn the game turns the skin 90 degrees around Z and mirrors it for the left hand (code at 0x0C0DDF60),
    // which brings the space of the HM skeleton to the one of the models (as HM_Deform): the turn is in the space of the
    // model
    const float units = 2.0f * PI / 65536.0f;
    Matrix turn = MatrixMultiply(MatrixRotateX((float)angles[0] * units), MatrixRotateY((float)angles[1] * units));
    return MatrixMultiply(turn, MatrixRotateZ((float)angles[2] * units));
}

static bool IsUnder(const MT5Mesh* mesh, int32_t node, int32_t ancestor) {
    for (int32_t n = node; n >= 0 && (uint32_t)n < mesh->nodeCount; n = mesh->nodes[n].parent) {
        if (n == ancestor)
            return true;
    }
    return false;
}

const bool* CutsceneHands_HiddenNodes(CutscenePlayer* player, uint32_t character, const bool* faceHidden) {
    CutscenePlayer_Hands* hands = player->hands != NULL ? &player->hands[character] : NULL;
    if (hands == NULL || !hands->loaded)
        return faceHidden;
    const MT5Mesh* body = &player->models[player->characterModels[character].model].model.mesh;
    uint32_t idValue = player->sequence.characters[character].idValue;
    float frame = CutscenePlayer_ProgramTime(player);
    bool any = false;
    for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
        CutscenePlayer_Hand* hand = &hands->hands[side];
        const SCNCutscene_Hand* call;
        hand->shown = hand->loaded && HandAt(player, idValue, (uint32_t)side, frame, &call);
        hand->posed = hand->shown && call != NULL && call->function == SCNGAME_HAND_POSE;
        hand->motion = hand->shown && !hand->posed && call != NULL ? FindMotion(player, call->motion) : NULL;
        hand->motionFrame = hand->motion != NULL ? MotionFrame(player, call, hand->motion, frame) : 0.0f;
        any |= hand->shown;
    }
    if (!any)
        return faceHidden;
    for (uint32_t n = 0; n < body->nodeCount; n++) {
        hands->hidden[n] = faceHidden != NULL && faceHidden[n];
        for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++)
            hands->hidden[n] |= hands->hands[side].shown && IsUnder(body, (int32_t)n, hands->hands[side].node);
    }
    return hands->hidden;
}

uint32_t CutsceneHands_Pose(CutscenePlayer* player, uint32_t character, const Matrix* body, MT5Render_Model* models[CUTSCENEPLAYER_HAND_SIDES]) {
    CutscenePlayer_Hands* hands = player->hands != NULL ? &player->hands[character] : NULL;
    uint32_t count = 0;
    if (hands == NULL || !hands->loaded)
        return 0;
    for (int side = 0; side < CUTSCENEPLAYER_HAND_SIDES; side++) {
        CutscenePlayer_Hand* hand = &hands->hands[side];
        if (!hand->shown)
            continue;
        // The angles of the motion or of the pose at the current frame
        static float angles[HM_NODES][3], matrices[HM_NODES][16];
        uint32_t idValue = player->sequence.characters[character].idValue;
        float frame = CutscenePlayer_ProgramTime(player);
        HandAngles(player, hands, idValue, (uint32_t)side, frame, angles);
        for (int n = 0; n < HM_NODES; n++) {
            for (int a = 0; a < 3; a++)
                angles[n][a] *= 2.0f * PI / 65536.0f;
        }
        HM_Pose(&hands->skin, (const float (*)[3])angles, matrices);
        HM_Deform(&hands->skin, (const float (*)[16])matrices, hand->positions, hand->vertexCount, side == 0, hand->offsets);
        const MT5Mesh* mesh = &hand->model.mesh;
        hand->pose[0] = MatrixMultiply(WristTurn(player, idValue, (uint32_t)side, frame), body[hand->node]);
        for (uint32_t i = 1; i < mesh->nodeCount; i++) {
            int32_t parent = mesh->nodes[i].parent;
            hand->pose[i] = MatrixMultiply(MT5Mesh_NodeMatrix(&mesh->nodes[i]), hand->pose[parent >= 0 ? parent : 0]);
        }
        hand->pose[mesh->nodeCount] = body[hand->arm];
        MT5Mesh_PoseOptions options = { NULL, 0, hand->vertexCount, hand->offsets };
        MT5Render_PoseWith(&hand->model, hand->pose, &options);
        models[count++] = &hand->model;
    }
    return count;
}
