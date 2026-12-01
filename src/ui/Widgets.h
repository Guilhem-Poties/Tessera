#pragma once

// Controls from the design, as ImGui items. They return ParamModule-style
// flags where an edit can span several frames: Changed while editing, Commit
// when the edit is finished (that is when the caller commits to history).

#include "core/Math.h"
#include "model/Params.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace tessera::ui {

enum EditFlags { kNone = 0, kChanged = 1, kCommit = 2 };

// Bar slider: the fill shows the value, an optional label sits inside on the
// left, the value on the right. Dragging changes the value (Shift: finer);
// double-click types one in.
int SliderBar(const char* id, float& value, float min, float max, const char* label = nullptr, float width = -1,
              float height = 0, const char* format = "%.2f");
// Shows `placeholder` (dimmed) when `index` is out of range.
int Dropdown(const char* id, int& index, const std::vector<std::string>& options, float width = -1,
             const char* placeholder = nullptr);
bool Toggle(const char* id, bool& value);
bool Checkbox(const char* id, bool& value);
int ColorField(const char* id, Color& color, float width = -1);
bool IconButton(const char* id, const char* icon, bool active = false, const char* tooltip = nullptr,
                float size = 0, ImU32 iconColor = 0);
bool SearchField(const char* id, const char* hint, std::string& text, float width = -1);
// Collapsible section header with a count on the right. Returns `open`.
bool SectionHeader(const char* label, int count, bool& open);

// Panel header (Figma "Panel header"): a dark bar with the panel's tabs. The
// active tab sits on the panel colour; the others are dimmed. `equalWidth`
// spreads the tabs across the bar. Returns true when the active tab changed.
inline constexpr float kPanelHeaderHeight = 25;
bool PanelHeader(const char* const* labels, int count, int& active, bool equalWidth);
// Padded, scrollable content below a panel header. Always pair with EndPanelBody().
void BeginPanelBody(const char* id, ImVec2 padding = ImVec2(12, 12), ImGuiWindowFlags flags = 0);
void EndPanelBody();

// Parameter type marker: a ring, filled when the parameter is linked.
void TypeDot(ImDrawList* dl, ImVec2 center, ParamType type, bool filled, float radius = 4.0f);
// Link icon and the source name, in the accent colour. Returns true on click.
bool LinkChip(const char* id, const std::string& text);

// Text helpers
void TextColored(ImU32 color, const char* text);
void TextSemibold(const char* text, float size = 0, ImU32 color = 0);
void TextRight(const char* text, ImU32 color);   // right-aligned on the current line
float TextWidth(const char* text, float size = 0, bool semibold = false);

// Draws `text` clipped to `maxWidth` with an ellipsis.
void DrawTextClipped(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, const std::string& text,
                     float maxWidth);

// Checkerboard behind previews and thumbnails.
void DrawChecker(ImDrawList* dl, ImVec2 min, ImVec2 max, float cell, float rounding = 0);

std::string formatTime(float seconds, bool hundredths = true);   // 00:12.40

} // namespace tessera::ui
