#include <raylib.h>
#include <rlgl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/pictureFile.h"
#include "core/file.h"
#include "core/log.h"
#include "formats/texture/dds.h"
#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"

#define BLOCK_SIZE  8   // Bytes of a block of 4x4 pixels

static void Write32(uint8_t* data, size_t offset, uint32_t value) {
    for (int b = 0; b < 4; b++)
        data[offset + b] = (uint8_t)(value >> (b * 8));
}

static void WriteHeader(uint8_t* header, uint32_t width, uint32_t height, uint32_t dataSize) {
    memset(header, 0, DDS_HEADER_SIZE);
    memcpy(header, "DDS ", 4);
    Write32(header, 0x04, DDS_HEADER_SIZE - 4);
    Write32(header, 0x08, 0x81007);     // Caps, height, width, pixel format and linear size
    Write32(header, 0x0C, height);
    Write32(header, 0x10, width);
    Write32(header, 0x14, dataSize);
    Write32(header, 0x4C, 32);          // Size of the pixel format
    Write32(header, 0x50, 0x4);         // It has a FourCC
    memcpy(header + 0x54, "DXT1", 4);
    Write32(header, 0x6C, 0x1000);      // Texture
}

// Compresses RGBA pixels. The blocks past the right and bottom edges repeat the last pixels
static void Compress(const uint8_t* rgba, int width, int height, uint8_t* blocks) {
    for (int y = 0; y < height; y += 4) {
        for (int x = 0; x < width; x += 4) {
            uint8_t pixels[4 * 4 * 4];
            for (int p = 0; p < 16; p++) {
                int px = x + p % 4, py = y + p / 4;
                px = px < width ? px : width - 1;
                py = py < height ? py : height - 1;
                memcpy(pixels + p * 4, rgba + ((size_t)py * width + px) * 4, 4);
            }
            stb_compress_dxt_block(blocks, pixels, 0, STB_DXT_HIGHQUAL);
            blocks += BLOCK_SIZE;
        }
    }
}

bool PictureFile_Save(const char* path, Image image) {
    if (image.data == NULL || image.width <= 0 || image.height <= 0)
        return false;
    char part[1200];
    if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return false;
    size_t dataSize = (size_t)((image.width + 3) / 4) * ((image.height + 3) / 4) * BLOCK_SIZE;
    uint8_t* file = malloc(DDS_HEADER_SIZE + dataSize);
    Color* pixels = LoadImageColors(image);
    bool saved = false;
    if (file != NULL && pixels != NULL) {
        WriteHeader(file, (uint32_t)image.width, (uint32_t)image.height, (uint32_t)dataSize);
        Compress((const uint8_t*)pixels, image.width, image.height, file + DDS_HEADER_SIZE);
        saved = File_Save(part, file, DDS_HEADER_SIZE + dataSize);
        if (saved) {
            remove(path);
            saved = rename(part, path) == 0;
        }
        if (!saved)
            remove(part);
    }
    UnloadImageColors(pixels);
    free(file);
    return saved;
}

bool PictureFile_Convert(const char* png, const char* path) {
    Image image = LoadImage(png);
    bool saved = PictureFile_Save(path, image);
    UnloadImage(image);
    if (saved)
        remove(png);
    return saved;
}

bool PictureFile_Load(const char* path, Texture2D* texture) {
    size_t size;
    uint8_t* file = File_LoadToMemoryEx(path, &size);
    if (file == NULL)
        return false;
    DDS_Info info;
    *texture = (Texture2D) { 0 };
    if (DDS_ReadInfo(file, size, &info) && info.format == DDS_FORMAT_BC1 && info.faces == 1) {
        texture->id = rlLoadTexture(file + info.dataOffset, (int)info.width, (int)info.height, PIXELFORMAT_COMPRESSED_DXT1_RGB, 1);
        texture->width = (int)info.width;
        texture->height = (int)info.height;
        texture->mipmaps = 1;
        texture->format = PIXELFORMAT_COMPRESSED_DXT1_RGB;
    }
    else
        Log_Error("[Pictures]: %s isn't a picture\n", path);
    free(file);
    return texture->id != 0;
}
