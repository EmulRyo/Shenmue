#include <stdio.h>
#include <string.h>
#include "corpus.h"
#include "formats/map/mapinfo.h"
#include "test.h"

// The list of chunks of the mapinfo.bin files: the table of chunks of the MAPINFO page of the wiki

typedef struct {
    const char* id;
    uint32_t    files;  // Number of files that contain the chunk
    uint32_t    found;
} ChunkCount;

// The bank of the ambient sound of scene/01/d000 that its SNDD chunk loads in the slot 1 by the date: the same as the
// function 0x3898E of its program chooses with GetDate. With a flag of the game (scene/03/ms08) it isn't known
static void CheckSlotBanks(const TestContext* context) {
    static const struct { int month, day; const char* bank; } dates[] = {
        { 11, 29, "amb021.snd" }, { 12, 2, "amb021.snd" }, { 12, 14, "amb021.snd" }, { 12, 15, "amb050.snd" },
        { 12, 18, "amb050.snd" }, { 12, 19, "amb051.snd" }, { 12, 23, "amb051.snd" }, { 12, 24, "amb022.snd" },
        { 12, 25, "amb022.snd" }, { 12, 26, "amb021.snd" }, { 1, 1, "amb052.snd" }, { 1, 5, "amb052.snd" },
        { 1, 6, "amb021.snd" }, { 2, 3, "amb021.snd" }, { 0, 0, NULL } };
    char path[1024];
    snprintf(path, sizeof(path), "%s/scene/01/d000/mapinfo.bin", context->content);
    MAPINFO_File file;
    const char* slots[MAPINFO_SOUND_SLOTS];
    if (!MAPINFO_Load(path, &file)) {
        CHECK(false, "%s: loaded", path);
        return;
    }
    for (size_t i = 0; i < sizeof(dates) / sizeof(dates[0]); i++) {
        MAPINFO_SlotBanks(&file, dates[i].month, dates[i].day, slots);
        const char* bank = slots[1] != NULL ? slots[1] : "none", * expected = dates[i].bank != NULL ? dates[i].bank : "none";
        CHECK(strcmp(bank, expected) == 0 && slots[4] != NULL && strcmp(slots[4], "f1dobuit.snd") == 0,
            "d000: ambient sound of the day %d of the month %d: %s, expected %s", dates[i].day, dates[i].month, bank, expected);
    }
    MAPINFO_Free(&file);
    snprintf(path, sizeof(path), "%s/scene/03/ms08/mapinfo.bin", context->content);
    if (MAPINFO_Load(path, &file)) {
        MAPINFO_SlotBanks(&file, 12, 2, slots);
        CHECK(slots[2] == NULL && slots[3] != NULL && strcmp(slots[3], "FREE") == 0,
            "ms08: bank of the slot 2 by a flag of the game, not known");
        MAPINFO_Free(&file);
    } else
        CHECK(false, "%s: loaded", path);
}

void Test_MapinfoChunks(const TestContext* context) {
    CheckSlotBanks(context);
    CorpusList list = Corpus_MapinfoFiles(context->content);
    CHECK_EQ(list.count, 136, "mapinfo.bin files");
    uint32_t discs[4] = { 0 };
    for (uint32_t i = 0; i < list.count; i++)
        discs[list.files[i].disc <= 3 ? list.files[i].disc : 0]++;
    CHECK_EQ(discs[1], 44, "files in scene/01");
    CHECK_EQ(discs[2], 42, "files in scene/02");
    CHECK_EQ(discs[3], 50, "files in scene/03");

    ChunkCount chunks[] = {
        { "ATTR", 136 }, { "SCN3", 136 }, { "REGD", 136 }, { "CHRD", 136 }, { "END\0", 136 }, { "ECAM", 135 },
        { "MAPR", 135 }, { "LGHT", 122 }, { "COLS", 100 }, { "SNDD", 100 }, { "MAPT", 93 },  { "LSCN", 86 },
        { "DIRT", 86 },  { "FOG ", 78 },  { "SCRL", 62 },  { "SCEX", 22 },  { "CMPS", 17 },  { "SCOF", 12 },
        { "DYNA", 10 },  { "MAPD", 6 },   { "SCNF", 3 },   { "SCLM", 2 },   { "MVTR", 1 },   { "HGML", 1 },
        { "BLKS", 1 },
    };
    const uint32_t chunkTypes = sizeof(chunks) / sizeof(chunks[0]);
    uint32_t firstATTR = 0, firstLGHT = 0, firstDYNA = 0, loaded = 0, unknownChunks = 0;
    uint32_t minSize = UINT32_MAX, maxSize = 0;
    for (uint32_t i = 0; i < list.count; i++) {
        MAPINFO_File file;
        if (!MAPINFO_Load(list.files[i].path, &file)) {
            CHECK(false, "%s: can't be loaded", list.files[i].name);
            continue;
        }
        loaded++;
        if (file.size < minSize)
            minSize = (uint32_t)file.size;
        if (file.size > maxSize)
            maxSize = (uint32_t)file.size;
        const char* first = file.chunks[0].id;
        firstATTR += strcmp(first, "ATTR") == 0;
        firstLGHT += strcmp(first, "LGHT") == 0;
        firstDYNA += strcmp(first, "DYNA") == 0;
        CHECK(memcmp(file.chunks[file.chunkCount - 1].id, "END\0", 4) == 0, "%s: the last chunk isn't END",
            list.files[i].name);
        CHECK_EQ(file.chunks[file.chunkCount - 1].size, 8, "size of the END chunk");
        for (uint32_t c = 0; c < chunkTypes; c++) {
            if (MAPINFO_FindChunk(&file, chunks[c].id) != NULL)
                chunks[c].found++;
        }
        for (uint32_t k = 0; k < file.chunkCount; k++) {
            bool known = false;
            for (uint32_t c = 0; c < chunkTypes && !known; c++)
                known = memcmp(file.chunks[k].id, chunks[c].id, 4) == 0;
            if (!known) {
                CHECK(false, "%s: unknown chunk %s at 0x%X", list.files[i].name, file.chunks[k].id,
                    file.chunks[k].offset);
                unknownChunks++;
            }
        }
        MAPINFO_Free(&file);
    }
    CHECK_EQ(loaded, 136, "loaded files");
    CHECK_EQ(unknownChunks, 0, "chunks not in the table");
    CHECK_EQ(minSize, 452, "smallest file");
    CHECK_EQ(maxSize, 1053576, "biggest file");
    CHECK_EQ(firstATTR, 120, "files that start with ATTR");
    CHECK_EQ(firstLGHT, 14, "files that start with LGHT");
    CHECK_EQ(firstDYNA, 2, "files that start with DYNA");
    for (uint32_t c = 0; c < chunkTypes; c++) {
        char what[32];
        snprintf(what, sizeof(what), "files with %.4s", chunks[c].id[0] == 'E' && chunks[c].id[3] == '\0' ? "END" :
            chunks[c].id);
        CHECK_EQ(chunks[c].found, chunks[c].files, what);
    }
    Test_Info("%u files (%u, %u, %u), %u to %u bytes", list.count, discs[1], discs[2], discs[3], minSize, maxSize);
    Corpus_Free(&list);
}
