#ifndef __MAPPROGRAM_H__
#define __MAPPROGRAM_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "formats/archive/ipac.h"
#include "formats/map/mapinfo.h"
#include "scenario/scnCutscene.h"
#include "scenario/scnData.h"
#include "scenario/scnMap.h"
#include "sh4/sh4Program.h"

// What the program of a map does with it (scnData.h), for the views of the map and of the cutscenes: the SH-4 program
// of the SCN3 chunk of its mapinfo.bin, with the arguments of the bytecode of its SCN file, or its bytecode

// The SCN file of a map: scenario/actNN_<map>.scn for scene/NN/<map>/mapinfo.bin (name: "actNN_<map>.scn"). Returns
// false if the path isn't the one of a map
bool MapProgram_ScnPath(const char* mapinfoPath, char* name, size_t nameSize, char* path, size_t pathSize);
// Adds to the data of a program what the emulation of its bytecode finds (scnVm.h, SD_ReadEmulation). Returns false
// on memory error
bool MapProgram_Emulate(SD_Data* data, const SH4_Program* sh4, const BC_Program* bytecode, const SCN_Pair* pair);
// Reads the data of the program of the SCN3 chunk of a loaded mapinfo.bin, with the emulation of its bytecode. The
// cutscenes loaded by their number in a package (SD_SEQUENCE, e.g. "#0" of "DRAUTH") get the name of their file (e.g.
// "seqdata1.bin") if the package is found. Returns false if it has no valid program or on memory error
bool MapProgram_Read(const char* mapinfoPath, const MAPINFO_File* file, SD_Data* data);
// The bytecode of the program of a map: its SCN3 chunk if it is one, or its SCN file. The structure isn't moved while
// it is loaded (program points to scn)
typedef struct {
    uint8_t*        data;       // Of the SCN file, NULL for the chunk (in the data of the mapinfo.bin, which must outlive it)
    SCN_Program     scn;
    BC_Program      program;
    bool            loaded;
} MapBytecode;

// Returns false if the map has no bytecode (or no SCN file)
bool MapProgram_LoadBytecode(const char* mapinfoPath, const MAPINFO_File* file, MapBytecode* bytecode);
void MapProgram_FreeBytecode(MapBytecode* bytecode);
// For a cutscene that the program never plays (GameDB_Cutscene.instead, sequence its load): its function is called in the place
// of that of the cutscene that the program plays instead, so that it starts as that one (e.g. seqdataC.bin of ENDAUTH of
// MEND in the place of seqdataE.bin: at night, over the sea). data: that of the program. Returns whether it is one
bool MapProgram_PlaceUnused(const char* mapinfoPath, const SD_Data* data, const SD_Reference* sequence, MapBytecode* bytecode);
// The packages of AUTH files loaded, to read several files of each one without decompressing it again
typedef struct {
    char            path[1200];
    IPAC_FileList   files;      // Empty if the package isn't found
} MapPackageFiles;

typedef struct {
    uint32_t            count;
    MapPackageFiles*    items;
} MapPackages;

void MapProgram_FreePackages(MapPackages* packages);

// What is read of the program of a map, kept while the map is open so that its date and each of its cutscenes don't read
// it again: it doesn't change once it is made, except the fields of the cutscenes and the packages, used by a thread at a
// time (the one that opens a cutscene). It isn't moved (the bytecode points into it)
typedef struct MapSession {
    char                path[1200];     // Of the mapinfo.bin, with slashes
    MAPINFO_File        mapinfo;        // As read from the file (the view of the map edits its own)
    MapBytecode         bytecode;       // Not loaded if the map has none
    bool                hasSetup;
    SCNMap_Setup        setup;          // What the map loads at its start, if it has bytecode
    bool                hasData;
    SD_Data             data;           // MapProgram_Read
    MapPackages         packages;
    // Of the cutscenes, read by the first one that is opened (cutsceneProgram.c)
    bool                cutscenesRead;
    uint32_t            slotCount;
    const SD_Reference** files;         // The load of each slot, NULL for those of the SCEX chunk
    uint32_t*           frames;         // Of each slot
    uint32_t*           loadFrames;     // Of each reference of data
    SCNCutscene_Chain*  chain;          // The runs of the cutscenes played before others
} MapSession;

// Returns NULL if the mapinfo.bin can't be read or on memory error
MapSession* MapProgram_OpenSession(const char* mapinfoPath);
void MapProgram_CloseSession(MapSession* session);
// The session is that of the mapinfo.bin (session can be NULL)
bool MapProgram_IsSession(const MapSession* session, const char* mapinfoPath);
// The game never plays the cutscene, and MapProgram_PlaceUnused changes the bytecode for it
bool MapProgram_IsPlaced(const char* mapinfoPath, const SD_Reference* sequence);
// The hour (minutes since midnight) at which the game plays a cutscene of the map (GameDB_Cutscene.hour), -1 if the hour
// doesn't decide it or it isn't known. cutscene: its number in the SCEX chunk; sequence: its load, NULL for one of the
// SCEX chunk
int MapProgram_CutsceneHour(const char* mapinfoPath, int cutscene, const SD_Reference* sequence);
// The folder that contains the scene folders (e.g. content/Shenmue1 for content/Shenmue1/scene/01/d000/mapinfo.bin).
// Returns false if the path isn't the one of a map
bool MapProgram_ContentFolder(const char* mapinfoPath, char* folder, size_t size);
// The AUTH file of a cutscene that the program loads in the table of cutscenes (SD_SEQUENCE): in the PKS file of its
// package in the folder of the map, or in the folder of the package extracted, or a file of a scene folder (e.g.
// "SCENE/01/DNOZ", seqdata2.bin), or a package of another map (e.g. "scene/03/MEND/CHAIAUTH"). Returns NULL if it isn't
// found. The data is freed with free
uint8_t* MapProgram_LoadSequence(const char* mapinfoPath, const SD_Reference* sequence, size_t* size);
// The same, keeping the packages that it loads for the next calls
uint8_t* MapProgram_LoadSequenceFrom(MapPackages* packages, const char* mapinfoPath, const SD_Reference* sequence, size_t* size);
// The cutscenes that the program plays from slots of the table of cutscenes that another map fills
// (GameDB_SlotCutscenes), as loads of them (SD_SEQUENCE) at the first call that plays each one, with the folder of
// their package in that map (e.g. "scene/03/MEND/CHAIAUTH"); only for the slots that the program doesn't load itself.
// data is empty if there is none. Returns false on memory error
bool MapProgram_ReadSlotCutscenes(const char* mapinfoPath, const SD_Data* program, SD_Data* data);
// The mapinfo.bin of the map whose program loads a cutscene in the table of cutscenes, with the banks of its sounds and
// its music: for a package of another map (e.g. "scene/03/MEND/CHAIAUTH"), the mapinfo.bin of that map, else the one of
// the map (mapinfoPath)
void MapProgram_SequenceMapinfo(const char* mapinfoPath, const SD_Reference* sequence, char* path, size_t size);
// The motion file that the program loads (SCNGAME_MOTION_BANK) for a cutscene that it loads in the table of cutscenes:
// the one of the same function nearest to the load of the cutscene, which plays its motions (scene/01/dnoz loads
// M_01SKI.BIN with SEQDATA4.BIN and SEQDATA5.BIN, M_01FUL.BIN with SEQDATA2.BIN and SEQDATA3.BIN, and both have
// motions 0x1000 to 0x1006). path: its path, in the scene folder. Returns false if there is none or it isn't found
bool MapProgram_SequenceMotionBank(const char* mapinfoPath, const SD_Data* data, const SD_Reference* sequence, char* path,
    size_t size);

#endif
