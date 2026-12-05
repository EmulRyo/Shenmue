#include <stdio.h>
#include <string.h>
#include "app/recentFiles.h"
#include "app/settings.h"
#include "core/path.h"

#define RECENT_PATH_SIZE 1024

static const char* Name(uint32_t index) {
    static char name[16];
    snprintf(name, sizeof(name), "recent%u", index);
    return name;
}

const char* RecentFiles_Get(uint32_t index) {
    return index < RECENTFILES_MAX ? Settings_Get(Name(index)) : NULL;
}

uint32_t RecentFiles_Count(void) {
    uint32_t count = 0;
    while (RecentFiles_Get(count) != NULL)
        count++;
    return count;
}

void RecentFiles_Add(const char* path) {
    // Copies: the settings change
    char files[RECENTFILES_MAX][RECENT_PATH_SIZE];
    if (strlen(path) >= RECENT_PATH_SIZE)
        return;
    snprintf(files[0], RECENT_PATH_SIZE, "%s", path);
    Path_ToSlashes(files[0]);
    uint32_t count = 1;
    for (uint32_t i = 0; i < RECENTFILES_MAX && count < RECENTFILES_MAX; i++) {
        const char* file = RecentFiles_Get(i);
        if (file == NULL)
            break;
        if (strcmp(file, files[0]) != 0)
            snprintf(files[count++], RECENT_PATH_SIZE, "%s", file);
    }
    for (uint32_t i = 0; i < count; i++)
        Settings_Change(Name(i), files[i]);
}
