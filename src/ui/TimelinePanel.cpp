// Timeline (Figma: "Timeline"): a top bar with Time / Beat, transport,
// zoom, marker buttons and timecode; a sidebar listing the project's
// timelines; a ruler with markers and the loop; tracks of clips.
// Snaps to 0.25 s (or to beats in Beat mode); hold Alt to disable.

#include "model/Declarations.h"
#include "model/Operations.h"
#include "runtime/Playback.h"
#include "ui/App.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera::ui {

namespace {

constexpr float kTopBar = 36;
constexpr float kSidebar = 200;
constexpr float kRuler = 32;
constexpr float kTrack = 44;
constexpr float kClip = 32;
constexpr float kEdge = 6;

struct Drag {
    enum Mode { None, Scrub, MoveClip, ResizeLeft, ResizeRight, MoveMarker, LoopStart, LoopEnd } mode = None;
    Uid uid;
    float grab = 0;
    bool changed = false;
};
Drag g_drag;

float beatLength(const EditorState& ed) { return 60.0f / std::max(1.0f, ed.bpm); }

float snap(const EditorState& ed, float t) {
    if (ImGui::GetIO().KeyAlt) return std::max(0.0f, t);
    float step = ed.beatMode ? beatLength(ed) : 0.25f;
    return std::max(0.0f, std::round(t / step) * step);
}

std::string timecode(const EditorState& ed, float t) {
    if (!ed.beatMode) return formatTime(t);
    int beats = (int)std::floor(t / beatLength(ed) + 1e-4f);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d.%d", beats / 4 + 1, beats % 4 + 1);   // bar.beat, 4/4
    return buf;
}

ImU32 clipColor(const App& app, const Clip& c, bool& effectClip) {
    const Model& m = app.doc.model;
    effectClip = false;
    switch (m.kindOf(c.sourceUid)) {
        case Kind::Graph: return color::kClipGraph;
        case Kind::Media: return color::kClipMedia;
        case Kind::Shader:
            if (isTransitionShader(app.doc, c.sourceUid)) return color::kClipTransition;
            effectClip = isFilterShader(app.doc, c.sourceUid);
            return effectClip ? color::kClipEffect : color::kClipGenerator;
        default: return color::kField;
    }
}

const char* clipIcon(const App& app, const Clip& c, bool effectClip) {
    const Model& m = app.doc.model;
    switch (m.kindOf(c.sourceUid)) {
        case Kind::Graph: return icon::kWorkflow;
        case Kind::Media:
            return m.mediaKind(c.sourceUid) == Kind::Audio ? icon::kMusic : m.mediaKind(c.sourceUid) == Kind::Image ? icon::kImage : icon::kVideo;
        default:
            if (isTransitionShader(app.doc, c.sourceUid)) return icon::kChevronsLeftRight;
            return effectClip ? icon::kWandSparkles : icon::kSparkles;
    }
}

// The design's custom "previous / next marker" icon: a chevron and a diamond.
void markerNavIcon(ImDrawList* dl, ImVec2 c, int dir, ImU32 col) {
    float s = 3.5f;
    ImVec2 d(c.x + 3.0f * (float)dir, c.y);
    dl->AddQuad(ImVec2(d.x, d.y - s), ImVec2(d.x + s, d.y), ImVec2(d.x, d.y + s), ImVec2(d.x - s, d.y), col, 1.5f);
    float cx = c.x - 5.0f * (float)dir;
    dl->AddLine(ImVec2(cx + 2.0f * (float)dir, c.y - 3.5f), ImVec2(cx - 1.5f * (float)dir, c.y), col, 1.5f);
    dl->AddLine(ImVec2(cx - 1.5f * (float)dir, c.y), ImVec2(cx + 2.0f * (float)dir, c.y + 3.5f), col, 1.5f);
}

void dashedRect(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col) {
    const float dash = 5, gap = 3;
    for (float x = a.x; x < b.x; x += dash + gap) {
        float e = std::min(x + dash, b.x);
        dl->AddLine(ImVec2(x, a.y + 0.5f), ImVec2(e, a.y + 0.5f), col);
        dl->AddLine(ImVec2(x, b.y - 0.5f), ImVec2(e, b.y - 0.5f), col);
    }
    for (float y = a.y; y < b.y; y += dash + gap) {
        float e = std::min(y + dash, b.y);
        dl->AddLine(ImVec2(a.x + 0.5f, y), ImVec2(a.x + 0.5f, e), col);
        dl->AddLine(ImVec2(b.x - 0.5f, y), ImVec2(b.x - 0.5f, e), col);
    }
}

void topBar(App& app, ImVec2 origin, float width) {
    EditorState& ed = app.ed;
    Document& doc = app.doc;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(origin.x, origin.y + kTopBar - 0.5f), ImVec2(origin.x + width, origin.y + kTopBar - 0.5f), color::kBorder);
    float cy = origin.y + kTopBar * 0.5f;

    // Time / Beat
    float sx = origin.x + 10;
    ImVec2 s0(sx, cy - 10.5f);
    float segW[2] = {TextWidth("Time") + 16, TextWidth("Beat") + 16};
    dl->AddRectFilled(s0, ImVec2(s0.x + segW[0] + segW[1] + 4, s0.y + 21), color::kField, size::kRadius);
    float x = s0.x + 2;
    for (int i = 0; i < 2; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, s0.y + 2));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##mode", ImVec2(segW[i], 17))) ed.beatMode = i == 1;
        ImGui::PopID();
        bool on = ed.beatMode == (i == 1);
        if (on) dl->AddRectFilled(ImVec2(x, s0.y + 2), ImVec2(x + segW[i], s0.y + 19), color::kField, 3);
        dl->AddText(on ? fonts().semibold : fonts().regular, size::kFont, ImVec2(x + 8, cy - size::kFont * 0.5f - 1),
                    on ? color::kText : color::kTextDim, i ? "Beat" : "Time");
        x += segW[i];
    }
    if (ed.beatMode) {
        ImGui::SetCursorScreenPos(ImVec2(x + 10, cy - 10.5f));
        ImGui::SetNextItemWidth(78);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 4));
        ImGui::DragFloat("##bpm", &ed.bpm, 0.5f, 20, 300, "%.0f BPM");
        ImGui::PopStyleVar();
    }

    // Transport, centred
    struct Button {
        const char* id;
        const char* icon;   // null: drawn marker-navigation icon
        int markerDir;
        const char* tip;
    };
    // Transport, centred on the panel. Play and pause share one switch; Stop
    // pauses and returns to the start.
    bool playing = ed.playState != PlayState::Paused;
    enum Action { Start, PrevMarker, StepBack, Stop, PlayPause, StepForward, NextMarker, End };
    const Button buttons[] = {
        {"##start", icon::kSkipBack, 0, "Go to start"},
        {"##prevm", nullptr, -1, "Previous marker"},
        {"##stepb", icon::kStepBack, 0, "Step back"},
        {"##stop", icon::kSquare, 0, "Stop"},
        {"##play", playing ? icon::kPause : icon::kPlay, 0, playing ? "Pause (Space)" : "Play (Space)"},
        {"##stepf", icon::kStepForward, 0, "Step forward"},
        {"##nextm", nullptr, 1, "Next marker"},
        {"##end", icon::kSkipForward, 0, "Go to end"},
    };
    float bs = size::kIconButton, gap = 2;
    float tw = 8 * bs + 7 * gap;
    float bx = std::max(origin.x + (width - tw) * 0.5f, x + (ed.beatMode ? 100 : 16));
    float end = std::max(doc.model.timelineEnd(ed.activeTimeline), 1.0f);
    // On a narrow panel, slide left to stay clear of the controls on the right.
    std::string now = timecode(ed, ed.playhead), total = " / " + timecode(ed, end);
    float tcw = TextWidth(now.c_str(), 15, true) + TextWidth(total.c_str(), 14);
    const float zw = 110;
    float rightStart = origin.x + width - 10 - tcw - (18 + 3 * bs + 8) - 18 - (16 + 8 + zw + 8 + 16);
    bx = std::min(bx, rightStart - 16 - tw);
    for (int i = 0; i < 8; ++i) {
        const Button& b = buttons[i];
        ImGui::SetCursorScreenPos(ImVec2(bx, cy - bs * 0.5f));
        bool clicked = b.icon ? IconButton(b.id, b.icon, i == PlayPause && playing, b.tip) : IconButton(b.id, " ", false, b.tip);
        if (!b.icon) markerNavIcon(dl, ImVec2(bx + bs * 0.5f, cy), b.markerDir, color::kText);
        if (clicked) {
            switch (i) {
                case Start: app.playback.seek(ed, 0); break;
                case End: app.playback.seek(ed, end); break;
                case StepBack: app.playback.step(ed, -1); break;
                case StepForward: app.playback.step(ed, 1); break;
                case Stop: app.playback.pause(ed); app.playback.seek(ed, 0); break;
                case PlayPause: if (playing) app.playback.pause(ed); else app.playback.play(ed); break;
                default: app.playback.jumpToMarker(doc, ed, b.markerDir); break;
            }
        }
        bx += bs + gap;
    }

    // Right side: timecode, marker buttons, zoom (laid out from the right edge).
    float rx = origin.x + width - 10 - tcw;
    dl->AddText(fonts().semibold, 15, ImVec2(rx, cy - 8.5f), color::kText, now.c_str());
    dl->AddText(fonts().regular, 14, ImVec2(rx + TextWidth(now.c_str(), 15, true), cy - 8), color::kText, total.c_str());
    rx -= 18 + 3 * bs + 2 * 4;
    const Loop* loop = doc.model.loopOf(ed.activeTimeline);
    ImGui::SetCursorScreenPos(ImVec2(rx, cy - bs * 0.5f));
    if (IconButton("##cue", icon::kArrowDownToLine, false, "Add a cue point at the playhead")) {
        app.select(ops::addMarker(doc, ed.activeTimeline, ed.playhead, Kind::CuePoint));
        app.commit("Add cue point");
    }
    ImGui::SetCursorScreenPos(ImVec2(rx + bs + 4, cy - bs * 0.5f));
    if (IconButton("##hold", icon::kClock, false, "Add a hold point at the playhead")) {
        app.select(ops::addMarker(doc, ed.activeTimeline, ed.playhead, Kind::HoldPoint));
        app.commit("Add hold point");
    }
    ImGui::SetCursorScreenPos(ImVec2(rx + 2 * (bs + 4), cy - bs * 0.5f));
    if (IconButton("##loop", icon::kRepeat, loop && ed.loopEnabled, loop ? "Loop playback on / off" : "Add a loop at the playhead")) {
        if (loop) {
            ed.loopEnabled = !ed.loopEnabled;
        } else {
            float s = snap(ed, ed.playhead);
            app.select(ops::addLoop(doc, ed.activeTimeline, s, s + 8));
            app.commit("Add loop");
            ed.loopEnabled = true;
        }
    }
    // Zoom: icon, slider, icon
    float zx = rx - 18 - (16 + 8 + zw + 8 + 16);
    float minZ = 8, maxZ = 300;
    dl->AddText(fonts().regular, 14, ImVec2(zx, cy - 8), color::kText, icon::kZoomOut);
    ImVec2 z0(zx + 24, cy - 2), z1(z0.x + zw, cy + 2);
    float t = std::log(ed.timelineZoom / minZ) / std::log(maxZ / minZ);
    dl->AddRectFilled(z0, z1, color::kField, 2);
    dl->AddRectFilled(z0, ImVec2(z0.x + zw * t, z1.y), color::kAccent, 2);
    dl->AddCircleFilled(ImVec2(z0.x + zw * t, cy), 6, color::kSelected);
    ImGui::SetCursorScreenPos(ImVec2(z0.x - 6, cy - 9));
    ImGui::InvisibleButton("##zoom", ImVec2(zw + 12, 18));
    if (ImGui::IsItemActive()) {
        float nt = std::clamp((ImGui::GetIO().MousePos.x - z0.x) / zw, 0.0f, 1.0f);
        ed.timelineZoom = minZ * std::pow(maxZ / minZ, nt);
    }
    dl->AddText(fonts().regular, 14, ImVec2(z1.x + 8, cy - 8), color::kText, icon::kZoomIn);
}

void sidebar(App& app, ImVec2 p0, float height) {
    Model& m = app.doc.model;
    EditorState& ed = app.ed;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float pad = 10;
    dl->AddText(fonts().semibold, size::kFont, ImVec2(p0.x + pad + 2, p0.y + 10), color::kText, "Timelines");
    ImGui::SetCursorScreenPos(ImVec2(p0.x + kSidebar - pad - 20, p0.y + 6));
    if (IconButton("##newtl", icon::kPlus, false, "New timeline", 20)) {
        Uid t = ops::addTimeline(app.doc, "Timeline " + std::to_string(m.timelines.size() + 1));
        ed.activeTimeline = t;
        ed.playhead = 0;
        app.select(t);
        app.commit("New timeline");
    }
    float y = p0.y + 32;
    Uid toDelete;
    std::vector<Uid> timelines;
    for (const Timeline& t : m.timelines) timelines.push_back(t.uid);
    for (const Uid& t : timelines) {
        ImVec2 r0(p0.x + 4, y), r1(p0.x + kSidebar - 4, y + size::kRow);
        ImGui::SetCursorScreenPos(r0);
        ImGui::PushID(toString(t).c_str());
        if (ImGui::InvisibleButton("##tl", ImVec2(r1.x - r0.x, r1.y - r0.y))) {
            if (ed.activeTimeline != t) {
                ed.activeTimeline = t;
                ed.playhead = 0;
                app.playback.pause(ed);
            }
            app.select(t);
        }
        bool hovered = ImGui::IsItemHovered();
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Rename")) app.select(t);
            if (ImGui::MenuItem("Delete", nullptr, false, m.project() && m.project()->timelineUid != t)) toDelete = t;
            ImGui::EndPopup();
        }
        ImGui::PopID();
        if (ed.activeTimeline == t) dl->AddRectFilled(r0, r1, color::kField, size::kRadius);
        else if (hovered) dl->AddRectFilled(r0, r1, IM_COL32(120, 120, 120, 20), size::kRadius);
        float ty = y + (size::kRow - size::kFont) * 0.5f - 1;
        dl->AddText(fonts().regular, size::kFont + 1, ImVec2(r0.x + 8, ty), color::kText, icon::kTimeline);
        std::string dur = formatTime(m.timelineEnd(t), false);
        float dw = TextWidth(dur.c_str(), size::kFont, ed.activeTimeline == t);
        DrawTextClipped(dl, ed.activeTimeline == t ? fonts().semibold : fonts().regular, size::kFont, ImVec2(r0.x + 28, ty),
                        color::kText, m.displayName(t), r1.x - r0.x - 44 - dw);
        dl->AddText(ed.activeTimeline == t ? fonts().semibold : fonts().regular, size::kFont, ImVec2(r1.x - 8 - dw, ty), color::kText, dur.c_str());
        y += size::kRow + 2;
        if (y > p0.y + height) break;
    }
    if (!toDelete.is_nil()) {
        if (ed.activeTimeline == toDelete) ed.activeTimeline = m.project()->timelineUid;
        ops::deleteEntity(app.doc, toDelete);
        app.commit("Delete timeline");
    }
}

} // namespace

void drawTimeline(App& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("Timeline");
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    Model& m = app.doc.model;
    EditorState& ed = app.ed;
    ImGuiIO& io = ImGui::GetIO();
    if (!m.timelines.contains(ed.activeTimeline) && m.project()) ed.activeTimeline = m.project()->timelineUid;
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 400 || size.y < 80) {
        ImGui::End();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), color::kPanel);
    topBar(app, origin, size.x);
    ImVec2 body(origin.x, origin.y + kTopBar);
    float bodyH = size.y - kTopBar;
    sidebar(app, body, bodyH);

    // ── Tracks area ──
    ImVec2 a0(body.x + kSidebar, body.y);
    ImVec2 a1(origin.x + size.x, origin.y + size.y);
    float areaW = a1.x - a0.x;
    ImGui::SetCursorScreenPos(a0);
    ImGui::InvisibleButton("##tracks", ImVec2(areaW, bodyH), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    bool hovered = ImGui::IsItemHovered();
    dl->PushClipRect(a0, a1, true);

    float zoom = ed.timelineZoom;
    float left = a0.x + 6;
    auto timeToX = [&](float t) { return left + (t - ed.timelineScroll) * zoom; };
    auto xToTime = [&](float x) { return (x - left) / zoom + ed.timelineScroll; };
    float rulerBottom = a0.y + kRuler;

    std::vector<const Track*> tracks = m.tracksBottomToTop(ed.activeTimeline);
    std::reverse(tracks.begin(), tracks.end());   // top row = highest order
    auto trackTop = [&](size_t i) { return rulerBottom + 4 + (float)i * kTrack; };
    auto trackAt = [&](float y) -> const Track* {
        if (y < rulerBottom) return nullptr;
        size_t i = (size_t)((y - rulerBottom - 4) / kTrack);
        return i < tracks.size() ? tracks[i] : nullptr;
    };

    // Loop region (behind everything)
    const Loop* loop = m.loopOf(ed.activeTimeline);
    if (loop) {
        float x0 = timeToX(loop->start), x1 = timeToX(loop->end);
        float alpha = ed.loopEnabled ? 1.0f : 0.45f;
        dl->AddRectFilled(ImVec2(x0, a0.y), ImVec2(x1, rulerBottom), withAlpha(color::kLoop, 0.2f * alpha));
        dl->AddRectFilled(ImVec2(x0, rulerBottom), ImVec2(x1, a1.y), withAlpha(color::kLoop, 0.07f * alpha));
        dl->AddRectFilled(ImVec2(x0, a0.y), ImVec2(x1, a0.y + 2), withAlpha(color::kLoop, alpha));
        dl->AddText(fonts().regular, size::kFontSmall, ImVec2(x0 + 4, rulerBottom - 14), withAlpha(color::kLoop, alpha), icon::kRepeat);
    }

    // Ruler: major ticks with labels, minor ticks between.
    float major = 1, minorCount = 5;
    if (ed.beatMode) {
        float beat = beatLength(ed);
        major = beat * 4;   // one bar
        while (major * zoom < 60) major *= 2;
        minorCount = 4;
    } else {
        for (float s : {1.0f, 2.0f, 5.0f, 10.0f, 30.0f, 60.0f}) {
            major = s;
            if (s * zoom >= 70) break;
        }
        minorCount = major >= 10 ? 10 : 5;
    }
    float minor = major / minorCount;
    float t0 = std::floor(ed.timelineScroll / major) * major;
    for (int i = 0; timeToX(t0 + minor * (float)i) < a1.x; ++i) {
        float t = t0 + minor * (float)i;
        float x = timeToX(t);
        if (x < a0.x) continue;
        int step = i % (int)minorCount;
        bool isMajor = step == 0, isHalf = (int)minorCount % 2 == 0 && step == (int)minorCount / 2;
        float h = isMajor ? 8 : isHalf ? 5 : 3;   // 24 / 15 / 9 in the design
        dl->AddRectFilled(ImVec2(x, rulerBottom - h), ImVec2(x + 1, rulerBottom), color::kText);
        if (isMajor) {
            std::string label = ed.beatMode ? std::to_string((int)std::lround(t / (beatLength(ed) * 4)) + 1) : formatTime(t, false);
            dl->AddText(fonts().regular, size::kFontSmall, ImVec2(x + 3, a0.y + 4), color::kText, label.c_str());
        }
    }

    // ── Clips ──
    struct ClipRect {
        Uid uid;
        ImVec2 min, max;
    };
    std::vector<ClipRect> clipRects;
    for (size_t i = 0; i < tracks.size(); ++i) {
        const Track* tr = tracks[i];
        float y0 = trackTop(i);
        if (ed.selection == tr->uid) dl->AddRectFilled(ImVec2(a0.x, y0), ImVec2(a1.x, y0 + kTrack), IM_COL32(120, 120, 120, 18));
        for (const Clip& c : m.clips) {
            if (c.trackUid != tr->uid) continue;
            float x0 = timeToX(c.start), x1 = timeToX(c.start + c.duration);
            if (x1 < a0.x || x0 > a1.x) continue;
            ImVec2 mn(x0, y0 + (kTrack - kClip) * 0.5f), mx(x1, mn.y + kClip);
            bool effectClip = false;
            ImU32 col = clipColor(app, c, effectClip);
            bool selected = ed.selection == c.uid;
            if (effectClip) {
                dl->AddRectFilled(mn, mx, withAlpha(col, 0.2f), size::kRadius);
                dashedRect(dl, mn, mx, selected ? color::kSelected : col);
            } else {
                dl->AddRectFilled(mn, mx, col, size::kRadius);
                if (selected) dl->AddRect(mn, mx, color::kSelected, size::kRadius, 0, 1.5f);
            }
            if (selected) {
                dl->AddRectFilled(ImVec2(mn.x + 3, mn.y + 8), ImVec2(mn.x + 6, mx.y - 8), color::kSelected, 2);
                dl->AddRectFilled(ImVec2(mx.x - 6, mn.y + 8), ImVec2(mx.x - 3, mx.y - 8), color::kSelected, 2);
            }
            int fx = 0;
            for (const Effect& e : m.effects) fx += e.ownerUid == c.uid;
            float badgeW = 0;
            if (fx) {
                std::string n = std::to_string(fx);
                badgeW = TextWidth(n.c_str(), size::kFontSmall, true) + 26;
                ImVec2 b0(mx.x - 8 - badgeW, mn.y + 7), b1(mx.x - 8, mx.y - 7);
                if (b0.x > mn.x + 60) {
                    dl->AddRectFilled(b0, b1, IM_COL32(0, 0, 0, 90), 3);
                    dl->AddText(fonts().regular, size::kFontSmall, ImVec2(b0.x + 5, b0.y + 2), color::kText, icon::kWandSparkles);
                    dl->AddText(fonts().semibold, size::kFontSmall, ImVec2(b0.x + 19, b0.y + 2), color::kText, n.c_str());
                } else {
                    badgeW = 0;
                }
            }
            float lx = std::max(mn.x, a0.x) + 10;
            float ty = mn.y + (kClip - size::kFont) * 0.5f - 1;
            dl->AddText(fonts().regular, size::kFont, ImVec2(lx, ty), color::kText, clipIcon(app, c, effectClip));
            DrawTextClipped(dl, fonts().semibold, size::kFont, ImVec2(lx + 18, ty), color::kText, m.displayName(c.sourceUid),
                            mx.x - (lx + 18) - 10 - badgeW);
            clipRects.push_back({c.uid, mn, mx});
        }
    }
    if (tracks.empty())
        dl->AddText(ImVec2(left + 10, rulerBottom + 12), color::kTextDim, "Right-click to add a track.");

    // ── Markers ──
    struct MarkerRect {
        Uid uid;
        float x;
    };
    std::vector<MarkerRect> markerRects;
    for (const Marker& mk : m.markers) {
        if (mk.timelineUid != ed.activeTimeline) continue;
        float x = timeToX(mk.position);
        if (x < a0.x - 10 || x > a1.x + 10) continue;
        Kind k = m.markerKind(mk.uid);
        ImU32 col = k == Kind::CuePoint ? color::kCue : k == Kind::HoldPoint ? color::kHold : categoryOf("Value").color;
        const char* ic = k == Kind::CuePoint ? icon::kArrowDownToLine : k == Kind::HoldPoint ? icon::kClock : icon::kDiamond;
        dl->AddRectFilled(ImVec2(x, rulerBottom), ImVec2(x + 1, a1.y), withAlpha(col, 0.45f));
        ImVec2 ts = fonts().regular->CalcTextSizeA(size::kFont, FLT_MAX, 0, ic);
        ImVec2 ip(x - ts.x * 0.5f + 0.5f, rulerBottom - ts.y - 1);
        if (ed.selection == mk.uid) dl->AddRectFilled(ImVec2(ip.x - 3, ip.y - 1), ImVec2(ip.x + ts.x + 3, ip.y + ts.y + 1), color::kField, 3);
        dl->AddText(fonts().regular, size::kFont, ip, col, ic);
        markerRects.push_back({mk.uid, x});
    }

    // Playhead
    float px = timeToX(ed.playhead);
    if (px >= a0.x) {
        dl->AddRectFilled(ImVec2(px - 0.5f, a0.y + 14), ImVec2(px + 0.5f, a1.y), color::kPlayhead);
        ImVec2 h0(px - 5, rulerBottom - 14);
        dl->AddRectFilled(h0, ImVec2(px + 5, rulerBottom - 6), color::kPlayhead, 2, ImDrawFlags_RoundCornersTop);
        dl->AddTriangleFilled(ImVec2(px - 5, rulerBottom - 6), ImVec2(px + 5, rulerBottom - 6), ImVec2(px, rulerBottom - 1), color::kPlayhead);
    }

    // ── Interaction ──
    ImVec2 mouse = io.MousePos;
    float mouseT = xToTime(mouse.x);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_drag = Drag{};
        if (mouse.y < rulerBottom) {
            for (const MarkerRect& r : markerRects)
                if (std::fabs(mouse.x - r.x) < 8 && mouse.y > rulerBottom - 18) {
                    app.select(r.uid);
                    g_drag.mode = Drag::MoveMarker;
                    g_drag.uid = r.uid;
                    break;
                }
            if (g_drag.mode == Drag::None && loop && mouse.y < a0.y + 10) {
                if (std::fabs(mouse.x - timeToX(loop->start)) < 8) g_drag.mode = Drag::LoopStart;
                else if (std::fabs(mouse.x - timeToX(loop->end)) < 8) g_drag.mode = Drag::LoopEnd;
                if (g_drag.mode != Drag::None) {
                    g_drag.uid = loop->uid;
                    app.select(loop->uid);
                }
            }
            if (g_drag.mode == Drag::None) g_drag.mode = Drag::Scrub;
        } else {
            for (auto it = clipRects.rbegin(); it != clipRects.rend(); ++it) {
                const ClipRect& r = *it;
                if (mouse.x < r.min.x || mouse.x > r.max.x || mouse.y < r.min.y || mouse.y > r.max.y) continue;
                app.select(r.uid);
                g_drag.uid = r.uid;
                const Clip* c = m.clips.find(r.uid);
                if (mouse.x - r.min.x < kEdge) g_drag.mode = Drag::ResizeLeft;
                else if (r.max.x - mouse.x < kEdge) g_drag.mode = Drag::ResizeRight;
                else g_drag.mode = Drag::MoveClip;
                g_drag.grab = mouseT - c->start;
                break;
            }
            if (g_drag.mode == Drag::None) {
                const Track* tr = trackAt(mouse.y);
                app.select(tr ? tr->uid : Uid{});
            }
        }
    }
    if (hovered && g_drag.mode == Drag::None)
        for (const ClipRect& r : clipRects)
            if (mouse.y >= r.min.y && mouse.y <= r.max.y && (std::fabs(mouse.x - r.min.x) < kEdge || std::fabs(mouse.x - r.max.x) < kEdge))
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

    if (g_drag.mode != Drag::None) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            switch (g_drag.mode) {
                case Drag::Scrub: app.playback.seek(ed, mouseT); break;
                case Drag::MoveClip:
                    if (Clip* c = m.clips.find(g_drag.uid)) {
                        float start = snap(ed, mouseT - g_drag.grab);
                        if (start != c->start) { c->start = start; g_drag.changed = true; }
                        if (const Track* tr = trackAt(mouse.y); tr && tr->uid != c->trackUid) {
                            c->trackUid = tr->uid;
                            g_drag.changed = true;
                        }
                    }
                    break;
                case Drag::ResizeLeft:
                    if (Clip* c = m.clips.find(g_drag.uid)) {
                        float end = c->start + c->duration;
                        float start = std::min(snap(ed, mouseT), end - 0.25f);
                        if (start != c->start) { c->start = start; c->duration = end - start; g_drag.changed = true; }
                    }
                    break;
                case Drag::ResizeRight:
                    if (Clip* c = m.clips.find(g_drag.uid)) {
                        float d = std::max(0.25f, snap(ed, mouseT) - c->start);
                        if (d != c->duration) { c->duration = d; g_drag.changed = true; }
                    }
                    break;
                case Drag::MoveMarker:
                    if (Marker* mk = m.markers.find(g_drag.uid)) {
                        float p = snap(ed, mouseT);
                        if (p != mk->position) { mk->position = p; g_drag.changed = true; }
                    }
                    break;
                case Drag::LoopStart:
                case Drag::LoopEnd:
                    if (Loop* l = m.loops.find(g_drag.uid)) {
                        float t = snap(ed, mouseT);
                        if (g_drag.mode == Drag::LoopStart) t = std::min(t, l->end - 0.25f);
                        else t = std::max(t, l->start + 0.25f);
                        float& field = g_drag.mode == Drag::LoopStart ? l->start : l->end;
                        if (t != field) { field = t; g_drag.changed = true; }
                    }
                    break;
                default: break;
            }
        } else {
            if (g_drag.changed) {
                const char* what = g_drag.mode == Drag::MoveClip ? "Move clip"
                                 : g_drag.mode == Drag::MoveMarker ? "Move marker"
                                 : g_drag.mode == Drag::LoopStart || g_drag.mode == Drag::LoopEnd ? "Edit loop"
                                 : "Resize clip";
                app.commit(what);
            }
            g_drag = Drag{};
        }
    }

    // Scroll and zoom
    if (hovered) {
        if (io.KeyCtrl && io.MouseWheel != 0) {
            float before = mouseT;
            ed.timelineZoom = std::clamp(ed.timelineZoom * std::pow(1.15f, io.MouseWheel), 8.0f, 300.0f);
            ed.timelineScroll = std::max(0.0f, before - (mouse.x - left) / ed.timelineZoom);
        } else if (io.MouseWheel != 0 || io.MouseWheelH != 0) {
            ed.timelineScroll = std::max(0.0f, ed.timelineScroll - (io.MouseWheel + io.MouseWheelH) * 60.0f / ed.timelineZoom);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
            ed.timelineScroll = std::max(0.0f, ed.timelineScroll - io.MouseDelta.x / ed.timelineZoom);
    }
    dl->PopClipRect();

    // Context menu on the tracks area
    static Uid contextTrack;
    static float contextTime = 0;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        const Track* tr = trackAt(mouse.y);
        contextTrack = tr ? tr->uid : Uid{};
        contextTime = snap(ed, mouseT);
        ImGui::OpenPopup("##timelineMenu");
    }
    if (ImGui::BeginPopup("##timelineMenu")) {
        Document& doc = app.doc;
        if (ImGui::MenuItem("Add track")) {
            app.select(ops::addTrack(doc, ed.activeTimeline));
            app.commit("Add track");
        }
        if (ImGui::MenuItem("Delete track", nullptr, false, !contextTrack.is_nil())) {
            ops::deleteEntity(doc, contextTrack);
            app.commit("Delete track");
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Add marker here")) {
            app.select(ops::addMarker(doc, ed.activeTimeline, contextTime, Kind::Marker));
            app.commit("Add marker");
        }
        if (ImGui::MenuItem("Add cue point here")) {
            app.select(ops::addMarker(doc, ed.activeTimeline, contextTime, Kind::CuePoint));
            app.commit("Add cue point");
        }
        if (ImGui::MenuItem("Add hold point here")) {
            app.select(ops::addMarker(doc, ed.activeTimeline, contextTime, Kind::HoldPoint));
            app.commit("Add hold point");
        }
        ImGui::EndPopup();
    }

    // Drop: graph, media or generator shader → content clip; filter shader →
    // effect clip, or an Effect when dropped on a content clip; transition
    // shader → transition clip (place it across the cut between two clips).
    if (ImGui::BeginDragDropTargetCustom(ImRect(a0, a1), ImGui::GetID("##tracksdrop"))) {
        Uid dropped = acceptUidPayload();
        if (!dropped.is_nil()) {
            Document& doc = app.doc;
            Kind kind = m.kindOf(dropped);
            if (kind == Kind::NodeType) {
                dropped = m.nodeTypes.find(dropped)->backingUid;
                kind = m.kindOf(dropped);
            }
            const Track* track = trackAt(mouse.y);
            Uid trackUid = track ? track->uid : Uid{};
            float t = snap(ed, mouseT);
            const Clip* under = nullptr;
            for (const ClipRect& r : clipRects)
                if (mouse.x >= r.min.x && mouse.x <= r.max.x && mouse.y >= r.min.y && mouse.y <= r.max.y) under = m.clips.find(r.uid);
            bool filter = kind == Kind::Shader && isFilterShader(doc, dropped);
            bool underIsContent = under && !(m.kindOf(under->sourceUid) == Kind::Shader &&
                                             (isFilterShader(doc, under->sourceUid) || isTransitionShader(doc, under->sourceUid)));
            bool transition = kind == Kind::Shader && isTransitionShader(doc, dropped);
            if (filter && underIsContent) {
                Uid clip = under->uid;
                ops::addEffect(doc, clip, dropped);
                app.select(clip);
                app.commit("Add effect");
            } else if (kind == Kind::Graph || kind == Kind::Media || kind == Kind::Shader) {
                if (trackUid.is_nil()) trackUid = ops::addTrack(doc, ed.activeTimeline);
                float duration = transition ? 1 : filter ? 4 : 8;
                if (const Video* v = m.videos.find(dropped)) duration = std::max(1.0f, v->duration);
                Uid clip = ops::addClip(doc, trackUid, dropped, t, duration);
                if (clip.is_nil()) {
                    app.setStatus("Mixers can't be clips: use them in a graph");
                } else {
                    app.select(clip);
                    app.commit("Add clip");
                }
            } else {
                app.setStatus("Drop a graph, media or shader on the timeline");
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::End();
}

} // namespace tessera::ui
