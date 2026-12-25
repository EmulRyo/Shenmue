#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <raylib.h>
#include <external/sinfl.h>
#include "core/bytes.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"

uint8_t* File_LoadToMemoryEx(const char* filepath, size_t* outSize) {
    FS_File* file = FS_Open(filepath);
    if (file == NULL) {
        Log_Error("[File_LoadToMemory] Error: Open file %s\n", filepath);
        return NULL;
    }

    // allocate memory to contain the whole file:
    size_t size = (size_t)FS_Size(file);
    uint8_t* buffer = (uint8_t*)malloc(size > 0 ? size : 1);
    if (buffer == NULL) {
        Log_Error("[File_LoadToMemory] Error: Memory allocation\n");
        FS_Close(file);
        return NULL;
    }

    // copy the file into the buffer:
    size_t read = FS_Read(file, buffer, size);
    FS_Close(file);
    if (read != size) {
        Log_Error("[File_LoadToMemory] Error: Read file %s\n", filepath);
        free(buffer);
        return NULL;
    }

    if (outSize != NULL)
        *outSize = size;

    return buffer;
}

uint8_t* File_LoadToMemory(const char* filepath) {
    return File_LoadToMemoryEx(filepath, NULL);
}

const char* File_ExtensionFromMagic(const uint8_t* buffer, size_t size) {
    if (size >= 12) {
        if (memcmp(buffer, "RIFF", 4) == 0 && memcmp(buffer + 8, "WAVE", 4) == 0) return "wav";
        if (memcmp(buffer, "RIFF", 4) == 0 && memcmp(buffer + 8, "XWMA", 4) == 0) return "xwm";
    }
    if (size >= 4) {
        if (memcmp(buffer, "DXBC", 4) == 0) return "hlsl";
        if (memcmp(buffer, "CHRS", 4) == 0) return "chrt";
        if (memcmp(buffer, "HRCM", 4) == 0) return "mt5";
        if (memcmp(buffer, "SCNF", 4) == 0) return "scnf";
        if (memcmp(buffer, "DTPK", 4) == 0) return "snd";
        if (memcmp(buffer, "TRCK", 4) == 0) return "auth";
        if (memcmp(buffer, "PAKF", 4) == 0) return "pkf";
        if (memcmp(buffer, "PAKS", 4) == 0) return "pks";
        if (memcmp(buffer, "TEXN", 4) == 0) return "spr";
        if (memcmp(buffer, "SCRL", 4) == 0) return "spr";
        if (memcmp(buffer, "GBIX", 4) == 0) return "pvr";
        if (memcmp(buffer, "PVRT", 4) == 0) return "pvr";
    }
    if (size >= 3) {
        if (memcmp(buffer, "DDS", 3) == 0) return "dds";
        if (memcmp(buffer, "AFS", 3) == 0) return "afs";
        if (memcmp(buffer, "IDX", 3) == 0) return "idx";
    }
    return NULL;
}

bool File_IsGzip(const uint8_t* buffer, size_t size) {
    return size >= 18 && buffer[0] == 0x1F && buffer[1] == 0x8B && buffer[2] == 0x08;
}

#define MAX_DECOMPRESSED_SIZE   (64 * 1024 * 1024)

// Decompresses DEFLATE data, as DecompressData of raylib, which wipes its buffer of the maximum size for each file (tens of
// milliseconds): here only the memory written is touched. The decompression doesn't check the size of its output well
// enough to give it a buffer of the size of the file
static uint8_t* Inflate(const uint8_t* data, size_t size, size_t* outSize) {
    uint8_t* buffer = malloc(MAX_DECOMPRESSED_SIZE);
    if (buffer == NULL)
        return NULL;
    int decompressed = sinflate(buffer, MAX_DECOMPRESSED_SIZE, data, (int)size);
    uint8_t* result = decompressed > 0 ? malloc((size_t)decompressed) : NULL;
    if (result != NULL) {
        memcpy(result, buffer, (size_t)decompressed);
        *outSize = (size_t)decompressed;
    }
    free(buffer);
    return result;
}

uint8_t* File_GzipDecompress(const uint8_t* buffer, size_t size, size_t* outSize) {
    if (!File_IsGzip(buffer, size))
        return NULL;

    // Skip the optional fields of the gzip header
    uint8_t flags = buffer[3];
    size_t pos = 10;
    if (flags & 0x04) { // FEXTRA
        if (pos + 2 > size) return NULL;
        pos += 2 + Bytes_ReadU16(buffer + pos);
    }
    if (flags & 0x08) { // FNAME
        while (pos < size && buffer[pos] != '\0') pos++;
        pos++;
    }
    if (flags & 0x10) { // FCOMMENT
        while (pos < size && buffer[pos] != '\0') pos++;
        pos++;
    }
    if (flags & 0x02) // FHCRC
        pos += 2;
    if (pos + 8 > size) {
        Log_Error("[File_GzipDecompress] Error: Invalid gzip header\n");
        return NULL;
    }

    // The trailer contains the CRC32 and the uncompressed size (modulo 2^32)
    const uint8_t* trailer = buffer + size - 8;
    uint32_t expectedSize = Bytes_ReadU32(trailer + 4);

    size_t decompressedSize = 0;
    uint8_t* data = Inflate(buffer + pos, size - 8 - pos, &decompressedSize);
    if (data == NULL || decompressedSize != expectedSize) {
        Log_Error("[File_GzipDecompress] Error: Decompressed %u bytes, expected %u\n", (unsigned)decompressedSize, expectedSize);
        free(data);
        return NULL;
    }

    if (outSize != NULL)
        *outSize = decompressedSize;
    return data;
}

uint8_t* File_LoadToMemoryDecompressed(const char* filepath, size_t* outSize) {
    size_t size = 0;
    uint8_t* buffer = File_LoadToMemoryEx(filepath, &size);
    if (buffer == NULL || !File_IsGzip(buffer, size)) {
        if (outSize != NULL)
            *outSize = size;
        return buffer;
    }

    uint8_t* data = File_GzipDecompress(buffer, size, outSize);
    free(buffer);
    return data;
}

bool File_Save(const char* filepath, const uint8_t* buffer, size_t size) {
    FILE* file = fopen(filepath, "wb");
    if (file == NULL) {
        Log_Error("[File_Save] Error: Creating file %s\n",filepath);
        return false;
    }
    size_t written = fwrite(buffer, 1, size, file);
    fclose(file);
    return written == size;
}

const char* File_GetFilename(const char* filepath) {
    const char* lastSlash = strrchr(filepath, '/');
    const char* lastBackslash = strrchr(filepath, '\\');
    if (lastBackslash != NULL && (lastSlash == NULL || lastBackslash > lastSlash))
        lastSlash = lastBackslash;
    return lastSlash != NULL ? lastSlash + 1 : filepath;
}

void File_GetOutputFolder(const char* filepath, const char* outputPath, char* outputFolder, size_t size) {
    const char* filename = File_GetFilename(filepath);
    const char* lastDot = strrchr(filename, '.');
    int basenameLength = (int)(lastDot != NULL ? lastDot - filename : strlen(filename));

    if (outputPath != NULL && strlen(outputPath) > 0)
        snprintf(outputFolder, size, "%s/%.*s", outputPath, basenameLength, filename);
    else
        snprintf(outputFolder, size, "%.*s%.*s", (int)(filename - filepath), filepath, basenameLength, filename);
}

void File_GetBaseName(const char* filepath, char* name, size_t size) {
    snprintf(name, size, "%s", File_GetFilename(filepath));
    bool gzip = false;
    for (int i = 0; i < 2; i++) {
        char* dot = strrchr(name, '.');
        if (dot == NULL || dot == name)
            break;
        if (i == 0)
            gzip = strcmp(dot, ".gz") == 0 || strcmp(dot, ".GZ") == 0;
        *dot = '\0';
        if (!gzip)
            break;
    }
}

void File_SanitizeName(char* name) {
    for (char* c = name; *c != '\0'; c++) {
        if (strchr("<>:\"/\\|?*", *c) != NULL || (unsigned char)*c < 0x20)
            *c = '_';
    }
}
