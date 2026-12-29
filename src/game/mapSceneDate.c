// The date at which the view of the maps shows a map: the events of the day and what the program of the map shows then
#include "game/mapScene.h"

// The hours of the date: dawn (the sky of 5:30 to 7:30), morning and afternoon (the shops are open from 8:30 to 18:30 in
// scene/01/d000), sunset (the sky of 16:30 to 18:00), evening (the lights are on from 19:00) and night
static const int g_hours[][2] = { { 6, 30 }, { 10, 0 }, { 15, 0 }, { 17, 0 }, { 19, 30 }, { 23, 0 } };
#define MAPSCENEDATE_DEFAULT_HOUR 1  // 10:00

static const char* const g_weekdays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char* const g_months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

const char* MapSceneDate_WeekdayName(const WEATHER_Date* date) {
    return g_weekdays[WEATHER_Weekday(date)];
}

const char* MapSceneDate_MonthName(int month) {
    return g_months[month >= 1 && month <= 12 ? month - 1 : 0];
}

// The models of the map whose package the program loads: variants of the map (e.g. MAPN and MAPY, the snow, of
// scene/01/jd00), shown only if the program loads their package at the date
bool MapScene_ProgramMatches(const SD_Reference* reference, SD_Kind kind, int32_t number, const char* name) {
    return reference->kind == kind && (number < 0 || reference->number == number) &&
        (name == NULL || Text_EqualsIgnoreCase(reference->name, name));
}

uint32_t MapScene_ProgramCount(const MapScene* scene, SD_Kind kind, int32_t number, const char* name) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < scene->program.count; i++)
        count += MapScene_ProgramMatches(&scene->program.references[i], kind, number, name);
    return count;
}

void MapSceneDate_FindVariants(MapScene* scene) {
    for (uint32_t i = 0; i < scene->mapModelCount && scene->mapModelVariants != NULL; i++) {
        const char* package = scene->mapModelPackages[i];
        scene->mapModelVariants[i] = package[0] != '\0' && MapScene_ProgramCount(scene, SD_PACKAGE, -1, package) > 0;
    }
    for (uint32_t p = 0; p < scene->packageCount; p++)
        scene->packages[p].byProgram = MapScene_ProgramCount(scene, SD_PACKAGE, -1, scene->packages[p].name) > 0;
}

static void RequestDate(MapScene* scene) {
    if (scene->hasDate)
        MapDate_Request(&scene->options->gameDate);
}

// Sets the date, within the days of the weather, at the hour of scene->options->hour
void MapSceneDate_Set(MapScene* scene, WEATHER_Date date) {
    const WEATHER_File* weather = MapDate_Weather();
    WEATHER_Date first, last;
    if (weather != NULL && WEATHER_FirstDay(weather, &first) && WEATHER_LastDay(weather, &last)) {
        if (WEATHER_CompareDays(&date, &first) < 0)
            date = first;
        if (WEATHER_CompareDays(&date, &last) > 0)
            date = last;
    }
    date.hour = g_hours[scene->options->hour][0];
    date.minute = g_hours[scene->options->hour][1];
    scene->options->gameDate = date;
    RequestDate(scene);
}

// The sky is clear at the hours of the views of a day
static bool IsClearDay(const WEATHER_File* weather, WEATHER_Date date) {
    for (size_t h = 0; h < sizeof(g_hours) / sizeof(g_hours[0]); h++) {
        date.hour = g_hours[h][0];
        date.minute = g_hours[h][1];
        SCNSky_Weather sky = SCNSky_WeatherSky(weather, &date);
        if (sky == SCNSKY_RAIN || sky == SCNSKY_CLOUDY)
            return false;
    }
    return true;
}

// The first time, the first day of the weather without events and with a clear sky (an ordinary day: the game starts on
// 29 November 1986, with snow on the ground, and 2 December is cloudy), or 3 December 1986 without weather
void MapSceneDate_Init(MapScene* scene) {
    const WEATHER_File* weather = MapDate_Weather();
    if (!scene->options->dateSet) {
        WEATHER_Date date = { 1986, 12, 3, 0, 0 }, first, last;
        if (weather != NULL && WEATHER_FirstDay(weather, &first) && WEATHER_LastDay(weather, &last)) {
            for (date = first; WEATHER_CompareDays(&date, &last) < 0 && (MapDate_Events(&date) != 0 || !IsClearDay(weather, date));)
                WEATHER_AddDays(&date, 1);
        }
        scene->options->hour = MAPSCENEDATE_DEFAULT_HOUR;
        scene->options->dateSet = true;
        MapSceneDate_Set(scene, date);
        return;
    }
    RequestDate(scene);
}

#define MAPINFODATE_HOURS (int)(sizeof(g_hours) / sizeof(g_hours[0]))

void MapSceneDate_SetWithHour(MapScene* scene, WEATHER_Date date) {
    int hour = 0;
    for (int h = 0; h < MAPINFODATE_HOURS; h++) {
        if (g_hours[h][0] * 60 + g_hours[h][1] <= date.hour * 60 + date.minute)
            hour = h;
    }
    scene->options->hour = hour;
    MapSceneDate_Set(scene, date);
}

int MapSceneDate_HourCount(void) {
    return MAPINFODATE_HOURS;
}

int MapSceneDate_HourMinutes(int hour) {
    return g_hours[hour][0] * 60 + g_hours[hour][1];
}

int MapSceneDate_NearestHour(int minutes) {
    int nearest = 0;
    for (int h = 1; h < MAPINFODATE_HOURS; h++) {
        if (abs(g_hours[h][0] * 60 + g_hours[h][1] - minutes) < abs(g_hours[nearest][0] * 60 + g_hours[nearest][1] - minutes))
            nearest = h;
    }
    return nearest;
}

void MapSceneDate_SetOptionsHour(MapScene_Options* options, int hour) {
    options->hour = hour;
    options->gameDate.hour = g_hours[hour][0];
    options->gameDate.minute = g_hours[hour][1];
}

void MapSceneDate_Reset(MapScene* scene) {
    scene->options->dateSet = false;
    MapSceneDate_Init(scene);
}

void MapSceneDate_NextHour(MapScene* scene) {
    scene->options->hour = (scene->options->hour + 1) % MAPINFODATE_HOURS;
    MapSceneDate_Set(scene, scene->options->gameDate);
}

// e.g. "6:30, 10:00, 15:00, 17:00, 19:30 and 23:00"
const char* MapSceneDate_Hours(void) {
    static char text[96];
    int length = 0;
    for (int i = 0; i < MAPINFODATE_HOURS && length < (int)sizeof(text); i++)
        length += snprintf(text + length, sizeof(text) - length, "%s%d:%02d", i == 0 ? "" : i == MAPINFODATE_HOURS - 1 ?
            " and " : ", ", g_hours[i][0], g_hours[i][1]);
    return text;
}

void MapSceneDate_Move(MapScene* scene, int days) {
    WEATHER_Date date = scene->options->gameDate;
    WEATHER_AddDays(&date, days);
    MapSceneDate_Set(scene, date);
}

// The next day whose events differ from those of the date, or the first day after the last one
void MapSceneDate_NextEvents(MapScene* scene) {
    const WEATHER_File* weather = MapDate_Weather();
    WEATHER_Date date = scene->options->gameDate, first, last;
    if (weather == NULL || !WEATHER_FirstDay(weather, &first) || !WEATHER_LastDay(weather, &last))
        return;
    uint8_t events = MapDate_Events(&date);
    do
        WEATHER_AddDays(&date, 1);
    while (WEATHER_CompareDays(&date, &last) <= 0 && MapDate_Events(&date) == events);
    MapSceneDate_Set(scene, WEATHER_CompareDays(&date, &last) > 0 ? first : date);
}

// The events of a day, separated by commas, with their short names or not
const char* MapSceneDate_EventsText(uint8_t events, bool shortNames) {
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

// e.g. "Christmas", empty if the day has none
const char* MapSceneDate_DayEvents(const WEATHER_Date* date) {
    return MapSceneDate_EventsText(MapDate_Events(date), true);
}

// e.g. "Thu 11 Dec 1986"
const char* MapSceneDate_Text(const WEATHER_Date* date) {
    return TextFormat("%s %d %s %d", g_weekdays[WEATHER_Weekday(date)], date->day,
        g_months[date->month >= 1 && date->month <= 12 ? date->month - 1 : 0], date->year);
}

// The first scroll that the program shows (scnMap.h), for a map whose sky the program doesn't load nor choose by the
// weather (e.g. the scroll of a slot of the SCLM chunk of scene/01/op00, shown by ScrollSprite): SCNMAP_SCROLL_UNKNOWN
// if none, the sky of the map is then the one of the program and the chunks (scene->sky)
static int StartScroll(MapScene* scene) {
    const SCNDisplay* display = scene->hasDate ? MapDate_Display() : NULL;
    if (display == NULL || !display->mapFollowed || scene->sky.source == SCNSKY_PROGRAM || scene->sky.source == SCNSKY_WEATHER)
        return SCNMAP_SCROLL_UNKNOWN;
    return display->firstScroll;
}

// The file of the sky of the map (e.g. "SCROLL61.SPR"), at the date for those whose sky the weather chooses. NULL if
// it has none
const char* MapSceneDate_SkyFile(MapScene* scene) {
    int scroll = StartScroll(scene);
    if (scroll >= 0)
        return TextFormat("SCROLL%02d.SPR", scroll);
    if (scroll == SCNMAP_SCROLL_WEATHER)
        return SCNSky_WeatherFile(SCNSky_WeatherSky(MapDate_Weather(), &scene->options->gameDate));
    switch (scene->sky.source) {
    case SCNSKY_WEATHER:
        return SCNSky_WeatherFile(SCNSky_WeatherSky(MapDate_Weather(), &scene->options->gameDate));
    case SCNSKY_CHUNK:
    case SCNSKY_PROGRAM:
        return scene->sky.file;
    default:
        return NULL;
    }
}

// The fog and the light that the weather module sets in the map at the date, if it sets some (scene->sky.air)
bool MapSceneDate_Air(MapScene* scene, SCNSky_Air* air) {
    if ((scene->sky.air & (SCNSKY_AIR_FOG | SCNSKY_AIR_LIGHT | SCNSKY_AIR_BACK)) == 0)
        return false;
    SCNSky_AirAt(MapDate_Weather(), &scene->options->gameDate, air);
    return true;
}

// The programs of the exteriors choose the lamps from 19:00 to 6:00 (scene/01/ju00 0x1C502, scene/01/jd00 0x21F1C) or 6:59
// (scene/01/d000 0x31B88), some of them after having put the light of the sun (scene/01/jd00, scene/03/mfsy)
#define DAY_FIRST_HOUR  6
#define DAY_LAST_HOUR   18

bool MapSceneDate_SunLight(MapScene* scene, const SCNMap_State* state) {
    int hour = scene->options->gameDate.hour;
    if (hour < DAY_FIRST_HOUR || hour > DAY_LAST_HOUR)
        return false;
    if (state != NULL && state->sun == SCNMAP_SET)
        return state->sunOn;
    const SCNDisplay* display = scene->hasDate ? MapDate_Display() : NULL;
    return display != NULL && display->sunLight;
}

const SCNMap_State* MapSceneDate_WeatherState(MapScene* scene, const SCNMap_State* state, SCNMap_State* merged) {
    if (state == NULL)
        state = MapSceneDate_MapState(scene, false);
    const SCNDisplay* display = scene->hasDate ? MapDate_Display() : NULL;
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

bool MapSceneDate_Weather(MapScene* scene, const SCNMap_State* state, int32_t frame, SCNWeather* weather) {
    SCNMap_State merged;
    SCNWeather_At(MapSceneDate_WeatherState(scene, state, &merged), MapDate_Weather(), &scene->options->gameDate, frame, weather);
    return weather->enabled;
}

// The fog of the map at the date: the one of the weather module if it sets it, or else the set of the FOG chunk that the
// program applies (0x128). Returns false if none, or if it has no density
bool MapSceneDate_Fog(MapScene* scene, MAPINFO_Fog* fog) {
    SCNSky_Air air;
    const SCNMap_State* state = MapSceneDate_MapState(scene, false);
    if ((scene->sky.air & SCNSKY_AIR_FOG) && MapSceneDate_Air(scene, &air))
        *fog = (MAPINFO_Fog) { true, air.fog.nearDistance, air.fog.farDistance, air.fog.density, air.fog.color };
    else if (state != NULL && state->fogEnabled == SCNMAP_SET && !state->fogOn)
        return false;
    else if (state != NULL && state->fog == SCNMAP_SET && state->fogEnabled == SCNMAP_SET)
        *fog = (MAPINFO_Fog) { true, state->fogValues[0], state->fogValues[1], state->fogValues[2], state->fogColor };
    else if (scene->sky.fogSet >= 0 && (uint32_t)scene->sky.fogSet < scene->file.fogSetCount)
        *fog = scene->file.fogSets[scene->sky.fogSet];
    else
        return false;
    return fog->density > 0.0f && fog->farDistance > fog->nearDistance;
}

// The state of a door at the date: the state that the program writes in its record (SCNDISPLAY_DOOR_UNSET without
// emulation, or if the door has no record)
static SCNDisplay_Door DoorDate(MapScene* scene, uint32_t door) {
    const SCNDisplay* display = scene->options->date && scene->hasDate ? MapDate_Display() : NULL;
    int32_t record = door < scene->file.doorCount ? scene->file.doors[door].record : -1;
    if (display == NULL || record < 0 || (uint32_t)record >= display->doorCount)
        return SCNDISPLAY_DOOR_UNSET;
    return (SCNDisplay_Door)display->doors[record];
}

bool MapSceneDate_IsDoorClosed(MapScene* scene, uint32_t door) {
    return DoorDate(scene, door) == SCNDISPLAY_DOOR_CLOSED;
}

const char* MapSceneDate_DoorText(MapScene* scene, uint32_t door) {
    if (scene->file.doors[door].record < 0)
        return NULL;
    switch (DoorDate(scene, door)) {
    case SCNDISPLAY_DOOR_OPEN: return "open: the sign shows OPEN";
    case SCNDISPLAY_DOOR_CLOSED: return "closed: the sign shows CLOSE";
    case SCNDISPLAY_DOOR_VARIES: return "open or closed, depending on the paths of the program";
    default: return scene->options->date && scene->hasDate ? "not set by the program" : "not emulated";
    }
}

// The shop of a character (MapCharacter.shop), NULL if none
static const CYCLEMAN_Shop* CharacterShop(MapScene* scene, uint32_t character) {
    int shop = character < scene->characterCount ? scene->characters[character].shop : -1;
    return shop >= 0 && (uint32_t)shop < scene->cycleman.shopCount ? &scene->cycleman.shops[shop] : NULL;
}

// The shop is open at the hour of the date, or the date isn't applied
static bool ShopOpen(MapScene* scene, const CYCLEMAN_Shop* shop) {
    const WEATHER_Date* date = &scene->options->gameDate;
    return !scene->options->date || CYCLEMAN_ShopOpen(shop, date->hour * 60 + date->minute);
}

static const SCNDisplay* DateDisplay(MapScene* scene);

bool MapSceneDate_IsPackageUnloaded(MapScene* scene, uint32_t character) {
    const SCNDisplay* display = DateDisplay(scene);
    int package = character < scene->characterCount ? scene->characters[character].package : -1;
    return display != NULL && package >= 0 && scene->packages[package].byProgram &&
        !SCNDisplay_Loads(display, scene->packages[package].name);
}

bool MapSceneDate_IsCharacterHidden(MapScene* scene, uint32_t character) {
    if (MapSceneDate_IsPackageUnloaded(scene, character))
        return true;
    const CYCLEMAN_Shop* shop = CharacterShop(scene, character);
    return shop != NULL && ShopOpen(scene, shop) == scene->characters[character].shutter;
}

// e.g. "open from 10:00 to 20:00: shown at 15:00"
const char* MapSceneDate_CharacterText(MapScene* scene, uint32_t character) {
    const CYCLEMAN_Shop* shop = CharacterShop(scene, character);
    if (shop == NULL)
        return NULL;
    const char* hours = TextFormat("open from %d:%02d to %d:%02d", shop->opens / 60, shop->opens % 60, shop->closes / 60,
        shop->closes % 60);
    if (!scene->options->date)
        return TextFormat("%s: shown as open (the date isn't applied)", hours);
    const WEATHER_Date* date = &scene->options->gameDate;
    return TextFormat("%s: %s at %d:%02d", hours, MapSceneDate_IsCharacterHidden(scene, character) ? "hidden" : "shown",
        date->hour, date->minute);
}

// e.g. "SCROLL64.SPR (rain or snowfall), chosen by the hour and the weather"
const char* MapSceneDate_SkyText(MapScene* scene) {
    int scroll = StartScroll(scene);
    if (scroll >= 0)
        return TextFormat("%s, shown by the program", MapSceneDate_SkyFile(scene));
    if (scroll == SCNMAP_SCROLL_WEATHER && scene->sky.source != SCNSKY_WEATHER)
        return TextFormat("%s (%s), chosen by the hour and the weather", MapSceneDate_SkyFile(scene),
            SCNSky_WeatherName(SCNSky_WeatherSky(MapDate_Weather(), &scene->options->gameDate)));
    switch (scene->sky.source) {
    case SCNSKY_WEATHER:
        return TextFormat("%s (%s), chosen by the hour and the weather", MapSceneDate_SkyFile(scene),
            SCNSky_WeatherName(SCNSky_WeatherSky(MapDate_Weather(), &scene->options->gameDate)));
    case SCNSKY_CHUNK:
        return TextFormat("%s, of the SCRL chunk", scene->sky.file);
    case SCNSKY_PROGRAM:
        return TextFormat("%s, loaded by the program", scene->sky.file);
    default:
        return "none";
    }
}

// The display of the program at the date, if it is applied. While the display of a new date is computed, the one of
// the previous date
static const SCNDisplay* DateDisplay(MapScene* scene) {
    return scene->options->date && scene->hasDate ? MapDate_Display() : NULL;
}

typedef enum {
    DATE_UNCHANGED,     // The program doesn't show or hide it at the start
    DATE_SHOWN,
    DATE_HIDDEN,
    DATE_VARIES,        // Shown or hidden by the paths of the program (e.g. after a flag of the game)
    DATE_NOT_LOADED,    // A variant whose package the program doesn't load at the date
    DATE_MAP_HIDDEN,    // Hidden by the map at its start (MAPD), and not shown by the program
} DateState;

// The state of the map at the first frame of its program (scnMap.h), at the date of the view (atDate, only when the date
// is applied) or at the last date computed. NULL if not followed
const SCNMap_State* MapSceneDate_MapState(MapScene* scene, bool atDate) {
    const SCNDisplay* display = atDate ? DateDisplay(scene) : scene->hasDate ? MapDate_Display() : NULL;
    return display != NULL && display->mapFollowed ? &display->map : NULL;
}

// The slot of a model of the map at the date: for a model of a package, the slot it takes the first time the program
// loads the package, or that the map gives it at its start (*loaded false if never); else the slot of its name
// (MAP.MT5 0, MAPnn.MT5 nn)
int MapSceneDate_ModelSlot(MapScene* scene, uint32_t model, bool* loaded) {
    *loaded = true;
    if (scene->mapModelSlots == NULL || model >= scene->mapModelCount)
        return -1;
    const SCNDisplay* display = DateDisplay(scene);
    const SCNMap_Setup* setup = MapDate_Map();
    int package = display != NULL && display->mapFollowed && scene->mapModelFiles != NULL ?
        SCNMap_FindPackage(setup, scene->mapModelPackages[model]) : -1;
    int index = package >= 0 ? SCNMap_ModelIndex(setup, package, scene->mapModelFiles[model]) : -1;
    if (index < 0 || package >= SCNMAP_PACKAGES || index >= SCNMAP_SLOTS)
        return scene->mapModelSlots[model];
    int slot = display->modelSlots[package][index];
    *loaded = slot >= 0;
    return slot;
}

static DateState ProgramModelDate(MapScene* scene, uint32_t model) {
    const SCNDisplay* display = DateDisplay(scene);
    if (display == NULL || scene->mapModelSlots == NULL || model >= scene->mapModelCount)
        return DATE_UNCHANGED;
    bool loaded;
    int slot = MapSceneDate_ModelSlot(scene, model, &loaded);
    if (!loaded || (scene->mapModelVariants[model] && !display->mapFollowed &&
        !SCNDisplay_Loads(display, scene->mapModelPackages[model])))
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

// What the program does with the model at the date, or else whether the map hides it at its start, whatever the date: a
// model of type MAPD in its package, or its slot in the chunk MAPD
static DateState MapModelDate(MapScene* scene, uint32_t model) {
    DateState state = ProgramModelDate(scene, model);
    if (state != DATE_UNCHANGED || scene->mapModelSlots == NULL || model >= scene->mapModelCount)
        return state;
    if (scene->mapModelHidden != NULL && scene->mapModelHidden[model])
        return DATE_MAP_HIDDEN;
    bool loaded;
    int slot = MapSceneDate_ModelSlot(scene, model, &loaded);
    return slot >= 0 && slot < 32 && (SCNMap_HiddenSlots(&scene->file) & (1u << slot)) ? DATE_MAP_HIDDEN : DATE_UNCHANGED;
}

// The program hides the MAP model of a slot at its start, at the date
bool MapSceneDate_IsSlotHidden(MapScene* scene, int slot) {
    const SCNDisplay* display = DateDisplay(scene);
    return display != NULL && slot >= 0 && slot < SCNDISPLAY_SLOTS && display->slots[slot] == SCNDISPLAY_HIDDEN;
}

bool MapSceneDate_IsHidden(MapScene* scene, uint32_t model) {
    DateState state = MapModelDate(scene, model);
    return state == DATE_HIDDEN || state == DATE_NOT_LOADED || state == DATE_MAP_HIDDEN;
}

const char* MapSceneDate_MapModelText(MapScene* scene, uint32_t model) {
    switch (MapModelDate(scene, model)) {
    case DATE_SHOWN: return "shown by the program";
    case DATE_HIDDEN: return "hidden by the program";
    case DATE_VARIES: return "shown or hidden, depending on the paths of the program";
    case DATE_NOT_LOADED: return "not loaded: the program loads its package at other dates";
    case DATE_MAP_HIDDEN: return scene->mapModelHidden != NULL && scene->mapModelHidden[model] ?
        "loaded hidden (type MAPD)" : "hidden by the map (MAPD chunk)";
    default: return scene->mapModelVariants[model] ? "loaded by the program" : "not changed by the program";
    }
}

