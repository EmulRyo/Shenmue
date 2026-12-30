// The detailed faces of the characters of a cutscene: the face model (_F) of a character replaces the head of its body,
// and its skin (FTBL) is posed with the poses of the TALK files: the expressions of the face commands, the shapes of the
// mouth of the lip-sync records of the voices, and blinking. The characters without a detailed face open and close the
// jaw of their body instead
#include "core/fileSystem.h"
#include "core/log.h"
#include "formats/sound/lipsync.h"
#include "cutscene/cutscenePlayer.h"

#define CUTSCENEFACES_FOLDER        "model/face"
#define CUTSCENEFACES_CHAIN         "talk_n00.bin"  // The sets s, m, b and ss, by the talk set of the FTBL files
#define CUTSCENEFACES_KC            "talk_kc.bin"   // The face KC1 (the game gives it its own set)
#define CUTSCENEFACES_MOUTH_AHEAD   5               // The game moves to the next shape of the lip-sync when its key is
                                                // fewer frames (1/30 s) away
#define CUTSCENEFACES_MOUTH_OPEN    4               // Frames to reach a shape of the mouth of the lip-sync
#define CUTSCENEFACES_MOUTH_CLOSE   8               // To reach the shape 0 (closed), and the rest after the last key
#define CUTSCENEFACES_MOUTH_POSES   8               // Poses of the mouth from the first of the expression: the 6 of the
                                                // lip-sync, and the mouths up to 7 of the changes of expression
#define CUTSCENEFACES_KEEP         INT32_MIN       // The mouth of a change of expression: unchanged
#define CUTSCENEFACES_BLINK_CLOSE   2               // Frames (1/30 s) to close the eyes, and to open them, when blinking
#define CUTSCENEFACES_BLINK_OPEN    4
#define CUTSCENEFACES_BLINK_MIN     60              // Frames between two blinks: 60 + 10 x (random & 3)
#define CUTSCENEFACES_BLINK_STEP    10
#define CUTSCENEFACES_EYELIDS_AUTO  3               // Frames of the transition of Eyelids mode 0
#define CUTSCENEFACES_RANDOM_SEED   1u              // The random numbers of the game at the start: unknown, they depend
                                                // on the play
#define CUTSCENEFACES_EYE_RIGHT     0x4D            // Nodes of the eyes of the face models
#define CUTSCENEFACES_EYE_LEFT      0x4E
#define CUTSCENEFACES_FRONT_FRAMES  16.0f           // Frames to turn the eyes back to the front (EyesLook mode 0)
#define CUTSCENEFACES_EYE_LIMIT     30.0f           // Degrees the eyes turn without FTBL file
#define CUTSCENEFACES_HEAD          0xFFBD          // Head of the bodies, and node of their spare jaws
#define CUTSCENEFACES_JAW           0xFFBC          // Jaw of the head of the bodies
#define CUTSCENEFACES_JAW_SHAPES    3               // The jaw of the head, the closed one and the open one

// The pose of the mouth within the expression for each shape of the lip-sync records (table at 0x0C26C708)
static const int32_t g_mouthPoses[] = { 0, 3, 2, 5, 4, 1 };

// The face that the game gives to some bodies, by the first three letters of their model (code at 0x0C0BBB60)
static const char* g_faceOfBody[][2] = {
    { "YKB", "YKB" }, { "YKC", "YKB" }, { "YKE", "YKB" }, { "YKD", "YKD" }, { "YKF", "YKD" },
    { "FUK", "FUK" }, { "FUB", "FUK" }, { "FUC", "FUC" }, { "FUD", "FUC" },
};

// Face model of a character: the one that the game gives to its body (also when the program changes it, whatever the
// script says), its Face command, or the face of the first three letters of its body, in the face folder of the scene.
// Returns false if there is none
static bool FacePath(CutscenePlayer* player, const char* face, const char* body, char* path, size_t size) {
    char name[16] = { 0 };
    if (body != NULL && strlen(GetFileName(body)) >= 3)
        snprintf(name, sizeof(name), "%.3s", GetFileName(body));
    const char* ofBody = NULL;
    for (size_t i = 0; i < sizeof(g_faceOfBody) / sizeof(g_faceOfBody[0]); i++) {
        if (Text_EqualsIgnoreCase(name, g_faceOfBody[i][0]))
            ofBody = g_faceOfBody[i][1];
    }
    if (ofBody != NULL)
        snprintf(name, sizeof(name), "%s", ofBody);
    else if (face != NULL && face[0] != '\0')
        snprintf(name, sizeof(name), "%.3s", face);
    if (name[0] == '\0' || player->sceneFolder[0] == '\0')
        return false;
    snprintf(path, size, "%s/%s/%s_f.mt5", player->sceneFolder, CUTSCENEFACES_FOLDER, Text_ToLower(name));
    return FS_FileExists(path);
}

static const TALK_Set* TalkSet(CutscenePlayer* player, const char* facePath, int32_t set) {
    bool kc = Text_EqualsIgnoreCase(Text_Part(GetFileName(facePath), 0, 3), "kc1");
    TALK_File** talk = &player->talks[kc ? 1 : 0];
    if (*talk == NULL)
        *talk = calloc(1, sizeof(TALK_File));
    TALK_File* file = *talk;
    if (file == NULL)
        return NULL;
    if (file->setCount == 0) {
        char path[CUTSCENEPLAYER_PATH_SIZE];
        snprintf(path, sizeof(path), "%s/%s/%s", player->sceneFolder, CUTSCENEFACES_FOLDER, kc ? CUTSCENEFACES_KC : CUTSCENEFACES_CHAIN);
        if (!FS_FileExists(path) || !TALK_Load(path, file))
            return NULL;
    }
    if (kc)
        set = 0;
    return set >= 0 && (uint32_t)set < file->setCount ? &file->sets[set] : NULL;
}

// The next child of the parent of a node, -1 if none (the nodes are in depth first order)
static int32_t NextSibling(const MT5_Model* model, int32_t node) {
    for (uint32_t i = (uint32_t)node + 1; i < model->nodeCount; i++) {
        if (model->nodes[i].parent == model->nodes[node].parent)
            return (int32_t)i;
        if (model->nodes[i].parent < model->nodes[node].parent)
            break;
    }
    return -1;
}

static bool IsJawShape(const MT5_Model* model, int32_t node, uint32_t vertexCount) {
    return node >= 0 && model->nodes[node].hasMesh && model->nodes[node].vertexCount >= vertexCount;
}

// The jaws of a body without a detailed face (code at 0x0C0AC918 and 0x0C0AC36C): the jaw of its head (0xFFBC under the
// node 0xFFBD of the skeleton), and the closed and the open ones, the first two children of the first other node 0xFFBD
// among the nodes under the root (e.g. KHI_L.chrm, Wang Guang Ji). The game moves the vertices of the jaw of the head to
// those of the other two, and keeps its normals
static void LoadJaws(CutscenePlayer* player, uint32_t character, const char* body, const IPAC_File* packed) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    CutscenePlayer_Face* result = &player->faces[character];
    MT5_Model source;
    if (!(packed != NULL ? MT5_LoadFromMemory(packed->data, packed->size, packed->filename, &source) : MT5_Load(body, &source)))
        return;
    int32_t head = model->bodyNodes.head, jaw = -1, spare = -1;
    for (uint32_t i = 0; i < source.nodeCount; i++) {
        uint32_t id = source.nodes[i].id & 0xFFFF;
        if (jaw < 0 && id == CUTSCENEFACES_JAW && source.nodes[i].parent == head && source.nodes[i].hasMesh)
            jaw = (int32_t)i;
        if (spare < 0 && id == CUTSCENEFACES_HEAD && source.nodes[i].parent == 0 && (int32_t)i != head)
            spare = (int32_t)i;
    }
    // Past the last child, the game takes the last one
    int32_t closed = spare >= 0 && (uint32_t)spare + 1 < source.nodeCount && source.nodes[spare + 1].parent == spare ? spare + 1 : -1;
    int32_t open = closed >= 0 ? NextSibling(&source, closed) : -1;
    open = open >= 0 ? open : closed;
    uint32_t count = jaw >= 0 ? source.nodes[jaw].vertexCount : 0;
    if (count > 0 && IsJawShape(&source, closed, count) && IsJawShape(&source, open, count)) {
        result->jawShapes = malloc(CUTSCENEFACES_JAW_SHAPES * count * 3 * sizeof(float));
        result->jawNormals = malloc(count * 3 * sizeof(float));
        result->jawPositions = malloc(count * 3 * sizeof(float));
        if (result->jawShapes != NULL && result->jawNormals != NULL && result->jawPositions != NULL) {
            const int32_t shapes[CUTSCENEFACES_JAW_SHAPES] = { jaw, closed, open };
            for (int s = 0; s < CUTSCENEFACES_JAW_SHAPES; s++) {
                for (uint32_t v = 0; v < count; v++)
                    memcpy(&result->jawShapes[(s * count + v) * 3], source.nodes[shapes[s]].vertices[v].position, 3 * sizeof(float));
            }
            for (uint32_t v = 0; v < count; v++)
                memcpy(&result->jawNormals[v * 3], source.nodes[jaw].vertices[v].normal, 3 * sizeof(float));
            result->jawCount = count;
            result->jaw = (uint32_t)jaw;
            Log_Debug("    jaws of the body: node %d, closed %d, open %d\n", jaw, closed, open);
        }
    }
    MT5_Free(&source);
}

bool CutsceneFaces_Load(CutscenePlayer* player, uint32_t character, const char* face, const char* body, const IPAC_File* packed) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    CutscenePlayer_Face* result = &player->faces[character];
    char path[CUTSCENEPLAYER_PATH_SIZE], skinPath[CUTSCENEPLAYER_PATH_SIZE];
    if (!model->body || model->bodyNodes.head < 0)
        return false;
    if (!FacePath(player, face, body, path, sizeof(path))) {
        LoadJaws(player, character, body, packed);
        return false;
    }
    snprintf(skinPath, sizeof(skinPath), "%.*s_ftbl.bin", (int)strlen(path) - 6, path);

    // The node of the body whose mesh the negative indices of the face use: the parent of the head
    MT5_Model source;
    if (!(packed != NULL ? MT5_LoadFromMemory(packed->data, packed->size, packed->filename, &source) : MT5_Load(body, &source)))
        return false;
    int32_t head = model->bodyNodes.head;
    int32_t neck = (uint32_t)head < source.nodeCount ? MT5_ParentMeshNode(&source, source.nodes[head].parent) : -1;
    bool loaded = neck >= 0 && MT5Render_LoadPart(path, &source.nodes[neck], &result->model);
    MT5_Free(&source);
    if (!loaded)
        return false;
    result->loaded = true;
    result->head = head;
    result->neck = neck;
    snprintf(result->name, sizeof(result->name), "%s", GetFileName(path));
    if (FS_FileExists(skinPath) && FTBL_Load(skinPath, &result->skin))
        result->set = TalkSet(player, path, result->skin.talkSet);
    uint32_t nodeCount = result->model.mesh.nodeCount;
    result->pose = malloc((nodeCount + 2) * sizeof(Matrix));
    result->hidden = calloc(model->model.mesh.nodeCount + 1, sizeof(bool));
    result->offsets = calloc(result->skin.vertexCount * 3 + 1, sizeof(float));
    if (result->pose == NULL || result->hidden == NULL || result->offsets == NULL) {
        CutsceneFaces_Free(player, character);
        return false;
    }
    // The game skips the meshes of the head (0xFFBD) and of the low detail jaw (0xFFBC), whose strips the lip-sync of
    // the bodies swaps, while the face is on (node callback 0x0C0ACC88); their children are still drawn
    const MT5Mesh* bodyMesh = &model->model.mesh;
    result->hidden[head] = true;
    for (uint32_t n = 0; n < bodyMesh->nodeCount; n++) {
        if ((bodyMesh->nodes[n].id & 0xFFFF) == 0xFFBC)
            result->hidden[n] = true;
    }
    Log_Debug("    face %s%s\n", result->name, result->set != NULL ? "" : " (not animated)");
    return true;
}

void CutsceneFaces_Free(CutscenePlayer* player, uint32_t character) {
    CutscenePlayer_Face* face = &player->faces[character];
    if (face->loaded)
        MT5Render_FreeModel(&face->model);
    FTBL_Free(&face->skin);
    free(face->pose);
    free(face->hidden);
    free(face->offsets);
    free(face->eyelidFrames);
    free(face->jawShapes);
    free(face->jawNormals);
    free(face->jawPositions);
    free(face->replaced);
    memset(face, 0, sizeof(*face));
}

const bool* CutsceneFaces_HiddenNodes(CutscenePlayer* player, uint32_t character) {
    return player->faces != NULL && player->faces[character].loaded ? player->faces[character].hidden : NULL;
}

// A change of the expression of a face, by the AUTH command 4 or the calls FaceExpression and FaceAnimation of the
// program of the map: the expression (poses 6 x expression of the TALK set) reached in a number of frames, and the
// pose of the mouth within it that the face keeps while it doesn't speak (-1 rest, CUTSCENEFACES_KEEP unchanged)
typedef struct {
    float   frame;
    int32_t expression;
    int32_t mouth;
    float   frames;
} CutsceneFaces_Change;

// The next event of the face of a character up to a frame, from the positions *c in the AUTH commands and *p in the
// calls of the program, in the order of the frames that they are drawn at (the calls first at the same frame): a change of expression, or a
// voice with lip-sync (*voice, NULL for a change). Returns false if there is no other one up to the frame
static bool NextEvent(CutscenePlayer* player, uint32_t idValue, float limit, uint32_t* c, uint32_t* p, CutsceneFaces_Change* change, const LIPSYNC_Record** voice) {
    const SCNCutscene* program = &player->program;
    for (;;) {
        const AUTH_Command* command = *c < player->sequence.commandCount ? &player->sequence.commands[*c] : NULL;
        const SCNCutscene_Face* call = *p < program->faceCount ? &program->faces[*p] : NULL;
        if (call == NULL && command == NULL)
            return false;
        uint32_t drawn = call != NULL ? SCNCutscene_DrawnFrame(call->frame) : 0;
        bool useCall = call != NULL && (command == NULL || drawn <= command->frame);
        float at = useCall ? (float)drawn : (float)command->frame;
        if (at > limit)
            return false;
        *change = (CutsceneFaces_Change) { at, 0, CUTSCENEFACES_KEEP, 1.0f };
        *voice = NULL;
        if (useCall) {
            (*p)++;
            if (call->character != idValue || (call->known & 7) != 7)
                continue;
            if (call->function == SCNGAME_EXPRESSION) {
                change->expression = (int32_t)call->values[0];
                change->mouth = (int32_t)call->values[1];
                change->frames = (float)(int32_t)call->values[2];
            }
            else if (call->function == SCNGAME_FACE && call->values[0] != 0) {
                change->expression = (int32_t)call->values[1];
                change->frames = (float)(int32_t)call->values[2];
            }
            else
                continue;
        }
        else {
            uint32_t index = (*c)++;
            if (command->opcode == AUTH_COMMAND_VOICE && Arg(command, 0) == idValue) {
                *voice = CutsceneSounds_LipSync(index);
                if (*voice == NULL)
                    continue;
                return true;
            }
            if (command->opcode != AUTH_COMMAND_EXPRESSION || Arg(command, 0) != idValue)
                continue;
            change->expression = (int32_t)Arg(command, 1);
            change->mouth = (int32_t)Arg(command, 2);
            change->frames = (float)(int32_t)Arg(command, 3);
        }
        change->frames = fmaxf(change->frames, 1.0f);
        return true;
    }
}

// The changes of the expression of a character up to a frame: the last one and the one before it. Each is expression
// 0 at frame 0 if there is none
static void ExpressionAt(CutscenePlayer* player, uint32_t idValue, float frame, CutsceneFaces_Change* last, CutsceneFaces_Change* before) {
    CutsceneFaces_Change none = { 0.0f, 0, -1, 1.0f }, change;
    const LIPSYNC_Record* voice;
    uint32_t c = 0, p = 0;
    *last = *before = none;
    while (NextEvent(player, idValue, frame, &c, &p, &change, &voice)) {
        if (voice == NULL) {
            *before = *last;
            *last = change;
        }
    }
}

static int32_t MouthPose(uint16_t shape) {
    return shape < sizeof(g_mouthPoses) / sizeof(g_mouthPoses[0]) ? g_mouthPoses[shape] : 0;
}

// Weights of the poses of the mouth within the expression: the mouth is their weighted sum
typedef float CutsceneFaces_Mouth[CUTSCENEFACES_MOUTH_POSES];

// The mouth of a character as the game moves it (CLIP component: start of a voice 0x0C0AC82A, its keys 0x0C0AC6FA,
// expression 0x0C0BC2F8, update 0x0C0ACBC4, blend 0x0C0902F8 and 0x0C0903EC), frame by frame (1/30 s). Each move goes
// from where the mouth is to a pose by equal steps over its frames, and a new move starts from where the previous one
// left the mouth, so the moves replaced early barely move it:
// - A change of expression with a mouth moves to that pose (-1: the rest) in the frames of the change. Some programs
//   call it at every frame, so that the mouth only gets 1/frames closer at each call.
// - A voice moves the mouth to the pose of each shape of its lip-sync in 4 frames (8 to the shape 0). Each key holds
//   half of its duration (1/60 s), with the carry of the game; the mouth starts to move to the next shape when its key
//   is fewer than 5 frames away, and moves to it again when it starts. After the last key it goes to the rest in 8.
enum { CUTSCENEFACES_STATE_NONE, CUTSCENEFACES_STATE_REST, CUTSCENEFACES_STATE_POSE, CUTSCENEFACES_STATE_DONE };

// The jaw of a body without a detailed face, moved with the mouth (code at 0x0C0AC9BE, 0x0C0AC4F2 and 0x0C0AC5F2): it
// only opens or closes. Each new pose of the mouth (state POSE) opens the jaw if it was closed and closes it if it was
// open, in 4 frames, or closes it in 8 for the pose 0; a pose is ignored while the jaw moves. The rest (state REST, or
// no voice) closes it in 8 frames, and then the jaw of the head is drawn again as it is in the file. The vertices go
// by equal steps from where they are to those of the closed or the open jaw
typedef struct {
    bool            held;           // Moved: the game keeps the vertices in one of its 3 slots
    bool            open;
    bool            done;           // The move is over
    int32_t         frames;
    int32_t         count;
    float           step[CUTSCENEFACES_JAW_SHAPES];
    float           value[CUTSCENEFACES_JAW_SHAPES]; // Weights of the jaw of the head, of the closed one and of the open one
} CutsceneFaces_Jaws;

typedef struct {
    const LIPSYNC_Record* record;   // Of the voice, NULL if it isn't speaking
    int32_t         state;          // CUTSCENEFACES_STATE_*: the last move of the frame, for the jaws
    CutsceneFaces_Jaws jaws;
    uint32_t        key;
    int32_t         counter;        // Frames left in the key
    int32_t         carry;
    bool            ahead;          // Moving to the next key already
    bool            moved;          // A new move in this frame
    int32_t         target;         // Pose
    int32_t         frames;         // Of the move
    int32_t         count;          // Frames of the move done
    CutsceneFaces_Mouth step;
    CutsceneFaces_Mouth value;
} CutsceneFaces_Clip;

// A move of the mouth to a pose, or to the rest if pose is negative
static void ClipMove(CutsceneFaces_Clip* s, int32_t pose, int32_t frames) {
    s->target = pose < 0 ? 0 : pose < CUTSCENEFACES_MOUTH_POSES ? pose : CUTSCENEFACES_MOUTH_POSES - 1;
    s->frames = frames < 1 ? 1 : frames;
    s->moved = true;
    s->state = pose < 0 ? CUTSCENEFACES_STATE_REST : CUTSCENEFACES_STATE_POSE;
}

static void ClipShape(CutsceneFaces_Clip* s, uint16_t shape) {
    shape = shape > 5 ? 0 : shape;
    ClipMove(s, MouthPose(shape), shape == 0 ? CUTSCENEFACES_MOUTH_CLOSE : CUTSCENEFACES_MOUTH_OPEN);
}

// Goes to the key s->key of the voice, or to the rest after the last one
static void ClipKey(CutsceneFaces_Clip* s) {
    if (s->key >= s->record->keyCount) {
        s->record = NULL;
        ClipMove(s, -1, CUTSCENEFACES_MOUTH_CLOSE);
        return;
    }
    int32_t duration = (int16_t)s->record->keys[s->key].duration, sum = s->carry + duration;
    ClipShape(s, s->record->keys[s->key].mouth);
    s->counter = sum / 2 < 1 ? 1 : sum / 2;
    s->carry = duration - s->counter * 2;
    s->ahead = false;
}

// An event of a frame: a change of expression, or the start of a voice
static void ClipEvent(CutsceneFaces_Clip* s, const CutsceneFaces_Change* change, const LIPSYNC_Record* voice) {
    if (voice != NULL) {
        s->record = voice;
        s->key = 0;
        s->carry = 0;
        ClipKey(s);
        s->frames = CUTSCENEFACES_MOUTH_OPEN;
    }
    else if (change->mouth != CUTSCENEFACES_KEEP)
        ClipMove(s, change->mouth, (int32_t)change->frames);
}

// The jaw goes to the closed or the open one in a number of frames, from the jaw of the head if it wasn't moved
static void JawMove(CutsceneFaces_Jaws* j, bool open, int32_t frames) {
    j->open = open;
    j->frames = frames;
    j->count = 0;
    j->done = false;
    if (!j->held) {
        j->held = true;
        memset(j->value, 0, sizeof(j->value));
        j->value[0] = 1.0f;
    }
    for (int i = 0; i < CUTSCENEFACES_JAW_SHAPES; i++)
        j->step[i] = ((i == (open ? 2 : 1) ? 1.0f : 0.0f) - j->value[i]) / (float)frames;
}

// A frame of the move: a step, or the closed or the open jaw at its last frame. Returns true if the move is over
static bool JawStep(CutsceneFaces_Jaws* j) {
    if (++j->count < j->frames) {
        for (int i = 0; i < CUTSCENEFACES_JAW_SHAPES; i++)
            j->value[i] += j->step[i];
        return false;
    }
    for (int i = 0; i < CUTSCENEFACES_JAW_SHAPES; i++)
        j->value[i] = i == (j->open ? 2 : 1) ? 1.0f : 0.0f;
    return true;
}

// A frame of the jaws, after the keys of the voice
static void JawFrame(CutsceneFaces_Clip* s) {
    CutsceneFaces_Jaws* j = &s->jaws;
    int32_t state = s->state;
    s->state = state == CUTSCENEFACES_STATE_NONE ? state : CUTSCENEFACES_STATE_DONE;
    if (state == CUTSCENEFACES_STATE_REST && j->open)
        JawMove(j, false, CUTSCENEFACES_MOUTH_CLOSE);
    else if (state == CUTSCENEFACES_STATE_POSE && j->done) {
        bool closing = s->target == g_mouthPoses[0];
        JawMove(j, closing ? false : !j->open, closing ? CUTSCENEFACES_MOUTH_CLOSE : CUTSCENEFACES_MOUTH_OPEN);
    }
    if (!j->held)
        return;
    if (!j->done)
        j->done = JawStep(j);
    if (s->record == NULL) {
        if (j->open)
            JawMove(j, false, CUTSCENEFACES_MOUTH_CLOSE);
        else if (j->done)
            j->held = false;
    }
}

// The end of a frame, after its events: the keys of the voice, then the blend
static void ClipFrame(CutsceneFaces_Clip* s) {
    if (s->record != NULL) {
        if (--s->counter < 1) {
            s->key++;
            ClipKey(s);
        }
        else if (s->counter < CUTSCENEFACES_MOUTH_AHEAD && !s->ahead && s->key + 1 < s->record->keyCount) {
            s->ahead = true;
            ClipShape(s, s->record->keys[s->key + 1].mouth);
        }
    }
    if (s->moved) {
        s->moved = false;
        s->count = 0;
        for (int p = 0; p < CUTSCENEFACES_MOUTH_POSES; p++)
            s->step[p] = ((p == s->target ? 1.0f : 0.0f) - s->value[p]) / (float)s->frames;
    }
    if (s->count < s->frames) {
        s->count++;
        for (int p = 0; p < CUTSCENEFACES_MOUTH_POSES; p++)
            s->value[p] = s->count < s->frames ? s->value[p] + s->step[p] : p == s->target ? 1.0f : 0.0f;
    }
    JawFrame(s);
}

// The weights of the jaws while they are moved, the jaw of the head alone otherwise
static void JawWeights(const CutsceneFaces_Jaws* j, float weights[CUTSCENEFACES_JAW_SHAPES]) {
    for (int i = 0; i < CUTSCENEFACES_JAW_SHAPES; i++)
        weights[i] = j->held ? j->value[i] : i == 0 ? 1.0f : 0.0f;
}

// The mouth of a character at a frame, between two frames of the game: from the rest at the start of the cutscene,
// moved by all the events up to it. Also the weights of the jaws of its body (jaw, NULL if not needed)
static void MouthAt(CutscenePlayer* player, uint32_t idValue, float frame, CutsceneFaces_Mouth mouth, float* jaw) {
    CutsceneFaces_Clip s = { 0 };
    s.value[0] = 1.0f;
    s.jaws.done = true;
    CutsceneFaces_Change change;
    const LIPSYNC_Record* voice;
    uint32_t c = 0, p = 0;
    int32_t whole = (int32_t)floorf(frame);
    float jawBefore[CUTSCENEFACES_JAW_SHAPES], jawAfter[CUTSCENEFACES_JAW_SHAPES];
    bool pending = NextEvent(player, idValue, (float)(whole + 1), &c, &p, &change, &voice);
    for (int32_t f = 0; f <= whole + 1; f++) {
        if (f == whole + 1) {
            memcpy(mouth, s.value, sizeof(s.value));
            JawWeights(&s.jaws, jawBefore);
        }
        while (pending && change.frame <= (float)f) {
            ClipEvent(&s, &change, voice);
            pending = NextEvent(player, idValue, (float)(whole + 1), &c, &p, &change, &voice);
        }
        ClipFrame(&s);
    }
    float t = frame - (float)whole;
    for (int i = 0; i < CUTSCENEFACES_MOUTH_POSES; i++)
        mouth[i] += (s.value[i] - mouth[i]) * t;
    JawWeights(&s.jaws, jawAfter);
    for (int i = 0; jaw != NULL && i < CUTSCENEFACES_JAW_SHAPES; i++)
        jaw[i] = jawBefore[i] + (jawAfter[i] - jawBefore[i]) * t;
}

// The eyelids of a face as the game moves them (at 0x44 of its FACE component; code at 0x0C0BBB60, 0x0C0BC38A and
// 0x0C0903EC): blinking by itself, closed or opened by Eyelids, held while the face is frozen
typedef struct {
    int32_t mode;       // Of Eyelids; 4 or 5 once a mode 1 to 3 is applied: the eyes stay as they are
    int32_t transition; // CUTSCENEFACES_TRANSITION_*
    bool    closed;     // Where the eyes go
    int32_t lock;       // Argument 3 of Eyelids: at 2 or more the eyes go only 1/lock of the way to where they go,
                        // and stay there after the transition
    int32_t counter;    // Frames since the last blink, up to interval
    int32_t interval;
    int32_t frames;     // Of the transition
    int32_t step;
    float   from;
    float   to;
    float   value;      // 0 open, 1 closed
    bool    frozen;
} CutsceneFaces_Eyelids;

enum { CUTSCENEFACES_TRANSITION_NONE, CUTSCENEFACES_TRANSITION_START, CUTSCENEFACES_TRANSITION_RUNNING, CUTSCENEFACES_TRANSITION_LOCKED };

static int32_t BlinkInterval(uint32_t* random) {
    return CUTSCENEFACES_BLINK_MIN + CUTSCENEFACES_BLINK_STEP * (int32_t)(SCNGame_Random(random) & 3);
}

// A call of Eyelids (0x0C0BC38A), also made with the mode 0 when the character is created
static void EyelidsCall(CutsceneFaces_Eyelids* e, int32_t mode, int32_t frames, int32_t lock, uint32_t* random) {
    e->mode = mode;
    e->transition = CUTSCENEFACES_TRANSITION_START;
    e->lock = lock;
    e->counter = 0;
    e->frames = mode == SCNCUTSCENE_EYELIDS_AUTO ? CUTSCENEFACES_EYELIDS_AUTO : frames < 1 ? 1 : frames;
    e->interval = BlinkInterval(random);
}

// A change of the expression (FaceExpression, AUTH command 4) moves the whole face again, the eyes included
static void EyelidsExpression(CutsceneFaces_Eyelids* e, int32_t frames) {
    if (e->lock >= 2)
        return;
    if (e->transition == CUTSCENEFACES_TRANSITION_NONE)
        e->frames = frames < 1 ? 1 : frames;
    e->transition = CUTSCENEFACES_TRANSITION_START;
}

// A frame of the game: the eyes blink when the counter reaches the interval (closing in 2 frames, then opening in 4),
// and go linearly from where they are to where they go over the frames of the transition; with a lock of 2 or more,
// only 1/lock of the way (0x0C0902F8: Eyelids(1, 3, 4) leaves the eyes a quarter closed, a frown)
static void EyelidsUpdate(CutsceneFaces_Eyelids* e, uint32_t* random) {
    if (e->frozen) {
        e->transition = CUTSCENEFACES_TRANSITION_NONE;
        return;
    }
    if (e->mode == SCNCUTSCENE_EYELIDS_AUTO) {
        if (e->transition == CUTSCENEFACES_TRANSITION_NONE) {
            if (!e->closed && ++e->counter >= e->interval) {
                e->interval = BlinkInterval(random);
                e->counter = 0;
            }
            if (e->counter == 0) {
                e->transition = CUTSCENEFACES_TRANSITION_START;
                e->closed = !e->closed;
                e->frames = e->closed ? CUTSCENEFACES_BLINK_CLOSE : CUTSCENEFACES_BLINK_OPEN;
            }
        }
    }
    else if (e->mode >= SCNCUTSCENE_EYELIDS_CLOSE && e->mode <= SCNCUTSCENE_EYELIDS_CLOSED) {
        e->closed = e->mode != SCNCUTSCENE_EYELIDS_OPEN;
        e->mode = e->mode == SCNCUTSCENE_EYELIDS_CLOSED ? 5 : 4;
        e->transition = CUTSCENEFACES_TRANSITION_START;
    }
    if (e->transition == CUTSCENEFACES_TRANSITION_START) {
        e->transition = CUTSCENEFACES_TRANSITION_RUNNING;
        e->from = e->value;
        e->to = e->closed ? 1.0f : 0.0f;
        if (e->lock >= 2)
            e->to = e->from + (e->to - e->from) / (float)e->lock;
        e->step = 0;
    }
    if (e->transition == CUTSCENEFACES_TRANSITION_RUNNING) {
        e->step++;
        e->value = Lerp(e->from, e->to, fminf((float)e->step / (float)e->frames, 1.0f));
        if (e->step >= e->frames)
            e->transition = e->lock >= 2 ? CUTSCENEFACES_TRANSITION_LOCKED : CUTSCENEFACES_TRANSITION_NONE;
    }
}

static int32_t CharacterOf(CutscenePlayer* player, uint32_t idValue) {
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        if (player->sequence.characters[c].idValue == idValue)
            return (int32_t)c;
    }
    return -1;
}

// The eyelids of all the faces at every frame of the cutscene, frame by frame as the game does (they share the random
// numbers): the calls of the program of the map and the AUTH commands of a frame come before its update
static void SimulateEyelids(CutscenePlayer* player) {
    uint32_t count = player->sequence.characterCount, frames = player->sequence.duration + 1;
    CutsceneFaces_Eyelids* states = calloc(count, sizeof(CutsceneFaces_Eyelids));
    if (states == NULL)
        return;
    uint32_t random = CUTSCENEFACES_RANDOM_SEED;
    for (uint32_t c = 0; c < count; c++) {
        CutscenePlayer_Face* face = &player->faces[c];
        free(face->eyelidFrames);   // Simulated again when the program changes a model
        face->eyelidFrames = face->loaded ? malloc(frames * sizeof(float)) : NULL;
        if (face->eyelidFrames != NULL)
            EyelidsCall(&states[c], SCNCUTSCENE_EYELIDS_AUTO, 0, 1, &random);
    }
    const SCNCutscene* program = &player->program;
    uint32_t p = 0, a = 0;
    for (uint32_t f = 0; f < frames; f++) {
        for (; p < program->faceCount && program->faces[p].frame <= SCNCutscene_ProgramFrame(f); p++) {
            const SCNCutscene_Face* call = &program->faces[p];
            int32_t c = CharacterOf(player, call->character);
            if (c < 0 || player->faces[c].eyelidFrames == NULL)
                continue;
            CutsceneFaces_Eyelids* e = &states[c];
            if (call->function == SCNGAME_EYELIDS && (call->known & 3) == 3)
                EyelidsCall(e, (int32_t)call->values[0], (int32_t)call->values[1],
                    (call->known & 4) ? (int32_t)call->values[2] : 0, &random);
            else if (call->function == SCNGAME_EXPRESSION && (call->known & 7) == 7)
                EyelidsExpression(e, (int32_t)call->values[2]);
            else if (call->function == SCNGAME_FACE && (call->known & 1)) {
                e->frozen = call->values[0] == 0;
                e->transition = CUTSCENEFACES_TRANSITION_NONE;
            }
        }
        for (; a < player->sequence.commandCount && player->sequence.commands[a].frame <= f; a++) {
            const AUTH_Command* command = &player->sequence.commands[a];
            int32_t c = command->opcode == AUTH_COMMAND_EXPRESSION ? CharacterOf(player, Arg(command, 0)) : -1;
            if (c >= 0 && player->faces[c].eyelidFrames != NULL)
                EyelidsExpression(&states[c], (int32_t)Arg(command, 3));
        }
        for (uint32_t c = 0; c < count; c++) {
            if (player->faces[c].eyelidFrames == NULL)
                continue;
            EyelidsUpdate(&states[c], &random);
            player->faces[c].eyelidFrames[f] = states[c].value;
        }
    }
    free(states);
    player->eyelidsSimulated = true;
}

// How closed the eyes of a face are at a frame (0 open, 1 closed), between the frames of the game
static float EyelidsAt(CutscenePlayer* player, const CutscenePlayer_Face* face, float frame) {
    if (!player->eyelidsSimulated)
        SimulateEyelids(player);
    if (face->eyelidFrames == NULL)
        return 0.0f;
    uint32_t last = player->sequence.duration;
    uint32_t f = (uint32_t)fminf(fmaxf(frame, 0.0f), (float)last);
    float t = Clamp(frame - (float)f, 0.0f, 1.0f);
    return Lerp(face->eyelidFrames[f], face->eyelidFrames[f < last ? f + 1 : last], t);
}

// The frame at which the face of a character is: the frame of the last call of FaceAnimation that froze it, if it is
// frozen, else the frame
static float FaceFrame(CutscenePlayer* player, uint32_t idValue, float frame, bool* frozen) {
    const SCNCutscene* program = &player->program;
    float at = -1.0f;
    for (uint32_t i = 0; i < program->faceCount && (float)SCNCutscene_DrawnFrame(program->faces[i].frame) <= frame; i++) {
        const SCNCutscene_Face* call = &program->faces[i];
        if (call->function == SCNGAME_FACE && call->character == idValue && (call->known & 1))
            at = call->values[0] == 0 ? (float)SCNCutscene_DrawnFrame(call->frame) : -1.0f;
    }
    *frozen = at >= 0.0f;
    return *frozen ? at : frame;
}

typedef float CutsceneFaces_Offsets[FTBL_BONES][3];

static void PoseOffsets(const CutscenePlayer_Face* face, TALK_Layer layer, int32_t pose, CutsceneFaces_Offsets offsets) {
    memset(offsets, 0, sizeof(CutsceneFaces_Offsets));
    pose = pose < 0 ? 0 : pose >= (int32_t)face->set->poseCount ? (int32_t)face->set->poseCount - 1 : pose;
    TALK_BoneOffsets(face->set, &face->skin, layer, pose, offsets);
}

// a + (b - a) * t, into a
static void LerpOffsets(CutsceneFaces_Offsets a, const CutsceneFaces_Offsets b, float t) {
    for (int i = 0; i < FTBL_BONES; i++) {
        for (int v = 0; v < 3; v++)
            a[i][v] += (b[i][v] - a[i][v]) * t;
    }
}

// Offsets of a part of the face for an expression: between two poses of the expression
static void ExpressionOffsets(const CutscenePlayer_Face* face, TALK_Layer layer, int32_t expression, int32_t from, int32_t to, float t,
    CutsceneFaces_Offsets offsets) {
    CutsceneFaces_Offsets other;
    int32_t base = expression * TALK_POSES_PER_EXPRESSION;
    PoseOffsets(face, layer, base + from, offsets);
    if (t > 0.0f && to != from) {
        PoseOffsets(face, layer, base + to, other);
        LerpOffsets(offsets, other, t);
    }
}

// Offsets of the mouth for an expression: the weighted sum of its poses
static void MouthOffsets(const CutscenePlayer_Face* face, int32_t expression, const CutsceneFaces_Mouth mouth, CutsceneFaces_Offsets offsets) {
    CutsceneFaces_Offsets pose;
    memset(offsets, 0, sizeof(CutsceneFaces_Offsets));
    for (int p = 0; p < CUTSCENEFACES_MOUTH_POSES; p++) {
        if (mouth[p] == 0.0f)
            continue;
        PoseOffsets(face, TALK_LAYER_MOUTH, expression * TALK_POSES_PER_EXPRESSION + p, pose);
        for (int b = 0; b < FTBL_BONES; b++) {
            for (int v = 0; v < 3; v++)
                offsets[b][v] += pose[b][v] * mouth[p];
        }
    }
}

// Limits of the rotation of an eye in degrees, from the FTBL file: around Y (both eyes) and around Z (its own)
static void EyeLimits(const CutscenePlayer_Face* face, bool left, float limits[4]) {
    const int32_t* l = face->skin.eyeLimits;
    if (face->skin.vertexCount == 0) {
        limits[0] = limits[2] = CUTSCENEFACES_EYE_LIMIT;
        limits[1] = limits[3] = -CUTSCENEFACES_EYE_LIMIT;
        return;
    }
    limits[0] = (float)l[0] * 360.0f / 65536.0f;
    limits[1] = (float)l[1] * 360.0f / 65536.0f;
    limits[2] = (float)l[left ? 4 : 2] * 360.0f / 65536.0f;
    limits[3] = (float)l[left ? 5 : 3] * 360.0f / 65536.0f;
}

// The angles of an eye (its node of the face model, whose parent is in a pose) that look at a point of the map, in
// degrees: around its Y axis (down, the top of the head is Z) and its Z axis (to the left of the face, +Y), within its
// limits. The eye looks to its X axis; inverse is the inverse of the matrix of its parent in the map
static Vector2 EyeAngles(const CutscenePlayer_Face* face, const MT5Mesh_Node* node, Matrix inverse, Vector3 point) {
    Vector3 local = Vector3Subtract(Vector3Transform(point, inverse), node->position);
    float limits[4];
    EyeLimits(face, (node->id & 0xFFFF) == CUTSCENEFACES_EYE_LEFT, limits);
    float down = atan2f(-local.z, sqrtf(local.x * local.x + local.y * local.y)) * RAD2DEG;
    float side = atan2f(local.y, local.x) * RAD2DEG;
    return (Vector2) { Clamp(down, limits[1], limits[0]), Clamp(side, limits[3], limits[2]) };
}

// Where the eyes look by a call of EyesLook of the program of the map: the front (modes 0 and 1), or a point
static Vector2 CallAngles(CutscenePlayer* player, const CutscenePlayer_Face* face, const SCNCutscene_Face* call, const MT5Mesh_Node* node, Matrix inverse) {
    Vector3 point;
    if (call == NULL || call->values[0] != SCNCUTSCENE_EYES_POINT || !CutsceneLookAt_EyesPoint(player, call, &point))
        return (Vector2) { 0.0f, 0.0f };
    return EyeAngles(face, node, inverse, point);
}

// The angles of an eye at a frame of the program, simulated frame by frame as the game does (0x0C0BC3F4, 0x0C0BC494, 0x0C0BC75C): each
// call of EyesLook for the character sets its target and restarts a count of its frames; each frame the eye moves by
// what is left to the target divided by the frames left, and reaches it when the count ends. Looking at a point, the
// target is recomputed every frame, and the programs that call it every frame (with 4 frames) make the eyes approach
// the point by a quarter of what is left each frame. The targets use the pose of the head at the frame shown
static Vector2 EyeAt(CutscenePlayer* player, const CutscenePlayer_Face* face, uint32_t idValue, float frame, const MT5Mesh_Node* node, Matrix parent, Matrix transform) {
    const SCNCutscene* program = &player->program;
    int32_t last = (int32_t)floorf(frame);
    Vector2 eye = { 0.0f, 0.0f }, target = eye, step = eye, shown = eye;
    const SCNCutscene_Face* look = NULL;
    int32_t frames = 0, count = 0;
    uint32_t i = 0;
    while (i < program->faceCount && !(program->faces[i].function == SCNGAME_EYES && program->faces[i].character == idValue &&
        (program->faces[i].known & 1)))
        i++;
    if (i == program->faceCount || (int32_t)program->faces[i].frame > last + 1)
        return eye;
    Matrix inverse = MatrixInvert(MatrixMultiply(parent, transform));
    for (int32_t f = (int32_t)program->faces[i].frame; f <= last + 1; f++) {
        bool point = look != NULL && look->values[0] == SCNCUTSCENE_EYES_POINT;
        for (; i < program->faceCount && (int32_t)program->faces[i].frame <= f; i++) {
            const SCNCutscene_Face* call = &program->faces[i];
            if (call->function != SCNGAME_EYES || call->character != idValue || !(call->known & 1))
                continue;
            look = call;
            point = call->values[0] == SCNCUTSCENE_EYES_POINT;
            frames = point ? (int32_t)call->values[2] : (int32_t)CUTSCENEFACES_FRONT_FRAMES;
            count = 0;
            target = CallAngles(player, face, call, node, inverse);
            step = Vector2Scale(Vector2Subtract(target, eye), 1.0f / (float)(frames > 1 ? frames : 1));
        }
        if (point) {
            int32_t left = frames - count;
            step = Vector2Scale(Vector2Subtract(target, eye), 1.0f / (float)(left > 1 ? left : 1));
        }
        if (++count > frames) {
            count = frames;
            eye = target;
        }
        else
            eye = Vector2Add(eye, step);
        if (f == last)
            shown = eye;
    }
    // Between two frames of the game, the eyes go from where the first one leaves them to where the next one does
    return Vector2Lerp(shown, eye, frame - (float)last);
}

MT5Render_Model* CutsceneFaces_Pose(CutscenePlayer* player, uint32_t character, const Matrix* body, Matrix transform) {
    CutscenePlayer_Face* face = player->faces != NULL ? &player->faces[character] : NULL;
    if (face == NULL || !face->loaded)
        return NULL;
    // The face on the head, its eyes where the program makes them look, and the node of the body that the face joins. A
    // frozen face stays as it was when it was frozen
    uint32_t idValue = player->sequence.characters[character].idValue;
    float frame = FaceFrame(player, idValue, fmaxf(player->time * AUTH_FRAME_RATE, 0.0f), &face->frozen);
    const MT5Mesh* mesh = &face->model.mesh;
    face->pose[0] = body[face->head];
    for (uint32_t i = 1; i < mesh->nodeCount; i++) {
        int32_t parent = mesh->nodes[i].parent;
        MT5Mesh_Node node = mesh->nodes[i];
        Matrix parentWorld = face->pose[parent >= 0 ? parent : 0];
        uint32_t id = node.id & 0xFFFF;
        if (id == CUTSCENEFACES_EYE_RIGHT || id == CUTSCENEFACES_EYE_LEFT) {
            Vector2 angles = EyeAt(player, face, idValue, SCNCutscene_ProgramTime(frame), &node, parentWorld, transform);
            node.rotation = (Vector3) { 0.0f, angles.x, angles.y };
            face->eyes[id == CUTSCENEFACES_EYE_LEFT ? 1 : 0] = angles;
        }
        face->pose[i] = MatrixMultiply(MT5Mesh_NodeMatrix(&node), parentWorld);
    }
    face->pose[mesh->nodeCount] = body[face->neck];
    if (face->set == NULL) {
        MT5Render_Pose(&face->model, face->pose);
        return &face->model;
    }

    // The expression, the mouth and the eyelids
    CutsceneFaces_Change last, before;
    ExpressionAt(player, idValue, frame, &last, &before);
    int32_t previous = before.expression, current = last.expression;
    float expressionAlpha = Clamp((frame - last.frame) / last.frames, 0.0f, 1.0f);
    CutsceneFaces_Mouth mouthPoses;
    MouthAt(player, idValue, frame, mouthPoses, NULL);
    float blink = EyelidsAt(player, face, frame);

    // Each bone is moved by one part of the face: the eyes or the mouth
    CutsceneFaces_Offsets eyes, eyesNext, mouth, mouthNext, total;
    ExpressionOffsets(face, TALK_LAYER_EYES, previous, 0, 1, blink, eyes);
    MouthOffsets(face, previous, mouthPoses, mouth);
    if (current != previous) {
        ExpressionOffsets(face, TALK_LAYER_EYES, current, 0, 1, blink, eyesNext);
        MouthOffsets(face, current, mouthPoses, mouthNext);
        LerpOffsets(eyes, eyesNext, expressionAlpha);
        LerpOffsets(mouth, mouthNext, expressionAlpha);
    }
    for (int b = 0; b < FTBL_BONES; b++) {
        for (int v = 0; v < 3; v++)
            total[b][v] = eyes[b][v] + mouth[b][v];
    }
    FTBL_Deform(&face->skin, (const float (*)[3])total, face->skin.vertexCount, face->offsets);
    MT5Mesh_PoseOptions options = { NULL, 0, face->skin.vertexCount, face->offsets };
    MT5Render_PoseWith(&face->model, face->pose, &options);
    face->expression = current;
    face->mouth = 0;
    for (int p = 1; p < CUTSCENEFACES_MOUTH_POSES; p++)
        face->mouth = mouthPoses[p] > mouthPoses[face->mouth] ? p : face->mouth;
    face->eyelids = blink;
    return &face->model;
}

uint32_t CutsceneFaces_Jaw(CutscenePlayer* player, uint32_t character, const MT5Mesh_Replaced** replaced, uint32_t count) {
    CutscenePlayer_Face* face = player->faces != NULL ? &player->faces[character] : NULL;
    if (face == NULL || face->jawCount == 0)
        return count;
    uint32_t idValue = player->sequence.characters[character].idValue;
    CutsceneFaces_Mouth mouth;
    float weights[CUTSCENEFACES_JAW_SHAPES];
    MouthAt(player, idValue, fmaxf(player->time * AUTH_FRAME_RATE, 0.0f), mouth, weights);
    face->jawOpen = weights[2];
    if (weights[0] >= 1.0f)
        return count;
    for (uint32_t v = 0; v < face->jawCount * 3; v++) {
        face->jawPositions[v] = 0.0f;
        for (int s = 0; s < CUTSCENEFACES_JAW_SHAPES; s++)
            face->jawPositions[v] += weights[s] * face->jawShapes[s * face->jawCount * 3 + v];
    }
    // After those of the cloth
    if (face->replacedSize < count + 1) {
        MT5Mesh_Replaced* grown = realloc(face->replaced, (count + 1) * sizeof(MT5Mesh_Replaced));
        if (grown == NULL)
            return count;
        face->replaced = grown;
        face->replacedSize = count + 1;
    }
    if (count > 0)
        memcpy(face->replaced, *replaced, count * sizeof(MT5Mesh_Replaced));
    face->replaced[count] = (MT5Mesh_Replaced) { face->jaw, face->jawCount, face->jawPositions, face->jawNormals };
    *replaced = face->replaced;
    return count + 1;
}
