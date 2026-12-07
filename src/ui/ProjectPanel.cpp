// Project panel (Figma: "Project panel - Project / Library / Graphs"): three
// tabs docked together.
//   Project: the user's folders, a breadcrumb and an asset grid.
//   Library: every node type, grouped by category; drag onto a graph or the timeline.
//   Graphs:  the project's graphs.

#include "editor/ProjectIO.h"
#include "model/Builtins.h"
#include "model/Declarations.h"
#include "model/Operations.h"
#include "ui/App.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <set>

namespace tessera::ui {

void addNodeToActiveGraph(App& app, const Uid& asset) {
    Uid type = ops::nodeTypeForAsset(app.doc.model, asset);
    if (type.is_nil() || !app.doc.model.graphs.contains(app.ed.activeGraph)) {
        app.setStatus("Open a graph to add nodes");
        return;
    }
    Uid node = ops::addNode(app.doc, app.ed.activeGraph, type);
    const GraphView& view = app.ed.graphViews[app.ed.activeGraph];
    app.ed.nodePositions[node] = {(-view.pan.x + 60) / view.zoom, (-view.pan.y + 60) / view.zoom};
    app.select(node);
    app.commit("Add " + app.doc.model.displayName(node));
}

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

bool matches(const std::string& text, const std::string& filter) {
    return filter.empty() || lower(text).find(lower(filter)) != std::string::npos;
}

// A full-width list row: selected / hover background, then icon and label.
// Returns true when clicked; `doubleClicked` is set on a double-click.
bool listRow(const char* id, const char* iconText, ImU32 iconColor, const std::string& label, bool selected,
             float indent, bool* doubleClicked = nullptr, const char* trailing = nullptr) {
    float x0 = ImGui::GetWindowPos().x, w = ImGui::GetWindowWidth();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = size::kRow;
    ImGui::SetCursorScreenPos(ImVec2(x0, p.y));
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    if (doubleClicked) *doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x0 + w, p.y + h), color::kField);
    else if (hovered) dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x0 + w, p.y + h), IM_COL32(120, 120, 120, 20));
    float x = x0 + size::kPanelPadding + indent;
    float ty = p.y + (h - size::kFont) * 0.5f - 1;
    if (iconText) {
        dl->AddText(fonts().regular, size::kFont + 1, ImVec2(x, ty), iconColor, iconText);
        x += 20;
    }
    DrawTextClipped(dl, fonts().regular, size::kFont, ImVec2(x, ty), color::kText, label, x0 + w - x - 40);
    if (trailing) {
        float tw = ImGui::CalcTextSize(trailing).x;
        dl->AddText(ImVec2(x0 + w - size::kPanelPadding - tw, ty), color::kText, trailing);
    } else if (hovered) {
        dl->AddText(fonts().regular, size::kFont, ImVec2(x0 + w - size::kPanelPadding - 10, ty), color::kTextDim, icon::kGripVertical);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    return clicked;
}

const char* mediaIcon(const Model& m, const Uid& media) {
    switch (m.mediaKind(media)) {
        case Kind::Video: return icon::kVideo;
        case Kind::Audio: return icon::kMusic;
        default: return icon::kImage;
    }
}

void importFile(App& app, const Uid& folder) {
    app.fileDialog.open("Import file", FileDialog::Mode::OpenFile,
                        {".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".mp4", ".mov", ".webm", ".wav", ".mp3",
                         ".ogg", ".tsh", ".glsl", ".frag"},
                        [&app, folder](const std::string& path) {
                            std::string error;
                            Uid uid = isShaderFile(path) ? importShader(app.doc, folder, path, error)
                                                         : importMedia(app.doc, folder, path, error);
                            if (uid.is_nil()) return app.setStatus(error);
                            app.select(uid);
                            app.commit("Import " + app.doc.model.displayName(uid));
                        });
}

// Opens every folder above `folder` in the tree, so it shows.
void reveal(const Model& m, const Uid& folder, std::set<Uid>& open) {
    if (const Folder* f = m.folders.find(folder))
        for (f = m.folders.find(f->parentUid); f; f = m.folders.find(f->parentUid)) open.insert(f->uid);
}

void importFolderDialog(App& app, const Uid& folder, std::set<Uid>& open) {
    app.fileDialog.open("Import folder", FileDialog::Mode::ChooseFolder, {},
                        [&app, &open, folder](const std::string& path) {
                            std::string error;
                            int count = 0;
                            Uid f = importFolder(app.doc, folder, path, error, &count);
                            if (f.is_nil()) return app.setStatus(error);
                            reveal(app.doc.model, f, open);
                            open.insert(f);
                            app.ed.selectedFolder = f;
                            app.select(f);
                            app.commit("Import folder " + app.doc.model.folders.find(f)->label);
                            if (!error.empty()) app.setStatus(error);
                        });
}

void newFolder(App& app, const Uid& folder, std::set<Uid>& open) {
    Uid f = ops::newFolder(app.doc, folder, "folder");
    reveal(app.doc.model, f, open);
    app.ed.selectedFolder = f;
    app.select(f);
    app.commit("New folder");
}

void projectContextMenu(App& app, const Uid& folder, std::set<Uid>& open) {
    if (ImGui::BeginPopupContextWindow("##project", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        if (ImGui::MenuItem("Import file...")) importFile(app, folder);
        if (ImGui::MenuItem("Import folder...")) importFolderDialog(app, folder, open);
        if (ImGui::MenuItem("New shader")) {
            app.select(ops::newShader(app.doc, folder));
            app.commit("New shader");
        }
        if (ImGui::MenuItem("New folder")) newFolder(app, folder, open);
        ImGui::EndPopup();
    }
}

void folderRows(App& app, const Uid& folderUid, int depth, std::set<Uid>& open) {
    const Model& m = app.doc.model;
    const Folder* f = m.folders.find(folderUid);
    if (!f) return;
    std::vector<Uid> children;
    for (const Folder& c : m.folders)
        if (c.parentUid == folderUid) children.push_back(c.uid);
    bool isOpen = open.count(folderUid) != 0;
    bool selected = app.ed.selectedFolder == folderUid;

    float x0 = ImGui::GetWindowPos().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float indent = (float)depth * 14;
    std::string id = "##folder" + toString(folderUid);
    bool dbl = false;
    std::string label = f->label;
    if (listRow(id.c_str(), nullptr, 0, "", selected, indent, &dbl, "")) {
        app.ed.selectedFolder = folderUid;
        app.select(folderUid);
        // Clicking the chevron opens and closes the folder.
        if (ImGui::GetIO().MousePos.x < x0 + size::kPanelPadding + indent + 16 && !children.empty()) {
            if (isOpen) open.erase(folderUid);
            else open.insert(folderUid);
        }
    }
    if (dbl && !children.empty()) {
        if (isOpen) open.erase(folderUid);
        else open.insert(folderUid);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float ty = p.y + (size::kRow - size::kFont) * 0.5f - 1;
    float x = x0 + size::kPanelPadding + indent;
    if (!children.empty())
        dl->AddText(fonts().regular, size::kFont, ImVec2(x, ty), color::kText, isOpen ? icon::kChevronDown : icon::kChevronRight);
    dl->AddText(fonts().regular, size::kFont + 1, ImVec2(x + 18, ty), color::kText, isOpen || selected ? icon::kFolderOpen : icon::kFolder);
    DrawTextClipped(dl, fonts().regular, size::kFont, ImVec2(x + 38, ty), color::kText, label, ImGui::GetWindowWidth() - indent - 70);
    if (isOpen)
        for (const Uid& c : children) folderRows(app, c, depth + 1, open);
}

struct AssetItem {
    Uid uid;
    std::string name;
};

void assetCard(App& app, const AssetItem& item, float w) {
    Model& m = app.doc.model;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float th = w * 240.0f / 414.0f;   // thumbnail aspect from the design
    float h = th + 22;
    ImGui::PushID(toString(item.uid).c_str());
    bool clicked = ImGui::InvisibleButton("##card", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    if (clicked) app.select(item.uid);
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) addNodeToActiveGraph(app, item.uid);
    if (ImGui::BeginDragDropSource()) {
        setUidPayload(item.uid, item.name);
        ImGui::EndDragDropSource();
    }
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 t1(p.x + w, p.y + th);
    bool isMedia = m.kindOf(item.uid) == Kind::Media;
    TexRef tex = isMedia ? app.rt.mediaTexture(app.doc, item.uid) : TexRef{};
    bool missing = isMedia && app.rt.mediaMissing(item.uid);
    bool shaderError = !isMedia && !app.rt.shaderError(app.doc, item.uid).empty();
    if (missing) {
        dl->AddRectFilled(p, t1, IM_COL32(255, 255, 255, 255), size::kRadius);
        dl->AddText(fonts().regular, 20, ImVec2(p.x + w * 0.5f - 10, p.y + th * 0.5f - 10), color::kError, icon::kTriangleAlert);
    } else if (tex.tex) {
        // Cover the thumbnail, cropping the long side.
        float ta = (float)tex.w / (float)tex.h, ca = w / th;
        ImVec2 uv0(0, 1), uv1(1, 0);
        if (ta > ca) { float k = ca / ta; uv0.x = 0.5f - k * 0.5f; uv1.x = 0.5f + k * 0.5f; }
        else { float k = ta / ca; uv0.y = 0.5f + k * 0.5f; uv1.y = 0.5f - k * 0.5f; }
        dl->AddImageRounded((ImTextureID)(intptr_t)tex.tex, p, t1, uv0, uv1, IM_COL32_WHITE, size::kRadius);
    } else {
        DrawChecker(dl, p, t1, 10, size::kRadius);
        const ShaderInfo* info = shaderInfo(app.doc, item.uid);
        const Category& cat = categoryOf(info && info->ok ? info->category : "Generator");
        dl->AddText(fonts().regular, 22, ImVec2(p.x + w * 0.5f - 11, p.y + th * 0.5f - 11),
                    shaderError ? color::kError : cat.color, shaderError ? icon::kTriangleAlert : cat.icon);
    }
    if (!missing) {
        const char* kindIcon = isMedia ? mediaIcon(m, item.uid) : icon::kSparkles;
        dl->AddText(fonts().regular, size::kFont, ImVec2(p.x + 6, p.y + 5), color::kText, kindIcon);
    }
    float duration = 0;
    if (const Video* v = m.videos.find(item.uid)) duration = v->duration;
    if (const Audio* a = m.audios.find(item.uid)) duration = a->duration;
    if (duration > 0) {
        std::string d = formatTime(duration, false);
        float tw = TextWidth(d.c_str(), size::kFontSmall, true);
        ImVec2 b0(t1.x - tw - 10, t1.y - 18), b1(t1.x - 3, t1.y - 3);
        dl->AddRectFilled(b0, b1, IM_COL32(0, 0, 0, 90), 3);
        dl->AddText(fonts().semibold, size::kFontSmall, ImVec2(b0.x + 4, b0.y + 1), color::kText, d.c_str());
    }
    if (app.ed.selection == item.uid) dl->AddRect(p, t1, color::kSelected, size::kRadius, 0, 1.5f);
    else if (hovered) dl->AddRect(p, t1, withAlpha(color::kSelected, 0.35f), size::kRadius);
    DrawTextClipped(dl, fonts().regular, size::kFontSmall, ImVec2(p.x, t1.y + 5),
                    missing || shaderError ? color::kErrorText : color::kText, item.name, w);
}



void projectContent(App& app) {
    Model& m = app.doc.model;
    const Project* project = m.project();
    if (!project) return;
    static std::string search;
    static std::set<Uid> open;
    static bool grid = true;
    Uid folder = m.folders.contains(app.ed.selectedFolder) ? app.ed.selectedFolder : project->rootFolderUid;
    open.insert(project->rootFolderUid);

    // Toolbar: search, import a file, import a folder, new folder.
    float bw = size::kIconButton;
    SearchField("##search", "Search assets", search, ImGui::GetContentRegionAvail().x - 3 * (bw + 6));
    ImGui::SameLine(0, 6);
    if (IconButton("##import", icon::kFileInput, false, "Import a media file or a shader")) importFile(app, folder);
    ImGui::SameLine(0, 6);
    if (IconButton("##importfolder", icon::kFolderInput, false, "Import a folder of media and shaders"))
        importFolderDialog(app, folder, open);
    ImGui::SameLine(0, 6);
    if (IconButton("##newfolder", icon::kFolderPlus, false, "New folder")) newFolder(app, folder, open);
    ImGui::Dummy(ImVec2(0, 4));

    // Folder tree
    folderRows(app, project->rootFolderUid, 0, open);
    ImGui::Dummy(ImVec2(0, 4));

    // Breadcrumb and item count
    std::vector<AssetItem> items;
    for (const Media& md : m.media)
        if (isBuiltinPath(md.path) ? false : (search.empty() ? md.folderUid == folder : matches(m.displayName(md.uid), search)))
            items.push_back({md.uid, m.displayName(md.uid)});
    for (const Shader& s : m.shaders)
        if (isBuiltinPath(s.path) ? false : (search.empty() ? s.folderUid == folder : matches(s.label, search))) {
            size_t slash = s.path.find_last_of('/');
            items.push_back({s.uid, slash == std::string::npos ? s.path : s.path.substr(slash + 1)});
        }
    {
        std::vector<std::string> crumbs;
        for (const Folder* f = m.folders.find(folder); f; f = m.folders.find(f->parentUid)) crumbs.insert(crumbs.begin(), f->label);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float x = p.x, ty = p.y + 6;
        if (!search.empty()) crumbs = {"Search results"};
        for (size_t i = 0; i < crumbs.size(); ++i) {
            bool last = i + 1 == crumbs.size();
            ImFont* font = last ? fonts().semibold : fonts().regular;
            dl->AddText(font, size::kFontSmall, ImVec2(x, ty), color::kText, crumbs[i].c_str());
            x += font->CalcTextSizeA(size::kFontSmall, FLT_MAX, 0, crumbs[i].c_str()).x + 6;
            if (!last) {
                dl->AddText(fonts().regular, size::kFontSmall, ImVec2(x, ty), color::kText, icon::kChevronRight);
                x += 14;
            }
        }
        std::string count = std::to_string(items.size()) + (items.size() == 1 ? " item" : " items");
        float tw = TextWidth(count.c_str(), size::kFontSmall);
        dl->AddText(fonts().regular, size::kFontSmall, ImVec2(p.x + ImGui::GetContentRegionAvail().x - tw, ty), color::kText, count.c_str());
        ImGui::Dummy(ImVec2(0, 26));
    }
    if (IconButton("##view", grid ? icon::kLayoutGrid : icon::kList, false, grid ? "Show as a list" : "Show as a grid")) grid = !grid;

    // Assets
    ImGui::BeginChild("##assets", ImVec2(0, 0), ImGuiChildFlags_None);
    if (items.empty()) {
        ImGui::Dummy(ImVec2(0, 8));
        TextColored(color::kTextDim, search.empty() ? "Empty folder. Right-click to import or create." : "Nothing matches.");
    } else if (grid) {
        float gap = 12, avail = ImGui::GetContentRegionAvail().x;
        int cols = std::max(1, (int)((avail + gap) / (130 + gap)));
        float w = (avail - gap * (float)(cols - 1)) / (float)cols;
        for (size_t i = 0; i < items.size(); ++i) {
            if (i % (size_t)cols) ImGui::SameLine(0, gap);
            assetCard(app, items[i], w);
            if ((i + 1) % (size_t)cols == 0 || i + 1 == items.size()) ImGui::Dummy(ImVec2(0, 8));
        }
    } else {
        for (const AssetItem& item : items) {
            bool dbl = false;
            bool isMedia = m.kindOf(item.uid) == Kind::Media;
            std::string id = "##a" + toString(item.uid);
            if (listRow(id.c_str(), isMedia ? mediaIcon(m, item.uid) : icon::kSparkles, color::kText, item.name,
                        app.ed.selection == item.uid, 0, &dbl))
                app.select(item.uid);
            if (ImGui::BeginDragDropSource()) {
                setUidPayload(item.uid, item.name);
                ImGui::EndDragDropSource();
            }
            if (dbl) addNodeToActiveGraph(app, item.uid);
        }
    }
    projectContextMenu(app, folder, open);
    ImGui::EndChild();
}

void libraryContent(App& app) {
    Model& m = app.doc.model;
    static std::string search;
    static std::set<std::string> closed;
    SearchField("##search", "Search nodes", search);
    ImGui::Dummy(ImVec2(0, 4));

    ImGui::BeginChild("##types", ImVec2(0, -28));
    for (const char* group : kCategoryGroups) {
        std::vector<std::pair<Uid, std::string>> types;
        ImU32 col = 0;
        const char* groupIcon = nullptr;
        for (const NodeType& t : m.nodeTypes) {
            const Category& cat = categoryOf(t.category);
            if (std::string(cat.group) != group || !matches(t.label, search) || isOutputNodeType(t)) continue;
            // User media lives in the Project tab.
            if (t.kind == "media") {
                const Media* md = m.media.find(t.backingUid);
                if (md && !isBuiltinPath(md->path)) continue;
            }
            types.push_back({t.uid, t.label});
            col = cat.color;
            groupIcon = t.kind == "media" ? mediaIcon(m, t.backingUid) : cat.icon;
        }
        if (types.empty()) continue;
        bool isOpen = !closed.count(group) || !search.empty();
        float x0 = ImGui::GetWindowPos().x, w = ImGui::GetWindowWidth();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = 30;
        ImGui::SetCursorScreenPos(ImVec2(x0, p.y));
        if (ImGui::InvisibleButton(group, ImVec2(w, h))) {
            if (isOpen) closed.insert(group);
            else closed.erase(group);
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float ty = p.y + (h - size::kFont) * 0.5f - 1;
        dl->AddText(fonts().regular, size::kFont, ImVec2(x0 + size::kPanelPadding, ty), color::kText, isOpen ? icon::kChevronDown : icon::kChevronRight);
        dl->AddCircleFilled(ImVec2(x0 + size::kPanelPadding + 22, p.y + h * 0.5f), 4, col);
        dl->AddText(fonts().semibold, size::kFont, ImVec2(x0 + size::kPanelPadding + 32, ty), color::kText, group);
        std::string count = std::to_string(types.size());
        dl->AddText(fonts().regular, size::kFontSmall, ImVec2(x0 + w - size::kPanelPadding - TextWidth(count.c_str(), size::kFontSmall), ty + 1),
                    color::kText, count.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
        if (!isOpen) continue;
        for (const auto& [uid, label] : types) {
            bool dbl = false;
            std::string id = "##t" + toString(uid);
            if (listRow(id.c_str(), groupIcon, col, label, app.ed.selection == uid, 20, &dbl)) app.select(uid);
            if (ImGui::BeginDragDropSource()) {
                setUidPayload(uid, label);
                ImGui::EndDragDropSource();
            }
            if (dbl) addNodeToActiveGraph(app, uid);
        }
        ImGui::Dummy(ImVec2(0, 4));
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, 2));
    TextColored(color::kTextDim, (std::string(icon::kGripVertical) + "  Drag a node onto the graph or the timeline").c_str());
}

void graphsContent(App& app) {
    Model& m = app.doc.model;
    static std::string search;
    SearchField("##search", "Search graphs", search, ImGui::GetContentRegionAvail().x - size::kIconButton - 6);
    ImGui::SameLine(0, 6);
    if (IconButton("##new", icon::kPlus, false, "New graph")) {
        Uid g = ops::addGraph(app.doc, "Graph " + std::to_string(m.graphs.size() + 1));
        app.ed.openGraph(g);
        app.select(g);
        app.commit("New graph");
    }
    ImGui::Dummy(ImVec2(0, 4));
    std::vector<Uid> graphs;
    for (const Graph& g : m.graphs)
        if (matches(g.name, search)) graphs.push_back(g.uid);
    Uid toDelete;
    for (const Uid& g : graphs) {
        bool dbl = false;
        std::string id = "##g" + toString(g);
        bool open = app.ed.activeGraph == g;
        if (listRow(id.c_str(), icon::kWorkflow, color::kText, m.displayName(g), app.ed.selection == g || open, 0, &dbl)) app.select(g);
        if (ImGui::BeginDragDropSource()) {
            setUidPayload(g, m.displayName(g));
            ImGui::EndDragDropSource();
        }
        if (dbl) app.ed.openGraph(g);
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Open")) app.ed.openGraph(g);
            if (ImGui::MenuItem("Delete")) toDelete = g;
            ImGui::EndPopup();
        }
    }
    if (!toDelete.is_nil()) {
        ops::deleteEntity(app.doc, toDelete);
        app.commit("Delete graph");
    }
    if (graphs.empty()) TextColored(color::kTextDim, search.empty() ? "No graphs yet." : "Nothing matches.");
    ImGui::Dummy(ImVec2(0, 8));
    TextColored(color::kTextDim, "Double-click to open, drag onto the timeline.");
}

} // namespace

void drawProjectPanel(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("Project", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (visible) {
        static int tab = 0;
        static const char* tabs[] = {"Project", "Library", "Graphs"};
        PanelHeader(tabs, 3, tab, true);
        BeginPanelBody("##body");
        if (tab == 0) projectContent(app);
        else if (tab == 1) libraryContent(app);
        else graphsContent(app);
        EndPanelBody();
    }
    ImGui::End();
}

} // namespace tessera::ui
