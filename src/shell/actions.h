#ifndef __ACTIONS_H__
#define __ACTIONS_H__

#include "imgui.h"

// The actions that the open view adds to the toolbar (ui/toolbar.h), shown in the panels of the window: their sections in the
// panel of the options, the playback ones in the bar at the bottom, and the navigation ones in the title bar

namespace Actions {

// There are actions for the panel of the options
bool HasOptions();
// Adds the sections of the options to the current panel, over the width available
void Options();

// There are actions of the playback
bool HasPlayback();
// Without them, the next functions are of the last ones, which do nothing: the bar leaves with them
// The width of their buttons, in pixels: those before the bar of the position, and the switches after it
float PlaybackWidth();
float PlaybackEndWidth();
// The buttons at the cursor, centered in the given height
void Playback(float height);
void PlaybackEnd(float height);

// The button to go back, at the cursor. Returns false if the view has none
bool Back(ImVec2 size);

}

#endif
