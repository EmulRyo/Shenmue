#ifndef __TAD_MOUNT_H__
#define __TAD_MOUNT_H__

#include <stdbool.h>
#include "core/hashTable.h"

// The folder has the TAD files of the game (common_*.tad and disk_*.tad)
bool TADMount_HasArchives(const char* folder);
// Shows the files of the TAC archives of the folder as files of that folder (FS_Mount), with the paths that they have when
// they are extracted (e.g. <folder>/scene/01/d000/mapinfo.bin). The names are those of filenameDB (see FilenameDB_Load),
// which is only used during the call. All the archives are mounted but those of the shaders. Returns false if none can be
bool TADMount_Mount(const char* folder, HashTable filenameDB);

#endif
