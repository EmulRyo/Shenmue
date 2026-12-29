#ifndef __SCNDISPLAY_H__
#define __SCNDISPLAY_H__

#include <stdbool.h>
#include <stdint.h>
#include "scenario/scnBytecode.h"
#include "scenario/scnMap.h"

// What a scene program shows of its map at a date and an hour of the game, found by the emulation of its bytecode
// (scnVm.h) in an environment that knows them: the function GetDate (0x059) writes the date and the hour, and Weather
// (0x176), operation 12, gives the events of the day (snow on the ground, Christmas, New Year: the FCAS chunk of
// WEATHER.BIN, see weather.h). With them, the programs show or hide the MAP models of the map (MapModelDisplay, 0x098:
// slot 0 is MAP.MT5 and slot n MAPnn.MT5) and load the packages of the variants of the map (Package, 0x13C, e.g. MAPN or
// MAPY, the snow, of scene/01/jd00).
// The display of a slot is the one the program leaves when its threads yield for the first time (their first frame):
// the last call to 0x098 for the slot on each path before it, the threads started last (StartThread) after the first
// ones. The packages are those loaded on any path, at any time.
// The programs with a door table also open and close the doors at their hours (their sign shows OPEN or CLOSE): they
// keep the state of each door in its record (MAPINFO_DoorTable of mapinfo.h), which they read and write with ArrayAccess
// (0x09A), emulated on the records. A door is open if a path leaves it open: the programs open and close the doors after
// the first frame, only those of the area where Ryo is (the paths of the other areas leave them closed).
// With what the map loads at its start (scnMap.h), the state of the map is followed too: that of the first frame of the
// thread of the entry point (its first path that yields), and, at any time, the slot that each MAP model of a package
// takes the first time the program loads the package (e.g. the models of the packages of scene/01/op00/op99.afs, loaded
// after the first frame), and the first scroll that it shows

#define SCNDISPLAY_SLOTS        32
#define SCNDISPLAY_PACKAGES     64
#define SCNDISPLAY_NAME_SIZE    32
#define SCNDISPLAY_EVENTS_OP    12      // Operation of Weather: (12, n) the events for n = 0, no event for n = 1, bit
                                        // n - 2 of them for n = 2 to 5
#define SCNDISPLAY_READ_WORD    4       // Operations of ArrayAccess: reads a word
#define SCNDISPLAY_WRITE_WORD   14      // Writes one
#define SCNDISPLAY_DOORS        128     // Door records at most
// The paths that the characters follow (e.g. the carps KOI0 to KOI5 in the pond of scene/01/op00): LineWalk (0x04C)
// with the operation 'LW' << 16 | n gives a character a list of points to go through (module LNWK of 1ST_READ.BIN PAL,
// 0x0C0EE758), that it follows every frame (0x0C0ED832)
#define SCNDISPLAY_WALK_START   0x4C570000  // (operation, character, &points, value, flags): follows the points
#define SCNDISPLAY_WALK_SPEED   0x4C570001  // (operation, character, speed): its distance per frame (float)
#define SCNDISPLAY_WALKS        16
#define SCNDISPLAY_WALK_POINTS  32
#define SCNDISPLAY_WALK_POINT_SIZE 16       // short ?, short type, X, Z, radius (floats)
#define SCNDISPLAY_WALK_NEXT    0           // Types of the points: go on to the next point
#define SCNDISPLAY_WALK_LOOP    3           // End of the list (4 bytes), back to the first point
#define SCNDISPLAY_WALK_STOP    5           // Stop there
// The water of the module 0x163 (scnMap.h)
#define SCNDISPLAY_WATER_CREATE SCNMAP_WATER_CREATE
#define SCNDISPLAY_WATER_TILES  SCNMAP_WATER_TILES
#define SCNDISPLAY_WATER_COLOR  SCNMAP_WATER_COLOR
#define SCNDISPLAY_WATER_NAME   SCNMAP_WATER_NAME

typedef enum {
    SCNDISPLAY_UNSET,       // The program doesn't show or hide the slot at the start
    SCNDISPLAY_SHOWN,
    SCNDISPLAY_HIDDEN,
    SCNDISPLAY_VARIES,      // Shown on some paths and hidden on others (e.g. after a flag of the game), or by a value
                            // computed that the emulation doesn't know
} SCNDisplay_Slot;

typedef enum {
    SCNDISPLAY_DOOR_UNSET,  // The program doesn't write the state of the door
    SCNDISPLAY_DOOR_OPEN,
    SCNDISPLAY_DOOR_CLOSED,
    SCNDISPLAY_DOOR_VARIES, // Open on some paths and closed on others, or by a value that the emulation doesn't know
} SCNDisplay_Door;

typedef struct {
    int         year;       // e.g. 1986
    int         month;
    int         day;
    int         hour;
    int         minute;
    uint8_t     events;     // Of the day (WEATHER_EVENT_* of weather.h)
    bool        hasArrival; // The point of arrival in the map is known (SCNGAME_ARRIVAL_POINT answers it), else the
    uint32_t    arrival;    // program follows all its ways
} SCNDisplay_Time;

// A path given to a character (the first one given to it, at any time)
typedef struct {
    uint32_t    character;  // Its ID ('KOI0')
    uint32_t    pointCount;
    float       points[SCNDISPLAY_WALK_POINTS][3];  // X, Z, and the distance at which the point is reached
    bool        loops;      // Back to the first point after the last one, else it stops there
    float       speed;      // Distance per frame of the game (1/30 s), 0 if not given
} SCNDisplay_Walk;

// The surface of water that the program creates first, at any time
typedef SCNMap_Water SCNDisplay_Water;

typedef struct {
    uint8_t     slots[SCNDISPLAY_SLOTS];    // SCNDisplay_Slot of each MAP model
    uint32_t    slotCalls;                  // Calls to 0x098 run before the first yield, with a known slot
    uint32_t    packageCount;
    char        packages[SCNDISPLAY_PACKAGES][SCNDISPLAY_NAME_SIZE]; // Names of the packages loaded (e.g. "MAPN")
    uint32_t    threads;                    // Of the emulation: threads run, not run (limit of the program) and stopped
    uint32_t    skipped;                    // by a limit
    uint32_t    truncated;
    uint32_t    eventQueries;               // Calls to 0x176 with the operation 12 answered
    uint32_t    dateQueries;                // Calls to 0x059 answered
    SCNDisplay_Time time;                   // At which the program was run
    uint32_t    doorCount;                  // Door records of the program (MAPINFO_DoorTable), up to SCNDISPLAY_DOORS
    uint8_t     doors[SCNDISPLAY_DOORS];    // SCNDisplay_Door of each record
    uint32_t    doorWrites;                 // Writes of the state of a door
    bool        mapFollowed;                // The state of the map is followed:
    SCNMap_State map;                       // At the end of the thread of the entry point (its first path that ends),
                                            // else at its first frame
    SCNMap_State loadedMap;                 // The same, with the packages that the thread goes on loading after its
                                            // first frame while it covers the screen
    int8_t      modelSlots[SCNMAP_PACKAGES][SCNMAP_SLOTS]; // Slot of each model of each package of the setup the first
                                            // time its package is loaded, -1 if never
    int8_t      firstScroll;                // The first scroll that the program shows (SCNMAP_SCROLL_*: a number or the
                                            // weather), SCNMAP_SCROLL_UNKNOWN if none
    bool        weatherLater;               // The program enables the weather module (0x174) on a path, at any time
    bool        sunLight;                   // The program puts the light of the sun in the map (LightsReset, 0x062, with 1)
                                            // on a path, at any time (e.g. the thread of scene/01/d000 that checks the
                                            // hour: from 7:00 to 18:59)
    SCNMap_Volume volumes[SCNMAP_VOLUMES];  // The first volumes without particles that it sets (0x179, 38 and 43) and
    SCNMap_VolumeTable volumeTables[SCNMAP_VOLUMES]; // tables of them that it gives (39 and 44), at any time (e.g. by a
                                            // thread started later)
    uint32_t    walkCount;                  // The paths of the characters, at any time
    SCNDisplay_Walk walks[SCNDISPLAY_WALKS];
    SCNDisplay_Water water;
} SCNDisplay;

// The path given to a character, NULL if none
const SCNDisplay_Walk* SCNDisplay_FindWalk(const SCNDisplay* display, uint32_t character);

// The clock of the game on a path, in the memory of the game of the emulation (VM_GAME_BASE): the hour and the minute that
// the program sets with SetDate (0x058, e.g. 22:00 in scene/03/mfsy before the cutscenes of NIGHT2), or that the path
// starts with (SCNDisplay_SetClock), and whether the path has asked for the date (GetDate)
#define SCNDISPLAY_CLOCK_OFFSET 0xFF0
#define SCNDISPLAY_CLOCK_SIZE   4

// Sets the clock of the path (minutes since midnight)
void SCNDisplay_SetClock(VM_Memory* memory, int minutes);
// The clock of the path of a snapshot (minutes since midnight), -1 if the path hasn't set it. asked: it has asked for
// the date. Can be NULL
int SCNDisplay_SnapshotClock(const VM_Snapshot* snapshot, bool* asked);
// Answers a call to GetDate (0x059) or to the events of the day of Weather (0x176, operation 12) at a time (NULL if not
// known: then only the hour of the clock of the path is known), and keeps the hour that SetDate (0x058) sets in the
// clock of the path. Returns false if the call isn't answered (SetDate isn't), or its arguments aren't known
bool SCNDisplay_AnswerTime(const SCNDisplay_Time* time, VM_Memory* memory, const VM_Call* call, VM_Answer* answer);

// A change of map of a program (MapChange, 0x030) and the clock of its path then
typedef struct {
    uint32_t    map;        // ID, e.g. 'MFBT'
    int         minutes;    // Since midnight, -1 if the path hasn't set the clock
} SCNDisplay_MapChange;

// The changes of map of a program, as the emulation from its entry point finds them, each map and clock once (e.g.
// scene/03/mfsy sets 22:00 before it goes to MFBT, whose cutscenes play at night). Returns false on memory error.
// *changes freed with free
bool SCNDisplay_MapChanges(const BC_Program* program, SCNDisplay_MapChange** changes, uint32_t* count);

// Runs the program at a time. map: what the map loads at its start, NULL not to follow the state of the map. Returns
// false on memory error
bool SCNDisplay_Run(const BC_Program* program, const SCNDisplay_Time* time, const SCNMap_Setup* map, SCNDisplay* display);
// The package was loaded (the name compared ignoring the case)
bool SCNDisplay_Loads(const SCNDisplay* display, const char* package);
// The slot of a MAP model file name ("MAP.MT5": 0, "map04.mt5": 4), -1 if it isn't one
int SCNDisplay_SlotOfFile(const char* name);

#endif
