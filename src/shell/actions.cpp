#include <cmath>
#include <cstdio>
#include <cstring>
#include "shell/actions.h"
#include "shell/shellUi.h"
#include "shell/widgets.h"
#include "imgui_internal.h"
#include "ui/icons.h"

extern "C" {
#include "ui/toolbar.h"
}

using Ui::S;

#define MAX_OPTIONS 16

namespace {

struct Action {
    ShellUi_ActionType  type;
    ImGuiID             id;
    int                 icon;
    char                section[32];
    char                label[64];
    char                tooltip[192];   // With its key
    char                options[256];
    bool                disabled;
    int                 value;
};

ImVector<Action> g_actions;
ImVector<Action> g_playback;    // The last ones of the playback, for the bar that leaves when there are no more
char g_section[32];
// The action clicked in the panels, until the view adds it again in the next frame
ImGuiID g_clicked;
int g_clickedValue;

bool IsPlayback(const Action& action) { return std::strcmp(action.section, TOOLBAR_PLAYBACK) == 0; }
bool IsNavigation(const Action& action) { return std::strcmp(action.section, TOOLBAR_NAVIGATION) == 0; }
bool IsOption(const Action& action) { return !IsPlayback(action) && !IsNavigation(action); }

void Click(const Action& action, int value) {
    if (IsPlayback(action) && !Actions::HasPlayback())
        return;
    g_clicked = action.id;
    g_clickedValue = value;
}

// Splits the options of a choice in place
int Split(char* text, const char** parts) {
    int count = 0;
    for (char* part = text; part != nullptr && count < MAX_OPTIONS;) {
        parts[count++] = part;
        part = std::strchr(part, ';');
        if (part != nullptr)
            *part++ = '\0';
    }
    return count;
}

void Choice(const Action& action) {
    char text[sizeof(action.options)];
    std::memcpy(text, action.options, sizeof(text));
    const char* labels[MAX_OPTIONS];
    int count = Split(text, labels);
    if (count == 0)
        return;
    // In several rows if the widest one doesn't fit
    float widest = 0.0f;
    for (int i = 0; i < count; i++)
        widest = ImMax(widest, Ui::TextSize(Ui::fontBold, 13.0f, labels[i]).x);
    int columns = ImClamp((int)(ImGui::GetContentRegionAvail().x / (widest + S(14.0f))), 1, count);
    int selected = action.value;
    if (Ui::Segmented("choice", labels, count, &selected, columns, action.tooltip))
        Click(action, selected);
}

// The width of a button with its icon and its label, or only the icon
float ButtonWidth(const Action& action) {
    if (action.label[0] == '\0')
        return S(34.0f);
    return Ui::TextSize(Ui::fontText, 14.0f, action.label).x + S(action.icon != ICON_NONE ? 42.0f : 22.0f);
}

// A text in the rest of the row, or centered in the room that the next button leaves
void Label(const Action& action, const Action* next, float right) {
    float width = right - ImGui::GetCursorScreenPos().x, height = S(32.0f);
    bool center = action.value != 0;
    if (center && next != nullptr)
        width -= ButtonWidth(*next) + S(6.0f);
    ImVec2 min = ImGui::GetCursorScreenPos(), text = Ui::TextSize(Ui::fontText, center ? 14.0f : 13.0f, action.label);
    ImGui::Dummy(ImVec2(width, height));
    float x = min.x + (center ? ImMax((width - text.x) * 0.5f, 0.0f) : S(4.0f));
    Ui::TextCut(ImGui::GetWindowDrawList(), Ui::fontText, center ? 14.0f : 13.0f, ImVec2(std::floor(x), std::floor(min.y + (height - text.y) * 0.5f)),
        min.x + width - x + 1.0f, Ui::Color(center ? Ui::theme.text : Ui::theme.muted), action.label);
    if (x + text.x > min.x + width + 1.0f)
        Ui::Tooltip(action.label);
}

}

namespace Actions {

bool HasOptions() {
    for (const Action& action : g_actions) {
        if (IsOption(action))
            return true;
    }
    return false;
}

void Options() {
    const char* section = "";
    float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool button = false;    // The previous action was a button of the same section
    for (int i = 0; i < g_actions.Size; i++) {
        const Action& action = g_actions[i];
        if (!IsOption(action) || (action.type == SHELLUI_LABEL && action.label[0] == '\0'))
            continue;
        if (std::strcmp(section, action.section) != 0) {
            if (section[0] != '\0')
                ImGui::Dummy(ImVec2(0.0f, S(8.0f)));
            section = action.section;
            Ui::Heading(section);
            button = false;
        }
        ImGui::PushID((int)action.id);
        ImGui::BeginDisabled(action.disabled);
        if (action.type == SHELLUI_BUTTON) {
            // The buttons go one after another while they fit
            float width = ButtonWidth(action), gap = S(6.0f);
            if (button && ImGui::GetItemRectMax().x + gap + width <= right)
                ImGui::SameLine(0.0f, gap);
            if (Ui::Button("button", action.icon != ICON_NONE ? Ui::IconGlyph(action.icon) : nullptr, action.label, width, action.tooltip))
                Click(action, 1);
        }
        else if (action.type == SHELLUI_LABEL) {
            if (button)
                ImGui::SameLine(0.0f, S(6.0f));
            const Action* next = i + 1 < g_actions.Size ? &g_actions[i + 1] : nullptr;
            Label(action, next != nullptr && next->type == SHELLUI_BUTTON && std::strcmp(next->section, section) == 0 ? next : nullptr, right);
        }
        else if (action.type == SHELLUI_TOGGLE) {
            bool value = action.value != 0;
            if (Ui::Toggle(action.label, &value, action.tooltip))
                Click(action, value ? 1 : 0);
        }
        else
            Choice(action);
        ImGui::EndDisabled();
        ImGui::PopID();
        button = action.type == SHELLUI_BUTTON || (action.type == SHELLUI_LABEL && action.value != 0);
    }
}

bool HasPlayback() {
    for (const Action& action : g_actions) {
        if (IsPlayback(action))
            return true;
    }
    return false;
}

static bool IsPlay(const Action& action) {
    return action.type == SHELLUI_BUTTON && (action.icon == ICON_PLAYER_PLAY || action.icon == ICON_PLAYER_PAUSE);
}

static const float PLAY_RADIUS = 20.0f, PLAYBACK_BUTTON = 34.0f;

float PlaybackWidth() {
    float width = 0.0f;
    for (const Action& action : g_playback) {
        if (IsPlayback(action) && action.type == SHELLUI_BUTTON)
            width += IsPlay(action) ? S(PLAY_RADIUS) * 2.0f + S(6.0f) : S(PLAYBACK_BUTTON);
    }
    return width;
}

float PlaybackEndWidth() {
    float width = 0.0f;
    for (const Action& action : g_playback) {
        if (IsPlayback(action) && action.type == SHELLUI_TOGGLE)
            width += S(PLAYBACK_BUTTON);
    }
    return width;
}

void Playback(float height) {
    ImVec2 cursor = ImGui::GetCursorPos();
    for (const Action& action : g_playback) {
        if (!IsPlayback(action) || action.type != SHELLUI_BUTTON)
            continue;
        ImGui::PushID((int)action.id);
        ImGui::BeginDisabled(action.disabled);
        if (IsPlay(action)) {
            float radius = S(PLAY_RADIUS);
            ImGui::SetCursorPos(ImVec2(cursor.x, cursor.y + height * 0.5f - radius));
            if (Ui::PlayButton("play", action.icon == ICON_PLAYER_PAUSE, radius, action.tooltip))
                Click(action, 1);
            cursor.x += radius * 2.0f + S(6.0f);
        }
        else {
            float size = S(PLAYBACK_BUTTON);
            ImGui::SetCursorPos(ImVec2(cursor.x, cursor.y + (height - size) * 0.5f));
            if (Ui::IconButton("button", Ui::IconGlyph(action.icon), ImVec2(size, size), action.tooltip))
                Click(action, 1);
            cursor.x += size;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
}

void PlaybackEnd(float height) {
    ImVec2 cursor = ImGui::GetCursorPos();
    float size = S(PLAYBACK_BUTTON);
    for (const Action& action : g_playback) {
        if (!IsPlayback(action) || action.type != SHELLUI_TOGGLE)
            continue;
        ImGui::PushID((int)action.id);
        ImGui::BeginDisabled(action.disabled);
        ImGui::SetCursorPos(ImVec2(cursor.x, cursor.y + (height - size) * 0.5f));
        if (Ui::IconButton("toggle", Ui::IconGlyph(action.icon), ImVec2(size, size), action.tooltip, action.value != 0))
            Click(action, action.value != 0 ? 0 : 1);
        cursor.x += size;
        ImGui::EndDisabled();
        ImGui::PopID();
    }
}

bool Back(ImVec2 size) {
    for (const Action& action : g_actions) {
        if (!IsNavigation(action))
            continue;
        if (Ui::IconButton("back", Ui::IconGlyph(action.icon), size, action.tooltip))
            Click(action, 1);
        return true;
    }
    return false;
}

}

void ShellUi_EndActions(void) {
    if (!Actions::HasPlayback())
        return;
    g_playback.resize(0);
    for (const Action& action : g_actions) {
        if (IsPlayback(action))
            g_playback.push_back(action);
    }
}

void ShellUi_BeginActions(void) {
    g_actions.resize(0);
    g_section[0] = '\0';
}

void ShellUi_ActionSection(const char* name) {
    std::snprintf(g_section, sizeof(g_section), "%s", name);
}

int ShellUi_Action(ShellUi_ActionType type, int icon, const char* label, const char* name, const char* keyName, bool disabled,
    const char* options, int value) {
    Action action = {};
    action.type = type;
    action.icon = icon;
    action.disabled = disabled;
    action.value = value;
    std::snprintf(action.section, sizeof(action.section), "%s", g_section);
    std::snprintf(action.label, sizeof(action.label), "%s", label != nullptr ? label : "");
    std::snprintf(action.options, sizeof(action.options), "%s", options != nullptr ? options : "");
    std::snprintf(action.tooltip, sizeof(action.tooltip), keyName != nullptr ? "%s (%s)" : "%s", name, keyName);
    action.id = ImHashStr(name, 0, ImHashStr(g_section));
    g_actions.push_back(action);
    if (g_clicked != action.id)
        return -1;
    g_clicked = 0;
    return disabled ? -1 : g_clickedValue;
}
