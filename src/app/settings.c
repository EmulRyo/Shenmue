#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/settings.h"
#include "core/dir.h"
#include "core/growArray.h"
#include "core/log.h"
#include "core/path.h"

#define NAME_SIZE       32
#define VALUE_SIZE      1024
#define SAVE_SECONDS    1.0f    // Without changes, before saving them

typedef struct {
    char    name[NAME_SIZE];
    char    value[VALUE_SIZE];
} Setting;

typedef enum {
    BIND_BOOL,
    BIND_INT,
    BIND_FLOAT,
} BindType;

typedef struct {
    char        name[NAME_SIZE];
    BindType    type;
    void*       value;
    double      min, max;
    double      initial;    // The default
    double      stored;     // The last value taken from the settings or put in them
} Binding;

static struct {
    char        path[SETTINGS_PATH_SIZE];   // Empty if they aren't saved
    uint32_t    count;
    Setting*    settings;
    uint32_t    bindingCount;
    Binding*    bindings;
    bool        changed;    // Not saved yet
    float       time;       // Since the last change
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
    for (uint32_t i = 0; i < g_settings.count; i++) {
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
        Setting added = { 0 };
        snprintf(added.name, sizeof(added.name), "%s", name);
        if (!GROWARRAY_PUSH(g_settings.settings, g_settings.count, 32, added))
            return false;
        setting = &g_settings.settings[g_settings.count - 1];
    }
    snprintf(setting->value, sizeof(setting->value), "%s", value);
    return true;
}

void Settings_Load(const char* path) {
    free(g_settings.settings);
    free(g_settings.bindings);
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

void Settings_Change(const char* name, const char* value) {
    if (Store(name, value)) {
        g_settings.changed = true;
        g_settings.time = 0.0f;
    }
}

static double Read(const Binding* binding) {
    switch (binding->type) {
    case BIND_BOOL: return *(const bool*)binding->value ? 1.0 : 0.0;
    case BIND_INT:  return *(const int*)binding->value;
    default:        return *(const float*)binding->value;
    }
}

static void Write(const Binding* binding, double value) {
    switch (binding->type) {
    case BIND_BOOL: *(bool*)binding->value = value != 0.0; break;
    case BIND_INT:  *(int*)binding->value = (int)value; break;
    default:        *(float*)binding->value = (float)value; break;
    }
}

static void Bind(const char* name, BindType type, void* value, double min, double max) {
    Binding binding = { .type = type, .value = value, .min = min, .max = max };
    snprintf(binding.name, sizeof(binding.name), "%s", name);
    binding.initial = binding.stored = Read(&binding);
    const char* text = Settings_Get(name);
    if (text != NULL) {
        char* end;
        double saved = strtod(text, &end);
        bool valid = end != text && *end == '\0' && isfinite(saved) && saved >= min && saved <= max;
        if (valid && type != BIND_FLOAT)
            valid = saved == floor(saved);
        if (valid) {
            Write(&binding, saved);
            binding.stored = Read(&binding);
        }
        else
            Log_Warning("[Settings]: Wrong value of %s: %s\n", name, text);
    }
    if (!GROWARRAY_PUSH(g_settings.bindings, g_settings.bindingCount, 32, binding))
        Log_Error("[Settings]: Memory error\n");
}

void Settings_BindBool(const char* name, bool* value) {
    Bind(name, BIND_BOOL, value, 0.0, 1.0);
}

void Settings_BindInt(const char* name, int* value, int min, int max) {
    Bind(name, BIND_INT, value, min, max);
}

void Settings_BindFloat(const char* name, float* value, float min, float max) {
    Bind(name, BIND_FLOAT, value, min, max);
}

// Puts in the settings the bound values that changed
static void StoreBindings(void) {
    for (uint32_t i = 0; i < g_settings.bindingCount; i++) {
        Binding* binding = &g_settings.bindings[i];
        double value = Read(binding);
        if (value == binding->stored)
            continue;
        binding->stored = value;
        char text[32];
        snprintf(text, sizeof(text), binding->type == BIND_FLOAT ? "%.6g" : "%.0f", value);
        Settings_Change(binding->name, text);
    }
}

bool Settings_Save(void) {
    StoreBindings();
    if (!g_settings.changed)
        return true;
    // Not tried again until another change
    g_settings.changed = false;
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
    for (uint32_t i = 0; i < g_settings.count; i++)
        fprintf(file, "%s=%s\n", g_settings.settings[i].name, g_settings.settings[i].value);
    return fclose(file) == 0;
}

void Settings_Update(float seconds) {
    StoreBindings();
    if (!g_settings.changed)
        return;
    g_settings.time += seconds;
    if (g_settings.time >= SAVE_SECONDS)
        Settings_Save();
}

bool Settings_Set(const char* name, const char* value) {
    if (!Store(name, value))
        return false;
    g_settings.changed = true;
    return Settings_Save();
}

void Settings_RestoreDefaults(void) {
    for (uint32_t i = 0; i < g_settings.bindingCount; i++)
        Write(&g_settings.bindings[i], g_settings.bindings[i].initial);
}
