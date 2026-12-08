// The ImGui half of the parameter modules (architecture section 4): each
// module draws its own widget, styled after the design's inspector.

#include "model/ParamModules.h"

#include "model/Declarations.h"
#include "model/Operations.h"
#include "ui/App.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace tessera {

using namespace ui;

int FloatModule::drawWidget(const char* label, const ParamDecl& d, Value& v, bool readOnly) const {
    float f = valueAsFloat(v);
    ImGui::BeginDisabled(readOnly);
    int r = SliderBar(label, f, d.min, d.max);
    ImGui::EndDisabled();
    if (r & kChanged) v = f;
    return r;
}

int ChoiceModule::drawWidget(const char* label, const ParamDecl& d, Value& v, bool readOnly) const {
    int i = (int)valueAsFloat(v);
    ImGui::BeginDisabled(readOnly);
    int r = Dropdown(label, i, d.options);
    ImGui::EndDisabled();
    if (r & kChanged) v = i;
    return r;
}

int BoolModule::drawWidget(const char* label, const ParamDecl&, Value& v, bool readOnly) const {
    bool b = valueAsFloat(v) > 0.5f;
    ImGui::BeginDisabled(readOnly);
    bool changed = Toggle(label, b);
    ImGui::EndDisabled();
    if (changed) v = b;
    return changed ? Changed | Commit : None;
}

int ColorModule::drawWidget(const char* label, const ParamDecl&, Value& v, bool readOnly) const {
    Color c = valueAsColor(v);
    ImGui::BeginDisabled(readOnly);
    int r = ColorField(label, c);
    ImGui::EndDisabled();
    if (r & kChanged) v = c;
    return r;
}

int ColorListModule::drawWidget(const char* label, const ParamDecl&, Value& v, bool readOnly) const {
    ColorList list = std::holds_alternative<ColorList>(v) ? std::get<ColorList>(v) : ColorList{};
    int r = None;
    ImGui::BeginDisabled(readOnly);
    ImGui::PushID(label);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < list.size(); ++i) {
        ImGui::PushID((int)i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        float s = 16, y = p.y + (size::kField - s) * 0.5f;
        if (ImGui::InvisibleButton("##sw", ImVec2(s, size::kField))) ImGui::OpenPopup("##pick");
        dl->AddRectFilled(ImVec2(p.x - 1, y - 1), ImVec2(p.x + s + 1, y + s + 1), color::kText, 4);
        dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + s, y + s),
                          ImGui::ColorConvertFloat4ToU32(ImVec4(list[i].r, list[i].g, list[i].b, 1)), 3);
        if (ImGui::BeginPopup("##pick")) {
            float rgb[3] = {list[i].r, list[i].g, list[i].b};
            ImGui::SetNextItemWidth(200);
            if (ImGui::ColorPicker3("##p", rgb, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayHex)) {
                list[i] = {rgb[0], rgb[1], rgb[2]};
                r |= Changed;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) r |= Commit;
            ImGui::EndPopup();
        }
        ImGui::SameLine(0, 6);
        ImGui::PopID();
    }
    if (list.size() < (size_t)kMaxColors) {
        if (IconButton("##add", icon::kPlus, false, "Add a colour", size::kField)) {
            list.push_back(list.empty() ? Color{1, 1, 1} : list.back());
            r |= Changed | Commit;
        }
        ImGui::SameLine(0, 2);
    }
    if (list.size() > 1 && IconButton("##remove", icon::kMinus, false, "Remove the last colour", size::kField)) {
        list.pop_back();
        r |= Changed | Commit;
    }
    ImGui::PopID();
    ImGui::EndDisabled();
    if (r) v = list;
    return r;
}

int TextureModule::drawWidget(const char*, const ParamDecl&, Value&, bool) const {
    TextColored(color::kTextDim, "Not linked");
    return None;
}

int LabelModule::drawWidget(const char* label, const ParamDecl&, Value& v, bool readOnly) const {
    std::string s = std::holds_alternative<std::string>(v) ? std::get<std::string>(v) : std::string();
    if (readOnly) {
        ImGui::TextUnformatted(s.c_str());
        return None;
    }
    ImGui::SetNextItemWidth(-1);
    bool changed = ImGui::InputText(label, &s);
    int r = changed ? Changed : None;
    if (ImGui::IsItemDeactivatedAfterEdit()) r |= Commit;
    if (changed) v = s;
    return r;
}

int TimeModule::drawWidget(const char*, const ParamDecl& d, Value&, bool) const {
    TextColored(color::kTextDim, d.linkable ? "Graph time (link to drive it)" : "Clip time");
    return None;
}

int AnyModule::drawWidget(const char*, const ParamDecl&, Value&, bool) const {
    TextColored(color::kTextDim, "Not linked");
    return None;
}

namespace ui {

// One inspector row: type dot, name, then the module's widget, the link it
// comes from, or the live output value.
static bool paramRow(App& app, const Uid& owner, const ParamDecl& d) {
    Model& m = app.doc.model;
    Parameter* p = m.findParam(owner, d.name);
    if (!p) return false;
    ImGui::PushID(toString(p->uid).c_str());
    const Link* link = d.output ? nullptr : m.linkInto(p->uid);
    const LiveValue* live = app.rt.liveValue(p->uid);

    float x0 = ImGui::GetWindowPos().x, w = ImGui::GetWindowWidth();
    float pad = size::kPanelPadding;
    float rowH = 32, labelX = 28, widgetX = 120;
    ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    TypeDot(dl, ImVec2(x0 + 16, start.y + rowH * 0.5f), d.type, link || d.output);
    DrawTextClipped(dl, fonts().regular, size::kFont, ImVec2(x0 + labelX, start.y + (rowH - size::kFont) * 0.5f - 1),
                    color::kText, d.name, widgetX - labelX - 6);

    ImGui::SetCursorScreenPos(ImVec2(x0 + widgetX, start.y + (rowH - size::kField) * 0.5f));
    ImGui::PushItemWidth(w - widgetX - pad);
    bool structural = false;
    if (d.output) {
        ImGui::SetCursorScreenPos(ImVec2(x0 + widgetX, start.y + (rowH - size::kFont) * 0.5f - 1));
        TextColored(color::kTextDim, live ? describeLive(*live, &d).c_str() : "-");
    } else if (link) {
        Uid linkUid = link->uid;
        if (LinkChip("##link", m.displayName(link->sourceParam))) app.select(linkUid);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Linked through %s. Click to edit the link.",
                                                      m.displayName(link->converterUid).c_str());
        if (live) {
            ImGui::SameLine(0, 8);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size::kField - size::kFont) * 0.5f - 1);
            TextColored(color::kTextDim, describeLive(*live, &d).c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(x0 + w - pad - size::kField, start.y + (rowH - size::kField) * 0.5f));
        if (IconButton("##unlink", icon::kX, false, "Unlink", size::kField)) {
            ops::deleteEntity(app.doc, linkUid);
            app.commit("Unlink " + d.name);
            structural = true;
        }
    } else {
        int r = moduleFor(d.type).drawWidget("##value", d, p->value, false);
        if (r & ParamModule::Commit) app.commit("Edit " + d.name);
    }
    ImGui::PopItemWidth();
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + rowH));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return structural;
}

int countParams(App& app, const Uid& owner, bool outputs) {
    int n = 0;
    for (const ParamDecl& d : ownerDecls(app.doc, owner))
        if (d.output == outputs) ++n;
    return n;
}

void drawParams(App& app, const Uid& owner, bool outputs) {
    std::vector<ParamDecl> decls = ownerDecls(app.doc, owner);
    bool any = false;
    for (const ParamDecl& d : decls) {
        if (d.output != outputs) continue;
        any = true;
        if (paramRow(app, owner, d)) break;   // parameters changed under us
    }
    if (!any) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16);
        TextColored(color::kTextDim, outputs ? "No outputs" : "No parameters");
    }
}

} // namespace ui

} // namespace tessera
