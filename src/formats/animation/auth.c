#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "core/bytes.h"
#include "core/file.h"
#include "core/log.h"
#include "formats/animation/auth.h"

// The file is a TRCK chunk with the chunks ASEQ (commands), ACAM (camera), AMOV (movement of the characters) and ASTR
// (sound names, missing when there is no sound). Every chunk starts with its ID and its size, header included. The
// values are 32-bit words: the keys and the arguments are read in place
typedef struct {
    uint32_t    offset; // Of the header, in the file
    uint32_t    size;
} AUTH_Chunk;

#define AUTH_WAIT       0x00000000 // Followed by the frame of the next commands
#define AUTH_END_FRAME  0xFFFFFFFF

static bool FindChunk(const AUTH_Sequence* sequence, const char id[4], AUTH_Chunk* chunk) {
    for (uint32_t pos = 8; pos + 8 <= sequence->size;) {
        uint32_t size = Bytes_ReadU32(sequence->data + pos + 4);
        if (size < 8 || size % 4 != 0 || size > sequence->size - pos)
            return false;
        if (memcmp(sequence->data + pos, id, 4) == 0) {
            *chunk = (AUTH_Chunk) { pos, size };
            return true;
        }
        pos += size;
    }
    return false;
}

static void SetID(AUTH_Character* character, uint32_t value) {
    character->idValue = value;
    memcpy(character->id, &value, 4);
    character->id[4] = '\0';
}

// Reads the commands, or only counts them and the characters if sequence->commands is NULL
static bool ReadCommands(AUTH_Sequence* sequence, AUTH_Chunk chunk) {
    const uint8_t* data = sequence->data;
    uint32_t end = chunk.offset + chunk.size;
    uint32_t pos = chunk.offset + 0x14;
    uint32_t frame = 0;
    uint32_t commands = 0, characters = 0;
    while (pos + 4 <= end) {
        uint32_t word = Bytes_ReadU32(data + pos);
        if (word == AUTH_WAIT) {
            if (pos + 8 > end)
                return false;
            frame = Bytes_ReadU32(data + pos + 4);
            pos += 8;
            if (frame == AUTH_END_FRAME)
                break;
            continue;
        }
        uint8_t argCount = (uint8_t)(word >> 8);
        if (pos + 4 + argCount * 4 > end)
            return false;
        if (sequence->commands != NULL) {
            AUTH_Command* command = &sequence->commands[commands];
            *command = (AUTH_Command) { frame, (uint8_t)word, argCount, (const uint32_t*)(data + pos + 4) };
            if (command->opcode == AUTH_COMMAND_CHARACTER && argCount >= 1)
                SetID(&sequence->characters[characters], command->args[0]);
        }
        commands++;
        characters += (uint8_t)word == AUTH_COMMAND_CHARACTER && argCount >= 1;
        pos += 4 + argCount * 4;
    }
    if (frame != AUTH_END_FRAME)
        return false;
    sequence->commandCount = commands;
    sequence->characterCount = characters;
    return true;
}

// Reads count curves from pos. Returns the position after them, or 0 if they don't fit before end
static uint32_t ReadCurves(const AUTH_Sequence* sequence, uint32_t pos, uint32_t end, AUTH_Curve* curves, int count) {
    for (int i = 0; i < count; i++) {
        if (pos + 4 > end)
            return 0;
        uint32_t keys = Bytes_ReadU32(sequence->data + pos);
        if (keys > (end - pos - 4) / 12)
            return 0;
        const float* floats = (const float*)(sequence->data + pos + 4);
        curves[i] = (AUTH_Curve) { keys, floats, floats + keys, floats + 2 * keys };
        pos += 4 + keys * 12;
    }
    return pos;
}

static bool ReadCamera(AUTH_Sequence* sequence, AUTH_Chunk chunk) {
    if (chunk.size < 0x1C)
        return false;
    // One camera, at an offset from the start of the chunk, after an unknown word (always 0x61)
    uint32_t offset = Bytes_ReadU32(sequence->data + chunk.offset + 0x10);
    if (offset % 4 != 0 || offset + 4 > chunk.size)
        return false;
    return ReadCurves(sequence, chunk.offset + offset + 4, chunk.offset + chunk.size, sequence->camera, AUTH_CAMERA_CURVES) != 0;
}

// One entry per character, in the order of their declaration
static bool ReadMovement(AUTH_Sequence* sequence, AUTH_Chunk chunk) {
    if (chunk.size < 0x10)
        return false;
    uint32_t count = Bytes_ReadU32(sequence->data + chunk.offset + 0x0C);
    if (count > (chunk.size - 0x10) / 4)
        return false;
    for (uint32_t i = 0; i < count && i < sequence->characterCount; i++) {
        uint32_t offset = Bytes_ReadU32(sequence->data + chunk.offset + 0x10 + i * 4);
        if (offset % 4 != 0 || offset > chunk.size)
            return false;
        if (ReadCurves(sequence, chunk.offset + offset, chunk.offset + chunk.size, sequence->characters[i].curves, AUTH_CHARACTER_CURVES) == 0)
            return false;
    }
    return true;
}

// Name offsets from the start of the chunk, with an extra one at the end of the names
static bool ReadSounds(AUTH_Sequence* sequence, AUTH_Chunk chunk) {
    if (chunk.size < 0x10)
        return false;
    uint32_t count = Bytes_ReadU32(sequence->data + chunk.offset + 0x0C);
    if (count > (chunk.size - 0x10) / 4)
        return false;
    sequence->sounds = calloc(count + 1, sizeof(const char*));
    if (sequence->sounds == NULL)
        return false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = Bytes_ReadU32(sequence->data + chunk.offset + 0x10 + i * 4);
        if (offset >= chunk.size)
            return false;
        const uint8_t* name = sequence->data + chunk.offset + offset;
        if (memchr(name, '\0', chunk.size - offset) == NULL)
            return false;
        sequence->sounds[i] = (const char*)name;
    }
    sequence->soundCount = count;
    return true;
}

void AUTH_Free(AUTH_Sequence* sequence) {
    free(sequence->commands);
    free(sequence->characters);
    free(sequence->sounds);
    free(sequence->data);
    memset(sequence, 0, sizeof(AUTH_Sequence));
}

// Reads the data of the sequence, which it owns. Frees it if it is not a valid AUTH file
static bool ReadSequence(AUTH_Sequence* sequence, const char* name) {
    AUTH_Chunk commands, camera, movement, sounds;
    bool valid = sequence->size >= 8 && memcmp(sequence->data, "TRCK", 4) == 0 &&
        Bytes_ReadU32(sequence->data + 4) <= sequence->size &&
        FindChunk(sequence, "ASEQ", &commands) && commands.size >= 0x14 &&
        FindChunk(sequence, "ACAM", &camera) && FindChunk(sequence, "AMOV", &movement) &&
        ReadCommands(sequence, commands);
    if (valid) {
        sequence->duration = Bytes_ReadU32(sequence->data + commands.offset + 0x0C);
        sequence->commands = malloc((sequence->commandCount + 1) * sizeof(AUTH_Command));
        sequence->characters = calloc(sequence->characterCount + 1, sizeof(AUTH_Character));
        valid = sequence->commands != NULL && sequence->characters != NULL && ReadCommands(sequence, commands) &&
            ReadCamera(sequence, camera) && ReadMovement(sequence, movement) &&
            (!FindChunk(sequence, "ASTR", &sounds) || ReadSounds(sequence, sounds));
    }
    if (!valid) {
        Log_Error("[AUTH_Load]: Invalid AUTH file %s\n", name);
        AUTH_Free(sequence);
        return false;
    }
    // The game plays the curves of the characters with the jumps of the map, and their rotations as angles
    AUTH_Jumps jumps = AUTH_JumpsOfPath(name);
    AUTH_SetCameraCurves(sequence->camera, jumps);
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        for (int c = 0; c < AUTH_CHARACTER_CURVES; c++) {
            sequence->characters[i].curves[c].angle = c >= AUTH_CHARACTER_ROTATION_X && c <= AUTH_CHARACTER_ROTATION_Z;
            sequence->characters[i].curves[c].jumps = (uint8_t)jumps;
        }
    }
    return true;
}

bool AUTH_Load(const char* filepath, AUTH_Sequence* sequence) {
    memset(sequence, 0, sizeof(AUTH_Sequence));
    sequence->data = File_LoadToMemoryDecompressed(filepath, &sequence->size);
    return sequence->data != NULL && ReadSequence(sequence, filepath);
}

bool AUTH_LoadFromMemory(const uint8_t* data, size_t size, const char* name, AUTH_Sequence* sequence) {
    memset(sequence, 0, sizeof(AUTH_Sequence));
    sequence->data = malloc(size + 1);
    if (sequence->data == NULL)
        return false;
    memcpy(sequence->data, data, size);
    sequence->size = size;
    return ReadSequence(sequence, name);
}

// Most keys of a section: the game stops on a section of 200 keys
#define AUTH_SECTION_KEYS 199

// Number of keys of the section that starts at the key first: up to the first key with the same time as the next one
static uint32_t SectionKeys(const AUTH_Curve* curve, uint32_t first) {
    uint32_t count = curve->count - first;
    for (uint32_t i = 0; i + 1 < count; i++) {
        if (curve->times[first + i] == curve->times[first + i + 1])
            return i + 1;
    }
    return count < AUTH_SECTION_KEYS ? count : AUTH_SECTION_KEYS;
}

// Slopes at the keys of a section of count keys from first: the tangents of its first and last keys, and at the others
// the slopes of a cubic spline through the keys (continuous second derivative), computed as the game does: the equations
// of the inner keys ignore the tangents of the ends, and the elimination uses the span 1 for the second inner key and the
// span 0 for the third (instead of the opposite)
static void SectionSlopes(const AUTH_Curve* curve, uint32_t first, uint32_t count, float* slopes) {
    const float* t = curve->times + first;
    const float* v = curve->values + first;
    slopes[0] = curve->tangents != NULL ? curve->tangents[first] : 0.0f;
    slopes[count - 1] = curve->tangents != NULL ? curve->tangents[first + count - 1] : 0.0f;
    if (count < 3)
        return;
    float h[AUTH_SECTION_KEYS], e[AUTH_SECTION_KEYS], c[AUTH_SECTION_KEYS], f[AUTH_SECTION_KEYS];
    for (uint32_t i = 0; i + 1 < count; i++) {
        h[i] = t[i + 1] - t[i];
        e[i] = v[i + 1] - v[i];
    }
    // Tridiagonal system of the inner keys r + 1: h[r + 1] m[r] + 2 (h[r] + h[r + 1]) m[r + 1] + h[r] m[r + 2] =
    // 3 (h[r + 1] e[r] / h[r] + h[r] e[r + 1] / h[r + 1]), solved without the terms of m[0] and m[count - 1]
    uint32_t rows = count - 2;
    c[0] = 2.0f * (t[2] - t[0]);
    float sum = h[0] * e[1] / h[1] + h[1] * e[0] / h[0];
    f[0] = sum + sum + sum;
    for (uint32_t r = 1; r < rows; r++) {
        float above = r == 1 ? h[1] : r == 2 ? h[0] : h[r - 1];
        float ratio = h[r + 1] / c[r - 1];
        c[r] = 2.0f * (t[r + 2] - t[r]) - ratio * above;
        sum = h[r] * e[r + 1] / h[r + 1] + h[r + 1] * e[r] / h[r];
        f[r] = sum + sum + sum - ratio * f[r - 1];
    }
    slopes[rows] = f[rows - 1] / c[rows - 1];
    for (uint32_t r = rows - 1; r-- > 0;)
        slopes[r + 1] = (f[r] - h[r] * slopes[r + 2]) / c[r];
}

// Whether the span of a section that ends at its key end (time > AUTH_JUMP_SPAN, span shorter than it) is a jump. The
// spans around it are taken from the keys of the curve that aren't the twins of its keys
static bool IsJump(const AUTH_Curve* curve, uint32_t first, uint32_t count, uint32_t end) {
    uint32_t key = first + end - 1;
    if (curve->jumps == AUTH_JUMPS_ALL)
        return true;
    int64_t previous = (int64_t)end - 2;
    previous = first + (previous < 0 ? previous - 1 : previous);
    uint64_t next = end + 1 >= count ? end + 2 : end + 1;
    next += first;
    bool hasPrevious = previous >= 0, hasNext = next < curve->count;
    float previousSpan = hasPrevious ? curve->times[key] - curve->times[previous] : 0.0f;
    if (curve->jumps == AUTH_JUMPS_AFTER_LONG)
        return hasPrevious && previousSpan > AUTH_JUMP_SPAN;
    float large = curve->angle ? AUTH_JUMP_ANGLE : AUTH_JUMP_CHANGE;
    if (fabsf(curve->values[key + 1] - curve->values[key]) > large)
        return true;
    if (hasPrevious && previousSpan < AUTH_JUMP_SPAN && fabsf(curve->values[key] - curve->values[previous]) > large)
        return true;
    return hasNext && curve->times[next] - curve->times[key + 1] < AUTH_JUMP_SPAN &&
        fabsf(curve->values[next] - curve->values[key + 1]) > large;
}

float AUTH_CurveValue(const AUTH_Curve* curve, float time, float fallback) {
    if (curve->count == 0)
        return fallback;
    // The section of the time: the game moves to the next section when the time reaches the last key of one
    uint32_t first = 0, count;
    for (;;) {
        count = SectionKeys(curve, first);
        // The game stays on a section of one key (none in the files)
        if (count < 2 || time < curve->times[first])
            return curve->values[first];
        if (time < curve->times[first + count - 1])
            break;
        if (first + count >= curve->count)
            return curve->values[first + count - 1];
        first += count;
    }
    uint32_t end = 1; // Key that ends the span of the time
    while (curve->times[first + end] <= time)
        end++;
    float slopes[AUTH_SECTION_KEYS];
    SectionSlopes(curve, first, count, slopes);
    // Cubic Hermite curve between the two keys, as the game writes it (Bernstein form)
    uint32_t key = first + end - 1;
    float t0 = curve->times[key], t1 = curve->times[key + 1];
    float v0 = curve->values[key], v1 = curve->values[key + 1];
    float span = t1 - t0, a = time - t0, b = t1 - time;
    float control0 = slopes[end - 1] * span + (v0 + v0 + v0);
    float control1 = (v1 + v1 + v1) - slopes[end] * span;
    float value = control1 * (b * (a * a)) + (b * b) * a * control0 + b * (b * b) * v0 + a * (a * a) * v1;
    value /= span * span * span;
    if (time > AUTH_JUMP_SPAN && span < AUTH_JUMP_SPAN && IsJump(curve, first, count, end))
        return v0;
    return value;
}

static bool IsSeparator(char c) {
    return c == '/' || c == '\\';
}

// Whether the 4 characters at text are id (uppercase), in any case
static bool SameID(const char* text, const char* id) {
    for (int i = 0; i < 4; i++) {
        if (toupper((unsigned char)text[i]) != id[i])
            return false;
    }
    return true;
}

AUTH_Jumps AUTH_JumpsOfPath(const char* path) {
    static const char* all[] = { "MA00", "OP00", "MS8A", "YDMA", "M3FB", "TOKI", "DXMS", "MFSY" };
    for (const char* c = path; *c != '\0'; c++) {
        if ((c != path && !IsSeparator(c[-1])) || toupper((unsigned char)c[0]) != 'S' || !SameID(c + 1, "CENE") ||
            !IsSeparator(c[5]))
            continue;
        const char* map = strpbrk(c + 6, "/\\");
        if (map == NULL || strcspn(map + 1, "/\\") != 4)
            break;
        map++;
        if (SameID(map, "NBIK"))
            return AUTH_JUMPS_LARGE;
        for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
            if (SameID(map, all[i]))
                return AUTH_JUMPS_ALL;
        }
        break;
    }
    return AUTH_JUMPS_AFTER_LONG;
}

// Code at 0x0C155260 of 1ST_READ.BIN: each key is looked at once, at the first frame half a frame after it
bool AUTH_IsCut(const AUTH_Curve* cameraX, uint32_t frame) {
    const float half = 0.5f / AUTH_FRAME_RATE, time = (float)frame / AUTH_FRAME_RATE;
    for (uint32_t i = 0; i + 1 < cameraX->count && cameraX->times[i] < time - half; i++) {
        if (cameraX->times[i] >= time - 3.0f * half && cameraX->times[i + 1] < time + half &&
            cameraX->times[i + 1] != cameraX->times[i])
            return true;
    }
    return false;
}

void AUTH_SetCameraCurves(AUTH_Curve curves[AUTH_CAMERA_CURVES], AUTH_Jumps jumps) {
    for (int c = 0; c < AUTH_CAMERA_CURVES; c++) {
        curves[c].angle = c == AUTH_CAMERA_ROLL || c == AUTH_CAMERA_FOV;
        curves[c].jumps = (uint8_t)jumps;
    }
}

int AUTH_FindCharacter(const AUTH_Sequence* sequence, uint32_t idValue) {
    for (uint32_t i = 0; i < sequence->characterCount; i++) {
        if (sequence->characters[i].idValue == idValue)
            return (int)i;
    }
    return -1;
}

float AUTH_ArgFloat(const AUTH_Command* command, uint32_t arg) {
    float value = 0.0f;
    if (arg < command->argCount)
        memcpy(&value, &command->args[arg], sizeof(value));
    return value;
}
