#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "core/path.h"
#include "core/thread.h"

#define PATH_BUFFER_SIZE 1200

void Path_ToSlashes(char* path) {
    for (char* c = path; *c != '\0'; c++) {
        if (*c == '\\')
            *c = '/';
    }
}

bool Path_ToParent(char* path) {
    char* slash = strrchr(path, '/');
    if (slash == NULL || slash == path)
        return false;
    *slash = '\0';
    return true;
}

const char* Path_LastComponent(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

static const char* LastSeparator(const char* path) {
    const char* last = NULL;
    for (const char* c = path; *c != '\0'; c++) {
        if (*c == '/' || *c == '\\')
            last = c;
    }
    return last;
}

void Path_Directory(const char* path, char* folder, size_t size) {
    const char* last = LastSeparator(path);
    if (last == NULL)
        snprintf(folder, size, ".");
    else
        snprintf(folder, size, "%.*s", last == path ? 1 : (int)(last - path), path);
}

void Path_BaseName(const char* path, char* name, size_t size) {
    const char* last = LastSeparator(path);
    const char* start = last != NULL ? last + 1 : path;
    const char* dot = strrchr(start, '.');
    snprintf(name, size, "%.*s", dot != NULL ? (int)(dot - start) : (int)strlen(start), start);
}

const char* Path_FileBase(const char* path) {
    static THREAD_LOCAL char s_name[PATH_BUFFER_SIZE];
    const char* last = LastSeparator(path);
    const char* start = last != NULL ? last + 1 : path;
    snprintf(s_name, sizeof(s_name), "%s", start);
    char* dot = strrchr(s_name, '.');
    // A name that starts with the dot has no extension
    if (dot != NULL && dot != s_name)
        *dot = '\0';
    return s_name;
}

const char* Path_Folder(const char* path) {
    static THREAD_LOCAL char s_folder[PATH_BUFFER_SIZE];
    const char* last = LastSeparator(path);
    bool absolute = path[0] == '/' || path[0] == '\\' || (path[0] != '\0' && path[1] == ':');
    snprintf(s_folder, sizeof(s_folder), "%s%.*s", absolute ? "" : "./", last == NULL ? 0 : last == path ? 1 : (int)(last - path), path);
    return s_folder;
}

const char* Path_ParentFolder(const char* path) {
    static THREAD_LOCAL char s_parent[PATH_BUFFER_SIZE];
    s_parent[0] = '\0';
    // Without the last separator, if the path ends with it
    int end = (int)strlen(path) - 1;
    for (int i = end; i >= 0; i--) {
        if (path[i] != '/' && path[i] != '\\')
            continue;
        bool root = i == 0 || (i == 2 && path[1] == ':');
        if (i == end && !root)
            continue;
        snprintf(s_parent, sizeof(s_parent), "%.*s", root ? i + 1 : i, path);
        break;
    }
    return s_parent;
}

static char PathChar(char c) {
    return c == '\\' ? '/' : (char)tolower((unsigned char)c);
}

bool Path_Equals(const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        if (PathChar(*a) != PathChar(*b))
            return false;
    }
    return *a == *b;
}

// The name of the parent of a folder with / separators is "scene": the folder has a parent, and the parent has a parent
static bool ParentIsScene(const char* folder) {
    const char* last = strrchr(folder, '/');
    if (last == NULL || last == folder)
        return false;
    const char* previous = last;
    while (previous > folder && previous[-1] != '/')
        previous--;
    if (previous == folder)
        return false;
    static const char scene[] = "scene";
    if (last - previous != (ptrdiff_t)(sizeof(scene) - 1))
        return false;
    for (size_t i = 0; i < sizeof(scene) - 1; i++) {
        if (tolower((unsigned char)previous[i]) != scene[i])
            return false;
    }
    return true;
}

void Path_FindSceneFolder(const char* filepath, char* folder, size_t size) {
    snprintf(folder, size, "%s", filepath);
    Path_ToSlashes(folder);
    while (Path_ToParent(folder)) {
        if (ParentIsScene(folder))
            return;
    }
    folder[0] = '\0';
}
