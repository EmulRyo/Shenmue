#include <cmath>
#include <cstdint>
#include <cstdio>
#include <raylib.h>
#include <rlgl.h>
#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "shell/glass.h"
#include "shell/shell.h"
#include "shell/shellModel.h"
#include "shell/widgets.h"
#include "shell/windowFrame.h"

// The headers of the application are C
extern "C" {
#include "app/fileOpen.h"
#include "core/frameTime.h"
#include "ui/input.h"
bool AUTHView_IsOpen(void);
void AUTHView_Close(void);
bool AUTHView_Seek(uint32_t frame);
bool AUTHView_SetPlaying(bool playing);
bool AUTHView_Playback(uint32_t* frame, uint32_t* duration, bool* playing);
void AUTHView_SetCutsceneCamera(bool cutscene);
bool AUTHView_HasCutsceneCamera(void);
}

using Ui::S;

static const float TITLE_HEIGHT = 46.0f;
static const float MARGIN = 12.0f;
static const float IDLE_SECONDS = 2.5f;     // Without moving the mouse, for the panels to leave a cutscene
static const int COVER_WIDTH = 640, COVER_HEIGHT = 360;
static const int COVER_FRAMES = 45;         // After a cutscene starts, for its first image to be seen

static const ImVec4 g_accents[] = {
    ImVec4(0.373f, 0.702f, 0.604f, 1.0f), ImVec4(0.878f, 0.643f, 0.345f, 1.0f), ImVec4(0.478f, 0.655f, 0.878f, 1.0f),
    ImVec4(0.847f, 0.443f, 0.443f, 1.0f),
};

static struct {
    bool        frame;          // The title bar is ours, not of the system
    int         accent;
    bool        left, right;    // Panels shown
    int         tab;            // Cutscenes or characters
    char        filter[64];
    int64_t     selected[2];    // Index of the cutscene and of the character, -1 if none
    float       idle;           // Seconds without moving the mouse
    uint32_t    version;        // Of the map of the panels
    int         coverFrames;    // Until the cover is taken, 0 if it was
    bool        cover;          // There is a cover of the open map
    float       bar;            // How much the playback bar is shown, 0 to 1
} g_shell = { false, 0, true, true, 0, "", { -1, -1 }, 0.0f, 0, 0, false, 0.0f };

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
    return true;
}

void Shell_Shutdown(void) {
    Glass_Unload();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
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

// The actions, the name of the map in the middle and the buttons of the window, over a shadow that fades into the scene
static void TitleBar(ImVec2 display, bool map) {
    float height = S(TITLE_HEIGHT);
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(display.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("title", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (map) {
        ImU32 dark = Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.55f)), clear = Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(display.x, height * 2.0f), dark, dark, clear, clear);
    }

    ImVec2 button(S(34.0f), S(32.0f));
    float y = (height - button.y) * 0.5f;
    ImGui::SetCursorPos(ImVec2(S(MARGIN), y));
    if (Ui::IconButton("open", ICON_OPEN, button, "Open a file (Ctrl+O)"))
        FileOpen_Dialog();
    if (map) {
        ImGui::SameLine(0.0f, S(2.0f));
        if (Ui::IconButton("left", ICON_PANEL, button, "List (Tab: all the panels)", g_shell.left))
            g_shell.left = !g_shell.left;
        ImGui::SameLine(0.0f, S(2.0f));
        if (Ui::IconButton("right", ICON_PANEL_END, button, "Options", g_shell.right))
            g_shell.right = !g_shell.right;
    }
    ImVec2 toolsEnd(ImGui::GetItemRectMax().x, height);

    const char* title = map ? ShellModel_MapName() : "Shenmue";
    const char* detail = map ? ShellModel_MapArea() : "";
    ImVec2 titleSize = Ui::TextSize(Ui::fontBold, 14.0f, title), detailSize = Ui::TextSize(Ui::fontText, 13.0f, detail);
    float gap = detail[0] != '\0' ? S(8.0f) : 0.0f;
    float x = (display.x - titleSize.x - gap - detailSize.x) * 0.5f;
    Ui::Text(draw, Ui::fontBold, 14.0f, ImVec2(x, (height - titleSize.y) * 0.5f), Ui::Color(Ui::theme.text), title);
    Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(x + titleSize.x + gap, (height - detailSize.y) * 0.5f), Ui::Color(Ui::theme.muted), detail);

    if (g_shell.frame) {
        float width = S(42.0f), edge = S(4.0f);
        ImVec2 close(display.x - width - edge, 0.0f), maximize(close.x - width, 0.0f), minimize(maximize.x - width, 0.0f);
        CaptionButton(CAPTION_MINIMIZE, minimize, ImVec2(maximize.x, height));
        CaptionButton(CAPTION_MAXIMIZE, maximize, ImVec2(close.x, height));
        CaptionButton(CAPTION_CLOSE, close, ImVec2(display.x, height));
        WindowFrame_Rect controls[3] = {
            ToRect(ImVec2(S(MARGIN), 0.0f), toolsEnd), ToRect(minimize, ImVec2(maximize.x, height)), ToRect(close, ImVec2(display.x, height)),
        };
        WindowFrame_SetTitleBar((int)height, controls, 3, ToRect(maximize, ImVec2(close.x, height)));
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

// The cover of the map, which fades into the glass under its name, and the list
static void LeftPanel(ImVec2 position, ImVec2 size, ImTextureID blurred) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10.0f), S(10.0f)));
    float rounding = S(14.0f);
    Ui::BeginPanel("list", position, size, blurred, rounding);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float coverHeight = 0.0f;
    if (g_shell.cover) {
        coverHeight = std::floor(size.x * COVER_HEIGHT / COVER_WIDTH);
        ImVec2 min(position.x + 1.0f, position.y + 1.0f), max(position.x + size.x - 1.0f, position.y + coverHeight);
        Ui::FadedImage(draw, TextureId(Glass_Cover()), min, max, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f), rounding - 1.0f, 0.30f);
    }
    float textY = position.y + (coverHeight > 0.0f ? coverHeight - S(44.0f) : S(12.0f));
    float textX = position.x + S(16.0f), textWidth = size.x - S(32.0f);
    Ui::TextCut(draw, Ui::fontBold, 20.0f, ImVec2(textX, textY), textWidth, Ui::Color(Ui::theme.text), ShellModel_MapName());
    uint32_t cutscenes, characters;
    ShellModel_Cutscenes(&cutscenes);
    ShellModel_Characters(&characters);
    char text[96];
    std::snprintf(text, sizeof(text), "%u cutscenes, %u characters", cutscenes, characters);
    Ui::TextCut(draw, Ui::fontText, 13.0f, ImVec2(textX, textY + S(27.0f)), textWidth, Ui::Color(Ui::theme.muted), text);

    ImGui::SetCursorScreenPos(ImVec2(position.x + S(10.0f), textY + S(54.0f)));
    const char* tabs[] = { "Cutscenes", "Characters" };
    if (Ui::Segmented("tabs", tabs, 2, &g_shell.tab))
        g_shell.filter[0] = '\0';
    ImGui::SetNextItemWidth(-1.0f);
    ImVec2 field = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(34.0f), S(8.0f)));
    ImGui::InputTextWithHint("##filter", "Filter", g_shell.filter, sizeof(g_shell.filter));
    ImGui::PopStyleVar();
    Ui::TextCentered(draw, Ui::fontIcons, 13.0f, ImVec2(field.x + S(18.0f), field.y + ImGui::GetItemRectSize().y * 0.5f), Ui::Color(Ui::theme.muted), ICON_SEARCH);
    ImGui::BeginChild("items", ImVec2(0.0f, 0.0f), 0, ImGuiWindowFlags_NoNav);
    List();
    ImGui::EndChild();
    Ui::EndPanel();
    ImGui::PopStyleVar();
}

static void RightPanel(ImVec2 position, ImVec2 size, ImTextureID blurred) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(16.0f), S(14.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(6.0f), S(4.0f)));
    Ui::BeginPanel("options", position, size, blurred, S(14.0f));
    ShellModel_Options options;
    if (ShellModel_MapOptions(&options)) {
        Ui::Heading("Scene");
        Ui::Toggle("Sky", options.sky);
        Ui::Toggle("Rain and snow", options.weather);
        Ui::Toggle("Models of the date", options.date);
        Ui::Toggle("Lights of the characters", options.lights);
        ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
    }
    Ui::Heading("Appearance");
    Ui::Toggle("Glass", &Ui::theme.glass);
    float opacity = Ui::theme.tint.w * 100.0f;
    if (Ui::Slider("Opacity", &opacity, 20.0f, 95.0f, "%.0f %%"))
        Ui::theme.tint.w = opacity / 100.0f;
    ImGui::Dummy(ImVec2(0.0f, S(2.0f)));
    for (int i = 0; i < IM_ARRAYSIZE(g_accents); i++) {
        if (i > 0)
            ImGui::SameLine(0.0f, S(6.0f));
        ImGui::PushID(i);
        if (Ui::Swatch("accent", g_accents[i], g_shell.accent == i))
            g_shell.accent = i;
        ImGui::PopID();
    }
    Ui::EndPanel();
    ImGui::PopStyleVar(2);
}

static void FormatFrame(char* text, size_t size, uint32_t frame) {
    uint32_t seconds = frame / 30;
    std::snprintf(text, size, "%u:%02u", seconds / 60, seconds % 60);
}

static void PlaybackBar(ImVec2 position, ImVec2 size, ImTextureID blurred) {
    uint32_t frame, duration;
    bool playing;
    if (!AUTHView_Playback(&frame, &duration, &playing))
        return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    Ui::BeginPanel("playback", position, size, blurred, size.y * 0.5f);
    ImGui::PopStyleVar();
    float radius = S(20.0f), padding = (size.y - radius * 2.0f) * 0.5f;
    ImGui::SetCursorPos(ImVec2(padding, padding));
    if (Ui::PlayButton("play", playing, radius))
        AUTHView_SetPlaying(!playing);

    char now[16], total[16];
    FormatFrame(now, sizeof(now), frame < duration ? frame : duration);
    FormatFrame(total, sizeof(total), duration);
    ImVec2 text = Ui::TextSize(Ui::fontText, 13.0f, "00:00");
    float centerY = position.y + size.y * 0.5f;
    ImVec2 button(S(36.0f), S(36.0f));
    float x = padding + radius * 2.0f + S(14.0f);
    float end = size.x - padding - button.x * 2.0f - S(10.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(position.x + x, centerY - text.y * 0.5f), Ui::Color(Ui::theme.text), now);
    Ui::Text(draw, Ui::fontText, 13.0f, ImVec2(position.x + end - text.x, centerY - text.y * 0.5f), Ui::Color(Ui::theme.muted), total);
    float barX = x + text.x + S(10.0f), barWidth = end - text.x - S(14.0f) - barX;
    ImGui::SetCursorPos(ImVec2(barX, (size.y - S(20.0f)) * 0.5f));
    float fraction = duration > 0 ? (float)frame / duration : 0.0f;
    if (Ui::SeekBar("seek", &fraction, barWidth))
        AUTHView_Seek((uint32_t)(fraction * duration));

    ImGui::SetCursorPos(ImVec2(end + S(10.0f), (size.y - button.y) * 0.5f));
    if (Ui::IconButton("camera", ICON_CAMERA, button, "Camera of the cutscene (V)", AUTHView_HasCutsceneCamera()))
        AUTHView_SetCutsceneCamera(!AUTHView_HasCutsceneCamera());
    ImGui::SameLine(0.0f, 0.0f);
    if (Ui::IconButton("back", ICON_MAP, button, "Back to the map (Backspace)"))
        AUTHView_Close();
    Ui::EndPanel();
}

// Without an open file
static void Welcome(ImVec2 display) {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImU32 top = IM_COL32(30, 34, 40, 255), bottom = IM_COL32(16, 17, 20, 255);
    draw->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), display, top, top, bottom, bottom);
    ImVec2 center(display.x * 0.5f, display.y * 0.5f);
    Ui::TextCentered(draw, Ui::fontBold, 34.0f, ImVec2(center.x, center.y - S(34.0f)), Ui::Color(Ui::theme.text), "Shenmue");
    Ui::TextCentered(draw, Ui::fontText, 15.0f, ImVec2(center.x, center.y + S(4.0f)), Ui::Color(Ui::theme.muted),
        "Open the mapinfo.bin of a map, or drop it here");
}

static void Shortcuts(bool map) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput)
        return;
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false))
        FileOpen_Dialog();
    if (map && ImGui::IsKeyPressed(ImGuiKey_Tab, false))
        g_shell.left = g_shell.right = !(g_shell.left || g_shell.right);
    uint32_t frame, duration;
    bool playing;
    if (!AUTHView_Playback(&frame, &duration, &playing))
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
        AUTHView_SetPlaying(!playing);
    if (ImGui::IsKeyPressed(ImGuiKey_V, false))
        AUTHView_SetCutsceneCamera(!AUTHView_HasCutsceneCamera());
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
        AUTHView_Close();
}

// The panels come in from their side of the window, and leave by it
static void Panels(ImVec2 display, ImTextureID blurred) {
    ImGuiIO& io = ImGui::GetIO();
    bool moved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsAnyMouseDown() || io.MouseWheel != 0.0f;
    uint32_t frame, duration;
    bool playing = false;
    bool cutscene = AUTHView_Playback(&frame, &duration, &playing);
    g_shell.idle = moved || !playing || io.WantTextInput ? 0.0f : g_shell.idle + io.DeltaTime;
    bool awake = g_shell.idle < IDLE_SECONDS;

    float margin = S(MARGIN), top = S(TITLE_HEIGHT) + S(4.0f);
    float left = Ui::Animate(1, g_shell.left && awake ? 1.0f : 0.0f, 0.28f);
    float right = Ui::Animate(2, g_shell.right && awake ? 1.0f : 0.0f, 0.28f);
    float bar = Ui::Animate(3, cutscene && awake ? 1.0f : 0.0f, 0.28f);
    g_shell.bar = cutscene ? bar : 0.0f;
    ImVec2 leftSize(S(296.0f), display.y - top - margin), rightSize(S(256.0f), S(344.0f));
    if (left > 0.0f) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, left);
        LeftPanel(ImVec2(std::floor(margin - (leftSize.x + margin) * (1.0f - left) * 0.35f), top), leftSize, blurred);
        ImGui::PopStyleVar();
    }
    if (right > 0.0f) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, right);
        RightPanel(ImVec2(std::floor(display.x - margin - rightSize.x + (rightSize.x + margin) * (1.0f - right) * 0.35f), top), rightSize, blurred);
        ImGui::PopStyleVar();
    }
    if (bar > 0.0f && cutscene) {
        // Centered in the room that the list leaves
        float start = margin + (leftSize.x + margin) * left, room = display.x - start - margin;
        ImVec2 size(std::floor(ImMin(S(680.0f), room)), S(56.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, bar);
        PlaybackBar(ImVec2(std::floor(start + (room - size.x) * 0.5f), std::floor(display.y - margin - size.y + S(30.0f) * (1.0f - bar))), size, blurred);
        ImGui::PopStyleVar();
    }
}

void Shell_Draw(void) {
    Ui::SetScale(GetWindowScaleDPI().y);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    // The fixed time of the headless mode, and no jump after loading
    io.DeltaTime = ImClamp(FrameTime_Get(), 0.0001f, 0.1f);
    ImGui::NewFrame();
    Ui::UpdateAccent(g_accents[g_shell.accent]);
    Input_SetMouseTaken(io.WantCaptureMouse);
    if (io.WantTextInput)
        Input_SetTyping();

    ImVec2 display = io.DisplaySize;
    int width = (int)display.x, height = (int)display.y;
    bool map = ShellModel_Update();
    if (map && g_shell.version != ShellModel_Version()) {
        g_shell.version = ShellModel_Version();
        g_shell.selected[0] = g_shell.selected[1] = -1;
        g_shell.filter[0] = '\0';
        g_shell.coverFrames = 3;
        g_shell.cover = false;
    }
    Shortcuts(map);
    // It leaves with the panels, but it still moves the window
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImMax(Ui::Animate(4, map && g_shell.idle >= IDLE_SECONDS ? 0.0f : 1.0f, 0.28f), 0.004f));
    TitleBar(display, map);
    ImGui::PopStyleVar();
    if (map)
        Panels(display, TextureId(Glass_Texture(width, height)));

    // The scene, under the interface
    bool open = ShellModel_DrawView(TITLE_HEIGHT, (56.0f + MARGIN) * g_shell.bar);
    if (!open)
        Welcome(display);
    rlDrawRenderBatchActive();
    if (map) {
        Glass_Capture(width, height);
        if (g_shell.coverFrames > 0 && --g_shell.coverFrames == 0)
            g_shell.cover = Glass_SaveCover(COVER_WIDTH, COVER_HEIGHT);
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    Input_EndFrame();
}
