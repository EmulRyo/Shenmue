#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <raylib.h>
#include "app/dialog.h"
#include "app/recentFiles.h"
#include "core/file.h"
#include "core/fileSystem.h"
#include "core/log.h"
#include "formats/archive/afs.h"
#include "formats/archive/idx.h"
#include "formats/archive/pkf.h"
#include "formats/archive/pks.h"
#include "formats/script/scnf.h"
#include "views/views.h"
#include "app/fileOpen.h"

// Where the files of a container are extracted: next to it (an empty folder), or in a folder asked to the user for the
// containers inside the archives of the installed game. Returns false if it is cancelled
static bool OutputFolder(const char* filepath, char folder[DIALOG_PATH_SIZE]) {
    folder[0] = '\0';
    return !FS_IsMounted(filepath) || Dialog_PickFolder(folder, NULL) == DIALOG_OK;
}

static bool ExtractAFS(const char* filepath) {
    char folder[DIALOG_PATH_SIZE];
    if (OutputFolder(filepath, folder))
        AFS_ExtractAllFiles(filepath, folder);
    return true;
}

static bool ExtractIDX(const char* filepath) {
    char folder[DIALOG_PATH_SIZE];
    if (OutputFolder(filepath, folder))
        IDX_ExtractAllFiles(filepath, folder);
    return true;
}

static bool ExtractPKF(const char* filepath) {
    char folder[DIALOG_PATH_SIZE];
    if (OutputFolder(filepath, folder))
        PKF_ExtractAllFiles(filepath, folder);
    return true;
}

static bool ExtractPKS(const char* filepath) {
    char folder[DIALOG_PATH_SIZE];
    if (OutputFolder(filepath, folder))
        PKS_ExtractAllFiles(filepath, folder);
    return true;
}

// The formats extracted or printed, not shown by a view. Those of the views are in their View (views.h)
static const ViewFormat g_actions[] = {
    { "AFS",  ".afs",  NULL,   NULL, ExtractAFS, "Containers", "afs" },
    { "IDX",  ".idx",  NULL,   NULL, ExtractIDX, "Containers", "idx" },
    { "PKF",  ".pkf",  "pkf",  NULL, ExtractPKF, "Containers", "pkf" },
    { "PKS",  ".pks",  "pks",  NULL, ExtractPKS, "Containers", "pks" },
    { "SCNF", ".scnf", "scnf", NULL, SCNF_Print, "Dialogues",  "scnf,bin" },
};

#define ACTION_COUNT (sizeof(g_actions) / sizeof(g_actions[0]))

// The groups of the open dialog, in their order
static const char* const g_categories[] = {
    "Containers", "Textures", "Models", "Sounds", "Scripts", "Dialogues", "Cutscenes", "Motions", "Maps", "Fonts",
};

#define CATEGORY_COUNT (sizeof(g_categories) / sizeof(g_categories[0]))

// Calls found for each format, the actions first, with the view that shows it (NULL for an action), until it returns
// true. Returns the format for which it did, NULL if none
static const ViewFormat* EachFormat(bool (*found)(const ViewFormat* format, const void* context), const void* context,
    const View** view) {
    *view = NULL;
    for (size_t i = 0; i < ACTION_COUNT; i++) {
        if (found(&g_actions[i], context))
            return &g_actions[i];
    }
    uint32_t count;
    const View* const* views = Views_List(&count);
    for (uint32_t v = 0; v < count; v++) {
        for (uint32_t i = 0; i < views[v]->formatCount; i++) {
            if (found(&views[v]->formats[i], context)) {
                *view = views[v];
                return &views[v]->formats[i];
            }
        }
    }
    return NULL;
}

static bool MatchesName(const ViewFormat* format, const void* context) {
    const char* filepath = context;
    return (format->extensions != NULL && IsFileExtension(filepath, format->extensions)) ||
        (format->filename != NULL && strcmp(TextToLower(GetFileName(filepath)), format->filename) == 0);
}

static bool MatchesMagic(const ViewFormat* format, const void* context) {
    return format->magic != NULL && strcmp(format->magic, (const char*)context) == 0;
}

// Returns the extension given by the magic of the file, or NULL if it is unknown
static const char* GetExtensionFromMagic(const char* filepath) {
    size_t size = 0;
    uint8_t* buffer = File_LoadToMemoryDecompressed(filepath, &size);
    if (buffer == NULL)
        return NULL;
    const char* ext = File_ExtensionFromMagic(buffer, size);
    free(buffer);
    return ext;
}

static const ViewFormat* FindFormat(const char* filepath, const View** view) {
    const ViewFormat* format = EachFormat(MatchesName, filepath, view);
    if (format != NULL)
        return format;
    // Files with a generic extension (e.g. ".bin") are opened by their magic, and the gzipped ones (".gz", the
    // textures of misc and sprite) by the magic of their decompressed content
    const char* ext = GetExtensionFromMagic(filepath);
    return ext != NULL ? EachFormat(MatchesMagic, ext, view) : NULL;
}

const char* FileOpen_FormatOfName(const char* filepath) {
    const View* view;
    const ViewFormat* format = EachFormat(MatchesName, filepath, &view);
    if (format != NULL)
        return format->name;
    return IsFileExtension(filepath, ".bin;.gz") ? "" : NULL;
}

void FileOpen_Open(const char* filepath) {
    const View* view;
    const ViewFormat* format = FindFormat(filepath, &view);
    if (format == NULL) {
        Log_Warning("File not implemented yet: %s\n", filepath);
        return;
    }
    bool opened = format->open(filepath);
    if (view == NULL)
        return;
    if (opened) {
        Views_CloseOthers(view);
        RecentFiles_Add(filepath);
    }
    else
        Log_Error("Failed to load %s file: %s\n", format->name, filepath);
}

// A filter of the open dialog: the extensions of the formats of a category
typedef struct {
    const char* category;
    char        extensions[128];
} Filter;

static bool AddToFilter(const ViewFormat* format, const void* context) {
    Filter* filter = (Filter*)context;
    if (format->category != NULL && format->dialog != NULL && strcmp(format->category, filter->category) == 0) {
        size_t length = strlen(filter->extensions);
        snprintf(filter->extensions + length, sizeof(filter->extensions) - length, "%s%s", length > 0 ? "," : "",
            format->dialog);
    }
    return false;
}

void FileOpen_Dialog(void) {
    static Filter texts[CATEGORY_COUNT];
    DialogFilter filters[CATEGORY_COUNT];
    for (size_t c = 0; c < CATEGORY_COUNT; c++) {
        texts[c] = (Filter) { g_categories[c], "" };
        const View* view;
        EachFormat(AddToFilter, &texts[c], &view);
        filters[c] = (DialogFilter) { g_categories[c], texts[c].extensions };
    }
    char path[DIALOG_PATH_SIZE];
    if (Dialog_Open(path, filters, CATEGORY_COUNT, NULL) == DIALOG_OK)
        FileOpen_Open(path);
}
