#ifndef __WIDGETS_H__
#define __WIDGETS_H__

#include "imgui.h"

// The theme and the controls of the new interface, drawn by the application over the input of ImGui. Their changes are
// animated, with the time of the frame of ImGui. The sizes are logical pixels, scaled by S to the pixels of the window

namespace Ui {

// Glyphs of the icon font of Windows (Segoe Fluent Icons, or Segoe MDL2 Assets in Windows 10)
#define ICON_OPEN       u8"\uE8E5"
#define ICON_SEARCH     u8"\uE721"
#define ICON_PANEL      u8"\uE90C"
#define ICON_PANEL_END  u8"\uE90D"
#define ICON_CAMERA     u8"\uE714"
#define ICON_MAP        u8"\uE707"

struct Theme {
    ImVec4  accent;
    ImVec4  text;
    ImVec4  muted;
    ImVec4  tint;       // Of the glass: its alpha is the opacity of the panels
    bool    glass;
};

extern Theme theme;
extern ImFont* fontText;
extern ImFont* fontBold;
extern ImFont* fontIcons;

// Loads the fonts and sets the style of the standard controls
void Init();
// The scale of the screen of the window, which can change when it is moved
void SetScale(float scale);
float S(float size);
// Crossfades the accent
void UpdateAccent(const ImVec4& target);

// Value of a control that follows its target, reaching it in about the given seconds. It starts at its target
float Animate(ImGuiID id, float target, float seconds = 0.14f);
ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t);
ImU32 Color(const ImVec4& color, float alpha = 1.0f);

void Text(ImDrawList* draw, ImFont* font, float size, ImVec2 position, ImU32 color, const char* text);
// Cut with an ellipsis if it is wider than width, in pixels
void TextCut(ImDrawList* draw, ImFont* font, float size, ImVec2 position, float width, ImU32 color, const char* text);
void TextCentered(ImDrawList* draw, ImFont* font, float size, ImVec2 center, ImU32 color, const char* text);
ImVec2 TextSize(ImFont* font, float size, const char* text);

// An image that fades to transparent from the fraction start of its height to its bottom, with its top corners rounded
void FadedImage(ImDrawList* draw, ImTextureID texture, ImVec2 min, ImVec2 max, ImVec2 uvMin, ImVec2 uvMax, float rounding, float start);

// A floating panel, in pixels: a window with a shadow, the blurred scene behind it (texture 0: none), the tint and an edge
// lit from above. Always ended by EndPanel
void BeginPanel(const char* name, ImVec2 position, ImVec2 size, ImTextureID blurred, float rounding);
void EndPanel();

bool IconButton(const char* id, const char* icon, ImVec2 size, const char* tooltip, bool active = false);
// A round button filled with the accent
bool PlayButton(const char* id, bool playing, float radius);
// A row with its label and a switch, over the width available
bool Toggle(const char* label, bool* value);
bool Slider(const char* label, float* value, float min, float max, const char* format);
// Options side by side, with a pill that slides to the selected one
bool Segmented(const char* id, const char* const* labels, int count, int* selected);
// A bar of a fraction (0 to 1) over the given width, in pixels. Returns true while it is dragged, with the new one in value
bool SeekBar(const char* id, float* value, float width);
// A row of a list. The highlight of the selected one is drawn by the list
bool Row(const char* id, const char* title, const char* detail, const char* note, bool selected, float height);
bool Swatch(const char* id, const ImVec4& color, bool selected);
void Heading(const char* text);

}

#endif
