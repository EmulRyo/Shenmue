#include <stddef.h>
#include "external/glad.h"
#include "core/log.h"
#include "shell/glass.h"

// The scene at its size, then each half of the previous one
#define GLASS_LEVELS 5

typedef struct {
    GLuint  texture;
    GLuint  framebuffer;
    int     width, height;
} Target;

static struct {
    bool    failed;
    int     width, height;
    Target  levels[GLASS_LEVELS];
    Target  blurred;        // At the size of the level 1
    Target  cover;
    GLuint  vertexArray;
    GLuint  down, up;       // Programs
} g_glass;

// A triangle over the whole target, without buffers
static const char* g_vertex =
    "#version 330\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
    "    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// texel: half a pixel of the source
static const char* g_down =
    "#version 330\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "uniform sampler2D source;\n"
    "uniform vec2 texel;\n"
    "void main() {\n"
    "    vec3 sum = texture(source, uv).rgb * 4.0;\n"
    "    sum += texture(source, uv - texel).rgb + texture(source, uv + texel).rgb;\n"
    "    sum += texture(source, uv + vec2(texel.x, -texel.y)).rgb + texture(source, uv + vec2(-texel.x, texel.y)).rgb;\n"
    "    color = vec4(sum / 8.0, 1.0);\n"
    "}\n";

static const char* g_up =
    "#version 330\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "uniform sampler2D source;\n"
    "uniform vec2 texel;\n"
    "void main() {\n"
    "    vec2 t = texel;\n"
    "    vec3 sum = texture(source, uv + vec2(-2.0 * t.x, 0.0)).rgb + texture(source, uv + vec2(2.0 * t.x, 0.0)).rgb;\n"
    "    sum += texture(source, uv + vec2(0.0, -2.0 * t.y)).rgb + texture(source, uv + vec2(0.0, 2.0 * t.y)).rgb;\n"
    "    sum += 2.0 * (texture(source, uv + t).rgb + texture(source, uv - t).rgb);\n"
    "    sum += 2.0 * (texture(source, uv + vec2(t.x, -t.y)).rgb + texture(source, uv + vec2(-t.x, t.y)).rgb);\n"
    "    color = vec4(sum / 12.0, 1.0);\n"
    "}\n";

static GLuint CompileProgram(const char* fragmentCode) {
    const char* codes[2] = { g_vertex, fragmentCode };
    const GLenum types[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    GLuint program = glCreateProgram();
    for (int i = 0; i < 2; i++) {
        GLuint shader = glCreateShader(types[i]);
        glShaderSource(shader, 1, &codes[i], NULL);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char text[512] = "";
        glGetProgramInfoLog(program, sizeof(text), NULL, text);
        Log_Error("[Glass]: %s\n", text);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

static void FreeTarget(Target* target) {
    if (target->framebuffer != 0)
        glDeleteFramebuffers(1, &target->framebuffer);
    if (target->texture != 0)
        glDeleteTextures(1, &target->texture);
    *target = (Target) { 0 };
}

static bool CreateTarget(Target* target, int width, int height) {
    target->width = width > 1 ? width : 1;
    target->height = height > 1 ? height : 1;
    glGenTextures(1, &target->texture);
    glBindTexture(GL_TEXTURE_2D, target->texture);
    // The format of the window, as the copy of its multisampled pixels needs
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, target->width, target->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &target->framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return complete;
}

static void FreeLevels(void) {
    for (int i = 0; i < GLASS_LEVELS; i++)
        FreeTarget(&g_glass.levels[i]);
    FreeTarget(&g_glass.blurred);
    g_glass.width = g_glass.height = 0;
}

// The targets at the size of the window, and the programs the first time
static bool Prepare(int width, int height) {
    if (g_glass.failed || width <= 0 || height <= 0)
        return false;
    if (g_glass.down == 0) {
        g_glass.down = CompileProgram(g_down);
        g_glass.up = CompileProgram(g_up);
        glGenVertexArrays(1, &g_glass.vertexArray);
        g_glass.failed = g_glass.down == 0 || g_glass.up == 0;
    }
    if (g_glass.failed || (g_glass.width == width && g_glass.height == height))
        return !g_glass.failed;
    FreeLevels();
    bool created = true;
    for (int i = 0; i < GLASS_LEVELS; i++)
        created = CreateTarget(&g_glass.levels[i], width >> i, height >> i) && created;
    created = CreateTarget(&g_glass.blurred, width >> 1, height >> 1) && created;
    if (!created) {
        Log_Error("[Glass]: Can't create the framebuffers of %dx%d\n", width, height);
        FreeLevels();
        g_glass.failed = true;
        return false;
    }
    g_glass.width = width;
    g_glass.height = height;
    return true;
}

static void Pass(GLuint program, const Target* source, const Target* target) {
    glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
    glViewport(0, 0, target->width, target->height);
    glUseProgram(program);
    glBindTexture(GL_TEXTURE_2D, source->texture);
    glUniform1i(glGetUniformLocation(program, "source"), 0);
    glUniform2f(glGetUniformLocation(program, "texel"), 0.5f / source->width, 0.5f / source->height);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

bool Glass_Capture(int width, int height) {
    if (!Prepare(width, height))
        return false;
    GLboolean blend = glIsEnabled(GL_BLEND), depth = glIsEnabled(GL_DEPTH_TEST), cull = glIsEnabled(GL_CULL_FACE);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint viewport[4], vertexArray, program;
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);

    // Resolves the samples of the window: the sizes must be the same
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_glass.levels[0].framebuffer);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(g_glass.vertexArray);
    for (int i = 1; i < GLASS_LEVELS; i++)
        Pass(g_glass.down, &g_glass.levels[i - 1], &g_glass.levels[i]);
    for (int i = GLASS_LEVELS - 1; i > 1; i--)
        Pass(g_glass.up, &g_glass.levels[i], i > 2 ? &g_glass.levels[i - 1] : &g_glass.blurred);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray((GLuint)vertexArray);
    glUseProgram((GLuint)program);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (blend)
        glEnable(GL_BLEND);
    if (depth)
        glEnable(GL_DEPTH_TEST);
    if (cull)
        glEnable(GL_CULL_FACE);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
    return true;
}

unsigned int Glass_Texture(int width, int height) {
    return Prepare(width, height) ? g_glass.blurred.texture : 0;
}

bool Glass_SaveCover(int width, int height) {
    if (g_glass.width == 0 || width <= 0 || height <= 0)
        return false;
    if (g_glass.cover.width != width || g_glass.cover.height != height) {
        FreeTarget(&g_glass.cover);
        if (!CreateTarget(&g_glass.cover, width, height)) {
            FreeTarget(&g_glass.cover);
            return false;
        }
    }
    // Above the center of the window, where the faces are, without the black bars and the subtitles of the cutscenes
    int sourceHeight = g_glass.height * 11 / 20, sourceWidth = sourceHeight * width / height;
    if (sourceWidth > g_glass.width) {
        sourceWidth = g_glass.width;
        sourceHeight = g_glass.width * height / width;
    }
    int x = (g_glass.width - sourceWidth) / 2, y = (g_glass.height - sourceHeight) * 3 / 4;
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_glass.levels[0].framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_glass.cover.framebuffer);
    glBlitFramebuffer(x, y, x + sourceWidth, y + sourceHeight, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
    return true;
}

unsigned int Glass_Cover(void) {
    return g_glass.cover.texture;
}

void Glass_Unload(void) {
    FreeLevels();
    FreeTarget(&g_glass.cover);
    if (g_glass.down != 0)
        glDeleteProgram(g_glass.down);
    if (g_glass.up != 0)
        glDeleteProgram(g_glass.up);
    if (g_glass.vertexArray != 0)
        glDeleteVertexArrays(1, &g_glass.vertexArray);
    g_glass.down = g_glass.up = g_glass.vertexArray = 0;
}
