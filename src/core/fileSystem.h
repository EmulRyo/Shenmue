#ifndef __FILE_SYSTEM_H__
#define __FILE_SYSTEM_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <raylib.h>

// The files of the game: on disk, or inside the archives of the installed game, mounted on a folder (FS_Mount). The paths
// of both are the same, so the folders of a path can be walked (its parent, the maps next to it...) without knowing where
// its files are. The code that reads files of the game uses these functions instead of fopen and those of raylib.
//
// The files of an AFS archive can also be opened by their path, <archive>.afs/<name>.<extension>, with the name of its IDX
// file and the extension of its magic (e.g. scene/01/stream/humans.afs/AKMI.pks). They aren't listed, so an archive isn't
// taken for an extracted folder.
//
// All but FS_Mount and FS_Unmount can be called from any thread

typedef struct FS_File FS_File;

// NULL if it doesn't exist. If another program has it without sharing it, waits for it up to 2 s
FS_File*    FS_Open(const char* path);
void        FS_Close(FS_File* file);
uint64_t    FS_Size(const FS_File* file);
// Position from the start of the file. Returns false if it is after its end
bool        FS_Seek(FS_File* file, uint64_t position);
// Returns the number of bytes read, fewer than size at the end of the file
size_t      FS_Read(FS_File* file, void* buffer, size_t size);

// As FileExists (also true for a folder), DirectoryExists, LoadDirectoryFiles, LoadDirectoryFilesEx and
// UnloadDirectoryFiles of raylib, with the same filters, order and paths
bool            FS_FileExists(const char* path);
bool            FS_DirectoryExists(const char* path);
FilePathList    FS_ListFiles(const char* folder);
FilePathList    FS_ListFilesEx(const char* folder, const char* filter, bool recursive);
void            FS_FreeList(FilePathList list);

// A file of a mount: a range of an archive on disk
typedef struct {
    const char* path;       // Relative to the root of the mount, with / separators and without the first one
    const char* archive;    // Path on disk
    uint64_t    offset;
    uint64_t    size;
} FS_Entry;

// Shows the entries as files of the folder root, instead of the previous mount. If several have the same path, the last one
// is used. The entries and their strings are copied. No other thread can be using the files. Returns false on memory error
bool        FS_Mount(const char* root, const FS_Entry* entries, uint32_t count);
void        FS_Unmount(void);
// The path is the root of the mount or is inside it, also if it doesn't exist or is in an AFS archive: nothing must be
// written there, as it is the folder of the installed game
bool        FS_IsMounted(const char* path);

#endif
