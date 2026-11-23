#ifndef __LINEWALK_H__
#define __LINEWALK_H__

#include <stdbool.h>
#include <stdint.h>
#include "scenario/scnDisplay.h"

// A character that follows the points of a path given by its program (LineWalk, 0x04C, scnDisplay.h), as the module
// LNWK of the game does every frame (0x0C0ED832 in 1ST_READ.BIN PAL): it heads for the point after the current one and
// takes it as the current one once it is closer than the distance of the current point (or than its speed, if more,
// 0x0C0ED678); after the last one, a path that loops goes back to the first. The game turns and moves the character
// with its own module from the direction given; here it moves by its speed each frame and turns by LINEWALK_TURN at most

#define LINEWALK_TURN   (2.0f * 3.14159265f / 180.0f)   // Radians per frame

typedef struct {
    float       position[3];
    float       heading;    // Radians around Y, from +Z towards +X
    uint32_t    current;    // Index of the point reached last
    bool        stopped;    // At the end of a path that doesn't loop
    uint32_t    frame;      // Frames advanced since the start
} LineWalk;

// At the first point, at the height y, heading for the second one
void LineWalk_Start(LineWalk* walk, const SCNDisplay_Walk* path, float y);
// To a frame of the game (1/30 s) after the start: from the start again if it is before the frame of walk
void LineWalk_Advance(LineWalk* walk, const SCNDisplay_Walk* path, uint32_t frame);
// The angles of the character (degrees, as the CHRT scripts give them)
void LineWalk_Angles(const LineWalk* walk, float angles[3]);

#endif
