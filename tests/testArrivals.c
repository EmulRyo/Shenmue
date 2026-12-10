#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "corpus.h"
#include "formats/script/scn.h"
#include "scenario/scnBytecode.h"
#include "scenario/scnData.h"
#include "scenario/scnVm.h"
#include "test.h"

// The points of arrival of the maps of Shenmue I (resources/Shenmue1Arrivals.tsv): those that the programs of the SCN
// files give when Ryo goes to a map (SCNGAME_MAP_CHANGE), with constants or with values that the emulation of the
// bytecode knows, per map and scene, with the maps whose programs give them. The test checks that the file has them;
// with SHENMUE_WRITE_INDEX set in the environment it writes it again

#define ARRIVALS_PATH   SHENMUE_RESOURCES "/Shenmue1Arrivals.tsv"
#define MAX_ARRIVALS    1024
#define FROM_SIZE       256

typedef struct {
    char    map[8];         // e.g. "MS08"
    int     scene;
    int     point;
    char    from[FROM_SIZE]; // IDs of the maps that go there, separated by commas
} Arrival;

static Arrival g_arrivals[MAX_ARRIVALS];
static uint32_t g_count;

static void AddFrom(Arrival* arrival, const char* map) {
    size_t length = strlen(map);
    for (const char* p = arrival->from; *p != '\0';) {
        if (strncmp(p, map, length) == 0 && (p[length] == ',' || p[length] == '\0'))
            return;
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : "";
    }
    size_t used = strlen(arrival->from);
    snprintf(arrival->from + used, FROM_SIZE - used, "%s%s", used > 0 ? "," : "", map);
}

static void AddArrival(const char* map, int scene, int point, const char* from) {
    for (uint32_t i = 0; i < g_count; i++) {
        Arrival* arrival = &g_arrivals[i];
        if (strcmp(arrival->map, map) == 0 && arrival->scene == scene && arrival->point == point) {
            AddFrom(arrival, from);
            return;
        }
    }
    CHECK(g_count < MAX_ARRIVALS, "more than %d points of arrival", MAX_ARRIVALS);
    if (g_count >= MAX_ARRIVALS)
        return;
    Arrival* arrival = &g_arrivals[g_count++];
    memset(arrival, 0, sizeof(*arrival));
    snprintf(arrival->map, sizeof(arrival->map), "%s", map);
    arrival->scene = scene;
    arrival->point = point;
    AddFrom(arrival, from);
}

static int CompareArrivals(const void* a, const void* b) {
    const Arrival* x = a;
    const Arrival* y = b;
    int c = strcmp(x->map, y->map);
    if (c == 0)
        c = x->scene - y->scene;
    return c != 0 ? c : x->point - y->point;
}

static void FormatArrival(const Arrival* arrival, char* line, size_t size) {
    snprintf(line, size, "%s\t%02d\t%d\t%s", arrival->map, arrival->scene, arrival->point, arrival->from);
}

// The map changes of a program, read from its calls and from its emulation
static void ReadProgram(const CorpusFile* file) {
    uint32_t size;
    uint8_t* bytes = Corpus_Load(file, &size);
    SCN_Program scn;
    BC_Program program;
    if (bytes == NULL || !SCN_Read(bytes, size, &scn) || !BC_AnalyzeProgram(&program, &scn)) {
        free(bytes);
        return;
    }
    SD_Data data;
    memset(&data, 0, sizeof(data));
    VM_Result emulation;
    bool ok = SD_ReadProgram(&data, NULL, &program, NULL, NULL) && VM_Run(&program, &emulation);
    if (ok) {
        ok = SD_ReadEmulation(&data, NULL, &program, NULL, &emulation);
        VM_Free(&emulation);
    }
    CHECK(ok, "%s: program", file->name);
    char from[8];
    snprintf(from, sizeof(from), "%s", file->map);
    for (char* c = from; *c != '\0'; c++)
        *c = (char)toupper((unsigned char)*c);
    for (uint32_t r = 0; ok && r < data.count; r++) {
        const SD_Reference* reference = &data.references[r];
        if (reference->kind != SD_MAP_CHANGE)
            continue;
        char map[8];
        snprintf(map, sizeof(map), "%s", reference->name);
        for (char* c = map; *c != '\0'; c++)
            *c = (char)toupper((unsigned char)*c);
        AddArrival(map, file->disc, reference->number, from);
    }
    SD_FreeData(&data);
    BC_FreeProgram(&program);
    free(bytes);
}

void Test_Arrivals(const TestContext* context) {
    const char* write = getenv("SHENMUE_WRITE_INDEX");
    bool writing = write != NULL && write[0] != '\0';
    g_count = 0;
    CorpusList list = Corpus_ScnFiles(context->content);
    CHECK(list.count > 0, "no SCN file in %s", context->content);
    for (uint32_t i = 0; i < list.count; i++)
        ReadProgram(&list.files[i]);
    Corpus_Free(&list);
    qsort(g_arrivals, g_count, sizeof(Arrival), CompareArrivals);
    Test_Info("%u points of arrival", g_count);

    char line[512], expected[512];
    if (writing) {
        FILE* file = fopen(ARRIVALS_PATH, "w");
        CHECK(file != NULL, "can't write %s", ARRIVALS_PATH);
        if (file != NULL) {
            fputs("map\tscene\tpoint\tfrom\n", file);
            for (uint32_t i = 0; i < g_count; i++) {
                FormatArrival(&g_arrivals[i], line, sizeof(line));
                fprintf(file, "%s\n", line);
            }
            fclose(file);
            Test_Info("written to %s", ARRIVALS_PATH);
        }
        return;
    }
    FILE* file = fopen(ARRIVALS_PATH, "r");
    CHECK(file != NULL, "can't read %s", ARRIVALS_PATH);
    uint32_t row = 0, different = 0;
    bool header = true;
    while (file != NULL && fgets(line, sizeof(line), file) != NULL) {
        if (header) {
            header = false;
            continue;
        }
        line[strcspn(line, "\r\n")] = '\0';
        if (row < g_count)
            FormatArrival(&g_arrivals[row], expected, sizeof(expected));
        if (row >= g_count || strcmp(line, expected) != 0) {
            if (different++ < 5)
                Test_Info("row %u: %s, expected %s", row + 1, line, row < g_count ? expected : "none");
        }
        row++;
    }
    if (file != NULL)
        fclose(file);
    CHECK(different == 0 && row == g_count, "the points of arrival differ from the files in %u rows (%u rows, %u points): "
        "write them again with SHENMUE_WRITE_INDEX=1", different, row, g_count);
}
