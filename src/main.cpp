// Tessera — node-based VJing interface.
//
//   tessera [--open <project dir or project.tessera>] [--time <seconds>] [--play]
//           [--screenshot <file.png> [--frames <n>]] [--size <w>x<h>] [--no-fuse]
//
// Shader tools (no UI; on a headless machine run them under xvfb-run):
//   tessera --check-shaders [<path filter> | <file.tsh or folder on disk>]
//       Parses and compiles every built-in shader whose tessera:// path
//       contains the filter, or the .tsh files at a path on disk (so a new
//       shader can be checked without rebuilding). Prints one line per
//       shader; exits 1 on any error.
//   tessera --render-shader <tessera://shaders/....tsh | file.tsh> <out.png>
//           [--time <s>] [--progress <0..1>] [--size <w>x<h>]
//       Renders one shader with its default values. Texture inputs get the
//       test card (a transition's `to` gets the checker), `time` inputs get
//       --time and a transition's `progress` gets --progress (default 0.5).

#include "model/Builtins.h"
#include "model/Declarations.h"
#include "runtime/Runtime.h"
#include "ui/App.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string open;
    std::string screenshot;
    int frames = 30;
    int width = 1600, height = 900;
    float time = -1;
    bool play = false;
    bool fuse = true;
    bool checkShaders = false;
    std::string checkFilter;
    std::string renderShader, renderOut;
    float progress = 0.5f;
};

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--open") o.open = next();
        else if (a == "--screenshot") o.screenshot = next();
        else if (a == "--frames") o.frames = std::atoi(next().c_str());
        else if (a == "--time") o.time = (float)std::atof(next().c_str());
        else if (a == "--play") o.play = true;
        else if (a == "--no-fuse") o.fuse = false;
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &o.width, &o.height);
        else if (a == "--progress") o.progress = (float)std::atof(next().c_str());
        else if (a == "--check-shaders") {
            o.checkShaders = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') o.checkFilter = argv[++i];
        } else if (a == "--render-shader") {
            o.renderShader = next();
            o.renderOut = next();
        }
    }
    return o;
}

void saveScreenshot(GLFWwindow* win, const std::string& path) {
    int w, h;
    glfwGetFramebufferSize(win, &w, &h);
    std::vector<unsigned char> px((size_t)w * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    stbi_flip_vertically_on_write(1);
    if (stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4)) std::printf("Saved %s (%dx%d)\n", path.c_str(), w, h);
    else std::fprintf(stderr, "Can't write %s\n", path.c_str());
}

bool writePng(const std::string& path, int w, int h, const std::vector<unsigned char>& px) {
    stbi_flip_vertically_on_write(1);
    if (stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4)) {
        std::printf("Saved %s (%dx%d)\n", path.c_str(), w, h);
        return true;
    }
    std::fprintf(stderr, "Can't write %s\n", path.c_str());
    return false;
}

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

int checkShaders(const std::string& filter) {
    using namespace tessera;
    namespace fs = std::filesystem;
    // Shaders to check: .tsh files on disk when the filter names some,
    // otherwise the built-ins whose path contains the filter.
    std::vector<std::pair<std::string, std::shared_ptr<const std::string>>> shaders;
    std::error_code ec;
    if (!filter.empty() && fs::exists(filter, ec)) {
        std::vector<std::string> files;
        if (fs::is_directory(filter, ec)) {
            for (const auto& e : fs::recursive_directory_iterator(filter, ec))
                if (e.is_regular_file() && e.path().extension() == ".tsh") files.push_back(e.path().string());
        } else {
            files.push_back(filter);
        }
        std::sort(files.begin(), files.end());
        for (const std::string& f : files) shaders.push_back({f, std::make_shared<const std::string>(readFile(f))});
    } else {
        for (const BuiltinShader& s : builtinShaders())
            if (filter.empty() || std::string(s.path).find(filter) != std::string::npos)
                shaders.push_back({s.path, std::make_shared<const std::string>(*s.source)});
    }
    gl::init();
    int ok = 0, failed = 0;
    for (const auto& [path, source] : shaders) {
        ShaderInfo info = parseTsh(*source);
        std::string error = info.ok ? "" : info.error;
        if (info.ok) {
            std::string log;
            GLuint prog = gl::makeProgram(gl::fullscreenVertex(), buildFragmentSource(info), log);
            if (prog) glDeleteProgram(prog);
            else error = log;
        }
        if (error.empty()) {
            ++ok;
            std::printf("OK    %s  [%s, %s]\n", path.c_str(), toString(info.role), info.category.c_str());
        } else {
            ++failed;
            std::printf("FAIL  %s\n%s\n", path.c_str(), error.c_str());
        }
    }
    std::printf("%d ok, %d failed\n", ok, failed);
    gl::shutdown();
    return failed ? 1 : 0;
}

int renderShader(const Options& o) {
    using namespace tessera;
    Document doc;
    ensureBuiltins(doc.model);
    Uid shader = nameUid("shader:" + o.renderShader);
    if (!isBuiltinPath(o.renderShader) && std::filesystem::exists(o.renderShader)) {
        // A .tsh on disk: loaded like a project shader.
        shader = newUid();
        auto source = std::make_shared<const std::string>(readFile(o.renderShader));
        doc.files["shaders/render.tsh"] = source;
        doc.model.shaders.add({shader, parseTsh(*source).label, "shaders/render.tsh", {}});
    }
    if (!doc.model.shaders.contains(shader)) {
        std::fprintf(stderr, "Unknown shader %s\n", o.renderShader.c_str());
        return 1;
    }
    Runtime rt;
    rt.init();
    int w = o.width, h = o.height;
    TexRef card = rt.fit(rt.mediaTexture(doc, nameUid("media:tessera://media/test-card.png")), rt.fbo("card", w, h));
    TexRef checker = rt.fit(rt.mediaTexture(doc, nameUid("media:tessera://media/checker.png")), rt.fbo("checker", w, h));
    gl::Fbo& out = rt.fbo("out", w, h);
    float time = o.time >= 0 ? o.time : 1.0f;
    bool ran = rt.runShader(doc, shader, out, time, [&](const ParamDecl& d) -> LiveValue {
        if (d.type == ParamType::Texture) return d.name == "to" ? checker : card;
        if (d.type == ParamType::Time) return LiveValue{};
        if (d.name == "progress" && isTransitionShader(doc, shader)) return o.progress;
        return toLive(d.def);
    });
    if (!ran) {
        std::fprintf(stderr, "%s\n", rt.shaderError(doc, shader).c_str());
        rt.shutdown();
        return 1;
    }
    std::vector<unsigned char> px((size_t)w * h * 4);
    out.bind();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    // Premultiplied → shown over black, opaque, like the output monitor.
    for (size_t i = 0; i < px.size(); i += 4) px[i + 3] = 255;
    bool saved = writePng(o.renderOut, w, h, px);
    rt.shutdown();
    return saved ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    Options opt = parse(argc, argv);

    glfwSetErrorCallback([](int code, const char* msg) { std::fprintf(stderr, "GLFW %d: %s\n", code, msg); });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    bool tool = opt.checkShaders || !opt.renderShader.empty();
    if (tool) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        if (opt.width == 1600 && opt.height == 900) opt.width = 640, opt.height = 360;
    }
    GLFWwindow* win = glfwCreateWindow(opt.width, opt.height, "Tessera", nullptr, nullptr);
    if (!win) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::fprintf(stderr, "Failed to load OpenGL\n");
        return 1;
    }
    if (tool) {
        int code = opt.checkShaders ? checkShaders(opt.checkFilter) : renderShader(opt);
        glfwDestroyWindow(win);
        glfwTerminate();
        return code;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    if (!opt.screenshot.empty()) io.IniFilename = nullptr;   // reproducible layout
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    tessera::App app;
    app.init(win);
    if (!opt.open.empty()) app.openProject(opt.open);
    if (opt.time >= 0) app.ed.playhead = opt.time;
    if (opt.play) app.playback.play(app.ed);
    app.rt.fusePasses = opt.fuse;

    int frame = 0;
    double last = glfwGetTime();
    while (!glfwWindowShouldClose(win) && !app.quitRequested) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = (float)(now - last);
        last = now;
        if (!opt.screenshot.empty()) dt = 1.0f / 60.0f;   // deterministic captures

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        app.frame(dt);
        ImGui::Render();

        int fw, fh;
        glfwGetFramebufferSize(win, &fw, &fh);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fw, fh);
        glClearColor(0.08f, 0.09f, 0.10f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (!opt.screenshot.empty() && ++frame >= opt.frames) {
            saveScreenshot(win, opt.screenshot);
            break;
        }
        glfwSwapBuffers(win);
    }

    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
