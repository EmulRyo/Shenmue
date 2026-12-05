#include <cmath>
#include <cstdio>
#include "shell/shellUi.h"
#include "shell/widgets.h"
#include "imgui_internal.h"
#include "ui/icons.h"

extern "C" {
#include "ui/tooltip.h"
}

using Ui::S;

// The areas of the callers are in logical pixels, those of ImGui in pixels
static float Scale() {
    return Ui::Scale();
}

static ImVec2 Min(Rectangle area) {
    return ImVec2(std::floor(area.x * Scale()), std::floor(area.y * Scale()));
}

static ImVec2 Max(Rectangle area) {
    return ImVec2(std::floor((area.x + area.width) * Scale()), std::floor((area.y + area.height) * Scale()));
}

static ImVec2 Size(Rectangle area) {
    ImVec2 min = Min(area), max = Max(area);
    return ImVec2(max.x - min.x, max.y - min.y);
}

static ImU32 Ink(Color color) {
    return ImGui::GetColorU32(IM_COL32(color.r, color.g, color.b, color.a));
}

Color ShellUi_Accent(void) {
    const ImVec4& accent = Ui::theme.accent;
    return Color { (unsigned char)(accent.x * 255.0f), (unsigned char)(accent.y * 255.0f), (unsigned char)(accent.z * 255.0f), 255 };
}

Color ShellUi_Muted(void) {
    const ImVec4& muted = Ui::theme.muted;
    return Color { (unsigned char)(muted.x * 255.0f), (unsigned char)(muted.y * 255.0f), (unsigned char)(muted.z * 255.0f), 255 };
}

static bool g_inside;

void ShellUi_SetInside(bool inside) {
    g_inside = inside;
}

void ShellUi_BeginPanel(const void* id, Rectangle bounds) {
    char name[32];
    std::snprintf(name, sizeof(name), "panel%p", id);
    if (g_inside) {
        ImGui::SetCursorScreenPos(Min(bounds));
        ImGui::BeginChild(name, Size(bounds), 0, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::GetWindowDrawList()->AddRectFilled(Min(bounds), Max(bounds), Ui::Color(ImVec4(0.0f, 0.0f, 0.0f, 0.16f)), S(8.0f));
        return;
    }
    ImGui::SetNextWindowPos(Min(bounds));
    ImGui::SetNextWindowSize(Size(bounds));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    ImGui::GetWindowDrawList()->AddRectFilled(Min(bounds), Max(bounds), Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.045f)), S(10.0f));
}

void ShellUi_EndPanel(void) {
    if (g_inside)
        ImGui::EndChild();
    else
        ImGui::End();
}

void ShellUi_BeginRows(Rectangle bounds, float contentHeight, Vector2* scroll, Rectangle* view) {
    ImGui::SetCursorScreenPos(Min(bounds));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("rows", Size(bounds), 0, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    // The content is as high as the rows were in the previous frame, and at least as the view
    ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
    ImGui::Dummy(ImVec2(1.0f, std::floor(contentHeight * Scale())));

    // The caller moved it since the last frame, or the user did
    float* last = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("scroll"), 0.0f);
    float wanted = -scroll->y * Scale();
    float current = ImGui::GetScrollY();
    if (std::fabs(wanted - *last) > 0.5f) {
        current = ImClamp(wanted, 0.0f, ImMax(std::floor(contentHeight * Scale()) - Size(bounds).y, 0.0f));
        ImGui::SetScrollY(current);
    }
    *last = current;
    scroll->x = 0.0f;
    scroll->y = -current / Scale();
    ImRect inner = ImGui::GetCurrentWindow()->InnerRect;
    *view = Rectangle { inner.Min.x / Scale(), inner.Min.y / Scale(), inner.GetWidth() / Scale(), inner.GetHeight() / Scale() };
}

void ShellUi_EndRows(void) {
    ImGui::EndChild();
}

bool ShellUi_IsHovered(Rectangle area) {
    return ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(Min(area), Max(area));
}

void ShellUi_Box(Rectangle box, Color fill, float rounding) {
    ImGui::GetWindowDrawList()->AddRectFilled(Min(box), Max(box), Ink(fill), S(rounding));
}

void ShellUi_Row(Rectangle row, uint32_t key, bool hovered, bool selected) {
    ImGuiID id = ImGui::GetID((int)key);
    float hover = Ui::Animate(id, hovered ? 1.0f : 0.0f, 0.10f);
    ImVec2 min = Min(row), max = Max(row);
    min.x += S(4.0f);
    max.x -= S(4.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (selected) {
        draw->AddRectFilled(min, max, Ui::Color(Ui::theme.accent, 0.18f), S(6.0f));
        draw->AddRectFilled(ImVec2(min.x, min.y + S(6.0f)), ImVec2(min.x + S(3.0f), max.y - S(6.0f)), Ui::Color(Ui::theme.accent), S(1.5f));
    }
    else if (hover > 0.0f)
        draw->AddRectFilled(min, max, Ui::Color(ImVec4(1.0f, 1.0f, 1.0f, 0.06f * hover)), S(6.0f));
}

void ShellUi_Text(Rectangle row, float x, float width, const char* text, Color color, bool bold, bool alignRight) {
    ImFont* font = bold ? Ui::fontBold : Ui::fontText;
    ImVec2 size = Ui::TextSize(font, 13.0f, text);
    float room = width * Scale();
    float y = std::floor((row.y + row.height * 0.5f) * Scale() - size.y * 0.5f);
    float left = std::floor(x * Scale());
    if (size.x <= room) {
        Ui::Text(ImGui::GetWindowDrawList(), font, 13.0f, ImVec2(alignRight ? std::floor(left + room - size.x) : left, y), Ink(color), text);
        return;
    }
    Ui::TextCut(ImGui::GetWindowDrawList(), font, 13.0f, ImVec2(left, y), room, Ink(color), text);
    if (ShellUi_IsHovered(row))
        Tooltip_Set(row, text);
}

float ShellUi_TextWidth(const char* text) {
    return Ui::TextSize(Ui::fontText, 13.0f, text).x / Scale();
}

void ShellUi_Icon(int icon, Rectangle area, Color color) {
    ImVec2 min = Min(area), max = Max(area);
    Ui::TextCentered(ImGui::GetWindowDrawList(), Ui::fontIcons, 14.0f, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), Ink(color),
        Ui::IconGlyph(icon));
}

bool ShellUi_IconButton(const char* id, int icon, Rectangle area, const char* tooltip) {
    ImGui::SetCursorScreenPos(Min(area));
    return Ui::IconButton(id, Ui::IconGlyph(icon), Size(area), tooltip);
}

void ShellUi_Switch(Rectangle area, bool value) {
    ImVec2 min = Min(area), max = Max(area);
    float width = S(28.0f), height = S(14.0f), radius = height * 0.5f;
    float y = std::floor((min.y + max.y - height) * 0.5f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(min.x, y), ImVec2(min.x + width, y + height),
        Ui::Color(value ? Ui::theme.accent : ImVec4(1.0f, 1.0f, 1.0f, 0.14f), value ? 0.6f : 1.0f), radius);
    draw->AddCircleFilled(ImVec2(value ? min.x + width - radius : min.x + radius, y + radius), radius - S(2.0f), Ui::Color(Ui::theme.text, 0.85f), 24);
}

void ShellUi_Filter(Rectangle bounds, char* text, int size, const char* hint, bool focus) {
    ImGui::SetCursorScreenPos(Min(bounds));
    ImVec2 extent = Size(bounds);
    Ui::Filter("filter", text, size, hint, extent.x, extent.y, focus);
}

bool ShellUi_ValueField(Rectangle bounds, char* text, int size, bool* applied) {
    ImGui::SetCursorScreenPos(Min(bounds));
    ImVec2 extent = Size(bounds);
    ImGui::PushFont(Ui::fontText, 13.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(5.0f), ImMax((extent.y - ImGui::GetFontSize()) * 0.5f, 0.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, S(4.0f));
    ImGui::SetNextItemWidth(extent.x);
    // The keyboard goes to it in the next frame: until then it isn't ended
    ImGuiID id = ImGui::GetID("##value");
    bool typed = ImGui::GetActiveID() == id;
    if (!typed)
        ImGui::SetKeyboardFocusHere();
    bool enter = ImGui::InputText("##value", text, (size_t)size, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    bool ended = ImGui::IsItemDeactivated();
    bool escape = ended && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    *applied = enter || (ended && !escape);
    return enter || ended;
}

void ShellUi_Tooltip(Rectangle bounds, const char* text) {
    Ui::TooltipAt(Min(bounds), Max(bounds), text);
}
