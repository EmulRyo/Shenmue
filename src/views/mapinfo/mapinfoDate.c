// The date at which the view of the maps shows a map: the events of the day and what the program of the map shows then
#include "views/mapinfo/mapinfoViewInternal.h"

// The hours of the date: dawn (the sky of 5:30 to 7:30), morning and afternoon (the shops are open from 8:30 to 18:30 in
// scene/01/d000), sunset (the sky of 16:30 to 18:00), evening (the lights are on from 19:00) and night
static const int g_hours[][2] = { { 6, 30 }, { 10, 0 }, { 15, 0 }, { 17, 0 }, { 19, 30 }, { 23, 0 } };
#define MAPINFODATE_DEFAULT_HOUR 1  // 10:00

static const char* const g_weekdays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char* const g_months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

// The models of the map whose package the program loads: variants of the map (e.g. MAPN and MAPY, the snow, of
// scene/01/jd00), shown only if the program loads their package at the date
void MAPINFODate_FindVariants(void) {
    for (uint32_t i = 0; i < g_map.mapModelCount && g_map.mapModelVariants != NULL; i++) {
        const char* package = g_map.mapModelPackages[i];
        g_map.mapModelVariants[i] = package[0] != '\0' && MAPINFOItems_ProgramCount(SD_PACKAGE, -1, package) > 0;
    }
}

static void RequestDate(void) {
    if (g_map.hasDate)
        MapDate_Request(&g_mapOptions.gameDate);
}

// Sets the date, within the days of the weather, at the hour of g_mapOptions.hour
void MAPINFODate_Set(WEATHER_Date date) {
    const WEATHER_File* weather = MapDate_Weather();
    WEATHER_Date first, last;
    if (weather != NULL && WEATHER_FirstDay(weather, &first) && WEATHER_LastDay(weather, &last)) {
        if (WEATHER_CompareDays(&date, &first) < 0)
            date = first;
        if (WEATHER_CompareDays(&date, &last) > 0)
            date = last;
    }
    date.hour = g_hours[g_mapOptions.hour][0];
    date.minute = g_hours[g_mapOptions.hour][1];
    g_mapOptions.gameDate = date;
    RequestDate();
}

// The first time, the first day of the weather without events (an ordinary day: the game starts on 29 November 1986,
// with snow on the ground), or 2 December 1986 without weather
void MAPINFODate_Init(void) {
    const WEATHER_File* weather = MapDate_Weather();
    if (!g_mapOptions.dateSet) {
        WEATHER_Date date = { 1986, 12, 2, 0, 0 }, first, last;
        if (weather != NULL && WEATHER_FirstDay(weather, &first) && WEATHER_LastDay(weather, &last)) {
            for (date = first; WEATHER_CompareDays(&date, &last) < 0 && MapDate_Events(&date) != 0;)
                WEATHER_AddDays(&date, 1);
        }
        g_mapOptions.hour = MAPINFODATE_DEFAULT_HOUR;
        g_mapOptions.dateSet = true;
        MAPINFODate_Set(date);
        return;
    }
    RequestDate();
}

#define MAPINFODATE_HOURS (int)(sizeof(g_hours) / sizeof(g_hours[0]))

void MAPINFODate_NextHour(void) {
    g_mapOptions.hour = (g_mapOptions.hour + 1) % MAPINFODATE_HOURS;
    MAPINFODate_Set(g_mapOptions.gameDate);
}

// e.g. "6:30, 10:00, 15:00, 17:00, 19:30 and 23:00"
const char* MAPINFODate_Hours(void) {
    static char text[96];
    int length = 0;
    for (int i = 0; i < MAPINFODATE_HOURS && length < (int)sizeof(text); i++)
        length += snprintf(text + length, sizeof(text) - length, "%s%d:%02d", i == 0 ? "" : i == MAPINFODATE_HOURS - 1 ?
            " and " : ", ", g_hours[i][0], g_hours[i][1]);
    return text;
}

void MAPINFODate_Move(int days) {
    WEATHER_Date date = g_mapOptions.gameDate;
    WEATHER_AddDays(&date, days);
    MAPINFODate_Set(date);
}

// The next day whose events differ from those of the date, or the first day after the last one
void MAPINFODate_NextEvents(void) {
    const WEATHER_File* weather = MapDate_Weather();
    WEATHER_Date date = g_mapOptions.gameDate, first, last;
    if (weather == NULL || !WEATHER_FirstDay(weather, &first) || !WEATHER_LastDay(weather, &last))
        return;
    uint8_t events = MapDate_Events(&date);
    do
        WEATHER_AddDays(&date, 1);
    while (WEATHER_CompareDays(&date, &last) <= 0 && MapDate_Events(&date) == events);
    MAPINFODate_Set(WEATHER_CompareDays(&date, &last) > 0 ? first : date);
}

// The events of a day, separated by commas, with their short names or not
static const char* EventsText(uint8_t events, bool shortNames) {
    static char text[96];
    const char* names[3][2] = { { "snow on the ground", "snow" }, { "Christmas", "Christmas" }, { "New Year", "New Year" } };
    const uint8_t bits[3] = { WEATHER_EVENT_SNOW, WEATHER_EVENT_CHRISTMAS, WEATHER_EVENT_NEW_YEAR };
    int length = 0;
    text[0] = '\0';
    for (int i = 0; i < 3; i++) {
        if (events & bits[i])
            length += snprintf(text + length, sizeof(text) - length, "%s%s", length > 0 ? ", " : "", names[i][shortNames]);
    }
    return length > 0 ? text : shortNames ? "" : "none";
}

// e.g. "Thu 11 Dec 1986, snow"
const char* MAPINFODate_Text(const WEATHER_Date* date) {
    const char* events = EventsText(MapDate_Events(date), true);
    return TextFormat("%s %d %s %d%s%s", g_weekdays[WEATHER_Weekday(date)], date->day,
        g_months[date->month >= 1 && date->month <= 12 ? date->month - 1 : 0], date->year, events[0] != '\0' ? ", " : "", events);
}

// The first scroll that the program shows (scnMap.h), for a map whose sky the program doesn't load nor choose by the
// weather (e.g. the scroll of a slot of the SCLM chunk of scene/01/op00, shown by ScrollSprite): SCNMAP_SCROLL_UNKNOWN
// if none, the sky of the map is then the one of the program and the chunks (g_map.sky)
static int StartScroll(void) {
    const SCNDisplay* display = g_map.hasDate ? MapDate_Display() : NULL;
    if (display == NULL || !display->mapFollowed || g_map.sky.source == SCNSKY_PROGRAM || g_map.sky.source == SCNSKY_WEATHER)
        return SCNMAP_SCROLL_UNKNOWN;
    return display->firstScroll;
}

// The file of the sky of the map (e.g. "SCROLL61.SPR"), at the date for those whose sky the weather chooses. NULL if
// it has none
const char* MAPINFODate_SkyFile(void) {
    int scroll = StartScroll();
    if (scroll >= 0)
        return TextFormat("SCROLL%02d.SPR", scroll);
    if (scroll == SCNMAP_SCROLL_WEATHER)
        return SCNSky_WeatherFile(SCNSky_WeatherSky(MapDate_Weather(), &g_mapOptions.gameDate));
    switch (g_map.sky.source) {
    case SCNSKY_WEATHER:
        return SCNSky_WeatherFile(SCNSky_WeatherSky(MapDate_Weather(), &g_mapOptions.gameDate));
    case SCNSKY_CHUNK:
    case SCNSKY_PROGRAM:
        return g_map.sky.file;
    default:
        return NULL;
    }
}

// The fog and the light that the weather module sets in the map at the date, if it sets some (g_map.sky.air)
bool MAPINFODate_Air(SCNSky_Air* air) {
    if ((g_map.sky.air & (SCNSKY_AIR_FOG | SCNSKY_AIR_LIGHT | SCNSKY_AIR_BACK)) == 0)
        return false;
    SCNSky_AirAt(MapDate_Weather(), &g_mapOptions.gameDate, air);
    return true;
}

const SCNMap_State* MAPINFODate_WeatherState(const SCNMap_State* state, SCNMap_State* merged) {
    if (state == NULL)
        state = MAPINFODate_MapState(false);
    const SCNDisplay* display = g_map.hasDate ? MapDate_Display() : NULL;
    if (state == NULL || display == NULL)
        return state;
    *merged = *state;
    if (display->weatherLater && merged->weather == SCNMAP_UNSET) {
        merged->weather = SCNMAP_SET;
        merged->weatherOn = 1;
    }
    for (int t = 0; t < SCNMAP_VOLUMES; t++) {
        if (merged->tables[t].count == 0)
            merged->tables[t] = display->volumeTables[t];
        if (merged->volumes[t].set != SCNMAP_SET)
            merged->volumes[t] = display->volumes[t];
    }
    return merged;
}

bool MAPINFODate_Weather(const SCNMap_State* state, int32_t frame, SCNWeather* weather) {
    SCNMap_State merged;
    SCNWeather_At(MAPINFODate_WeatherState(state, &merged), MapDate_Weather(), &g_mapOptions.gameDate, frame, weather);
    return weather->enabled;
}

// The fog of the map at the date: the one of the weather module if it sets it, or else the set of the FOG chunk that the
// program applies (0x128). Returns false if none, or if it has no density
bool MAPINFODate_Fog(MAPINFO_Fog* fog) {
    SCNSky_Air air;
    const SCNMap_State* state = MAPINFODate_MapState(false);
    if ((g_map.sky.air & SCNSKY_AIR_FOG) && MAPINFODate_Air(&air))
        *fog = (MAPINFO_Fog) { true, air.fog.nearDistance, air.fog.farDistance, air.fog.density, air.fog.color };
    else if (state != NULL && state->fogEnabled == SCNMAP_SET && !state->fogOn)
        return false;
    else if (state != NULL && state->fog == SCNMAP_SET && state->fogEnabled == SCNMAP_SET)
        *fog = (MAPINFO_Fog) { true, state->fogValues[0], state->fogValues[1], state->fogValues[2], state->fogColor };
    else if (g_map.sky.fogSet >= 0 && (uint32_t)g_map.sky.fogSet < g_map.file.fogSetCount)
        *fog = g_map.file.fogSets[g_map.sky.fogSet];
    else
        return false;
    return fog->density > 0.0f && fog->farDistance > fog->nearDistance;
}

// The state of a door at the date: the state that the program writes in its record (SCNDISPLAY_DOOR_UNSET without
// emulation, or if the door has no record)
static SCNDisplay_Door DoorDate(uint32_t door) {
    const SCNDisplay* display = g_mapOptions.date && g_map.hasDate ? MapDate_Display() : NULL;
    int32_t record = door < g_map.file.doorCount ? g_map.file.doors[door].record : -1;
    if (display == NULL || record < 0 || (uint32_t)record >= display->doorCount)
        return SCNDISPLAY_DOOR_UNSET;
    return (SCNDisplay_Door)display->doors[record];
}

bool MAPINFODate_IsDoorClosed(uint32_t door) {
    return DoorDate(door) == SCNDISPLAY_DOOR_CLOSED;
}

const char* MAPINFODate_DoorText(uint32_t door) {
    if (g_map.file.doors[door].record < 0)
        return NULL;
    switch (DoorDate(door)) {
    case SCNDISPLAY_DOOR_OPEN: return "open: the sign shows OPEN";
    case SCNDISPLAY_DOOR_CLOSED: return "closed: the sign shows CLOSE";
    case SCNDISPLAY_DOOR_VARIES: return "open or closed, depending on the paths of the program";
    default: return g_mapOptions.date && g_map.hasDate ? "not set by the program" : "not emulated";
    }
}

// e.g. "SCROLL64.SPR (rain or snowfall), chosen by the hour and the weather"
const char* MAPINFODate_SkyText(void) {
    int scroll = StartScroll();
    if (scroll >= 0)
        return TextFormat("%s, shown by the program", MAPINFODate_SkyFile());
    if (scroll == SCNMAP_SCROLL_WEATHER && g_map.sky.source != SCNSKY_WEATHER)
        return TextFormat("%s (%s), chosen by the hour and the weather", MAPINFODate_SkyFile(),
            SCNSky_WeatherName(SCNSky_WeatherSky(MapDate_Weather(), &g_mapOptions.gameDate)));
    switch (g_map.sky.source) {
    case SCNSKY_WEATHER:
        return TextFormat("%s (%s), chosen by the hour and the weather", MAPINFODate_SkyFile(),
            SCNSky_WeatherName(SCNSky_WeatherSky(MapDate_Weather(), &g_mapOptions.gameDate)));
    case SCNSKY_CHUNK:
        return TextFormat("%s, of the SCRL chunk", g_map.sky.file);
    case SCNSKY_PROGRAM:
        return TextFormat("%s, loaded by the program", g_map.sky.file);
    default:
        return "none";
    }
}

// The display of the program at the date, if it is applied. While the display of a new date is computed, the one of
// the previous date
static const SCNDisplay* DateDisplay(void) {
    return g_mapOptions.date && g_map.hasDate ? MapDate_Display() : NULL;
}

typedef enum {
    DATE_UNCHANGED,     // The program doesn't show or hide it at the start
    DATE_SHOWN,
    DATE_HIDDEN,
    DATE_VARIES,        // Shown or hidden by the paths of the program (e.g. after a flag of the game)
    DATE_NOT_LOADED,    // A variant whose package the program doesn't load at the date
} DateState;

// The state of the map at the first frame of its program (scnMap.h), at the date of the view (atDate, only when the date
// is applied) or at the last date computed. NULL if not followed
const SCNMap_State* MAPINFODate_MapState(bool atDate) {
    const SCNDisplay* display = atDate ? DateDisplay() : g_map.hasDate ? MapDate_Display() : NULL;
    return display != NULL && display->mapFollowed ? &display->map : NULL;
}

// The slot of a model of the map at the date: for a model of a package, the slot it takes the first time the program
// loads the package, or that the map gives it at its start (*loaded false if never); else the slot of its name
// (MAP.MT5 0, MAPnn.MT5 nn)
int MAPINFODate_ModelSlot(uint32_t model, bool* loaded) {
    *loaded = true;
    if (g_map.mapModelSlots == NULL || model >= g_map.mapModelCount)
        return -1;
    const SCNDisplay* display = DateDisplay();
    const SCNMap_Setup* setup = MapDate_Map();
    int package = display != NULL && display->mapFollowed && g_map.mapModelFiles != NULL ?
        SCNMap_FindPackage(setup, g_map.mapModelPackages[model]) : -1;
    int index = package >= 0 ? SCNMap_ModelIndex(setup, package, g_map.mapModelFiles[model]) : -1;
    if (index < 0 || package >= SCNMAP_PACKAGES || index >= SCNMAP_SLOTS)
        return g_map.mapModelSlots[model];
    int slot = display->modelSlots[package][index];
    *loaded = slot >= 0;
    return slot;
}

static DateState MapModelDate(uint32_t model) {
    const SCNDisplay* display = DateDisplay();
    if (display == NULL || g_map.mapModelSlots == NULL || model >= g_map.mapModelCount)
        return DATE_UNCHANGED;
    bool loaded;
    int slot = MAPINFODate_ModelSlot(model, &loaded);
    if (!loaded || (g_map.mapModelVariants[model] && !display->mapFollowed &&
        !SCNDisplay_Loads(display, g_map.mapModelPackages[model])))
        return DATE_NOT_LOADED;
    if (slot < 0)
        return DATE_UNCHANGED;
    switch (display->slots[slot]) {
    case SCNDISPLAY_SHOWN: return DATE_SHOWN;
    case SCNDISPLAY_HIDDEN: return DATE_HIDDEN;
    case SCNDISPLAY_VARIES: return DATE_VARIES;
    default: return DATE_UNCHANGED;
    }
}

// The program hides the MAP model of a slot at its start, at the date
bool MAPINFODate_IsSlotHidden(int slot) {
    const SCNDisplay* display = DateDisplay();
    return display != NULL && slot >= 0 && slot < SCNDISPLAY_SLOTS && display->slots[slot] == SCNDISPLAY_HIDDEN;
}

bool MAPINFODate_IsHidden(uint32_t model) {
    DateState state = MapModelDate(model);
    return state == DATE_HIDDEN || state == DATE_NOT_LOADED;
}

const char* MAPINFODate_MapModelText(uint32_t model) {
    switch (MapModelDate(model)) {
    case DATE_SHOWN: return "shown by the program";
    case DATE_HIDDEN: return "hidden by the program";
    case DATE_VARIES: return "shown or hidden, depending on the paths of the program";
    case DATE_NOT_LOADED: return "not loaded: the program loads its package at other dates";
    default: return g_map.mapModelVariants[model] ? "loaded by the program" : "not changed by the program";
    }
}

// The date, its events and weather, and what the program shows then
void MAPINFODate_Properties(Properties* properties) {
    const WEATHER_Date* date = &g_mapOptions.gameDate;
    const WEATHER_File* weather = MapDate_Weather();
    Properties_Section(properties, "Date of the game");
    if (!g_map.hasDate) {
        Properties_Note(properties, "The program of the map has no bytecode to emulate (SCN file)");
        return;
    }
    Properties_Text(properties, "Date", TextFormat("%s %d %s %d, %02d:%02d", g_weekdays[WEATHER_Weekday(date)], date->day,
        g_months[date->month - 1], date->year, date->hour, date->minute));
    if (weather == NULL)
        Properties_Note(properties, "No WEATHER.BIN in misc/coldinit, misc/cold_s or sprite: no events");
    else {
        Properties_Text(properties, "Events", EventsText(MapDate_Events(date), false));
        Properties_Text(properties, "Clouds", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_CLOUDS, date) * 100.0f));
        Properties_Text(properties, "Rain", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_RAIN, date) * 100.0f));
        Properties_Text(properties, "Snowfall", TextFormat("%.0f%%", WEATHER_Intensity(weather, WEATHER_SNOW, date) * 100.0f));
    }
    if (g_map.sky.source == SCNSKY_WEATHER)
        Properties_Text(properties, "Sky", MAPINFODate_SkyText());
    SCNWeather particles;
    if (MAPINFODate_Weather(NULL, INT32_MIN, &particles)) {
        Properties_Text(properties, "Rain and snow", TextFormat("rain %.0f%%, snowfall %.0f%% (#%08X, #%08X)",
            particles.levels[SCNMAP_RAIN] * 100.0f, particles.levels[SCNMAP_SNOW] * 100.0f,
            particles.colors[SCNMAP_PARTICLE_RAIN], particles.colors[SCNMAP_PARTICLE_SNOW]));
        SCNMap_State merged;
        const SCNMap_State* state = MAPINFODate_WeatherState(NULL, &merged);
        uint32_t volumes = 0, varies = 0, entries = 0;
        for (int v = 0; v < SCNMAP_VOLUMES; v++) {
            volumes += state->volumes[v].set == SCNMAP_SET;
            varies += state->volumes[v].set == SCNMAP_VARIES;
            entries += state->tables[v].count;
        }
        Properties_Text(properties, "Dry volumes", TextFormat("%u set by the program, %u not known, %u in tables", volumes,
            varies, entries));
    }
    else if (MapDate_Current())
        Properties_Text(properties, "Rain and snow", "none: the program doesn't enable the weather module");
    SCNSky_Air air;
    if (MAPINFODate_Air(&air)) {
        Properties_Text(properties, "Tables of the hours", TextFormat("clear %.0f%%, clouds %.0f%%, rain %.0f%%, snowfall %.0f%%",
            air.weights[SCNSKY_TABLE_CLEAR] * 100.0f, air.weights[SCNSKY_TABLE_CLOUDS] * 100.0f,
            air.weights[SCNSKY_TABLE_RAIN] * 100.0f, air.weights[SCNSKY_TABLE_SNOW] * 100.0f));
        if (g_map.sky.air & SCNSKY_AIR_FOG)
            Properties_Text(properties, "Fog", TextFormat("%.1f to %.0f, density %.2f, #%06X", air.fog.nearDistance,
                air.fog.farDistance, air.fog.density, air.fog.color));
        if (g_map.sky.air & SCNSKY_AIR_BACK)
            Properties_Text(properties, "Background", TextFormat("#%08X at the top, #%08X at the bottom (ARGB)", air.fog.top,
                air.fog.bottom));
        if (g_map.sky.air & SCNSKY_AIR_LIGHT)
            Properties_Text(properties, "Light", TextFormat("ambient %.2f, light 0 %.2f", air.ambient, air.intensity));
    }
    const SCNDisplay* display = g_map.hasDate ? MapDate_Display() : NULL;
    if (!MapDate_Current())
        Properties_Text(properties, "Program", MapDate_Busy() ? "emulating..." : "not emulated");
    else if (display != NULL) {
        uint32_t counts[4] = { 0 };
        for (int s = 0; s < SCNDISPLAY_SLOTS; s++)
            counts[display->slots[s]]++;
        Properties_Text(properties, "MAP models", TextFormat("%u shown, %u hidden, %u depending on the paths",
            counts[SCNDISPLAY_SHOWN], counts[SCNDISPLAY_HIDDEN], counts[SCNDISPLAY_VARIES]));
        if (display->doorCount > 0) {
            uint32_t doors[4] = { 0 };
            for (uint32_t d = 0; d < display->doorCount; d++)
                doors[display->doors[d]]++;
            Properties_Text(properties, "Doors", TextFormat("%u open, %u closed, %u depending on the paths, %u not set",
                doors[SCNDISPLAY_DOOR_OPEN], doors[SCNDISPLAY_DOOR_CLOSED], doors[SCNDISPLAY_DOOR_VARIES], doors[SCNDISPLAY_DOOR_UNSET]));
        }
        uint32_t variants = 0, loaded = 0;
        for (uint32_t i = 0; i < g_map.mapModelCount; i++) {
            variants += g_map.mapModelVariants[i];
            loaded += g_map.mapModelVariants[i] && SCNDisplay_Loads(display, g_map.mapModelPackages[i]);
        }
        if (variants > 0)
            Properties_Text(properties, "Variants", TextFormat("%u of %u models of packages loaded", loaded, variants));
        Properties_Text(properties, "Packages loaded", TextFormat("%u", display->packageCount));
        if (display->truncated > 0 || display->skipped > 0)
            Properties_Note(properties, "The emulation stopped at its limits: some paths weren't followed");
    }
    if (!g_mapOptions.date)
        Properties_Note(properties, "Not applied: Date is off in the toolbar");
}
