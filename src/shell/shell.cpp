#include <cmath>
#include <cstdint>
#include <cstdio>
#include <raylib.h>
#include <rlgl.h>
#include <cstring>
#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "app/appActions.h"
#include "shell/actions.h"
#include "shell/glass.h"
#include "shell/home.h"
#include "shell/shell.h"
#include "shell/shellModel.h"
#include "shell/shellUi.h"
#include "shell/widgets.h"
#include "shell/windowFrame.h"

// The headers of the application are C
extern "C" {
#include "app/fileOpen.h"
#include "app/gameInstall.h"
#include "app/headless.h"
#include "app/recentFiles.h"
#include "app/settings.h"
#include "app/tadBatch.h"
#include "audio/audioOutput.h"
#include "core/frameTime.h"
#include "render/sceneBuffer.h"
#include "ui/input.h"
#include "ui/toolbar.h"
#include "ui/tooltip.h"
#include "views/views.h"
void Views_Toolbar(void);
}

using Ui::S;

static const float TITLE_HEIGHT = 46.0f;
static const float MARGIN = 12.0f;
static const float LIST_WIDTH = 296.0f, DETAILS_WIDTH = 360.0f, OPTIONS_WIDTH = 256.0f;
static const float BAR_HEIGHT = 56.0f, TIMELINE_HEIGHT = 100.0f;
static const float IDLE_SECONDS = 2.5f;     // Without moving the mouse, for the panels to leave a cutscene
static const float VOLUME_MIN = 0.01f;       // Below it, muted
static const int COVER_WIDTH = 640, COVER_HEIGHT = 360;
// The smallest window, in logical pixels: the tabs of the home screen beside its panel of details
static const int MIN_WIDTH = 1000, MIN_HEIGHT = 640;
static const int COVER_FRAMES = 45;         // After a cutscene starts, for its first image to be seen

static const ImVec4 g_accents[] = {
    ImVec4(0.373f, 0.702f, 0.604f, 1.0f), ImVec4(0.878f, 0.643f, 0.345f, 1.0f), ImVec4(0.478f, 0.655f, 0.878f, 1.0f),
    ImVec4(0.847f, 0.443f, 0.443f, 1.0f),
};

// Chosen in the menu or with a key, done at the start of the next frame: the dialogs stop it, and what they open changes the
// view being drawn
typedef enum { COMMAND_NONE, COMMAND_OPEN, COMMAND_RECENT, COMMAND_EXPORT, COMMAND_GAME, COMMAND_EXTRACT, COMMAND_HOME, COMMAND_HOME_OPEN } Command;

enum { TAB_CUTSCENES, TAB_CHARACTERS, TAB_DETAILS };

static struct {
    bool        frame;          // The title bar is ours, not of the system
    int         tab;            // Of the panel at the left (TAB_*)
    char        filter[64];
    int64_t     selected[2];    // Index of the cutscene and of the character, -1 if none
    float       idle;           // Seconds without moving the mouse
    uint32_t    version;        // Of the map of the panels
    int         coverFrames;    // Until the cover is taken, 0 if it was
    bool        cover;          // There is a cover of the open map
    float       right;          // How much the options are shown, 0 to 1
    float       barHeight;      // Of the window covered by the playback bar (logical pixels)
    float       leftCover, rightCover; // The same at the height of the subtitles
    bool        positionBar;    // The playback bar shows the position of what the view plays
    bool        barTimeline;    // And the button of its timeline
    bool        barSeekable;
    bool        barSound;       // And that of the volume
    bool        volume;         // Its bar is open
    float       volumeBefore;   // When it started to be dragged
    uint32_t    barFrame, barDuration; // Its last ones
    float       barRate;
    int         playing;        // Index of the cutscene shown, -1 if none
    bool        reveal;         // Scroll the list to it
    float       optionsHeight;  // Of the options in the last frame, in pixels
    bool        settings;       // Their panel is open
    Command     command;
    char        recent[1024];
} g_shell = { false, TAB_CUTSCENES, "", { -1, -1 } };

// Kept in the settings
static struct {
    int     accent;
    float   opacity;
    bool    left, right;        // Panels shown
    bool    timeline;           // In the bar of the cutscenes
    bool    frames;             // The bar shows frames instead of times
    int     x, y, width, height; // Of the window when it isn't maximized, with its frame. Without width if it is unknown
    bool    maximized;
    bool    fps;                // Shown over the scene
    float   volume;             // 0 to 1, never 0: that is muted, which keeps the volume to return to
    bool    muted;
} g_kept = { 0, 0.0f, true, true, false, false, 0, 0, 0, 0, false, false, 1.0f, false };

bool Shell_Init(void) {
    GLFWwindow* window = glfwGetCurrentContext();
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigInputTextCursorBlink = false;      // The same frames give the same images
    // Calls the callbacks of raylib before its own ones
    if (!ImGui_ImplGlfw_InitForOpenGL(window, true) || !ImGui_ImplOpenGL3_Init("#version 330"))
        return false;
    Ui::Init();
    Ui::SetScale(GetWindowScaleDPI().y);
    g_shell.frame = WindowFrame_Install(GetWindowHandle());
    // One created smaller (--size) stays so: this would make it grow
    if (GetScreenWidth() < MIN_WIDTH || GetScreenHeight() < MIN_HEIGHT)
        return true;
    if (g_shell.frame)
        WindowFrame_SetMinSize(MIN_WIDTH, MIN_HEIGHT);
    else
        SetWindowMinSize((int)(MIN_WIDTH * GetWindowScaleDPI().x), (int)(MIN_HEIGHT * GetWindowScaleDPI().y));
    return true;
}

void Shell_BindSettings(void) {
    const int far = 100000;
    g_kept.opacity = Ui::theme.tint.w;
    Settings_BindInt("ui.accent", &g_kept.accent, 0, IM_ARRAYSIZE(g_accents) - 1);
    Settings_BindBool("ui.glass", &Ui::theme.glass);
    Settings_BindFloat("ui.opacity", &g_kept.opacity, 0.2f, 0.95f);
    Settings_BindBool("ui.left", &g_kept.left);
    Settings_BindBool("ui.right", &g_kept.right);
    Settings_BindBool("ui.timeline", &g_kept.timeline);
    Settings_BindBool("ui.frames", &g_kept.frames);
    Settings_BindBool("ui.fps", &g_kept.fps);
    Settings_BindFloat("audio.volume", &g_kept.volume, VOLUME_MIN, 1.0f);
    Settings_BindBool("audio.muted", &g_kept.muted);
    Settings_BindInt("window.x", &g_kept.x, -far, far);
    Settings_BindInt("window.y", &g_kept.y, -far, far);
    Settings_BindInt("window.width", &g_kept.width, 0, far);
    Settings_BindInt("window.height", &g_kept.height, 0, far);
    Settings_BindBool("window.maximized", &g_kept.maximized);
}

void Shell_ShowWindow(void) {
    bool maximized = g_kept.maximized;
    if (g_kept.width > 0 && g_kept.height > 0)
        WindowFrame_SetPlacement(WindowFrame_Rect { g_kept.x, g_kept.y, g_kept.x + g_kept.width, g_kept.y + g_kept.height });
    ClearWindowState(FLAG_WINDOW_HIDDEN);
    if (maximized)
        WindowFrame_ToggleMaximize();
}

static void KeepPlacement(void) {
    WindowFrame_Rect normal;
    if (!IsWindowHidden() && WindowFrame_GetPlacement(&normal, &g_kept.maximized)) {
        g_kept.x = normal.left;
        g_kept.y = normal.top;
        g_kept.width = normal.right - normal.left;
        g_kept.height = normal.bottom - normal.top;
    }
}

void Shell_Shutdown(void) {
    Home_Wait();
    Home_Unload();
    Glass_Unload();
    SceneBuffer_Unload();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

// From the events of the keys, as the headless mode sends them, and not from the state of the keyboard
static bool IsControlDown(void) {
    return ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl);
}

static ImTextureID TextureId(unsigned int texture) {
    return (ImTextureID)(intptr_t)texture;
}

typedef enum { CAPTION_MINIMIZE, CAPTION_MAXIMIZE, CAPTION_CLOSE } Caption;

// A button of the window: the background of the size of the others, and its symbol drawn with lines. Its area reaches the
// borders of the window, so that the mouse thrown to the corner is over it
static void CaptionButton(Caption caption, ImVec2 min, ImVec2 max) {
    static const char* ids[] = { "minimize", "maximize", "close" };
    ImGui::SetCursorScreenPos(min);
    bool clicked = ImGui::InvisibleButton(ids[caption], ImVec2(max.x - min.x, max.y - min.y));
    ImGuiID key = ImGui::GetItemID();
    bool hovered = ImGui::IsItemHovered() || (caption == CAPTION_MAXIMIZE && WindowFrame_IsMaximizeHovered());
    bool pressed = ImGui::IsItemActive() || (caption == CAPTION_MAXIMIZE && WindowFrame_IsMaximizePressed());
    float hover = Ui::Animate(key, hovered ? 1.0f : 0.0f, 0.12f);
    float press = Ui::Animate(key + 1, pressed ? 1.0f : 0.0f, 0.08f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    ImVec2 half(S(19.0f), S(15.0f));
    ImVec4 fill = caption == CAPTION_CLOSE ? ImVec4(0.83f, 0.27f, 0.25f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
    draw->AddRectFilled(ImVec2(center.x - half.x, center.y - half.y), ImVec2(center.x + half.x, center.y + half.y),
        Ui::Color(fill, hover * (1.0f - 0.25f * press)), S(8.0f));

    ImU32 ink = Ui::Color(Ui::Mix(Ui::theme.muted, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), hover));
    float r = S(5.0f) * (1.0f - 0.12f * press), line = S(10.0f) / 8.0f;
    if (caption == CAPTION_MINIMIZE)
        draw->AddLine(ImVec2(center.x - r, center.y), ImVec2(center.x + r, center.y), ink, line);
    else if (caption == CAPTION_MAXIMIZE) {
        // The square splits in two when the window is maximized
        float split = Ui::Animate(key + 2, WindowFrame_IsMaximized() ? 1.0f : 0.0f, 0.2f) * S(2.0f);
        if (split > 0.1f) {
            ImVec2 corner[5] = {
                ImVec2(center.x - r + split * 1.5f, center.y - r - split * 0.5f), ImVec2(center.x + r + split * 0.5f, center.y - r - split * 0.5f),
                ImVec2(center.x + r + split * 0.5f, center.y + r - split * 1.5f),
            };
            draw->AddPolyline(corner, 3, ink, line);
        }
        draw->AddRect(ImVec2(center.x - r, center.y - r + split * 0.5f), ImVec2(center.x + r - split * 0.5f, center.y + r), ink, S(2.0f), line);
    }
    else {
        draw->AddLine(ImVec2(center.x - r, center.y - r), ImVec2(center.x + r, center.y + r), ink, line);
        draw->AddLine(ImVec2(center.x - r, center.y + r), ImVec2(center.x + r, center.y - r), ink, line);
    }
    if (!clicked)
        return;
    if (caption == CAPTION_MINIMIZE)
        WindowFrame_Minimize();
    else if (caption == CAPTION_MAXIMIZE)
        WindowFrame_ToggleMaximize();
    else
        WindowFrame_Close();
}

static WindowFrame_Rect ToRect(ImVec2 min, ImVec2 max) {
    return WindowFrame_Rect { (int)min.x, (int)min.y, (int)max.x, (int)max.y };
}

// A row of the menu. The shortcut can be NULL
static bool MenuItem(const char* id, const char* icon, const char* label, const char* shortcut, const char* tooltip, bool enabled = true) {
    ImGui::BeginDisabled(!enabled);
    ImVec2 size(ImGui::GetContentRegionAvail().x, S(32.0f));
    bool clicked = ImGui::InvisibleButton(id, size);
    float hover = Ui::Animate(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.08f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.10f * hover)), S(7.0f));
    float middle = (min.y + max.y) * 0.5f, right = max.x - S(10.0f);
    Ui::TextCentered(draw, Ui::fontIcons, 15.0f, ImVec2(min.x + S(18.0f), middle), Ui::Color(Ui::theme.muted), icon);
    if (shortcut != nullptr) {
        ImVec2 text = Ui::TextSize(Ui::fontText, 12.0f, shortcut);
        right -= text.x;
        Ui::Text(draw, Ui::fontText, 12.0f, ImVec2(right, middle - text.y * 0.5f), Ui::Color(Ui::theme.muted), shortcut);
        right -= S(10.0f);
    }
    float x = min.x + S(36.0f);
    Ui::TextCut(draw, Ui::fontText, 14.0f, ImVec2(x, middle - Ui::TextSize(Ui::fontText, 14.0f, label).y * 0.5f), right - x, Ui::Color(Ui::theme.text), label);
    if (tooltip != nullptr)
        Ui::Tooltip(tooltip);
    ImGui::EndDisabled();
    if (clicked)
        ImGui::CloseCurrentPopup();
    return clicked;
}

// The file with its folder: most of them are called mapinfo.bin
static const char* ShortPath(const char* path) {
    const char* start = path;
    int folders = 0;
    for (const char* c = path + std::strlen(path); c > path; c--) {
        if ((c[-1] == '/' || c[-1] == '\\') && ++folders == 2) {
            start = c;
            break;
        }
    }
    return start;
}

static void Menu(ImVec2 position) {
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(ImVec2(S(280.0f), 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(6.0f), S(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, S(12.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.105f, 0.112f, 0.125f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 1.0f, 1.0f, 0.12f));
    if (ImGui::BeginPopup("menu", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav)) {
        Input_SetTyping();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        if (MenuItem("home", GLYPH_HOME, "Home", "Ctrl+H", "Close the file and go back to the catalog of the game", ShellModel_OpenView() != nullptr))
            g_shell.command = COMMAND_HOME;
        if (MenuItem("open", GLYPH_OPEN, "Open...", "Ctrl+O", nullptr))
            g_shell.command = COMMAND_OPEN;
        const char* exported = AppActions_ExportName();
        if (MenuItem("export", GLYPH_EXPORT, exported != nullptr ? exported : "Export", "Ctrl+S", nullptr, exported != nullptr))
            g_shell.command = COMMAND_EXPORT;
        if (MenuItem("game", GLYPH_GAME, "Game folder...", nullptr, AppActions_IsGameNotFound() ? "The last folder has no files of Shenmue I" :
            GameInstall_Folder()))
            g_shell.command = COMMAND_GAME;
        if (MenuItem("extract", GLYPH_EXTRACT, "Extract TAD...", nullptr, "Extract the files of TAD archives to a folder",
            !TADBatch_GetProgress().running))
            g_shell.command = COMMAND_EXTRACT;
        if (MenuItem("settings", GLYPH_SETTINGS, "Settings", nullptr, nullptr))
            g_shell.settings = true;
        uint32_t count = RecentFiles_Count();
        if (count > 0) {
            ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
            ImGui::SetCursorPosX(S(16.0f));
            Ui::Heading("Recent");
        }
        for (uint32_t i = 0; i < count; i++) {
            const char* path = RecentFiles_Get(i);
            ImGui::PushID((int)i);
            if (MenuItem("recent", GLYPH_RECENT, ShortPath(path), nullptr, path)) {
                g_shell.command = COMMAND_RECENT;
                std::snprintf(g_shell.recent, sizeof(g_shell.recent), "%s", path);
            }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(4);
}

// The progress of the TAD extraction while it runs, and its result until it is clicked: a pill of the title bar that ends at
// right and fills with the entries extracted. Returns its bounds, empty if there is none
static ImRect Extraction(float right, float height) {
    TADBatch_Progress progress = TADBatch_GetProgress();
    if (!progress.running && !progress.finished)
        return ImRect();
    char text[96], tooltip[1200];
    if (progress.running) {
        std::snprintf(text, sizeof(text), "TAD %u/%u, file %zu/%zu", progress.file + 1, progress.fileCount, progress.extracted, progress.total);
        std::snprintf(tooltip, sizeof(tooltip), "Extracting to %s (%.0f s)", progress.outputPath, progress.seconds);
    }
    else {
        std::snprintf(text, sizeof(text), "Extracted %zu files", progress.extracted);
        std::snprintf(tooltip, sizeof(tooltip), "Extracted in %.1f s to %s\nClick to open the folder, right click to close",
            progress.seconds, progress.outputPath);
    }
    ImVec2 size(std::floor(Ui::TextSize(Ui::fontText, 13.0f, text).x + S(28.0f)), S(26.0f));
    ImVec2 min(std::floor(right - size.x), std::floor((height - size.y) * 0.5f)), max(min.x + size.x, min.y + size.y);
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("extraction", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float rounding = size.y * 0.5f;
    draw->AddRectFilled(min, max, Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, hovered && progress.finished ? 0.14f : 0.08f)), rounding);
    // The part extracted, in the accent
    float ratio = progress.finished ? 1.0f : progress.total > 0 ? (float)progress.extracted / progress.total : 0.0f;
    draw->PushClipRect(min, ImVec2(min.x + size.x * ratio, max.y), true);
    draw->AddRectFilled(min, max, Ui::Color(Ui::theme.accent, progress.finished ? 0.30f : 0.45f), rounding);
    draw->PopClipRect();
    Ui::TextCentered(draw, Ui::fontText, 13.0f, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), Ui::Color(Ui::theme.text), text);
    Ui::Tooltip(tooltip);
    if (progress.finished && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        TADBatch_OpenOutput();
        TADBatch_Dismiss();
    }
    else if (progress.finished && ImGui::IsItemClicked(ImGuiMouseButton_Right))
        TADBatch_Dismiss();
    return ImRect(min, max);
}

// The menu, the panels shown, the name of the map or of the file in the middle, the progress of the TAD extraction and the
// buttons of the window, over a shadow that fades into the scene
static void TitleBar(ImVec2 display, bool map, bool scene) {
    float height = S(TITLE_HEIGHT);
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(display.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("title", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (scene) {
        ImU32 dark = Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.55f)), clear = Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(display.x, height * 2.0f), dark, dark, clear, clear);
    }

    ImVec2 button(S(34.0f), S(32.0f));
    float y = (height - button.y) * 0.5f;
    ImGui::SetCursorPos(ImVec2(S(MARGIN), y));
    if (Ui::IconButton("menu", GLYPH_MENU, button, "Menu"))
        ImGui::OpenPopup("menu");
    Menu(ImVec2(S(MARGIN), height));
    ImGui::SameLine(0.0f, S(2.0f));
    if (ShellModel_OpenView() != nullptr) {
        if (Ui::IconButton("home", GLYPH_HOME, button, "Home (Ctrl+H)"))
            g_shell.command = COMMAND_HOME;
        ImGui::SameLine(0.0f, S(2.0f));
    }
    if (Actions::Back(button))
        ImGui::SameLine(0.0f, S(2.0f));
    if (ShellModel_HasList()) {
        if (Ui::IconButton("left", GLYPH_PANEL, button, "List (Ctrl+B: all the panels)", g_kept.left))
            g_kept.left = !g_kept.left;
        ImGui::SameLine(0.0f, S(2.0f));
    }
    if (Actions::HasOptions()) {
        if (Ui::IconButton("right", GLYPH_PANEL_END, button, "Options (Ctrl+B: all the panels)", g_kept.right))
            g_kept.right = !g_kept.right;
        ImGui::SameLine(0.0f, S(2.0f));
    }
    ImVec2 toolsEnd(ImGui::GetCursorScreenPos().x, height);
    float end = display.x - S(g_shell.frame ? 142.0f : 12.0f);
    ImRect extraction = Extraction(end, height);
    if (extraction.GetWidth() > 0.0f)
        end = extraction.Min.x - S(12.0f);

    char title[128], detail[512];
    if (map && scene) {
        std::snprintf(title, sizeof(title), "%s", ShellModel_MapName());
        std::snprintf(detail, sizeof(detail), "%s", ShellModel_MapArea());
    }
    else if (!ShellModel_Status(title, sizeof(title), detail, sizeof(detail))) {
        std::snprintf(title, sizeof(title), "Shenmue");
        detail[0] = '\0';
    }
    ImVec2 titleSize = Ui::TextSize(Ui::fontBold, 14.0f, title), detailSize = Ui::TextSize(Ui::fontText, 13.0f, detail);
    float gap = detail[0] != '\0' ? S(8.0f) : 0.0f;
    // Centered if there is room, between the buttons
    float start = toolsEnd.x + S(12.0f), room = ImMax(end - start, 0.0f);
    float detailRoom = ImMax(room - titleSize.x - gap, 0.0f);
    float whole = titleSize.x + gap + ImMin(detailSize.x, detailRoom);
    float x = std::floor(ImClamp((display.x - whole) * 0.5f, start, ImMax(start + room - whole, start)));
    // On the same baseline
    float titleY = std::floor((height - titleSize.y) * 0.5f);
    float baseline = titleY + Ui::fontBold->GetFontBaked(S(14.0f))->Ascent;
    float detailY = std::round(baseline - Ui::fontText->GetFontBaked(S(13.0f))->Ascent);
    Ui::TextCut(draw, Ui::fontBold, 14.0f, ImVec2(x, titleY), room, Ui::Color(Ui::theme.text), title);
    if (detailRoom > S(30.0f))
        Ui::TextCut(draw, Ui::fontText, 13.0f, ImVec2(x + titleSize.x + gap, detailY), detailRoom + 1.0f, Ui::Color(Ui::theme.muted), detail);

    if (g_shell.frame) {
        float width = S(42.0f), edge = S(4.0f);
        ImVec2 close(display.x - width - edge, 0.0f), maximize(close.x - width, 0.0f), minimize(maximize.x - width, 0.0f);
        CaptionButton(CAPTION_MINIMIZE, minimize, ImVec2(maximize.x, height));
        CaptionButton(CAPTION_MAXIMIZE, maximize, ImVec2(close.x, height));
        CaptionButton(CAPTION_CLOSE, close, ImVec2(display.x, height));
        WindowFrame_Rect controls[4] = {
            ToRect(ImVec2(S(MARGIN), 0.0f), toolsEnd), ToRect(minimize, ImVec2(maximize.x, height)), ToRect(close, ImVec2(display.x, height)),
            ToRect(extraction.Min, extraction.Max),
        };
        WindowFrame_SetTitleBar((int)height, controls, extraction.GetWidth() > 0.0f ? 4 : 3, ToRect(maximize, ImVec2(close.x, height)));
    }
    ImGui::End();
}

// The cutscenes or the characters that match the filter, with a highlight that slides to the selected one
static void List(void) {
    uint32_t count = 0;
    const ShellModel_Item* items = g_shell.tab == 0 ? ShellModel_Cutscenes(&count) : ShellModel_Characters(&count);
    static ImVector<uint32_t> visible;
    visible.resize(0);
    ImGuiTextFilter filter(g_shell.filter);
    int selected = -1;
    for (uint32_t i = 0; i < count; i++) {
        if (!filter.PassFilter(items[i].title) && !filter.PassFilter(items[i].detail) && !filter.PassFilter(items[i].note))
            continue;
        if ((int64_t)items[i].index == g_shell.selected[g_shell.tab])
            selected = visible.Size;
        visible.push_back(i);
    }
    if (visible.Size == 0) {
        ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
        ImGui::TextDisabled("%s", count == 0 ? (g_shell.tab == 0 ? "This map has no cutscenes" : "This map has no characters") : "Nothing matches");
        return;
    }

    float height = S(48.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImVec2 start = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(g_shell.tab);
    if (selected >= 0) {
        float y = start.y + height * Ui::Animate(ImGui::GetID("highlight"), (float)selected, 0.2f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(start.x, y), ImVec2(start.x + width, y + height), Ui::Color(Ui::theme.accent, 0.16f), S(8.0f));
        draw->AddRectFilled(ImVec2(start.x, y + S(14.0f)), ImVec2(start.x + S(3.0f), y + height - S(14.0f)), Ui::Color(Ui::theme.accent), S(1.5f));
    }
    if (g_shell.reveal && selected >= 0 && g_shell.tab == TAB_CUTSCENES) {
        float y = height * selected, scroll = ImGui::GetScrollY(), view = ImGui::GetWindowHeight();
        if (y < scroll || y + height > scroll + view)
            ImGui::SetScrollY(ImMax(y - (view - height) * 0.5f, 0.0f));
        g_shell.reveal = false;
    }
    ImGuiListClipper clipper;
    clipper.Begin(visible.Size, height);
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
            const ShellModel_Item& item = items[visible[i]];
            ImGui::PushID((int)item.index);
            if (Ui::Row("row", item.title, item.detail, item.note, i == selected, height)) {
                if (g_shell.tab == 0) {
                    if (ShellModel_PlayCutscene(item.index)) {
                        g_shell.selected[0] = item.index;
                        g_shell.coverFrames = COVER_FRAMES;
                    }
                }
                else {
                    ShellModel_LookAtCharacter(item.index);
                    g_shell.selected[1] = item.index;
                }
            }
            ImGui::PopID();
        }
    }
    ImGui::PopID();
    ImGui::PopStyleVar();
}

static void PanelTitle(ImVec2 position, float width, const char* title, const char* detail) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    Ui::TextCut(draw, Ui::fontBold, 20.0f, position, width, Ui::Color(Ui::theme.text), title);
    Ui::TextCut(draw, Ui::fontText, 13.0f, ImVec2(position.x, position.y + S(27.0f)), width, Ui::Color(Ui::theme.muted), detail);
}

// The cover of the map, which fades into the glass under its name, and the lists: those of the cutscenes and of the
// characters, and the one of the open view, with all that it has and the properties of what is selected. Without a map
// (an AUTH file alone), only the last one
static void LeftPanel(ImVec2 position, ImVec2 size, ImTextureID blurred, bool map, bool cutscene) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10.0f), S(10.0f)));
    float rounding = S(14.0f);
    Ui::BeginPanel("list", position, size, blurred, rounding);
    bool details = !map || g_shell.tab == TAB_DETAILS;
    // The cover leaves its room to the details
    float cover = Ui::Animate(ImGui::GetID("cover"), g_shell.cover && !details ? 1.0f : 0.0f, 0.2f);
    float coverHeight = std::floor(S(LIST_WIDTH) * COVER_HEIGHT / COVER_WIDTH) * cover;
    if (cover > 0.0f) {
        ImVec2 min(position.x + 1.0f, position.y + 1.0f), max(position.x + size.x - 1.0f, position.y + coverHeight);
        // Cut to the shape of its room
        float part = ImMin(coverHeight / size.x * COVER_WIDTH / COVER_HEIGHT, 1.0f) * 0.5f;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * cover);
        Ui::FadedImage(ImGui::GetWindowDrawList(), TextureId(Glass_Cover()), min, max, ImVec2(0.0f, 0.5f + part), ImVec2(1.0f, 0.5f - part), rounding - 1.0f, 0.30f);
        ImGui::PopStyleVar();
    }
    float textX = position.x + S(16.0f), textY = std::floor(position.y + S(12.0f) + ImMax(coverHeight - S(56.0f), 0.0f));
    char title[128], text[512];
    if (map) {
        uint32_t cutscenes, characters;
        ShellModel_Cutscenes(&cutscenes);
        ShellModel_Characters(&characters);
        std::snprintf(text, sizeof(text), "%u %s, %u %s", cutscenes, cutscenes == 1 ? "cutscene" : "cutscenes", characters,
            characters == 1 ? "character" : "characters");
        PanelTitle(ImVec2(textX, textY), size.x - S(32.0f), ShellModel_MapName(), text);
    }
    else if (ShellModel_Status(title, sizeof(title), text, sizeof(text)))
        PanelTitle(ImVec2(textX, textY), size.x - S(32.0f), title, text);

    ImGui::SetCursorScreenPos(ImVec2(position.x + S(10.0f), textY + S(54.0f)));
    if (map) {
        const char* tabs[] = { "Cutscenes", "Characters", cutscene ? "Commands" : "Objects" };
        if (Ui::Segmented("tabs", tabs, 3, &g_shell.tab)) {
            g_shell.filter[0] = '\0';
            g_shell.reveal = true;
        }
    }
    if (details) {
        ImVec2 start = ImGui::GetCursorScreenPos();
        float scale = Ui::Scale(), bottom = position.y + size.y - S(10.0f);
        ShellUi_SetInside(true);
        ShellModel_DrawList(start.x / scale, start.y / scale, (size.x - S(20.0f)) / scale, (bottom - start.y) / scale);
        ShellUi_SetInside(false);
    }
    else {
        ImGuiIO& io = ImGui::GetIO();
        bool focus = !io.WantTextInput && IsControlDown() && ImGui::IsKeyPressed(ImGuiKey_F, false);
        Ui::Filter("filter", g_shell.filter, sizeof(g_shell.filter), "Filter (Ctrl+F)", ImGui::GetContentRegionAvail().x, S(32.0f), focus);
        ImGui::BeginChild("items", ImVec2(0.0f, 0.0f), 0, ImGuiWindowFlags_NoNav);
        List();
        ImGui::EndChild();
    }
    Ui::EndPanel();
    ImGui::PopStyleVar();
}

// The options of the open view, as high as they are if there is room
static void RightPanel(ImVec2 position, ImVec2 size, ImTextureID blurred) {
    ImVec2 padding(S(16.0f), S(14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, padding.y));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(6.0f), S(4.0f)));
    size.y = ImMin(size.y, g_shell.optionsHeight + padding.y * 2.0f);
    Ui::BeginPanel("options", position, size, blurred, S(14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding.x, 0.0f));
    ImGui::BeginChild("items", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    float top = ImGui::GetCursorPosY();
    ImGui::BeginGroup();
    Actions::Options();
    ImGui::EndGroup();
    g_shell.optionsHeight = std::ceil(ImGui::GetItemRectSize().y + top);
    ImGui::EndChild();
    Ui::EndPanel();
    ImGui::PopStyleVar(2);
}

// Over everything else, which is darkened and left without the mouse and the keyboard
static void SettingsPanel(ImVec2 display) {
    float shown = Ui::Animate(5, g_shell.settings ? 1.0f : 0.0f, 0.18f);
    if (shown <= 0.0f)
        return;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, shown);
    ImGui::SetNextWindowPos(ImVec2(0.0f, S(TITLE_HEIGHT)));
    ImGui::SetNextWindowSize(ImVec2(display.x, display.y - S(TITLE_HEIGHT)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("dark", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0.0f, S(TITLE_HEIGHT)), display, Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.45f)));
    if (ImGui::InvisibleButton("outside", ImGui::GetContentRegionAvail()) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        g_shell.settings = false;
    ImGui::End();

    static float height = 0.0f;     // Of the contents in the last frame
    ImVec2 padding(S(20.0f), S(18.0f)), size(S(380.0f), height + padding.y * 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(6.0f), S(4.0f)));
    Ui::BeginPanel("settings", ImVec2(std::floor((display.x - size.x) * 0.5f), std::floor((display.y - size.y) * 0.5f)), size, 0, S(14.0f));
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImGui::BeginGroup();
    float width = ImGui::GetContentRegionAvail().x;
    ImVec2 start = ImGui::GetCursorPos(), close(S(30.0f), S(28.0f));
    Ui::Text(ImGui::GetWindowDrawList(), Ui::fontBold, 18.0f, ImGui::GetCursorScreenPos(), Ui::Color(Ui::theme.text), "Settings");
    ImGui::SetCursorPos(ImVec2(start.x + width - close.x, start.y - S(3.0f)));
    if (Ui::IconButton("close", GLYPH_CLOSE, close, "Close (Escape)"))
        g_shell.settings = false;
    ImGui::SetCursorPos(ImVec2(start.x, start.y + S(40.0f)));

    Ui::Heading("Appearance");
    Ui::Toggle("Glass", &Ui::theme.glass, "Blur the scene behind the panels");
    Ui::Toggle("Frame rate", &g_kept.fps, "Show the frames per second, and the average and the longest frame, over the scene");
    float opacity = g_kept.opacity * 100.0f;
    if (Ui::Slider("Opacity", &opacity, 20.0f, 95.0f, "%.0f %%"))
        g_kept.opacity = opacity / 100.0f;
    ImGui::Dummy(ImVec2(0.0f, S(2.0f)));
    for (int i = 0; i < IM_ARRAYSIZE(g_accents); i++) {
        if (i > 0)
            ImGui::SameLine(0.0f, S(6.0f));
        ImGui::PushID(i);
        if (Ui::Swatch("accent", g_accents[i], g_kept.accent == i))
            g_kept.accent = i;
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0.0f, S(12.0f)));

    Ui::Heading("Game");
    const char* game = GameInstall_Folder();
    const char* text = AppActions_IsGameNotFound() ? "The folder has no files of Shenmue I" : game != nullptr ? game : "Shenmue I not found";
    ImVec2 line = ImGui::GetCursorScreenPos();
    Ui::TextCut(ImGui::GetWindowDrawList(), Ui::fontText, 13.0f, line, width, Ui::Color(Ui::theme.text), text);
    ImGui::Dummy(ImVec2(width, S(22.0f)));
    Ui::Tooltip(game);
    if (Ui::Button("game", GLYPH_GAME, "Select its folder...", S(180.0f)))
        g_shell.command = COMMAND_GAME;
    ImGui::Dummy(ImVec2(0.0f, S(12.0f)));

    Ui::Heading("Options");
    if (Ui::Button("restore", GLYPH_RESTORE, "Restore defaults", S(180.0f), "Appearance, panels, volume, and the options of all the views"))
        Settings_RestoreDefaults();
    ImGui::EndGroup();
    height = std::ceil(ImGui::GetItemRectSize().y);
    Ui::EndPanel();
    ImGui::PopStyleVar(3);
}

// In seconds with hundredths when the whole is short (a motion), as minutes and seconds if not
static void FormatFrame(char* text, size_t size, uint32_t frame) {
    float rate = g_shell.barRate > 0.0f ? g_shell.barRate : 30.0f, time = frame / rate;
    uint32_t seconds = (uint32_t)time;
    if (g_kept.frames)
        std::snprintf(text, size, "%u", frame);
    else if (g_shell.barDuration / rate < 10.0f)
        std::snprintf(text, size, "%.2f", time);
    else
        std::snprintf(text, size, "%u:%02u", seconds / 60, seconds % 60);
}

static const float BAR_GAP = 14.0f, BAR_BUTTON = 34.0f;

static float BarPadding() {
    return S(BAR_HEIGHT * 0.5f - 20.0f);
}

// Of the actions at the start of the bar, with the volume after them
static float BarStartWidth() {
    return Actions::PlaybackWidth() + (g_shell.barSound ? S(BAR_BUTTON) : 0.0f);
}

// Of the switches at the end of the bar, with the one of the timeline
static float BarEndWidth() {
    return Actions::PlaybackEndWidth() + (g_shell.positionBar && g_shell.barTimeline ? S(BAR_BUTTON) : 0.0f);
}

// The bar of the volume, over its button (at min and max) while the mouse is on either of them or between them. top: of the
// row of the button
static void VolumePanel(ImVec2 min, ImVec2 max, float top, bool hovered, ImTextureID blurred) {
    ImVec2 size(S(44.0f), S(150.0f));
    ImVec2 position(std::floor((min.x + max.x - size.x) * 0.5f), std::floor(top - S(6.0f) - size.y));
    ImVec2 corner(position.x + size.x, max.y);
    g_shell.volume = hovered || (g_shell.volume && ImGui::IsMouseHoveringRect(position, corner, false));
    float shown = Ui::Animate(9, g_shell.volume ? 1.0f : 0.0f);
    if (shown <= 0.0f)
        return;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * shown);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    Ui::BeginPanel("volume", position, size, blurred, S(12.0f));
    ImGui::PopStyleVar();
    // Over the timeline
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    float value = g_kept.muted ? 0.0f : g_kept.volume;
    ImGui::SetCursorPos(ImVec2((size.x - S(20.0f)) * 0.5f, S(34.0f)));
    bool dragged = Ui::VerticalBar("bar", &value, size.y - S(50.0f));
    if (ImGui::IsItemActivated())
        g_shell.volumeBefore = g_kept.volume;
    if (dragged) {
        g_shell.volume = true;
        g_kept.muted = value < VOLUME_MIN;
        g_kept.volume = g_kept.muted ? g_shell.volumeBefore : value;
    }
    char text[8];
    std::snprintf(text, sizeof(text), "%.0f%%", value * 100.0f);
    Ui::TextCentered(ImGui::GetWindowDrawList(), Ui::fontText, 12.0f, ImVec2(position.x + size.x * 0.5f, position.y + S(17.0f)),
        Ui::Color(Ui::theme.text), text);
    Ui::EndPanel();
    ImGui::PopStyleVar();
}

// The width of the bar in the room that it has: the actions, and the position of what the view plays
static float PlaybackBarWidth(float room) {
    float end = BarEndWidth(), width = BarPadding() * 2.0f + BarStartWidth() + (end > 0.0f ? end + S(BAR_GAP) : 0.0f);
    return std::floor(ImMin(g_shell.positionBar ? ImMax(S(720.0f), width + S(360.0f)) : width, room));
}

// The actions at the bottom, and the timeline over them (timeline: how much of it is shown, 0 to 1)
static void PlaybackBar(ImVec2 position, ImVec2 size, ImTextureID blurred, float timeline) {
    float row = S(BAR_HEIGHT), top = size.y - row;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    Ui::BeginPanel("playback", position, size, blurred, row * 0.5f - S(12.0f) * timeline);
    ImGui::PopStyleVar();
    float padding = BarPadding();
    ImGui::SetCursorPos(ImVec2(padding, top));
    Actions::Playback(row);
    float end = size.x - padding - BarEndWidth();
    ImGui::SetCursorPos(ImVec2(size.x - padding - Actions::PlaybackEndWidth(), top));
    Actions::PlaybackEnd(row);
    ImVec2 volumeMin, volumeMax;
    bool volumeHovered = false;
    if (g_shell.barSound) {
        const char* icon = g_kept.muted ? GLYPH_MUTED : g_kept.volume < 0.5f ? GLYPH_VOLUME_LOW : GLYPH_VOLUME;
        ImGui::SetCursorPos(ImVec2(padding + Actions::PlaybackWidth(), top + (row - S(BAR_BUTTON)) * 0.5f));
        // Without tooltip: its bar opens there
        if (Ui::IconButton("volume", icon, ImVec2(S(BAR_BUTTON), S(BAR_BUTTON)), nullptr))
            g_kept.muted = !g_kept.muted;
        volumeHovered = ImGui::IsItemHovered();
        volumeMin = ImGui::GetItemRectMin();
        volumeMax = ImGui::GetItemRectMax();
    }

    uint32_t frame, duration;
    ShellModel_Position now;
    bool seeking = false, open = ShellModel_Playback(&now);
    if (open) {
        g_shell.barFrame = now.frame;
        g_shell.barDuration = now.duration;
        g_shell.barRate = now.rate;
        g_shell.barTimeline = now.timeline;
        g_shell.barSeekable = now.seekable;
    }
    if (g_shell.positionBar) {
        frame = g_shell.barFrame;
        duration = g_shell.barDuration;
        ImGui::SetCursorPos(ImVec2(end, top + (row - S(BAR_BUTTON)) * 0.5f));
        if (g_shell.barTimeline && Ui::IconButton("timeline", GLYPH_TIMELINE, ImVec2(S(BAR_BUTTON), S(BAR_BUTTON)), "Timeline", g_kept.timeline))
            g_kept.timeline = !g_kept.timeline;

        char now[16], total[16];
        FormatFrame(now, sizeof(now), frame < duration ? frame : duration);
        FormatFrame(total, sizeof(total), duration);
        ImVec2 text = Ui::TextSize(Ui::fontText, 13.0f, "00:00");
        float y = std::floor(top + (row - text.y) * 0.5f);
        float x = padding + BarStartWidth() + S(10.0f);
        end -= S(8.0f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(position.x + x, position.y + y), Ui::Color(Ui::theme.text), now);
        Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(position.x + end - text.x, position.y + y), Ui::Color(Ui::theme.muted), total);
        ImGui::SetCursorPos(ImVec2(x - S(4.0f), top + (row - S(26.0f)) * 0.5f));
        if (ImGui::InvisibleButton("units", ImVec2(text.x + S(8.0f), S(26.0f))))
            g_kept.frames = !g_kept.frames;
        Ui::Tooltip(g_kept.frames ? "Show the time" : "Show the frames");
        float barX = x + text.x + S(10.0f), barWidth = end - text.x - S(14.0f) - barX;
        float fraction = duration > 0 ? (float)frame / duration : 0.0f;
        if (barWidth > S(20.0f)) {
            ImGui::SetCursorPos(ImVec2(barX, top + (row - S(20.0f)) * 0.5f));
            ImGui::BeginDisabled(!g_shell.barSeekable);
            seeking = Ui::SeekBar("seek", &fraction, barWidth) && g_shell.barSeekable;
            ImGui::EndDisabled();
        }
        if (timeline > 0.0f && open) {
            float scale = Ui::Scale(), left = position.x + S(18.0f), lanesTop = position.y + S(14.0f), height = S(TIMELINE_HEIGHT - 12.0f), timeWidth;
            // It comes out from behind the actions
            ImGui::PushClipRect(position, ImVec2(position.x + size.x, position.y + top), true);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * timeline);
            float timeX = ShellModel_DrawTimeline(left / scale, lanesTop / scale, (size.x - S(36.0f)) / scale, height / scale, &timeWidth) * scale;
            timeWidth *= scale;
            ImGui::SetCursorScreenPos(ImVec2(timeX, lanesTop));
            ImGui::InvisibleButton("lanes", ImVec2(ImMax(timeWidth, 1.0f), height));
            if (ImGui::IsItemActive()) {
                fraction = ImClamp((ImGui::GetIO().MousePos.x - timeX) / timeWidth, 0.0f, 1.0f);
                seeking = true;
            }
            ImGui::PopStyleVar();
            ImGui::PopClipRect();
        }
        if (open)
            ShellModel_Seek((uint32_t)(fraction * duration + 0.5f), seeking);
    }
    Ui::EndPanel();
    if (g_shell.barSound)
        VolumePanel(volumeMin, volumeMax, position.y + top, volumeHovered, blurred);
}

static void Shortcuts(void) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || g_shell.settings || !IsControlDown())
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_O, false))
        g_shell.command = COMMAND_OPEN;
    if (ImGui::IsKeyPressed(ImGuiKey_S, false) && AppActions_ExportName() != nullptr)
        g_shell.command = COMMAND_EXPORT;
    if (ImGui::IsKeyPressed(ImGuiKey_B, false))
        g_kept.left = g_kept.right = !(g_kept.left || g_kept.right);
    if (ImGui::IsKeyPressed(ImGuiKey_H, false) && ShellModel_OpenView() != nullptr)
        g_shell.command = COMMAND_HOME;
}

static void RunCommand(void) {
    Command command = g_shell.command;
    g_shell.command = COMMAND_NONE;
    if (command == COMMAND_OPEN)
        FileOpen_Dialog();
    else if (command == COMMAND_RECENT)
        FileOpen_Open(g_shell.recent);
    else if (command == COMMAND_EXPORT)
        AppActions_Export();
    else if (command == COMMAND_GAME) {
        Home_Wait();
        AppActions_ChooseGame();
    }
    else if (command == COMMAND_EXTRACT)
        AppActions_ExtractTAD();
    else if (command == COMMAND_HOME)
        Views_CloseAll();
    else if (command == COMMAND_HOME_OPEN)
        Home_Open();
}

// The actions of the open view, which are shown by the panels. They can change the open view
static void UpdateActions(void) {
    const void* view = ShellModel_OpenView();
    Toolbar_Begin();
    Views_Toolbar();
    Toolbar_End();
    if (view == ShellModel_OpenView())
        return;
    // Those of the new one, without the key that opened it
    bool blocked = Input_IsBlocked();
    Input_SetBlocked(true);
    Toolbar_Begin();
    Views_Toolbar();
    Toolbar_End();
    Input_SetBlocked(blocked);
}

// The frames per second, and the average and the longest frame, of the last half second, over the scene with their right top corner at corner
static void Fps(ImVec2 corner) {
    static float elapsed = 0.0f, longest = 0.0f, shownAverage = 0.0f, shownLongest = 0.0f;
    static int frames = 0;
    float frame = GetFrameTime();
    longest = ImMax(longest, frame);
    elapsed += frame;
    frames++;
    if (elapsed >= 0.5f) {
        shownAverage = elapsed / (float)frames;
        shownLongest = longest;
        elapsed = longest = 0.0f;
        frames = 0;
    }
    // Of the same frames as the average, not those of GetFPS, so that they agree
    float fps = shownAverage > 0.0f ? 1.0f / shownAverage : 0.0f;
    const char* text = TextFormat("%.0f fps  \xC2\xB7  %.1f ms (max %.1f)", fps, shownAverage * 1000.0f, shownLongest * 1000.0f);
    ImVec2 size = Ui::TextSize(Ui::fontText, 13.0f, text);
    ImVec2 position(std::floor(corner.x - size.x - S(6.0f)), std::floor(corner.y + S(4.0f)));
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(position.x + 1.0f, position.y + 1.0f), Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.6f)), text);
    Ui::Text(draw, Ui::fontText, 13.0f, position, Ui::Color(Ui::theme.text, 0.75f), text);
}

// The size of the window from that of the headless mode without --size, 1 if it isn't smaller: the pictures of the home
// screen are made in a small one, where the panels, which aren't in them, would leave less room to fit a model
static float SmallWindow(void) {
    return Headless_IsActive() ? ImMin(1.0f, (float)GetScreenWidth() / 1280.0f) : 1.0f;
}

// The panels come in from their side of the window, and leave by it: the playback bar from the bottom. scene: they are over it, if not the view leaves room for
// them
static void Panels(ImVec2 display, bool map, bool scene, ImTextureID blurred) {
    ImGuiIO& io = ImGui::GetIO();
    bool moved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsAnyMouseDown() || io.MouseWheel != 0.0f;
    ShellModel_Position now = {};
    bool position = ShellModel_Playback(&now), playing = position && now.playing;
    bool cutscene = scene && position && ShellModel_IsCutscene();
    // Only the cutscenes are watched without the panels
    g_shell.idle = moved || !playing || !cutscene || io.WantTextInput || g_shell.settings ? 0.0f : g_shell.idle + io.DeltaTime;
    bool awake = g_shell.idle < IDLE_SECONDS;

    float margin = S(MARGIN), top = S(TITLE_HEIGHT) + S(4.0f);
    bool hasOptions = Actions::HasOptions(), hasBar = Actions::HasPlayback();
    if (hasBar) {
        g_shell.positionBar = position;
        g_shell.barSound = ShellModel_HasSound();
    }
    bool details = !map || g_shell.tab == TAB_DETAILS;
    bool hasList = ShellModel_HasList();
    float left = Ui::Animate(1, hasList && g_kept.left && awake ? 1.0f : 0.0f, 0.28f);
    float right = Ui::Animate(2, hasOptions && g_kept.right && awake ? 1.0f : 0.0f, 0.28f);
    float bar = Ui::Animate(3, hasBar && awake ? 1.0f : 0.0f, 0.28f);
    float timeline = Ui::Animate(6, g_kept.timeline && g_shell.positionBar && g_shell.barTimeline ? 1.0f : 0.0f, 0.24f);
    ImVec2 leftSize(std::floor(S(LIST_WIDTH) + S(DETAILS_WIDTH - LIST_WIDTH) * Ui::Animate(7, details ? 1.0f : 0.0f, 0.2f)), display.y - top - margin);
    ImVec2 rightSize(S(OPTIONS_WIDTH), leftSize.y);

    // The bar is in the middle of the window, whatever panels are shown. When it would be too short between them, and with
    // the timeline, it is wider and the panels end above it
    float whole = display.x - 2.0f * margin, between = display.x - 2.0f * (S(details ? DETAILS_WIDTH : LIST_WIDTH) + margin * 2.0f);
    float alone = PlaybackBarWidth(whole);
    bool narrow = between < ImMin(alone, S(480.0f));
    float under = Ui::Animate(8, narrow ? 1.0f : 0.0f, 0.24f);
    ImVec2 barSize(ImMin(alone, std::floor(between)), std::floor(S(BAR_HEIGHT) + S(TIMELINE_HEIGHT) * timeline));
    barSize.x = std::floor(ImLerp(ImLerp(ImMax(barSize.x, 1.0f), alone, under), whole, timeline));
    leftSize.y -= std::floor((barSize.y + margin) * bar * ImMax(under, timeline));
    rightSize.y = leftSize.y;
    g_shell.right = right;
    g_shell.barHeight = (barSize.y + margin) * bar / Ui::Scale();
    g_shell.leftCover = (leftSize.x + margin) * left / Ui::Scale();
    // The options are usually shorter than the list
    bool low = top + g_shell.optionsHeight > display.y / SmallWindow() * 0.6f;
    g_shell.rightCover = low ? (rightSize.x + margin) * right / Ui::Scale() : 0.0f;

    if (left > 0.0f && hasList) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, left);
        LeftPanel(ImVec2(std::floor(margin - (leftSize.x + margin) * (1.0f - left) * 0.35f), top), leftSize, blurred, map, cutscene);
        ImGui::PopStyleVar();
    }
    if (right > 0.0f && hasOptions) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, right);
        RightPanel(ImVec2(std::floor(display.x - margin - rightSize.x + (rightSize.x + margin) * (1.0f - right) * 0.35f), top), rightSize, blurred);
        ImGui::PopStyleVar();
    }
    if (bar > 0.0f) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, bar);
        PlaybackBar(ImVec2(std::floor((display.x - barSize.x) * 0.5f), std::floor(display.y - (margin + barSize.y) * bar)), barSize, blurred, timeline);
        ImGui::PopStyleVar();
    }
    if (scene && g_kept.fps)
        Fps(ImVec2(display.x - margin - (rightSize.x + margin) * (hasOptions ? right : 0.0f), top));
}

void Shell_Draw(void) {
    if (!Input_IsBlocked())
        RunCommand();
    KeepPlacement();
    Ui::SetScale(GetWindowScaleDPI().y);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    // The fixed time of the headless mode, and no jump after loading
    io.DeltaTime = ImClamp(FrameTime_Get(), 0.0001f, 0.1f);
    ImGui::NewFrame();
    Ui::UpdateAccent(g_accents[g_kept.accent]);
    Ui::theme.tint.w = g_kept.opacity;
    Input_SetMouseTaken(io.WantCaptureMouse);
    if (io.WantTextInput || g_shell.settings)
        Input_SetTyping();

    ImVec2 display = io.DisplaySize;
    Shortcuts();
    UpdateActions();
    int width = (int)display.x, height = (int)display.y;
    // The lists of the map only while it or one of its cutscenes is shown, not its program
    bool map = ShellModel_Update() && ShellModel_ShowsMap(), scene = ShellModel_IsScene();
    if (map && g_shell.version != ShellModel_Version()) {
        g_shell.version = ShellModel_Version();
        g_shell.selected[0] = g_shell.selected[1] = -1;
        g_shell.filter[0] = '\0';
        g_shell.coverFrames = 3;
        g_shell.cover = false;
    }
    int playing = ShellModel_PlayingCutscene();
    if (playing != g_shell.playing) {
        g_shell.playing = playing;
        g_shell.reveal = true;
        if (playing >= 0)
            g_shell.selected[TAB_CUTSCENES] = playing;
    }
    // It leaves with the panels, but it still moves the window
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImMax(Ui::Animate(4, scene && g_shell.idle >= IDLE_SECONDS ? 0.0f : 1.0f, 0.28f), 0.004f));
    TitleBar(display, map, scene);
    ImGui::PopStyleVar();
    Panels(display, map, scene, scene ? TextureId(Glass_Texture(width, height)) : 0);
    // Without an open file, the catalog of the game
    if (ShellModel_OpenView() == nullptr) {
        // Nothing is drawn in it here: its samples take tens of MB, and it is created again with the next view
        SceneBuffer_Unload();
        HomeRequest request = Home_Draw(display, S(TITLE_HEIGHT));
        if (request != HOME_NONE && g_shell.command == COMMAND_NONE)
            g_shell.command = request == HOME_OPEN ? COMMAND_HOME_OPEN : request == HOME_CHOOSE_GAME ? COMMAND_GAME : COMMAND_OPEN;
    }
    SettingsPanel(display);
    // Squared, as the ear hears the levels
    AudioOutput_SetVolume(g_kept.muted ? 0.0f : g_kept.volume * g_kept.volume);

    // The scene, under the interface; alone in the whole window for a thumbnail of the headless mode
    bool bare = Headless_Bare();
    float part = SmallWindow();
    ShellModel_Insets insets = { TITLE_HEIGHT * part, g_shell.leftCover * part, g_shell.rightCover * part,
        (OPTIONS_WIDTH + MARGIN) * g_shell.right * part, g_shell.barHeight * part, 8.0f * part };
    if (bare)
        insets = ShellModel_Insets {};
    ShellModel_DrawView(&insets);
    if (!bare)
        Tooltip_Draw();
    rlDrawRenderBatchActive();
    if (scene && !bare) {
        Glass_Capture(width, height);
        if (g_shell.coverFrames > 0 && --g_shell.coverFrames == 0)
            g_shell.cover = Glass_SaveCover(COVER_WIDTH, COVER_HEIGHT);
    }
    ImGui::Render();
    if (!bare)
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    Input_EndFrame();
}
