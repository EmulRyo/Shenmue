#ifndef __SCNDATA_H__
#define __SCNDATA_H__

#include <stdbool.h>
#include <stdint.h>
#include "scenario/scnBytecode.h"
#include "scenario/scnPair.h"
#include "scenario/scnVm.h"
#include "sh4/sh4Program.h"

// What a scene program does with the map, read from its calls to the functions of the game whose arguments are
// constants or strings: the packages (PKF/PKS files) it loads, the cutscenes it plays and those it loads in the table of
// cutscenes, the characters it wakes or puts to sleep and those it uses, the cameras of the map it shows, the sound banks
// and other files it names. Each call gives a reference, in the order of the calls; the same name can be referenced by
// many calls

#define SD_NAME_SIZE        32
#define SD_GAME_FUNCTIONS   512     // Size of the table of the character functions (IDs 0 to 0x1CC)
#define SD_CUTSCENE_SLOTS   70
#define SD_FLAGS            1024    // Flags of the game (bits at 0x0C225AE8)
#define SD_FLAG_BYTES       32      // Byte values of the game after them (0x0C225B68)
#define SD_UNKNOWN          INT32_MIN
#define SD_MAX_DEPTH        6       // Calls followed from a call to the game to the values of its parameters      // Of the table of cutscenes of the game (0x0C224178 in 1ST_READ.BIN PAL)

typedef enum {
    SD_PACKAGE,         // name, folder (as given, e.g. "scene/01/JOMO" or "/scene/01/DCBN/", empty if not constant)
    SD_AFS_PACKAGE,     // name: the AFS file (e.g. "OP99.afs"), number: its entry of the PKF (the PKS is the next one)
    SD_CUTSCENE,        // number: the slot played
    SD_SEQUENCE,        // number: the slot, name: the file (e.g. "seqdata1.bin"), folder: its package (e.g. "D0W0").
                        // When the program gives the package without a file, the game loads its AUTH file number slot:
                        // the name is "#" and that number (e.g. "#0"), which MapProgram_Read changes for its file
    SD_WAKE,            // name: the character ID
    SD_SLEEP,           // name: the character ID
    SD_CHARACTER,       // name: a character ID passed to a character function
    SD_SOUND_BANK,      // number: the slot, name: the bank ("FREE" empties the slot)
    SD_CAMERA,          // number: the ID of a camera of the ECAM chunk (e.g. 2019 for "2019"), name and folder: the IDs
                        // of the characters it is relative to (empty if none)
    SD_FLAG_READ,       // number: a flag of the game read (0 to 1023)
    SD_FLAG_SET,        // number: a flag of the game set, value: the value (SD_UNKNOWN if not constant)
    SD_BYTE_READ,       // number: a byte value of the game read (0 to 31)
    SD_BYTE_SET,        // number: a byte value of the game set, value: the value (SD_UNKNOWN if not constant)
    SD_SKY,             // number: an operation of the sky and the light of the weather (SCNGAME_SKY_WEATHER), value:
                        // its argument (SD_UNKNOWN if it has none or it isn't constant)
    SD_FOG,             // number: a set of the FOG chunk applied (SCNGAME_FOG_SET)
    SD_MAP_CHANGE,      // name: the ID of the map that Ryo goes to (e.g. "MFSY"), number: the point of arrival there
                        // (SCNGAME_ARRIVAL_POINT), value: the first argument of SCNGAME_MAP_CHANGE (SD_UNKNOWN if not
                        // constant)
    SD_FILE,            // name: another string with an extension (e.g. "M_MDOR.BIN", "SCROLL00.SPR"); folder: for a
                        // motion file loaded by SCNGAME_MOTION_BANK, its scene folder (e.g. "SCENE/01/DNOZ")
    SD_KIND_COUNT
} SD_Kind;

typedef struct {
    uint8_t     kind;               // SD_Kind
    int16_t     game;               // ID of the function of the game called
    uint32_t    function;           // Index of the calling function (of the SH-4 program if there is one)
    uint32_t    address;            // Of the call, or of the call of the program that gives the values (see via)
    uint32_t    via;                // 0, or the call to the game when it takes the values from the parameters of its
                                    // function: they are given by the call at address, through up to SD_MAX_DEPTH
                                    // functions of the program (e.g. scene/01/dcbn passes "/scene/01/DCBN/" and "DCB0"
                                    // to one of its functions, which passes them to another one that loads the package)
    int32_t     number;             // -1 if none
    int32_t     value;              // Of SD_FLAG_SET and SD_BYTE_SET, SD_UNKNOWN otherwise
    bool        emulated;           // Found by the emulation of the bytecode (SD_ReadEmulation)
    char        name[SD_NAME_SIZE];
    char        folder[SD_NAME_SIZE];
} SD_Reference;

typedef struct {
    uint32_t        count;
    SD_Reference*   references;
} SD_Data;

// Reads the references of the calls of an SH-4 program or of a bytecode one. With both and their pair, the calls are
// those of the SH-4 program, with the arguments it doesn't give taken from the paired calls of the bytecode. The
// arguments that are parameters of the calling function are taken from the calls of the program to it (in the bytecode),
// for the packages, the cutscenes, the cameras, the sound banks and the characters woken or put to sleep.
// characterFunctions: per game ID, the functions whose arguments can be character IDs (NULL: all of them). Returns false
// on memory error
bool SD_ReadProgram(SD_Data* data, const SH4_Program* sh4, const BC_Program* bytecode, const SCN_Pair* pair,
    const bool* characterFunctions);
// Adds the references of the calls run by the emulation of the bytecode (scnVm.h) whose arguments the program computes
// at run time (from its variables, its local variables or the results of calls): one per different set of known
// arguments, for the functions read through their parameters (see SD_ReadProgram). The calls of the bytecode are mapped
// to those of the SH-4 program with the pair if there is one. Returns false on memory error
bool SD_ReadEmulation(SD_Data* data, const SH4_Program* sh4, const BC_Program* bytecode, const SCN_Pair* pair,
    const VM_Result* emulation);
void SD_FreeData(SD_Data* data);
const char* SD_KindName(SD_Kind kind);
// The value is a character ID: 4 characters (letters, digits or '_'), such as 'AKIR' (0x52494B41)
bool SD_IsCharacterId(uint32_t value);

#endif
