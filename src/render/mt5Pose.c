#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include "formats/animation/motn.h"
#include "render/mt5Mesh.h"
#include "render/mt5Pose.h"

// Bones of the motions that pose a body: the indices of the bones of the skeleton of the character type in the game
// (table at 0x0C2A22C4 of 1ST_READ.BIN). The motions of most characters use one numbering; those of a few (types 9,
// 15 and 19) number the bones after the first leg one or two lower. The dogs (type 18) and the cats (type 20) have a
// skeleton of their own, with hips, a neck and a tail, and their front legs as arms. 0 is no bone (it is the root)
typedef struct {
    uint8_t     pelvis;
    uint8_t     torso;
    uint8_t     headTarget; // Position of the head (of the neck of the animals): the torso turns to reach it
    uint8_t     head;
    uint8_t     lookTarget; // A point in front of the face: the head turns to look at it
    uint8_t     legs[2][3]; // Rotation of the thigh, position of the foot, rotation of the foot
    uint8_t     arms[2][4]; // Rotation of the shoulder and of the upper arm, position of the hand, rotation of the hand
    uint8_t     last;       // Highest bone, to recognize the numbering
    uint8_t     positions[7]; // The bones with a position: the hips and the targets, to recognize the numbering
    // Bend of the knees and the elbows (one rotation around Z), in the raw motions, which have no targets
    uint8_t     knees[2];
    uint8_t     elbows[2];
    Vector3     torsoRest;  // Rotation of the torso at rest, in turns, as the node 0x01 of the models
    Vector3     kneeAxis;   // Direction of the bend of the knees in the space of the thigh
    uint8_t     hips[2];    // Rotation of the hips, between the pelvis and the thighs
    uint8_t     neck;       // Rotation of the neck
    float       neckJoint;  // Rotation around Z of the neck after the one of the motion, in turns (the joint of the neck
                            // of the skeleton, which no target turns)
    uint8_t     tail[3];
    uint8_t     ears[2];    // Of the -Y and +Y sides of the head
} BoneSet;

// The knees of the people bend to the front (+Y of the thigh), the knees of the animals and the elbows to the back (-Y):
// the side of the bend is byte 2 of the bone of the knee or the elbow in the skeletons of the game (code at 0x0C109B60)
static const BoneSet g_human = { 1, 18, 20, 21, 23, { { 5, 8, 9 }, { 12, 15, 16 } }, { { 25, 26, 29, 30 }, { 31, 32, 35, 36 } }, 36,
    { 0, 8, 15, 20, 23, 29, 35 }, { 7, 14 }, { 28, 34 }, { 0.25f, 0.0f, 0.25f }, { 0.0f, 1.0f, 0.0f } };
static const BoneSet g_other = { 1, 16, 18, 19, 21, { { 5, 8, 9 }, { 11, 14, 15 } }, { { 23, 24, 27, 28 }, { 29, 30, 33, 34 } }, 34,
    { 0, 8, 14, 18, 21, 27, 33 }, { 7, 13 }, { 26, 32 }, { 0.25f, 0.0f, 0.25f }, { 0.0f, 1.0f, 0.0f } };
// The animals: bones 1-3 the pelvis, 4-9 and 10-15 the hind legs (hip, thigh, two joints, position of the foot,
// rotation of the foot), 16-18 the tail, 19-21 the torso (21 the position of the neck), 22-24 the neck, 25-27 the head
// (27 the look position), 28-30 the ears (29 and 30), 31-36 and 37-42 the front legs (shoulder, upper arm, two joints,
// position of the paw, rotation of the paw). The first hind leg and the first ear are on the +Z and -Y sides for the
// dogs, on the -Z and +Y sides for the cats. The neck turns by 46.45 degrees more than its rotation in the motions in
// both skeletons; the torso of the dogs rests turned by -1.67 degrees around Z
static const BoneSet g_dog = { 1, 19, 21, 25, 27, { { 5, 8, 9 }, { 11, 14, 15 } }, { { 31, 32, 35, 36 }, { 37, 38, 41, 42 } }, 42,
    { 0, 8, 14, 21, 27, 35, 41 }, { 0, 0 }, { 0, 0 }, { 0.75f, 88.33f / 360.0f, 0.75f }, { 0.0f, -1.0f, 0.0f }, { 4, 10 }, 22,
    46.45f / 360.0f, { 16, 17, 18 }, { 29, 30 } };
static const BoneSet g_cat = { 1, 19, 21, 25, 27, { { 11, 14, 15 }, { 5, 8, 9 } }, { { 31, 32, 35, 36 }, { 37, 38, 41, 42 } }, 42,
    { 0, 8, 14, 21, 27, 35, 41 }, { 0, 0 }, { 0, 0 }, { 0.0f, 0.25f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { 10, 4 }, 22,
    46.45f / 360.0f, { 16, 17, 18 }, { 30, 29 } };

#define MT5POSE_BONE_ROOT 0
// Height of the hips of a person standing: the hips of the template 0 of the skeleton of the game (table at 0x0C2A22C4
// of 1ST_READ.BIN)
static const float g_standingHips = 1.15f;
#define MT5POSE_TYPE_DOG 18
#define MT5POSE_TYPE_CAT 20

// The motions of a few character types (4: GAK, JAK; 5: GEN, GIW; 7: JIJ; 19: PNW) have the bones of the two arms
// swapped: the first arm of the set is the one of the +Z side, on the same side as the first leg
static bool SwappedArms(const MOTN_Motion* motion) {
    return motion->type == 4 || motion->type == 5 || motion->type == 7 || motion->type == 19;
}

// Direction of the bend of the elbows in the space of the upper arm: to the back
static const Vector3 g_elbowAxis = { 0.0f, -1.0f, 0.0f };

// The rotation of the torso (bone 18) at rest of the people is (0.25, 0, 0.25) turns, as the node 0x01 of most models:
// the X axis up. Most motions of Ryo have (0, 0.25, 0) instead, the X axis to the front, with the same Z axis (the
// side): the torso is then turned to the position of the head (see Aim). The torso of the animals rests at (0, 0.25, 0)
// Rotation of the pelvis (bone 1) in the rest of the motions, in turns: the pelvis as in the models
static const Vector3 g_pelvisRest = { 0.0f, 0.25f, 0.0f };

// a * b with column vectors: b is applied first
static Matrix Mul(Matrix a, Matrix b) {
    return MatrixMultiply(b, a);
}

static Vector3 Origin(Matrix m) {
    return (Vector3) { m.m12, m.m13, m.m14 };
}

static Matrix RotationOf(Matrix m) {
    m.m12 = m.m13 = m.m14 = 0.0f;
    return m;
}

// Translation and rotation
static Matrix Place(Vector3 position, Matrix rotation) {
    rotation.m12 = position.x;
    rotation.m13 = position.y;
    rotation.m14 = position.z;
    return rotation;
}

static Vector3 Rotate(Matrix rotation, Vector3 v) {
    return Vector3Transform(v, RotationOf(rotation));
}

// Rotation in turns around X, then Y, then Z, as the nodes of the models
static Matrix Euler(Vector3 turns) {
    float k = 2.0f * PI;
    return Mul(Mul(MatrixRotateZ(turns.z * k), MatrixRotateY(turns.y * k)), MatrixRotateX(turns.x * k));
}

// Smallest rotation that turns the direction from to the direction to
static Matrix Swing(Vector3 from, Vector3 to) {
    from = Vector3Normalize(from);
    to = Vector3Normalize(to);
    float dot = Vector3DotProduct(from, to);
    if (dot > 0.99999f || Vector3Length(from) == 0.0f || Vector3Length(to) == 0.0f)
        return MatrixIdentity();
    if (dot < -0.99999f) {
        Vector3 axis = Vector3CrossProduct(from, fabsf(from.x) < 0.9f ? (Vector3) { 1, 0, 0 } : (Vector3) { 0, 1, 0 });
        return MatrixRotate(Vector3Normalize(axis), PI);
    }
    return QuaternionToMatrix(QuaternionFromVector3ToVector3(from, to));
}

// Rotation whose X axis is x and whose Y axis is y made perpendicular to x
static Matrix Basis(Vector3 x, Vector3 y) {
    x = Vector3Normalize(x);
    y = Vector3Normalize(Vector3Subtract(y, Vector3Scale(x, Vector3DotProduct(x, y))));
    Vector3 z = Vector3CrossProduct(x, y);
    Matrix m = MatrixIdentity();
    m.m0 = x.x; m.m1 = x.y; m.m2 = x.z;
    m.m4 = y.x; m.m5 = y.y; m.m6 = y.z;
    m.m8 = z.x; m.m9 = z.y; m.m10 = z.z;
    return m;
}

// Turn that points an axis of a rotation (given in its own space) to a direction, keeping another one, perpendicular to
// it, as close as it can. Used for the torso and the head, whose rotations in the motions use several conventions a
// quarter or half turn apart around their long axis, all with the same Z axis (the side of the torso, the top of the
// head): the torso is (0, 90, 0) degrees in most motions of Ryo but (90, 0, 90) in others, and the face of the head
// is to the front, to a side or to the back (e.g. (90, 0, 90) instead of the usual (-90, 0, -90) in AKI_AKI_PORI_ST/LP/EN).
// The smallest turn to the direction, which can be half a turn around any axis, would twist the torso or leave the head
// upside down
static Matrix Aim(Matrix rotation, Vector3 aimLocal, Vector3 keepLocal, Vector3 direction) {
    Vector3 aim = Rotate(rotation, aimLocal);
    Vector3 keep = Rotate(rotation, keepLocal);
    Vector3 side = Vector3CrossProduct(keep, direction);
    if (Vector3Length(direction) < 1e-5f || Vector3Length(side) < 1e-4f * Vector3Length(keep) * Vector3Length(direction))
        return Swing(aim, direction);
    return Mul(Basis(direction, keep), MatrixTranspose(Basis(aim, keep)));
}

// Turn that points the X axis of a head (the face) to a direction, keeping its Z axis (the top of the head)
static Matrix LookAt(Matrix head, Vector3 direction) {
    return Aim(head, (Vector3) { 1.0f, 0.0f, 0.0f }, (Vector3) { 0.0f, 0.0f, 1.0f }, direction);
}

// Local matrix of a node with another rotation: scale, rotation, translation
static Matrix LocalWith(const MT5Mesh_Node* node, Matrix rotation) {
    return Place(node->position, Mul(rotation, MatrixScale(node->scale.x, node->scale.y, node->scale.z)));
}

static Matrix LocalRotation(const MT5Mesh_Node* node) {
    return RotationOf(MT5Mesh_NodeMatrix(&(MT5Mesh_Node) { -1, 0, { 0 }, node->rotation, { 1.0f, 1.0f, 1.0f } }));
}

// The first of two IDs that the model has
static int32_t FindEither(const MT5Mesh* mesh, uint32_t id, uint32_t other, uint32_t parentID) {
    int32_t node = MT5Mesh_FindNode(mesh, id, MT5MESH_ANY_PARENT);
    return node >= 0 ? node : MT5Mesh_FindNode(mesh, other, parentID);
}

static bool IsChild(const MT5Mesh* mesh, int32_t child, int32_t parent) {
    return child >= 0 && parent >= 0 && mesh->nodes[child].parent == parent;
}

bool MT5Pose_FindBody(const MT5Mesh* mesh, MT5Pose_Body* body) {
    body->torso = MT5Mesh_FindNode(mesh, 0x01, MT5MESH_ANY_PARENT);
    body->pelvis = MT5Mesh_FindNode(mesh, 0x0E, 0x01);
    // Some old models (e.g. KOB_L.chrm) have the head 3 under the torso, and the hands 7 and 0xC. Others have both hands:
    // 7 and 0xC under the forearms, with 0xFFBF and 0xFFBE (and the fingers) under them (e.g. fub_m.mt5 and kok_m.mt5,
    // Fukusan and Lan Di): the hand is the child of the forearm
    body->head = FindEither(mesh, 0xFFBD, 0x03, 0x01);
    const uint32_t legs[2][3] = { { 0x10, 0x11, 0x12 }, { 0x15, 0x16, 0x17 } };
    const uint32_t arms[2][4] = { { 0x09, 0x0A, 0x0B, 0xFFBE }, { 0x04, 0x05, 0x06, 0xFFBF } };
    const uint32_t oldHands[2] = { 0x0C, 0x07 };
    // The animals (e.g. KC1_M.chrm, a kitten) have hips between the pelvis and the thighs, a neck between the torso and
    // the head, and a tail
    const uint32_t hips[2] = { 0x0F, 0x14 };
    body->neck = body->head >= 0 && IsChild(mesh, body->head, MT5Mesh_FindNode(mesh, 0x02, 0x01)) ? mesh->nodes[body->head].parent : -1;
    body->tail[0] = MT5Mesh_FindNode(mesh, 0x37, 0x0E);
    body->tail[1] = MT5Mesh_FindNode(mesh, 0x38, 0x37);
    body->tail[2] = MT5Mesh_FindNode(mesh, 0x39, 0x38);
    body->ears[0] = MT5Mesh_FindNode(mesh, 0x3A, 0xFFBD);
    body->ears[1] = MT5Mesh_FindNode(mesh, 0x3B, 0xFFBD);
    bool found = body->torso >= 0 && body->pelvis >= 0 && body->head >= 0;
    for (int side = 0; side < 2; side++) {
        body->hips[side] = -1;
        for (int i = 0; i < 3; i++) {
            body->legs[side][i] = MT5Mesh_FindNode(mesh, legs[side][i], i == 0 ? 0x0E : legs[side][i - 1]);
            if (i == 0 && body->legs[side][i] < 0) {
                body->hips[side] = MT5Mesh_FindNode(mesh, hips[side], 0x0E);
                body->legs[side][i] = MT5Mesh_FindNode(mesh, legs[side][i], hips[side]);
            }
            // A few bodies have a thigh under the other one (0x10 under 0x15 in joj_m.mt5, Etsuko): it turns from the
            // pelvis (see ComputeFrame)
            if (i == 0 && body->legs[side][i] < 0)
                body->legs[side][i] = MT5Mesh_FindNode(mesh, legs[side][i], legs[1 - side][0]);
            found = found && body->legs[side][i] >= 0;
        }
        for (int i = 0; i < 4; i++) {
            if (i < 3)
                body->arms[side][i] = MT5Mesh_FindNode(mesh, arms[side][i], i == 0 ? 0x01 : arms[side][i - 1]);
            else {
                body->arms[side][i] = MT5Mesh_FindNode(mesh, arms[side][i], arms[side][2]);
                if (body->arms[side][i] < 0)
                    body->arms[side][i] = MT5Mesh_FindNode(mesh, oldHands[side], arms[side][2]);
            }
            // Some animals have no shoulder, the upper arm under the torso (e.g. DG1_M.chrm, the dog of
            // scene/03/dxms/xmas.pks): the rotation of the shoulder of the motions is then left out
            if (i == 1 && body->arms[side][0] < 0 && body->tail[0] >= 0)
                body->arms[side][1] = MT5Mesh_FindNode(mesh, arms[side][1], 0x01);
            found = found && (body->arms[side][i] >= 0 || (i == 0 && body->tail[0] >= 0));
        }
        // The IK takes the thigh, the shin and the foot as a chain, also the upper arm, the forearm and the hand
        found = found && IsChild(mesh, body->legs[side][1], body->legs[side][0]) && IsChild(mesh, body->legs[side][2], body->legs[side][1]) &&
            IsChild(mesh, body->arms[side][2], body->arms[side][1]) && IsChild(mesh, body->arms[side][3], body->arms[side][2]);
    }
    return found;
}

static bool IsPositionBone(const BoneSet* set, uint32_t bone) {
    for (size_t i = 0; i < sizeof(set->positions); i++) {
        if (set->positions[i] == bone)
            return true;
    }
    return false;
}

// Whether every channel of the motion is in the set: the positions are those of its targets, and the bones are not past
// its last one
static bool FitsBoneSet(const MOTN_Motion* motion, const BoneSet* set) {
    for (uint32_t i = 0; i < motion->channelCount; i++) {
        const MOTN_Channel* channel = &motion->channels[i];
        bool position = channel->axis <= MOTN_POSITION_Z;
        if (channel->bone > set->last || (position != IsPositionBone(set, channel->bone) && channel->bone != MT5POSE_BONE_ROOT))
            return false;
    }
    return motion->channelCount > 0;
}

// Some motions leave out bones: the rotations of the hands (e.g. AKI_AKI_L_STAND), or every bone but those of an arm or
// of the upper body (e.g. AKI_UDE_AISATU), so the set is recognized by the bones the motion has. The animals have the
// set of their type; the raw motions of the cat (type 16, EXB_CAT_*) have other joints and fit none
static const BoneSet* FindBoneSet(const MOTN_Motion* motion) {
    if (motion->kind == MOTN_SAMPLED)
        return NULL;
    if (motion->type == MT5POSE_TYPE_DOG || motion->type == MT5POSE_TYPE_CAT) {
        const BoneSet* set = motion->type == MT5POSE_TYPE_DOG ? &g_dog : &g_cat;
        return motion->kind == MOTN_KEYFRAME && FitsBoneSet(motion, set) ? set : NULL;
    }
    // The bones of a part of the body can be in both sets: the character types of the second one try it first
    bool other = motion->type == 9 || motion->type == 15 || motion->type == 19;
    const BoneSet* sets[2] = { other ? &g_other : &g_human, other ? &g_human : &g_other };
    for (int i = 0; i < 2; i++) {
        if (FitsBoneSet(motion, sets[i]))
            return sets[i];
    }
    return NULL;
}

// Number of nodes of a sampled motion, 0 if it is not one or it is not decoded
static uint32_t SampledNodes(const MOTN_Motion* motion) {
    if (motion->kind != MOTN_SAMPLED)
        return 0;
    uint32_t nodes = 0;
    for (uint32_t i = 0; i < motion->channelCount; i++) {
        if (motion->channels[i].bone + 1u > nodes)
            nodes = motion->channels[i].bone + 1u;
    }
    return nodes;
}

bool MT5Pose_CanPose(const MOTN_Motion* motion) {
    return FindBoneSet(motion) != NULL;
}

// Position (or rotation) of a bone at a frame. found is set if the motion has a channel of it
static Vector3 BoneValue(const MOTN_Motion* motion, uint32_t bone, bool position, float frame, bool* found) {
    float values[3] = { 0 };
    bool any = false;
    for (int axis = 0; axis < 3; axis++) {
        const MOTN_Channel* channel = MOTN_FindChannel(motion, bone, (MOTN_Axis)(axis + (position ? MOTN_POSITION_X : MOTN_ROTATION_X)));
        if (channel != NULL) {
            values[axis] = MOTN_ChannelValue(channel, frame);
            any = true;
        }
    }
    if (found != NULL)
        *found = any;
    return (Vector3) { values[0], values[1], values[2] };
}

Vector3 MT5Pose_HipsPosition(const MOTN_Motion* motion, float frame) {
    return FindBoneSet(motion) != NULL ? BoneValue(motion, MT5POSE_BONE_ROOT, true, frame, NULL) : Vector3Zero();
}

// Changes the angles of the rotation of a bone seen in a mirror: each one by its sign, plus an offset in turns
typedef struct {
    float   signs[3];
    float   offsets[3];
} Mirroring;

// The rules of the game (table at 0x0C2A24EC of 1ST_READ.BIN and code at 0x0C103DF8): each bone of its skeletons has the
// number of one of them, by the axis of the bone on the side of the body
static const Mirroring g_mirrorUpright = { { 1.0f, -1.0f, -1.0f }, { 0.0f, 0.0f, 0.0f } };     // Hips and feet
static const Mirroring g_mirrorTrunk = { { -1.0f, -1.0f, -1.0f }, { 0.0f, -0.5f, 0.0f } };     // Pelvis and torso
static const Mirroring g_mirrorHead = { { -1.0f, -1.0f, 1.0f }, { -0.5f, 0.0f, 0.0f } };
static const Mirroring g_mirrorLimb = { { -1.0f, -1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };        // Thighs, arms and hands

// The same bone of the other side of the body, and the rule of its rotation (NULL: it stays as it is)
static uint8_t MirrorBone(const BoneSet* set, uint8_t bone, const Mirroring** rule) {
    *rule = NULL;
    if (bone == MT5POSE_BONE_ROOT)
        *rule = &g_mirrorUpright;
    else if (bone == set->pelvis || bone == set->torso)
        *rule = &g_mirrorTrunk;
    else if (bone == set->head)
        *rule = &g_mirrorHead;
    for (int side = 0; side < 2; side++) {
        for (int i = 0; i < 3; i++) {
            if (bone == set->legs[side][i]) {
                *rule = i == 2 ? &g_mirrorUpright : &g_mirrorLimb;
                return set->legs[1 - side][i];
            }
        }
        for (int i = 0; i < 4; i++) {
            if (bone == set->arms[side][i]) {
                *rule = &g_mirrorLimb;
                return set->arms[1 - side][i];
            }
        }
        if (bone == set->knees[side])
            return set->knees[1 - side];
        if (bone == set->elbows[side])
            return set->elbows[1 - side];
    }
    return bone;
}

// The bones of the two sides change places, and the positions go to the other side of the body (-X)
bool MT5Pose_Mirror(const MOTN_Motion* motion, MOTN_Motion* mirrored) {
    const BoneSet* set = FindBoneSet(motion);
    if (set != &g_human && set != &g_other)
        return false;
    uint32_t keyCount = 0;
    for (uint32_t i = 0; i < motion->channelCount; i++)
        keyCount += motion->channels[i].keyCount;
    *mirrored = *motion;
    mirrored->channels = malloc((motion->channelCount + 1) * sizeof(MOTN_Channel));
    mirrored->keys = malloc((keyCount + 1) * sizeof(MOTN_Key));
    if (mirrored->channels == NULL || mirrored->keys == NULL) {
        MOTN_FreeMotion(mirrored);
        return false;
    }
    MOTN_Key* keys = mirrored->keys;
    for (uint32_t i = 0; i < motion->channelCount; i++) {
        const MOTN_Channel* channel = &motion->channels[i];
        const Mirroring* rule;
        mirrored->channels[i] = *channel;
        mirrored->channels[i].bone = MirrorBone(set, channel->bone, &rule);
        mirrored->channels[i].keys = keys;
        float sign = 1.0f, offset = 0.0f;
        if (channel->axis <= MOTN_POSITION_Z)
            sign = channel->axis == MOTN_POSITION_X ? -1.0f : 1.0f;
        else if (rule != NULL) {
            sign = rule->signs[channel->axis - MOTN_ROTATION_X];
            offset = rule->offsets[channel->axis - MOTN_ROTATION_X];
        }
        for (uint32_t k = 0; k < channel->keyCount; k++, keys++) {
            *keys = channel->keys[k];
            keys->value = sign * keys->value + offset;
            keys->in *= sign;
            keys->out *= sign;
        }
    }
    return true;
}

bool MT5Pose_ReadMotion(const MOTN_Bank* bank, uint32_t index, MOTN_Motion* motion) {
    if (!MOTN_ReadMotion(bank, index, motion))
        return false;
    MOTN_Motion mirrored;
    if (motion->mirrored && MT5Pose_Mirror(motion, &mirrored)) {
        MOTN_FreeMotion(motion);
        *motion = mirrored;
    }
    return true;
}

// Rotation of a bone, or the given one if the motion doesn't have it
static Matrix BoneRotationOr(const MOTN_Motion* motion, uint32_t bone, float frame, Matrix rest) {
    bool found;
    Vector3 turns = BoneValue(motion, bone, false, frame, &found);
    return found ? Euler(turns) : rest;
}

// Rotation of a bone, or the rotation of the node in the file if the motion doesn't have it
static Matrix BoneRotation(const MOTN_Motion* motion, uint32_t bone, float frame, const MT5Mesh_Node* node) {
    return BoneRotationOr(motion, bone, frame, LocalRotation(node));
}

// Rotation of a knee or an elbow without target, the one of the node in the file if the set has no bone for it
static Matrix JointRotation(const MOTN_Motion* motion, uint32_t bone, float frame, const MT5Mesh_Node* node) {
    return bone != MT5POSE_BONE_ROOT ? BoneRotation(motion, bone, frame, node) : LocalRotation(node);
}

// Bends a limb of two segments (upper, mid and end nodes, each one the child of the previous one) so that the end
// reaches the target, or gets as close as it can. The upper node is at its place with its rotation before the bend, which
// is turned to point the limb to the target: the mid one bends towards the given axis of the turned upper one (e.g. a
// knee bends to the front of the thigh, also when the leg is raised to kick). Sets the world matrices of the upper and mid
// nodes
static void SolveLimb(const MT5Mesh* mesh, Matrix* world, int32_t upper, int32_t mid, int32_t end, Vector3 target, Vector3 bendAxis) {
    Vector3 joint = Origin(world[upper]);
    Matrix rotation = RotationOf(world[upper]);
    Vector3 midLocal = mesh->nodes[mid].position;
    Vector3 endLocal = mesh->nodes[end].position;
    float a = Vector3Length(midLocal), b = Vector3Length(endLocal);
    if (a <= 0.0f || b <= 0.0f)
        return;

    Vector3 toTarget = Vector3Subtract(target, joint);
    float distance = Vector3Length(toTarget);
    Vector3 direction = distance > 1e-5f ? Vector3Scale(toTarget, 1.0f / distance) : Vector3Normalize(Rotate(rotation, midLocal));
    distance = Clamp(distance, fabsf(a - b) + 1e-4f, a + b - 1e-4f);
    // The limb bends around the hinge axis of the upper node, perpendicular to the limb and to the bend axis. Only that
    // axis of the rotation counts: the motions turn the upper arm by any angle around it (e.g. about 0 instead of the
    // usual half turn in JIJ_WAN_AT1_WANTOJIDOUHANBAIKI_0100), which would twist the limb if it were swung to the target
    Vector3 limbLocal = Vector3Normalize(midLocal);
    Vector3 hingeLocal = Vector3CrossProduct(limbLocal, bendAxis);
    Vector3 hinge = Rotate(rotation, hingeLocal);
    hinge = Vector3Subtract(hinge, Vector3Scale(direction, Vector3DotProduct(hinge, direction)));
    bool hinged = Vector3Length(hingeLocal) > 1e-4f && Vector3Length(hinge) > 1e-4f;
    Vector3 bend;
    if (hinged) {
        hinge = Vector3Normalize(hinge);
        bend = Vector3CrossProduct(hinge, direction);
    }
    else {
        // The hinge points to the target: the bend goes to the axis, without its part along the direction to the target
        bend = Rotate(Mul(Swing(Rotate(rotation, midLocal), direction), rotation), bendAxis);
        bend = Vector3Subtract(bend, Vector3Scale(direction, Vector3DotProduct(bend, direction)));
        if (Vector3Length(bend) < 1e-4f)
            bend = Vector3Perpendicular(direction);
        bend = Vector3Normalize(bend);
    }
    float along = (a * a - b * b + distance * distance) / (2.0f * distance);
    float height = sqrtf(fmaxf(a * a - along * along, 0.0f));
    Vector3 knee = Vector3Add(joint, Vector3Add(Vector3Scale(direction, along), Vector3Scale(bend, height)));

    // The upper node points to the knee, with its hinge axis on the hinge
    if (hinged)
        rotation = Mul(Mul(Basis(Vector3Subtract(knee, joint), hinge),
            MatrixTranspose(Basis(Rotate(rotation, limbLocal), Rotate(rotation, hingeLocal)))), rotation);
    else
        rotation = Mul(Swing(Rotate(rotation, midLocal), Vector3Subtract(knee, joint)), rotation);
    world[upper] = Place(joint, Mul(rotation, MatrixScale(mesh->nodes[upper].scale.x, mesh->nodes[upper].scale.y, mesh->nodes[upper].scale.z)));
    Vector3 midPosition = Vector3Add(joint, Rotate(rotation, midLocal));
    Matrix midRotation = Mul(rotation, LocalRotation(&mesh->nodes[mid]));
    Vector3 reached = Vector3Add(joint, Vector3Scale(direction, distance));
    midRotation = Mul(Swing(Rotate(midRotation, endLocal), Vector3Subtract(reached, midPosition)), midRotation);
    world[mid] = Place(midPosition, midRotation);
}

// Mix of two matrices: the position and the scale of the axes go straight, the rotation by the shortest way
static Matrix Blend(Matrix a, Matrix b, float t) {
    Vector3 axesA[3] = { { a.m0, a.m1, a.m2 }, { a.m4, a.m5, a.m6 }, { a.m8, a.m9, a.m10 } };
    Vector3 axesB[3] = { { b.m0, b.m1, b.m2 }, { b.m4, b.m5, b.m6 }, { b.m8, b.m9, b.m10 } };
    float scale[3];
    for (int i = 0; i < 3; i++) {
        float lengthA = Vector3Length(axesA[i]), lengthB = Vector3Length(axesB[i]);
        scale[i] = Lerp(lengthA, lengthB, t);
        if (lengthA > 0.0f)
            axesA[i] = Vector3Scale(axesA[i], 1.0f / lengthA);
        if (lengthB > 0.0f)
            axesB[i] = Vector3Scale(axesB[i], 1.0f / lengthB);
    }
    // A mirrored node (negative scale) keeps its third axis reversed
    if (Vector3DotProduct(Vector3CrossProduct(axesA[0], axesA[1]), axesA[2]) < 0.0f)
        scale[2] = -scale[2];
    Matrix rotationA = Basis(axesA[0], axesA[1]), rotationB = Basis(axesB[0], axesB[1]);
    Quaternion q = QuaternionSlerp(QuaternionFromMatrix(rotationA), QuaternionFromMatrix(rotationB), t);
    Matrix result = Mul(QuaternionToMatrix(q), MatrixScale(scale[0], scale[1], scale[2]));
    return Place(Vector3Lerp(Origin(a), Origin(b), t), result);
}

// The motion that poses a part of the body, with its bones and its frame
typedef struct {
    const MOTN_Motion*  motion;
    const BoneSet*      bones;
    float               frame;
    bool                swapped;    // SwappedArms
    Vector3             offset;     // Added to its positions: from its hips to those of the motion of the body
} Source;

// The world matrix of the torso: at the hips, turned so that the head (head, in the space of the torso) reaches its
// position (moved by headOffset), keeping the side of the torso (Z axis) of the motion
static Matrix TorsoPlace(const Source* torsoFrom, const Source* headFrom, Vector3 headOffset, Vector3 hips, Matrix root,
    Vector3 head) {
    Matrix rotation = Mul(root, BoneRotationOr(torsoFrom->motion, torsoFrom->bones->torso, torsoFrom->frame,
        Euler(torsoFrom->bones->torsoRest)));
    bool found;
    Vector3 headTarget = Vector3Add(BoneValue(headFrom->motion, headFrom->bones->headTarget, true, headFrom->frame, &found),
        headOffset);
    if (found)
        rotation = Mul(Aim(rotation, head, (Vector3) { 0.0f, 0.0f, 1.0f }, Vector3Subtract(headTarget, hips)), rotation);
    return Place(hips, rotation);
}

// The head under the torso, looking where the motion says: the face looks to the X axis of the head, turned to the look
// position from where the head is (code at 0x0C103388 of 1ST_READ.BIN; cutsceneLookAt.c limits it): when the rigid torso can't
// bring the head to its position (e.g. 0.26 from the hips at the frame 4 of AK_TA_SY_F), the head looks from where it ends.
// look: the direction where it looks instead, NULL if the motion decides it
static Matrix HeadPlace(const Source* from, const MT5Mesh_Node* node, Matrix parentWorld, const Vector3* look) {
    Matrix world = Mul(parentWorld, LocalWith(node, BoneRotation(from->motion, from->bones->head, from->frame, node)));
    bool found;
    Vector3 lookTarget = Vector3Add(BoneValue(from->motion, from->bones->lookTarget, true, from->frame, &found), from->offset);
    Vector3 head = Origin(world);
    if (look != NULL)
        return Place(head, Mul(LookAt(world, *look), RotationOf(world)));
    return found ? Place(head, Mul(LookAt(world, Vector3Subtract(lookTarget, head)), RotationOf(world))) : world;
}

static Matrix ShoulderRotation(const Source* from, int side, const MT5Mesh_Node* node) {
    return BoneRotation(from->motion, from->bones->arms[from->swapped ? 1 - side : side][0], from->frame, node);
}

// The arm of a side in a motion, before it is bent
typedef struct {
    Matrix  upper;      // World matrix of the upper arm
    Matrix  forearm;    // Local matrices
    Matrix  hand;
    bool    found;      // Whether the motion has a target for the hand
    Vector3 target;
} ArmPose;

// toBody: moves the targets to the space of the motion of the body
static ArmPose ArmPlace(const Source* from, const MT5Mesh* mesh, const int32_t* arm, int side, Matrix parentWorld, Matrix toBody) {
    int source = from->swapped ? 1 - side : side;
    const uint8_t* bones = from->bones->arms[source];
    const MT5Mesh_Node* upper = &mesh->nodes[arm[1]], * forearm = &mesh->nodes[arm[2]], * hand = &mesh->nodes[arm[3]];
    ArmPose pose;
    pose.upper = Mul(parentWorld, LocalWith(upper, BoneRotation(from->motion, bones[1], from->frame, upper)));
    pose.forearm = LocalWith(forearm, JointRotation(from->motion, from->bones->elbows[source], from->frame, forearm));
    // The rotation of the hand is relative to the forearm
    pose.hand = LocalWith(hand, BoneRotation(from->motion, bones[3], from->frame, hand));
    pose.target = Vector3Transform(BoneValue(from->motion, bones[2], true, from->frame, &pose.found), toBody);
    return pose;
}

// The arm between those of the motion of the body and of the second motion: the rotations by the shortest way, the
// targets straight. Without a target in one of them only, its hand is where the arm leaves it
static ArmPose MixArms(ArmPose a, ArmPose b, float weight) {
    if (a.found != b.found) {
        ArmPose* without = a.found ? &b : &a;
        without->target = Origin(Mul(Mul(without->upper, without->forearm), without->hand));
        without->found = true;
    }
    return (ArmPose) { Blend(a.upper, b.upper, weight), Blend(a.forearm, b.forearm, weight), Blend(a.hand, b.hand, weight),
        a.found, Vector3Lerp(a.target, b.target, weight) };
}

// The pose at a frame, from the values of the channels at that frame
static bool ComputeFrame(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, const BoneSet* bones,
    float frame, const MT5Pose_Reach* reach, Matrix* world) {
    bool* done = calloc(mesh->nodeCount + 1, sizeof(bool));
    Matrix* bind = malloc((mesh->nodeCount + 1) * sizeof(Matrix));
    if (done == NULL || bind == NULL) {
        free(done);
        free(bind);
        return false;
    }
    // The pose of the file, without the changes of the meshes for the view (e.g. the arms opened), in the space of the
    // parent of the torso: the motions place the torso, and the root of a few models is turned (e.g. 180 degrees around
    // Y in OGM_L.chrm)
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        int32_t parent = mesh->nodes[i].parent;
        Matrix local = MT5Mesh_NodeMatrix(&mesh->nodes[i]);
        bind[i] = parent >= 0 ? Mul(bind[parent], local) : local;
    }
    // The motions of a part of the body don't place the hips: they stay at the height of the torso in the file
    float torsoHeight = bind[body->torso].m13;
    int32_t base = mesh->nodes[body->torso].parent;
    if (base >= 0) {
        Matrix inverse = MatrixInvert(bind[base]);
        for (uint32_t i = 0; i < mesh->nodeCount; i++)
            bind[i] = Mul(inverse, bind[i]);
    }
    // The torso of the motions of the people rests at (90, 0, 90) degrees, as in most models. A few have another rest,
    // the whole body turned (e.g. (270, 0, 90) in BAT_L.chrm, turned 180 degrees around Y): the turn is removed as the
    // one of the root
    Matrix turn = Mul(RotationOf(bind[body->torso]), MatrixTranspose(Euler(bones->torsoRest)));
    for (uint32_t i = 0; i < mesh->nodeCount; i++)
        bind[i] = Mul(MatrixTranspose(turn), bind[i]);

    bool placed;
    Vector3 hips = BoneValue(motion, MT5POSE_BONE_ROOT, true, frame, &placed);
    if (!placed)
        hips = (Vector3) { 0.0f, torsoHeight, 0.0f };
    Matrix root = Euler(BoneValue(motion, MT5POSE_BONE_ROOT, false, frame, NULL));
    bool swappedArms = SwappedArms(motion);
    // A second motion for a part of the body of a person (code at 0x0C103A68 of 1ST_READ.BIN: the bones from the bone of
    // the motion module take its second motion), over the motion of the body. Its positions are moved from its hips to
    // those of the body: the motions that walk move the hips, often more than a meter from the start, while those of a
    // part often keep them at their place or don't have them (e.g. AKI_AKI_NBAG_R, the hand of Ryo on the strap of his
    // bag in scene/03/dxms, over his walk). The heights are from the floor: without hips, those of a person standing
    // (in the template 0 of the skeleton of the game). The positions of the arms and of the head under the torso of the
    // body follow it: from the torso of the second motion to that of the body, as the walk lifts, lowers and turns it
    // (the hand stays on the strap of the bag, which the torso carries)
    // Position of the head (or of the neck of the animals) in the space of the torso, in the pose of the file
    int32_t neck0 = bones->neck != 0 ? body->neck : -1;
    Vector3 torsoHead = body->torso >= 0 ? Vector3Transform(Origin(bind[neck0 >= 0 ? neck0 : body->head]),
        MatrixInvert(bind[body->torso])) : Vector3Zero();
    Matrix partTorso = MatrixIdentity();
    const Source body0 = { motion, bones, frame, swappedArms, { 0.0f, 0.0f, 0.0f } };
    Source part = body0;
    uint32_t partBone = 0;
    // Whether the part is between both motions, which happens while the second one starts or ends
    bool mixed = reach != NULL && reach->partMotion != NULL && reach->partWeight < 1.0f;
    float weight = mixed ? reach->partWeight : 1.0f;
    const BoneSet* partSet = reach != NULL && reach->partMotion != NULL ? FindBoneSet(reach->partMotion) : NULL;
    if ((partSet == &g_human || partSet == &g_other) && (bones == &g_human || bones == &g_other)) {
        float partFrame = Clamp(reach->partFrame, 0.0f, (float)reach->partMotion->frames);
        Vector3 partHips = BoneValue(reach->partMotion, MT5POSE_BONE_ROOT, true, partFrame, &placed);
        if (!placed)
            partHips = (Vector3) { 0.0f, g_standingHips, 0.0f };
        part = (Source) { reach->partMotion, partSet, partFrame, SwappedArms(reach->partMotion),
            Vector3Subtract(hips, partHips) };
        partBone = reach->partBone;
        partTorso = TorsoPlace(&part, &part, Vector3Zero(), partHips,
            Euler(BoneValue(part.motion, MT5POSE_BONE_ROOT, false, partFrame, NULL)), torsoHead);
    }
    const Source* torsoFrom = partBone == MT5POSE_PART_TORSO ? &part : &body0;
    const Source* headFrom = partBone == MT5POSE_PART_TORSO || partBone == MT5POSE_PART_HEAD ? &part : &body0;
    const uint32_t shoulderParts[2] = { MT5POSE_PART_SHOULDER_A, MT5POSE_PART_SHOULDER_B };
    const uint32_t upperArmParts[2] = { MT5POSE_PART_UPPER_ARM_A, MT5POSE_PART_UPPER_ARM_B };
    const Source* shoulderFrom[2], * armFrom[2];
    for (int side = 0; side < 2; side++) {
        shoulderFrom[side] = partBone == MT5POSE_PART_TORSO || partBone == shoulderParts[side] ? &part : &body0;
        armFrom[side] = shoulderFrom[side] == &part || partBone == upperArmParts[side] ? &part : &body0;
    }
    // The neck of the animals: the torso turns to bring it to its position
    int32_t neck = bones->neck != 0 ? body->neck : -1;
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        if (done[i])
            continue;
        const MT5Mesh_Node* node = &mesh->nodes[i];
        int32_t parent = node->parent;
        Matrix parentWorld = parent >= 0 ? world[parent] : MatrixIdentity();
        int32_t index = (int32_t)i;
        world[i] = Mul(parentWorld, MT5Mesh_NodeMatrix(node));

        if (index == body->torso) {
            world[i] = TorsoPlace(torsoFrom, headFrom, headFrom->offset, hips, root, torsoHead);
            if (mixed && headFrom == &part)
                world[i] = Blend(TorsoPlace(&body0, &body0, body0.offset, hips, root, torsoHead), world[i], weight);
        }
        else if (index == body->pelvis) {
            // The rotation of the pelvis of the motions is a quarter turn around Y in the pose of the file
            Matrix rest = Mul(MatrixRotateY(-PI / 2.0f), RotationOf(bind[i]));
            Matrix rotation = Mul(Mul(root, BoneRotationOr(motion, bones->pelvis, frame, Euler(g_pelvisRest))), rest);
            world[i] = Place(Origin(world[i]), rotation);
        }
        else if (index == body->head) {
            Vector3 look = reach != NULL && reach->looks ? Rotate(world[body->torso], reach->look) : Vector3Zero();
            const Vector3* looks = reach != NULL && reach->looks ? &look : NULL;
            world[i] = HeadPlace(headFrom, node, parentWorld, looks);
            if (mixed && headFrom == &part)
                world[i] = Blend(HeadPlace(&body0, node, parentWorld, looks), world[i], weight);
        }
        else if (index == neck) {
            // The rotation of the motion, then the one of the joint of the neck (code at 0x0C1097D2: a bone aimed at a
            // target that the motion doesn't give takes its rotation, and the joint after it its rest)
            Matrix rotation = Mul(BoneRotation(motion, bones->neck, frame, node), MatrixRotateZ(bones->neckJoint * 2.0f * PI));
            world[i] = Mul(parentWorld, LocalWith(node, rotation));
        }
        for (int t = 0; t < 3; t++) {
            if (bones->tail[t] != 0 && index == body->tail[t])
                world[i] = Mul(parentWorld, LocalWith(node, BoneRotation(motion, bones->tail[t], frame, node)));
        }
        for (int side = 0; side < 2; side++) {
            if (bones->ears[side] != 0 && index == body->ears[side])
                world[i] = Mul(parentWorld, LocalWith(node, BoneRotation(motion, bones->ears[side], frame, node)));
        }

        for (int side = 0; side < 2; side++) {
            const int32_t* leg = body->legs[side];
            const int32_t* arm = body->arms[side];
            const Source* shoulder = shoulderFrom[side], * from = armFrom[side];
            if (bones->hips[side] != 0 && index == body->hips[side])
                world[i] = Mul(parentWorld, LocalWith(node, BoneRotation(motion, bones->hips[side], frame, node)));
            if (index == leg[0]) {
                // A thigh under the other one turns from the pelvis, at its place in the pose of the file, as the other
                MT5Mesh_Node thigh = *node;
                Matrix from = parentWorld, rest = LocalRotation(node);
                if (parent >= 0 && parent == body->legs[1 - side][0]) {
                    Matrix relative = Mul(MatrixInvert(bind[body->pelvis]), bind[i]);
                    thigh.position = Origin(relative);
                    rest = RotationOf(relative);
                    from = world[body->pelvis];
                }
                world[i] = Mul(from, LocalWith(&thigh, BoneRotationOr(motion, bones->legs[side][0], frame, rest)));
                bool found;
                Vector3 target = BoneValue(motion, bones->legs[side][1], true, frame, &found);
                const MT5Mesh_Node* shin = &mesh->nodes[leg[1]];
                if (found)
                    SolveLimb(mesh, world, leg[0], leg[1], leg[2], target, bones->kneeAxis);
                else
                    world[leg[1]] = Mul(world[i], LocalWith(shin, JointRotation(motion, bones->knees[side], frame, shin)));
                // The rotation of the foot is in the space of the character, from the pose of the file
                Matrix rotation = Mul(Euler(BoneValue(motion, bones->legs[side][2], false, frame, NULL)), RotationOf(bind[leg[2]]));
                world[leg[2]] = Place(Vector3Transform(mesh->nodes[leg[2]].position, world[leg[1]]), rotation);
                done[leg[1]] = done[leg[2]] = true;
            }
            else if (index == arm[0]) {
                world[i] = Mul(parentWorld, LocalWith(node, ShoulderRotation(shoulder, side, node)));
                if (mixed && shoulder == &part)
                    world[i] = Blend(Mul(parentWorld, LocalWith(node, ShoulderRotation(&body0, side, node))), world[i], weight);
            }
            else if (index == arm[1]) {
                bool follows = from == &part && torsoFrom != &part && body->torso >= 0;
                ArmPose pose = ArmPlace(from, mesh, arm, side, parentWorld, follows ?
                    Mul(world[body->torso], MatrixInvert(partTorso)) : MatrixTranslate(from->offset.x, from->offset.y, from->offset.z));
                if (mixed && from == &part)
                    pose = MixArms(ArmPlace(&body0, mesh, arm, side, parentWorld, MatrixIdentity()), pose, weight);
                world[i] = pose.upper;
                bool found = pose.found;
                Vector3 target = pose.target;
                if (reach != NULL && reach->on[side]) {
                    // The point of the program instead of the target of the motion (code at 0x0C101340 of
                    // 1ST_READ.BIN); out of reach, the arm points to it, as the game, which first brings it to
                    // 0.998 times the length of the arm from the shoulder
                    target = reach->targets[side];
                    found = true;
                }
                if (found)
                    SolveLimb(mesh, world, arm[1], arm[2], arm[3], target, g_elbowAxis);
                else
                    world[arm[2]] = Mul(world[i], pose.forearm);
                world[arm[3]] = Mul(world[arm[2]], pose.hand);
                done[arm[2]] = done[arm[3]] = true;
            }
        }
    }
    free(done);
    free(bind);
    return true;
}

// The pose of the nodes of the model at a frame from the values of the channels of a sampled motion: the first nodes of
// the model, in the order of the file, take the rotation and the position of the motion
static bool ComputeNodesFrame(const MT5Mesh* mesh, const MOTN_Motion* motion, float frame, Matrix* world) {
    uint32_t nodes = SampledNodes(motion);
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        const MT5Mesh_Node* node = &mesh->nodes[i];
        Matrix local = MT5Mesh_NodeMatrix(node);
        if (i < nodes) {
            Matrix rotation = Mul(Euler(BoneValue(motion, i, false, frame, NULL)), MatrixScale(node->scale.x, node->scale.y, node->scale.z));
            local = Place(BoneValue(motion, i, true, frame, NULL), rotation);
        }
        world[i] = node->parent >= 0 ? Mul(world[node->parent], local) : local;
    }
    return true;
}

typedef bool (*ComputeFunction)(const MT5Mesh* mesh, const void* context, const MOTN_Motion* motion, float frame, Matrix* world);

// The game shows whole frames. Between two, the channels can go a long way (e.g. the rotation of the hips of
// AK_KOUTEN_KI_01 goes from (-0.09, -0.444, -0.029) turns at frame 6 to (0.41, -0.056, 0.471) at frame 7, the same
// rotation written another way; the rotations of the sampled motions go from -0.5 to 0.5 turns): the pose between two
// frames is a mix of their poses
static bool ComputeBetweenFrames(const MT5Mesh* mesh, const void* context, const MOTN_Motion* motion, float frame,
    Matrix* world, ComputeFunction compute) {
    float whole = floorf(frame), t = frame - whole;
    if (t < 1e-3f || whole + 1.0f > (float)motion->frames)
        return compute(mesh, context, motion, t < 1e-3f ? whole : frame, world);
    Matrix* next = malloc((mesh->nodeCount + 1) * sizeof(Matrix));
    bool computed = next != NULL && compute(mesh, context, motion, whole, world) && compute(mesh, context, motion, whole + 1.0f, next);
    if (computed) {
        for (uint32_t i = 0; i < mesh->nodeCount; i++)
            world[i] = Blend(world[i], next[i], t);
    }
    free(next);
    return computed;
}

typedef struct {
    const MT5Pose_Body*     body;
    const MT5Pose_Reach*    reach;
} BodyContext;

static bool ComputeBody(const MT5Mesh* mesh, const void* context, const MOTN_Motion* motion, float frame, Matrix* world) {
    const BodyContext* body = context;
    return ComputeFrame(mesh, body->body, motion, FindBoneSet(motion), frame, body->reach, world);
}

static bool ComputeNodes(const MT5Mesh* mesh, const void* context, const MOTN_Motion* motion, float frame, Matrix* world) {
    (void)context;
    return ComputeNodesFrame(mesh, motion, frame, world);
}

bool MT5Pose_Compute(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, float frame, Matrix* world) {
    return MT5Pose_ComputeReaching(mesh, body, motion, frame, NULL, world);
}

bool MT5Pose_ComputeReaching(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, float frame,
    const MT5Pose_Reach* reach, Matrix* world) {
    BodyContext context = { body, reach };
    return FindBoneSet(motion) != NULL && ComputeBetweenFrames(mesh, &context, motion, frame, world, ComputeBody);
}

// The matrix of a node in the space of its parent in a pose
static Matrix LocalOf(const MT5Mesh* mesh, const Matrix* world, int32_t node) {
    int32_t parent = mesh->nodes[node].parent;
    return parent >= 0 ? Mul(MatrixInvert(world[parent]), world[node]) : world[node];
}

// Bends a limb of the mixed pose so that its end goes straight from where it is in one pose to where it is in the other
static void BlendLimb(const MT5Mesh* mesh, const Matrix* from, const Matrix* to, float weight, const int32_t limb[3],
    Vector3 bendAxis, bool reached, Matrix* world) {
    world[limb[1]] = Mul(world[limb[0]], Blend(LocalOf(mesh, from, limb[1]), LocalOf(mesh, to, limb[1]), weight));
    Vector3 target = Vector3Lerp(Origin(from[limb[2]]), Origin(to[limb[2]]), reached ? 1.0f : weight);
    SolveLimb(mesh, world, limb[0], limb[1], limb[2], target, bendAxis);
}

void MT5Pose_BlendFrom(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, const Matrix* from,
    float weight, const bool reached[2], Matrix* world) {
    const BoneSet* bones = FindBoneSet(motion);
    bool* done = calloc(mesh->nodeCount + 1, sizeof(bool));
    Matrix* to = malloc((mesh->nodeCount + 1) * sizeof(Matrix));
    if (bones != NULL && done != NULL && to != NULL) {
        memcpy(to, world, mesh->nodeCount * sizeof(Matrix));
        for (int32_t i = 0; i < (int32_t)mesh->nodeCount; i++) {
            int32_t parent = mesh->nodes[i].parent;
            bool trunk = i == body->torso || i == body->pelvis;
            // The nodes out of the body stay at the character
            if (done[i] || (!trunk && (parent < 0 || mesh->nodes[parent].parent < 0)))
                continue;
            Matrix straight = Blend(from[i], to[i], weight);
            // The torso and the pelvis hang from the hips, whose rotation is that of the body in the map
            if (i == body->torso || parent < 0 || mesh->nodes[parent].parent < 0) {
                world[i] = straight;
                continue;
            }
            world[i] = Mul(world[parent], Blend(LocalOf(mesh, from, i), LocalOf(mesh, to, i), weight));
            if (i == body->pelvis)
                world[i] = Place(Origin(world[i]), straight);
            for (int side = 0; side < 2; side++) {
                const int32_t* leg = body->legs[side];
                const int32_t* arm = body->arms[side];
                if (i == leg[0]) {
                    BlendLimb(mesh, from, to, weight, leg, bones->kneeAxis, false, world);
                    world[leg[2]] = Place(Vector3Transform(mesh->nodes[leg[2]].position, world[leg[1]]),
                        Blend(from[leg[2]], to[leg[2]], weight));
                    done[leg[1]] = done[leg[2]] = true;
                }
                else if (i == arm[1]) {
                    BlendLimb(mesh, from, to, weight, &arm[1], g_elbowAxis, reached != NULL && reached[side], world);
                    world[arm[3]] = Mul(world[arm[2]], Blend(LocalOf(mesh, from, arm[3]), LocalOf(mesh, to, arm[3]), weight));
                    done[arm[2]] = done[arm[3]] = true;
                }
            }
        }
    }
    free(done);
    free(to);
}

// Code at 0x0C1107E4 of 1ST_READ.BIN: the shoulder and the upper arm, both aimed at the wrist, differ in the turn around the
// arm
float MT5Pose_ArmTwist(const MT5Mesh* mesh, const MT5Pose_Body* body, int side, const Matrix* world) {
    const int32_t* arm = body->arms[side];
    if (arm[1] < 0 || arm[2] < 0 || arm[3] < 0 || mesh->nodes[arm[1]].parent < 0)
        return 0.0f;
    Vector3 length = Vector3Subtract(Origin(world[arm[3]]), Origin(world[arm[1]]));
    if (Vector3Length(length) < 1e-4f)
        return 0.0f;
    Matrix rest = RotationOf(world[mesh->nodes[arm[1]].parent]), bent = RotationOf(world[arm[1]]);
    Matrix turn = Mul(MatrixTranspose(Mul(LookAt(rest, length), rest)), Mul(LookAt(bent, length), bent));
    return atan2f(turn.m6, turn.m5);
}

void MT5Pose_TurnUpperArm(const MT5Mesh* mesh, const MT5Pose_Body* body, int side, float angle, Matrix* world) {
    int32_t upper = body->arms[side][1], forearm = body->arms[side][2];
    if (upper < 0 || angle == 0.0f)
        return;
    Matrix before = world[upper];
    Matrix change = Mul(Mul(before, MatrixRotateX(angle)), MatrixInvert(before));
    for (int32_t i = upper; i < (int32_t)mesh->nodeCount; i++) {
        int32_t n = i;
        while (n >= 0 && n != upper && n != forearm)
            n = mesh->nodes[n].parent;
        if (n == upper)
            world[i] = Mul(change, world[i]);
    }
}

bool MT5Pose_CanPoseNodes(const MT5Mesh* mesh, const MOTN_Motion* motion) {
    uint32_t nodes = SampledNodes(motion);
    return nodes > 0 && nodes <= mesh->nodeCount;
}

bool MT5Pose_ComputeNodes(const MT5Mesh* mesh, const MOTN_Motion* motion, float frame, Matrix* world) {
    return MT5Pose_CanPoseNodes(mesh, motion) && ComputeBetweenFrames(mesh, NULL, motion, frame, world, ComputeNodes);
}
