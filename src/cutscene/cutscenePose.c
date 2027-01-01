// The poses and the transforms of the characters of a cutscene: their motions, the nodes that the program of the map
// moves, and the characters that it places or attaches
#include "cutscene/cutscenePlayer.h"

static Matrix PlacedTransform(CutscenePlayer* player, const CutscenePlayer_Placed* placed, const float position[3], const float angle[3]);
static bool AttachedTransform(CutscenePlayer* player, const SCNCutscene_Attach* attach, uint32_t frame, Matrix* transform);
static Matrix CurveTransform(CutscenePlayer* player, uint32_t index, float time);

// The last motion that the character started at or before the current frame: it keeps the pose of its last frame after
// its end. NULL if none
static const AUTH_Command* PoseCommand(CutscenePlayer* player, uint32_t idValue) {
    const AUTH_Command* motion = NULL;
    uint32_t frame = CutscenePlayer_Frame(player);
    for (uint32_t i = 0; i < player->sequence.commandCount && player->sequence.commands[i].frame <= frame; i++) {
        const AUTH_Command* command = &player->sequence.commands[i];
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 0) == idValue)
            motion = command;
    }
    return motion;
}

// The next motion command of the character of a motion command, NULL if none
static const AUTH_Command* NextPoseCommand(CutscenePlayer* player, const AUTH_Command* command) {
    const AUTH_Command* end = player->sequence.commands + player->sequence.commandCount;
    for (const AUTH_Command* next = command + 1; next < end; next++)
        if (next->opcode == AUTH_COMMAND_MOTION && Arg(next, 0) == Arg(command, 0))
            return next;
    return NULL;
}

// The values of a node at a frame of the program, from those of the model
static void ProgramNode(CutscenePlayer* player, uint32_t character, const MT5Mesh_Node* node, uint32_t frame, SCNCutscene_Transform* transform) {
    *transform = (SCNCutscene_Transform) {
        { (int32_t)lroundf(node->rotation.x * 65536.0f / 360.0f), (int32_t)lroundf(node->rotation.y * 65536.0f / 360.0f),
            (int32_t)lroundf(node->rotation.z * 65536.0f / 360.0f) },
        { node->position.x, node->position.y, node->position.z }, { node->scale.x, node->scale.y, node->scale.z } };
    SCNCutscene_NodeAt(&player->program, character, (uint16_t)node->id, frame, transform);
}

// Distance (m) from which a node moved away by the program isn't drawn: the programs hide a part of a model that way
// (the node 0x99 of the can that Ryo gives in FSJH of scene/02/mfsy, at 1000). The triangles that join it to its parent
// would be drawn stretched up to it
#define HIDDEN_NODE_DISTANCE    500.0f

// Puts the model of a character in the pose that the program of the map gives to its nodes at the current time (e.g.
// the doors and the wheels of the bus of scene/01/d000), between the values of two frames. Returns false if the
// program doesn't move them
static bool ProgramPose(CutscenePlayer* player, uint32_t character, CutscenePlayer_Model* model) {
    const SCNCutscene* program = &player->program;
    const MT5Mesh* mesh = &model->model.mesh;
    if (!SCNCutscene_MovesCharacter(program, character) || mesh->nodeCount == 0)
        return false;
    if (model->pose == NULL && (model->pose = malloc((mesh->nodeCount + 1) * sizeof(Matrix))) == NULL)
        return false;
    // Per node: moved, then hidden
    bool* moved = calloc(mesh->nodeCount * 2, sizeof(bool));
    if (moved == NULL)
        return false;
    bool* hidden = moved + mesh->nodeCount;
    float frame = CutscenePlayer_ProgramTime(player), whole = floorf(frame);
    float t = frame - whole;
    bool any = false;
    // The parents are before their children
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        const MT5Mesh_Node* node = &mesh->nodes[i];
        SCNCutscene_Transform a, b;
        bool own = SCNCutscene_NodeAt(program, character, (uint16_t)node->id, (uint32_t)whole, &(SCNCutscene_Transform) { 0 });
        moved[i] = own || (node->parent >= 0 && moved[node->parent]);
        if (!moved[i]) {
            model->pose[i] = mesh->pose[i];
            continue;
        }
        MT5Mesh_Node posed = *node;
        if (own) {
            ProgramNode(player, character, node, (uint32_t)whole, &a);
            ProgramNode(player, character, node, (uint32_t)whole + 1, &b);
            for (int v = 0; v < 3; v++) {
                // By the shortest way: a program puts back to 0 a node after a whole turn (e.g. the pedals of the
                // bicycles of scene/03/dxms)
                int16_t turn = (int16_t)(uint16_t)((uint32_t)b.rotation[v] - (uint32_t)a.rotation[v]);
                float rotation = (a.rotation[v] + (float)turn * t) * 360.0f / 65536.0f;
                float position = Lerp(a.position[v], b.position[v], t), scale = Lerp(a.scale[v], b.scale[v], t);
                (&posed.rotation.x)[v] = rotation;
                (&posed.position.x)[v] = position;
                (&posed.scale.x)[v] = scale;
            }
            any = true;
        }
        hidden[i] = (node->parent >= 0 && hidden[node->parent]) ||
            Vector3Distance(posed.position, node->position) >= HIDDEN_NODE_DISTANCE;
        Matrix local = MT5Mesh_NodeMatrix(&posed);
        if (node->parent >= 0)
            model->pose[i] = MatrixMultiply(local, model->pose[node->parent]);
        else    // As the root in the pose of the file
            model->pose[i] = MatrixMultiply(local, MatrixMultiply(MatrixInvert(MT5Mesh_NodeMatrix(node)), mesh->pose[i]));
    }
    if (any)
        MT5Render_PoseWith(&model->model, model->pose, &(MT5Mesh_PoseOptions) { .hiddenNodes = hidden });
    free(moved);
    return any;
}

// Puts the model of a character in the pose of its motion at the current time (from the first frame of the command to
// its last one), or in the pose that the program of the map gives to its nodes, or in the pose of the file. The head of a
// body with a detailed face is hidden, and its hands while its detailed hands are shown
// The shapes of BodyHand (table at 0x0C295FC0 of 1ST_READ.BIN), angles (0x10000 = 360 degrees) of the nodes of the hand
// 0xFFBF then of 0xFFBE: the hand around X, Y and Z, then those of g_shapeNodes
static const int32_t g_bodyShapes[SCNCUTSCENE_BODY_SHAPES][2][SCNCUTSCENE_SHAPE_VALUES] = {
    { { 0, 0, 0, 0, 12743, 0, 12743, 12743, 0, 12743 }, { 0, 0, 0, 0, 52793, 0, 52793, 52793, 0, 52793 } },
    { { 0, 0, 0, 3640, 0, 910, 0, 0, 64626, 0 }, { 0, 0, 0, 3640, 0, 910, 0, 0, 64626, 0 } },
    { { 0, 0, 0, 2421, 4241, 600, 4241, 4241, 64936, 4241 }, { 0, 0, 0, 2421, 61295, 600, 61295, 61295, 64936, 61295 } },
    { { 0, 0, 0, 1219, 8501, 309, 8501, 8501, 65227, 8501 }, { 0, 0, 0, 1219, 57035, 309, 57035, 57035, 65227, 57035 } },
    { { 0, 0, 0, 3640, 0, 910, 0, 12743, 0, 12743 }, { 0, 0, 0, 3640, 0, 910, 0, 52793, 0, 52793 } },
    { { 0, 49152, 0, 3640, 0, 910, 0, 0, 64626, 0 }, { 0, 16384, 0, 3640, 0, 910, 0, 0, 64626, 0 } },
    { { 0, 0, 0, 2421, 2730, 600, 4241, 4241, 64936, 6371 }, { 0, 0, 0, 2421, 62806, 600, 61295, 61295, 64936, 59165 } },
    { { 0, 0, 0, 0, 8192, 910, 8192, 0, 0, 3640 }, { 0, 0, 0, 0, 57344, 910, 57344, 0, 0, 61896 } },
    { { 0, 0, 0, 1219, 2730, 600, 4241, 4241, 64936, 10012 }, { 0, 0, 0, 1219, 62806, 600, 61295, 61295, 64936, 55524 } },
    { { 0, 0, 0, 1638, 3640, 364, 3640, 3640, 65172, 7281 }, { 0, 0, 0, 1638, 61896, 364, 61896, 61896, 65172, 58255 } },
    { { 0, 0, 0, 1820, 4551, 364, 4551, 4551, 65172, 10922 }, { 0, 0, 0, 1820, 60985, 364, 60985, 60985, 65172, 54614 } },
    { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    { { 0, 16384, 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 49152, 0, 0, 0, 0, 0, 0, 0, 0 } },
    { { 0, 0, 0, 3640, 6371, 1820, 4369, 6371, 0, 5461 }, { 0, 0, 0, 3640, 59165, 1820, 61167, 59165, 0, 60075 } },
    { { 0, 61896, 0, 0, 12743, 910, 12743, 12743, 64626, 12743 }, { 0, 3640, 0, 0, 52793, 910, 52793, 52793, 64626, 52793 } },
};

// The nodes of the fingers that BodyHand turns, by value 3 to 9 of a shape (code at 0x0C0D8DA4 and 0x0C0D8EB8): the low
// 16 bits of their ID, the axis, and the value before whose node the game searches it (-1: from the hand); the second
// node of the thumb takes the angle of the first one (the game searches 0x1A after 0x28 for the hand 0xFFBE too)
typedef struct {
    uint16_t    id[2];      // For the hands 0xFFBE (side 0) and 0xFFBF (side 1)
    int8_t      axis;
    int8_t      from;
} ShapeNode;

#define SHAPE_FINGERS   8
#define SHAPE_ANGLES    (SHAPE_FINGERS + 3) // And those of the hand itself, around X, Y and Z

static const ShapeNode g_shapeNodes[SHAPE_FINGERS] = {
    { { 0x28, 0x19 }, 2, -1 }, { { 0x1A, 0x1A }, 2, 0 }, { { 0x2B, 0x1C }, 1, -1 }, { { 0x2B, 0x1C }, 2, -1 },
    { { 0x2C, 0x1D }, 1, 2 }, { { 0x2E, 0x1F }, 1, -1 }, { { 0x2E, 0x1F }, 2, -1 }, { { 0x2F, 0x20 }, 1, 5 },
};
// The value of the shape of each node of g_shapeNodes, then of the angles of the hand
static const int g_shapeValues[SHAPE_ANGLES] = { 3, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2 };

static bool UnderNode(const MT5Mesh* mesh, int32_t node, int32_t ancestor) {
    for (int32_t n = node; n >= 0 && (uint32_t)n < mesh->nodeCount; n = mesh->nodes[n].parent) {
        if (n == ancestor)
            return true;
    }
    return ancestor < 0;
}

// The node of an ID as the game searches it from a node (code at 0x0C0924A0): the node, its children and its next
// siblings with theirs, in the order of the file. -1 if none
static int32_t FindFrom(const MT5Mesh* mesh, int32_t start, uint16_t id) {
    if (start < 0)
        return -1;
    int32_t parent = mesh->nodes[start].parent;
    for (uint32_t n = (uint32_t)start; n < mesh->nodeCount; n++) {
        if (n != (uint32_t)start && !UnderNode(mesh, (int32_t)n, parent))
            break;
        if ((uint16_t)mesh->nodes[n].id == id)
            return (int32_t)n;
    }
    return -1;
}

// The angles of a hand and of its fingers at a frame by a call of BodyHand or BodyHandPose, from those at its call
static void CallShape(const SCNCutscene_Hand* call, uint32_t side, const float from[SHAPE_ANGLES], float frame,
    float values[SHAPE_ANGLES]) {
    float elapsed = frame - (float)call->frame + (float)call->before;
    const int32_t* shape = call->function == SCNGAME_BODY_HAND_POSE ? call->pose[0] : g_bodyShapes[call->motion][side == 0 ? 1 : 0];
    for (int k = 0; k < SHAPE_ANGLES; k++) {
        int32_t target = (int16_t)shape[g_shapeValues[k]];
        int32_t start = (int16_t)lroundf(from[k]);
        if (call->frames < 2 || elapsed >= (float)call->frames) {
            values[k] = (float)target;
            continue;
        }
        float step = (float)((target - start) / call->frames), steps = (float)(call->frames - 1);
        values[k] = elapsed < steps ? (float)start + step * elapsed :
            Lerp((float)start + step * steps, (float)target, elapsed - steps);
    }
}

// The angles (0x10000 = 360 degrees) of a hand of the body and of its fingers at a frame: those of the model, or the shape
// of the last BodyHand or BodyHandPose for the hand, reached in its frames from the values at its call by a step of (shape - values) /
// frames each frame, then the shape at the last one (code at 0x0C0D9088 and 0x0C0D92E8). The calls are followed in
// their order, each one from where the previous one left the fingers at its frame
static void ShapeAt(CutscenePlayer* player, const MT5Mesh* mesh, const int32_t nodes[SHAPE_FINGERS], int32_t hand, uint32_t idValue,
    uint32_t side, float frame, float values[SHAPE_ANGLES]) {
    const SCNCutscene* program = &player->program;
    float from[SHAPE_ANGLES];
    for (int k = 0; k < SHAPE_ANGLES; k++) {
        int32_t node = k < SHAPE_FINGERS ? nodes[k] : hand;
        int axis = k < SHAPE_FINGERS ? g_shapeNodes[k].axis : k - SHAPE_FINGERS;
        from[k] = node >= 0 ? (&mesh->nodes[node].rotation.x)[axis] * 65536.0f / 360.0f : 0.0f;
    }
    const SCNCutscene_Hand* last = NULL;
    for (uint32_t i = 0; i < program->handCount && (float)program->hands[i].frame <= frame; i++) {
        const SCNCutscene_Hand* call = &program->hands[i];
        if ((call->function != SCNGAME_BODY_HAND && call->function != SCNGAME_BODY_HAND_POSE) || call->character != idValue ||
            call->side != side)
            continue;
        if (last != NULL) {
            float at[SHAPE_ANGLES];
            CallShape(last, side, from, (float)call->frame, at);
            memcpy(from, at, sizeof(at));
        }
        last = call;
    }
    if (last != NULL)
        CallShape(last, side, from, frame, values);
    else
        memcpy(values, from, sizeof(from));
}

// Turns the fingers of the hands of the body as BodyHand and BodyHandPose shape them, and keeps their angles at rest in
// saved, and the angles of the hands in the model
static void ShapeHands(CutscenePlayer* player, uint32_t index, CutscenePlayer_Model* model, float saved[2][SHAPE_FINGERS]) {
    MT5Mesh* mesh = &model->model.mesh;
    uint32_t idValue = player->sequence.characters[index].idValue;
    float frame = CutscenePlayer_ProgramTime(player);
    for (int side = 0; side < 2; side++) {
        int32_t nodes[SHAPE_FINGERS];
        for (int k = 0; k < SHAPE_FINGERS; k++) {
            int8_t from = g_shapeNodes[k].from;
            nodes[k] = FindFrom(mesh, from < 0 ? model->bodyNodes.arms[side][3] : nodes[from], g_shapeNodes[k].id[side]);
            saved[side][k] = nodes[k] >= 0 ? (&mesh->nodes[nodes[k]].rotation.x)[g_shapeNodes[k].axis] : 0.0f;
        }
        float values[SHAPE_ANGLES];
        ShapeAt(player, mesh, nodes, model->bodyNodes.arms[side][3], idValue, (uint32_t)side, frame, values);
        for (int k = 0; k < SHAPE_FINGERS; k++) {
            if (nodes[k] >= 0)
                (&mesh->nodes[nodes[k]].rotation.x)[g_shapeNodes[k].axis] = values[k] * 360.0f / 65536.0f;
        }
        memcpy(model->handAngles[side], &values[SHAPE_FINGERS], sizeof(model->handAngles[side]));
    }
}

// Puts the fingers back to rest
static void UnshapeHands(CutscenePlayer_Model* model, const float saved[2][SHAPE_FINGERS]) {
    MT5Mesh* mesh = &model->model.mesh;
    for (int side = 0; side < 2; side++) {
        int32_t nodes[SHAPE_FINGERS];
        for (int k = 0; k < SHAPE_FINGERS; k++) {
            int8_t from = g_shapeNodes[k].from;
            nodes[k] = FindFrom(mesh, from < 0 ? model->bodyNodes.arms[side][3] : nodes[from], g_shapeNodes[k].id[side]);
        }
        for (int k = SHAPE_FINGERS; k-- > 0;) {
            if (nodes[k] >= 0)
                (&mesh->nodes[nodes[k]].rotation.x)[g_shapeNodes[k].axis] = saved[side][k];
        }
    }
}

// The bones of the skeleton of the game for the hands that Reach moves, by arm of the body
static const uint32_t g_reachBones[2] = { 11, 17 };

// The points of the map that the program gives to the hands of a character, in its space when a motion poses it: a node
// of another character in its pose of the frame, moved by the vector of the call (the program reads where the hand of
// Lan Di is, every frame of the cutscene 7 of scene/01/op00, and puts the hands of Ryo on his forearm)
static bool ProgramReach(CutscenePlayer* player, uint32_t index, MT5Pose_Reach* reach) {
    static int depth;
    const AUTH_Character* character = &player->sequence.characters[index];
    uint32_t frame = CutscenePlayer_ProgramFrame(player);
    bool any = false;
    memset(reach, 0, sizeof(*reach));
    for (int side = 0; side < 2 && depth == 0; side++) {
        const SCNCutscene_Reach* call = SCNCutscene_ReachAt(&player->program, character->idValue, g_reachBones[side], frame);
        if (call == NULL)
            continue;
        Vector3 point = { call->position[0], call->position[1], call->position[2] };
        if (call->source != 0) {
            int source = -1;
            for (uint32_t i = 0; i < player->sequence.characterCount && source < 0; i++) {
                if (player->sequence.characters[i].idValue == call->source && player->characterModels[i].model >= 0)
                    source = (int)i;
            }
            if (source < 0)
                continue;
            depth++;
            CutscenePose_PoseCharacter(player, (uint32_t)source);
            depth--;
            const CutscenePlayer_Model* model = &player->models[player->characterModels[source].model];
            int node = CutscenePose_BoneNode(model, (uint16_t)call->sourceNode);
            Matrix world = CutscenePose_CharacterTransform(player, (uint32_t)source);
            if (node >= 0)
                world = MatrixMultiply(CutscenePose_BodyWorld(player, (uint32_t)source)[node], world);
            point = Vector3Add(point, (Vector3) { world.m12, world.m13, world.m14 });
        }
        // The space of the character as it is placed when a motion poses it (not raised)
        Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], player->time);
        Vector3 rotation = CurvePoint(&character->curves[AUTH_CHARACTER_ROTATION_X], player->time);
        Matrix transform = Scene3D_PlaceTransform(0.0f, (const float[3]) { rotation.x, rotation.y, rotation.z },
            (const float[3]) { position.x, position.y, position.z });
        reach->on[side] = true;
        reach->targets[side] = Vector3Transform(point, MatrixInvert(transform));
        any = true;
    }
    return any;
}

// The motion that the program plays on a part of the body of a character at the current time (PartMotion, e.g. the hand
// of Ryo on the strap of his bag in scene/03/dxms, from the shoulder of the +Z side), looped. Returns false if none
static bool ProgramPartMotion(CutscenePlayer* player, uint32_t index, MT5Pose_Reach* reach) {
    float current, weight;
    const SCNCutscene_PartMotion* part = SCNCutscene_PartMotionAt(&player->program, player->sequence.characters[index].idValue,
        CutscenePlayer_ProgramTime(player), &current, &weight);
    if (part == NULL)
        return false;
    const MOTN_Motion* motion = CutsceneMotions_FindOfPart(player, part);
    if (motion == NULL || !MT5Pose_CanPose(motion))
        return false;
    float frames = (float)motion->frames;
    reach->partMotion = motion;
    reach->partFrame = frames > 0.0f ? fmodf(fmodf(current, frames) + frames, frames) : 0.0f;
    reach->partBone = part->bone;
    reach->partWeight = weight;
    return true;
}

// Puts the model of a character in the pose of the sampled motion that the program plays on it at the current time
// (ObjectMotion, e.g. the wings of the hawk of scene/01/op02). Returns false if none
static bool ObjectMotionPose(CutscenePlayer* player, uint32_t character, CutscenePlayer_Model* model) {
    float time = CutscenePlayer_ProgramTime(player);
    SCNCutscene_ObjectState state;
    if (!SCNCutscene_ObjectMotionAt(&player->program, character, (uint32_t)time, &state))
        return false;
    const MOTN_Motion* motion = CutsceneMotions_Find(player, state.motion);
    const MT5Mesh* mesh = &model->model.mesh;
    if (motion == NULL || !MT5Pose_CanPoseNodes(mesh, motion))
        return false;
    if (model->pose == NULL && (model->pose = malloc((mesh->nodeCount + 1) * sizeof(Matrix))) == NULL)
        return false;
    float current = SCNCutscene_ObjectFrame(&state, time, (float)motion->frames);
    return MT5Pose_ComputeNodes(mesh, motion, current, model->pose);
}

// Where the curves of a character take a point of its body at a time, coming from before it (side -1) or from after it
// (side 1), as the curves can jump there: extended from two times on that side, as the character can be moving fast (e.g.
// Lan Di on the ship in YARN of scene/03/mend, 0.46 m per frame: without it he moved 2.5 mm back and forth)
static Vector3 HipsAt(CutscenePlayer* player, uint32_t index, Vector3 hips, float time, float side) {
    float step = side * 0.01f / AUTH_FRAME_RATE;
    Vector3 near = Vector3Transform(hips, CurveTransform(player, index, time + step));
    Vector3 far = Vector3Transform(hips, CurveTransform(player, index, time + 2.0f * step));
    return Vector3Subtract(Vector3Scale(near, 2.0f), far);
}

// The motion that poses the body of a character at the current time
typedef struct {
    const MOTN_Motion*  motion;     // NULL if none
    float               frame;      // Of the motion
    uint32_t            start;      // The first frame of the cutscene drawn with it
    Vector3             worldShift; // Added to the pose, in the space of the map
    Vector3             shift;      // And in that of the character
} BodyMotion;

static BodyMotion MotionAt(CutscenePlayer* player, uint32_t index) {
    const AUTH_Character* character = &player->sequence.characters[index];
    const CutscenePlayer_Model* model = &player->models[player->characterModels[index].model];
    const AUTH_Command* command = model->body ? PoseCommand(player, character->idValue) : NULL;
    const MOTN_Motion* motion = command != NULL ? CutsceneMotions_FindOfCommand(player, command) : NULL;
    float frame = 0.0f;
    uint32_t begins = command != NULL ? command->frame : 0;
    Vector3 worldShift = Vector3Zero(), shift = Vector3Zero();
    if (motion != NULL) {
        // The frames of the arguments count from 1: the game plays the frames first - 1 to last - 1 of the motion, then
        // keeps the last one (code at 0x0C1547F6 of 1ST_READ.BIN). E.g. the walk 0x2DF of Ryo in the cutscene 5 of
        // scene/03/dxms, played from 1 to 36 every 36 frames: its frames 0 to 35, its frame 36 being the frame 0 again
        float first = fmaxf((float)Arg(command, 2) - 1.0f, 0.0f);
        float last = fminf((float)Arg(command, 3) - 1.0f, (float)motion->frames);
        // Before a command that follows at once, the frames drawn between the last frame and the next command (30 per
        // second in the files, 60 in the views) go on with the motion instead of stopping
        const AUTH_Command* next = NextPoseCommand(player, command);
        float end = next != NULL && (float)next->frame <= (float)command->frame + last - first + 1.0f ?
            fminf(last + 1.0f, (float)motion->frames) : last;
        frame = Clamp(first + player->time * AUTH_FRAME_RATE - command->frame, first, fmaxf(first, end));
        // A walk repeated by the commands, whose curves jump at each repeat by about what the hips go forward in it (e.g.
        // Ryo in the cutscenes 4 and 5 of scene/03/dxms: 1.6 cm more and 1 cm less): what the jump misses is spread over
        // the repeat before it, instead of a step of the hips at the jump. Not done by the game
        if (next != NULL && Arg(next, 1) == Arg(command, 1) && Arg(next, 2) == Arg(command, 2) &&
            Arg(next, 3) == Arg(command, 3) && Arg(next, 4) == Arg(command, 4) && next->frame > command->frame &&
            (float)next->frame == (float)command->frame + last - first + 1.0f && last + 1.0f <= (float)motion->frames) {
            float boundary = (float)next->frame / AUTH_FRAME_RATE;
            Vector3 going = HipsAt(player, index, MT5Pose_HipsPosition(motion, last + 1.0f), boundary, -1.0f);
            Vector3 repeated = HipsAt(player, index, MT5Pose_HipsPosition(motion, first), boundary, 1.0f);
            Vector3 missed = Vector3Subtract(repeated, going);
            float progress = Clamp((player->time * AUTH_FRAME_RATE - command->frame) / (float)(next->frame - command->frame), 0.0f, 1.0f);
            float jump = Vector3Length(missed);
            if (jump > 0.001f && jump < 0.1f)
                worldShift = Vector3Scale(missed, progress);
        }
    }
    // A motion that the program plays after the last one of the commands (e.g. the walk of the dog DOG_ in the
    // cutscene 5 of scene/03/dxms, which has no command), looped. The commands of a frame run after the program at it
    uint32_t played, start;
    float current;
    if (model->body && SCNCutscene_PlayMotionAt(&player->program, character->idValue, CutscenePlayer_ProgramTime(player),
        &played, &start, &current) && (command == NULL || start >= command->frame)) {
        const MOTN_Motion* programMotion = CutsceneMotions_Find(player, played);
        if (programMotion != NULL && programMotion->frames > 0) {
            motion = programMotion;
            begins = SCNCutscene_DrawnFrame(start);
            worldShift = Vector3Zero();
            float frames = (float)motion->frames;
            frame = fmodf(fmodf(current, frames) + frames, frames);
            // The program moves the character itself: without what the hips go forward in the loop, which would take it
            // back at every repeat (e.g. the dog, 0.65 m), keeping their sway
            Vector3 travel = Vector3Subtract(MT5Pose_HipsPosition(motion, frames), MT5Pose_HipsPosition(motion, 0.0f));
            shift = Vector3Scale(travel, -frame / frames);
        }
    }
    return (BodyMotion) { motion, frame, begins, worldShift, shift };
}

// When a motion starts, the game keeps the last pose of the one before and goes from it to the motion in 5 frames, 1/5 at
// the first one (code at 0x0C10D0CC, 0x0C10F610 and 0x0C109620 of 1ST_READ.BIN). It doesn't if the program says so
// (MotionFlags) nor at the cuts of the camera (0x0C155260). The pose before turns with the character, as it is in the
// map, and is moved so that its hips are over those of the motion: the curves often move the character at that frame by
// what the hips went forward in the motion before. The first motion of a cutscene starts from the pose of the character
// in the map, which isn't known
static void BlendStart(CutscenePlayer* player, uint32_t index, const BodyMotion* now, const MT5Pose_Reach* reach) {
    const AUTH_Character* character = &player->sequence.characters[index];
    CutscenePlayer_Model* model = &player->models[player->characterModels[index].model];
    const MT5Mesh* mesh = &model->model.mesh;
    float weight = (player->time * AUTH_FRAME_RATE - (float)now->start + 1.0f) / SCNCUTSCENE_BLEND_FRAMES;
    if (now->start == 0 || weight >= 0.999f || AUTH_IsCut(&player->sequence.camera[AUTH_CAMERA_X], now->start) ||
        !SCNCutscene_BlendsMotionsAt(&player->program, character->idValue, SCNCutscene_ProgramFrame(now->start)))
        return;
    float time = player->time;
    Matrix place = CurveTransform(player, index, time + 0.001f / AUTH_FRAME_RATE);
    player->time = (float)(now->start - 1) / AUTH_FRAME_RATE;
    BodyMotion before = MotionAt(player, index);
    Matrix placeBefore = CurveTransform(player, index, player->time + 0.001f / AUTH_FRAME_RATE);
    player->time = time;
    Matrix* from = before.motion != NULL ? malloc((mesh->nodeCount + 1) * sizeof(Matrix)) : NULL;
    MT5Pose_Reach own = { 0 };
    if (reach != NULL)
        own = *reach;
    own.on[0] = own.on[1] = false;
    if (from != NULL && MT5Pose_ComputeReaching(mesh, &model->bodyNodes, before.motion, before.frame, &own, from)) {
        Matrix change = MatrixMultiply(placeBefore, MatrixInvert(place));
        Vector3 hips = Vector3Transform(MT5Pose_HipsPosition(before.motion, before.frame), change);
        Vector3 apart = Vector3Subtract(MT5Pose_HipsPosition(now->motion, now->frame), hips);
        change = MatrixMultiply(change, MatrixTranslate(apart.x, 0.0f, apart.z));
        for (uint32_t i = 0; i < mesh->nodeCount; i++)
            from[i] = MatrixMultiply(from[i], change);
        MT5Pose_BlendFrom(mesh, &model->bodyNodes, now->motion, from, fmaxf(weight, 0.0f), reach != NULL ? reach->on : NULL,
            model->pose);
    }
    free(from);
}

void CutscenePose_ComputeBody(CutscenePlayer* player, uint32_t index) {
    const AUTH_Character* character = &player->sequence.characters[index];
    CutscenePlayer_Model* model = &player->models[player->characterModels[index].model];
    model->clothPosed = false;
    // First, as it poses the character at other frames
    Vector3 look = Vector3Zero();
    bool looking = model->body && CutsceneLookAt_Direction(player, index, &look);
    float twists[2];
    bool twisted = model->body && CutsceneArms_Twist(player, index, twists);
    BodyMotion body = MotionAt(player, index);
    const MOTN_Motion* motion = body.motion;
    Vector3 shift = body.shift;
    model->motionType = motion != NULL ? motion->type : 0;
    MT5Pose_Reach reach;
    bool reaching = motion != NULL && ProgramReach(player, index, &reach);
    reaching = (motion != NULL && model->body && ProgramPartMotion(player, index, &reach)) || reaching;
    if (motion != NULL && looking) {
        reach.looks = true;
        reach.look = look;
        reaching = true;
    }
    float saved[2][SHAPE_FINGERS];
    memset(model->handAngles, 0, sizeof(model->handAngles));
    if (motion != NULL && model->body)
        ShapeHands(player, index, model, saved);
    model->posed = motion != NULL && model->pose != NULL && MT5Pose_ComputeReaching(&model->model.mesh, &model->bodyNodes,
        motion, body.frame, reaching ? &reach : NULL, model->pose);
    if (model->posed)
        BlendStart(player, index, &body, reaching ? &reach : NULL);
    for (int side = 0; side < 2 && model->posed && twisted; side++)
        MT5Pose_TurnUpperArm(&model->model.mesh, &model->bodyNodes, side, -twists[side], model->pose);
    if (motion != NULL && model->body)
        UnshapeHands(model, saved);
    if (model->posed && Vector3Length(body.worldShift) > 0.0f) {
        // From the world to the space of the character
        Matrix inverse = MatrixInvert(CutscenePose_CharacterTransform(player, index));
        shift = Vector3Subtract(Vector3Transform(body.worldShift, inverse), Vector3Transform(Vector3Zero(), inverse));
    }
    if (model->posed && Vector3Length(shift) > 0.0f) {
        for (uint32_t i = 0; i < model->model.mesh.nodeCount; i++) {
            model->pose[i].m12 += shift.x;
            model->pose[i].m13 += shift.y;
            model->pose[i].m14 += shift.z;
        }
    }
    if (motion == NULL)
        model->posed = ObjectMotionPose(player, character->idValue, model);
    model->programPosed = !model->posed && (ProgramPose(player, character->idValue, model) ||
        CutscenePhone_Pose(player, character->idValue, CutscenePose_CharacterTransform(player, index), model));
}

// Turns the hands of a posed body and their fingers by the angles of their nodes, as the game does when it draws them,
// after the matrix that the motion gives to the node (code at 0x0C0DF2B4 of 1ST_READ.BIN; the detailed hands don't turn).
// Returns the pose before, to put back (what is attached to the hand doesn't turn), or NULL if they don't turn
static Matrix* TurnHands(CutscenePlayer_Model* model) {
    const MT5Mesh* mesh = &model->model.mesh;
    Matrix* before = NULL;
    for (int side = 0; side < 2 && model->posed; side++) {
        const float* angles = model->handAngles[side];
        int32_t hand = model->bodyNodes.arms[side][3];
        if (hand < 0 || (angles[0] == 0.0f && angles[1] == 0.0f && angles[2] == 0.0f))
            continue;
        if (before == NULL) {
            before = malloc(mesh->nodeCount * sizeof(Matrix));
            if (before == NULL)
                return NULL;
            memcpy(before, model->pose, mesh->nodeCount * sizeof(Matrix));
        }
        const float units = 2.0f * PI / 65536.0f;
        Matrix turn = MatrixMultiply(MatrixMultiply(MatrixRotateX(angles[0] * units), MatrixRotateY(angles[1] * units)),
            MatrixRotateZ(angles[2] * units));
        Matrix change = MatrixMultiply(MatrixMultiply(MatrixInvert(before[hand]), turn), before[hand]);
        for (uint32_t n = (uint32_t)hand; n < mesh->nodeCount; n++) {
            if (UnderNode(mesh, (int32_t)n, hand))
                model->pose[n] = MatrixMultiply(before[n], change);
        }
    }
    return before;
}

void CutscenePose_PoseCharacter(CutscenePlayer* player, uint32_t index) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[index].model];
    CutscenePose_ComputeBody(player, index);
    // The hair and the clothes at the frame, simulated from the start of the cutscene
    const MT5Mesh_Replaced* replaced = NULL;
    uint32_t replacedCount = CutsceneCloth_Pose(player, index, &replaced);
    replacedCount = CutsceneFaces_Jaw(player, index, &replaced, replacedCount);
    const bool* hidden = CutsceneHands_HiddenNodes(player, index, CutsceneFaces_HiddenNodes(player, index));
    Matrix* before = TurnHands(model);
    if (hidden != NULL || replacedCount > 0 || model->clothPosed)
        MT5Render_PoseWith(&model->model, CutscenePose_BodyWorld(player, index),
            &(MT5Mesh_PoseOptions) { hidden, 0, 0, NULL, replacedCount, replaced });
    else if (!model->programPosed)
        MT5Render_Pose(&model->model, model->posed ? model->pose : NULL);
    if (before != NULL)
        memcpy(model->pose, before, model->model.mesh.nodeCount * sizeof(Matrix));
    free(before);
}

const Matrix* CutscenePose_BodyWorld(CutscenePlayer* player, uint32_t index) {
    const CutscenePlayer_Model* model = &player->models[player->characterModels[index].model];
    return model->posed || model->programPosed || model->clothPosed ? model->pose : model->model.mesh.pose;
}

// As the nodes of the models: rotation around X, Y and Z, and translation, at the current time. The models of the persons
// are raised to stand at their position, unless a motion poses them, with the feet on the floor
// A transform with the scale that the program gives to the character at the current frame (CharacterScale), in the space
// of its model (e.g. the bolts of the cutscene 24 of scene/01/op00)
static Matrix ProgramScale(CutscenePlayer* player, uint32_t idValue, Matrix transform) {
    float scale[3];
    if (!SCNCutscene_ScaleAt(&player->program, idValue, CutscenePlayer_ProgramFrame(player), scale))
        return transform;
    return MatrixMultiply(MatrixScale(scale[0], scale[1], scale[2]), transform);
}

// Where its curves place it, or while the program attaches it to another character, at the node of that character (e.g.
// the cup COP_ in the hand of Yamagishi in the cutscene 4 of scene/01/d000)
Matrix CutscenePose_CharacterTransform(CutscenePlayer* player, uint32_t index) {
    const AUTH_Character* character = &player->sequence.characters[index];
    const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player->program, character->idValue, CutscenePlayer_ProgramFrame(player));
    Matrix attached;
    if (attach != NULL && attach->parent != 0 && attach->parent != character->idValue &&
        AttachedTransform(player, attach, CutscenePlayer_Frame(player), &attached))
        return attached;
    // At the frame that the commands take (CutscenePlayer_Frame): the time added up frame after frame can end just before
    // the frame of a jump of the curves, which then would come a frame drawn after the motion command of the same frame
    // (e.g. Ryo 0.66 m back for a frame at the repeats of his walk in the cutscene 4 of scene/03/dxms)
    return CurveTransform(player, index, player->time + 0.001f / AUTH_FRAME_RATE);
}

Vector3 CutscenePose_CurvePosition(CutscenePlayer* player, uint32_t index, uint32_t frame) {
    return CurvePoint(&player->sequence.characters[index].curves[AUTH_CHARACTER_X], (frame + 0.001f) / AUTH_FRAME_RATE);
}

// Where the curves of a character place it at a time
static Matrix CurveTransform(CutscenePlayer* player, uint32_t index, float time) {
    const AUTH_Character* character = &player->sequence.characters[index];
    const CutscenePlayer_CharacterModel* characterModel = &player->characterModels[index];
    const CutscenePlayer_Model* model = &player->models[characterModel->model];
    Vector3 position = CurvePoint(&character->curves[AUTH_CHARACTER_X], time);
    Vector3 rotation = CurvePoint(&character->curves[AUTH_CHARACTER_ROTATION_X], time);
    return ProgramScale(player, character->idValue, Scene3D_PlaceTransform(characterModel->human && !model->posed ? model->lift : 0.0f,
        (const float[3]) { rotation.x, rotation.y, rotation.z }, (const float[3]) { position.x, position.y, position.z }));
}

// Height of the top of a character above its position: of its model, or of the cylinder
float CutscenePose_CharacterHeight(CutscenePlayer* player, uint32_t index) {
    const CutscenePlayer_CharacterModel* characterModel = &player->characterModels[index];
    if (characterModel->model < 0)
        return SCENE3D_CHARACTER_HEIGHT;
    const CutscenePlayer_Model* model = &player->models[characterModel->model];
    return model->top + (characterModel->human ? model->lift : 0.0f);
}

// The position and the angles of a character placed by the program at a frame of it: those of its script, changed by the calls
// up to the frame. Returns false if none places it yet
static bool PlacedAt(CutscenePlayer* player, const CutscenePlayer_Placed* placed, uint32_t frame, float position[3], float angle[3]) {
    memcpy(position, placed->position, sizeof(placed->position));
    memcpy(angle, placed->angle, sizeof(placed->angle));
    return SCNCutscene_PlaceAt(&player->program, placed->idValue, frame, position, angle);
}

bool CutscenePose_MapCharacterHidden(const CutscenePlayer* player, const CHRT_Character* character) {
    uint32_t idValue = 0;
    memcpy(&idValue, character->id, strlen(character->id) < 4 ? strlen(character->id) : 4);
    bool shown = !character->flags || character->display || !SCNCutscene_IsProp(&player->program, idValue);
    // Without the house, its furniture is hidden too: by the lists of the rooms, which the emulation doesn't follow. What a
    // cutscene played before left shown (e.g. the quilt FUT1 of the wake-up scene) isn't there either
    bool freed = player->program.mapFreed, before = false;
    if (freed)
        shown = false;
    SCNCutscene_ShownAt(&player->program, idValue, CutscenePlayer_ProgramFrame(player), &shown);
    if (freed && shown && SCNCutscene_ShownAt(&player->program, idValue, 0, &before) && before)
        shown = false;
    return !shown;
}

// Placed or attached by the program up to a frame of it, or a character whose nodes it moves (from the frame 0)
bool CutscenePose_PlacedDrawn(CutscenePlayer* player, const CutscenePlayer_Placed* placed, uint32_t frame) {
    float position[3], angle[3];
    return SCNCutscene_AttachAt(&player->program, placed->idValue, frame) != NULL || PlacedAt(player, placed, frame, position, angle) ||
        SCNCutscene_MovesCharacter(&player->program, placed->idValue);
}

// Puts the model of a character placed by the program in the pose that the program gives to its nodes at the current
// time (e.g. the flaps of the letter MALS of the cutscene 24 of scene/01/d000), or in the pose of the file
void CutscenePose_PosePlaced(CutscenePlayer* player, const CutscenePlayer_Placed* placed) {
    CutscenePlayer_Model* model = &player->models[placed->model];
    model->posed = false;
    Matrix transform;
    model->programPosed = ProgramPose(player, placed->idValue, model) || (CutscenePose_ProgramTransform(player, placed, &transform) &&
        CutscenePhone_Pose(player, placed->idValue, transform, model));
    if (!model->programPosed)
        MT5Render_Pose(&model->model, NULL);
}

// The node of a body to which a bone of the skeleton of the game is attached (SCNCutscene_Attach.node): the bones of the
// skeletons of the persons, from the hips (bone 0), are the torso (1 to 3), the head (4 to 6), the arms of the −Z side
// (7 to 12: the shoulder, two of the upper arm, the forearm and two of the hand) and +Z side (13 to 18), the pelvis (19 to
// 21) and the legs (22 to 28 of the −Z side, 29 to 35: three of the thigh, the shin and three of the foot), so the bones 11
// and 12 are the left hand (0xFFBE) and 17 and 18 the right hand (0xFFBF), and the torso (0x01) for 1 to 3 (e.g. the bag
// ABAG on the back of Ryo, bone 2, in scene/03/dxms). -1 for the others, and for the models that aren't bodies: the
// character itself
int CutscenePose_BoneNode(const CutscenePlayer_Model* model, uint16_t bone) {
    if (!model->body)
        return -1;
    if (bone >= 1 && bone <= 3)
        return model->bodyNodes.torso;
    if (bone >= 4 && bone <= 6)
        return model->bodyNodes.head;
    static const uint8_t arm[6] = { 0, 1, 1, 2, 3, 3 }, leg[7] = { 0, 0, 0, 1, 2, 2, 2 };
    if (bone >= 7 && bone <= 18)
        return model->bodyNodes.arms[(bone - 7) / 6][arm[(bone - 7) % 6]];
    if (bone >= 19 && bone <= 21)
        return model->bodyNodes.pelvis;
    if (bone >= 22 && bone <= 35)
        return model->bodyNodes.legs[bone < 29 ? 1 : 0][leg[(bone - 22) % 7]];
    return -1;
}

// As the nodes of the models: rotation around X, Y and Z, then the position
static Matrix LocalMatrix(const void* position, const int32_t angles[3]) {
    MT5Mesh_Node local = { 0 };
    local.scale = (Vector3) { 1.0f, 1.0f, 1.0f };
    memcpy(&local.position, position, sizeof(local.position));
    for (int v = 0; v < 3; v++)
        (&local.rotation.x)[v] = angles[v] * 360.0f / 65536.0f;
    return MT5Mesh_NodeMatrix(&local);
}

Matrix CutscenePose_AttachedPlace(const CutscenePlayer* player, const SCNCutscene_Attach* attach, uint32_t frame) {
    Matrix place = LocalMatrix(attach->position, attach->angles);
    const SCNCutscene_Grip* grip = SCNCutscene_GripAt(&player->program, attach->character, SCNCutscene_ProgramFrame(frame));
    return grip != NULL ? MatrixMultiply(MatrixInvert(LocalMatrix(grip->position, grip->angles)), place) : place;
}

// Where a character attached to a character of the cutscene is at a frame: the position and the angles of the call,
// relative to the node of the bone in the pose of that frame (as the nodes of the models: rotation around X, Y and Z,
// then the position). Returns false if the character it is attached to isn't drawn with a model
static bool AttachedTransform(CutscenePlayer* player, const SCNCutscene_Attach* attach, uint32_t frame, Matrix* transform) {
    int parent = -1;
    for (uint32_t i = 0; i < player->sequence.characterCount && parent < 0; i++) {
        if (player->sequence.characters[i].idValue == attach->parent)
            parent = (int)i;
    }
    if (parent < 0 || player->characterModels[parent].model < 0)
        return false;
    const CutscenePlayer_Model* model = &player->models[player->characterModels[parent].model];
    // The pose of the character at that frame, then back to the current time
    float time = player->time;
    bool other = frame != CutscenePlayer_Frame(player);
    uint32_t index = (uint32_t)(attach - player->program.attaches);
    if (other && index < player->program.attachCount) {
        if (player->detached == NULL) {
            player->detached = malloc(player->program.attachCount * sizeof(Matrix));
            player->detachedKnown = calloc(player->program.attachCount, sizeof(bool));
            if (player->detached == NULL || player->detachedKnown == NULL) {
                free(player->detached);
                free(player->detachedKnown);
                player->detached = NULL;
                player->detachedKnown = NULL;
            }
        }
        if (player->detachedKnown != NULL && player->detachedKnown[index]) {
            *transform = player->detached[index];
            return true;
        }
    }
    if (other)
        player->time = frame / AUTH_FRAME_RATE;
    if (other || !(player->characterDrawn != NULL && player->characterDrawn(player->drawnContext, (uint32_t)parent)))
        CutscenePose_PoseCharacter(player, (uint32_t)parent);
    int node = CutscenePose_BoneNode(model, attach->node);
    Matrix world = CutscenePose_CharacterTransform(player, (uint32_t)parent);
    if (node >= 0)
        world = MatrixMultiply(model->posed || model->programPosed ? model->pose[node] : model->model.mesh.pose[node], world);
    if (other) {
        player->time = time;
        CutscenePose_PoseCharacter(player, (uint32_t)parent);
    }
    *transform = MatrixMultiply(CutscenePose_AttachedPlace(player, attach, frame), world);
    if (other && player->detachedKnown != NULL && index < player->program.attachCount) {
        player->detached[index] = *transform;
        player->detachedKnown[index] = true;
    }
    return true;
}

// Where a character detached at a frame of the program is at a later one: where it was attached at that frame, moved by the calls that
// place it from that frame (as the game, which writes the position and the angles in the world into an attached character
// at each frame, and only stops at the Detach), e.g. the letter FUTO placed then detached from the hand of Ryo at the
// frame 1758 of seqdata4.bin of CHAIAUTH in scene/03/mend
static bool DetachedTransform(CutscenePlayer* player, const CutscenePlayer_Placed* placed, const SCNCutscene_Attach* attach,
    uint32_t detached, uint32_t frame, Matrix* transform) {
    // The frame of the cutscene with the same number is the last one drawn before the Detach
    if (!AttachedTransform(player, attach, detached, transform))
        return false;
    Matrix m = *transform;
    float position[3] = { m.m12, m.m13, m.m14 };
    // Angles around X, then Y, then Z (Scene3D_PlaceTransform) of the rotation, without the scale
    float scale[3] = { Vector3Length((Vector3) { m.m0, m.m1, m.m2 }), Vector3Length((Vector3) { m.m4, m.m5, m.m6 }),
        Vector3Length((Vector3) { m.m8, m.m9, m.m10 }) };
    float sinY = scale[0] > 0.0f ? -m.m2 / scale[0] : 0.0f;
    sinY = sinY < -1.0f ? -1.0f : sinY > 1.0f ? 1.0f : sinY;
    float angle[3] = { atan2f(m.m6 / scale[1], m.m10 / scale[2]) * RAD2DEG, asinf(sinY) * RAD2DEG,
        atan2f(m.m1, m.m0) * RAD2DEG };
    int moved = SCNCutscene_PlaceFrom(&player->program, placed->idValue, detached, frame, position, angle);
    if (moved == SCNCUTSCENE_PLACED_POSITION) {
        transform->m12 = position[0];
        transform->m13 = position[1];
        transform->m14 = position[2];
    } else if (moved != 0) {
        *transform = MatrixMultiply(MatrixScale(scale[0], scale[1], scale[2]), Scene3D_PlaceTransform(0.0f, angle, position));
    }
    return true;
}

// The transform of a character placed or attached by the program at the current frame: attached, where it is attached
// to; detached, where it was when it was detached; else where the calls place it, or where its script places it if the
// program only moves its nodes or shows it. Returns false if it isn't drawn yet
bool CutscenePose_ProgramTransform(CutscenePlayer* player, const CutscenePlayer_Placed* placed, Matrix* transform) {
    uint32_t frame = CutscenePlayer_ProgramFrame(player);
    const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player->program, placed->idValue, frame);
    if (attach != NULL && attach->parent != 0)
        return AttachedTransform(player, attach, CutscenePlayer_Frame(player), transform);
    const SCNCutscene_Attach* before = attach != NULL && attach->frame > 0 ?
        SCNCutscene_AttachAt(&player->program, placed->idValue, attach->frame - 1) : NULL;
    if (before != NULL && before->parent != 0)
        return DetachedTransform(player, placed, before, attach->frame, frame, transform);
    float position[3], angle[3];
    if (!PlacedAt(player, placed, frame, position, angle) && !placed->shownOnly &&
        !SCNCutscene_MovesCharacter(&player->program, placed->idValue))
        return false;
    *transform = PlacedTransform(player, placed, position, angle);
    return true;
}

// As the characters of the map: rotation around X, Y and Z, and translation. The models of the persons are raised to
// stand at their position
static Matrix PlacedTransform(CutscenePlayer* player, const CutscenePlayer_Placed* placed, const float position[3], const float angle[3]) {
    const CutscenePlayer_Model* model = &player->models[placed->model];
    return ProgramScale(player, placed->idValue, Scene3D_PlaceTransform(placed->human ? model->lift : 0.0f, angle, position));
}
