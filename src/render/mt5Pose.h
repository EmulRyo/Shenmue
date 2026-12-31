#ifndef __MT5POSE_H__
#define __MT5POSE_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "formats/animation/motn.h"
#include "render/mt5Mesh.h"

// Poses of the bodies of the characters (MT5/CHRM models) from the keyframe motions of the MOTN files. The bones of the
// motions are not the nodes of the models (the animals have their own numbering): the motions give the position and the rotation of the hips (bone 0), the
// rotations of the pelvis, the torso, the head, the shoulders, the hands and the feet, the positions the head, the
// hands and the feet reach (inverse kinematics), and a point the head looks at. The upper arms and the thighs have a
// rotation that orients the limb before it is bent to reach its target: the elbows and the knees bend in the plane of
// that rotation. The positions are in the space of the character, with the floor at y = 0

// Nodes of a body that the motions move, -1 if the model doesn't have it
typedef struct {
    int32_t     torso;      // 0x01, the root of the body, with the arms and the head
    int32_t     pelvis;     // 0x0E, with the legs
    int32_t     head;       // 0xFFBD
    int32_t     legs[2][3]; // Thigh, shin and foot: 0x10-0x12 (+Z side of the pelvis), 0x15-0x17
    int32_t     arms[2][4]; // Shoulder, upper arm, forearm and hand: 0x09-0x0B and 0xFFBE (-Z side), 0x04-0x06 and 0xFFBF.
                            // The hand is the child of the forearm: 0xC and 7 in the bodies that have them
    // Nodes of the animals (quadrupeds), -1 in the bodies of the people: the hips between the pelvis and the thighs
    // (0x0F, 0x14; the front legs are the arms), the neck between the torso and the head (0x02), the tail (0x37-0x39)
    // and the ears (0x3A, 0x3B under the head, -Y and +Y sides of the head)
    int32_t     hips[2];
    int32_t     neck;
    int32_t     tail[3];
    int32_t     ears[2];
} MT5Pose_Body;

// Finds the nodes of a body. Returns false if the model is not the body of a character
bool MT5Pose_FindBody(const MT5Mesh* mesh, MT5Pose_Body* body);
// Whether the motion can pose a body: a keyframe or raw motion of a person, or a keyframe motion of a dog or a cat
bool MT5Pose_CanPose(const MOTN_Motion* motion);
// Position of the hips at a frame of a motion that can pose a body, in the space of the character (0 if it has none)
Vector3 MT5Pose_HipsPosition(const MOTN_Motion* motion, float frame);
// The motion of a person seen in a mirror, as the game plays it when asked to (e.g. AKI_AKI_WALK090_L, a turn to the left,
// as one to the right). Returns false if it isn't the motion of a person or there is no memory. Free it with
// MOTN_FreeMotion
bool MT5Pose_Mirror(const MOTN_Motion* motion, MOTN_Motion* mirrored);
// As MOTN_ReadMotion, with the motions that the game plays mirrored (MOTN_Motion.mirrored) already so: AKI_AKI_WALK090_R
// has the data of AKI_AKI_WALK090_L
bool MT5Pose_ReadMotion(const MOTN_Bank* bank, uint32_t index, MOTN_Motion* motion);
// World matrix of each node of the body (mesh->nodeCount of them) at a frame of the motion. Returns false if the motion
// can't pose it
bool MT5Pose_Compute(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, float frame, Matrix* world);
// The bones of the skeleton of the game from which a second motion poses a part of the body (MT5Pose_Reach.partBone)
#define MT5POSE_PART_TORSO          1   // The torso, the head and the arms
#define MT5POSE_PART_HEAD           3   // The position of the head (the torso turns to it), the head and where it looks
#define MT5POSE_PART_SHOULDER_A     7   // The arm of the −Z side, from the shoulder
#define MT5POSE_PART_UPPER_ARM_A    8   // The arm of the −Z side, from the upper arm
#define MT5POSE_PART_SHOULDER_B     13  // The arm of the +Z side, from the shoulder
#define MT5POSE_PART_UPPER_ARM_B    14  // The arm of the +Z side, from the upper arm

// Points that the hands reach instead of the targets of the motion, in the space of the character, and a second motion
// that poses a part of the body instead of the motion of the body
typedef struct {
    bool        on[2];      // For the arms of the body: −Z side, +Z side
    Vector3     targets[2];
    const MOTN_Motion* partMotion; // NULL: none
    float       partFrame;
    uint32_t    partBone;   // MT5POSE_PART_*
    float       partWeight; // How much of the second motion is in the part, from 0 to 1, the rest being that of the body
    bool        looks;      // The face looks to a direction instead of where the motion says
    Vector3     look;       // In the space of the torso
} MT5Pose_Reach;
// As MT5Pose_Compute, with the hands to the points of reach and the part of the body posed by the second motion (NULL
// for none)
bool MT5Pose_ComputeReaching(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, float frame,
    const MT5Pose_Reach* reach, Matrix* world);
// Takes a pose of a body (world) back to another one (from, in the same space), as the game does when a motion starts: the
// rotations of the nodes by the shortest way, the feet and the hands straight, the limbs bent to them. weight: how much
// of the pose stays, from 0 to 1. reached: the hands that stay where they are (NULL for none). motion: that of the pose
void MT5Pose_BlendFrom(const MT5Mesh* mesh, const MT5Pose_Body* body, const MOTN_Motion* motion, const Matrix* from,
    float weight, const bool reached[2], Matrix* world);
// How much an arm of a posed body turns around its length from where the shoulder alone leaves it (radians, -PI to PI), 0 if
// the model has no such arm
float MT5Pose_ArmTwist(const MT5Mesh* mesh, const MT5Pose_Body* body, int side, const Matrix* world);
// Turns the upper half of an arm around its length, without the forearm nor the hand
void MT5Pose_TurnUpperArm(const MT5Mesh* mesh, const MT5Pose_Body* body, int side, float angle, Matrix* world);
// Whether a sampled motion can pose the nodes of a model (objects and animals): it animates the first nodes of the
// model, in the order of the file, so the model has at least as many nodes as the motion
bool MT5Pose_CanPoseNodes(const MT5Mesh* mesh, const MOTN_Motion* motion);
// World matrix of each node of the model at a frame of a sampled motion. Returns false if the motion can't pose it
bool MT5Pose_ComputeNodes(const MT5Mesh* mesh, const MOTN_Motion* motion, float frame, Matrix* world);

#endif
