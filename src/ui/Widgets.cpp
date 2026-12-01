#include "ui/Widgets.h"

#include "ui/Icons.h"
#include "ui/Theme.h"

#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace tessera::ui {

namespace {

// The slider drag in progress (one at a time).
struct SliderDrag {
    ImGuiID id = 0;
    float startValue = 0;
    float startX = 0;
    bool changed = false;
};
SliderDrag g_slider;

void drawIcon(ImDrawList* dl, ImVec2 center, const char* icon, ImU32 col, float size = size::kFont + 2) {
    ImFont* font = fonts().regular;
    ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0, icon);
    dl->AddText(font, size, ImVec2(std::round(center.x - ts.x * 0.5f), std::round(center.y - ts.y * 0.5f)), col, icon);
}

} // namespace

float TextWidth(const char* text, float size, bool semibold) {
    ImFont* font = semibold ? fonts().semibold : fonts().regular;
    return font->CalcTextSizeA(size > 0 ? size : size::kFont, FLT_MAX, 0, text).x;
}

void DrawTextClipped(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, const std::string& text,
                     float maxWidth) {
    if (maxWidth <= 0) return;
    if (font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x <= maxWidth) {
        dl->AddText(font, size, pos, color, text.c_str());
        return;
    }
    static const char* kEllipsis = "\xe2\x80\xa6";
    float ellipsis = font->CalcTextSizeA(size, FLT_MAX, 0, kEllipsis).x;
    size_t n = text.size();
    while (n > 0 && font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str(), text.c_str() + n).x + ellipsis > maxWidth) {
        --n;
        while (n > 0 && (text[n] & 0xC0) == 0x80) --n;   // stay on a UTF-8 boundary
    }
    std::string s = text.substr(0, n) + kEllipsis;
    dl->AddText(font, size, pos, color, s.c_str());
}

void DrawChecker(ImDrawList* dl, ImVec2 min, ImVec2 max, float cell, float rounding) {
    dl->AddRectFilled(min, max, color::kPreview, rounding);
    dl->PushClipRect(min, max, true);
    int row = 0;
    for (float y = min.y; y < max.y; y += cell, ++row)
        for (float x = min.x + (row % 2 ? cell : 0); x < max.x; x += cell * 2)
            dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + cell, max.x), std::min(y + cell, max.y)), color::kPreviewChecker);
    dl->PopClipRect();
}

std::string formatTime(float t, bool hundredths) {
    int cs = (int)std::lround(std::max(0.0f, t) * 100);
    char buf[32];
    if (hundredths) std::snprintf(buf, sizeof buf, "%02d:%02d.%02d", cs / 6000, (cs / 100) % 60, cs % 100);
    else std::snprintf(buf, sizeof buf, "%d:%02d", cs / 6000, (cs / 100) % 60);
    return buf;
}

void TextColored(ImU32 color, const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

void TextSemibold(const char* text, float size, ImU32 color) {
    ImGui::PushFont(fonts().semibold, size > 0 ? size : 0.0f);
    if (color) ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text);
    if (color) ImGui::PopStyleColor();
    ImGui::PopFont();
}

void TextRight(const char* text, ImU32 color) {
    float w = ImGui::CalcTextSize(text).x;
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - w);
    TextColored(color, text);
}

int SliderBar(const char* id, float& value, float min, float max, const char* label, float width, float height,
              const char* format) {
    if (width < 0) width = ImGui::GetContentRegionAvail().x;
    if (height <= 0) height = size::kField;
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##bar", ImVec2(width, height));
    ImGuiID iid = ImGui::GetItemID();
    bool hovered = ImGui::IsItemHovered();
    int result = kNone;

    // Relative drag, so a click alone never changes the value. Shift: fine.
    if (ImGui::IsItemActivated()) g_slider = {iid, value, ImGui::GetIO().MousePos.x, false};
    if (ImGui::IsItemActive() && g_slider.id == iid) {
        float dx = ImGui::GetIO().MousePos.x - g_slider.startX;
        float range = max - min;
        float v = std::clamp(g_slider.startValue + dx / width * range * (ImGui::GetIO().KeyShift ? 0.1f : 1.0f), min, max);
        if (v != value) {
            value = v;
            g_slider.changed = true;
            result |= kChanged;
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (ImGui::IsItemDeactivated() && g_slider.id == iid) {
        if (g_slider.changed) result |= kCommit;
        g_slider = {};
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) ImGui::OpenPopup("##edit");

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + width, p.y + height);
    dl->AddRectFilled(p, q, hovered ? color::kFieldHover : color::kField, size::kRadius);
    float t = max > min ? std::clamp((value - min) / (max - min), 0.0f, 1.0f) : 0.0f;
    if (t > 0) {
        ImDrawFlags corners = t >= 0.999f ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersLeft;
        dl->AddRectFilled(p, ImVec2(p.x + width * t, q.y), color::kAccent, size::kRadius, corners);
    }
    float ty = p.y + (height - ImGui::GetFontSize()) * 0.5f;
    char buf[32];
    std::snprintf(buf, sizeof buf, format, value);
    float vw = ImGui::CalcTextSize(buf).x;
    if (label && *label)
        DrawTextClipped(dl, fonts().regular, size::kFont, ImVec2(p.x + 8, ty), color::kText, label, width - vw - 24);
    dl->AddText(ImVec2(q.x - 8 - vw, ty), color::kText, buf);

    ImGui::SetNextWindowPos(p);
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    if (ImGui::BeginPopup("##edit")) {
        static float typed = 0;
        if (ImGui::IsWindowAppearing()) {
            typed = value;
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputFloat("##typed", &typed, 0, 0, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue)) {
            value = typed;   // typing may go past the slider range
            result |= kChanged | kCommit;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return result;
}

int Dropdown(const char* id, int& index, const std::vector<std::string>& options, float width, const char* placeholder) {
    if (width < 0) width = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = size::kField;
    if (ImGui::InvisibleButton("##dd", ImVec2(width, h))) ImGui::OpenPopup("##list");
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), hovered ? color::kFieldHover : color::kField, size::kRadius);
    bool valid = index >= 0 && index < (int)options.size();
    std::string preview = valid ? options[(size_t)index] : placeholder ? placeholder : std::to_string(index);
    float ty = p.y + (h - ImGui::GetFontSize()) * 0.5f;
    DrawTextClipped(dl, fonts().regular, size::kFont, ImVec2(p.x + 8, ty), valid || !placeholder ? color::kText : color::kTextDim,
                    preview, width - 32);
    drawIcon(dl, ImVec2(p.x + width - 12, p.y + h * 0.5f), icon::kChevronDown, color::kText);

    int result = kNone;
    ImGui::SetNextWindowPos(ImVec2(p.x, p.y + h + 2));
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    if (ImGui::BeginPopup("##list")) {
        for (int i = 0; i < (int)options.size(); ++i)
            if (ImGui::Selectable(options[(size_t)i].c_str(), i == index) && i != index) {
                index = i;
                result = kChanged | kCommit;
            }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return result;
}

bool Toggle(const char* id, bool& value) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = 28, h = 16;
    float y = p.y + (size::kField - h) * 0.5f;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, size::kField));
    if (clicked) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + w, y + h), value ? color::kAccent : color::kField, h * 0.5f);
    float knob = h * 0.5f - 2;
    float kx = value ? p.x + w - h * 0.5f : p.x + h * 0.5f;
    dl->AddCircleFilled(ImVec2(kx, y + h * 0.5f), knob, value ? color::kSelected : color::kTextDim);
    return clicked;
}

bool Checkbox(const char* id, bool& value) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = 14;
    float y = p.y + (size::kField - s) * 0.5f;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(s, size::kField));
    if (clicked) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (value) {
        dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + s, y + s), color::kText, 3);
        drawIcon(dl, ImVec2(p.x + s * 0.5f, y + s * 0.5f), icon::kCheck, color::kNode, 11);
    } else {
        dl->AddRect(ImVec2(p.x, y), ImVec2(p.x + s, y + s), color::kText, 3, 0, 1.5f);
    }
    return clicked;
}

int ColorField(const char* id, Color& c, float width) {
    if (width < 0) width = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = size::kField, sw = 16;
    if (ImGui::InvisibleButton("##swatch", ImVec2(width, h))) ImGui::OpenPopup("##picker");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sy = p.y + (h - sw) * 0.5f;
    dl->AddRectFilled(ImVec2(p.x - 1, sy - 1), ImVec2(p.x + sw + 1, sy + sw + 1), color::kText, 4);
    dl->AddRectFilled(ImVec2(p.x, sy), ImVec2(p.x + sw, sy + sw),
                      ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, 1)), 3);
    std::string hex = toHex(c);
    for (char& ch : hex) ch = (char)std::toupper((unsigned char)ch);
    dl->AddText(ImVec2(p.x + sw + 8, p.y + (h - ImGui::GetFontSize()) * 0.5f), color::kText, hex.c_str());

    int result = kNone;
    ImGui::SetNextWindowPos(ImVec2(p.x, p.y + h + 2));
    if (ImGui::BeginPopup("##picker")) {
        float rgb[3] = {c.r, c.g, c.b};
        ImGui::SetNextItemWidth(200);
        if (ImGui::ColorPicker3("##pick", rgb, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayHex)) {
            c = {rgb[0], rgb[1], rgb[2]};
            result |= kChanged;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) result |= kCommit;
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return result;
}

bool IconButton(const char* id, const char* icon, bool active, const char* tooltip, float sz, ImU32 iconColor) {
    if (sz <= 0) sz = size::kIconButton;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(sz, sz));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active || hovered) dl->AddRectFilled(p, ImVec2(p.x + sz, p.y + sz), active ? color::kField : color::kFieldHover, size::kRadius);
    drawIcon(dl, ImVec2(p.x + sz * 0.5f, p.y + sz * 0.5f), icon, iconColor ? iconColor : color::kText, std::min(16.0f, sz - 6));
    if (tooltip && hovered) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

bool SearchField(const char* id, const char* hint, std::string& text, float width) {
    if (width < 0) width = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 25;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), color::kField, size::kRadius);
    drawIcon(dl, ImVec2(p.x + 14, p.y + h * 0.5f), icon::kSearch, color::kText, 13);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 24, p.y));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, color::kText);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, (h - ImGui::GetFontSize()) * 0.5f));
    ImGui::SetNextItemWidth(width - 26);
    bool changed = ImGui::InputTextWithHint(id, hint, &text);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return changed;
}

bool SectionHeader(const char* label, int count, bool& open) {
    float x0 = ImGui::GetWindowPos().x;
    float w = ImGui::GetWindowWidth();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 30;
    ImGui::SetCursorScreenPos(ImVec2(x0, p.y));
    if (ImGui::InvisibleButton(label, ImVec2(w, h))) open = !open;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x0 + w, p.y + h), IM_COL32(120, 120, 120, 20));
    float pad = size::kPanelPadding;
    drawIcon(dl, ImVec2(x0 + pad + 6, p.y + h * 0.5f), open ? icon::kChevronDown : icon::kChevronRight, color::kText, 13);
    dl->AddText(fonts().semibold, size::kFont, ImVec2(x0 + pad + 18, p.y + (h - size::kFont) * 0.5f - 1), color::kText, label);
    if (count >= 0) {
        std::string n = std::to_string(count);
        float tw = ImGui::CalcTextSize(n.c_str()).x;
        dl->AddText(fonts().regular, size::kFontSmall, ImVec2(x0 + w - pad - tw, p.y + (h - size::kFontSmall) * 0.5f - 1),
                    color::kText, n.c_str());
    }
    return open;
}

bool PanelHeader(const char* const* labels, int count, int& active, bool equalWidth) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = kPanelHeaderHeight;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), color::kHeader);
    bool changed = false;
    float x = p.x;
    for (int i = 0; i < count; ++i) {
        bool on = i == active;
        ImFont* font = on ? fonts().semibold : fonts().regular;
        float tw = font->CalcTextSizeA(size::kFont, FLT_MAX, 0, labels[i]).x;
        float tabW = equalWidth ? w / (float)count : std::max(75.0f, tw + 24);
        ImGui::SetCursorScreenPos(ImVec2(x, p.y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(tabW, h)) && !on) {
            active = i;
            changed = true;
        }
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (on) dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + tabW, p.y + h), color::kPanel);
        dl->AddText(font, size::kFont, ImVec2(std::round(x + (tabW - tw) * 0.5f), p.y + (h - size::kFont) * 0.5f - 1),
                    on || hovered ? color::kText : color::kTextDim, labels[i]);
        x += tabW;
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    return changed;
}

void BeginPanelBody(const char* id, ImVec2 padding, ImGuiWindowFlags flags) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding, flags);
    ImGui::PopStyleVar();
}

void EndPanelBody() { ImGui::EndChild(); }

void TypeDot(ImDrawList* dl, ImVec2 c, ParamType type, bool filled, float r) {
    ImU32 col = paramTypeColor(type);
    if (filled) dl->AddCircleFilled(c, r, col);
    else dl->AddCircle(c, r - 0.75f, col, 0, 1.5f);
}

bool LinkChip(const char* id, const std::string& text) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = 18 + ImGui::CalcTextSize(text.c_str()).x;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, size::kField));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = p.y + size::kField * 0.5f;
    drawIcon(dl, ImVec2(p.x + 6, cy), icon::kLink, color::kAccent, 12);
    dl->AddText(ImVec2(p.x + 18, cy - ImGui::GetFontSize() * 0.5f), color::kAccent, text.c_str());
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

} // namespace tessera::ui
