#include "ui/Theme.h"

#include "ui/App.h"
#include "ui/Icons.h"

#include <cstddef>

namespace tessera::assets {
extern const unsigned char Inter_Regular_ttf[];
extern const std::size_t Inter_Regular_ttf_size;
extern const unsigned char Inter_SemiBold_ttf[];
extern const std::size_t Inter_SemiBold_ttf_size;
extern const unsigned char lucide_subset_ttf[];
extern const std::size_t lucide_subset_ttf_size;
} // namespace tessera::assets

namespace tessera::ui {

const Category& categoryOf(std::string_view c) {
    static const Category media{"Media", "Media node", IM_COL32(0xe7, 0x08, 0x04, 255), color::kText, icon::kVideo};
    static const Category generator{"Generators", "Generator node", IM_COL32(0xc7, 0x10, 0xc4, 255), color::kText, icon::kSparkles};
    static const Category effect{"Effects", "Effect node", IM_COL32(0x42, 0x16, 0xde, 255), color::kText, icon::kWandSparkles};
    static const Category variable{"Variables", "Variable node", IM_COL32(0xfa, 0xfe, 0x18, 255), color::kTextOnLight, icon::kVariable};
    static const Category converter{"Converters", "Converter node", IM_COL32(0x26, 0xdc, 0x2c, 255), color::kTextOnLight, icon::kArrowRightLeft};
    static const Category other{"Other", "Node", IM_COL32(0x24, 0x24, 0x24, 255), color::kText, icon::kMonitor};
    static const Category transition{"Transitions", "Transition node", color::kClipTransition, color::kText, icon::kChevronsLeftRight};
    // Effect folders of the shader library: one group each, styled as effects.
    static const Category folders[] = {
        {"Color", "Effect node", effect.color, effect.text, effect.icon},
        {"Distortion", "Effect node", effect.color, effect.text, effect.icon},
        {"Stylise", "Effect node", effect.color, effect.text, effect.icon},
        {"Glitch", "Effect node", effect.color, effect.text, effect.icon},
        {"FX", "Effect node", effect.color, effect.text, effect.icon},
        {"Processing", "Effect node", effect.color, effect.text, effect.icon},
        {"Tools", "Effect node", effect.color, effect.text, effect.icon},
        {"Blend", "Effect node", effect.color, effect.text, effect.icon},
    };
    for (const Category& f : folders)
        if (c == f.group) return f;
    if (c == "Transition") return transition;
    if (c == "Media") return media;
    if (c == "Generator") return generator;
    if (c == "Filter" || c == "Mixer" || c == "Effect") return effect;
    if (c == "Value" || c == "Variable") return variable;
    if (c == "Converter") return converter;
    return other;
}

ImU32 paramTypeColor(ParamType t) {
    switch (t) {
        case ParamType::Float: return IM_COL32(0xdb, 0xd3, 0xd3, 255);
        case ParamType::Choice: return IM_COL32(0xb4, 0xb3, 0xc3, 255);
        case ParamType::Bool: return IM_COL32(0xbd, 0x08, 0x08, 255);
        case ParamType::Color: return IM_COL32(0xd5, 0xab, 0x70, 255);
        case ParamType::ColorList: return IM_COL32(0xda, 0xfb, 0x32, 255);   // "List" in the design
        case ParamType::Texture: return IM_COL32(0xd6, 0x7f, 0x7f, 255);
        case ParamType::Time: return IM_COL32(0x7f, 0xc8, 0xd6, 255);
        default: return color::kPort;                                        // any, label
    }
}

ImU32 withAlpha(ImU32 c, float alpha) {
    ImU32 a = (ImU32)((float)((c >> IM_COL32_A_SHIFT) & 0xff) * alpha);
    return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

ImVec4 toVec4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

static Fonts g_fonts;

const Fonts& fonts() { return g_fonts; }

static ImFont* addFont(const unsigned char* data, std::size_t size) {
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;   // the data is static
    ImFont* font = io.Fonts->AddFontFromMemoryTTF((void*)data, (int)size, size::kFont, &cfg);
    ImFontConfig icons;
    icons.FontDataOwnedByAtlas = false;
    icons.MergeMode = true;
    icons.GlyphOffset = ImVec2(0, 1.5f);   // Lucide sits a little high next to Inter
    io.Fonts->AddFontFromMemoryTTF((void*)assets::lucide_subset_ttf, (int)assets::lucide_subset_ttf_size, size::kFont, &icons);
    return font;
}

void loadFonts() {
    g_fonts.regular = addFont(assets::Inter_Regular_ttf, assets::Inter_Regular_ttf_size);
    g_fonts.semibold = addFont(assets::Inter_SemiBold_ttf, assets::Inter_SemiBold_ttf_size);
    ImGui::GetIO().FontDefault = g_fonts.regular;
}

void applyTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.FontSizeBase = size::kFont;
    s.WindowRounding = 0;
    s.ChildRounding = 0;
    s.FrameRounding = size::kRadius;
    s.PopupRounding = size::kRadius;
    s.GrabRounding = size::kRadius;
    s.TabRounding = 0;
    s.ScrollbarRounding = size::kRadius;
    s.WindowBorderSize = 0;
    s.FrameBorderSize = 0;
    s.PopupBorderSize = 1;
    s.TabBarBorderSize = 0;
    s.DockingSeparatorSize = 1;
    s.WindowPadding = ImVec2(size::kPanelPadding, size::kPanelPadding);
    s.FramePadding = ImVec2(8, 5);
    s.ItemSpacing = ImVec2(6, 6);
    s.ItemInnerSpacing = ImVec2(6, 4);
    s.IndentSpacing = 14;
    s.ScrollbarSize = 8;
    s.GrabMinSize = 8;

    ImVec4* c = s.Colors;
    auto set = [&](ImGuiCol idx, ImU32 color) { c[idx] = toVec4(color); };
    set(ImGuiCol_Text, color::kText);
    set(ImGuiCol_TextDisabled, color::kTextDim);
    set(ImGuiCol_WindowBg, color::kPanel);
    set(ImGuiCol_ChildBg, color::kPanel);
    set(ImGuiCol_PopupBg, IM_COL32(0x16, 0x19, 0x1f, 250));
    set(ImGuiCol_Border, color::kBorder);
    set(ImGuiCol_FrameBg, color::kField);
    set(ImGuiCol_FrameBgHovered, color::kFieldHover);
    set(ImGuiCol_FrameBgActive, color::kFieldHover);
    set(ImGuiCol_TitleBg, color::kHeader);
    set(ImGuiCol_TitleBgActive, color::kHeader);
    set(ImGuiCol_TitleBgCollapsed, color::kHeader);
    set(ImGuiCol_MenuBarBg, color::kHeader);
    set(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    set(ImGuiCol_ScrollbarGrab, color::kField);
    set(ImGuiCol_ScrollbarGrabHovered, color::kFieldHover);
    set(ImGuiCol_ScrollbarGrabActive, color::kAccent);
    set(ImGuiCol_CheckMark, color::kText);
    set(ImGuiCol_SliderGrab, color::kAccent);
    set(ImGuiCol_SliderGrabActive, color::kAccent);
    set(ImGuiCol_Button, color::kField);
    set(ImGuiCol_ButtonHovered, color::kFieldHover);
    set(ImGuiCol_ButtonActive, withAlpha(color::kAccent, 0.6f));
    set(ImGuiCol_Header, color::kField);
    set(ImGuiCol_HeaderHovered, IM_COL32(0x78, 0x78, 0x78, 38));
    set(ImGuiCol_HeaderActive, color::kFieldHover);
    set(ImGuiCol_Separator, color::kBorder);
    set(ImGuiCol_SeparatorHovered, color::kAccent);
    set(ImGuiCol_SeparatorActive, color::kAccent);
    set(ImGuiCol_ResizeGrip, IM_COL32(0, 0, 0, 0));
    set(ImGuiCol_ResizeGripHovered, color::kAccent);
    set(ImGuiCol_ResizeGripActive, color::kAccent);
    set(ImGuiCol_Tab, color::kHeader);
    set(ImGuiCol_TabHovered, color::kPanel);
    set(ImGuiCol_TabSelected, color::kPanel);
    set(ImGuiCol_TabSelectedOverline, color::kPanel);
    set(ImGuiCol_TabDimmed, color::kHeader);
    set(ImGuiCol_TabDimmedSelected, color::kPanel);
    set(ImGuiCol_TabDimmedSelectedOverline, color::kPanel);
    set(ImGuiCol_DockingPreview, withAlpha(color::kAccent, 0.4f));
    set(ImGuiCol_DockingEmptyBg, color::kHeader);
    set(ImGuiCol_TableHeaderBg, color::kHeader);
    set(ImGuiCol_TableBorderStrong, color::kBorder);
    set(ImGuiCol_TableBorderLight, color::kBorder);
    set(ImGuiCol_TableRowBg, IM_COL32(0, 0, 0, 0));
    set(ImGuiCol_TableRowBgAlt, IM_COL32(255, 255, 255, 6));
    set(ImGuiCol_TextSelectedBg, withAlpha(color::kAccent, 0.35f));
    set(ImGuiCol_NavCursor, color::kAccent);
    set(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 140));
}

} // namespace tessera::ui
