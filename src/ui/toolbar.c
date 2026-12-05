#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <raylib.h>
#include "core/log.h"
#include "shell/shellUi.h"
#include "ui/input.h"
#include "ui/toolbar.h"

#define TOOLBAR_MAX_KEYS    64

#define KEY_CODE(key)       ((key) & 0xFFFF)
#define KEY_MODIFIERS(key)  ((key) & (TOOLBAR_SHIFT | TOOLBAR_CTRL))

typedef struct {
    int         keys[TOOLBAR_MAX_KEYS]; // Of the actions added in the frame, without TOOLBAR_REPEAT
    int         keyCount;
    int         warned[TOOLBAR_MAX_KEYS]; // Keys already reported as reserved or repeated
    int         warnedCount;
    bool        disabled;       // The actions added now
} Toolbar_State;

static Toolbar_State g_toolbar;

static const char* KeyName(int key) {
    static char name[32];
    int code = KEY_CODE(key);
    char base[16];
    switch (code) {
    case KEY_SPACE: snprintf(base, sizeof(base), "Space"); break;
    case KEY_TAB: snprintf(base, sizeof(base), "Tab"); break;
    case KEY_ENTER: snprintf(base, sizeof(base), "Enter"); break;
    case KEY_DELETE: snprintf(base, sizeof(base), "Delete"); break;
    case KEY_HOME: snprintf(base, sizeof(base), "Home"); break;
    case KEY_END: snprintf(base, sizeof(base), "End"); break;
    case KEY_LEFT: snprintf(base, sizeof(base), "Left"); break;
    case KEY_RIGHT: snprintf(base, sizeof(base), "Right"); break;
    case KEY_UP: snprintf(base, sizeof(base), "Up"); break;
    case KEY_DOWN: snprintf(base, sizeof(base), "Down"); break;
    case KEY_BACKSPACE: snprintf(base, sizeof(base), "Backspace"); break;
    case KEY_PAGE_DOWN: snprintf(base, sizeof(base), "Page down"); break;
    case KEY_COMMA: snprintf(base, sizeof(base), "comma"); break;
    case KEY_PERIOD: snprintf(base, sizeof(base), "period"); break;
    default:
        if (code >= KEY_F1 && code <= KEY_F12)
            snprintf(base, sizeof(base), "F%d", code - KEY_F1 + 1);
        else if ((code >= KEY_A && code <= KEY_Z) || (code >= KEY_ZERO && code <= KEY_NINE))
            snprintf(base, sizeof(base), "%c", code);
        else
            snprintf(base, sizeof(base), "key %d", code);
        break;
    }
    snprintf(name, sizeof(name), "%s%s%s", key & TOOLBAR_CTRL ? "Ctrl+" : "", key & TOOLBAR_SHIFT ? "Shift+" : "", base);
    return name;
}

// Prints once that a key is reserved for the free camera or used by two actions
static void Warn(int key, const char* reason) {
    for (int i = 0; i < g_toolbar.warnedCount; i++) {
        if (g_toolbar.warned[i] == key)
            return;
    }
    if (g_toolbar.warnedCount < TOOLBAR_MAX_KEYS)
        g_toolbar.warned[g_toolbar.warnedCount++] = key;
    Log_Warning("[Toolbar]: The key %s %s\n", KeyName(key), reason);
}

static void AddKey(int key) {
    key &= ~TOOLBAR_REPEAT;
    if (KEY_CODE(key) == 0)
        return;
    const int reserved[] = { KEY_W, KEY_A, KEY_S, KEY_D, KEY_Q, KEY_E };
    for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
        if (KEY_MODIFIERS(key) == 0 && KEY_CODE(key) == reserved[i])
            Warn(key, "is reserved for the flight of the camera");
    }
    for (int i = 0; i < g_toolbar.keyCount; i++) {
        if (g_toolbar.keys[i] == key)
            Warn(key, "is used by two actions");
    }
    if (g_toolbar.keyCount < TOOLBAR_MAX_KEYS)
        g_toolbar.keys[g_toolbar.keyCount++] = key;
}

static bool KeyTriggered(int key) {
    int code = KEY_CODE(key);
    if (code == 0 || g_toolbar.disabled || Input_IsTyping())
        return false;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (shift != ((key & TOOLBAR_SHIFT) != 0) || ctrl != ((key & TOOLBAR_CTRL) != 0))
        return false;
    return IsKeyPressed(code) || ((key & TOOLBAR_REPEAT) && IsKeyPressedRepeat(code));
}

void Toolbar_Begin(void) {
    g_toolbar.keyCount = 0;
    g_toolbar.disabled = false;
    ShellUi_BeginActions();
}

void Toolbar_Disable(bool disabled) {
    g_toolbar.disabled = disabled;
}

// Adds the action to the panels. Returns the value chosen with the mouse, -1 if none
static int Add(ShellUi_ActionType type, int icon, const char* label, const char* name, int key, const char* options, int value) {
    AddKey(key);
    return ShellUi_Action(type, icon, label, name, KEY_CODE(key) != 0 ? KeyName(key) : NULL, g_toolbar.disabled, options, value);
}

void Toolbar_Section(const char* name) {
    ShellUi_ActionSection(name);
}

bool Toolbar_Button(int icon, const char* label, const char* name, int key) {
    return Add(SHELLUI_BUTTON, icon, label, name, key, NULL, 0) == 1 || KeyTriggered(key);
}

bool Toolbar_Toggle(int icon, const char* label, const char* name, int key, bool* value) {
    bool previous = *value;
    int chosen = Add(SHELLUI_TOGGLE, icon, label, name, key, NULL, previous ? 1 : 0);
    if (chosen >= 0)
        *value = chosen == 1;
    else if (KeyTriggered(key))
        *value = !previous;
    return *value != previous;
}

bool Toolbar_Choice(const char* options, const char* name, int key, int* active) {
    int previous = *active;
    int count = 0;
    int chosen = Add(SHELLUI_CHOICE, ICON_NONE, NULL, name, key, options, previous);
    for (const char* c = options; *c != '\0'; c++)
        count += *c == ';';
    if (chosen >= 0)
        *active = chosen;
    else if (KeyTriggered(key))
        *active = (previous + 1) % (count + 1);
    return *active != previous;
}

void Toolbar_Label(const char* text, bool center) {
    ShellUi_Action(SHELLUI_LABEL, ICON_NONE, text, "label", NULL, g_toolbar.disabled, NULL, center);
}

void Toolbar_End(void) {
    ShellUi_EndActions();
}
