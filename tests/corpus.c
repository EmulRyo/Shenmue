#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file.h"
#include "core/fileSystem.h"
#include "corpus.h"

typedef void (*ListCallback)(const char* name, void* user);

// Calls callback with the name of every entry of a folder
static void ListDir(const char* path, ListCallback callback, void* user) {
    FilePathList files = FS_ListFiles(path);
    for (unsigned int i = 0; i < files.count; i++)
        callback(File_GetFilename(files.paths[i]), user);
    FS_FreeList(files);
}

static void Add(CorpusList* list, const char* content, const char* name, int disc, const char* map) {
    CorpusFile* files = realloc(list->files, (list->count + 1) * sizeof(CorpusFile));
    if (files == NULL)
        return;
    list->files = files;
    CorpusFile* file = &files[list->count++];
    snprintf(file->path, sizeof(file->path), "%s/%s", content, name);
    snprintf(file->name, sizeof(file->name), "%s", name);
    snprintf(file->map, sizeof(file->map), "%s", map);
    file->disc = disc;
}

static int CompareFiles(const void* a, const void* b) {
    return strcmp(((const CorpusFile*)a)->name, ((const CorpusFile*)b)->name);
}

static bool IsDigits(const char* text, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (text[i] < '0' || text[i] > '9')
            return false;
    }
    return text[count] == '\0';
}

typedef struct {
    const char* content;
    CorpusList* list;
    int         disc;   // While listing the maps of a scene folder
} ListState;

static void AddMapFolder(const char* map, void* user) {
    ListState* state = user;
    char name[CORPUS_PATH_SIZE], path[CORPUS_PATH_SIZE];
    snprintf(name, sizeof(name), "scene/%02d/%s/mapinfo.bin", state->disc, map);
    snprintf(path, sizeof(path), "%s/%s", state->content, name);
    if (strlen(map) < 8 && FS_FileExists(path))
        Add(state->list, state->content, name, state->disc, map);
}

static void AddSceneFolder(const char* folder, void* user) {
    ListState* state = user;
    if (!IsDigits(folder, 2))
        return;
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/scene/%s", state->content, folder);
    state->disc = atoi(folder);
    if (FS_DirectoryExists(path))
        ListDir(path, AddMapFolder, state);
}

static void AddScn(const char* filename, void* user) {
    ListState* state = user;
    // actNN_<map>.scn
    size_t length = strlen(filename);
    if (length < 10 || length > 16 || strncmp(filename, "act", 3) != 0 || filename[5] != '_' ||
        strcmp(filename + length - 4, ".scn") != 0)
        return;
    char disc[3] = { filename[3], filename[4], '\0' }, map[8] = { 0 }, name[CORPUS_PATH_SIZE];
    if (!IsDigits(disc, 2))
        return;
    memcpy(map, filename + 6, length - 10);
    snprintf(name, sizeof(name), "scenario/%s", filename);
    Add(state->list, state->content, name, atoi(disc), map);
}

bool Corpus_Exists(const char* content) {
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/scene", content);
    return FS_DirectoryExists(path);
}

CorpusList Corpus_MapinfoFiles(const char* content) {
    CorpusList list = { 0 };
    ListState state = { content, &list, 0 };
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/scene", content);
    ListDir(path, AddSceneFolder, &state);
    if (list.count > 0)
        qsort(list.files, list.count, sizeof(CorpusFile), CompareFiles);
    return list;
}

CorpusList Corpus_ScnFiles(const char* content) {
    CorpusList list = { 0 };
    ListState state = { content, &list, 0 };
    char path[CORPUS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s/scenario", content);
    ListDir(path, AddScn, &state);
    if (list.count > 0)
        qsort(list.files, list.count, sizeof(CorpusFile), CompareFiles);
    return list;
}

void Corpus_Free(CorpusList* list) {
    free(list->files);
    list->files = NULL;
    list->count = 0;
}

uint8_t* Corpus_Load(const CorpusFile* file, uint32_t* size) {
    size_t length = 0;
    uint8_t* data = File_LoadToMemoryEx(file->path, &length);
    if (data != NULL && size != NULL)
        *size = (uint32_t)length;
    return data;
}
