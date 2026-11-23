#include <math.h>
#include "game/lineWalk.h"

#define PI_F 3.14159265f

static const float* Point(const SCNDisplay_Walk* path, uint32_t index) {
    return path->points[index % path->pointCount];
}

static float HeadingTo(const float position[3], const float* point) {
    return atan2f(point[0] - position[0], point[1] - position[2]);
}

void LineWalk_Start(LineWalk* walk, const SCNDisplay_Walk* path, float y) {
    *walk = (LineWalk) { { 0.0f, y, 0.0f }, 0.0f, 0, path->pointCount < 2, 0 };
    if (path->pointCount == 0)
        return;
    walk->position[0] = path->points[0][0];
    walk->position[2] = path->points[0][1];
    if (path->pointCount > 1)
        walk->heading = HeadingTo(walk->position, path->points[1]);
}

static void Step(LineWalk* walk, const SCNDisplay_Walk* path) {
    uint32_t next = walk->current + 1;
    if (!path->loops && next >= path->pointCount) {
        walk->stopped = true;
        return;
    }
    const float* target = Point(path, next);
    float reach = Point(path, walk->current)[2];
    if (path->speed > reach)
        reach = path->speed;
    float dx = target[0] - walk->position[0], dz = target[1] - walk->position[2];
    if (dx * dx + dz * dz < reach * reach) {
        walk->current = next % path->pointCount;
        return;
    }
    // Turns towards the point, then moves forwards
    float turn = HeadingTo(walk->position, target) - walk->heading;
    while (turn > PI_F)
        turn -= 2.0f * PI_F;
    while (turn < -PI_F)
        turn += 2.0f * PI_F;
    walk->heading += turn > LINEWALK_TURN ? LINEWALK_TURN : turn < -LINEWALK_TURN ? -LINEWALK_TURN : turn;
    if (walk->heading > PI_F)
        walk->heading -= 2.0f * PI_F;
    else if (walk->heading < -PI_F)
        walk->heading += 2.0f * PI_F;
    walk->position[0] += sinf(walk->heading) * path->speed;
    walk->position[2] += cosf(walk->heading) * path->speed;
}

void LineWalk_Advance(LineWalk* walk, const SCNDisplay_Walk* path, uint32_t frame) {
    if (frame < walk->frame)
        LineWalk_Start(walk, path, walk->position[1]);
    for (; walk->frame < frame; walk->frame++) {
        if (!walk->stopped && path->speed > 0.0f)
            Step(walk, path);
    }
}

void LineWalk_Angles(const LineWalk* walk, float angles[3]) {
    angles[0] = 0.0f;
    // The models face -Z at the angle 0 (e.g. the carps of scene/01/op00)
    angles[1] = walk->heading * 180.0f / PI_F + 180.0f;
    angles[2] = 0.0f;
}
