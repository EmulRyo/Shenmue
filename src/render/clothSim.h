#ifndef __CLOTHSIM_H__
#define __CLOTHSIM_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <raylib.h>
#include "formats/model/mt5.h"
#include "render/mt5Mesh.h"

// The hair and the clothes of the characters that move with their motions, simulated as the game does (code of
// 1ST_READ.BIN, PAL v1.001), once per frame drawn (30 per second), from the pose of the body at the frame:
// - The chains of nodes 0x78 (the braid of Lan Di, KOK), 0x79 and 0x81 (his sleeves), "Osage" (OSAG component, setup at
//   0x0C131878, run by 0x0C13258C from the drawing of the character): the first two nodes of the braid swing back with
//   the speed of the head and rise until they leave the back, the others fall with gravity (Verlet), keep their length
//   and their bend, stay above the ground and outside the capsules of the body (28 spheres on its bones); the sleeves
//   sway with the speed of the arms and the turn of the hands. The chains 0x78 and 0x79 of every body take the
//   parameters of their body (gravity, damping, length, radius, swing or rigid root, how much they sway with the speed
//   of the head or the gusts of the wind), and the capsules of their body; the sleeves 0x81 of the other bodies sway
//   with the speed of the arms and the wind. The chains 0x7A and 0x7B swing back with the speed of their root, the
//   nodes below repeating the angles of their parent some frames later, out of capsules of the body; 0x7C, 0x7D and
//   0x7E sway with the speed and the wind (0x7D swings at its root, out of the torso); the meshes of the nodes 0x83 are
//   pushed out of the head; the nodes 0x8D move aside by a few millimetres at the rhythm of the bounce of the body.
// - The cloth panels 0xFFB6 to 0xFFBA (CLMD component, setup 0x0C0ADC9A, run by 0x0C0AE936 when the node is drawn, e.g.
//   the robe of Lan Di, the skirt of Nozomi): the vertices of the mesh make a grid of rows hanging from the first one,
//   which follows the body; each frame every row falls from the one above with half the speed of that one and a step
//   towards the knees or the ankles, keeps its distances, is pushed out of the spheres of the legs of the body (table
//   0x0C293378) and stays above the ground. The rows of 0xFFBA close around the body, at most twice the smallest sphere
//   between two vertices. The inside of a panel (its twin node, 0x56 to 0x5A) takes its vertices.
//   The programs choose another type of movement for some characters (ClothType, 0x142), with other spheres (1, 2, 4, 6
//   and 7), falling straight down (1, 2 and 5), with all the speed of the row above (7, 8 and 9, for those carried by a
//   ship or a motorbike, whose clothes would be left behind), or with a wind from their back and a wave (4, 7 and 9).
//   They can also leave the panels at rest or still, or let them go through the ground (ClothFlags, 0x025), which only
//   stops those of the bodies CHA, SYU and KOK at first.
// The positions are in metres, in the space of the map; the bones of the motions are the nodes of the bodies

// A sphere of a list of the cloth panels: in millimetres in the space of a bone of the motions
typedef struct {
    int16_t     x, y, z, radius;
    uint8_t     bone;   // ID of the bone of the motions
    uint8_t     group;  // 0xFF ends the list
} ClothSim_Sphere;

// A body of the table of the cloth panels
typedef struct {
    char        name[5];    // First three letters of the model and a space
    uint16_t    spheres;    // First sphere of its list in g_clothSpheres
    // Rules: edge type (stitched vertices), pivot column of the rows, bones of the step of the first rows and of the
    // next ones, first row of the second step, scale of the speed
    uint8_t     rules[6];
} ClothSim_Body;

extern const ClothSim_Sphere g_clothSpheres[];
extern const ClothSim_Body g_clothBodies[];
extern const uint32_t g_clothBodyCount;
// The last entry of the table, that ends it, is the one of the bodies that aren't in it
extern const ClothSim_Body g_clothDefaultBody;

// The 28 spheres of the body that the chains can't enter (0x0C1321F0): x, y, z and radius in centimetres in the space of
// their bones, for a list of bodies
typedef struct {
    const char* names;          // Groups of 4 characters: the three letters of the body and a space, or JOJL and JOJM
    int8_t      spheres[28][4];
} ClothSim_OsageSpheres;

extern const ClothSim_OsageSpheres g_osageSpheres[];
extern const uint32_t g_osageSphereCount;
// The spheres of the bodies that aren't in the list (0x0C2A6658)
extern const ClothSim_OsageSpheres g_osageDefaultSpheres;

// The types of the movement of the panels (ClothType)
#define CLOTHSIM_TYPES 10

// The flags of the panels (ClothFlags): they stay at rest, keep their last shape, go through the ground
#define CLOTHSIM_REST       0x02
#define CLOTHSIM_STILL      0x04
#define CLOTHSIM_NO_GROUND  0x08

extern const ClothSim_Sphere g_clothTypeSpheres[];
extern const int32_t g_clothTypeFirstSphere[CLOTHSIM_TYPES]; // -1: those of the body
extern const float g_clothWind4[8][20];
extern const float g_clothWave4Columns[20];
extern const float g_clothWave4Rows[8];
extern const float g_clothWave7[4][10];
extern const float g_clothWind9[8];

// What the programs set of all the chains (OsageValue, 0x164). All 0 at first
typedef struct {
    float       sleeveScales[2];    // KOK, by side (0 for -X): the length of the first node of the sleeves, 0 for that of the turn
                                    // of the hand
    float       sleeveAngles[2][3]; // KOK: their turn around X, Z and Y (degrees). X and Z replace the turn of the hand
    float       wind;               // Of the bodies SIH, SIN, HGR, MGR, SIX and SIY
    float       hairWind;           // Of the hair of NZM and HGN, by its sign to one side or the other
} ClothSim_Hair;

typedef struct ClothSim ClothSim;

// The simulation of the hair and the clothes of a character whose model (the file and its meshes) has these nodes. body:
// the first three letters of the model file (e.g. "KOK" for kok_m.mt5); variant: the Cloth command of its CHRT script (0
// if none). Returns NULL if nothing of the model is simulated, or on memory error
ClothSim* ClothSim_Create(const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant, uint32_t seed);
void ClothSim_Free(ClothSim* sim);
// The state that the frames change, to go back to a frame: its size, and its copy to and from a buffer of that size
size_t ClothSim_StateSize(const ClothSim* sim);
void ClothSim_SaveState(const ClothSim* sim, void* state);
void ClothSim_LoadState(ClothSim* sim, const void* state);
// Back to the state of its creation, before its first frame
void ClothSim_Restart(ClothSim* sim);
// What the game does when the character is placed elsewhere (0x0C13200C, OsageReset of the programs, 0x132): the chains follow the body for 8 frames, and
// the panels hang again from their first row at the next frame
void ClothSim_Reset(ClothSim* sim);
// The type of the movement of the panels from the next frame (ClothType, 0x142), -1 for the one of its creation. It isn't
// in the state: set it before each step
void ClothSim_SetType(ClothSim* sim, const MT5Mesh* mesh, int32_t type);
// The flags of the panels from the next frame (ClothFlags, 0x025): those set and cleared, the others are those of the body.
// They aren't in the state either
void ClothSim_SetFlags(ClothSim* sim, uint8_t set, uint8_t cleared);
// How fast the time of the chains goes from the next frame (OsageSpeed, 0x13F, 1 at first), and what the programs set of
// them. They aren't in the state either
void ClothSim_SetHair(ClothSim* sim, float speed, const ClothSim_Hair* hair);
// One frame: world, the world matrix of each node of the model in the pose of the body at the frame (in the space of the
// model); placement, the transform of the model in the map; ground, the height of the ground in the map
void ClothSim_Step(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground);
// Puts the nodes moved at the last frame in a pose of the body (world: of the frame, or a little later), with their
// children
void ClothSim_Apply(const ClothSim* sim, const MT5Mesh* mesh, Matrix* world);
// The vertices of the meshes moved at the last frame (the cloth panels and their twins, the nodes 0x83), in the space of
// their nodes.
// Returns their number of nodes; replaced points to them
uint32_t ClothSim_Replaced(const ClothSim* sim, const MT5Mesh_Replaced** replaced);
// The spheres that push the panels at the last frame, in the map (x, y, z, radius). Returns their number, up to max
uint32_t ClothSim_Spheres(const ClothSim* sim, Vector4* spheres, uint32_t max);
// The number of nodes of the chains, and of the panels
uint32_t ClothSim_ChainNodes(const ClothSim* sim);
uint32_t ClothSim_Panels(const ClothSim* sim);

#endif
