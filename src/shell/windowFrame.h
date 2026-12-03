#ifndef __WINDOWFRAME_H__
#define __WINDOWFRAME_H__

#include <stdbool.h>

// Takes the title bar of the system away from the window, for one drawn by the application. On Windows the rest of the
// frame stays: the shadow, the rounded corners, the resizing from the borders, the snapping and its menu over the
// maximize button of Windows 11. On the other systems the title bar of the system is kept

#ifdef __cplusplus
extern "C" {
#endif

// In pixels of the window contents
typedef struct {
    int left, top, right, bottom;
} WindowFrame_Rect;

#define WINDOWFRAME_MAX_CONTROLS 4

// window: the handle of the window (GetWindowHandle of raylib). Keeps the size of its contents. Returns false if the title
// bar of the system stays
bool WindowFrame_Install(void* window);
// Every frame: the title bar, which moves the window but in the controls drawn over it, and its maximize button
void WindowFrame_SetTitleBar(int height, const WindowFrame_Rect* controls, int count, WindowFrame_Rect maximize);
// The system tracks the mouse over the maximize button, not the window
bool WindowFrame_IsMaximizeHovered(void);
bool WindowFrame_IsMaximizePressed(void);

bool WindowFrame_IsMaximized(void);
void WindowFrame_ToggleMaximize(void);
void WindowFrame_Minimize(void);
void WindowFrame_Close(void);

#ifdef __cplusplus
}
#endif

#endif
