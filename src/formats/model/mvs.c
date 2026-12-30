#include <stdlib.h>
#include <string.h>
#include "core/growArray.h"
#include "core/log.h"
#include "formats/model/mvs.h"

#define MVS_MAX_DEPTH   64

typedef struct {
    char        magic[4];
    uint32_t    unknown;
    uint32_t    root;       // Offset of the first part
} MVS_Header;

typedef struct {
    uint16_t    node;
    uint16_t    pad;
    uint32_t    child;      // Offsets of other parts, 0 for none
    uint32_t    sibling;
    uint32_t    vertices;
    uint32_t    normals;
    uint32_t    placedVertices;     // Copies in the space of the camera that the game fills
    uint32_t    edges;
    uint32_t    triangles;
    uint16_t    vertexCount;
    uint16_t    edgeCount;
    uint16_t    triangleCount;
    uint16_t    pad2;
} MVS_FilePart;

typedef struct {
    float       normal[3];
    uint16_t    vertices[3];
    uint16_t    edges[3];
} MVS_FileTriangle;

static bool InFile(size_t size, uint32_t offset, size_t length) {
    return offset % 4 == 0 && offset <= size && length <= size - offset;
}

// The normal of the file tells which side is out: the order of the vertices is turned to go counter-clockwise around it
static void Orient(const float* vertices, const float normal[3], MVS_Triangle* triangle) {
    const float* p[3];
    for (int i = 0; i < 3; i++)
        p[i] = vertices + 3 * triangle->vertices[i];
    float a[3], b[3], dot = 0.0f;
    for (int i = 0; i < 3; i++) {
        a[i] = p[1][i] - p[0][i];
        b[i] = p[2][i] - p[0][i];
    }
    for (int i = 0; i < 3; i++)
        dot += normal[i] * (a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3]);
    if (dot >= 0.0f)
        return;
    uint16_t vertex = triangle->vertices[1], edge = triangle->edges[0];
    triangle->vertices[1] = triangle->vertices[2];
    triangle->vertices[2] = vertex;
    triangle->edges[0] = triangle->edges[2];
    triangle->edges[2] = edge;
}

// The index of the edge of the file between two vertices
static bool FindEdge(const uint16_t* edges, uint32_t count, uint16_t a, uint16_t b, uint16_t* edge) {
    for (uint32_t e = 0; e < count; e++) {
        if ((edges[2 * e] == a && edges[2 * e + 1] == b) || (edges[2 * e] == b && edges[2 * e + 1] == a)) {
            *edge = (uint16_t)e;
            return true;
        }
    }
    return false;
}

static bool ReadPart(const uint8_t* data, size_t size, const MVS_FilePart* file, MVS_Volume* volume) {
    if (!InFile(size, file->vertices, file->vertexCount * 3 * sizeof(float)) ||
        !InFile(size, file->edges, file->edgeCount * 2 * sizeof(uint16_t)) ||
        !InFile(size, file->triangles, file->triangleCount * sizeof(MVS_FileTriangle)))
        return false;
    MVS_Part part = { .node = file->node, .vertexCount = file->vertexCount, .edgeCount = file->edgeCount };
    if (!GROWARRAY_PUSH(volume->parts, volume->partCount, 16, part))
        return false;
    MVS_Part* added = &volume->parts[volume->partCount - 1];
    added->vertices = malloc(((size_t)file->vertexCount * 3 + 1) * sizeof(float));
    added->triangles = malloc(((size_t)file->triangleCount + 1) * sizeof(MVS_Triangle));
    if (added->vertices == NULL || added->triangles == NULL)
        return false;
    memcpy(added->vertices, data + file->vertices, (size_t)file->vertexCount * 3 * sizeof(float));
    const uint16_t* edges = (const uint16_t*)(data + file->edges);
    for (uint32_t t = 0; t < file->triangleCount; t++) {
        MVS_FileTriangle source;
        memcpy(&source, data + file->triangles + t * sizeof(source), sizeof(source));
        MVS_Triangle triangle;
        memcpy(triangle.vertices, source.vertices, sizeof(triangle.vertices));
        // Those of the file aren't in the order of the vertices
        for (int i = 0; i < 3; i++) {
            if (triangle.vertices[i] >= file->vertexCount ||
                !FindEdge(edges, file->edgeCount, source.vertices[i], source.vertices[(i + 1) % 3], &triangle.edges[i]))
                return false;
        }
        Orient(added->vertices, source.normal, &triangle);
        added->triangles[added->triangleCount++] = triangle;
    }
    return true;
}

static bool ReadParts(const uint8_t* data, size_t size, uint32_t offset, uint32_t depth, MVS_Volume* volume) {
    while (offset != 0) {
        // The parts can't be more than fit in the file: a loop of siblings ends
        if (depth > MVS_MAX_DEPTH || !InFile(size, offset, sizeof(MVS_FilePart)) || volume->partCount > size / sizeof(MVS_FilePart))
            return false;
        MVS_FilePart part;
        memcpy(&part, data + offset, sizeof(part));
        if (!ReadPart(data, size, &part, volume) || !ReadParts(data, size, part.child, depth + 1, volume))
            return false;
        offset = part.sibling;
    }
    return true;
}

bool MVS_LoadFromMemory(const uint8_t* data, size_t size, const char* name, MVS_Volume* volume) {
    *volume = (MVS_Volume) { 0 };
    const MVS_Header* header = (const MVS_Header*)data;
    if (size < sizeof(MVS_Header) || memcmp(header->magic, "MVSD", 4) != 0 ||
        !ReadParts(data, size, header->root, 0, volume) || volume->partCount == 0) {
        Log_Error("[MVS_LoadFromMemory]: Invalid shadow volume %s\n", name);
        MVS_Free(volume);
        return false;
    }
    return true;
}

void MVS_Free(MVS_Volume* volume) {
    for (uint32_t i = 0; i < volume->partCount; i++) {
        free(volume->parts[i].vertices);
        free(volume->parts[i].triangles);
    }
    free(volume->parts);
    *volume = (MVS_Volume) { 0 };
}
