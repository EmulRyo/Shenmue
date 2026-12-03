#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/settings.h"
#include "core/dir.h"
#include "core/log.h"
#include "core/path.h"

#define SETTING_MAX     32
#define NAME_SIZE       32
#define VALUE_SIZE      1024

typedef struct {
    char    name[NAME_SIZE];
    char    value[VALUE_SIZE];
} Setting;

static struct {
    char        path[SETTINGS_PATH_SIZE];   // Empty if they aren't saved
    int         count;
    Setting     settings[SETTING_MAX];
} g_settings;

bool Settings_DefaultPath(char* path, size_t size) {
#ifdef _WIN32
    const char* folder = getenv("APPDATA");
    const char* inside = "";
#else
    const char* folder = getenv("XDG_CONFIG_HOME");
    const char* inside = "";
    if (folder == NULL || *folder == '\0') {
        folder = getenv("HOME");
        inside = "/.config";
    }
#endif
    if (folder == NULL || *folder == '\0')
        return false;
    int length = snprintf(path, size, "%s%s/Shenmue/settings.ini", folder, inside);
    if (length <= 0 || length >= (int)size)
        return false;
    Path_ToSlashes(path);
    return true;
}

static Setting* Find(const char* name) {
    for (int i = 0; i < g_settings.count; i++) {
        if (strcmp(g_settings.settings[i].name, name) == 0)
            return &g_settings.settings[i];
    }
    return NULL;
}

// Returns false if it doesn't fit
static bool Store(const char* name, const char* value) {
    if (strlen(name) >= NAME_SIZE || strlen(value) >= VALUE_SIZE)
        return false;
    Setting* setting = Find(name);
    if (setting == NULL) {
        if (g_settings.count == SETTING_MAX)
            return false;
        setting = &g_settings.settings[g_settings.count++];
        snprintf(setting->name, sizeof(setting->name), "%s", name);
    }
    snprintf(setting->value, sizeof(setting->value), "%s", value);
    return true;
}

void Settings_Load(const char* path) {
    memset(&g_settings, 0, sizeof(g_settings));
    if (path == NULL)
        return;
    snprintf(g_settings.path, sizeof(g_settings.path), "%s", path);
    FILE* file = fopen(path, "r");
    if (file == NULL)
        return;
    char line[NAME_SIZE + VALUE_SIZE + 4];
    while (fgets(line, sizeof(line), file) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        char* equals = strchr(line, '=');
        if (equals == NULL || equals == line)
            continue;
        *equals = '\0';
        Store(line, equals + 1);
    }
    fclose(file);
}

const char* Settings_Get(const char* name) {
    const Setting* setting = Find(name);
    return setting != NULL && setting->value[0] != '\0' ? setting->value : NULL;
}

static bool Save(void) {
    if (g_settings.path[0] == '\0')
        return true;
    char folder[SETTINGS_PATH_SIZE];
    Path_Directory(g_settings.path, folder, sizeof(folder));
    MakeDirs(folder);
    FILE* file = fopen(g_settings.path, "w");
    if (file == NULL) {
        Log_Error("[Settings]: Can't write %s\n", g_settings.path);
        return false;
    }
    for (int i = 0; i < g_settings.count; i++)
        fprintf(file, "%s=%s\n", g_settings.settings[i].name, g_settings.settings[i].value);
    return fclose(file) == 0;
}

bool Settings_Set(const char* name, const char* value) {
    return Store(name, value) && Save();
}
