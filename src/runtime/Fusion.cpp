#include "runtime/Fusion.h"

#include <cctype>
#include <unordered_set>

namespace tessera::fusion {

namespace {

using Kind = Token::Kind;

bool identStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
bool identChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

// Words a user declaration can never be: keywords, qualifiers and built-in types.
const std::unordered_set<std::string>& reserved() {
    static const std::unordered_set<std::string> words = {
        "attribute", "const", "uniform", "varying", "layout", "centroid", "flat", "smooth", "noperspective",
        "break", "continue", "do", "for", "while", "switch", "case", "default", "if", "else", "in", "out",
        "inout", "true", "false", "invariant", "discard", "return", "struct", "precision", "highp", "mediump",
        "lowp", "void", "bool", "int", "uint", "float", "double", "vec2", "vec3", "vec4", "bvec2", "bvec3",
        "bvec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4", "dvec2", "dvec3", "dvec4", "mat2",
        "mat3", "mat4", "mat2x2", "mat2x3", "mat2x4", "mat3x2", "mat3x3", "mat3x4", "mat4x2", "mat4x3",
        "mat4x4", "sampler1D", "sampler2D", "sampler3D", "samplerCube", "sampler2DArray", "isampler2D",
        "usampler2D", "TIME", "RES"};
    return words;
}

// The body's significant tokens (no space or comment) with what the analysis
// needs about each.
struct Scan {
    std::vector<Token> tokens;
    std::vector<size_t> sig;        // indices of significant tokens
    std::vector<int> braceDepth;    // per significant token, before it
    std::vector<int> parenDepth;
    std::vector<std::string> function;   // enclosing top-level function, "" outside
    std::vector<bool> inLoop;
    bool hasDirective = false;

    const std::string& text(size_t k) const { return tokens[sig[k]].text; }
    Kind kind(size_t k) const { return tokens[sig[k]].kind; }
    bool is(size_t k, const char* s) const { return k < sig.size() && text(k) == s; }

    // Index of the token closing the bracket opened at k, or sig.size().
    size_t matching(size_t k) const {
        const std::string& open = text(k);
        const char* close = open == "(" ? ")" : open == "{" ? "}" : "]";
        int depth = 0;
        for (size_t i = k; i < sig.size(); ++i) {
            if (text(i) == open) ++depth;
            else if (text(i) == close && --depth == 0) return i;
        }
        return sig.size();
    }
};

Scan scan(const std::string& body) {
    Scan s;
    s.tokens = tokenize(body);
    for (size_t i = 0; i < s.tokens.size(); ++i) {
        Kind k = s.tokens[i].kind;
        if (k == Kind::Directive) s.hasDirective = true;
        if (k != Kind::Space && k != Kind::Comment && k != Kind::Directive) s.sig.push_back(i);
    }
    size_t n = s.sig.size();
    s.braceDepth.resize(n);
    s.parenDepth.resize(n);
    s.function.resize(n);
    s.inLoop.assign(n, false);

    int brace = 0, paren = 0;
    std::string pending, current;
    for (size_t k = 0; k < n; ++k) {
        const std::string& t = s.text(k);
        s.braceDepth[k] = brace;
        s.parenDepth[k] = paren;
        if (brace == 0 && paren == 0 && s.kind(k) == Kind::Ident && s.is(k + 1, "(")) pending = t;
        if (t == "{") {
            if (brace == 0) current = pending;
            ++brace;
        } else if (t == "}") {
            brace = brace > 0 ? brace - 1 : 0;
        } else if (t == "(") {
            ++paren;
        } else if (t == ")") {
            paren = paren > 0 ? paren - 1 : 0;
        }
        s.function[k] = brace > 0 || t == "}" ? current : "";
        if (brace == 0 && t == "}") current.clear();
    }

    // Loops: the header and the body of every for, while and do.
    for (size_t k = 0; k < n; ++k) {
        const std::string& t = s.text(k);
        if (t != "for" && t != "while" && t != "do") continue;
        size_t body = k + 1;
        if (t != "do") {
            if (!s.is(body, "(")) continue;
            body = s.matching(body) + 1;
        }
        size_t end = body;
        if (s.is(body, "{")) {
            end = s.matching(body);
        } else {
            while (end < n && !(s.text(end) == ";" && s.parenDepth[end] == s.parenDepth[k])) ++end;
        }
        for (size_t i = k; i <= end && i < n; ++i) s.inLoop[i] = true;
    }
    return s;
}

// Names declared at the top level of a body: functions, globals, structs.
std::unordered_set<std::string> topLevelNames(const Scan& s) {
    std::unordered_set<std::string> names;
    for (size_t k = 1; k < s.sig.size(); ++k) {
        if (s.kind(k) != Kind::Ident || s.braceDepth[k] != 0 || s.parenDepth[k] != 0) continue;
        if (reserved().count(s.text(k))) continue;
        const std::string& prev = s.text(k - 1);
        bool afterType = s.kind(k - 1) == Kind::Ident || prev == ",";
        if (prev == "struct" ||
            (afterType && (s.is(k + 1, "(") || s.is(k + 1, "=") || s.is(k + 1, ";") || s.is(k + 1, ",") || s.is(k + 1, "["))))
            names.insert(s.text(k));
    }
    return names;
}

bool afterDot(const Scan& s, size_t k) { return k > 0 && s.text(k - 1) == "."; }

// `texture ( input , ...)` starting at the `texture` token k.
bool isSampleCall(const Scan& s, size_t k, const std::string& input) {
    return s.text(k) == "texture" && s.is(k + 1, "(") && s.is(k + 2, input.c_str()) && s.is(k + 3, ",");
}

} // namespace

std::vector<Token> tokenize(const std::string& src) {
    std::vector<Token> out;
    size_t i = 0, n = src.size();
    bool lineStart = true;
    while (i < n) {
        size_t start = i;
        char c = src[i];
        Kind kind;
        if (std::isspace((unsigned char)c)) {
            while (i < n && std::isspace((unsigned char)src[i])) {
                if (src[i] == '\n') lineStart = true;
                ++i;
            }
            out.push_back({Kind::Space, src.substr(start, i - start)});
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') ++i;
            kind = Kind::Comment;
        } else if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            size_t end = src.find("*/", i + 2);
            i = end == std::string::npos ? n : end + 2;
            kind = Kind::Comment;
        } else if (c == '#' && lineStart) {
            while (i < n && src[i] != '\n') i += src[i] == '\\' && i + 1 < n ? 2 : 1;
            kind = Kind::Directive;
        } else if (identStart(c)) {
            while (i < n && identChar(src[i])) ++i;
            kind = Kind::Ident;
        } else if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < n && std::isdigit((unsigned char)src[i + 1]))) {
            while (i < n) {
                char d = src[i];
                bool sign = (d == '+' || d == '-') && (src[i - 1] == 'e' || src[i - 1] == 'E') &&
                            !(src[start] == '0' && start + 1 < n && (src[start + 1] == 'x' || src[start + 1] == 'X'));
                if (!(identChar(d) || d == '.' || sign)) break;
                ++i;
            }
            kind = Kind::Number;
        } else {
            ++i;
            kind = Kind::Punct;
        }
        lineStart = false;
        out.push_back({kind, src.substr(start, i - start)});
    }
    return out;
}

bool canInlineInput(const std::string& body, const std::string& input) {
    Scan s = scan(body);
    if (s.hasDirective) return false;
    int samples = 0;
    for (size_t k = 0; k < s.sig.size(); ++k) {
        if (s.kind(k) != Kind::Ident || afterDot(s, k)) continue;
        if (s.text(k) == input) {
            // Every use must be the sampler argument of a call found below.
            if (!(k >= 2 && isSampleCall(s, k - 2, input) && !afterDot(s, k - 2))) return false;
            continue;
        }
        if (!isSampleCall(s, k, input) || afterDot(s, k)) continue;
        if (s.function[k] != "render" || s.inLoop[k]) return false;
        // Exactly two arguments: texture(input, uv), no bias.
        size_t close = s.matching(k + 1);
        if (close == s.sig.size()) return false;
        int commas = 0;
        for (size_t i = k + 2; i < close; ++i)
            if (s.text(i) == "," && s.parenDepth[i] == s.parenDepth[k] + 1) ++commas;
        if (commas != 1 || ++samples > kMaxSamples) return false;
    }
    return samples > 0;
}

bool canInlineSource(const std::string& body) {
    Scan s = scan(body);
    if (s.hasDirective) return false;
    for (size_t k = 0; k < s.sig.size(); ++k) {
        const std::string& t = s.text(k);
        if (t == "vUv" || t == "gl_FragCoord" || t == "tessera_FragColor" || t == "discard") return false;
    }
    return true;
}

std::string uniformName(int member, const std::string& input) { return "n" + std::to_string(member) + "_" + input; }
std::string gainName(int member, const std::string& input) { return "g" + std::to_string(member) + "_" + input; }

static std::string sampleName(int member, const std::string& input) { return "s" + std::to_string(member) + "_" + input; }

std::string buildFusedSource(const std::vector<Member>& members) {
    std::string out = "#version 330 core\nin vec2 vUv;\nout vec4 tessera_FragColor;\n"
                      "uniform float TIME;\nuniform vec2 RES;\n";
    out += shaderStdlib();

    for (int i = 0; i < (int)members.size(); ++i) {
        const Member& mem = members[(size_t)i];
        const ShaderInfo& info = *mem.info;
        std::string prefix = "n" + std::to_string(i) + "_";
        auto fusedSource = [&](const std::string& name) -> int {
            for (const auto& [input, source] : mem.fused)
                if (input == name) return source;
            return -1;
        };

        // Uniforms, then a sample function per fused input. The sample
        // reproduces what reading the upstream FBO gave: coordinates clamped
        // to the edge texels, the RGBA8 target's 0..1 range, and the link's
        // gain (its "To texture" converter).
        out += "\n";
        for (const ParamDecl& d : info.inputs) {
            if (fusedSource(d.name) >= 0) {
                out += "uniform float " + gainName(i, d.name) + ";\n";
                continue;
            }
            std::string u = moduleFor(d.type).glslUniform(uniformName(i, d.name));
            if (!u.empty()) out += u + "\n";
        }
        for (const auto& [input, source] : mem.fused)
            out += "vec4 " + sampleName(i, input) + "(vec2 p){ vec2 e = 0.5 / RES; return clamp(clamp(n" +
                   std::to_string(source) + "_render(clamp(p, e, 1.0 - e)), 0.0, 1.0) * " + gainName(i, input) +
                   ", 0.0, 1.0); }\n";

        // The body: prefix its own names and its inputs, turn samples of fused
        // inputs into calls. Line breaks are kept, so #line stays right.
        Scan s = scan(info.body);
        std::unordered_set<std::string> rename = topLevelNames(s);
        rename.insert("render");
        for (const ParamDecl& d : info.inputs) {
            rename.insert(d.name);
            if (d.type == ParamType::ColorList) rename.insert(d.name + "_count");
        }
        std::vector<std::string> texts(s.tokens.size());
        for (size_t t = 0; t < s.tokens.size(); ++t) texts[t] = s.tokens[t].text;
        for (size_t k = 0; k < s.sig.size(); ++k) {
            if (s.kind(k) != Kind::Ident || afterDot(s, k)) continue;
            bool replaced = false;
            for (const auto& [input, source] : mem.fused) {
                if (isSampleCall(s, k, input)) {
                    texts[s.sig[k]] = sampleName(i, input);   // texture → s<i>_<input>
                    texts[s.sig[k + 2]].clear();              // the sampler
                    texts[s.sig[k + 3]].clear();              // its comma
                    k += 3;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && rename.count(s.text(k))) texts[s.sig[k]] = prefix + s.text(k);
        }
        out += "#line " + std::to_string(info.bodyLine) + " " + std::to_string(i + 1) + "\n";
        for (const std::string& t : texts) out += t;
        out += "\n";
    }
    out += "#line 1 0\nvoid main(){ tessera_FragColor = n" + std::to_string((int)members.size() - 1) + "_render(vUv); }\n";
    return out;
}

} // namespace tessera::fusion
