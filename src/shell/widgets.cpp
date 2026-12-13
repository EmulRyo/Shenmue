#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "shell/widgets.h"
#include "imgui_internal.h"
#include "ui/icons.h"

// The fonts, embedded in the executable (resources/fonts)
extern "C" {
extern const unsigned char g_interRegular[], g_interSemiBold[], g_lucide[];
extern const size_t g_interRegularSize, g_interSemiBoldSize, g_lucideSize;
}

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

float Scale() {
    return g_scale;
}

const char* IconGlyph(int icon) {
    switch (icon) {
    case ICON_ALARM:            return u8"\uE087"; // clock
    case ICON_ARROW_DOWN_FILL:  return u8"\uE06D"; // chevron-down
    case ICON_ARROW_LEFT:       return u8"\uE048"; // arrow-left
    case ICON_ARROW_LEFT_FILL:  return u8"\uE06E"; // chevron-left
    case ICON_ARROW_RIGHT_FILL: return u8"\uE06F"; // chevron-right
    case ICON_ARROW_UP_FILL:    return u8"\uE070"; // chevron-up
    case ICON_CPU:              return u8"\uE0A9"; // cpu
    case ICON_CROSS_SMALL:      return u8"\uE1B2"; // x
    case ICON_EYE_OFF:          return u8"\uE0BB"; // eye-off
    case ICON_EYE_ON:           return u8"\uE0BA"; // eye
    case ICON_FILE_OPEN:        return u8"\uE313"; // file-box
    case ICON_PLAYER_NEXT:      return u8"\uE160"; // skip-forward
    case ICON_PLAYER_PAUSE:     return u8"\uE12E"; // pause
    case ICON_PLAYER_PLAY:      return u8"\uE13C"; // play
    case ICON_PLAYER_PREVIOUS:  return u8"\uE15F"; // skip-back
    case ICON_PLAYER_STOP:      return u8"\uE167"; // square
    case ICON_REPEAT:           return u8"\uE146"; // repeat
    case ICON_REPEAT_FILL:      return u8"\uE102"; // link
    case ICON_RESTART:          return u8"\uE148"; // rotate-ccw
    case ICON_UNDO:             return u8"\uE2A1"; // undo-2
    case ICON_WARNING:          return u8"\uE193"; // triangle-alert
    default:                    return u8"\uE0C0"; // file
    }
}

static ImFont* LoadFont(const unsigned char* data, size_t size) {
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF((void*)data, (int)size, 15.0f, &config);
}

void Init() {
    fontText = LoadFont(g_interRegular, g_interRegularSize);
    fontBold = LoadFont(g_interSemiBold, g_interSemiBoldSize);
    fontIcons = LoadFont(g_lucide, g_lucideSize);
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
    style.DisabledAlpha = 0.35f;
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
    const char* end = text;
    font->CalcTextSizeA(size * g_scale, ImMax(width - TextSize(font, size, "...").x, 0.0f), 0.0f, text, nullptr, &end);
    Text(draw, font, size, position, color, (std::string(text, end) + "...").c_str());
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

static const float TOOLTIP_WIDTH = 320.0f;

static void TooltipText(const char* text) {
    ImGui::PushTextWrapPos(S(TOOLTIP_WIDTH));
    ImGui::PushFont(fontText, 13.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
}

// Opaque, also in a panel that fades or of a disabled control
static void BeginTooltipStyle() {
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10.0f), S(6.0f)));
}

void Tooltip(const char* text) {
    if (text == nullptr || text[0] == '\0' ||
        !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_NoSharedDelay | ImGuiHoveredFlags_AllowWhenDisabled))
        return;
    BeginTooltipStyle();
    if (ImGui::BeginTooltip()) {
        TooltipText(text);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
}

void TooltipAt(ImVec2 min, ImVec2 max, const char* text) {
    BeginTooltipStyle();
    ImVec2 display = ImGui::GetIO().DisplaySize;
    ImVec2 size = fontText->CalcTextSizeA(13.0f * g_scale, FLT_MAX, S(TOOLTIP_WIDTH), text);
    size = ImVec2(size.x + S(20.0f), size.y + S(12.0f));
    ImVec2 position(ImMax(ImMin(min.x, display.x - size.x), 0.0f), max.y + S(4.0f));
    if (position.y + size.y > display.y)
        position.y = min.y - size.y - S(4.0f);
    ImGui::SetNextWindowPos(position);
    if (ImGui::BeginTooltip()) {
        TooltipText(text);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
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

bool PlayButton(const char* id, bool playing, float radius, const char* tooltip) {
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
    Tooltip(tooltip);
    return clicked;
}

bool Button(const char* id, const char* icon, const char* text, float width, const char* tooltip) {
    float height = S(32.0f);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(width, height));
    ImGuiID key = ImGui::GetItemID();
    float hover = Animate(key, ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float press = Animate(key + 1, ImGui::IsItemActive() ? 1.0f : 0.0f, 0.08f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, White(0.08f + 0.08f * hover - 0.03f * press), S(8.0f));
    float middle = (min.y + max.y) * 0.5f;
    bool hasText = text != nullptr && text[0] != '\0';
    if (icon != nullptr)
        TextCentered(draw, fontIcons, 15.0f, ImVec2(hasText ? min.x + S(18.0f) : (min.x + max.x) * 0.5f, middle), Color(theme.text), icon);
    if (hasText) {
        float start = icon != nullptr ? S(32.0f) : 0.0f, end = icon != nullptr ? S(10.0f) : 0.0f;
        TextCentered(draw, fontText, 14.0f, ImVec2((min.x + start + max.x - end) * 0.5f, middle), Color(theme.text), text);
    }
    Tooltip(tooltip);
    return clicked;
}

static float RowText(const ImVec2& min, float height, const char* label, float width) {
    float size = TextSize(fontText, 14.0f, label).y;
    TextCut(ImGui::GetWindowDrawList(), fontText, 14.0f, ImVec2(min.x, min.y + (height - size) * 0.5f), width, Color(theme.text), label);
    return size;
}

bool Toggle(const char* label, bool* value, const char* tooltip) {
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
    Tooltip(tooltip);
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

bool Dropdown(const char* id, const char* const* labels, const int* counts, int count, int* selected, float width, float height,
    const char* tooltip) {
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("button", ImVec2(width, height));
    bool open = ImGui::IsPopupOpen("list");
    float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered() || open ? 1.0f : 0.0f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, Color(ImVec4(0.0f, 0.0f, 0.0f, 0.28f)), S(9.0f));
    draw->AddRectFilled(min, max, White(0.06f * hover), S(9.0f));
    float middle = (min.y + max.y) * 0.5f;
    const char* label = *selected >= 0 && *selected < count ? labels[*selected] : "";
    TextCut(draw, fontBold, 13.0f, ImVec2(min.x + S(14.0f), middle - TextSize(fontBold, 13.0f, label).y * 0.5f),
        max.x - min.x - S(44.0f), Color(theme.text), label);
    TextCentered(draw, fontIcons, 13.0f, ImVec2(max.x - S(18.0f), middle), Color(Mix(theme.muted, theme.text, hover)), GLYPH_EXPANDED);
    if (!open)
        Tooltip(tooltip);
    if (clicked)
        ImGui::OpenPopup("list");

    bool changed = false;
    ImGui::SetNextWindowPos(ImVec2(min.x, max.y + S(4.0f)));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(5.0f), S(5.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, S(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.105f, 0.112f, 0.125f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 1.0f, 1.0f, 0.12f));
    if (ImGui::BeginPopup("list", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav)) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        for (int i = 0; i < count; i++) {
            ImGui::PushID(i);
            bool chosen = ImGui::InvisibleButton("choice", ImVec2(ImGui::GetContentRegionAvail().x, S(30.0f)));
            float on = Animate(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.08f);
            ImVec2 rowMin = ImGui::GetItemRectMin(), rowMax = ImGui::GetItemRectMax();
            float rowMiddle = (rowMin.y + rowMax.y) * 0.5f;
            draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(rowMin, rowMax, White(0.10f * on + (i == *selected ? 0.08f : 0.0f)), S(7.0f));
            float right = rowMax.x - S(10.0f);
            if (counts != nullptr) {
                char number[16];
                std::snprintf(number, sizeof(number), "%d", counts[i]);
                ImVec2 size = TextSize(fontText, 12.0f, number);
                right -= size.x;
                Text(draw, fontText, 12.0f, ImVec2(right, rowMiddle - size.y * 0.5f), Color(theme.muted), number);
                right -= S(10.0f);
            }
            float x = rowMin.x + S(10.0f);
            TextCut(draw, fontText, 14.0f, ImVec2(x, rowMiddle - TextSize(fontText, 14.0f, labels[i]).y * 0.5f), right - x,
                Color(i == *selected ? theme.text : Mix(theme.muted, theme.text, on)), labels[i]);
            if (chosen) {
                changed = *selected != i;
                *selected = i;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(4);
    ImGui::PopID();
    return changed;
}

bool Segmented(const char* id, const char* const* labels, int count, int* selected, int columns, const char* tooltip) {
    if (columns <= 0)
        columns = count;
    int rows = (count + columns - 1) / columns;
    float width = ImGui::GetContentRegionAvail().x, inset = S(3.0f), rowHeight = S(26.0f);
    float height = rowHeight * rows + inset * 2.0f;
    ImVec2 min = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float part = (width - inset * 2.0f) / columns;
    draw->AddRectFilled(min, ImVec2(min.x + width, min.y + height), Color(ImVec4(0.0f, 0.0f, 0.0f, 0.28f)), S(9.0f));
    ImGui::PushID(id);
    // None can be selected (e.g. the zoom of an image, neither Fit nor 1:1): the pill fades where it was
    bool valid = *selected >= 0 && *selected < count;
    ImGuiStorage* storage = ImGui::GetStateStorage();
    ImGuiID last = ImGui::GetID("last");
    if (valid)
        storage->SetInt(last, *selected);
    int shown = valid ? *selected : storage->GetInt(last, 0);
    float pillAlpha = Animate(ImGui::GetID("shown"), valid ? 1.0f : 0.0f, 0.2f);
    ImVec2 pill(min.x + inset + part * Animate(ImGui::GetID("pill"), (float)(shown % columns), 0.2f),
        min.y + inset + rowHeight * Animate(ImGui::GetID("row"), (float)(shown / columns), 0.2f));
    if (pillAlpha > 0.0f)
        draw->AddRectFilled(pill, ImVec2(pill.x + part, pill.y + rowHeight), White(0.14f * pillAlpha), S(7.0f));
    bool changed = false;
    for (int i = 0; i < count; i++) {
        ImGui::PushID(i);
        ImVec2 corner(min.x + inset + part * (i % columns), min.y + inset + rowHeight * (i / columns));
        ImGui::SetCursorScreenPos(corner);
        if (ImGui::InvisibleButton("part", ImVec2(part, rowHeight)) && *selected != i) {
            *selected = i;
            changed = true;
        }
        float on = Animate(ImGui::GetItemID(), *selected == i || ImGui::IsItemHovered() ? 1.0f : 0.0f);
        TextCentered(draw, fontBold, 13.0f, ImVec2(corner.x + part * 0.5f, corner.y + rowHeight * 0.5f), Color(Mix(theme.muted, theme.text, on)), labels[i]);
        Tooltip(tooltip);
        ImGui::PopID();
    }
    ImGui::PopID();
    // The whole control, for what follows it
    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy(ImVec2(width, height));
    return changed;
}

void Filter(const char* id, char* text, int size, const char* hint, float width, float height, bool focus) {
    ImGui::PushID(id);
    ImVec2 min = ImGui::GetCursorScreenPos();
    bool clear = text[0] != '\0';
    ImGui::PushFont(fontText, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(34.0f), ImMax((height - ImGui::GetFontSize()) * 0.5f, 0.0f)));
    ImGui::SetNextItemWidth(width - (clear ? height : 0.0f));
    if (focus)
        ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##text", hint, text, (size_t)size);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    TextCentered(ImGui::GetWindowDrawList(), fontIcons, 14.0f, ImVec2(min.x + S(18.0f), min.y + height * 0.5f), Color(theme.muted), GLYPH_SEARCH);
    if (clear) {
        ImGui::SetCursorScreenPos(ImVec2(min.x + width - height, min.y));
        if (IconButton("clear", GLYPH_CLOSE, ImVec2(height, height), "Clear the filter"))
            text[0] = '\0';
    }
    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy(ImVec2(width, height));
    ImGui::PopID();
}

static bool Bar(const char* id, float* value, float length, bool vertical) {
    float thickness = S(20.0f);
    ImGui::PushID(id);
    ImGui::InvisibleButton("bar", vertical ? ImVec2(thickness, length) : ImVec2(length, thickness));
    ImGuiID key = ImGui::GetItemID();
    bool active = ImGui::IsItemActive();
    float hover = Animate(key, active || ImGui::IsItemHovered() ? 1.0f : 0.0f);
    float press = Animate(key + 1, active ? 1.0f : 0.0f, 0.08f);
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax(), mouse = ImGui::GetIO().MousePos;
    if (active)
        *value = ImClamp((vertical ? max.y - mouse.y : mouse.x - min.x) / length, 0.0f, 1.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float half = S(2.0f) + S(1.0f) * hover, filled = length * ImClamp(*value, 0.0f, 1.0f);
    // The track, the part of it up to the value, and where this ends
    ImVec2 start, end, fillStart, fillEnd, knob;
    if (vertical) {
        float x = min.x + thickness * 0.5f;
        start = ImVec2(x - half, min.y);
        end = fillEnd = ImVec2(x + half, max.y);
        fillStart = ImVec2(x - half, max.y - filled);
        knob = ImVec2(x, max.y - filled);
    }
    else {
        float y = min.y + thickness * 0.5f;
        start = fillStart = ImVec2(min.x, y - half);
        end = ImVec2(max.x, y + half);
        fillEnd = ImVec2(min.x + filled, y + half);
        knob = ImVec2(min.x + filled, y);
    }
    draw->AddRectFilled(start, end, White(0.18f), half);
    if (filled > half)
        draw->AddRectFilled(fillStart, fillEnd, Color(theme.accent), half);
    draw->AddCircleFilled(knob, S(4.0f) + S(3.0f) * hover + S(1.0f) * press, Color(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)), 32);
    ImGui::PopID();
    return active;
}

bool SeekBar(const char* id, float* value, float width) {
    return Bar(id, value, width, false);
}

bool VerticalBar(const char* id, float* value, float height) {
    return Bar(id, value, height, true);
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
