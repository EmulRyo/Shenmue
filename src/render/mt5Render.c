#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/path.h"
#include "formats/archive/ipac.h"
#include "formats/model/mt5.h"
#include "render/mt5Mesh.h"
#include "render/mt5Render.h"
#include "render/sceneBuffer.h"
#include "render/shadowRender.h"

typedef struct {
    float       depth;
    uint32_t    index;  // Of the triangle or the instance
} MT5Render_SortEntry;

// Default raylib attributes, the light, and the fog at the depth from the camera, the W of the clip position
// (render/fog.h). An instance with lights (lit) is lit by vertex as in the game (code at 0x0C1F3AA0 in 1ST_READ.BIN PAL),
// so a big triangle with its corners out of the range of a light stays dark (e.g. the containers of scene/03/mfbt): the
// ambient color, a directional light and the point lights, each one by the cosine of its angle with the normal, fully up
// to its full range, then as (full range / distance)^8 up to its range, where it ends; the sum saturates at 1. The
// triangles with vertex colors (prelit) aren't lit by the lights
static const char* g_vertexShader =
    "#version 330\n"
    "#define LIGHTS 128\n"
    "in vec3 vertexPosition;\n"
    "in vec2 vertexTexCoord;\n"
    "in vec3 vertexNormal;\n"
    "in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "uniform mat4 matModel;\n"
    "uniform mat4 matNormal;\n"
    "uniform int lit;\n"
    "uniform int prelit;\n"
    "uniform vec3 ambient;\n"
    "uniform int lightCount;\n"
    "uniform vec3 lightPosition[LIGHTS];\n"
    "uniform vec3 lightColor[LIGHTS];\n"
    "uniform vec2 lightRange[LIGHTS];\n"
    "uniform vec4 lightCone[LIGHTS];\n"   // The direction and the cosine of the border, -2 for the point lights
    "uniform vec3 sunDirection;\n"
    "uniform vec3 sunColor;\n"
    "uniform vec3 characterDirection;\n"
    "uniform vec3 characterColor;\n"
    "out vec2 fragTexCoord;\n"
    "out vec3 fragNormal;\n"
    "out vec4 fragColor;\n"
    "out vec3 fragLight;\n"
    "out float fragFog;\n"
    FOG_GLSL_VERTEX
    "void main() {\n"
    "    fragTexCoord = vertexTexCoord;\n"
    "    fragNormal = (matNormal * vec4(vertexNormal, 0.0)).xyz;\n"
    "    fragColor = vertexColor;\n"
    "    fragLight = vec3(1.0);\n"
    "    if (lit == 1 && prelit == 0) {\n"
    "        vec3 position = (matModel * vec4(vertexPosition, 1.0)).xyz;\n"
    "        vec3 normal = length(fragNormal) > 0.0 ? normalize(fragNormal) : vec3(0.0);\n"
    "        vec3 light = sunColor * max(dot(normal, -sunDirection), 0.0) +\n"
    "            characterColor * max(dot(normal, -characterDirection), 0.0);\n"
    "        for (int i = 0; i < lightCount; i++) {\n"
    "            vec3 toLight = lightPosition[i] - position;\n"
    "            float distance = max(length(toLight), 0.001);\n"
    "            float reach = distance < lightRange[i].y ? min(pow(lightRange[i].x / distance, 8.0), 1.0) : 0.0;\n"
    "            if (lightCone[i].w > -1.5)\n"
    "                reach *= max(dot(lightCone[i].xyz, -toLight / distance) - lightCone[i].w, 0.0) / max(1.0 - lightCone[i].w, 0.0001);\n"
    "            light += lightColor[i] * reach * max(dot(normal, toLight / distance), 0.0);\n"
    "        }\n"
    // Some lights take light away, but not from the ambient light (0x0C1F3AA0)
    "        fragLight = min(ambient + clamp(light, 0.0, 1.0), vec3(1.0));\n"
    "    }\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "    fragFog = fogPart(gl_Position.w);\n"
    "}\n";

// mode: 0 opaque (alpha ignored), 1 punch-through (alpha test), 2 opaque pixels of translucent polygons, 3 the rest of
// the pixels of translucent polygons (alpha blending), see MT5Render_DrawOpaque and MT5Render_DrawTranslucent; and for
// a faded instance (MT5Render_Instance.fade), with the opacity of the instance: 4 opaque, 5 punch-through, 6 translucent.
// Lit from the camera, with both faces lit for when the back faces are drawn; or, for an instance with lights (lit), by
// the light of the vertices. Then the fog
static const char* g_fragmentShader =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "in vec3 fragNormal;\n"
    "in vec4 fragColor;\n"
    "in vec3 fragLight;\n"
    "in float fragFog;\n"
    "uniform sampler2D texture0;\n"
    "uniform vec4 colDiffuse;\n"
    "uniform vec3 lightDir;\n"
    "uniform int mode;\n"
    "uniform float opacity;\n"
    "uniform int lit;\n"
    FOG_GLSL_FRAGMENT
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec4 color = texture(texture0, fragTexCoord) * fragColor * colDiffuse;\n"
    "    if ((mode == 1 && color.a < 0.5) || (mode == 2 && color.a < 0.99) ||\n"
    "        (mode == 3 && (color.a >= 0.99 || color.a < 0.004)) || (mode == 5 && color.a < 0.5) ||\n"
    "        (mode == 6 && color.a < 0.004)) discard;\n"
    "    vec3 light = lit == 1 ? fragLight : vec3(0.45 + 0.55 * abs(dot(normalize(fragNormal), lightDir)));\n"
    "    float alpha = mode == 0 ? 1.0 : mode == 4 || mode == 5 ? opacity : mode == 6 ? color.a * opacity : color.a;\n"
    "    finalColor = vec4(fogged(color.rgb * light, fragFog), alpha);\n"
    "}\n";

// The shaders freed, for the next ones: compiling one takes longer than a frame
#define SPARE_SHADERS 4
static Shader g_spares[SPARE_SHADERS];
static int g_spareCount;

void MT5Render_Init(MT5Render* render) {
    render->shader = g_spareCount > 0 ? g_spares[--g_spareCount] : LoadShaderFromMemory(g_vertexShader, g_fragmentShader);
    render->lightDirLoc = GetShaderLocation(render->shader, "lightDir");
    render->modeLoc = GetShaderLocation(render->shader, "mode");
    render->opacityLoc = GetShaderLocation(render->shader, "opacity");
    render->litLoc = GetShaderLocation(render->shader, "lit");
    render->prelitLoc = GetShaderLocation(render->shader, "prelit");
    render->ambientLoc = GetShaderLocation(render->shader, "ambient");
    render->lightCountLoc = GetShaderLocation(render->shader, "lightCount");
    render->lightPositionLoc = GetShaderLocation(render->shader, "lightPosition");
    render->lightColorLoc = GetShaderLocation(render->shader, "lightColor");
    render->lightRangeLoc = GetShaderLocation(render->shader, "lightRange");
    render->lightConeLoc = GetShaderLocation(render->shader, "lightCone");
    render->sunDirectionLoc = GetShaderLocation(render->shader, "sunDirection");
    render->sunColorLoc = GetShaderLocation(render->shader, "sunColor");
    render->characterDirectionLoc = GetShaderLocation(render->shader, "characterDirection");
    render->characterColorLoc = GetShaderLocation(render->shader, "characterColor");
    render->fogLoc = GetShaderLocation(render->shader, "fog");
    render->fogColorLoc = GetShaderLocation(render->shader, "fogColor");
    render->material = LoadMaterialDefault();
    render->material.shader = render->shader;
    MT5Render_SetFog(render, NULL);
    // As in a new shader
    int zero = 0;
    float dark[3] = { 0.0f, 0.0f, 0.0f };
    SetShaderValue(render->shader, render->modeLoc, &zero, SHADER_UNIFORM_INT);
    SetShaderValue(render->shader, render->litLoc, &zero, SHADER_UNIFORM_INT);
    SetShaderValue(render->shader, render->prelitLoc, &zero, SHADER_UNIFORM_INT);
    SetShaderValue(render->shader, render->lightCountLoc, &zero, SHADER_UNIFORM_INT);
    SetShaderValue(render->shader, render->opacityLoc, dark, SHADER_UNIFORM_FLOAT);
    SetShaderValue(render->shader, render->lightDirLoc, dark, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->ambientLoc, dark, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->sunColorLoc, dark, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->characterColorLoc, dark, SHADER_UNIFORM_VEC3);
}

void MT5Render_Free(MT5Render* render) {
    if (render->shader.id > 0 && render->shader.id != rlGetShaderIdDefault()) {
        if (g_spareCount < SPARE_SHADERS)
            g_spares[g_spareCount++] = render->shader;
        else
            UnloadShader(render->shader);
    }
    if (render->material.maps != NULL)
        MemFree(render->material.maps); // UnloadMaterial would also unload the shader and the textures
    memset(render, 0, sizeof(*render));
}

// Whether a file is a texture extracted from the PKF of the scene with the given ID: tex_<index>_<ID>.<ext>
static bool IsTextureFile(const char* filename, const uint8_t id[8]) {
    char suffix[20];
    int length = snprintf(suffix, sizeof(suffix), "_");
    for (int i = 0; i < 8; i++)
        length += snprintf(suffix + length, sizeof(suffix) - length, "%02X", id[i]);
    snprintf(suffix + length, sizeof(suffix) - length, ".");
    return strncmp(filename, "tex_", 4) == 0 && strstr(filename, suffix) != NULL;
}

// Texture of a CHRM file, extracted from the PKF of the scene to the folder of the model
static TextureCache_Entry* LoadExternalTexture(const FilePathList* files, const uint8_t id[8]) {
    for (unsigned int i = 0; i < files->count; i++) {
        if (!IsTextureFile(GetFileName(files->paths[i]), id))
            continue;
        size_t size = 0;
        uint8_t* data = File_LoadToMemoryDecompressed(files->paths[i], &size);
        if (data == NULL)
            continue;
        TextureCache_Entry* texture = TextureCache_Get(data, size);
        free(data);
        if (texture != NULL)
            return texture;
    }
    return NULL;
}

// Texture of a CHRM file, from the files of the PKF of the scene loaded in memory
static TextureCache_Entry* LoadPackedTexture(const IPAC_FileList* files, const uint8_t id[8]) {
    for (uint32_t i = 0; files != NULL && i < files->count; i++) {
        if (!IsTextureFile(files->files[i].filename, id))
            continue;
        TextureCache_Entry* texture = TextureCache_Get(files->files[i].data, files->files[i].size);
        if (texture != NULL)
            return texture;
    }
    return NULL;
}

// The external textures are searched in packedFiles if it isn't NULL, in the folder of the model otherwise
static bool LoadTextures(const MT5_Model* source, const char* filepath, const IPAC_FileList* packedFiles, MT5Render_Model* model) {
    model->textureCount = source->textureCount;
    if (source->textureCount == 0)
        return true;
    model->textures = calloc(source->textureCount, sizeof(TextureCache_Entry*));
    if (model->textures == NULL)
        return false;

    FilePathList files = { 0 };
    bool external = false;
    for (uint32_t i = 0; i < source->textureCount; i++)
        external |= source->textures[i].data == NULL;
    if (external && packedFiles == NULL)
        files = FS_ListFiles(Path_Folder(filepath));

    for (uint32_t i = 0; i < source->textureCount; i++) {
        const MT5_Texture* texture = &source->textures[i];
        model->textures[i] = texture->data != NULL ? TextureCache_Get(texture->data, texture->size) :
            packedFiles != NULL ? LoadPackedTexture(packedFiles, texture->id) : LoadExternalTexture(&files, texture->id);
        if (model->textures[i] != NULL)
            model->loadedTextures++;
    }

    if (external && packedFiles == NULL)
        FS_FreeList(files);
    if (model->loadedTextures < model->textureCount)
        Log_Warning("[MT5Render_LoadModel]: Loaded %u of %u textures of %s\n", model->loadedTextures, model->textureCount, GetFileName(filepath));
    return true;
}

const Texture* MT5Render_Texture(const MT5Render_Model* model, uint32_t index) {
    return index < model->textureCount && model->textures[index] != NULL ? &model->textures[index]->texture : NULL;
}

// Whether the coordinates of a group, u (0) or v (1), stay half a texel inside of the texture: it never shows the opposite
// edge, that the bilinear filter only reaches from nearer
static bool IsInsideTexture(const Mesh* mesh, int coordinate, int size) {
    float margin = 0.5f / size;
    for (int i = 0; i < mesh->vertexCount; i++) {
        float value = mesh->texcoords[i * 2 + coordinate];
        if (value < margin || value > 1.0f - margin)
            return false;
    }
    return true;
}

// The game has no mipmaps for most of its textures: theirs, made here, would mix the opposite edges of a repeated texture
// in triangles that avoid them (e.g. the band of the door of Tomato in Dobuita, beside the transparent edge of its
// texture). Clamped, the texture itself looks the same
static void ClampInsideGroups(MT5Render_Model* model) {
    for (uint32_t i = 0; i < model->mesh.groupCount; i++) {
        MT5Mesh_Group* group = &model->mesh.groups[i];
        const Texture* texture = MT5Render_Texture(model, group->texture);
        if (texture == NULL)
            continue;
        if (IsInsideTexture(&group->mesh, 0, texture->width))
            group->uvFlags |= MT5_UV_CLAMP_U;
        if (IsInsideTexture(&group->mesh, 1, texture->height))
            group->uvFlags |= MT5_UV_CLAMP_V;
    }
}

static bool Build(MT5_Model* source, const char* filepath, const IPAC_FileList* packedFiles, const MT5_Node* external,
    MT5Render_Model* model) {
    model->nodeCount = source->nodeCount;
    bool success = MT5Mesh_BuildPart(source, external, &model->mesh) && LoadTextures(source, filepath, packedFiles, model);
    MT5_Free(source);
    if (!success) {
        Log_Error("[MT5Render_LoadModel]: Memory error\n");
        MT5Render_FreeModel(model);
        return false;
    }
    ClampInsideGroups(model);
    return true;
}

bool MT5Render_LoadModel(const char* filepath, MT5Render_Model* model) {
    memset(model, 0, sizeof(*model));
    MT5_Model source;
    if (!MT5_Load(filepath, &source))
        return false;
    return Build(&source, filepath, NULL, NULL, model);
}

bool MT5Render_LoadPart(const char* filepath, const MT5_Node* external, MT5Render_Model* model) {
    memset(model, 0, sizeof(*model));
    MT5_Model source;
    if (!MT5_Load(filepath, &source))
        return false;
    return Build(&source, filepath, NULL, external, model);
}

bool MT5Render_LoadPackedModel(const IPAC_File* file, const IPAC_FileList* files, MT5Render_Model* model) {
    memset(model, 0, sizeof(*model));
    MT5_Model source;
    if (!MT5_LoadFromMemory(file->data, file->size, file->filename, &source))
        return false;
    return Build(&source, file->filename, files, NULL, model);
}

bool MT5Render_LoadRepeating(const char* filepath, const IPAC_File* packed, const IPAC_FileList* files, uint32_t node, uint32_t copies,
    MT5Render_Model* model) {
    memset(model, 0, sizeof(*model));
    MT5_Model source;
    if (!(packed != NULL ? MT5_LoadFromMemory(packed->data, packed->size, packed->filename, &source) : MT5_Load(filepath, &source)))
        return false;
    if (!MT5_RepeatNode(&source, node, copies)) {
        MT5_Free(&source);
        return false;
    }
    return Build(&source, packed != NULL ? packed->filename : filepath, packed != NULL ? files : NULL, NULL, model);
}

void MT5Render_FreeModel(MT5Render_Model* model) {
    MT5Mesh_Free(&model->mesh);
    for (uint32_t i = 0; model->textures != NULL && i < model->textureCount; i++)
        TextureCache_Release(model->textures[i]);
    free(model->textures);
    memset(model, 0, sizeof(*model));
}

void MT5Render_Pose(MT5Render_Model* model, const Matrix* world) {
    if (world == NULL && !model->mesh.posed)
        return;
    MT5Mesh_Pose(&model->mesh, world);
    model->sorted = false; // The translucent triangles moved
}

void MT5Render_PoseWith(MT5Render_Model* model, const Matrix* world, const MT5Mesh_PoseOptions* options) {
    MT5Mesh_PoseWith(&model->mesh, world, options);
    model->sorted = false;
}

uint32_t MT5Render_Vertices(const MT5Render_Model* model, Matrix transform, Vector3* points) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < model->mesh.groupCount; i++) {
        const Mesh* mesh = &model->mesh.groups[i].mesh;
        for (int v = 0; v < mesh->vertexCount; v++) {
            const float* vertex = &mesh->vertices[v * 3];
            points[count++] = Vector3Transform((Vector3) { vertex[0], vertex[1], vertex[2] }, transform);
        }
    }
    return count;
}

float MT5Render_Bottom(const MT5Render_Model* model) {
    float bottom = INFINITY;
    for (uint32_t i = 0; i < model->mesh.groupCount; i++) {
        const Mesh* mesh = &model->mesh.groups[i].mesh;
        for (int v = 0; v < mesh->vertexCount; v++)
            bottom = fminf(bottom, mesh->vertices[v * 3 + 1]);
    }
    return bottom == INFINITY ? 0.0f : bottom;
}

float MT5Render_Top(const MT5Render_Model* model) {
    float top = -INFINITY;
    for (uint32_t i = 0; i < model->mesh.groupCount; i++) {
        const Mesh* mesh = &model->mesh.groups[i].mesh;
        for (int v = 0; v < mesh->vertexCount; v++)
            top = fmaxf(top, mesh->vertices[v * 3 + 1]);
    }
    return top == -INFINITY ? 0.0f : top;
}

Vector3* MT5Render_InstanceVertices(const MT5Render_Instance* instances, uint32_t count, uint32_t extra, uint32_t* vertexCount) {
    uint32_t total = extra;
    for (uint32_t i = 0; i < count; i++)
        total += instances[i].model->mesh.triangleCount * 3;
    Vector3* points = malloc((total + 1) * sizeof(Vector3));
    if (points == NULL)
        return NULL;
    *vertexCount = 0;
    for (uint32_t i = 0; i < count; i++)
        *vertexCount += MT5Render_Vertices(instances[i].model, instances[i].transform, points + *vertexCount);
    return points;
}

void MT5Render_SetCamera(MT5Render* render, Camera3D camera) {
    Vector3 lightDir = Vector3Normalize(Vector3Subtract(camera.position, camera.target));
    SetShaderValue(render->shader, render->lightDirLoc, &lightDir, SHADER_UNIFORM_VEC3);
}

void MT5Render_SetFog(MT5Render* render, const Fog_Settings* fog) {
    float values[4], color[3] = { 0.0f, 0.0f, 0.0f };
    Fog_Values(fog, values);
    if (fog != NULL && fog->on)
        memcpy(color, fog->color, sizeof(color));
    SetShaderValue(render->shader, render->fogLoc, values, SHADER_UNIFORM_VEC4);
    SetShaderValue(render->shader, render->fogColorLoc, color, SHADER_UNIFORM_VEC3);
}

// The clamp takes priority over the flip
static int WrapMode(uint8_t uvFlags, uint8_t flip, uint8_t clamp) {
    if (uvFlags & clamp)
        return RL_TEXTURE_WRAP_CLAMP;
    return (uvFlags & flip) ? RL_TEXTURE_WRAP_MIRROR_REPEAT : RL_TEXTURE_WRAP_REPEAT;
}

static int CompareDepth(const void* a, const void* b) {
    float depthA = ((const MT5Render_SortEntry*)a)->depth;
    float depthB = ((const MT5Render_SortEntry*)b)->depth;
    if (depthA != depthB)
        return depthA < depthB ? 1 : -1; // Farthest first
    // The same order at every sort for equal depths
    uint32_t indexA = ((const MT5Render_SortEntry*)a)->index, indexB = ((const MT5Render_SortEntry*)b)->index;
    return indexA < indexB ? -1 : indexA > indexB ? 1 : 0;
}

// Reorders the data of the triangles of a mesh attribute
static void PermuteTriangles(void* data, size_t triangleSize, const MT5Render_SortEntry* entries, uint32_t count, uint8_t* temp) {
    for (uint32_t i = 0; i < count; i++)
        memcpy(temp + i * triangleSize, (const uint8_t*)data + entries[i].index * triangleSize, triangleSize);
    memcpy(data, temp, count * triangleSize);
}

// Sorts the triangles of a translucent group from back to front, and computes the depth of the group
static void SortTriangles(MT5Mesh_Group* group, Vector3 eye, Vector3 forward) {
    Mesh* mesh = &group->mesh;
    uint32_t count = group->triangleCount;
    MT5Render_SortEntry* entries = malloc(count * sizeof(MT5Render_SortEntry));
    if (entries == NULL)
        return;

    double depthSum = 0.0;
    for (uint32_t i = 0; i < count; i++) {
        // In the order of the last sort, which changes little from one frame to the next
        uint32_t t = mesh->indices != NULL ? mesh->indices[i * 3] / 3u : i;
        const float* v = &mesh->vertices[t * 9];
        Vector3 center = { (v[0] + v[3] + v[6]) / 3.0f, (v[1] + v[4] + v[7]) / 3.0f, (v[2] + v[5] + v[8]) / 3.0f };
        entries[i] = (MT5Render_SortEntry) { Vector3DotProduct(Vector3Subtract(center, eye), forward), t };
        depthSum += entries[i].depth;
    }
    group->depth = count > 0 ? (float)(depthSum / count) : 0.0f;
    qsort(entries, count, sizeof(MT5Render_SortEntry), CompareDepth);

    // Only the indices of the triangles change, a sixth of the size of the vertices
    if (mesh->indices != NULL) {
        for (uint32_t i = 0; i < count; i++) {
            unsigned short first = (unsigned short)(entries[i].index * 3);
            mesh->indices[i * 3] = first;
            mesh->indices[i * 3 + 1] = first + 1;
            mesh->indices[i * 3 + 2] = first + 2;
        }
        rlUpdateVertexBufferElements(mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES], mesh->indices,
            (int)(count * 3 * sizeof(unsigned short)), 0);
        free(entries);
        return;
    }
    // Else the triangles themselves (more than 65536 vertices)
    uint8_t* temp = malloc(count * 9 * sizeof(float)); // The biggest attribute: 3 vertices with 3 floats
    if (temp == NULL) {
        free(entries);
        return;
    }
    PermuteTriangles(mesh->vertices, 9 * sizeof(float), entries, count, temp);
    PermuteTriangles(mesh->texcoords, 6 * sizeof(float), entries, count, temp);
    PermuteTriangles(mesh->normals, 9 * sizeof(float), entries, count, temp);
    PermuteTriangles(mesh->colors, 12, entries, count, temp);
    PermuteTriangles(group->nodes, 3 * sizeof(uint16_t), entries, count, temp);
    PermuteTriangles(group->sources, 3 * sizeof(uint16_t), entries, count, temp);
    PermuteTriangles(group->owners, 3 * sizeof(uint16_t), entries, count, temp);
    PermuteTriangles(group->positions, 9 * sizeof(float), entries, count, temp);
    PermuteTriangles(group->normals, 9 * sizeof(float), entries, count, temp);
    UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, mesh->vertices, mesh->vertexCount * 3 * sizeof(float), 0);
    UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD, mesh->texcoords, mesh->vertexCount * 2 * sizeof(float), 0);
    UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, mesh->normals, mesh->vertexCount * 3 * sizeof(float), 0);
    UpdateMeshBuffer(*mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR, mesh->colors, mesh->vertexCount * 4, 0);
    free(entries);
    free(temp);
}

// The PowerVR of the Dreamcast sorts the translucent polygons; they are sorted again when the camera moves. The
// triangles are in model space, so the camera is taken to model space
static void SortTranslucent(MT5Render_Model* model, Matrix transform, Camera3D camera) {
    Matrix inverse = MatrixInvert(transform);
    Vector3 eye = Vector3Transform(camera.position, inverse);
    Vector3 target = Vector3Transform(camera.target, inverse);
    if (model->sorted && Vector3Equals(eye, model->sortedEye) && Vector3Equals(target, model->sortedTarget))
        return;
    Vector3 forward = Vector3Normalize(Vector3Subtract(target, eye));
    for (uint32_t i = 0; i < model->mesh.groupCount; i++) {
        if (model->mesh.groups[i].listType == MT5_LIST_TRANSLUCENT)
            SortTriangles(&model->mesh.groups[i], eye, forward);
    }
    model->sorted = true;
    model->sortedEye = eye;
    model->sortedTarget = target;
}

static void DrawGroup(MT5Render* render, const MT5Render_Model* model, const MT5Mesh_Group* group, int mode, Matrix transform, uint32_t frame) {
    if (group->frame >= 0 && (uint32_t)group->frame != frame)
        return;
    Texture white = { rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    SetShaderValue(render->shader, render->modeLoc, &mode, SHADER_UNIFORM_INT);
    int prelit = group->prelit ? 1 : 0;
    SetShaderValue(render->shader, render->prelitLoc, &prelit, SHADER_UNIFORM_INT);
    const Texture* texture = MT5Render_Texture(model, group->texture);
    bool hasTexture = texture != NULL && texture->id > 0;
    render->material.maps[MATERIAL_MAP_DIFFUSE].texture = hasTexture ? *texture : white;
    if (hasTexture) {
        // The textures are shared by groups, and by models, with different wrapping
        unsigned int id = texture->id;
        rlTextureParameters(id, RL_TEXTURE_WRAP_S, WrapMode(group->uvFlags, MT5_UV_FLIP_U, MT5_UV_CLAMP_U));
        rlTextureParameters(id, RL_TEXTURE_WRAP_T, WrapMode(group->uvFlags, MT5_UV_FLIP_V, MT5_UV_CLAMP_V));
    }
    DrawMesh(group->mesh, render->material, transform);
}

// Opaque and punch-through groups first, then the translucent ones in two passes. Many solid parts are translucent
// polygons with opaque textures (e.g. the walls of the box of gach5rrg.mt5), and the groups can't be sorted when they
// spread over the whole model (e.g. scene/01/toki/map.mt5): the opaque pixels of the translucent polygons are drawn
// first, writing the depth, and then the rest (MT5Render_DrawTranslucent), from back to front and without writing it,
// so that they don't hide what is behind them (e.g. the objects behind the glass of a showcase)
void MT5Render_DrawOpaque(MT5Render* render, const MT5Render_Model* model, Matrix transform, uint32_t frame) {
    const MT5Mesh* mesh = &model->mesh;
    for (uint32_t i = 0; i < mesh->groupCount; i++) {
        if (mesh->groups[i].listType != MT5_LIST_TRANSLUCENT)
            DrawGroup(render, model, &mesh->groups[i], mesh->groups[i].listType == MT5_LIST_PUNCH_THROUGH ? 1 : 0, transform, frame);
    }
    for (uint32_t i = 0; i < mesh->groupCount; i++) {
        if (mesh->groups[i].listType == MT5_LIST_TRANSLUCENT)
            DrawGroup(render, model, &mesh->groups[i], 2, transform, frame);
    }
}

// The translucent groups from back to front, in a mode
static void DrawSortedTranslucent(MT5Render* render, MT5Render_Model* model, Matrix transform, uint32_t frame, Camera3D camera,
    int mode) {
    SortTranslucent(model, transform, camera);
    rlDisableDepthMask();

    const MT5Mesh* mesh = &model->mesh;
    float lastDepth = INFINITY;
    uint32_t lastGroup = UINT32_MAX;
    for (;;) {
        // Next farthest group after the last one drawn (equal depths in index order)
        uint32_t next = UINT32_MAX;
        for (uint32_t i = 0; i < mesh->groupCount; i++) {
            const MT5Mesh_Group* group = &mesh->groups[i];
            if (group->listType != MT5_LIST_TRANSLUCENT)
                continue;
            bool after = group->depth < lastDepth || (group->depth == lastDepth && (lastGroup == UINT32_MAX || i > lastGroup));
            bool farther = next == UINT32_MAX || group->depth > mesh->groups[next].depth;
            if (after && farther)
                next = i;
        }
        if (next == UINT32_MAX)
            break;
        DrawGroup(render, model, &mesh->groups[next], mode, transform, frame);
        lastDepth = mesh->groups[next].depth;
        lastGroup = next;
    }
    rlEnableDepthMask();
}

void MT5Render_DrawTranslucent(MT5Render* render, MT5Render_Model* model, Matrix transform, uint32_t frame, Camera3D camera) {
    DrawSortedTranslucent(render, model, transform, frame, camera, 3);
}

// From model space to the clip space of the matrix that DrawMesh uses
static Matrix ClipMatrix(Matrix transform) {
    return MatrixMultiply(MatrixMultiply(transform, MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview())), rlGetMatrixProjection());
}

// The left, bottom, right and top of a box around the bounding sphere of a model in the clip space, from -1 to 1 in the
// view. Returns false if part of it is behind the camera
static bool ScreenArea(const MT5Render_Model* model, Matrix transform, float area[4]) {
    Matrix clip = ClipMatrix(transform);
    Vector3 center = model->mesh.center;
    float radius = model->mesh.radius;
    area[0] = area[1] = INFINITY;
    area[2] = area[3] = -INFINITY;
    for (int i = 0; i < 8; i++) {
        float x = center.x + (i & 1 ? radius : -radius), y = center.y + (i & 2 ? radius : -radius), z = center.z + (i & 4 ? radius : -radius);
        float w = clip.m3 * x + clip.m7 * y + clip.m11 * z + clip.m15;
        if (w <= 0.001f)
            return false;
        float point[2] = { (clip.m0 * x + clip.m4 * y + clip.m8 * z + clip.m12) / w, (clip.m1 * x + clip.m5 * y + clip.m9 * z + clip.m13) / w };
        for (int axis = 0; axis < 2; axis++) {
            area[axis] = fminf(area[axis], point[axis]);
            area[axis + 2] = fmaxf(area[axis + 2], point[axis]);
        }
    }
    return true;
}

// A faded instance, blended as a whole over what is drawn, as the game fades the characters and the models of the map
// (CharacterOpacity, MapModelOpacity): only its nearest surface is seen through, not the faces behind it (e.g. the
// back of the hair of Ryo through his face, or the walls of the room behind the front ones, in the cutscene of
// seqdata0.bin of scene/02/toki). Its depth first, without color: its opaque and punch-through groups and the opaque
// pixels of its translucent ones; then its colors at that depth with the opacity, without writing the depth: the opaque
// and punch-through groups, then the translucent ones from back to front. The depth before it is written back after it,
// so that it doesn't hide what is drawn after it, as the translucent polygons of the game don't (e.g. the stars and
// Shenhua of the vision of that cutscene, behind the ceiling and the walls of the room that fades in over them). Only the
// depth of the part of the screen that the model covers is kept: the glow of the tail lamp of a motorbike is 14 instances
static void DrawFaded(MT5Render* render, const MT5Render_Instance* instance, Camera3D camera) {
    // The bounding sphere is that of the pose of the file
    bool bounded = !instance->model->mesh.posed;
    if (bounded && !MT5Render_InView(instance->model, instance->transform))
        return;
    float area[4];
    bounded = bounded && ScreenArea(instance->model, instance->transform, area);
    float opacity = 1.0f - instance->fade;
    SetShaderValue(render->shader, render->opacityLoc, &opacity, SHADER_UNIFORM_FLOAT);
    const MT5Mesh* mesh = &instance->model->mesh;
    rlDrawRenderBatchActive();
    bool saved = SceneBuffer_SaveDepth(bounded ? area : NULL);
    rlColorMask(false, false, false, false);
    for (uint32_t i = 0; i < mesh->groupCount; i++) {
        uint8_t type = mesh->groups[i].listType;
        DrawGroup(render, instance->model, &mesh->groups[i], type == MT5_LIST_TRANSLUCENT ? 2 : type == MT5_LIST_PUNCH_THROUGH ? 5 : 4,
            instance->transform, instance->frame);
    }
    rlDrawRenderBatchActive();
    rlColorMask(true, true, true, true);
    rlDisableDepthMask();
    for (uint32_t i = 0; i < mesh->groupCount; i++) {
        if (mesh->groups[i].listType != MT5_LIST_TRANSLUCENT)
            DrawGroup(render, instance->model, &mesh->groups[i], mesh->groups[i].listType == MT5_LIST_PUNCH_THROUGH ? 5 : 4,
                instance->transform, instance->frame);
    }
    rlEnableDepthMask();
    DrawSortedTranslucent(render, instance->model, instance->transform, instance->frame, camera, 6);
    if (saved)
        SceneBuffer_RestoreDepth();
}

// The lights of an instance, or from the camera: of its lights, the MT5RENDER_LIGHTS nearest ones whose range reaches its
// bounding sphere
static void SetLighting(MT5Render* render, const MT5Render_Instance* instance) {
    int lit = instance->lighting != NULL ? 1 : 0;
    SetShaderValue(render->shader, render->litLoc, &lit, SHADER_UNIFORM_INT);
    if (!lit)
        return;
    const MT5Render_Lighting* lighting = instance->lighting;
    float radius = instance->model->mesh.radius;
    const MT5Render_Light* nearest[MT5RENDER_LIGHTS];
    float distances[MT5RENDER_LIGHTS];
    int count = 0;
    for (uint32_t i = 0; i < lighting->lightCount; i++) {
        const MT5Render_Light* light = &lighting->lights[i];
        float distance = Vector3Distance(instance->center, (Vector3) { light->position[0], light->position[1], light->position[2] });
        if (distance > light->range + radius || (count == MT5RENDER_LIGHTS && distance >= distances[count - 1]))
            continue;
        // Inserted in the order of the distances
        int j = count < MT5RENDER_LIGHTS ? count++ : count - 1;
        for (; j > 0 && distances[j - 1] > distance; j--) {
            nearest[j] = nearest[j - 1];
            distances[j] = distances[j - 1];
        }
        nearest[j] = light;
        distances[j] = distance;
    }
    // The one of the character, instead of the farthest one if they are too many
    if (lighting->hasPoint) {
        count = count < MT5RENDER_LIGHTS ? count + 1 : count;
        nearest[count - 1] = &lighting->point;
    }
    Vector3 positions[MT5RENDER_LIGHTS], colors[MT5RENDER_LIGHTS];
    Vector2 ranges[MT5RENDER_LIGHTS];
    Vector4 cones[MT5RENDER_LIGHTS];
    for (int i = 0; i < count; i++) {
        positions[i] = (Vector3) { nearest[i]->position[0], nearest[i]->position[1], nearest[i]->position[2] };
        colors[i] = Vector3Scale((Vector3) { nearest[i]->color[0], nearest[i]->color[1], nearest[i]->color[2] }, nearest[i]->intensity);
        ranges[i] = (Vector2) { nearest[i]->fullRange, nearest[i]->range };
        cones[i] = nearest[i]->spot ? (Vector4) { nearest[i]->direction[0], nearest[i]->direction[1], nearest[i]->direction[2],
            nearest[i]->cone } : (Vector4) { 0.0f, 0.0f, 0.0f, -2.0f };
    }
    SetShaderValue(render->shader, render->ambientLoc, lighting->ambient, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->sunDirectionLoc, lighting->sunDirection, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->sunColorLoc, lighting->sunColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->characterDirectionLoc, lighting->characterDirection, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->characterColorLoc, lighting->characterColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(render->shader, render->lightCountLoc, &count, SHADER_UNIFORM_INT);
    if (count > 0) {
        SetShaderValueV(render->shader, render->lightPositionLoc, positions, SHADER_UNIFORM_VEC3, count);
        SetShaderValueV(render->shader, render->lightColorLoc, colors, SHADER_UNIFORM_VEC3, count);
        SetShaderValueV(render->shader, render->lightRangeLoc, ranges, SHADER_UNIFORM_VEC2, count);
        SetShaderValueV(render->shader, render->lightConeLoc, cones, SHADER_UNIFORM_VEC4, count);
    }
}

void MT5Render_DrawInstances(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera) {
    MT5Render_DrawInstancesWith(render, instances, count, camera, NULL, NULL);
}

void MT5Render_DrawInstancesWith(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera,
    void (*between)(void* context), void* context) {
    MT5Render_SortEntry* order = malloc((count + 1) * sizeof(MT5Render_SortEntry));
    if (order == NULL)
        return;
    MT5Render_SetCamera(render, camera);
    bool unshadowed = false;
    ShadowRender_Mark(false);
    for (uint32_t i = 0; i < count; i++) {
        if (instances[i].fade <= 0.0f) {
            if (instances[i].unshadowed != unshadowed)
                ShadowRender_Mark(unshadowed = instances[i].unshadowed);
            SetLighting(render, &instances[i]);
            MT5Render_DrawOpaque(render, instances[i].model, instances[i].transform, instances[i].frame);
        }
        order[i] = (MT5Render_SortEntry) { Vector3DistanceSqr(instances[i].center, camera.position), i };
    }
    ShadowRender_EndMarks();
    if (between != NULL)
        between(context);
    qsort(order, count, sizeof(MT5Render_SortEntry), CompareDepth);
    for (uint32_t i = 0; i < count; i++) {
        const MT5Render_Instance* instance = &instances[order[i].index];
        if (instance->fade >= 1.0f)
            continue;
        SetLighting(render, instance);
        if (instance->fade > 0.0f)
            DrawFaded(render, instance, camera);
        else
            MT5Render_DrawTranslucent(render, instance->model, instance->transform, instance->frame, camera);
    }
    // The models drawn after these are lit from the camera
    int lit = 0;
    SetShaderValue(render->shader, render->litLoc, &lit, SHADER_UNIFORM_INT);
    free(order);
}

// The planes of the clip space of the matrix that DrawMesh uses, taken to model space: the sphere is out of the view if
// it is entirely behind one of them. With the reversed depth of the scene buffer the one of the far plane isn't reached
bool MT5Render_InView(const MT5Render_Model* model, Matrix transform) {
    Matrix clip = ClipMatrix(transform);
    const float w[4] = { clip.m3, clip.m7, clip.m11, clip.m15 };
    const float rows[3][4] = { { clip.m0, clip.m4, clip.m8, clip.m12 }, { clip.m1, clip.m5, clip.m9, clip.m13 },
        { clip.m2, clip.m6, clip.m10, clip.m14 } };
    Vector3 center = model->mesh.center;
    for (int r = 0; r < 3; r++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            float a = w[0] + sign * rows[r][0], b = w[1] + sign * rows[r][1], c = w[2] + sign * rows[r][2];
            float d = w[3] + sign * rows[r][3];
            float length = sqrtf(a * a + b * b + c * c);
            if (length > 0.0f && (a * center.x + b * center.y + c * center.z + d) / length < -model->mesh.radius)
                return false;
        }
    }
    return true;
}

void MT5Render_DrawReflected(MT5Render* render, const MT5Render_Instance* instances, uint32_t count, Camera3D camera) {
    rlDrawRenderBatchActive();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    MT5Render_DrawInstances(render, instances, count, camera);
    rlDrawRenderBatchActive();
    rlSetCullFace(RL_CULL_FACE_BACK);
}
