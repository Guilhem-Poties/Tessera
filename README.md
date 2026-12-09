# Tessera

Node-based VJing interface: patch shader graphs, sequence them on a timeline,
composite the result live. C++20 · Dear ImGui (docking) · OpenGL 3.3.

![Tessera prototype](docs/screenshot.png)

This is a prototype of the architecture described in [`docs/tessera-architecture.md`](docs/tessera-architecture.md)
and its three diagrams (overview, data model, runtime). It starts on a demo
project: two graphs, a content clip with an effect, a hue-shift effect clip,
markers, a hold point and a loop.

## Building

Requirements: CMake ≥ 3.20, a C++20 compiler (GCC 10+, Clang 12+, MSVC 2019 16.10+,
MinGW-w64 with GCC 10+), Git, and network access the first time (CMake fetches
the dependencies).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tessera          # build\tessera.exe on Windows
ctest --test-dir build   # model tests (no window needed)
```

Linux needs the X11/GL headers for GLFW (Debian/Ubuntu:
`libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev`).
Without the Wayland tools, add `-DGLFW_BUILD_WAYLAND=OFF`.

Command-line options: `--open <project dir>`, `--time <seconds>`, `--play`, and
`--screenshot <file.png> [--frames <n>]` to render a few frames and save the
window (handy for CI or bug reports), and `--no-fuse` to render every shader
node as its own pass (see *Pass fusion*).

Shader tools, which open no UI (on a machine without a display, run them under `xvfb-run -a`):
`--check-shaders [<filter> | <file.tsh or folder>]` compiles the built-in shaders (or `.tsh`
files on disk) and exits non-zero on an error, and
`--render-shader <tessera://shaders/… or file.tsh> <out.png> [--time <s>] [--progress <p>]`
renders one shader with its default values onto the test card.

### Libraries

| Library | Use | How it's added |
|---|---|---|
| [GLFW 3.4](https://github.com/glfw/glfw) | window, input, GL context | FetchContent |
| [Dear ImGui 1.93 (docking)](https://github.com/ocornut/imgui) | all of the UI | FetchContent, pinned to `v1.93.0-docking` |
| [glad](https://glad.dav1d.de/) | OpenGL loader | `third_party/glad` (already in the repo) |
| [stduuid](https://github.com/mariusbancila/stduuid) | `uuid` for every entity | `third_party/stduuid` (already in the repo) |
| [nlohmann/json 3.12](https://github.com/nlohmann/json) | `.tsh` headers, project files, data model view | FetchContent |
| [stb_image / stb_image_write](https://github.com/nothings/stb) | image media, screenshots | FetchContent (pinned commit) |
| [Inter 4.1](https://github.com/rsms/inter) | UI text | `assets/fonts` (subset, embedded at build time) |
| [Lucide](https://lucide.dev) icon font | UI icons | `assets/fonts` (subset, embedded at build time) |

The rendering is plain OpenGL 3.3 core. Everything is fullscreen-quad shader passes into
FBOs, so no 3D engine is needed. If 3D scenes become a node type later, the
runtime can host them as another node kind that renders into its FBO.

## Code map

The code follows the layers of the architecture: the UI edits the model, the
runtime only reads it, and both key their own state by the model's uuids.

```
src/
  core/      Uid (stduuid), colour maths
  model/     pure data: no GL, no ImGui headers
    Model.h          every entity of tessera-02-data-model as a record + Table<T>,
                     the uid → object registry (Model::kindOf)
    Params.h         parameter types, Value (std::variant), ParamDecl, ParamModule
    ParamModules.h   one module per type (float, choice, bool, color, colorList,
                     texture, label, any)
    ShaderFormat.*   .tsh parser (JSON header + GLSL), stdlib, #line mapping
    Builtins.*       built-in shaders (Noise, Gradient, Shapes, Plasma, Tessellate,
                     Kaleidoscope, Hue shift, Pixelate, Mix), media, converters,
                     LFO / Value / Color / Output
    Declarations.*   resolves a parameter's declaration through its owner
    Operations.*     create, link (converter choice, loop refusal), delete
                     (cascades), shader recompile + parameter sync, timeline ops
    Serialize.*      JSON of records/tables, references to and from a uid
  editor/    editor state (positions, views, selection, playhead…),
             History (snapshot per commit, undo/redo), save/load/import, demo
  runtime/   OpenGL: programs keyed by Shader uid, FBOs ("n:"/"l:"/"cn:" + uid,
             accA/accB, fx0/fx1, adj, clipsrc), graph evaluator, converters
             (incl. the 8×8 texture → value readback), compositor, media
             textures, playback (hold points, loops, cue points)
    Fusion.*         pass fusion: merges chained shader nodes into one
                     generated fragment shader (see "Pass fusion" below)
  ui/        App (frame loop, menus, shortcuts, dock layout) and the panels:
             ProjectPanel (Project / Library / Graphs tabs), GraphEditor,
             Output, Inspector (+ shader editor), TimelinePanel
    Theme.*          design tokens: colours, sizes, fonts, node categories
    Widgets.*        the design's controls (bar slider, dropdown, toggle…)
    Icons.h          Lucide codepoints of the embedded icon font
    ParamWidgets.*   the ImGui half of each parameter module
tests/       model tests (linking, cascades, recompile, JSON, save/load,
             undo, playback)
```

A project saves as a folder: `project.tessera` (model + node positions, JSON)
plus the project files (user shaders, copied images) at their relative paths.

## Interface

The UI follows the Figma file *Tessera* (page **Components**), drawn there at
3× and implemented at 1×:

- **Project panel**: *Project* (search, import, folder tree, breadcrumb,
  asset grid with thumbnails), *Library* (node types grouped by category with
  counts) and *Graphs*, as three docked tabs.
- **Nodes**: category colours (Media, Generators, Effects, Variables,
  Converters, Other), live preview, outputs then inputs with inline bar
  sliders, dropdowns, checkboxes and swatches, type-coloured ports (filled when
  linked), and the Default / Selected / Error / Collapsed states.
- **Inspector**: kind badge, name and description, then collapsible
  *Parameters*, *Advanced* and *Info* sections with type dots and link chips.
- **Timeline**: Time / Beat, transport with marker navigation, zoom,
  add cue / hold / loop, timecode; a sidebar of timelines; clips coloured by
  source, dashed effect clips, effect badges, the loop region and markers.

Every panel uses the design's background (`#0d1014`) under a dark header
bar (`#07090b`) with its tabs; the graph sits in a frame of its own
(`#07090b`, outlined `#2a2f38`). The Output monitor sits above the Inspector,
which runs the full height beside the timeline.
Links fade from the colour of their source type to that of their target, and
a linked input shows only its name.

The design changed the model in three places: timelines have a `name` (a
project can hold several), loops have a `timelineUid`, and generator shaders
can be clip sources (an open decision in the architecture, §9).
The Output monitor is not in the design; it uses the same tokens. Graph
folders, shown in the design's *Graphs* tab, are not modelled yet.

## Using it

- **Project / Library / Graphs**: import files, create folders (new files land
  in the selected folder; right-click for *New shader*), browse node types and
  graphs. Drag any item into a graph or onto the timeline; double-click adds it
  to the open graph (or opens a graph).
- **Graph editor**: drag between ports to link (click a link to edit its
  converter in the Inspector), drag from a linked input to re-route it.
  Drag a bar on a node to change it (Shift: fine, Alt: past the range),
  double-click it to type a value; click dropdowns, checkboxes and swatches.
  The header chevron collapses a node, the minus hides its preview.
  Double-click the canvas for quick-add. Right/middle drag pans, the wheel
  zooms, the frame button fits the graph.
- **Timeline**: play / pause share one button, Stop returns to the start.
  Pick a timeline in the sidebar (+ adds one). Drop graphs,
  media or generator shaders for content clips; a filter shader on empty space
  makes an effect clip, and on a content clip it adds an Effect. Drag clips,
  resize them by their edges, move markers and loop ends (snaps to 0.25 s, or
  to beats in Beat mode; Alt disables). Click or drag the ruler to scrub.
  Right-click for tracks and markers. The wheel scrolls, Ctrl+wheel zooms.
- **Inspector**: every selected entity. For a shader: the code editor,
  *Compile* / Ctrl+Enter, errors with `.tsh` line numbers, *Copy into project*
  for built-ins.
- **Shortcuts**: Space play/pause · Delete remove selection · Ctrl+Z / Ctrl+Shift+Z
  undo/redo · Ctrl+Enter compile shader · Ctrl+S save · Ctrl+O open.

## Pass fusion

Each shader node normally renders into its own FBO, which the next node
samples. On the compositor's path, the runtime fuses such chains into one
pass. A `.tsh` body is a pure function `vec4 render(vec2 uv)`, so the
consumer's `texture(image, p)` becomes a call to the upstream render at `p`.
The fused shader is generated in memory and never added to the project.

A link is fused when:
- both shaders compile,
- the source has no other consumer,
- the link converts to texture, with its gain applied in the call,
- the consumer samples that input exactly once, inside `render`, outside
  loops, with two arguments (so with one sample per pixel, the fused shader
  never does more work than the separate passes),
- the source doesn't read `vUv` or `gl_FragCoord`, and doesn't `discard`.

Every built-in filter and mixer qualifies. The fused pass reproduces the FBO
in between: coordinates are clamped to the edge texels, and values are clamped
to 0–1. The difference is the 8-bit rounding and bilinear filtering of that
FBO, which the fused pass doesn't have (about 1 level in 255 on smooth
content, more on hard edges after a warp).

The fused program is rebuilt when the graph's nodes, links, converters or
shader sources change, never when a value changes (values stay uniforms).
If it doesn't compile, the nodes stay separate passes. Node previews still
render every node. The Output monitor shows `N passes · M fused`,
*View → Fuse shader passes* turns it off, and so does `--no-fuse`.

## Not in the prototype yet

- **Video and audio decoding.** Video/Audio rows, nodes and clips exist, but
  they render a striped placeholder and an audio level of 0. Suggested:
  [FFmpeg](https://ffmpeg.org/) (libavformat/libavcodec) for video and
  [miniaudio](https://github.com/mackron/miniaudio) for playback and analysis.
- **Native file dialogs.** A small ImGui browser is used instead.
  [nativefiledialog-extended](https://github.com/btzy/nativefiledialog-extended)
  would be a drop-in replacement.
- **Code editor.** It is a plain multiline text field.
  [ImGuiColorTextEdit](https://github.com/santaclose/ImGuiColorTextEdit) adds
  syntax highlighting and inline error markers.
- **Asynchronous readback.** Texture → value still uses a synchronous
  `glReadPixels`. Pixel buffer objects are the planned fix (architecture §9).
- The open decisions in architecture §9 are kept as they are documented. For
  example, Node positions live in editor state, and the first Loop is the active one.
