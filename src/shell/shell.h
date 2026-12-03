#ifndef __SHELL_H__
#define __SHELL_H__

#include <stdbool.h>

// Prototype of the new interface (Shenmue --ui): a window with its own title bar, and glass panels with animated controls
// over the scene of the maps and of the cutscenes. The other views are drawn as in the current interface, without their
// toolbar

#ifdef __cplusplus
extern "C" {
#endif

// After InitWindow, and before the headless mode takes the input of the window
bool Shell_Init(void);
// Draws the open view and the interface over it, instead of the toolbar, the view and the status bar
void Shell_Draw(void);
void Shell_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif
