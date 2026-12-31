// The hair and the clothes of the characters, as the game simulates them (see clothSim.h): the nodes of the bodies, and
// the creation, the state and the steps of the simulation
#include "render/clothSimInternal.h"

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

int32_t ClothSim_BoneNode(const MT5Mesh* mesh, uint8_t bone) {
    for (size_t i = 0; i < sizeof(g_boneNodes) / sizeof(g_boneNodes[0]); i++) {
        if (g_boneNodes[i].bone == bone) {
            // The hands of the bodies with both: 7 and 0xC under the forearms, 0xFFBF and 0xFFBE under them
            int32_t node = MT5Mesh_FindNode(mesh, g_boneNodes[i].node, MT5MESH_ANY_PARENT);
            if (node < 0 && g_boneNodes[i].node == 0xFFBE)
                node = MT5Mesh_FindNode(mesh, 0x0C, MT5MESH_ANY_PARENT);
            if (node < 0 && g_boneNodes[i].node == 0xFFBF)
                node = MT5Mesh_FindNode(mesh, 0x07, MT5MESH_ANY_PARENT);
            return node;
        }
    }
    return -1;
}

float* ClothSim_NodeVertices(const MT5_Node* node) {
    float* vertices = malloc((node->vertexCount + 1) * 6 * sizeof(float));
    if (vertices == NULL)
        return NULL;
    for (uint32_t v = 0; v < node->vertexCount; v++) {
        memcpy(&vertices[v * 6], node->vertices[v].position, 3 * sizeof(float));
        memcpy(&vertices[v * 6 + 3], node->vertices[v].normal, 3 * sizeof(float));
    }
    return vertices;
}

// Takes size bytes of the state. Returns their offset
static size_t Reserve(size_t* stateSize, size_t size) {
    size_t at = *stateSize;
    *stateSize += size;
    return at;
}

static size_t Align(size_t size) {
    return (size + 15) & ~(size_t)15;
}

// The place of everything in the state. Returns the number of meshes whose vertices are replaced, at most
static uint32_t LayoutState(ClothSim* sim) {
    uint32_t meshes = 0;
    size_t size = 0;
    sim->osageAt = Reserve(&size, sim->recordCount * sizeof(OsageState));
    sim->rngAt = Reserve(&size, sizeof(uint32_t));
    sim->windAt = Reserve(&size, 2 * sizeof(float));
    sim->waveAt = Reserve(&size, 2 * sizeof(uint32_t));
    sim->resetAt = Reserve(&size, 4);
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        OsageRecord* record = &sim->records[r];
        if (record->original == NULL)
            continue;
        size = Align(size);
        record->outAt = Reserve(&size, 6 * record->vertexCount * sizeof(float));
        meshes++;
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        ClothPanel* panel = &sim->panels[p];
        uint32_t cells = panel->levels * panel->elems;
        size = Align(size);
        panel->lastAt = Reserve(&size, 2 * panel->vertexCount * sizeof(Vector3));
        panel->outAt = Reserve(&size, 6 * panel->vertexCount * sizeof(float));
        panel->twinOutAt = Reserve(&size, 6 * panel->twinCount * sizeof(float));
        panel->hitAt = Reserve(&size, cells);
        panel->groundedAt = Reserve(&size, cells);
        panel->flagsAt = Reserve(&size, 1);
        meshes += 2;
    }
    sim->stateSize = Align(size);
    return meshes;
}

static void AddReplaced(ClothSim* sim, int32_t node, uint32_t count, size_t at) {
    const float* vertices = STATE(sim, float, at);
    sim->replaced[sim->replacedCount++] = (MT5Mesh_Replaced) { (uint32_t)node, count, vertices, &vertices[count * 3] };
}

ClothSim* ClothSim_Create(const MT5_Model* model, const MT5Mesh* mesh, const char* body, int32_t variant, uint32_t seed) {
    if (model == NULL || mesh == NULL || body == NULL || mesh->nodeCount == 0)
        return NULL;
    ClothSim* sim = calloc(1, sizeof(ClothSim));
    if (sim == NULL)
        return NULL;
    sim->nodeCount = mesh->nodeCount;
    sim->hips = -1;
    sim->time = 1.0f;
    ClothChains_Setup(sim, model, mesh, body);
    ClothPanels_Setup(sim, model, mesh, body, variant);
    if (sim->recordCount == 0 && sim->panelCount == 0) {
        ClothSim_Free(sim);
        return NULL;
    }
    uint32_t meshes = LayoutState(sim);
    sim->state = calloc(1, sim->stateSize);
    sim->initial = malloc(sim->stateSize);
    sim->replaced = calloc(meshes + 1, sizeof(MT5Mesh_Replaced));
    if (sim->state == NULL || sim->initial == NULL || sim->replaced == NULL) {
        ClothSim_Free(sim);
        return NULL;
    }
    *STATE(sim, uint32_t, sim->rngAt) = seed;
    ClothChains_Start(sim);
    ClothPanels_Start(sim);
    for (uint32_t r = 0; r < sim->recordCount; r++) {
        const OsageRecord* record = &sim->records[r];
        if (record->original != NULL)
            AddReplaced(sim, record->node, record->vertexCount, record->outAt);
    }
    for (uint32_t p = 0; p < sim->panelCount; p++) {
        const ClothPanel* panel = &sim->panels[p];
        AddReplaced(sim, panel->node, panel->vertexCount, panel->outAt);
        if (panel->twin >= 0)
            AddReplaced(sim, panel->twin, panel->twinCount, panel->twinOutAt);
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

void ClothSim_SetFlags(ClothSim* sim, uint8_t set, uint8_t cleared) {
    sim->flags = (uint8_t)((sim->firstFlags & ~cleared) | set);
}

void ClothSim_SetHair(ClothSim* sim, float speed, const ClothSim_Hair* hair) {
    sim->time = speed > 1e-6f ? speed : 1.0f;
    sim->hair = *hair;
}

void ClothSim_Step(ClothSim* sim, const MT5Mesh* mesh, const Matrix* world, Matrix placement, float ground) {
    if (sim->recordCount > 0 && mesh->nodeCount == sim->nodeCount)
        ClothChains_Step(sim, mesh, world, placement, ground);
    if (sim->panelCount > 0)
        ClothPanels_Step(sim, world, placement, ground);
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
