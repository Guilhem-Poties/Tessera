#pragma once

// Pass fusion: an optimisation of the graph runtime, invisible to the model.
//
// A shader node renders `vec4 render(vec2 uv)` into its own FBO, and the next
// shader samples that FBO with `texture(image, p)`. Since `render` is a pure
// function of `uv`, the sample can be replaced by a call `render(p)` of the
// upstream shader, and both nodes then run in one pass.
//
// This file only rewrites GLSL (no OpenGL): it decides whether a body can be
// fused and builds the fused fragment shader. The runtime decides which nodes
// to fuse (GraphEvaluator.cpp) and compiles the result.

#include "model/ShaderFormat.h"

#include <string>
#include <vector>

namespace tessera::fusion {

struct Token {
    enum class Kind { Ident, Number, Punct, Space, Comment, Directive };
    Kind kind;
    std::string text;
};

// Splits GLSL into tokens. Joining the texts gives the input back unchanged.
std::vector<Token> tokenize(const std::string& glsl);

// Upstream samples a consumer may take per pixel. Each sample recomputes the
// upstream shader, so with one sample a fused chain never costs more ALU than
// the separate passes did, and it saves a texture write and read per node.
constexpr int kMaxSamples = 1;

// Can `input` (a texture input of the shader) be replaced by a function call?
// True when every use of it is `texture(input, <uv>)` with two arguments,
// inside `render`, outside loops, at most kMaxSamples times, and the body has
// no preprocessor directive.
bool canInlineInput(const std::string& body, const std::string& input);

// Can the shader itself be inlined into another one? Its result must depend
// only on the `uv` it is called with: no vUv, gl_FragCoord or discard, and no
// preprocessor directive.
bool canInlineSource(const std::string& body);

// One shader in a fused pass.
struct Member {
    const ShaderInfo* info = nullptr;
    // Texture inputs replaced by a call to another member's render, with that
    // member's index (always lower: members are in dependency order).
    std::vector<std::pair<std::string, int>> fused;
};

// Names used in the fused source, so that the runtime can set the uniforms.
std::string uniformName(int member, const std::string& input);   // a member's input
std::string gainName(int member, const std::string& input);      // the gain of a fused link

// The fused fragment shader. Members are in dependency order and the last one
// is the root: its result is the pass output. Each member's identifiers are
// prefixed, its fused texture inputs become calls, and its body keeps its
// .tsh line numbers (#line <line> <member + 1>).
std::string buildFusedSource(const std::vector<Member>& members);

} // namespace tessera::fusion
