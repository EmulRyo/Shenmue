#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/fileSystem.h"
#include "core/growArray.h"
#include "core/log.h"
#include "core/text.h"
#include "formats/archive/afs.h"
#include "game/catalog.h"

#define CATALOG_OTHER   "Other"         // Group of the maps and of the characters that aren't in the database
#define CATALOG_TOP     "Game folder"   // Group of the files at the root of the folder
#define CATALOG_ID_SIZE 16

typedef struct {
    CatalogItem*    items;
    uint32_t        count;
    CatalogGroup*   groups;
    uint32_t        groupCount;
} Kind;

// A map found in the folder
typedef struct {
    char        id[CATALOG_ID_SIZE];    // Uppercase
    const char* scenes[CATALOG_SCENES];
} FoundMap;

// The IDs of the characters with a package in stream/humans of a scene
typedef struct {
    char        (*ids)[CATALOG_ID_SIZE];
    uint32_t    count;
} Humans;

static struct {
    char*   root;
    Kind    kinds[CATALOG_KINDS];
    char**  strings;    // Every string of the items, released with them
    uint32_t stringCount;
} g_catalog;

static int CompareNoCase(const char* a, const char* b) {
    for (;; a++, b++) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb || ca == '\0')
            return ca - cb;
    }
}

static bool StartsNoCase(const char* text, const char* start) {
    for (; *start != '\0'; text++, start++) {
        if (tolower((unsigned char)*text) != tolower((unsigned char)*start))
            return false;
    }
    return true;
}

// A copy kept until Catalog_Free, "" on a memory error
static const char* Keep(const char* text, size_t length) {
    char* copy = malloc(length + 1);
    if (copy == NULL)
        return "";
    memcpy(copy, text, length);
    copy[length] = '\0';
    if (!GROWARRAY_PUSH(g_catalog.strings, g_catalog.stringCount, 1024, copy)) {
        free(copy);
        return "";
    }
    return copy;
}

static const char* KeepText(const char* text) {
    return Keep(text, strlen(text));
}

static void Add(CatalogKind kind, CatalogItem item) {
    Kind* k = &g_catalog.kinds[kind];
    if (item.id == NULL)
        item.id = "";
    if (item.folder == NULL)
        item.folder = "";
    if (!GROWARRAY_PUSH(k->items, k->count, 256, item))
        Log_Error("[Catalog]: Out of memory\n");
}

static int CompareItems(const void* a, const void* b) {
    const CatalogItem* x = a;
    const CatalogItem* y = b;
    if (x->rank != y->rank)
        return x->rank - y->rank;
    int group = CompareNoCase(x->group, y->group);
    if (group != 0)
        return group;
    if (x->order != y->order)
        return x->order < y->order ? -1 : 1;
    int title = CompareNoCase(x->title, y->title);
    return title != 0 ? title : CompareNoCase(x->detail, y->detail);
}

static void Sort(Kind* kind) {
    if (kind->count > 1)
        qsort(kind->items, kind->count, sizeof(CatalogItem), CompareItems);
    for (uint32_t i = 0; i < kind->count; i++) {
        if (i == 0 || strcmp(kind->items[i].group, kind->items[i - 1].group) != 0) {
            CatalogGroup group = { kind->items[i].group, i, 0 };
            if (!GROWARRAY_PUSH(kind->groups, kind->groupCount, 32, group)) {
                Log_Error("[Catalog]: Out of memory\n");
                return;
            }
        }
        kind->groups[kind->groupCount - 1].count++;
    }
}

// The scene (0 to CATALOG_SCENES - 1) of a path relative to the root in scene/0N/, and the rest of the path after it.
// Returns NULL for the other paths
static const char* InScene(const char* relative, int* scene) {
    if (strncmp(relative, "scene/0", 7) != 0 || relative[7] < '1' || relative[7] > '0' + CATALOG_SCENES || relative[8] != '/')
        return NULL;
    *scene = relative[7] - '1';
    return relative + 9;
}

// The scene and the map of a path relative to the root as scene/0N/<map>/mapinfo.bin. Returns false for the other paths
static bool MapOfPath(const char* relative, int* scene, char id[CATALOG_ID_SIZE]) {
    const char* name = InScene(relative, scene);
    const char* end = name != NULL ? strchr(name, '/') : NULL;
    if (end == NULL || end - name >= CATALOG_ID_SIZE || end == name || CompareNoCase(end, "/mapinfo.bin") != 0)
        return false;
    size_t length = (size_t)(end - name);
    for (size_t i = 0; i < length; i++)
        id[i] = (char)toupper((unsigned char)name[i]);
    id[length] = '\0';
    return true;
}

static void AddMaps(const FoundMap* maps, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        const GameDB_Map* map = GameDB_FindMap(maps[i].id, NULL);
        char discs[32] = "";
        CatalogItem item = { .map = map, .detail = KeepText(maps[i].id), .path = NULL, .rank = map != NULL && map->area[0] != '\0' ? 0 : 1 };
        for (int s = 0; s < CATALOG_SCENES; s++) {
            item.scenes[s] = maps[i].scenes[s];
            if (item.scenes[s] == NULL)
                continue;
            if (item.path == NULL)
                item.path = item.scenes[s];
            size_t length = strlen(discs);
            snprintf(discs + length, sizeof(discs) - length, "%s%d", length == 0 ? "" : ", ", s + 1);
        }
        char note[48];
        snprintf(note, sizeof(note), "%s %s", strchr(discs, ',') != NULL ? "Discs" : "Disc", discs);
        item.note = KeepText(note);
        item.group = map != NULL && map->area[0] != '\0' ? map->area : CATALOG_OTHER;
        item.title = map != NULL && map->name[0] != '\0' ? map->name : item.detail;
        Add(CATALOG_MAPS, item);
    }
}

// The names of the characters of a cutscene (IDs separated by spaces), separated by commas
static void CharacterNames(const char* ids, char* names, size_t size) {
    names[0] = '\0';
    char id[CATALOG_ID_SIZE];
    for (const char* c = ids; *c != '\0';) {
        size_t length = strcspn(c, " ");
        if (length > 0 && length < sizeof(id)) {
            memcpy(id, c, length);
            id[length] = '\0';
            size_t used = strlen(names);
            snprintf(names + used, size - used, "%s%s", used > 0 ? ", " : "", GameDB_CharacterDisplay(id));
        }
        c += length;
        while (*c == ' ')
            c++;
    }
}

// Two lists of scenes ("01,02") have one in common
static bool SharesScene(const char* a, const char* b) {
    for (const char* s = a; *s != '\0'; s += s[2] == ',' ? 3 : 2) {
        if (strlen(s) < 2)
            break;
        char scene[3] = { s[0], s[1], '\0' };
        if (strstr(b, scene) != NULL)
            return true;
    }
    return false;
}

// The cutscene of the index that the program plays after the one i (the same map, in a scene of the same ones), -1 if none
static int NextCutscene(const GameDB_Cutscene* cutscenes, size_t count, size_t i) {
    const GameDB_Cutscene* cutscene = &cutscenes[i];
    // The folder can have several levels
    const char* slash = strrchr(cutscene->next, '/');
    const char* file = slash != NULL ? slash + 1 : cutscene->next;
    size_t folder = slash != NULL ? (size_t)(slash - cutscene->next) : 0;
    for (size_t j = 0; j < count && file[0] != '\0'; j++) {
        const GameDB_Cutscene* next = &cutscenes[j];
        if (j != i && CompareNoCase(next->map, cutscene->map) == 0 && SharesScene(cutscene->scenes, next->scenes) &&
            strcmp(next->cutscene, file) == 0 && strlen(next->folder) == folder &&
            strncmp(next->folder, cutscene->next, folder) == 0)
            return (int)j;
    }
    return -1;
}

// A character of a cutscene is shown: those with a name in the database, which leaves out the objects and the extras. Two
// objects have the ID of a person: one of the house in JOMO and the light of a motorbike in MBQC
static bool IsShown(const GameDB_Cutscene* cutscene, const char* id, size_t length) {
    static const struct { const char* map; const char* id; } objects[] = { { "JOMO", "HANA" }, { "MBQC", "YUJI" } };
    char name[CATALOG_ID_SIZE];
    if (length == 0 || length >= sizeof(name))
        return false;
    memcpy(name, id, length);
    name[length] = '\0';
    for (size_t i = 0; i < sizeof(objects) / sizeof(objects[0]); i++) {
        if (CompareNoCase(cutscene->map, objects[i].map) == 0 && CompareNoCase(name, objects[i].id) == 0)
            return false;
    }
    return GameDB_CharacterName(name) != NULL;
}

// Adds the IDs of the characters shown of a cutscene that a list (separated by spaces) doesn't have yet
static void AddCharacterIds(char* ids, size_t size, const GameDB_Cutscene* cutscene) {
    const char* more = cutscene->characters;
    while (*more != '\0') {
        size_t length = strcspn(more, " ");
        bool found = false;
        for (const char* id = ids; *id != '\0' && !found;) {
            size_t idLength = strcspn(id, " ");
            found = idLength == length && strncmp(id, more, length) == 0;
            id += idLength;
            while (*id == ' ')
                id++;
        }
        size_t used = strlen(ids);
        if (!found && used + length + 2 < size && IsShown(cutscene, more, length))
            snprintf(ids + used, size - used, "%s%.*s", used > 0 ? " " : "", (int)length, more);
        more += length;
        while (*more == ' ')
            more++;
    }
}

// The cutscenes of the index in the maps found, in their order in each map. Those that the program plays one after the
// other are one item, the first of them, which the player plays on into the next ones. Those that it never plays
// (GameDB_FindUnused) are left out: they are only in the list of their map
static void AddCutscenes(const FoundMap* maps, uint32_t mapCount) {
    size_t count;
    const GameDB_Cutscene* cutscenes = GameDB_Cutscenes(&count);
    // played: played after another one; shown: in the chain of an item; walk: the last item whose chain has it (+1)
    bool* played = calloc(count + 1, sizeof(bool));
    bool* shown = calloc(count + 1, sizeof(bool));
    size_t* walk = calloc(count + 1, sizeof(size_t));
    if (played == NULL || shown == NULL || walk == NULL) {
        Log_Error("[Catalog]: Out of memory\n");
        free(played);
        free(shown);
        free(walk);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        int next = NextCutscene(cutscenes, count, i);
        if (next >= 0)
            played[next] = true;
    }
    // The first ones of the chains, then those of the loops that none plays first
    for (size_t pass = 0; pass < 2; pass++)
    for (size_t i = 0; i < count; i++) {
        if (pass == 0 ? played[i] : shown[i])
            continue;
        const GameDB_Cutscene* cutscene = &cutscenes[i];
        if (GameDB_FindUnused(cutscene->map, NULL, cutscene->folder, cutscene->cutscene) != NULL)
            continue;
        // The chain: its duration, its characters, the first line of its subtitles and its cutscenes
        unsigned duration = 0, chainCount = 0;
        char ids[256] = "", numbers[256] = "";
        const char* subtitle = "";
        for (int c = (int)i; c >= 0 && walk[c] != i + 1; c = NextCutscene(cutscenes, count, (size_t)c)) {
            walk[c] = i + 1;
            shown[c] = true;
            duration += cutscenes[c].duration;
            AddCharacterIds(ids, sizeof(ids), &cutscenes[c]);
            if (subtitle[0] == '\0')
                subtitle = cutscenes[c].subtitle;
            size_t used = strlen(numbers);
            snprintf(numbers + used, sizeof(numbers) - used, "%s%s", used > 0 ? ", " : "", cutscenes[c].cutscene);
            chainCount++;
        }
        const FoundMap* found = NULL;
        for (uint32_t m = 0; m < mapCount && found == NULL; m++) {
            if (CompareNoCase(maps[m].id, cutscene->map) == 0)
                found = &maps[m];
        }
        if (found == NULL)
            continue;
        CatalogItem item = { .cutscene = cutscene, .id = cutscene->cutscene, .folder = cutscene->folder, .order = (uint32_t)i };
        char discs[32] = "";
        for (int s = 0; s < CATALOG_SCENES; s++) {
            char scene[4];
            snprintf(scene, sizeof(scene), "%02d", s + 1);
            if (found->scenes[s] == NULL || strstr(cutscene->scenes, scene) == NULL)
                continue;
            item.scenes[s] = found->scenes[s];
            if (item.path == NULL)
                item.path = item.scenes[s];
            size_t length = strlen(discs);
            snprintf(discs + length, sizeof(discs) - length, "%s%d", length == 0 ? "" : ", ", s + 1);
        }
        if (item.path == NULL)
            continue;
        item.map = GameDB_FindMap(found->id, NULL);
        item.group = item.map != NULL && item.map->name[0] != '\0' ? item.map->name : Keep(found->id, strlen(found->id));
        item.rank = item.map != NULL && item.map->area[0] != '\0' ? 0 : 1;
        item.characters = KeepText(ids);
        item.subtitle = subtitle;
        item.chain = KeepText(numbers);
        item.chainCount = chainCount;
        char names[256], text[320];
        CharacterNames(ids, names, sizeof(names));
        snprintf(text, sizeof(text), "\"%s\"", subtitle);
        item.title = subtitle[0] != '\0' ? KeepText(text) : "No dialogue";
        item.detail = KeepText(names[0] != '\0' ? names : "No characters");
        unsigned seconds = (duration + 15) / 30;
        snprintf(text, sizeof(text), "%u:%02u", seconds / 60, seconds % 60);
        item.note = KeepText(text);
        Add(CATALOG_CUTSCENES, item);
    }
    free(played);
    free(shown);
    free(walk);
}

static void AddHuman(Humans* humans, const char* name, size_t length) {
    if (length == 0 || length >= CATALOG_ID_SIZE)
        return;
    char id[CATALOG_ID_SIZE];
    for (size_t i = 0; i < length; i++)
        id[i] = (char)toupper((unsigned char)name[i]);
    id[length] = '\0';
    for (uint32_t i = 0; i < humans->count; i++) {
        if (strcmp(humans->ids[i], id) == 0)
            return;
    }
    char (*grown)[CATALOG_ID_SIZE] = realloc(humans->ids, (humans->count + 1) * sizeof(*humans->ids));
    if (grown == NULL)
        return;
    humans->ids = grown;
    strcpy(humans->ids[humans->count++], id);
}

static bool HasHuman(const Humans* humans, const char* id) {
    for (uint32_t i = 0; i < humans->count; i++) {
        if (CompareNoCase(humans->ids[i], id) == 0)
            return true;
    }
    return false;
}

// The characters of the database with a package in a scene, as the cutscenes find their models
static void AddCharacters(Humans humans[CATALOG_SCENES]) {
    // The packages of humans.afs of each scene, besides the extracted ones listed
    for (int s = 0; s < CATALOG_SCENES; s++) {
        char path[1100];
        snprintf(path, sizeof(path), "%s/scene/%02d/stream/humans.afs", g_catalog.root, s + 1);
        uint32_t count;
        char* names = FS_FileExists(path) ? AFS_ListNames(path, &count) : NULL;
        for (uint32_t i = 0; names != NULL && i < count; i++) {
            const char* name = names + (size_t)i * AFS_NAME_SIZE;
            if (Text_EndsWithIgnoreCase(name, ".pkf"))
                AddHuman(&humans[s], name, strlen(name) - 4);
        }
        free(names);
    }
    size_t count;
    const GameDB_Character* characters = GameDB_Characters(&count);
    for (size_t c = 0; c < count; c++) {
        const GameDB_Character* character = &characters[c];
        if (character->id[0] == '\0' || GameDB_FindCharacter(character->id) != character)
            continue;
        CatalogItem item = { .character = character, .id = character->id, .detail = character->id, .note = character->place };
        char discs[32] = "";
        for (int s = 0; s < CATALOG_SCENES; s++) {
            if (!HasHuman(&humans[s], character->id))
                continue;
            char folder[1100];
            snprintf(folder, sizeof(folder), "%s/scene/%02d", g_catalog.root, s + 1);
            item.scenes[s] = KeepText(folder);
            if (item.path == NULL)
                item.path = item.scenes[s];
            size_t length = strlen(discs);
            snprintf(discs + length, sizeof(discs) - length, "%s%d", length == 0 ? "" : ", ", s + 1);
        }
        if (item.path == NULL)
            continue;
        item.title = character->name[0] != '\0' ? character->name : character->id;
        item.group = character->area[0] != '\0' ? character->area : CATALOG_OTHER;
        item.rank = character->area[0] != '\0' ? 0 : 1;
        if (item.note[0] == '\0') {
            char note[48];
            snprintf(note, sizeof(note), "%s %s", strchr(discs, ',') != NULL ? "Discs" : "Disc", discs);
            item.note = KeepText(note);
        }
        Add(CATALOG_CHARACTERS, item);
    }
}

// A sound bank: the music (bgm), the ambience (amb) and the other banks of each scene
static void AddSoundBank(const char* relative, const char* path) {
    const char* name = strrchr(relative, '/') != NULL ? strrchr(relative, '/') + 1 : relative;
    int scene = -1;
    InScene(relative, &scene);
    char detail[32];
    if (scene >= 0)
        snprintf(detail, sizeof(detail), "Disc %d", scene + 1);
    else
        snprintf(detail, sizeof(detail), "%.*s", (int)(name - relative > 1 ? name - relative - 1 : 0), relative);
    CatalogItem item = { .title = Keep(name, strlen(name) - 4), .detail = KeepText(detail), .note = "Sound bank", .path = path };
    if (StartsNoCase(name, "bgm")) {
        item.group = "Music";
        item.rank = 0;
    }
    else if (StartsNoCase(name, "amb")) {
        item.group = "Ambience";
        item.rank = 2;
    }
    else if (scene >= 0) {
        static const char* const groups[CATALOG_SCENES] = { "Sounds, disc 1", "Sounds, disc 2", "Sounds, disc 3" };
        item.group = groups[scene];
        item.rank = 3;
    }
    else {
        item.group = "Sounds, other";
        item.rank = 4;
    }
    Add(CATALOG_SOUNDS, item);
}

// The entries of an archive of scene/0N/stream/pc/<language>: the streamed music (bgm01.afs, of the English folder) and
// the voices of each scene and language
static void AddStreamed(const char* relative, const char* path) {
    int scene;
    const char* rest = InScene(relative, &scene);
    const char* language = NULL;
    if (rest != NULL && StartsNoCase(rest, "stream/pc/eng/"))
        language = "English";
    else if (rest != NULL && StartsNoCase(rest, "stream/pc/jap/"))
        language = "Japanese";
    if (language == NULL || strchr(rest + 14, '/') != NULL)
        return;
    const char* archive = rest + 14;
    bool music = StartsNoCase(archive, "bgm");
    if (music && language[0] != 'E')
        return;
    char group[64];
    if (music)
        snprintf(group, sizeof(group), "Music, streamed");
    else
        snprintf(group, sizeof(group), "Voices, disc %d, %s", scene + 1, language);
    // The voices are listed by archive, their entries when one is chosen: there are tens of thousands of them
    CatalogItem item = { .group = KeepText(group), .rank = music ? 1 : 5 + scene * 2 + (language[0] == 'J'), .path = path,
        .archive = true, .title = Keep(archive, strlen(archive) - 4) };
    char detail[64];
    snprintf(detail, sizeof(detail), "Disc %d, %s", scene + 1, language);
    item.detail = KeepText(detail);
    item.note = music ? "Streamed music" : "Voices";
    Add(CATALOG_SOUNDS, item);
}

bool Catalog_Build(const char* root) {
    Catalog_Free();
    g_catalog.root = malloc(strlen(root) + 1);
    if (g_catalog.root == NULL)
        return false;
    strcpy(g_catalog.root, root);
    for (char* c = g_catalog.root; *c != '\0'; c++) {
        if (*c == '\\')
            *c = '/';
    }
    size_t rootLength = strlen(g_catalog.root);
    while (rootLength > 0 && g_catalog.root[rootLength - 1] == '/')
        g_catalog.root[--rootLength] = '\0';

    FilePathList list = FS_ListFilesEx(g_catalog.root, NULL, true);
    FoundMap* maps = NULL;
    uint32_t mapCount = 0;
    Humans humans[CATALOG_SCENES] = { { 0 } };
    char relative[1024];
    for (unsigned int i = 0; i < list.count; i++) {
        const char* path = list.paths[i];
        if (strlen(path) <= rootLength + 1 || strlen(path) - rootLength >= sizeof(relative))
            continue;
        strcpy(relative, path + rootLength + 1);
        for (char* c = relative; *c != '\0'; c++) {
            if (*c == '\\')
                *c = '/';
        }
        const char* slash = strrchr(relative, '/');
        CatalogItem item = { .detail = "", .note = "", .rank = slash != NULL ? 1 : 0 };
        item.group = slash != NULL ? Keep(relative, (size_t)(slash - relative)) : CATALOG_TOP;
        item.title = KeepText(slash != NULL ? slash + 1 : relative);
        char full[1100];
        snprintf(full, sizeof(full), "%s/%s", g_catalog.root, relative);
        item.path = KeepText(full);
        Add(CATALOG_FILES, item);

        int scene;
        char id[CATALOG_ID_SIZE];
        const char* rest;
        if (MapOfPath(relative, &scene, id)) {
            uint32_t m = 0;
            while (m < mapCount && strcmp(maps[m].id, id) != 0)
                m++;
            if (m == mapCount) {
                FoundMap found = { .scenes = { NULL } };
                strcpy(found.id, id);
                if (!GROWARRAY_PUSH(maps, mapCount, 64, found))
                    continue;
            }
            maps[m].scenes[scene] = item.path;
        }
        else if ((rest = InScene(relative, &scene)) != NULL && StartsNoCase(rest, "stream/humans/") && Text_EndsWithIgnoreCase(rest, ".pkf") &&
            strchr(rest + 14, '/') == NULL)
            AddHuman(&humans[scene], rest + 14, strlen(rest + 14) - 4);
        else if (Text_EndsWithIgnoreCase(relative, ".snd"))
            AddSoundBank(relative, item.path);
        else if (Text_EndsWithIgnoreCase(relative, ".afs"))
            AddStreamed(relative, item.path);
    }
    FS_FreeList(list);
    AddMaps(maps, mapCount);
    AddCutscenes(maps, mapCount);
    free(maps);
    AddCharacters(humans);
    for (int s = 0; s < CATALOG_SCENES; s++)
        free(humans[s].ids);
    for (int k = 0; k < CATALOG_KINDS; k++)
        Sort(&g_catalog.kinds[k]);
    return g_catalog.kinds[CATALOG_FILES].count > 0;
}

void Catalog_Free(void) {
    for (int k = 0; k < CATALOG_KINDS; k++) {
        free(g_catalog.kinds[k].items);
        free(g_catalog.kinds[k].groups);
    }
    for (uint32_t i = 0; i < g_catalog.stringCount; i++)
        free(g_catalog.strings[i]);
    free(g_catalog.strings);
    free(g_catalog.root);
    memset(&g_catalog, 0, sizeof(g_catalog));
}

const char* Catalog_Root(void) {
    return g_catalog.root;
}

const CatalogItem* Catalog_Items(CatalogKind kind, uint32_t* count) {
    *count = g_catalog.kinds[kind].count;
    return g_catalog.kinds[kind].items;
}

const CatalogGroup* Catalog_Groups(CatalogKind kind, uint32_t* count) {
    *count = g_catalog.kinds[kind].groupCount;
    return g_catalog.kinds[kind].groups;
}

int Catalog_FirstScene(const CatalogItem* item) {
    for (int s = 0; s < CATALOG_SCENES; s++) {
        if (item->scenes[s] != NULL)
            return s;
    }
    return -1;
}
