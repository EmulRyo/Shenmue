#ifndef __GAMEDB_H__
#define __GAMEDB_H__

#include <stdbool.h>
#include <stddef.h>
#include "formats/map/weather.h"

// The databases of the characters, of the maps and of the functions of the game called by the scene programs of Shenmue I
// (resources/Shenmue1Characters.tsv, resources/Shenmue1Maps.tsv and resources/Shenmue1GameFunctions.tsv, embedded in the
// executable), loaded on the first use. The returned strings live until the
// end of the application. The IDs are compared ignoring the case

typedef struct {
    const char* id;
    const char* model;  // One or two, separated by a comma
    const char* name;   // Empty for the characters without a name
    const char* area;
    const char* place;
    const char* jpname; // Japanese name, empty if unknown
    const char* maps;   // IDs of the maps where it is found, separated by commas, empty if unknown
    const char* scenes; // Scenes (discs) where it is found, e.g. "01,02,03", empty if unknown
    const char* wiki;   // Address of its page in a wiki of the game, empty if none
} GameDB_Character;

// The date at which the picture of a map shows it
typedef enum {
    GAMEDB_DATE_DEFAULT,    // That of the start (the first ordinary day of the weather, at 10:00)
    GAMEDB_DATE_AT,         // GameDB_Map.date
    GAMEDB_DATE_OFF,        // Without date: the models that the program doesn't change
} GameDB_MapDate;

typedef struct {
    const char* id;
    const char* ipac;   // For the maps stored in an IPAC block of another map, empty otherwise
    const char* name;
    const char* area;
    const char* scenes; // Scenes (discs) where it is found, e.g. "01,02,03"
    const char* kind;   // "playable" (walked through in the game), "cutscene", "event" (a fight or a QTE), "beta", "test",
                        // "duplicate" or "unknown"
    const char* notes;  // Empty if none
    const char* loading; // Its loading screens (sprite/<name>.spr), the first the usual one, separated by commas, empty
                         // if none
    bool        hasView; // The view of its picture is chosen, else it is the view of the whole map
    float       view[6]; // Position and target of the camera of its picture
    GameDB_MapDate viewDate; // The date at which its picture shows it
    WEATHER_Date date;  // For GAMEDB_DATE_AT
} GameDB_Map;

// A cutscene of a map (resources/Shenmue1Cutscenes.tsv, written by the test cutscene_index): one of the SCEX chunk of its
// mapinfo.bin, or one that its program loads
typedef struct {
    const char* map;        // ID, e.g. "D000"
    const char* scenes;     // Scenes (discs) that have it, e.g. "01,02,03"
    const char* cutscene;   // The number of the SCEX chunk, or the file that the program loads (e.g. "seqdata1.bin")
    const char* folder;     // Package of one that the program loads (e.g. "D0W0"), or of another map for a slot that it
                            // fills (e.g. "scene/03/MEND/CHAIAUTH", GameDB_SlotCutscene), empty for one of the SCEX chunk
    unsigned    duration;   // Frames, 30 per second
    const char* next;       // The one that the program plays after it (the player goes on with it): the number of the SCEX
                            // chunk, or the folder and the file (e.g. "ENDAUTH/seqdata2.bin"); empty if none
    const char* characters; // IDs, separated by spaces
    int         hour;       // At which the game plays it (minutes since midnight), as the programs of the maps tell it:
                            // the one that the path to it sets, or that the maps that go to the map set before, or the
                            // first hour of the view of the maps from which the program gets to it; -1 if the hour
                            // doesn't decide it
    const char* subtitle;   // Its first line, in ASCII, empty if it has none
} GameDB_Cutscene;

// A cutscene that the program of a map plays from a slot of the table of cutscenes that neither the map nor its program
// fills, because another map loads it there (resources/Shenmue1Slots.tsv): e.g. MC5Q plays the slot 1, which MEND
// fills with seqdata1.bin of CHAIAUTH before the same calls
typedef struct {
    const char* map;        // ID of the map that plays it, e.g. "MC5Q"
    const char* scene;      // Its scene (disc), e.g. "03"
    int         slot;
    const char* source;     // ID of the map that loads it, in the same scene, e.g. "MEND"
    const char* package;    // Its package in the folder of that map, e.g. "CHAIAUTH"
    const char* file;       // e.g. "seqdata1.bin"
    const char* notes;      // Empty if none
} GameDB_SlotCutscene;

// A cutscene that the program of a map loads but never plays in the game (resources/Shenmue1Unused.tsv): the function that
// plays it is only called for a number that the program never gives. It is another version of one that it plays, and is
// played in its place if the program gives the slots of both as constants
typedef struct {
    const char* map;        // ID, e.g. "MEND"
    const char* scene;      // Its scene (disc), e.g. "03"
    const char* folder;     // Its package, e.g. "ENDAUTH"
    const char* cutscene;   // Its file, e.g. "seqdataC.bin"
    const char* instead;    // The file of the same package in whose place it is played, e.g. "seqdataE.bin"
    const char* notes;
} GameDB_UnusedCutscene;

// A point of arrival of a map (resources/Shenmue1Arrivals.tsv, written by the test arrivals): a value that the programs
// of the maps of a scene give when Ryo goes to it (SCNGAME_MAP_CHANGE), which its program reads (SCNGAME_ARRIVAL_POINT)
typedef struct {
    const char* map;        // ID, e.g. "MS08"
    const char* scene;      // e.g. "02"
    int         point;
    const char* from;       // IDs of the maps that give it, separated by commas
} GameDB_Arrival;

// The points of arrival of a map in a scene (e.g. "02"), in increasing order. NULL and *count 0 if none is known
const GameDB_Arrival* GameDB_Arrivals(const char* map, const char* scene, size_t* count);
// The point of arrival of a map in a scene when it has only one, else NULL
const GameDB_Arrival* GameDB_OnlyArrival(const char* map, const char* scene);

// All the characters, all the maps, all the cutscenes and all the slots filled by another map, in the order of the files
const GameDB_Character* GameDB_Characters(size_t* count);
const GameDB_Map* GameDB_Maps(size_t* count);
const GameDB_Cutscene* GameDB_Cutscenes(size_t* count);
const GameDB_SlotCutscene* GameDB_SlotCutscenes(size_t* count);
// The unused cutscene of a map with a folder and a file; scene: NULL for any. NULL if the game plays it
const GameDB_UnusedCutscene* GameDB_FindUnused(const char* map, const char* scene, const char* folder, const char* cutscene);

// A cutscene of a map in a scene (e.g. "02"): its number in the SCEX chunk (e.g. "3", folder "") or its file and its
// folder (e.g. "seqdata0.bin" and "NIGHT"). NULL if not in the index
const GameDB_Cutscene* GameDB_FindCutscene(const char* map, const char* scene, const char* cutscene, const char* folder);

// NULL if the ID isn't in the database
const GameDB_Character* GameDB_FindCharacter(const char* id);
// Name of the character, NULL if it isn't in the database or has no name
const char* GameDB_CharacterName(const char* id);
// The name of the character, or its ID if it has none
const char* GameDB_CharacterDisplay(const char* id);
// Its ID followed by its name, or the ID alone if it has no name: for the lists, which are filtered by both
const char* GameDB_CharacterLabel(const char* id);

// Where the character is found: its area and its place, separated by a comma. NULL if it isn't in the database or has
// neither
const char* GameDB_CharacterPlace(const char* id);

// A function of the game called by the scene programs by its ID (resources/Shenmue1GameFunctions.tsv)
typedef struct {
    int         id;
    const char* handler;    // Address of its code in 1ST_READ.BIN (PAL), empty for the IDs without one
    const char* arguments;  // Numbers of arguments of the calls of the programs, e.g. "3" or "1-4, 6"
    const char* name;       // Empty if unknown
    const char* description;
    bool        character;  // Its code looks up a character by an ID of its arguments (e.g. 'AKIR')
} GameDB_GameFunction;

// NULL if the ID isn't in the database
const GameDB_GameFunction* GameDB_FindGameFunction(int id);
// Name of the game function, NULL if it has none
const char* GameDB_GameFunctionName(int id);
// Per ID (0 to GAMEDB_GAME_FUNCTIONS - 1): the function looks up characters by an ID of its arguments
#define GAMEDB_GAME_FUNCTIONS 512
const bool* GameDB_CharacterFunctions(void);

// The map of an ID and an IPAC block (NULL or empty for the map itself). NULL if it isn't in the database
const GameDB_Map* GameDB_FindMap(const char* id, const char* ipac);
// The map of a file of its folder (e.g. scene/01/d000/mapinfo.bin is D000), or of the folder of an IPAC block of its
// folder (scene/02/mfsy/alpha/mapinfo.bin is the block ALPHA of MFSY). NULL if it isn't in the database
const GameDB_Map* GameDB_MapOfFile(const char* path);
// Sets the view of the picture of a map (position and target) and its date (date used for GAMEDB_DATE_AT), and writes
// them in the table of the maps at tsvPath (resources/Shenmue1Maps.tsv of the sources), which the build embeds. Returns
// false if the file can't be written
bool GameDB_SaveMapView(const GameDB_Map* map, const float view[6], GameDB_MapDate viewDate, const WEATHER_Date* date,
    const char* tsvPath);

#endif
