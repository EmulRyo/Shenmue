// The detailed faces of the characters of a cutscene: the face model (_F) of a character replaces the head of its body,
// and its skin (FTBL) is posed with the poses of the TALK files: the expressions of the face commands, the shapes of the
// mouth of the lip-sync records of the voices, and blinking
#include "core/log.h"
#include "formats/sound/lipsync.h"
#include "views/auth/authViewInternal.h"

#define AUTHFACES_FOLDER        "model/face"
#define AUTHFACES_CHAIN         "talk_n00.bin"  // The sets s, m, b and ss, by the talk set of the FTBL files
#define AUTHFACES_KC            "talk_kc.bin"   // The face KC1 (the game gives it its own set)
#define AUTHFACES_MOUTH_AHEAD   5               // The game moves to the next shape of the lip-sync when its key is
                                                // fewer frames (1/30 s) away
#define AUTHFACES_MOUTH_OPEN    4               // Frames to reach a shape of the mouth of the lip-sync
#define AUTHFACES_MOUTH_CLOSE   8               // To reach the shape 0 (closed), and the rest after the last key
#define AUTHFACES_MOUTH_POSES   8               // Poses of the mouth from the first of the expression: the 6 of the
                                                // lip-sync, and the mouths up to 7 of the changes of expression
#define AUTHFACES_KEEP         INT32_MIN       // The mouth of a change of expression: unchanged
#define AUTHFACES_BLINK_CLOSE   2               // Frames (1/30 s) to close the eyes, and to open them, when blinking
#define AUTHFACES_BLINK_OPEN    4
#define AUTHFACES_BLINK_MIN     60              // Frames between two blinks: 60 + 10 x (random & 3)
#define AUTHFACES_BLINK_STEP    10
#define AUTHFACES_EYELIDS_AUTO  3               // Frames of the transition of Eyelids mode 0
#define AUTHFACES_RANDOM_SEED   1u              // The random numbers of the game at the start: unknown, they depend
                                                // on the play
#define AUTHFACES_EYE_RIGHT     0x4D            // Nodes of the eyes of the face models
#define AUTHFACES_EYE_LEFT      0x4E
#define AUTHFACES_FRONT_FRAMES  16.0f           // Frames to turn the eyes back to the front (EyesLook mode 0)
#define AUTHFACES_EYE_LIMIT     30.0f           // Degrees the eyes turn without FTBL file

// The pose of the mouth within the expression for each shape of the lip-sync records (table at 0x0C26C708)
static const int32_t g_mouthPoses[] = { 0, 3, 2, 5, 4, 1 };

// The face that the game gives to some bodies, by the first three letters of their model (code at 0x0C0BBB60)
static const char* g_faceOfBody[][2] = {
    { "YKC", "YKB" }, { "YKE", "YKB" }, { "YKF", "YKD" }, { "FUB", "FUK" }, { "FUD", "FUC" },
};

// Face model of a character: its Face command, or the face of the first three letters of its body, in the face folder
// of the scene. Returns false if there is none
static bool FacePath(const char* face, const char* body, char* path, size_t size) {
    char name[16] = { 0 };
    if (face != NULL && face[0] != '\0')
        snprintf(name, sizeof(name), "%.3s", face);
    else if (body != NULL && strlen(GetFileName(body)) >= 3) {
        snprintf(name, sizeof(name), "%.3s", GetFileName(body));
        for (size_t i = 0; i < sizeof(g_faceOfBody) / sizeof(g_faceOfBody[0]); i++) {
            if (Text_EqualsIgnoreCase(name, g_faceOfBody[i][0]))
                snprintf(name, sizeof(name), "%s", g_faceOfBody[i][1]);
        }
    }
    if (name[0] == '\0' || g_auth.sceneFolder[0] == '\0')
        return false;
    snprintf(path, size, "%s/%s/%s_f.mt5", g_auth.sceneFolder, AUTHFACES_FOLDER, TextToLower(name));
    return FileExists(path);
}

static const TALK_Set* TalkSet(const char* facePath, int32_t set) {
    bool kc = Text_EqualsIgnoreCase(TextSubtext(GetFileName(facePath), 0, 3), "kc1");
    TALK_File* file = &g_auth.talks[kc ? 1 : 0];
    if (file->setCount == 0) {
        char path[AUTHVIEW_PATH_SIZE];
        snprintf(path, sizeof(path), "%s/%s/%s", g_auth.sceneFolder, AUTHFACES_FOLDER, kc ? AUTHFACES_KC : AUTHFACES_CHAIN);
        if (!FileExists(path) || !TALK_Load(path, file))
            return NULL;
    }
    if (kc)
        set = 0;
    return set >= 0 && (uint32_t)set < file->setCount ? &file->sets[set] : NULL;
}

bool AUTHFaces_Load(uint32_t character, const char* face, const char* body, const IPAC_File* packed) {
    AUTHView_Model* model = &g_auth.models[g_auth.characterModels[character].model];
    AUTHView_Face* result = &g_auth.faces[character];
    char path[AUTHVIEW_PATH_SIZE], skinPath[AUTHVIEW_PATH_SIZE];
    if (!model->body || model->bodyNodes.head < 0 || !FacePath(face, body, path, sizeof(path)))
        return false;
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
    if (FileExists(skinPath) && FTBL_Load(skinPath, &result->skin))
        result->set = TalkSet(path, result->skin.talkSet);
    uint32_t nodeCount = result->model.mesh.nodeCount;
    result->pose = malloc((nodeCount + 2) * sizeof(Matrix));
    result->hidden = calloc(model->model.mesh.nodeCount + 1, sizeof(bool));
    result->offsets = calloc(result->skin.vertexCount * 3 + 1, sizeof(float));
    if (result->pose == NULL || result->hidden == NULL || result->offsets == NULL) {
        AUTHFaces_Free(character);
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

void AUTHFaces_Free(uint32_t character) {
    AUTHView_Face* face = &g_auth.faces[character];
    if (face->loaded)
        MT5Render_FreeModel(&face->model);
    FTBL_Free(&face->skin);
    free(face->pose);
    free(face->hidden);
    free(face->offsets);
    free(face->eyelidFrames);
    memset(face, 0, sizeof(*face));
}

const bool* AUTHFaces_HiddenNodes(uint32_t character) {
    return g_auth.faces != NULL && g_auth.faces[character].loaded ? g_auth.faces[character].hidden : NULL;
}

// A change of the expression of a face, by the AUTH command 4 or the calls FaceExpression and FaceAnimation of the
// program of the map: the expression (poses 6 x expression of the TALK set) reached in a number of frames, and the
// pose of the mouth within it that the face keeps while it doesn't speak (-1 rest, AUTHFACES_KEEP unchanged)
typedef struct {
    float   frame;
    int32_t expression;
    int32_t mouth;
    float   frames;
} AUTHFaces_Change;

// The next event of the face of a character up to a frame, from the positions *c in the AUTH commands and *p in the
// calls of the program, in the order of their frames (the calls first at the same frame): a change of expression, or a
// voice with lip-sync (*voice, NULL for a change). Returns false if there is no other one up to the frame
static bool NextEvent(uint32_t idValue, float limit, uint32_t* c, uint32_t* p, AUTHFaces_Change* change, const LIPSYNC_Record** voice) {
    const SCNCutscene* program = &g_auth.program;
    for (;;) {
        const AUTH_Command* command = *c < g_auth.sequence.commandCount ? &g_auth.sequence.commands[*c] : NULL;
        const SCNCutscene_Face* call = *p < program->faceCount ? &program->faces[*p] : NULL;
        if (call == NULL && command == NULL)
            return false;
        bool useCall = call != NULL && (command == NULL || call->frame <= command->frame);
        float at = useCall ? (float)call->frame : (float)command->frame;
        if (at > limit)
            return false;
        *change = (AUTHFaces_Change) { at, 0, AUTHFACES_KEEP, 1.0f };
        *voice = NULL;
        if (useCall) {
            (*p)++;
            if (call->character != idValue || (call->known & 7) != 7)
                continue;
            if (call->function == SCNCUTSCENE_EXPRESSION) {
                change->expression = (int32_t)call->values[0];
                change->mouth = (int32_t)call->values[1];
                change->frames = (float)(int32_t)call->values[2];
            }
            else if (call->function == SCNCUTSCENE_FACE && call->values[0] != 0) {
                change->expression = (int32_t)call->values[1];
                change->frames = (float)(int32_t)call->values[2];
            }
            else
                continue;
        }
        else {
            uint32_t index = (*c)++;
            if (command->opcode == AUTH_COMMAND_VOICE && Arg(command, 0) == idValue) {
                *voice = AUTHSounds_LipSync(index);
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
static void ExpressionAt(uint32_t idValue, float frame, AUTHFaces_Change* last, AUTHFaces_Change* before) {
    AUTHFaces_Change none = { 0.0f, 0, -1, 1.0f }, change;
    const LIPSYNC_Record* voice;
    uint32_t c = 0, p = 0;
    *last = *before = none;
    while (NextEvent(idValue, frame, &c, &p, &change, &voice)) {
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
typedef float AUTHFaces_Mouth[AUTHFACES_MOUTH_POSES];

// The mouth of a character as the game moves it (CLIP component: start of a voice 0x0C0AC82A, its keys 0x0C0AC6FA,
// expression 0x0C0BC2F8, update 0x0C0ACBC4, blend 0x0C0902F8 and 0x0C0903EC), frame by frame (1/30 s). Each move goes
// from where the mouth is to a pose by equal steps over its frames, and a new move starts from where the previous one
// left the mouth, so the moves replaced early barely move it:
// - A change of expression with a mouth moves to that pose (-1: the rest) in the frames of the change. Some programs
//   call it at every frame, so that the mouth only gets 1/frames closer at each call.
// - A voice moves the mouth to the pose of each shape of its lip-sync in 4 frames (8 to the shape 0). Each key holds
//   half of its duration (1/60 s), with the carry of the game; the mouth starts to move to the next shape when its key
//   is fewer than 5 frames away, and moves to it again when it starts. After the last key it goes to the rest in 8.
typedef struct {
    const LIPSYNC_Record* record;   // Of the voice, NULL if it isn't speaking
    uint32_t        key;
    int32_t         counter;        // Frames left in the key
    int32_t         carry;
    bool            ahead;          // Moving to the next key already
    bool            moved;          // A new move in this frame
    int32_t         target;         // Pose
    int32_t         frames;         // Of the move
    int32_t         count;          // Frames of the move done
    AUTHFaces_Mouth step;
    AUTHFaces_Mouth value;
} AUTHFaces_Clip;

static void ClipMove(AUTHFaces_Clip* s, int32_t pose, int32_t frames) {
    s->target = pose < 0 ? 0 : pose < AUTHFACES_MOUTH_POSES ? pose : AUTHFACES_MOUTH_POSES - 1;
    s->frames = frames < 1 ? 1 : frames;
    s->moved = true;
}

static void ClipShape(AUTHFaces_Clip* s, uint16_t shape) {
    shape = shape > 5 ? 0 : shape;
    ClipMove(s, MouthPose(shape), shape == 0 ? AUTHFACES_MOUTH_CLOSE : AUTHFACES_MOUTH_OPEN);
}

// Goes to the key s->key of the voice, or to the rest after the last one
static void ClipKey(AUTHFaces_Clip* s) {
    if (s->key >= s->record->keyCount) {
        s->record = NULL;
        ClipMove(s, 0, AUTHFACES_MOUTH_CLOSE);
        return;
    }
    int32_t duration = (int16_t)s->record->keys[s->key].duration, sum = s->carry + duration;
    ClipShape(s, s->record->keys[s->key].mouth);
    s->counter = sum / 2 < 1 ? 1 : sum / 2;
    s->carry = duration - s->counter * 2;
    s->ahead = false;
}

// An event of a frame: a change of expression, or the start of a voice
static void ClipEvent(AUTHFaces_Clip* s, const AUTHFaces_Change* change, const LIPSYNC_Record* voice) {
    if (voice != NULL) {
        s->record = voice;
        s->key = 0;
        s->carry = 0;
        ClipKey(s);
        s->frames = AUTHFACES_MOUTH_OPEN;
    }
    else if (change->mouth != AUTHFACES_KEEP)
        ClipMove(s, change->mouth, (int32_t)change->frames);
}

// The end of a frame, after its events: the keys of the voice, then the blend
static void ClipFrame(AUTHFaces_Clip* s) {
    if (s->record != NULL) {
        if (--s->counter < 1) {
            s->key++;
            ClipKey(s);
        }
        else if (s->counter < AUTHFACES_MOUTH_AHEAD && !s->ahead && s->key + 1 < s->record->keyCount) {
            s->ahead = true;
            ClipShape(s, s->record->keys[s->key + 1].mouth);
        }
    }
    if (s->moved) {
        s->moved = false;
        s->count = 0;
        for (int p = 0; p < AUTHFACES_MOUTH_POSES; p++)
            s->step[p] = ((p == s->target ? 1.0f : 0.0f) - s->value[p]) / (float)s->frames;
    }
    if (s->count < s->frames) {
        s->count++;
        for (int p = 0; p < AUTHFACES_MOUTH_POSES; p++)
            s->value[p] = s->count < s->frames ? s->value[p] + s->step[p] : p == s->target ? 1.0f : 0.0f;
    }
}

// The mouth of a character at a frame, between two frames of the game: from the rest at the start of the cutscene,
// moved by all the events up to it
static void MouthAt(uint32_t idValue, float frame, AUTHFaces_Mouth mouth) {
    AUTHFaces_Clip s = { 0 };
    s.value[0] = 1.0f;
    AUTHFaces_Change change;
    const LIPSYNC_Record* voice;
    uint32_t c = 0, p = 0;
    int32_t whole = (int32_t)floorf(frame);
    bool pending = NextEvent(idValue, (float)(whole + 1), &c, &p, &change, &voice);
    for (int32_t f = 0; f <= whole + 1; f++) {
        if (f == whole + 1)
            memcpy(mouth, s.value, sizeof(s.value));
        while (pending && change.frame <= (float)f) {
            ClipEvent(&s, &change, voice);
            pending = NextEvent(idValue, (float)(whole + 1), &c, &p, &change, &voice);
        }
        ClipFrame(&s);
    }
    float t = frame - (float)whole;
    for (int i = 0; i < AUTHFACES_MOUTH_POSES; i++)
        mouth[i] += (s.value[i] - mouth[i]) * t;
}

// The eyelids of a face as the game moves them (at 0x44 of its FACE component; code at 0x0C0BBB60, 0x0C0BC38A and
// 0x0C0903EC): blinking by itself, closed or opened by Eyelids, held while the face is frozen
typedef struct {
    int32_t mode;       // Of Eyelids; 4 or 5 once a mode 1 to 3 is applied: the eyes stay as they are
    int32_t transition; // AUTHFACES_TRANSITION_*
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
} AUTHFaces_Eyelids;

enum { AUTHFACES_TRANSITION_NONE, AUTHFACES_TRANSITION_START, AUTHFACES_TRANSITION_RUNNING, AUTHFACES_TRANSITION_LOCKED };

// The random numbers of the game (0x0C1CFE80), shared by all the characters: 0 to 0x7FFF
static uint32_t GameRandom(uint32_t* state) {
    *state = *state * 1103515245u + 12345u;
    return (*state >> 16) & 0x7FFF;
}

static int32_t BlinkInterval(uint32_t* random) {
    return AUTHFACES_BLINK_MIN + AUTHFACES_BLINK_STEP * (int32_t)(GameRandom(random) & 3);
}

// A call of Eyelids (0x0C0BC38A), also made with the mode 0 when the character is created
static void EyelidsCall(AUTHFaces_Eyelids* e, int32_t mode, int32_t frames, int32_t lock, uint32_t* random) {
    e->mode = mode;
    e->transition = AUTHFACES_TRANSITION_START;
    e->lock = lock;
    e->counter = 0;
    e->frames = mode == SCNCUTSCENE_EYELIDS_AUTO ? AUTHFACES_EYELIDS_AUTO : frames < 1 ? 1 : frames;
    e->interval = BlinkInterval(random);
}

// A change of the expression (FaceExpression, AUTH command 4) moves the whole face again, the eyes included
static void EyelidsExpression(AUTHFaces_Eyelids* e, int32_t frames) {
    if (e->lock >= 2)
        return;
    if (e->transition == AUTHFACES_TRANSITION_NONE)
        e->frames = frames < 1 ? 1 : frames;
    e->transition = AUTHFACES_TRANSITION_START;
}

// A frame of the game: the eyes blink when the counter reaches the interval (closing in 2 frames, then opening in 4),
// and go linearly from where they are to where they go over the frames of the transition; with a lock of 2 or more,
// only 1/lock of the way (0x0C0902F8: Eyelids(1, 3, 4) leaves the eyes a quarter closed, a frown)
static void EyelidsUpdate(AUTHFaces_Eyelids* e, uint32_t* random) {
    if (e->frozen) {
        e->transition = AUTHFACES_TRANSITION_NONE;
        return;
    }
    if (e->mode == SCNCUTSCENE_EYELIDS_AUTO) {
        if (e->transition == AUTHFACES_TRANSITION_NONE) {
            if (!e->closed && ++e->counter >= e->interval) {
                e->interval = BlinkInterval(random);
                e->counter = 0;
            }
            if (e->counter == 0) {
                e->transition = AUTHFACES_TRANSITION_START;
                e->closed = !e->closed;
                e->frames = e->closed ? AUTHFACES_BLINK_CLOSE : AUTHFACES_BLINK_OPEN;
            }
        }
    }
    else if (e->mode >= SCNCUTSCENE_EYELIDS_CLOSE && e->mode <= SCNCUTSCENE_EYELIDS_CLOSED) {
        e->closed = e->mode != SCNCUTSCENE_EYELIDS_OPEN;
        e->mode = e->mode == SCNCUTSCENE_EYELIDS_CLOSED ? 5 : 4;
        e->transition = AUTHFACES_TRANSITION_START;
    }
    if (e->transition == AUTHFACES_TRANSITION_START) {
        e->transition = AUTHFACES_TRANSITION_RUNNING;
        e->from = e->value;
        e->to = e->closed ? 1.0f : 0.0f;
        if (e->lock >= 2)
            e->to = e->from + (e->to - e->from) / (float)e->lock;
        e->step = 0;
    }
    if (e->transition == AUTHFACES_TRANSITION_RUNNING) {
        e->step++;
        e->value = Lerp(e->from, e->to, fminf((float)e->step / (float)e->frames, 1.0f));
        if (e->step >= e->frames)
            e->transition = e->lock >= 2 ? AUTHFACES_TRANSITION_LOCKED : AUTHFACES_TRANSITION_NONE;
    }
}

static int32_t CharacterOf(uint32_t idValue) {
    for (uint32_t c = 0; c < g_auth.sequence.characterCount; c++) {
        if (g_auth.sequence.characters[c].idValue == idValue)
            return (int32_t)c;
    }
    return -1;
}

// The eyelids of all the faces at every frame of the cutscene, frame by frame as the game does (they share the random
// numbers): the calls of the program of the map and the AUTH commands of a frame come before its update
static void SimulateEyelids(void) {
    uint32_t count = g_auth.sequence.characterCount, frames = g_auth.sequence.duration + 1;
    AUTHFaces_Eyelids* states = calloc(count, sizeof(AUTHFaces_Eyelids));
    if (states == NULL)
        return;
    uint32_t random = AUTHFACES_RANDOM_SEED;
    for (uint32_t c = 0; c < count; c++) {
        AUTHView_Face* face = &g_auth.faces[c];
        face->eyelidFrames = face->loaded ? malloc(frames * sizeof(float)) : NULL;
        if (face->eyelidFrames != NULL)
            EyelidsCall(&states[c], SCNCUTSCENE_EYELIDS_AUTO, 0, 1, &random);
    }
    const SCNCutscene* program = &g_auth.program;
    uint32_t p = 0, a = 0;
    for (uint32_t f = 0; f < frames; f++) {
        for (; p < program->faceCount && program->faces[p].frame <= f; p++) {
            const SCNCutscene_Face* call = &program->faces[p];
            int32_t c = CharacterOf(call->character);
            if (c < 0 || g_auth.faces[c].eyelidFrames == NULL)
                continue;
            AUTHFaces_Eyelids* e = &states[c];
            if (call->function == SCNCUTSCENE_EYELIDS && (call->known & 3) == 3)
                EyelidsCall(e, (int32_t)call->values[0], (int32_t)call->values[1],
                    (call->known & 4) ? (int32_t)call->values[2] : 0, &random);
            else if (call->function == SCNCUTSCENE_EXPRESSION && (call->known & 7) == 7)
                EyelidsExpression(e, (int32_t)call->values[2]);
            else if (call->function == SCNCUTSCENE_FACE && (call->known & 1)) {
                e->frozen = call->values[0] == 0;
                e->transition = AUTHFACES_TRANSITION_NONE;
            }
        }
        for (; a < g_auth.sequence.commandCount && g_auth.sequence.commands[a].frame <= f; a++) {
            const AUTH_Command* command = &g_auth.sequence.commands[a];
            int32_t c = command->opcode == AUTH_COMMAND_EXPRESSION ? CharacterOf(Arg(command, 0)) : -1;
            if (c >= 0 && g_auth.faces[c].eyelidFrames != NULL)
                EyelidsExpression(&states[c], (int32_t)Arg(command, 3));
        }
        for (uint32_t c = 0; c < count; c++) {
            if (g_auth.faces[c].eyelidFrames == NULL)
                continue;
            EyelidsUpdate(&states[c], &random);
            g_auth.faces[c].eyelidFrames[f] = states[c].value;
        }
    }
    free(states);
    g_auth.eyelidsSimulated = true;
}

// How closed the eyes of a face are at a frame (0 open, 1 closed), between the frames of the game
static float EyelidsAt(const AUTHView_Face* face, float frame) {
    if (!g_auth.eyelidsSimulated)
        SimulateEyelids();
    if (face->eyelidFrames == NULL)
        return 0.0f;
    uint32_t last = g_auth.sequence.duration;
    uint32_t f = (uint32_t)fminf(fmaxf(frame, 0.0f), (float)last);
    float t = Clamp(frame - (float)f, 0.0f, 1.0f);
    return Lerp(face->eyelidFrames[f], face->eyelidFrames[f < last ? f + 1 : last], t);
}

// The frame at which the face of a character is: the frame of the last call of FaceAnimation that froze it, if it is
// frozen, else the frame
static float FaceFrame(uint32_t idValue, float frame, bool* frozen) {
    const SCNCutscene* program = &g_auth.program;
    float at = -1.0f;
    for (uint32_t i = 0; i < program->faceCount && (float)program->faces[i].frame <= frame; i++) {
        const SCNCutscene_Face* call = &program->faces[i];
        if (call->function == SCNCUTSCENE_FACE && call->character == idValue && (call->known & 1))
            at = call->values[0] == 0 ? (float)call->frame : -1.0f;
    }
    *frozen = at >= 0.0f;
    return *frozen ? at : frame;
}

typedef float AUTHFaces_Offsets[FTBL_BONES][3];

static void PoseOffsets(const AUTHView_Face* face, TALK_Layer layer, int32_t pose, AUTHFaces_Offsets offsets) {
    memset(offsets, 0, sizeof(AUTHFaces_Offsets));
    pose = pose < 0 ? 0 : pose >= (int32_t)face->set->poseCount ? (int32_t)face->set->poseCount - 1 : pose;
    TALK_BoneOffsets(face->set, &face->skin, layer, pose, offsets);
}

// a + (b - a) * t, into a
static void LerpOffsets(AUTHFaces_Offsets a, const AUTHFaces_Offsets b, float t) {
    for (int i = 0; i < FTBL_BONES; i++) {
        for (int v = 0; v < 3; v++)
            a[i][v] += (b[i][v] - a[i][v]) * t;
    }
}

// Offsets of a part of the face for an expression: between two poses of the expression
static void ExpressionOffsets(const AUTHView_Face* face, TALK_Layer layer, int32_t expression, int32_t from, int32_t to, float t,
    AUTHFaces_Offsets offsets) {
    AUTHFaces_Offsets other;
    int32_t base = expression * TALK_POSES_PER_EXPRESSION;
    PoseOffsets(face, layer, base + from, offsets);
    if (t > 0.0f && to != from) {
        PoseOffsets(face, layer, base + to, other);
        LerpOffsets(offsets, other, t);
    }
}

// Offsets of the mouth for an expression: the weighted sum of its poses
static void MouthOffsets(const AUTHView_Face* face, int32_t expression, const AUTHFaces_Mouth mouth, AUTHFaces_Offsets offsets) {
    AUTHFaces_Offsets pose;
    memset(offsets, 0, sizeof(AUTHFaces_Offsets));
    for (int p = 0; p < AUTHFACES_MOUTH_POSES; p++) {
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
static void EyeLimits(const AUTHView_Face* face, bool left, float limits[4]) {
    const int32_t* l = face->skin.eyeLimits;
    if (face->skin.vertexCount == 0) {
        limits[0] = limits[2] = AUTHFACES_EYE_LIMIT;
        limits[1] = limits[3] = -AUTHFACES_EYE_LIMIT;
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
static Vector2 EyeAngles(const AUTHView_Face* face, const MT5Mesh_Node* node, Matrix inverse, const float point[3]) {
    Vector3 local = Vector3Subtract(Vector3Transform((Vector3) { point[0], point[1], point[2] }, inverse), node->position);
    float limits[4];
    EyeLimits(face, (node->id & 0xFFFF) == AUTHFACES_EYE_LEFT, limits);
    float down = atan2f(-local.z, sqrtf(local.x * local.x + local.y * local.y)) * RAD2DEG;
    float side = atan2f(local.y, local.x) * RAD2DEG;
    return (Vector2) { Clamp(down, limits[1], limits[0]), Clamp(side, limits[3], limits[2]) };
}

// Where the eyes look by a call of EyesLook of the program of the map: the front (modes 0 and 1), or a point
static Vector2 CallAngles(const AUTHView_Face* face, const SCNCutscene_Face* call, const MT5Mesh_Node* node, Matrix inverse) {
    if (call == NULL || call->values[0] != SCNCUTSCENE_EYES_POINT || !(call->known & 8))
        return (Vector2) { 0.0f, 0.0f };
    return EyeAngles(face, node, inverse, call->point);
}

// The angles of an eye at a frame, simulated frame by frame as the game does (0x0C0BC3F4, 0x0C0BC494, 0x0C0BC75C): each
// call of EyesLook for the character sets its target and restarts a count of its frames; each frame the eye moves by
// what is left to the target divided by the frames left, and reaches it when the count ends. Looking at a point, the
// target is recomputed every frame, and the programs that call it every frame (with 4 frames) make the eyes approach
// the point by a quarter of what is left each frame. The targets use the pose of the head at the frame shown
static Vector2 EyeAt(const AUTHView_Face* face, uint32_t idValue, float frame, const MT5Mesh_Node* node, Matrix parent, Matrix transform) {
    const SCNCutscene* program = &g_auth.program;
    int32_t last = (int32_t)floorf(frame);
    Vector2 eye = { 0.0f, 0.0f }, target = eye, step = eye, shown = eye;
    const SCNCutscene_Face* look = NULL;
    int32_t frames = 0, count = 0;
    uint32_t i = 0;
    while (i < program->faceCount && !(program->faces[i].function == SCNCUTSCENE_EYES && program->faces[i].character == idValue &&
        (program->faces[i].known & 1)))
        i++;
    if (i == program->faceCount || (int32_t)program->faces[i].frame > last + 1)
        return eye;
    Matrix inverse = MatrixInvert(MatrixMultiply(parent, transform));
    for (int32_t f = (int32_t)program->faces[i].frame; f <= last + 1; f++) {
        bool point = look != NULL && look->values[0] == SCNCUTSCENE_EYES_POINT;
        for (; i < program->faceCount && (int32_t)program->faces[i].frame <= f; i++) {
            const SCNCutscene_Face* call = &program->faces[i];
            if (call->function != SCNCUTSCENE_EYES || call->character != idValue || !(call->known & 1))
                continue;
            look = call;
            point = call->values[0] == SCNCUTSCENE_EYES_POINT;
            frames = point ? (int32_t)call->values[2] : (int32_t)AUTHFACES_FRONT_FRAMES;
            count = 0;
            target = CallAngles(face, call, node, inverse);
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

MT5Render_Model* AUTHFaces_Pose(uint32_t character, const Matrix* body, Matrix transform) {
    AUTHView_Face* face = g_auth.faces != NULL ? &g_auth.faces[character] : NULL;
    if (face == NULL || !face->loaded)
        return NULL;
    // The face on the head, its eyes where the program makes them look, and the node of the body that the face joins. A
    // frozen face stays as it was when it was frozen
    uint32_t idValue = g_auth.sequence.characters[character].idValue;
    float frame = FaceFrame(idValue, fmaxf(g_auth.time * AUTH_FRAME_RATE, 0.0f), &face->frozen);
    const MT5Mesh* mesh = &face->model.mesh;
    face->pose[0] = body[face->head];
    for (uint32_t i = 1; i < mesh->nodeCount; i++) {
        int32_t parent = mesh->nodes[i].parent;
        MT5Mesh_Node node = mesh->nodes[i];
        Matrix parentWorld = face->pose[parent >= 0 ? parent : 0];
        uint32_t id = node.id & 0xFFFF;
        if (id == AUTHFACES_EYE_RIGHT || id == AUTHFACES_EYE_LEFT) {
            Vector2 angles = EyeAt(face, idValue, frame, &node, parentWorld, transform);
            node.rotation = (Vector3) { 0.0f, angles.x, angles.y };
            face->eyes[id == AUTHFACES_EYE_LEFT ? 1 : 0] = angles;
        }
        face->pose[i] = MatrixMultiply(MT5Mesh_NodeMatrix(&node), parentWorld);
    }
    face->pose[mesh->nodeCount] = body[face->neck];
    if (face->set == NULL) {
        MT5Render_Pose(&face->model, face->pose);
        return &face->model;
    }

    // The expression, the mouth and the eyelids
    AUTHFaces_Change last, before;
    ExpressionAt(idValue, frame, &last, &before);
    int32_t previous = before.expression, current = last.expression;
    float expressionAlpha = Clamp((frame - last.frame) / last.frames, 0.0f, 1.0f);
    AUTHFaces_Mouth mouthPoses;
    MouthAt(idValue, frame, mouthPoses);
    float blink = EyelidsAt(face, frame);

    // Each bone is moved by one part of the face: the eyes or the mouth
    AUTHFaces_Offsets eyes, eyesNext, mouth, mouthNext, total;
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
    for (int p = 1; p < AUTHFACES_MOUTH_POSES; p++)
        face->mouth = mouthPoses[p] > mouthPoses[face->mouth] ? p : face->mouth;
    face->eyelids = blink;
    return &face->model;
}
