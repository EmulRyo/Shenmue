#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "corpus.h"
#include "app/gameDB.h"
#include "formats/map/weather.h"
#include "formats/script/scn.h"
#include "render/fog.h"
#include "scenario/scnDisplay.h"
#include "scenario/scnSky.h"
#include "test.h"

// WEATHER.BIN, the skies, the fog and the light that the weather chooses, and the display of the maps by the scene programs at a date: the files have the 4 chunks, the events of
// FCAS are those of the wiki (snow on the ground, Christmas and New Year), and the emulation of the 136 SCN files at
// the dates of the events gives the variants of the maps that the wiki describes (e.g. MAPY with snow in
// scene/01/jd00, MAP04 hidden in betd, MAP.MT5 and MAP01 hidden in scene/02/ms08 with the screen covered)

static void CheckWeather(const char* content, const char* name, uint32_t days, int lastMonth, int lastDay) {
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/%s", content, name);
    WEATHER_File file;
    if (!WEATHER_Load(path, &file)) {
        CHECK(false, "%s: not read", name);
        return;
    }
    CHECK_EQ(file.dayCount, days, name);
    WEATHER_Date first, last;
    CHECK(WEATHER_FirstDay(&file, &first) && first.year == 1986 && first.month == 11 && first.day == 29, "%s: first day", name);
    CHECK(WEATHER_LastDay(&file, &last) && last.year == 1987 && last.month == lastMonth && last.day == lastDay, "%s: last day", name);
    // The events: bit 1 on 41 days, bit 2 from 15 to 25 December, bit 3 from 1 to 5 January, bit 0 never
    uint32_t counts[8] = { 0 };
    for (WEATHER_Date date = first; WEATHER_CompareDays(&date, &last) <= 0; WEATHER_AddDays(&date, 1)) {
        uint8_t events;
        CHECK(WEATHER_Day(&file, &date, &events, NULL), "%s: no entry for %d-%d-%d", name, date.year, date.month, date.day);
        for (int b = 0; b < 8; b++)
            counts[b] += (events >> b) & 1;
        bool christmas = date.month == 12 && date.day >= 15 && date.day <= 25;
        bool newYear = date.month == 1 && date.day <= 5;
        CHECK(((events & WEATHER_EVENT_CHRISTMAS) != 0) == christmas && ((events & WEATHER_EVENT_NEW_YEAR) != 0) == newYear,
            "%s: events 0x%X on %d-%d-%d", name, events, date.year, date.month, date.day);
    }
    CHECK_EQ(counts[0], 0, "days with the bit 0");
    CHECK_EQ(counts[1], 41, "days with snow on the ground");
    // It snows on the first day (the snow of the start of the game), and the day is a Saturday
    CHECK(WEATHER_Intensity(&file, WEATHER_SNOW, &(WEATHER_Date) { 1986, 11, 29, 6, 0 }) > 0.9f, "%s: snow on 29 November", name);
    CHECK_EQ(WEATHER_Weekday(&first), 6, "day of the week of 29 November 1986");
    WEATHER_Free(&file);
}

// The skies that the weather module chooses (scnSky.h): by the hour on a clear day (3 December 1986), cloudy on
// 2 December, rain on 8 December and snowfall on 11 December at 10:00, and by the hour only without weather
static void CheckSkies(const char* content) {
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/misc/coldinit.pks", content);
    WEATHER_File file;
    if (!WEATHER_Load(path, &file)) {
        CHECK(false, "misc/coldinit.pks: not read");
        return;
    }
    static const struct { WEATHER_Date date; SCNSky_Weather sky; } checks[] = {
        { { 1986, 12, 3, 6, 30 }, SCNSKY_DAWN }, { { 1986, 12, 3, 10, 0 }, SCNSKY_DAY },
        { { 1986, 12, 3, 17, 0 }, SCNSKY_SUNSET }, { { 1986, 12, 3, 19, 30 }, SCNSKY_NIGHT },
        { { 1986, 12, 2, 10, 0 }, SCNSKY_CLOUDY }, { { 1986, 12, 8, 10, 0 }, SCNSKY_RAIN }, { { 1986, 12, 11, 10, 0 }, SCNSKY_RAIN },
    };
    for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++) {
        const WEATHER_Date* date = &checks[i].date;
        SCNSky_Weather sky = SCNSky_WeatherSky(&file, date);
        CHECK(sky == checks[i].sky, "sky on %d-%d-%d at %d:%02d: %s, expected %s", date->year, date->month, date->day,
            date->hour, date->minute, SCNSky_WeatherName(sky), SCNSky_WeatherName(checks[i].sky));
    }
    WEATHER_Free(&file);
    // The limits of the hours: 5:30, 7:30, 16:30 and 18:00
    static const int hours[][3] = { { 5, 29, SCNSKY_NIGHT }, { 5, 30, SCNSKY_DAWN }, { 7, 29, SCNSKY_DAWN }, { 7, 30, SCNSKY_DAY },
        { 16, 29, SCNSKY_DAY }, { 16, 30, SCNSKY_SUNSET }, { 17, 59, SCNSKY_SUNSET }, { 18, 0, SCNSKY_NIGHT } };
    for (size_t i = 0; i < sizeof(hours) / sizeof(hours[0]); i++) {
        WEATHER_Date date = { 1986, 12, 3, hours[i][0], hours[i][1] };
        CHECK(SCNSky_WeatherSky(NULL, &date) == (SCNSky_Weather)hours[i][2], "sky at %d:%02d", hours[i][0], hours[i][1]);
    }
    CHECK(strcmp(SCNSky_WeatherFile(SCNSKY_SUNSET), "SCROLL66.SPR") == 0 && strcmp(SCNSky_WeatherFile(SCNSKY_RAIN), "SCROLL64.SPR") == 0,
        "files of the skies");
}

static bool Near(float a, float b) {
    return fabsf(a - b) < 0.001f;
}

// The part of the fog at some depths: that of the ending of scene/03/mend, which starts before 1 / 256 of its end, and the
// default one, which starts after it; none if it is black
static void CheckFog(void) {
    Fog_Settings ending = { true, 0.1f, 1400.0f, 1.3f, { 0.63f, 0.42f, 0.31f }, 0.0f };
    CHECK(fabsf(Fog_Part(&ending, 0.0f) - 1.3f / 128.0f) < 0.001f && fabsf(Fog_Part(&ending, 11.3f) - 0.5627f) < 0.001f &&
        fabsf(Fog_Part(&ending, 1000.0f) - 1.3f) < 0.001f, "fog of the ending");
    Fog_Settings standard = { true, 20.0f, 800.0f, 1.0f, { 1.0f, 1.0f, 1.0f }, 0.0f };
    CHECK(Fog_Part(&standard, 20.0f) == 0.0f && fabsf(Fog_Part(&standard, 800.0f) - 1.0f) < 0.001f, "default fog");
    Fog_Settings black = { true, 0.1f, 1000.0f, 0.23f, { 0.0f, 0.0f, 0.0f }, 0.0f };
    CHECK(Fog_Part(&black, 500.0f) == 0.0f && Fog_Part(NULL, 500.0f) == 0.0f, "black fog");
}

// The tables of the hours of the weather module (scnSky.h): 12, 10, 9 and 9 entries in the order of the hours from 0:00,
// the fog and the light of an entry at its hour, interpolated between two entries, the mix of the tables by the weather
static void CheckAir(const char* content) {
    static const uint32_t counts[SCNSKY_TABLE_COUNT] = { 12, 10, 9, 9 };
    for (int t = 0; t < SCNSKY_TABLE_COUNT; t++) {
        uint32_t count;
        const SCNSky_Key* keys = SCNSky_TableKeys((SCNSky_Table)t, &count);
        CHECK_EQ(count, counts[t], "entries of a table of the hours");
        for (uint32_t k = 0; k < count; k++) {
            CHECK(keys[k].time < 86400 && (k == 0 ? keys[k].time == 0 : keys[k].time > keys[k - 1].time), "table %d: hour of the entry %u", t, k);
            CHECK(keys[k].fog[1].density >= keys[k].fog[0].density && keys[k].fog[0].nearDistance < keys[k].fog[0].farDistance &&
                (keys[k].fog[0].color >> 24) == 0, "table %d: fog of the entry %u", t, k);
        }
    }
    // Without weather, the clear sky: at 12:00 its entry, at 10:00 halfway from 8:00 to 12:00
    uint32_t count;
    const SCNSky_Key* clear = SCNSky_TableKeys(SCNSKY_TABLE_CLEAR, &count);
    SCNSky_Air air;
    SCNSky_AirAt(NULL, &(WEATHER_Date) { 1986, 12, 3, 12, 0 }, &air);
    CHECK(Near(air.weights[SCNSKY_TABLE_CLEAR], 1.0f) && Near(air.fog.nearDistance, clear[5].fog[0].nearDistance) &&
        Near(air.fog.density, clear[5].fog[0].density) && air.fog.color == clear[5].fog[0].color && air.fog.top == clear[5].fog[0].top &&
        air.fog.bottom == clear[5].fog[0].bottom && Near(air.ambient, clear[5].ambient),
        "clear sky at 12:00");
    SCNSky_AirAt(NULL, &(WEATHER_Date) { 1986, 12, 3, 10, 0 }, &air);
    CHECK(clear[4].time == 8 * 3600 && Near(air.intensity, (clear[4].intensity + clear[5].intensity) / 2.0f) &&
        Near(air.fog.density, (clear[4].fog[0].density + clear[5].fog[0].density) / 2.0f), "clear sky at 10:00");
    SCNSky_AirAt(NULL, &(WEATHER_Date) { 1986, 12, 3, 23, 30 }, &air);
    CHECK(Near(air.ambient, (clear[11].ambient + clear[0].ambient) / 2.0f), "clear sky at 23:30, from the last entry to the first");
    // With the weather: overcast (clouds 1) on 2 December, rain by day on 8 December (clouds 0.79, rain 0.66: the clouds
    // replaced by the rain), and clouds and rain at 21:00 on 12 December (0.82 and 0.51), when the rain doesn't replace
    // the clouds
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/misc/coldinit.pks", content);
    WEATHER_File file;
    if (!WEATHER_Load(path, &file)) {
        CHECK(false, "misc/coldinit.pks: not read");
        return;
    }
    SCNSky_AirAt(&file, &(WEATHER_Date) { 1986, 12, 2, 10, 0 }, &air);
    CHECK(Near(air.weights[SCNSKY_TABLE_CLOUDS], 1.0f), "clouds on 2 December: %g", air.weights[SCNSKY_TABLE_CLOUDS]);
    SCNSky_AirAt(&file, &(WEATHER_Date) { 1986, 12, 8, 10, 0 }, &air);
    CHECK(Near(air.weights[SCNSKY_TABLE_RAIN], 1.0f), "rain by day on 8 December: %g", air.weights[SCNSKY_TABLE_RAIN]);
    SCNSky_AirAt(&file, &(WEATHER_Date) { 1986, 12, 12, 21, 0 }, &air);
    float sum = 0.0f;
    for (int t = 0; t < SCNSKY_TABLE_COUNT; t++)
        sum += air.weights[t];
    CHECK(Near(sum, 1.0f) && air.weights[SCNSKY_TABLE_CLOUDS] > 0.0f && air.weights[SCNSKY_TABLE_RAIN] > 0.0f,
        "clouds and rain at night on 12 December: %g and %g", air.weights[SCNSKY_TABLE_CLOUDS], air.weights[SCNSKY_TABLE_RAIN]);
    WEATHER_Free(&file);
}

// The dates of the checks: a day without event, with snow, Christmas without snow, and New Year with snow
static const SCNDisplay_Time g_times[] = {
    { 1986, 12, 3, 12, 0, 0 },
    { 1986, 12, 11, 12, 0, WEATHER_EVENT_SNOW },
    { 1986, 12, 20, 12, 0, WEATHER_EVENT_CHRISTMAS },
    { 1987, 1, 1, 12, 0, WEATHER_EVENT_NEW_YEAR | WEATHER_EVENT_SNOW },
    { 1986, 12, 3, 23, 0, 0 },
};
#define TIME_COUNT (sizeof(g_times) / sizeof(g_times[0]))

static const char* SlotsText(const SCNDisplay* display) {
    static char text[256];
    int length = 0;
    text[0] = '\0';
    for (int s = 0; s < SCNDISPLAY_SLOTS && length < (int)sizeof(text); s++) {
        if (display->slots[s] != SCNDISPLAY_UNSET)
            length += snprintf(text + length, sizeof(text) - length, " %d%c", s, "-+x?"[display->slots[s]]);
    }
    return text;
}

static const char* PackagesText(const SCNDisplay* display) {
    static char text[512];
    int length = 0;
    text[0] = '\0';
    for (uint32_t p = 0; p < display->packageCount && length < (int)sizeof(text); p++)
        length += snprintf(text + length, sizeof(text) - length, " %s", display->packages[p]);
    return text;
}

static void CheckDisplays(const char* name, const SCNDisplay displays[TIME_COUNT]) {
    if (strcmp(name, "scenario/act01_jd00.scn") == 0) {
        CHECK(SCNDisplay_Loads(&displays[0], "MAPN") && !SCNDisplay_Loads(&displays[0], "MAPY") && !SCNDisplay_Loads(&displays[0], "MAPS"),
            "act01_jd00: MAPN without event");
        CHECK(SCNDisplay_Loads(&displays[1], "MAPY") && !SCNDisplay_Loads(&displays[1], "MAPN"), "act01_jd00: MAPY with snow");
        CHECK(SCNDisplay_Loads(&displays[3], "MAPS"), "act01_jd00: MAPS on New Year");
    }
    if (strcmp(name, "scenario/act01_d000.scn") == 0) {
        CHECK(SCNDisplay_Loads(&displays[0], "MAP0") && !SCNDisplay_Loads(&displays[0], "MAP2"), "act01_d000: MAP0");
        CHECK(SCNDisplay_Loads(&displays[1], "MAP1") && !SCNDisplay_Loads(&displays[1], "MAP0"), "act01_d000: MAP1 with snow");
        CHECK(SCNDisplay_Loads(&displays[2], "MAP2"), "act01_d000: MAP2 at Christmas");
        CHECK(SCNDisplay_Loads(&displays[3], "MAP3") && !SCNDisplay_Loads(&displays[3], "MAP2"), "act01_d000: MAP3 on New Year");
        // The doors of the records 26 (DR01_011) and 0 (DR28_001, the jazz bar): open from 10:00 to 21:00 and from 19:00
        // to 4:00
        CHECK_EQ(displays[0].doorCount, 65, "act01_d000: door records");
        CHECK(displays[0].doors[26] == SCNDISPLAY_DOOR_OPEN && displays[4].doors[26] == SCNDISPLAY_DOOR_CLOSED,
            "act01_d000: record 26 open at 12:00, closed at 23:00");
        CHECK(displays[0].doors[0] == SCNDISPLAY_DOOR_CLOSED && displays[4].doors[0] == SCNDISPLAY_DOOR_OPEN,
            "act01_d000: record 0 closed at 12:00, open at 23:00");
    }
    if (strcmp(name, "scenario/act01_jhd0.scn") == 0) {
        CHECK(SCNDisplay_Loads(&displays[0], "MPSU") && !SCNDisplay_Loads(&displays[0], "MPSN"), "act01_jhd0: MPSU");
        CHECK(SCNDisplay_Loads(&displays[1], "MPSN") && !SCNDisplay_Loads(&displays[1], "MPSU"), "act01_jhd0: MPSN with snow");
    }
    if (strcmp(name, "scenario/act01_betd.scn") == 0) {
        for (int s = 4; s <= 10; s++)
            CHECK_EQ(displays[0].slots[s], SCNDISPLAY_HIDDEN, "act01_betd: slots 4 to 10 hidden");
        CHECK_EQ(displays[0].slots[0], SCNDISPLAY_UNSET, "act01_betd: slot 0 (hidden at the end only)");
    }
    // Hidden a frame after the screen is covered, on the way of the point of arrival 0
    if (strcmp(name, "scenario/act02_ms08.scn") == 0)
        CHECK(displays[0].slots[0] == SCNDISPLAY_HIDDEN && displays[0].slots[1] == SCNDISPLAY_HIDDEN &&
            displays[0].slots[3] == SCNDISPLAY_UNSET, "act02_ms08: slots 0 and 1 hidden");
    // The event that covers the screen and hides 2, 4 and 6 is only one of the ways of the thread
    if (strcmp(name, "scenario/act01_jd00.scn") == 0)
        CHECK(displays[0].slots[2] == SCNDISPLAY_UNSET && displays[0].slots[3] == SCNDISPLAY_HIDDEN, "act01_jd00: slots 2, 3");
    if (strcmp(name, "scenario/act01_dnoz.scn") == 0) {
        CHECK(displays[0].slots[8] == SCNDISPLAY_SHOWN && displays[0].slots[9] == SCNDISPLAY_HIDDEN, "act01_dnoz: slots 8, 9");
        CHECK(displays[1].slots[8] == SCNDISPLAY_HIDDEN && displays[1].slots[9] == SCNDISPLAY_SHOWN, "act01_dnoz: slots 8, 9 with snow");
    }
}

void Test_Display(const TestContext* context) {
    CheckWeather(context->content, "misc/coldinit.pks", 153, 4, 30);
    CheckWeather(context->content, "sprite/weather.bin", 143, 4, 20);
    CheckSkies(context->content);
    CheckAir(context->content);
    CheckFog();
    CHECK(SCNDisplay_SlotOfFile("MAP.MT5") == 0 && SCNDisplay_SlotOfFile("scene/01/betd/map04.mt5") == 4 &&
        SCNDisplay_SlotOfFile("MAP22.mt5") == 22 && SCNDisplay_SlotOfFile("MAPM.mt5") == -1 &&
        SCNDisplay_SlotOfFile("map01.chrm") == -1, "slots of the MAP model files");

    CorpusList list = Corpus_ScnFiles(context->content);
    uint32_t programs = 0, withSlots = 0, withEvents = 0, varying = 0, withDoors = 0, openDoors = 0;
    for (uint32_t i = 0; i < list.count; i++) {
        uint32_t size;
        uint8_t* data = Corpus_Load(&list.files[i], &size);
        SCN_Program scn;
        BC_Program program;
        if (data == NULL || !SCN_Read(data, size, &scn) || !BC_AnalyzeProgram(&program, &scn)) {
            free(data);
            continue;
        }
        SCNDisplay displays[TIME_COUNT];
        // With the point of arrival in the map when its scene has only one, as the application runs it
        SCNDisplay_Time times[TIME_COUNT];
        char scene[3];
        snprintf(scene, sizeof(scene), "%02d", list.files[i].disc);
        const GameDB_Arrival* arrival = GameDB_OnlyArrival(list.files[i].map, scene);
        for (uint32_t t = 0; t < TIME_COUNT; t++) {
            times[t] = g_times[t];
            times[t].hasArrival = arrival != NULL;
            times[t].arrival = arrival != NULL ? (uint32_t)arrival->point : 0;
        }
        // The time is only given to GetDate and Weather: if the program doesn't call them, the other times give the same
        bool ok = SCNDisplay_Run(&program, &times[0], NULL, &displays[0]);
        bool timeless = ok && displays[0].dateQueries == 0 && displays[0].eventQueries == 0;
        for (uint32_t t = 1; t < TIME_COUNT && ok; t++) {
            if (timeless)
                displays[t] = displays[0];
            else
                ok = SCNDisplay_Run(&program, &times[t], NULL, &displays[t]);
        }
        CHECK(ok, "%s: emulation", list.files[i].name);
        if (ok) {
            programs++;
            bool different = false, slots = false;
            char first[512];
            snprintf(first, sizeof(first), "%s", PackagesText(&displays[0]));
            for (uint32_t t = 0; t < TIME_COUNT; t++) {
                different |= memcmp(displays[t].slots, displays[0].slots, sizeof(displays[0].slots)) != 0 ||
                    strcmp(PackagesText(&displays[t]), first) != 0;
                for (int s = 0; s < SCNDISPLAY_SLOTS; s++) {
                    slots |= displays[t].slots[s] != SCNDISPLAY_UNSET;
                    varying += displays[t].slots[s] == SCNDISPLAY_VARIES;
                }
            }
            withSlots += slots;
            withDoors += displays[0].doorCount > 0;
            for (uint32_t d = 0; d < displays[0].doorCount; d++)
                openDoors += displays[0].doors[d] == SCNDISPLAY_DOOR_OPEN;
            withEvents += different;
            if (different) {
                for (uint32_t t = 0; t < TIME_COUNT; t++)
                    Test_Info("%s %d-%02d-%02d %02d:00:%s |%s", list.files[i].name, g_times[t].year, g_times[t].month,
                        g_times[t].day, g_times[t].hour, SlotsText(&displays[t]), PackagesText(&displays[t]));
            }
            CheckDisplays(list.files[i].name, displays);
        }
        BC_FreeProgram(&program);
        free(data);
    }
    Corpus_Free(&list);
    CHECK_EQ(programs, 136, "programs emulated");
    CHECK_EQ(withDoors, 97, "programs with door records");
    Test_Info("%u doors open at the first date", openDoors);
    Test_Info("%u programs, %u show or hide MAP models at the start, %u change with the date or the hour; %u slots vary",
        programs, withSlots, withEvents, varying);
}
