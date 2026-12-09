// Frame compositing (architecture section 7.3): tracks bottom to top, the
// active clip of each, its effect chain, then blend onto the accumulator.

#include "runtime/Runtime.h"

#include "model/Declarations.h"

#include <algorithm>

namespace tessera {

TexRef Runtime::composite(const Document& doc, const Uid& timelineUid, float time, int w, int h) {
    const Model& m = doc.model;
    activeGraphTimes.clear();
    gl::Fbo* acc[2] = {&fbo("accA", w, h, GL_RGBA16F), &fbo("accB", w, h, GL_RGBA16F)};
    int cur = 0;
    acc[cur]->bind();
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    auto paramsOf = [&](const Uid& owner) {
        Settings s;
        for (const Parameter& p : m.params)
            if (p.ownerUid == owner) s[p.name] = toLive(p.value);
        return s;
    };

    // A content clip (graph, media or generator) with its effect chain.
    // `slot` keeps the FBOs of the two sides of a transition apart.
    auto contentLayer = [&](const Clip* clip, const std::string& slot) -> TexRef {
        float clipTime = (clip->startMode == kStartModeContinuous ? time : time - clip->start) * clip->speed;
        Kind kind = m.kindOf(clip->sourceUid);
        TexRef layer;
        if (kind == Kind::Graph) {
            layer = evaluateGraph(doc, clip->sourceUid, clipTime, true);
            activeGraphTimes[clip->sourceUid] = clipTime;
        } else if (kind == Kind::Media) {
            layer = fit(mediaTexture(doc, clip->sourceUid), fbo("clipsrc" + slot, w, h));
        } else if (kind == Kind::Shader) {
            Settings s = paramsOf(clip->uid);
            gl::Fbo& target = fbo("clipsrc" + slot, w, h);
            runShader(doc, clip->sourceUid, target, clipTime, [&](const ParamDecl& d) -> LiveValue {
                auto it = s.find(d.name);
                return it == s.end() ? LiveValue{} : it->second;
            });
            layer = {target.tex, target.w, target.h};
        } else {
            return {};
        }
        std::vector<const Effect*> chain;
        for (const Effect& e : m.effects)
            if (e.ownerUid == clip->uid) chain.push_back(&e);
        std::sort(chain.begin(), chain.end(), [](const Effect* a, const Effect* b) { return a->order < b->order; });
        int fx = 0;
        for (const Effect* e : chain) {
            Settings s = paramsOf(e->uid);
            gl::Fbo& target = fbo((fx ? "fx1" : "fx0") + slot, w, h);
            TexRef input = layer;
            runShader(doc, e->shaderUid, target, clipTime, [&](const ParamDecl& d) -> LiveValue {
                if (d.type == ParamType::Texture) return input;
                auto it = s.find(d.name);
                return it == s.end() ? LiveValue{} : it->second;
            });
            layer = {target.tex, target.w, target.h};
            fx ^= 1;
        }
        return layer;
    };

    for (const Track* track : m.tracksBottomToTop(timelineUid)) {
        // Active clip at `t`: a transition wins over the clips it blends,
        // otherwise the latest start wins. Transitions can be skipped to find
        // what they blend.
        auto activeAt = [&](float t, bool skipTransitions) {
            const Clip* found = nullptr;
            bool foundTransition = false;
            for (const Clip& c : m.clips) {
                if (c.trackUid != track->uid || t < c.start || t >= c.start + c.duration) continue;
                bool transition = m.kindOf(c.sourceUid) == Kind::Shader && isTransitionShader(doc, c.sourceUid);
                if (transition && skipTransitions) continue;
                if (found && foundTransition && !transition) continue;
                if (!found || (transition && !foundTransition) || c.start >= found->start) found = &c;
                foundTransition = foundTransition || transition;
            }
            return found;
        };
        const Clip* clip = activeAt(time, false);
        if (!clip) continue;

        float clipTime = (clip->startMode == kStartModeContinuous ? time : time - clip->start) * clip->speed;
        Kind kind = m.kindOf(clip->sourceUid);
        TexRef layer;

        if (kind == Kind::Shader && isTransitionShader(doc, clip->sourceUid)) {
            // Transition clip: blends the clip playing just before it with the
            // clip playing just after it on the same track (or nothing, which
            // fades from or to transparent). Progress follows the clip.
            const Clip* fromClip = activeAt(clip->start - 1e-3f, true);
            const Clip* toClip = activeAt(clip->start + clip->duration, true);
            TexRef from = fromClip ? contentLayer(fromClip, "A") : TexRef{};
            TexRef to = toClip ? contentLayer(toClip, "B") : TexRef{};
            float progress = clip->duration > 0 ? std::clamp((time - clip->start) / clip->duration, 0.0f, 1.0f) : 1.0f;
            Settings s = paramsOf(clip->uid);
            gl::Fbo& target = fbo("transition", w, h);
            runShader(doc, clip->sourceUid, target, clipTime, [&](const ParamDecl& d) -> LiveValue {
                if (d.type == ParamType::Texture) return d.name == "from" ? from : to;
                if (d.name == "progress") return progress;
                auto it = s.find(d.name);
                return it == s.end() ? LiveValue{} : it->second;
            });
            layer = {target.tex, target.w, target.h};
        } else if (kind == Kind::Shader && isFilterShader(doc, clip->sourceUid)) {
            // Effect clip: processes the composite of every track below,
            // like an adjustment layer. Skips the effect chain.
            Settings s = paramsOf(clip->uid);
            gl::Fbo& adj = fbo("adj", w, h);
            TexRef below{acc[cur]->tex, w, h};
            runShader(doc, clip->sourceUid, adj, clipTime, [&](const ParamDecl& d) -> LiveValue {
                if (d.type == ParamType::Texture) return below;
                auto it = s.find(d.name);
                return it == s.end() ? LiveValue{} : it->second;
            });
            layer = {adj.tex, adj.w, adj.h};
        } else if (kind == Kind::Graph || kind == Kind::Media || kind == Kind::Shader) {
            layer = contentLayer(clip, "");
        } else {
            continue;
        }

        // Composite: opacity = clip × track; the clip's blend mode wins
        // unless it is Normal.
        BlendMode mode = clip->blendMode != BlendMode::Normal ? clip->blendMode : track->blendMode;
        gl::Fbo& dst = *acc[cur ^ 1];
        dst.bind();
        glUseProgram(compositeProg_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, acc[cur]->tex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, layer.tex ? layer.tex : gl::blackTexture());
        glUniform1i(glGetUniformLocation(compositeProg_, "dst"), 0);
        glUniform1i(glGetUniformLocation(compositeProg_, "src"), 1);
        glUniform1f(glGetUniformLocation(compositeProg_, "opacity"), clip->opacity * track->opacity);
        glUniform1i(glGetUniformLocation(compositeProg_, "mode"), (int)mode);
        glUniform1f(glGetUniformLocation(compositeProg_, "scale"), clip->scale);
        glUniform1f(glGetUniformLocation(compositeProg_, "rotation"), clip->rotation);
        glUniform2f(glGetUniformLocation(compositeProg_, "res"), (float)w, (float)h);
        gl::drawFullscreen();
        glActiveTexture(GL_TEXTURE0);
        ++passes;
        cur ^= 1;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return {acc[cur]->tex, w, h};
}

} // namespace tessera
