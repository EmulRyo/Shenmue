#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/recentFiles.h"
#include "app/settings.h"
#include "core/file.h"
#include "core/path.h"
#include "test.h"

// The values bound to the settings: saved when they change, read back, and at their defaults if the file has wrong ones

#define MANY 100

typedef struct {
    bool    on, off;
    int     number;
    float   size;
} Values;

static const Values g_defaults = { true, false, 3, 0.5f };

// As the application at its start
static void Start(const char* path, Values* values) {
    *values = g_defaults;
    Settings_Load(path);
    Settings_BindBool("on", &values->on);
    Settings_BindBool("off", &values->off);
    Settings_BindInt("number", &values->number, 0, 10);
    Settings_BindFloat("size", &values->size, 0.0f, 1.0f);
}

static void CheckValues(const char* what, const Values* values, bool on, bool off, int number, float size) {
    CHECK(values->on == on && values->off == off && values->number == number && values->size == size, "%s: %d %d %d %g", what,
        values->on, values->off, values->number, values->size);
}

static void CheckWrong(const char* path, const char* text) {
    Values values;
    CHECK(File_Save(path, (const uint8_t*)text, strlen(text)), "%s: not written", path);
    Start(path, &values);
    CheckValues(text, &values, true, false, 3, 0.5f);
}

static bool Exists(const char* path) {
    FILE* file = fopen(path, "r");
    if (file != NULL)
        fclose(file);
    return file != NULL;
}

void Test_Settings(const TestContext* context) {
    (void)context;
    const char* temp = getenv("TEMP") != NULL ? getenv("TEMP") : "/tmp";
    char path[600];
    snprintf(path, sizeof(path), "%s/ShenmueTests-settings/settings.ini", temp);
    Path_ToSlashes(path);
    remove(path);

    // Saved a second after the last change, and not without changes
    Values values;
    Start(path, &values);
    CheckValues("without a file", &values, true, false, 3, 0.5f);
    Settings_Update(5.0f);
    CHECK(!Exists(path), "saved without changes");
    values = (Values) { false, true, 7, 0.0f };
    Settings_Update(0.6f);
    values.size = 0.3f;
    Settings_Update(0.6f);
    CHECK(!Exists(path), "saved while it changes");
    Settings_Update(0.6f);
    CHECK(Exists(path), "not saved");
    Start(path, &values);
    CheckValues("read back", &values, false, true, 7, 0.3f);

    // The defaults, also after another start
    Settings_RestoreDefaults();
    CheckValues("restored", &values, true, false, 3, 0.5f);
    CHECK(Settings_Save(), "not saved");
    Start(path, &values);
    CheckValues("restored and read back", &values, true, false, 3, 0.5f);

    // At the end, without waiting
    values.number = 10;
    CHECK(Settings_Save(), "not saved");
    Start(path, &values);
    CheckValues("saved at the end", &values, true, false, 10, 0.5f);

    CheckWrong(path, "on=2\noff=yes\nnumber=11\nsize=-0.1\n");
    CheckWrong(path, "on=\noff\nnumber=4.5\nsize=nan\n=5\n\n");
    CheckWrong(path, "on=0x\noff=1 1\nnumber=1e99\nsize=inf\n");

    // Any number of settings
    remove(path);
    static int many[MANY];
    char name[16];
    for (int pass = 0; pass < 2; pass++) {
        memset(many, 0, sizeof(many));
        Settings_Load(path);
        for (int i = 0; i < MANY; i++) {
            snprintf(name, sizeof(name), "many%d", i);
            Settings_BindInt(name, &many[i], 0, 1000);
        }
        if (pass == 1)
            break;
        for (int i = 0; i < MANY; i++)
            many[i] = i + 1;
        CHECK(Settings_Save(), "not saved");
    }
    int right = 0;
    for (int i = 0; i < MANY; i++)
        right += many[i] == i + 1;
    CHECK_EQ(right, MANY, "settings read back");

    // The last files, without repeating them
    remove(path);
    Settings_Load(path);
    for (int i = 0; i < RECENTFILES_MAX + 2; i++) {
        snprintf(name, sizeof(name), "C:\\%d.mt5", i);
        RecentFiles_Add(name);
    }
    RecentFiles_Add("C:/8.mt5");
    CHECK(Settings_Save(), "not saved");
    Settings_Load(path);
    CHECK_EQ(RecentFiles_Count(), RECENTFILES_MAX, "recent files");
    const char* expected[] = { "C:/8.mt5", "C:/11.mt5", "C:/10.mt5", "C:/9.mt5", "C:/7.mt5" };
    for (uint32_t i = 0; i < 5; i++) {
        const char* file = RecentFiles_Get(i);
        CHECK(file != NULL && strcmp(file, expected[i]) == 0, "recent file %u: %s", i, file != NULL ? file : "nothing");
    }
    CHECK(RecentFiles_Get(RECENTFILES_MAX) == NULL, "too many recent files");

    // Without a file, as in the headless mode
    remove(path);
    Start(NULL, &values);
    values.number = 5;
    Settings_Update(5.0f);
    CHECK(Settings_Save(), "failed without a file");
    CHECK(!Exists(path), "saved in the previous file");
    CHECK_EQ(values.number, 5, "value without a file");
    Settings_Load(NULL);
}
