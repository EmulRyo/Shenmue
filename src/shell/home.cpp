#include <cmath>
#include <cstdio>
#include <cstring>
#include <raylib.h>
#include <rlgl.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "shell/home.h"
#include "shell/shell.h"
#include "shell/widgets.h"

// The headers of the application are C
extern "C" {
#include "app/appActions.h"
#include "app/fileOpen.h"
#include "app/gameDB.h"
#include "app/gameInstall.h"
#include "app/headless.h"
#include "app/pictureFile.h"
#include "app/thumbnails.h"
#include "core/fileSystem.h"
#include "core/thread.h"
#include "formats/archive/afs.h"
#include "formats/texture/spr.h"
#include "game/catalog.h"
#include "ui/input.h"
#include "views/mt5View.h"
#include "views/views.h"
#include "shell/shellModel.h"
// Of views/mapinfo/mapinfoView.h, whose headers aren't C++
bool MAPINFOView_IsOpen(void);
bool MAPINFOView_PlayCutscene(const char* name, const char* folder);
}
#include <cstdlib>

using Ui::S;

static const float MARGIN = 12.0f;
static const float DETAILS_WIDTH = 340.0f;
static const float BAR_HEIGHT = 34.0f;      // Of the tabs and of the filter
static const float CARD_WIDTH = 180.0f;     // At least
static const float CARD_GAP = 14.0f;
static const float CARD_TEXT = 50.0f;       // Under the image
static const float HEADER_HEIGHT = 38.0f;
static const float ROW_HEIGHT = 44.0f;
static const float TAB_WIDTH = 116.0f;
static const float FILTER_MIN_WIDTH = 180.0f;   // Narrower, the filter goes under the tabs

// The tabs, in their order
static const struct {
    CatalogKind kind;
    const char* name;
    const char* command;    // For the headless mode
    const char* glyph;
    bool        cards;      // A grid of cards, not a list
    bool        collapsed;  // Its groups start collapsed
    const char* empty;      // Without items
    const char* select;     // In the details panel without a selected item
} g_tabs[] = {
    { CATALOG_MAPS,       "Maps",           "maps",       GLYPH_MAP,        true,  false, "No map in the game folder",
      "Select a map to see it here" },
    { CATALOG_CHARACTERS, "Characters",     "characters", GLYPH_CHARACTERS, true,  false, "No character model in the game folder",
      "Select a character to see it here" },
    { CATALOG_CUTSCENES,  "Cutscenes",      "cutscenes",  GLYPH_CUTSCENE,   true,  false, "No cutscene in the game folder",
      "Select a cutscene to see it here" },
    { CATALOG_SOUNDS,     "Music & sounds", "sounds",     GLYPH_MUSIC,      false, true,  "No music or sound in the game folder",
      "Select a sound to see it here" },
    { CATALOG_FILES,      "Files",          "files",      GLYPH_FILE,       false, true,  "The game folder has no files",
      "Select a file to see it here" },
};

static const int TAB_COUNT = (int)(sizeof(g_tabs) / sizeof(g_tabs[0]));

// A choice of the selector of a tab, which shows only the items of a kind; kind: nullptr for all of them
struct ItemKind {
    const char* kind;
    const char* name;
};

// The kinds of maps (GameDB_Map.kind), the default first
static const ItemKind g_mapKinds[] = {
    { "playable",  "Playable" },
    { "cutscene",  "Cutscenes" },
    { "event",     "Fights and QTE" },
    { "beta",      "Betas" },
    { "test",      "Tests" },
    { "duplicate", "Duplicates" },
    { "unknown",   "Unknown" },
    { nullptr,     "All maps" },
};

// The kinds of cutscenes (GameDB_Cutscene.unused)
static const ItemKind g_cutsceneKinds[] = {
    { "used",      "Used" },
    { "unused",    "Unused" },
    { nullptr,     "All cutscenes" },
};

// The kind of a map, "unknown" for those missing from the table of the maps
static const char* MapKind(const CatalogItem& item) {
    return item.map != nullptr && item.map->kind[0] != '\0' ? item.map->kind : "unknown";
}

static const char* CutsceneKind(const CatalogItem& item) {
    return item.cutscene != nullptr && item.cutscene->unused ? "unused" : "used";
}

// The tabs with a selector of the kind of their items
static const struct Selector {
    CatalogKind     tab;
    const ItemKind* kinds;
    int             count;
    const char*     (*kindOf)(const CatalogItem& item);
    const char*     tooltip;
} g_selectors[] = {
    { CATALOG_MAPS, g_mapKinds, (int)(sizeof(g_mapKinds) / sizeof(g_mapKinds[0])), MapKind,
      "The kind of maps shown: those walked through in the game, or those only of cutscenes, fights, betas..." },
    { CATALOG_CUTSCENES, g_cutsceneKinds, (int)(sizeof(g_cutsceneKinds) / sizeof(g_cutsceneKinds[0])), CutsceneKind,
      "The cutscenes shown: those that the game plays, or those that are in its files but that it never plays" },
};
static const int MAX_ITEM_KINDS = 16;
static const float ITEM_KIND_WIDTH = 160.0f;

// The selector of a tab, nullptr if it has none
static const Selector* SelectorOf(int tab) {
    for (const Selector& selector : g_selectors) {
        if (selector.tab == g_tabs[tab].kind)
            return &selector;
    }
    return nullptr;
}

// Of the images of the cards until they have their own, by group
static const ImVec4 g_tints[] = {
    ImVec4(0.30f, 0.45f, 0.52f, 1.0f), ImVec4(0.52f, 0.38f, 0.30f, 1.0f), ImVec4(0.34f, 0.48f, 0.36f, 1.0f),
    ImVec4(0.46f, 0.34f, 0.50f, 1.0f), ImVec4(0.50f, 0.46f, 0.30f, 1.0f), ImVec4(0.30f, 0.36f, 0.54f, 1.0f),
};

// A line of the list: the header of a group, or a row of cards or of items
struct Line {
    float       y, height;
    int         group;      // Index in the groups of the kind
    int         first, count; // Of the visible items, for a row; -1 for a header
};

static struct {
    int         tab;
    char        filter[64];
    int         itemKind[TAB_COUNT];    // Of the items shown, in the kinds of the selector of the tab
    int64_t     selected[TAB_COUNT];    // Index of the item in its kind, -1 if none
    int         scene[TAB_COUNT];       // Of the selected map, character or cutscene: 0 to CATALOG_SCENES - 1
    char        root[1024];             // Folder of the catalog
    bool        reveal;                 // Scroll the list to the selected item
    bool        open;                   // Open the selected item at the next frame (the headless mode)
    char        loading[200];           // Shown over the window in the frame before the file is loaded
    ImGuiStorage collapsed;             // By kind and group: 1 collapsed, 2 expanded, 0 as the tab starts
    // The entries of the selected archive (CatalogItem.archive), read when it is selected
    const CatalogItem* archive;
    char*       entries;                // count names of AFS_NAME_SIZE characters
    uint32_t    entryCount;
    int64_t     entry;                  // The selected one, -1 if none
    bool        revealEntry;
    // What Home_Open opens
    struct {
        int     tab;
        int64_t index;
        int     scene;
        char    entry[AFS_NAME_SIZE];
    } pending;
} g_home = { 0, "", { 0, 0, 0, 0, 0 }, { -1, -1, -1, -1, -1 }, { 0, 0, 0, 0, 0 } };

static ImVector<int> g_visible;         // Items of the kind that match the filter
static ImVector<Line> g_lines;

// The catalog is built in a thread: listing the files of a folder on disk takes about a second
static Thread g_builder;
static AtomicInt g_built;               // 1 when the thread has ended

static void Build(void* root) {
    Catalog_Build((const char*)root);
    Atomic_Store(&g_built, 1);
}

// Waits for the catalog being built, if any
static void Wait(void) {
    if (g_builder != nullptr) {
        Thread_Join(g_builder);
        g_builder = nullptr;
    }
}

// The catalog of the game folder, rebuilt when it changes. Returns false without game folder. ready: it can be read
static bool UpdateCatalog(bool* ready) {
    if (g_builder != nullptr && Atomic_Load(&g_built) != 0)
        Wait();
    *ready = g_builder == nullptr;
    const char* folder = GameInstall_Folder();
    if (folder == nullptr) {
        if (g_home.root[0] != '\0') {
            Wait();
            Home_Unload();
            Catalog_Free();
            g_home.root[0] = '\0';
            std::free(g_home.entries);
            g_home.entries = nullptr;
            g_home.archive = nullptr;
        }
        return false;
    }
    if (std::strcmp(folder, g_home.root) != 0) {
        Wait();
        Home_Unload();
        std::snprintf(g_home.root, sizeof(g_home.root), "%s", folder);
        for (int i = 0; i < TAB_COUNT; i++) {
            g_home.selected[i] = -1;
            g_home.scene[i] = 0;
        }
        std::free(g_home.entries);
        g_home.entries = nullptr;
        g_home.archive = nullptr;
        g_home.filter[0] = '\0';
        // The databases are loaded on their first use, here and not in the thread
        size_t count;
        GameDB_Maps(&count);
        Atomic_Store(&g_built, 0);
        // The headless mode gives the same images whatever the time taken
        g_builder = Headless_IsActive() ? nullptr : Thread_Create(Build, g_home.root);
        if (g_builder == nullptr)
            Catalog_Build(g_home.root);
        *ready = g_builder == nullptr;
    }
    return true;
}

// The catalog, waiting for it if it is being built. Returns false without game folder
static bool ReadyCatalog(void) {
    bool ready;
    if (!UpdateCatalog(&ready))
        return false;
    Wait();
    return true;
}

void Home_Wait(void) {
    Wait();
}

static ImGuiID GroupKey(int tab, const char* group) {
    return ImHashStr(group, 0, (ImGuiID)tab + 1);
}

static bool IsCollapsed(int tab, const char* group) {
    if (g_home.filter[0] != '\0')
        return false;
    int state = g_home.collapsed.GetInt(GroupKey(tab, group), 0);
    return state == 0 ? g_tabs[tab].collapsed : state == 1;
}

static bool Matches(const CatalogItem& item, const char* filter) {
    return filter[0] == '\0' || ImStristr(item.title, nullptr, filter, nullptr) != nullptr ||
        ImStristr(item.detail, nullptr, filter, nullptr) != nullptr || ImStristr(item.note, nullptr, filter, nullptr) != nullptr ||
        ImStristr(item.group, nullptr, filter, nullptr) != nullptr;
}

static bool IsOfKind(const Selector& selector, const CatalogItem& item, int itemKind) {
    const char* kind = selector.kinds[itemKind].kind;
    return kind == nullptr || std::strcmp(selector.kindOf(item), kind) == 0;
}

// The item is in the list: it matches the filter, and it is of the kind chosen if the tab has a selector
static bool Shown(int tab, const CatalogItem& item, const char* filter) {
    const Selector* selector = SelectorOf(tab);
    return (selector == nullptr || IsOfKind(*selector, item, g_home.itemKind[tab])) && Matches(item, filter);
}

// The kinds whose items are in several scenes, chosen in the details panel
static bool HasScenes(int tab) {
    CatalogKind kind = g_tabs[tab].kind;
    return kind == CATALOG_MAPS || kind == CATALOG_CHARACTERS || kind == CATALOG_CUTSCENES;
}

// The path of the file that the item opens: for a map or a cutscene, the mapinfo.bin of the chosen scene, and for a
// character, the folder of the scene
static const char* ScenePath(int tab, const CatalogItem& item, int scene) {
    return HasScenes(tab) && scene >= 0 && scene < CATALOG_SCENES && item.scenes[scene] != nullptr ? item.scenes[scene] : item.path;
}

static const char* OpenPath(int tab, const CatalogItem& item) {
    return ScenePath(tab, item, g_home.scene[tab]);
}

// The item can be opened: the characters and the cutscenes always, the files if a viewer opens them
static bool CanOpen(int tab, const CatalogItem& item) {
    CatalogKind kind = g_tabs[tab].kind;
    return kind == CATALOG_CHARACTERS || kind == CATALOG_CUTSCENES || item.archive || FileOpen_FormatOfName(OpenPath(tab, item)) != nullptr;
}

// An item of a tab by its index in its kind, nullptr if there is none
static const CatalogItem* ItemAt(int tab, int64_t index) {
    uint32_t count;
    const CatalogItem* items = Catalog_Items(g_tabs[tab].kind, &count);
    return index >= 0 && index < (int64_t)count ? &items[index] : nullptr;
}

static const CatalogItem* SelectedItem(int tab) {
    return ItemAt(tab, g_home.selected[tab]);
}

// Reads the entries of the archive, if the item is one
static void ReadEntries(const CatalogItem* item) {
    if (item == g_home.archive)
        return;
    std::free(g_home.entries);
    g_home.entries = nullptr;
    g_home.entryCount = 0;
    g_home.entry = -1;
    g_home.archive = item;
    if (item != nullptr && item->archive)
        g_home.entries = AFS_ListNames(item->path, &g_home.entryCount);
    // The first one, opened by Enter
    if (g_home.entryCount > 0)
        g_home.entry = 0;
}

static void Select(int tab, int64_t index) {
    g_home.selected[tab] = index;
    const CatalogItem* item = ItemAt(tab, index);
    if (item != nullptr && HasScenes(tab))
        g_home.scene[tab] = ImMax(Catalog_FirstScene(item), 0);
}

// Shows the items of a kind of the selector of the tab, the selected one unselected if it is of another
static void SetItemKind(int tab, int itemKind) {
    const Selector* selector = SelectorOf(tab);
    if (selector == nullptr)
        return;
    g_home.itemKind[tab] = itemKind;
    const CatalogItem* selected = SelectedItem(tab);
    if (selected != nullptr && !IsOfKind(*selector, *selected, itemKind))
        Select(tab, -1);
}

// The lines of the list at the given width: the headers of the groups with items that match the filter, and their rows
static float Layout(int tab, float width, float* cardWidth, int* columns) {
    g_visible.resize(0);
    g_lines.resize(0);
    uint32_t count, groupCount;
    const CatalogItem* items = Catalog_Items(g_tabs[tab].kind, &count);
    const CatalogGroup* groups = Catalog_Groups(g_tabs[tab].kind, &groupCount);
    *columns = g_tabs[tab].cards ? ImMax(1, (int)((width + S(CARD_GAP)) / (S(CARD_WIDTH) + S(CARD_GAP)))) : 1;
    *cardWidth = std::floor((width - S(CARD_GAP) * (*columns - 1)) / *columns);
    float rowHeight = g_tabs[tab].cards ? std::floor(*cardWidth * 9.0f / 16.0f) + S(CARD_TEXT) + S(CARD_GAP) : S(ROW_HEIGHT);
    float y = 0.0f;
    for (uint32_t g = 0; g < groupCount; g++) {
        int start = g_visible.Size;
        for (uint32_t i = groups[g].first; i < groups[g].first + groups[g].count; i++) {
            if (Shown(tab, items[i], g_home.filter))
                g_visible.push_back((int)i);
        }
        int shown = g_visible.Size - start;
        if (shown == 0)
            continue;
        g_lines.push_back({ y, S(HEADER_HEIGHT), (int)g, start, -1 });
        y += S(HEADER_HEIGHT);
        if (IsCollapsed(tab, groups[g].title))
            continue;
        for (int i = 0; i < shown; i += *columns) {
            g_lines.push_back({ y, rowHeight, (int)g, start + i, ImMin(*columns, shown - i) });
            y += rowHeight;
        }
        y += S(6.0f);
    }
    return y;
}

// The image of an item until it has its own: a gradient of the tint of its group, with the icon of its kind
static void Placeholder(ImDrawList* draw, ImVec2 min, ImVec2 max, const char* group, const char* glyph, float rounding, float lift) {
    const ImVec4& tint = g_tints[ImHashStr(group) % (sizeof(g_tints) / sizeof(g_tints[0]))];
    ImVec4 top = Ui::Mix(tint, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 0.08f + 0.06f * lift), bottom = Ui::Mix(tint, ImVec4(0.0f, 0.0f, 0.0f, 1.0f), 0.55f);
    // The gradient with rounded corners: the rectangle of the bottom color, and the top fading over it
    draw->AddRectFilled(min, max, Ui::Color(bottom), rounding);
    int first = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, max, Ui::Color(top), rounding);
    for (int i = first; i < draw->VtxBuffer.Size; i++) {
        ImDrawVert& vertex = draw->VtxBuffer[i];
        float t = ImClamp((vertex.pos.y - min.y) / (max.y - min.y), 0.0f, 1.0f);
        ImU32 alpha = (vertex.col >> IM_COL32_A_SHIFT) & 0xFF;
        vertex.col = (vertex.col & ~IM_COL32_A_MASK) | ((ImU32)(alpha * (1.0f - t)) << IM_COL32_A_SHIFT);
    }
    // None on a card too small (ImGui needs a size of the font above 0)
    float size = ImMin(max.y - min.y, max.x - min.x) * 0.30f / Ui::Scale();
    if (!(size >= 1.0f))
        return;
    Ui::TextCentered(draw, Ui::fontIcons, size, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f),
        Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.30f + 0.10f * lift)), glyph);
}

// The pictures of the items (app/thumbnails.h), loaded when their card is drawn, and the loading screens of the maps

struct Thumb {
    unsigned    texture;        // 0 if not loaded
    int         width, height;
    int         format;         // PixelFormat
    int         state;          // 0 not looked for, 1 loaded, 2 missing (looked for again later: being made)
    double      checked;        // Time of the last look
};

static ImVector<Thumb> g_thumbs[CATALOG_KINDS];
// A loading screen: the name of the place in the middle of a transparent texture.
// Its strokes are one pixel thin: reduced by the GPU (bilinear, or trilinear with mipmaps), some of them are skipped
// or blurred. It is reduced instead by the CPU with a Lanczos filter to the size it is drawn at, in pixels, then
// drawn one texel per pixel; the two sizes last drawn (the cards, the details) are kept.
struct ScreenSize {
    unsigned    texture;
    int         width, height;
    int         used;           // Frame it was last drawn
};
struct Screen {
    uint8_t*    alpha;          // Of the name, its visible pixels (the text is white), allocated with malloc
    ImVec2      size;           // Of the name, in texels
    ScreenSize  sized[2];
};

static ImVector<Screen> g_screenList;           // Loaded, to unload them
static ImGuiStorage g_screens;                  // By name: index in g_screenList + 1, or -1 if it can't be loaded
static int g_loads;                             // Cost of the pictures loaded in this frame
static const int MAX_LOADS = 12;
static const int CONVERT_LOADS = 4;             // Of one that is also converted

static void UnloadPictures(void) {
    for (int k = 0; k < CATALOG_KINDS; k++) {
        for (const Thumb& thumb : g_thumbs[k]) {
            if (thumb.texture != 0)
                rlUnloadTexture(thumb.texture);
        }
        g_thumbs[k].clear();
    }
}

static void UnloadThumbs(void) {
    UnloadPictures();
    for (const Screen& screen : g_screenList) {
        for (const ScreenSize& sized : screen.sized) {
            if (sized.texture != 0)
                rlUnloadTexture(sized.texture);
        }
        std::free(screen.alpha);
    }
    g_screenList.clear();
    g_screens.Clear();
}

void Home_Unload(void) {
    Thumbnails_Stop();
    UnloadThumbs();
}

// The picture of an item, NULL until there is one
static const Thumb* GetThumb(int tab, uint32_t index) {
    CatalogKind kind = g_tabs[tab].kind;
    if (kind != CATALOG_MAPS && kind != CATALOG_CHARACTERS && kind != CATALOG_CUTSCENES)
        return nullptr;
    uint32_t count;
    const CatalogItem* items = Catalog_Items(kind, &count);
    if (index >= count)
        return nullptr;
    ImVector<Thumb>& thumbs = g_thumbs[kind];
    if (thumbs.Size != (int)count) {
        thumbs.resize((int)count);
        std::memset(thumbs.Data, 0, sizeof(Thumb) * count);
    }
    Thumb& thumb = thumbs[(int)index];
    if (thumb.state == 1)
        return &thumb;
    // A few per frame, and those missing again every two seconds, while they are made (always in the headless mode,
    // which makes them before)
    bool headless = Headless_IsActive();
    double now = GetTime();
    if (!headless && (g_loads >= MAX_LOADS || (thumb.state == 2 && now - thumb.checked < 2.0)))
        return nullptr;
    thumb.checked = now;
    thumb.state = 2;
    char path[1200];
    if (!Thumbnails_Path(kind, &items[index], path, sizeof(path)))
        return nullptr;
    if (!FileExists(path)) {
        if (!Thumbnails_Convert(path))
            return nullptr;
        g_loads += CONVERT_LOADS;
    }
    g_loads++;
    Texture2D texture;
    if (!PictureFile_Load(path, &texture))
        return nullptr;
    SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
    thumb = { texture.id, texture.width, texture.height, texture.format, 1, now };
    return &thumb;
}

// The weights of a Lanczos filter of 3 lobes from size texels to count pixels: for each pixel, its first texel and
// its weights (taps of them), normalized
static void LanczosWeights(int size, int count, ImVector<int>* first, ImVector<float>* weights, int* taps) {
    float scale = (float)count / (float)size;
    float support = 3.0f * (scale < 1.0f ? 1.0f / scale : 1.0f);    // Wider when it is reduced
    float step = scale < 1.0f ? scale : 1.0f;
    *taps = (int)std::ceil(support * 2.0f) + 1;
    first->resize(count);
    weights->resize(count * *taps);
    for (int i = 0; i < count; i++) {
        float center = ((float)i + 0.5f) / scale;
        int start = (int)std::floor(center - support);
        (*first)[i] = start;
        float sum = 0.0f;
        for (int t = 0; t < *taps; t++) {
            float x = ((float)(start + t) + 0.5f - center) * step;
            float w = 0.0f;
            if (x == 0.0f)
                w = 1.0f;
            else if (std::fabs(x) < 3.0f) {
                float px = 3.14159265f * x;
                w = 3.0f * std::sin(px) * std::sin(px / 3.0f) / (px * px);
            }
            if (start + t < 0 || start + t >= size)
                w = 0.0f;
            (*weights)[i * *taps + t] = w;
            sum += w;
        }
        for (int t = 0; t < *taps; t++)
            (*weights)[i * *taps + t] /= sum != 0.0f ? sum : 1.0f;
    }
}

// The texture of the name of a loading screen of width x height pixels, made the first time it is asked
static unsigned ScreenTexture(Screen* screen, int width, int height) {
    int frame = ImGui::GetFrameCount();
    ScreenSize* slot = &screen->sized[0];
    for (ScreenSize& sized : screen->sized) {
        if (sized.texture != 0 && sized.width == width && sized.height == height) {
            sized.used = frame;
            return sized.texture;
        }
        if (sized.texture == 0 || sized.used < slot->used)
            slot = &sized;
    }
    // Horizontally, then vertically
    int w = (int)screen->size.x, h = (int)screen->size.y, taps;
    ImVector<int> first;
    ImVector<float> weights;
    ImVector<float> rows;
    rows.resize(width * h);
    LanczosWeights(w, width, &first, &weights, &taps);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < width; x++) {
            float value = 0.0f;
            for (int t = 0; t < taps; t++) {
                int s = first[x] + t;
                if (s >= 0 && s < w)
                    value += weights[x * taps + t] * screen->alpha[y * w + s];
            }
            rows[y * width + x] = value;
        }
    }
    LanczosWeights(h, height, &first, &weights, &taps);
    uint32_t* pixels = (uint32_t*)std::malloc((size_t)width * height * 4);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float value = 0.0f;
            for (int t = 0; t < taps; t++) {
                int s = first[y] + t;
                if (s >= 0 && s < h)
                    value += weights[y * taps + t] * rows[s * width + x];
            }
            uint32_t alpha = (uint32_t)ImClamp(value + 0.5f, 0.0f, 255.0f);
            pixels[y * width + x] = (alpha << 24) | 0x00FFFFFFu;
        }
    }
    if (slot->texture != 0)
        rlUnloadTexture(slot->texture);
    slot->texture = rlLoadTexture(pixels, width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    std::free(pixels);
    slot->width = width;
    slot->height = height;
    slot->used = frame;
    return slot->texture;
}

// A loading screen of the game, in English (sprite/<name>.gz; the .spr files are the Japanese ones), NULL if it can't be
// loaded
static Screen* GetScreen(const char* name) {
    if (name == nullptr || name[0] == '\0')
        return nullptr;
    ImGuiID key = ImHashStr(name);
    int stored = g_screens.GetInt(key, 0);
    if (stored != 0)
        return stored > 0 ? &g_screenList[stored - 1] : nullptr;
    g_screens.SetInt(key, -1);
    const char* root = Catalog_Root();
    if (root == nullptr)
        return nullptr;
    char path[1200];
    SPR_File file;
    std::snprintf(path, sizeof(path), "%s/sprite/%s.gz", root, name);
    if (!SPR_Open(path, &file))
        return nullptr;
    uint16_t width, height;
    uint32_t* pixels = nullptr;
    if (file.count > 0 && SPR_Decode(&file, 0, &width, &height, &pixels)) {
        // The rectangle of the visible pixels (R8G8B8A8, the alpha in the high byte)
        int left = width, top = height, right = -1, bottom = -1;
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                if ((pixels[y * width + x] >> 24) > 16) {
                    left = ImMin(left, x);
                    right = ImMax(right, x);
                    top = ImMin(top, y);
                    bottom = ImMax(bottom, y);
                }
            }
        }
        // The text is white, its alpha 0 or 255, and the transparent pixels are black: only the alpha is kept, the
        // color is white, so that the black doesn't darken the edges when it is filtered
        if (right >= left) {
            left = ImMax(left - 2, 0);
            top = ImMax(top - 2, 0);
            right = ImMin(right + 3, (int)width);
            bottom = ImMin(bottom + 3, (int)height);
            Screen screen = {};
            int w = right - left, h = bottom - top;
            screen.alpha = (uint8_t*)std::malloc((size_t)w * h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    screen.alpha[y * w + x] = (uint8_t)(pixels[(top + y) * width + left + x] >> 24);
            screen.size = ImVec2((float)w, (float)h);
            g_screenList.push_back(screen);
            g_screens.SetInt(key, g_screenList.Size);
        }
        std::free(pixels);
    }
    SPR_Close(&file);
    stored = g_screens.GetInt(key, 0);
    return stored > 0 ? &g_screenList[stored - 1] : nullptr;
}

// The texture coordinates that make the picture cover the box, cut in the middle
static void Cover(const Thumb& thumb, ImVec2 min, ImVec2 max, ImVec2* uvMin, ImVec2* uvMax) {
    float box = (max.x - min.x) / ImMax(max.y - min.y, 1.0f), image = (float)thumb.width / (float)ImMax(thumb.height, 1);
    *uvMin = ImVec2(0.0f, 0.0f);
    *uvMax = ImVec2(1.0f, 1.0f);
    if (image > box) {
        float part = box / image;
        uvMin->x = (1.0f - part) * 0.5f;
        uvMax->x = 1.0f - uvMin->x;
    }
    else {
        float part = image / box;
        uvMin->y = (1.0f - part) * 0.5f;
        uvMax->y = 1.0f - uvMin->y;
    }
}

// The picture of an item over its placeholder, fading in when it is loaded; for a map with a reveal (the picture of the
// panel of details), its loading screen over it, which fades out as reveal goes to 1 (the mouse over it)
static void Picture(ImDrawList* draw, int tab, uint32_t index, const CatalogItem& item, ImVec2 min, ImVec2 max, float rounding,
    float lift, const float* reveal) {
    Placeholder(draw, min, max, item.group, g_tabs[tab].glyph, rounding, lift);
    const Thumb* thumb = GetThumb(tab, index);
    ImGuiID key = ImGui::GetID((void*)(intptr_t)(index * 8 + 3));
    float shown = Ui::Animate(key, thumb != nullptr ? 1.0f : 0.0f, 0.3f);
    if (thumb != nullptr && shown > 0.0f) {
        ImVec2 uvMin, uvMax;
        Cover(*thumb, min, max, &uvMin, &uvMax);
        draw->AddImageRounded((ImTextureID)(intptr_t)thumb->texture, min, max, uvMin, uvMax,
            Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, shown)), rounding);
    }
    // The name of the place of its loading screen (in Japanese over English), in the middle
    const char* screens = g_tabs[tab].kind == CATALOG_MAPS && item.map != nullptr ? item.map->loading : nullptr;
    if (reveal == nullptr || screens == nullptr || screens[0] == '\0')
        return;
    char name[32];
    std::snprintf(name, sizeof(name), "%.*s", (int)std::strcspn(screens, ","), screens);
    Screen* screen = GetScreen(name);
    float alpha = 1.0f - *reveal;
    if (screen == nullptr || alpha <= 0.0f)
        return;
    float width = max.x - min.x, height = max.y - min.y;
    // Almost as wide as the picture, in the middle
    // (in pixels of the screen, one texel per pixel)
    ImVec2 pixel = ImGui::GetIO().DisplayFramebufferScale;
    float scale = ImMin(width * 0.94f / screen->size.x, height * 0.46f / screen->size.y);
    int pixelsWide = ImMax(1, (int)std::round(screen->size.x * scale * pixel.x));
    int pixelsHigh = ImMax(1, (int)std::round(screen->size.y * scale * pixel.y));
    ImVec2 size(pixelsWide / pixel.x, pixelsHigh / pixel.y);
    ImVec2 at(std::round((min.x + (width - size.x) * 0.5f) * pixel.x) / pixel.x,
        std::round((min.y + (height - size.y) * 0.5f) * pixel.y) / pixel.y);
    ImTextureID texture = (ImTextureID)(intptr_t)ScreenTexture(screen, pixelsWide, pixelsHigh);
    // A dark copy under it, around the strokes, keeps the text readable over the bright parts of the picture
    float offset = 1.0f / pixel.x;
    for (int i = 0; i < 4; i++) {
        ImVec2 shift(i == 0 ? -offset : i == 1 ? offset : 0.0f, i == 2 ? -offset : i == 3 ? offset : 0.0f);
        draw->AddImage(texture, ImVec2(at.x + shift.x, at.y + shift.y), ImVec2(at.x + size.x + shift.x, at.y + size.y + shift.y),
            ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.35f * alpha)));
    }
    draw->AddImage(texture, at, ImVec2(at.x + size.x, at.y + size.y), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
        Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.95f * alpha)));
}

// The color of the title of an item: dimmed for a cutscene without dialogue, whose title isn't a line of it
static const ImVec4& TitleColor(const CatalogItem& item) {
    return item.cutscene != nullptr && item.subtitle[0] == '\0' ? Ui::theme.muted : Ui::theme.text;
}

// A card of the grid. Returns true when it is clicked, and sets open when it is double-clicked
static bool Card(const CatalogItem& item, uint32_t index, int tab, ImVec2 size, bool selected, bool* open) {
    bool clicked = ImGui::InvisibleButton("card", size);
    *open = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    ImGuiID key = ImGui::GetItemID();
    float hover = Ui::Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.12f);
    float on = Ui::Animate(key + 1, selected ? 1.0f : 0.0f);
    ImVec2 min = ImGui::GetItemRectMin();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float rounding = S(10.0f);
    ImVec2 imageMax(min.x + size.x, min.y + std::floor(size.x * 9.0f / 16.0f));
    Picture(draw, tab, index, item, min, imageMax, rounding, hover, nullptr);
    if (on > 0.0f)
        draw->AddRect(ImVec2(min.x - S(1.0f), min.y - S(1.0f)), ImVec2(imageMax.x + S(1.0f), imageMax.y + S(1.0f)),
            Ui::Color(Ui::theme.accent, on), rounding + S(1.0f), 0, S(2.0f));
    else if (hover > 0.0f)
        draw->AddRect(min, imageMax, Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.18f * hover)), rounding, 0, 1.0f);
    float y = imageMax.y + S(8.0f);
    Ui::TextCut(draw, Ui::fontBold, 14.0f, ImVec2(min.x + S(2.0f), y), size.x - S(4.0f),
        Ui::Color(Ui::Mix(TitleColor(item), Ui::theme.accent, on)), item.title);
    // The detail (the characters of a cutscene) cut with "..." so that the note (its duration) always shows at the end
    char note[64];
    std::snprintf(note, sizeof(note), "%s%s", item.detail[0] != '\0' && item.note[0] != '\0' ? "  \xC2\xB7  " : "", item.note);
    float room = size.x - S(4.0f);
    float noteWidth = note[0] != '\0' ? Ui::TextSize(Ui::fontText, 12.0f, note).x : 0.0f;
    ImVec2 line(min.x + S(2.0f), y + S(19.0f));
    float detailWidth = ImMin(Ui::TextSize(Ui::fontText, 12.0f, item.detail).x, ImMax(room - noteWidth, 0.0f));
    if (item.detail[0] != '\0')
        Ui::TextCut(draw, Ui::fontText, 12.0f, line, detailWidth, Ui::Color(Ui::theme.muted), item.detail);
    if (note[0] != '\0')
        Ui::TextCut(draw, Ui::fontText, 12.0f, ImVec2(line.x + detailWidth, line.y), room - detailWidth + 1.0f, Ui::Color(Ui::theme.muted), note);
    return clicked;
}

// A row of the list: the files with their format, dimmed if they can't be opened, and the others with their detail and note
static bool ItemRow(const CatalogItem& item, int tab, bool selected, float width, bool* open) {
    const char* format = item.archive ? "" : FileOpen_FormatOfName(item.path);
    bool files = g_tabs[tab].kind == CATALOG_FILES;
    ImVec2 min = ImGui::GetCursorScreenPos();
    if (selected) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(min, ImVec2(min.x + width, min.y + S(ROW_HEIGHT)), Ui::Color(Ui::theme.accent, 0.16f), S(8.0f));
        draw->AddRectFilled(ImVec2(min.x, min.y + S(14.0f)), ImVec2(min.x + S(3.0f), min.y + S(ROW_HEIGHT) - S(14.0f)),
            Ui::Color(Ui::theme.accent), S(1.5f));
    }
    if (format == nullptr)
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);
    const char* detail = !files ? item.detail : format == nullptr ? "No viewer" : format[0] != '\0' ? format : "By its content";
    bool clicked = Ui::Row("row", item.title, detail, files ? "" : item.note, selected, S(ROW_HEIGHT));
    *open = format != nullptr && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (format == nullptr)
        ImGui::PopStyleVar();
    return clicked;
}

// The header of a group: a click collapses or expands it
static void Header(int tab, const CatalogGroup& group, int shown, float width) {
    bool collapsed = IsCollapsed(tab, group.title);
    ImGui::PushID("header");
    bool clicked = ImGui::InvisibleButton("header", ImVec2(width, S(HEADER_HEIGHT)));
    float hover = Ui::Animate(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.10f);
    ImGui::PopID();
    if (clicked && g_home.filter[0] == '\0')
        g_home.collapsed.SetInt(GroupKey(tab, group.title), collapsed ? 2 : 1);
    ImVec2 min = ImGui::GetItemRectMin();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float middle = min.y + S(HEADER_HEIGHT) * 0.5f;
    ImU32 color = Ui::Color(Ui::Mix(Ui::theme.muted, Ui::theme.text, hover));
    Ui::TextCentered(draw, Ui::fontIcons, 14.0f, ImVec2(min.x + S(9.0f), middle), color, collapsed ? GLYPH_COLLAPSED : GLYPH_EXPANDED);
    ImVec2 titleSize = Ui::TextSize(Ui::fontBold, 15.0f, group.title);
    Ui::Text(draw, Ui::fontBold, 15.0f, ImVec2(min.x + S(24.0f), std::floor(middle - titleSize.y * 0.5f)), Ui::Color(Ui::theme.text), group.title);
    char count[16];
    std::snprintf(count, sizeof(count), "%d", shown);
    ImVec2 countSize = Ui::TextSize(Ui::fontText, 12.0f, count);
    Ui::Text(draw, Ui::fontText, 12.0f, ImVec2(min.x + S(24.0f) + titleSize.x + S(8.0f), std::floor(middle - countSize.y * 0.5f) + S(1.0f)),
        color, count);
}

// The items of the kind, by group, drawing only the lines in sight. Returns the index of the item to open, -1 if none
static int64_t Items(int tab) {
    uint32_t count, groupCount;
    const CatalogItem* items = Catalog_Items(g_tabs[tab].kind, &count);
    const CatalogGroup* groups = Catalog_Groups(g_tabs[tab].kind, &groupCount);
    float width = ImGui::GetContentRegionAvail().x, cardWidth;
    int columns;
    float total = Layout(tab, width, &cardWidth, &columns);
    if (g_lines.Size == 0) {
        ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
        ImGui::TextDisabled("%s", count == 0 ? g_tabs[tab].empty : "Nothing matches");
        return -1;
    }
    float view = ImGui::GetWindowHeight();
    if (g_home.reveal) {
        g_home.reveal = false;
        for (const Line& line : g_lines) {
            bool has = false;
            for (int i = 0; line.count > 0 && i < line.count; i++)
                has |= g_visible[line.first + i] == g_home.selected[tab];
            if (has && (line.y < ImGui::GetScrollY() || line.y + line.height > ImGui::GetScrollY() + view))
                ImGui::SetScrollY(ImMax(line.y - (view - line.height) * 0.5f, 0.0f));
        }
    }
    float scroll = ImGui::GetScrollY();
    int64_t open = -1;
    ImGui::PushID(tab);
    for (const Line& line : g_lines) {
        if (line.y + line.height < scroll || line.y > scroll + view)
            continue;
        ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, line.y));
        if (line.count < 0) {
            ImGui::PushID(line.group);
            int shown = 0;
            for (const Line& other : g_lines)
                shown += other.group == line.group && other.count > 0 ? other.count : 0;
            if (shown == 0) {
                // Collapsed: the items of the group that match
                for (uint32_t i = groups[line.group].first; i < groups[line.group].first + groups[line.group].count; i++)
                    shown += Shown(tab, items[i], g_home.filter);
            }
            Header(tab, groups[line.group], shown, width);
            ImGui::PopID();
            continue;
        }
        float x = ImGui::GetCursorPosX();
        for (int i = 0; i < line.count; i++) {
            int index = g_visible[line.first + i];
            bool selected = index == g_home.selected[tab], wants = false;
            ImGui::PushID(index);
            if (g_tabs[tab].cards) {
                ImGui::SetCursorPos(ImVec2(x + (cardWidth + S(CARD_GAP)) * i, line.y));
                if (Card(items[index], (uint32_t)index, tab, ImVec2(cardWidth, line.height - S(CARD_GAP)), selected, &wants))
                    Select(tab, index);
            }
            else if (ItemRow(items[index], tab, selected, width, &wants))
                Select(tab, index);
            if (wants)
                open = index;
            ImGui::PopID();
        }
    }
    ImGui::PopID();
    // The whole height, for the scroll bar
    ImGui::SetCursorPos(ImVec2(0.0f, total));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    return open;
}

static void Field(const char* label, const char* value, float width) {
    if (value == nullptr || value[0] == '\0')
        return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 position = ImGui::GetCursorScreenPos();
    Ui::Text(draw, Ui::fontText, 12.0f, position, Ui::Color(Ui::theme.muted), label);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::SetCursorScreenPos(ImVec2(position.x, position.y + S(17.0f)));
    ImGui::PushFont(Ui::fontText, 14.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, Ui::theme.text);
    ImGui::TextWrapped("%s", value);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
}

// What is known of a map
static void MapFields(const CatalogItem& item, float width) {
    Field("ID", item.detail, width);
    if (item.map != nullptr)
        Field("Notes", item.map->notes, width);
}

static void CharacterFields(const CatalogItem& item, float width) {
    Field("ID", item.id, width);
    if (item.character == nullptr)
        return;
    Field("Place", GameDB_CharacterPlace(item.character->id), width);
    Field("Maps", item.character->maps, width);
    Field("Wiki", item.character->wiki, width);
}

static void CutsceneFields(const CatalogItem& item, float width) {
    const GameDB_Cutscene* cutscene = item.cutscene;
    if (cutscene == nullptr)
        return;
    if (item.subtitle[0] != '\0')
        Field("First line", item.subtitle, width);
    // The names of the characters, with their IDs
    char text[256] = "";
    const char* id = item.characters;
    while (*id != '\0') {
        size_t length = std::strcspn(id, " ");
        char key[16];
        std::snprintf(key, sizeof(key), "%.*s", (int)length, id);
        size_t used = std::strlen(text);
        const char* name = GameDB_CharacterName(key);
        std::snprintf(text + used, sizeof(text) - used, "%s%s%s%s%s", used > 0 ? ", " : "", name != nullptr ? name : key,
            name != nullptr ? " (" : "", name != nullptr ? key : "", name != nullptr ? ")" : "");
        id += length;
        while (*id == ' ')
            id++;
    }
    Field("Characters", text, width);
    Field("Duration", item.note, width);
    // Those that the program plays one after the other, which the player plays on
    std::snprintf(text, sizeof(text), "%s %s%s%s", cutscene->map, item.chain, cutscene->folder[0] != '\0' ? " of " : "",
        cutscene->folder);
    Field(item.chainCount > 1 ? "Cutscenes" : "Cutscene", text, width);
    if (cutscene->unused)
        Field("Not used in the game", cutscene->notes, width);
}

// The scenes that have the item: the one opened is chosen if there are several
static void SceneChoice(int tab, const CatalogItem& item, float width) {
    static const char* const names[CATALOG_SCENES] = { "Disc 1", "Disc 2", "Disc 3" };
    const char* labels[CATALOG_SCENES];
    int scenes[CATALOG_SCENES], sceneCount = 0, chosen = 0;
    for (int s = 0; s < CATALOG_SCENES; s++) {
        if (item.scenes[s] == nullptr)
            continue;
        if (s == g_home.scene[tab])
            chosen = sceneCount;
        labels[sceneCount] = names[s];
        scenes[sceneCount++] = s;
    }
    if (sceneCount > 1) {
        Ui::Heading("Scene");
        if (Ui::Segmented("scene", labels, sceneCount, &chosen, 0, "The disc of the game whose files are opened"))
            g_home.scene[tab] = scenes[chosen];
        ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
    }
    else if (sceneCount == 1)
        Field("Scene", names[scenes[0]], width);
}

// The file or the folder that the item opens, from the game folder
static void PathField(const char* label, const char* path, float width) {
    const char* root = Catalog_Root();
    size_t length = root != nullptr ? std::strlen(root) : 0;
    bool inside = root != nullptr && std::strncmp(path, root, length) == 0 && path[length] != '\0';
    Field(label, inside ? path + length + 1 : path, width);
}

// The entries of the selected archive, in a list down to bottom. Returns true to open the selected one
static bool ArchiveEntries(float width, float bottom) {
    bool open = false;
    char text[32];
    std::snprintf(text, sizeof(text), "%u entries", g_home.entryCount);
    Ui::Heading(text);
    ImGui::BeginChild("entries", ImVec2(width, ImMax(S(60.0f), bottom - ImGui::GetCursorScreenPos().y)), 0,
        ImGuiWindowFlags_NoBackground);
    ImGuiListClipper clipper;
    float rowHeight = S(30.0f);
    clipper.Begin((int)g_home.entryCount, rowHeight);
    if (g_home.revealEntry && g_home.entry >= 0) {
        clipper.IncludeItemByIndex((int)g_home.entry);
        ImGui::SetScrollY(rowHeight * (float)g_home.entry - ImGui::GetWindowHeight() * 0.4f);
        g_home.revealEntry = false;
    }
    while (clipper.Step()) {
        for (int e = clipper.DisplayStart; e < clipper.DisplayEnd; e++) {
            ImGui::PushID(e);
            if (Ui::Row("entry", g_home.entries + (size_t)e * AFS_NAME_SIZE, "", "", e == g_home.entry, rowHeight))
                g_home.entry = e;
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                g_home.entry = e;
                open = true;
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    return open;
}

// What is known of the selected item, with its picture, and the button that opens it at the bottom of the panel, which
// ends at bottom. Returns true to open it
static bool ItemDetails(int tab, const CatalogItem& item, float bottom) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = ImGui::GetContentRegionAvail().x;
    ImVec2 min = ImGui::GetCursorScreenPos();
    if (g_tabs[tab].cards) {
        ImVec2 max(min.x + width, min.y + std::floor(width * 9.0f / 16.0f));
        float reveal = Ui::Animate(ImGui::GetID("reveal"), ImGui::IsMouseHoveringRect(min, max) ? 1.0f : 0.0f, 0.35f);
        Picture(draw, tab, (uint32_t)g_home.selected[tab], item, min, max, S(10.0f), 0.0f, &reveal);
        ImGui::Dummy(ImVec2(width, max.y - min.y + S(12.0f)));
    }
    min = ImGui::GetCursorScreenPos();
    Ui::TextCut(draw, Ui::fontBold, 20.0f, min, width, Ui::Color(TitleColor(item)), item.title);
    Ui::TextCut(draw, Ui::fontText, 13.0f, ImVec2(min.x, min.y + S(27.0f)), width, Ui::Color(Ui::theme.muted), item.group);
    ImGui::Dummy(ImVec2(width, S(54.0f)));

    CatalogKind kind = g_tabs[tab].kind;
    if (kind == CATALOG_MAPS)
        MapFields(item, width);
    else if (kind == CATALOG_CHARACTERS)
        CharacterFields(item, width);
    else if (kind == CATALOG_CUTSCENES)
        CutsceneFields(item, width);
    // Before the choice of the scene, which changes it at the next frame
    const char* path = OpenPath(tab, item);
    if (HasScenes(tab))
        SceneChoice(tab, item, width);
    else {
        const char* format = item.archive ? "AFS archive" : FileOpen_FormatOfName(path);
        Field("Format", format == nullptr ? "No viewer for this file" : format[0] != '\0' ? format : "Known by its content", width);
    }
    if (kind != CATALOG_CUTSCENES)
        PathField(kind == CATALOG_CHARACTERS ? "Folder" : "File", path, width);

    bottom -= S(36.0f);     // The button
    ReadEntries(&item);
    bool open = item.archive && ArchiveEntries(width, bottom - S(8.0f));
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImMax(ImGui::GetCursorScreenPos().y + S(8.0f), bottom)));
    ImGui::BeginDisabled(!CanOpen(tab, item) || (item.archive && g_home.entry < 0));
    const char* action = kind == CATALOG_CUTSCENES ? "Play" : item.archive ? "Open the entry" : "Open";
    if (Ui::Button("open", kind == CATALOG_CUTSCENES ? GLYPH_PLAY : GLYPH_OPEN, action, width, "Open it (Enter or double click)"))
        open = true;
    ImGui::EndDisabled();
    return open;
}

// The panel of the selected item. Returns true to open it
static bool Details(int tab, ImVec2 position, ImVec2 size) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(16.0f), S(16.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(6.0f), S(4.0f)));
    Ui::BeginPanel("home details", position, size, 0, S(14.0f));
    const CatalogItem* item = SelectedItem(tab);
    bool open = false;
    if (item != nullptr)
        open = ItemDetails(tab, *item, position.y + size.y - S(16.0f));
    else
        Ui::TextCentered(ImGui::GetWindowDrawList(), Ui::fontText, 14.0f, ImVec2(position.x + size.x * 0.5f, position.y + size.y * 0.5f),
            Ui::Color(Ui::theme.muted), g_tabs[tab].select);
    Ui::EndPanel();
    ImGui::PopStyleVar(2);
    return open;
}

// Without game folder: what to do, in a panel in the middle
static HomeRequest Welcome(ImVec2 display, float top) {
    HomeRequest request = HOME_NONE;
    ImVec2 size(S(460.0f), S(236.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(24.0f), S(22.0f)));
    Ui::BeginPanel("welcome", ImVec2(std::floor((display.x - size.x) * 0.5f), std::floor(top + (display.y - top - size.y) * 0.45f)), size, 0, S(16.0f));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = ImGui::GetContentRegionAvail().x;
    ImVec2 min = ImGui::GetCursorScreenPos();
    Ui::Text(draw, Ui::fontBold, 24.0f, min, Ui::Color(Ui::theme.text), "Shenmue");
    ImGui::Dummy(ImVec2(width, S(40.0f)));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::PushFont(Ui::fontText, 14.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, Ui::theme.muted);
    ImGui::TextWrapped("%s", AppActions_IsGameNotFound() ? "The folder chosen has no files of Shenmue I. Choose the folder of the game "
        "installed by Steam (SMLaunch), or a folder with its files extracted." : "Shenmue I wasn't found. Choose the folder of the "
        "game installed by Steam (SMLaunch), or a folder with its files extracted.");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
    float buttonHeight = S(36.0f), half = std::floor((width - S(10.0f)) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(min.x, ImGui::GetWindowPos().y + size.y - S(22.0f) - buttonHeight));
    if (Ui::Button("game", GLYPH_GAME, "Select the game folder", half))
        request = HOME_CHOOSE_GAME;
    ImGui::SameLine(0.0f, S(10.0f));
    if (Ui::Button("file", GLYPH_OPEN, "Open a file", half, "Or drop it on the window"))
        request = HOME_OPEN_DIALOG;
    Ui::EndPanel();
    ImGui::PopStyleVar();
    return request;
}

// What is being loaded, over the whole window, in the frame drawn before the load stops the application
static void Loading(ImVec2 display) {
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), display, Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.45f)));
    ImVec2 text = Ui::TextSize(Ui::fontBold, 15.0f, g_home.loading);
    ImVec2 size(text.x + S(48.0f), S(44.0f)), min(std::floor((display.x - size.x) * 0.5f), std::floor((display.y - size.y) * 0.5f));
    draw->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), Ui::Color(ImVec4(0.105f, 0.112f, 0.125f, 0.96f)), size.y * 0.5f);
    draw->AddRect(min, ImVec2(min.x + size.x, min.y + size.y), Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.14f)), size.y * 0.5f);
    Ui::TextCentered(draw, Ui::fontBold, 15.0f, ImVec2(min.x + size.x * 0.5f, min.y + size.y * 0.5f), Ui::Color(Ui::theme.text), g_home.loading);
}

// Asks to open the item (Home_Open), after a frame that says so
static HomeRequest Open(int tab, int64_t index, ImVec2 display) {
    const CatalogItem* found = ItemAt(tab, index);
    if (found == nullptr || !CanOpen(tab, *found))
        return HOME_NONE;
    const CatalogItem& item = *found;
    g_home.pending.tab = tab;
    g_home.pending.index = index;
    g_home.pending.scene = g_home.scene[tab];
    g_home.pending.entry[0] = '\0';
    if (item.archive) {
        ReadEntries(&item);
        if (g_home.entry < 0 || g_home.entry >= (int64_t)g_home.entryCount)
            return HOME_NONE;
        std::snprintf(g_home.pending.entry, sizeof(g_home.pending.entry), "%s", g_home.entries + (size_t)g_home.entry * AFS_NAME_SIZE);
    }
    // A cutscene without dialogue by its characters
    const char* name = item.cutscene != nullptr && item.subtitle[0] == '\0' ? item.detail : item.title;
    std::snprintf(g_home.loading, sizeof(g_home.loading), "Loading %s...", item.archive ? g_home.pending.entry : name);
    Loading(display);
    return HOME_OPEN;
}

bool Home_Open(void) {
    int tab = g_home.pending.tab;
    const CatalogItem* found = ItemAt(tab, g_home.pending.index);
    if (found == nullptr)
        return false;
    const CatalogItem& item = *found;
    const char* path = ScenePath(tab, item, g_home.pending.scene);
    switch (g_tabs[tab].kind) {
    case CATALOG_CHARACTERS:
        // The model as the cutscenes load it
        if (!MT5View_OpenCharacter(path, item.id))
            return false;
        Views_CloseOthers(&MT5View_View);
        return true;
    case CATALOG_CUTSCENES:
        // The map, then the cutscene, which starts playing
        FileOpen_Open(path);
        return MAPINFOView_IsOpen() && MAPINFOView_PlayCutscene(item.id, item.folder[0] != '\0' ? item.folder : nullptr);
    default:
        if (item.archive) {
            char entry[1200];
            std::snprintf(entry, sizeof(entry), "%s/%s", path, g_home.pending.entry);
            FileOpen_Open(entry);
        }
        else
            FileOpen_Open(path);
        return ShellModel_OpenView() != nullptr;
    }
}

// The selector of the kind of the items shown, with the number of items of each
static void ItemKinds(int tab, const Selector& selector) {
    static_assert(sizeof(g_mapKinds) / sizeof(g_mapKinds[0]) <= MAX_ITEM_KINDS, "too many kinds of maps");
    int counts[MAX_ITEM_KINDS] = {};
    const char* names[MAX_ITEM_KINDS];
    uint32_t count;
    const CatalogItem* items = Catalog_Items(selector.tab, &count);
    for (int k = 0; k < selector.count; k++) {
        names[k] = selector.kinds[k].name;
        for (uint32_t i = 0; i < count; i++)
            counts[k] += IsOfKind(selector, items[i], k);
    }
    int itemKind = g_home.itemKind[tab];
    ImGui::PushID(tab);
    if (Ui::Dropdown("item kind", names, counts, selector.count, &itemKind, S(ITEM_KIND_WIDTH), S(BAR_HEIGHT), selector.tooltip))
        SetItemKind(tab, itemKind);
    ImGui::PopID();
}

// The tabs, the kind of the items shown and the filter, then the cursor under them
static void Bar(bool ready) {
    ImVec2 start = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    static const char* labels[TAB_COUNT];
    for (int i = 0; i < TAB_COUNT; i++)
        labels[i] = g_tabs[i].name;
    ImGui::BeginChild("tabs", ImVec2(S(TAB_WIDTH) * TAB_COUNT, S(BAR_HEIGHT)), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPosY(std::floor((S(BAR_HEIGHT) - S(32.0f)) * 0.5f));
    Ui::Segmented("kind", labels, TAB_COUNT, &g_home.tab);
    ImGui::EndChild();
    const Selector* selector = SelectorOf(g_home.tab);
    float kindWidth = selector != nullptr ? S(ITEM_KIND_WIDTH) + S(8.0f) : 0.0f;
    // The kind and the filter at the right of the tabs, or under them at the left when they don't fit
    float filterWidth = ImMin(S(300.0f), width - S(TAB_WIDTH) * TAB_COUNT - S(12.0f) - kindWidth);
    float right = start.x + width;  // Of the filter
    if (filterWidth < S(FILTER_MIN_WIDTH)) {
        start.y += S(BAR_HEIGHT) + S(8.0f);
        filterWidth = ImMax(ImMin(S(300.0f), width - kindWidth), 0.0f);
        right = start.x + kindWidth + filterWidth;
    }
    if (selector != nullptr && ready) {
        ImGui::SetCursorScreenPos(ImVec2(right - filterWidth - kindWidth, start.y));
        ItemKinds(g_home.tab, *selector);
    }
    ImGui::SetCursorScreenPos(ImVec2(right - filterWidth, start.y));
    Ui::Filter("filter", g_home.filter, (int)sizeof(g_home.filter), "Filter", filterWidth, S(BAR_HEIGHT));
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + S(BAR_HEIGHT) + S(10.0f)));
}

HomeRequest Home_Draw(ImVec2 display, float top) {
    g_home.loading[0] = '\0';
    ImU32 high = IM_COL32(30, 34, 40, 255), low = IM_COL32(16, 17, 20, 255);
    ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), display, high, high, low, low);
    bool ready;
    if (!UpdateCatalog(&ready))
        return Welcome(display, top);
    g_loads = 0;
    // A picture changed (the view of a map was saved): those shown are loaded again
    static unsigned version;
    if (version != Thumbnails_Version()) {
        version = Thumbnails_Version();
        UnloadPictures();
    }
    // The pictures of the catalog, those of the tab shown first
    if (ready)
        Thumbnails_Start(g_tabs[g_home.tab].kind);

    float margin = S(MARGIN);
    top += S(4.0f);
    ImVec2 detailsSize(S(DETAILS_WIDTH), display.y - top - margin);
    ImVec2 listSize(std::floor(display.x - margin * 3.0f - detailsSize.x), detailsSize.y);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(16.0f), S(14.0f)));
    Ui::BeginPanel("home", ImVec2(margin, top), listSize, 0, S(14.0f));
    Bar(ready);
    int tab = g_home.tab;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    char child[32];
    std::snprintf(child, sizeof(child), "items %d", tab);
    ImGui::BeginChild(child, ImGui::GetContentRegionAvail(), 0, ImGuiWindowFlags_NoBackground);
    int64_t open = -1;
    if (ready)
        open = Items(tab);
    else {
        ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
        ImGui::TextDisabled("Reading the game folder...");
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    Ui::EndPanel();
    ImGui::PopStyleVar();

    if (!ready)
        return HOME_NONE;
    if (Details(tab, ImVec2(display.x - margin - detailsSize.x, top), detailsSize))
        open = g_home.selected[tab];
    if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
        open = g_home.selected[tab];
    if (g_home.open) {
        g_home.open = false;
        open = g_home.selected[tab];
    }
    return open >= 0 ? Open(tab, open, display) : HOME_NONE;
}

// The headless mode

// The items of the tab shown without filter
static int ShownCount(int tab) {
    uint32_t count;
    const CatalogItem* items = Catalog_Items(g_tabs[tab].kind, &count);
    int shown = 0;
    for (uint32_t i = 0; i < count; i++)
        shown += Shown(tab, items[i], "");
    return shown;
}

extern "C" int Shell_Home(const char* kind) {
    int tab = 0;
    while (tab < TAB_COUNT && std::strcmp(g_tabs[tab].command, kind) != 0)
        tab++;
    if (tab == TAB_COUNT)
        return -1;
    Views_CloseAll();
    g_home.tab = tab;
    if (!ReadyCatalog())
        return -1;
    return ShownCount(tab);
}

extern "C" int Shell_HomePictures(size_t* bytes) {
    int loaded = 0;
    *bytes = 0;
    for (const ImVector<Thumb>& thumbs : g_thumbs) {
        for (const Thumb& thumb : thumbs) {
            if (thumb.texture == 0)
                continue;
            loaded++;
            *bytes += (size_t)GetPixelDataSize(thumb.width, thumb.height, thumb.format);
        }
    }
    return loaded;
}

extern "C" int Shell_HomeItemKind(const char* tabKind, const char* kind) {
    if (Shell_Home(tabKind) < 0)
        return -1;
    const Selector* selector = SelectorOf(g_home.tab);
    for (int k = 0; selector != nullptr && k < selector->count; k++) {
        const char* name = selector->kinds[k].kind;
        if (std::strcmp(name != nullptr ? name : "all", kind) == 0) {
            SetItemKind(g_home.tab, k);
            return ShownCount(g_home.tab);
        }
    }
    return -1;
}

extern "C" const char* Shell_HomeSelect(const char* text) {
    if (!ReadyCatalog())
        return nullptr;
    int tab = g_home.tab;
    uint32_t count;
    const CatalogItem* items = Catalog_Items(g_tabs[tab].kind, &count);
    // The title or the detail, before the items that only contain the text
    for (int pass = 0; pass < 2 && text[0] != '\0'; pass++) {
        for (uint32_t i = 0; i < count; i++) {
            bool found = pass == 0 ? ImStricmp(items[i].title, text) == 0 || ImStricmp(items[i].detail, text) == 0 : Matches(items[i], text);
            if (found) {
                // An item of another kind: those of its kind are shown, or all of them (the last one) if it isn't known
                const Selector* selector = SelectorOf(tab);
                if (selector != nullptr && !IsOfKind(*selector, items[i], g_home.itemKind[tab])) {
                    int k = 0;
                    while (k < selector->count - 1 && !IsOfKind(*selector, items[i], k))
                        k++;
                    g_home.itemKind[tab] = k;
                }
                Select(tab, i);
                g_home.collapsed.SetInt(GroupKey(tab, items[i].group), 2);
                g_home.reveal = true;
                return items[i].title;
            }
        }
    }
    return nullptr;
}

extern "C" const char* Shell_HomeEntry(const char* text) {
    if (!ReadyCatalog())
        return nullptr;
    int tab = g_home.tab;
    const CatalogItem* item = SelectedItem(tab);
    if (item == nullptr || !item->archive)
        return nullptr;
    ReadEntries(item);
    for (uint32_t e = 0; e < g_home.entryCount; e++) {
        const char* name = g_home.entries + (size_t)e * AFS_NAME_SIZE;
        if (ImStristr(name, nullptr, text, nullptr) != nullptr) {
            g_home.entry = e;
            g_home.revealEntry = true;
            return name;
        }
    }
    return nullptr;
}

extern "C" bool Shell_HomeOpen(void) {
    if (g_home.selected[g_home.tab] < 0)
        return false;
    g_home.open = true;
    return true;
}
