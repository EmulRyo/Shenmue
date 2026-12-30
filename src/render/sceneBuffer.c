#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "external/glad.h"
#include "core/log.h"
#include "render/sceneBuffer.h"

// OpenGL 4.5 or GL_ARB_clip_control, not loaded by raylib
#define SCENEBUFFER_NEGATIVE_ONE_TO_ONE 0x935E
#define SCENEBUFFER_ZERO_TO_ONE         0x935F
// For the antialiasing, that every OpenGL 3.3 driver has
#define SCENEBUFFER_SAMPLES             4
typedef void (GLAD_API_PTR* ClipControl)(GLenum origin, GLenum depth);

typedef struct {
    GLuint  framebuffer;
    GLuint  color;  // Renderbuffers; 0 if it only has depth
    GLuint  depth;
} Target;

static struct {
    bool        prepared;
    bool        failed;
    bool        active;         // Between SceneBuffer_Begin and SceneBuffer_End
    ClipControl clipControl;    // NULL if the driver doesn't have it: then the depth isn't reversed
    int         width, height;
    bool        stencil;        // Asked for
    bool        hasStencil;     // Of the framebuffers created
    Target      scene;
    Target      saved;          // The depth kept by SceneBuffer_SaveDepth, created the first time
    GLint       savedArea[4];   // The part of the viewport saved: its corner and its size
    Matrix      screen;         // Of the 2D drawing: the scale of the screen
} g_buffer;

static void FreeTarget(Target* target) {
    if (target->framebuffer != 0)
        glDeleteFramebuffers(1, &target->framebuffer);
    if (target->color != 0)
        glDeleteRenderbuffers(1, &target->color);
    if (target->depth != 0)
        glDeleteRenderbuffers(1, &target->depth);
    *target = (Target) { 0 };
}

static GLuint CreateRenderbuffer(GLenum format, GLenum attachment) {
    GLuint buffer = 0;
    glGenRenderbuffers(1, &buffer);
    glBindRenderbuffer(GL_RENDERBUFFER, buffer);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, SCENEBUFFER_SAMPLES, format, g_buffer.width, g_buffer.height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, buffer);
    return buffer;
}

// Leaves its framebuffer bound
static bool CreateTarget(Target* target, bool color) {
    glGenFramebuffers(1, &target->framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
    target->depth = g_buffer.hasStencil ? CreateRenderbuffer(GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT) :
        CreateRenderbuffer(GL_DEPTH_COMPONENT32F, GL_DEPTH_ATTACHMENT);
    if (color)
        target->color = CreateRenderbuffer(GL_RGBA8, GL_COLOR_ATTACHMENT0);
    else {
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static void FreeTargets(void) {
    FreeTarget(&g_buffer.scene);
    FreeTarget(&g_buffer.saved);
    g_buffer.width = g_buffer.height = 0;
}

static void CopyToWindow(void) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_buffer.scene.framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, g_buffer.width, g_buffer.height, 0, 0, g_buffer.width, g_buffer.height, GL_COLOR_BUFFER_BIT,
        GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// The scene buffer at the size of the window
static bool Prepare(int width, int height) {
    if (g_buffer.failed || width <= 0 || height <= 0)
        return false;
    if (g_buffer.width == width && g_buffer.height == height && g_buffer.hasStencil == g_buffer.stencil)
        return true;
    if (!g_buffer.prepared) {
        g_buffer.prepared = true;
        g_buffer.clipControl = (ClipControl)rlGetProcAddress("glClipControl");
        if (g_buffer.clipControl == NULL)
            Log_Warning("[SceneBuffer]: No glClipControl, the depth isn't reversed\n");
    }
    FreeTargets();
    g_buffer.width = width;
    g_buffer.height = height;
    g_buffer.hasStencil = g_buffer.stencil;
    while (glGetError() != GL_NO_ERROR);
    bool created = CreateTarget(&g_buffer.scene, true);
    // The window needs the same format to copy a multisampled framebuffer to it
    if (created)
        CopyToWindow();
    GLenum error = glGetError();
    if (!created || error != GL_NO_ERROR) {
        Log_Error("[SceneBuffer]: Can't create the framebuffer of %dx%d with %d samples (error 0x%X)\n", width, height,
            SCENEBUFFER_SAMPLES, error);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        FreeTargets();
        g_buffer.failed = true;
        return false;
    }
    return true;
}

static bool IsReversed(void) {
    return g_buffer.active && g_buffer.clipControl != NULL;
}

void SceneBuffer_Begin(Color background) {
    rlDrawRenderBatchActive();
    if (!Prepare(GetRenderWidth(), GetRenderHeight()))
        return;
    g_buffer.active = true;
    g_buffer.screen = rlGetMatrixModelview();
    glBindFramebuffer(GL_FRAMEBUFFER, g_buffer.scene.framebuffer);
    const GLfloat color[4] = { background.r / 255.0f, background.g / 255.0f, background.b / 255.0f, background.a / 255.0f };
    const GLfloat depth = IsReversed() ? 0.0f : 1.0f;
    glClearBufferfv(GL_COLOR, 0, color);
    if (g_buffer.hasStencil) {
        glStencilMask(0xFF);
        glClearBufferfi(GL_DEPTH_STENCIL, 0, depth, 0);
    } else
        glClearBufferfv(GL_DEPTH, 0, &depth);
}

void SceneBuffer_End(void) {
    if (!g_buffer.active)
        return;
    rlDrawRenderBatchActive();
    CopyToWindow();
    g_buffer.active = false;
}

void SceneBuffer_Begin3D(double right, double top, double nearPlane, double farPlane) {
    rlDrawRenderBatchActive();
    // From 1 at the near plane to 0 at the far one if it is reversed, else from -1 to 1
    double range = farPlane - nearPlane;
    double scale = IsReversed() ? nearPlane / range : -(farPlane + nearPlane) / range;
    double offset = (IsReversed() ? 1.0 : -2.0) * farPlane * nearPlane / range;
    rlSetMatrixProjection((Matrix) {
        (float)(1.0 / right), 0.0f, 0.0f, 0.0f,
        0.0f, (float)(1.0 / top), 0.0f, 0.0f,
        0.0f, 0.0f, (float)scale, (float)offset,
        0.0f, 0.0f, -1.0f, 0.0f });
    if (IsReversed())
        g_buffer.clipControl(GL_LOWER_LEFT, SCENEBUFFER_ZERO_TO_ONE);
    glDepthFunc(IsReversed() ? GL_GEQUAL : GL_LEQUAL);
}

void SceneBuffer_End3D(void) {
    rlDrawRenderBatchActive();
    // As raylib draws the rest
    if (IsReversed())
        g_buffer.clipControl(GL_LOWER_LEFT, SCENEBUFFER_NEGATIVE_ONE_TO_ONE);
    glDepthFunc(GL_LEQUAL);
    // EndMode3D gives the scale of the screen back only if it draws in the window
    if (g_buffer.active) {
        rlLoadIdentity();
        rlMultMatrixf(MatrixToFloat(g_buffer.screen));
    }
}

// Copies the depth of the saved area, and draws again in the scene
static void CopyDepth(const Target* source, const Target* target) {
    const GLint* area = g_buffer.savedArea;
    GLint right = area[0] + area[2], top = area[1] + area[3];
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source->framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target->framebuffer);
    glBlitFramebuffer(area[0], area[1], right, top, area[0], area[1], right, top, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, g_buffer.scene.framebuffer);
}

// The part of the viewport of an area of the clip space, with a margin of a pixel
static void SetSavedArea(const float area[4]) {
    GLint view[4];
    glGetIntegerv(GL_VIEWPORT, view);
    for (int axis = 0; axis < 2; axis++) {
        float size = (float)view[axis + 2];
        float low = area != NULL ? floorf((area[axis] * 0.5f + 0.5f) * size) - 1.0f : 0.0f;
        float high = area != NULL ? ceilf((area[axis + 2] * 0.5f + 0.5f) * size) + 1.0f : size;
        low = Clamp(low, 0.0f, size);
        high = Clamp(high, low, size);
        g_buffer.savedArea[axis] = view[axis] + (GLint)low;
        g_buffer.savedArea[axis + 2] = (GLint)high - (GLint)low;
    }
}

bool SceneBuffer_SaveDepth(const float area[4]) {
    if (!g_buffer.active)
        return false;
    if (g_buffer.saved.framebuffer == 0 && !CreateTarget(&g_buffer.saved, false)) {
        Log_Error("[SceneBuffer]: Can't create the copy of the depth\n");
        glBindFramebuffer(GL_FRAMEBUFFER, g_buffer.scene.framebuffer);
        FreeTarget(&g_buffer.saved);
        return false;
    }
    rlDrawRenderBatchActive();
    SetSavedArea(area);
    CopyDepth(&g_buffer.scene, &g_buffer.saved);
    return true;
}

void SceneBuffer_RestoreDepth(void) {
    rlDrawRenderBatchActive();
    CopyDepth(&g_buffer.saved, &g_buffer.scene);
}

void SceneBuffer_SetStencil(bool stencil) {
    g_buffer.stencil = stencil;
}

bool SceneBuffer_HasStencil(void) {
    return g_buffer.active && g_buffer.hasStencil;
}

void SceneBuffer_Unload(void) {
    FreeTargets();
}
