#include <string.h>
#include "external/glad.h"
#include "render/gpuMemory.h"

// The names are given in order from 1: the search ends after this many without an object
#define UNUSED_NAMES    20000

static size_t LevelBytes(GLint level) {
    static const GLenum channels[] = { GL_TEXTURE_RED_SIZE, GL_TEXTURE_GREEN_SIZE, GL_TEXTURE_BLUE_SIZE, GL_TEXTURE_ALPHA_SIZE,
        GL_TEXTURE_DEPTH_SIZE };
    GLint width = 0, height = 0, compressed = 0, bits = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &height);
    if (width <= 0 || height <= 0)
        return 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_COMPRESSED, &compressed);
    if (compressed) {
        GLint size = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size);
        return (size_t)size;
    }
    for (int c = 0; c < 5; c++) {
        GLint channel = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, channels[c], &channel);
        bits += channel;
    }
    return (size_t)width * height * bits / 8;
}

void GpuMemory_Get(GpuMemory* memory) {
    memset(memory, 0, sizeof(*memory));
    GLint texture, buffer, renderbuffer;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
    for (GLuint id = 1, last = 0; id < last + UNUSED_NAMES; id++) {
        if (glIsTexture(id)) {
            last = id;
            glBindTexture(GL_TEXTURE_2D, id);
            memory->textures++;
            for (GLint level = 0; level < 16; level++) {
                size_t bytes = LevelBytes(level);
                if (bytes == 0)
                    break;
                memory->textureBytes += bytes;
            }
        }
        if (glIsBuffer(id)) {
            last = id;
            GLint size = 0;
            glBindBuffer(GL_ARRAY_BUFFER, id);
            glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
            memory->buffers++;
            memory->bufferBytes += (size_t)size;
        }
        if (glIsRenderbuffer(id)) {
            last = id;
            GLint width = 0, height = 0, samples = 0;
            glBindRenderbuffer(GL_RENDERBUFFER, id);
            glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &width);
            glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &height);
            glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES, &samples);
            memory->renderbuffers++;
            // 32 bits for the color or for the depth
            memory->renderbufferBytes += (size_t)width * height * (samples > 0 ? samples : 1) * 4;
        }
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)texture);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)buffer);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)renderbuffer);
}
