#include "app/appActions.h"
#include "app/dialog.h"
#include "app/filenameDB.h"
#include "app/gameInstall.h"
#include "app/settings.h"
#include "app/tadBatch.h"
#include "core/hashTable.h"
#include "core/log.h"
#include "views/imageView.h"
#include "views/motnView.h"
#include "views/mt5View.h"
#include "views/program/programView.h"
#include "views/views.h"

static HashTable g_filenameDB;
static bool g_gameNotFound;

// The game of a folder given by the user. Returns false if it has none
static bool OpenGame(const char* folder) {
    char content[GAMEINSTALL_PATH_SIZE];
    return GameInstall_Resolve(folder, content, sizeof(content)) && GameInstall_Open(content, g_filenameDB);
}

void AppActions_Init(const char* folder, bool search) {
    g_filenameDB = FilenameDB_Load();
    if (folder != NULL) {
        if (!OpenGame(folder))
            Log_Error("No files of Shenmue I in %s\n", folder);
        return;
    }
    if (!search)
        return;
    char content[GAMEINSTALL_PATH_SIZE];
    const char* saved = Settings_Get(SETTINGS_GAME);
    if (saved != NULL && OpenGame(saved))
        return;
    if (GameInstall_FindSteam(content, sizeof(content)))
        GameInstall_Open(content, g_filenameDB);
}

void AppActions_ChooseGame(void) {
    char folder[DIALOG_PATH_SIZE];
    if (Dialog_PickFolder(folder, NULL) != DIALOG_OK)
        return;
    Views_CloseAll();
    g_gameNotFound = !OpenGame(folder);
    if (!g_gameNotFound)
        Settings_Set(SETTINGS_GAME, GameInstall_Folder());
}

bool AppActions_IsGameNotFound(void) {
    return g_gameNotFound;
}

void AppActions_ExtractTAD(void) {
    TADBatch_Dialog(g_filenameDB);
}

// The image, the model or the model with its motions of the open view
const char* AppActions_ExportName(void) {
    if (ProgramView_CanExport())
        return "Export the listing of the program (text)";
    if (MT5View_IsOpen())
        return "Export the model (glTF or OBJ)";
    if (MOTNView_CanExport())
        return "Export the model with the motions (glTF)";
    return ImageView_IsOpen() ? "Export the image" : NULL;
}

void AppActions_Export(void) {
    if (ProgramView_CanExport())
        ProgramView_ExportDialog();
    else if (MT5View_IsOpen())
        MT5View_ExportDialog();
    else if (MOTNView_CanExport())
        MOTNView_ExportDialog();
    else if (ImageView_IsOpen())
        ImageView_ExportDialog();
}
