#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <raylib.h>
#include "shell/shellUi.h"
#include "ui/icons.h"
#include "ui/input.h"
#include "ui/tooltip.h"
#include "ui/tree.h"

#define TREE_ROW        24.0f   // Height of a row
#define TREE_INDENT     14.0f   // Of each level of groups
#define TREE_ICON       16.0f
#define TREE_MARGIN     8.0f    // Around the filter
#define TREE_FILTER     32.0f   // Height of the filter

static const Color g_textColor = { 220, 220, 220, 255 };
static const Color g_dimmedColor = { 130, 130, 130, 255 };
static const Color g_failedColor = { 230, 70, 60, 255 };
static const Color g_editedColor = { 235, 170, 80, 255 };

// Case-insensitive. An empty filter is in every text
static bool Contains(const char* text, const char* filter) {
    if (filter[0] == '\0')
        return true;
    for (; *text != '\0'; text++) {
        size_t i = 0;
        while (filter[i] != '\0' && tolower((unsigned char)text[i]) == tolower((unsigned char)filter[i]))
            i++;
        if (filter[i] == '\0')
            return true;
    }
    return false;
}

static TreeGroup* Parent(Tree* tree) {
    return tree->depth > 0 ? &tree->groups[tree->depth - 1] : NULL;
}

// The rows of the current group are shown
static bool IsOpen(Tree* tree) {
    return tree->depth == 0 || Parent(tree)->open;
}

// Row of the content on the screen
static Rectangle RowBounds(const Tree* tree, float y) {
    return (Rectangle) { tree->view.x, tree->view.y + tree->scroll.y + y, tree->view.width, TREE_ROW };
}

static bool IsVisibleRow(const Tree* tree, Rectangle row) {
    return row.y + row.height > tree->view.y && row.y < tree->view.y + tree->view.height;
}

static bool IsClicked(Rectangle bounds) {
    return IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && ShellUi_IsHovered(bounds);
}

// key: the position of the row in the content
static void DrawRow(const Tree* tree, Rectangle row, bool selected) {
    ShellUi_Row(row, (uint32_t)(row.y - tree->view.y - tree->scroll.y + 0.5f), ShellUi_IsHovered(row), selected);
}

static void DrawIcon(int icon, float x, Rectangle row, Color color) {
    ShellUi_Icon(icon, (Rectangle) { x, row.y, TREE_ICON, row.height }, color);
}

// The eye at the right of a row. Returns true when it is clicked
static bool Toggle(Rectangle row, bool* visible, bool hiddenByParent) {
    Rectangle eye = { row.x + row.width - TREE_ICON - 8.0f, row.y, TREE_ICON + 8.0f, row.height };
    bool clicked = IsClicked(eye);
    if (clicked)
        *visible = !*visible;
    if (ShellUi_IsHovered(eye))
        Tooltip_Set(eye, *visible ? "Hide" : "Show");
    DrawIcon(*visible ? ICON_EYE_ON : ICON_EYE_OFF, eye.x + 4.0f, row, *visible && !hiddenByParent ? g_textColor : g_dimmedColor);
    return clicked;
}

void Tree_Begin(Tree* tree, Rectangle bounds) {
    tree->depth = 0;
    tree->y = 0.0f;
    ShellUi_BeginPanel(tree, bounds);
    bool focus = !Input_IsTyping() && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) && IsKeyPressed(KEY_F);
    ShellUi_Filter((Rectangle) { bounds.x + TREE_MARGIN, bounds.y + TREE_MARGIN, bounds.width - 2.0f * TREE_MARGIN, TREE_FILTER }, tree->filter,
        TREE_FILTER_SIZE, "Filter (Ctrl+F)", focus);
    float top = TREE_FILTER + 2.0f * TREE_MARGIN;
    ShellUi_BeginRows((Rectangle) { bounds.x, bounds.y + top, bounds.width - 2.0f, bounds.height - top - TREE_MARGIN }, tree->contentHeight,
        &tree->scroll, &tree->view);
}

void Tree_BeginGroup(Tree* tree, const char* name, bool* expanded, bool* visible) {
    if (tree->depth == TREE_MAX_DEPTH)
        return;
    const TreeGroup* parent = Parent(tree);
    bool parentOpen = IsOpen(tree);
    TreeGroup* group = &tree->groups[tree->depth++];
    group->y = tree->y;
    snprintf(group->name, sizeof(group->name), "%s", name);
    group->expanded = expanded;
    group->visible = visible;
    group->matched = (parent != NULL && parent->matched) || (tree->filter[0] != '\0' && Contains(name, tree->filter));
    group->hidden = (parent != NULL && parent->hidden) || (visible != NULL && !*visible);
    group->open = parentOpen && (tree->filter[0] != '\0' || *expanded);
    group->changed = false;
    group->count = 0;
    group->matches = 0;
    if (parentOpen)
        tree->y += TREE_ROW;
}

bool Tree_EndGroup(Tree* tree) {
    if (tree->depth == 0)
        return false;
    TreeGroup* group = &tree->groups[--tree->depth];
    TreeGroup* parent = Parent(tree);
    if (parent != NULL) {
        parent->count += group->count;
        parent->matches += group->matches;
    }
    if (!IsOpen(tree))
        return false;
    // Without the groups that have nothing that contains the filter
    if (tree->filter[0] != '\0' && group->matches == 0) {
        tree->y = group->y;
        return false;
    }

    Rectangle row = RowBounds(tree, group->y);
    if (!IsVisibleRow(tree, row))
        return false;
    bool hiddenByParent = parent != NULL && parent->hidden;
    DrawRow(tree, row, false);
    float x = row.x + 4.0f + tree->depth * TREE_INDENT;
    float right = row.x + row.width - (group->visible != NULL ? TREE_ICON + 12.0f : 4.0f);
    bool changed = group->visible != NULL && Toggle(row, group->visible, hiddenByParent);
    if (!changed && IsClicked((Rectangle) { row.x, row.y, right - row.x, row.height }))
        *group->expanded = !*group->expanded;

    Color color = group->hidden ? g_dimmedColor : g_textColor;
    DrawIcon(group->open ? ICON_ARROW_DOWN_FILL : ICON_ARROW_RIGHT_FILL, x, row, color);
    // The count at the right, of the items that contain the filter if there is one
    const char* count = tree->filter[0] != '\0' ? TextFormat("%d/%d", group->matches, group->count) : TextFormat("%d", group->count);
    float countWidth = ShellUi_TextWidth(count);
    right -= 6.0f;
    ShellUi_Text(row, right - countWidth - 1.0f, countWidth + 1.0f, count, g_dimmedColor, false, true);
    float start = x + TREE_ICON + 4.0f;
    ShellUi_Text(row, start, right - countWidth - 8.0f - start, group->name, color, true, false);
    return changed;
}

bool Tree_Item(Tree* tree, const char* text, int flags, bool* visible) {
    TreeGroup* parent = Parent(tree);
    bool matched = (parent != NULL && parent->matched) || Contains(text, tree->filter);
    if (parent != NULL) {
        parent->count++;
        parent->matches += matched;
    }
    bool selected = (flags & TREE_SELECTED) != 0;
    if (!matched)
        return false;
    if (!IsOpen(tree)) {
        // Revealed in the next frame, when its groups are expanded
        if (selected && tree->reveal && tree->revealExpand) {
            for (int i = 0; i < tree->depth; i++)
                *tree->groups[i].expanded = true;
            tree->revealing = true;
        }
        return false;
    }

    float y = tree->y;
    tree->y += TREE_ROW;
    if (selected && tree->reveal) {
        if (y < -tree->scroll.y)
            tree->scroll.y = -y;
        else if (y + TREE_ROW > -tree->scroll.y + tree->view.height)
            tree->scroll.y = -(y + TREE_ROW - tree->view.height);
        tree->reveal = false;
    }
    Rectangle row = RowBounds(tree, y);
    if (!IsVisibleRow(tree, row))
        return false;

    bool hidden = parent != NULL && parent->hidden;
    DrawRow(tree, row, selected);
    if (flags & TREE_FAILED)
        ShellUi_Box((Rectangle) { row.x + 4.0f, row.y + 1.0f, row.width - 8.0f, row.height - 2.0f }, Fade(g_failedColor, 0.18f), 6.0f);
    float right = row.x + row.width - (visible != NULL ? TREE_ICON + 12.0f : 4.0f);
    bool toggled = visible != NULL && Toggle(row, visible, hidden);
    bool clicked = !toggled && IsClicked((Rectangle) { row.x, row.y, right - row.x, row.height });

    float x = row.x + 8.0f + tree->depth * TREE_INDENT;
    Color color = hidden || (visible != NULL && !*visible) || (flags & TREE_DIMMED) ? g_dimmedColor : g_textColor;
    if (flags & TREE_EDITED)
        color = hidden || (visible != NULL && !*visible) || (flags & TREE_DIMMED) ? Fade(g_editedColor, 0.6f) : g_editedColor;
    if (flags & TREE_FAILED) {
        DrawIcon(ICON_WARNING, x, row, g_failedColor);
        x += TREE_ICON + 4.0f;
    }
    ShellUi_Text(row, x + 4.0f, right - x - 4.0f, text, color, false, false);
    return clicked;
}

void Tree_End(Tree* tree) {
    while (tree->depth > 0)
        Tree_EndGroup(tree);
    ShellUi_EndRows();
    ShellUi_EndPanel();
    tree->contentHeight = tree->y;
    // The selected item wasn't found, or it is filtered out
    if (tree->reveal && !tree->revealing)
        tree->reveal = false;
    tree->revealing = false;
}

void Tree_Reveal(Tree* tree, bool expand) {
    tree->reveal = true;
    tree->revealExpand = expand;
}
