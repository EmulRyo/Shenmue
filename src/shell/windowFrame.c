#include "shell/windowFrame.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

// Attributes of Windows 10 20H1 and 11, ignored by the previous versions
#define ATTRIBUTE_DARK_MODE     20
#define ATTRIBUTE_BORDER_COLOR  34

static struct {
    HWND                window;
    WNDPROC             previous;
    int                 titleHeight;
    int                 controlCount;
    WindowFrame_Rect    controls[WINDOWFRAME_MAX_CONTROLS];
    WindowFrame_Rect    maximize;
    bool                maximizeHovered;
    bool                maximizePressed;
} g_frame;

static bool Contains(const WindowFrame_Rect* rect, POINT point) {
    return point.x >= rect->left && point.x < rect->right && point.y >= rect->top && point.y < rect->bottom;
}

// Height of the border that resizes the window, which a maximized window has out of the screen
static int BorderHeight(HWND window) {
    UINT dpi = GetDpiForWindow(window);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

static LRESULT HitTest(HWND window, WPARAM wParam, LPARAM lParam) {
    // The left, right and bottom borders are still of the system
    LRESULT hit = CallWindowProcW(g_frame.previous, window, WM_NCHITTEST, wParam, lParam);
    if (hit != HTCLIENT)
        return hit;
    POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    ScreenToClient(window, &point);
    if (!IsZoomed(window) && point.y < BorderHeight(window) / 2)
        return HTTOP;
    if (Contains(&g_frame.maximize, point))
        return HTMAXBUTTON;
    if (point.y >= g_frame.titleHeight)
        return HTCLIENT;
    for (int i = 0; i < g_frame.controlCount; i++) {
        if (Contains(&g_frame.controls[i], point))
            return HTCLIENT;
    }
    return HTCAPTION;
}

static LRESULT CALLBACK FrameProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_NCCALCSIZE:
        if (wParam) {
            // The frame of the system but its top: the contents start at the top of the window, or of the screen
            NCCALCSIZE_PARAMS* params = (NCCALCSIZE_PARAMS*)lParam;
            LONG top = params->rgrc[0].top;
            LRESULT result = DefWindowProcW(window, message, wParam, lParam);
            params->rgrc[0].top = top + (IsZoomed(window) ? BorderHeight(window) : 0);
            return result;
        }
        break;
    case WM_NCHITTEST:
        return HitTest(window, wParam, lParam);
    case WM_NCMOUSEMOVE:
        g_frame.maximizeHovered = wParam == HTMAXBUTTON;
        if (g_frame.maximizeHovered) {
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0 };
            TrackMouseEvent(&track);
        }
        else
            g_frame.maximizePressed = false;
        break;
    case WM_NCMOUSELEAVE:
    case WM_MOUSEMOVE:
        g_frame.maximizeHovered = g_frame.maximizePressed = false;
        break;
    // The system would draw its own button while it is pressed
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (wParam == HTMAXBUTTON) {
            g_frame.maximizePressed = true;
            return 0;
        }
        break;
    case WM_NCLBUTTONUP:
        if (wParam == HTMAXBUTTON) {
            bool pressed = g_frame.maximizePressed;
            g_frame.maximizeHovered = g_frame.maximizePressed = false;
            if (pressed)
                WindowFrame_ToggleMaximize();
            return 0;
        }
        break;
    }
    return CallWindowProcW(g_frame.previous, window, message, wParam, lParam);
}

bool WindowFrame_Install(void* handle) {
    HWND window = (HWND)handle;
    if (window == NULL || g_frame.window != NULL)
        return false;
    RECT client;
    GetClientRect(window, &client);
    g_frame.window = window;
    g_frame.previous = (WNDPROC)GetWindowLongPtrW(window, GWLP_WNDPROC);
    SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)FrameProc);

    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, ATTRIBUTE_DARK_MODE, &dark, sizeof(dark));
    COLORREF border = RGB(52, 54, 58);
    DwmSetWindowAttribute(window, ATTRIBUTE_BORDER_COLOR, &border, sizeof(border));

    // The new frame, then the size that keeps the contents with it
    SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT frame, inside;
    GetWindowRect(window, &frame);
    GetClientRect(window, &inside);
    SetWindowPos(window, NULL, 0, 0, frame.right - frame.left + client.right - inside.right,
        frame.bottom - frame.top + client.bottom - inside.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

void WindowFrame_SetTitleBar(int height, const WindowFrame_Rect* controls, int count, WindowFrame_Rect maximize) {
    g_frame.titleHeight = height;
    g_frame.controlCount = count < WINDOWFRAME_MAX_CONTROLS ? count : WINDOWFRAME_MAX_CONTROLS;
    for (int i = 0; i < g_frame.controlCount; i++)
        g_frame.controls[i] = controls[i];
    g_frame.maximize = maximize;
}

bool WindowFrame_IsMaximizeHovered(void) {
    return g_frame.maximizeHovered;
}

bool WindowFrame_IsMaximizePressed(void) {
    return g_frame.maximizePressed;
}

bool WindowFrame_IsMaximized(void) {
    return g_frame.window != NULL && IsZoomed(g_frame.window);
}

// A hidden window (headless mode) stays hidden: ShowWindow would show it
void WindowFrame_ToggleMaximize(void) {
    if (g_frame.window != NULL && IsWindowVisible(g_frame.window))
        ShowWindow(g_frame.window, IsZoomed(g_frame.window) ? SW_RESTORE : SW_MAXIMIZE);
}

void WindowFrame_Minimize(void) {
    if (g_frame.window != NULL && IsWindowVisible(g_frame.window))
        ShowWindow(g_frame.window, SW_MINIMIZE);
}

void WindowFrame_Close(void) {
    if (g_frame.window != NULL)
        PostMessageW(g_frame.window, WM_CLOSE, 0, 0);
}

#else

#include <stddef.h>

bool WindowFrame_Install(void* window) {
    (void)window;
    return false;
}

void WindowFrame_SetTitleBar(int height, const WindowFrame_Rect* controls, int count, WindowFrame_Rect maximize) {
    (void)height; (void)controls; (void)count; (void)maximize;
}

bool WindowFrame_IsMaximizeHovered(void) { return false; }
bool WindowFrame_IsMaximizePressed(void) { return false; }
bool WindowFrame_IsMaximized(void) { return false; }
void WindowFrame_ToggleMaximize(void) { }
void WindowFrame_Minimize(void) { }
void WindowFrame_Close(void) { }

#endif
