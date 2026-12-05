#ifndef __SHELLUI_H__
#define __SHELLUI_H__

#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// What the controls of src/ui, which are C, draw with ImGui: the panels with their rows,
// and the actions of the toolbar, which are shown in the panels of the window. The areas are in logical pixels of the window,
// as those of raylib

#ifdef __cplusplus
extern "C" {
#endif

Color ShellUi_Accent(void);
// Of the secondary texts
Color ShellUi_Muted(void);
// The size of the texts of the panels, in logical pixels
#define SHELLUI_TEXT_SIZE 13.0f

// ---- Panels, in a window of ImGui over what the view draws

// The next panels go inside the current window of ImGui, which has the background, until it is called with false
void ShellUi_SetInside(bool inside);
// A panel at bounds, ended by ShellUi_EndPanel. id: of its state, e.g. a pointer to it
void ShellUi_BeginPanel(const void* id, Rectangle bounds);
void ShellUi_EndPanel(void);
// The rows of the panel inside bounds, contentHeight high, with a scroll bar if they don't fit. view is the part of the
// window where they are seen, and scroll its position (y <= 0), which the caller can change to scroll them
void ShellUi_BeginRows(Rectangle bounds, float contentHeight, Vector2* scroll, Rectangle* view);
void ShellUi_EndRows(void);
// The mouse is over the area, inside the current rows or panel and not over another window in front of it
bool ShellUi_IsHovered(Rectangle area);

void ShellUi_Box(Rectangle box, Color fill, float rounding);
// The background of a row, animated. key: of the row in its panel
void ShellUi_Row(Rectangle row, uint32_t key, bool hovered, bool selected);
// The text in the middle of the height of row, from x and width wide. If it doesn't fit it is cut, and shown whole in a
// tooltip over row. alignRight: at the right of that room
void ShellUi_Text(Rectangle row, float x, float width, const char* text, Color color, bool bold, bool alignRight);
float ShellUi_TextWidth(const char* text);
// An icon (ui/icons.h), centered in the area
void ShellUi_Icon(int icon, Rectangle area, Color color);
// Returns true when it is clicked
bool ShellUi_IconButton(const char* id, int icon, Rectangle area, const char* tooltip);
// A switch that can't be changed
void ShellUi_Switch(Rectangle area, bool value);
// The filter of a list, with its button to clear it. focus: gives it the keyboard
void ShellUi_Filter(Rectangle bounds, char* text, int size, const char* hint, bool focus);
// A box where a value is typed, which has the keyboard from its first frame. Returns true when it ends: with Enter or with
// a click outside (applied is true), or with Escape
bool ShellUi_ValueField(Rectangle bounds, char* text, int size, bool* applied);

// The tooltip of the control at bounds
void ShellUi_Tooltip(Rectangle bounds, const char* text);

// ---- Actions of the toolbar (see toolbar.h). They are kept until the next ShellUi_BeginActions, and shown by the panels of
// the window (actions.h)

typedef enum {
    SHELLUI_BUTTON,
    SHELLUI_TOGGLE,
    SHELLUI_CHOICE,
    SHELLUI_LABEL,
} ShellUi_ActionType;

void ShellUi_BeginActions(void);
void ShellUi_EndActions(void);
void ShellUi_ActionSection(const char* name);
// label can be NULL. name: its tooltip, which identifies the action. keyName: NULL without a key. options: of a choice,
// separated by ';'. value: 0 or 1 for a toggle, the option for a choice, and whether a label is
// centered. Returns the value chosen with the mouse since
// the last frame (1 for a button), -1 if none
int ShellUi_Action(ShellUi_ActionType type, int icon, const char* label, const char* name, const char* keyName, bool disabled,
    const char* options, int value);

#ifdef __cplusplus
}
#endif

#endif
