#include "editor/ProjectIO.h"

#include "model/Builtins.h"
#include "model/Operations.h"
#include "model/Serialize.h"

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace tessera {

namespace {

bool readFile(const fs::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool writeFile(const fs::path& path, const std::string& data) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out.write(data.data(), (std::streamsize)data.size());
    return (bool)out;
}

std::string extension(const std::string& path) {
    std::string ext = fs::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return ext;
}

bool isProjectRelative(const std::string& path) {
    return !path.empty() && !isBuiltinPath(path) && !fs::path(path).is_absolute();
}

Kind mediaKindForExtension(const std::string& ext) {
    for (const char* e : {".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".psd", ".hdr"})
        if (ext == e) return Kind::Image;
    for (const char* e : {".mp4", ".mov", ".webm", ".mkv", ".avi", ".m4v"})
        if (ext == e) return Kind::Video;
    for (const char* e : {".wav", ".mp3", ".ogg", ".flac", ".aif", ".aiff", ".m4a"})
        if (ext == e) return Kind::Audio;
    return Kind::None;
}

} // namespace

bool isMediaFile(const std::string& path) { return mediaKindForExtension(extension(path)) != Kind::None; }

bool isShaderFile(const std::string& path) {
    std::string ext = extension(path);
    return ext == ".tsh" || ext == ".glsl" || ext == ".frag";
}

bool saveProject(const Document& doc, const EditorState& ed, const std::string& dir, std::string& error) {
    json positions = json::object();
    for (const auto& [uid, pos] : ed.nodePositions)
        if (doc.model.nodes.contains(uid)) positions[toString(uid)] = {pos.x, pos.y};

    json root = {
        {"format", "tessera"},
        {"version", 1},
        {"model", modelToJson(doc.model)},
        {"editor", {{"nodePositions", positions}}},
    };
    fs::path base(dir);
    if (!writeFile(base / kProjectFileName, root.dump(2))) {
        error = "Can't write " + (base / kProjectFileName).string();
        return false;
    }
    for (const auto& [path, data] : doc.files) {
        if (!data || !isProjectRelative(path)) continue;
        if (!writeFile(base / fs::path(path), *data)) {
            error = "Can't write " + (base / path).string();
            return false;
        }
    }
    return true;
}

bool loadProject(const std::string& path, Document& doc, EditorState& ed, std::string& error) {
    fs::path file(path);
    if (fs::is_directory(file)) file /= kProjectFileName;
    std::string text;
    if (!readFile(file, text)) {
        error = "Can't read " + file.string();
        return false;
    }
    json root;
    try {
        root = json::parse(text);
    } catch (const json::exception& e) {
        error = std::string("Invalid project file: ") + e.what();
        return false;
    }
    if (root.value("format", std::string()) != "tessera" || !root.contains("model")) {
        error = "Not a Tessera project";
        return false;
    }
    Document loaded;
    if (!modelFromJson(root["model"], loaded.model, error)) return false;
    if (!loaded.model.project()) {
        error = "The project has no Project row";
        return false;
    }
    ensureBuiltins(loaded.model);
    // Projects saved before timelines had names and loops had a timeline.
    for (Timeline& t : loaded.model.timelines)
        if (t.name.empty()) t.name = "Main Show";
    for (Loop& l : loaded.model.loops)
        if (l.timelineUid.is_nil()) l.timelineUid = loaded.model.project()->timelineUid;

    // Project files: user shaders and copied images.
    fs::path base = file.parent_path();
    std::vector<std::string> missing;
    auto load = [&](const std::string& p) {
        if (!isProjectRelative(p)) return;
        std::string data;
        if (readFile(base / fs::path(p), data)) loaded.files[p] = std::make_shared<const std::string>(std::move(data));
        else missing.push_back(p);
    };
    for (const Shader& s : loaded.model.shaders) load(s.path);
    for (const Media& m : loaded.model.media) load(m.path);

    EditorState fresh;
    if (root.contains("editor") && root["editor"].contains("nodePositions"))
        for (const auto& [key, value] : root["editor"]["nodePositions"].items())
            if (value.is_array() && value.size() == 2)
                fresh.nodePositions[uidFromString(key)] = {value[0].get<float>(), value[1].get<float>()};
    for (const Graph& g : loaded.model.graphs) {
        fresh.openGraphs.push_back(g.uid);
        break;
    }
    if (!fresh.openGraphs.empty()) fresh.focusGraph = fresh.openGraphs.front();
    fresh.projectPath = base.string();
    fresh.selectedFolder = loaded.model.project()->rootFolderUid;
    fresh.activeTimeline = loaded.model.project()->timelineUid;

    doc = std::move(loaded);
    ed = std::move(fresh);
    if (!missing.empty()) error = "Missing project files: " + missing.front() + (missing.size() > 1 ? "..." : "");
    return true;
}

Uid importMedia(Document& doc, const Uid& folderUid, const std::string& filePath, std::string& error) {
    Kind kind = mediaKindForExtension(extension(filePath));
    if (kind == Kind::None) {
        error = "Unsupported media type: " + filePath;
        return {};
    }
    std::error_code ec;
    auto size = fs::file_size(filePath, ec);
    if (ec) {
        error = "Can't read " + filePath;
        return {};
    }
    std::string absolute = fs::absolute(filePath).generic_string();
    if (kind != Kind::Image) {
        // No decoder in the prototype: the duration is a placeholder.
        return ops::addMedia(doc, folderUid, absolute, kind, 0, 0, 10.0f, nullptr);
    }
    std::string data;
    if (!readFile(filePath, data)) {
        error = "Can't read " + filePath;
        return {};
    }
    int w = 0, h = 0, comp = 0;
    if (!stbi_info_from_memory((const stbi_uc*)data.data(), (int)data.size(), &w, &h, &comp)) {
        error = "Can't decode " + filePath;
        return {};
    }
    if (size < 1536 * 1024) {
        Uid folder = doc.model.folders.contains(folderUid) ? folderUid : doc.model.project()->rootFolderUid;
        std::string path = ops::uniquePath(doc, ops::folderDir(doc.model, folder) + fs::path(filePath).filename().string());
        return ops::addMedia(doc, folder, path, kind, w, h, 0, std::make_shared<const std::string>(std::move(data)));
    }
    return ops::addMedia(doc, folderUid, absolute, kind, w, h, 0, nullptr);
}

Uid importShader(Document& doc, const Uid& folderUid, const std::string& filePath, std::string& error) {
    std::string source;
    if (!readFile(filePath, source)) {
        error = "Can't read " + filePath;
        return {};
    }
    return ops::addShaderFile(doc, folderUid, fs::path(filePath).filename().string(), source);
}

namespace {

void importDirectory(Document& doc, const Uid& folder, const fs::path& dir, int& count, int& failed,
                     std::string& firstError) {
    std::vector<fs::path> dirs, files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        if (it->is_directory(e2)) dirs.push_back(it->path());
        else if (isMediaFile(name) || isShaderFile(name)) files.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end());
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        std::string error;
        std::string path = f.string();
        Uid uid = isShaderFile(path) ? importShader(doc, folder, path, error) : importMedia(doc, folder, path, error);
        if (!uid.is_nil()) ++count;
        else if (failed++ == 0) firstError = error;
    }
    for (const fs::path& d : dirs)
        importDirectory(doc, ops::newFolder(doc, folder, d.filename().string()), d, count, failed, firstError);
}

} // namespace

Uid importFolder(Document& doc, const Uid& parentFolderUid, const std::string& dirPath, std::string& error,
                 int* imported) {
    std::error_code ec;
    fs::path dir = fs::weakly_canonical(fs::path(dirPath), ec);
    if (ec || !fs::is_directory(dir, ec)) {
        error = "Not a folder: " + dirPath;
        return {};
    }
    std::string label = dir.filename().string();
    if (label.empty()) label = "folder";
    Uid folder = ops::newFolder(doc, parentFolderUid, label);
    int count = 0, failed = 0;
    std::string firstError;
    importDirectory(doc, folder, dir, count, failed, firstError);
    if (failed) error = firstError + (failed > 1 ? " (and " + std::to_string(failed - 1) + " more)" : "");
    if (imported) *imported = count;
    return folder;
}

Document makeDemoProject(EditorState& ed) {
    Document doc = ops::newProject("Demo");
    Model& m = doc.model;
    auto type = [](const char* builtinPath) { return nameUid(std::string("nodetype:") + builtinPath); };
    auto builtin = [](const char* label) { return nameUid(std::string("nodetype:builtin:") + label); };
    auto shader = [](const char* builtinPath) { return nameUid(std::string("shader:") + builtinPath); };
    auto param = [&](const Uid& node, const char* name) { return m.findParam(node, name)->uid; };
    auto outputOf = [&](const Uid& graph) {
        for (const Node& n : m.nodes)
            if (n.graphUid == graph && n.typeUid == builtin("Output")) return n.uid;
        return Uid{};
    };

    // Graph 1: Plasma → Kaleidoscope → Output, with an LFO on the segments.
    Uid g1 = ops::addGraph(doc, "Main Visual");
    Uid plasma = ops::addNode(doc, g1, type("tessera://shaders/plasma.tsh"));
    Uid kaleido = ops::addNode(doc, g1, type("tessera://shaders/kaleidoscope.tsh"));
    Uid lfo = ops::addNode(doc, g1, builtin("LFO"));
    Uid out1 = outputOf(g1);
    ops::link(doc, param(plasma, "out"), param(kaleido, "image"));
    ops::link(doc, param(lfo, "value"), param(kaleido, "segments"));
    ops::link(doc, param(kaleido, "out"), param(out1, "image"));
    m.findParam(lfo, "rate")->value = 0.1f;
    ed.nodePositions[plasma] = {0, 0};
    ed.nodePositions[lfo] = {0, 390};
    ed.nodePositions[kaleido] = {380, 120};
    ed.nodePositions[out1] = {760, 180};

    // Graph 2: Shapes + Gradient → Mix → Tessellate → Output.
    Uid g2 = ops::addGraph(doc, "Intro Sequence");
    Uid shapes = ops::addNode(doc, g2, type("tessera://shaders/shapes.tsh"));
    Uid grad = ops::addNode(doc, g2, type("tessera://shaders/gradient.tsh"));
    Uid mix = ops::addNode(doc, g2, type("tessera://shaders/mix.tsh"));
    Uid tess = ops::addNode(doc, g2, type("tessera://shaders/tessellate.tsh"));
    Uid out2 = outputOf(g2);
    ops::link(doc, param(grad, "out"), param(mix, "a"));
    ops::link(doc, param(shapes, "out"), param(mix, "b"));
    ops::link(doc, param(mix, "out"), param(tess, "image"));
    ops::link(doc, param(tess, "out"), param(out2, "image"));
    m.findParam(mix, "mode")->value = 1;   // Add
    ed.nodePositions[grad] = {0, 0};
    ed.nodePositions[shapes] = {0, 330};
    ed.nodePositions[mix] = {380, 160};
    ed.nodePositions[tess] = {760, 160};
    ed.nodePositions[out2] = {1140, 200};

    // Timelines: the main show uses both graphs, a generator clip, media,
    // effect clips, markers and a loop; two shorter shows sit beside it.
    Uid main = m.project()->timelineUid;
    auto tracks = m.tracksBottomToTop(main);
    Uid t1 = tracks[0]->uid, t2 = tracks[1]->uid;
    Uid t3 = ops::addTrack(doc, main);
    Uid media = nameUid("media:tessera://media/test-card.png");
    ops::addClip(doc, t1, shader("tessera://shaders/noise.tsh"), 0, 15);
    Uid card = ops::addClip(doc, t1, media, 16, 12);
    ops::addEffect(doc, card, shader("tessera://shaders/pixelate.tsh"));
    ops::addEffect(doc, card, shader("tessera://shaders/hue-shift.tsh"));
    Uid c1 = ops::addClip(doc, t2, g1, 3, 18);
    m.clips.find(c1)->opacity = 0.85f;
    Uid c2 = ops::addClip(doc, t2, g2, 22, 10);
    m.clips.find(c2)->blendMode = BlendMode::Screen;
    ops::addClip(doc, t3, shader("tessera://shaders/kaleidoscope.tsh"), 8, 6);
    Uid fx = ops::addClip(doc, t3, shader("tessera://shaders/hue-shift.tsh"), 18, 6);
    m.findParam(fx, "hue")->value = 0.5f;
    ops::addMarker(doc, main, 0, Kind::Marker, "Intro");
    ops::addMarker(doc, main, 6, Kind::HoldPoint, "Breath");
    ops::addMarker(doc, main, 20, Kind::CuePoint, "Drop");
    ops::addLoop(doc, main, 0, 24);

    Uid intro = ops::addTimeline(doc, "Intro");
    ops::addClip(doc, m.tracksBottomToTop(intro)[0]->uid, g2, 0, 8);
    Uid ambient = ops::addTimeline(doc, "Ambient Loop");
    ops::addClip(doc, m.tracksBottomToTop(ambient)[0]->uid, shader("tessera://shaders/plasma.tsh"), 0, 30);
    ops::addLoop(doc, ambient, 0, 30);

    ed.activeTimeline = main;
    // Project files: a shader and a generated still in user folders.
    Uid root = m.project()->rootFolderUid;
    Uid shaders = ops::newFolder(doc, root, "Shaders");
    Uid stills = ops::newFolder(doc, ops::newFolder(doc, root, "Media"), "Stills");
    ops::newShader(doc, shaders);
    {
        const int w = 256, h = 144;
        std::vector<unsigned char> px((size_t)w * h * 3);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                Color c = hsv2rgb(0.55f + 0.35f * (float)x / w, 0.75f, 0.35f + 0.6f * (float)y / h);
                unsigned char* p = &px[((size_t)y * w + x) * 3];
                p[0] = (unsigned char)(c.r * 255); p[1] = (unsigned char)(c.g * 255); p[2] = (unsigned char)(c.b * 255);
            }
        std::string data;
        auto append = [](void* out, void* bytes, int size) { static_cast<std::string*>(out)->append((const char*)bytes, (size_t)size); };
        if (stbi_write_png_to_func(append, &data, w, h, 3, px.data(), w * 3))
            ops::addMedia(doc, stills, ops::folderDir(m, stills) + "dusk.png", Kind::Image, w, h, 0,
                          std::make_shared<const std::string>(std::move(data)));
    }
    ed.selectedFolder = stills;
    ed.selection = kaleido;

    ed.openGraph(g1);
    return doc;
}

} // namespace tessera
