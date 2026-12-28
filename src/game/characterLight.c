#include <math.h>
#include <string.h>
#include "game/characterLight.h"
#include <raymath.h>

#define CHARACTERLIGHT_HEAD         0xFFBD  // Node of the head: the bone 47 of the skeleton of the game is at its place, and
                                            // the X axis of the node is where the face looks
#define CHARACTERLIGHT_DISTANCE     0.4f    // Of the point lights to the head
#define CHARACTERLIGHT_RANGE        1.5f    // Of the point lights
#define CHARACTERLIGHT_FULL         0.25f   // Part of the range that they light fully

// Where the light of a character goes, and where it faces (horizontal): the head of the persons, the place of the others
static Vector3 LitPoint(const MT5Mesh* mesh, const Matrix* pose, Matrix transform, Vector3* facing) {
    *facing = (Vector3) { 0.0f, 0.0f, -1.0f };
    int32_t head = -1;
    for (uint32_t i = 0; i < mesh->nodeCount && head < 0; i++) {
        if ((mesh->nodes[i].id & 0xFFFF) == CHARACTERLIGHT_HEAD)
            head = (int32_t)i;
    }
    const Matrix* world = pose != NULL ? pose : mesh->pose;
    if (head < 0 || world == NULL)
        return (Vector3) { transform.m12, transform.m13, transform.m14 };
    Matrix node = MatrixMultiply(world[head], transform);
    float length = sqrtf(node.m0 * node.m0 + node.m2 * node.m2);
    if (length > 0.0001f)
        *facing = (Vector3) { node.m0 / length, 0.0f, node.m2 / length };
    return (Vector3) { node.m12, node.m13, node.m14 };
}

// The angle of the modes 2 and 5 (0x0C144FB4): 0 when the character faces the camera or turns its back to it, up to 45
// degrees between them, away from where it looks (seen from its side, the light comes from behind it). In degrees
static float AngleFromFacing(float yaw, Vector3 facing) {
    float part = 1.0f - (sinf(yaw) * facing.x - cosf(yaw) * facing.z);
    float between = remainderf(yaw + atan2f(-facing.x, -facing.z), 2.0f * PI);
    float angle = between < 0.0f ? -90.0f * part : 90.0f * part;
    if (angle > 90.0f)
        return angle / 2.0f - 90.0f;
    if (angle < -90.0f)
        return angle / 2.0f + 90.0f;
    return -angle / 2.0f;
}

void CharacterLight_Add(MT5Render_Lighting* lighting, const SCNMap_Light* light, const MT5Mesh* mesh, const Matrix* pose, Matrix transform,
    Camera3D camera) {
    Vector3 facing;
    Vector3 point = LitPoint(mesh, pose, transform, &facing);
    Vector3 from = camera.position;
    if (light->mode != SCNMAP_LIGHT_CAMERA && light->mode != SCNMAP_LIGHT_CAMERA_POINT) {
        // From the camera turned around the point it looks at, at the height of this point (0x0C144BAE)
        Vector3 forward = Vector3Subtract(camera.target, camera.position);
        float yaw = atan2f(forward.x, -forward.z), distance = Vector3Length(forward);
        float angle = light->mode == SCNMAP_LIGHT_ANGLE || light->mode == SCNMAP_LIGHT_ANGLE_POINT ?
            (float)(uint16_t)light->angle * (2.0f * PI / 65536.0f) : AngleFromFacing(yaw, facing) * DEG2RAD;
        from = (Vector3) { camera.target.x - sinf(angle + yaw) * distance, camera.target.y,
            camera.target.z + cosf(angle + yaw) * distance };
    }
    Vector3 direction = Vector3Normalize(Vector3Subtract(point, from));
    // The game has no negative lights (0x0C0EB0FC; e.g. the -0.2 of the last cutscene of TERY in scene/03/mfbt)
    float color[3];
    for (int c = 0; c < 3; c++)
        color[c] = fmaxf(light->color[c], 0.0f);
    if (light->mode < SCNMAP_LIGHT_CAMERA_POINT) {
        memcpy(lighting->characterDirection, &direction, sizeof(lighting->characterDirection));
        memcpy(lighting->characterColor, color, sizeof(lighting->characterColor));
        return;
    }
    // A point light before the head
    Vector3 position = Vector3Subtract(point, Vector3Scale(direction, CHARACTERLIGHT_DISTANCE));
    lighting->hasPoint = true;
    lighting->point = (MT5Render_Light) { { position.x, position.y, position.z }, { color[0], color[1], color[2] }, 1.0f,
        CHARACTERLIGHT_RANGE * CHARACTERLIGHT_FULL, CHARACTERLIGHT_RANGE };
}
