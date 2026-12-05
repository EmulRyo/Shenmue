#ifndef __TOOLBAR_H__
#define __TOOLBAR_H__

#include <stdbool.h>
#include "ui/icons.h"

// The actions of the open view. Each is an action with an icon, a name and an optional key: the name and the key are shown
// in a tooltip, and the key does the same as a click. Immediate mode: the open view adds its actions every frame, between
// Toolbar_Begin and Toolbar_End, and the panels of src/shell show them by sections after Toolbar_End.
// The keys of the flight of the free camera (W/A/S/D/Q/E) are reserved for it: a warning is printed if an action uses one
// of them, or if two actions of the same frame use the same key

// Modifiers and options of the key of an action, added to a raylib key
#define TOOLBAR_SHIFT   0x10000 // With Shift pressed. Without it, the key does nothing while Shift is pressed
#define TOOLBAR_CTRL    0x20000 // The same with Control
#define TOOLBAR_REPEAT  0x40000 // Repeated while the key is held

void Toolbar_Begin(void);
// The actions added next are of a section with the given name, separated from the previous ones
#define TOOLBAR_PLAYBACK    "Playback"      // Those that the new interface shows in the bar at the bottom
#define TOOLBAR_NAVIGATION  "Navigation"    // In the title bar
void Toolbar_Section(const char* name);
// The actions added next are drawn disabled, and their key does nothing. Until it is called with false
void Toolbar_Disable(bool disabled);
// A button with an icon and a label, NULL for only the icon. Returns true when it is clicked or its key is pressed
bool Toolbar_Button(int icon, const char* label, const char* name, int key);
// A button that is pressed while *value. A click or the key inverts it. Returns true when it changes
bool Toolbar_Toggle(int icon, const char* label, const char* name, int key, bool* value);
// A button per option, separated by ';', with the active one pressed. The key selects the next option. Returns true
// when it changes
bool Toolbar_Choice(const char* options, const char* name, int key, int* active);
// A text after the previous action. center: between two buttons, which the new interface keeps at the sides of the panel
// whatever the text
void Toolbar_Label(const char* text, bool center);
void Toolbar_End(void);

#endif
