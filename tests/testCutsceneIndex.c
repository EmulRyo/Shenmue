#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/growArray.h"
#include "core/text.h"
#include "core/thread.h"
#include "cutscene/cutscenePlayer.h"
#include "cutscene/cutsceneSounds.h"
#include "cutscene/cutsceneSubtitles.h"
#include "formats/map/mapinfo.h"
#include "game/catalog.h"
#include "game/mapProgram.h"
#include "scenario/scnDisplay.h"
#include "test.h"

// The index of the cutscenes of the maps of Shenmue I (resources/Shenmue1Cutscenes.tsv), for the home screen: those of
// the SCEX chunk of each mapinfo.bin and those that its program loads, or that it plays from slots filled by another map
// (Shenmue1Slots.tsv), once each, with the scenes that have them, their
// duration, the one that the program plays next, their characters and the first line of their subtitles. The test checks that the index matches the files
// (but the subtitles, long to read), and with SHENMUE_WRITE_INDEX set in the environment it writes it again

#define INDEX_PATH SHENMUE_RESOURCES "/Shenmue1Cutscenes.tsv"
#define INDEX_FIELD 256
#define COLUMNS     12
#define HAND_COLUMN 8   // The first of those written by hand: unused, instead and notes

typedef struct {
    char    map[16];
    char    scenes[16];         // e.g. "01,02,03"
    char    cutscene[32];       // The number of the SCEX chunk, or the file that the program loads (e.g. "seqdata1.bin")
    char    folder[32];         // Package of a loaded one (e.g. "D0W0", or "scene/03/MEND/CHAIAUTH" in another map),
                                // empty for those of the SCEX chunk
    uint32_t duration;
    char    next[64];           // The one that the program plays after it (CutsceneProgram_NextCutscenes): the number of the
                                // SCEX chunk, or the folder and the file (e.g. "ENDAUTH/seqdata2.bin"), empty if none
    char    characters[INDEX_FIELD];
    char    hour[8];            // At which the game plays it (CutsceneProgram_NextCutscenes), e.g. "22:00", or "any"
    char    hand[INDEX_FIELD];  // The columns written by hand, with the tabs between them; empty if none has text
    char    subtitle[INDEX_FIELD];
    char    mapinfo[1024];      // Of the first scene
    char    package[32];        // Name for the sounds: the package, or the folder of the map
} Entry;

// A map of a scene, whose program is run in one of the threads: the long part of the test
#define THREADS 8

typedef struct {
    const char*             path;       // Its mapinfo.bin
    const char*             map;
    int                     scene;
    uint32_t                changeCount;
    SCNDisplay_MapChange*   changes;    // Of its program (SCNDisplay_MapChanges)
    int                     arrivalHour; // At which Ryo arrives in the map, -1 if not known
    uint32_t                nextCount;
    CutsceneProgram_Next*   next;       // CutsceneProgram_NextCutscenes
    int*                    hours;
} MapJob;

static struct {
    uint32_t    count;
    MapJob*     items;
    AtomicInt   next;
    bool        changes;    // The first pass: the changes of map
} s_jobs;

static void MapChanges(MapJob* job) {
    MAPINFO_File file;
    if (!MAPINFO_Load(job->path, &file))
        return;
    MapBytecode bytecode;
    if (MapProgram_LoadBytecode(job->path, &file, &bytecode)) {
        SCNDisplay_MapChanges(&bytecode.program, &job->changes, &job->changeCount);
        MapProgram_FreeBytecode(&bytecode);
    }
    MAPINFO_Free(&file);
}

static void RunJobs(void* arg) {
    (void)arg;
    long i;
    while ((i = Atomic_FetchIncrement(&s_jobs.next)) < (long)s_jobs.count) {
        MapJob* job = &s_jobs.items[i];
        if (s_jobs.changes)
            MapChanges(job);
        else
            job->next = CutsceneProgram_NextCutscenes(job->path, job->arrivalHour, &job->hours, &job->nextCount);
    }
}

static void RunAllJobs(bool changes) {
    s_jobs.changes = changes;
    Atomic_Store(&s_jobs.next, 0);
    Thread threads[THREADS];
    for (int t = 0; t < THREADS; t++)
        threads[t] = Thread_Create(RunJobs, NULL);
    RunJobs(NULL);
    for (int t = 0; t < THREADS; t++) {
        if (threads[t] != NULL)
            Thread_Join(threads[t]);
    }
}

// The hour at which Ryo arrives in each map: the one that the paths of the programs of the maps of the same scene set
// before they go there, when they all set the same one
static void ArrivalHours(void) {
    for (uint32_t i = 0; i < s_jobs.count; i++) {
        MapJob* job = &s_jobs.items[i];
        job->arrivalHour = -1;
        bool varies = false;
        for (uint32_t j = 0; j < s_jobs.count && !varies; j++) {
            const MapJob* from = &s_jobs.items[j];
            for (uint32_t k = 0; from->scene == job->scene && k < from->changeCount && !varies; k++) {
                char id[5];
                for (int b = 0; b < 4; b++)
                    id[b] = (char)(from->changes[k].map >> (b * 8));
                id[4] = '\0';
                if (!Text_EqualsIgnoreCase(id, job->map))
                    continue;
                int minutes = from->changes[k].minutes;
                varies = minutes < 0 || (job->arrivalHour >= 0 && job->arrivalHour != minutes);
                job->arrivalHour = varies ? -1 : minutes;
            }
        }
        if (job->arrivalHour >= 0)
            Test_Info("%s of scene %02d: arrival at %d:%02d", job->map, job->scene + 1, job->arrivalHour / 60,
                job->arrivalHour % 60);
    }
}

static Entry* g_entries;
static uint32_t g_count;

// The text of a subtitle (EUC-JP, see lipsync.h) in ASCII: the line breaks and the full-width punctuation and letters
// become their ASCII ones, the other characters are left out
static void ToAscii(const char* text, char* out, size_t size) {
    size_t length = 0;
    const unsigned char* c = (const unsigned char*)text;
    while (*c != '\0' && length + 4 < size) {
        char ascii[4] = { 0 };
        // The font of the subtitles draws an ellipsis with these two characters
        if (c[0] == '=' && c[1] == '@') {
            snprintf(ascii, sizeof(ascii), "...");
            c += 2;
        }
        else if (*c < 0x80) {
            ascii[0] = (char)(*c == '\t' || *c == '\n' || *c == '\r' ? ' ' : *c);
            c++;
        }
        else if (c[1] == '\0')
            break;
        else {
            unsigned code = (unsigned)c[0] << 8 | c[1];
            static const struct { unsigned code; const char* ascii; } map[] = {
                { 0xA1F5, " " }, { 0xA1A1, " " }, { 0xA1A2, "," }, { 0xA1A3, "." }, { 0xA1A4, "," }, { 0xA1A5, "." },
                { 0xA1A6, "." }, { 0xA1A7, ":" }, { 0xA1A8, ";" }, { 0xA1A9, "?" }, { 0xA1AA, "!" }, { 0xA1BC, "-" },
                { 0xA1BD, "-" }, { 0xA1C1, "~" }, { 0xA1C4, "..." }, { 0xA1C5, ".." }, { 0xA1C6, "'" }, { 0xA1C7, "'" },
                { 0xA1C8, "\"" }, { 0xA1C9, "\"" }, { 0xA1CA, "(" }, { 0xA1CB, ")" }, { 0xA1DC, "+" }, { 0xA1DD, "-" },
                { 0xA1F3, "&" }, { 0xA1F6, "*" },
            };
            for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
                if (map[i].code == code)
                    snprintf(ascii, sizeof(ascii), "%s", map[i].ascii);
            }
            if (c[0] == 0xA3 && c[1] >= 0xB0 && c[1] <= 0xFA)
                ascii[0] = (char)(c[1] - 0x80);
            c += 2;
        }
        for (const char* a = ascii; *a != '\0'; a++) {
            // A single space, none at the start
            if (*a == ' ' && (length == 0 || out[length - 1] == ' '))
                continue;
            out[length++] = *a;
        }
    }
    while (length > 0 && out[length - 1] == ' ')
        length--;
    out[length] = '\0';
}

// The first line of the subtitles of a cutscene, as the player shows them
static void FirstSubtitle(const Entry* entry, const AUTH_Sequence* sequence, char* out, size_t size) {
    out[0] = '\0';
    CutscenePlayer* player = calloc(1, sizeof(CutscenePlayer));
    if (player == NULL)
        return;
    player->sequence = *sequence;
    char sceneFolder[1024];
    snprintf(sceneFolder, sizeof(sceneFolder), "%s", entry->mapinfo);
    // .../scene/01/d000/mapinfo.bin
    for (int i = 0; i < 2; i++) {
        char* slash = strrchr(sceneFolder, '/');
        if (slash != NULL)
            *slash = '\0';
    }
    CutsceneSounds_Load(sceneFolder, entry->mapinfo, entry->package, sequence, NULL);
    for (uint32_t frame = 0; frame <= sequence->duration; frame++) {
        bool ryo = false;
        const char* text = CutsceneSubtitles_At(player, frame / AUTH_FRAME_RATE, &ryo);
        if (text != NULL) {
            ToAscii(text, out, size);
            if (out[0] != '\0')
                break;
        }
    }
    CutsceneSounds_Free();
    free(player);
}

// Adds a cutscene of a scene, or its scene to the same one of another scene
static void AddEntry(const char* mapinfo, const char* map, int scene, const char* cutscene, const char* folder, const char* package,
    const AUTH_Sequence* sequence, const char* next, int hour, bool subtitles) {
    Entry entry = { .duration = sequence->duration };
    snprintf(entry.next, sizeof(entry.next), "%s", next);
    if (hour == CUTSCENEPROGRAM_ANY_HOUR)
        snprintf(entry.hour, sizeof(entry.hour), "any");
    else
        snprintf(entry.hour, sizeof(entry.hour), "%d:%02d", hour / 60, hour % 60);
    snprintf(entry.map, sizeof(entry.map), "%s", map);
    snprintf(entry.cutscene, sizeof(entry.cutscene), "%s", cutscene);
    snprintf(entry.folder, sizeof(entry.folder), "%s", folder);
    snprintf(entry.mapinfo, sizeof(entry.mapinfo), "%s", mapinfo);
    snprintf(entry.package, sizeof(entry.package), "%s", package);
    for (uint32_t c = 0; c < sequence->characterCount; c++) {
        size_t length = strlen(entry.characters);
        if (strstr(entry.characters, sequence->characters[c].id) == NULL)
            snprintf(entry.characters + length, sizeof(entry.characters) - length, "%s%s", length > 0 ? " " : "",
                sequence->characters[c].id);
    }
    for (uint32_t i = 0; i < g_count; i++) {
        Entry* same = &g_entries[i];
        if (strcmp(same->map, entry.map) == 0 && strcmp(same->cutscene, entry.cutscene) == 0 && strcmp(same->folder, entry.folder) == 0 &&
            same->duration == entry.duration && strcmp(same->next, entry.next) == 0 && strcmp(same->characters, entry.characters) == 0 &&
            strcmp(same->hour, entry.hour) == 0) {
            size_t length = strlen(same->scenes);
            snprintf(same->scenes + length, sizeof(same->scenes) - length, ",%02d", scene + 1);
            return;
        }
    }
    snprintf(entry.scenes, sizeof(entry.scenes), "%02d", scene + 1);
    if (subtitles)
        FirstSubtitle(&entry, sequence, entry.subtitle, sizeof(entry.subtitle));
    GROWARRAY_PUSH(g_entries, g_count, 256, entry);
}

// The name of a next cutscene (Entry.next)
static const char* NextName(CutsceneProgram_Next next, const SD_Data* data, char* name, size_t size) {
    name[0] = '\0';
    if (next.load >= 0)
        snprintf(name, size, "%s/%s", data->references[next.load].folder, data->references[next.load].name);
    else if (next.slot >= 0)
        snprintf(name, size, "%d", next.slot);
    return name;
}

// The cutscenes of a mapinfo.bin of a scene
static void AddMap(const MapJob* job, bool subtitles) {
    const char* path = job->path;
    const char* map = job->map;
    int scene = job->scene;
    MAPINFO_File file;
    if (!MAPINFO_Load(path, &file)) {
        CHECK(false, "%s: mapinfo.bin", path);
        return;
    }
    char folder[16];
    snprintf(folder, sizeof(folder), "%s", map);
    for (char* c = folder; *c != '\0'; c++)
        *c = (char)(*c >= 'A' && *c <= 'Z' ? *c - 'A' + 'a' : *c);
    uint32_t cutsceneCount = file.cutsceneCount;
    SD_Data data = { 0 };
    bool read = MapProgram_Read(path, &file, &data);
    MAPINFO_Free(&file);
    // The cutscenes that the program plays one after the other
    char nextName[64];
    const CutsceneProgram_Next* next = job->next;
    const int* hours = job->hours;
    if (next == NULL || hours == NULL || job->nextCount != cutsceneCount) {
        CHECK(false, "%s: memory error", path);
        if (read)
            SD_FreeData(&data);
        return;
    }
    for (uint32_t i = 0; i < cutsceneCount; i++) {
        AUTH_Sequence sequence;
        if (!CutscenePlayer_LoadMapCutscene(path, i, &sequence))
            continue;
        char number[16];
        snprintf(number, sizeof(number), "%u", i);
        AddEntry(path, map, scene, number, "", folder, &sequence, NextName(next[i], &data, nextName, sizeof(nextName)), hours[i],
            subtitles);
        AUTH_Free(&sequence);
    }
    for (uint32_t i = 0; read && i < data.count; i++) {
        const SD_Reference* reference = &data.references[i];
        bool seen = false;
        for (uint32_t j = 0; j < i && !seen; j++)
            seen = data.references[j].kind == SD_SEQUENCE && strcmp(data.references[j].name, reference->name) == 0 &&
                strcmp(data.references[j].folder, reference->folder) == 0;
        AUTH_Sequence sequence;
        char package[SD_NAME_SIZE];
        if (seen || reference->kind != SD_SEQUENCE || !CutscenePlayer_LoadMapSequence(path, reference, &sequence, package))
            continue;
        // Loaded in several slots: the first one that plays another cutscene after it, and the first hour found
        CutsceneProgram_Next after = { -1, -1 };
        int hour = CUTSCENEPROGRAM_ANY_HOUR;
        for (uint32_t j = i; j < data.count; j++) {
            if (data.references[j].kind != SD_SEQUENCE || strcmp(data.references[j].name, reference->name) != 0 ||
                strcmp(data.references[j].folder, reference->folder) != 0)
                continue;
            if (after.slot < 0)
                after = next[cutsceneCount + j];
            if (hour == CUTSCENEPROGRAM_ANY_HOUR)
                hour = hours[cutsceneCount + j];
        }
        AddEntry(path, map, scene, reference->name, reference->folder, package, &sequence,
            NextName(after, &data, nextName, sizeof(nextName)), hour, subtitles);
        AUTH_Free(&sequence);
    }
    // Then those of the slots that the program plays and another map fills (e.g. seqdata1.bin of CHAIAUTH of MEND for
    // MC5Q), with their folder in that map (e.g. "scene/03/MEND/CHAIAUTH")
    SD_Data slots = { 0 };
    if (read && !MapProgram_ReadSlotCutscenes(path, &data, &slots))
        CHECK(false, "%s: memory error", path);
    for (uint32_t i = 0; i < slots.count; i++) {
        const SD_Reference* reference = &slots.references[i];
        AUTH_Sequence sequence;
        char package[SD_NAME_SIZE];
        if (!CutscenePlayer_LoadMapSequence(path, reference, &sequence, package))
            continue;
        AddEntry(path, map, scene, reference->name, reference->folder, package, &sequence, "", CUTSCENEPROGRAM_ANY_HOUR,
            subtitles);
        AUTH_Free(&sequence);
    }
    SD_FreeData(&slots);
    if (read)
        SD_FreeData(&data);
}

// The columns of the index written by hand (unused, instead and notes) are kept from the file: they come from reading the
// programs, not from this test. Each row that has them must still be a cutscene, else what it says would be lost
static void KeepColumns(void) {
    FILE* file = fopen(INDEX_PATH, "r");
    CHECK(file != NULL, "can't read %s", INDEX_PATH);
    char line[1024];
    bool header = true;
    uint32_t unused = 0;
    while (file != NULL && fgets(line, sizeof(line), file) != NULL) {
        if (header) {
            header = false;
            continue;
        }
        char* cells[COLUMNS] = { NULL };
        char* cell = line;
        for (int c = 0; c < COLUMNS && cell != NULL; c++) {
            cells[c] = cell;
            cell = strchr(cell, '\t');
            if (cell != NULL)
                *cell++ = '\0';
        }
        CHECK(cells[COLUMNS - 1] != NULL, "%s %s: a row without all the columns", cells[0], cells[2] != NULL ? cells[2] : "");
        if (cells[COLUMNS - 1] == NULL)
            continue;
        const char* const* hand = (const char* const*)&cells[HAND_COLUMN];
        if (hand[0][0] == '\0' && hand[1][0] == '\0' && hand[2][0] == '\0')
            continue;
        unused++;
        CHECK(strcmp(hand[0], "yes") == 0 && hand[2][0] != '\0', "%s %s %s: unused \"%s\", or without notes", cells[0], cells[2],
            cells[3], hand[0]);
        Entry* found = NULL;
        for (uint32_t i = 0; i < g_count && found == NULL; i++) {
            Entry* entry = &g_entries[i];
            if (strcmp(entry->map, cells[0]) == 0 && strcmp(entry->scenes, cells[1]) == 0 &&
                strcmp(entry->cutscene, cells[2]) == 0 && strcmp(entry->folder, cells[3]) == 0)
                found = entry;
        }
        CHECK(found != NULL, "no cutscene %s %s %s %s, unused: %s", cells[0], cells[1], cells[2], cells[3], hand[2]);
        if (found != NULL)
            snprintf(found->hand, sizeof(found->hand), "%s\t%s\t%s", hand[0], hand[1], hand[2]);
    }
    if (file != NULL)
        fclose(file);
    Test_Info("%u cutscenes that the game never plays", unused);
}

static void FormatEntry(const Entry* entry, bool subtitle, char* line, size_t size) {
    snprintf(line, size, "%s\t%s\t%s\t%s\t%u\t%s\t%s\t%s\t%s\t%s", entry->map, entry->scenes, entry->cutscene, entry->folder,
        entry->duration, entry->next, entry->characters, entry->hour, entry->hand[0] != '\0' ? entry->hand : "\t\t",
        subtitle ? entry->subtitle : "");
}

void Test_CutsceneIndex(const TestContext* context) {
    const char* write = getenv("SHENMUE_WRITE_INDEX");
    bool writing = write != NULL && write[0] != '\0';
    clock_t start = clock();
    if (!Catalog_Build(context->content)) {
        CHECK(false, "no file in %s", context->content);
        return;
    }
    uint32_t mapCount;
    const CatalogItem* maps = Catalog_Items(CATALOG_MAPS, &mapCount);
    s_jobs.count = 0;
    s_jobs.items = calloc(mapCount * CATALOG_SCENES + 1, sizeof(MapJob));
    for (int s = 0; s_jobs.items != NULL && s < CATALOG_SCENES; s++) {
        for (uint32_t m = 0; m < mapCount; m++) {
            if (maps[m].scenes[s] != NULL)
                s_jobs.items[s_jobs.count++] = (MapJob) { .path = maps[m].scenes[s], .map = maps[m].detail, .scene = s };
        }
    }
    RunAllJobs(true);
    ArrivalHours();
    Test_Info("changes of map read in %.1f s", (double)(clock() - start) / CLOCKS_PER_SEC);
    RunAllJobs(false);
    Test_Info("programs run in %.1f s", (double)(clock() - start) / CLOCKS_PER_SEC);
    for (uint32_t i = 0; i < s_jobs.count; i++) {
        AddMap(&s_jobs.items[i], writing);
        free(s_jobs.items[i].next);
        free(s_jobs.items[i].hours);
        free(s_jobs.items[i].changes);
    }
    free(s_jobs.items);
    s_jobs.items = NULL;
    Catalog_Free();
    Test_Info("%u cutscenes, read in %.1f s", g_count, (double)(clock() - start) / CLOCKS_PER_SEC);

    KeepColumns();

    char line[1024];
    if (writing) {
        FILE* file = fopen(INDEX_PATH, "w");
        CHECK(file != NULL, "can't write %s", INDEX_PATH);
        if (file != NULL) {
            fputs("map\tscenes\tcutscene\tfolder\tduration\tnext\tcharacters\thour\tunused\tinstead\tnotes\tsubtitle\n", file);
            uint32_t titled = 0;
            for (uint32_t i = 0; i < g_count; i++) {
                FormatEntry(&g_entries[i], true, line, sizeof(line));
                fprintf(file, "%s\n", line);
                titled += g_entries[i].subtitle[0] != '\0';
            }
            fclose(file);
            Test_Info("written to %s, %u with subtitles", INDEX_PATH, titled);
        }
    }
    else {
        // The index has the same cutscenes, in the same order
        FILE* file = fopen(INDEX_PATH, "r");
        CHECK(file != NULL, "can't read %s", INDEX_PATH);
        uint32_t row = 0, different = 0;
        bool header = true;
        while (file != NULL && fgets(line, sizeof(line), file) != NULL) {
            if (header) {
                header = false;
                continue;
            }
            line[strcspn(line, "\r\n")] = '\0';
            // Without the subtitle, the last field
            char* tab = strrchr(line, '\t');
            if (tab != NULL)
                tab[1] = '\0';
            char expected[1024];
            if (row < g_count)
                FormatEntry(&g_entries[row], false, expected, sizeof(expected));
            if (row >= g_count || strcmp(line, expected) != 0) {
                if (different++ < 5)
                    Test_Info("row %u: %s, expected %s", row + 1, line, row < g_count ? expected : "none");
            }
            row++;
        }
        if (file != NULL)
            fclose(file);
        CHECK(different == 0 && row == g_count, "the index differs from the files in %u rows (%u rows, %u cutscenes): write it "
            "again with SHENMUE_WRITE_INDEX=1", different, row, g_count);
    }
    free(g_entries);
    g_entries = NULL;
    g_count = 0;
}
