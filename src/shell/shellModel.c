#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>
#include "app/gameDB.h"
#include "render/sceneBuffer.h"
#include "views/auth/authView.h"
#include "views/mapinfo/mapinfoView.h"
#include "views/views.h"
#include "shell/shellModel.h"

typedef struct {
    uint32_t            count;
    uint32_t            capacity;
    ShellModel_Item*    items;
} List;

static struct {
    char        path[1024]; // Of the map read
    uint32_t    version;
    char        name[128];
    char        area[64];
    List        cutscenes;
    List        characters;
} g_model;

static ShellModel_Item* Add(List* list, uint32_t index) {
    if (list->count == list->capacity) {
        uint32_t capacity = list->capacity > 0 ? list->capacity * 2 : 32;
        ShellModel_Item* items = realloc(list->items, capacity * sizeof(ShellModel_Item));
        if (items == NULL)
            return NULL;
        list->items = items;
        list->capacity = capacity;
    }
    ShellModel_Item* item = &list->items[list->count++];
    *item = (ShellModel_Item) { .index = index };
    return item;
}

// The names of the characters of a cutscene, each one once
static void CutsceneCharacters(const char* ids, char* out, size_t size) {
    size_t length = 0;
    out[0] = '\0';
    char copy[MAPSCENE_LABEL_SIZE];
    snprintf(copy, sizeof(copy), "%s", ids);
    for (char* id = strtok(copy, " "); id != NULL; id = strtok(NULL, " ")) {
        const char* name = GameDB_CharacterName(id);
        if (name == NULL || strstr(out, name) != NULL || length >= size)
            continue;
        length += snprintf(out + length, size - length, "%s%s", length > 0 ? ", " : "", name);
    }
}

// Numbered from 1 in the order of the list: the numbers of the game (index of the SCEX chunk, slot where the program
// loads the sequence) leave gaps, e.g. the slots 9 to 16 of JHW0
static void ReadCutscenes(const MapScene* scene) {
    uint32_t count = MAPINFOView_CutsceneCount();
    uint32_t number = 0;
    for (uint32_t i = 0; i < count; i++) {
        bool chunk = i < scene->file.cutsceneCount;
        if (chunk ? !scene->cutscenes[i].valid : !scene->sequenceFound[i - scene->file.cutsceneCount])
            continue;
        ShellModel_Item* item = Add(&g_model.cutscenes, i);
        if (item == NULL)
            return;
        snprintf(item->title, sizeof(item->title), "Cutscene %u", ++number);
        if (chunk) {
            const MapCutscene* cutscene = &scene->cutscenes[i];
            uint32_t seconds = cutscene->duration / 30;
            CutsceneCharacters(cutscene->ids, item->detail, sizeof(item->detail));
            snprintf(item->note, sizeof(item->note), "%u:%02u", seconds / 60, seconds % 60);
        }
        else {
            // "loaded <slot>  <name> of <folder>..."
            const char* text = MAPINFOView_CutsceneText(i);
            char* name;
            long slot = strtol(text + strlen("loaded"), &name, 10);
            while (*name == ' ')
                name++;
            snprintf(item->detail, sizeof(item->detail), "%s", name);
            snprintf(item->note, sizeof(item->note), "slot %ld", slot);
        }
        if (item->detail[0] == '\0')
            snprintf(item->detail, sizeof(item->detail), "No characters");
    }
}

static void ReadCharacters(const MapScene* scene) {
    for (uint32_t i = 0; i < scene->characterCount; i++) {
        const MapCharacter* character = &scene->characters[i];
        // The persons: the camera to look at them would be inside the biggest objects
        if (!character->shown || character->model < 0 || !character->info.human)
            continue;
        ShellModel_Item* item = Add(&g_model.characters, i);
        if (item == NULL)
            return;
        const char* name = GameDB_CharacterName(character->info.id);
        const char* place = GameDB_CharacterPlace(character->info.id);
        snprintf(item->title, sizeof(item->title), "%s", name != NULL ? name : character->info.id);
        snprintf(item->detail, sizeof(item->detail), "%s", place != NULL ? place : "Unknown place");
        snprintf(item->note, sizeof(item->note), "%s", character->info.id);
    }
}

bool ShellModel_Update(void) {
    MapScene* scene = MAPINFOView_Scene();
    const char* path = MapScene_Path(scene);
    if (path == NULL) {
        g_model.path[0] = '\0';
        return false;
    }
    if (strcmp(path, g_model.path) == 0)
        return true;
    snprintf(g_model.path, sizeof(g_model.path), "%s", path);
    g_model.version++;
    g_model.cutscenes.count = g_model.characters.count = 0;
    const GameDB_Map* map = GameDB_MapOfFile(path);
    const char* folder = GetFileName(GetDirectoryPath(path));
    snprintf(g_model.name, sizeof(g_model.name), "%s", map != NULL && map->name[0] != '\0' ? map->name : folder);
    snprintf(g_model.area, sizeof(g_model.area), "%s", map != NULL && strcmp(map->area, g_model.name) != 0 ? map->area : "");
    ReadCutscenes(scene);
    ReadCharacters(scene);
    return true;
}

uint32_t ShellModel_Version(void) {
    return g_model.version;
}

const char* ShellModel_MapName(void) {
    return g_model.name;
}

const char* ShellModel_MapArea(void) {
    return g_model.area;
}

const ShellModel_Item* ShellModel_Cutscenes(uint32_t* count) {
    *count = g_model.cutscenes.count;
    return g_model.cutscenes.items;
}

const ShellModel_Item* ShellModel_Characters(uint32_t* count) {
    *count = g_model.characters.count;
    return g_model.characters.items;
}

int ShellModel_PlayingCutscene(void) {
    return MAPINFOView_PlayingCutscene();
}

bool ShellModel_PlayCutscene(uint32_t index) {
    if (!MAPINFOView_PlayCutsceneAt(index))
        return false;
    AUTHView_SetCutsceneCamera(true);
    AUTHView_SetPlaying(true);
    return true;
}

static const View* OpenView(void) {
    uint32_t count;
    const View* const* views = Views_List(&count);
    for (uint32_t i = 0; i < count; i++) {
        if (views[i]->isOpen())
            return views[i];
    }
    return NULL;
}

const void* ShellModel_OpenView(void) {
    return OpenView();
}

bool ShellModel_IsScene(void) {
    return Views_IsScene();
}

bool ShellModel_HasSound(void) {
    return Views_HasSound();
}

bool ShellModel_HasList(void) {
    return Views_HasList();
}

bool ShellModel_ShowsMap(void) {
    const View* open = OpenView();
    return open == &MAPINFOView_View || open == &AUTHView_View;
}

bool ShellModel_IsCutscene(void) {
    return AUTHView_IsOpen();
}

bool ShellModel_Playback(ShellModel_Position* position) {
    ViewPlayback playback;
    if (!Views_Playback(&playback))
        return false;
    position->frame = playback.frame;
    position->duration = playback.duration;
    position->rate = playback.rate;
    position->playing = playback.playing;
    position->seekable = playback.seekable;
    const View* open = OpenView();
    position->timeline = open != NULL && open->timeline != NULL;
    return true;
}

void ShellModel_Seek(uint32_t frame, bool seeking) {
    Views_Seek(frame, seeking);
}

bool ShellModel_Status(char* file, size_t fileSize, char* info, size_t infoSize) {
    ViewStatus status;
    if (!Views_Status(&status))
        return false;
    snprintf(file, fileSize, "%s", GetFileName(status.file));
    snprintf(info, infoSize, "%s", status.info);
    return true;
}

void ShellModel_DrawList(float x, float y, float width, float height) {
    Views_DrawList((Rectangle) { x, y, width, height });
}

float ShellModel_DrawTimeline(float x, float y, float width, float height, float* timeWidth) {
    Rectangle time = Views_DrawTimeline((Rectangle) { x, y, width, height });
    *timeWidth = time.width;
    return time.x;
}

bool ShellModel_DrawView(const ShellModel_Insets* insets) {
    bool scene = ShellModel_IsScene();
    Rectangle area = { 0.0f, 0.0f, (float)GetScreenWidth(), (float)GetScreenHeight() };
    if (!scene) {
        const float margin = 12.0f;
        area = (Rectangle) { floorf(margin + insets->left), insets->title + 4.0f, floorf(area.width - insets->left - insets->right - 2.0f * margin),
            floorf(area.height - insets->title - 4.0f - insets->bottom - margin) };
    }
    Views_SetBottomInset(scene ? insets->bottom : 0.0f);
    Views_SetSideInsets(scene ? insets->left : 0.0f, scene ? insets->sceneRight : 0.0f);
    // Under the title, and between the panels shown, centered in the window: a panel doesn't move what is fitted
    const float gap = 8.0f;
    float top = fmaxf(insets->title, insets->bottom) + gap, side = fmaxf(insets->left, insets->right) + gap;
    Views_SetFreeArea((Rectangle) { side, top, area.width - 2.0f * side, area.height - 2.0f * top });
    if (OpenView() == NULL)
        return false;
    SceneBuffer_Begin((Color) { 28, 28, 28, 255 }); // The background of the window
    // The others in a panel like those around it
    if (!scene && area.width > 0.0f && area.height > 0.0f) {
        const float padding = 12.0f;
        Views_DrawPanel(area);
        area = (Rectangle) { area.x + padding, area.y + padding, area.width - 2.0f * padding, area.height - 2.0f * padding };
    }
    Views_Draw(area);
    SceneBuffer_End();
    return true;
}

void ShellModel_LookAtCharacter(uint32_t index) {
    MapScene* scene = MAPINFOView_Scene();
    if (scene == NULL || index >= scene->characterCount)
        return;
    // From its front (the angle 0 looks at -z), at the height of its eyes
    const CHRT_Character* character = &scene->characters[index].info;
    Vector3 target = { character->position[0], character->position[1] + 1.2f, character->position[2] };
    float angle = character->angle[1] * DEG2RAD;
    Vector3 position = { target.x - sinf(angle) * 3.0f, target.y + 0.5f, target.z - cosf(angle) * 3.0f };
    AUTHView_Close();
    MAPINFOView_Look(position, target);
}
