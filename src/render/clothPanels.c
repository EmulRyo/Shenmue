// The cloth panels of the clothes (CLMD), as the game simulates them (see clothSim.h)
#include "render/clothSimInternal.h"

#define CLOTHSIM_MAX_LEVELS 9           // Rows of a panel
#define CLOTHSIM_MAX_ELEMS  20          // Vertices of a row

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

// A panel in a frame. The vertices have two points each, in the map: their position and their normal field (the position
// plus the normal)
typedef struct {
    ClothSim*       sim;
    ClothPanel*     panel;
    Vector3         steps[2];   // Of the first rows and of the next ones
    Vector3*        points;     // Of this frame
    const Vector3*  last;       // Of the last one
    int8_t*         hits;
    uint8_t*        grounded;
    bool            hangs;      // Again from the first row, without speed
} PanelStep;

static Vector3* CellPoint(const PanelStep* step, int32_t cell) {
    return &step->points[2 * step->panel->cells[cell].vertex];
}

// Pushes the point of a cell out of the spheres, along the line to the normal field of its vertex, at its distance from
// the point above
static Vector3 PushOut(PanelStep* step, uint32_t index, Vector3 x) {
    const ClothSim* sim = step->sim;
    const ClothCell* c = &step->panel->cells[index];
    step->hits[index] = -1;
    for (uint32_t i = 0; i < sim->clothSphereCount; i++) {
        const ClothSphere* sphere = &sim->clothSpheres[i];
        if (!(step->panel->mask & sphere->mask))
            continue;
        float r = sphere->radius;
        Vector3 fromCenter = Vector3Subtract(x, sim->clothCenters[i]);
        float cc = Vector3DotProduct(fromCenter, fromCenter) - r * r;
        if (cc > 0.0f)
            continue;
        step->hits[index] = (int8_t)i;
        Vector3 dir = Vector3Subtract(step->points[2 * c->vertex + 1], x);
        float qa = Vector3DotProduct(dir, dir), qb = 2.0f * Vector3DotProduct(dir, fromCenter);
        float disc = qb * qb - 4.0f * qa * cc;
        if (disc >= 0.0f && qa > 0.0f) {
            float t = (sqrtf(disc) - qb) / (2.0f * qa);
            if (t < 0.0f)
                t = (-qb - sqrtf(disc)) / (2.0f * qa);
            x = Vector3Add(x, Vector3Scale(dir, t));
        }
        x = FixLengthTo(*CellPoint(step, c->links[LINK_UP]), x, c->rests[LINK_UP]);
    }
    return x;
}

// The speed that a cell takes from the one above
static Vector3 CellSpeed(const PanelStep* step, uint32_t l, uint32_t k) {
    const ClothSim* sim = step->sim;
    const ClothPanel* panel = step->panel;
    uint32_t index = l * panel->elems + k;
    int32_t up = panel->cells[index].links[LINK_UP];
    Vector3 velocity = Vector3Subtract(*CellPoint(step, up), step->last[2 * panel->cells[up].vertex]);
    if (strncmp(sim->body->name, "SIN", 3) == 0)
        velocity = Vector3Scale(velocity, 1.15f);
    if (IsWindy(sim->type))
        velocity = Vector3Add(velocity, PanelWind(sim, panel, l, k));
    if (step->hits[index] != -1 || step->grounded[index] || IsCarried(sim->type))
        return velocity;
    uint8_t rule = sim->body->rules[5];
    if (panel->id == 0xFFBA)
        velocity.y *= 0.5f;
    else if (rule == 1)
        velocity = Vector3Multiply(velocity, (Vector3) { 0.8f, 0.65f, 0.8f });
    else if (rule == 2)
        velocity = Vector3Multiply(velocity, (Vector3) { 0.2f, 0.1f, 0.2f });
    else if (rule != 3)
        velocity = Vector3Scale(velocity, 0.5f);
    return velocity;
}

// A row falls from the one above, which goes towards the middle of its neighbours
static void FallRow(PanelStep* step, uint32_t l) {
    const ClothPanel* panel = step->panel;
    const uint8_t* rules = step->sim->body->rules;
    for (uint32_t k = 0; k < panel->elems; k++) {
        uint32_t index = l * panel->elems + k;
        const ClothCell* c = &panel->cells[index];
        if (c->pinned)
            continue;
        Vector3* x = CellPoint(step, (int32_t)index), * up = CellPoint(step, c->links[LINK_UP]);
        Vector3 from = step->hangs ? *up : Vector3Add(step->last[2 * c->vertex], CellSpeed(step, l, k));
        Vector3 fallen = Vector3Add(from, rules[3] != 0 && l >= rules[4] ? step->steps[1] : step->steps[0]);
        *x = PushOut(step, index, FixLengthTo(*up, fallen, c->rests[LINK_UP]));
        if (l >= 2 && !step->grounded[index]) {
            Vector3 w = *CellPoint(step, panel->cells[c->links[LINK_UP]].links[LINK_UP]);
            Vector3 middle = Vector3Add(w, Vector3Scale(Vector3Subtract(*x, w), 0.5f));
            *up = Vector3Add(*up, Vector3Scale(Vector3Subtract(middle, *up), 0.5f));
        }
    }
}

// The distances of a closed row (0x0C0AFEFA): its mean width, at most twice the smallest sphere, then each vertex not on
// the ground in turn at the middle of the points at that distance from its left and right neighbours
static void SpreadClosedRow(PanelStep* step, uint32_t l) {
    const ClothSim* sim = step->sim;
    const ClothPanel* panel = step->panel;
    uint32_t first = l * panel->elems, end = first + panel->elems;
    float mean = 0.0f;
    for (uint32_t index = first; index < end; index++)
        mean += Vector3Distance(*CellPoint(step, (int32_t)index), *CellPoint(step, panel->cells[index].links[LINK_RIGHT]));
    mean /= (float)panel->elems;
    if (mean > sim->minRadius * 2.0f)
        mean = sim->minRadius * 2.0f;
    for (uint32_t index = first; index < end; index++) {
        if (step->grounded[index])
            continue;
        const ClothCell* c = &panel->cells[index];
        float lengths[2] = { mean, mean };
        if (sim->type != 0) {
            lengths[0] = c->rests[LINK_LEFT];
            lengths[1] = c->rests[LINK_RIGHT];
        }
        else if (sim->body->rules[5] == 3)
            lengths[0] = lengths[1] = c->rests[LINK_LEFT] * 0.3f;
        Vector3* x = CellPoint(step, (int32_t)index);
        Vector3 left = FixLengthTo(*CellPoint(step, c->links[LINK_LEFT]), *x, lengths[0]);
        Vector3 right = FixLengthTo(*CellPoint(step, c->links[LINK_RIGHT]), *x, lengths[1]);
        *x = Vector3Scale(Vector3Add(left, right), 0.5f);
    }
}

// A cell of a row at its distance from its neighbour on a side
static void FixCell(PanelStep* step, uint32_t index, int side) {
    const ClothCell* c = &step->panel->cells[index];
    if (c->links[side] < 0 || c->pinned)
        return;
    Vector3* x = CellPoint(step, (int32_t)index);
    *x = FixLengthTo(*CellPoint(step, c->links[side]), *x, c->rests[side]);
}

// The distances along an open row, from the pivot column to both ends
static void SpreadOpenRow(PanelStep* step, uint32_t l) {
    const ClothPanel* panel = step->panel;
    int32_t pivot = panel->pivot, elems = (int32_t)panel->elems;
    // The pivot of some bodies is a fixed column, which can be beyond the last one
    for (int32_t k = pivot < elems ? pivot : elems - 1; pivot != 0 && k >= 0; k--)
        FixCell(step, l * panel->elems + (uint32_t)k, LINK_RIGHT);
    for (int32_t k = pivot; k < elems; k++)
        FixCell(step, l * panel->elems + (uint32_t)k, LINK_LEFT);
}

static void KeepAboveGround(PanelStep* step, float ground) {
    const ClothPanel* panel = step->panel;
    float above = ground + (panel->id == 0xFFBA ? -0.02f : 0.02f);
    for (uint32_t index = panel->elems; index < panel->levels * panel->elems; index++) {
        Vector3* x = CellPoint(step, (int32_t)index);
        if (x->y < above) {
            x->y = above;
            step->grounded[index] = 1;
        }
    }
}

// The normals of the rows below the first one (0x0C0B063A)
static void PanelNormals(PanelStep* step) {
    const ClothPanel* panel = step->panel;
    for (uint32_t index = panel->elems; index < panel->levels * panel->elems; index++) {
        const ClothCell* c = &panel->cells[index];
        int32_t side = c->links[LINK_LEFT] >= 0 ? c->links[LINK_LEFT] : c->links[LINK_RIGHT];
        if (side < 0)
            continue;
        Vector3* x = CellPoint(step, (int32_t)index);
        const Vector3* up = CellPoint(step, c->links[LINK_UP]);
        Vector3 normal = Vector3CrossProduct(Vector3Subtract(x[0], *CellPoint(step, side)), Vector3Subtract(up[0], x[0]));
        if (c->links[LINK_LEFT] < 0)
            normal = Vector3Negate(normal);
        if (Vector3DotProduct(normal, Vector3Subtract(up[1], up[0])) < 0.0f)
            normal = Vector3Negate(normal);
        float l = Length(normal);
        if (l > 0.0f)
            x[1] = Vector3Add(x[0], Vector3Scale(normal, 1.0f / l));
    }
}

// The vertices back in the space of the node: the rows below the first one have their normal field at the position plus
// the normal; the first row keeps the normal of its mesh
static void StorePanel(const PanelStep* step, Matrix inverse) {
    const ClothPanel* panel = step->panel;
    float* out = STATE(step->sim, float, panel->outAt);
    uint32_t n = panel->vertexCount;
    bool* simulated = calloc(n, sizeof(bool));
    for (uint32_t index = panel->elems; simulated != NULL && index < panel->levels * panel->elems; index++)
        simulated[panel->cells[index].vertex] = true;
    for (uint32_t v = 0; v < n; v++) {
        Vector3 position = Point(inverse, step->points[2 * v]);
        Vector3 normal = { panel->original[v * 6 + 3], panel->original[v * 6 + 4], panel->original[v * 6 + 5] };
        if (simulated != NULL && simulated[v])
            normal = Vector3Normalize(Vector3Subtract(Point(inverse, step->points[2 * v + 1]), position));
        memcpy(&out[v * 3], &position, sizeof(Vector3));
        memcpy(&out[(n + v) * 3], &normal, sizeof(Vector3));
    }
    free(simulated);
    CopyToTwin(step->sim, panel);
}

// Returns false at the first frame, which draws the mesh at rest
static bool SimulatePanel(ClothSim* sim, ClothPanel* panel, Matrix m, const Vector3 steps[2], float ground) {
    uint8_t* flags = STATE(sim, uint8_t, panel->flagsAt);
    Vector3* last = STATE(sim, Vector3, panel->lastAt);
    uint32_t n = panel->vertexCount;
    if (*flags & PANEL_FIRST) {
        // The first frame draws the mesh at rest, and keeps it in the space of the setup as the last frame
        *flags &= (uint8_t)~PANEL_FIRST;
        memcpy(last, panel->rest, 2 * n * sizeof(Vector3));
        return false;
    }
    // The vertices in the map, both fields as points (the normal too)
    Vector3* points = malloc(2 * n * sizeof(Vector3));
    if (points == NULL)
        return false;
    for (uint32_t v = 0; v < n; v++) {
        const float* o = &panel->original[v * 6];
        points[2 * v] = Point(m, (Vector3) { o[0], o[1], o[2] });
        points[2 * v + 1] = Point(m, (Vector3) { o[3], o[4], o[5] });
    }
    bool jumped = n > 0 && Length(Vector3Subtract(points[0], last[0])) > 1.8f;
    PanelStep step = { sim, panel, { steps[0], steps[1] }, points, last, STATE(sim, int8_t, panel->hitAt),
        STATE(sim, uint8_t, panel->groundedAt), jumped || (*flags & PANEL_HANG) != 0 };
    for (uint32_t l = 1; l < panel->levels; l++) {
        FallRow(&step, l);
        if (panel->loop)
            SpreadClosedRow(&step, l);
        else
            SpreadOpenRow(&step, l);
    }
    if (IsWindy(sim->type))
        WavePanel(sim, panel, points);
    *flags &= (uint8_t)~PANEL_HANG;
    if (!(sim->flags & CLOTHSIM_NO_GROUND))
        KeepAboveGround(&step, ground);
    PanelNormals(&step);
    memcpy(last, points, 2 * n * sizeof(Vector3));
    StorePanel(&step, MatrixInvert(m));
    free(points);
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
    CopyVertices(STATE(sim, float, panel->outAt), panel->original, panel->vertexCount);
    if (panel->twin >= 0)
        CopyVertices(STATE(sim, float, panel->twinOutAt), panel->twinOriginal, panel->twinCount);
}

void ClothPanels_Step(ClothSim* sim, const Matrix* world, Matrix placement, float ground) {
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
    for (uint32_t i = 0; i < sim->clothSphereCount; i++)
        sim->clothCenters[i] = Point(Mul(placement, world[sim->clothSpheres[i].node]), sim->clothSpheres[i].center);
    Vector3 hips = sim->hips >= 0 ? Origin(Mul(placement, world[sim->hips])) : Origin(placement);
    Vector3 steps[2] = { StepDirection(sim, world, placement, 0, hips), StepDirection(sim, world, placement, 1, hips) };
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        ClothPanel* panel = &sim->panels[p];
        // The partner is simulated after the panel drawn first, with its matrix
        if (panel->partner >= 0 && panel->partner < (int32_t)p)
            continue;
        Matrix m = Mul(placement, world[panel->node]);
        SimulatePanel(sim, panel, m, steps, ground);
        if (panel->partner >= 0 && SimulatePanel(sim, &sim->panels[panel->partner], m, steps, ground))
            SewPanels(sim, panel, &sim->panels[panel->partner], m);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The grid of a panel (0x0C0B0818)

// The vertices by height in the space of the setup, the highest first (bubble sort)
static void SortByHeight(const ClothPanel* panel, uint32_t* order) {
    uint32_t n = panel->vertexCount;
    for (uint32_t i = 0; i < n; i++)
        order[i] = i;
    for (uint32_t i = 0; i + 1 < n; i++) {
        for (uint32_t j = 0; j + 1 < n - i; j++) {
            if (panel->rest[2 * order[j]].y < panel->rest[2 * order[j + 1]].y) {
                uint32_t t = order[j];
                order[j] = order[j + 1];
                order[j + 1] = t;
            }
        }
    }
}

// The rows of the vertices sorted by height: a new one starts where the height changes more than the threshold. Returns
// false if they don't have the same number of vertices
static bool FindRows(ClothPanel* panel, const uint32_t* order, float threshold) {
    uint32_t levels = 1, elems = 0, start = 0;
    for (uint32_t i = 1; i <= panel->vertexCount; i++) {
        bool ends = i == panel->vertexCount;
        if (!ends && !(fabsf(panel->rest[2 * order[i]].y - panel->rest[2 * order[i - 1]].y) > threshold))
            continue;
        if (elems == 0)
            elems = i;
        if (i - start != elems || elems > CLOTHSIM_MAX_ELEMS)
            return false;
        start = i;
        levels += ends ? 0 : 1;
    }
    panel->levels = levels;
    panel->elems = elems;
    return true;
}

// Orders the vertices of a row from the lowest one along the axis of the first row, each one the nearest to the previous
// one, in the direction of the row above. Returns false if there is none
static bool OrderRow(ClothPanel* panel, uint32_t l, const uint32_t* row, bool alongX) {
    uint32_t elems = panel->elems;
    ClothCell* cells = &panel->cells[l * elems];
    bool used[CLOTHSIM_MAX_ELEMS] = { false };
    uint32_t first = 0;
    for (uint32_t i = 1; i < elems; i++) {
        Vector3 p = panel->rest[2 * row[i]], f = panel->rest[2 * row[first]];
        if ((alongX ? p.x : p.z) < (alongX ? f.x : f.z))
            first = i;
    }
    used[first] = true;
    cells[0].vertex = (int16_t)row[first];
    for (uint32_t k = 1; k < elems; k++) {
        Vector3 previous = panel->rest[2 * cells[k - 1].vertex];
        Vector3 above = Vector3Zero();
        if (l > 0) {
            const ClothCell* up = &panel->cells[(l - 1) * elems + k];
            above = Vector3Subtract(panel->rest[2 * up[0].vertex], panel->rest[2 * up[-1].vertex]);
        }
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
        cells[k].vertex = (int16_t)row[best];
    }
    return true;
}

static void LinkCells(ClothPanel* panel, uint32_t index, int side, int32_t to) {
    ClothCell* c = &panel->cells[index];
    c->links[side] = (int16_t)to;
    c->rests[side] = to >= 0 ? Vector3Distance(panel->rest[2 * c->vertex], panel->rest[2 * panel->cells[to].vertex]) : 0.0f;
}

// The links of the cells and their distances
static void LinkGrid(ClothPanel* panel) {
    int32_t levels = (int32_t)panel->levels, elems = (int32_t)panel->elems;
    for (int32_t l = 0; l < levels; l++) {
        for (int32_t k = 0; k < elems; k++) {
            int32_t index = l * elems + k;
            panel->cells[index].pinned = l == 0;
            LinkCells(panel, (uint32_t)index, LINK_UP, l > 0 ? index - elems : -1);
            LinkCells(panel, (uint32_t)index, LINK_DOWN, l + 1 < levels ? index + elems : -1);
            // The panels closed around the body link the ends of their rows (0x0C0B0DB0)
            LinkCells(panel, (uint32_t)index, LINK_LEFT, k > 0 ? index - 1 : panel->loop ? index + elems - 1 : -1);
            LinkCells(panel, (uint32_t)index, LINK_RIGHT, k + 1 < elems ? index + 1 : panel->loop ? index - elems + 1 : -1);
        }
    }
}

// The rows by height in the space of the setup, each one ordered from one end by the nearest vertex. Returns false if the
// mesh doesn't make a grid
static bool BuildGrid(ClothPanel* panel) {
    uint32_t order[255];
    if (panel->vertexCount < 2 || panel->vertexCount > 255)
        return false;
    SortByHeight(panel, order);
    if ((!FindRows(panel, order, 0.05f) && !FindRows(panel, order, 0.03f)) || panel->levels < 2 ||
        panel->levels > CLOTHSIM_MAX_LEVELS || panel->elems < 2)
        return false;
    panel->cells = calloc(panel->levels * panel->elems, sizeof(ClothCell));
    if (panel->cells == NULL)
        return false;
    // The axis of the first row: the one along which it spreads most
    Vector3 low = panel->rest[2 * order[0]], high = low;
    for (uint32_t i = 1; i < panel->elems; i++) {
        low = Vector3Min(low, panel->rest[2 * order[i]]);
        high = Vector3Max(high, panel->rest[2 * order[i]]);
    }
    for (uint32_t l = 0; l < panel->levels; l++) {
        if (!OrderRow(panel, l, &order[l * panel->elems], high.x - low.x > high.z - low.z))
            return false;
    }
    LinkGrid(panel);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The setup

// The point between two bones of a rule of the step (1: feet, 2: thighs, 3: shins, 4: the hips, 2 lower)
static void StepBones(const MT5Mesh* mesh, uint8_t rule, int32_t nodes[2], bool* lowered) {
    uint8_t bones[2] = { 0x22, 0x1B };
    *lowered = rule == 4;
    if (rule == 2) {
        bones[0] = 0x1F;
        bones[1] = 0x18;
    }
    else if (rule == 3) {
        bones[0] = 0x20;
        bones[1] = 0x19;
    }
    else if (rule == 4)
        bones[0] = bones[1] = 0x00;
    nodes[0] = ClothSim_BoneNode(mesh, bones[0]);
    nodes[1] = ClothSim_BoneNode(mesh, bones[1]);
}

// The twin of a panel: 0x56 to 0x59 for 0xFFB9 to 0xFFB6, 0x5A for 0xFFBA
static uint32_t TwinID(uint32_t id) {
    return id == 0xFFBA ? 0x5A : 0x56 + (0xFFB9 - id);
}

// The panel sewn to another one, 0 if none: 0xFFB6 and 0xFFB7, 0xFFB8 and 0xFFB9
static uint32_t PartnerID(uint32_t id) {
    return id == 0xFFBA ? 0 : id ^ 1;
}

static Vector3 SetupSpace(Vector3 v) {
    // 0x0C28FC68
    return (Vector3) { -v.x + 6.8f, 0.999365f * v.y + 0.035634f * v.z + 1.1124f, 0.035634f * v.y - 0.999365f * v.z + 4.6f };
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

// The spheres of the type of the movement, or else of the body, without the one that ends the list (0x0C0AE182). Returns
// the smallest radius (0x0C0AED22)
static float SetClothSpheres(ClothSim* sim, const MT5Mesh* mesh, int32_t type) {
    int32_t first = g_clothTypeFirstSphere[type];
    const ClothSim_Sphere* list = first >= 0 ? &g_clothTypeSpheres[first] : &g_clothSpheres[sim->body->spheres];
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
        int32_t node = ClothSim_BoneNode(mesh, s->bone);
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
    if (g_clothTypeFirstSphere[type] != g_clothTypeFirstSphere[sim->type])
        SetClothSpheres(sim, mesh, type);
    sim->type = type;
}

// The twin of a panel: the nearest vertex of its mesh to each vertex, in the space of the setup
static void SetupTwin(ClothPanel* panel, const MT5_Model* model, const MT5Mesh* mesh) {
    int32_t twin = MT5Mesh_FindNode(mesh, TwinID(panel->id), MT5MESH_ANY_PARENT);
    if (twin < 0 || model->nodes[twin].vertexCount == 0)
        return;
    panel->twinCount = model->nodes[twin].vertexCount;
    panel->twinOriginal = ClothSim_NodeVertices(&model->nodes[twin]);
    panel->twinOf = malloc(panel->vertexCount + 1);
    if (panel->twinOriginal == NULL || panel->twinOf == NULL)
        return;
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

// The panel of an ID, if the model has it and its mesh makes a grid
static bool SetupPanel(ClothPanel* panel, const MT5_Model* model, const MT5Mesh* mesh, uint32_t id, const uint8_t* rules) {
    int32_t node = MT5Mesh_FindNode(mesh, id, MT5MESH_ANY_PARENT);
    if (node < 0 || model->nodes[node].vertexCount == 0)
        return false;
    *panel = (ClothPanel) { .node = node, .id = (uint16_t)id, .partner = -1, .loop = id == 0xFFBA, .mask = 0xFFFF,
        .vertexCount = model->nodes[node].vertexCount, .twin = -1 };
    panel->original = ClothSim_NodeVertices(&model->nodes[node]);
    panel->rest = malloc((2 * panel->vertexCount + 1) * sizeof(Vector3));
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
        return false;
    }
    // The edges sewn to the partner (0x0C0AEF5E), from the second row: the first column (type 1) or the last one
    // (type 2), marked 0x20 | row - 1
    for (uint32_t l = 1; rules[0] != 0 && l < panel->levels; l++)
        panel->cells[l * panel->elems + (rules[0] == 1 ? 0 : panel->elems - 1)].edge = (uint8_t)(0x20 | (l - 1));
    panel->pivot = Pivot(rules[1], id, panel->elems);
    if (panel->pivot < 0 || panel->pivot > (int32_t)panel->elems)
        panel->pivot = (int32_t)panel->elems / 2;
    SetupTwin(panel, model, mesh);
    return true;
}

// The panels in the order in which they are drawn, that of their nodes, with their partners
static void OrderPanels(ClothSim* sim) {
    for (uint32_t p = 1; p < sim->panelCount; p++) {
        for (uint32_t q = p; q > 0 && sim->panels[q].node < sim->panels[q - 1].node; q--) {
            ClothPanel t = sim->panels[q];
            sim->panels[q] = sim->panels[q - 1];
            sim->panels[q - 1] = t;
        }
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        for (uint32_t q = 0; q < sim->panelCount; q++) {
            if (sim->panels[q].id == PartnerID(sim->panels[p].id))
                sim->panels[p].partner = (int32_t)q;
        }
    }
}

void ClothPanels_Setup(ClothSim* sim, const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant) {
    // Without panels if the Cloth command says so (-1). Only the edges of the types 0 to 2: the panels 0xFFB2 to 0xFFB5
    // and the other edges aren't known well enough
    if (variant < 0 || model->nodeCount != mesh->nodeCount)
        return;
    // The search of the game (0x0C0AE0DE) stops at the entry that ends the table, which has its spheres and rules
    sim->body = &g_clothDefaultBody;
    for (uint32_t i = 0; i < g_clothBodyCount && sim->body == &g_clothDefaultBody; i++) {
        if (strncmp(g_clothBodies[i].name, body, 3) == 0)
            sim->body = &g_clothBodies[i];
    }
    const uint8_t* rules = sim->body->rules;
    if (rules[0] > 2)
        return;
    sim->firstFlags = strncmp(body, "CHA", 3) == 0 || strncmp(body, "SYU", 3) == 0 || strncmp(body, "KOK", 3) == 0 ? 0 :
        CLOTHSIM_NO_GROUND;
    sim->flags = sim->firstFlags;
    sim->panels = calloc(5, sizeof(ClothPanel));
    if (sim->panels == NULL)
        return;
    for (uint32_t id = 0xFFBA; id >= 0xFFB6; id--) {
        if (SetupPanel(&sim->panels[sim->panelCount], model, mesh, id, rules))
            sim->panelCount++;
    }
    OrderPanels(sim);
    sim->firstType = sim->type = variant < CLOTHSIM_TYPES ? variant : 0;
    sim->minRadius = SetClothSpheres(sim, mesh, sim->type);
    if (sim->clothSpheres == NULL)
        return;
    sim->hips = ClothSim_BoneNode(mesh, 0x00);
    for (int s = 0; s < 2; s++)
        StepBones(mesh, rules[2 + s], sim->steps[s], &sim->lowered[s]);
}

void ClothPanels_Start(ClothSim* sim) {
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        const ClothPanel* panel = &sim->panels[p];
        *STATE(sim, uint8_t, panel->flagsAt) = PANEL_FIRST;
        memset(STATE(sim, int8_t, panel->hitAt), 0xFF, panel->levels * panel->elems);
        RestPanel(sim, panel);
    }
}
