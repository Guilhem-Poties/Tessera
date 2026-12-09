// Inspector (Figma: "Inspector panel"): a header with the selection's kind
// badge, name and description, then collapsible Parameters, Advanced and Info
// sections. Shaders open in a code editor with compile errors.

#include "model/Declarations.h"
#include "model/Operations.h"
#include "model/ShaderFormat.h"
#include "ui/App.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstdio>

namespace tessera::ui {

namespace {

struct Badge {
    ImU32 color;
    const char* icon;
    ImU32 iconColor = color::kText;
};

struct Sections {
    bool parameters = true, advanced = false, info = false;
};
Sections g_sections;

// ── Layout: rows share the parameter row's columns ─────────
constexpr float kLabelX = 28, kWidgetX = 120, kRowH = 32;

// Starts a row: draws the label, then places the cursor on the widget column.
void beginRow(const char* label) {
    float x0 = ImGui::GetWindowPos().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(ImVec2(x0 + kLabelX, p.y + (kRowH - size::kFont) * 0.5f - 1), color::kText, label);
    ImGui::SetCursorScreenPos(ImVec2(x0 + kWidgetX, p.y + (kRowH - size::kField) * 0.5f));
    ImGui::PushID(label);
    ImGui::PushItemWidth(ImGui::GetWindowWidth() - kWidgetX - size::kPanelPadding);
    ImGui::GetStateStorage()->SetFloat(ImGui::GetID("##rowY"), p.y);
}

void endRow() {
    float y = ImGui::GetStateStorage()->GetFloat(ImGui::GetID("##rowY"));
    ImGui::PopItemWidth();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + size::kPanelPadding, y + kRowH));
    ImGui::Dummy(ImVec2(0, 0));
}

void floatRow(App& app, const char* label, float& v, float mn, float mx, const char* format = "%.2f") {
    beginRow(label);
    if (SliderBar("##v", v, mn, mx, nullptr, -1, 0, format) & kCommit) app.commit(std::string("Edit ") + label);
    endRow();
}

void textRow(App& app, const char* label, std::string& s) {
    beginRow(label);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputText("##v", &s);
    if (ImGui::IsItemDeactivatedAfterEdit()) app.commit(std::string("Rename"));
    endRow();
}

void choiceRow(App& app, const char* label, int& index, const std::vector<std::string>& options) {
    beginRow(label);
    if (Dropdown("##v", index, options) & kCommit) app.commit(std::string("Edit ") + label);
    endRow();
}

void blendRow(App& app, const char* label, BlendMode& mode) {
    int i = (int)mode;
    std::vector<std::string> names(std::begin(kBlendModeNames), std::end(kBlendModeNames));
    beginRow(label);
    if (Dropdown("##v", i, names) & kCommit) {
        mode = (BlendMode)i;
        app.commit(std::string("Edit ") + label);
    }
    endRow();
}

void infoRow(App& app, const char* label, const std::string& value, const Uid& target = {}) {
    beginRow(label);
    if (!target.is_nil() && app.doc.model.kindOf(target) != Kind::None) {
        if (LinkChip("##ref", value)) app.select(target);
    } else {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size::kField - size::kFont) * 0.5f - 1);
        TextColored(color::kTextDim, value.c_str());
    }
    endRow();
}

// ── Header ─────────────────────────────────────────────────
void header(App& app, const Badge& badge, const std::string& name, const std::string& subtitle) {
    float x0 = ImGui::GetWindowPos().x, w = ImGui::GetWindowWidth();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 56, pad = size::kPanelPadding;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 b0(x0 + pad, p.y + (h - 24) * 0.5f);
    dl->AddRectFilled(b0, ImVec2(b0.x + 24, b0.y + 24), badge.color, size::kRadius);
    ImVec2 ts = fonts().regular->CalcTextSizeA(14, FLT_MAX, 0, badge.icon);
    dl->AddText(fonts().regular, 14, ImVec2(b0.x + 12 - ts.x * 0.5f, b0.y + 12 - ts.y * 0.5f + 1), badge.iconColor, badge.icon);
    float tx = b0.x + 34;
    DrawTextClipped(dl, fonts().semibold, size::kFontTitle, ImVec2(tx, p.y + 12), color::kText, name, w - (tx - x0) - 40);
    DrawTextClipped(dl, fonts().regular, size::kFontSmall, ImVec2(tx, p.y + 31), color::kText, subtitle, w - (tx - x0) - 40);
    ImGui::SetCursorScreenPos(ImVec2(x0 + w - pad - size::kIconButton, p.y + (h - size::kIconButton) * 0.5f));
    if (IconButton("##more", icon::kEllipsis, false, "More")) ImGui::OpenPopup("##more");
    if (ImGui::BeginPopup("##more")) {
        if (ImGui::MenuItem("Delete", "Del")) app.deleteSelection();
        if (ImGui::MenuItem("Copy uid")) ImGui::SetClipboardText(toString(app.ed.selection).c_str());
        ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    ImGui::Dummy(ImVec2(0, 0));
}

// Numbers instances of a node type within its graph: "Blur 1", "Blur 2"…
std::string nodeName(const Model& m, const Uid& node) {
    const Node* n = m.nodes.find(node);
    int index = 0;
    for (const Node& o : m.nodes) {
        if (o.graphUid == n->graphUid && o.typeUid == n->typeUid) ++index;
        if (o.uid == node) break;
    }
    return m.displayName(node) + " " + std::to_string(index);
}

// ── Shader editor ──────────────────────────────────────────
void shaderEditor(App& app, const Uid& shaderUid) {
    Model& m = app.doc.model;
    Shader* s = m.shaders.find(shaderUid);
    const std::string* source = shaderSource(app.doc, shaderUid);
    bool builtin = isBuiltinPath(s->path);

    if (builtin) {
        TextColored(color::kTextDim, "Built-in shaders are read-only.");
        if (ImGui::Button("Copy into project")) {
            Uid copy = ops::copyShaderIntoProject(app.doc, shaderUid, app.ed.selectedFolder);
            app.select(copy);
            app.commit("Copy shader into project");
            return;
        }
    }
    std::string& buffer = app.ed.shaderBuffers[shaderUid];
    if (buffer.empty() && source) buffer = *source;
    bool modified = source && buffer != *source;

    bool compile = false;
    if (!builtin) {
        compile = ImGui::Button("Compile");
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3);
        TextColored(color::kTextDim, modified ? "Ctrl+Enter to compile \xc2\xb7 modified" : "Ctrl+Enter to compile");
    }
    std::string error = app.rt.shaderError(app.doc, shaderUid);
    float wrap = ImGui::GetContentRegionAvail().x - 16;
    float errorHeight = error.empty() ? 0 : std::min(160.0f, ImGui::CalcTextSize(error.c_str(), nullptr, false, wrap).y + 16);
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput | (builtin ? ImGuiInputTextFlags_ReadOnly : 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, color::kHeader);
    ImGui::InputTextMultiline("##source", &buffer, ImVec2(-1, std::max(200.0f, ImGui::GetContentRegionAvail().y - errorHeight - 8)), flags);
    ImGui::PopStyleColor();
    bool editorFocused = ImGui::IsItemActive() || ImGui::IsItemFocused();
    ImGuiIO& io = ImGui::GetIO();
    if (!builtin && (io.KeyCtrl || io.KeySuper) && ImGui::IsKeyPressed(ImGuiKey_Enter, false) &&
        (editorFocused || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)))
        compile = true;
    if (compile) {
        std::string why;
        bool ok = ops::setShaderSource(app.doc, shaderUid, buffer, &why);
        app.commit("Compile " + s->label);
        error = app.rt.shaderError(app.doc, shaderUid);
        app.setStatus(!ok ? why : error.empty() ? "Compiled " + app.doc.model.shaders.find(shaderUid)->label : "Shader failed to compile");
    }
    if (!error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kErrorBg);
        ImGui::BeginChild("errors", ImVec2(-1, errorHeight), ImGuiChildFlags_None);
        ImGui::SetCursorPos(ImVec2(8, 8));
        ImGui::PushStyleColor(ImGuiCol_Text, color::kErrorText);
        ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted((std::string(icon::kTriangleAlert) + "  " + error).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
}

// ── Per kind ───────────────────────────────────────────────
void inspectNode(App& app, const Uid& uid) {
    Model& m = app.doc.model;
    const Node* n = m.nodes.find(uid);
    const NodeType* t = m.nodeTypes.find(n->typeUid);
    const Category& cat = categoryOf(t ? t->category : "");
    header(app, {cat.color, cat.icon, cat.text}, nodeName(m, uid), std::string(cat.noun) + " \xc2\xb7 " + (t ? t->label : "?"));
    if (SectionHeader("Parameters", countParams(app, uid), g_sections.parameters)) drawParams(app, uid);
    std::string error = t && t->kind == "shader" ? app.rt.shaderError(app.doc, t->backingUid) : "";
    if (SectionHeader("Advanced", countParams(app, uid, true), g_sections.advanced)) {
        drawParams(app, uid, true);
        if (!error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::kErrorText);
            ImGui::TextWrapped("%s Shader failed to compile. Select the shader to edit it.", icon::kTriangleAlert);
            ImGui::PopStyleColor();
        }
    }
    if (SectionHeader("Info", -1, g_sections.info)) {
        infoRow(app, "Graph", m.displayName(n->graphUid), n->graphUid);
        infoRow(app, "Type", t ? t->label : "?", n->typeUid);
        if (t && !t->backingUid.is_nil()) infoRow(app, "Backed by", m.displayName(t->backingUid), t->backingUid);
        infoRow(app, "Uid", shortUid(uid));
    }
}

void inspectLink(App& app, const Uid& uid) {
    Model& m = app.doc.model;
    const Link* l = m.links.find(uid);
    const Converter* c = m.converters.find(l->converterUid);
    const Category& cat = categoryOf("Converter");
    header(app, {cat.color, cat.icon, cat.text}, c ? c->label : "Link",
           "Link \xc2\xb7 " + m.displayName(l->sourceParam) + " -> " + m.displayName(l->targetParam));
    if (SectionHeader("Parameters", countParams(app, uid), g_sections.parameters)) drawParams(app, uid);
    if (SectionHeader("Info", -1, g_sections.info)) {
        infoRow(app, "From", m.displayName(l->sourceParam), l->sourceParam);
        infoRow(app, "To", m.displayName(l->targetParam), l->targetParam);
        infoRow(app, "Converter", c ? c->label : "?", l->converterUid);
    }
}

void inspectClip(App& app, const Uid& uid) {
    Model& m = app.doc.model;
    Clip* c = m.clips.find(uid);
    Kind kind = m.kindOf(c->sourceUid);
    // Effect and transition clips have no effect chain of their own.
    bool effectClip = kind == Kind::Shader && (isFilterShader(app.doc, c->sourceUid) || isTransitionShader(app.doc, c->sourceUid));
    Badge badge{color::kClipGraph, icon::kWorkflow};
    const char* noun = "Graph clip";
    if (kind == Kind::Media) { badge = {color::kClipMedia, icon::kVideo}; noun = "Media clip"; }
    else if (kind == Kind::Shader && isTransitionShader(app.doc, c->sourceUid)) {
        badge = {color::kClipTransition, icon::kChevronsLeftRight};
        noun = "Transition clip";
    }
    else if (isFilterShader(app.doc, c->sourceUid)) { badge = {color::kClipEffect, icon::kWandSparkles}; noun = "Effect clip"; }
    else if (kind == Kind::Shader) { badge = {color::kClipGenerator, icon::kSparkles}; noun = "Generator clip"; }
    header(app, badge, m.displayName(c->sourceUid), std::string(noun) + " \xc2\xb7 " + m.displayName(c->trackUid));

    int fields = 8 + countParams(app, uid);
    if (SectionHeader("Parameters", fields, g_sections.parameters)) {
        floatRow(app, "Start", c->start, 0, std::max(60.0f, c->start * 2), "%.2f s");
        c = m.clips.find(uid);
        floatRow(app, "Duration", c->duration, 0.25f, std::max(60.0f, c->duration * 2), "%.2f s");
        c = m.clips.find(uid);
        int mode = c->startMode == kStartModeContinuous ? 1 : 0;
        choiceRow(app, "Start mode", mode, {kStartModeFromClip, kStartModeContinuous});
        c = m.clips.find(uid);
        if ((mode == 1) != (c->startMode == kStartModeContinuous)) {
            c->startMode = mode ? kStartModeContinuous : kStartModeFromClip;
            app.commit("Edit start mode");
        }
        blendRow(app, "Blend", m.clips.find(uid)->blendMode);
        floatRow(app, "Opacity", m.clips.find(uid)->opacity, 0, 1);
        floatRow(app, "Speed", m.clips.find(uid)->speed, -4, 4);
        floatRow(app, "Scale", m.clips.find(uid)->scale, 0.05f, 4);
        floatRow(app, "Rotation", m.clips.find(uid)->rotation, -180, 180, "%.0f deg");
        if (kind == Kind::Shader) drawParams(app, uid);
    }
    if (!effectClip) {
        std::vector<const Effect*> chain;
        for (const Effect& e : m.effects)
            if (e.ownerUid == uid) chain.push_back(&e);
        std::sort(chain.begin(), chain.end(), [](const Effect* a, const Effect* b) { return a->order < b->order; });
        std::vector<Uid> uids;
        for (const Effect* e : chain) uids.push_back(e->uid);
        if (SectionHeader("Effects", (int)uids.size(), g_sections.advanced)) {
            for (const Uid& e : uids) {
                ImGui::PushID(toString(e).c_str());
                float x0 = ImGui::GetWindowPos().x, w = ImGui::GetWindowWidth();
                ImVec2 p = ImGui::GetCursorScreenPos();
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddText(fonts().regular, size::kFont, ImVec2(x0 + 16, p.y + 8), categoryOf("Effect").color, icon::kWandSparkles);
                dl->AddText(fonts().semibold, size::kFont, ImVec2(x0 + kLabelX + 4, p.y + 8), color::kText, m.displayName(e).c_str());
                bool changed = false;
                ImGui::SetCursorScreenPos(ImVec2(x0 + w - size::kPanelPadding - 3 * (size::kField + 2), p.y + 4));
                if (IconButton("##up", icon::kArrowUp, false, "Run earlier", size::kField)) { ops::moveEffect(app.doc, e, -1); changed = true; }
                ImGui::SameLine(0, 2);
                if (!changed && IconButton("##down", icon::kArrowDown, false, "Run later", size::kField)) { ops::moveEffect(app.doc, e, 1); changed = true; }
                ImGui::SameLine(0, 2);
                if (!changed && IconButton("##remove", icon::kTrash2, false, "Remove effect", size::kField)) {
                    ops::deleteEntity(app.doc, e);
                    app.commit("Remove effect");
                    ImGui::PopID();
                    break;
                }
                if (changed) {
                    app.commit("Reorder effects");
                    ImGui::PopID();
                    break;
                }
                ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 30));
                drawParams(app, e);
                ImGui::PopID();
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16);
            std::vector<std::string> filters;
            std::vector<Uid> filterUids;
            for (const Shader& s : m.shaders)
                if (isFilterShader(app.doc, s.uid)) {
                    filters.push_back(s.label);
                    filterUids.push_back(s.uid);
                }
            int pick = -1;
            ImGui::PushID("##addfx");
            std::string placeholder = std::string(icon::kPlus) + "  Add effect";
            if (Dropdown("##add", pick, filters, ImGui::GetContentRegionAvail().x, placeholder.c_str()) & kCommit) {
                ops::addEffect(app.doc, uid, filterUids[(size_t)pick]);
                app.commit("Add effect");
            }
            ImGui::PopID();
            TextColored(color::kTextDim, "Or drop a filter shader on the clip.");
        }
    }
    if (SectionHeader("Info", -1, g_sections.info)) {
        c = m.clips.find(uid);
        if (c) {
            infoRow(app, "Source", m.displayName(c->sourceUid), c->sourceUid);
            infoRow(app, "Track", m.displayName(c->trackUid), c->trackUid);
            infoRow(app, "Uid", shortUid(uid));
        }
    }
}

void inspectMarker(App& app, const Uid& uid) {
    Model& m = app.doc.model;
    Kind sub = m.markerKind(uid);
    Badge badge = sub == Kind::CuePoint ? Badge{color::kCue, icon::kArrowDownToLine, color::kTextOnLight}
                : sub == Kind::HoldPoint ? Badge{color::kHold, icon::kClock, color::kTextOnLight}
                                         : Badge{categoryOf("Value").color, icon::kDiamond, color::kTextOnLight};
    header(app, badge, m.displayName(uid), sub == Kind::CuePoint ? "Cue point" : sub == Kind::HoldPoint ? "Hold point" : "Marker");
    if (SectionHeader("Parameters", -1, g_sections.parameters)) {
        floatRow(app, "Position", m.markers.find(uid)->position, 0, std::max(60.0f, m.markers.find(uid)->position * 2), "%.2f s");
        drawParams(app, uid);
        if (CuePoint* cue = m.cuePoints.find(uid)) {
            std::vector<std::string> names{"(none)"};
            std::vector<Uid> uids{Uid{}};
            int current = 0;
            for (const Parameter& p : m.params) {
                if (m.kindOf(p.ownerUid) != Kind::Node) continue;
                ParamType t = p.paramType();
                if (t == ParamType::Texture || t == ParamType::Any || t == ParamType::Label) continue;
                if (p.uid == cue->parameterUid) current = (int)uids.size();
                names.push_back(m.displayName(p.uid) + (p.isOutput() ? " (out)" : ""));
                uids.push_back(p.uid);
            }
            int pick = current;
            choiceRow(app, "Watches", pick, names);
            cue = m.cuePoints.find(uid);
            if (pick != current) {
                cue->parameterUid = uids[(size_t)pick];
                app.commit("Watch parameter");
                cue = m.cuePoints.find(uid);
            }
            floatRow(app, "Condition", cue->condition, -1, 2);
            TextColored(color::kTextDim, "Jumps here when the value rises above the condition, even while paused.");
        }
        if (HoldPoint* hold = m.holdPoints.find(uid)) floatRow(app, "Hold for", hold->duration, 0, 30, "%.2f s");
    }
}

void inspectMedia(App& app, const Uid& sel) {
    Model& m = app.doc.model;
    Media* md = m.media.find(sel);
    Kind sub = m.mediaKind(sel);
    const Category& cat = categoryOf("Media");
    std::string subtitle = std::string(toString(sub));
    if (const Image* img = m.images.find(sel)) subtitle += " \xc2\xb7 " + std::to_string(img->width) + "\xc3\x97" + std::to_string(img->height);
    header(app, {cat.color, sub == Kind::Audio ? icon::kMusic : sub == Kind::Video ? icon::kVideo : icon::kImage}, m.displayName(sel), subtitle);
    TexRef t = app.rt.mediaTexture(app.doc, sel);
    if (t.tex) {
        float w = ImGui::GetContentRegionAvail().x;
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = w * (float)t.h / (float)t.w;
        DrawChecker(ImGui::GetWindowDrawList(), p, ImVec2(p.x + w, p.y + h), 10, size::kRadius);
        ImGui::GetWindowDrawList()->AddImageRounded((ImTextureID)(intptr_t)t.tex, p, ImVec2(p.x + w, p.y + h), ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, size::kRadius);
        ImGui::Dummy(ImVec2(w, h + 6));
    }
    if (app.rt.mediaMissing(sel)) {
        ImGui::PushStyleColor(ImGuiCol_Text, color::kErrorText);
        ImGui::TextWrapped("%s File not found: it needs relinking.", icon::kTriangleAlert);
        ImGui::PopStyleColor();
    }
    if (SectionHeader("Parameters", -1, g_sections.parameters)) {
        if (Video* v = m.videos.find(sel)) floatRow(app, "Duration", v->duration, 0, 600, "%.1f s");
        if (Audio* a = m.audios.find(sel)) floatRow(app, "Duration", a->duration, 0, 600, "%.1f s");
        if (sub != Kind::Image) TextColored(color::kTextDim, "No decoder in the prototype: shows a placeholder.");
    }
    if (SectionHeader("Info", -1, g_sections.info)) {
        infoRow(app, "Path", md->path);
        if (!md->folderUid.is_nil()) infoRow(app, "Folder", m.displayName(md->folderUid), md->folderUid);
        infoRow(app, "Stored", isBuiltinPath(md->path) ? "Built in" : app.doc.files.count(md->path) ? "Copied into the project" : "External file");
    }
}

} // namespace

void drawInspector(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    static const char* tabs[] = {"Inspector"};
    int tab = 0;
    PanelHeader(tabs, 1, tab, false);
    BeginPanelBody("##body", ImVec2(size::kPanelPadding, 0));
    Model& m = app.doc.model;
    Uid sel = app.ed.selection;
    switch (m.kindOf(sel)) {
        case Kind::None: {
            ImGui::Dummy(ImVec2(0, 16));
            TextColored(color::kTextDim, "Select a node, link, clip, marker or asset.");
            break;
        }
        case Kind::Node: inspectNode(app, sel); break;
        case Kind::Link: inspectLink(app, sel); break;
        case Kind::Clip: inspectClip(app, sel); break;
        case Kind::Marker: inspectMarker(app, sel); break;
        case Kind::Media: inspectMedia(app, sel); break;
        case Kind::Graph: {
            Graph* g = m.graphs.find(sel);
            char res[32];
            std::snprintf(res, sizeof res, "Graph \xc2\xb7 %d\xc3\x97%d", (int)g->resolution.x, (int)g->resolution.y);
            header(app, {color::kClipGraph, icon::kWorkflow}, g->name, res);
            if (SectionHeader("Parameters", 3, g_sections.parameters)) {
                textRow(app, "Name", m.graphs.find(sel)->name);
                floatRow(app, "Width", m.graphs.find(sel)->resolution.x, 16, 3840, "%.0f px");
                floatRow(app, "Height", m.graphs.find(sel)->resolution.y, 16, 2160, "%.0f px");
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16);
                if (ImGui::Button("Open in graph editor")) app.ed.openGraph(sel);
            }
            break;
        }
        case Kind::Shader: {
            Shader* s = m.shaders.find(sel);
            const ShaderInfo* info = shaderInfo(app.doc, sel);
            const Category& cat = categoryOf(info && info->ok ? info->category : "Generator");
            header(app, {cat.color, cat.icon, cat.text}, s->label,
                   std::string("Shader \xc2\xb7 ") + (info && info->ok ? toString(info->role) : "error") + " \xc2\xb7 " + s->path);
            shaderEditor(app, sel);
            break;
        }
        case Kind::Track: {
            header(app, {color::kClipGraph, icon::kTimeline}, m.displayName(sel), "Track \xc2\xb7 " + m.displayName(m.tracks.find(sel)->timelineUid));
            if (SectionHeader("Parameters", 2, g_sections.parameters)) {
                floatRow(app, "Opacity", m.tracks.find(sel)->opacity, 0, 1);
                blendRow(app, "Blend", m.tracks.find(sel)->blendMode);
            }
            break;
        }
        case Kind::Loop: {
            header(app, {color::kLoop, icon::kRepeat, color::kTextOnLight}, "Loop", "Loop \xc2\xb7 " + m.displayName(m.loops.find(sel)->timelineUid));
            if (SectionHeader("Parameters", 2, g_sections.parameters)) {
                floatRow(app, "Start", m.loops.find(sel)->start, 0, 600, "%.2f s");
                floatRow(app, "End", m.loops.find(sel)->end, 0, 600, "%.2f s");
                beginRow("Loop playback");
                Toggle("##loop", app.ed.loopEnabled);
                endRow();
            }
            break;
        }
        case Kind::Timeline: {
            header(app, {color::kClipGraph, icon::kTimeline}, m.displayName(sel), "Timeline");
            if (SectionHeader("Parameters", 1, g_sections.parameters)) textRow(app, "Name", m.timelines.find(sel)->name);
            break;
        }
        case Kind::Folder: {
            Folder* f = m.folders.find(sel);
            header(app, {color::kField, icon::kFolder}, f->label, "Folder \xc2\xb7 " + f->localPath);
            if (SectionHeader("Parameters", 1, g_sections.parameters)) textRow(app, "Name", m.folders.find(sel)->label);
            TextColored(color::kTextDim, "New files land in the selected folder.");
            break;
        }
        case Kind::Effect: {
            const Effect* e = m.effects.find(sel);
            const Category& cat = categoryOf("Effect");
            header(app, {cat.color, cat.icon}, m.displayName(sel), "Effect \xc2\xb7 " + m.displayName(e->ownerUid));
            if (SectionHeader("Parameters", countParams(app, sel), g_sections.parameters)) drawParams(app, sel);
            break;
        }
        case Kind::Project: {
            header(app, {color::kField, icon::kFolder}, m.projects.find(sel)->name, "Project");
            if (SectionHeader("Parameters", 1, g_sections.parameters)) textRow(app, "Name", m.projects.find(sel)->name);
            break;
        }
        default: {
            Kind k = m.kindOf(sel);
            header(app, {color::kField, icon::kInfo}, m.displayName(sel), toString(k));
            TextColored(color::kTextDim, "Nothing to edit here.");
            break;
        }
    }
    ImGui::Dummy(ImVec2(0, 12));
    EndPanelBody();
    ImGui::End();
}

} // namespace tessera::ui
