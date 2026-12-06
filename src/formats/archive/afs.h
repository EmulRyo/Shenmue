#ifndef __AFS_H__
#define __AFS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/fileSystem.h"

// Extracts the files into a folder named as the container, inside outputPath or next to the AFS file if outputPath is empty
void AFS_ExtractAllFiles(const char* filepath, const char* outputPath);
// Loads the entry with this name (case-insensitive, without extension) of the IDX file with the same name as the AFS
// file. Returns the data (to be freed with free), or NULL if there is no such entry
uint8_t* AFS_LoadNamedEntry(const char* filepath, const char* name, size_t* size);
// Loads the entry with this index. count is the number of entries, 0 if the file isn't a valid AFS file. Returns the
// data (to be freed with free), or NULL if the entry doesn't exist or is empty
uint8_t* AFS_LoadEntry(const char* filepath, uint32_t index, size_t* size, uint32_t* count);
// Finds the entry of an open AFS file (filepath is its path, to find its IDX file) with the name that it has when it is
// extracted: the one of the IDX file and the extension of its magic (e.g. "AKMI.pks"), ignoring the case
bool AFS_FindFile(FS_File* afsFile, const char* filepath, const char* filename, uint32_t* offset, uint32_t* size);

// The names of the entries of an AFS file that has an IDX file, as AFS_FindFile finds them (e.g. "AKMI.pks"), without the
// empty or invalid entries. Returns count names of AFS_NAME_SIZE characters (to be freed with free), NULL if none
#define AFS_NAME_SIZE 32
char* AFS_ListNames(const char* filepath, uint32_t* count);

#endif