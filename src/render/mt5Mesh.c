#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "formats/model/mt5.h"
#include "render/mt5Mesh.h"
#include "render/uploadQueue.h"

#define MT5MESH_ARM_SPREAD 12.0f // Degrees

// Rotation around Y of a node in degrees. The feet (0x12, 0x17) of the bodies are rotated (45, -90, 45), but a few
// models (SG*_L.chrm, BGA_L.chrm, bga_l.mt5) have 0xFFFF (almost 0) instead of 0xC000 (-90) and the feet point sideways
static float NodeRotationY(const MT5_Node* node) {
    uint32_t id = node->id & 0xFFFF;
    bool foot = id == 0x12 || id == 0x17;
    if (foot && node->rotation[1] > 359.99f && fabsf(node->rotation[0] - 45.0f) < 2.0f && fabsf(node->rotation[2] - 45.0f) < 2.0f)
        return -90.0f;
    return node->rotation[1];
}

// Scale, rotation around X, Y and Z, and translation, relative to the parent. spread rotates the node around the Y axis
// of the parent (see ArmSpread)
static Matrix NodeMatrix(const MT5_Node* node, float spread) {
    Matrix matrix = MatrixScale(node->scale[0], node->scale[1], node->scale[2]);
    matrix = MatrixMultiply(matrix, MatrixRotateX(node->rotation[0] * DEG2RAD));
    matrix = MatrixMultiply(matrix, MatrixRotateY(NodeRotationY(node) * DEG2RAD));
    matrix = MatrixMultiply(matrix, MatrixRotateZ(node->rotation[2] * DEG2RAD));
    matrix = MatrixMultiply(matrix, MatrixRotateY(spread * DEG2RAD));
    return MatrixMultiply(matrix, MatrixTranslate(node->position[0], node->position[1], node->position[2]));
}

// In the pose of the files the arms of the bodies hang close to the body and the sleeves go through it (the motions
// move them in the game). The upper arms (5 and 0xA, under the shoulders 4 and 9) are opened a few degrees around the
// front-back axis of the shoulders; their side is the sign of their Z position
static float ArmSpread(const MT5_Model* model, uint32_t node) {
    int32_t parent = model->nodes[node].parent;
    if (parent < 0)
        return 0.0f;
    uint32_t id = model->nodes[node].id & 0xFFFF;
    uint32_t parentID = model->nodes[parent].id & 0xFFFF;
    if ((id == 0x05 && parentID == 0x04) || (id == 0x0A && parentID == 0x09))
        return model->nodes[node].position[2] >= 0.0f ? MT5MESH_ARM_SPREAD : -MT5MESH_ARM_SPREAD;
    return 0.0f;
}

// A vertex of a node in the last pose that used it
typedef struct MT5Mesh_PoseVertex {
    Vector3     position;
    Vector3     normal;
    uint32_t    pose;       // MT5Mesh.poseCount, 0 for none
} MT5Mesh_PoseVertex;

static Vector3 TransformNormal(const float normal[3], Matrix normalMatrix) {
    Vector3 result = {
        normal[0] * normalMatrix.m0 + normal[1] * normalMatrix.m4 + normal[2] * normalMatrix.m8,
        normal[0] * normalMatrix.m1 + normal[1] * normalMatrix.m5 + normal[2] * normalMatrix.m9,
        normal[0] * normalMatrix.m2 + normal[1] * normalMatrix.m6 + normal[2] * normalMatrix.m10,
    };
    return Vector3Normalize(result);
}

// Node and vertex of a corner: negative indices point to the vertices of the parent mesh. For a part (a face or a hand)
// attached to a body, the negative indices of its root point to the mesh of a node of the body (external), which is the
// node nodeCount
static bool ResolveVertex(const MT5_Model* model, const MT5_Node* external, uint32_t node, int32_t vertex, uint32_t* outNode,
    uint32_t* outVertex) {
    uint32_t vertexCount = model->nodes[node].vertexCount;
    if (vertex < 0) {
        int32_t parent = MT5_ParentMeshNode(model, model->nodes[node].parent);
        if (parent < 0 && (external == NULL || model->nodes[node].parent >= 0))
            return false;
        node = parent >= 0 ? (uint32_t)parent : model->nodeCount;
        vertexCount = parent >= 0 ? model->nodes[node].vertexCount : external->vertexCount;
        vertex += (int32_t)vertexCount;
        if (vertex < 0)
            return false;
    }
    if ((uint32_t)vertex >= vertexCount)
        return false;
    *outNode = node;
    *outVertex = (uint32_t)vertex;
    return true;
}

static const MT5_Vertex* SourceVertex(const MT5_Model* model, const MT5_Node* external, uint32_t node, uint32_t vertex) {
    return node < model->nodeCount ? &model->nodes[node].vertices[vertex] : &external->vertices[vertex];
}

static bool IsDescendant(const MT5_Model* model, uint32_t node, uint32_t ancestor) {
    for (int32_t parent = model->nodes[node].parent; parent >= 0; parent = model->nodes[parent].parent) {
        if ((uint32_t)parent == ancestor)
            return true;
    }
    return false;
}

// Copy without mesh of a node of another branch that has one: the root of a branch of alternative meshes (e.g. the
// expressions of the face of a character), which are not placed on the node they replace. 0xFFFF isn't an ID but none:
// the nodes with it aren't copies of each other (e.g. the front of the motorbike BIKS520G and another part of it)
static bool IsAlternativeRoot(const MT5_Model* model, uint32_t node) {
    if (model->nodes[node].hasMesh || model->nodes[node].parent < 0 || (model->nodes[node].id & 0xFFFF) == 0xFFFF)
        return false;
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        if (model->nodes[i].id == model->nodes[node].id && model->nodes[i].hasMesh && !IsDescendant(model, i, node))
            return true;
    }
    return false;
}

// Many doors of the shops have a sign that shows OPEN or CLOSE: two sibling nodes with the same transform and almost
// the same bounding sphere (slightly different in some doors, e.g. DR02_019), 0xD with the OPEN side and 8 with the
// CLOSE side. Other models (the wheels of the cars, the bones of the bodies) also have the nodes 8 and 0xD, but in
// different places. The game moves the side that isn't shown 1000 units down
static bool IsCloseSign(const MT5_Model* model, uint32_t node) {
    const MT5_Node* close = &model->nodes[node];
    if ((close->id & 0xFFFF) != MT5MESH_CLOSE_SIGN || !close->hasMesh)
        return false;
    Vector3 closeCenter = { close->center[0], close->center[1], close->center[2] };
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        const MT5_Node* open = &model->nodes[i];
        Vector3 openCenter = { open->center[0], open->center[1], open->center[2] };
        if ((open->id & 0xFFFF) == MT5MESH_OPEN_SIGN && open->hasMesh && open->parent == close->parent &&
            memcmp(open->position, close->position, sizeof(open->position)) == 0 &&
            memcmp(open->rotation, close->rotation, sizeof(open->rotation)) == 0 &&
            memcmp(open->scale, close->scale, sizeof(open->scale)) == 0 &&
            Vector3Distance(openCenter, closeCenter) < 0.01f && fabsf(open->radius - close->radius) < 0.01f)
            return true;
    }
    return false;
}

// The nodes with 2 in the upper 16 bits of the ID (e.g. the cylinders of scene/01/dpiz/map01.mt5) have an untextured
// mesh that isn't shown in the game. Their children are shown (e.g. the root of BOLK5DAG.chrm has no mesh)
static bool IsInvisible(const MT5_Node* node) {
    return (node->id >> 16) == 2;
}

static bool IsTriangleValid(const MT5_Model* model, const MT5_Node* external, uint32_t node, const MT5_Triangle* triangle) {
    uint32_t owner, vertex;
    for (int c = 0; c < 3; c++) {
        if (!ResolveVertex(model, external, node, triangle->corners[c].vertex, &owner, &vertex))
            return false;
    }
    return true;
}

static MT5Mesh_Group* FindGroup(MT5Mesh* result, const MT5_Triangle* triangle, int32_t frame) {
    for (uint32_t i = 0; i < result->groupCount; i++) {
        const MT5Mesh_Group* group = &result->groups[i];
        if (group->texture == triangle->texture && group->listType == triangle->listType && group->uvFlags == triangle->uvFlags &&
            group->prelit == triangle->prelit && group->frame == frame)
            return &result->groups[i];
    }
    return NULL;
}

static bool AddGroup(MT5Mesh* result, const MT5_Triangle* triangle, int32_t frame) {
    MT5Mesh_Group* groups = realloc(result->groups, (result->groupCount + 1) * sizeof(MT5Mesh_Group));
    if (groups == NULL)
        return false;
    result->groups = groups;
    MT5Mesh_Group* group = &result->groups[result->groupCount++];
    memset(group, 0, sizeof(MT5Mesh_Group));
    group->texture = triangle->texture;
    group->listType = triangle->listType;
    group->uvFlags = triangle->uvFlags;
    group->prelit = triangle->prelit;
    group->frame = frame;
    return true;
}

static void AddCorner(MT5Mesh_Group* group, uint32_t index, const MT5_Corner* corner, uint32_t node, uint32_t vertex,
    uint32_t owner, const MT5_Vertex* source, Vector3 position, Vector3 normal) {
    Mesh* mesh = &group->mesh;
    memcpy(&mesh->vertices[index * 3], &position, sizeof(Vector3));
    memcpy(&mesh->normals[index * 3], &normal, sizeof(Vector3));
    group->nodes[index] = (uint16_t)node;
    group->sources[index] = (uint16_t)vertex;
    group->owners[index] = (uint16_t)owner;
    memcpy(&group->positions[index * 3], source->position, 3 * sizeof(float));
    memcpy(&group->normals[index * 3], source->normal, 3 * sizeof(float));
    mesh->texcoords[index * 2] = corner->u;
    mesh->texcoords[index * 2 + 1] = 1.0f - corner->v; // The rows of the decoded PVR textures are bottom to top
    mesh->colors[index * 4] = (corner->color >> 16) & 0xFF;
    mesh->colors[index * 4 + 1] = (corner->color >> 8) & 0xFF;
    mesh->colors[index * 4 + 2] = corner->color & 0xFF;
    mesh->colors[index * 4 + 3] = (corner->color >> 24) & 0xFF;
}

static bool HasNegativeIndices(const MT5_Node* node) {
    for (uint32_t t = 0; t < node->triangleCount; t++) {
        for (int c = 0; c < 3; c++) {
            if (node->triangles[t].corners[c].vertex < 0)
                return true;
        }
    }
    return false;
}

// The faces (_F) and hands (_TL, _TR) of the characters are separate models that replace the head (0xFFBD) or a hand
// (0xFFBE, 0xFFBF) of the body: their root has a mesh with negative vertex indices, which point to the mesh of the
// parent of that node in the body, and their vertices are in the space of that node. They are rotated as that node in
// the pose of the bodies, identified by the ID of the root: 3 for the faces, the lower arm (5-7, 0xA-0xC) for the hands.
// Returns false (and the identity) if the model is not a face or a hand
static bool PartMatrix(const MT5_Model* model, Matrix* matrix) {
    *matrix = MatrixIdentity();
    if (model->nodeCount == 0 || !model->nodes[0].hasMesh || !HasNegativeIndices(&model->nodes[0]))
        return false;
    switch (model->nodes[0].id & 0xFFFF) {
    case 0x03: // X -> -Z, Y -> -X, Z -> Y
        *matrix = (Matrix) { 0, -1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, 0, 0, 0, 1 };
        return true;
    case 0x05: case 0x06: case 0x07:
    case 0x0A: case 0x0B: case 0x0C: // X -> -Y, Y -> -Z, Z -> X
        *matrix = (Matrix) { 0, 0, 1, 0, -1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 1 };
        return true;
    default:
        return false;
    }
}

// First node with the given ID (lowest 16 bits) whose parent has the given ID, or any parent if parentID is UINT32_MAX.
// Returns -1 if there is none
static int32_t FindNode(const MT5_Model* model, uint32_t id, uint32_t parentID) {
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        int32_t parent = model->nodes[i].parent;
        if ((model->nodes[i].id & 0xFFFF) == id &&
            (parentID == UINT32_MAX || (parent >= 0 && (model->nodes[parent].id & 0xFFFF) == parentID)))
            return (int32_t)i;
    }
    return -1;
}

// Head of the body of a character: the node 0xFFBD, or in some old models (e.g. KOB_L.chrm) the node 3 under the node 1
// if the model has the shoulders and upper arms (4 -> 5, 9 -> 0xA). Returns -1 if the model is not a body (items,
// objects)
static int32_t FindHead(const MT5_Model* model) {
    int32_t head = FindNode(model, 0xFFBD, UINT32_MAX);
    if (head < 0 && FindNode(model, 0x05, 0x04) >= 0 && FindNode(model, 0x0A, 0x09) >= 0)
        head = FindNode(model, 0x03, 0x01);
    return head;
}

// The face looks to the X axis of the head: -Z in most bodies, +Z in a few whose root is rotated (e.g. OGM_L.chrm). The
// faces and hands are rotated to look to -Z, and the rest of the models look to +Z
static Vector3 FrontDirection(const MT5_Model* model, const Matrix* world, bool part) {
    if (part)
        return (Vector3) { 0.0f, 0.0f, -1.0f };
    int32_t head = FindHead(model);
    if (head < 0)
        return (Vector3) { 0.0f, 0.0f, 1.0f };
    Vector3 front = { world[head].m0, 0.0f, world[head].m2 }; // X axis on the ground
    return Vector3Length(front) > 0.1f ? Vector3Normalize(front) : (Vector3) { 0.0f, 0.0f, -1.0f };
}

static bool IsLeaf(const MT5_Model* model, uint32_t node) {
    return node + 1 >= model->nodeCount || model->nodes[node + 1].parent != (int32_t)node; // Depth first order
}

// Some models are animations made of frames (e.g. the birds of model/object, bf60200g.mt5, or the flame bfa0101g.mt5):
// a node without mesh with 3 or more children that are the frames, leaf nodes with a mesh, the same transform and
// overlapping bounding spheres. Sets the frame of those nodes (-1 for the rest) and returns the number of frames
static uint32_t FindFrames(const MT5_Model* model, int32_t* nodeFrame) {
    for (uint32_t i = 0; i < model->nodeCount; i++)
        nodeFrame[i] = -1;

    for (uint32_t p = 0; p < model->nodeCount; p++) {
        if (model->nodes[p].hasMesh)
            continue;
        uint32_t count = 0, first = 0;
        bool frames = true;
        float maxRadius = 0.0f;
        for (uint32_t i = p + 1; i < model->nodeCount && frames; i++) {
            const MT5_Node* node = &model->nodes[i];
            if (node->parent != (int32_t)p)
                continue;
            if (count++ == 0)
                first = i;
            const MT5_Node* other = &model->nodes[first];
            frames = node->hasMesh && IsLeaf(model, i) &&
                memcmp(node->position, other->position, sizeof(node->position)) == 0 &&
                memcmp(node->rotation, other->rotation, sizeof(node->rotation)) == 0 &&
                memcmp(node->scale, other->scale, sizeof(node->scale)) == 0;
            maxRadius = fmaxf(maxRadius, node->radius);
        }
        if (!frames || count < 3)
            continue;

        // The frames overlap; the parts of an object are next to each other
        for (uint32_t i = p + 1; i < model->nodeCount && frames; i++) {
            for (uint32_t j = i + 1; j < model->nodeCount && frames && model->nodes[i].parent == (int32_t)p; j++) {
                if (model->nodes[j].parent == (int32_t)p) {
                    Vector3 a = { model->nodes[i].center[0], model->nodes[i].center[1], model->nodes[i].center[2] };
                    Vector3 b = { model->nodes[j].center[0], model->nodes[j].center[1], model->nodes[j].center[2] };
                    frames = Vector3Distance(a, b) <= maxRadius;
                }
            }
        }
        if (!frames)
            continue;

        uint32_t frame = 0;
        for (uint32_t i = p + 1; i < model->nodeCount; i++) {
            if (model->nodes[i].parent == (int32_t)p)
                nodeFrame[i] = (int32_t)frame++;
        }
        return count;
    }
    return 0;
}

bool MT5Mesh_BuildPart(const MT5_Model* model, const MT5_Node* external, MT5Mesh* result) {
    // One more matrix for the node of the body of a part
    Matrix* world = malloc((model->nodeCount + 1) * 2 * sizeof(Matrix) + model->nodeCount * (sizeof(int32_t) + sizeof(bool)));
    if (world == NULL)
        return false;
    Matrix* normalMatrix = world + model->nodeCount + 1;
    int32_t* nodeFrame = (int32_t*)(normalMatrix + model->nodeCount + 1);
    bool* hidden = (bool*)(nodeFrame + model->nodeCount);
    result->frameCount = FindFrames(model, nodeFrame);
    Matrix part;
    bool isPart = PartMatrix(model, &part);
    bool body = FindHead(model) >= 0;
    // The nodes are in depth first order, the parents are before their children
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        int32_t parent = model->nodes[i].parent;
        Matrix local = NodeMatrix(&model->nodes[i], body ? ArmSpread(model, i) : 0.0f);
        world[i] = parent >= 0 ? MatrixMultiply(local, world[parent]) : MatrixMultiply(local, part);
        normalMatrix[i] = MatrixTranspose(MatrixInvert(world[i]));
        hidden[i] = IsAlternativeRoot(model, i) || (parent >= 0 && hidden[parent]);
    }
    // The node of the body of a part is placed as the part in the file
    result->external = external != NULL && model->nodeCount > 0;
    world[model->nodeCount] = model->nodeCount > 0 ? world[0] : MatrixIdentity();
    normalMatrix[model->nodeCount] = model->nodeCount > 0 ? normalMatrix[0] : MatrixIdentity();
    // The two sides of the signs, in the frames of the models that have none: the OPEN side and its siblings with the ID
    // 0xD in the frame 0, the CLOSE side in the frame 1. In the models with frames, only the OPEN side is shown
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        if (!IsCloseSign(model, i))
            continue;
        if (result->frameCount > 0) {
            hidden[i] = true;
            continue;
        }
        result->sign = true;
        nodeFrame[i] = MT5MESH_FRAME_CLOSE;
        for (uint32_t j = 0; j < model->nodeCount; j++) {
            if ((model->nodes[j].id & 0xFFFF) == MT5MESH_OPEN_SIGN && model->nodes[j].parent == model->nodes[i].parent)
                nodeFrame[j] = MT5MESH_FRAME_OPEN;
        }
    }
    // The invisible nodes don't hide their children, they are marked after the children inherit hidden
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        hidden[i] = hidden[i] || IsInvisible(&model->nodes[i]);
        if (hidden[i] && model->nodes[i].hasMesh)
            result->hiddenNodes++;
    }
    result->front = FrontDirection(model, world, isPart);

    // Count the triangles of each group
    for (uint32_t n = 0; n < model->nodeCount; n++) {
        const MT5_Node* node = &model->nodes[n];
        if (hidden[n])
            continue;
        for (uint32_t t = 0; t < node->triangleCount; t++) {
            const MT5_Triangle* triangle = &node->triangles[t];
            if (!IsTriangleValid(model, external, n, triangle)) {
                result->skippedTriangles++;
                continue;
            }
            MT5Mesh_Group* group = FindGroup(result, triangle, nodeFrame[n]);
            if (group == NULL) {
                if (!AddGroup(result, triangle, nodeFrame[n])) {
                    free(world);
                    return false;
                }
                group = &result->groups[result->groupCount - 1];
            }
            group->triangleCount++;
            result->triangleCount++;
        }
    }

    for (uint32_t i = 0; i < result->groupCount; i++) {
        Mesh* mesh = &result->groups[i].mesh;
        mesh->triangleCount = (int)result->groups[i].triangleCount;
        mesh->vertexCount = mesh->triangleCount * 3;
        mesh->vertices = MemAlloc(mesh->vertexCount * 3 * sizeof(float));
        mesh->normals = MemAlloc(mesh->vertexCount * 3 * sizeof(float));
        mesh->texcoords = MemAlloc(mesh->vertexCount * 2 * sizeof(float));
        mesh->colors = MemAlloc(mesh->vertexCount * 4);
        result->groups[i].nodes = malloc((mesh->vertexCount + 1) * sizeof(uint16_t));
        result->groups[i].positions = malloc((mesh->vertexCount + 1) * 3 * sizeof(float));
        result->groups[i].normals = malloc((mesh->vertexCount + 1) * 3 * sizeof(float));
        result->groups[i].sources = malloc((mesh->vertexCount + 1) * sizeof(uint16_t));
        result->groups[i].owners = malloc((mesh->vertexCount + 1) * sizeof(uint16_t));
        if (mesh->vertices == NULL || mesh->normals == NULL || mesh->texcoords == NULL || mesh->colors == NULL ||
            result->groups[i].nodes == NULL || result->groups[i].positions == NULL || result->groups[i].normals == NULL ||
            result->groups[i].sources == NULL || result->groups[i].owners == NULL) {
            free(world);
            return false;
        }
        // The translucent triangles are drawn through indices, which are sorted from back to front when the camera moves
        // (MT5Render_DrawTranslucent) without moving the vertices; those of 16 bits reach 65536 vertices
        if (result->groups[i].listType == MT5_LIST_TRANSLUCENT && mesh->vertexCount <= 65536) {
            mesh->indices = MemAlloc(mesh->vertexCount * sizeof(unsigned short));
            if (mesh->indices == NULL) {
                free(world);
                return false;
            }
            for (int v = 0; v < mesh->vertexCount; v++)
                mesh->indices[v] = (unsigned short)v;
        }
    }

    Vector3 min = { INFINITY, INFINITY, INFINITY };
    Vector3 max = { -INFINITY, -INFINITY, -INFINITY };
    for (uint32_t n = 0; n < model->nodeCount; n++) {
        const MT5_Node* node = &model->nodes[n];
        if (hidden[n])
            continue;
        for (uint32_t t = 0; t < node->triangleCount; t++) {
            const MT5_Triangle* triangle = &node->triangles[t];
            if (!IsTriangleValid(model, external, n, triangle))
                continue;
            MT5Mesh_Group* group = FindGroup(result, triangle, nodeFrame[n]);
            // A mirrored transform (negative scale) changes the winding
            bool mirrored = MatrixDeterminant(world[n]) < 0.0f;
            for (int c = 0; c < 3; c++) {
                uint32_t owner, vertex;
                ResolveVertex(model, external, n, triangle->corners[c].vertex, &owner, &vertex);
                const MT5_Vertex* source = SourceVertex(model, external, owner, vertex);
                Vector3 position = Vector3Transform((Vector3) { source->position[0], source->position[1], source->position[2] }, world[owner]);
                Vector3 normal = TransformNormal(source->normal, normalMatrix[owner]);
                int index = mirrored && c > 0 ? 3 - c : c;
                AddCorner(group, group->filled * 3 + index, &triangle->corners[c], owner, vertex, n, source, position, normal);
                min = Vector3Min(min, position);
                max = Vector3Max(max, position);
            }
            group->filled++;
        }
    }
    result->nodeCount = model->nodeCount;
    result->nodes = malloc((model->nodeCount + 1) * sizeof(MT5Mesh_Node));
    result->pose = malloc((model->nodeCount + 2) * sizeof(Matrix));
    if (result->nodes == NULL || result->pose == NULL) {
        free(world);
        return false;
    }
    for (uint32_t i = 0; i < model->nodeCount; i++) {
        const MT5_Node* node = &model->nodes[i];
        result->nodes[i] = (MT5Mesh_Node) { node->parent, node->id, { node->position[0], node->position[1], node->position[2] },
            { node->rotation[0], NodeRotationY(node), node->rotation[2] }, { node->scale[0], node->scale[1], node->scale[2] } };
    }
    memcpy(result->pose, world, (model->nodeCount + 1) * sizeof(Matrix));
    free(world);

    for (uint32_t i = 0; i < result->groupCount; i++)
        UploadQueue_Mesh(&result->groups[i].mesh);

    if (result->triangleCount > 0) {
        result->center = Vector3Scale(Vector3Add(min, max), 0.5f);
        result->radius = Vector3Distance(min, max) * 0.5f;
    }
    if (result->radius <= 0.0f)
        result->radius = 1.0f;
    return true;
}

// Also from a thread without the window if the mesh wasn't uploaded
static void FreeMesh(Mesh* mesh) {
    if (mesh->vaoId != 0 || mesh->vboId != NULL) {
        UnloadMesh(*mesh);
        return;
    }
    UploadQueue_ForgetMesh(mesh);
    MemFree(mesh->vertices);
    MemFree(mesh->texcoords);
    MemFree(mesh->normals);
    MemFree(mesh->colors);
    MemFree(mesh->indices);
}

void MT5Mesh_Free(MT5Mesh* meshes) {
    for (uint32_t i = 0; i < meshes->groupCount; i++) {
        FreeMesh(&meshes->groups[i].mesh);
        free(meshes->groups[i].nodes);
        free(meshes->groups[i].positions);
        free(meshes->groups[i].normals);
        free(meshes->groups[i].sources);
        free(meshes->groups[i].owners);
    }
    free(meshes->groups);
    free(meshes->nodes);
    free(meshes->pose);
    free(meshes->firstVertices);
    free(meshes->poseVertices);
    memset(meshes, 0, sizeof(*meshes));
}

Matrix MT5Mesh_NodeMatrix(const MT5Mesh_Node* node) {
    Matrix matrix = MatrixScale(node->scale.x, node->scale.y, node->scale.z);
    matrix = MatrixMultiply(matrix, MatrixRotateX(node->rotation.x * DEG2RAD));
    matrix = MatrixMultiply(matrix, MatrixRotateY(node->rotation.y * DEG2RAD));
    matrix = MatrixMultiply(matrix, MatrixRotateZ(node->rotation.z * DEG2RAD));
    return MatrixMultiply(matrix, MatrixTranslate(node->position.x, node->position.y, node->position.z));
}

int32_t MT5Mesh_FindNode(const MT5Mesh* mesh, uint32_t id, uint32_t parentID) {
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        int32_t parent = mesh->nodes[i].parent;
        if ((mesh->nodes[i].id & 0xFFFF) == id &&
            (parentID == MT5MESH_ANY_PARENT || (parent >= 0 && (mesh->nodes[parent].id & 0xFFFF) == parentID)))
            return (int32_t)i;
    }
    return -1;
}

bool MT5Mesh_Build(const MT5_Model* model, MT5Mesh* result) {
    return MT5Mesh_BuildPart(model, NULL, result);
}

void MT5Mesh_Pose(MT5Mesh* meshes, const Matrix* world) {
    if (world == NULL && !meshes->posed)
        return;
    MT5Mesh_PoseWith(meshes, world, NULL);
}

// Allocates the vertices of the poses, the first time that the meshes are posed. Returns false on a memory error
static bool CreatePoseVertices(MT5Mesh* meshes) {
    if (meshes->poseVertices != NULL)
        return true;
    uint32_t nodeCount = meshes->nodeCount + 1; // With the external one
    uint32_t* first = calloc(nodeCount + 1, sizeof(uint32_t));
    if (first == NULL)
        return false;
    // The number of vertices used of each node, then their sum
    for (uint32_t g = 0; g < meshes->groupCount; g++) {
        const MT5Mesh_Group* group = &meshes->groups[g];
        for (int v = 0; v < group->mesh.vertexCount; v++) {
            uint32_t* count = &first[group->nodes[v] + 1];
            *count = group->sources[v] >= *count ? group->sources[v] + 1u : *count;
        }
    }
    for (uint32_t n = 0; n < nodeCount; n++)
        first[n + 1] += first[n];
    meshes->poseVertices = calloc(first[nodeCount] + 1, sizeof(MT5Mesh_PoseVertex));
    if (meshes->poseVertices == NULL) {
        free(first);
        return false;
    }
    meshes->firstVertices = first;
    meshes->poseCount = 0;
    return true;
}

// The vertex of a corner in the pose given by the matrices of its node
static void PoseVertex(const MT5Mesh_Group* group, int v, const Matrix* world, const Matrix* normalMatrix,
    const MT5Mesh_PoseOptions* options, MT5Mesh_PoseVertex* result) {
    uint32_t node = group->nodes[v], source = group->sources[v];
    const float* p = &group->positions[v * 3];
    const float* n = &group->normals[v * 3];
    float moved[3];
    if (options != NULL && options->offsets != NULL && node == options->node && source < options->offsetCount) {
        const float* offset = &options->offsets[source * 3];
        for (int c = 0; c < 3; c++)
            moved[c] = p[c] + offset[c];
        p = moved;
    }
    for (uint32_t r = 0; options != NULL && options->replaced != NULL && r < options->replacedCount; r++) {
        const MT5Mesh_Replaced* replaced = &options->replaced[r];
        if (replaced->node == node && source < replaced->count) {
            p = &replaced->positions[source * 3];
            n = &replaced->normals[source * 3];
            break;
        }
    }
    const Matrix* m = &world[node];
    result->position = (Vector3) {
        m->m0 * p[0] + m->m4 * p[1] + m->m8 * p[2] + m->m12,
        m->m1 * p[0] + m->m5 * p[1] + m->m9 * p[2] + m->m13,
        m->m2 * p[0] + m->m6 * p[1] + m->m10 * p[2] + m->m14
    };
    m = &normalMatrix[node];
    float x = n[0] * m->m0 + n[1] * m->m4 + n[2] * m->m8;
    float y = n[0] * m->m1 + n[1] * m->m5 + n[2] * m->m9;
    float z = n[0] * m->m2 + n[1] * m->m6 + n[2] * m->m10;
    float length = sqrtf(x * x + y * y + z * z);
    float scale = length != 0.0f ? 1.0f / length : 1.0f;
    result->normal = (Vector3) { x * scale, y * scale, z * scale };
}

void MT5Mesh_PoseWith(MT5Mesh* meshes, const Matrix* world, const MT5Mesh_PoseOptions* options) {
    if (world == NULL)
        world = meshes->pose;
    uint32_t matrixCount = meshes->nodeCount + (meshes->external ? 1 : 0);
    Matrix* normalMatrix = malloc((matrixCount + 1) * sizeof(Matrix));
    if (normalMatrix == NULL || !CreatePoseVertices(meshes)) {
        free(normalMatrix);
        return;
    }
    meshes->posed = world != meshes->pose || options != NULL;
    for (uint32_t i = 0; i < matrixCount; i++)
        normalMatrix[i] = MatrixTranspose(MatrixInvert(world[i]));
    uint32_t pose = ++meshes->poseCount;
    const bool* hiddenNodes = options != NULL ? options->hiddenNodes : NULL;
    for (uint32_t g = 0; g < meshes->groupCount; g++) {
        MT5Mesh_Group* group = &meshes->groups[g];
        Mesh* mesh = &group->mesh;
        Vector3* positions = (Vector3*)mesh->vertices;
        Vector3* normals = (Vector3*)mesh->normals;
        for (int v = 0; v < mesh->vertexCount; v++) {
            // The triangles of a hidden node collapse to a point
            uint32_t owner = group->owners[v];
            if (hiddenNodes != NULL && owner < meshes->nodeCount && hiddenNodes[owner]) {
                positions[v] = (Vector3) { world[owner].m12, world[owner].m13, world[owner].m14 };
                continue;
            }
            MT5Mesh_PoseVertex* vertex = &meshes->poseVertices[meshes->firstVertices[group->nodes[v]] + group->sources[v]];
            if (vertex->pose != pose) {
                PoseVertex(group, v, world, normalMatrix, options, vertex);
                vertex->pose = pose;
            }
            positions[v] = vertex->position;
            normals[v] = vertex->normal;
        }
        // Uploaded later, in this pose (uploadQueue.h)
        if (mesh->vboId == NULL)
            continue;
        UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, mesh->vertices, mesh->vertexCount * 3 * sizeof(float), 0);
        UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, mesh->normals, mesh->vertexCount * 3 * sizeof(float), 0);
    }
    free(normalMatrix);
}
