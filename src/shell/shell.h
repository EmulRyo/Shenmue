#ifndef __SHELL_H__
#define __SHELL_H__

#include <stdbool.h>

// The interface: a window with its own title bar, the menu of the application, and the actions of the open view in panels
// with animated controls, of glass over the scene of the maps and of the cutscenes. The views draw their own lists and
// properties with the same controls (shellUi.h)

#ifdef __cplusplus
extern "C" {
#endif

// After InitWindow, and before the headless mode takes the input of the window
bool Shell_Init(void);
// Binds the appearance, the panels and the place of the window to the settings (app/settings.h), once they are loaded
void Shell_BindSettings(void);
// The window is created hidden: shows it where it was the last time
void Shell_ShowWindow(void);
// Draws the open view and the interface over it
void Shell_Draw(void);
void Shell_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif
