#ifndef __CYCLEMAN_H__
#define __CYCLEMAN_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// CYCLEMAN.BIN (scene/0N/d000, jomo and mfsy, and misc/cm_d000.bin, cm_jomo.bin and cm_mfsy.bin): the objects that the
// game moves through the day in a map. A MOBJ header with a list of sections (a 4-character ID, often a map ID, and the
// offset of its data), then their data. The section SHUT of d000 is the SHF2 block of the shops seen from the street:
// for each one, a shutter and the inside of the shop (characters of the CHARA script of the package shuki), placed in
// the map and shown by the opening hours of the shop

#define CYCLEMAN_ID_SIZE 5

typedef struct {
    char        id[CYCLEMAN_ID_SIZE];   // e.g. "D000", "SHUT"
    uint32_t    offset;                 // In the file
    uint32_t    size;                   // To the next section or to the end of the file
} CYCLEMAN_Section;

// A shop of the SHF2 block (72 bytes)
typedef struct {
    char        shutter[CYCLEMAN_ID_SIZE];  // Character ID of the shutter, e.g. "BS01"
    char        shop[CYCLEMAN_ID_SIZE];     // Character ID of the inside of the shop, e.g. "BN01"; empty if none
    float       shutterPosition[3];
    float       shopPosition[3];            // (0, 0, 0) if there is no inside
    float       angle;                      // Degrees around the vertical axis, of the shutter and of the inside
    float       unknown1;                   // Always 0
    float       height;                     // Of the shutter (1 to 2.4)
    int32_t     opens;                      // Minutes from midnight (e.g. 600, 10:00)
    int32_t     closes;                     // Minutes from midnight (e.g. 1200, 20:00)
    int32_t     unknown2;                   // 0, 6 or 15
    float       point[3];                   // Unknown point in front of the shop, (0, 0, 0) in most
    float       pointAngle;                 // Degrees, with the point
} CYCLEMAN_Shop;

typedef struct {
    uint8_t*            data;
    size_t              size;
    uint32_t            sectionCount;
    CYCLEMAN_Section*   sections;
    char                shopArea[CYCLEMAN_ID_SIZE]; // Map of the SHF2 block (e.g. "D000"), empty if none
    uint32_t            shopCount;
    CYCLEMAN_Shop*      shops;
} CYCLEMAN_File;

// Reads the file from memory (the data is copied)
bool CYCLEMAN_Read(const uint8_t* data, size_t size, CYCLEMAN_File* file);
// Loads a file (gzipped or not)
bool CYCLEMAN_Load(const char* filepath, CYCLEMAN_File* file);
void CYCLEMAN_Free(CYCLEMAN_File* file);
// The section of an ID, NULL if none
const CYCLEMAN_Section* CYCLEMAN_FindSection(const CYCLEMAN_File* file, const char* id);
// The shop is open at an hour of the day (minutes from midnight): from its opening to its closing minute
bool CYCLEMAN_ShopOpen(const CYCLEMAN_Shop* shop, int minutes);

#endif
