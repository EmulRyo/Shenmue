#ifndef __MAPINFO_H__
#define __MAPINFO_H__

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "formats/animation/auth.h"

// mapinfo.bin: the information of a map, a list of chunks (ID and size, header included) that ends with an END chunk.
// The chunks read here are the cameras (ECAM), the lights (LGHT), the collisions and areas (COLS), the sound banks
// (SNDD), the fog (FOG), the characters (CHRD, a CHRT script), the program of the scene (SCN3) and the door table of its
// data, the cutscenes (SCEX) and the chunks of a single value. See the MAPINFO page of the wiki

#define MAPINFO_ID_SIZE 5
#define MAPINFO_SCN_SH4 0x20000 // Version of the scene programs of SH-4 code
#define MAPINFO_CAMERA_FROM_CURRENT 0x400000 // Flag of the cameras whose keys at time 0 are a placeholder (all zero) of the
                                             // camera at the start: a transition from the current camera
#define MAPINFO_CAMERA_RELATIVE     0x200    // Flag of the cameras whose positions are probably relative to a character

typedef struct {
    char        id[MAPINFO_ID_SIZE]; // e.g. "ECAM", "FOG "
    uint32_t    offset;              // Of the header, in the file
    uint32_t    size;                // Header included
} MAPINFO_Chunk;

// Camera with a 4-digit ID. The curves are the same as the camera of the AUTH files; the roll and the field of view are
// optional (count 0 if missing)
typedef struct {
    char        id[MAPINFO_ID_SIZE]; // e.g. "0101"
    uint32_t    flags;               // 0x20: roll curve, 0x40: field of view curve, MAPINFO_CAMERA_FROM_CURRENT,
                                     // MAPINFO_CAMERA_RELATIVE, the rest unknown
    AUTH_Curve  curves[AUTH_CAMERA_CURVES]; // AUTH_CameraCurve order
} MAPINFO_Camera;

// A light of a group of lights (an inner LGHT chunk), which the game keeps by its ID
typedef struct {
    uint32_t    group;      // Index of the inner LGHT chunk
    uint16_t    id;
    uint16_t    on;         // Probably 1 switched on, 0 off
    uint16_t    flags;      // The type in the low bits (3 for the lamps, 2, 4) and an unknown bit 0x8
    float       color[3];   // RGB, 0 to 1
    float       intensity;
    float       range;      // Distance where the light ends
    float       full;       // Part of the range that it lights fully (0.65: up to 65% of it), then less and less
    float       position[3];
    float       direction[3];   // Where a directional light goes, but where a spot light comes from
    float       angle;      // Of a spot light, from its axis to its border, degrees
} MAPINFO_Light;

#define MAPINFO_LIGHT_GROUPS    24  // Groups that the game keeps

#define MAPINFO_LIGHTS_ONE       1   // MAPINFO_LightGroup.mode of those with only the light 0, directional
#define MAPINFO_LIGHTS_OUTDOOR   3   // MAPINFO_LightGroup.mode of the exteriors (d000, jd00, jomo, ju00, mfsy...)

// A group of lights: an inner LGHT chunk, chosen by the program with LightGroup (0x10F)
typedef struct {
    float       unknown;    // 1.2 or 1.1
    uint16_t    mode;       // 3 in the exteriors, which the game also lights by the hour and the weather; 2 in the
                            // interiors (shops, houses), 1 in a few
    float       ambient[4]; // Probably the ambient color: 0.3, then red, green and blue
} MAPINFO_LightGroup;

typedef enum {
    MAPINFO_GROUP_COLI,     // Collision walls and obstacles
    MAPINFO_GROUP_HGHT,     // Probably areas with another floor height
    MAPINFO_GROUP_EVNT,     // Probably event areas
    MAPINFO_GROUP_UNDU,     // Sloped floor
    MAPINFO_GROUP_SOND,     // Probably sound areas
    MAPINFO_GROUP_PROP,     // Areas with a property (CAM2, STIR, WALK...)
    MAPINFO_GROUP_COUNT,
} MAPINFO_Group;

typedef enum {
    MAPINFO_SHAPE_POINT     = 0, // x, z
    MAPINFO_SHAPE_SEGMENT   = 1, // x1, z1, x2, z2
    MAPINFO_SHAPE_POLYLINE  = 2, // n points
    MAPINFO_SHAPE_CIRCLE    = 3, // radius, x, z
    MAPINFO_SHAPE_TRIANGLE  = 4, // 3 points
    MAPINFO_SHAPE_RECTANGLE = 5, // Probably x, z of the center and two half axes ax, az, bx, bz
    MAPINFO_SHAPE_POLYGON   = 6, // n points
} MAPINFO_ShapeType;

// A record of a COLS group: a prefix that depends on the group and a shape in the horizontal plane (x, z)
typedef struct {
    uint8_t         group;      // MAPINFO_Group
    uint8_t         type;       // MAPINFO_ShapeType
    uint32_t        block;      // Index of the COLS block
    uint32_t        value;      // COLI type, EVNT and SOND value, first word of the PROP prefix
    float           height;     // HGHT height
    float           heights[4]; // UNDU heights
    char            property[MAPINFO_ID_SIZE]; // PROP type, e.g. "CAM2"
    uint32_t        valueCount;
    const float*    values;     // Points into the file: the coordinates of the shape (the points of the polylines and
                                // polygons, without their count)
} MAPINFO_Shape;

typedef struct {
    uint32_t    slot;
    char        name[17]; // e.g. "bgm087.snd", "FREE" for an empty slot
} MAPINFO_SoundBank;

// A set of the FOG chunk (its FOG chunk), which the game applies with the function 0x128 (FogSet): the fog goes linearly
// with the logarithm of the depth from nearDistance to farDistance, times density (render/fog.h)
typedef struct {
    bool        present;
    float       nearDistance;
    float       farDistance;
    float       density;
    uint32_t    color;      // ARGB, the alpha is ignored
    bool        enabled;    // The value after the color: the fog is enabled (always 1)
    bool        hasBack;    // The BACK chunk of the set, and its values:
    uint32_t    back[4];    // The 4 colors of the background of the sky (ARGB): 0 and 1 at the top, 2 and 3 at the bottom
    uint32_t    clear;      // The color the screen is cleared with
    uint32_t    clearFlag;  // Whether it is used instead of the first pixel of the sky (the value at 0x18 of the data)
} MAPINFO_Fog;

#define MAPINFO_FOG_SETS    2   // Sets of DEMO, FOG and BACK chunks in a FOG chunk at most

typedef enum {
    MAPINFO_DOOR_MODEL = 1, // A model that isn't a door: the dark boxes behind the doors (DR00 models), other objects
    MAPINFO_DOOR_DOOR  = 2,
} MAPINFO_DoorType;

// A model placed in the map by the door table of the data of the scene program (SCN3)
typedef struct {
    const char* model;      // Points into the file: name of the model file without extension (e.g. "DR01_011"), or name
                            // of a DefImage of the CHRT scripts of the map (e.g. "DOOR")
    uint32_t    type;       // MAPINFO_DoorType
    float       scale[3];
    float       position[3];
    float       angle;      // Around the vertical axis, degrees
    int32_t     record;     // Its door record (MAPINFO_DoorTable), -1 if none
} MAPINFO_Door;

// The door table in the data of a scene program (SH-4 code or bytecode: the same layout), and the records that the code
// of the doors keeps of each door, just before it: records of MAPINFO_DOOR_RECORD_SIZE bytes, ended by a word -1 (alone
// or the first word of a whole record), then a list of indices of placements of the table, where each record starts at
// its first word: the placements of its door and of its dark boxes, ended by -1. The word 1 of a record holds the state
// of the door, with MAPINFO_DOOR_OPEN when it is open (its sign shows OPEN), set by the program at the opening hours
typedef struct {
    uint32_t    offset;         // Of the models of the table, from the "SCN3" ID
    uint32_t    modelCount;
    uint32_t    placementCount;
    uint32_t    recordsOffset;  // From the "SCN3" ID, 0 if there are no records
    uint32_t    recordCount;    // The last one, with -1, not included
    uint32_t    listOffset;
    uint32_t    listCount;      // Words
} MAPINFO_DoorTable;

#define MAPINFO_DOOR_RECORD_SIZE    52
#define MAPINFO_DOOR_STATE_WORD     1       // Word of the record with the state of the door
#define MAPINFO_DOOR_OPEN           0x20    // Bit of the state: the door is open

// Finds the door table (and its records) in a scene program that starts at scn (the "SCN3" ID). It isn't referenced by
// the header, so it is found by its content: the first list of models followed by a valid placement. Returns false if
// there is none
bool MAPINFO_FindDoorTable(const uint8_t* scn, uint32_t size, MAPINFO_DoorTable* table);
// The record of a placement of the table, -1 if none
int32_t MAPINFO_DoorRecord(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t placement);
// The door (MAPINFO_DOOR_DOOR) of a record of the table, its model pointing into scn. Returns false if it has none
bool MAPINFO_FindRecordDoor(const uint8_t* scn, const MAPINFO_DoorTable* table, uint32_t record, MAPINFO_Door* door);

// A TRCK chunk of the SCEX chunk: an AUTH cutscene, or an empty chunk (only the header) that keeps its number
typedef struct {
    uint32_t    offset;     // Of the header, in the file
    uint32_t    size;       // Header included, 8 if it is empty
} MAPINFO_Cutscene;

typedef struct {
    uint8_t*            data;   // The whole file: the curves, the shapes and the doors point into it
    size_t              size;
    uint32_t            chunkCount;
    MAPINFO_Chunk*      chunks;
    uint32_t            cameraCount;
    MAPINFO_Camera*     cameras;
    uint32_t            lightCount;
    MAPINFO_Light*      lights;
    uint32_t            lightGroupCount;
    MAPINFO_LightGroup  lightGroups[MAPINFO_LIGHT_GROUPS];
    uint32_t            shapeCount;
    MAPINFO_Shape*      shapes;
    uint32_t            bankCount;
    MAPINFO_SoundBank*  banks;
    uint32_t            doorCount;
    MAPINFO_Door*       doors;
    MAPINFO_Fog         fog;    // The first set of the FOG chunk
    uint32_t            fogSetCount;
    MAPINFO_Fog         fogSets[MAPINFO_FOG_SETS]; // The fog of each set
    uint32_t            scnVersion;     // 0x20000: SH-4 code, 0x100: bytecode, 0 if there is no SCN3 chunk
    uint32_t            cutsceneCount;  // TRCK chunks of the SCEX chunk, the empty ones included
    MAPINFO_Cutscene*   cutscenes;
    const uint8_t*      characters;     // CHRS block of the CHRD chunk, NULL if none
    uint32_t            charactersSize;
} MAPINFO_File;

// Loads a mapinfo.bin file. Returns false if it is not a valid list of chunks. The chunks that can't be decoded are
// skipped (the error is printed)
bool MAPINFO_Load(const char* filepath, MAPINFO_File* file);
void MAPINFO_Free(MAPINFO_File* file);
// First chunk with this ID, NULL if none
const MAPINFO_Chunk* MAPINFO_FindChunk(const MAPINFO_File* file, const char* id);
// Value of a chunk of a single 4-byte value (MAPR, MAPT, DIRT, SCRL, SCOF, BLKS). Returns false if there is none
bool MAPINFO_ChunkValue(const MAPINFO_File* file, const char* id, uint32_t* value);
// The banks that the commands of the SNDD chunk leave in the slots at a date (month and day from 1, 0 if not known): names in
// the data of the file ("FREE" for an empty slot), NULL for a slot that the chunk doesn't load, or whose bank depends on a
// condition not known (a flag of the game)
#define MAPINFO_SOUND_SLOTS 8
void MAPINFO_SlotBanks(const MAPINFO_File* file, int month, int day, const char* slots[MAPINFO_SOUND_SLOTS]);
// The name of the file of a sound bank ("....snd", in any case)
bool MAPINFO_IsBankName(const char* name);
// Names of the sound banks (strings of the data ending in ".snd") loaded by the functions of the SH-4 scene program that
// also load one of the keys (compared ignoring case), or by all the functions if keys is NULL: the code loads the offsets of the strings from the start of the
// data with mov.l @(disp,PC), and each function ends with an rts. Up to maxBanks names, pointers into the data of the
// file. Of a bytecode program, whose functions aren't known, all its banks if keys is NULL (each string of its data
// ending in ".snd"), else none. Returns their number
uint32_t MAPINFO_ProgramBanks(const MAPINFO_File* file, const char* const* keys, uint32_t keyCount, const char** banks,
    uint32_t maxBanks);
// Name of a COLS group, e.g. "COLI"
const char* MAPINFO_GroupName(MAPINFO_Group group);

#endif
