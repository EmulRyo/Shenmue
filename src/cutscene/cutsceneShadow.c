// The shadows of the persons (1ST_READ.BIN PAL: 0x0C12DCE4 the volumes, 0x0C179C56 those on the ground), with the lights that
// the program of the map chooses for them (ShadowLights, 0x118). Both use a simple body that the game loads at its start from
// misc/cold.bin and moves with the nodes of the character: a volume, SYD_MUNE, and a model, SYD_S. Not done: the shadows
// of the objects, drawn with their own model or with one of those inside the executable (kinds 2, 3 and 9)
#include <float.h>
#include "core/fileSystem.h"
#include "core/growArray.h"
#include "core/log.h"
#include "cutscene/cutscenePlayer.h"
#include "game/mapScene.h"

#define SHADOW_FILE         "misc/cold.bin"
#define SHADOW_VOLUME       "SYD_MUNE"
#define SHADOW_FLAT         "SYD_S."
#define SHADOW_DROP         1.8f        // Down along the light from each point of the body, at least up to the floor
#define SHADOW_LENGTH       50.0f       // Of the volumes, at most
#define SHADOW_DARKNESS     0.5f        // 0x0C2A3538: what is inside keeps half of its light
#define SHADOW_HEIGHT       0.013f      // Over the ground
#define SHADOW_LAMP         2.0f        // Over the character, at least, a lamp that casts a shadow on the ground
#define SHADOW_LOWEST       0.25f       // Sine of the height of a light without shadow on the ground
#define SHADOW_ANGLE        (40.0f * DEG2RAD)   // Of the sine that gives the strength of the shadow of a light overhead
#define SHADOW_ALPHA        (0x7F / 255.0f)     // Of the colors of SYD_S
#define SHADOW_LIGHTS       29          // The first lights, those that can cast a shadow on the ground

static void Load(CutscenePlayer* player) {
    CutscenePlayer_Shadows* shadows = &player->shadows;
    if (shadows->loaded)
        return;
    shadows->loaded = true;
    char root[CUTSCENEPLAYER_PATH_SIZE], path[CUTSCENEPLAYER_PATH_SIZE + 32];
    snprintf(root, sizeof(root), "%s", player->sceneFolder);
    if (root[0] == '\0' || !Path_ToParent(root) || !Path_ToParent(root))
        return;
    snprintf(path, sizeof(path), "%s/%s", root, SHADOW_FILE);
    IPAC_FileList files = { 0 };
    if (!FS_FileExists(path) || !PKS_LoadFiles(path, &files)) {
        Log_Warning("[CutsceneShadow]: No shadows, %s not found\n", path);
        return;
    }
    for (uint32_t i = 0; i < files.count; i++) {
        const IPAC_File* file = &files.files[i];
        if (strncmp(file->filename, SHADOW_VOLUME, strlen(SHADOW_VOLUME)) == 0)
            MVS_LoadFromMemory(file->data, file->size, file->filename, &shadows->volume);
        else if (strncmp(file->filename, SHADOW_FLAT, strlen(SHADOW_FLAT)) == 0)
            shadows->hasFlat = MT5_LoadFromMemory(file->data, file->size, file->filename, &shadows->flat);
    }
    IPAC_FreeFiles(&files);
}

void CutsceneShadow_Clear(CutscenePlayer* player) {
    for (uint32_t i = 0; i < player->shadows.count; i++)
        free(player->shadows.items[i].vertices);
    player->shadows.count = 0;
}

void CutsceneShadow_Free(CutscenePlayer* player) {
    CutsceneShadow_Clear(player);
    free(player->shadows.items);
    MVS_Free(&player->shadows.volume);
    if (player->shadows.hasFlat)
        MT5_Free(&player->shadows.flat);
    player->shadows = (CutscenePlayer_Shadows) { 0 };
}

static bool AddTriangle(CutscenePlayer_Shadow* shadow, Vector3 a, Vector3 b, Vector3 c) {
    return GROWARRAY_PUSH(shadow->vertices, shadow->vertexCount, 512, a) && GROWARRAY_PUSH(shadow->vertices, shadow->vertexCount, 512, b) &&
        GROWARRAY_PUSH(shadow->vertices, shadow->vertexCount, 512, c);
}

// A part of the volume in the map, stretched: the faces that see the light, the same ones at the other end turned, and the
// sides between the edges around them
static void Stretch(CutscenePlayer_Shadow* shadow, const MVS_Part* part, Matrix place, Vector3 stretch) {
    Vector3* points = malloc((part->vertexCount + 1) * sizeof(Vector3));
    uint8_t* edges = calloc(part->edgeCount + 1, 1);
    bool* lit = calloc(part->triangleCount + 1, sizeof(bool));
    if (points != NULL && edges != NULL && lit != NULL) {
        for (uint32_t v = 0; v < part->vertexCount; v++)
            points[v] = Vector3Transform((Vector3) { part->vertices[3 * v], part->vertices[3 * v + 1], part->vertices[3 * v + 2] }, place);
        for (uint32_t t = 0; t < part->triangleCount; t++) {
            const MVS_Triangle* triangle = &part->triangles[t];
            Vector3 a = points[triangle->vertices[0]], b = points[triangle->vertices[1]], c = points[triangle->vertices[2]];
            lit[t] = Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)), stretch) < 0.0f;
            for (int e = 0; e < 3 && lit[t]; e++)
                edges[triangle->edges[e]]++;
        }
        for (uint32_t t = 0; t < part->triangleCount; t++) {
            if (!lit[t])
                continue;
            const MVS_Triangle* triangle = &part->triangles[t];
            Vector3 near[3], far[3];
            for (int i = 0; i < 3; i++) {
                near[i] = points[triangle->vertices[i]];
                far[i] = Vector3Add(near[i], stretch);
            }
            AddTriangle(shadow, near[0], near[1], near[2]);
            AddTriangle(shadow, far[0], far[2], far[1]);
            for (int i = 0; i < 3; i++) {
                int next = (i + 1) % 3;
                if (edges[triangle->edges[i]] != 1)
                    continue;
                AddTriangle(shadow, near[i], far[i], far[next]);
                AddTriangle(shadow, near[i], far[next], near[next]);
            }
        }
    }
    free(points);
    free(edges);
    free(lit);
}

static Vector3 VectorOf(const float values[3]) {
    return (Vector3) { values[0], values[1], values[2] };
}

static void AddShadow(CutscenePlayer* player, CutscenePlayer_Shadow* shadow) {
    if (shadow->vertexCount == 0 || !GROWARRAY_PUSH(player->shadows.items, player->shadows.count, 8, *shadow))
        free(shadow->vertices);
}

static void AddVolume(CutscenePlayer* player, const CutscenePlayer_ShadowLights* lights, const CutscenePlayer_ShadowBody* body,
    const SCNCutscene_ShadowState* state) {
    CutscenePlayer_Shadow shadow = { .character = body->idValue, .volume = true, .opacity = SHADOW_DARKNESS * body->opacity,
        .position = { body->transform.m12, body->transform.m13, body->transform.m14 } };
    for (uint32_t l = 0; l < SCNMAP_LIGHTS; l++) {
        const SCNMap_LightState* light = &lights->lights[l];
        if (!light->on || !(state->lights & (1u << l)))
            continue;
        bool directional = light->type == SCNMAP_LIGHT_DIRECTIONAL;
        if (!directional && light->type != SCNMAP_LIGHT_POINT && light->type != SCNMAP_LIGHT_SPOT)
            continue;
        Vector3 away = directional ? VectorOf(light->direction) : Vector3Subtract(shadow.position, VectorOf(light->position));
        if (!directional && Vector3Length(away) > state->reach)
            continue;
        away = Vector3Normalize(away);
        float length = directional && away.y < 0.0f ? fminf(SHADOW_DROP / -away.y, SHADOW_LENGTH) : SHADOW_LENGTH;
        for (uint32_t p = 0; p < player->shadows.volume.partCount; p++) {
            const MVS_Part* part = &player->shadows.volume.parts[p];
            int32_t node = MT5Mesh_FindNode(body->mesh, part->node, MT5MESH_ANY_PARENT);
            if (node >= 0)
                Stretch(&shadow, part, MatrixMultiply(body->world[node], body->transform), Vector3Scale(away, length));
        }
        shadow.lights |= 1u << l;
    }
    AddShadow(player, &shadow);
}

// The two lights of an exterior at night nearest to the character, -1 for none: the bits of the lights of the character
// tell which of the two cast its shadow. A directional one is the nearest
static void NearestLights(const CutscenePlayer_ShadowLights* lights, Vector3 position, int32_t nearest[2]) {
    float distances[2] = { FLT_MAX, FLT_MAX };
    nearest[0] = nearest[1] = -1;
    for (int32_t l = 0; l < MAPSCENE_NEAR_LIGHTS; l++) {
        const SCNMap_LightState* light = &lights->lights[l];
        if (!light->on)
            continue;
        float distance = light->type == SCNMAP_LIGHT_DIRECTIONAL ? 0.0f : Vector3Distance(VectorOf(light->position), position);
        int slot = distance < distances[0] ? 0 : distance < distances[1] ? 1 : 2;
        if (slot == 0) {
            nearest[1] = nearest[0];
            distances[1] = distances[0];
        }
        if (slot < 2) {
            nearest[slot] = l;
            distances[slot] = distance;
        }
    }
}

// A point of the character taken along the light to the height of the ground
static Vector3 Flatten(Vector3 point, Matrix transform, Vector3 away, float plane) {
    point = Vector3Transform(point, transform);
    return Vector3Subtract(point, Vector3Scale(away, (point.y - plane) / away.y));
}

// The model of the shadow in the pose of the body, flattened on the ground along the light
static void AddFlat(CutscenePlayer* player, const CutscenePlayer_ShadowLights* lights, const CutscenePlayer_ShadowBody* body,
    const SCNCutscene_ShadowState* state, uint32_t l) {
    const SCNMap_LightState* light = &lights->lights[l];
    Vector3 position = { body->transform.m12, body->transform.m13, body->transform.m14 };
    Vector3 away = VectorOf(light->direction);
    if (light->type != SCNMAP_LIGHT_DIRECTIONAL) {
        Vector3 lamp = VectorOf(light->position);
        lamp.y = fmaxf(lamp.y, position.y + SHADOW_LAMP);
        away = Vector3Subtract(position, lamp);
    }
    away = Vector3Normalize(away);
    // Full for the kinds 1, 8 and 11, half for the 6; the others are lighter the lower the light is
    float strength = state->kind == 1 || state->kind == 8 || state->kind == 11 ? 1.0f : state->kind == 6 ? 0.5f :
        sinf(SHADOW_ANGLE * Clamp((-away.y - SHADOW_LOWEST) / (1.0f - SHADOW_LOWEST), 0.0f, 1.0f));
    Vector3 camera = lights->camera.position;
    float distance = Vector2Distance((Vector2) { camera.x, camera.z }, (Vector2) { position.x, position.z });
    strength *= Clamp(1.0f - distance / lights->viewDistance, 0.0f, 1.0f);
    float plane = (state->fixed ? state->ground : body->ground) + SHADOW_HEIGHT;
    if (strength <= 0.0f || away.y > -0.01f || camera.y <= plane)
        return;
    CutscenePlayer_Shadow shadow = { .character = body->idValue, .lights = 1u << l, .opacity = strength * SHADOW_ALPHA * body->opacity,
        .position = position };
    // The kinds 7, 8 and 11 flatten the model of the character itself
    bool own = state->kind == 7 || state->kind == 8 || state->kind == 11;
    for (uint32_t g = 0; g < body->mesh->groupCount && own; g++) {
        const MT5Mesh_Group* group = &body->mesh->groups[g];
        for (int v = 0; v + 2 < group->mesh.vertexCount && group->frame < 0; v += 3) {
            Vector3 points[3];
            for (int i = 0; i < 3; i++)
                points[i] = Flatten(Vector3Transform(VectorOf(&group->positions[3 * (v + i)]), body->world[group->nodes[v + i]]),
                    body->transform, away, plane);
            AddTriangle(&shadow, points[0], points[1], points[2]);
        }
    }
    const MT5_Model* flat = &player->shadows.flat;
    for (uint32_t n = 0; n < flat->nodeCount && !own; n++) {
        const MT5_Node* node = &flat->nodes[n];
        int32_t target = node->hasMesh ? MT5Mesh_FindNode(body->mesh, node->id & 0xFFFF, MT5MESH_ANY_PARENT) : -1;
        if (target < 0)
            continue;
        // The negative vertices are of the mesh of the parent
        int32_t parent = MT5_ParentMeshNode(flat, node->parent);
        int32_t parentTarget = parent >= 0 ? MT5Mesh_FindNode(body->mesh, flat->nodes[parent].id & 0xFFFF, MT5MESH_ANY_PARENT) : -1;
        for (uint32_t t = 0; t < node->triangleCount; t++) {
            Vector3 points[3];
            bool found = true;
            for (int i = 0; i < 3 && found; i++) {
                int32_t v = node->triangles[t].corners[i].vertex;
                const MT5_Node* source = v >= 0 ? node : parent >= 0 ? &flat->nodes[parent] : NULL;
                int32_t place = v >= 0 ? target : parentTarget;
                if (source != NULL && v < 0)
                    v += (int32_t)source->vertexCount;
                found = source != NULL && place >= 0 && v >= 0 && (uint32_t)v < source->vertexCount;
                if (!found)
                    break;
                points[i] = Flatten(Vector3Transform(VectorOf(source->vertices[v].position), body->world[place]), body->transform, away, plane);
            }
            if (found)
                AddTriangle(&shadow, points[0], points[1], points[2]);
        }
    }
    AddShadow(player, &shadow);
}

void CutsceneShadow_Add(CutscenePlayer* player, const CutscenePlayer_ShadowLights* lights, const CutscenePlayer_ShadowBody* body) {
    SCNCutscene_ShadowState state = { .on = body->on, .kind = body->kind, .lights = SCNCUTSCENE_SHADOW_LIGHTS,
        .reach = SCNCUTSCENE_SHADOW_REACH };
    SCNCutscene_ShadowAt(&player->program, body->idValue, CutscenePlayer_ProgramFrame(player), &state);
    if (!state.on || state.lights == 0 || body->opacity <= 0.0f)
        return;
    Load(player);
    if (state.kind == 4 || state.kind == 5) {
        AddVolume(player, lights, body, &state);
        return;
    }
    if (state.kind == 2 || state.kind == 3 || state.kind == 9)
        return;
    if (lights->nearest) {
        int32_t nearest[2];
        NearestLights(lights, (Vector3) { body->transform.m12, body->transform.m13, body->transform.m14 }, nearest);
        for (int i = 0; i < 2; i++) {
            if (nearest[i] >= 0 && (state.lights & (1u << i)))
                AddFlat(player, lights, body, &state, (uint32_t)nearest[i]);
        }
        return;
    }
    for (uint32_t l = 0; l < SHADOW_LIGHTS; l++) {
        if (lights->lights[l].on && (state.lights & (1u << l)))
            AddFlat(player, lights, body, &state, l);
    }
}

void CutsceneShadow_Draw(const CutscenePlayer* player, Camera3D camera, const Fog_Settings* fog) {
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    // The volumes first: they darken the ground once with the silhouettes over it
    for (int pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i < player->shadows.count; i++) {
            const CutscenePlayer_Shadow* shadow = &player->shadows.items[i];
            if (shadow->volume != (pass == 0))
                continue;
            if (shadow->volume)
                ShadowRender_DrawVolume(shadow->vertices, shadow->vertexCount, shadow->opacity, fog,
                    Vector3DotProduct(Vector3Subtract(shadow->position, camera.position), forward));
            else
                ShadowRender_DrawFlat(shadow->vertices, shadow->vertexCount, shadow->opacity, fog);
        }
    }
}
