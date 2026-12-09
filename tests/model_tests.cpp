// Tests for the data model and its operations. Pure model code: no window,
// no OpenGL context.

#include "editor/History.h"
#include "editor/ProjectIO.h"
#include "model/Builtins.h"
#include "model/Declarations.h"
#include "model/Operations.h"
#include "model/Serialize.h"
#include "model/ShaderFormat.h"
#include "runtime/Fusion.h"
#include "runtime/Playback.h"
#include "runtime/Runtime.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <variant>
#include <vector>

using namespace tessera;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        ++g_checks;                                                                  \
        if (!(cond)) {                                                               \
            ++g_failures;                                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                            \
    } while (0)

static Uid builtinType(const char* label) { return nameUid(std::string("nodetype:builtin:") + label); }
static Uid shaderType(const char* file) { return nameUid(std::string("nodetype:tessera://shaders/") + file); }
static Uid builtinShader(const char* file) { return nameUid(std::string("shader:tessera://shaders/") + file); }
static Uid param(const Document& d, const Uid& owner, const char* name) { return d.model.findParam(owner, name)->uid; }

static void testBuiltins() {
    Document d = ops::newProject("t");
    CHECK(d.model.shaders.size() == builtinShaders().size());
    CHECK(d.model.converters.size() == convertibleTypes().size());
    for (const Shader& s : d.model.shaders) {
        const ShaderInfo* info = shaderInfo(d, s.uid);
        CHECK(info && info->ok);
        CHECK(s.folderUid.is_nil());
    }
    CHECK(isFilterShader(d, builtinShader("hue-shift.tsh")));
    CHECK(!isFilterShader(d, builtinShader("plasma.tsh")));
    CHECK(shaderInfo(d, builtinShader("mix.tsh"))->role == ShaderRole::Mixer);
    // ensureBuiltins is idempotent
    size_t before = d.model.nodeTypes.size();
    ensureBuiltins(d.model);
    CHECK(d.model.nodeTypes.size() == before);
}

static void testShaderFormat() {
    ShaderInfo ok = parseTsh(newShaderTemplate());
    CHECK(ok.ok);
    CHECK(ok.inputs.size() == 2);
    CHECK(ok.bodyLine == 7);
    CHECK(buildFragmentSource(ok).find("#line 7") != std::string::npos);
    ShaderInfo bad = parseTsh("/* @tessera { \"label\": \"x\", } */ vec4 render(vec2 uv){ return vec4(1); }");
    CHECK(!bad.ok && bad.error.find("line 1") == 0);
    ShaderInfo badName = parseTsh("/* @tessera {\"inputs\":[{\"name\":\"1x\",\"type\":\"float\"}]} */ vec4 render(vec2 uv){return vec4(0);}");
    CHECK(!badName.ok);
    ShaderInfo choice = parseTsh(R"(/* @tessera {"inputs":[{"name":"m","type":"choice","options":["a","b"],"default":"b"}]} */
vec4 render(vec2 uv){ return vec4(0); })");
    CHECK(choice.ok && std::get<int>(choice.inputs[0].def) == 1);
}

static void testLinking() {
    Document d = ops::newProject("t");
    Uid g = ops::addGraph(d, "g");
    Uid plasma = ops::addNode(d, g, shaderType("plasma.tsh"));
    Uid kaleido = ops::addNode(d, g, shaderType("kaleidoscope.tsh"));
    Uid lfo = ops::addNode(d, g, builtinType("LFO"));
    CHECK(d.model.findParam(plasma, "out") && d.model.findParam(kaleido, "segments"));

    // Every link runs through the converter for the input's type.
    Uid l1 = ops::link(d, param(d, plasma, "out"), param(d, kaleido, "image"));
    CHECK(!l1.is_nil());
    CHECK(d.model.converters.find(d.model.links.find(l1)->converterUid)->toType == "texture");
    // Parameters may be passed input first.
    Uid l2 = ops::link(d, param(d, kaleido, "segments"), param(d, lfo, "value"));
    CHECK(!l2.is_nil());
    const Link* link2 = d.model.links.find(l2);
    CHECK(link2->sourceParam == param(d, lfo, "value"));
    // To float settings are Parameters owned by the Link, with outMin/outMax from the target range.
    const Parameter* outMax = d.model.findParam(l2, "outMax");
    CHECK(outMax && valueAsFloat(outMax->value) == 16.0f);

    // Loops are refused.
    std::string why;
    CHECK(ops::link(d, param(d, kaleido, "out"), param(d, plasma, "speed"), &why).is_nil());
    CHECK(why.find("loop") != std::string::npos);
    // Same node, output → output, labels…
    CHECK(!ops::canLink(d, param(d, plasma, "out"), param(d, plasma, "speed")));
    CHECK(!ops::canLink(d, param(d, plasma, "out"), param(d, lfo, "value")));

    // One link per input: linking again replaces it.
    Uid noise = ops::addNode(d, g, shaderType("noise.tsh"));
    Uid l3 = ops::link(d, param(d, noise, "out"), param(d, kaleido, "image"));
    CHECK(!l3.is_nil() && !d.model.links.contains(l1));
    CHECK(d.model.findParam(l1, "gain") == nullptr);   // the old link's settings are gone

    // `any` input on a converter node uses the converter of the source's type.
    Uid toColor = ops::addNode(d, g, nameUid("nodetype:converter:color"));
    Uid l4 = ops::link(d, param(d, lfo, "value"), param(d, toColor, "in"));
    CHECK(d.model.converters.find(d.model.links.find(l4)->converterUid)->toType == "float");

    // Links across graphs are refused.
    Uid g2 = ops::addGraph(d, "g2");
    Uid other = ops::addNode(d, g2, shaderType("pixelate.tsh"));
    CHECK(!ops::canLink(d, param(d, noise, "out"), param(d, other, "image")));
}

static void testDeleteCascade() {
    Document d = ops::newProject("t");
    Uid g = ops::addGraph(d, "g");
    Uid a = ops::addNode(d, g, shaderType("plasma.tsh"));
    Uid b = ops::addNode(d, g, shaderType("hue-shift.tsh"));
    Uid l = ops::link(d, param(d, a, "out"), param(d, b, "image"));
    Uid track = d.model.tracksBottomToTop(d.model.project()->timelineUid).front()->uid;
    Uid clip = ops::addClip(d, track, g, 0, 4);
    Uid fx = ops::addEffect(d, clip, builtinShader("pixelate.tsh"));
    CHECK(!fx.is_nil() && d.model.findParam(fx, "size"));
    CHECK(ops::addEffect(d, clip, builtinShader("plasma.tsh")).is_nil());   // not a filter

    CHECK(ops::deleteEntity(d, a));
    CHECK(!d.model.links.contains(l));
    CHECK(d.model.findParam(l, "gain") == nullptr);
    for (const Parameter& p : d.model.params) CHECK(p.ownerUid != a);

    CHECK(ops::deleteEntity(d, g));   // graph → nodes, clips, effects
    CHECK(!d.model.clips.contains(clip) && !d.model.effects.contains(fx));
    CHECK(d.model.nodes.size() == 0);

    // Built-ins are read-only, the root folder stays.
    CHECK(!ops::deleteEntity(d, builtinShader("plasma.tsh")));
    CHECK(!ops::deleteEntity(d, d.model.project()->rootFolderUid));

    // Every remaining reference resolves.
    Model::forEachTable(d.model, [&](Kind, const char*, const auto& table) {
        for (const auto& r : table)
            for (const Reference& ref : referencesFrom(d.model, r.uid)) CHECK(d.model.kindOf(ref.target) != Kind::None);
    });
}

static void testShaderRecompile() {
    Document d = ops::newProject("t");
    Uid shader = ops::newShader(d, {});
    Uid type = d.model.nodeTypeFor(shader);
    Uid g = ops::addGraph(d, "g");
    Uid node = ops::addNode(d, g, type);
    Parameter* speed = d.model.findParam(node, "speed");
    CHECK(speed != nullptr);
    speed->value = 3.0f;
    Uid lfo = ops::addNode(d, g, builtinType("LFO"));
    ops::link(d, param(d, lfo, "value"), param(d, node, "speed"));

    // Rename the label, drop `tint`, add `size`: values are kept, links too.
    std::string src = R"(/* @tessera {"label":"Waves","category":"Generator","inputs":[
      {"name":"speed","type":"float","default":0.5,"min":0,"max":4},
      {"name":"size","type":"float","default":2}]} */
vec4 render(vec2 uv){ return vec4(uv * size * speed, 0.0, 1.0); })";
    CHECK(ops::setShaderSource(d, shader, src));
    CHECK(d.model.shaders.find(shader)->label == "Waves");
    CHECK(d.model.nodeTypes.find(type)->label == "Waves");
    CHECK(valueAsFloat(d.model.findParam(node, "speed")->value) == 3.0f);
    CHECK(d.model.findParam(node, "tint") == nullptr);
    CHECK(d.model.findParam(node, "size") != nullptr);
    CHECK(d.model.linkInto(param(d, node, "speed")) != nullptr);

    // A broken header keeps the previous parameters and reports a line.
    std::string error;
    CHECK(!ops::setShaderSource(d, shader, "/* @tessera {oops} */", &error));
    CHECK(error.find("line") != std::string::npos);
    CHECK(d.model.findParam(node, "size") != nullptr);

    // Built-ins can't be edited in place.
    CHECK(!ops::setShaderSource(d, builtinShader("plasma.tsh"), src));
}

static void testJsonRoundTrip() {
    EditorState ed;
    Document d = makeDemoProject(ed);
    json j = modelToJson(d.model);
    Model back;
    std::string error;
    CHECK(modelFromJson(j, back, error));
    CHECK(modelToJson(back) == j);
    CHECK(back.params.size() == d.model.params.size());
    // Parameter values come back with their types.
    for (const Parameter& p : d.model.params) {
        const Parameter* q = back.params.find(p.uid);
        CHECK(q && q->value.index() == p.value.index());
    }
}

static void testSaveLoad() {
    EditorState ed;
    Document d = makeDemoProject(ed);
    Uid shader = ops::newShader(d, {});
    auto dir = std::filesystem::temp_directory_path() / ("tessera-test-" + shortUid(newUid()));
    std::string error;
    CHECK(saveProject(d, ed, dir.string(), error));
    Document loaded;
    EditorState led;
    CHECK(loadProject(dir.string(), loaded, led, error));
    CHECK(error.empty());
    CHECK(modelToJson(loaded.model) == modelToJson(d.model));
    CHECK(loaded.files.size() == d.files.size());
    CHECK(*loaded.files.at(d.model.shaders.find(shader)->path) == *d.files.at(d.model.shaders.find(shader)->path));
    CHECK(led.nodePositions.size() == ed.nodePositions.size());
    std::filesystem::remove_all(dir);
}

static void testHistory() {
    EditorState ed;
    Document d = ops::newProject("t");
    History h;
    h.reset(d, ed);
    Uid g = ops::addGraph(d, "g");
    ed.nodePositions[newUid()] = {1, 2};
    h.commit(d, ed, "Add graph");
    CHECK(h.dirty());
    CHECK(h.undo(d, ed));
    CHECK(!d.model.graphs.contains(g));
    CHECK(ed.nodePositions.empty());
    CHECK(h.redo(d, ed));
    CHECK(d.model.graphs.contains(g));
    CHECK(!h.canRedo());
}

static void testTimelineOps() {
    Document d = ops::newProject("t");
    Uid main = d.model.project()->timelineUid;
    Uid track = ops::addTrack(d, main);
    CHECK(d.model.tracks.find(track)->order == 2);
    Uid fxClip = ops::addClip(d, track, builtinShader("kaleidoscope.tsh"), 1, 2);
    CHECK(!fxClip.is_nil());
    CHECK(d.model.findParam(fxClip, "segments") != nullptr);   // effect clip settings
    CHECK(d.model.findParam(fxClip, "image") == nullptr);
    Uid generator = ops::addClip(d, track, builtinShader("noise.tsh"), 1, 2);   // generator clips render as content
    CHECK(!generator.is_nil() && d.model.findParam(generator, "scale") != nullptr);
    CHECK(ops::addClip(d, track, builtinShader("mix.tsh"), 1, 2).is_nil());       // mixers are not clip sources
    Uid cue = ops::addMarker(d, main, 3, Kind::CuePoint, "Drop");
    CHECK(d.model.markerKind(cue) == Kind::CuePoint);
    CHECK(d.model.displayName(cue) == "Drop");
    Uid clip = ops::addClip(d, track, ops::addGraph(d, "g"), 0, 4);
    Uid e1 = ops::addEffect(d, clip, builtinShader("pixelate.tsh"));
    Uid e2 = ops::addEffect(d, clip, builtinShader("hue-shift.tsh"));
    ops::moveEffect(d, e2, -1);
    CHECK(d.model.effects.find(e2)->order == 0 && d.model.effects.find(e1)->order == 1);
}

static void testPlayback() {
    Document d = ops::newProject("t");
    EditorState ed;
    Playback pb;
    Runtime rt;   // never initialised: no live values, so cues read stored values

    // Hold points pause playback for their duration, then playback continues.
    Uid main = d.model.project()->timelineUid;
    ed.activeTimeline = main;
    Uid hold = ops::addMarker(d, main, 1.0f, Kind::HoldPoint);
    d.model.holdPoints.find(hold)->duration = 0.5f;
    pb.play(ed);
    for (int i = 0; i < 9; ++i) pb.update(d, ed, 0.125f);   // 1.125 s of frames
    CHECK(ed.playState == PlayState::Holding && ed.playhead == 1.0f);
    for (int i = 0; i < 5; ++i) pb.update(d, ed, 0.125f);
    CHECK(ed.playState == PlayState::Playing && ed.playhead > 1.0f);

    // Loops jump back to their start when loop playback is on.
    ops::addLoop(d, main, 2.0f, 3.0f);
    ed.loopEnabled = true;
    ed.playhead = 2.9f;
    pb.update(d, ed, 0.2f);
    CHECK(std::fabs(ed.playhead - 2.1f) < 1e-4f);

    // Cue points fire on a rising value, even while paused.
    pb.pause(ed);
    Uid g = ops::addGraph(d, "g");
    Uid value = ops::addNode(d, g, builtinType("Value"));
    Uid cue = ops::addMarker(d, main, 7.0f, Kind::CuePoint);
    d.model.cuePoints.find(cue)->parameterUid = param(d, value, "value");
    d.model.cuePoints.find(cue)->condition = 0.5f;
    d.model.findParam(value, "value")->value = 0.2f;
    CHECK(pb.cueCheck(d, ed, rt).is_nil());   // first sample never fires
    d.model.findParam(value, "value")->value = 0.8f;
    CHECK(pb.cueCheck(d, ed, rt) == cue);
    CHECK(ed.playhead == 7.0f);
    CHECK(pb.cueCheck(d, ed, rt).is_nil());   // stays above: no retrigger
}

static void testTimelines() {
    Document d = ops::newProject("t");
    Uid main = d.model.project()->timelineUid;
    Uid encore = ops::addTimeline(d, "Encore");
    CHECK(d.model.displayName(encore) == "Encore");
    CHECK(d.model.tracksBottomToTop(encore).size() == 2);
    Uid track = d.model.tracksBottomToTop(encore)[0]->uid;
    ops::addClip(d, track, ops::addGraph(d, "g"), 2, 5);
    ops::addMarker(d, encore, 9, Kind::HoldPoint);
    Uid loop = ops::addLoop(d, encore, 0, 4);
    CHECK(d.model.timelineEnd(encore) == 9.0f);
    CHECK(d.model.timelineEnd(main) == 0.0f);
    CHECK(d.model.loopOf(encore) && d.model.loopOf(encore)->uid == loop);
    CHECK(d.model.loopOf(main) == nullptr);

    // Steps and marker jumps stay on the active timeline.
    EditorState ed;
    Playback pb;
    ed.activeTimeline = encore;
    pb.jumpToMarker(d, ed, 1);
    CHECK(ed.playhead == 9.0f);
    pb.step(ed, -60);
    CHECK(std::fabs(ed.playhead - 8.0f) < 1e-4f);

    CHECK(!ops::deleteEntity(d, main));   // the main timeline stays
    CHECK(ops::deleteEntity(d, encore));
    CHECK(d.model.tracksBottomToTop(encore).empty() && !d.model.loops.contains(loop));
    for (const Marker& mk : d.model.markers) CHECK(mk.timelineUid != encore);
}

static void testTimeAndTransitions() {
    // `time` inputs: a float uniform that is not stored, linkable through To float.
    ShaderInfo info = parseTsh(R"(/* @tessera {"inputs": [{"name": "t", "type": "time"}]} */
vec4 render(vec2 uv){ return vec4(fract(t)); })");
    CHECK(info.ok && info.inputs.size() == 1 && info.inputs[0].type == ParamType::Time && info.inputs[0].linkable);
    CHECK(std::holds_alternative<std::monostate>(info.inputs[0].def));
    CHECK(buildFragmentSource(info).find("uniform float t;") != std::string::npos);

    Document d = ops::newProject("t");
    Uid g = ops::addGraph(d, "g");
    Uid shake = ops::addNode(d, g, shaderType("distortion/shake.tsh"));
    Uid lfo = ops::addNode(d, g, builtinType("LFO"));
    const Parameter* time = d.model.findParam(shake, "time");
    CHECK(time && time->paramType() == ParamType::Time && std::holds_alternative<std::monostate>(time->value));
    Uid l = ops::link(d, param(d, lfo, "value"), param(d, shake, "time"));
    CHECK(!l.is_nil() && d.model.converters.find(d.model.links.find(l)->converterUid)->toType == "float");

    // Transitions: textures `from` and `to` plus a float `progress`.
    ShaderInfo t = parseTsh(R"(/* @tessera {"inputs": [{"name": "from", "type": "texture"}, {"name": "to", "type": "texture"},
  {"name": "progress", "type": "float"}]} */
vec4 render(vec2 uv){ return mix(texture(from, uv), texture(to, uv), progress); })");
    CHECK(t.ok && t.role == ShaderRole::Transition && t.category == "Transition");
    ShaderInfo noProgress = parseTsh(R"(/* @tessera {"inputs": [{"name": "from", "type": "texture"}, {"name": "to", "type": "texture"}]} */
vec4 render(vec2 uv){ return texture(from, uv); })");
    CHECK(noProgress.ok && noProgress.role == ShaderRole::Mixer);

    Uid fade = builtinShader("transition/fade.tsh");
    CHECK(isTransitionShader(d, fade) && !isFilterShader(d, fade));
    CHECK(shaderSettingDecls(d, fade).empty());   // progress follows the clip
    Uid track = ops::addTrack(d, d.model.project()->timelineUid);
    Uid clip = ops::addClip(d, track, fade, 3, 1);
    CHECK(!clip.is_nil() && d.model.findParam(clip, "progress") == nullptr && d.model.findParam(clip, "from") == nullptr);
    Uid fadeNode = ops::addNode(d, g, shaderType("transition/fade.tsh"));
    CHECK(d.model.findParam(fadeNode, "progress") && d.model.findParam(fadeNode, "progress")->linkable);
}

// Pass fusion's GLSL rewriting (the GL side needs a context, so it is not tested here).
static void testFusion() {
    using namespace fusion;
    Document d = ops::newProject("t");
    auto body = [&](const char* file) { return shaderInfo(d, builtinShader(file))->body; };
    auto has = [](const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; };

    // Tokens join back to the source.
    std::string joined;
    for (const Token& t : tokenize(body("tessellate.tsh"))) joined += t.text;
    CHECK(joined == body("tessellate.tsh"));

    // Every built-in sampler can become a call, every built-in can be called.
    CHECK(canInlineInput(body("hue-shift.tsh"), "image"));
    CHECK(canInlineInput(body("kaleidoscope.tsh"), "image"));
    CHECK(canInlineInput(body("pixelate.tsh"), "image"));
    CHECK(canInlineInput(body("tessellate.tsh"), "image"));
    CHECK(canInlineInput(body("mix.tsh"), "a") && canInlineInput(body("mix.tsh"), "b"));
    for (const char* f : {"noise.tsh", "gradient.tsh", "shapes.tsh", "plasma.tsh", "hue-shift.tsh", "mix.tsh"})
        CHECK(canInlineSource(body(f)));

    // What stays a separate pass.
    const char* render = "vec4 render(vec2 uv){ %s }";
    auto in = [&](const char* code) {
        char buf[512];
        std::snprintf(buf, sizeof buf, render, code);
        return std::string(buf);
    };
    CHECK(!canInlineInput(in("vec4 c = vec4(0); for (int i = 0; i < 4; i++) c += texture(image, uv); return c;"), "image"));
    CHECK(!canInlineInput(in("return texture(image, uv) + texture(image, uv * 0.5);"), "image"));   // two samples
    CHECK(!canInlineInput(in("return texture(image, uv / vec2(textureSize(image, 0)));"), "image"));
    CHECK(!canInlineInput(in("return texture(image, uv, 2.0);"), "image"));                       // bias
    CHECK(!canInlineInput(in("return texelFetch(image, ivec2(0), 0);"), "image"));
    CHECK(!canInlineInput("vec4 at(vec2 p){ return texture(image, p); }\n" + in("return at(uv);"), "image"));
    CHECK(!canInlineInput("#define K 2.0\n" + in("return texture(image, uv) * K;"), "image"));
    CHECK(!canInlineInput(in("return vec4(1);"), "image"));                                        // unused
    CHECK(canInlineInput(in("return texture( image , vec2(uv.x, fract(uv.y * 2.0)) );"), "image"));
    CHECK(!canInlineSource(in("return vec4(vUv, 0, 1);")));
    CHECK(!canInlineSource(in("if (uv.x > 0.5) discard; return vec4(1);")));

    // Plasma → Hue shift in one shader.
    const ShaderInfo* plasma = shaderInfo(d, builtinShader("plasma.tsh"));
    const ShaderInfo* hue = shaderInfo(d, builtinShader("hue-shift.tsh"));
    std::string src = buildFusedSource({{plasma, {}}, {hue, {{"image", 0}}}});
    CHECK(has(src, "vec4 n0_render(vec2 uv)") && has(src, "vec4 n1_render(vec2 uv)"));
    CHECK(has(src, "uniform float n0_speed;") && has(src, "uniform float n1_hue;"));
    CHECK(has(src, "uniform float g1_image;") && !has(src, "sampler2D"));
    CHECK(has(src, "vec4 c = s1_image( uv);") && !has(src, "texture(image"));
    CHECK(has(src, "fract(hsv.x + n1_hue)") && has(src, "rgb2hsv(c.a"));   // stdlib names stay
    CHECK(has(src, "#line " + std::to_string(hue->bodyLine) + " 2\n"));
    CHECK(has(src, "tessera_FragColor = n1_render(vUv);"));
    CHECK(src.find("float hash21") == src.rfind("float hash21"));   // the stdlib once

    // Mix of two shaders: two calls, colour lists keep their _count.
    const ShaderInfo* gradient = shaderInfo(d, builtinShader("gradient.tsh"));
    const ShaderInfo* mix = shaderInfo(d, builtinShader("mix.tsh"));
    src = buildFusedSource({{gradient, {}}, {plasma, {}}, {mix, {{"a", 0}, {"b", 1}}}});
    CHECK(has(src, "vec4 A = s2_a( uv), B = s2_b( uv);"));
    CHECK(has(src, "n0_render(clamp(p, e, 1.0 - e))") && has(src, "n1_render(clamp(p, e, 1.0 - e))"));
    CHECK(has(src, "uniform vec3 n0_colors[4];") && has(src, "max(n0_colors_count, 1)"));
    CHECK(has(src, "if (n2_mode == 0)"));

    // The same helper in two shaders does not collide; members and swizzles are left alone.
    ShaderInfo a = parseTsh(R"(/* @tessera { "inputs": [{"name": "k", "type": "float"}] } */
const float SCALE = 2.0;
float wave(float x){ return sin(x * SCALE * k); }
vec4 render(vec2 uv){ return vec4(wave(uv.x)); })");
    ShaderInfo b = parseTsh(R"(/* @tessera { "inputs": [{"name": "image", "type": "texture"}] } */
float wave(float x){ return cos(x); }
vec4 render(vec2 uv){ vec4 c = texture(image, uv); return c.wave * wave(c.x); })");
    CHECK(a.ok && b.ok);
    src = buildFusedSource({{&a, {}}, {&b, {{"image", 0}}}});
    CHECK(has(src, "const float n0_SCALE = 2.0;") && has(src, "sin(x * n0_SCALE * n0_k)"));
    CHECK(has(src, "float n0_wave(float x)") && has(src, "float n1_wave(float x)"));
    CHECK(has(src, "c.wave * n1_wave(c.x)") && has(src, "uv.x"));
}

int main() {
    struct Test {
        const char* name;
        void (*fn)();
    };
    const Test tests[] = {
        {"builtins", testBuiltins},         {"shader format", testShaderFormat}, {"linking", testLinking},
        {"delete cascade", testDeleteCascade}, {"shader recompile", testShaderRecompile},
        {"json round trip", testJsonRoundTrip}, {"save and load", testSaveLoad}, {"history", testHistory},
        {"timeline ops", testTimelineOps}, {"playback", testPlayback},
        {"timelines", testTimelines}, {"time and transitions", testTimeAndTransitions}, {"fusion", testFusion},
    };
    for (const Test& t : tests) {
        int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
