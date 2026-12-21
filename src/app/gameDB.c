#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/log.h"
#include "core/text.h"
#include "app/gameDB.h"

// resources/Shenmue1Characters.tsv and resources/Shenmue1Maps.tsv, embedded by the build (see embed_resource in
// CMakeLists.txt)
extern const unsigned char g_shenmue1Characters[];
extern const size_t g_shenmue1CharactersSize;
extern const unsigned char g_shenmue1Maps[];
extern const size_t g_shenmue1MapsSize;
extern const unsigned char g_shenmue1GameFunctions[];
extern const size_t g_shenmue1GameFunctionsSize;
extern const unsigned char g_shenmue1Cutscenes[];
extern const size_t g_shenmue1CutscenesSize;
extern const unsigned char g_shenmue1Slots[];
extern const size_t g_shenmue1SlotsSize;
extern const unsigned char g_shenmue1Unused[];
extern const size_t g_shenmue1UnusedSize;
extern const unsigned char g_shenmue1Arrivals[];
extern const size_t g_shenmue1ArrivalsSize;

#define GAMEDB_MAX_COLUMNS  16
#define GAMEDB_BUFFERS      8   // Strings returned by GameDB_CharacterLabel at the same time
#define GAMEDB_LABEL_SIZE   96

// The rows of a table, after the header: the columns of each one point into a copy of the file, with their tabs and
// line ends replaced by '\0'
typedef struct {
    char*           text;
    size_t          count;
    const char**    cells;      // count * columns
    int             columns;
} Table;

static bool g_loaded;
static size_t g_characterCount, g_mapCount, g_gameFunctionCount, g_cutsceneCount, g_slotCount, g_unusedCount, g_arrivalCount;
static GameDB_Arrival* g_arrivals;
static GameDB_Cutscene* g_cutscenes;
static GameDB_SlotCutscene* g_slots;
static GameDB_UnusedCutscene* g_unused;
static GameDB_Character* g_characters;
static GameDB_Map* g_maps;
static GameDB_GameFunction* g_gameFunctions;

// Splits the text in rows of columns cells, the missing ones empty. Returns false on memory error
static bool ReadTable(const unsigned char* data, size_t size, int columns, Table* table) {
    memset(table, 0, sizeof(*table));
    table->columns = columns;
    table->text = malloc(size + 1);
    if (table->text == NULL)
        return false;
    memcpy(table->text, data, size);
    table->text[size] = '\0';
    size_t lines = 1;
    for (size_t i = 0; i < size; i++)
        lines += table->text[i] == '\n';
    table->cells = calloc(lines * columns + 1, sizeof(const char*));
    if (table->cells == NULL)
        return false;
    char* line = table->text;
    bool header = true;
    while (*line != '\0') {
        char* end = strchr(line, '\n');
        char* next = end != NULL ? end + 1 : line + strlen(line);
        if (end != NULL)
            *end = '\0';
        size_t length = strlen(line);
        if (length > 0 && line[length - 1] == '\r') // The checkout can have CRLF
            line[--length] = '\0';
        if (!header && length > 0) {
            const char** cells = &table->cells[table->count++ * columns];
            char* cell = line;
            for (int c = 0; c < columns; c++) {
                cells[c] = cell;
                char* tab = cell != NULL ? strchr(cell, '\t') : NULL;
                if (tab != NULL)
                    *tab = '\0';
                cell = tab != NULL ? tab + 1 : NULL;
                if (cells[c] == NULL)
                    cells[c] = "";
            }
        }
        header = false;
        line = next;
    }
    return true;
}

// id, model, name, jpname, area, place, maps, scenes, wiki
static void LoadCharacters(void) {
    Table table;
    if (!ReadTable(g_shenmue1Characters, g_shenmue1CharactersSize, 9, &table) ||
        (g_characters = calloc(table.count + 1, sizeof(GameDB_Character))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        // Some places are "N/A": unknown
        if (strcmp(cells[5], "N/A") == 0)
            cells[5] = "";
        g_characters[g_characterCount++] = (GameDB_Character) { cells[0], cells[1], cells[2], cells[4], cells[5], cells[3],
            cells[6], cells[7], cells[8] };
    }
}

#define GAMEDB_MAP_VIEW_COLUMN  8

// The view of the picture of a map: "x,y,z,tx,ty,tz", position and target, then its date: ",1986-12-02 10:00",
// ",nodate" without date, nothing for that of the start
static void ReadView(const char* text, GameDB_Map* map) {
    float* view = map->view;
    int end = 0;
    map->hasView = sscanf(text, "%f,%f,%f,%f,%f,%f%n", &view[0], &view[1], &view[2], &view[3], &view[4], &view[5], &end) == 6;
    map->viewDate = GAMEDB_DATE_DEFAULT;
    if (!map->hasView || text[end] != ',')
        return;
    WEATHER_Date* date = &map->date;
    if (strcmp(text + end + 1, "nodate") == 0)
        map->viewDate = GAMEDB_DATE_OFF;
    else if (sscanf(text + end + 1, "%d-%d-%d %d:%d", &date->year, &date->month, &date->day, &date->hour, &date->minute) == 5)
        map->viewDate = GAMEDB_DATE_AT;
}

// The cell of the view of a map (see ReadView)
static void WriteView(const GameDB_Map* map, char* cell, size_t size) {
    const float* view = map->view;
    int length = snprintf(cell, size, "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f", view[0], view[1], view[2], view[3], view[4], view[5]);
    const WEATHER_Date* date = &map->date;
    if (map->viewDate == GAMEDB_DATE_OFF)
        snprintf(cell + length, size - length, ",nodate");
    else if (map->viewDate == GAMEDB_DATE_AT)
        snprintf(cell + length, size - length, ",%04d-%02d-%02d %02d:%02d", date->year, date->month, date->day, date->hour,
            date->minute);
}

// id, ipac, scenes, name, area, kind, notes, loading, view
static void LoadMaps(void) {
    Table table;
    if (!ReadTable(g_shenmue1Maps, g_shenmue1MapsSize, 9, &table) || (g_maps = calloc(table.count + 1, sizeof(GameDB_Map))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        GameDB_Map* map = &g_maps[g_mapCount++];
        *map = (GameDB_Map) { cells[0], cells[1], cells[3], cells[4], cells[2], cells[5], cells[6], cells[7] };
        ReadView(cells[GAMEDB_MAP_VIEW_COLUMN], map);
    }
}

// id (hexadecimal), handler, arguments, name, description, character ("yes")
static void LoadGameFunctions(void) {
    Table table;
    if (!ReadTable(g_shenmue1GameFunctions, g_shenmue1GameFunctionsSize, 6, &table) ||
        (g_gameFunctions = calloc(table.count + 1, sizeof(GameDB_GameFunction))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        g_gameFunctions[g_gameFunctionCount++] = (GameDB_GameFunction) { (int)strtol(cells[0], NULL, 16), cells[1],
            cells[2], cells[3], cells[4], strcmp(cells[5], "yes") == 0 };
    }
}

// map, scenes, cutscene, folder, duration, next, characters, hour, subtitle
static void LoadCutscenes(void) {
    Table table;
    if (!ReadTable(g_shenmue1Cutscenes, g_shenmue1CutscenesSize, 9, &table) ||
        (g_cutscenes = calloc(table.count + 1, sizeof(GameDB_Cutscene))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        int hour, minute;
        g_cutscenes[g_cutsceneCount++] = (GameDB_Cutscene) { cells[0], cells[1], cells[2], cells[3],
            (unsigned)strtoul(cells[4], NULL, 10), cells[5], cells[6],
            sscanf(cells[7], "%d:%d", &hour, &minute) == 2 ? hour * 60 + minute : -1, cells[8] };
    }
}

// map, scene, slot, source, package, file, notes
static void LoadSlots(void) {
    Table table;
    if (!ReadTable(g_shenmue1Slots, g_shenmue1SlotsSize, 7, &table) ||
        (g_slots = calloc(table.count + 1, sizeof(GameDB_SlotCutscene))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        g_slots[g_slotCount++] = (GameDB_SlotCutscene) { cells[0], cells[1], atoi(cells[2]), cells[3], cells[4], cells[5],
            cells[6] };
    }
}

// map, scene, folder, cutscene, instead, notes
static void LoadUnused(void) {
    Table table;
    if (!ReadTable(g_shenmue1Unused, g_shenmue1UnusedSize, 6, &table) ||
        (g_unused = calloc(table.count + 1, sizeof(GameDB_UnusedCutscene))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        g_unused[g_unusedCount++] = (GameDB_UnusedCutscene) { cells[0], cells[1], cells[2], cells[3], cells[4], cells[5] };
    }
}

// map, scene, point, from
static void LoadArrivals(void) {
    Table table;
    if (!ReadTable(g_shenmue1Arrivals, g_shenmue1ArrivalsSize, 4, &table) ||
        (g_arrivals = calloc(table.count + 1, sizeof(GameDB_Arrival))) == NULL) {
        Log_Error("[GameDB]: Out of memory\n");
        return;
    }
    for (size_t i = 0; i < table.count; i++) {
        const char** cells = &table.cells[i * table.columns];
        g_arrivals[g_arrivalCount++] = (GameDB_Arrival) { cells[0], cells[1], atoi(cells[2]), cells[3] };
    }
}

static void Load(void) {
    if (g_loaded)
        return;
    g_loaded = true;
    LoadCharacters();
    LoadMaps();
    LoadGameFunctions();
    LoadCutscenes();
    LoadSlots();
    LoadUnused();
    LoadArrivals();
}

const GameDB_Arrival* GameDB_Arrivals(const char* map, const char* scene, size_t* count) {
    Load();
    *count = 0;
    for (size_t i = 0; i < g_arrivalCount; i++) {
        if (Text_EqualsIgnoreCase(g_arrivals[i].map, map) && strcmp(g_arrivals[i].scene, scene) == 0) {
            // The rows of a map and a scene follow each other
            size_t first = i;
            while (i < g_arrivalCount && Text_EqualsIgnoreCase(g_arrivals[i].map, map) &&
                strcmp(g_arrivals[i].scene, scene) == 0)
                i++;
            *count = i - first;
            return &g_arrivals[first];
        }
    }
    return NULL;
}

const GameDB_Arrival* GameDB_OnlyArrival(const char* map, const char* scene) {
    size_t count;
    const GameDB_Arrival* arrivals = GameDB_Arrivals(map, scene, &count);
    return count == 1 ? arrivals : NULL;
}

const GameDB_Cutscene* GameDB_Cutscenes(size_t* count) {
    Load();
    *count = g_cutsceneCount;
    return g_cutscenes;
}

const GameDB_SlotCutscene* GameDB_SlotCutscenes(size_t* count) {
    Load();
    *count = g_slotCount;
    return g_slots;
}

const GameDB_UnusedCutscene* GameDB_FindUnused(const char* map, const char* scene, const char* folder, const char* cutscene) {
    Load();
    for (size_t i = 0; i < g_unusedCount; i++) {
        const GameDB_UnusedCutscene* unused = &g_unused[i];
        if (Text_EqualsIgnoreCase(unused->map, map) && (scene == NULL || strcmp(unused->scene, scene) == 0) &&
            Text_EqualsIgnoreCase(unused->folder, folder) && Text_EqualsIgnoreCase(unused->cutscene, cutscene))
            return unused;
    }
    return NULL;
}

const GameDB_Cutscene* GameDB_FindCutscene(const char* map, const char* scene, const char* cutscene, const char* folder) {
    Load();
    for (size_t i = 0; i < g_cutsceneCount; i++) {
        const GameDB_Cutscene* c = &g_cutscenes[i];
        if (!Text_EqualsIgnoreCase(c->map, map) || !Text_EqualsIgnoreCase(c->cutscene, cutscene) ||
            !Text_EqualsIgnoreCase(c->folder, folder))
            continue;
        // e.g. "01,02,03"
        for (const char* s = c->scenes; *s != '\0'; s += s[2] == ',' ? 3 : 2) {
            if (strncmp(s, scene, 2) == 0)
                return c;
            if (s[2] == '\0')
                break;
        }
    }
    return NULL;
}

const GameDB_Character* GameDB_Characters(size_t* count) {
    Load();
    *count = g_characterCount;
    return g_characters;
}

const GameDB_Map* GameDB_Maps(size_t* count) {
    Load();
    *count = g_mapCount;
    return g_maps;
}

const GameDB_GameFunction* GameDB_FindGameFunction(int id) {
    Load();
    for (size_t i = 0; i < g_gameFunctionCount; i++) {
        if (g_gameFunctions[i].id == id)
            return &g_gameFunctions[i];
    }
    return NULL;
}

const bool* GameDB_CharacterFunctions(void) {
    static bool functions[GAMEDB_GAME_FUNCTIONS];
    static bool filled;
    if (!filled) {
        Load();
        for (size_t i = 0; i < g_gameFunctionCount; i++) {
            if (g_gameFunctions[i].id >= 0 && g_gameFunctions[i].id < GAMEDB_GAME_FUNCTIONS)
                functions[g_gameFunctions[i].id] = g_gameFunctions[i].character;
        }
        filled = true;
    }
    return functions;
}

const char* GameDB_GameFunctionName(int id) {
    const GameDB_GameFunction* function = GameDB_FindGameFunction(id);
    return function != NULL && function->name[0] != '\0' ? function->name : NULL;
}

const GameDB_Character* GameDB_FindCharacter(const char* id) {
    Load();
    if (id == NULL || id[0] == '\0')
        return NULL;
    for (size_t i = 0; i < g_characterCount; i++) {
        if (Text_EqualsIgnoreCase(g_characters[i].id, id))
            return &g_characters[i];
    }
    return NULL;
}

const char* GameDB_CharacterName(const char* id) {
    const GameDB_Character* character = GameDB_FindCharacter(id);
    return character != NULL && character->name[0] != '\0' ? character->name : NULL;
}

const char* GameDB_CharacterDisplay(const char* id) {
    const char* name = GameDB_CharacterName(id);
    return name != NULL ? name : id;
}

const char* GameDB_CharacterLabel(const char* id) {
    static char buffers[GAMEDB_BUFFERS][GAMEDB_LABEL_SIZE];
    static int next;
    char* buffer = buffers[next];
    next = (next + 1) % GAMEDB_BUFFERS;
    const char* name = GameDB_CharacterName(id);
    if (name != NULL)
        snprintf(buffer, GAMEDB_LABEL_SIZE, "%s  %s", id, name);
    else
        snprintf(buffer, GAMEDB_LABEL_SIZE, "%s", id);
    return buffer;
}

const char* GameDB_CharacterPlace(const char* id) {
    static char buffer[GAMEDB_LABEL_SIZE * 2];
    const GameDB_Character* character = GameDB_FindCharacter(id);
    if (character == NULL || (character->area[0] == '\0' && character->place[0] == '\0'))
        return NULL;
    // The place once when it is the area (e.g. Hazuki Residence)
    if (Text_EqualsIgnoreCase(character->area, character->place))
        return character->place;
    snprintf(buffer, sizeof(buffer), "%s%s%s", character->area, character->area[0] != '\0' && character->place[0] != '\0' ? ", " : "",
        character->place);
    return buffer;
}

const GameDB_Map* GameDB_FindMap(const char* id, const char* ipac) {
    Load();
    if (id == NULL || id[0] == '\0')
        return NULL;
    if (ipac == NULL)
        ipac = "";
    for (size_t i = 0; i < g_mapCount; i++) {
        if (Text_EqualsIgnoreCase(g_maps[i].id, id) && Text_EqualsIgnoreCase(g_maps[i].ipac, ipac))
            return &g_maps[i];
    }
    return NULL;
}

const GameDB_Map* GameDB_MapOfFile(const char* path) {
    // The names of the folder and of its parent
    char folders[2][64] = { "", "" };
    const char* end = path + strlen(path);
    for (int f = -1; f < 2 && end > path; f++) {
        const char* start = end;
        while (start > path && start[-1] != '/' && start[-1] != '\\')
            start--;
        if (f >= 0)
            snprintf(folders[f], sizeof(folders[f]), "%.*s", (int)(end - start), start);
        end = start > path ? start - 1 : path;
    }
    const GameDB_Map* map = GameDB_FindMap(folders[1], folders[0]);
    return map != NULL ? map : GameDB_FindMap(folders[0], NULL);
}

// Whether a line of the table of the maps is the row of a map: its cells id and ipac
static bool IsMapRow(const char* line, const char* end, const GameDB_Map* map) {
    char cells[2][64] = { "", "" };
    const char* cell = line;
    for (int c = 0; c < 2 && cell < end; c++) {
        const char* tab = memchr(cell, '\t', end - cell);
        const char* cellEnd = tab != NULL ? tab : end;
        snprintf(cells[c], sizeof(cells[c]), "%.*s", (int)(cellEnd - cell), cell);
        cell = cellEnd + 1;
    }
    return Text_EqualsIgnoreCase(cells[0], map->id) && Text_EqualsIgnoreCase(cells[1], map->ipac);
}

bool GameDB_SaveMapView(const GameDB_Map* map, const float view[6], GameDB_MapDate viewDate, const WEATHER_Date* date,
    const char* tsvPath) {
    if (map < g_maps || map >= g_maps + g_mapCount || (viewDate == GAMEDB_DATE_AT && date == NULL))
        return false;
    GameDB_Map* edited = &g_maps[map - g_maps];
    memcpy(edited->view, view, sizeof(edited->view));
    edited->hasView = true;
    edited->viewDate = viewDate;
    if (viewDate == GAMEDB_DATE_AT)
        edited->date = *date;
    // The file of the sources, not a file of the game
    FILE* file = fopen(tsvPath, "rb");
    if (file == NULL) {
        Log_Error("[GameDB]: Can't read %s\n", tsvPath);
        return false;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    char* text = size > 0 ? malloc((size_t)size) : NULL;
    char* output = size > 0 ? malloc((size_t)size + 256) : NULL;
    bool read = text != NULL && output != NULL && fread(text, 1, (size_t)size, file) == (size_t)size;
    fclose(file);
    if (!read) {
        Log_Error("[GameDB]: Can't read %s\n", tsvPath);
        free(text);
        free(output);
        return false;
    }
    char cell[160];
    WriteView(edited, cell, sizeof(cell));
    size_t length = 0;
    bool found = false;
    const char* textEnd = text + size;
    for (const char* line = text; line < textEnd;) {
        const char* newline = memchr(line, '\n', textEnd - line);
        const char* next = newline != NULL ? newline + 1 : textEnd;
        // The contents, without the line end, kept as it is (CRLF or LF)
        const char* end = newline != NULL ? newline : textEnd;
        if (end > line && end[-1] == '\r')
            end--;
        if (!found && line != text && IsMapRow(line, end, map)) {
            found = true;
            // The cells before the view, the missing ones added, the view, then those after it
            const char* start = line;
            int tabs = 0;
            while (start < end && tabs < GAMEDB_MAP_VIEW_COLUMN) {
                if (*start++ == '\t')
                    tabs++;
            }
            memcpy(output + length, line, start - line);
            length += start - line;
            for (; tabs < GAMEDB_MAP_VIEW_COLUMN; tabs++)
                output[length++] = '\t';
            memcpy(output + length, cell, strlen(cell));
            length += strlen(cell);
            const char* after = memchr(start, '\t', end - start);
            line = after != NULL ? after : end;
        }
        memcpy(output + length, line, next - line);
        length += next - line;
        line = next;
    }
    free(text);
    if (!found) {
        Log_Error("[GameDB]: No row of %s %s in %s\n", map->id, map->ipac, tsvPath);
        free(output);
        return false;
    }
    file = fopen(tsvPath, "wb");
    bool written = file != NULL && fwrite(output, 1, length, file) == length;
    if (file != NULL)
        fclose(file);
    free(output);
    if (!written)
        Log_Error("[GameDB]: Can't write %s\n", tsvPath);
    return written;
}
