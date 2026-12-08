#pragma once

// Design tokens from the Tessera Figma file (page "Components"): colours,
// fonts and sizes. The Figma file is drawn at 3x; values here are at 1x.

#include "model/Params.h"

#include <imgui.h>

#include <string>
#include <string_view>

namespace tessera::ui {

namespace color {
// Surfaces
inline constexpr ImU32 kPanel = IM_COL32(0x0d, 0x10, 0x14, 255);
inline constexpr ImU32 kHeader = IM_COL32(0x07, 0x09, 0x0b, 255);       // panel tab bars
inline constexpr ImU32 kNode = IM_COL32(0x16, 0x19, 0x1f, 255);
inline constexpr ImU32 kCanvas = IM_COL32(0x07, 0x09, 0x0b, 255);       // inside the graph frame
inline constexpr ImU32 kPreview = IM_COL32(0x1e, 0x21, 0x27, 255);     // checkerboard behind previews
inline constexpr ImU32 kPreviewChecker = IM_COL32(0x2a, 0x2e, 0x35, 255);
inline constexpr ImU32 kField = IM_COL32(0x78, 0x78, 0x78, 51);         // #787878 at 20 %
inline constexpr ImU32 kFieldHover = IM_COL32(0x78, 0x78, 0x78, 82);
inline constexpr ImU32 kBorder = IM_COL32(0x2a, 0x2f, 0x38, 255);
// Text
inline constexpr ImU32 kText = IM_COL32(0xfb, 0xfc, 0xfc, 255);
inline constexpr ImU32 kTextDim = IM_COL32(0xfb, 0xfc, 0xfc, 128);
inline constexpr ImU32 kTextOnLight = IM_COL32(0x0d, 0x10, 0x14, 255);   // header text on Variable / Converter nodes
// Accents and states
inline constexpr ImU32 kAccent = IM_COL32(0x80, 0xa0, 0xcb, 255);       // slider fill, links, toggles
inline constexpr ImU32 kSelected = IM_COL32(0xff, 0xff, 0xff, 255);
inline constexpr ImU32 kError = IM_COL32(0xe5, 0x48, 0x4d, 255);
inline constexpr ImU32 kErrorBg = IM_COL32(0xe5, 0x48, 0x4d, 38);
inline constexpr ImU32 kErrorText = IM_COL32(0xff, 0x8b, 0x8e, 255);
inline constexpr ImU32 kPort = IM_COL32(0xe6, 0xe6, 0xe6, 255);
// Timeline
inline constexpr ImU32 kClipMedia = IM_COL32(0x85, 0x0b, 0x0b, 255);
inline constexpr ImU32 kClipGraph = IM_COL32(0x4c, 0x5f, 0x79, 255);
inline constexpr ImU32 kClipGenerator = IM_COL32(0x73, 0x10, 0x75, 255);
inline constexpr ImU32 kClipEffect = IM_COL32(0x42, 0x16, 0xde, 255);
inline constexpr ImU32 kClipTransition = IM_COL32(0x0e, 0x7c, 0x86, 255);
inline constexpr ImU32 kLoop = IM_COL32(0x25, 0xca, 0x77, 255);
inline constexpr ImU32 kCue = IM_COL32(0x5e, 0xc8, 0xe5, 255);
inline constexpr ImU32 kHold = IM_COL32(0xfb, 0xfc, 0xfc, 255);
inline constexpr ImU32 kPlayhead = IM_COL32(0xfb, 0xfc, 0xfc, 255);
} // namespace color

namespace size {
inline constexpr float kFont = 12;          // body text
inline constexpr float kFontSmall = 11;
inline constexpr float kFontTitle = 14;
inline constexpr float kRadius = 4;
inline constexpr float kPanelPadding = 12;
inline constexpr float kRow = 26;           // tree and list rows
inline constexpr float kField = 22;         // inspector widgets
inline constexpr float kIconButton = 24;
} // namespace size

// Node categories as the design groups them. NodeType.category values map
// onto these: Filter and Mixer are Effects, Value is Variable, Output is Other.
struct Category {
    const char* group;   // one of kCategoryGroups
    const char* noun;    // "Media node", "Generator node"…
    ImU32 color;
    ImU32 text;          // header text on that colour
    const char* icon;
};
const Category& categoryOf(std::string_view nodeTypeCategory);
// Library groups, in display order. The shader library's folders (Color,
// Distortion…) each get a group of effect nodes.
inline constexpr const char* kCategoryGroups[] = {"Media", "Generators", "Effects", "Color", "Distortion", "Stylise",
                                                  "Glitch", "FX", "Processing", "Tools", "Blend", "Transitions",
                                                  "Variables", "Converters", "Other"};

ImU32 paramTypeColor(ParamType type);
ImU32 withAlpha(ImU32 color, float alpha);
ImVec4 toVec4(ImU32 color);

// Fonts: Inter with the Lucide icons merged in, so icons can sit in any string.
struct Fonts {
    ImFont* regular = nullptr;
    ImFont* semibold = nullptr;
};
const Fonts& fonts();
void loadFonts();
void applyTheme();

} // namespace tessera::ui
