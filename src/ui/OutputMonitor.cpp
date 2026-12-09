// Output monitor (architecture section 8): the composited timeline at the
// playhead. Not in the Figma file; styled with the same tokens.

#include "ui/App.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <imgui.h>

#include <cstdio>

namespace tessera::ui {

void drawOutputMonitor(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("Output", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    static const char* tabs[] = {"Output"};
    int tab = 0;
    PanelHeader(tabs, 1, tab, false);
    BeginPanelBody("##body", ImVec2(size::kPanelPadding, size::kPanelPadding), ImGuiWindowFlags_NoScrollbar);
    static const int sizes[][2] = {{640, 360}, {1280, 720}, {1920, 1080}};
    std::vector<std::string> names;
    int current = 0;
    for (int i = 0; i < 3; ++i) {
        char label[32];
        std::snprintf(label, sizeof label, "%d \xc3\x97 %d", sizes[i][0], sizes[i][1]);
        names.push_back(label);
        if (sizes[i][0] == app.ed.outputWidth) current = i;
    }
    if (Dropdown("##res", current, names, 120) & kCommit) {
        app.ed.outputWidth = sizes[current][0];
        app.ed.outputHeight = sizes[current][1];
    }
    char passes[48];
    if (app.rt.fusedNodes > 0)
        std::snprintf(passes, sizeof passes, "%d passes \xc2\xb7 %d fused", app.rt.passes, app.rt.fusedNodes);
    else
        std::snprintf(passes, sizeof passes, "%d passes", app.rt.passes);
    ImGui::SameLine(0, 12);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size::kField - size::kFont) * 0.5f - 1);
    TextColored(color::kTextDim, passes);
    ImGui::Dummy(ImVec2(0, 4));

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float aspect = (float)app.ed.outputWidth / (float)app.ed.outputHeight;
    ImVec2 size(avail.x, avail.x / aspect);
    if (size.y > avail.y) size = ImVec2(avail.y * aspect, avail.y);
    if (size.x > 1 && size.y > 1 && app.output.tex) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        p.x += (avail.x - size.x) * 0.5f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(0, 0, 0, 255), size::kRadius);
        dl->AddImageRounded((ImTextureID)(intptr_t)app.output.tex, p, ImVec2(p.x + size.x, p.y + size.y), ImVec2(0, 1), ImVec2(1, 0),
                            IM_COL32_WHITE, size::kRadius);
        dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), color::kBorder, size::kRadius);
    }
    EndPanelBody();
    ImGui::End();
}

} // namespace tessera::ui
