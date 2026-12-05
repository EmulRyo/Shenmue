#include <stdio.h>
#include <string.h>
#include <raylib.h>
#include "app/style.h"
#include "core/frameTime.h"
#include "shell/shellUi.h"
#include "ui/tooltip.h"

#define TOOLTIP_TIME 0.4f // Seconds over a control before its tooltip is shown

typedef struct {
    char        text[1024];
    Rectangle   bounds;     // Of the control under the mouse in this frame, empty if none
    Rectangle   previous;   // In the previous frame
    float       time;       // Since the mouse is over the control
} Tooltip_State;

static Tooltip_State g_tooltip;

void Tooltip_Set(Rectangle bounds, const char* text) {
    g_tooltip.bounds = bounds;
    snprintf(g_tooltip.text, sizeof(g_tooltip.text), "%s", text);
}

// The text without its first (start) or last characters, with "..." in their place
static void Cut(char* fitted, size_t size, const char* text, size_t length, size_t cut, bool start) {
    if (start)
        snprintf(fitted, size, "...%s", text + cut);
    else
        snprintf(fitted, size, "%.*s...", (int)(length - cut), text);
}

const char* Tooltip_Fit(Rectangle bounds, const char* text, float width, bool start) {
    static char fitted[1024];
    Font font = Style_Font();
    snprintf(fitted, sizeof(fitted), "%s", text);
    size_t length = strlen(fitted);
    if (MeasureTextEx(font, fitted, STYLE_FONT_SIZE, 0.0f).x <= width)
        return fitted;
    // The fewest characters cut that fit, searched by halves: the measure of a text is slow
    size_t low = 1, high = length;
    while (low < high) {
        size_t cut = (low + high) / 2;
        Cut(fitted, sizeof(fitted), text, length, cut, start);
        if (MeasureTextEx(font, fitted, STYLE_FONT_SIZE, 0.0f).x <= width)
            high = cut;
        else
            low = cut + 1;
    }
    Cut(fitted, sizeof(fitted), text, length, low, start);
    if (CheckCollisionPointRec(GetMousePosition(), bounds))
        Tooltip_Set(bounds, text);
    return fitted;
}

void Tooltip_Draw(void) {
    Rectangle bounds = g_tooltip.bounds;
    bool same = bounds.width > 0.0f && bounds.x == g_tooltip.previous.x && bounds.y == g_tooltip.previous.y;
    g_tooltip.time = same ? g_tooltip.time + FrameTime_Get() : 0.0f;
    g_tooltip.previous = bounds;
    g_tooltip.bounds = (Rectangle) { 0 };
    if (bounds.width > 0.0f && g_tooltip.time >= TOOLTIP_TIME && !IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        ShellUi_Tooltip(bounds, g_tooltip.text);
}
