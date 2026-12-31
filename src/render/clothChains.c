// The chains of nodes of the hair and the clothes (OSAG), as the game simulates them (see clothSim.h)
#include <ctype.h>
#include "render/clothSimInternal.h"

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

static int32_t FirstChild(const MT5Mesh* mesh, int32_t node) {
    for (uint32_t i = (uint32_t)node + 1; i < mesh->nodeCount; i++) {
        if (mesh->nodes[i].parent == node)
            return (int32_t)i;
    }
    return -1;
}

// The position of the child of a node (the node itself if it has none), in its space
static Vector3 ChildPosition(const MT5Mesh* mesh, int32_t node) {
    int32_t child = FirstChild(mesh, node);
    return mesh->nodes[child >= 0 ? child : node].position;
}

// ---------------------------------------------------------------------------------------------------------------------
// Geometry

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
// The helpers of the nodes

// The sway of the nodes 0x79 shared by those of a character in a frame (0x0C21F550 to 0x0C21F55C, 0x0C21F354)
typedef struct {
    bool    set;
    float   amplitudes[2];
    float   steps[2];       // Of the phases (degrees per frame)
    bool    held;           // NZM and HGN: the wind of the program doesn't turn the chain of the last root (0x0C21F560)
} HairShare;

// What the handler of a node is given: the frame, the same for all the nodes, and the node
typedef struct {
    const MT5Mesh*  mesh;
    const Matrix*   world;      // Of each node as posed, in the space of the model
    uint16_t        headings[CLOTHSIM_HEADINGS]; // Of the parts of the body
    float           wind;
    float           ground;
    float           floor;      // The ground, once a braid has asked for it (far below before)
    HairShare       share;
    // The node
    int32_t         record;
    int32_t         rotation[3]; // In its pose
    Matrix          current;    // Its place in the map without its rotation, below its parent as moved
    float           jitter[2];  // The random part of its phases
    uint16_t        lastHeading; // Its heading and its anchor at the last frame
    Vector3         lastAnchor;
} ChainStep;

// How the nodes with an ID move: the function, and their heading (the entry of a part of the body, and its turn). The
// function finds the heading and the anchor of the frame in the state of the node
typedef struct {
    uint16_t        id;
    uint8_t         heading;
    uint16_t        turn;
    void            (*step)(ClothSim* sim, ChainStep* step);
} ChainHandler;

// 0x0C136DC0: the heading of the parent in the chain, or of a part of the body with a turn
static uint16_t HeadingOf(ClothSim* sim, int32_t record, const uint16_t* headings, int entry, uint16_t turn) {
    const OsageRecord* r = &sim->records[record];
    if (r->depth > 0 && r->parent >= 0)
        return Osage(sim, r->parent)->heading;
    return (uint16_t)(headings[entry] + turn);
}

// 0x0C136E12: the speed of the anchor, measured every 6 frames, in the time of the chains
static float Speed(const ClothSim* sim, OsageState* s) {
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
    return s->speed / sim->time;
}

// 0x0C136F44: the amplitudes go to their targets
static void StepAmplitudes(const ClothSim* sim, OsageState* s, float stepA, float stepB, float targetA, float targetB) {
    const float steps[2] = { stepA * sim->time, stepB * sim->time }, targets[2] = { targetA, targetB };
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
static void StepPhases(const ClothSim* sim, OsageState* s, const float jitter[2], float a, float b) {
    const float steps[2] = { a, b };
    for (int i = 0; i < 2; i++) {
        float phase = s->phases[i] + (jitter[i] + steps[i]) * sim->time;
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

// The angles around X and Z (degrees) of the amplitudes at the phases
static void SwayAngles(const OsageState* s, float angles[2]) {
    for (int i = 0; i < 2; i++)
        angles[i] = s->amplitudes[i] * SinDegrees(s->phases[i]);
}

// The pose of the node turned by the angles X and Z (degrees)
static void SwayPose(OsageState* s, const ChainStep* step, float x, float z) {
    memcpy(s->angles, step->rotation, sizeof(s->angles));
    s->angles[0] += DegreesAngle(x);
    s->angles[2] += DegreesAngle(z);
    s->matrix = Mul(step->current, RotXYZ(s->angles));
    s->moved = 1;
}

// The first node of a chain, that moves by itself
static bool IsRoot(const OsageRecord* r) {
    return r->depth == 0 || r->parent < 0;
}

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

// ---------------------------------------------------------------------------------------------------------------------
// The braids and locks 0x78 (0x0C133358)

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

// Raised by the speed, and out of the capsule of the torso
static void SwingBraid(const ClothSim* sim, OsageState* s, const ChainStep* step, float k, float radius, Vector3 child) {
    float speed = Speed(sim, s);
    StepAmplitudes(sim, s, 5.0f, 0.0f, fminf(speed * 12.0f, 50.0f), 0.0f);
    StepPhases(sim, s, step->jitter, 20.0f, 0.0f);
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
}

// The wind of the program (0x0C133898, OsageValue): the anchor of a node 0x78 goes to and fro, forwards by up to a quarter of
// it and up by a third, and backwards by all of it; the nodes below repeat it 3 frames later each
static Vector3 BlownAnchor(ClothSim* sim, const OsageRecord* r, OsageState* s) {
    static const float limits[2] = { 0.25f, 0.33333f }, steps[2] = { 0.066666f, 0.1f };
    float* w = s->work;
    memmove(&w[2], &w[0], 16 * sizeof(float));
    if (!IsRoot(r)) {
        const float* above = Osage(sim, r->parent)->work;
        w[0] = above[6];
        w[1] = above[7];
    }
    for (int i = 0; IsRoot(r) && i < 2; i++) {
        float limit = sim->hair.wind * limits[i], step = limit * steps[i], *speed = &w[18 + i];
        if (*speed < 0.0f)
            step = -step;
        w[i] += *speed + step;
        if (w[i] > limit) {
            *speed = -fabsf(*speed);
            if (*speed > -1e-6f)
                *speed = -step;
        }
        else if (w[i] < -limit) {
            *speed = Random(sim) * fabsf(step);
            if (*speed < 1e-6f)
                *speed = step;
        }
    }
    float a = -Radians(s->heading), sn = sinf(a), cs = cosf(a), wind = sim->hair.wind;
    return Vector3Add(s->anchor, (Vector3) { wind * sn + w[0] * cs, w[1], w[0] * sn - wind * cs });
}

// Verlet: the speed of the tip damped on the ground plane, with gravity
static void FallBraid(ClothSim* sim, const OsageRecord* r, OsageState* s, ChainStep* step, const BraidParameters* p,
    Vector3 child) {
    Vector3 v;
    if (s->flags & 0xF0) {
        v = Vector3Subtract(s->anchor, step->lastAnchor);
        v.y -= 0.1f;
    }
    else {
        v = (Vector3) { (s->tip.x - s->previous.x) * p->damping, (s->tip.y - s->previous.y) - sim->time * p->gravity,
            (s->tip.z - s->previous.z) * p->damping };
    }
    s->previous = s->tip;
    Vector3 tip = Vector3Add(s->tip, v);
    // The bodies swayed by the wind of the program never ask the ground (0x0C133E7C)
    if (step->floor < -10000.0f && !IsBody(sim, WIND_BODIES))
        step->floor = step->ground;
    if (tip.y < step->floor) {
        tip.y = step->floor;
        s->flags |= 1;
    }
    float length = p->k * Length(child);
    bool blown = sim->hair.wind > 1e-6f && IsBody(sim, WIND_BODIES);
    FixLength(blown ? BlownAnchor(sim, r, s) : s->anchor, &tip, length);
    if (!IsRoot(r))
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
    if (Body(sim, s->anchor, &tip, length, p->radius))
        s->flags |= 1;
    s->tip = tip;
    s->matrix = Mul(Aim(s->anchor, tip), RotY(s->heading));
    s->moved = 1;
}

static void Braid(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    BraidParameters p = BraidParametersOf(sim, r, FirstChild(step->mesh, r->node) >= 0);
    s->heading = HeadingOf(sim, step->record, step->headings, p.entry, 0x8000);
    if (IsBody(sim, "KOK ") && !IsRoot(r)) {
        s->speed = Osage(sim, r->parent)->speed;
        if (s->speed > 4.0f)
            p.gravity = 0.7f;
    }
    Vector3 child = ChildPosition(step->mesh, r->node);
    if (p.mode == BRAID_RIGID)
        // 0x0C133B7E: the rotation of the node
        SwayPose(s, step, 0.0f, 0.0f);
    else if (p.mode == BRAID_SWING)
        SwingBraid(sim, s, step, p.k, p.radius, child);
    else
        FallBraid(sim, r, s, step, &p, child);
}

// ---------------------------------------------------------------------------------------------------------------------
// The sleeves 0x81 and the nodes 0x79, that sway with the wind

#define WIND_SCALE  30.0f   // Of the wind of the program, that replaces the gusts

// The sleeves 0x81 (0x0C136130): they sway with the speed of the arm and the wind (its gusts, 0x0C1371A6), without
// collisions. KOK: also with the turn of the hand; the bodies of WIND_BODIES: a little and tilted by 1.5 degrees
static void Sleeve(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    float speed = Speed(sim, s), wind = step->wind;
    const float* turn = sim->hair.sleeveAngles[r->side];
    float length = sim->hair.sleeveScales[r->side];
    bool fixed = length > 1e-6f || fabsf(turn[0]) > 1e-6f || fabsf(turn[1]) > 1e-6f;
    s->offsets[0] = s->offsets[1] = 0.0f;
    s->scale = 1.0f;
    s->turn = 0.0f;
    float targetA, targetB;
    if (IsBody(sim, WIND_BODIES)) {
        // 0x0C136546
        if (sim->hair.wind > 1e-6f)
            wind = sim->hair.wind * WIND_SCALE;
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
        // unless the program sets how they are (OsageValue)
        int32_t hand = sim->hands[r->side], arm = hand >= 0 ? step->mesh->nodes[hand].parent : -1;
        if (fixed) {
            s->offsets[0] = turn[0];
            s->offsets[1] = turn[1];
            s->scale = length > 1e-6f ? length : 1.0f;
        }
        else if (arm >= 0) {
            Matrix local = Mul(MatrixInvert(step->world[arm]), step->world[hand]);
            Vector3 v = Vector3Negate(Vector3Normalize((Vector3) { local.m0, local.m1, local.m2 }));
            s->offsets[0] = -4.5f * v.y;
            s->offsets[1] = -4.5f * v.z;
            s->scale = 1.0f - 0.35f * sqrtf(v.y * v.y + v.z * v.z);
        }
        s->chainScale = s->scale;
        s->turn = turn[2];
    }
    else {
        targetA = targetB = speed;
        if (r->parent >= 0) {
            const OsageState* parent = Osage(sim, r->parent);
            s->offsets[0] = fixed ? 0.0f : 1.1f * parent->offsets[0];
            s->offsets[1] = fixed ? 0.0f : 1.1f * parent->offsets[1];
            float p = parent->chainScale;
            if (fabsf(p) > 1e-6f) {
                s->scale = (0.2f + 0.8f * p) / p;
                s->chainScale = s->scale * p;
            }
        }
    }
    StepAmplitudes(sim, s, 0.2f, 0.2f, targetA, targetB);
    StepPhases(sim, s, step->jitter, 10.0f, -15.0f);
    float angles[2];
    SwayAngles(s, angles);
    float x = angles[0] + s->offsets[0], z = angles[1] + s->offsets[1];
    s->matrix = Mul(Mul(Mul(Mul(Mul(step->current, RotXYZ(step->rotation)), RotZ(DegreesAngle(z))), RotX(DegreesAngle(x))),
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
// The wind of the program (OsageValue) replaces the gusts: that of the bodies of WIND_BODIES, or that of NZM and HGN, which also
// turns their hair by 30 degrees for each unit: the root around Y and the nodes below around Z, but none if the root is at
// the side that it would push into the head
static void Hair(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    HairShare* share = &step->share;
    bool nozomi = IsBody(sim, "NZM HGN ");
    float blow = nozomi ? sim->hair.hairWind : 0.0f, wind = step->wind;
    if (nozomi && fabsf(blow) > 1e-6f)
        wind = fabsf(blow) * WIND_SCALE;
    else if (sim->hair.wind > 1e-6f && IsBody(sim, WIND_BODIES))
        wind = sim->hair.wind * WIND_SCALE;
    if (share->set)
        memcpy(s->amplitudes, share->amplitudes, sizeof(s->amplitudes));
    else {
        float targets[2];
        HairTargets(sim, Speed(sim, s), wind, targets, share->steps);
        if (fabsf(blow) > 1e-6f && IsBody(sim, "NZM ")) {
            targets[1] = fminf(wind, 5.0f);
            share->steps[0] = 16.0f;
            share->steps[1] = -24.0f;
        }
        StepAmplitudes(sim, s, 0.2f, 0.2f, targets[0], targets[1]);
        memcpy(share->amplitudes, s->amplitudes, sizeof(s->amplitudes));
        share->set = true;
    }
    // The amplitudes of the node only (0x0C1345BE)
    if (IsBody(sim, "X62 RFD ") && r->depth == 0)
        s->amplitudes[0] = s->amplitudes[1] = 0.0f;
    else if (IsBody(sim, "RFD ") && r->depth == 2) {
        s->amplitudes[0] *= 1.2f;
        s->amplitudes[1] *= 1.2f;
    }
    StepPhases(sim, s, step->jitter, share->steps[0], share->steps[1]);
    float angles[2];
    SwayAngles(s, angles);
    // HGC: the nodes below the root take +0xAC and +0xB0 of their parent, which the nodes 0x79 never set (0)
    if (IsBody(sim, "HGC ") && !IsRoot(r))
        memcpy(angles, Osage(sim, r->parent)->offsets, sizeof(angles));
    memcpy(s->angles, step->rotation, sizeof(s->angles));
    s->angles[0] += DegreesAngle(angles[0]);
    if (nozomi && r->depth == 0) {
        float side = step->mesh->nodes[r->node].position.y;
        share->held = (blow > 1e-6f && side < -0.05f) || (blow < -1e-6f && side > 0.05f);
        blow = -blow;
    }
    if (share->held)
        blow = 0.0f;
    if (nozomi && r->depth == 0)
        s->angles[1] += DegreesAngle(-angles[1]) + DegreesAngle(blow * WIND_SCALE);
    else
        s->angles[2] += DegreesAngle(angles[1]) + DegreesAngle(blow * WIND_SCALE);
    // YAA: the root bends forward by half the turn of the pelvis from the head when it is positive (0x0C134814)
    if (IsBody(sim, "YAA ") && r->depth == 0) {
        int16_t turn = (int16_t)(uint16_t)(step->headings[2] - step->headings[0]);
        if (turn > 0)
            s->angles[0] -= turn >> 1;
    }
    s->matrix = Mul(step->current, RotXYZ(s->angles));
    s->moved = 1;
}

// ---------------------------------------------------------------------------------------------------------------------
// The chains 0x7A to 0x7E, whose root swings and whose other nodes follow it

// The angles X and Z of the last frames (+0xA4 of the chains 0x7A to 0x7C) move back by a frame (0x0C1348F8)
static void ShiftAngles(OsageState* s) {
    memmove(&s->work[2], &s->work[0], 16 * sizeof(float));
}

// The amplitudes go down to their targets by a step, or up to them at once (0x7A and 0x7B)
static void FollowAmplitudes(const ClothSim* sim, OsageState* s, float step, float targetA, float targetB) {
    const float targets[2] = { targetA, targetB };
    for (int i = 0; i < 2; i++)
        s->amplitudes[i] = s->amplitudes[i] > targets[i] ? fmaxf(s->amplitudes[i] - step * sim->time, 0.0f) : targets[i];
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

// The root of a chain swings backwards by the speed of its anchor, X always forwards (negative): the angles go to +0xA4
static void SwingBack(const ClothSim* sim, OsageState* s, const float jitter[2], float targetA, float targetB, float step) {
    FollowAmplitudes(sim, s, step, targetA, targetB);
    StepPhases(sim, s, jitter, 15.0f, -20.0f);
    SwayAngles(s, s->work);
    s->work[0] = -fabsf(s->work[0]);
}

// The chains 0x7A (0x0C1348C4), at the waist of IWA, IWO, FUK, FUB, FUC, FUD, JKA, JKB and YKW: the root swings with the
// speed of its anchor, the other nodes take the angles of their parent some frames before; they swing from the anchor
// turned by the heading of the pelvis and go out of the capsules of the hips and the thighs
static void Hang(ClothSim* sim, ChainStep* step) {
    static const OsageCapsules hips = { 3, { { 20, 4 }, { 24, 2 }, { 26, 2 } } };
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    ShiftAngles(s);
    if (IsRoot(r)) {
        float speed = Speed(sim, s);
        if (IsBody(sim, "HGC "))
            SwingBack(sim, s, step->jitter, fminf(speed * 12.0f, 30.0f), fminf(speed * 9.0f, 30.0f), 0.2f);
        else
            SwingBack(sim, s, step->jitter, fminf(speed * 4.0f, 20.0f), fminf(speed * 3.0f, 20.0f), 0.3f);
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
    LowerOutOf(sim, s, s->work[0], ChildPosition(step->mesh, r->node), &hips, 0.01f, 0.0f);
}

// The chains 0x7B (0x0C134DB8), of TOS and ZZE: as 0x7A, from the heading of the torso, which they follow slowly, and
// out of the capsules of the upper arms; the first two nodes of TOS also rise up to 90 degrees until they touch the body
// (torso, shoulders, hips and thighs) and stay out of it
static void Dreadlock(ClothSim* sim, ChainStep* step) {
    static const OsageCapsules arms = { 2, { { 16, 2 }, { 18, 2 } } };
    static const OsageCapsules body = { 6, { { 4, 4 }, { 8, 2 }, { 10, 2 }, { 20, 4 }, { 24, 2 }, { 26, 2 } } };
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    ShiftAngles(s);
    if (IsRoot(r)) {
        float speed = Speed(sim, s);
        SwingBack(sim, s, step->jitter, fminf(speed * 4.0f, 20.0f), fminf(speed * 3.0f, 20.0f), 0.3f);
    }
    else
        memcpy(s->work, &Osage(sim, r->parent)->work[10], 2 * sizeof(float));
    float top = 0.0f;
    // ZZE: turned aside by 30 degrees (40 for the second node) when the thigh is raised (0x0C134F96)
    if (IsBody(sim, "ZZE ") && sim->sphereCenters[25].y > sim->sphereCenters[24].y) {
        int32_t turn = r->depth == 1 ? 0x1C71 : 0x1555;
        s->heading = (uint16_t)(s->heading + (r->side ? -turn : turn));
    }
    else if (IsBody(sim, "TOS ") && r->depth < 2)
        top = 90.0f;
    // The heading follows by a tenth of the difference, at most 18 when small (0x0C134FDE); the difference isn't wrapped
    int32_t delta = (int32_t)s->heading - (int32_t)step->lastHeading;
    if (delta > 0xB6 || delta < -0xB6)
        delta /= 10;
    else
        delta = delta > 18 ? 18 : delta < -18 ? -18 : delta;
    s->heading = (uint16_t)(step->lastHeading + delta);
    s->angles[1] = s->heading;
    s->angles[2] = DegreesAngle(s->work[1]);
    Vector3 child = ChildPosition(step->mesh, r->node);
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

// The chains 0x7C (0x0C13569C), of BWW, FLM and HSB: the root sways with the speed of its anchor and the wind, the other
// nodes take the angles of their parent 6 frames before; all keep the pose of their node turned by those angles
static void Ribbon(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    ShiftAngles(s);
    if (IsRoot(r)) {
        float speed = Speed(sim, s);
        if (IsBody(sim, "REN ")) {
            float w = fminf(step->wind, 1.5f);
            StepAmplitudes(sim, s, 0.2f, 0.2f, (speed + w) * 0.8f, (speed + w) * 1.2f);
        }
        else
            StepAmplitudes(sim, s, 0.2f, 0.2f, speed + step->wind, speed + step->wind);
        StepPhases(sim, s, step->jitter, 10.0f, -15.0f);
        SwayAngles(s, s->work);
    }
    else {
        const OsageState* p = Osage(sim, r->parent);
        float scale = IsBody(sim, "REN ") ? 1.2f : 1.0f;
        s->work[0] = p->work[12] * scale;
        s->work[1] = p->work[13] * scale;
    }
    SwayPose(s, step, s->work[0], s->work[1]);
}

// The chains 0x7D (0x0C135896), of ACS, KAZ and MCZ: the root (the node below for REN) swings backwards by the speed of
// its anchor from the heading of the torso, with the phases of the root for its child, out of the capsule of the torso;
// the other nodes keep their pose, but the last one, which sways with the speed of its anchor
static void Tail(ClothSim* sim, ChainStep* step) {
    static const OsageCapsules torso = { 1, { { 4, 4 } } };
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    float speed = Speed(sim, s);
    int root = IsBody(sim, "REN ") ? 1 : 0;
    bool swings = r->depth == root || r->depth == root + 1, last = FirstChild(step->mesh, r->node) < 0;
    if (swings)
        StepAmplitudes(sim, s, 0.2f, 0.2f, speed * 6.0f, speed * 4.0f);
    else if (last)
        StepAmplitudes(sim, s, 0.2f, 0.2f, speed * 8.0f, speed * 8.0f);
    if (swings && (r->depth == root || r->parent < 0))
        StepPhases(sim, s, step->jitter, 20.0f, -30.0f);
    else if (r->parent >= 0)
        memcpy(s->phases, Osage(sim, r->parent)->phases, sizeof(s->phases));
    if (!swings && !last) {
        // 0x0C135B54
        SwayPose(s, step, 0.0f, 0.0f);
        return;
    }
    SwayAngles(s, s->work);
    if (!swings) {
        SwayPose(s, step, s->work[0], s->work[1]);
        return;
    }
    s->work[0] = -fabsf(s->work[0]);
    s->angles[1] = s->heading;
    s->angles[2] = DegreesAngle(s->work[1]);
    LowerOutOf(sim, s, s->work[0], ChildPosition(step->mesh, r->node), &torso, 0.01f, 0.0f);
}

// The chains 0x7E (0x0C135C58), of TAT: they sway with the speed of their anchor and the wind, the root from its anchor
// turned by the heading of the head, the other nodes with the phases of their parent from the pose of their node
static void Flap(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    float target = 2.0f * step->wind + (IsRoot(r) ? 5.0f : 12.0f) * Speed(sim, s);
    StepAmplitudes(sim, s, 0.2f, 0.2f, target, target);
    if (IsRoot(r))
        StepPhases(sim, s, step->jitter, 20.0f, -30.0f);
    else
        memcpy(s->phases, Osage(sim, r->parent)->phases, sizeof(s->phases));
    SwayAngles(s, s->work);
    if (IsRoot(r)) {
        s->angles[1] = s->heading;
        s->angles[2] = DegreesAngle(s->work[1]);
        Swing(s, s->work[0], Vector3Zero(), 1.0f);
    }
    else
        SwayPose(s, step, s->work[0], s->work[1]);
}

// ---------------------------------------------------------------------------------------------------------------------
// The nodes that keep their pose

// The nodes 0x83 (0x0C136C70), at the back of the neck of SYU and YAB: the vertices of their mesh are pushed out of the
// first sphere of the head
static void Hood(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    SwayPose(s, step, 0.0f, 0.0f);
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

// The speed of the anchor forwards, with its sign, measured every 6 frames
static float ForwardSpeed(const ClothSim* sim, OsageState* s) {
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
    s->previous = s->anchor;
    return s->speed / sim->time;
}

// The height (w[14], +0xDC) and the half period (w[16], +0xE4) of the bounce of the anchor, from its lowest (w[2],
// +0xAC) and highest (w[6], +0xBC) heights, the frames since them (w[4], w[8], +0xB4 and +0xC4) and whether they are new
// (w[5], w[9])
static void MeasureBounce(const ClothSim* sim, OsageState* s) {
    float* w = s->work;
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
    w[4] += sim->time;
    w[8] += sim->time;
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
    if (!turned)
        return;
    // A bounce of less than 30 cm in 3 to 20 frames
    w[12] = fabsf(w[8] - w[4]);
    if (w[10] >= 0.0f && w[10] < 0.3f && w[12] >= 3.0f && w[12] < 20.0f) {
        w[14] = w[10];
        w[16] = w[12];
    }
    else
        w[14] = 0.0f;
}

// The nodes 0x8D (0x0C1367E4), of the bodies SYE, SYJ, SYP and CHJ: the root is moved aside by up to 5 mm at the rhythm
// of the bounce of its anchor (the time between its lowest and its highest heights), across by its height and forwards by
// its speed
static void Bounce(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    float* w = s->work;
    float speed = ForwardSpeed(sim, s);
    MeasureBounce(sim, s);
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
    SwayAngles(s, w);
    if (r->depth == 0)
        step->current = Mul(step->current, Translate((Vector3) { w[0], 0.0f, w[1] }));
    SwayPose(s, step, 0.0f, 0.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// The step of the chains

// The nodes of the chains that have a handler (0x0C2A6E38, without 0x41, which has none, and 0x7F, 0x80 and 0x82, which
// no model has), with their headings (0x0C131F9C)
static const ChainHandler g_handlers[] = {
    { 0x78, 0, 0x8000, Braid },
    { 0x79, 0, 0, Hair },
    { 0x7A, 2, 0x8000, Hang },
    { 0x7B, 1, 0x8000, Dreadlock },
    { 0x7C, 0, 0, Ribbon },
    { 0x7D, 1, 0x8000, Tail },
    { 0x7E, 0, 0, Flap },
    { 0x81, 1, 0, Sleeve },
    { 0x83, 1, 0, Hood },
    { 0x8D, 1, 0, Bounce },
};

static const ChainHandler* FindHandler(uint32_t id) {
    for (size_t i = 0; i < sizeof(g_handlers) / sizeof(g_handlers[0]); i++) {
        if (g_handlers[i].id == id)
            return &g_handlers[i];
    }
    return NULL;
}

// The headings of the parts of the body
static void BodyHeadings(const ClothSim* sim, const Matrix* world, Matrix placement, uint16_t* headings) {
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
}

// The spheres of the body
static void BodySpheres(ClothSim* sim, const Matrix* world, Matrix placement) {
    for (int i = 0; i < CLOTHSIM_SPHERES; i++) {
        int32_t node = sim->sphereNodes[i];
        const int8_t* sphere = sim->osageSpheres[i];
        Vector3 local = { sphere[0] * 0.01f, sphere[1] * 0.01f, sphere[2] * 0.01f };
        sim->sphereCenters[i] = node >= 0 ? Point(Mul(placement, world[node]), local) : (Vector3) { 0.0f, -100000.0f, 0.0f };
        sim->sphereRadii[i] = sphere[3] * 0.01f;
    }
}

// A node of a chain in a frame, whose place is in step: at its first one it is at rest
static void StepNode(ClothSim* sim, ChainStep* step) {
    const OsageRecord* r = &sim->records[step->record];
    OsageState* s = Osage(sim, step->record);
    const ChainHandler* handler = FindHandler(r->id);
    step->lastHeading = s->heading;
    step->lastAnchor = s->anchor;
    s->heading = HeadingOf(sim, step->record, step->headings, handler->heading, handler->turn);
    s->anchor = Origin(step->current);
    if (!s->started) {
        s->started = 1;
        s->previous = s->anchor;
        SwayPose(s, step, 0.0f, 0.0f);
        int32_t child = FirstChild(step->mesh, r->node);
        s->tip = child >= 0 ? Point(s->matrix, step->mesh->nodes[child].position) : Origin(s->matrix);
        return;
    }
    for (int i = 0; i < 2; i++)
        step->jitter[i] = Random(sim) * 5.0f - 2.5f;
    handler->step(sim, step);
    if (s->flags & 0xF0)
        s->flags = (uint8_t)(s->flags + 0x10);
}

void ClothChains_Step(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground) {
    // The matrix of each node in the map, with those moved by the chains and their children
    Matrix* work = malloc(mesh->nodeCount * sizeof(Matrix));
    bool* moved = malloc(mesh->nodeCount * sizeof(bool));
    ChainStep step = { .mesh = mesh, .world = world, .ground = ground, .floor = -100000.0f };
    if (work != NULL && moved != NULL) {
        BodyHeadings(sim, world, placement, step.headings);
        BodySpheres(sim, world, placement);
        // The wind moves the nodes 0x79; those of KOK don't sway and his sleeves take at most 0.1 of it (it is at least
        // 0.5), so his gusts aren't stepped
        step.wind = sim->windy && !IsBody(sim, "KOK ") ? StepWind(sim) : 0.5f;
    }
    for (uint32_t i = 0; work != NULL && moved != NULL && i < mesh->nodeCount; i++) {
        const MT5Mesh_Node* node = &mesh->nodes[i];
        int32_t parent = node->parent;
        // The node as posed, below its parent as moved
        moved[i] = parent >= 0 && moved[parent];
        work[i] = moved[i] ? Mul(work[parent], Mul(MatrixInvert(world[parent]), world[i])) : Mul(placement, world[i]);
        if (sim->recordOf[i] < 0)
            continue;
        step.record = sim->recordOf[i];
        step.current = Mul(parent >= 0 ? work[parent] : placement, Translate(node->position));
        step.rotation[0] = NodeAngle(node->rotation.x);
        step.rotation[1] = NodeAngle(node->rotation.y);
        step.rotation[2] = NodeAngle(node->rotation.z);
        StepNode(sim, &step);
        OsageState* s = Osage(sim, step.record);
        work[i] = s->matrix;
        moved[i] = true;
        s->model = Mul(MatrixInvert(placement), s->matrix);
    }
    free(work);
    free(moved);
}

// ---------------------------------------------------------------------------------------------------------------------
// The setup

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

void ClothChains_Setup(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh, const char* body) {
    SetupOsageBody(sim, model, body);
    sim->records = calloc(mesh->nodeCount + 1, sizeof(OsageRecord));
    sim->recordOf = malloc((mesh->nodeCount + 1) * sizeof(int32_t));
    if (sim->records == NULL || sim->recordOf == NULL)
        return;
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        sim->recordOf[i] = -1;
        uint32_t id = mesh->nodes[i].id & 0xFFFF;
        if (FindHandler(id) == NULL)
            continue;
        OsageRecord* r = &sim->records[sim->recordCount];
        r->node = (int32_t)i;
        r->id = (uint16_t)id;
        int32_t node = mesh->nodes[i].parent;
        r->parent = node >= 0 ? sim->recordOf[node] : -1;
        r->child = -1;
        OsageRecord* parent = r->parent >= 0 ? &sim->records[r->parent] : NULL;
        // 0x0C131D0E: linked to the record of the parent node if it has the same ID
        if (parent != NULL && parent->id == r->id)
            parent->child = (int32_t)sim->recordCount;
        r->depth = parent != NULL ? (uint8_t)((parent->depth + 1) & 0x1F) : 0;
        r->side = parent != NULL ? parent->side : (uint8_t)(mesh->pose[i].m12 > 0.0f);
        r->front = parent != NULL ? parent->front : (uint8_t)(mesh->pose[i].m14 > 0.0f);
        sim->windy = sim->windy || id == 0x79 || id == 0x7C || id == 0x7E || id == 0x81;
        if (id == 0x83 && i < model->nodeCount && model->nodes[i].vertexCount > 0) {
            r->original = ClothSim_NodeVertices(&model->nodes[i]);
            r->vertexCount = r->original != NULL ? model->nodes[i].vertexCount : 0;
        }
        sim->recordOf[i] = (int32_t)sim->recordCount++;
    }
    for (int i = 0; i < CLOTHSIM_SPHERES; i++)
        sim->sphereNodes[i] = ClothSim_BoneNode(mesh, g_osageBones[i]);
    for (int e = 0; e < CLOTHSIM_HEADINGS; e++)
        sim->headingNodes[e] = ClothSim_BoneNode(mesh, g_headings[e].bone);
    sim->hands[0] = MT5Mesh_FindNode(mesh, 0xFFBE, MT5MESH_ANY_PARENT);
    sim->hands[1] = MT5Mesh_FindNode(mesh, 0xFFBF, MT5MESH_ANY_PARENT);
}

void ClothChains_Start(ClothSim* sim) {
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        OsageState* s = Osage(sim, (int32_t)r);
        s->flags = 0x80;
        s->scale = s->chainScale = 1.0f;
        s->matrix = s->model = MatrixIdentity();
        s->phases[0] = Random(sim) * 360.0f;
        s->phases[1] = Random(sim) * 360.0f;
        const OsageRecord* record = &sim->records[r];
        if (record->original != NULL)
            CopyVertices(STATE(sim, float, record->outAt), record->original, record->vertexCount);
    }
}
