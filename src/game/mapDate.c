#include <stdio.h>
#include <string.h>
#include <raylib.h>
#include "core/fileSystem.h"
#include "core/log.h"
#include "core/thread.h"
#include "app/gameDB.h"
#include "game/mapDate.h"
#include "game/mapProgram.h"

#define MAPDATE_PATH_SIZE 1200

// The WEATHER.BIN files of the game, from the content folder, in this order: the one of coldinit, extracted or in its
// package, has more days than the others, which are equal
static const char* const g_weatherFiles[] = { "misc/coldinit/WEATHER.bin", "misc/coldinit.pks", "misc/cold_s/WEATHER.bin", "sprite/weather.bin" };

#define MAPDATE_KEPT 16

typedef struct {
    const BC_Program*   program;    // Of the session, NULL if none
    const SCNMap_Setup* map;        // What the map loads at its start, NULL if not loaded
    char            content[MAPDATE_PATH_SIZE];     // Folder of the weather loaded
    WEATHER_File    weather;
    bool            hasWeather;
    // The emulation: the thread computes worker at workerTime; display is the result at displayTime
    Thread          thread;
    AtomicInt       done;
    SCNDisplay_Time workerTime;
    SCNDisplay      worker;
    bool            workerOk;
    SCNDisplay_Time displayTime;
    SCNDisplay      display;
    bool            displayValid;
    SCNDisplay_Time requested;
    bool            hasRequest;
    bool            hasArrival;     // The point of arrival in the map, when the programs of its scene give only one
    uint32_t        arrival;
    // The last displays computed, the next one written over the oldest
    SCNDisplay      kept[MAPDATE_KEPT];
    uint32_t        keptCount;
    uint32_t        keptNext;
} MapDateState;

static MapDateState g_date;

static void LoadWeather(const char* content) {
    if (g_date.hasWeather && strcmp(g_date.content, content) == 0)
        return;
    if (g_date.hasWeather)
        WEATHER_Free(&g_date.weather);
    g_date.hasWeather = false;
    snprintf(g_date.content, sizeof(g_date.content), "%s", content);
    for (size_t i = 0; i < sizeof(g_weatherFiles) / sizeof(g_weatherFiles[0]) && !g_date.hasWeather; i++) {
        char path[MAPDATE_PATH_SIZE];
        snprintf(path, sizeof(path), "%s/%s", content, g_weatherFiles[i]);
        if (FS_FileExists(path) && WEATHER_Load(path, &g_date.weather)) {
            g_date.hasWeather = true;
            Log_Info("[MapDate]: weather of %s\n", path);
        }
    }
}

static void Join(void) {
    if (g_date.thread != NULL) {
        Thread_Join(g_date.thread);
        g_date.thread = NULL;
    }
}

// The point of arrival in the map: the only one that the programs of its scene give when Ryo goes to it (e.g. 0 for
// scene/02/ms08, whose program has a way for the point 90, which waits for the pad to choose a cutscene)
static void FindArrival(const char* mapinfoPath) {
    g_date.hasArrival = false;
    char name[64], path[MAPDATE_PATH_SIZE];
    char scene[3], map[16];
    // actNN_<map>.scn
    if (!MapProgram_ScnPath(mapinfoPath, name, sizeof(name), path, sizeof(path)) ||
        sscanf(name, "act%2[0-9]_%15[^.]", scene, map) != 2)
        return;
    const GameDB_Arrival* arrival = GameDB_OnlyArrival(map, scene);
    if (arrival != NULL) {
        g_date.hasArrival = true;
        g_date.arrival = (uint32_t)arrival->point;
        Log_Info("[MapDate]: point of arrival %d (from %s)\n", arrival->point, arrival->from);
    }
}

bool MapDate_Open(const MapSession* session) {
    MapDate_Close();
    if (session == NULL)
        return false;
    const char* mapinfoPath = session->path;
    char content[MAPDATE_PATH_SIZE];
    if (MapProgram_ContentFolder(mapinfoPath, content, sizeof(content)))
        LoadWeather(content);
    if (!session->bytecode.loaded)
        return false;
    FindArrival(mapinfoPath);
    g_date.program = &session->bytecode.program;
    g_date.map = session->hasSetup ? &session->setup : NULL;
    return true;
}

void MapDate_Close(void) {
    Join();
    g_date.program = NULL;
    g_date.map = NULL;
    g_date.keptCount = g_date.keptNext = 0;
    g_date.displayValid = false;
    g_date.hasRequest = false;
    Atomic_Store(&g_date.done, 0);
}

bool MapDate_HasProgram(void) {
    return g_date.program != NULL;
}

const BC_Program* MapDate_Program(void) {
    return g_date.program;
}

const SCNMap_Setup* MapDate_Map(void) {
    return g_date.map;
}

const WEATHER_File* MapDate_Weather(void) {
    return g_date.hasWeather ? &g_date.weather : NULL;
}

uint8_t MapDate_Events(const WEATHER_Date* date) {
    uint8_t events = 0;
    if (g_date.hasWeather && !WEATHER_Day(&g_date.weather, date, &events, NULL))
        events = 0;
    return events;
}

static void Worker(void* arg) {
    (void)arg;
    double start = GetTime();
    g_date.workerOk = SCNDisplay_Run(g_date.program, &g_date.workerTime, g_date.map, &g_date.worker);
    Log_Info("[Timing]: program at %02d:%02d in %.0f ms\n", g_date.workerTime.hour, g_date.workerTime.minute,
        (GetTime() - start) * 1000.0);
    Atomic_Store(&g_date.done, 1);
}

static bool SameTime(const SCNDisplay_Time* a, const SCNDisplay_Time* b) {
    return a->year == b->year && a->month == b->month && a->day == b->day && a->hour == b->hour && a->minute == b->minute &&
        a->events == b->events && a->hasArrival == b->hasArrival && a->arrival == b->arrival;
}

static void Collect(void) {
    g_date.display = g_date.worker;
    g_date.displayTime = g_date.workerTime;
    g_date.displayValid = g_date.workerOk;
    if (g_date.workerOk)
        MapDate_Keep(&g_date.worker);
}

void MapDate_Keep(const SCNDisplay* display) {
    g_date.kept[g_date.keptNext] = *display;
    g_date.keptNext = (g_date.keptNext + 1) % MAPDATE_KEPT;
    if (g_date.keptCount < MAPDATE_KEPT)
        g_date.keptCount++;
}

bool MapDate_Compute(const SCNDisplay_Time* time, SCNDisplay* display) {
    return g_date.program != NULL && SCNDisplay_Run(g_date.program, time, g_date.map, display);
}

SCNDisplay_Time MapDate_TimeOf(const WEATHER_Date* date) {
    return (SCNDisplay_Time) { date->year, date->month, date->day, date->hour, date->minute, MapDate_Events(date),
        g_date.hasArrival, g_date.arrival };
}

// Takes the display of the requested time if it was computed before. A program that doesn't ask for the date nor for the
// events of the day (the only calls that the time answers) does the same at any time
static bool TakeKept(void) {
    for (uint32_t i = 0; i < g_date.keptCount; i++) {
        const SCNDisplay* kept = &g_date.kept[i];
        bool timeless = kept->dateQueries == 0 && kept->eventQueries == 0;
        if (!timeless && !SameTime(&kept->time, &g_date.requested))
            continue;
        g_date.display = *kept;
        g_date.display.time = g_date.displayTime = g_date.requested;
        g_date.displayValid = true;
        return true;
    }
    return false;
}

static void Start(void) {
    g_date.workerTime = g_date.requested;
    Atomic_Store(&g_date.done, 0);
    g_date.thread = Thread_Create(Worker, NULL);
    if (g_date.thread == NULL) {
        // In this thread
        Worker(NULL);
        Collect();
    }
}

void MapDate_Request(const WEATHER_Date* date) {
    if (g_date.program == NULL)
        return;
    g_date.requested = MapDate_TimeOf(date);
    g_date.hasRequest = true;
    if (g_date.thread == NULL && !(g_date.displayValid && SameTime(&g_date.displayTime, &g_date.requested)) && !TakeKept())
        Start();
}

const SCNDisplay* MapDate_Display(void) {
    if (g_date.thread != NULL && Atomic_Load(&g_date.done)) {
        Join();
        Collect();
        if (g_date.hasRequest && !SameTime(&g_date.workerTime, &g_date.requested) && !TakeKept())
            Start();
    }
    return g_date.displayValid && g_date.hasRequest ? &g_date.display : NULL;
}

const SCNDisplay* MapDate_WaitDisplay(void) {
    while (g_date.thread != NULL) {
        Join();
        Collect();
        if (g_date.hasRequest && !SameTime(&g_date.workerTime, &g_date.requested) && !TakeKept())
            Start();
    }
    return g_date.displayValid && g_date.hasRequest ? &g_date.display : NULL;
}

bool MapDate_Current(void) {
    return g_date.displayValid && g_date.hasRequest && SameTime(&g_date.displayTime, &g_date.requested);
}

bool MapDate_Busy(void) {
    return g_date.thread != NULL;
}
