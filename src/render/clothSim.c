// The hair and the clothes of the characters, as the game simulates them (see clothSim.h). The names of the fields of
// the game are given with their offsets in its records (e.g. "+0x94") where it helps to follow its code
#include "render/clothSim.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <raymath.h>

#define CLOTHSIM_TURN       65536.0f    // Angles of the game: 0x10000 per turn
#define CLOTHSIM_SPHERES    28          // Of the body, for the chains (OSAG)
#define CLOTHSIM_HEADINGS   5
#define CLOTHSIM_MAX_LEVELS 9           // Rows of a panel
#define CLOTHSIM_MAX_ELEMS  20          // Vertices of a row

// ---------------------------------------------------------------------------------------------------------------------
// Matrices: column vectors, a * b applies b first, as the matrix library of the game (which multiplies the current
// matrix on the right)

static Matrix Mul(Matrix a, Matrix b) {
    return MatrixMultiply(b, a);
}

static Vector3 Origin(Matrix m) {
    return (Vector3) { m.m12, m.m13, m.m14 };
}

static Vector3 Point(Matrix m, Vector3 v) {
    return Vector3Transform(v, m);
}

static float Radians(int32_t angle) {
    return (float)(int16_t)angle * (2.0f * PI / CLOTHSIM_TURN);
}

// Degrees to an angle of the game, as it converts them (deg * 8192 / 45, truncated)
static int32_t DegreesAngle(float degrees) {
    return (int32_t)(degrees * 8192.0f / 45.0f);
}

static float SinDegrees(float degrees) {
    return sinf(Radians(DegreesAngle(degrees)));
}

static Matrix RotX(int32_t a) { return MatrixRotateX(Radians(a)); }
static Matrix RotY(int32_t a) { return MatrixRotateY(Radians(a)); }
static Matrix RotZ(int32_t a) { return MatrixRotateZ(Radians(a)); }

// Rotation around X, then Y, then Z (0x0C091868)
static Matrix RotXYZ(const int32_t a[3]) {
    return Mul(Mul(RotZ(a[2]), RotY(a[1])), RotX(a[0]));
}

static Matrix Translate(Vector3 v) {
    return MatrixTranslate(v.x, v.y, v.z);
}

// Rotations given by their sine and cosine (0x0C1D4000, 0x0C1D4280)
static Matrix RotXSinCos(float s, float c) {
    Matrix m = MatrixIdentity();
    m.m5 = c; m.m6 = s; m.m9 = -s; m.m10 = c;
    return m;
}

static Matrix RotZSinCos(float s, float c) {
    Matrix m = MatrixIdentity();
    m.m0 = c; m.m1 = s; m.m4 = -s; m.m5 = c;
    return m;
}

static int32_t NodeAngle(float degrees) {
    return (int32_t)lroundf(degrees * CLOTHSIM_TURN / 360.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// The bones of the motions (IDs of the template of the body, 0x0C2A22C4) and the nodes of the bodies that the poses move
// with them: the hips (0, the origin of the torso), the torso (2), the head (0x2F), the arms of the -Z side (7 shoulder,
// 9 upper arm, 0xA forearm, 0xB and 0xC hand) and of the +Z side (0xD to 0x12), the pelvis (0x14), the legs of the -Z
// side (0x18 thigh, 0x19 shin, 0x1A and 0x1B foot) and of the +Z side (0x1F to 0x22). The others (the roots of the
// inverse kinematics) take the nearest node
typedef struct {
    uint8_t     bone;
    uint16_t    node;
} BoneNode;

static const BoneNode g_boneNodes[] = {
    { 0x00, 0x0001 }, { 0x01, 0x0001 }, { 0x02, 0x0001 }, { 0x03, 0xFFBD }, { 0x04, 0xFFBD }, { 0x05, 0xFFBD },
    { 0x06, 0xFFBD }, { 0x2F, 0xFFBD }, { 0x07, 0x0009 }, { 0x08, 0x000A }, { 0x09, 0x000A }, { 0x0A, 0x000B },
    { 0x0B, 0xFFBE }, { 0x0C, 0xFFBE }, { 0x0D, 0x0004 }, { 0x0E, 0x0005 }, { 0x0F, 0x0005 }, { 0x10, 0x0006 },
    { 0x11, 0xFFBF }, { 0x12, 0xFFBF }, { 0x13, 0x000E }, { 0x14, 0x000E }, { 0x15, 0x000E }, { 0x16, 0x0015 },
    { 0x17, 0x0015 }, { 0x18, 0x0015 }, { 0x19, 0x0016 }, { 0x1A, 0x0017 }, { 0x1B, 0x0017 }, { 0x1D, 0x0010 },
    { 0x1E, 0x0010 }, { 0x1F, 0x0010 }, { 0x20, 0x0011 }, { 0x21, 0x0012 }, { 0x22, 0x0012 },
};

// First node with the ID (lowest 16 bits) in the order of the file (depth first, as the game searches), -1 if none
static int32_t FindNode(const MT5Mesh* mesh, uint32_t id) {
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        if ((mesh->nodes[i].id & 0xFFFF) == id)
            return (int32_t)i;
    }
    return -1;
}

static int32_t BoneNodeIndex(const MT5Mesh* mesh, uint8_t bone) {
    for (size_t i = 0; i < sizeof(g_boneNodes) / sizeof(g_boneNodes[0]); i++) {
        if (g_boneNodes[i].bone == bone) {
            // The hands of the bodies with both: 7 and 0xC under the forearms, 0xFFBF and 0xFFBE under them
            int32_t node = FindNode(mesh, g_boneNodes[i].node);
            if (node < 0 && g_boneNodes[i].node == 0xFFBE)
                node = FindNode(mesh, 0x0C);
            if (node < 0 && g_boneNodes[i].node == 0xFFBF)
                node = FindNode(mesh, 0x07);
            return node;
        }
    }
    return -1;
}

static int32_t FirstChild(const MT5Mesh* mesh, int32_t node) {
    for (uint32_t i = (uint32_t)node + 1; i < mesh->nodeCount; i++) {
        if (mesh->nodes[i].parent == node)
            return (int32_t)i;
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------------
// The chains (OSAG)

// The bones of the spheres of the body (0x0C2A6150); their positions and radii are those of the body (g_osageSpheres)
static const uint8_t g_osageBones[CLOTHSIM_SPHERES] = {
    0x2F, 0x2F, 0x2F, 0x2F, 0x02, 0x02, 0x02, 0x02, 0x07, 0x07, 0x0D, 0x0D, 0x09, 0x09,
    0x0F, 0x0F, 0x0A, 0x0A, 0x10, 0x10, 0x14, 0x14, 0x14, 0x14, 0x18, 0x18, 0x1F, 0x1F,
};
// The capsules of the body that the braid can't enter: first sphere and number of spheres (0x0C094914)
static const uint8_t g_osageCapsules[][2] = {
    { 0, 2 }, { 2, 2 }, { 4, 4 }, { 8, 2 }, { 10, 2 }, { 12, 2 }, { 14, 2 }, { 16, 2 }, { 18, 4 }, { 22, 2 }, { 24, 2 },
};

// The headings of the parts of the body (0x0C2A6088): a bone and three directions in its space, the first one, or the
// second or the third one when the first one goes up or down
typedef struct {
    uint8_t     bone;
    Vector3     directions[3];
} Heading;

static const Heading g_headings[CLOTHSIM_HEADINGS] = {
    { 0x2F, { { 1, 0, 0 }, { 1, 0, -1 }, { 1, 0, 1 } } },
    { 0x02, { { 0, -1, 0 }, { -1, -1, 0 }, { 1, -1, 0 } } },
    { 0x14, { { 0, 1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } } },
    { 0x0A, { { 1, 0, 0 }, { 1, -1, 0 }, { 1, 1, 0 } } },
    { 0x10, { { 1, 0, 0 }, { 1, -1, 0 }, { 1, 1, 0 } } },
};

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
    // this frame; for 0x8D: its offset, the lowest and highest heights of the anchor and the frames since them, the
    // height and the half period of its bounce
    float       work[18];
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

// ---------------------------------------------------------------------------------------------------------------------
// Random numbers in [0, 1) (0x0C1CFEA0): a generator of the simulation, as the one of the game is shared by everything

static float Random(ClothSim* sim) {
    uint32_t* state = STATE(sim, uint32_t, sim->rngAt);
    *state = *state * 1103515245u + 12345u;
    return (float)((*state >> 8) & 0xFFFFFF) / 16777216.0f;
}

// ---------------------------------------------------------------------------------------------------------------------
// Geometry of the chains

static float Length(Vector3 v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

// p at the distance length from a, in its direction (0x0C094B14)
static void FixLength(Vector3 a, Vector3* p, float length) {
    Vector3 d = Vector3Subtract(*p, a);
    float l = fmaxf(Length(d), 1e-4f);
    *p = Vector3Add(a, Vector3Scale(d, length / l));
}

// Limit of the bend at a, with pp the anchor of the parent (0x0C094880)
static void Bend(Vector3 a, Vector3* p, Vector3 pp, float length) {
    Vector3 d = Vector3Subtract(*p, a), e = Vector3Subtract(a, pp);
    float dd = Vector3DotProduct(d, d);
    if (dd <= 0.0f)
        return;
    float t = -Vector3DotProduct(e, d) / dd;
    if (t > 0.2f) {
        Vector3 bent = Vector3Add(e, Vector3Scale(d, t));
        *p = Vector3Add(pp, Vector3Scale(bent, Length(e) / fmaxf(Length(bent), 1e-4f)));
        FixLength(a, p, length);
    }
}

// Pushes p out of a capsule made of n spheres (x, y, z, radius), from the first one to the last one (0x0C094B58).
// Returns true if it was inside
static bool Capsule(const Vector3* centers, const float* radii, uint32_t n, Vector3* p, float radius) {
    Vector3 q = centers[0];
    float r = radii[0];
    for (uint32_t i = 1; i < n; i++) {
        Vector3 d = Vector3Subtract(q, centers[i]);
        float t = Vector3DotProduct(Vector3Subtract(*p, centers[i]), d) / fmaxf(Vector3DotProduct(d, d), 1e-7f);
        if (n > 2) {
            if (t > 0.6f)
                t -= 0.1f;
            else if (t < 0.4f)
                t += 0.1f;
        }
        t = Clamp(t, 0.0f, 1.0f);
        q = Vector3Add(centers[i], Vector3Scale(d, t));
        r = radii[i] + (r - radii[i]) * t;
    }
    Vector3 away = Vector3Subtract(*p, q);
    float distance = Length(away);
    if (distance >= radius + r)
        return false;
    *p = Vector3Add(q, Vector3Scale(away, (radius + r) / fmaxf(distance, 1e-4f)));
    return true;
}

// The capsules of the body, each push followed by the length from a (0x0C094914)
static bool Body(const ClothSim* sim, Vector3 a, Vector3* p, float length, float radius) {
    bool hit = false;
    for (size_t i = 0; i < sizeof(g_osageCapsules) / sizeof(g_osageCapsules[0]); i++) {
        uint32_t first = g_osageCapsules[i][0], n = g_osageCapsules[i][1];
        if (Capsule(&sim->sphereCenters[first], &sim->sphereRadii[first], n, p, radius)) {
            FixLength(a, p, length);
            hit = true;
        }
    }
    return hit;
}

// Translation to a and the rotation that turns the -Y axis to p - a (0x0C094A74)
static Matrix Aim(Vector3 a, Vector3 p) {
    Matrix m = Translate(a);
    Vector3 d = Vector3Subtract(p, a);
    float l = Length(d);
    if (l <= 0.0f)
        return m;
    if (d.x * d.x <= d.z * d.z) {
        float h = sqrtf(d.y * d.y + d.z * d.z);
        if (h * h > 1e-7f)
            m = Mul(m, RotXSinCos(-d.z / h, -d.y / h));
        m = Mul(m, RotZSinCos(d.x / l, h / l));
    }
    else {
        float h = sqrtf(d.x * d.x + d.y * d.y);
        if (h * h > 1e-7f)
            m = Mul(m, RotZSinCos(d.x / h, -d.y / h));
        m = Mul(m, RotXSinCos(-d.z / l, h / l));
    }
    return m;
}

// ---------------------------------------------------------------------------------------------------------------------
// The helpers of the nodes of the chains

static OsageState* Osage(ClothSim* sim, int32_t record) {
    return &STATE(sim, OsageState, sim->osageAt)[record];
}

// 0x0C136DC0: the heading of the parent in the chain, or of a part of the body with a turn
static uint16_t HeadingOf(ClothSim* sim, int32_t record, const uint16_t* headings, int entry, uint16_t turn) {
    const OsageRecord* r = &sim->records[record];
    if (r->depth > 0 && r->parent >= 0)
        return Osage(sim, r->parent)->heading;
    return (uint16_t)(headings[entry] + turn);
}

// 0x0C136E12: the speed of the anchor, measured every 6 frames
static float Speed(OsageState* s) {
    if (s->flags & 0xF0) {
        s->count = 6;
        s->sum = Vector3Zero();
        s->speed = 0.0f;
        return 0.0f;
    }
    Vector3 d = Vector3Subtract(s->anchor, s->previous);
    float a = Radians(s->heading), sn = sinf(a), cs = cosf(a);
    s->sum = Vector3Add(s->sum, (Vector3) { d.x * cs - d.z * sn, d.y, d.x * sn + d.z * cs });
    if (--s->count <= 0) {
        s->count = 6;
        s->speed = 5.0f * Length(s->sum);
        s->sum = Vector3Zero();
    }
    s->previous = s->anchor;
    return s->speed;
}

// 0x0C136F44: the amplitudes go to their targets
static void StepAmplitudes(OsageState* s, float stepA, float stepB, float targetA, float targetB) {
    const float steps[2] = { stepA, stepB }, targets[2] = { targetA, targetB };
    for (int i = 0; i < 2; i++) {
        float a = s->amplitudes[i];
        if (a > targets[i]) {
            a -= steps[i];
            if (a < 0.0f)
                a = 0.0f;
        }
        else {
            a += steps[i];
            if (a > targets[i])
                a = targets[i];
        }
        s->amplitudes[i] = a;
    }
}

// 0x0C136F98: the phases turn, with the random part of the frame
static void StepPhases(OsageState* s, const float jitter[2], float a, float b) {
    const float steps[2] = { a, b };
    for (int i = 0; i < 2; i++) {
        float phase = s->phases[i] + jitter[i] + steps[i];
        phase = fmodf(phase, 360.0f);
        if (phase < 0.0f)
            phase += 360.0f;
        s->phases[i] = phase;
    }
}

// The matrix of a swinging node, from its anchor turned by its angles (0x0C136FF6), and the tip at its child
static Vector3 Swing(OsageState* s, float degrees, Vector3 child, float k) {
    s->angles[0] = DegreesAngle(degrees);
    s->matrix = Mul(Mul(Mul(Translate(s->anchor), RotY(s->angles[1])), RotX(s->angles[0])), RotZ(s->angles[2]));
    s->moved = 1;
    return Point(s->matrix, Vector3Scale(child, k));
}

// ---------------------------------------------------------------------------------------------------------------------
// The handlers of the nodes of the chains

// The body of the chains is one of these (groups of 4 characters)
static bool IsBody(const ClothSim* sim, const char* names) {
    for (; names[0] != '\0'; names += 4) {
        if (memcmp(sim->name, names, 4) == 0)
            return true;
    }
    return false;
}

// The bodies whose chains sway with the wind of the program (0x0C21F540) and never meet the ground
#define WIND_BODIES "SIH SIN HGR MGR SIX SIY "

enum { BRAID_FALL, BRAID_RIGID, BRAID_SWING };

typedef struct {
    int     mode;       // BRAID_FALL (Verlet), BRAID_RIGID (keeps its pose) or BRAID_SWING (raised by the speed)
    float   gravity, damping, k, radius;
    int     entry;      // Of the heading of the part of the body (0x0C136DC0)
} BraidParameters;

// The parameters of a node 0x78 by its body and its depth in the chain (0x0C133358 up to 0x0C13383E)
static BraidParameters BraidParametersOf(const ClothSim* sim, const OsageRecord* r, bool hasChild) {
    BraidParameters p = { BRAID_FALL, 0.01f, 0.8f, 1.0f, 0.001f, 0 };
    uint8_t d = r->depth;
    if (IsBody(sim, "X62 "))
        p = (BraidParameters) { BRAID_FALL, 0.02f, 0.7f, 1.0f, d == 0 ? 0.01f : 0.005f, 0 };
    else if (IsBody(sim, "SIA TWA MIH "))
        p = (BraidParameters) { BRAID_FALL, 0.02f, 0.7f, 1.0f, 0.01f, 0 };
    else if (IsBody(sim, "GKB KAO THS JOJL"))
        p = (BraidParameters) { BRAID_FALL, 0.025f, 0.9f, 1.2f, 0.001f, 0 };
    else if (IsBody(sim, "HSB KHY "))
        p = (BraidParameters) { BRAID_FALL, 0.025f, 0.75f, 1.5f, 0.01f, 0 };
    else if (IsBody(sim, "AME AMG "))
        p = (BraidParameters) { BRAID_FALL, 0.015f, 0.75f, (d & 1) ? 0.75f : 1.25f, 0.015f, 0 };
    else if (IsBody(sim, "MME FRO "))
        p = (BraidParameters) { BRAID_FALL, 0.015f, 0.8f, 2.5f, 0.025f, 0 };
    else if (IsBody(sim, "HPE "))
        p = (BraidParameters) { BRAID_FALL, 0.02f, 0.7f, 1.1f, 0.01f, 0 };
    else if (IsBody(sim, "SYE SYJ SYP "))
        p = (BraidParameters) { d == 0 ? BRAID_SWING : BRAID_FALL, 0.015f, 0.85f, 1.0f, 0.002f, 0 };
    else if (IsBody(sim, "SIH SIN SIX SIY "))
        p = (BraidParameters) { BRAID_FALL, 0.013f, 0.8f, d == 0 ? 3.5f : d == 1 ? 2.4f : d == 2 ? 1.3f : 1.7f, 0.005f, 0 };
    else if (IsBody(sim, "YYI ACS "))
        p = (BraidParameters) { BRAID_FALL, 0.015f, 0.85f, hasChild ? 1.1f : 0.5f, hasChild ? 0.01f : 0.005f, 0 };
    else if (IsBody(sim, "CHJ "))
        p = (BraidParameters) { BRAID_FALL, 0.025f, 0.8f, d == 0 ? 0.75f : 1.0f, d == 0 ? 0.01f : 0.005f, 0 };
    else if (IsBody(sim, "KOK ")) {
        p = (BraidParameters) { BRAID_FALL, 0.025f, 0.6f, 1.5f, 0.01f, 0 };
        if (d == 0) {
            p.mode = BRAID_SWING;
            p.k = 0.8f;
            p.radius = 0.015f;
        }
        else if (d == 1) {
            p.mode = BRAID_SWING;
            p.k = 1.0f;
        }
        else if (d == 2) {
            p.gravity = 0.035f;
            p.k = 1.2f;
        }
        else if (d == 3)
            p.gravity = 0.03f;
    }
    else if (IsBody(sim, "HHM HHN HHT HHY "))
        // The heading of the upper arm of their side (0x0C133808)
        p = (BraidParameters) { BRAID_FALL, 0.03f, 0.7f, 1.2f, 0.015f, r->side ? 4 : 3 };
    else if (IsBody(sim, "REN "))
        p = d == 0 ? (BraidParameters) { BRAID_RIGID, 0.02f, 0.75f, 1.0f, 0.01f, 0 } :
            (BraidParameters) { BRAID_FALL, 0.02f, 0.75f, 1.1f, 0.002f, 0 };
    else if (IsBody(sim, "HGR MGR "))
        p = (BraidParameters) { BRAID_FALL, 0.01f, 0.8f, d <= 1 ? 1.5f : d <= 3 ? 1.7f : d == 4 ? 1.3f : 1.1f, 0.01f, 0 };
    else if (IsBody(sim, "HPX "))
        p = (BraidParameters) { BRAID_SWING, 0.025f, 0.65f, r->front ? 1.5f : 10.0f, 0.015f, 0 };
    else if (IsBody(sim, "HPY "))
        p = (BraidParameters) { BRAID_FALL, 0.015f, 0.75f, 1.6f, 0.001f, 0 };
    else if (IsBody(sim, "JOJM"))
        p = (BraidParameters) { BRAID_FALL, 0.0055f, 0.85f, 1.2f, 0.025f, 0 };
    return p;
}

// The braids and locks 0x78 (0x0C133358). The wind of the program (0x0C21F540, the bodies of WIND_BODIES) is 0 unless
// a program sets it, so its sway isn't here
static void Braid(ClothSim* sim, int32_t record, const MT5Mesh* mesh, Matrix base, const uint16_t* headings,
    const float jitter[2], float ground, float* floor) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    int32_t childNode = FirstChild(mesh, r->node);
    Vector3 child = mesh->nodes[childNode >= 0 ? childNode : r->node].position;
    BraidParameters p = BraidParametersOf(sim, r, childNode >= 0);
    s->heading = HeadingOf(sim, record, headings, p.entry, 0x8000);
    float gravity = p.gravity, damping = p.damping, k = p.k, radius = p.radius;
    if (IsBody(sim, "KOK ") && r->depth > 0 && r->parent >= 0) {
        s->speed = Osage(sim, r->parent)->speed;
        if (s->speed > 4.0f)
            gravity = 0.7f;
    }
    Vector3 old = s->anchor;
    Matrix current = Mul(base, Translate(mesh->nodes[r->node].position));
    s->anchor = Origin(current);

    if (p.mode == BRAID_RIGID) {
        // 0x0C133B7E: the rotation of the node
        const MT5Mesh_Node* node = &mesh->nodes[r->node];
        const int32_t rotation[3] = { NodeAngle(node->rotation.x), NodeAngle(node->rotation.y), NodeAngle(node->rotation.z) };
        memcpy(s->angles, rotation, sizeof(rotation));
        s->matrix = Mul(current, RotXYZ(rotation));
        s->moved = 1;
        return;
    }
    if (p.mode == BRAID_SWING) {
        float speed = Speed(s);
        StepAmplitudes(s, 5.0f, 0.0f, fminf(speed * 12.0f, 50.0f), 0.0f);
        StepPhases(s, jitter, 20.0f, 0.0f);
        float angle = fmaxf(s->amplitudes[0] * (1.0f + 0.1f * SinDegrees(s->phases[0])), 0.0f);
        s->angles[1] = s->heading;
        s->angles[2] = 0;
        s->tip = Swing(s, angle, child, k);
        const Vector3* centers = &sim->sphereCenters[4];
        const float* radii = &sim->sphereRadii[4];
        if (!Capsule(centers, radii, 4, &s->tip, radius))
            return;
        // Raised until it leaves the back, then lowered until it touches it, then raised by small steps out of it
        do {
            angle += 10.0f;
            if (angle > 120.0f) {
                angle = 120.0f;
                break;
            }
            s->tip = Swing(s, angle, child, k);
            s->flags |= 1;
        } while (Capsule(centers, radii, 4, &s->tip, radius));
        for (;;) {
            s->tip = Swing(s, angle, child, k);
            if (Capsule(centers, radii, 4, &s->tip, radius))
                break;
            angle -= 1.0f;
            if (angle < 0.0f) {
                angle = 0.0f;
                break;
            }
        }
        for (;;) {
            s->tip = Swing(s, angle, child, k);
            if (!Capsule(centers, radii, 4, &s->tip, radius))
                break;
            angle += 0.1f;
            if (angle > 120.0f) {
                angle = 120.0f;
                break;
            }
        }
        return;
    }

    // Verlet: the speed of the tip damped on the ground plane, with gravity
    Vector3 v;
    if (s->flags & 0xF0) {
        v = Vector3Subtract(s->anchor, old);
        v.y -= 0.1f;
    }
    else {
        v = (Vector3) { (s->tip.x - s->previous.x) * damping, (s->tip.y - s->previous.y) - gravity,
            (s->tip.z - s->previous.z) * damping };
    }
    s->previous = s->tip;
    Vector3 tip = Vector3Add(s->tip, v);
    // The bodies swayed by the wind of the program never ask the ground (0x0C133E7C)
    if (*floor < -10000.0f && !IsBody(sim, WIND_BODIES))
        *floor = ground;
    if (tip.y < *floor) {
        tip.y = *floor;
        s->flags |= 1;
    }
    float length = k * Length(child);
    FixLength(s->anchor, &tip, length);
    if (r->depth > 0 && r->parent >= 0)
        Bend(s->anchor, &tip, Osage(sim, r->parent)->anchor, length);
    // REN (0x0C133F08): the tip pulled by a fifth towards the tip of its child at the last frame, unless the anchor is
    // far beyond the tip from the child, and set back to its length
    if (r->child >= 0 && !(s->flags & 0xF0) && IsBody(sim, "REN ")) {
        Vector3 d = Vector3Subtract(Osage(sim, r->child)->tip, tip);
        float t = Vector3DotProduct(Vector3Subtract(s->anchor, tip), d) / Vector3DotProduct(d, d);
        if (t > -0.6f) {
            tip = Vector3Add(tip, Vector3Scale(d, 0.2f));
            FixLength(s->anchor, &tip, length);
        }
    }
    if (Body(sim, s->anchor, &tip, length, radius))
        s->flags |= 1;
    s->tip = tip;
    s->matrix = Mul(Aim(s->anchor, tip), RotY(s->heading));
    s->moved = 1;
}

// The sleeves 0x81 (0x0C136130): they sway with the speed of the arm and the wind (its gusts, 0x0C1371A6), without
// collisions. KOK: also with the turn of the hand; the bodies of WIND_BODIES: a little and tilted by 1.5 degrees
static void Sleeve(ClothSim* sim, int32_t record, const MT5Mesh* mesh, const Matrix* world, Matrix base,
    const uint16_t* headings, const float jitter[2], float wind) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    const MT5Mesh_Node* node = &mesh->nodes[r->node];
    s->heading = HeadingOf(sim, record, headings, 1, 0);
    Matrix current = Mul(base, Translate(node->position));
    s->anchor = Origin(current);
    float speed = Speed(s);
    s->offsets[0] = s->offsets[1] = 0.0f;
    s->scale = 1.0f;
    s->turn = 0.0f;
    float targetA, targetB;
    if (IsBody(sim, WIND_BODIES)) {
        // 0x0C136546
        targetA = fminf(2.0f * speed + wind, 1.5f);
        targetB = fminf(3.0f * speed + wind, 1.5f);
        s->offsets[0] = s->offsets[1] = -1.5f;
    }
    else if (!IsBody(sim, "KOK ")) {
        // 0x0C1365A8
        targetA = 2.0f * speed + wind;
        targetB = 4.0f * speed + wind;
    }
    else if (r->depth == 0) {
        // The wind is taken up to 0.1 (it is at least 0.5)
        wind = fminf(wind, 0.1f);
        targetA = fminf(speed + wind, 3.0f);
        targetB = fminf(2.0f * speed + wind, 3.0f);
        // The turn of the hand of the side (its rotation in the space of its parent) lifts and shortens the sleeve
        int32_t hand = sim->hands[r->side];
        if (hand >= 0 && mesh->nodes[hand].parent >= 0) {
            Matrix local = Mul(MatrixInvert(world[mesh->nodes[hand].parent]), world[hand]);
            Vector3 v = Vector3Negate(Vector3Normalize((Vector3) { local.m0, local.m1, local.m2 }));
            s->offsets[0] = -4.5f * v.y;
            s->offsets[1] = -4.5f * v.z;
            s->scale = 1.0f - 0.35f * sqrtf(v.y * v.y + v.z * v.z);
        }
        s->chainScale = s->scale;
    }
    else {
        targetA = targetB = speed;
        if (r->parent >= 0) {
            const OsageState* parent = Osage(sim, r->parent);
            s->offsets[0] = 1.1f * parent->offsets[0];
            s->offsets[1] = 1.1f * parent->offsets[1];
            float p = parent->chainScale;
            if (fabsf(p) > 1e-6f) {
                s->scale = (0.2f + 0.8f * p) / p;
                s->chainScale = s->scale * p;
            }
        }
    }
    StepAmplitudes(s, 0.2f, 0.2f, targetA, targetB);
    StepPhases(s, jitter, 10.0f, -15.0f);
    float x = s->amplitudes[0] * SinDegrees(s->phases[0]) + s->offsets[0];
    float z = s->amplitudes[1] * SinDegrees(s->phases[1]) + s->offsets[1];
    const int32_t rotation[3] = { NodeAngle(node->rotation.x), NodeAngle(node->rotation.y), NodeAngle(node->rotation.z) };
    s->matrix = Mul(Mul(Mul(Mul(Mul(current, RotXYZ(rotation)), RotZ(DegreesAngle(z))), RotX(DegreesAngle(x))),
        RotY(DegreesAngle(s->turn))), MatrixScale(1.0f, s->scale, 1.0f));
    s->moved = 1;
}

// The gusts of the wind (task 0x0C137104, once per frame): calm at 0.5 for 1 to 5 seconds, then a gust of 0.5 to 5.5
// for 0.5 to 1.5 seconds. Returns the magnitude of the wind (0x0C1371A6)
static float StepWind(ClothSim* sim) {
    float* wind = STATE(sim, float, sim->windAt);
    const float frame = 0.0333333f;
    if (wind[0] > 0.0f) {
        wind[0] -= frame;
        if (wind[0] < 0.0f) {
            wind[1] = 0.5f + 5.0f * Random(sim);
            wind[0] = Random(sim) - 1.5f;
        }
    }
    else {
        wind[0] += frame;
        if (wind[0] > 0.0f) {
            wind[1] = 0.5f;
            wind[0] = 1.0f + 4.0f * Random(sim);
        }
    }
    return wind[1];
}

// The sway of the nodes 0x79 shared by those of a character in a frame (0x0C21F550 to 0x0C21F55C, 0x0C21F354)
typedef struct {
    bool    set;
    float   amplitudes[2];
    float   steps[2];       // Of the phases (degrees per frame)
} HairShare;

// The amplitudes towards which the first node 0x79 of a frame goes, from its speed and the wind, and the steps of the
// phases, by body (0x0C134170 up to 0x0C134596)
static void HairTargets(const ClothSim* sim, float speed, float wind, float targets[2], float steps[2]) {
    float most = fmaxf(speed, wind);
    steps[0] = 20.0f;
    steps[1] = -30.0f;
    if (IsBody(sim, "TAT ")) {
        targets[0] = 0.0f;
        targets[1] = fmaxf(speed, wind * 0.33f);
    }
    else if (IsBody(sim, "ONO ")) {
        targets[0] = 0.0f;
        targets[1] = fminf(fmaxf(speed * 0.2f, wind * 0.1f), 0.1f);
        steps[0] = 10.0f;
        steps[1] = -15.0f;
    }
    else if (IsBody(sim, "YDA YYI MCZ JOJLJOJM"))
        targets[0] = targets[1] = fminf(most, 1.5f);
    else if (IsBody(sim, "HSA HSB SHD HPH HPI HPJ HHM HHN KIS HHT HHY SHY "))
        targets[0] = targets[1] = fminf(most * 0.25f, 0.5f);
    else if (IsBody(sim, "NAT ")) {
        targets[0] = targets[1] = fminf(most * 0.2f, 0.4f);
        steps[0] = 8.0f;
        steps[1] = -12.0f;
    }
    else if (IsBody(sim, "HGC KRN ")) {
        targets[0] = targets[1] = fminf(most, 1.0f);
        steps[0] = 16.0f;
        steps[1] = -24.0f;
    }
    else if (IsBody(sim, "HGN ")) {
        targets[0] = targets[1] = fminf(most, 0.5f);
        steps[0] = 16.0f;
        steps[1] = -24.0f;
    }
    else if (IsBody(sim, "RFD JMF NZM HGR MGR HGS SEU HGY KHY "))
        targets[0] = targets[1] = fminf(most, 1.2f);
    else if (IsBody(sim, "KOK "))
        targets[0] = targets[1] = 0.0f;
    else if (IsBody(sim, "YAA ")) {
        targets[1] = fmaxf(speed * 2.0f, wind);
        targets[0] = targets[1] * 2.0f;
    }
    else
        // X62 and the bodies not listed
        targets[0] = targets[1] = fmaxf(speed * 2.0f, wind);
}

// 0x79 (0x0C1340C8): the first one of a character in the frame takes its amplitudes towards the targets of its body and
// the others share them and the steps of the phases; each one swings with its own phases around X and Z on top of its
// pose (NZM and HGN: around Y instead of Z at the root of the chain)
static void SwayHair(ClothSim* sim, int32_t record, const int32_t rotation[3], Matrix current, const uint16_t* headings,
    const float jitter[2], float wind, HairShare* share) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    if (share->set)
        memcpy(s->amplitudes, share->amplitudes, sizeof(s->amplitudes));
    else {
        float targets[2];
        HairTargets(sim, Speed(s), wind, targets, share->steps);
        StepAmplitudes(s, 0.2f, 0.2f, targets[0], targets[1]);
        memcpy(share->amplitudes, s->amplitudes, sizeof(s->amplitudes));
        share->set = true;
    }
    // The amplitudes of the node only (0x0C1345BE)
    if (IsBody(sim, "X62 ") && r->depth == 0)
        s->amplitudes[0] = s->amplitudes[1] = 0.0f;
    if (IsBody(sim, "RFD ")) {
        if (r->depth == 0)
            s->amplitudes[0] = s->amplitudes[1] = 0.0f;
        else if (r->depth == 2) {
            s->amplitudes[0] *= 1.2f;
            s->amplitudes[1] *= 1.2f;
        }
    }
    StepPhases(s, jitter, share->steps[0], share->steps[1]);
    float x = s->amplitudes[0] * SinDegrees(s->phases[0]), z = s->amplitudes[1] * SinDegrees(s->phases[1]);
    // HGC: the nodes below the root take +0xAC and +0xB0 of their parent, which the nodes 0x79 never set (0)
    if (IsBody(sim, "HGC ") && r->depth > 0 && r->parent >= 0) {
        x = Osage(sim, r->parent)->offsets[0];
        z = Osage(sim, r->parent)->offsets[1];
    }
    memcpy(s->angles, rotation, sizeof(s->angles));
    s->angles[0] += DegreesAngle(x);
    if (IsBody(sim, "NZM HGN ") && r->depth == 0)
        s->angles[1] += DegreesAngle(-z);
    else
        s->angles[2] += DegreesAngle(z);
    // YAA: the root bends forward by half the turn of the pelvis from the head when it is positive (0x0C134814)
    if (IsBody(sim, "YAA ") && r->depth == 0) {
        int16_t turn = (int16_t)(uint16_t)(headings[2] - headings[0]);
        if (turn > 0)
            s->angles[0] -= turn >> 1;
    }
    s->matrix = Mul(current, RotXYZ(s->angles));
    s->moved = 1;
}

// The heading of a node of a chain at rest: entry of the part of the body and turn, by its ID (0x0C131F9C)
static uint16_t RestHeading(ClothSim* sim, int32_t record, const uint16_t* headings) {
    switch (sim->records[record].id) {
    case 0x78: return HeadingOf(sim, record, headings, 0, 0x8000);
    case 0x7A: return HeadingOf(sim, record, headings, 2, 0x8000);
    case 0x7B: case 0x7D: return HeadingOf(sim, record, headings, 1, 0x8000);
    case 0x79: case 0x7C: case 0x7E: return HeadingOf(sim, record, headings, 0, 0);
    default: return HeadingOf(sim, record, headings, 1, 0);
    }
}

// The angles X and Z of the last frames (+0xA4 of the chains 0x7A to 0x7C) move back by a frame (0x0C1348F8)
static void ShiftAngles(OsageState* s) {
    memmove(&s->work[2], &s->work[0], 16 * sizeof(float));
}

// The amplitudes go down to their targets by a step, or up to them at once (0x7A and 0x7B)
static void FollowAmplitudes(OsageState* s, float step, float targetA, float targetB) {
    const float targets[2] = { targetA, targetB };
    for (int i = 0; i < 2; i++)
        s->amplitudes[i] = s->amplitudes[i] > targets[i] ? fmaxf(s->amplitudes[i] - step, 0.0f) : targets[i];
}

// Capsules of the body (first sphere, number of spheres) that a swinging node can't enter
typedef struct {
    uint8_t     count;
    uint8_t     capsules[6][2];
} OsageCapsules;

// Whether the tip is in one of the capsules (pushed out of the first one it is in)
static bool InCapsules(const ClothSim* sim, const OsageCapsules* c, Vector3* tip, float radius) {
    for (uint32_t i = 0; i < c->count; i++) {
        uint32_t first = c->capsules[i][0];
        if (Capsule(&sim->sphereCenters[first], &sim->sphereRadii[first], c->capsules[i][1], tip, radius))
            return true;
    }
    return false;
}

static bool SwingHits(const ClothSim* sim, OsageState* s, float angle, Vector3 child, const OsageCapsules* c,
    float radius) {
    Vector3 tip = Swing(s, angle, child, 1.0f);
    return InCapsules(sim, c, &tip, radius);
}

// A swinging node in the capsules goes down by 10 degrees until it leaves them (down to -120), then up by 1 degree until
// it touches them (up to top), then down by 0.1 degree out of them (0x0C134C02, 0x0C135A4E)
static void LowerOutOf(const ClothSim* sim, OsageState* s, float angle, Vector3 child, const OsageCapsules* c,
    float radius, float top) {
    if (!SwingHits(sim, s, angle, child, c, radius))
        return;
    s->flags |= 1;
    while (SwingHits(sim, s, angle, child, c, radius)) {
        angle -= 10.0f;
        if (angle < -120.0f)
            break;
    }
    while (!SwingHits(sim, s, angle, child, c, radius)) {
        angle += 1.0f;
        if (angle > top)
            break;
    }
    while (SwingHits(sim, s, angle, child, c, radius)) {
        angle -= 0.1f;
        if (angle < -120.0f)
            break;
    }
}

// The same upwards (0x0C1350CE): up by 10 degrees until out (up to top), down by 1 degree until in, up by 0.1 out
static float RaiseOutOf(const ClothSim* sim, OsageState* s, float angle, Vector3 child, const OsageCapsules* c,
    float radius, float top) {
    if (!SwingHits(sim, s, angle, child, c, radius))
        return angle;
    s->flags |= 1;
    while (SwingHits(sim, s, angle, child, c, radius)) {
        angle += 10.0f;
        if (angle > top)
            break;
    }
    while (!SwingHits(sim, s, angle, child, c, radius)) {
        angle -= 1.0f;
        if (angle < -120.0f)
            break;
    }
    while (SwingHits(sim, s, angle, child, c, radius)) {
        angle += 0.1f;
        if (angle > top)
            break;
    }
    return angle;
}

// The position of the child of a node (the node itself if it has none), in its space
static Vector3 ChildPosition(const MT5Mesh* mesh, int32_t node) {
    int32_t child = FirstChild(mesh, node);
    return mesh->nodes[child >= 0 ? child : node].position;
}

// The root of a chain swings backwards by the speed of its anchor, X always forwards (negative): the angles go to +0xA4
static void SwingBack(OsageState* s, const float jitter[2], float targetA, float targetB, float step) {
    FollowAmplitudes(s, step, targetA, targetB);
    StepPhases(s, jitter, 15.0f, -20.0f);
    s->work[0] = -fabsf(s->amplitudes[0] * SinDegrees(s->phases[0]));
    s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
}

// The chains 0x7A (0x0C1348C4), at the waist of IWA, IWO, FUK, FUB, FUC, FUD, JKA, JKB and YKW: the root swings with the
// speed of its anchor, the other nodes take the angles of their parent some frames before; they swing from the anchor
// turned by the heading of the pelvis and go out of the capsules of the hips and the thighs
static void Hang(ClothSim* sim, int32_t record, const MT5Mesh* mesh, Matrix current, const uint16_t* headings,
    const float jitter[2]) {
    static const OsageCapsules hips = { 3, { { 20, 4 }, { 24, 2 }, { 26, 2 } } };
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    s->heading = HeadingOf(sim, record, headings, 2, 0x8000);
    s->anchor = Origin(current);
    ShiftAngles(s);
    if (r->depth == 0 || r->parent < 0) {
        float speed = Speed(s);
        if (IsBody(sim, "HGC "))
            SwingBack(s, jitter, fminf(speed * 12.0f, 30.0f), fminf(speed * 9.0f, 30.0f), 0.2f);
        else
            SwingBack(s, jitter, fminf(speed * 4.0f, 20.0f), fminf(speed * 3.0f, 20.0f), 0.3f);
    }
    else {
        // The frames before (0x0C134AC0)
        int a = 5, b = 5;
        if (IsBody(sim, "JKA IWA JKB FUB HGC FUC FUD FUK IWO "))
            a = 3, b = 2;
        else if (IsBody(sim, "TOG "))
            a = 2, b = 1;
        const OsageState* p = Osage(sim, r->parent);
        s->work[0] = p->work[a * 2];
        s->work[1] = p->work[b * 2 + 1];
    }
    s->angles[1] = s->heading;
    s->angles[2] = DegreesAngle(s->work[1]);
    LowerOutOf(sim, s, s->work[0], ChildPosition(mesh, r->node), &hips, 0.01f, 0.0f);
}

// The chains 0x7B (0x0C134DB8), of TOS and ZZE: as 0x7A, from the heading of the torso, which they follow slowly, and
// out of the capsules of the upper arms; the first two nodes of TOS also rise up to 90 degrees until they touch the body
// (torso, shoulders, hips and thighs) and stay out of it
static void Dreadlock(ClothSim* sim, int32_t record, const MT5Mesh* mesh, Matrix current, const uint16_t* headings,
    const float jitter[2]) {
    static const OsageCapsules arms = { 2, { { 16, 2 }, { 18, 2 } } };
    static const OsageCapsules body = { 6, { { 4, 4 }, { 8, 2 }, { 10, 2 }, { 20, 4 }, { 24, 2 }, { 26, 2 } } };
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    uint16_t old = s->heading;
    s->heading = HeadingOf(sim, record, headings, 1, 0x8000);
    s->anchor = Origin(current);
    ShiftAngles(s);
    if (r->depth == 0 || r->parent < 0) {
        float speed = Speed(s);
        SwingBack(s, jitter, fminf(speed * 4.0f, 20.0f), fminf(speed * 3.0f, 20.0f), 0.3f);
    }
    else {
        const OsageState* p = Osage(sim, r->parent);
        s->work[0] = p->work[10];
        s->work[1] = p->work[11];
    }
    float top = 0.0f;
    // ZZE: turned aside by 30 degrees (40 for the second node) when the thigh is raised (0x0C134F96)
    if (IsBody(sim, "ZZE ") && sim->sphereCenters[25].y > sim->sphereCenters[24].y) {
        int32_t turn = r->depth == 1 ? 0x1C71 : 0x1555;
        s->heading = (uint16_t)(s->heading + (r->side ? -turn : turn));
    }
    else if (IsBody(sim, "TOS ") && r->depth < 2)
        top = 90.0f;
    // The heading follows by a tenth of the difference, at most 18 when small (0x0C134FDE); the difference isn't wrapped
    int32_t delta = (int32_t)s->heading - (int32_t)old;
    if (delta > 0xB6 || delta < -0xB6)
        delta /= 10;
    else
        delta = delta > 18 ? 18 : delta < -18 ? -18 : delta;
    s->heading = (uint16_t)(old + delta);
    s->angles[1] = s->heading;
    s->angles[2] = DegreesAngle(s->work[1]);
    Vector3 child = ChildPosition(mesh, r->node);
    float angle = RaiseOutOf(sim, s, s->work[0], child, &arms, 0.015f, top);
    if (top > 0.0f) {
        // 0x0C135210: raised by 10 degrees above the top unless already in the body (the tip isn't moved meanwhile)
        Vector3 tip = Swing(s, angle, child, 1.0f);
        while (!InCapsules(sim, &body, &tip, 0.015f)) {
            angle += 10.0f;
            if (angle > top)
                break;
        }
        LowerOutOf(sim, s, angle, child, &body, 0.015f, top);
    }
}

// The pose of the node turned by the angles X and Z (degrees)
static void SwayPose(OsageState* s, Matrix current, const int32_t rotation[3], float x, float z) {
    memcpy(s->angles, rotation, sizeof(s->angles));
    s->angles[0] += DegreesAngle(x);
    s->angles[2] += DegreesAngle(z);
    s->matrix = Mul(current, RotXYZ(s->angles));
    s->moved = 1;
}

// The chains 0x7C (0x0C13569C), of BWW, FLM and HSB: the root sways with the speed of its anchor and the wind, the other nodes
// take the angles of their parent 6 frames before; all keep the pose of their node turned by those angles
static void Ribbon(ClothSim* sim, int32_t record, Matrix current, const int32_t rotation[3], const uint16_t* headings,
    const float jitter[2], float wind) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    s->heading = HeadingOf(sim, record, headings, 0, 0);
    s->anchor = Origin(current);
    ShiftAngles(s);
    if (r->depth == 0 || r->parent < 0) {
        float speed = Speed(s);
        if (IsBody(sim, "REN ")) {
            float w = fminf(wind, 1.5f);
            StepAmplitudes(s, 0.2f, 0.2f, (speed + w) * 0.8f, (speed + w) * 1.2f);
        }
        else
            StepAmplitudes(s, 0.2f, 0.2f, speed + wind, speed + wind);
        StepPhases(s, jitter, 10.0f, -15.0f);
        s->work[0] = s->amplitudes[0] * SinDegrees(s->phases[0]);
        s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
    }
    else {
        const OsageState* p = Osage(sim, r->parent);
        float scale = IsBody(sim, "REN ") ? 1.2f : 1.0f;
        s->work[0] = p->work[12] * scale;
        s->work[1] = p->work[13] * scale;
    }
    SwayPose(s, current, rotation, s->work[0], s->work[1]);
}

// The chains 0x7D (0x0C135896), of ACS, KAZ and MCZ: the root (the node below for REN) swings backwards by the speed of its anchor from the
// heading of the torso, with the phases of the root for its child, out of the capsule of the torso; the other nodes keep
// their pose, but the last one, which sways with the speed of its anchor
static void Tail(ClothSim* sim, int32_t record, const MT5Mesh* mesh, Matrix current, const int32_t rotation[3],
    const uint16_t* headings, const float jitter[2]) {
    static const OsageCapsules torso = { 1, { { 4, 4 } } };
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    s->heading = HeadingOf(sim, record, headings, 1, 0x8000);
    s->anchor = Origin(current);
    float speed = Speed(s);
    int root = IsBody(sim, "REN ") ? 1 : 0;
    const OsageState* p = r->parent >= 0 ? Osage(sim, r->parent) : NULL;
    if (r->depth == root || r->depth == root + 1) {
        StepAmplitudes(s, 0.2f, 0.2f, speed * 6.0f, speed * 4.0f);
        if (r->depth == root || p == NULL)
            StepPhases(s, jitter, 20.0f, -30.0f);
        else
            memcpy(s->phases, p->phases, sizeof(s->phases));
        float x = -fabsf(s->amplitudes[0] * SinDegrees(s->phases[0]));
        s->work[0] = x;
        s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
        s->angles[1] = s->heading;
        s->angles[2] = DegreesAngle(s->work[1]);
        LowerOutOf(sim, s, x, ChildPosition(mesh, r->node), &torso, 0.01f, 0.0f);
        return;
    }
    if (FirstChild(mesh, r->node) >= 0) {
        // 0x0C135B54
        if (r->depth != 0 && p != NULL)
            memcpy(s->phases, p->phases, sizeof(s->phases));
        SwayPose(s, current, rotation, 0.0f, 0.0f);
        return;
    }
    StepAmplitudes(s, 0.2f, 0.2f, speed * 8.0f, speed * 8.0f);
    if (p != NULL)
        memcpy(s->phases, p->phases, sizeof(s->phases));
    s->work[0] = s->amplitudes[0] * SinDegrees(s->phases[0]);
    s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
    SwayPose(s, current, rotation, s->work[0], s->work[1]);
}

// The chains 0x7E (0x0C135C58), of TAT: they sway with the speed of their anchor and the wind, the root from its anchor turned
// by the heading of the head, the other nodes with the phases of their parent from the pose of their node
static void Flap(ClothSim* sim, int32_t record, Matrix current, const int32_t rotation[3], const uint16_t* headings,
    const float jitter[2], float wind) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    s->heading = HeadingOf(sim, record, headings, 0, 0);
    s->anchor = Origin(current);
    float speed = Speed(s);
    if (r->depth == 0 || r->parent < 0) {
        float target = 2.0f * wind + 5.0f * speed;
        StepAmplitudes(s, 0.2f, 0.2f, target, target);
        StepPhases(s, jitter, 20.0f, -30.0f);
        s->work[0] = s->amplitudes[0] * SinDegrees(s->phases[0]);
        s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
        s->angles[0] = DegreesAngle(s->work[0]);
        s->angles[1] = s->heading;
        s->angles[2] = DegreesAngle(s->work[1]);
        s->matrix = Mul(Mul(Mul(Translate(s->anchor), RotY(s->angles[1])), RotX(s->angles[0])), RotZ(s->angles[2]));
        s->moved = 1;
        return;
    }
    float target = 2.0f * wind + 12.0f * speed;
    StepAmplitudes(s, 0.2f, 0.2f, target, target);
    memcpy(s->phases, Osage(sim, r->parent)->phases, sizeof(s->phases));
    s->work[0] = s->amplitudes[0] * SinDegrees(s->phases[0]);
    s->work[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
    SwayPose(s, current, rotation, s->work[0], s->work[1]);
}

// The nodes 0x83 (0x0C136C70), at the back of the neck of SYU and YAB: they keep their pose, and the vertices of their
// mesh are pushed out of the first sphere of the head
static void Hood(ClothSim* sim, int32_t record, Matrix current, const int32_t rotation[3], const uint16_t* headings) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    s->heading = HeadingOf(sim, record, headings, 1, 0);
    s->anchor = Origin(current);
    SwayPose(s, current, rotation, 0.0f, 0.0f);
    if (r->original == NULL)
        return;
    Vector3 center = Point(MatrixInvert(s->matrix), sim->sphereCenters[0]);
    float radius = sim->sphereRadii[0];
    float* out = STATE(sim, float, r->outAt);
    for (uint32_t v = 0; v < r->vertexCount; v++) {
        Vector3 d = Vector3Subtract((Vector3) { r->original[v * 6], r->original[v * 6 + 1], r->original[v * 6 + 2] },
            center);
        float l = fmaxf(Length(d), 0.0001f);
        if (radius > l)
            d = Vector3Scale(d, radius / l);
        out[v * 3] = center.x + d.x;
        out[v * 3 + 1] = center.y + d.y;
        out[v * 3 + 2] = center.z + d.z;
    }
}

// The nodes 0x8D (0x0C1367E4), of the bodies SYE, SYJ, SYP and CHJ: they keep their pose, the root moved aside by up to
// 5 mm at the rhythm of the bounce of its anchor (the time between its lowest and its highest heights), across by its
// height and forwards by its speed
static void Bounce(ClothSim* sim, int32_t record, Matrix current, const int32_t rotation[3], const uint16_t* headings) {
    const OsageRecord* r = &sim->records[record];
    OsageState* s = Osage(sim, record);
    float* w = s->work;
    s->heading = HeadingOf(sim, record, headings, 1, 0);
    s->anchor = Origin(current);
    // The speed forwards, measured every 6 frames, with its sign
    if (s->flags & 0xF0) {
        s->count = 6;
        s->sum.x = 0.0f;
        s->speed = 0.0f;
    }
    else {
        float a = Radians(s->heading);
        s->sum.x += (s->anchor.x - s->previous.x) * cosf(a) - (s->anchor.z - s->previous.z) * sinf(a);
        if (--s->count <= 0) {
            s->count = 6;
            s->speed = 5.0f * s->sum.x;
            s->sum.x = 0.0f;
        }
    }
    float speed = s->speed;
    s->previous = s->anchor;
    // The lowest (+0xAC) and highest (+0xBC) heights, the frames since them (+0xB4, +0xC4) and whether they are new
    if (w[2] > s->anchor.y) {
        w[2] = s->anchor.y;
        w[4] = 0.0f;
        w[5] = 1.0f;
    }
    if (s->anchor.y > w[6]) {
        w[6] = s->anchor.y;
        w[8] = 0.0f;
        w[9] = 1.0f;
    }
    w[4] += 1.0f;
    w[8] += 1.0f;
    bool turned = false;
    if (w[4] >= 4.0f && w[5] > 0.0f) {
        w[10] = w[6] - w[2];
        w[6] = -10000.0f;
        s->phases[0] = 180.0f;
        w[5] = -1.0f;
        turned = true;
    }
    if (w[8] >= 4.0f && w[9] > 0.0f) {
        w[10] = w[6] - w[2];
        w[2] = 10000.0f;
        s->phases[0] = 0.0f;
        w[9] = -1.0f;
        turned = true;
    }
    if (turned) {
        // The height (+0xDC) and the half period (+0xE4) of a bounce of less than 30 cm in 3 to 20 frames
        w[12] = fabsf(w[8] - w[4]);
        if (w[10] >= 0.0f && w[10] < 0.3f && w[12] >= 3.0f && w[12] < 20.0f) {
            w[14] = w[10];
            w[16] = w[12];
        }
        else
            w[14] = 0.0f;
    }
    float scale = 0.0f, top = 0.0f;
    if (IsBody(sim, "SYE SYJ SYP "))
        scale = 0.05f, top = 0.005f;
    else if (IsBody(sim, "CHJ "))
        scale = 0.13f, top = 0.005f;
    float t = 0.0f;
    for (int i = 0; i < 2; i++) {
        t = (i == 0 ? w[14] : t > 0.0f ? fabsf(speed) : 0.0f) * scale;
        t = t < 0.0005f ? 0.0f : fminf(t, top);
        if (t > s->amplitudes[i])
            s->amplitudes[i] = fminf(s->amplitudes[i] + 0.001f, t);
        else if (s->amplitudes[i] > t)
            s->amplitudes[i] = fmaxf(s->amplitudes[i] - 0.0005f, t);
    }
    float period = w[16] * 2.0f;
    if (period < 6.0f)
        period = 12.0f;
    if (period > 40.0f)
        period = 40.0f;
    for (int i = 0; i < 2; i++) {
        s->phases[i] += 360.0f / period;
        if (s->phases[i] >= 360.0f)
            s->phases[i] -= 360.0f;
    }
    w[0] = s->amplitudes[0] * SinDegrees(s->phases[0]);
    w[1] = s->amplitudes[1] * SinDegrees(s->phases[1]);
    if (r->depth == 0)
        current = Mul(current, Translate((Vector3) { w[0], 0.0f, w[1] }));
    SwayPose(s, current, rotation, 0.0f, 0.0f);
}

// The matrix of each node in the map, with those moved by the chains and their children: work, moved (per node)
static void StepOsage(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground,
    Matrix* work, bool* moved) {
    // The headings of the parts of the body
    uint16_t headings[CLOTHSIM_HEADINGS] = { 0 };
    for (int e = 0; e < CLOTHSIM_HEADINGS; e++) {
        if (sim->headingNodes[e] < 0)
            continue;
        Matrix m = Mul(placement, world[sim->headingNodes[e]]);
        Vector3 p0 = Origin(m), p1 = Point(m, g_headings[e].directions[0]);
        if (p1.y - p0.y > 0.5f)
            p1 = Point(m, g_headings[e].directions[1]);
        else if (p1.y - p0.y < -0.5f)
            p1 = Point(m, g_headings[e].directions[2]);
        float angle = atan2f(-(p1.x - p0.x), -(p1.z - p0.z));
        headings[e] = (uint16_t)(int32_t)lroundf(angle * CLOTHSIM_TURN / (2.0f * PI));
    }
    // The spheres of the body
    for (int i = 0; i < CLOTHSIM_SPHERES; i++) {
        int32_t node = sim->sphereNodes[i];
        const int8_t* sphere = sim->osageSpheres[i];
        Vector3 local = { sphere[0] * 0.01f, sphere[1] * 0.01f, sphere[2] * 0.01f };
        sim->sphereCenters[i] = node >= 0 ? Point(Mul(placement, world[node]), local) : (Vector3) { 0.0f, -100000.0f, 0.0f };
        sim->sphereRadii[i] = sphere[3] * 0.01f;
    }
    float floor = -100000.0f;
    // The wind moves the nodes 0x79; those of KOK don't sway and his sleeves take at most 0.1 of it (it is at least 0.5),
    // so his gusts aren't stepped
    float wind = sim->windy && !IsBody(sim, "KOK ") ? StepWind(sim) : 0.5f;
    HairShare share = { 0 };

    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        int32_t parent = mesh->nodes[i].parent;
        Matrix base = parent >= 0 ? work[parent] : placement;
        bool parentMoved = parent >= 0 && moved[parent];
        // The node as posed, below its parent as moved
        work[i] = parentMoved ? Mul(base, Mul(MatrixInvert(world[parent]), world[i])) : Mul(placement, world[i]);
        moved[i] = parentMoved;
        int32_t record = sim->recordOf[i];
        if (record < 0)
            continue;
        const OsageRecord* r = &sim->records[record];
        OsageState* s = Osage(sim, record);
        const MT5Mesh_Node* node = &mesh->nodes[i];
        const int32_t rotation[3] = { NodeAngle(node->rotation.x), NodeAngle(node->rotation.y), NodeAngle(node->rotation.z) };
        Matrix current = Mul(base, Translate(node->position));
        if (!s->started) {
            // First frame: the node at rest
            s->started = 1;
            s->heading = RestHeading(sim, record, headings);
            s->anchor = Origin(current);
            s->previous = s->anchor;
            memcpy(s->angles, rotation, sizeof(rotation));
            s->matrix = Mul(current, RotXYZ(rotation));
            int32_t child = FirstChild(mesh, (int32_t)i);
            s->tip = child >= 0 ? Point(s->matrix, mesh->nodes[child].position) : Origin(s->matrix);
            s->moved = 1;
        }
        else {
            const float jitter[2] = { Random(sim) * 5.0f - 2.5f, Random(sim) * 5.0f - 2.5f };
            s->moved = 0;
            switch (r->id) {
            case 0x78: Braid(sim, record, mesh, base, headings, jitter, ground, &floor); break;
            case 0x79:
                s->heading = HeadingOf(sim, record, headings, 0, 0);
                s->anchor = Origin(current);
                SwayHair(sim, record, rotation, current, headings, jitter, wind, &share);
                break;
            case 0x7A: Hang(sim, record, mesh, current, headings, jitter); break;
            case 0x7B: Dreadlock(sim, record, mesh, current, headings, jitter); break;
            case 0x7C: Ribbon(sim, record, current, rotation, headings, jitter, wind); break;
            case 0x7D: Tail(sim, record, mesh, current, rotation, headings, jitter); break;
            case 0x7E: Flap(sim, record, current, rotation, headings, jitter, wind); break;
            case 0x81: Sleeve(sim, record, mesh, world, base, headings, jitter, wind); break;
            case 0x83: Hood(sim, record, current, rotation, headings); break;
            case 0x8D: Bounce(sim, record, current, rotation, headings); break;
            }
            if (s->moved) {
                if (s->flags & 0xF0)
                    s->flags = (uint8_t)(s->flags + 0x10);
            }
            else {
                // 0x0C136D6E: at rest, following the body
                s->flags |= 0x80;
                s->heading = RestHeading(sim, record, headings);
                s->anchor = Origin(current);
                memcpy(s->angles, rotation, sizeof(rotation));
                s->matrix = Mul(current, RotXYZ(rotation));
            }
        }
        if (s->moved) {
            work[i] = s->matrix;
            moved[i] = true;
            s->model = Mul(MatrixInvert(placement), s->matrix);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The step of the panels (0x0C0AE936, 0x0C0AEA0C, 0x0C0AF44C)

#define CLOTH_STEP 0.0544444f

static Vector3 FixLengthTo(Vector3 a, Vector3 x, float length) {
    Vector3 d = Vector3Subtract(x, a);
    float l = Length(d);
    if (l < 1e-7f)
        return a;
    return Vector3Add(a, Vector3Scale(d, length / l));
}

// The point between two bones of a rule of the step (1: feet, 2: thighs, 3: shins, 4: the hips, 2 lower)
static void StepBones(const MT5Mesh* mesh, uint8_t rule, int32_t nodes[2], bool* lowered) {
    uint8_t bones[2] = { 0x22, 0x1B };
    *lowered = false;
    if (rule == 2) {
        bones[0] = 0x1F;
        bones[1] = 0x18;
    }
    else if (rule == 3) {
        bones[0] = 0x20;
        bones[1] = 0x19;
    }
    else if (rule == 4) {
        bones[0] = bones[1] = 0x00;
        *lowered = true;
    }
    nodes[0] = BoneNodeIndex(mesh, bones[0]);
    nodes[1] = BoneNodeIndex(mesh, bones[1]);
}

static Vector3 StepDirection(const ClothSim* sim, const Matrix* world, Matrix placement, int step, Vector3 hips) {
    const int32_t* nodes = sim->steps[step];
    if (nodes[0] < 0 || nodes[1] < 0 || sim->type == 1 || sim->type == 2 || sim->type == 5)
        return (Vector3) { 0.0f, -CLOTH_STEP, 0.0f };
    Vector3 p = Vector3Scale(Vector3Add(Origin(Mul(placement, world[nodes[0]])), Origin(Mul(placement, world[nodes[1]]))), 0.5f);
    if (sim->lowered[step])
        p.y -= 2.0f;
    Vector3 d = Vector3Subtract(p, hips);
    float l = Length(d);
    return l < 1.19e-7f ? Vector3Zero() : Vector3Scale(d, CLOTH_STEP / l);
}

// The twin: the same positions, the normals turned
static void CopyToTwin(ClothSim* sim, const ClothPanel* panel) {
    if (panel->twin < 0)
        return;
    const float* out = STATE(sim, float, panel->outAt);
    float* twin = STATE(sim, float, panel->twinOutAt);
    uint32_t n = panel->vertexCount;
    for (uint32_t v = 0; v < n; v++) {
        uint32_t t = panel->twinOf[v];
        memcpy(&twin[t * 3], &out[v * 3], 3 * sizeof(float));
        for (int j = 0; j < 3; j++)
            twin[(panel->twinCount + t) * 3 + j] = -out[(n + v) * 3 + j];
    }
}

// Moves with the wind (types 4, 7 and 9)
static bool IsWindy(int32_t type) {
    return type == 4 || type == 7 || type == 9;
}

// Takes all the speed of the row above
static bool IsCarried(int32_t type) {
    return type == 7 || type == 8 || type == 9;
}

// The wind of the panels of a frame (0x0C0AE63C): towards the front of the character, of 4 cm per frame and a change made
// of four sines (0x0C0B178E), and the angle of the wave
static void StepClothWind(ClothSim* sim, Matrix placement) {
    if (!IsWindy(sim->type))
        return;
    uint32_t* wave = STATE(sim, uint32_t, sim->waveAt);
    wave[0] += 0x17;
    wave[1] += sim->type == 9 ? 0x146A : 0x0C0A;
    int32_t a = (int32_t)(wave[0] & 0xFFFF);
    float change = 0.3f * sinf(Radians(a * 22)) + 0.37f * sinf(Radians(a * 31)) + 0.15f * sinf(Radians(a * 103)) +
        0.18f * sinf(Radians(a * 147));
    Vector3 front = { placement.m8, 0.0f, placement.m10 };
    sim->wind = Vector3Scale(Vector3Normalize(front), 0.04f + 0.053f * change);
}

// What the wind adds to the speed of a vertex
static Vector3 PanelWind(const ClothSim* sim, const ClothPanel* panel, uint32_t l, uint32_t k) {
    float part = 0.0f;
    if (l < 8 && sim->type == 4 && k < 20)
        part = g_clothWind4[l][k];
    else if (l < 8 && sim->type == 9 && panel->id == 0xFFB9)
        part = g_clothWind9[l] * 0.2f;
    else if (l < 8 && sim->type == 9 && panel->id == 0xFFB8)
        part = g_clothWind9[l];
    return Vector3Scale(sim->wind, part);
}

// Moves a vertex by the wave, the order-th of its row: along the horizontal line to its normal field
static void WaveVertex(const ClothSim* sim, Vector3* a, const ClothCell* c, uint32_t order, float part) {
    uint32_t angle = *STATE(sim, uint32_t, sim->waveAt + sizeof(uint32_t)) - order * 0x40A0;
    float size = (sim->type == 9 ? 0.044f : 0.064f) * sinf(Radians((int32_t)angle)) * part;
    Vector3* x = &a[2 * c->vertex];
    Vector3 d = Vector3Scale(Vector3Subtract(a[2 * c->vertex + 1], *x), size);
    if (sim->type == 4)
        d.y *= 0.5f;
    else
        d.y = 0.0f;
    *x = Vector3Add(*x, d);
}

// The waves of the types 4 (0x0C0B019C), 7 (0x0C0B03BE) and 9 (0x0C0B04A4), after the rows have fallen
static void WavePanel(const ClothSim* sim, const ClothPanel* panel, Vector3* a) {
    uint32_t elems = panel->elems, cells = panel->levels * elems;
    for (uint32_t l = 1; l < panel->levels && l < 8; l++) {
        const ClothCell* row = &panel->cells[l * elems];
        if (sim->type == 4) {
            // Half of the row from the column 15 on, and the other half from the column 13 back (rows of 20)
            uint32_t k = 15;
            for (uint32_t i = 0; i < elems / 2; i++) {
                if (k < 20 && l * elems + k < cells)
                    WaveVertex(sim, a, &row[k], i, g_clothWave4Rows[l] * g_clothWave4Columns[k]);
                k = k + 1 >= elems ? 0 : k + 1;
            }
            k = 13;
            for (uint32_t i = 0; i < elems / 2; i++) {
                if (k < 20 && l * elems + k < cells)
                    WaveVertex(sim, a, &row[k], i, g_clothWave4Rows[l] * g_clothWave4Columns[k]);
                k = k == 0 ? elems - 1 : k - 1;
            }
        }
        else {
            for (uint32_t k = 0; k < elems; k++) {
                float part = sim->type == 9 ? g_clothWind9[l] * (panel->id == 0xFFB9 ? 0.3f : 1.0f) :
                    l < 4 && k < 10 ? g_clothWave7[l][k] : 0.0f;
                WaveVertex(sim, a, &row[k], k, part);
            }
        }
    }
}

// Returns false at the first frame, which draws the mesh at rest
static bool SimulatePanel(ClothSim* sim, ClothPanel* panel, Matrix m, const Vector3 steps[2], const Vector3* centers,
    float ground) {
    uint8_t* flags = STATE(sim, uint8_t, panel->flagsAt);
    Vector3* last = STATE(sim, Vector3, panel->lastAt);
    int8_t* hits = STATE(sim, int8_t, panel->hitAt);
    uint8_t* grounded = STATE(sim, uint8_t, panel->groundedAt);
    float* out = STATE(sim, float, panel->outAt);
    uint32_t n = panel->vertexCount;
    if (*flags & PANEL_FIRST) {
        // The first frame draws the mesh at rest, and keeps it in the space of the setup as the last frame
        *flags &= (uint8_t)~PANEL_FIRST;
        memcpy(last, panel->rest, 2 * n * sizeof(Vector3));
        return false;
    }
    // The vertices in the map, both fields as points (the normal too)
    Vector3* a = malloc(2 * n * sizeof(Vector3));
    if (a == NULL)
        return false;
    for (uint32_t v = 0; v < n; v++) {
        const float* o = &panel->original[v * 6];
        a[2 * v] = Point(m, (Vector3) { o[0], o[1], o[2] });
        a[2 * v + 1] = Point(m, (Vector3) { o[3], o[4], o[5] });
    }
    if (n > 0 && Length(Vector3Subtract(a[0], last[0])) > 1.8f)
        *flags |= PANEL_HANG;
    const uint8_t* rules = sim->body->rules;
    uint32_t elems = panel->elems;
    for (uint32_t l = 1; l < panel->levels; l++) {
        for (uint32_t k = 0; k < elems; k++) {
            uint32_t index = l * elems + k;
            const ClothCell* c = &panel->cells[index];
            if (c->pinned)
                continue;
            int32_t up = c->links[LINK_UP];
            uint32_t uv = (uint32_t)panel->cells[up].vertex, vv = (uint32_t)c->vertex;
            Vector3 velocity = Vector3Subtract(a[2 * uv], last[2 * uv]);
            if (strncmp(sim->body->name, "SIN", 3) == 0)
                velocity = Vector3Scale(velocity, 1.15f);
            if (IsWindy(sim->type))
                velocity = Vector3Add(velocity, PanelWind(sim, panel, l, k));
            if (hits[index] == -1 && !grounded[index] && !IsCarried(sim->type)) {
                if (panel->id == 0xFFBA)
                    velocity.y *= 0.5f;
                else if (rules[5] == 1)
                    velocity = Vector3Multiply(velocity, (Vector3) { 0.8f, 0.65f, 0.8f });
                else if (rules[5] == 2)
                    velocity = Vector3Multiply(velocity, (Vector3) { 0.2f, 0.1f, 0.2f });
                else if (rules[5] != 3)
                    velocity = Vector3Scale(velocity, 0.5f);
            }
            Vector3 base = last[2 * vv];
            if (*flags & PANEL_HANG) {
                velocity = Vector3Zero();
                base = a[2 * uv];
            }
            Vector3 step = rules[3] != 0 && l >= rules[4] ? steps[1] : steps[0];
            Vector3 x = Vector3Add(Vector3Add(base, velocity), step);
            x = FixLengthTo(a[2 * uv], x, c->rests[LINK_UP]);
            hits[index] = -1;
            // Out of the spheres, along the line to the normal field of the vertex
            for (uint32_t i = 0; i < sim->clothSphereCount; i++) {
                const ClothSphere* sphere = &sim->clothSpheres[i];
                if (!(panel->mask & sphere->mask))
                    continue;
                Vector3 center = centers[i];
                float r = sphere->radius;
                Vector3 fromCenter = Vector3Subtract(x, center);
                float cc = Vector3DotProduct(fromCenter, fromCenter) - r * r;
                if (cc > 0.0f)
                    continue;
                hits[index] = (int8_t)i;
                Vector3 dir = Vector3Subtract(a[2 * vv + 1], x);
                float qa = Vector3DotProduct(dir, dir), qb = 2.0f * Vector3DotProduct(dir, fromCenter);
                float disc = qb * qb - 4.0f * qa * cc;
                if (disc >= 0.0f && qa > 0.0f) {
                    float t = (sqrtf(disc) - qb) / (2.0f * qa);
                    if (t < 0.0f)
                        t = (-qb - sqrtf(disc)) / (2.0f * qa);
                    x = Vector3Add(x, Vector3Scale(dir, t));
                }
                x = FixLengthTo(a[2 * uv], x, c->rests[LINK_UP]);
            }
            a[2 * vv] = x;
            if (l >= 2 && !grounded[index]) {
                Vector3 w = a[2 * panel->cells[panel->cells[up].links[LINK_UP]].vertex];
                Vector3 middle = Vector3Add(w, Vector3Scale(Vector3Subtract(x, w), 0.5f));
                a[2 * uv] = Vector3Add(a[2 * uv], Vector3Scale(Vector3Subtract(middle, a[2 * uv]), 0.5f));
            }
        }
        if (panel->loop) {
            // A closed row (0x0C0AFEFA): its mean width, at most twice the smallest sphere, then each vertex not on the
            // ground in turn at the middle of the points at that distance from its left and right neighbours
            float mean = 0.0f;
            for (uint32_t k = 0; k < elems; k++) {
                const ClothCell* c = &panel->cells[l * elems + k];
                mean += Vector3Distance(a[2 * c->vertex], a[2 * panel->cells[c->links[LINK_RIGHT]].vertex]);
            }
            mean /= (float)elems;
            if (mean > sim->minRadius * 2.0f)
                mean = sim->minRadius * 2.0f;
            for (uint32_t k = 0; k < elems; k++) {
                uint32_t index = l * elems + k;
                if (grounded[index])
                    continue;
                const ClothCell* c = &panel->cells[index];
                float lengths[2] = { mean, mean };
                if (sim->type != 0) {
                    lengths[0] = c->rests[LINK_LEFT];
                    lengths[1] = c->rests[LINK_RIGHT];
                }
                else if (rules[5] == 3) {
                    lengths[0] = c->rests[LINK_LEFT] * 0.3f;
                    lengths[1] = lengths[0];
                }
                Vector3 x = a[2 * c->vertex];
                Vector3 left = FixLengthTo(a[2 * panel->cells[c->links[LINK_LEFT]].vertex], x, lengths[0]);
                Vector3 right = FixLengthTo(a[2 * panel->cells[c->links[LINK_RIGHT]].vertex], x, lengths[1]);
                a[2 * c->vertex] = Vector3Scale(Vector3Add(left, right), 0.5f);
            }
            continue;
        }
        // The distances along the row, from the pivot column to both ends
        int32_t p = panel->pivot;
        if (p != 0) {
            for (int32_t j = p; j >= 0; j--) {
                const ClothCell* c = &panel->cells[l * elems + (uint32_t)j];
                if (c->links[LINK_RIGHT] < 0 || c->pinned)
                    continue;
                const ClothCell* right = &panel->cells[c->links[LINK_RIGHT]];
                a[2 * c->vertex] = FixLengthTo(a[2 * right->vertex], a[2 * c->vertex], c->rests[LINK_RIGHT]);
            }
        }
        if (p != (int32_t)elems) {
            for (int32_t j = p; j < (int32_t)elems; j++) {
                const ClothCell* c = &panel->cells[l * elems + (uint32_t)j];
                if (c->links[LINK_LEFT] < 0 || c->pinned)
                    continue;
                const ClothCell* left = &panel->cells[c->links[LINK_LEFT]];
                a[2 * c->vertex] = FixLengthTo(a[2 * left->vertex], a[2 * c->vertex], c->rests[LINK_LEFT]);
            }
        }
    }
    if (IsWindy(sim->type))
        WavePanel(sim, panel, a);
    *flags &= (uint8_t)~PANEL_HANG;
    // Above the ground
    if (!(sim->flags & CLOTHSIM_NO_GROUND)) {
        float above = ground + (panel->id == 0xFFBA ? -0.02f : 0.02f);
        for (uint32_t index = elems; index < panel->levels * elems; index++) {
            Vector3* x = &a[2 * panel->cells[index].vertex];
            if (x->y < above) {
                x->y = above;
                grounded[index] = 1;
            }
        }
    }
    // The normals of the rows below the first one (0x0C0B063A)
    for (uint32_t index = elems; index < panel->levels * elems; index++) {
        const ClothCell* c = &panel->cells[index];
        Vector3 s = a[2 * c->vertex];
        int32_t side = c->links[LINK_LEFT] >= 0 ? c->links[LINK_LEFT] : c->links[LINK_RIGHT];
        if (side < 0)
            continue;
        const ClothCell* u = &panel->cells[c->links[LINK_UP]];
        Vector3 nb = a[2 * panel->cells[side].vertex], upPos = a[2 * u->vertex], upField = a[2 * u->vertex + 1];
        Vector3 normal = Vector3CrossProduct(Vector3Subtract(s, nb), Vector3Subtract(upPos, s));
        if (c->links[LINK_LEFT] < 0)
            normal = Vector3Negate(normal);
        if (Vector3DotProduct(normal, Vector3Subtract(upField, upPos)) < 0.0f)
            normal = Vector3Negate(normal);
        float l = Length(normal);
        if (l > 0.0f)
            a[2 * c->vertex + 1] = Vector3Add(s, Vector3Scale(normal, 1.0f / l));
    }
    memcpy(last, a, 2 * n * sizeof(Vector3));
    // Back in the space of the node: the rows below the first one have their normal field at the position plus the
    // normal; the first row keeps the normal of its mesh
    Matrix inverse = MatrixInvert(m);
    bool* simulated = calloc(n, sizeof(bool));
    for (uint32_t index = elems; simulated != NULL && index < panel->levels * elems; index++)
        simulated[panel->cells[index].vertex] = true;
    for (uint32_t v = 0; v < n; v++) {
        Vector3 position = Point(inverse, a[2 * v]);
        Vector3 normal = { panel->original[v * 6 + 3], panel->original[v * 6 + 4], panel->original[v * 6 + 5] };
        if (simulated != NULL && simulated[v])
            normal = Vector3Normalize(Vector3Subtract(Point(inverse, a[2 * v + 1]), position));
        memcpy(&out[v * 3], &position, sizeof(Vector3));
        memcpy(&out[(n + v) * 3], &normal, sizeof(Vector3));
    }
    free(simulated);
    free(a);
    CopyToTwin(sim, panel);
    return true;
}

// Sews the marked edges of two panels (0x0C0B13B4), in the space of the node of the first one, where both were
// simulated: the vertices with the same mark go to their middle, with the mean of their normals. Only the partner keeps
// the sewn positions for the next frame
static void SewPanels(ClothSim* sim, ClothPanel* first, ClothPanel* partner, Matrix m) {
    float* outA = STATE(sim, float, first->outAt);
    float* outB = STATE(sim, float, partner->outAt);
    Vector3* lastB = STATE(sim, Vector3, partner->lastAt);
    uint32_t nA = first->vertexCount, nB = partner->vertexCount;
    for (uint32_t i = first->elems; i < first->levels * first->elems; i++) {
        uint8_t edge = first->cells[i].edge;
        if (edge == 0)
            continue;
        for (uint32_t j = partner->elems; j < partner->levels * partner->elems; j++) {
            if (partner->cells[j].edge != edge)
                continue;
            uint32_t va = (uint32_t)first->cells[i].vertex, vb = (uint32_t)partner->cells[j].vertex;
            Vector3 pa, pb, na, nb;
            memcpy(&pa, &outA[va * 3], sizeof(Vector3));
            memcpy(&pb, &outB[vb * 3], sizeof(Vector3));
            memcpy(&na, &outA[(nA + va) * 3], sizeof(Vector3));
            memcpy(&nb, &outB[(nB + vb) * 3], sizeof(Vector3));
            Vector3 p = Vector3Lerp(pa, pb, 0.5f);
            // The normal fields are points (position plus normal): their middle minus the sewn position, unit
            Vector3 n = Vector3Scale(Vector3Add(na, nb), 0.5f);
            float l = Length(n);
            n = l < 1.1920929e-7f ? Vector3Zero() : Vector3Scale(n, 1.0f / l);
            memcpy(&outA[va * 3], &p, sizeof(Vector3));
            memcpy(&outB[vb * 3], &p, sizeof(Vector3));
            memcpy(&outA[(nA + va) * 3], &n, sizeof(Vector3));
            memcpy(&outB[(nB + vb) * 3], &n, sizeof(Vector3));
            lastB[2 * vb] = Point(m, p);
        }
    }
    CopyToTwin(sim, first);
    CopyToTwin(sim, partner);
}

// The shape of the mesh, also in its twin
static void RestPanel(ClothSim* sim, const ClothPanel* panel) {
    float* out = STATE(sim, float, panel->outAt);
    for (uint32_t v = 0; v < panel->vertexCount; v++) {
        memcpy(&out[v * 3], &panel->original[v * 6], 3 * sizeof(float));
        memcpy(&out[(panel->vertexCount + v) * 3], &panel->original[v * 6 + 3], 3 * sizeof(float));
    }
    float* twin = STATE(sim, float, panel->twinOutAt);
    for (uint32_t v = 0; panel->twin >= 0 && v < panel->twinCount; v++) {
        memcpy(&twin[v * 3], &panel->twinOriginal[v * 6], 3 * sizeof(float));
        memcpy(&twin[(panel->twinCount + v) * 3], &panel->twinOriginal[v * 6 + 3], 3 * sizeof(float));
    }
}

static void StepCloth(ClothSim* sim, const Matrix* world, Matrix placement, float ground) {
    uint8_t* reset = STATE(sim, uint8_t, sim->resetAt);
    // Hang again when they were still (0x0C0AE85C)
    if ((reset[1] & CLOTHSIM_STILL) && !(sim->flags & CLOTHSIM_STILL))
        *reset = 1;
    reset[1] = sim->flags;
    if (*reset) {
        for (uint32_t p = 0; p < sim->panelCount; p++)
            *STATE(sim, uint8_t, sim->panels[p].flagsAt) |= PANEL_HANG;
        *reset = 0;
    }
    // Without simulation (0x0C0AEA38): the positions of the last frame simulated stay for the next one
    if (sim->flags & CLOTHSIM_STILL)
        return;
    if (sim->flags & CLOTHSIM_REST) {
        for (uint32_t p = 0; p < sim->panelCount; p++)
            RestPanel(sim, &sim->panels[p]);
        return;
    }
    StepClothWind(sim, placement);
    // The spheres in the map, from the bones of the frame (0x0C0AEC50)
    if (sim->clothCenters == NULL && (sim->clothCenters = malloc((sim->clothSphereCount + 1) * sizeof(Vector3))) == NULL)
        return;
    Vector3* centers = sim->clothCenters;
    for (uint32_t i = 0; i < sim->clothSphereCount; i++)
        centers[i] = Point(Mul(placement, world[sim->clothSpheres[i].node]), sim->clothSpheres[i].center);
    Vector3 hips = sim->hips >= 0 ? Origin(Mul(placement, world[sim->hips])) : Origin(placement);
    Vector3 steps[2] = { StepDirection(sim, world, placement, 0, hips), StepDirection(sim, world, placement, 1, hips) };
    bool* done = calloc(sim->panelCount + 1, sizeof(bool));
    for (uint32_t p = 0; done != NULL && p < sim->panelCount; p++) {
        if (done[p])
            continue;
        ClothPanel* panel = &sim->panels[p];
        // The partner is simulated with the matrix of the panel drawn first
        Matrix m = Mul(placement, world[panel->node]);
        SimulatePanel(sim, panel, m, steps, centers, ground);
        done[p] = true;
        if (panel->partner >= 0 && !done[panel->partner]) {
            if (SimulatePanel(sim, &sim->panels[panel->partner], m, steps, centers, ground))
                SewPanels(sim, panel, &sim->panels[panel->partner], m);
            done[panel->partner] = true;
        }
    }
    free(done);
}

// ---------------------------------------------------------------------------------------------------------------------
// The setup

// The nodes of the chains whose handlers are known: the braids 0x78, the nodes 0x79 and the sleeves 0x81
// The nodes of the chains that have a handler (0x0C2A6E38, without 0x41, which has none, and 0x7F, 0x80 and 0x82, which
// no model has)
static bool IsOsageID(uint32_t id) {
    return (id >= 0x78 && id <= 0x7E) || id == 0x81 || id == 0x83 || id == 0x8D;
}

// The name of the body of the chains (+0 of the component, 0x0C131968): the first three letters of the name of the model
// (on its root node, else the body given), but JOJL and JOJM keep their four; and the spheres of that body
static void SetupOsageBody(ClothSim* sim, const MT5_Model* model, const char* body) {
    char root[4] = { 0 };
    if (model->nodeCount > 0)
        memcpy(root, &model->nodes[0].name, sizeof(root));
    bool named = isalnum((unsigned char)root[0]) && isalnum((unsigned char)root[1]) && isalnum((unsigned char)root[2]);
    memcpy(sim->name, named ? root : body, 3);
    sim->name[3] = named && memcmp(root, "JOJ", 3) == 0 && (root[3] == 'L' || root[3] == 'M') ? root[3] : ' ';
    sim->name[4] = '\0';
    for (int i = 0; i < 3; i++)
        sim->name[i] = (char)toupper((unsigned char)sim->name[i]);
    sim->osageSpheres = g_osageDefaultSpheres.spheres;
    for (uint32_t i = 0; i < g_osageSphereCount; i++) {
        if (IsBody(sim, g_osageSpheres[i].names)) {
            sim->osageSpheres = g_osageSpheres[i].spheres;
            break;
        }
    }
}

static float* NodeVertices(const MT5_Node* node);

static void SetupOsage(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh) {
    sim->records = calloc(mesh->nodeCount + 1, sizeof(OsageRecord));
    sim->recordOf = malloc((mesh->nodeCount + 1) * sizeof(int32_t));
    if (sim->records == NULL || sim->recordOf == NULL)
        return;
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        sim->recordOf[i] = -1;
        uint32_t id = mesh->nodes[i].id & 0xFFFF;
        if (!IsOsageID(id))
            continue;
        OsageRecord* r = &sim->records[sim->recordCount];
        r->node = (int32_t)i;
        r->id = (uint16_t)id;
        int32_t parent = mesh->nodes[i].parent;
        r->parent = parent >= 0 ? sim->recordOf[parent] : -1;
        r->child = -1;
        // 0x0C131D0E: linked to the record of the parent node if it has the same ID
        if (r->parent >= 0 && sim->records[r->parent].id == r->id)
            sim->records[r->parent].child = (int32_t)sim->recordCount;
        r->depth = r->parent >= 0 ? (uint8_t)((sim->records[r->parent].depth + 1) & 0x1F) : 0;
        r->side = r->parent >= 0 ? sim->records[r->parent].side : (uint8_t)(mesh->pose[i].m12 > 0.0f);
        r->front = r->parent >= 0 ? sim->records[r->parent].front : (uint8_t)(mesh->pose[i].m14 > 0.0f);
        sim->windy = sim->windy || id == 0x79 || id == 0x7C || id == 0x7E || id == 0x81;
        if (id == 0x83 && i < model->nodeCount && model->nodes[i].vertexCount > 0) {
            r->original = NodeVertices(&model->nodes[i]);
            r->vertexCount = r->original != NULL ? model->nodes[i].vertexCount : 0;
        }
        sim->recordOf[i] = (int32_t)sim->recordCount++;
    }
    for (int i = 0; i < CLOTHSIM_SPHERES; i++)
        sim->sphereNodes[i] = BoneNodeIndex(mesh, g_osageBones[i]);
    for (int e = 0; e < CLOTHSIM_HEADINGS; e++)
        sim->headingNodes[e] = BoneNodeIndex(mesh, g_headings[e].bone);
    sim->hands[0] = FindNode(mesh, 0xFFBE);
    sim->hands[1] = FindNode(mesh, 0xFFBF);
}

// The twin of a panel: 0x56 to 0x59 for 0xFFB9 to 0xFFB6, 0x5A for 0xFFBA
static uint32_t TwinID(uint32_t id) {
    return id == 0xFFBA ? 0x5A : 0x56 + (0xFFB9 - id);
}

static Vector3 SetupSpace(Vector3 v) {
    // 0x0C28FC68
    return (Vector3) { -v.x + 6.8f, 0.999365f * v.y + 0.035634f * v.z + 1.1124f, 0.035634f * v.y - 0.999365f * v.z + 4.6f };
}

// The grid of a panel (0x0C0B0818): rows by height in the space of the setup, each one ordered from one end by the
// nearest vertex. Returns false if the mesh doesn't make a grid
static bool BuildGrid(ClothPanel* panel) {
    uint32_t n = panel->vertexCount;
    if (n < 2 || n > 255)
        return false;
    uint32_t order[255];
    for (uint32_t i = 0; i < n; i++)
        order[i] = i;
    // Bubble sort by height, the highest first
    for (uint32_t i = 0; i + 1 < n; i++) {
        for (uint32_t j = 0; j + 1 < n - i; j++) {
            if (panel->rest[2 * order[j]].y < panel->rest[2 * order[j + 1]].y) {
                uint32_t t = order[j];
                order[j] = order[j + 1];
                order[j + 1] = t;
            }
        }
    }
    uint32_t rowStart[256], levels = 0, elems = 0;
    bool ok = false;
    const float thresholds[2] = { 0.05f, 0.03f };
    for (int attempt = 0; attempt < 2 && !ok; attempt++) {
        levels = 0;
        rowStart[levels++] = 0;
        for (uint32_t i = 1; i < n; i++) {
            if (fabsf(panel->rest[2 * order[i]].y - panel->rest[2 * order[i - 1]].y) > thresholds[attempt])
                rowStart[levels++] = i;
        }
        rowStart[levels] = n;
        elems = rowStart[1] - rowStart[0];
        ok = elems <= CLOTHSIM_MAX_ELEMS;
        for (uint32_t l = 0; l < levels && ok; l++)
            ok = rowStart[l + 1] - rowStart[l] == elems;
    }
    if (!ok || levels < 2 || levels > CLOTHSIM_MAX_LEVELS || elems < 2)
        return false;
    panel->levels = levels;
    panel->elems = elems;
    panel->cells = calloc(levels * elems, sizeof(ClothCell));
    if (panel->cells == NULL)
        return false;
    // The axis of the first row: the one along which it spreads most
    float minX = INFINITY, maxX = -INFINITY, minZ = INFINITY, maxZ = -INFINITY;
    for (uint32_t i = 0; i < elems; i++) {
        Vector3 p = panel->rest[2 * order[i]];
        minX = fminf(minX, p.x); maxX = fmaxf(maxX, p.x);
        minZ = fminf(minZ, p.z); maxZ = fmaxf(maxZ, p.z);
    }
    bool alongX = maxX - minX > maxZ - minZ;
    for (uint32_t l = 0; l < levels; l++) {
        bool used[CLOTHSIM_MAX_ELEMS] = { false };
        const uint32_t* row = &order[rowStart[l]];
        uint32_t first = 0;
        for (uint32_t i = 1; i < elems; i++) {
            Vector3 p = panel->rest[2 * row[i]], f = panel->rest[2 * row[first]];
            if ((alongX ? p.x : p.z) < (alongX ? f.x : f.z))
                first = i;
        }
        used[first] = true;
        panel->cells[l * elems].vertex = (int16_t)row[first];
        for (uint32_t k = 1; k < elems; k++) {
            Vector3 previous = panel->rest[2 * panel->cells[l * elems + k - 1].vertex];
            Vector3 above = Vector3Zero();
            if (l > 0)
                above = Vector3Subtract(panel->rest[2 * panel->cells[(l - 1) * elems + k].vertex],
                    panel->rest[2 * panel->cells[(l - 1) * elems + k - 1].vertex]);
            int32_t best = -1;
            float bestDistance = 10.0f;
            for (uint32_t i = 0; i < elems; i++) {
                if (used[i])
                    continue;
                Vector3 d = Vector3Subtract(panel->rest[2 * row[i]], previous);
                if (l > 0 && Vector3DotProduct(d, above) < 0.0f)
                    continue;
                float distance = Vector3DotProduct(d, d);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = (int32_t)i;
                }
            }
            if (best < 0)
                return false;
            used[best] = true;
            panel->cells[l * elems + k].vertex = (int16_t)row[best];
        }
    }
    // The links and their distances
    for (uint32_t l = 0; l < levels; l++) {
        for (uint32_t k = 0; k < elems; k++) {
            ClothCell* c = &panel->cells[l * elems + k];
            c->pinned = l == 0;
            int32_t links[4] = { l > 0 ? (int32_t)((l - 1) * elems + k) : -1, l + 1 < levels ? (int32_t)((l + 1) * elems + k) : -1,
                k > 0 ? (int32_t)(l * elems + k - 1) : -1, k + 1 < elems ? (int32_t)(l * elems + k + 1) : -1 };
            for (int j = 0; j < 4; j++) {
                c->links[j] = (int16_t)links[j];
                c->rests[j] = links[j] >= 0 ? Vector3Distance(panel->rest[2 * c->vertex],
                    panel->rest[2 * panel->cells[links[j]].vertex]) : 0.0f;
            }
        }
        // The panels closed around the body link the ends of their rows (0x0C0B0DB0)
        if (panel->loop) {
            ClothCell* first = &panel->cells[l * elems], * last = &panel->cells[l * elems + elems - 1];
            float rest = Vector3Distance(panel->rest[2 * first->vertex], panel->rest[2 * last->vertex]);
            first->links[LINK_LEFT] = (int16_t)(l * elems + elems - 1);
            first->rests[LINK_LEFT] = rest;
            last->links[LINK_RIGHT] = (int16_t)(l * elems);
            last->rests[LINK_RIGHT] = rest;
        }
    }
    return true;
}

// The pivot column of the rows, by a rule of the body
static int32_t Pivot(uint8_t rule, uint32_t id, uint32_t elems) {
    switch (rule) {
    case 0xFE: return (int32_t)elems / 2;
    case 0xFF: return (int32_t)elems - 1;
    case 0xFD: return id == 0xFFB7 ? 0 : id == 0xFFB6 ? 3 : (int32_t)elems / 2;
    case 0xFC: return id == 0xFFBA ? 6 : (int32_t)elems / 2;
    case 0xFB: return id == 0xFFB7 ? 1 : id == 0xFFB6 ? (int32_t)elems - 1 : (int32_t)elems / 2;
    default: return rule;
    }
}

static float* NodeVertices(const MT5_Node* node) {
    float* vertices = malloc((node->vertexCount + 1) * 6 * sizeof(float));
    if (vertices == NULL)
        return NULL;
    for (uint32_t v = 0; v < node->vertexCount; v++) {
        memcpy(&vertices[v * 6], node->vertices[v].position, 3 * sizeof(float));
        memcpy(&vertices[v * 6 + 3], node->vertices[v].normal, 3 * sizeof(float));
    }
    return vertices;
}

// The spheres of a list, without the one that ends it (0x0C0AE182). Returns the smallest radius (0x0C0AED22)
static float SetClothSpheres(ClothSim* sim, const MT5Mesh* mesh, const ClothSim_Sphere* list) {
    uint32_t count = 0;
    while (list[count].group != 0xFF)
        count++;
    free(sim->clothCenters);
    free(sim->clothSpheres);
    sim->clothCenters = NULL;
    sim->clothSphereCount = 0;
    sim->clothSpheres = calloc(count + 1, sizeof(ClothSphere));
    float smallest = 10.0f;
    for (uint32_t i = 0; sim->clothSpheres != NULL && i < count; i++) {
        const ClothSim_Sphere* s = &list[i];
        smallest = fminf(smallest, s->radius * 0.001f);
        int32_t node = BoneNodeIndex(mesh, s->bone);
        if (node < 0)
            continue;
        sim->clothSpheres[sim->clothSphereCount++] = (ClothSphere) { node, { s->x * 0.001f, s->y * 0.001f, s->z * 0.001f },
            s->radius * 0.001f, (uint16_t)(s->group < 16 ? 1u << s->group : 0) };
    }
    return smallest;
}

void ClothSim_SetType(ClothSim* sim, const MT5Mesh* mesh, int32_t type) {
    if (type < 0 || type >= CLOTHSIM_TYPES)
        type = sim->firstType;
    if (type == sim->type || sim->panelCount == 0)
        return;
    // The game only changes the spheres: the width of the closed rows is still limited by those of the first type
    int32_t last = g_clothTypeFirstSphere[sim->type], first = g_clothTypeFirstSphere[type];
    if (first != last)
        SetClothSpheres(sim, mesh, first >= 0 ? &g_clothTypeSpheres[first] : &g_clothSpheres[sim->body->spheres]);
    sim->type = type;
}

void ClothSim_SetFlags(ClothSim* sim, uint8_t set, uint8_t cleared) {
    sim->flags = (uint8_t)((sim->firstFlags & ~cleared) | set);
}

static void SetupCloth(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant) {
    // Without panels if the Cloth command says so (-1). Only the edges of the types 0 to 2: the panels 0xFFB2 to 0xFFB5
    // and the other edges aren't known well enough
    if (variant < 0 || model->nodeCount != mesh->nodeCount)
        return;
    for (uint32_t i = 0; i < g_clothBodyCount && sim->body == NULL; i++) {
        if (strncmp(g_clothBodies[i].name, body, 3) == 0)
            sim->body = &g_clothBodies[i];
    }
    // The search of the game (0x0C0AE0DE) stops at the entry that ends the table, which has its spheres and rules
    if (sim->body == NULL)
        sim->body = &g_clothDefaultBody;
    if (sim->body->rules[0] > 2)
        return;
    sim->firstFlags = strncmp(body, "CHA", 3) == 0 || strncmp(body, "SYU", 3) == 0 || strncmp(body, "KOK", 3) == 0 ? 0 :
        CLOTHSIM_NO_GROUND;
    sim->flags = sim->firstFlags;
    sim->panels = calloc(5, sizeof(ClothPanel));
    if (sim->panels == NULL)
        return;
    for (uint32_t id = 0xFFBA; id >= 0xFFB6; id--) {
        int32_t node = FindNode(mesh, id);
        if (node < 0 || model->nodes[node].vertexCount == 0)
            continue;
        ClothPanel* panel = &sim->panels[sim->panelCount];
        memset(panel, 0, sizeof(*panel));
        panel->node = node;
        panel->id = (uint16_t)id;
        panel->partner = -1;
        panel->loop = id == 0xFFBA;
        panel->mask = 0xFFFF;
        panel->vertexCount = model->nodes[node].vertexCount;
        panel->original = NodeVertices(&model->nodes[node]);
        panel->rest = malloc((2 * panel->vertexCount + 1) * sizeof(Vector3));
        panel->twin = -1;
        bool ok = panel->original != NULL && panel->rest != NULL;
        for (uint32_t v = 0; ok && v < panel->vertexCount; v++) {
            const float* o = &panel->original[v * 6];
            panel->rest[2 * v] = SetupSpace((Vector3) { o[0], o[1], o[2] });
            panel->rest[2 * v + 1] = SetupSpace((Vector3) { o[3], o[4], o[5] });
        }
        if (!ok || !BuildGrid(panel)) {
            free(panel->original);
            free(panel->rest);
            free(panel->cells);
            continue;
        }
        // The edges sewn to the partner (0x0C0AEF5E), from the second row: the first column (type 1) or the last one
        // (type 2), marked 0x20 | row - 1
        for (uint32_t l = 1; sim->body->rules[0] != 0 && l < panel->levels; l++)
            panel->cells[l * panel->elems + (sim->body->rules[0] == 1 ? 0 : panel->elems - 1)].edge = (uint8_t)(0x20 | (l - 1));
        panel->pivot = Pivot(sim->body->rules[1], id, panel->elems);
        if (panel->pivot < 0 || panel->pivot > (int32_t)panel->elems)
            panel->pivot = (int32_t)panel->elems / 2;
        // The twin: the nearest vertex of its mesh to each vertex, in the space of the setup
        int32_t twin = FindNode(mesh, TwinID(id));
        if (twin >= 0 && model->nodes[twin].vertexCount > 0) {
            panel->twinCount = model->nodes[twin].vertexCount;
            panel->twinOriginal = NodeVertices(&model->nodes[twin]);
            panel->twinOf = malloc(panel->vertexCount + 1);
            if (panel->twinOriginal != NULL && panel->twinOf != NULL) {
                panel->twin = twin;
                uint32_t count = panel->twinCount < panel->vertexCount ? panel->twinCount : panel->vertexCount;
                for (uint32_t v = 0; v < panel->vertexCount; v++) {
                    float best = 1e4f;
                    panel->twinOf[v] = 0;
                    for (uint32_t t = 0; t < count; t++) {
                        const float* o = &panel->twinOriginal[t * 6];
                        float d = Vector3DistanceSqr(SetupSpace((Vector3) { o[0], o[1], o[2] }), panel->rest[2 * v]);
                        if (d < best) {
                            best = d;
                            panel->twinOf[v] = (uint8_t)t;
                        }
                    }
                }
            }
        }
        sim->panelCount++;
    }
    // Drawn in the order of the nodes
    for (uint32_t p = 1; p < sim->panelCount; p++) {
        for (uint32_t q = p; q > 0 && sim->panels[q].node < sim->panels[q - 1].node; q--) {
            ClothPanel t = sim->panels[q];
            sim->panels[q] = sim->panels[q - 1];
            sim->panels[q - 1] = t;
        }
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        sim->panels[p].partner = -1;
        uint32_t id = sim->panels[p].id, partner = id == 0xFFB6 ? 0xFFB7 : id == 0xFFB7 ? 0xFFB6 : id == 0xFFB8 ? 0xFFB9 :
            id == 0xFFB9 ? 0xFFB8 : 0;
        for (uint32_t q = 0; q < sim->panelCount; q++) {
            if (sim->panels[q].id == partner)
                sim->panels[p].partner = (int32_t)q;
        }
    }
    // The spheres of the body, or of the type
    sim->firstType = sim->type = variant < CLOTHSIM_TYPES ? variant : 0;
    int32_t first = g_clothTypeFirstSphere[sim->type];
    sim->minRadius = SetClothSpheres(sim, mesh, first >= 0 ? &g_clothTypeSpheres[first] : &g_clothSpheres[sim->body->spheres]);
    if (sim->clothSpheres == NULL)
        return;
    sim->hips = BoneNodeIndex(mesh, 0x00);
    StepBones(mesh, sim->body->rules[2], sim->steps[0], &sim->lowered[0]);
    StepBones(mesh, sim->body->rules[3], sim->steps[1], &sim->lowered[1]);
}

ClothSim* ClothSim_Create(const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant, uint32_t seed) {
    if (model == NULL || mesh == NULL || body == NULL || mesh->nodeCount == 0)
        return NULL;
    ClothSim* sim = calloc(1, sizeof(ClothSim));
    if (sim == NULL)
        return NULL;
    sim->nodeCount = mesh->nodeCount;
    sim->hips = -1;
    SetupOsageBody(sim, model, body);
    SetupOsage(sim, model, mesh);
    SetupCloth(sim, model, mesh, body, variant);
    if (sim->recordCount == 0 && sim->panelCount == 0) {
        ClothSim_Free(sim);
        return NULL;
    }
    // The state
    size_t size = 0;
    sim->osageAt = size;
    size += sim->recordCount * sizeof(OsageState);
    sim->rngAt = size;
    size += sizeof(uint32_t);
    sim->windAt = size;
    size += 2 * sizeof(float);
    sim->waveAt = size;
    size += 2 * sizeof(uint32_t);
    sim->resetAt = size;
    size += 4;
    uint32_t hoods = 0;
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        OsageRecord* record = &sim->records[r];
        if (record->original == NULL)
            continue;
        size = (size + 15) & ~(size_t)15;
        record->outAt = size;
        size += 6 * record->vertexCount * sizeof(float);
        hoods++;
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        ClothPanel* panel = &sim->panels[p];
        uint32_t cells = panel->levels * panel->elems;
        size = (size + 15) & ~(size_t)15;
        panel->lastAt = size;
        size += 2 * panel->vertexCount * sizeof(Vector3);
        panel->outAt = size;
        size += 6 * panel->vertexCount * sizeof(float);
        panel->twinOutAt = size;
        size += 6 * panel->twinCount * sizeof(float);
        panel->hitAt = size;
        size += cells;
        panel->groundedAt = size;
        size += cells;
        panel->flagsAt = size;
        size += 1;
    }
    sim->stateSize = (size + 15) & ~(size_t)15;
    sim->state = calloc(1, sim->stateSize);
    sim->initial = malloc(sim->stateSize);
    sim->replaced = calloc(2 * sim->panelCount + hoods + 1, sizeof(MT5Mesh_Replaced));
    if (sim->state == NULL || sim->initial == NULL || sim->replaced == NULL) {
        ClothSim_Free(sim);
        return NULL;
    }
    *STATE(sim, uint32_t, sim->rngAt) = seed;
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        OsageState* s = Osage(sim, (int32_t)r);
        s->flags = 0x80;
        s->scale = s->chainScale = 1.0f;
        s->matrix = s->model = MatrixIdentity();
        s->phases[0] = Random(sim) * 360.0f;
        s->phases[1] = Random(sim) * 360.0f;
        const OsageRecord* record = &sim->records[r];
        if (record->original != NULL) {
            float* out = STATE(sim, float, record->outAt);
            for (uint32_t v = 0; v < record->vertexCount; v++) {
                memcpy(&out[v * 3], &record->original[v * 6], 3 * sizeof(float));
                memcpy(&out[(record->vertexCount + v) * 3], &record->original[v * 6 + 3], 3 * sizeof(float));
            }
            sim->replaced[sim->replacedCount++] = (MT5Mesh_Replaced) { (uint32_t)record->node, record->vertexCount, out,
                &out[record->vertexCount * 3] };
        }
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        ClothPanel* panel = &sim->panels[p];
        *STATE(sim, uint8_t, panel->flagsAt) = PANEL_FIRST;
        memset(STATE(sim, int8_t, panel->hitAt), 0xFF, panel->levels * panel->elems);
        float* out = STATE(sim, float, panel->outAt);
        RestPanel(sim, panel);
        sim->replaced[sim->replacedCount++] = (MT5Mesh_Replaced) { (uint32_t)panel->node, panel->vertexCount, out,
            &out[panel->vertexCount * 3] };
        if (panel->twin >= 0) {
            float* twin = STATE(sim, float, panel->twinOutAt);
            sim->replaced[sim->replacedCount++] = (MT5Mesh_Replaced) { (uint32_t)panel->twin, panel->twinCount, twin,
                &twin[panel->twinCount * 3] };
        }
    }
    memcpy(sim->initial, sim->state, sim->stateSize);
    return sim;
}

void ClothSim_Free(ClothSim* sim) {
    if (sim == NULL)
        return;
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        free(sim->panels[p].original);
        free(sim->panels[p].rest);
        free(sim->panels[p].cells);
        free(sim->panels[p].twinOriginal);
        free(sim->panels[p].twinOf);
    }
    free(sim->panels);
    free(sim->clothSpheres);
    free(sim->clothCenters);
    for (uint32_t r = 0; sim->records != NULL && r < sim->recordCount; r++)
        free(sim->records[r].original);
    free(sim->records);
    free(sim->recordOf);
    free(sim->state);
    free(sim->initial);
    free(sim->replaced);
    free(sim);
}

size_t ClothSim_StateSize(const ClothSim* sim) {
    return sim->stateSize;
}

void ClothSim_SaveState(const ClothSim* sim, void* state) {
    memcpy(state, sim->state, sim->stateSize);
}

void ClothSim_LoadState(ClothSim* sim, const void* state) {
    memcpy(sim->state, state, sim->stateSize);
}

void ClothSim_Restart(ClothSim* sim) {
    memcpy(sim->state, sim->initial, sim->stateSize);
}

void ClothSim_Reset(ClothSim* sim) {
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        // Only the count of the frames that follow the body: one already started begins again
        OsageState* s = Osage(sim, (int32_t)r);
        s->flags = (uint8_t)((s->flags & 0x0F) | 0x80);
    }
    *STATE(sim, uint8_t, sim->resetAt) = 1;
}

void ClothSim_Step(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground) {
    if (sim->recordCount > 0 && mesh->nodeCount == sim->nodeCount) {
        Matrix* work = malloc(mesh->nodeCount * sizeof(Matrix));
        bool* moved = malloc(mesh->nodeCount * sizeof(bool));
        if (work != NULL && moved != NULL)
            StepOsage(sim, mesh, world, placement, ground, work, moved);
        free(work);
        free(moved);
    }
    if (sim->panelCount > 0)
        StepCloth(sim, world, placement, ground);
}

void ClothSim_Apply(const ClothSim* sim, const MT5Mesh* mesh, Matrix* world) {
    if (sim->recordCount == 0 || mesh->nodeCount != sim->nodeCount)
        return;
    Matrix* posed = malloc(mesh->nodeCount * sizeof(Matrix));
    bool* moved = calloc(mesh->nodeCount, sizeof(bool));
    if (posed != NULL && moved != NULL) {
        memcpy(posed, world, mesh->nodeCount * sizeof(Matrix));
        for (uint32_t i = 0; i < mesh->nodeCount; i++) {
            int32_t parent = mesh->nodes[i].parent;
            int32_t record = sim->recordOf[i];
            const OsageState* s = record >= 0 ? &((const OsageState*)(sim->state + sim->osageAt))[record] : NULL;
            if (s != NULL && s->moved) {
                world[i] = s->model;
                moved[i] = true;
            }
            else if (parent >= 0 && moved[parent]) {
                world[i] = Mul(world[parent], Mul(MatrixInvert(posed[parent]), posed[i]));
                moved[i] = true;
            }
        }
    }
    free(posed);
    free(moved);
}

uint32_t ClothSim_Replaced(const ClothSim* sim, const MT5Mesh_Replaced** replaced) {
    *replaced = sim->replaced;
    return sim->replacedCount;
}

uint32_t ClothSim_Spheres(const ClothSim* sim, Vector4* spheres, uint32_t max) {
    uint32_t count = 0;
    for (uint32_t i = 0; sim->clothCenters != NULL && i < sim->clothSphereCount && count < max; i++) {
        Vector3 c = sim->clothCenters[i];
        spheres[count++] = (Vector4) { c.x, c.y, c.z, sim->clothSpheres[i].radius };
    }
    return count;
}

uint32_t ClothSim_ChainNodes(const ClothSim* sim) {
    return sim->recordCount;
}

uint32_t ClothSim_Panels(const ClothSim* sim) {
    return sim->panelCount;
}
