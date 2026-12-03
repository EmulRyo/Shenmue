#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "shell/widgets.h"
#include "imgui_internal.h"

namespace Ui {

Theme theme = {
    ImVec4(0.373f, 0.702f, 0.604f, 1.0f),
    ImVec4(0.93f, 0.93f, 0.92f, 1.0f),
    ImVec4(0.67f, 0.68f, 0.68f, 1.0f),
    ImVec4(0.066f, 0.072f, 0.082f, 0.62f),
    true,
};

ImFont* fontText;
ImFont* fontBold;
ImFont* fontIcons;

static float g_scale = 1.0f;
static ImGuiStorage g_values;

float S(float size) {
    return std::floor(size * g_scale + 0.5f);
}

// The first of the files that exists in the fonts of Windows, else the font of ImGui
static ImFont* LoadSystemFont(const char* const* names, int count) {
    ImGuiIO& io = ImGui::GetIO();
    const char* windows = std::getenv("WINDIR");
    for (int i = 0; windows != nullptr && i < count; i++) {
        std::string path = std::string(windows) + "\\Fonts\\" + names[i];
        FILE* file = std::fopen(path.c_str(), "rb");
        if (file == nullptr)
            continue;
        std::fclose(file);
        return io.Fonts->AddFontFromFileTTF(path.c_str(), 15.0f);
    }
    return io.Fonts->AddFontDefault();
}

void Init() {
    const char* text[] = { "segoeui.ttf" };
    const char* bold[] = { "seguisb.ttf", "segoeuib.ttf" };
    const char* icons[] = { "SegoeIcons.ttf", "segmdl2.ttf" };
    fontText = LoadSystemFont(text, 1);
    fontBold = LoadSystemFont(bold, 2);
    fontIcons = LoadSystemFont(icons, 2);
    SetScale(1.0f);
}

void SetScale(float scale) {
    static float current = 0.0f;
    if (scale == current)
        return;
    current = g_scale = scale;
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.FontSizeBase = 15.0f;
    style.WindowPadding = ImVec2(12.0f, 12.0f);
    style.FramePadding = ImVec2(10.0f, 8.0f);
    style.ItemSpacing = ImVec2(6.0f, 6.0f);
    style.FrameRounding = 8.0f;
    style.PopupRounding = 8.0f;
    style.ScrollbarSize = 8.0f;
    style.ScrollbarRounding = 4.0f;
    style.WindowBorderSize = style.ChildBorderSize = style.PopupBorderSize = 0.0f;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.28f);
    style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.0f, 0.0f, 0.0f, 0.36f);
    style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.0f, 0.0f, 0.0f, 0.42f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(0.10f, 0.105f, 0.115f, 0.97f);
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.26f);
    style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.36f);
    style.Colors[ImGuiCol_Text] = theme.text;
    style.Colors[ImGuiCol_TextDisabled] = theme.muted;
    ImGui::GetStyle() = style;
}

static float Step(float seconds) {
    // 95 % of the way in the given time
    return 1.0f - std::exp(-3.0f * ImGui::GetIO().DeltaTime / seconds);
}

void UpdateAccent(const ImVec4& target) {
    theme.accent = Mix(theme.accent, target, Step(0.25f));
    ImGui::GetStyle().Colors[ImGuiCol_TextSelectedBg] = ImVec4(theme.accent.x, theme.accent.y, theme.accent.z, 0.35f);
}

float Animate(ImGuiID id, float target, float seconds) {
    float* value = g_values.GetFloatRef(id, target);
    *value += (target - *value) * Step(seconds);
    if (std::fabs(target - *value) < 0.002f)
        *value = target;
    return *value;
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

ImU32 Color(const ImVec4& color, float alpha) {
    return ImGui::GetColorU32(ImVec4(color.x, color.y, color.z, color.w * alpha));
}

static ImU32 White(float alpha) {
    return Color(ImVec4(1.0f, 1.0f, 1.0f, alpha));
}

ImVec2 TextSize(ImFont* font, float size, const char* text) {
    return font->CalcTextSizeA(size * g_scale, FLT_MAX, 0.0f, text);
}

void Text(ImDrawList* draw, ImFont* font, float size, ImVec2 position, ImU32 color, const char* text) {
    draw->AddText(font, size * g_scale, position, color, text);
}

void TextCut(ImDrawList* draw, ImFont* font, float size, ImVec2 position, float width, ImU32 color, const char* text) {
    if (TextSize(font, size, text).x <= width) {
        Text(draw, font, size, position, color, text);
        return;
    }
    std::string cut = text;
    while (!cut.empty()) {
        // A whole UTF-8 character
        while (!cut.empty() && (cut.back() & 0xC0) == 0x80)
            cut.pop_back();
        if (!cut.empty())
            cut.pop_back();
        if (TextSize(font, size, (cut + "...").c_str()).x <= width)
            break;
    }
    Text(draw, font, size, position, color, (cut + "...").c_str());
}

void TextCentered(ImDrawList* draw, ImFont* font, float size, ImVec2 center, ImU32 color, const char* text) {
    ImVec2 extent = TextSize(font, size, text);
    Text(draw, font, size, ImVec2(center.x - extent.x * 0.5f, center.y - extent.y * 0.5f), color, text);
}

void FadedImage(ImDrawList* draw, ImTextureID texture, ImVec2 min, ImVec2 max, ImVec2 uvMin, ImVec2 uvMax, float rounding, float start) {
    float height = max.y - min.y;
    float middle = std::floor(min.y + height * start);
    float uvMiddle = uvMin.y + (uvMax.y - uvMin.y) * (middle - min.y) / height;
    draw->AddImageRounded(texture, min, ImVec2(max.x, middle), uvMin, ImVec2(uvMax.x, uvMiddle), White(1.0f), rounding,
        ImDrawFlags_RoundCornersTop);
    // Strips with the alpha of a smooth curve: a single quad would fade linearly, which shows where it starts
    const int strips = 16;
    draw->PushTexture(texture);
    draw->PrimReserve(strips * 6, (strips + 1) * 2);
    unsigned int first = draw->_VtxCurrentIdx;
    for (int i = 0; i <= strips; i++) {
        float t = (float)i / strips;
        ImU32 color = White(1.0f - t * t * (3.0f - 2.0f * t));
        float y = middle + (max.y - middle) * t, v = uvMiddle + (uvMax.y - uvMiddle) * t;
        if (i < strips) {
            unsigned int corner = first + i * 2;
            for (unsigned int offset : { 0u, 1u, 3u, 0u, 3u, 2u })
                draw->PrimWriteIdx((ImDrawIdx)(corner + offset));
        }
        draw->PrimWriteVtx(ImVec2(min.x, y), ImVec2(uvMin.x, v), color);
        draw->PrimWriteVtx(ImVec2(max.x, y), ImVec2(uvMax.x, v), color);
    }
    draw->PopTexture();
}

void BeginPanel(const char* name, ImVec2 position, ImVec2 size, ImTextureID blurred, float rounding) {
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 max(position.x + size.x, position.y + size.y);
    float glass = Animate(ImGui::GetID("glass"), theme.glass && blurred != 0 ? 1.0f : 0.0f, 0.25f);

    // The shadow, out of the clip rectangle of the window: rings, darker near the panel and lower than it
    draw->PushClipRectFullScreen();
    int rings = (int)S(18.0f);
    float drop = S(5.0f);
    for (int i = 0; i < rings; i++) {
        float t = 1.0f - (float)i / rings;
        float e = (float)i;
        draw->AddRect(ImVec2(position.x - e, position.y - e + drop * (1.0f - t)), ImVec2(max.x + e, max.y + e + drop * (1.0f - t)),
            Color(ImVec4(0.0f, 0.0f, 0.0f, 0.13f * t * t)), rounding + e, 2.0f);
    }
    draw->PopClipRect();

    if (glass > 0.0f) {
        ImVec2 display = ImGui::GetIO().DisplaySize;
        // The first row of the texture is the bottom of the window
        draw->AddImageRounded(blurred, position, max, ImVec2(position.x / display.x, 1.0f - position.y / display.y),
            ImVec2(max.x / display.x, 1.0f - max.y / display.y), White(1.0f), rounding);
    }
    ImVec4 solid(0.105f, 0.112f, 0.125f, 1.0f);
    draw->AddRectFilled(position, max, Color(Mix(solid, theme.tint, glass)), rounding);

    // The edge: the light comes from above
    int first = draw->VtxBuffer.Size;
    draw->AddRect(ImVec2(position.x + 0.5f, position.y + 0.5f), ImVec2(max.x - 0.5f, max.y - 0.5f), White(0.30f), rounding, 1.0f);
    for (int i = first; i < draw->VtxBuffer.Size; i++) {
        ImDrawVert& vertex = draw->VtxBuffer[i];
        float t = ImClamp((vertex.pos.y - position.y) / size.y, 0.0f, 1.0f);
        float light = 0.25f + 0.75f * (1.0f - t) * (1.0f - t);
        ImU32 alpha = (vertex.col >> IM_COL32_A_SHIFT) & 0xFF;
        vertex.col = (vertex.col & ~IM_COL32_A_MASK) | ((ImU32)(alpha * light) << IM_COL32_A_SHIFT);
    }
}

void EndPanel() {
    ImGui::End();
}

static void Tooltip(const char* text) {
    if (text == nullptr || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_NoSharedDelay))
        return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10.0f), S(6.0f)));
    ImGui::SetTooltip("%s", text);
    ImGui::PopStyleVar();
}

bool IconButton(const char* id, const char* icon, ImVec2 size, const char* tooltip, bool active) {
    bool clicked = ImGui::InvisibleButton(id, size);
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float press = Animate(key + 1, ImGui::IsItemActive() ? 1.0f : 0.0f, 0.08f);
    float on = Animate(key + 2, active ? 1.0f : 0.0f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, White(0.10f * hover + 0.06f * press), S(8.0f));
    ImVec4 color = Mix(Mix(theme.muted, theme.text, hover), theme.accent, on);
    TextCentered(draw, fontIcons, 16.0f * (1.0f - 0.10f * press), ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), Color(color), icon);
    Tooltip(tooltip);
    return clicked;
}

bool PlayButton(const char* id, bool playing, float radius) {
    bool clicked = ImGui::InvisibleButton(id, ImVec2(radius * 2.0f, radius * 2.0f));
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float press = Animate(key + 1, ImGui::IsItemActive() ? 1.0f : 0.0f, 0.08f);
    float pause = Animate(key + 2, playing ? 1.0f : 0.0f, 0.18f);
    ImVec2 min = ImGui::GetItemRectMin();
    ImVec2 center(min.x + radius, min.y + radius);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float r = radius * (1.0f + 0.05f * hover - 0.07f * press);
    draw->AddCircleFilled(center, r, Color(Mix(theme.accent, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 0.15f * hover)), 48);

    // The triangle turns into the two bars: each half of it goes to a bar
    ImU32 ink = Color(ImVec4(0.06f, 0.07f, 0.08f, 1.0f));
    float w = r * 0.36f, h = r * 0.42f, gap = r * 0.11f;
    float shift = r * 0.07f * (1.0f - pause);
    auto point = [&](float ax, float ay, float bx, float by) {
        return ImVec2(center.x + shift + ax + (bx - ax) * pause, center.y + ay + (by - ay) * pause);
    };
    ImVec2 left[4] = { point(-w, -h, -w, -h), point(0.0f, -h * 0.5f, -gap, -h), point(0.0f, h * 0.5f, -gap, h), point(-w, h, -w, h) };
    ImVec2 right[4] = { point(0.0f, -h * 0.5f, gap, -h), point(w, 0.0f, w, -h), point(w, 0.0f, w, h), point(0.0f, h * 0.5f, gap, h) };
    draw->AddConvexPolyFilled(left, 4, ink);
    draw->AddConvexPolyFilled(right, 4, ink);
    return clicked;
}

static float RowText(const ImVec2& min, float height, const char* label, float width) {
    float size = TextSize(fontText, 14.0f, label).y;
    TextCut(ImGui::GetWindowDrawList(), fontText, 14.0f, ImVec2(min.x, min.y + (height - size) * 0.5f), width, Color(theme.text), label);
    return size;
}

bool Toggle(const char* label, bool* value) {
    float width = ImGui::GetContentRegionAvail().x, height = S(30.0f);
    bool clicked = ImGui::InvisibleButton(label, ImVec2(width, height));
    if (clicked)
        *value = !*value;
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float on = Animate(key + 1, *value ? 1.0f : 0.0f, 0.18f);
    float press = Animate(key + 2, ImGui::IsItemActive() ? 1.0f : 0.0f, 0.08f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float trackWidth = S(36.0f), trackHeight = S(20.0f), radius = trackHeight * 0.5f;
    RowText(min, height, label, width - trackWidth - S(8.0f));
    ImVec2 track(max.x - trackWidth, min.y + (height - trackHeight) * 0.5f);
    ImVec4 off(1.0f, 1.0f, 1.0f, 0.14f + 0.06f * hover);
    draw->AddRectFilled(track, ImVec2(max.x, track.y + trackHeight), Color(Mix(off, theme.accent, on)), radius);
    // The knob gets wider while it is pressed, towards the side where it goes
    float knob = radius - S(3.0f), stretch = S(4.0f) * press;
    float travel = trackWidth - radius * 2.0f - stretch;
    float x = track.x + radius + travel * on;
    draw->AddRectFilled(ImVec2(x - knob, track.y + radius - knob), ImVec2(x + knob + stretch, track.y + radius + knob),
        Color(Mix(theme.text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), on)), knob);
    return clicked;
}

bool Slider(const char* label, float* value, float min, float max, const char* format) {
    float width = ImGui::GetContentRegionAvail().x;
    ImVec2 position = ImGui::GetCursorScreenPos();
    char text[32];
    std::snprintf(text, sizeof(text), format, *value);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 extent = TextSize(fontText, 13.0f, text);
    RowText(position, S(22.0f), label, width - extent.x - S(8.0f));
    Text(draw, fontText, 13.0f, ImVec2(position.x + width - extent.x, position.y + (S(22.0f) - extent.y) * 0.5f), Color(theme.muted), text);
    ImGui::Dummy(ImVec2(width, S(20.0f)));
    float fraction = (*value - min) / (max - min);
    bool changed = SeekBar(label, &fraction, width);
    if (changed)
        *value = min + (max - min) * fraction;
    return changed;
}

bool Segmented(const char* id, const char* const* labels, int count, int* selected) {
    float width = ImGui::GetContentRegionAvail().x, height = S(32.0f), inset = S(3.0f);
    ImVec2 min = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float part = (width - inset * 2.0f) / count;
    draw->AddRectFilled(min, ImVec2(min.x + width, min.y + height), Color(ImVec4(0.0f, 0.0f, 0.0f, 0.28f)), S(9.0f));
    ImGui::PushID(id);
    float pill = min.x + inset + part * Animate(ImGui::GetID("pill"), (float)*selected, 0.2f);
    draw->AddRectFilled(ImVec2(pill, min.y + inset), ImVec2(pill + part, min.y + height - inset), White(0.14f), S(7.0f));
    bool changed = false;
    for (int i = 0; i < count; i++) {
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(min.x + inset + part * i, min.y));
        if (ImGui::InvisibleButton("part", ImVec2(part, height)) && *selected != i) {
            *selected = i;
            changed = true;
        }
        float on = Animate(ImGui::GetItemID(), *selected == i || ImGui::IsItemHovered() ? 1.0f : 0.0f);
        TextCentered(draw, fontBold, 13.0f, ImVec2(min.x + inset + part * (i + 0.5f), min.y + height * 0.5f),
            Color(Mix(theme.muted, theme.text, on)), labels[i]);
        ImGui::PopID();
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + height + ImGui::GetStyle().ItemSpacing.y));
    return changed;
}

bool SeekBar(const char* id, float* value, float width) {
    float height = S(20.0f);
    ImGui::PushID(id);
    ImGui::InvisibleButton("bar", ImVec2(width, height));
    ImGuiID key = ImGui::GetItemID();
    bool active = ImGui::IsItemActive();
    float hover = Animate(key, active || ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float press = Animate(key + 1, active ? 1.0f : 0.0f, 0.08f);
    ImVec2 min = ImGui::GetItemRectMin();
    if (active)
        *value = ImClamp((ImGui::GetIO().MousePos.x - min.x) / width, 0.0f, 1.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float y = min.y + height * 0.5f, half = S(2.0f) + S(1.0f) * hover;
    float x = min.x + width * ImClamp(*value, 0.0f, 1.0f);
    draw->AddRectFilled(ImVec2(min.x, y - half), ImVec2(min.x + width, y + half), White(0.18f), half);
    if (x - min.x > half)
        draw->AddRectFilled(ImVec2(min.x, y - half), ImVec2(x, y + half), Color(theme.accent), half);
    draw->AddCircleFilled(ImVec2(x, y), S(4.0f) + S(3.0f) * hover + S(1.0f) * press, Color(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)), 32);
    ImGui::PopID();
    return active;
}

bool Row(const char* id, const char* title, const char* detail, const char* note, bool selected, float height) {
    float width = ImGui::GetContentRegionAvail().x;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(width, height));
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.10f);
    float on = Animate(key + 1, selected ? 1.0f : 0.0f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (hover > 0.0f)
        draw->AddRectFilled(min, max, White(0.06f * hover), S(8.0f));
    float padding = S(12.0f);
    ImVec2 noteSize = TextSize(fontText, 12.0f, note);
    float room = width - padding * 2.0f - noteSize.x - S(8.0f);
    TextCut(draw, fontBold, 14.0f, ImVec2(min.x + padding, min.y + S(6.0f)), room, Color(Mix(theme.text, theme.accent, on)), title);
    TextCut(draw, fontText, 12.0f, ImVec2(min.x + padding, min.y + S(25.0f)), room, Color(theme.muted), detail);
    Text(draw, fontText, 12.0f, ImVec2(max.x - padding - noteSize.x, min.y + (height - noteSize.y) * 0.5f), Color(theme.muted), note);
    return clicked;
}

bool Swatch(const char* id, const ImVec4& color, bool selected) {
    float size = S(26.0f);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float on = Animate(key + 1, selected ? 1.0f : 0.0f);
    ImVec2 min = ImGui::GetItemRectMin();
    ImVec2 center(min.x + size * 0.5f, min.y + size * 0.5f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddCircleFilled(center, S(8.0f) + S(1.0f) * hover, Color(color), 32);
    if (on > 0.0f)
        draw->AddCircle(center, S(9.0f) + S(3.0f) * on, Color(color, on), 32, S(2.0f));
    return clicked;
}

void Heading(const char* text) {
    ImVec2 position = ImGui::GetCursorScreenPos();
    Text(ImGui::GetWindowDrawList(), fontBold, 12.0f, position, Color(theme.muted), text);
    ImGui::Dummy(ImVec2(0.0f, S(16.0f)));
}

}
