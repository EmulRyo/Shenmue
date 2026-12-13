#ifndef __WIDGETS_H__
#define __WIDGETS_H__

#include "imgui.h"

// The theme and the controls of the new interface, drawn by the application over the input of ImGui. Their changes are
// animated, with the time of the frame of ImGui. The sizes are logical pixels, scaled by S to the pixels of the window

namespace Ui {

// Glyphs of the icon font (Lucide, resources/fonts)
#define GLYPH_MENU      u8"\uE115"
#define GLYPH_SEARCH    u8"\uE151"
#define GLYPH_PANEL     u8"\uE12A"
#define GLYPH_PANEL_END u8"\uE435"
#define GLYPH_CLOSE     u8"\uE1B2"
#define GLYPH_OPEN      u8"\uE247"
#define GLYPH_RECENT    u8"\uE1F5"
#define GLYPH_EXPORT    u8"\uE19E"
#define GLYPH_GAME      u8"\uE0DF"
#define GLYPH_SETTINGS  u8"\uE154"
#define GLYPH_RESTORE   u8"\uE148"
#define GLYPH_TIMELINE  u8"\uE4C8"
#define GLYPH_EXTRACT   u8"\uE2CC"
#define GLYPH_HOME      u8"\uE0F5"
#define GLYPH_MAP       u8"\uE110"
#define GLYPH_FILE      u8"\uE0C0"
#define GLYPH_CHARACTERS u8"\uE1A4"
#define GLYPH_CUTSCENE  u8"\uE29B"
#define GLYPH_MUSIC     u8"\uE122"
#define GLYPH_PLAY      u8"\uE13C"
#define GLYPH_FOLDER    u8"\uE0D7"
#define GLYPH_COLLAPSED u8"\uE06F"
#define GLYPH_EXPANDED  u8"\uE06D"
#define GLYPH_VOLUME_LOW u8"\uE1AA"
#define GLYPH_VOLUME    u8"\uE1AB"
#define GLYPH_MUTED     u8"\uE1AC"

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
float Scale();
// The glyph of an icon of the views (ui/icons.h), NULL if it has none
const char* IconGlyph(int icon);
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
bool PlayButton(const char* id, bool playing, float radius, const char* tooltip = nullptr);
// A button with an icon and a text (either can be empty), of the given width
bool Button(const char* id, const char* icon, const char* text, float width, const char* tooltip = nullptr);
// A row with its label and a switch, over the width available
bool Toggle(const char* label, bool* value, const char* tooltip = nullptr);
bool Slider(const char* label, float* value, float min, float max, const char* format);
// Options side by side, with a pill that slides to the selected one. columns: in each row, 0 for a single row
bool Segmented(const char* id, const char* const* labels, int count, int* selected, int columns = 0, const char* tooltip = nullptr);
// A button with the selected choice that opens the list of them, with the number of items of each if counts isn't null.
// Returns true when another is chosen
bool Dropdown(const char* id, const char* const* labels, const int* counts, int count, int* selected, float width, float height,
    const char* tooltip = nullptr);
// The box of the text that filters a list, with a button that clears it. focus: gives it the keyboard
void Filter(const char* id, char* text, int size, const char* hint, float width, float height, bool focus = false);
// The tooltip of the last control, after the mouse rests on it
void Tooltip(const char* text);
// A tooltip now, below the control at min and max, or above it if there is no room
void TooltipAt(ImVec2 min, ImVec2 max, const char* text);
// A bar of a fraction (0 to 1) over the given width, in pixels. Returns true while it is dragged, with the new one in value
bool SeekBar(const char* id, float* value, float width);
// The same over the given height, with 0 at the bottom
bool VerticalBar(const char* id, float* value, float height);
// A row of a list. The highlight of the selected one is drawn by the list
bool Row(const char* id, const char* title, const char* detail, const char* note, bool selected, float height);
bool Swatch(const char* id, const ImVec4& color, bool selected);
void Heading(const char* text);

}

#endif
