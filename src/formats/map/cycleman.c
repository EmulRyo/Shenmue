#include <stdlib.h>
#include <string.h>
#include "core/bytes.h"
#include "core/file.h"
#include "formats/map/cycleman.h"

#define CYCLEMAN_HEADER_SIZE    8   // MOBJ and the number of sections
#define CYCLEMAN_SECTION_SIZE   8   // ID and offset
#define CYCLEMAN_SHOPS_HEADER   12  // SHF2, the map ID and the number of shops
#define CYCLEMAN_SHOP_SIZE      72

static void ReadId(const uint8_t* p, char id[CYCLEMAN_ID_SIZE]) {
    memcpy(id, p, 4);
    id[4] = '\0';
}

static void ReadFloats(const uint8_t* p, float* values, int count) {
    for (int i = 0; i < count; i++)
        values[i] = Bytes_ReadF32(p + 4 * i);
}

static void ReadShop(const uint8_t* p, CYCLEMAN_Shop* shop) {
    ReadId(p, shop->shutter);
    ReadId(p + 0x04, shop->shop);
    ReadFloats(p + 0x08, shop->shutterPosition, 3);
    ReadFloats(p + 0x14, shop->shopPosition, 3);
    shop->angle = Bytes_ReadF32(p + 0x20);
    shop->unknown1 = Bytes_ReadF32(p + 0x24);
    shop->height = Bytes_ReadF32(p + 0x28);
    shop->opens = (int32_t)Bytes_ReadU32(p + 0x2C);
    shop->closes = (int32_t)Bytes_ReadU32(p + 0x30);
    shop->unknown2 = (int32_t)Bytes_ReadU32(p + 0x34);
    ReadFloats(p + 0x38, shop->point, 3);
    shop->pointAngle = Bytes_ReadF32(p + 0x44);
}

// The SHF2 block of the section SHUT, if any. Returns false if it is invalid
static bool ReadShops(CYCLEMAN_File* file) {
    const CYCLEMAN_Section* section = CYCLEMAN_FindSection(file, "SHUT");
    if (section == NULL)
        return true;
    const uint8_t* block = file->data + section->offset;
    if (section->size < CYCLEMAN_SHOPS_HEADER || memcmp(block, "SHF2", 4) != 0)
        return false;
    uint32_t count = Bytes_ReadU32(block + 8);
    if (count > (section->size - CYCLEMAN_SHOPS_HEADER) / CYCLEMAN_SHOP_SIZE)
        return false;
    file->shops = calloc(count + 1, sizeof(CYCLEMAN_Shop));
    if (file->shops == NULL)
        return false;
    ReadId(block + 4, file->shopArea);
    for (uint32_t i = 0; i < count; i++)
        ReadShop(block + CYCLEMAN_SHOPS_HEADER + i * CYCLEMAN_SHOP_SIZE, &file->shops[i]);
    file->shopCount = count;
    return true;
}

bool CYCLEMAN_Read(const uint8_t* data, size_t size, CYCLEMAN_File* file) {
    memset(file, 0, sizeof(*file));
    if (data == NULL || size < CYCLEMAN_HEADER_SIZE || memcmp(data, "MOBJ", 4) != 0)
        return false;
    uint32_t count = Bytes_ReadU32(data + 4);
    if (count > (size - CYCLEMAN_HEADER_SIZE) / CYCLEMAN_SECTION_SIZE)
        return false;
    file->data = malloc(size);
    file->sections = calloc(count + 1, sizeof(CYCLEMAN_Section));
    if (file->data == NULL || file->sections == NULL) {
        CYCLEMAN_Free(file);
        return false;
    }
    memcpy(file->data, data, size);
    file->size = size;
    uint32_t end = CYCLEMAN_HEADER_SIZE + count * CYCLEMAN_SECTION_SIZE;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* entry = data + CYCLEMAN_HEADER_SIZE + i * CYCLEMAN_SECTION_SIZE;
        CYCLEMAN_Section* section = &file->sections[i];
        ReadId(entry, section->id);
        section->offset = Bytes_ReadU32(entry + 4);
        uint32_t next = i + 1 < count ? Bytes_ReadU32(entry + CYCLEMAN_SECTION_SIZE + 4) : (uint32_t)size;
        if (section->offset < end || section->offset > next || next > size) {
            CYCLEMAN_Free(file);
            return false;
        }
        section->size = next - section->offset;
    }
    file->sectionCount = count;
    if (!ReadShops(file)) {
        CYCLEMAN_Free(file);
        return false;
    }
    return true;
}

bool CYCLEMAN_Load(const char* filepath, CYCLEMAN_File* file) {
    size_t size = 0;
    uint8_t* data = File_LoadToMemoryDecompressed(filepath, &size);
    bool ok = data != NULL && CYCLEMAN_Read(data, size, file);
    free(data);
    if (!ok)
        memset(file, 0, sizeof(*file));
    return ok;
}

void CYCLEMAN_Free(CYCLEMAN_File* file) {
    free(file->data);
    free(file->sections);
    free(file->shops);
    memset(file, 0, sizeof(*file));
}

const CYCLEMAN_Section* CYCLEMAN_FindSection(const CYCLEMAN_File* file, const char* id) {
    for (uint32_t i = 0; i < file->sectionCount; i++) {
        if (strcmp(file->sections[i].id, id) == 0)
            return &file->sections[i];
    }
    return NULL;
}

bool CYCLEMAN_ShopOpen(const CYCLEMAN_Shop* shop, int minutes) {
    return minutes >= shop->opens && minutes < shop->closes;
}
