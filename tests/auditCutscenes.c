#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio/audioOutput.h"
#include "core/growArray.h"
#include "core/log.h"
#include "core/text.h"
#include "cutscene/cutsceneMusic.h"
#include "cutscene/cutsceneSounds.h"
#include "scenario/scnGame.h"
#include "testPlayer.h"

// The audit of the cutscenes: not a test (it isn't in the list of CTest, as what it finds isn't always a fault), but a
// search for what looks wrong in all the cutscenes of the index (resources/Shenmue1Cutscenes.tsv), opened as the
// application opens them (with their map, at their hour) and played frame by frame, without drawing them. It runs with
// SHENMUE_AUDIT set to the file to write, a line per finding, with these fields separated by tabs: map, scenes, cutscene
// and folder (as the index), kind, frame, character or name, value, visible (0 if the camera doesn't see it; for the jumps,
// 1 if it sees it before or after, 2 both; what is in front of it isn't known), distance in frames to the nearest cut of
// the camera (99 if none is near) and detail. tools/audit_report.py sorts them by severity, with what is already known of
// some (tools/audit_verdicts.tsv). Its kinds:
//   open, program    the cutscene can't be opened, or the program of the map doesn't play it
//   model, placed    a character of the cutscene, or one placed by the program, without model (value: frames in which it
//                    should be seen)
//   texture          a model without some of its textures (value: how many)
//   motion           a motion of the commands or of the program that isn't found or decoded
//   voice, lipsync, effect, sound, music, stream
//                    a sound that isn't found
//   call             a function of the game called by the program during the cutscene (value: the calls; name: its ID).
//                    detail: whether the run follows it, the calls with an argument that isn't known, the first arguments
//   body, joint      a character that jumps, or a joint of it relative to its body, from a frame to the next one, without a
//                    cut of the camera (value: meters)
//   spike            a character or a joint out of its place for a single frame
//   sync             a call of the program that places, attaches or shows a character near a cut (value: the frames from
//                    the cut to it; name: the character), to see whether the program and the camera go together
//   camera           a shot of the camera of a frame or two
//   end              the cutscene was read to its end (value: its frames), so a crash is known by its absence
// SHENMUE_AUDIT_PART=n/count audits only a part of the maps, to run several at once, and SHENMUE_AUDIT_ONLY=<map> or
// <map>/<cutscene> only that map or cutscene

#define INDEX_PATH          SHENMUE_RESOURCES "/Shenmue1Cutscenes.tsv"
#define FIELDS              12
#define HISTORY             4       // Frames kept of each character: k - 2 to k + 1
#define NO_CUT              99
#define CUT_NEAR            3
#define CUT_ANGLE           6.0f    // Degrees
#define CUT_MOVE            0.25f   // Meters
#define CUT_RATIO           4.0f    // To the moves of the frames before and after
#define BODY_JUMP           0.08f
#define JOINT_JUMP          0.12f
#define JUMP_RATIO          3.0f
#define SPIKE               0.05f
#define FAR_NODE            50.0f   // A node moved away by the program to hide it
#define DEFAULT_FOV         55.4f   // As the view

typedef struct {
    char        text[1024];
    const char* fields[FIELDS];     // map, scenes, cutscene, folder, duration, next, characters, hour, unused,
                                    // instead, notes, subtitle
} Row;

typedef struct {
    bool        shown;
    int         model;              // In the models of the player
    const char* image;
    Vector3     center;             // Mean of its nodes, in the map
    uint32_t    nodeCount;
    Vector3*    nodes;              // In the map, relative to the center
} Pose;

typedef struct {
    Pose        poses[HISTORY];
} Track;

typedef struct {
    int32_t     id;
    uint32_t    address;
    uint32_t    calls;
    uint32_t    unknown;            // Calls with an argument not known
    uint32_t    frame;              // Of the first one
    VM_Call     first;
} CallSite;

static struct {
    FILE*           file;
    const Row*      row;
    CutscenePlayer  player;
    uint32_t        siteCount;
    CallSite*       sites;
    bool*           posed;          // Characters posed at the current frame
    bool**          drawnNodes;     // DrawnNodes of each model of the player, NULL until used
} g_audit;

static void Find(const char* kind, uint32_t frame, const char* name, float value, int visible, int cut, const char* detail) {
    const char* const* f = g_audit.row->fields;
    fprintf(g_audit.file, "%s\t%s\t%s\t%s\t%s\t%u\t%s\t%.3f\t%d\t%d\t%s\n", f[0], f[1], f[2], f[3], kind, frame, name, value,
        visible, cut, detail);
}

// The calls of the program

static void OnCall(void* context, const SCNCutscene* cutscene, uint32_t frame, const VM_Call* call) {
    (void)context;
    if (cutscene != &g_audit.player.program)
        return;
    CallSite* site = NULL;
    for (uint32_t i = 0; i < g_audit.siteCount && site == NULL; i++) {
        if (g_audit.sites[i].address == call->address)
            site = &g_audit.sites[i];
    }
    if (site == NULL) {
        CallSite added = { .id = call->id, .address = call->address, .frame = frame, .first = *call };
        if (!GROWARRAY_PUSH(g_audit.sites, g_audit.siteCount, 64, added))
            return;
        site = &g_audit.sites[g_audit.siteCount - 1];
    }
    site->calls++;
    uint32_t count = call->count < VM_MAX_ARGUMENTS ? call->count : VM_MAX_ARGUMENTS;
    site->unknown += (call->known & ((1u << count) - 1)) != (1u << count) - 1;
}

// The functions that the run of a cutscene follows, or that need nothing of it
static bool IsFollowed(int32_t id) {
    static const uint16_t followed[] = { SCNGAME_START_THREAD, SCNGAME_KILL_THREAD, SCNGAME_FLOAT_MATH, SCNGAME_SET_POSITION,
        SCNGAME_GET_POSITION, SCNGAME_DETACH, SCNGAME_GET_ANGLE, SCNGAME_SET_ANGLE, SCNGAME_CHARACTER_DISPLAY,
        SCNGAME_CLOTH_FLAGS, SCNGAME_CHARACTER_SCALE, SCNGAME_CLOTH_RESET, SCNGAME_CLOTH_TYPE, SCNGAME_PLAY_MOTION,
        SCNGAME_MOTION_FRAME, SCNGAME_SCREEN_FADE, SCNGAME_MAP_CHANGE, SCNGAME_FOG, SCNGAME_FOG_ENABLE, SCNGAME_LINE_WALK,
        SCNGAME_MOTION_SPEED, SCNGAME_CUTSCENE, SCNGAME_SET_DATE, SCNGAME_GET_DATE, SCNGAME_HAND_POSE, SCNGAME_AMBIENT,
        SCNGAME_LIGHT, SCNGAME_SOUND, SCNGAME_BACK_COLORS, SCNGAME_REACH, SCNGAME_SKY_SHOWN, SCNGAME_FACE, SCNGAME_BODY_HAND,
        SCNGAME_MOTION_BANK, SCNGAME_CHARACTER_IMAGE, SCNGAME_EYELIDS, SCNGAME_MAP_DISPLAY, SCNGAME_EYES,
        SCNGAME_ARRAY_ACCESS, SCNGAME_PART_MOTION, SCNGAME_PART_MOTION_STOP, SCNGAME_ACTIVE, SCNGAME_MAP_POSITION,
        SCNGAME_SCROLL, SCNGAME_NODE, SCNGAME_SHAKE, SCNGAME_HAND, SCNGAME_ATTACH, SCNGAME_HAND_MOTION, SCNGAME_HAND_TURN,
        SCNGAME_HAND_CONTROL,
        SCNGAME_OBJECT_MOTION, SCNGAME_SOUND_BANKS, SCNGAME_SMOKE, SCNGAME_MIRROR, SCNGAME_LIGHT_GROUP, SCNGAME_EXPRESSION,
        SCNGAME_PARTICLE_SPRAY, SCNGAME_FOG_SET, SCNGAME_CHARACTER_OPACITY, SCNGAME_PACKAGE, SCNGAME_SEQUENCE, SCNGAME_POEM,
        SCNGAME_STREAM, SCNGAME_SHOT, SCNGAME_DISC_TRACK, SCNGAME_WATER, SCNGAME_EXISTS, SCNGAME_SOUND_BANK, SCNGAME_AMBIENT_CONTROL, SCNGAME_AMBIENT_SOURCE,
        SCNGAME_WEATHER_ENABLE, SCNGAME_SKY_WEATHER, SCNGAME_WEATHER, SCNGAME_WEATHER_AREA, SCNGAME_RAIN_SNOW,
        SCNGAME_ITEM_MODEL, SCNGAME_MAP_OPACITY, SCNGAME_CHARACTER_LIGHTS, SCNGAME_CHARACTER_LIGHT_COLOR, SCNGAME_OWN_LIGHT,
        SCNGAME_OWN_LIGHT_COLOR, SCNGAME_OWN_LIGHT_MODE, SCNGAME_LIGHTS_RESET, SCNGAME_BAKE_LIGHTS, SCNGAME_SLOT_SUN,
        SCNGAME_CHARACTER_SUN, SCNGAME_LIGHT_RESET, SCNGAME_LIGHT_ENABLE, SCNGAME_DIRECTIONAL_LIGHT, SCNGAME_POINT_LIGHT,
        SCNGAME_SPOT_LIGHT, SCNGAME_LIGHT_SETUP, SCNGAME_LIGHT_POSITION, SCNGAME_PHONE, SCNGAME_TEXT,
        SCNGAME_TEXT_HIDE, SCNGAME_SCREEN_FADE_KEPT, SCNGAME_BORDER, SCNGAME_PATH,
        SCNGAME_BODY_HAND_POSE, SCNGAME_TAIL_LAMP, SCNGAME_LOOK_AT, SCNGAME_LOOK_AT_START, SCNGAME_SHADOW,
        SCNGAME_SHADOW_LIGHTS, SCNGAME_SHADOW_KIND, SCNGAME_NECK, SCNGAME_MOTION_FLAGS, SCNGAME_ARM_TWIST,
        SCNGAME_OSAGE_SPEED, SCNGAME_OSAGE_VALUE, SCNGAME_BLUR, SCNGAME_BLUR_COPIES, SCNGAME_GRIP,
        SCNGAME_CAMERA_ZOOM, SCNGAME_IMAGE_NUMBER,
        // Its calls leave the characters opaque, as they are drawn (wiki MAPINFO, "Fade with the camera")
        SCNGAME_CAMERA_FADE,
        // No motion blended in a cutscene is of a character with other frames than the 5 of the start (wiki AUTH, "Blending of
        // the motions")
        SCNGAME_BLEND_FRAMES };
    for (size_t i = 0; i < sizeof(followed) / sizeof(followed[0]); i++) {
        if (followed[i] == id)
            return true;
    }
    return false;
}

static void ReportCalls(void) {
    for (uint32_t i = 0; i < g_audit.siteCount; i++) {
        const CallSite* site = &g_audit.sites[i];
        char id[16], detail[256];
        snprintf(id, sizeof(id), "%03X", (unsigned)site->id);
        const char* name = GameDB_GameFunctionName(site->id);
        int length = snprintf(detail, sizeof(detail), "%s %s, at 0x%X, %u unknown:", name != NULL ? name : "?",
            IsFollowed(site->id) ? "followed" : "ignored", site->address, site->unknown);
        for (uint32_t a = 0; a < site->first.count && a < VM_MAX_ARGUMENTS && length < (int)sizeof(detail) - 16; a++) {
            uint32_t value = site->first.values[a];
            if (!VM_Known(&site->first, a))
                length += snprintf(detail + length, sizeof(detail) - length, " ?");
            else if (value > 0x20202020 && value < 0x7F7F7F7F)
                length += snprintf(detail + length, sizeof(detail) - length, " %s", IDText(value));
            else
                length += snprintf(detail + length, sizeof(detail) - length, " %X", value);
        }
        Find("call", site->frame, id, (float)site->calls, true, NO_CUT, detail);
    }
}

// The camera

static Vector3 CameraForward(Camera3D camera) {
    return Vector3Normalize(Vector3Subtract(camera.target, camera.position));
}

static Camera3D CameraAt(uint32_t frame) {
    return Scene3D_CurveCamera(g_audit.player.sequence.camera, (frame + 0.001f) / AUTH_FRAME_RATE, DEFAULT_FOV);
}

static float CameraTurn(Camera3D a, Camera3D b) {
    return acosf(Clamp(Vector3DotProduct(CameraForward(a), CameraForward(b)), -1.0f, 1.0f)) * RAD2DEG;
}

// Per frame, the distance in frames to the nearest cut (negative: the cut comes after). Freed with free
static int* FindCuts(uint32_t frames) {
    int* distances = malloc((frames + 1) * sizeof(int));
    bool* cuts = calloc(frames + 2, sizeof(bool));
    float* turns = calloc(frames + 2, sizeof(float));
    float* moves = calloc(frames + 2, sizeof(float));
    if (distances != NULL && cuts != NULL && turns != NULL && moves != NULL) {
        Camera3D last = CameraAt(0);
        for (uint32_t f = 1; f < frames; f++) {
            Camera3D camera = CameraAt(f);
            turns[f] = CameraTurn(last, camera);
            moves[f] = Vector3Distance(last.position, camera.position);
            cuts[f] = fabsf(camera.fovy - last.fovy) > 5.0f;
            last = camera;
        }
        for (uint32_t f = 1; f < frames; f++) {
            float turn = f > 1 ? fminf(turns[f - 1], turns[f + 1]) : turns[f + 1];
            float move = f > 1 ? fminf(moves[f - 1], moves[f + 1]) : moves[f + 1];
            cuts[f] |= (turns[f] > CUT_ANGLE && turns[f] > CUT_RATIO * turn) || (moves[f] > CUT_MOVE && moves[f] > CUT_RATIO * move);
        }
        uint32_t previous = 0;
        for (uint32_t f = 0; f < frames; f++) {
            distances[f] = NO_CUT;
            for (int d = -CUT_NEAR; d <= CUT_NEAR; d++) {
                if ((int)f + d > 0 && (int)f + d < (int)frames && cuts[f + d] && abs(d) < abs(distances[f]))
                    distances[f] = -d;
            }
            if (!cuts[f])
                continue;
            if (previous > 0 && f - previous <= 2)
                Find("camera", previous, "camera", (float)(f - previous), true, 0, TextFormat("shot of %u frames, turned %.1f, moved %.2f",
                    f - previous, turns[f], moves[f]));
            previous = f;
        }
    }
    free(cuts);
    free(turns);
    free(moves);
    return distances;
}

static bool Sees(Camera3D camera, Vector3 point) {
    Vector3 forward, right, up;
    Scene3D_CameraAxes(camera, &forward, &right, &up);
    Vector3 to = Vector3Subtract(point, camera.position);
    float depth = Vector3DotProduct(to, forward);
    float half = tanf(camera.fovy * 0.5f * DEG2RAD) * depth;
    return depth > 0.05f && fabsf(Vector3DotProduct(to, up)) < half * 1.1f + 0.2f &&
        fabsf(Vector3DotProduct(to, right)) < half * (4.0f / 3.0f) * 1.1f + 0.2f;
}

// The program covers the screen at a frame of it
static bool Covered(uint32_t frame) {
    uint8_t color[4];
    return SCNCutscene_ScreenAt(&g_audit.player.program, frame, color) && color[0] >= 250;
}

// The poses

static bool CharacterDrawn(void* context, uint32_t character) {
    (void)context;
    return g_audit.posed[character];
}

static bool IsShown(uint32_t idValue, bool displayed, uint32_t frame) {
    float opacity = 1.0f;
    SCNCutscene_ShownAt(&g_audit.player.program, idValue, frame, &displayed);
    SCNCutscene_OpacityAt(&g_audit.player.program, idValue, frame, &opacity);
    return displayed && opacity > 0.05f;
}

// The nodes of a model with vertices drawn: the others (e.g. 0x47001 of Ryo, which goes on where a walk takes him and
// comes back at each repeat) aren't seen. NULL on memory error
static const bool* DrawnNodes(int model) {
    if (g_audit.drawnNodes == NULL)
        g_audit.drawnNodes = calloc(g_audit.player.modelCount + 1, sizeof(bool*));
    if (g_audit.drawnNodes == NULL || g_audit.drawnNodes[model] != NULL)
        return g_audit.drawnNodes != NULL ? g_audit.drawnNodes[model] : NULL;
    const MT5Mesh* mesh = &g_audit.player.models[model].model.mesh;
    bool* drawn = g_audit.drawnNodes[model] = calloc(mesh->nodeCount + 1, sizeof(bool));
    for (uint32_t g = 0; drawn != NULL && g < mesh->groupCount; g++) {
        for (int v = 0; v < mesh->groups[g].mesh.vertexCount; v++) {
            if (mesh->groups[g].nodes[v] < mesh->nodeCount)
                drawn[mesh->groups[g].nodes[v]] = true;
        }
    }
    return drawn;
}

static void KeepPose(Pose* pose, int model, const char* image, const Matrix* nodes, uint32_t count, Matrix transform) {
    const bool* drawn = nodes != NULL && count > 0 ? DrawnNodes(model) : NULL;
    if (drawn == NULL)
        nodes = NULL;
    pose->shown = true;
    pose->model = model;
    pose->image = image;
    if (count == 0)
        nodes = NULL;
    if (nodes != NULL && count > pose->nodeCount) {
        Vector3* grown = realloc(pose->nodes, count * sizeof(Vector3));
        if (grown == NULL)
            count = 0;
        else
            pose->nodes = grown;
    }
    pose->center = (Vector3) { transform.m12, transform.m13, transform.m14 };
    pose->nodeCount = nodes != NULL ? count : 0;
    Vector3 sum = Vector3Zero();
    uint32_t used = 0;
    for (uint32_t n = 0; n < pose->nodeCount; n++) {
        Vector3 local = { nodes[n].m12, nodes[n].m13, nodes[n].m14 };
        pose->nodes[n] = Vector3Transform(local, transform);
        if (drawn[n] && Vector3Length(local) < FAR_NODE) {
            sum = Vector3Add(sum, pose->nodes[n]);
            used++;
        }
    }
    if (used > 0)
        pose->center = Vector3Scale(sum, 1.0f / used);
    for (uint32_t n = 0; n < pose->nodeCount; n++)
        pose->nodes[n] = Vector3Subtract(pose->nodes[n], pose->center);
}

// What the commands and the program do to a character around a frame, to tell the cause of a jump
static const char* Causes(uint32_t idValue, uint32_t frame) {
    static char text[128];
    text[0] = '\0';
    const CutscenePlayer* player = &g_audit.player;
    const SCNCutscene* program = &player->program;
    for (uint32_t i = 0; i < player->sequence.commandCount; i++) {
        const AUTH_Command* command = &player->sequence.commands[i];
        if (command->opcode == AUTH_COMMAND_MOTION && Arg(command, 0) == idValue && command->frame == frame) {
            snprintf(text, sizeof(text), "motion 0x%X %u-%u; ", Arg(command, 1), Arg(command, 2), Arg(command, 3));
            break;
        }
    }
#define CAUSE(calls, count, name) \
    for (uint32_t i = 0; i < program->count; i++) { \
        uint32_t drawn = SCNCutscene_DrawnFrame(program->calls[i].frame); \
        if (program->calls[i].character == idValue && drawn + 1 >= frame && drawn <= frame) { \
            size_t length = strlen(text); \
            snprintf(text + length, sizeof(text) - length, name " at %u; ", drawn); \
            break; \
        } \
    }
    CAUSE(places, placeCount, "placed")
    CAUSE(attaches, attachCount, "attached")
    CAUSE(displays, displayCount, "displayed")
    CAUSE(nodes, nodeCount, "nodes")
    CAUSE(partMotions, partMotionCount, "part motion")
    CAUSE(playMotions, playMotionCount, "program motion")
    CAUSE(objectMotions, objectMotionCount, "object motion")
    CAUSE(reaches, reachCount, "reach")
#undef CAUSE
    // Its curves jump, in the file
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        if (player->sequence.characters[c].idValue != idValue || !HasMovement(&player->sequence.characters[c]))
            continue;
        const AUTH_Curve* curves = player->sequence.characters[c].curves;
        float last = (frame - 1 + 0.001f) / AUTH_FRAME_RATE, now = (frame + 0.001f) / AUTH_FRAME_RATE;
        float moved = Vector3Distance(CurvePoint(&curves[AUTH_CHARACTER_X], last), CurvePoint(&curves[AUTH_CHARACTER_X], now));
        Vector3 turn = Vector3Subtract(CurvePoint(&curves[AUTH_CHARACTER_ROTATION_X], now),
            CurvePoint(&curves[AUTH_CHARACTER_ROTATION_X], last));
        size_t length = strlen(text);
        snprintf(text + length, sizeof(text) - length, "curves %.3f m %.0f deg; ", moved, fmaxf(fabsf(turn.x), fmaxf(fabsf(turn.y),
            fabsf(turn.z))));
        break;
    }
    return text;
}

static bool SamePose(const Pose* a, const Pose* b) {
    return a->shown && b->shown && a->model == b->model && a->nodeCount == b->nodeCount &&
        (a->image == b->image || (a->image != NULL && b->image != NULL && strcmp(a->image, b->image) == 0));
}

// The camera sees a part of a character: its center, or any of the nodes drawn (a person near the camera can be seen with
// the hips out of the picture). It doesn't know what is in front of it
static bool SeesPose(Camera3D camera, const Pose* pose) {
    if (Sees(camera, pose->center))
        return true;
    for (uint32_t n = 0; n < pose->nodeCount; n++) {
        if (DrawnNodes(pose->model)[n] && Vector3Length(pose->nodes[n]) <= FAR_NODE &&
            Sees(camera, Vector3Add(pose->center, pose->nodes[n])))
            return true;
    }
    return false;
}

// The jump from the frame k - 1 to k, with the poses from k - 2 to k + 1
static void CheckJump(const Track* track, uint32_t idValue, const char* id, uint32_t k, const int* cuts) {
    const Pose* p[HISTORY];
    for (int i = 0; i < HISTORY; i++)
        p[i] = &track->poses[(k + 2 + i) % HISTORY];   // k - 2 is (k + 2) % 4
    if (!SamePose(p[1], p[2]) || cuts[k] == 0 || Covered(SCNCutscene_ProgramFrame(k)) ||
        Covered(SCNCutscene_ProgramFrame(k - 1)))
        return;
    bool before = SamePose(p[0], p[1]) && cuts[k - 1] != 0;
    bool after = SamePose(p[2], p[3]) && cuts[k + 1] != 0;
    if (!before && !after)
        return;
    int visible = SeesPose(CameraAt(k), p[2]) + SeesPose(CameraAt(k - 1), p[1]);
    float d[3] = { Vector3Distance(p[0]->center, p[1]->center), Vector3Distance(p[1]->center, p[2]->center),
        Vector3Distance(p[2]->center, p[3]->center) };
    float back = before && after ? Vector3Distance(p[1]->center, p[3]->center) : 1e9f;
    float around = fmaxf(before ? d[0] : 0.0f, after ? d[2] : 0.0f);
    if (back < 0.3f * fminf(d[1], d[2]) && fminf(d[1], d[2]) > SPIKE)
        Find("spike", k, id, fminf(d[1], d[2]), visible, cuts[k], TextFormat("body; %s", Causes(idValue, k)));
    else if (d[1] > BODY_JUMP && d[1] > JUMP_RATIO * around + 0.02f)
        Find("body", k, id, d[1], visible, cuts[k], TextFormat("around %.3f %.3f; %s", d[0], d[2], Causes(idValue, k)));
    float worst = 0.0f, worstSpike = 0.0f;
    uint32_t node = 0, spikeNode = 0;
    for (uint32_t n = 0; n < p[2]->nodeCount; n++) {
        if (!DrawnNodes(p[2]->model)[n] || Vector3Length(p[1]->nodes[n]) > FAR_NODE || Vector3Length(p[2]->nodes[n]) > FAR_NODE)
            continue;
        float r0 = before ? Vector3Distance(p[0]->nodes[n], p[1]->nodes[n]) : 0.0f;
        float r1 = Vector3Distance(p[1]->nodes[n], p[2]->nodes[n]);
        float r2 = after ? Vector3Distance(p[2]->nodes[n], p[3]->nodes[n]) : 0.0f;
        if (before && after && fminf(r1, r2) > SPIKE && Vector3Distance(p[1]->nodes[n], p[3]->nodes[n]) < 0.3f * fminf(r1, r2) &&
            r0 < 0.5f * r1) {
            if (fminf(r1, r2) > worstSpike) {
                worstSpike = fminf(r1, r2);
                spikeNode = n;
            }
        } else if (r1 > JOINT_JUMP && r1 > JUMP_RATIO * fmaxf(r0, r2) + 0.02f && r1 > worst) {
            worst = r1;
            node = n;
        }
    }
    const MT5Mesh* mesh = &g_audit.player.models[p[2]->model].model.mesh;
    if (worstSpike > 0.0f)
        Find("spike", k, id, worstSpike, visible, cuts[k], TextFormat("node 0x%X; %s", mesh->nodes[spikeNode].id, Causes(idValue, k)));
    if (worst > 0.0f)
        Find("joint", k, id, worst, visible, cuts[k], TextFormat("node 0x%X; %s", mesh->nodes[node].id, Causes(idValue, k)));
}

// The calls near a cut of the camera, by the frame that they are drawn at
static void CheckSync(const int* cuts, uint32_t frames) {
    const SCNCutscene* program = &g_audit.player.program;
#define SYNC(calls, count, name) \
    for (uint32_t i = 0; i < program->count; i++) { \
        uint32_t frame = SCNCutscene_DrawnFrame(program->calls[i].frame); \
        if (frame > 0 && frame < frames && cuts[frame] != NO_CUT) \
            Find("sync", frame, IDText(program->calls[i].character), (float)cuts[frame], true, cuts[frame], name); \
    }
    SYNC(places, placeCount, "placed")
    SYNC(attaches, attachCount, "attached")
    SYNC(displays, displayCount, "displayed")
    SYNC(images, imageCount, "image")
#undef SYNC
}

// The program gives the character the model of a door, drawn with the map unless the cutscene moves it
static bool IsMapDoor(uint32_t idValue) {
    const SCNCutscene* program = &g_audit.player.program;
    for (uint32_t i = 0; i < program->imageCount; i++) {
        if (program->images[i].character == idValue && program->images[i].door)
            return true;
    }
    return false;
}

// Plays the cutscene, without the hair and the clothes
static void CheckFrames(const MapScene* scene) {
    CutscenePlayer* player = &g_audit.player;
    const AUTH_Sequence* sequence = &player->sequence;
    uint32_t characters = sequence->characterCount, count = characters + player->placedCount;
    Track* tracks = calloc(count + 1, sizeof(Track));
    uint32_t* missing = calloc(count + 1, sizeof(uint32_t));    // Frames in which one without model should be seen
    uint32_t* missingFirst = calloc(count + 1, sizeof(uint32_t));
    g_audit.posed = calloc(characters + 1, sizeof(bool));
    int* cuts = FindCuts(sequence->duration);
    bool ok = tracks != NULL && missing != NULL && missingFirst != NULL && g_audit.posed != NULL && cuts != NULL;
    player->characterDrawn = CharacterDrawn;
    if (ok)
        CheckSync(cuts, sequence->duration);
    for (uint32_t frame = 0; ok && frame < sequence->duration; frame++) {
        player->time = frame / AUTH_FRAME_RATE;
        uint32_t called = CutscenePlayer_ProgramFrame(player);
        CutsceneModels_Update(player);
        Camera3D camera = CameraAt(frame);
        bool covered = Covered(called);
        memset(g_audit.posed, 0, characters * sizeof(bool));
        for (uint32_t c = 0; c < characters; c++) {
            if (player->characterModels[c].model >= 0 && HasMovement(&sequence->characters[c])) {
                CutscenePose_ComputeBody(player, c);
                g_audit.posed[c] = true;
            }
        }
        for (uint32_t i = 0; i < count; i++) {
            Pose* pose = &tracks[i].poses[frame % HISTORY];
            pose->shown = false;
            if (i < characters) {
                const AUTH_Character* character = &sequence->characters[i];
                const CutscenePlayer_CharacterModel* model = &player->characterModels[i];
                if (!HasMovement(character) || !IsShown(character->idValue, model->displayed, called))
                    continue;
                if (model->model >= 0)
                    KeepPose(pose, model->model, model->image, CutscenePose_BodyWorld(player, i),
                        player->models[model->model].model.mesh.nodeCount, CutscenePose_CharacterTransform(player, i));
                else if (!covered && Sees(camera, CutscenePose_CurvePosition(player, i, frame)) && missing[i]++ == 0)
                    missingFirst[i] = frame;
            } else {
                const CutscenePlayer_Placed* placed = &player->placed[i - characters];
                if (!IsShown(placed->idValue, placed->displayed, called) || (placed->shownOnly && scene != NULL &&
                    MapScene_HasCharacter(scene, placed->id)))
                    continue;
                Matrix transform;
                if (placed->model >= 0 && CutscenePose_ProgramTransform(player, placed, &transform))
                    KeepPose(pose, placed->model, NULL, NULL, 0, transform);
                else if (placed->model < 0 && !placed->shownOnly && !covered && CutscenePose_PlacedDrawn(player, placed, called)) {
                    float position[3] = { 0 }, angle[3] = { 0 };
                    bool known = SCNCutscene_PlaceAt(&player->program, placed->idValue, called, position, angle);
                    const SCNCutscene_Attach* attach = SCNCutscene_AttachAt(&player->program, placed->idValue, called);
                    bool attached = attach != NULL && attach->parent != 0;
                    if ((attached || (known && Sees(camera, (Vector3) { position[0], position[1], position[2] }))) && missing[i]++ == 0)
                        missingFirst[i] = frame;
                }
            }
        }
        if (frame >= 2) {
            for (uint32_t i = 0; i < count; i++) {
                const char* id = i < characters ? sequence->characters[i].id : player->placed[i - characters].id;
                uint32_t idValue = i < characters ? sequence->characters[i].idValue : player->placed[i - characters].idValue;
                CheckJump(&tracks[i], idValue, id, frame - 1, cuts);
            }
        }
    }
    for (uint32_t i = 0; ok && i < count; i++) {
        if (i < characters && player->characterModels[i].model < 0 && HasMovement(&sequence->characters[i]))
            Find("model", missingFirst[i], sequence->characters[i].id, (float)missing[i], missing[i] > 0, NO_CUT,
                player->characterModels[i].source != NULL ? "invalid model file" : "not found");
        if (i >= characters && player->placed[i - characters].model < 0 && !player->placed[i - characters].shownOnly &&
            !IsMapDoor(player->placed[i - characters].idValue))
            Find("placed", missingFirst[i], player->placed[i - characters].id, (float)missing[i], missing[i] > 0, NO_CUT,
                player->placed[i - characters].source != NULL ? "invalid model file" : "not found");
        for (int h = 0; h < HISTORY; h++)
            free(tracks[i].poses[h].nodes);
    }
    CHECK(ok, "%s %s: memory error", g_audit.row->fields[0], g_audit.row->fields[2]);
    player->characterDrawn = NULL;
    free(tracks);
    free(missing);
    free(missingFirst);
    free(cuts);
    free(g_audit.posed);
    g_audit.posed = NULL;
    for (uint32_t m = 0; g_audit.drawnNodes != NULL && m < player->modelCount; m++)
        free(g_audit.drawnNodes[m]);
    free(g_audit.drawnNodes);
    g_audit.drawnNodes = NULL;
}

// The files

static void CheckMotions(void) {
    CutscenePlayer* player = &g_audit.player;
    for (uint32_t i = 0; i < player->sequence.commandCount; i++) {
        const AUTH_Command* command = &player->sequence.commands[i];
        int character = AUTH_FindCharacter(&player->sequence, Arg(command, 0));
        if (command->opcode != AUTH_COMMAND_MOTION || character < 0 || player->characterModels[character].model < 0 ||
            CutsceneMotions_FindOfCommand(player, command) != NULL)
            continue;
        Find("motion", command->frame, IDText(Arg(command, 0)), 0.0f, true, NO_CUT, TextFormat("0x%X of the commands%s", Arg(command, 1),
            player->models[player->characterModels[character].model].body ? "" : ", not a body"));
    }
    const SCNCutscene* program = &player->program;
#define CHECK_MOTIONS(calls, count, name) \
    for (uint32_t i = 0; i < program->count; i++) { \
        if (program->calls[i].motion != 0 && CutsceneMotions_Find(player, program->calls[i].motion) == NULL) \
            Find("motion", program->calls[i].frame, IDText(program->calls[i].character), 0.0f, true, NO_CUT, \
                TextFormat("0x%X of " name, program->calls[i].motion)); \
    }
    CHECK_MOTIONS(playMotions, playMotionCount, "PlayMotion")
    CHECK_MOTIONS(partMotions, partMotionCount, "PartMotion")
    CHECK_MOTIONS(objectMotions, objectMotionCount, "ObjectMotion")
#undef CHECK_MOTIONS
}

static void CheckTextures(const MT5Render_Model* model, const char* id, const char* name) {
    if (model->loadedTextures < model->textureCount)
        Find("texture", 0, id, (float)(model->textureCount - model->loadedTextures), true, NO_CUT, TextFormat("of %u of %s",
            model->textureCount, name));
}

static void CheckModels(void) {
    const CutscenePlayer* player = &g_audit.player;
    for (uint32_t c = 0; c < player->sequence.characterCount; c++) {
        const char* id = player->sequence.characters[c].id;
        if (player->characterModels[c].model < 0)
            continue;
        const CutscenePlayer_Model* model = &player->models[player->characterModels[c].model];
        CheckTextures(&model->model, id, GetFileName(model->path));
        if (player->faces[c].loaded)
            CheckTextures(&player->faces[c].model, id, player->faces[c].name);
        for (int h = 0; h < CUTSCENEPLAYER_HAND_SIDES; h++) {
            if (player->hands[c].hands[h].loaded)
                CheckTextures(&player->hands[c].hands[h].model, id, "the hand");
        }
    }
    for (uint32_t i = 0; i < player->placedCount; i++) {
        if (player->placed[i].model >= 0)
            CheckTextures(&player->models[player->placed[i].model].model, player->placed[i].id,
                GetFileName(player->models[player->placed[i].model].path));
    }
}

static void CheckSounds(const char* package, const char* soundMapinfo) {
    const CutscenePlayer* player = &g_audit.player;
    const AUTH_Sequence* sequence = &player->sequence;
    const SCNCutscene* program = player->program.found ? &player->program : NULL;
    CutsceneSounds_Load(player->sceneFolder[0] != '\0' ? player->sceneFolder : NULL, soundMapinfo, package, sequence, program);
    for (uint32_t i = 0; i < sequence->commandCount; i++) {
        const AUTH_Command* command = &sequence->commands[i];
        const char* name = "";
        if (command->opcode == AUTH_COMMAND_VOICE) {
            name = Arg(command, 1) < sequence->soundCount ? sequence->sounds[Arg(command, 1)] : "?";
            int character = AUTH_FindCharacter(sequence, Arg(command, 0));
            if (!CutsceneSounds_HasSound(i))
                Find("voice", command->frame, IDText(Arg(command, 0)), 0.0f, true, NO_CUT, name);
            else if (CutsceneSounds_LipSync(i) == NULL)
                Find("lipsync", command->frame, IDText(Arg(command, 0)), 0.0f, character >= 0, NO_CUT, name);
        } else if (command->opcode == AUTH_COMMAND_SOUND && command->argCount < 9 && Arg(command, 1) != 0xFFFFFFFF &&
            !CutsceneSounds_HasSound(i)) {
            name = Arg(command, 2) < sequence->soundCount ? sequence->sounds[Arg(command, 2)] : "?";
            Find("effect", command->frame, IDText(Arg(command, 0)), 0.0f, true, NO_CUT, TextFormat("0x%X %s", Arg(command, 1), name));
        }
    }
    for (uint32_t i = 0; program != NULL && i < program->soundCount; i++) {
        const SCNCutscene_Sound* sound = &program->sounds[i];
        uint8_t operation = (uint8_t)sound->command;
        if ((operation == SCNCUTSCENE_SOUND_MUSIC || operation == SCNCUTSCENE_SOUND_SHOT) && CutsceneMusic_BankOf(i) == NULL)
            Find("music", sound->frame, "music", 0.0f, true, NO_CUT, TextFormat("0x%X in the slot %u%s", sound->command, sound->slot,
                sound->carried ? ", carried" : ""));
        else if ((operation == 0xA9 || operation == 0xAB) && !CutsceneSounds_HasProgramSound(i))
            Find("sound", sound->frame, "program", 0.0f, true, NO_CUT, TextFormat("0x%X in the slot %u%s", sound->command, sound->slot,
                sound->carried ? ", carried" : ""));
    }
    for (uint32_t i = 0; program != NULL && i < program->bankCount; i++) {
        if (program->banks[i].slot == SCNCUTSCENE_STREAM_SLOT && !CutsceneMusic_HasStream(i))
            Find("stream", program->banks[i].frame, "music", 0.0f, true, NO_CUT, program->banks[i].name);
    }
    CutsceneSounds_Free();
}

// The cutscenes

static struct {
    char                map[32];    // The map loaded, e.g. "01/D000"
    char                path[1024];
    int                 hour;
    bool                loaded;
    MapScene            scene;
    MapScene_Options    options;
    bool                read;
    TestProgram         program;
    SD_Data             slots;
} g_map = { .options = { .lights = true, .date = true, .sky = true, .weather = true } };

static void FreeMap(void) {
    if (g_map.loaded)
        MapScene_Free(&g_map.scene);
    if (g_map.read) {
        SD_FreeData(&g_map.slots);
        TestPlayer_FreeProgram(&g_map.program);
    }
    g_map.loaded = g_map.read = false;
    g_map.map[0] = '\0';
}

static void LoadMap(const TestContext* context, const char* map, int minutes) {
    if (strcmp(g_map.map, map) != 0) {
        FreeMap();
        snprintf(g_map.map, sizeof(g_map.map), "%s", map);
        TestPlayer_MapPath(context, map, g_map.path);
        g_map.read = TestPlayer_ReadProgram(context, map, &g_map.program);
        memset(&g_map.slots, 0, sizeof(g_map.slots));
        if (g_map.read)
            MapProgram_ReadSlotCutscenes(g_map.path, &g_map.program.data, &g_map.slots);
        // The date of the application at its start, for each map
        g_map.options.dateSet = false;
        MAPINFO_File file;
        g_map.loaded = MAPINFO_Load(g_map.path, &file) && MapScene_Load(&g_map.scene, g_map.path, &file, &g_map.options);
        g_map.hour = g_map.options.hour;
    }
    int hour = minutes >= 0 ? MapSceneDate_NearestHour(minutes) : g_map.hour;
    if (g_map.loaded && g_map.scene.hasDate && hour != g_map.options.hour) {
        MapSceneDate_SetOptionsHour(&g_map.options, hour);
        MapSceneDate_Set(&g_map.scene, g_map.options.gameDate);
    }
}

// The load of a cutscene of the index, NULL if not found
static const SD_Reference* FindReference(const SD_Data* data, const char* name, const char* folder) {
    for (uint32_t i = 0; i < data->count; i++) {
        const SD_Reference* r = &data->references[i];
        if (r->kind == SD_SEQUENCE && Text_EqualsIgnoreCase(r->name, name) && Text_EqualsIgnoreCase(r->folder, folder))
            return r;
    }
    return NULL;
}

static void AuditRow(const TestContext* context, const Row* row) {
    const char* const* f = row->fields;
    g_audit.row = row;
    g_audit.siteCount = 0;
    int hour, minute, minutes = sscanf(f[7], "%d:%d", &hour, &minute) == 2 ? hour * 60 + minute : -1;
    LoadMap(context, TextFormat("%.2s/%s", f[1], f[0]), minutes);

    CutscenePlayer* player = &g_audit.player;
    AUTH_Sequence sequence;
    char package[SD_NAME_SIZE] = "", soundMapinfo[1024];
    snprintf(soundMapinfo, sizeof(soundMapinfo), "%s", g_map.path);
    MapScene* scene = g_map.loaded ? &g_map.scene : NULL;
    bool opened, ran;
    SCNCutscene_SetObserver(OnCall, NULL);
    if (f[3][0] == '\0') {
        int cutscene = atoi(f[2]);
        opened = CutscenePlayer_LoadMapCutscene(g_map.path, (uint32_t)cutscene, &sequence) &&
            CutscenePlayer_Open(player, &sequence, g_map.path, cutscene, NULL, NULL, NULL, scene, &ran);
    } else {
        const SD_Reference* reference = g_map.read ? FindReference(&g_map.program.data, f[2], f[3]) : NULL;
        if (reference == NULL && g_map.read)
            reference = FindReference(&g_map.slots, f[2], f[3]);
        char bank[1024];
        bool hasBank = reference != NULL && MapProgram_SequenceMotionBank(g_map.path, &g_map.program.data, reference, bank, sizeof(bank));
        opened = reference != NULL && CutscenePlayer_LoadMapSequence(g_map.path, reference, &sequence, package) &&
            CutscenePlayer_Open(player, &sequence, g_map.path, reference->number, package, reference, hasBank ? bank : NULL, scene, &ran);
        if (reference != NULL)
            MapProgram_SequenceMapinfo(g_map.path, reference, soundMapinfo, sizeof(soundMapinfo));
    }
    SCNCutscene_SetObserver(NULL, NULL);
    if (!opened) {
        Find("open", 0, f[2], 0.0f, true, NO_CUT, "");
        fflush(g_audit.file);
        return;
    }
    if (!player->program.found)
        Find("program", 0, f[2], 0.0f, true, NO_CUT, "not played by the program");
    else if (player->program.run.stopped > 0)
        Find("program", 0, f[2], (float)player->program.run.stopped, true, NO_CUT, "threads stopped by the emulation");
    ReportCalls();
    CheckModels();
    CheckMotions();
    // As the view: the package, else the folder of the map
    char folder[64];
    snprintf(folder, sizeof(folder), "%s", GetFileName(GetDirectoryPath(player->path)));
    CheckSounds(package[0] != '\0' ? package : folder, soundMapinfo);
    CheckFrames(scene);
    Find("end", 0, f[2], (float)player->sequence.duration, true, NO_CUT, "");
    fflush(g_audit.file);
    CutscenePlayer_Close(player);
}

static bool ReadRow(FILE* file, Row* row) {
    if (fgets(row->text, sizeof(row->text), file) == NULL)
        return false;
    row->text[strcspn(row->text, "\r\n")] = '\0';
    char* text = row->text;
    for (int i = 0; i < FIELDS; i++) {
        row->fields[i] = text;
        char* tab = strchr(text, '\t');
        if (tab == NULL)
            tab = text + strlen(text);
        else
            *tab++ = '\0';
        text = tab;
    }
    return true;
}

void Test_AuditCutscenes(const TestContext* context) {
    const char* output = getenv("SHENMUE_AUDIT");
    if (output == NULL || output[0] == '\0') {
        Test_Info("not run without SHENMUE_AUDIT, the file to write");
        return;
    }
    int part = 0, parts = 1;
    const char* partText = getenv("SHENMUE_AUDIT_PART");
    if (partText != NULL && (sscanf(partText, "%d/%d", &part, &parts) != 2 || parts < 1))
        part = 0, parts = 1;
    const char* only = getenv("SHENMUE_AUDIT_ONLY");
    if (!TestPlayer_Start(context))
        return;
    Log_SetLevel(LOGLEVEL_ERROR);
    FILE* index = fopen(INDEX_PATH, "r");
    g_audit.file = fopen(output, "w");
    CHECK(index != NULL && g_audit.file != NULL, "can't read %s or write %s", INDEX_PATH, output);
    static Row row;
    char last[64] = "";
    int maps = -1;
    uint32_t count = 0;
    bool header = true;
    while (index != NULL && g_audit.file != NULL && ReadRow(index, &row)) {
        if (header) {
            header = false;
            continue;
        }
        const char* map = TextFormat("%s %s", row.fields[0], row.fields[1]);
        if (strcmp(map, last) != 0) {
            snprintf(last, sizeof(last), "%s", map);
            maps++;
        }
        size_t length = strlen(row.fields[0]);
        bool selected = only == NULL || only[0] == '\0' || (Text_EqualsIgnoreCase(only, row.fields[0])) ||
            (strlen(only) > length && only[length] == '/' && strncmp(only, row.fields[0], length) == 0 &&
            Text_EqualsIgnoreCase(only + length + 1, row.fields[2]));
        if (maps % parts != part % parts || !selected)
            continue;
        double start = GetTime();
        AuditRow(context, &row);
        printf("  %s %s %s %s: %.1f s\n", row.fields[0], row.fields[1], row.fields[2], row.fields[3], GetTime() - start);
        fflush(stdout);
        count++;
    }
    FreeMap();
    if (index != NULL)
        fclose(index);
    if (g_audit.file != NULL)
        fclose(g_audit.file);
    free(g_audit.sites);
    Test_Info("%u cutscenes audited", count);
}
