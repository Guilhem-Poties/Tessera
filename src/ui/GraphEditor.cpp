// Graph editor (architecture section 8, Figma: "Nodes"): one tab per graph,
// with pan, zoom and fit. Nodes follow the design: a header in their category
// colour, a live preview, outputs then inputs with inline widgets, and
// Selected / Error / Collapsed states. Dragging between ports creates a link,
// dragging from a linked input re-routes it, and every link shows its
// converter. Double-click opens quick-add.
//
// Drawn with ImDrawList so that everything scales with the zoom.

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
#include <cmath>
#include <cstdio>
#include <optional>
#include <unordered_map>

namespace tessera::ui {

namespace {

// Node metrics at 100 % zoom (Figma frame ÷ 3).
constexpr float kNodeWidth = 300;
constexpr float kHeader = 28;
constexpr float kRow = 28;
constexpr float kWidget = 24;
constexpr float kMargin = 8;
constexpr float kPortRadius = 6.5f;
constexpr float kErrorStrip = 23;

struct Row {
    Uid param;
    ParamDecl decl;
    float y;   // canvas units, row top
};

struct NodeLayout {
    Uid node;
    std::string label;
    const Category* category = nullptr;
    Vec2 pos;
    float height = 0;
    bool collapsed = false;
    bool hasPreview = false;   // the node has a texture to show
    bool previewShown = false;
    float previewY = 0;
    std::vector<Row> rows;
    std::string error;
    float errorY = 0;
};

struct Interaction {
    enum Mode { None, Pan, Move, LinkDrag, Scrub } mode = None;
    Uid param;          // link origin or scrubbed parameter
    bool fromOutput = true;
    Uid node;
    ImVec2 pressMouse;
    Vec2 startPos;
    float startValue = 0;
    bool changed = false;
    Vec2 quickAddPos;
    bool openQuickAdd = false;
    // Popups opened from a node row
    Uid popupParam;
    const char* openPopup = nullptr;
};
Interaction g_drag;
Uid g_fitGraph;

struct View {
    ImVec2 origin;
    GraphView* v;
    ImVec2 toScreen(Vec2 p) const { return ImVec2(origin.x + v->pan.x + p.x * v->zoom, origin.y + v->pan.y + p.y * v->zoom); }
    Vec2 toCanvas(ImVec2 s) const { return {(s.x - origin.x - v->pan.x) / v->zoom, (s.y - origin.y - v->pan.y) / v->zoom}; }
};

bool hasPort(const ParamDecl& d) { return d.output || (d.linkable && d.type != ParamType::Label); }

std::vector<NodeLayout> layoutGraph(App& app, const Uid& graph) {
    Model& m = app.doc.model;
    std::vector<NodeLayout> out;
    int index = 0;
    for (const Node& n : m.nodes) {
        if (n.graphUid != graph) continue;
        const NodeType* type = m.nodeTypes.find(n.typeUid);
        NodeLayout L;
        L.node = n.uid;
        L.label = type ? type->label : "?";
        L.category = &categoryOf(type ? type->category : "");
        auto pos = app.ed.nodePositions.find(n.uid);
        if (pos == app.ed.nodePositions.end()) {
            app.ed.nodePositions[n.uid] = {40.0f + 30.0f * (float)index, 40.0f + 30.0f * (float)index};
            pos = app.ed.nodePositions.find(n.uid);
        }
        L.pos = pos->second;
        L.collapsed = app.ed.collapsedNodes.count(n.uid) != 0;
        std::vector<ParamDecl> decls = nodeTypeDecls(app.doc, n.typeUid);
        for (const ParamDecl& d : decls)
            if (d.type == ParamType::Texture && d.output) L.hasPreview = true;
        if (type && type->kind == "shader" && !app.rt.shaderError(app.doc, type->backingUid).empty())
            L.error = "Shader failed to compile";
        if (type && type->kind == "media") {
            app.rt.mediaTexture(app.doc, type->backingUid);
            if (app.rt.mediaMissing(type->backingUid)) L.error = "File not found";
        }
        float y = kHeader;
        if (!L.collapsed) {
            L.previewShown = L.hasPreview && !app.ed.hiddenPreviews.count(n.uid);
            if (L.previewShown) {
                L.previewY = y + kMargin;
                y = L.previewY + (kNodeWidth - 2 * kMargin) * 9.0f / 16.0f + 4;
            } else {
                y += 4;
            }
            // Outputs first, then inputs (as in the design).
            for (int pass = 0; pass < 2; ++pass)
                for (const ParamDecl& d : decls) {
                    if (d.output != (pass == 0)) continue;
                    const Parameter* p = m.findParam(n.uid, d.name);
                    if (!p) continue;
                    L.rows.push_back({p->uid, d, y});
                    y += kRow;
                }
            if (!L.error.empty()) {
                L.errorY = y + 4;
                y = L.errorY + kErrorStrip;
            }
            y += kMargin;
        }
        L.height = L.collapsed ? kHeader : y;
        out.push_back(std::move(L));
        ++index;
    }
    return out;
}

Vec2 portPos(const NodeLayout& L, const Row& r) {
    float x = r.decl.output ? L.pos.x + kNodeWidth : L.pos.x;
    return {x, L.collapsed ? L.pos.y + kHeader * 0.5f : L.pos.y + r.y + kRow * 0.5f};
}

ImVec2 bezierPoint(ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, float t) {
    float u = 1 - t;
    float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
    return ImVec2(a.x * w0 + b.x * w1 + c.x * w2 + d.x * w3, a.y * w0 + b.y * w1 + c.y * w2 + d.y * w3);
}

ImU32 portColor(ParamType type) { return type == ParamType::Any ? color::kPort : paramTypeColor(type); }

ImU32 lerpColor(ImU32 a, ImU32 b, float t) {
    ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}

// Samples the link curve, for drawing the gradient and for hit testing.
std::vector<ImVec2> curvePoints(ImVec2 a, ImVec2 b, float zoom) {
    float dx = std::max(50.0f * zoom, std::fabs(b.x - a.x) * 0.5f);
    ImVec2 c1(a.x + dx, a.y), c2(b.x - dx, b.y);
    const int segments = 32;
    std::vector<ImVec2> pts;
    pts.reserve(segments + 1);
    for (int i = 0; i <= segments; ++i) pts.push_back(bezierPoint(a, c1, c2, b, (float)i / segments));
    return pts;
}

// A link fades from its source type's colour to its target type's colour.
void gradientPolyline(ImDrawList* dl, const std::vector<ImVec2>& pts, ImU32 from, ImU32 to, float thickness) {
    for (size_t i = 1; i < pts.size(); ++i) {
        ImU32 col = lerpColor(from, to, ((float)i - 0.5f) / (float)(pts.size() - 1));
        dl->AddLine(pts[i - 1], pts[i], col, thickness);
        if (i + 1 < pts.size()) dl->AddCircleFilled(pts[i], thickness * 0.5f, col);   // smooth joints
    }
}

float distanceToPolyline(ImVec2 p, const std::vector<ImVec2>& pts) {
    float best = 1e9f;
    for (size_t i = 1; i < pts.size(); ++i) {
        ImVec2 a = pts[i - 1], b = pts[i];
        float vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
        float t = len2 > 0 ? std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len2, 0.0f, 1.0f) : 0.0f;
        float dx = a.x + vx * t - p.x, dy = a.y + vy * t - p.y;
        best = std::min(best, dx * dx + dy * dy);
    }
    return std::sqrt(best);
}

void linkCurve(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float zoom, float thickness) {
    float dx = std::max(50.0f * zoom, std::fabs(b.x - a.x) * 0.5f);
    dl->AddBezierCubic(a, ImVec2(a.x + dx, a.y), ImVec2(b.x - dx, b.y), b, col, thickness);
}

// Value shown on a row: the live value when the runtime has one.
float rowFloat(App& app, const Row& r, const Parameter& p) {
    if (const LiveValue* v = app.rt.liveValue(r.param)) return app.rt.toNumber(*v);
    return valueAsFloat(p.value);
}

void fitView(const std::vector<NodeLayout>& layouts, GraphView& view, ImVec2 size) {
    if (layouts.empty()) {
        view = GraphView{};
        return;
    }
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const NodeLayout& L : layouts) {
        x0 = std::min(x0, L.pos.x); y0 = std::min(y0, L.pos.y);
        x1 = std::max(x1, L.pos.x + kNodeWidth); y1 = std::max(y1, L.pos.y + L.height);
    }
    float margin = 48;
    float zoom = std::min((size.x - 2 * margin) / std::max(1.0f, x1 - x0), (size.y - 2 * margin) / std::max(1.0f, y1 - y0));
    view.zoom = std::clamp(zoom, 0.5f, 1.25f);   // stays readable; centred on the graph
    view.pan = {size.x * 0.5f - (x0 + x1) * 0.5f * view.zoom, size.y * 0.5f - (y0 + y1) * 0.5f * view.zoom};
}

void quickAddPopup(App& app, const Uid& graph) {
    if (g_drag.openQuickAdd) {
        ImGui::OpenPopup("Quick add");
        g_drag.openQuickAdd = false;
    }
    ImGui::SetNextWindowSize(ImVec2(260, 340), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("Quick add")) return;
    static std::string filter;
    if (ImGui::IsWindowAppearing()) {
        filter.clear();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1);
    bool enter = ImGui::InputTextWithHint("##q", "Add node...", &filter, ImGuiInputTextFlags_EnterReturnsTrue);
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    };
    Uid chosen;
    ImGui::BeginChild("types");
    for (const char* group : kCategoryGroups) {
        bool headerShown = false;
        for (const NodeType& t : app.doc.model.nodeTypes) {
            const Category& cat = categoryOf(t.category);
            if (std::string(cat.group) != group || isOutputNodeType(t)) continue;
            if (!filter.empty() && lower(t.label).find(lower(filter)) == std::string::npos &&
                lower(cat.group).find(lower(filter)) == std::string::npos)
                continue;
            if (enter && chosen.is_nil()) chosen = t.uid;
            if (!headerShown) {
                TextSemibold(group, 0, cat.color == categoryOf("Other").color ? color::kTextDim : cat.color);
                headerShown = true;
            }
            std::string label = std::string("   ") + cat.icon + "  " + t.label + "##" + toString(t.uid);
            if (ImGui::Selectable(label.c_str())) chosen = t.uid;
        }
    }
    ImGui::EndChild();
    if (!chosen.is_nil()) {
        Uid node = ops::addNode(app.doc, graph, chosen);
        app.ed.nodePositions[node] = g_drag.quickAddPos;
        app.select(node);
        app.commit("Add " + app.doc.model.displayName(node));
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Popups opened by clicking a dropdown, swatch or value on a node.
void nodeRowPopups(App& app) {
    if (g_drag.openPopup) {
        ImGui::OpenPopup(g_drag.openPopup);
        g_drag.openPopup = nullptr;
    }
    Model& m = app.doc.model;
    Parameter* p = m.params.find(g_drag.popupParam);
    std::optional<ParamDecl> decl = p ? declFor(app.doc, *p) : std::nullopt;
    if (ImGui::BeginPopup("##nodeChoice")) {
        if (p && decl)
            for (int i = 0; i < (int)decl->options.size(); ++i)
                if (ImGui::Selectable(decl->options[(size_t)i].c_str(), (int)valueAsFloat(p->value) == i)) {
                    p->value = i;
                    app.commit("Edit " + decl->name);
                }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##nodeColor")) {
        if (p && decl) {
            Color c = valueAsColor(p->value);
            float rgb[3] = {c.r, c.g, c.b};
            ImGui::SetNextItemWidth(200);
            if (ImGui::ColorPicker3("##pick", rgb, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayHex))
                p->value = Color{rgb[0], rgb[1], rgb[2]};
            if (ImGui::IsItemDeactivatedAfterEdit()) app.commit("Edit " + decl->name);
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##nodeFloat")) {
        static float typed = 0;
        if (p && decl) {
            if (ImGui::IsWindowAppearing()) {
                typed = valueAsFloat(p->value);
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(160);
            if (ImGui::InputFloat("##typed", &typed, 0, 0, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue)) {
                p->value = typed;
                app.commit("Edit " + decl->name);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
}

// The texture reaching the graph's Output node, if any.
TexRef graphFrame(App& app, const Uid& graphUid) {
    const Model& m = app.doc.model;
    for (const Node& n : m.nodes) {
        if (n.graphUid != graphUid) continue;
        const NodeType* t = m.nodeTypes.find(n.typeUid);
        if (!t || !isOutputNodeType(*t)) continue;
        if (const Parameter* p = m.findParam(n.uid, "image"))
            if (const LiveValue* v = app.rt.liveValue(p->uid))
                if (auto tex = std::get_if<TexRef>(v)) return *tex;
    }
    return {};
}

void drawCanvas(App& app, const Uid& graphUid) {
    Model& m = app.doc.model;
    ImGuiIO& io = ImGui::GetIO();
    GraphView& gv = app.ed.graphViews[graphUid];
    // The graph sits in a frame, inset from the panel.
    const float inset = 8, frameRounding = 6;
    ImVec2 outer = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
    ImVec2 origin(outer.x + inset, outer.y + 4);
    ImVec2 size(avail.x - 2 * inset, avail.y - 4 - inset);
    if (size.x < 50 || size.y < 50) return;
    ImGui::SetCursorScreenPos(origin);
    View view{origin, &gv};
    const float z = gv.zoom;

    ImGui::InvisibleButton("canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                               ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    if (ImGui::BeginDragDropTarget()) {
        Uid dropped = acceptUidPayload();
        if (!dropped.is_nil()) {
            Uid type = ops::nodeTypeForAsset(m, dropped);
            if (!type.is_nil()) {
                Uid node = ops::addNode(app.doc, graphUid, type);
                app.ed.nodePositions[node] = view.toCanvas(io.MousePos);
                app.select(node);
                app.commit("Add " + m.displayName(node));
            } else {
                app.setStatus("Drop a node type, shader or media here");
            }
        }
        ImGui::EndDragDropTarget();
    }

    std::vector<NodeLayout> layouts = layoutGraph(app, graphUid);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 end(origin.x + size.x, origin.y + size.y);
    dl->PushClipRect(origin, end, true);
    dl->AddRectFilled(origin, end, color::kCanvas, frameRounding);
    // The graph's frame (what reaches its Output node) fills the background,
    // cropped to the canvas's shape and dimmed so the nodes stay readable.
    if (TexRef frame = graphFrame(app, graphUid); frame.tex) {
        ImVec2 uv0(0, 1), uv1(1, 0);   // GL textures are bottom-up
        if (frame.w > 0 && frame.h > 0) {
            float canvasAspect = size.x / size.y, frameAspect = (float)frame.w / (float)frame.h;
            if (frameAspect > canvasAspect) {
                float crop = (1 - canvasAspect / frameAspect) * 0.5f;
                uv0.x = crop, uv1.x = 1 - crop;
            } else {
                float crop = (1 - frameAspect / canvasAspect) * 0.5f;
                uv0.y = 1 - crop, uv1.y = crop;
            }
        }
        dl->AddImageRounded((ImTextureID)(intptr_t)frame.tex, origin, end, uv0, uv1, IM_COL32_WHITE, frameRounding);
        dl->AddRectFilled(origin, end, IM_COL32(0, 0, 0, 110), frameRounding);
    }
    // Dot grid
    float step = 24 * z;
    if (step > 8) {
        for (float x = std::fmod(gv.pan.x, step); x < size.x; x += step)
            for (float y = std::fmod(gv.pan.y, step); y < size.y; y += step)
                dl->AddRectFilled(ImVec2(origin.x + x, origin.y + y), ImVec2(origin.x + x + 1.5f, origin.y + y + 1.5f), IM_COL32(255, 255, 255, 18));
    }

    const float fs = size::kFont * z;
    const bool drawText = z > 0.4f;
    auto text = [&](ImFont* font, float px, ImVec2 p, ImU32 col, const std::string& s, float maxWidth = 0) {
        if (!drawText || s.empty()) return;
        if (maxWidth > 0) DrawTextClipped(dl, font, px, p, col, s, maxWidth);
        else dl->AddText(font, px, p, col, s.c_str());
    };
    auto textWidth = [&](ImFont* font, float px, const std::string& s) { return font->CalcTextSizeA(px, FLT_MAX, 0, s.c_str()).x; };

    // Ports: position, type, and whether a link touches them.
    struct PortHit {
        Uid param;
        ImVec2 pos;
        bool output;
        ParamType type;
    };
    std::vector<PortHit> ports;
    std::unordered_map<Uid, bool> connected;
    for (const Link& l : m.links)
        if (l.graphUid == graphUid) connected[l.sourceParam] = connected[l.targetParam] = true;
    for (const NodeLayout& L : layouts)
        for (const Row& r : L.rows)
            if (hasPort(r.decl)) ports.push_back({r.param, view.toScreen(portPos(L, r)), r.decl.output, r.decl.type});
    // Collapsed nodes keep their links: route them to the header.
    for (const NodeLayout& L : layouts)
        if (L.collapsed)
            for (const ParamDecl& d : nodeTypeDecls(app.doc, m.nodes.find(L.node)->typeUid))
                if (const Parameter* p = m.findParam(L.node, d.name))
                    ports.push_back({p->uid, view.toScreen(portPos(L, Row{p->uid, d, 0})), d.output, d.type});
    auto portAt = [&](ImVec2 mouse) -> const PortHit* {
        float radius = std::max(8.0f, (kPortRadius + 4) * z);
        for (const PortHit& p : ports) {
            float dx = mouse.x - p.pos.x, dy = mouse.y - p.pos.y;
            if (dx * dx + dy * dy <= radius * radius) return &p;
        }
        return nullptr;
    };
    auto portPosOf = [&](const Uid& param) -> ImVec2 {
        for (const PortHit& p : ports)
            if (p.param == param) return p.pos;
        return ImVec2(-1e6f, -1e6f);
    };

    // ── Links, behind the nodes: a gradient between the two port types ──
    struct LinkHit {
        Uid link;
        std::vector<ImVec2> pts;
    };
    std::vector<LinkHit> linkHits;
    for (const Link& l : m.links) {
        if (l.graphUid != graphUid) continue;
        const Parameter* src = m.params.find(l.sourceParam);
        const Parameter* dst = m.params.find(l.targetParam);
        ImU32 from = src ? portColor(src->paramType()) : color::kPort;
        ImU32 to = dst ? portColor(dst->paramType()) : color::kPort;
        std::vector<ImVec2> pts = curvePoints(portPosOf(l.sourceParam), portPosOf(l.targetParam), z);
        float thickness = std::max(1.5f, 2.0f * z);
        if (app.ed.selection == l.uid) {
            dl->AddPolyline(pts.data(), (int)pts.size(), withAlpha(color::kSelected, 0.35f), 0, thickness + 4);
            thickness += 1;
        }
        gradientPolyline(dl, pts, from, to, thickness);
        linkHits.push_back({l.uid, std::move(pts)});
    }

    // ── Nodes ──
    for (const NodeLayout& L : layouts) {
        ImVec2 mn = view.toScreen(L.pos);
        ImVec2 mx = view.toScreen({L.pos.x + kNodeWidth, L.pos.y + L.height});
        float r = size::kRadius * z;
        bool selected = app.ed.selection == L.node;
        const Category& cat = *L.category;
        if (!L.collapsed) dl->AddRectFilled(mn, mx, color::kNode, r);
        ImVec2 hmx = view.toScreen({L.pos.x + kNodeWidth, L.pos.y + kHeader});
        dl->AddRectFilled(mn, hmx, cat.color, r, L.collapsed ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop);
        // Header: chevron, category icon, label; error and preview toggle on the right.
        float hy = mn.y + (kHeader * z - fs) * 0.5f - 1 * z;
        text(fonts().regular, fs, ImVec2(mn.x + 9 * z, hy), cat.text, L.collapsed ? icon::kChevronRight : icon::kChevronDown);
        text(fonts().regular, fs, ImVec2(mn.x + 26 * z, hy), cat.text, cat.icon);
        float rightX = mx.x - 10 * z;
        if (L.hasPreview && !L.collapsed) {
            rightX -= fs;
            text(fonts().regular, fs, ImVec2(rightX, hy), cat.text, L.previewShown ? icon::kMinus : icon::kPlus);
            rightX -= 8 * z;
        }
        if (!L.error.empty()) {
            rightX -= fs;
            text(fonts().regular, fs, ImVec2(rightX, hy), cat.text, icon::kTriangleAlert);
            rightX -= 8 * z;
        }
        text(fonts().semibold, fs, ImVec2(mn.x + 44 * z, hy), cat.text, L.label, rightX - (mn.x + 44 * z));
        ImU32 border = !L.error.empty() ? color::kError : selected ? color::kSelected : 0;
        if (border) dl->AddRect(ImVec2(mn.x - 1, mn.y - 1), ImVec2(mx.x + 1, mx.y + 1), border, r, 0, 1.0f);
        if (L.collapsed) {
            for (const PortHit& p : ports)
                if (std::fabs(p.pos.y - (mn.y + kHeader * z * 0.5f)) < 1 && (std::fabs(p.pos.x - mn.x) < 1 || std::fabs(p.pos.x - mx.x) < 1) && connected.count(p.param))
                    dl->AddCircleFilled(p.pos, kPortRadius * z * 0.7f, paramTypeColor(p.type));
            continue;
        }

        if (L.previewShown) {
            ImVec2 pmn = view.toScreen({L.pos.x + kMargin, L.pos.y + L.previewY});
            ImVec2 pmx = view.toScreen({L.pos.x + kNodeWidth - kMargin, L.pos.y + L.previewY + (kNodeWidth - 2 * kMargin) * 9.0f / 16.0f});
            DrawChecker(dl, pmn, pmx, 30 * z, r);
            TexRef tex;
            for (const Row& row : L.rows)
                if (row.decl.type == ParamType::Texture && row.decl.output)
                    if (const LiveValue* v = app.rt.liveValue(row.param))
                        if (auto t = std::get_if<TexRef>(v)) tex = *t;
            if (tex.tex) dl->AddImageRounded((ImTextureID)(intptr_t)tex.tex, pmn, pmx, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, r);
        }

        for (const Row& row : L.rows) {
            const Parameter* p = m.params.find(row.param);
            if (!p) continue;
            const ParamDecl& d = row.decl;
            float y0 = L.pos.y + row.y;
            ImVec2 rowMin = view.toScreen({L.pos.x, y0});
            float ty = rowMin.y + (kRow * z - fs) * 0.5f - 1 * z;
            bool linked = connected.count(row.param) != 0;
            ImVec2 w0 = view.toScreen({L.pos.x + kMargin, y0 + (kRow - kWidget) * 0.5f});
            ImVec2 w1 = view.toScreen({L.pos.x + kNodeWidth - kMargin, y0 + (kRow + kWidget) * 0.5f});
            if (d.output) {
                float tw = textWidth(fonts().regular, fs, d.name);
                text(fonts().regular, fs, ImVec2(mx.x - 14 * z - tw, ty), color::kText, d.name);
            } else if (linked) {
                // A linked input takes its value from the link: only its name shows.
                text(fonts().regular, fs, ImVec2(mn.x + 14 * z, ty), color::kText, d.name, (kNodeWidth - 28) * z);
            } else if (d.type == ParamType::Float) {
                float v = rowFloat(app, row, *p);
                float t = d.max > d.min ? std::clamp((v - d.min) / (d.max - d.min), 0.0f, 1.0f) : 0;
                dl->AddRectFilled(w0, w1, color::kField, r);
                if (t > 0) dl->AddRectFilled(w0, ImVec2(w0.x + (w1.x - w0.x) * t, w1.y), color::kAccent, r,
                                             t > 0.999f ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersLeft);
                char buf[32];
                std::snprintf(buf, sizeof buf, "%.2f", v);
                float vw = textWidth(fonts().regular, fs, buf);
                text(fonts().regular, fs, ImVec2(w0.x + 8 * z, ty), color::kText, d.name, (w1.x - w0.x) - vw - 24 * z);
                text(fonts().regular, fs, ImVec2(w1.x - 8 * z - vw, ty), color::kText, buf);
            } else if (d.type == ParamType::Choice) {
                dl->AddRectFilled(w0, w1, color::kField, r);
                std::string value = moduleFor(d.type).describe(p->value, d);
                if (const LiveValue* lv = app.rt.liveValue(row.param)) value = describeLive(*lv, &d);
                text(fonts().regular, fs, ImVec2(w0.x + 8 * z, ty), color::kText, value, (w1.x - w0.x) - 30 * z);
                text(fonts().regular, fs, ImVec2(w1.x - 18 * z, ty), color::kText, icon::kChevronDown);
            } else {
                text(fonts().regular, fs, ImVec2(mn.x + 14 * z, ty), color::kText, d.name, kNodeWidth * 0.5f * z);
                float right = w1.x;
                if (d.type == ParamType::Bool) {
                    bool b = valueAsFloat(p->value) > 0.5f;
                    if (const LiveValue* lv = app.rt.liveValue(row.param)) b = app.rt.toNumber(*lv) > 0.5f;
                    float s = 14 * z;
                    ImVec2 c0(right - s, rowMin.y + (kRow * z - s) * 0.5f), c1(right, c0.y + s);
                    if (b) {
                        dl->AddRectFilled(c0, c1, color::kText, 3 * z);
                        text(fonts().regular, 11 * z, ImVec2(c0.x + 1.5f * z, c0.y + 0.5f * z), color::kNode, icon::kCheck);
                    } else {
                        dl->AddRect(c0, c1, color::kText, 3 * z, 0, 1.5f * z);
                    }
                } else if (d.type == ParamType::Color) {
                    Color c = valueAsColor(p->value);
                    if (const LiveValue* lv = app.rt.liveValue(row.param)) c = app.rt.toColor(*lv);
                    float s = 16 * z;
                    ImVec2 c0(right - s - 8 * z, rowMin.y + (kRow * z - s) * 0.5f);
                    dl->AddRectFilled(ImVec2(c0.x - 1, c0.y - 1), ImVec2(c0.x + s + 1, c0.y + s + 1), color::kText, 4 * z);
                    dl->AddRectFilled(c0, ImVec2(c0.x + s, c0.y + s), ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, 1)), 3 * z);
                } else if (d.type == ParamType::ColorList) {
                    ColorList list = std::holds_alternative<ColorList>(p->value) ? std::get<ColorList>(p->value) : ColorList{};
                    if (const LiveValue* lv = app.rt.liveValue(row.param))
                        if (auto l = std::get_if<ColorList>(lv)) list = *l;
                    float s = 12 * z, x = right - 8 * z;
                    for (auto it = list.rbegin(); it != list.rend(); ++it) {
                        x -= s;
                        ImVec2 c0(x, rowMin.y + (kRow * z - s) * 0.5f);
                        dl->AddRectFilled(c0, ImVec2(c0.x + s, c0.y + s), ImGui::ColorConvertFloat4ToU32(ImVec4(it->r, it->g, it->b, 1)), 2 * z);
                        x -= 3 * z;
                    }
                } else if (d.type == ParamType::Label) {
                    std::string s = moduleFor(d.type).describe(p->value, d);
                    float tw = textWidth(fonts().regular, fs, s);
                    text(fonts().regular, fs, ImVec2(right - tw, ty), color::kTextDim, s);
                }
            }
            if (hasPort(d)) {
                ImVec2 pp = view.toScreen(portPos(L, row));
                ImU32 pc = portColor(d.type);
                float pr = kPortRadius * z;
                dl->AddCircleFilled(pp, pr, linked ? pc : color::kNode);
                dl->AddCircle(pp, pr - 0.75f * z, pc, 0, 1.5f * z);
            }
        }
        if (!L.error.empty()) {
            ImVec2 e0 = view.toScreen({L.pos.x + kMargin, L.pos.y + L.errorY});
            ImVec2 e1 = view.toScreen({L.pos.x + kNodeWidth - kMargin, L.pos.y + L.errorY + kErrorStrip});
            dl->AddRectFilled(e0, e1, color::kErrorBg, 3 * z);
            float px = size::kFontSmall * z;
            float ey = e0.y + (kErrorStrip * z - px) * 0.5f - 1 * z;
            text(fonts().regular, px, ImVec2(e0.x + 8 * z, ey), color::kErrorText, icon::kTriangleAlert);
            text(fonts().regular, px, ImVec2(e0.x + 26 * z, ey), color::kErrorText, L.error);
        }
    }

    // ── Interaction ──
    ImVec2 mouse = io.MousePos;
    auto inRect = [&](ImVec2 a, ImVec2 b) { return mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y; };
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_drag = Interaction{};
        g_drag.pressMouse = mouse;
        if (const PortHit* port = portAt(mouse)) {
            g_drag.mode = Interaction::LinkDrag;
            g_drag.param = port->param;
            g_drag.fromOutput = port->output;
            if (!port->output)
                if (const Link* existing = m.linkInto(port->param)) {
                    // Re-route: pick the link up by its source end.
                    g_drag.param = existing->sourceParam;
                    g_drag.fromOutput = true;
                    ops::deleteEntity(app.doc, existing->uid);
                    g_drag.changed = true;
                }
        } else {
            bool hit = false;
            for (const LinkHit& lh : linkHits)
                if (distanceToPolyline(mouse, lh.pts) < std::max(5.0f, 4.0f * z)) {
                    app.select(lh.link);
                    hit = true;
                    break;
                }
            for (auto it = layouts.rbegin(); !hit && it != layouts.rend(); ++it) {
                const NodeLayout& L = *it;
                ImVec2 mn = view.toScreen(L.pos), mx = view.toScreen({L.pos.x + kNodeWidth, L.pos.y + L.height});
                if (!inRect(mn, mx)) continue;
                hit = true;
                app.select(L.node);
                g_drag.mode = Interaction::Move;
                g_drag.node = L.node;
                g_drag.startPos = L.pos;
                float lx = (mouse.x - mn.x) / z, ly = (mouse.y - mn.y) / z;
                if (ly < kHeader) {
                    // Header buttons: collapse on the chevron, preview toggle on the right.
                    if (lx < 22) {
                        if (L.collapsed) app.ed.collapsedNodes.erase(L.node);
                        else app.ed.collapsedNodes.insert(L.node);
                        g_drag.mode = Interaction::None;
                    } else if (L.hasPreview && !L.collapsed && lx > kNodeWidth - 26) {
                        if (L.previewShown) app.ed.hiddenPreviews.insert(L.node);
                        else app.ed.hiddenPreviews.erase(L.node);
                        g_drag.mode = Interaction::None;
                    }
                    break;
                }
                for (const Row& row : L.rows) {
                    if (ly < row.y || ly > row.y + kRow || row.decl.output || lx < kMargin) continue;
                    if (m.linkInto(row.param)) break;
                    Parameter* p = m.params.find(row.param);
                    if (!p) break;
                    const ParamDecl& d = row.decl;
                    if (d.type == ParamType::Float) {
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                            g_drag.popupParam = row.param;
                            g_drag.openPopup = "##nodeFloat";
                            g_drag.mode = Interaction::None;
                        } else {
                            g_drag.mode = Interaction::Scrub;
                            g_drag.param = row.param;
                            g_drag.startValue = valueAsFloat(p->value);
                        }
                    } else if (d.type == ParamType::Choice && !d.options.empty()) {
                        g_drag.popupParam = row.param;
                        g_drag.openPopup = "##nodeChoice";
                        g_drag.mode = Interaction::None;
                    } else if (d.type == ParamType::Bool && lx > kNodeWidth - 40) {
                        p->value = !(valueAsFloat(p->value) > 0.5f);
                        g_drag.mode = Interaction::None;
                        app.commit("Toggle " + d.name);
                    } else if (d.type == ParamType::Color && lx > kNodeWidth - 50) {
                        g_drag.popupParam = row.param;
                        g_drag.openPopup = "##nodeColor";
                        g_drag.mode = Interaction::None;
                    }
                    break;
                }
            }
            if (!hit) {
                app.select(graphUid);
                g_drag.mode = Interaction::None;
            }
        }
    }
    if (hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
        g_drag = Interaction{};
        g_drag.mode = Interaction::Pan;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !portAt(mouse)) {
        bool onNode = false;
        for (const NodeLayout& L : layouts)
            onNode |= inRect(view.toScreen(L.pos), view.toScreen({L.pos.x + kNodeWidth, L.pos.y + L.height}));
        if (!onNode) {
            g_drag.quickAddPos = view.toCanvas(mouse);
            g_drag.openQuickAdd = true;
            g_drag.mode = Interaction::None;
        }
    }

    switch (g_drag.mode) {
        case Interaction::Pan:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
                gv.pan.x += io.MouseDelta.x;
                gv.pan.y += io.MouseDelta.y;
            } else {
                g_drag.mode = Interaction::None;
            }
            break;
        case Interaction::Move:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                float dx = (mouse.x - g_drag.pressMouse.x) / z, dy = (mouse.y - g_drag.pressMouse.y) / z;
                if (std::fabs(dx) + std::fabs(dy) > 2 / z) g_drag.changed = true;
                if (g_drag.changed) app.ed.nodePositions[g_drag.node] = {g_drag.startPos.x + dx, g_drag.startPos.y + dy};
            } else {
                if (g_drag.changed) app.commit("Move node");
                g_drag.mode = Interaction::None;
            }
            break;
        case Interaction::Scrub:
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                Parameter* p = m.params.find(g_drag.param);
                auto decl = p ? declFor(app.doc, *p) : std::nullopt;
                if (p && decl) {
                    float range = decl->max - decl->min;
                    float speed = range / ((kNodeWidth - 2 * kMargin) * z) * (io.KeyShift ? 0.1f : 1.0f);
                    float v = g_drag.startValue + (mouse.x - g_drag.pressMouse.x) * speed;
                    if (!io.KeyAlt) v = std::clamp(v, decl->min, decl->max);
                    if (v != valueAsFloat(p->value)) {
                        p->value = v;
                        g_drag.changed = true;
                    }
                }
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            } else {
                if (g_drag.changed) app.commit("Edit value");
                g_drag.mode = Interaction::None;
            }
            break;
        case Interaction::LinkDrag: {
            ImVec2 from = portPosOf(g_drag.param);
            const Parameter* p = m.params.find(g_drag.param);
            ImU32 col = p ? paramTypeColor(p->paramType()) : color::kPort;
            if (g_drag.fromOutput) linkCurve(dl, from, mouse, col, z, 2);
            else linkCurve(dl, mouse, from, col, z, 2);
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                std::string why;
                const PortHit* target = portAt(mouse);
                if (target && target->param != g_drag.param) {
                    Uid link = ops::link(app.doc, g_drag.param, target->param, &why);
                    if (!link.is_nil()) {
                        app.select(link);
                        app.commit("Link");
                    } else {
                        app.setStatus(why);
                        if (g_drag.changed) app.commit("Unlink");
                    }
                } else if (g_drag.changed) {
                    app.commit("Unlink");   // a re-routed link dropped on nothing is removed
                }
                g_drag.mode = Interaction::None;
            }
            break;
        }
        default: break;
    }

    if (hovered && io.MouseWheel != 0) {
        Vec2 before = view.toCanvas(mouse);
        gv.zoom = std::clamp(gv.zoom * std::pow(1.15f, io.MouseWheel), 0.25f, 2.5f);
        gv.pan = {mouse.x - origin.x - before.x * gv.zoom, mouse.y - origin.y - before.y * gv.zoom};
    }

    if (layouts.size() <= 1) {
        const char* hint = "Double-click to add a node. Drag between ports to link.";
        ImVec2 ts = ImGui::CalcTextSize(hint);
        dl->AddText(ImVec2(origin.x + (size.x - ts.x) * 0.5f, end.y - ts.y - 16), color::kTextDim, hint);
    }
    dl->PopClipRect();
    dl->AddRect(origin, end, color::kBorder, frameRounding, 0, 1.0f);

    // Zoom and fit, top right of the canvas.
    char zoomText[16];
    std::snprintf(zoomText, sizeof zoomText, "%d%%", (int)std::lround(gv.zoom * 100));
    float bx = end.x - 12 - size::kIconButton;
    ImGui::SetCursorScreenPos(ImVec2(bx, origin.y + 10));
    if (IconButton("##fit", icon::kScan, false, "Fit the graph in view")) g_fitGraph = graphUid;
    dl->AddText(ImVec2(bx - 6 - ImGui::CalcTextSize(zoomText).x, origin.y + 10 + (size::kIconButton - size::kFont) * 0.5f - 1), color::kTextDim, zoomText);

    quickAddPopup(app, graphUid);
    nodeRowPopups(app);
}

} // namespace

void drawGraphEditor(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("Graph editor");
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    Model& m = app.doc.model;
    if (app.ed.openGraphs.empty()) {
        app.ed.activeGraph = {};
        ImVec2 p = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + avail.x, p.y + avail.y), color::kPanel);
        const char* msg = "Create a graph to start patching.";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::SetCursorScreenPos(ImVec2(p.x + (avail.x - ts.x) * 0.5f, p.y + avail.y * 0.45f));
        TextColored(color::kTextDim, msg);
        ImGui::SetCursorScreenPos(ImVec2(p.x + (avail.x - 110) * 0.5f, p.y + avail.y * 0.45f + 24));
        if (ImGui::Button((std::string(icon::kPlus) + "  New graph").c_str(), ImVec2(110, 0))) {
            Uid g = ops::addGraph(app.doc, "Graph " + std::to_string(m.graphs.size() + 1));
            app.ed.openGraph(g);
            app.select(g);
            app.commit("New graph");
        }
        ImGui::End();
        return;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
    {   // the graph tabs sit on the same dark bar as the other panel headers
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y + ImGui::GetFrameHeight()), color::kHeader);
    }
    if (ImGui::BeginTabBar("graphs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_AutoSelectNewTabs)) {
        std::vector<Uid> open = app.ed.openGraphs;
        for (const Uid& g : open) {
            const Graph* graph = m.graphs.find(g);
            if (!graph) continue;
            bool keep = true;
            ImGuiTabItemFlags flags = app.ed.focusGraph == g ? ImGuiTabItemFlags_SetSelected : 0;
            std::string label = std::string(icon::kWorkflow) + "  " + graph->name + "###" + toString(g);
            bool isActive = app.ed.activeGraph == g;
            if (!isActive) ImGui::PushStyleColor(ImGuiCol_Text, color::kTextDim);
            bool tabOpen = ImGui::BeginTabItem(label.c_str(), &keep, flags);
            if (!isActive) ImGui::PopStyleColor();
            if (tabOpen) {
                ImGui::PopStyleVar();
                app.ed.activeGraph = g;
                if (!app.ed.graphViews.count(g)) g_fitGraph = g;   // first time shown
                if (g_fitGraph == g) {
                    std::vector<NodeLayout> layouts = layoutGraph(app, g);
                    fitView(layouts, app.ed.graphViews[g], ImGui::GetContentRegionAvail());
                    g_fitGraph = {};
                }
                drawCanvas(app, g);
                ImGui::EndTabItem();
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
            }
            if (!keep) std::erase(app.ed.openGraphs, g);
        }
        app.ed.focusGraph = {};
        ImGui::EndTabBar();
    }
    ImGui::PopStyleVar();
    ImGui::End();
}

} // namespace tessera::ui
