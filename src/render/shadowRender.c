#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "external/glad.h"
#include "render/sceneBuffer.h"
#include "render/shadowRender.h"

#define SHADOWRENDER_MARK   0x80
#define SHADOWRENDER_COUNT  0x7F

static bool g_marking;

void ShadowRender_Mark(bool unshadowed) {
    if (!SceneBuffer_HasStencil())
        return;
    rlDrawRenderBatchActive();
    if (!g_marking) {
        glEnable(GL_STENCIL_TEST);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        g_marking = true;
    }
    glStencilFunc(GL_ALWAYS, unshadowed ? SHADOWRENDER_MARK : 0, 0xFF);
}

void ShadowRender_EndMarks(void) {
    if (!g_marking)
        return;
    rlDrawRenderBatchActive();
    glDisable(GL_STENCIL_TEST);
    g_marking = false;
}

static void DrawTriangles(const Vector3* vertices, uint32_t count, Color color) {
    rlSetTexture(0);
    for (uint32_t i = 0; i + 2 < count; i += 3) {
        rlCheckRenderBatchLimit(3);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(color.r, color.g, color.b, color.a);
        for (uint32_t k = 0; k < 3; k++)
            rlVertex3f(vertices[i + k].x, vertices[i + k].y, vertices[i + k].z);
        rlEnd();
    }
    rlDrawRenderBatchActive();
}

// The whole viewport
static void DrawScreen(Color color) {
    static const Vector3 corners[6] = { { -1, -1, 0.5f }, { 1, -1, 0.5f }, { 1, 1, 0.5f }, { -1, -1, 0.5f }, { 1, 1, 0.5f }, { -1, 1, 0.5f } };
    Matrix projection = rlGetMatrixProjection(), view = rlGetMatrixModelview();
    rlSetMatrixProjection(MatrixIdentity());
    rlSetMatrixModelview(MatrixIdentity());
    rlDisableDepthTest();
    DrawTriangles(corners, 6, color);
    rlEnableDepthTest();
    rlSetMatrixProjection(projection);
    rlSetMatrixModelview(view);
}

static void Begin(void) {
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    glEnable(GL_STENCIL_TEST);
}

static void End(void) {
    glStencilMask(0xFF);
    glDisable(GL_STENCIL_TEST);
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

void ShadowRender_DrawVolume(const Vector3* vertices, uint32_t count, float opacity, const Fog_Settings* fog, float depth) {
    if (count == 0 || opacity <= 0.0f || !SceneBuffer_HasStencil())
        return;
    Begin();
    // The faces behind what is drawn are counted, not those before it: the camera can be inside
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(SHADOWRENDER_COUNT);
    glStencilFunc(GL_EQUAL, 0, SHADOWRENDER_MARK);
    glStencilOpSeparate(GL_BACK, GL_KEEP, GL_INCR_WRAP, GL_KEEP);
    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_DECR_WRAP, GL_KEEP);
    DrawTriangles(vertices, count, WHITE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    // The game darkens the light of the models, before their fog: their color with the fog keeps the part of it
    float part = Fog_Part(fog, depth);
    float color[3] = { 0.0f, 0.0f, 0.0f };
    for (int c = 0; c < 3 && fog != NULL; c++)
        color[c] = Clamp(fog->color[c] * part, 0.0f, 1.0f);
    glStencilMask(0xFF);
    glStencilFunc(GL_NOTEQUAL, SHADOWRENDER_MARK, SHADOWRENDER_COUNT);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    DrawScreen(ColorFromNormalized((Vector4) { color[0], color[1], color[2], opacity }));
    End();
}

void ShadowRender_DrawFlat(const Vector3* vertices, uint32_t count, float opacity, const Fog_Settings* fog) {
    if (count == 0 || opacity <= 0.0f || !SceneBuffer_HasStencil())
        return;
    Begin();
    glStencilFunc(GL_NOTEQUAL, SHADOWRENDER_MARK, SHADOWRENDER_MARK);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    Fog_Begin(fog, false);
    DrawTriangles(vertices, count, Fade(BLACK, opacity));
    Fog_End();
    End();
}
