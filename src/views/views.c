#include <stdbool.h>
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

static bool g_sceneOnly;

void Views_SetSceneOnly(bool sceneOnly) {
    g_sceneOnly = sceneOnly;
}

bool Views_IsSceneOnly(void) {
    return g_sceneOnly;
}

static float g_bottomInset;

void Views_SetBottomInset(float height) {
    g_bottomInset = height;
}

float Views_BottomInset(void) {
    return g_bottomInset;
}

void Views_Draw(Rectangle area) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            g_views[i]->draw(area);
            return;
        }
    }
}

void Views_Toolbar(void) {
    for (int i = 0; i < VIEW_COUNT; i++) {
        if (g_views[i]->isOpen()) {
            if (g_views[i]->toolbar != NULL && (g_views[i]->hasToolbar == NULL || g_views[i]->hasToolbar())) {
                Toolbar_Separator();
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
