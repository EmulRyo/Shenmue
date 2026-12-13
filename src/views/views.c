#include <stdbool.h>
#include <math.h>
#include <raylib.h>
#include "views/auth/authView.h"
#include "views/chrtView.h"
#include "views/fonView.h"
#include "views/imageView.h"
#include "views/mapinfo/mapinfoView.h"
#include "views/motnView.h"
#include "views/mt5View.h"
#include "views/program/programView.h"
#include "views/sndView.h"
#include "views/xwmView.h"
#include "views/views.h"
#include "app/gameDB.h"
#include "ui/input.h"
#include "ui/toolbar.h"

// In the order in which they are shown, the views that keep others open before them
static const View* const g_views[] = {
    &ImageView_View,
    &MT5View_View,
    &XWMView_View,
    &SNDView_View,
    &AUTHView_View,
    &CHRTView_View,
    &ProgramView_View,
    &MAPINFOView_View,
    &MOTNView_View,
    &FONView_View,
};

#define VIEW_COUNT ((int)(sizeof(g_views) / sizeof(g_views[0])))

const View* const* Views_List(uint32_t* count) {
    *count = VIEW_COUNT;
    return g_views;
}

void Views_CloseOthers(const View* view) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i] != view && !(view != NULL && view->keepsOpen != NULL && view->keepsOpen(g_views[i])))
            g_views[i]->close();
    }
}

void Views_CloseAll(void) {
    Views_CloseOthers(NULL);
}

static float g_bottomInset;

void Views_SetBottomInset(float height) {
    g_bottomInset = height;
}

float Views_BottomInset(void) {
    return g_bottomInset;
}

static float g_leftInset, g_rightInset;

void Views_SetSideInsets(float left, float right) {
    g_leftInset = left;
    g_rightInset = right;
}

float Views_LeftInset(void) {
    return g_leftInset;
}

float Views_RightInset(void) {
    return g_rightInset;
}

static const View* OpenView(void) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen())
            return g_views[i];
    }
    return NULL;
}

void Views_DrawList(Rectangle area) {
    const View* view = OpenView();
    if (view != NULL && view->list != NULL)
        view->list(area);
}

bool Views_IsScene(void) {
    const View* view = OpenView();
    return view != NULL && view->scene;
}

bool Views_HasSound(void) {
    const View* view = OpenView();
    return view != NULL && view->sound;
}

bool Views_HasList(void) {
    const View* view = OpenView();
    return view != NULL && view->list != NULL && (view->hasList == NULL || view->hasList());
}

bool Views_Playback(ViewPlayback* playback) {
    const View* view = OpenView();
    return view != NULL && view->playback != NULL && view->playback(playback);
}

void Views_Seek(uint32_t frame, bool seeking) {
    const View* view = OpenView();
    if (view != NULL && view->seek != NULL)
        view->seek(frame, seeking);
}

Rectangle Views_DrawTimeline(Rectangle area) {
    const View* view = OpenView();
    if (view == NULL || view->timeline == NULL)
        return (Rectangle) { 0 };
    return view->timeline(area);
}

void Views_DrawPanel(Rectangle area) {
    // As the panels of the new interface without glass: solid, with a light edge
    const float radius = 14.0f;
    float roundness = 2.0f * radius / fmaxf(fminf(area.width, area.height), 1.0f);
    DrawRectangleRounded(area, roundness, 12, (Color) { 27, 29, 32, 255 });
    DrawRectangleRoundedLinesEx(area, roundness, 12, 1.0f, (Color) { 255, 255, 255, 34 });
}

#define SCROLL_BAR      VIEWS_SCROLL_BAR
#define SCROLL_THUMB    24.0f   // Length of their thumb, at least
#define SCROLL_WHEEL    20.0f   // Pixels of a step of the wheel

// The scroll panel whose bar is dragged, and where the thumb was grabbed
static struct {
    const Vector2*  scroll;
    bool            horizontal;
    float           grab;
} g_scrollDrag;

// One bar, along the axis of x or of y: its thumb follows a drag, or jumps to a click on the bar. offset: the scroll on that
// axis (<= 0), up to range
static void ScrollBar(Rectangle bar, bool horizontal, float* offset, float range, float seen, float whole, const Vector2* scroll) {
    float length = horizontal ? bar.width : bar.height;
    float thumbLength = fmaxf(length * seen / whole, fminf(SCROLL_THUMB, length));
    float start = horizontal ? bar.x : bar.y;
    float thumbStart = start + (range > 0.0f ? -*offset / range : 0.0f) * (length - thumbLength);
    Vector2 mouse = GetMousePosition();
    float at = horizontal ? mouse.x : mouse.y;
    bool hovered = !Input_IsMouseTaken() && CheckCollisionPointRec(mouse, bar);
    if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        g_scrollDrag.scroll = scroll;
        g_scrollDrag.horizontal = horizontal;
        g_scrollDrag.grab = at >= thumbStart && at < thumbStart + thumbLength ? at - thumbStart : thumbLength * 0.5f;
    }
    bool dragged = g_scrollDrag.scroll == scroll && g_scrollDrag.horizontal == horizontal;
    if (dragged && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && length > thumbLength) {
        float t = fminf(fmaxf((at - g_scrollDrag.grab - start) / (length - thumbLength), 0.0f), 1.0f);
        *offset = -t * range;
        thumbStart = start + t * (length - thumbLength);
    }
    else if (dragged)
        g_scrollDrag.scroll = NULL;
    Rectangle thumb = horizontal ? (Rectangle) { thumbStart, bar.y + 2.0f, thumbLength, bar.height - 4.0f } :
        (Rectangle) { bar.x + 2.0f, thumbStart, bar.width - 4.0f, thumbLength };
    DrawRectangleRounded(thumb, 1.0f, 6, (Color) { 255, 255, 255, (unsigned char)(hovered || dragged ? 70 : 40) });
}

void Views_ScrollPanel(Rectangle area, Rectangle content, Vector2* scroll, Rectangle* view) {
    // The bars take room from the view: one can make the other needed
    bool vertical = content.height > area.height;
    bool horizontal = content.width > area.width - (vertical ? SCROLL_BAR : 0.0f);
    vertical = content.height > area.height - (horizontal ? SCROLL_BAR : 0.0f);
    *view = (Rectangle) { area.x, area.y, area.width - (vertical ? SCROLL_BAR : 0.0f), area.height - (horizontal ? SCROLL_BAR : 0.0f) };
    float rangeX = fmaxf(content.width - view->width, 0.0f), rangeY = fmaxf(content.height - view->height, 0.0f);
    // The wheel, sideways with Shift or when it can only move that way
    if (!Input_IsMouseTaken() && CheckCollisionPointRec(GetMousePosition(), area)) {
        float wheel = GetMouseWheelMove() * SCROLL_WHEEL;
        if (horizontal && (!vertical || IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)))
            scroll->x += wheel;
        else
            scroll->y += wheel;
    }
    scroll->x = fminf(fmaxf(scroll->x, -rangeX), 0.0f);
    scroll->y = fminf(fmaxf(scroll->y, -rangeY), 0.0f);
    if (vertical)
        ScrollBar((Rectangle) { area.x + area.width - SCROLL_BAR, area.y, SCROLL_BAR, view->height }, false, &scroll->y, rangeY,
            view->height, content.height, scroll);
    if (horizontal)
        ScrollBar((Rectangle) { area.x, area.y + area.height - SCROLL_BAR, view->width, SCROLL_BAR }, true, &scroll->x, rangeX,
            view->width, content.width, scroll);
}

static Rectangle g_freeArea;
static bool g_hasFreeArea;

void Views_SetFreeArea(Rectangle area) {
    g_freeArea = area;
    g_hasFreeArea = true;
}

Rectangle Views_FreeArea(Rectangle area) {
    if (!g_hasFreeArea || g_freeArea.width < 1.0f || g_freeArea.height < 1.0f)
        return area;
    return g_freeArea;
}

void Views_Draw(Rectangle area) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            g_views[i]->draw(area);
            return;
        }
    }
}

void Views_BindSettings(void) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->settings != NULL)
            g_views[i]->settings();
    }
}

void Views_Toolbar(void) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            if (g_views[i]->toolbar != NULL && (g_views[i]->hasToolbar == NULL || g_views[i]->hasToolbar())) {
                g_views[i]->toolbar();
            }
            return;
        }
    }
}

bool Views_Look(Vector3 position, Vector3 target) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            if (g_views[i]->look == NULL)
                return false;
            g_views[i]->look(position, target);
            return true;
        }
    }
    return false;
}

bool Views_Status(ViewStatus* status) {
    *status = (ViewStatus) { 0 };
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            g_views[i]->status(status);
            return true;
        }
    }
    return false;
}

void Views_CharacterProperties(Properties* properties, const char* id) {
    const char* name = GameDB_CharacterName(id);
    const char* place = GameDB_CharacterPlace(id);
    if (name != NULL)
        Properties_Text(properties, "Name", name);
    if (place != NULL)
        Properties_Text(properties, "Location", place);
}
