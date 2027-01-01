// The heads that the program turns to a point (LookAtStart, 0x02C, and LookAt, 0x16C), by the component LKPT and the motion
// module of 1ST_READ.BIN: every frame (0x0C106AA0) the angles of the head go a step (0x0C1063F6) from those that it has to
// those of the point, kept in the reach of the neck (0x0C105E08), speeding up at the start and slowing down at the end
// (0x0C106134). The angles are integers (65536 = 360 degrees): the yaw, around the axis of the torso, and the pitch.
// A head that only follows its motion is also kept in a reach, and turns at a top speed (0x0C10683C), unless the program
// frees it (Neck, 0x09D, with -1), as most do with the characters of a cutscene before it
#include "core/growArray.h"
#include "cutscene/cutscenePlayer.h"

#define UNITS           65536.0f
#define RIGHT_ANGLE     16384
#define UP_LIMIT        10922.0f    // 60 degrees, by its factor
#define DOWN_LIMIT      5632.0f     // 31 degrees
#define NEAR            12          // Less than this is at the point
#define FIRST_STEP      12
#define MODE_STOP       12          // Of the mode -1
#define NECK_YAW        0x3800      // Reach of the motions: 78.75 degrees to each side, less NECK_YAW_STEP by step
#define NECK_YAW_STEP   0x400
#define NECK_DOWN       0x1000      // 22.5 degrees; nothing limits them up
#define NECK_YAW_SPEED  0x800       // The most that a motion turns the head in a frame: 11.25 and 5.6 degrees
#define NECK_PITCH_SPEED 0x400
#define BEHIND          0x7000      // From here (157.5 degrees) the head stays at the side where it was
#define DOG             18          // Types of the animals (MOTN_Motion.type), whose heads aren't followed
#define CAT             20

enum { YAW, PITCH, AXES };

// The steps that each value of Neck takes from the reach (0x0C16699C), and the limit of the yaw of a point for every two of
// them (0x0C2A23D8), by the factor of the type of the character: 65 to 50 degrees
static const int32_t g_neckSteps[] = { 3, 7, 0, 5 };
static const float g_yawLimits[] = { 11832.0f, 10922.0f, 10012.0f, 9102.0f };

// Yaw and pitch of the reach of the neck by type of character (MOTN_Motion.type), 0 the one of Ryo (0x0C2A23E0)
static const float g_reach[][AXES] = {
    { 1.4f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.04f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f },
    { 0.8f, 1.2f }, { 1.04f, 1.0f }, { 1.04f, 1.0f }, { 0.9f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f },
    { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.0f }, { 1.2f, 1.5f },
};

// The speeds: the factor of the step every frame while it speeds up or slows down, and its top value
static const struct {
    float   factor[AXES];
    float   top[AXES];
} g_speeds[] = {
    { { 1.28f, 1.24f }, { 1024.0f, 512.0f } },
    { { 1.14f, 1.12f }, { 768.0f, 352.0f } },
    { { 1.1f, 1.1f }, { 640.0f, 288.0f } },
};
static const float g_gains[AXES] = { 0.1f, 0.08f };
static const int32_t g_farAgain[AXES] = { 0xC00, 0x180 }; // The point has moved this far: the turn starts again

// The words of the modes below 0x10000 (0x0C2A8AC8). The others have it in their low half
static const uint16_t g_modes[] = { 0x1000, 0x800, 0x200, 0x80, 0x40, 0x20, 0x1000, 0x800, 0x8002, 0x8003, 0x8004, 0x8006,
    0x8008, 0x800A, 0x800, 0x8066, 0x8068, 0x806C, 0x800, 0x800, 0x8065, 0x800 };
#define AT_ONCE     101     // Low bits of the word of a mode: no steps

typedef struct {
    int32_t start;
    int32_t current;
    int32_t previous;   // Last step
    int32_t step;       // The one that speeds up and slows down
    int32_t half;       // How far it was when it stopped speeding up
    bool    fast;       // It has started to speed up
    bool    slowing;    // It no longer speeds up
    bool    done;
} Axis;

struct CutscenePlayer_Gaze {
    uint32_t    turnCount;      // Of the frames known, from the first one
    struct {
        bool    on;             // The head isn't where the motion says
        bool    known;          // The angles are those of the head
        int32_t angles[AXES];
    }*          turns;
    // The state after them
    uint32_t    nextCall;
    bool        looking;
    bool        returning;      // To where the motion looks
    bool        atOnce;
    int         speed;
    Vector3     point;          // Of the world
    Axis        axes[AXES];
    uint32_t    nextNeck;
    bool        free;           // Without the reach of the neck
    int32_t     steps;          // Of the reach (g_neckSteps)
    int32_t     side;           // The last yaw that wasn't behind
    bool        followed;       // The axes have the angles of the last frame
};

// The mode chooses among the speeds by ranges (0x0C106FA6)
static void SetMode(CutscenePlayer_Gaze* gaze, int32_t mode) {
    uint32_t word = mode >= 0x10000 ? (uint32_t)mode & 0xFFFF :
        g_modes[(uint32_t)mode < sizeof(g_modes) / sizeof(g_modes[0]) ? mode : 0];
    uint32_t value = word & 0x7FFF;
    gaze->atOnce = (word & 0x8000) != 0 && value == AT_ONCE;
    if (!(word & 0x8000))
        gaze->speed = word >= 0x900 ? 0 : word >= 0x500 ? 1 : 2;
    else if (value > AT_ONCE && value <= 106)
        gaze->speed = value == 102 ? 0 : value == 104 ? 1 : 2;
    else
        gaze->speed = value <= 4 ? 0 : value <= 10 ? 1 : 2;
}

// The factor and the top value of the step: slower by where the head is, or faster when it comes from the other side
static void SpeedOf(const Axis* axis, int32_t target, int32_t direction, int speed, int a, float* factor, int32_t* top) {
    const float toRadians = 2.0f * PI / UNITS;
    int32_t remaining = target - axis->start - (int32_t)(axis->half * 0.33f), gone = axis->current - axis->start;
    float start = 0.0f, middle = 0.0f, end = 0.0f;
    if (axis->half != 0 && (direction > 0 ? remaining <= gone : gone <= remaining)) {
        if ((axis->current >= 0) == (direction > 0) && abs(target - axis->current) < RIGHT_ANGLE)
            end = -fabsf(g_gains[a] * cosf((target - axis->current) * toRadians) * 0.5f);
    }
    else if ((axis->start >= 0) == (direction > 0)) {
        if (abs(axis->start) < RIGHT_ANGLE)
            middle = -fabsf(g_gains[a] * sinf(axis->start * toRadians));
    }
    else
        start = fabsf(g_gains[a] * sinf(axis->start * toRadians) * 2.0f);
    float base = g_speeds[speed].factor[a];
    *factor = fmaxf(base * (base + middle + start + end), 1.005f);
    *top = (int32_t)(g_speeds[speed].top[a] * (2.0f * end + 2.0f * start + middle + 0.7f));
}

// The step that goes on at the same speed, from the top one down
static int32_t KeepStep(Axis* axis, int32_t direction, int32_t top) {
    if (abs(axis->previous) <= top)
        return axis->previous;
    axis->step = top * direction;
    return axis->step;
}

static int32_t NextStep(Axis* axis, int32_t target, int32_t direction, int speed, int a) {
    int32_t whole = target - axis->start, gone = axis->current - axis->start, half = whole >> 1, step, top;
    float factor;
    SpeedOf(axis, target, direction, speed, a, &factor, &top);
    if (direction > 0 ? gone < half : gone > half) {
        if (abs(axis->previous) < top) {
            if (!axis->fast) {
                axis->step = FIRST_STEP * direction;
                axis->fast = true;
            }
            axis->step = (int32_t)(axis->step * factor);
            step = axis->step;
            if (abs(step) > top) {
                if (!axis->slowing) {
                    axis->slowing = true;
                    axis->half = gone;
                }
                axis->step = (int32_t)(axis->step / factor);
                step = top * direction;
            }
        }
        else {
            step = KeepStep(axis, direction, top);
            if (!axis->slowing) {
                axis->slowing = true;
                axis->half = gone;
            }
        }
    }
    else {
        if (!axis->slowing) {
            axis->slowing = true;
            axis->half = half;
        }
        if (direction > 0 ? gone >= whole - axis->half : gone <= whole - axis->half) {
            if (axis->previous != 0) {
                float slower = axis->step / factor;
                axis->step = fabsf(slower) < FIRST_STEP ? FIRST_STEP * direction :
                    fabsf(slower) > top ? top * direction : (int32_t)slower;
            }
            step = axis->step;
        }
        else
            step = KeepStep(axis, direction, top);
    }
    return abs(step) > top ? top * direction : step;
}

// A frame of the turn of an axis to the target
static void Turn(Axis* axis, int32_t target, int speed, int a) {
    int32_t remaining = target - axis->current, direction = remaining >= 0 ? 1 : -1, step = 0, next;
    bool again = false;
    if (remaining != 0 && !axis->done)
        step = NextStep(axis, target, direction, speed, a);
    if (axis->done && abs(remaining) > g_farAgain[a]) {
        *axis = (Axis) { .start = axis->current, .current = axis->current, .previous = axis->previous, .step = axis->step,
            .half = axis->half };
        step = 0;
        again = true;
    }
    if (axis->done)
        next = target;
    else if (axis->previous * direction < 0 && !again) {
        // The point has gone to the other side
        next = target;
        if (abs(remaining) > g_farAgain[a]) {
            next = axis->start = axis->current;
            axis->fast = axis->slowing = false;
        }
        else
            axis->done = true;
    }
    else if (abs(remaining) < NEAR) {
        next = target;
        axis->done = true;
    }
    else {
        next = axis->current + step;
        if (direction > 0 ? axis->previous >= 0 && next > target : next < target) {
            if (again)
                next = axis->current;
            else if (axis->slowing) {
                next = target;
                axis->done = true;
            }
        }
        else if (axis->previous * direction < 0) {
            next = axis->start = axis->current;
            axis->fast = axis->slowing = false;
        }
    }
    axis->previous = step;
    axis->current = next;
}

// The angles of a direction in the space of the torso: its X axis goes up, and its front is -Y
static void AnglesOf(Vector3 direction, int32_t angles[AXES]) {
    angles[YAW] = (int32_t)(atan2f(-direction.z, -direction.y) * UNITS / (2.0f * PI));
    angles[PITCH] = (int32_t)(-atan2f(direction.x, sqrtf(direction.y * direction.y + direction.z * direction.z)) * UNITS / (2.0f * PI));
}

// That of a point
static void KeepInReach(int32_t angles[AXES], uint32_t type, int32_t steps) {
    const float* reach = g_reach[type < sizeof(g_reach) / sizeof(g_reach[0]) ? type : 0];
    float yaw = g_yawLimits[steps >> 1] * reach[YAW];
    angles[YAW] = (int32_t)Clamp((float)angles[YAW], -yaw, yaw);
    float side = fabsf(cosf(angles[YAW] * 2.0f * PI / UNITS));
    angles[PITCH] = (int32_t)Clamp((float)angles[PITCH], -UP_LIMIT * reach[PITCH] * side, DOWN_LIMIT * side);
}

// That of a motion
static void KeepInNeck(CutscenePlayer_Gaze* gaze, int32_t angles[AXES]) {
    int32_t limit = NECK_YAW - gaze->steps * NECK_YAW_STEP, yaw = angles[YAW] > limit ? limit : angles[YAW] < -limit ? -limit : angles[YAW];
    if (abs(angles[YAW]) <= BEHIND || abs(gaze->side) != limit)
        gaze->side = yaw;
    angles[YAW] = gaze->side;
    if (angles[PITCH] > NECK_DOWN)
        angles[PITCH] = NECK_DOWN;
}

static int32_t StepTo(int32_t from, int32_t to, int32_t speed) {
    return to > from + speed ? from + speed : to < from - speed ? from - speed : to;
}

static Vector3 ToSpaceOf(Matrix world, Vector3 direction) {
    Vector3 x = { world.m0, world.m1, world.m2 }, y = { world.m4, world.m5, world.m6 }, z = { world.m8, world.m9, world.m10 };
    return (Vector3) { Vector3DotProduct(direction, Vector3Normalize(x)), Vector3DotProduct(direction, Vector3Normalize(y)),
        Vector3DotProduct(direction, Vector3Normalize(z)) };
}

static Vector3 PositionOf(Matrix world) {
    return (Vector3) { world.m12, world.m13, world.m14 };
}

// The world matrices of the torso and of a node of a character at the time of the player, posed by its motion only (node -1:
// the character itself). The pose that it has for the frame drawn isn't changed
static bool PoseAt(CutscenePlayer* player, uint32_t character, int node, Matrix* torso, Matrix* world, uint32_t* type) {
    CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    CutscenePlayer_Model kept = *model;
    model->pose = malloc((model->model.mesh.nodeCount + 1) * sizeof(Matrix));
    bool posed = model->pose != NULL;
    if (posed) {
        model->posed = model->programPosed = false;
        CutscenePose_ComputeBody(player, character);
        const Matrix* pose = CutscenePose_BodyWorld(player, character);
        Matrix transform = CutscenePose_CharacterTransform(player, character);
        *world = node >= 0 ? MatrixMultiply(pose[node], transform) : transform;
        if (torso != NULL)
            *torso = MatrixMultiply(pose[model->bodyNodes.torso], transform);
        if (type != NULL)
            *type = model->motionType;
    }
    free(model->pose);
    *model = kept;
    return posed;
}

static int FindDrawn(const CutscenePlayer* player, uint32_t idValue) {
    for (uint32_t i = 0; i < player->sequence.characterCount; i++) {
        if (player->sequence.characters[i].idValue == idValue && player->characterModels[i].model >= 0)
            return (int)i;
    }
    return -1;
}

// The position of a bone of a character of the cutscene (0xFFFFFFFF: its own), moved in the space of the bone
static bool BonePosition(CutscenePlayer* player, uint32_t idValue, uint32_t bone, Vector3 offset, Vector3* position) {
    int character = FindDrawn(player, idValue);
    if (character < 0)
        return false;
    const CutscenePlayer_Model* model = &player->models[player->characterModels[character].model];
    Matrix world;
    if (!PoseAt(player, (uint32_t)character, bone != 0xFFFFFFFF ? CutscenePose_BoneNode(model, (uint16_t)bone) : -1, NULL, &world, NULL))
        return false;
    *position = Vector3Transform(offset, world);
    return true;
}

// That of a thing that the program places: on the bone that it is attached to (e.g. the letter in the hand of Ryo in
// DJHN_03 of scene/01/d000), or where its script or the last call puts it
static bool PlacedPosition(CutscenePlayer* player, uint32_t idValue, Vector3* position) {
    uint32_t frame = CutscenePlayer_ProgramFrame(player);
    const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player->program, idValue, frame);
    if (attach != NULL && attach->parent != 0) {
        Matrix place = CutscenePose_AttachedPlace(player, attach, CutscenePlayer_Frame(player));
        return BonePosition(player, attach->parent, attach->node, (Vector3) { place.m12, place.m13, place.m14 }, position);
    }
    for (uint32_t i = 0; i < player->placedCount; i++) {
        const CutscenePlayer_Placed* placed = &player->placed[i];
        if (placed->idValue != idValue)
            continue;
        float place[3], angle[3];
        memcpy(place, placed->position, sizeof(place));
        memcpy(angle, placed->angle, sizeof(angle));
        if (!SCNCutscene_PlaceAt(&player->program, idValue, frame, place, angle))
            return false;
        *position = (Vector3) { place[0], place[1], place[2] };
        return true;
    }
    return false;
}

// What GetPosition gives of a character at the time of the player. Returns false if it isn't there
static bool SourcePosition(CutscenePlayer* player, uint32_t source, uint32_t node, Vector3* position) {
    return BonePosition(player, source, node, Vector3Zero(), position) || PlacedPosition(player, source, position);
}

// The point of a call in the world, at the time of the player. Returns false if the character it is from isn't there
static bool PointOf(CutscenePlayer* player, const SCNCutscene_LookAt* call, Vector3* point) {
    Vector3 from = { 0 };
    if (call->source != 0 && !SourcePosition(player, call->source, call->sourceNode, &from))
        return false;
    *point = Vector3Add((Vector3) { call->point[0], call->point[1], call->point[2] }, from);
    return true;
}

bool CutsceneLookAt_EyesPoint(CutscenePlayer* player, const SCNCutscene_Face* call, Vector3* point) {
    *point = (Vector3) { call->point[0], call->point[1], call->point[2] };
    if (!(call->known & 8) || call->source == 0)
        return (call->known & 8) != 0;
    if (player->eyesPoints == NULL && (player->eyesPoints = calloc(player->program.faceCount, sizeof(*player->eyesPoints))) == NULL)
        return false;
    CutscenePlayer_EyesPoint* kept = &player->eyesPoints[call - player->program.faces];
    if (!kept->done) {
        // Where the character was when the program read it: the eyes don't follow it
        float time = player->time;
        bool busy = player->clothBusy;
        player->clothBusy = true;
        player->time = SCNCutscene_DrawnFrame(call->sourceFrame) / AUTH_FRAME_RATE;
        Vector3 from;
        kept->known = SourcePosition(player, call->source, call->sourceNode, &from);
        player->clothBusy = busy;
        player->time = time;
        kept->done = true;
        if (kept->known)
            kept->point = (Vector3) { call->fixed & 1 ? point->x : point->x + from.x, call->fixed & 2 ? point->y : point->y + from.y,
                call->fixed & 4 ? point->z : point->z + from.z };
    }
    *point = kept->point;
    return kept->known;
}

static void StartTurn(CutscenePlayer_Gaze* gaze) {
    for (int a = 0; a < AXES; a++)
        gaze->axes[a] = (Axis) { .start = gaze->axes[a].current, .current = gaze->axes[a].current };
}

static void SetNeck(CutscenePlayer_Gaze* gaze, int32_t value) {
    gaze->free = value == SCNCUTSCENE_NECK_FREE;
    gaze->steps = gaze->free ? 0 : g_neckSteps[value];
}

float CutsceneLookAt_NeckSide(int32_t value) {
    return value == SCNCUTSCENE_NECK_FREE ? 0.0f : (NECK_YAW - g_neckSteps[value] * NECK_YAW_STEP) * 360.0f / UNITS;
}

// The turn of the head at the next frame, in the element of the frame
static void NextFrame(CutscenePlayer* player, uint32_t character, CutscenePlayer_Gaze* gaze, bool* on, bool* known) {
    const SCNCutscene* program = &player->program;
    uint32_t idValue = player->sequence.characters[character].idValue, called = SCNCutscene_ProgramFrame(gaze->turnCount);
    bool posed = false, there = false;
    Matrix torso, head;
    uint32_t type;
    int32_t own[AXES] = { 0, 0 }; // Where the motion looks
    for (; gaze->nextNeck < program->neckCount && program->necks[gaze->nextNeck].frame <= called; gaze->nextNeck++) {
        if (program->necks[gaze->nextNeck].character == idValue)
            SetNeck(gaze, program->necks[gaze->nextNeck].value);
    }
    for (;; gaze->nextCall++) {
        const SCNCutscene_LookAt* call = gaze->nextCall < program->lookCount ? &program->looks[gaze->nextCall] : NULL;
        bool now = call != NULL && call->frame <= called;
        if (now && call->character != idValue)
            continue;
        if (!posed && (now || gaze->looking || !gaze->free)) {
            posed = true;
            if (!PoseAt(player, character, player->models[player->characterModels[character].model].bodyNodes.head, &torso, &head, &type))
                return;
            AnglesOf(ToSpaceOf(torso, (Vector3) { head.m0, head.m1, head.m2 }), own);
        }
        if (!now)
            break;
        Vector3 point;
        if (call->mode < 0) {
            if (gaze->looking && !gaze->returning) {
                StartTurn(gaze);
                gaze->returning = true;
                SetMode(gaze, call->mode == -1 ? MODE_STOP : -call->mode);
            }
        }
        else if (PointOf(player, call, &point)) {
            gaze->point = point;
            if (call->restart || !gaze->looking || gaze->returning) {
                for (int a = 0; a < AXES && !gaze->looking; a++)
                    gaze->axes[a].current = gaze->followed ? gaze->axes[a].current : own[a];
                StartTurn(gaze);
                gaze->free = false;
                gaze->looking = true;
                gaze->returning = false;
                SetMode(gaze, call->mode);
                there = call->carried;
            }
        }
    }
    int32_t target[AXES];
    if (!gaze->looking) {
        if (gaze->free || !posed || type == DOG || type == CAT) {
            gaze->followed = false;
            return;
        }
        memcpy(target, own, sizeof(target));
        KeepInNeck(gaze, target);
        for (int a = 0; a < AXES; a++) {
            // At the start of the cutscene it isn't known where the head was: it is there at once
            int32_t from = gaze->followed ? gaze->axes[a].current : gaze->turnCount == 0 ? target[a] : own[a];
            gaze->axes[a].current = StepTo(from, target[a], a == YAW ? NECK_YAW_SPEED : NECK_PITCH_SPEED);
        }
        gaze->followed = true;
        *known = true;
        *on = memcmp(own, (int32_t[AXES]) { gaze->axes[YAW].current, gaze->axes[PITCH].current }, sizeof(own)) != 0;
        return;
    }
    gaze->followed = true;
    *on = *known = !gaze->free;
    if (gaze->returning)
        memcpy(target, own, sizeof(target));
    else
        AnglesOf(ToSpaceOf(torso, Vector3Subtract(gaze->point, PositionOf(head))), target);
    if (!gaze->free)
        KeepInReach(target, type, gaze->steps);
    bool done = true;
    for (int a = 0; a < AXES; a++) {
        if (gaze->atOnce || there) {
            gaze->axes[a].current = target[a];
            gaze->axes[a].done = true;
        }
        else
            Turn(&gaze->axes[a], target[a], gaze->speed, a);
        done = done && gaze->axes[a].done;
    }
    if (gaze->returning && done)
        gaze->looking = gaze->returning = false;
}

// Knows the turns up to a frame. Returns false on a memory error
static bool Advance(CutscenePlayer* player, uint32_t character, CutscenePlayer_Gaze* gaze, uint32_t frame) {
    if (frame < gaze->turnCount)
        return true;
    float time = player->time;
    bool busy = player->clothBusy, ok = true;
    player->clothBusy = true;
    while (ok && gaze->turnCount <= frame) {
        player->time = gaze->turnCount / AUTH_FRAME_RATE;
        bool on = false, known = false;
        NextFrame(player, character, gaze, &on, &known);
        uint32_t count = gaze->turnCount;
        ok = GrowArray_Reserve((void**)&gaze->turns, count, 256, sizeof(*gaze->turns));
        if (!ok)
            break;
        gaze->turns[count].on = on;
        gaze->turns[count].known = known;
        for (int a = 0; a < AXES; a++)
            gaze->turns[count].angles[a] = gaze->axes[a].current;
        gaze->turnCount++;
    }
    player->clothBusy = busy;
    player->time = time;
    return ok;
}

bool CutsceneLookAt_Direction(CutscenePlayer* player, uint32_t character, Vector3* direction) {
    const MT5Pose_Body* body = &player->models[player->characterModels[character].model].bodyNodes;
    if (player->gazeBusy || body->head < 0 || body->torso < 0)
        return false;
    if (player->gazes == NULL && (player->gazes = calloc(player->sequence.characterCount, sizeof(*player->gazes))) == NULL)
        return false;
    CutscenePlayer_Gaze* gaze = &player->gazes[character];
    uint32_t frame = CutscenePlayer_Frame(player);
    float part = player->time * AUTH_FRAME_RATE - frame;
    // Between two frames drawn by the game, if the cutscene has the second one
    uint32_t next = part > 0.01f && frame + 1 < player->sequence.duration ? frame + 1 : frame;
    player->gazeBusy = true;
    bool known = Advance(player, character, gaze, next);
    player->gazeBusy = false;
    if (!known || !gaze->turns[frame].known || !(gaze->turns[frame].on || (gaze->turns[next].known && gaze->turns[next].on)))
        return false;
    float angles[AXES];
    for (int a = 0; a < AXES; a++) {
        float from = (float)gaze->turns[frame].angles[a];
        angles[a] = (gaze->turns[next].known ? Lerp(from, (float)gaze->turns[next].angles[a], Clamp(part, 0.0f, 1.0f)) : from) * 2.0f * PI / UNITS;
    }
    *direction = (Vector3) { -sinf(angles[PITCH]), -cosf(angles[PITCH]) * cosf(angles[YAW]), -cosf(angles[PITCH]) * sinf(angles[YAW]) };
    return true;
}

void CutsceneLookAt_Free(CutscenePlayer* player) {
    for (uint32_t i = 0; player->gazes != NULL && i < player->sequence.characterCount; i++)
        free(player->gazes[i].turns);
    free(player->gazes);
    player->gazes = NULL;
    free(player->eyesPoints);
    player->eyesPoints = NULL;
}
