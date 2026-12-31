#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include <raymath.h>
#include "formats/archive/afs.h"
#include "testPlayer.h"

// The hair and the clothes of the characters (render/clothSim.h)

static int32_t LastNode(const MT5Mesh* mesh, uint32_t id) {
    int32_t found = -1;
    for (uint32_t i = 0; i < mesh->nodeCount; i++) {
        if ((mesh->nodes[i].id & 0xFFFF) == id)
            found = (int32_t)i;
    }
    return found;
}

// The world position of the tip of the braid and of the vertices of the first cloth panel of a character
typedef struct {
    Vector3     tip;
    uint32_t    count;
    Vector3     vertices[64];
} ClothShape;

static void PoseCloth(CutscenePlayer* player, uint32_t c, uint32_t frame, int32_t tip, ClothShape* shape) {
    player->time = frame / AUTH_FRAME_RATE;
    CutscenePose_PoseCharacter(player, c);
    const Matrix* world = CutscenePose_BodyWorld(player, c);
    Matrix transform = CutscenePose_CharacterTransform(player, c);
    shape->tip = Vector3Transform(Vector3Zero(), MatrixMultiply(world[tip], transform));
    const MT5Mesh_Replaced* replaced;
    shape->count = 0;
    if (ClothSim_Replaced(player->cloth[c].sim, &replaced) > 0) {
        Matrix node = MatrixMultiply(world[replaced[0].node], transform);
        for (uint32_t v = 0; v < replaced[0].count && v < 64; v++) {
            const float* p = &replaced[0].positions[v * 3];
            shape->vertices[shape->count++] = Vector3Transform((Vector3) { p[0], p[1], p[2] }, node);
        }
    }
}

static bool SameShape(const ClothShape* a, const ClothShape* b) {
    if (a->count != b->count || Vector3Distance(a->tip, b->tip) > 1e-5f)
        return false;
    for (uint32_t v = 0; v < a->count; v++) {
        if (Vector3Distance(a->vertices[v], b->vertices[v]) > 1e-5f)
            return false;
    }
    return true;
}

// Lan Di (SORY, kok_m.mt5) in a cutscene of scene/01/op00: his braid (14 nodes 0x78), the nodes 0x79 and his sleeves
// (0x81) and his robe (the panels 0xFFB8 and 0xFFB9) move with his body as the game simulates them; the robe stays
// mostly outside the spheres of his legs, a seek gives what the playing gives, and the characters without these nodes
// aren't changed
static void CheckCloth(const TestContext* context, uint32_t cutscene) {
    char what[64];
    snprintf(what, sizeof(what), "op00 cutscene %u", cutscene);
    CutscenePlayer player;
    if (!TestPlayer_OpenCutscene(context, "01/op00", cutscene, NULL, &player))
        return;
    int32_t sory = TestPlayer_FindCharacter(&player, "SORY");
    ClothSim* sim = sory >= 0 ? player.cloth[sory].sim : NULL;
    CHECK(sim != NULL, "%s: Lan Di with his hair and clothes", what);
    if (sim == NULL) {
        CutscenePlayer_Close(&player);
        return;
    }
    CHECK(ClothSim_ChainNodes(sim) == 22 && ClothSim_Panels(sim) == 2, "%s: %u nodes of chains (expected 22), %u panels (2)",
        what, ClothSim_ChainNodes(sim), ClothSim_Panels(sim));
    const MT5Mesh* mesh = &player.models[player.characterModels[sory].model].model.mesh;
    int32_t tip = LastNode(mesh, 0x78), head = LastNode(mesh, 0xFFBD);
    uint32_t frames = player.sequence.duration < 240 ? player.sequence.duration : 240;
    ClothShape rest, shape, played[2];
    const uint32_t kept[2] = { frames - 1, frames > 40 ? frames - 37 : 0 };
    PoseCloth(&player, (uint32_t)sory, 0, tip, &rest);
    // The vertices of the panel at the frame 0 (at rest), in the space of its node
    Vector3 restLocal[64];
    uint32_t restLocalCount = 0;
    const MT5Mesh_Replaced* first;
    if (ClothSim_Replaced(sim, &first) > 0) {
        for (uint32_t v = 0; v < first[0].count && v < 64; v++, restLocalCount++)
            restLocal[v] = (Vector3) { first[0].positions[v * 3], first[0].positions[v * 3 + 1], first[0].positions[v * 3 + 2] };
    }
    float braid = 0.0f, robe = 0.0f, deepest = 0.0f;
    uint32_t inside = 0, vertices = 0, others = 0;
    Vector3 restTip = Vector3Zero();
    for (uint32_t frame = 0; frame < frames; frame++) {
        PoseCloth(&player, (uint32_t)sory, frame, tip, &shape);
        for (int k = 0; k < 2; k++) {
            if (frame == kept[k])
                played[k] = shape;
        }
        // The tip of the braid in the space of the head
        const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)sory);
        Vector3 local = Vector3Transform(Vector3Transform(Vector3Zero(), world[tip]), MatrixInvert(world[head]));
        if (frame == 0)
            restTip = local;
        braid = fmaxf(braid, Vector3Distance(local, restTip));
        // The robe below its first row, out of the spheres
        Vector4 spheres[32];
        uint32_t sphereCount = ClothSim_Spheres(sim, spheres, 32);
        for (uint32_t v = 0; v < shape.count && frame > 1; v++) {
            if (shape.vertices[v].y >= rest.vertices[v].y - 1e-4f && Vector3Distance(shape.vertices[v], rest.vertices[v]) < 1e-4f)
                continue;
            float depth = 0.0f;
            for (uint32_t s = 0; s < sphereCount; s++)
                depth = fmaxf(depth, spheres[s].w - Vector3Distance(shape.vertices[v], (Vector3) { spheres[s].x, spheres[s].y, spheres[s].z }));
            deepest = fmaxf(deepest, depth);
            inside += depth > 0.02f;
            vertices++;
        }
        // The robe moves in the space of the pelvis, from where its mesh puts it
        const MT5Mesh_Replaced* replaced;
        if (frame > 1 && ClothSim_Replaced(sim, &replaced) > 0) {
            for (uint32_t v = 0; v < replaced[0].count && v < restLocalCount; v++) {
                const float* p = &replaced[0].positions[v * 3];
                robe = fmaxf(robe, Vector3Distance((Vector3) { p[0], p[1], p[2] }, restLocal[v]));
            }
        }
        // The other characters keep their pose
        for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
            if ((int32_t)c == sory || player.characterModels[c].model < 0 || player.cloth[c].sim != NULL)
                continue;
            CutscenePose_PoseCharacter(&player, c);
            others += player.models[player.characterModels[c].model].clothPosed;
        }
    }
    CHECK(braid > 0.05f, "%s: the tip of the braid moves %.3f from its first place in the space of the head", what, braid);
    CHECK(robe > 0.02f, "%s: the robe moves %.3f in the space of the pelvis", what, robe);
    CHECK(vertices > 0 && inside * 10 < vertices, "%s: %u of %u vertices of the robe deeper than 2 cm in the spheres (deepest %.3f)",
        what, inside, vertices, deepest);
    CHECK(others == 0, "%s: %u poses of the other characters changed", what, others);
    PoseCloth(&player, (uint32_t)sory, kept[0], tip, &shape);
    float headY = MatrixMultiply(CutscenePose_BodyWorld(&player, (uint32_t)sory)[head],
        CutscenePose_CharacterTransform(&player, (uint32_t)sory)).m13;
    float groundY = CutscenePose_CharacterTransform(&player, (uint32_t)sory).m13;
    // Seeks back and forth give the frames played
    for (int k = 1; k >= 0; k--) {
        PoseCloth(&player, (uint32_t)sory, 0, tip, &shape);
        PoseCloth(&player, (uint32_t)sory, kept[k], tip, &shape);
        CHECK(SameShape(&shape, &played[k]), "%s: frame %u reached by a seek as played", what, kept[k]);
    }
    Test_Info("%s: braid tip moves up to %.3f, robe %.3f, %u of %u robe vertices deeper than 2 cm in the spheres (deepest %.3f), "
        "tip at (%.2f, %.2f, %.2f) at the frame %u, %.2f below the head, ground %.2f", what, braid, robe, inside, vertices,
        deepest, played[0].tip.x, played[0].tip.y, played[0].tip.z, kept[0], headY - played[0].tip.y, groundY);
    CutscenePlayer_Close(&player);
}

// The world positions of the vertices of a replaced node of a character
static uint32_t ReplacedWorld(CutscenePlayer* player, uint32_t c, const MT5Mesh_Replaced* replaced, Vector3* out, uint32_t max) {
    const Matrix* world = CutscenePose_BodyWorld(player, c);
    Matrix node = MatrixMultiply(world[replaced->node], CutscenePose_CharacterTransform(player, c));
    uint32_t count = 0;
    for (; count < replaced->count && count < max; count++) {
        const float* p = &replaced->positions[count * 3];
        out[count] = Vector3Transform((Vector3) { p[0], p[1], p[2] }, node);
    }
    return count;
}

// Ryo (AKIR, ykb_m.mt5) in the first cutscene of scene/01/op00 where he is: the two halves of the bottom of his jacket
// (the panels 0xFFB6 and 0xFFB7, under the torso) move with his body, sewn together along their last column
static void CheckJacket(const TestContext* context) {
    // The first cutscene where he is
    CutscenePlayer player;
    int32_t cutscene = 0, ryo = -1;
    for (; cutscene < 40 && ryo < 0; cutscene++) {
        if (!TestPlayer_TryCutscene(context, "01/op00", (uint32_t)cutscene, NULL, &player))
            continue;
        ryo = TestPlayer_FindCharacter(&player, "AKIR");
        if (ryo < 0)
            CutscenePlayer_Close(&player);
    }
    cutscene--;
    if (ryo < 0) {
        CHECK(false, "op00: a cutscene with Ryo opened");
        return;
    }
    char what[64];
    snprintf(what, sizeof(what), "op00 cutscene %d", cutscene);
    ClothSim* sim = player.cloth[ryo].sim;
    CHECK(sim != NULL && ClothSim_ChainNodes(sim) == 0 && ClothSim_Panels(sim) == 2, "%s: Ryo with the 2 panels of his jacket",
        what);
    if (sim == NULL) {
        CutscenePlayer_Close(&player);
        return;
    }
    const MT5Mesh* mesh = &player.models[player.characterModels[ryo].model].model.mesh;
    // The program leaves the jacket at rest up to the frame 280 of the cutscene 0 (ClothFlags)
    uint32_t frames = player.sequence.duration < 520 ? player.sequence.duration : 520, restFrames = 0;
    float restMoved = 0.0f;
    Vector3 rest[2][64], shape[2][64], restLocal[2][64];
    uint32_t counts[2] = { 0, 0 }, restSewn = 0, sewnMin = UINT32_MAX;
    float moved = 0.0f;
    for (uint32_t frame = 0; frame < frames; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)ryo);
        uint8_t set, cleared;
        SCNCutscene_ClothFlagsAt(&player.program, player.sequence.characters[ryo].idValue, frame > 0 ? frame - 1 : 0, &set, &cleared);
        bool still = set & SCNCUTSCENE_CLOTH_REST;
        restFrames += still;
        const MT5Mesh_Replaced* replaced;
        uint32_t count = ClothSim_Replaced(sim, &replaced), panels = 0;
        for (uint32_t r = 0; r < count && panels < 2; r++) {
            uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
            if (id != 0xFFB6 && id != 0xFFB7)
                continue;
            counts[panels] = ReplacedWorld(&player, (uint32_t)ryo, &replaced[r], frame == 0 ? rest[panels] : shape[panels], 64);
            // The jacket moves in the space of the torso, from where its mesh puts it
            for (uint32_t v = 0; v < counts[panels]; v++) {
                Vector3 p = { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
                if (frame == 0)
                    restLocal[panels][v] = p;
                else if (still)
                    restMoved = fmaxf(restMoved, Vector3Distance(p, restLocal[panels][v]));
                else if (frame > 1)
                    moved = fmaxf(moved, Vector3Distance(p, restLocal[panels][v]));
            }
            panels++;
        }
        if (panels < 2)
            continue;
        // The vertices of a half at the place of a vertex of the other one
        uint32_t sewn = 0;
        const Vector3(*s)[64] = frame == 0 ? rest : shape;
        for (uint32_t a = 0; a < counts[0]; a++) {
            for (uint32_t b = 0; b < counts[1]; b++)
                sewn += Vector3Distance(s[0][a], s[1][b]) < 1e-4f;
        }
        if (frame == 0) {
            restSewn = sewn;
            continue;
        }
        if (frame > 1)
            sewnMin = sewn < sewnMin ? sewn : sewnMin;
    }
    CHECK(moved > 0.01f, "%s: the jacket moves %.3f in the space of the torso", what, moved);
    CHECK(cutscene != 0 || (restFrames >= 280 && restFrames <= 282 && restMoved == 0.0f),
        "%s: the jacket at rest in %u frames (expected 281), moves %.3f", what, restFrames, restMoved);
    // 3 rows of 6 in each half: the first row is fixed, the other two are sewn
    CHECK(sewnMin != UINT32_MAX && restSewn == 3 && sewnMin == restSewn,
        "%s: %u vertices of the halves of the jacket stay together while it moves (%u at rest, expected 3)", what, sewnMin, restSewn);
    Test_Info("%s: %u frames, jacket moves up to %.3f, %u+%u vertices, %u sewn at rest, at least %u while moving", what, frames,
        moved, counts[0], counts[1], restSewn, sewnMin);
    CutscenePlayer_Close(&player);
}

// The skirt of Nozomi (0xFFBA, a panel closed around her hips, and its inside 0x5A) and her hair (nodes 0x79) in the
// first cutscene of scene/01/dnoz where she is: the skirt moves and its rows stay closed without stretching, the hair
// sways a little
static void CheckSkirt(const TestContext* context) {
    // The cutscenes that the program of the map loads
    TestProgram program;
    if (!TestPlayer_ReadProgram(context, "01/dnoz", &program))
        return;
    CutscenePlayer player;
    int32_t nozomi = -1;
    char what[64] = "dnoz";
    for (uint32_t i = 0; i < program.data.count && nozomi < 0; i++) {
        const SD_Reference* reference = &program.data.references[i];
        if (reference->kind != SD_SEQUENCE || !TestPlayer_TryReference(&program, reference, NULL, &player))
            continue;
        for (uint32_t c = 0; c < player.sequence.characterCount && nozomi < 0; c++) {
            if (player.characterModels[c].model >= 0 && player.cloth[c].sim != NULL &&
                ClothSim_Panels(player.cloth[c].sim) == 1)
                nozomi = (int32_t)c;
        }
        if (nozomi < 0)
            CutscenePlayer_Close(&player);
        else
            snprintf(what, sizeof(what), "dnoz %s of %s", reference->name, reference->folder);
    }
    TestPlayer_FreeProgram(&program);
    if (nozomi < 0) {
        CHECK(false, "dnoz: a cutscene with the skirt of Nozomi opened");
        return;
    }
    ClothSim* sim = player.cloth[nozomi].sim;
    const MT5Mesh* mesh = &player.models[player.characterModels[nozomi].model].model.mesh;
    uint32_t frames = player.sequence.duration < 300 ? player.sequence.duration : 300;
    Vector3 rest[64], shape[64], restLocal[64], hairFirst = Vector3Zero();
    uint32_t count = 0, twins = 0;
    float moved = 0.0f, stretch = 0.0f, hair = 0.0f;
    bool finite = true;
    // The head: the first node 0xFFBD (the last one is an empty node under the root)
    int32_t hairTip = LastNode(mesh, 0x79), head = -1;
    for (uint32_t i = 0; i < mesh->nodeCount && head < 0; i++)
        head = (mesh->nodes[i].id & 0xFFFF) == 0xFFBD ? (int32_t)i : -1;
    for (uint32_t frame = 0; frame < frames; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)nozomi);
        // The tip of the last lock of the hair in the space of the head
        if (hairTip >= 0 && head >= 0) {
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)nozomi);
            Vector3 local = Vector3Transform(Vector3Transform(Vector3Zero(), world[hairTip]), MatrixInvert(world[head]));
            if (frame == 0)
                hairFirst = local;
            hair = fmaxf(hair, Vector3Distance(local, hairFirst));
        }
        const MT5Mesh_Replaced* replaced;
        uint32_t n = ClothSim_Replaced(sim, &replaced);
        for (uint32_t r = 0; r < n; r++) {
            uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
            twins += frame == 0 && id == 0x5A;
            if (id != 0xFFBA)
                continue;
            count = ReplacedWorld(&player, (uint32_t)nozomi, &replaced[r], frame == 0 ? rest : shape, 64);
            for (uint32_t v = 0; v < count * 3; v++)
                finite = finite && isfinite(replaced[r].positions[v]);
            for (uint32_t v = 0; frame == 0 && v < count; v++)
                restLocal[v] = (Vector3) { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
        }
        if (frame < 2)
            continue;
        // In the space of the hips: from where its mesh puts it, and the distance to the nearest other vertex
        for (uint32_t v = 0; v < count; v++) {
            float nearest = INFINITY, nearestRest = INFINITY;
            for (uint32_t w = 0; w < count; w++) {
                if (w == v)
                    continue;
                nearest = fminf(nearest, Vector3Distance(shape[v], shape[w]));
                nearestRest = fminf(nearestRest, Vector3Distance(rest[v], rest[w]));
            }
            stretch = fmaxf(stretch, nearest - nearestRest);
        }
        for (uint32_t i = 0; i < n; i++) {
            if ((mesh->nodes[replaced[i].node].id & 0xFFFF) != 0xFFBA)
                continue;
            for (uint32_t v = 0; v < count; v++) {
                Vector3 p = { replaced[i].positions[v * 3], replaced[i].positions[v * 3 + 1], replaced[i].positions[v * 3 + 2] };
                moved = fmaxf(moved, Vector3Distance(p, restLocal[v]));
            }
        }
    }
    CHECK(count == 40 && twins == 1, "%s: the 40 vertices of the skirt and its inside are replaced (%u, %u)", what, count, twins);
    // 4 locks of 2 nodes and 4 of 4 under the head
    CHECK(ClothSim_ChainNodes(sim) == 24, "%s: the 24 nodes 0x79 of the hair sway (%u)", what, ClothSim_ChainNodes(sim));
    CHECK(finite, "%s: the skirt stays finite", what);
    CHECK(moved > 0.01f, "%s: the skirt moves %.3f from its first frame", what, moved);
    CHECK(stretch < 0.05f, "%s: the vertices of the skirt stay near each other (%.3f more than at rest)", what, stretch);
    // The hair sways by a degree or so at each of its nodes
    CHECK(hair > 0.0005f && hair < 0.02f, "%s: the tip of a lock of hair sways %.4f in the space of the head", what, hair);
    Test_Info("%s: %u frames, skirt moves up to %.3f, stretches up to %.3f, hair sways %.4f", what, frames, moved, stretch,
        hair);
    CutscenePlayer_Close(&player);
}

// The hair and the sleeves of Shenhua (body MGR, character SINF) in the cutscenes of op02: her braids 0x78 fall with the
// parameters of her body, her locks 0x79 and her sleeves 0x81 sway
static void CheckBraids(const TestContext* context) {
    CutscenePlayer player;
    int32_t shenhua = -1;
    uint32_t cutscene = 0;
    for (; cutscene < 7 && shenhua < 0; cutscene++) {
        if (!TestPlayer_TryCutscene(context, "01/op02", cutscene, NULL, &player))
            continue;
        shenhua = TestPlayer_FindCharacter(&player, "SINF");
        if (shenhua >= 0 && (player.cloth[shenhua].sim == NULL || player.sequence.duration < 100))
            shenhua = -1;
        if (shenhua < 0)
            CutscenePlayer_Close(&player);
    }
    if (shenhua < 0) {
        CHECK(false, "op02: a cutscene of 100 frames with the hair of Shenhua opened");
        return;
    }
    ClothSim* sim = player.cloth[shenhua].sim;
    const MT5Mesh* mesh = &player.models[player.characterModels[shenhua].model].model.mesh;
    // 14 nodes 0x78, 29 nodes 0x79 and 8 nodes 0x81
    CHECK(ClothSim_ChainNodes(sim) == 51, "op02: %u nodes of chains of Shenhua (expected 51)", ClothSim_ChainNodes(sim));
    int32_t braidTip = LastNode(mesh, 0x78), lockTip = LastNode(mesh, 0x79), sleeveTip = LastNode(mesh, 0x81), head = -1;
    int32_t forearm = sleeveTip >= 0 ? mesh->nodes[sleeveTip].parent : -1;
    while (forearm >= 0 && (mesh->nodes[forearm].id & 0xFFFF) == 0x81)
        forearm = mesh->nodes[forearm].parent;
    for (uint32_t i = 0; i < mesh->nodeCount && head < 0; i++)
        head = (mesh->nodes[i].id & 0xFFFF) == 0xFFBD ? (int32_t)i : -1;
    uint32_t frames = player.sequence.duration < 300 ? player.sequence.duration : 300;
    Vector3 braidFirst = Vector3Zero(), lockFirst = Vector3Zero();
    Matrix sleeveFirst = MatrixIdentity();
    float braid = 0.0f, lock = 0.0f, farthest = 0.0f, sleeve = 0.0f;
    bool finite = true;
    for (uint32_t frame = 0; frame < frames && braidTip >= 0 && lockTip >= 0 && forearm >= 0 && head >= 0; frame++) {
        player.time = frame / AUTH_FRAME_RATE;
        CutscenePose_PoseCharacter(&player, (uint32_t)shenhua);
        const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)shenhua);
        Matrix toHead = MatrixInvert(world[head]);
        Vector3 b = Vector3Transform(Vector3Transform(Vector3Zero(), world[braidTip]), toHead);
        Vector3 l = Vector3Transform(Vector3Transform(Vector3Zero(), world[lockTip]), toHead);
        finite = finite && isfinite(b.x) && isfinite(b.y) && isfinite(b.z) && isfinite(l.x) && isfinite(l.y) && isfinite(l.z);
        // The turn of the last node of a sleeve in the space of its forearm (degrees)
        Matrix s = MatrixMultiply(world[sleeveTip], MatrixInvert(world[forearm]));
        if (frame == 0) {
            braidFirst = b;
            lockFirst = l;
            sleeveFirst = s;
        }
        braid = fmaxf(braid, Vector3Distance(b, braidFirst));
        lock = fmaxf(lock, Vector3Distance(l, lockFirst));
        farthest = fmaxf(farthest, Vector3Length(b));
        Vector3 up = Vector3Normalize((Vector3) { s.m4, s.m5, s.m6 }), upFirst = Vector3Normalize((Vector3) { sleeveFirst.m4, sleeveFirst.m5, sleeveFirst.m6 });
        sleeve = fmaxf(sleeve, acosf(fminf(Vector3DotProduct(up, upFirst), 1.0f)) * RAD2DEG);
    }
    printf("  op02 cutscene %u: %u frames, braid tip moves up to %.3f from the head (at most %.2f from it), lock %.4f, "
        "sleeve turns up to %.2f degrees\n", cutscene - 1, frames, braid, farthest, lock, sleeve);
    CHECK(sleeve > 0.5f && sleeve < 30.0f, "op02: the sleeves of Shenhua sway a little (%.2f degrees)", sleeve);
    CHECK(finite, "op02: the hair of Shenhua stays finite");
    CHECK(braid > 0.01f, "op02: the braid of Shenhua moves (%.3f)", braid);
    CHECK(farthest < 1.5f, "op02: the braid of Shenhua stays near her head (%.2f)", farthest);
    CHECK(lock > 0.0001f, "op02: the locks of Shenhua sway (%.4f)", lock);
    CutscenePlayer_Close(&player);
}

// The first model of an entry of scene/01/stream/humans.afs that has a node with the ID
static bool LoadStreamModel(const TestContext* context, uint32_t entry, uint16_t id, MT5_Model* model) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/stream/humans.afs", context->content);
    size_t size = 0;
    uint32_t count = 0;
    uint8_t* data = AFS_LoadEntry(path, entry, &size, &count);
    bool found = false;
    for (size_t at = 0; data != NULL && at + 4 <= size && !found; at += 4) {
        if (memcmp(&data[at], "HRCM", 4) != 0 || !MT5_LoadFromMemory(&data[at], size - at, "humans.afs", model))
            continue;
        for (uint32_t i = 0; i < model->nodeCount && !found; i++)
            found = (model->nodes[i].id & 0xFFFF) == id;
        if (!found)
            MT5_Free(model);
    }
    free(data);
    return found;
}

// The other chains (0x7A to 0x7E, 0x83): bodies walking forwards and bouncing in their pose at rest, the head nodding,
// from the files of the characters. Each moves the nodes of its chains, which stay finite and near the body; the head
// pushes the vertices of the mesh of 0x83
static void CheckChains(const TestContext* context) {
    static const struct {
        const char* file;       // Of scene/01/model/chara, else the model is in an entry of humans.afs
        int32_t     entry;
        uint16_t    id;
        uint32_t    nodes;
        bool        moves;      // 0x83 keeps its pose and pushes the vertices of its mesh out of the head
        const char* body;       // Simulated as this body, if not NULL (REN has no model in Shenmue I)
    } models[] = {
        { "fub_m", -1, 0x7A, 6, true }, { "ZZEL", 461, 0x7B, 6, true }, { "TOSL", 659, 0x7B, 10, true },
        { "bww_l", -1, 0x7C, 6, true }, { "FLML", 201, 0x7C, 4, true }, { "acs_m", -1, 0x7D, 6, true },
        { "kaz_l", -1, 0x7D, 2, true }, { "MCZL", 661, 0x7D, 5, true }, { "TATM", 251, 0x7E, 4, true },
        { "syu_m", -1, 0x83, 1, false }, { "SYPM", 585, 0x8D, 16, true }, { "kok_m", -1, 0x78, 8, true, "REN" },
    };
    for (size_t m = 0; m < sizeof(models) / sizeof(models[0]); m++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/scene/01/model/chara/%s.mt5", context->content, models[m].file);
        MT5_Model model;
        MT5Mesh mesh = { 0 };
        if (models[m].entry >= 0 ? !LoadStreamModel(context, (uint32_t)models[m].entry, models[m].id, &model) :
            !MT5_Load(path, &model)) {
            CHECK(false, "%s.mt5 loaded", models[m].file);
            continue;
        }
        if (!MT5Mesh_Build(&model, &mesh)) {
            CHECK(false, "%s.mt5 built", models[m].file);
            MT5_Free(&model);
            continue;
        }
        char body[4] = { 0 };
        for (int i = 0; i < 3; i++)
            body[i] = (char)toupper((unsigned char)(models[m].body != NULL ? models[m].body : models[m].file)[i]);
        // The name of the root node, which names the body, replaced
        if (models[m].body != NULL && model.nodeCount > 0)
            model.nodes[0].name = 0;
        ClothSim* sim = ClothSim_Create(&model, &mesh, body, 0, 1);
        Matrix* world = malloc(mesh.nodeCount * sizeof(Matrix));
        int32_t tip = LastNode(&mesh, models[m].id), head = LastNode(&mesh, 0xFFBD);
        uint32_t nodes = sim != NULL ? ClothSim_ChainNodes(sim) : 0;
        CHECK(nodes >= models[m].nodes, "%s: %u nodes of chains (expected at least %u)", models[m].file, nodes,
            models[m].nodes);
        float moved = 0.0f, farthest = 0.0f;
        uint32_t pushed = 0;
        bool finite = true;
        for (uint32_t frame = 0; frame < 120 && sim != NULL && world != NULL && tip >= 0; frame++) {
            for (uint32_t i = 0; i < mesh.nodeCount; i++)
                world[i] = mesh.pose[i];
            // The head nods and turns around its origin, up to 60 degrees
            if (head >= 0) {
                Vector3 o = Vector3Transform(Vector3Zero(), world[head]);
                Matrix turn = MatrixMultiply(MatrixMultiply(MatrixTranslate(-o.x, -o.y, -o.z),
                    MatrixRotateXYZ((Vector3) { 1.0f * sinf(frame * 0.1f), 0.0f, 1.0f * sinf(frame * 0.07f) })),
                    MatrixTranslate(o.x, o.y, o.z));
                world[head] = MatrixMultiply(world[head], turn);
            }
            // A point 10 cm from the origin of the last node, that also shows its turns
            const Vector3 point = { 0.1f, 0.1f, 0.1f };
            Vector3 rest = Vector3Transform(point, world[tip]);
            Matrix placement = MatrixTranslate(0.05f * frame, 0.03f * sinf(frame * 0.6f), 0.0f);
            ClothSim_Step(sim, &mesh, world, placement, -10.0f);
            ClothSim_Apply(sim, &mesh, world);
            Vector3 p = Vector3Transform(point, world[tip]);
            finite = finite && isfinite(p.x) && isfinite(p.y) && isfinite(p.z);
            moved = fmaxf(moved, Vector3Distance(p, rest));
            farthest = fmaxf(farthest, Vector3Length(p));
            // The vertices of the mesh of the node pushed out of the head (0x83)
            const MT5Mesh_Replaced* replaced = NULL;
            uint32_t replacedCount = ClothSim_Replaced(sim, &replaced), count = 0;
            for (uint32_t i = 0; i < replacedCount; i++) {
                if (replaced[i].node != (uint32_t)tip)
                    continue;
                for (uint32_t v = 0; v < replaced[i].count && v < model.nodes[tip].vertexCount; v++) {
                    const float* a = &replaced[i].positions[v * 3];
                    const float* b = model.nodes[tip].vertices[v].position;
                    count += fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) > 0.001f;
                }
            }
            pushed = count > pushed ? count : pushed;
        }
        const MT5Mesh_Replaced* replaced = NULL;
        uint32_t replacedCount = sim != NULL ? ClothSim_Replaced(sim, &replaced) : 0;
        printf("  %s: %u nodes of chains, last node 0x%02X moves up to %.3f, at most %.2f from the origin, %u meshes "
            "replaced, %u vertices pushed\n", models[m].file, nodes, models[m].id, moved, farthest, replacedCount, pushed);
        CHECK(finite, "%s: the chains stay finite", models[m].file);
        CHECK(farthest < 3.0f, "%s: the chains stay near the body (%.2f)", models[m].file, farthest);
        if (models[m].moves)
            CHECK(moved > 0.001f, "%s: the chains 0x%02X move (%.4f)", models[m].file, models[m].id, moved);
        else
            CHECK(pushed > 0, "%s: the head turning pushes vertices of the node 0x%02X (%u)", models[m].file, models[m].id,
                pushed);
        free(world);
        ClothSim_Free(sim);
        MT5Mesh_Free(&mesh);
        MT5_Free(&model);
    }
}

// A body that isn't in the table of the cloth (KVE) takes the entry that ends it, as in the game
static void CheckDefaultCloth(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kve_l.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kve_l.mt5 loaded");
        return;
    }
    if (MT5Mesh_Build(&model, &mesh)) {
        ClothSim* sim = ClothSim_Create(&model, &mesh, "KVE", 0, 0);
        CHECK(sim != NULL && ClothSim_Panels(sim) == 1, "kve_l: the skirt 0xFFBA of a body without entry is simulated");
        ClothSim_Free(sim);
        MT5Mesh_Free(&mesh);
    } else {
        CHECK(false, "kve_l.mt5 built");
    }
    MT5_Free(&model);
}

// The flags of the panels (ClothFlags) on the robe of Lan Di, falling on a ground at 30 cm: the ground stops it, at rest it
// has the shape of its mesh, still it keeps the last one, and without ground it goes through it
static void CheckClothFlags(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kok_m.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kok_m.mt5 loaded");
        return;
    }
    ClothSim* sim = MT5Mesh_Build(&model, &mesh) ? ClothSim_Create(&model, &mesh, "KOK", 0, 0) : NULL;
    CHECK(sim != NULL, "kok_m: the robe simulated");
    Matrix* world = malloc((mesh.nodeCount + 1) * sizeof(Matrix));
    if (sim != NULL && world != NULL) {
        memcpy(world, mesh.pose, mesh.nodeCount * sizeof(Matrix));
        const struct { uint8_t set, cleared; } steps[] = { { 0, 0 }, { SCNCUTSCENE_CLOTH_STILL, 0 },
            { SCNCUTSCENE_CLOTH_REST, SCNCUTSCENE_CLOTH_STILL }, { SCNCUTSCENE_CLOTH_NO_GROUND, SCNCUTSCENE_CLOTH_REST },
            { 0, SCNCUTSCENE_CLOTH_NO_GROUND } };
        float lowest[5], changed[5] = { 0 }, fromRest[5];
        Vector3 last = { 0 };
        for (int s = 0; s < 5; s++) {
            ClothSim_SetFlags(sim, steps[s].set, steps[s].cleared);
            for (int frame = 0; frame < 60; frame++) {
                ClothSim_Step(sim, &mesh, world, MatrixTranslate(0.02f * sinf((s * 60 + frame) * 0.3f), 1.0f, 0.0f), 0.3f);
                const MT5Mesh_Replaced* replaced;
                uint32_t count = ClothSim_Replaced(sim, &replaced);
                lowest[s] = 10.0f;
                fromRest[s] = 0.0f;
                for (uint32_t r = 0; r < count; r++) {
                    uint32_t id = mesh.nodes[replaced[r].node].id & 0xFFFF;
                    if (id != 0xFFB8 && id != 0xFFB9)
                        continue;
                    const MT5_Node* node = &model.nodes[replaced[r].node];
                    for (uint32_t v = 0; v < replaced[r].count; v++) {
                        Vector3 p = { replaced[r].positions[v * 3], replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] };
                        Vector3 rest = { node->vertices[v].position[0], node->vertices[v].position[1], node->vertices[v].position[2] };
                        lowest[s] = fminf(lowest[s], Vector3Transform(p, world[replaced[r].node]).y + 1.0f);
                        fromRest[s] = fmaxf(fromRest[s], Vector3Distance(p, rest));
                        if (v == replaced[r].count - 1 && id == 0xFFB8) {
                            if (s > 0)
                                changed[s] = fmaxf(changed[s], Vector3Distance(p, last));
                            last = p;
                        }
                    }
                }
            }
        }
        Test_Info("kok_m: lowest %.3f, %.3f, %.3f, %.3f, %.3f; from rest %.3f, %.3f, %.3f, %.3f, %.3f", lowest[0], lowest[1],
            lowest[2], lowest[3], lowest[4], fromRest[0], fromRest[1], fromRest[2], fromRest[3], fromRest[4]);
        CHECK(lowest[0] > 0.29f && lowest[4] > 0.29f, "the ground stops the robe (%.3f, %.3f)", lowest[0], lowest[4]);
        CHECK(changed[1] == 0.0f && fromRest[1] > 0.01f, "still, the robe keeps its last shape (%f)", changed[1]);
        CHECK(fromRest[2] == 0.0f, "at rest, the robe has the shape of its mesh (%f)", fromRest[2]);
        CHECK(lowest[3] < 0.28f, "without ground, the robe goes through it (%.3f)", lowest[3]);
    }
    free(world);
    ClothSim_Free(sim);
    MT5Mesh_Free(&mesh);
    MT5_Free(&model);
}

// OsageReset: two robes of Lan Di that have moved in different ways have the same shape at the next frame
static void CheckClothReset(const TestContext* context) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/model/chara/kok_m.mt5", context->content);
    MT5_Model model;
    MT5Mesh mesh = { 0 };
    if (!MT5_Load(path, &model)) {
        CHECK(false, "kok_m.mt5 loaded");
        return;
    }
    bool built = MT5Mesh_Build(&model, &mesh);
    float apart[2] = { 0 };
    for (int reset = 0; built && reset < 2; reset++) {
        ClothSim* sims[2];
        const MT5Mesh_Replaced* replaced[2] = { NULL, NULL };
        uint32_t count = 0;
        for (int s = 0; s < 2; s++) {
            sims[s] = ClothSim_Create(&model, &mesh, "KOK", 0, 0);
            CHECK(sims[s] != NULL, "kok_m: the robe simulated");
            if (sims[s] == NULL)
                continue;
            for (int frame = 0; frame < 30; frame++)
                ClothSim_Step(sims[s], &mesh, mesh.pose, MatrixTranslate((s == 0 ? 0.04f : -0.04f) * (frame - 30), 0.0f, 0.0f), -10.0f);
            if (reset)
                ClothSim_Reset(sims[s]);
            ClothSim_Step(sims[s], &mesh, mesh.pose, MatrixIdentity(), -10.0f);
            count = ClothSim_Replaced(sims[s], &replaced[s]);
        }
        for (uint32_t r = 0; replaced[0] != NULL && replaced[1] != NULL && r < count; r++) {
            for (uint32_t v = 0; v < replaced[0][r].count * 3; v++)
                apart[reset] = fmaxf(apart[reset], fabsf(replaced[0][r].positions[v] - replaced[1][r].positions[v]));
        }
        ClothSim_Free(sims[0]);
        ClothSim_Free(sims[1]);
    }
    CHECK(apart[0] > 0.02f && apart[1] < 1e-4f, "the robe starts again: %.4f apart without the reset, %.4f with it", apart[0],
        apart[1]);
    MT5Mesh_Free(&mesh);
    MT5_Free(&model);
}

// Lan Di on the ship (YARN of scene/03/mend), which goes 0.46 m per frame: the program gives the type 9 to his robe, which
// stays with him instead of flying up behind, and his body doesn't move back and forth between two frames (2.5 mm)
static void CheckShipRobe(const TestContext* context) {
    TestProgram program;
    if (!TestPlayer_ReadProgram(context, "03/mend", &program))
        return;
    bool opened = false;
    CutscenePlayer player;
    for (uint32_t i = 0; i < program.data.count && !opened; i++) {
        const SD_Reference* reference = &program.data.references[i];
        opened = reference->kind == SD_SEQUENCE && strcmp(reference->folder, "YARN") == 0 &&
            TestPlayer_TryReference(&program, reference, NULL, &player);
    }
    TestPlayer_FreeProgram(&program);
    CHECK(opened, "mend: the cutscene of YARN opened");
    if (!opened)
        return;
    int32_t sory = TestPlayer_FindCharacter(&player, "SORY");
    ClothSim* sim = sory >= 0 ? player.cloth[sory].sim : NULL;
    CHECK(sim != NULL && ClothSim_Panels(sim) == 2, "YARN: Lan Di with the 2 panels of his robe");
    if (sim != NULL) {
        int32_t type = SCNCutscene_ClothTypeAt(&player.program, player.sequence.characters[sory].idValue, 0);
        CHECK(type == 9, "YARN: type %d of the robe of Lan Di (expected 9)", type);
        const MT5Mesh* mesh = &player.models[player.characterModels[sory].model].model.mesh;
        Vector3 roots[3] = { 0 };
        float shake = 0.0f, highest = -10.0f;
        for (uint32_t frame = 600; frame < 900; frame++) {
            player.time = frame / AUTH_FRAME_RATE;
            CutscenePose_PoseCharacter(&player, (uint32_t)sory);
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)sory);
            roots[0] = roots[1];
            roots[1] = roots[2];
            roots[2] = (Vector3) { world[0].m12, world[0].m13, world[0].m14 };
            if (frame >= 602)
                shake = fmaxf(shake, Vector3Distance(roots[1], Vector3Lerp(roots[0], roots[2], 0.5f)));
            const MT5Mesh_Replaced* replaced;
            uint32_t count = ClothSim_Replaced(sim, &replaced);
            for (uint32_t r = 0; r < count; r++) {
                uint32_t id = mesh->nodes[replaced[r].node].id & 0xFFFF;
                if (id != 0xFFB8 && id != 0xFFB9)
                    continue;
                for (uint32_t v = 0; v < replaced[r].count; v++)
                    highest = fmaxf(highest, Vector3Transform((Vector3) { replaced[r].positions[v * 3],
                        replaced[r].positions[v * 3 + 1], replaced[r].positions[v * 3 + 2] }, world[replaced[r].node]).y);
            }
        }
        Test_Info("YARN: the body shakes %.2f mm, the robe up to %.2f m", shake * 1000.0f, highest);
        CHECK(shake < 0.0005f, "YARN: the body of Lan Di shakes %.2f mm between frames", shake * 1000.0f);
        CHECK(highest < 1.2f, "YARN: the robe of Lan Di hangs from his waist (up to %.2f m)", highest);
    }
    CutscenePlayer_Close(&player);
}

// The tip of a braid at a frame, simulated from the start of the cutscene
static Vector3 TipFromStart(CutscenePlayer* player, uint32_t character, uint32_t frame, int32_t tip) {
    ClothShape shape;
    PoseCloth(player, character, 0, tip, &shape);
    PoseCloth(player, character, frame, tip, &shape);
    return shape.tip;
}

// What the programs set of the hair and the sleeves (OsageSpeed, OsageValue)
static void CheckHairValues(const TestContext* context) {
    CutscenePlayer player;
    // The program of the cutscene 17 of op00 shortens the sleeve of Lan Di that hides his hand from the camera
    if (TestPlayer_OpenCutscene(context, "01/op00", 17, NULL, &player)) {
        int32_t sory = TestPlayer_FindCharacter(&player, "SORY");
        CHECK(sory >= 0 && player.cloth[sory].sim != NULL, "op00 17: Lan Di");
        float lengths[2] = { 0 };
        for (int i = 0; sory >= 0 && i < 2; i++) {
            const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, sory);
            ClothShape shape;
            PoseCloth(&player, (uint32_t)sory, i == 0 ? 320 : 340, 0, &shape);
            const Matrix* world = CutscenePose_BodyWorld(&player, (uint32_t)sory);
            for (uint32_t n = 0; n < model->model.mesh.nodeCount; n++) {
                const MT5Mesh_Node* node = &model->model.mesh.nodes[n];
                if ((node->id & 0xFFFF) != 0x81 || (model->model.mesh.nodes[node->parent].id & 0xFFFF) == 0x81 ||
                    model->model.mesh.pose[n].m12 > 0.0f)
                    continue;
                lengths[i] = Vector3Length((Vector3) { world[n].m4, world[n].m5, world[n].m6 });
            }
        }
        CHECK(fabsf(lengths[0] - 1.0f) < 0.01f && fabsf(lengths[1] - 0.23f) < 0.01f,
            "op00 17: the sleeve goes from %.2f to %.2f of its length", lengths[0], lengths[1]);
        CHECK(SCNCutscene_HairValueAt(&player.program, SCNCUTSCENE_HAIR_ANGLES * 3, 340) == 29.0f, "op00 17: the sleeve turns 29 degrees");
        CutscenePlayer_Close(&player);
    }
    // The braid in the slow motions of the cutscenes 7 and 14 isn't where it would be without them
    static const struct { uint32_t cutscene; float speed; } slows[] = { { 7, 0.12f }, { 14, 0.1f } };
    float farthest = 0.0f;
    for (int i = 0; i < 2; i++) {
        if (!TestPlayer_OpenCutscene(context, "01/op00", slows[i].cutscene, NULL, &player))
            continue;
        int32_t sory = TestPlayer_FindCharacter(&player, "SORY");
        if (sory >= 0) {
            uint32_t c = (uint32_t)sory;
            float speed = SCNCutscene_HairSpeedAt(&player.program, player.sequence.characters[c].idValue, 40);
            CHECK(fabsf(speed - slows[i].speed) < 1e-4f, "op00 %u: the hair at %.2f of its speed", slows[i].cutscene, speed);
            int32_t tip = LastNode(&TestPlayer_ModelOf(&player, sory)->model.mesh, 0x78);
            for (uint32_t frame = 20; frame <= 140; frame += 20) {
                Vector3 slow = TipFromStart(&player, c, frame, tip), again = TipFromStart(&player, c, frame, tip);
                uint32_t count = player.program.hairSpeedCount;
                player.program.hairSpeedCount = 0;
                Vector3 fast = TipFromStart(&player, c, frame, tip);
                player.program.hairSpeedCount = count;
                CHECK(Vector3Distance(slow, again) < 1e-5f, "op00 %u: the same braid at %u after a seek", slows[i].cutscene, frame);
                Test_Info("op00 %u at %u: the braid %.3f m away without the slow motion", slows[i].cutscene, frame, Vector3Distance(slow, fast));
                farthest = fmaxf(farthest, Vector3Distance(slow, fast));
            }
        }
        CutscenePlayer_Close(&player);
    }
    CHECK(farthest > 0.05f, "op00: the slow motion moves the braid %.3f m", farthest);
    // The wind in the braids of Shenhua, set before the cutscene 0 of op02 and carried to the next ones
    if (TestPlayer_OpenCutscene(context, "01/op02", 2, NULL, &player)) {
        const SCNCutscene* program = &player.program;
        CHECK(program->hairValueCount > 0 && program->hairValues[0].carried &&
            fabsf(SCNCutscene_HairValueAt(program, SCNCUTSCENE_HAIR_WIND, 0) - 0.075f) < 1e-4f, "op02 2: the wind of before");
        float moved = 0.0f;
        for (uint32_t c = 0; c < player.sequence.characterCount; c++) {
            const CutscenePlayer_Model* model = TestPlayer_ModelOf(&player, (int32_t)c);
            int32_t tip = model != NULL ? LastNode(&model->model.mesh, 0x78) : -1;
            if (tip < 0 || player.cloth[c].sim == NULL)
                continue;
            Vector3 blown = TipFromStart(&player, c, 60, tip);
            uint32_t count = player.program.hairValueCount;
            player.program.hairValueCount = 0;
            moved = fmaxf(moved, Vector3Distance(blown, TipFromStart(&player, c, 60, tip)));
            player.program.hairValueCount = count;
        }
        CHECK(moved > 0.01f && moved < 0.5f, "op02 2: the wind moves the braid %.3f m", moved);
        CutscenePlayer_Close(&player);
    }
    // The wind of the ending rises little by little
    if (TestPlayer_OpenSequence(context, "03/mend", "seqdataE.bin", "ENDAUTH", NULL, &player)) {
        float before = SCNCutscene_HairValueAt(&player.program, SCNCUTSCENE_HAIR_WIND, 400), last = before, highest = before;
        bool rises = true;
        for (uint32_t frame = 401; frame < 700; frame++) {
            float wind = SCNCutscene_HairValueAt(&player.program, SCNCUTSCENE_HAIR_WIND, frame);
            rises = rises && wind >= last;
            if (frame % 20 == 0)
                Test_Info("mend E at %u: wind %.4f", frame, wind);
            last = wind;
            highest = fmaxf(highest, wind);
        }
        CHECK(rises && before == 0.0f && highest > 0.0f, "mend E: the wind rises from %.4f to %.4f", before, highest);
        CutscenePlayer_Close(&player);
    }
    if (TestPlayer_OpenCutscene(context, "03/nbik", 1, NULL, &player)) {
        CHECK(fabsf(SCNCutscene_HairValueAt(&player.program, SCNCUTSCENE_HAIR_WIND_NZM, 1) - 0.2f) < 1e-4f, "nbik 1: the wind in the hair of Nozomi");
        CutscenePlayer_Close(&player);
    }
}

void Test_PlayerCloth(const TestContext* context) {
    if (!TestPlayer_Start(context))
        return;
    CheckCloth(context, 19);
    CheckCloth(context, 8);
    CheckJacket(context);
    CheckSkirt(context);
    CheckClothFlags(context);
    CheckClothReset(context);
    CheckHairValues(context);
    CheckShipRobe(context);
    CheckDefaultCloth(context);
    CheckBraids(context);
    CheckChains(context);
}
