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
    WindowFrame_Redraw  redraw;
    bool                moving;     // The user moves or resizes the window
    bool                drawing;    // Inside redraw
    LARGE_INTEGER       lastDraw;
    int                 minWidth, minHeight;    // Of the contents, in logical pixels
} g_frame;

#define REDRAW_TIMER        1
#define REDRAW_MILLISECONDS 15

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

static void Redraw(void) {
    if (!g_frame.moving || g_frame.drawing || g_frame.redraw == NULL || IsIconic(g_frame.window))
        return;
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    float seconds = (float)((double)(now.QuadPart - g_frame.lastDraw.QuadPart) / (double)frequency.QuadPart);
    g_frame.lastDraw = now;
    g_frame.drawing = true;
    // Not 0, which would be the time of the main loop
    g_frame.redraw(seconds < 0.0001f ? 0.0001f : seconds > 0.1f ? 0.1f : seconds);
    g_frame.drawing = false;
}

static LRESULT CALLBACK FrameProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ENTERSIZEMOVE:
        g_frame.moving = true;
        QueryPerformanceCounter(&g_frame.lastDraw);
        // While the mouse doesn't move there are no other messages
        SetTimer(window, REDRAW_TIMER, REDRAW_MILLISECONDS, NULL);
        break;
    case WM_EXITSIZEMOVE:
        g_frame.moving = false;
        KillTimer(window, REDRAW_TIMER);
        break;
    case WM_TIMER:
        if (wParam == REDRAW_TIMER) {
            Redraw();
            return 0;
        }
        break;
    case WM_SIZE: {
        // With the new size, which GLFW gives to raylib
        LRESULT result = CallWindowProcW(g_frame.previous, window, message, wParam, lParam);
        Redraw();
        return result;
    }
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
    case WM_GETMINMAXINFO:
        if (g_frame.minWidth > 0 || g_frame.minHeight > 0) {
            // GLFW would add the title bar of the system: the frame is what the window has around its contents
            LRESULT result = CallWindowProcW(g_frame.previous, window, message, wParam, lParam);
            MINMAXINFO* info = (MINMAXINFO*)lParam;
            RECT frame, inside;
            GetWindowRect(window, &frame);
            GetClientRect(window, &inside);
            UINT dpi = GetDpiForWindow(window);
            int width = MulDiv(g_frame.minWidth, dpi, 96) + (frame.right - frame.left) - inside.right;
            int height = MulDiv(g_frame.minHeight, dpi, 96) + (frame.bottom - frame.top) - inside.bottom;
            if (info->ptMinTrackSize.x < width)
                info->ptMinTrackSize.x = width;
            if (info->ptMinTrackSize.y < height)
                info->ptMinTrackSize.y = height;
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

void WindowFrame_SetMinSize(int width, int height) {
    g_frame.minWidth = width;
    g_frame.minHeight = height;
    if (g_frame.window == NULL)
        return;
    // A smaller window grows now
    RECT frame, inside;
    GetWindowRect(g_frame.window, &frame);
    GetClientRect(g_frame.window, &inside);
    UINT dpi = GetDpiForWindow(g_frame.window);
    int minWidth = MulDiv(width, dpi, 96), minHeight = MulDiv(height, dpi, 96);
    if (!IsZoomed(g_frame.window) && !IsIconic(g_frame.window) && (inside.right < minWidth || inside.bottom < minHeight)) {
        SetWindowPos(g_frame.window, NULL, 0, 0, frame.right - frame.left + (inside.right < minWidth ? minWidth - inside.right : 0),
            frame.bottom - frame.top + (inside.bottom < minHeight ? minHeight - inside.bottom : 0), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void WindowFrame_SetTitleBar(int height, const WindowFrame_Rect* controls, int count, WindowFrame_Rect maximize) {
    g_frame.titleHeight = height;
    g_frame.controlCount = count < WINDOWFRAME_MAX_CONTROLS ? count : WINDOWFRAME_MAX_CONTROLS;
    for (int i = 0; i < g_frame.controlCount; i++)
        g_frame.controls[i] = controls[i];
    g_frame.maximize = maximize;
}

void WindowFrame_SetRedraw(WindowFrame_Redraw redraw) {
    g_frame.redraw = redraw;
}

bool WindowFrame_SimulateResize(int width, int height, int frames) {
    if (g_frame.window == NULL)
        return false;
    RECT frame, inside;
    GetWindowRect(g_frame.window, &frame);
    GetClientRect(g_frame.window, &inside);
    SendMessageW(g_frame.window, WM_ENTERSIZEMOVE, 0, 0);
    SetWindowPos(g_frame.window, NULL, 0, 0, frame.right - frame.left + width - inside.right, frame.bottom - frame.top + height - inside.bottom,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    for (int i = 0; i < frames; i++)
        SendMessageW(g_frame.window, WM_TIMER, REDRAW_TIMER, 0);
    SendMessageW(g_frame.window, WM_EXITSIZEMOVE, 0, 0);
    return true;
}

bool WindowFrame_GetPlacement(WindowFrame_Rect* normal, bool* maximized) {
    WINDOWPLACEMENT placement = { sizeof(placement) };
    if (g_frame.window == NULL || IsIconic(g_frame.window) || !GetWindowPlacement(g_frame.window, &placement))
        return false;
    RECT rect = placement.rcNormalPosition;
    *normal = (WindowFrame_Rect) { rect.left, rect.top, rect.right, rect.bottom };
    *maximized = IsZoomed(g_frame.window);
    return true;
}

bool WindowFrame_SetPlacement(WindowFrame_Rect normal) {
    WINDOWPLACEMENT placement = { sizeof(placement) };
    if (g_frame.window == NULL || !GetWindowPlacement(g_frame.window, &placement))
        return false;
    // The title bar must be in a monitor, to be able to move it
    RECT title = { normal.left, normal.top, normal.right, normal.top + 32 };
    if (MonitorFromRect(&title, MONITOR_DEFAULTTONULL) == NULL)
        return false;
    placement.rcNormalPosition = (RECT) { normal.left, normal.top, normal.right, normal.bottom };
    placement.showCmd = SW_HIDE;
    return SetWindowPlacement(g_frame.window, &placement) != 0;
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

void WindowFrame_SetMinSize(int width, int height) { (void)width; (void)height; }
void WindowFrame_SetRedraw(WindowFrame_Redraw redraw) { (void)redraw; }
bool WindowFrame_SimulateResize(int width, int height, int frames) { (void)width; (void)height; (void)frames; return false; }
bool WindowFrame_GetPlacement(WindowFrame_Rect* normal, bool* maximized) { (void)normal; (void)maximized; return false; }
bool WindowFrame_SetPlacement(WindowFrame_Rect normal) { (void)normal; return false; }
bool WindowFrame_IsMaximizeHovered(void) { return false; }
bool WindowFrame_IsMaximizePressed(void) { return false; }
bool WindowFrame_IsMaximized(void) { return false; }
void WindowFrame_ToggleMaximize(void) { }
void WindowFrame_Minimize(void) { }
void WindowFrame_Close(void) { }

#endif
