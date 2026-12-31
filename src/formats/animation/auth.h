#ifndef __AUTH_H__
#define __AUTH_H__

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// AUTH: a cutscene (magic "TRCK"). A timeline of commands at given frames (30 per second), the curves of the camera and
// of the movement of each character (in seconds), and the names of the sounds played by the commands

#define AUTH_FRAME_RATE         30.0f
#define AUTH_CAMERA_CURVES      8
#define AUTH_CHARACTER_CURVES   9

typedef enum {
    AUTH_COMMAND_START      = 1, // "(^^;", 0
    AUTH_COMMAND_CHARACTER  = 2, // Character ID, index
    AUTH_COMMAND_MOTION     = 3, // Character ID, motion ID, first frame, last frame, 0
    AUTH_COMMAND_EXPRESSION = 4, // Character ID, expression of the face (0 to 12), pose of the mouth within it
                                 // (0 to 6) while it doesn't speak, frames to reach them (1 to 49)
    AUTH_COMMAND_VOICE      = 5, // Character ID, sound, -1, -1, length in seconds
    AUTH_COMMAND_SOUND      = 6, // Character ID, sound ID, sound; with 9 arguments: character ID, 0x7F, 4, 0x10, 0,
                                 // length in seconds
} AUTH_Opcode;

typedef enum {
    AUTH_CAMERA_X, AUTH_CAMERA_Y, AUTH_CAMERA_Z,
    AUTH_CAMERA_TARGET_X, AUTH_CAMERA_TARGET_Y, AUTH_CAMERA_TARGET_Z,
    AUTH_CAMERA_ROLL,   // Roll, in degrees: a positive one turns the picture clockwise
    AUTH_CAMERA_FOV,    // Degrees
} AUTH_CameraCurve;

typedef enum {
    AUTH_CHARACTER_X, AUTH_CHARACTER_Y, AUTH_CHARACTER_Z,
    AUTH_CHARACTER_ROTATION_X, AUTH_CHARACTER_ROTATION_Y, AUTH_CHARACTER_ROTATION_Z, // Degrees
    // Curves 6 to 8 are unknown, usually empty
} AUTH_CharacterCurve;

// Spans shorter than AUTH_JUMP_SPAN that are jumps (the value of their first key until their second key), by map
typedef enum {
    AUTH_JUMPS_AFTER_LONG,  // A short span after a span of at least AUTH_JUMP_SPAN (most maps)
    AUTH_JUMPS_ALL,         // Every short span (OP00, MA00, MS8A, YDMA, M3FB, TOKI, DXMS, MFSY)
    AUTH_JUMPS_LARGE,       // A short span whose value changes more than AUTH_JUMP_CHANGE, or next to a short span that
                            // does (NBIK)
} AUTH_Jumps;

#define AUTH_JUMP_SPAN          0.04f   // Seconds
#define AUTH_JUMP_CHANGE        1.0f    // Change of the value of a large jump, AUTH_JUMP_ANGLE for the angles
#define AUTH_JUMP_ANGLE         5.0f

// Keys of an animated value. The keys are split in sections at the keys with the same time as the next one (most keys
// are stored twice, and two keys with the same time and different values make a jump): each section is a cubic spline,
// with the tangents at its ends and slopes computed at its other keys
typedef struct {
    uint32_t        count;
    const float*    times;      // Seconds, growing
    const float*    values;
    const float*    tangents;   // Slope at each key, in units per second; only the first and last of a section are used
    bool            angle;      // Degrees: changes up to AUTH_JUMP_ANGLE aren't large jumps
    uint8_t         jumps;      // AUTH_Jumps
} AUTH_Curve;

typedef struct {
    uint32_t    frame;
    uint8_t     opcode;
    uint8_t     argCount;
    const uint32_t* args;
} AUTH_Command;

typedef struct {
    char        id[5];  // e.g. "AKIR"
    uint32_t    idValue;
    AUTH_Curve  curves[AUTH_CHARACTER_CURVES]; // All empty if the file has no movement for the character
} AUTH_Character;

typedef struct {
    uint32_t        duration;   // Frames
    uint32_t        commandCount;
    AUTH_Command*   commands;
    AUTH_Curve      camera[AUTH_CAMERA_CURVES];
    uint32_t        characterCount;
    AUTH_Character* characters;
    uint32_t        soundCount;
    const char**    sounds;     // Paths of the .aiff files of the authoring tool
    uint8_t*        data;       // The whole file: the arguments, the keys and the sound names point into it
    size_t          size;
} AUTH_Sequence;

// Loads an AUTH file (gzipped or not). Returns false if it is not a valid AUTH file
bool AUTH_Load(const char* filepath, AUTH_Sequence* sequence);
// Loads an AUTH file from a copy of data (e.g. a TRCK chunk of the SCEX chunk of a mapinfo.bin). name is printed in the
// errors. Returns false if it is not a valid AUTH file
bool AUTH_LoadFromMemory(const uint8_t* data, size_t size, const char* name, AUTH_Sequence* sequence);
void AUTH_Free(AUTH_Sequence* sequence);
// Value of a curve at a time in seconds, as the game computes it (see AUTH_Curve and AUTH_Jumps). fallback if the curve
// has no key
float AUTH_CurveValue(const AUTH_Curve* curve, float time, float fallback);
// Rule of the jumps of the cutscenes played in the map of a path (the folder after "scene/NN/", e.g. "op00")
AUTH_Jumps AUTH_JumpsOfPath(const char* path);
// Whether the camera of a cutscene has a cut at a frame: two keys of its position a frame apart. The game doesn't blend
// the motions that start there with the pose before them
bool AUTH_IsCut(const AUTH_Curve* cameraX, uint32_t frame);
// Marks the angles among the curves of a camera (roll and field of view) and sets their rule of the jumps
void AUTH_SetCameraCurves(AUTH_Curve curves[AUTH_CAMERA_CURVES], AUTH_Jumps jumps);
// Index of the character with this ID (the first argument of the commands), -1 if none
int AUTH_FindCharacter(const AUTH_Sequence* sequence, uint32_t idValue);
// Argument of a command as a float
float AUTH_ArgFloat(const AUTH_Command* command, uint32_t arg);

#endif
