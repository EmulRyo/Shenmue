#ifndef __CLOTHSIMINTERNAL_H__
#define __CLOTHSIMINTERNAL_H__

// The simulation of the hair and the clothes of a character (clothSim.h), shared by its files: clothChains.c (the chains
// of nodes, OSAG), clothPanels.c (the cloth panels, CLMD) and clothSim.c (its creation, its state and its steps). The
// names of the fields of the game are given with their offsets in its records (e.g. "+0x94") where it helps to follow its
// code

#include <stdlib.h>
#include <string.h>
#include "render/clothMath.h"
#include "render/clothSim.h"

#define CLOTHSIM_SPHERES    28          // Of the body, for the chains (OSAG)
#define CLOTHSIM_HEADINGS   5

// ---------------------------------------------------------------------------------------------------------------------
// The chains (OSAG)

// A node of a chain (record 'OSAG', 264 bytes, made by 0x0C131B50)
typedef struct {
    int32_t     node;
    int32_t     parent;     // Record of the parent node, -1 if none (+0xFC)
    int32_t     child;      // Last record of a child node with the same ID, -1 if none (+0x100)
    uint16_t    id;
    uint8_t     depth;      // In its chain (+0xE low 5 bits)
    uint8_t     side;       // 1 if at rest on the +X side of the body (+0xE 0x20)
    uint8_t     front;      // 1 if at rest on the +Z side of the body (+0xE 0x40)
    // 0x83: the vertices of its mesh (position and normal, +0xF8), their number and their moved positions and normals
    // in the state (float [6 * vertexCount])
    float*      original;
    uint32_t    vertexCount;
    size_t      outAt;
} OsageRecord;

// What changes each frame
typedef struct {
    uint8_t     started;    // Its first frame done (+0xC)
    uint8_t     flags;      // +0xF: 0x80 at the start (8 frames, adding 0x10 each), bit 0 hit
    uint8_t     moved;      // Its matrix replaces the one of the node at the last frame (node +0x38)
    uint16_t    heading;    // +0x74
    int32_t     count;      // Frames until the next measure of the speed (+0xF4)
    Vector3     anchor;     // +0x50
    Vector3     previous;   // +0x5C
    Vector3     tip;        // +0x68
    int32_t     angles[3];  // +0x78
    float       speed;      // +0x84
    Vector3     sum;        // +0x88: of the moves of the anchor
    float       amplitudes[2]; // +0x94, +0x98 (degrees)
    float       phases[2];  // +0x9C, +0xA0 (degrees)
    float       offsets[2]; // +0xAC, +0xB0
    float       scale;      // +0xB4
    float       chainScale; // +0xB8
    float       turn;       // +0xBC
    // +0xA4 to +0xEB for the chains 0x7A to 0x7C: the angles X and Z (degrees) of the last 9 frames, the first one of
    // this frame; for 0x78 with wind: its offsets, across the heading and up, of the last 9 frames, and their speeds; for 0x8D: its offset, the lowest and highest heights of the anchor and the frames since them, the
    // height and the half period of its bounce
    float       work[20];
    Matrix      matrix;     // +0x10, in the map
    Matrix      model;      // The same in the space of the model
} OsageState;

// ---------------------------------------------------------------------------------------------------------------------
// The cloth panels (CLMD)

// A vertex of the grid of a panel (CLID, 84 bytes)
typedef struct {
    int16_t     vertex;
    uint8_t     pinned;     // The first row (0x10)
    uint8_t     edge;       // 0x20 | n: sewn to the vertex of the partner panel with the same mark; 0 if none
    int16_t     links[4];   // Up, down, left, right: index in the grid, -1 if none
    float       rests[4];   // Their distances
} ClothCell;

enum { LINK_UP, LINK_DOWN, LINK_LEFT, LINK_RIGHT };

// A sphere of the legs, in the space of its node (metres)
typedef struct {
    int32_t     node;
    Vector3     center;
    float       radius;
    uint16_t    mask;
} ClothSphere;

// A panel (record 'CLTH', 136 bytes) and its twin (the inside, record 'CLUR')
typedef struct {
    int32_t     node;
    uint16_t    id;
    int32_t     partner;    // Panel simulated with it (0xFFB6 and 0xFFB7, 0xFFB8 and 0xFFB9), -1 if none
    bool        loop;       // Closes around the body (0xFFBA): the ends of the rows are linked
    uint16_t    mask;       // Of the spheres that push it
    uint32_t    vertexCount;
    float*      original;   // Position and normal of each vertex of the mesh
    uint32_t    levels, elems;
    int32_t     pivot;
    ClothCell*  cells;
    int32_t     twin;       // Node, -1 if none
    uint32_t    twinCount;
    float*      twinOriginal;
    uint8_t*    twinOf;     // Vertex of the twin of each vertex
    Vector3*    rest;       // Positions and normals of the vertices in the space of the setup (0x0C28FC68): 2 per vertex
    // In the state
    size_t      flagsAt;    // uint8_t: 1 before the first frame, 0x40 hangs again
    size_t      lastAt;     // Vector3 [2 * vertexCount]: position and normal field of last frame, in the map (B)
    size_t      hitAt;      // int8_t [cells]: sphere hit at the last frame, -1 none
    size_t      groundedAt; // uint8_t [cells]
    size_t      outAt;      // float [6 * vertexCount]: positions then normals in the space of the node
    size_t      twinOutAt;  // float [6 * twinCount]
} ClothPanel;

#define PANEL_FIRST 0x01
#define PANEL_HANG  0x40

struct ClothSim {
    uint32_t        nodeCount;
    // The chains
    uint32_t        recordCount;
    OsageRecord*    records;
    int32_t*        recordOf;   // Of each node, -1 if none
    int32_t         sphereNodes[CLOTHSIM_SPHERES];
    Vector3         sphereCenters[CLOTHSIM_SPHERES];
    float           sphereRadii[CLOTHSIM_SPHERES];
    int32_t         headingNodes[CLOTHSIM_HEADINGS];
    int32_t         hands[2];   // 0xFFBE (side 0) and 0xFFBF (side 1)
    char            name[5];    // Of the body for the chains (+0 of the component): three letters and a space, or JOJL, JOJM
    const int8_t    (*osageSpheres)[4]; // Of the body (0x0C1321F0)
    bool            windy;      // Has nodes 0x79, 0x7C, 0x7E or 0x81, which sway with the gusts of the wind
    float           time;       // How fast it goes (0x0C21F518)
    ClothSim_Hair   hair;       // 0x0C21F520 to 0x0C21F544
    // The panels
    uint32_t        panelCount;
    ClothPanel*     panels;
    uint32_t        clothSphereCount;
    ClothSphere*    clothSpheres;
    Vector3*        clothCenters; // In the map at the last frame
    float           minRadius;  // Of the spheres (+0x30 of the component): twice it limits the rows of the closed panels
    const ClothSim_Body* body;
    uint8_t         firstFlags; // Of the model: CLOTHSIM_NO_GROUND but for the bodies CHA, SYU and KOK
    uint8_t         flags;      // CLOTHSIM_* (ClothSim_SetFlags)
    int32_t         hips;       // Node of the bone 0
    int32_t         steps[2][2]; // Nodes of the bones of the two steps
    bool            lowered[2]; // The step goes to the bone 0, 2 lower
    int32_t         firstType;  // Of the script of the character
    int32_t         type;       // How the panels move (ClothSim_SetType)
    Vector3         wind;       // Of the types 4, 7 and 9, at the last frame (+0x34 of the component)
    // The state
    size_t          stateSize;
    uint8_t*        state;
    uint8_t*        initial;
    size_t          osageAt;    // OsageState [recordCount]
    size_t          rngAt;      // uint32_t
    size_t          windAt;     // float [2]: time to the next change and magnitude of the wind (0x0C21F56C, 0x0C21F568)
    size_t          waveAt;     // uint32_t [2]: angles of the wind of the panels and of their wave (0x0C29030C, 0x0C290310)
    size_t          resetAt;    // uint8_t [2]: reset of the panels asked (0x10 of the component), flags of the last frame
    uint32_t        replacedCount;
    MT5Mesh_Replaced* replaced;
};

#define STATE(sim, type, at) ((type*)((sim)->state + (at)))

// Random numbers in [0, 1) (0x0C1CFEA0): a generator of the simulation, as the one of the game is shared by everything
static inline float Random(ClothSim* sim) {
    uint32_t* state = STATE(sim, uint32_t, sim->rngAt);
    *state = *state * 1103515245u + 12345u;
    return (float)((*state >> 8) & 0xFFFFFF) / 16777216.0f;
}

// The state of a node of the chains
static inline OsageState* Osage(ClothSim* sim, int32_t record) {
    return &STATE(sim, OsageState, sim->osageAt)[record];
}

// The positions of the vertices of a mesh and then their normals, from its vertices (position and normal of each one)
static inline void CopyVertices(float* out, const float* vertices, uint32_t count) {
    for (uint32_t v = 0; v < count; v++) {
        memcpy(&out[v * 3], &vertices[v * 6], 3 * sizeof(float));
        memcpy(&out[(count + v) * 3], &vertices[v * 6 + 3], 3 * sizeof(float));
    }
}

// clothSim.c

// The node that the poses move with a bone of the motions, -1 if none
int32_t ClothSim_BoneNode(const MT5Mesh* mesh, uint8_t bone);
// The position and the normal of each vertex of a node, to free. NULL on memory error
float* ClothSim_NodeVertices(const MT5_Node* node);

// clothChains.c

void ClothChains_Setup(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh, const char* body);
// The first state of the chains, with the random phases of their nodes
void ClothChains_Start(ClothSim* sim);
void ClothChains_Step(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground);

// clothPanels.c

void ClothPanels_Setup(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant);
void ClothPanels_Start(ClothSim* sim);
void ClothPanels_Step(ClothSim* sim, const Matrix* world, Matrix placement, float ground);

#endif
