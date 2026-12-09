// Graph evaluation (architecture section 7.2): nodes in topological order;
// each input is either a linked source output run through the link's
// converter, or the parameter's value; then the node renders or computes.

#include "runtime/Runtime.h"

#include "model/Declarations.h"
#include "runtime/Fusion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace tessera {

namespace {

Uid ownerOf(const Model& m, const Uid& paramUid) {
    const Parameter* p = m.params.find(paramUid);
    return p ? p->ownerUid : Uid{};
}

float lfo(int shape, float phase) {
    phase -= std::floor(phase);
    switch (shape) {
        case 1: return 1.0f - std::fabs(2.0f * phase - 1.0f);   // triangle
        case 2: return phase;                                     // saw
        case 3: return phase < 0.5f ? 1.0f : 0.0f;                // square
        default: return 0.5f + 0.5f * std::sin(phase * 6.2831853f);
    }
}

} // namespace

TexRef Runtime::evaluateGraph(const Document& doc, const Uid& graphUid, float time, bool outputOnly) {
    const Model& m = doc.model;
    const Graph* g = m.graphs.find(graphUid);
    if (!g) return {};
    int w = std::max(16, (int)g->resolution.x), h = std::max(16, (int)g->resolution.y);
    readbacks_.clear();

    std::unordered_map<Uid, const Link*> incoming;              // target param -> link
    std::unordered_map<Uid, std::vector<Uid>> dependencies;     // node -> source nodes
    for (const Link& l : m.links) {
        if (l.graphUid != graphUid) continue;
        incoming[l.targetParam] = &l;
        dependencies[ownerOf(m, l.targetParam)].push_back(ownerOf(m, l.sourceParam));
    }

    // Topological sort by links. Loops are refused when a link is created, so
    // the "visiting" guard only protects against corrupt files.
    std::vector<Uid> order;
    std::unordered_map<Uid, int> state;
    std::function<void(const Uid&)> visit = [&](const Uid& node) {
        if (state[node]) return;
        state[node] = 1;
        for (const Uid& dep : dependencies[node]) visit(dep);
        state[node] = 2;
        order.push_back(node);
    };
    const Uid outputType = nameUid("nodetype:builtin:Output");
    for (const Node& n : m.nodes)
        if (n.graphUid == graphUid && (!outputOnly || n.typeUid == outputType)) visit(n.uid);

    fusedInputs_.clear();
    activePlan_ = outputOnly && fusePasses ? &fusionPlan(doc, graphUid, order, incoming) : nullptr;
    TexRef result;
    for (const Uid& node : order) evaluateNode(doc, node, time, w, h, incoming, result);
    activePlan_ = nullptr;
    return result;
}

// ── Pass fusion ────────────────────────────────────────────
// A shader node is absorbed into the shader it feeds when it has no other
// consumer, the link is a "To texture" link, the consumer samples it once,
// in a way Fusion.h can turn into a call, and both shaders compile. Each
// shader that absorbs others is the root of a group, drawn in one pass.

void Runtime::releasePlan(FusionPlan& plan) {
    for (FusedGroup& g : plan.groups)
        if (g.program.id) glDeleteProgram(g.program.id);
    plan = FusionPlan{};
}

Runtime::FusionPlan& Runtime::fusionPlan(const Document& doc, const Uid& graphUid, const std::vector<Uid>& order,
                                         const std::unordered_map<Uid, const Link*>& incoming) {
    const Model& m = doc.model;
    auto shaderUidOf = [&](const Uid& nodeUid) -> Uid {
        const Node* n = m.nodes.find(nodeUid);
        const NodeType* t = n ? m.nodeTypes.find(n->typeUid) : nullptr;
        return t && t->kind == "shader" ? t->backingUid : Uid{};
    };

    // What the plan depends on: the evaluated nodes, the graph's links and
    // the shader sources. Values are not part of it.
    std::string signature;
    for (const Uid& node : order) {
        signature += toString(node);
        Uid shader = shaderUidOf(node);
        if (const std::string* source = shader.is_nil() ? nullptr : shaderSource(doc, shader))
            signature += toString(shader) + std::to_string(std::hash<std::string>{}(*source));
    }
    for (const Link& l : m.links)
        if (l.graphUid == graphUid)
            signature += toString(l.uid) + toString(l.converterUid) + toString(l.sourceParam) + toString(l.targetParam);

    FusionPlan& plan = plans_[graphUid];
    if (plan.signature == signature) return plan;
    releasePlan(plan);
    plan.signature = std::move(signature);

    auto usableShader = [&](const Uid& nodeUid) -> const ShaderInfo* {
        Uid shader = shaderUidOf(nodeUid);
        if (shader.is_nil()) return nullptr;
        const ShaderInfo* info = shaderInfo(doc, shader);
        Program* p = program(doc, shader);
        return info && info->ok && p && p->id ? info : nullptr;
    };

    std::unordered_set<Uid> evaluated(order.begin(), order.end());
    std::unordered_map<Uid, int> consumers;   // source param -> links reading it
    for (const Link& l : m.links)
        if (l.graphUid == graphUid) ++consumers[l.sourceParam];

    // Fusable links, as consumer -> (input, source node, link), in evaluation order.
    struct Feed { std::string input; Uid source, link; };
    std::unordered_map<Uid, std::vector<Feed>> feeds;
    std::unordered_set<Uid> fusable;
    for (const Uid& node : order) {
        const ShaderInfo* info = usableShader(node);
        if (!info) continue;
        for (const ParamDecl& d : info->inputs) {
            if (d.type != ParamType::Texture) continue;
            const Parameter* p = m.findParam(node, d.name);
            auto it = p ? incoming.find(p->uid) : incoming.end();
            if (it == incoming.end()) continue;
            const Link* l = it->second;
            const Converter* conv = m.converters.find(l->converterUid);
            Uid source = ownerOf(m, l->sourceParam);
            const ShaderInfo* sourceInfo = usableShader(source);
            if (!conv || conv->toType != "texture" || consumers[l->sourceParam] != 1 || !evaluated.count(source) ||
                !sourceInfo || !fusion::canInlineSource(sourceInfo->body) || !fusion::canInlineInput(info->body, d.name))
                continue;
            feeds[node].push_back({d.name, source, l->uid});
            fusable.insert(source);
        }
    }

    for (const Uid& root : order) {
        if (fusable.count(root) || !feeds.count(root)) continue;
        FusedGroup group;
        std::vector<fusion::Member> members;
        std::function<int(const Uid&)> add = [&](const Uid& node) -> int {
            FusedGroup::Member member{node, shaderUidOf(node), {}};
            fusion::Member gen{shaderInfo(doc, member.shader), {}};
            for (const Feed& f : feeds[node]) {
                int index = add(f.source);
                member.fused.push_back({f.input, f.link});
                gen.fused.push_back({f.input, index});
            }
            group.members.push_back(std::move(member));
            members.push_back(std::move(gen));
            return (int)members.size() - 1;
        };
        add(root);

        // The pass binds every texture input that stays a texture.
        int samplers = 0;
        for (const fusion::Member& mem : members)
            for (const ParamDecl& d : mem.info->inputs)
                if (d.type == ParamType::Texture) ++samplers;
        for (const fusion::Member& mem : members) samplers -= (int)mem.fused.size();
        if (samplers > 16) continue;   // GL 3.3 guarantees 16 units

        std::string log;
        group.program.id = gl::makeProgram(gl::fullscreenVertex(), fusion::buildFusedSource(members), log);
        group.program.built = true;
        if (!group.program.id) {
            // Kept as separate passes. Reported once: the plan is only rebuilt on a change.
            std::fprintf(stderr, "Tessera: fused pass of %d shaders failed to compile, kept separate:\n%s\n",
                         (int)members.size(), log.c_str());
            continue;
        }
        for (size_t i = 0; i + 1 < group.members.size(); ++i) plan.absorbed.insert(group.members[i].node);
        for (const FusedGroup::Member& mem : group.members)
            for (const auto& [input, link] : mem.fused) plan.fusedLinks.insert(link);
        plan.groupOfRoot[root] = plan.groups.size();
        plan.groups.push_back(std::move(group));
    }
    return plan;
}

void Runtime::runFused(const Document& doc, FusedGroup& group, gl::Fbo& target, float time, const Settings& rootInputs) {
    const Model& m = doc.model;
    Program& prog = group.program;
    target.bind();
    glUseProgram(prog.id);
    glUniform1f(prog.loc("TIME"), time);
    glUniform2f(prog.loc("RES"), (float)target.w, (float)target.h);
    int unit = 0;
    int last = (int)group.members.size() - 1;
    for (int i = 0; i <= last; ++i) {
        const FusedGroup::Member& mem = group.members[(size_t)i];
        const ShaderInfo* info = shaderInfo(doc, mem.shader);
        if (!info) continue;
        const Settings& in = i == last ? rootInputs : fusedInputs_[mem.node];
        for (const ParamDecl& d : info->inputs) {
            auto fused = std::find_if(mem.fused.begin(), mem.fused.end(), [&](const auto& f) { return f.first == d.name; });
            if (fused != mem.fused.end()) {
                // The link's "To texture" gain, applied by the sample function.
                const Parameter* gain = m.findParam(fused->second, "gain");
                glUniform1f(prog.loc(fusion::gainName(i, d.name)), gain ? toNumber(toLive(gain->value)) : 1.0f);
                continue;
            }
            auto it = in.find(d.name);
            setInput(prog, fusion::uniformName(i, d.name), d, it == in.end() ? LiveValue{} : it->second, unit, time);
        }
    }
    gl::drawFullscreen();
    glActiveTexture(GL_TEXTURE0);
    ++passes;
    fusedNodes += last;
}

void Runtime::evaluateNode(const Document& doc, const Uid& nodeUid, float time, int w, int h,
                           const std::unordered_map<Uid, const Link*>& incoming, TexRef& result) {
    const Model& m = doc.model;
    const Node* node = m.nodes.find(nodeUid);
    if (!node) return;
    const NodeType* type = m.nodeTypes.find(node->typeUid);
    if (!type) return;

    std::vector<ParamDecl> decls = nodeTypeDecls(doc, type->uid);
    Settings in;
    const Parameter* outParam = nullptr;
    const ParamDecl* outDecl = nullptr;
    for (const ParamDecl& d : decls) {
        const Parameter* p = m.findParam(nodeUid, d.name);
        if (!p) continue;
        if (d.output) {
            outParam = p;
            outDecl = &d;
            continue;
        }
        auto it = incoming.find(p->uid);
        if (it == incoming.end()) {
            live.erase(p->uid);
            in[d.name] = toLive(p->value);
            continue;
        }
        const Link* link = it->second;
        if (activePlan_ && activePlan_->fusedLinks.count(link->uid)) {
            in[d.name] = LiveValue{};   // the fused pass calls the source instead
            continue;
        }
        const Converter* conv = m.converters.find(link->converterUid);
        Settings settings;
        for (const Parameter& s : m.params)
            if (s.ownerUid == link->uid) settings[s.name] = toLive(s.value);
        const LiveValue* src = liveValue(link->sourceParam);
        LiveValue v = convert(conv ? paramTypeFromString(conv->toType) : d.type, settings, src ? *src : LiveValue{}, &d,
                              "l:" + toString(link->uid), w, h);
        live[p->uid] = v;
        in[d.name] = std::move(v);
    }

    auto output = [&](LiveValue v) {
        if (outParam) live[outParam->uid] = std::move(v);
    };

    if (activePlan_) {
        if (activePlan_->absorbed.count(nodeUid)) {
            fusedInputs_[nodeUid] = std::move(in);   // drawn by its group's root
            return;
        }
        auto group = activePlan_->groupOfRoot.find(nodeUid);
        if (group != activePlan_->groupOfRoot.end()) {
            gl::Fbo& target = fbo("n:" + toString(nodeUid), w, h);
            runFused(doc, activePlan_->groups[group->second], target, time, in);
            output(TexRef{target.tex, target.w, target.h});
            return;
        }
    }

    if (type->kind == "shader") {
        gl::Fbo& target = fbo("n:" + toString(nodeUid), w, h);
        runShader(doc, type->backingUid, target, time, [&](const ParamDecl& d) {
            auto it = in.find(d.name);
            return it == in.end() ? LiveValue{} : it->second;
        });
        output(TexRef{target.tex, target.w, target.h});
    } else if (type->kind == "media") {
        if (m.mediaKind(type->backingUid) == Kind::Audio) {
            output(0.0f);   // no audio analyser in the prototype
        } else {
            gl::Fbo& target = fbo("n:" + toString(nodeUid), w, h);
            output(fit(mediaTexture(doc, type->backingUid), target));
        }
    } else if (type->kind == "converter") {
        const Converter* conv = m.converters.find(type->backingUid);
        ParamType to = conv ? paramTypeFromString(conv->toType) : ParamType::Float;
        output(convert(to, in, in["in"], outDecl, "cn:" + toString(nodeUid), w, h));
    } else if (type->label == "LFO") {
        float rate = toNumber(in["rate"]), phase = toNumber(in["phase"]);
        int shape = (int)toNumber(in["shape"]);
        float lo = toNumber(in["min"]), hi = toNumber(in["max"]);
        output(lo + (hi - lo) * lfo(shape, time * rate + phase));
    } else if (type->label == "Value") {
        output(toNumber(in["value"]));
    } else if (type->label == "Color") {
        output(toColor(in["color"]));
    } else if (type->label == "Output") {
        if (!result.tex)
            if (auto t = std::get_if<TexRef>(&in["image"])) result = *t;
    }
}

} // namespace tessera
