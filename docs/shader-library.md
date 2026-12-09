# Shader library

The shader library is the set of `.tsh` files in `assets/shaders/<folder>/`. They are compiled into the app
(`cmake/EmbedShaders.cmake`), served at `tessera://shaders/<folder>/<name>.tsh`, and listed in the Library
panel under the group named by their `category`, which is the folder name. The format is described in
section 6 of [tessera-architecture.md](tessera-architecture.md).

All 87 library shaders are ports of single-pass ISF shaders from the `GPU_<Folder>/` folders of the ISF
collection; each port sits in the folder of its ISF original, except Triangles (see below). The nine built-in
shaders (Noise, Gradient, Shapes, Plasma, Tessellate, Kaleidoscope, Hue shift, Pixelate, Mix) are separate and
not listed here. Ports follow these rules:

- ISF `TIME` / `TIMECODE` became a linkable `time` input (`{"name": "time", "type": "time"}`); no port uses
  the global `TIME` uniform.
- Colour maths runs on straight colour (`unpremul` / `premul`); outputs are premultiplied.
- Float inputs keep the ISF ranges. In the ISF repository, commit `6852f5a` rescaled some inputs to 0..1
  without changing their GLSL; the ports keep the 0..1 range and default and map the value back to the
  original range in GLSL:

  | Shader | Inputs | 0..1 maps to | Default |
  |---|---|---|---|
  | Boxinator | `gridWidth`, `gridHeight` | `floor(mix(1.5, 900 / 600, v))` boxes | 64 x 36 |
  | Noise Displace | `displaceX`, `displaceY` | `v * 0.1` of the frame | 0 |
  | Brick Pattern | `brickCountWidth/Height` | `round(mix(1, 50, v))` bricks | 5 |
  | Random Noise | `cellCountWidth/Height` | `round(mix(1, 100, v))` cells | 8 |
  | Triangles | `triangleCountWidth/Height` | `round(mix(2, 100, v))` cells | 8 |
  | Collage | `gridSizeWidth/Height` | `round(mix(1, 50, v))` cells | 8 |
  | Noise Pixellate | `pixelCountWidth/Height` | `round(mix(2, 200, v))` cells | 40 |
  | Meta Image | `cellCountWidth/Height` | `round(mix(1, 50, v))` cells | 8 |
  | Pixelize | `squaresMinWidth/Height` | `round(mix(1, 100, v))` squares | 20 |

  The same commit only added bounds to Vertex Manipulator (corners, 0..1) and Transform (translation -1..1,
  scale 0..1); those need no mapping. Transform's scale can therefore only shrink the image.

Role is inferred from the inputs (section 6): no texture = Generator, one `image` = Filter, `from` / `to` /
`progress` = Transition, anything else = Mixer.

## Shaders by folder

### Generator (`generator/`, 16)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Advanced Shape | Generator | A polygon or star with a border and soft edges, optionally repeated in a grid. | `GPU_Generator/Advanced Shape.fs` |
| Basic Shape | Generator | A square, rectangle, triangle, circle, diamond, star or heart with a border, optionally repeated in a grid. | `GPU_Generator/Basic Shape.fs` |
| Brick Pattern | Generator | A wall of offset bricks separated by mortar lines. | `GPU_Generator/Brick Pattern.fs` |
| Color Bars | Generator | SMPTE-style colour bars with a grey ramp and a black-level strip. | `GPU_Generator/Color Bars.fs` |
| Color Test Grid | Generator | A grid of cells whose hues step through the colour wheel. | `GPU_Generator/Color Test Grid.fs` |
| Digital Clock | Generator | A seven-segment clock showing the time input as hours, minutes, seconds and hundredths. | `GPU_Generator/Digital Clock.fs` |
| Graph Paper | Generator | Graph paper with thick major division lines and thin minor lines. | `GPU_Generator/Graph Paper.fs` |
| Heart | Generator | A solid heart on a transparent background. | `GPU_Generator/Heart.fs` |
| Lines | Generator | Parallel soft-edged lines at any angle. | `GPU_Generator/Lines.fs` |
| Poly Star | Generator | A star with any number of points and adjustable bulge, on a transparent background. | `GPU_Generator/Poly Star.fs` |
| Random Noise | Generator | Blocky random noise: a grid of cells with random colours, optionally re-rolled every frame. | `GPU_Generator/Noise.fs` |
| Simple Shape | Generator | A circle, square, triangle or heart with rounded corners, a border and soft edges. | `GPU_Generator/Simple Shape.fs` |
| Spiral | Generator | An Archimedean spiral with adjustable turns, width and softness. | `GPU_Generator/Spiral.fs` |
| Stripes Combined | Generator | Angled two-colour stripes that blend from hard edges to a smooth triangle ramp. | `GPU_Generator/Stripes_Combined.fs` |
| Stripes | Generator | Two-colour horizontal or vertical stripes with an adjustable split. | `GPU_Generator/Stripes.fs` |
| VU Meter | Generator | A five-segment level meter (green, yellow, red); link an audio level into audioLevel. | `GPU_Generator/VU Meter.fs` |

### Color (`color/`, 14)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Color Invert | Filter | Inverts the chosen channels, blended with the original by value. | `GPU_Color/Color Invert.fs` |
| Color Levels | Filter | Splits the image into six brightness bands and offsets the colour of each band; levels mode shows the bands as white with stepped alpha. | `GPU_Color/Color Levels.fs` |
| Color Monochrome | Filter | Maps luminance onto a black, colour, white ramp for a tinted monochrome look. | `GPU_Color/Color Monochrome.fs` |
| Corner Color Tint | Filter | Tints the corners of the image in different colours, keeping the original brightness. | `GPU_Color/Corner Color Tint.fs` |
| Gamma Correction | Filter | Applies a gamma curve: 0.5 leaves the image unchanged, lower darkens and higher brightens. | `GPU_Color/Gamma Correction.fs` |
| Luminance Posterize | Filter | Posterizes the brightness (HSV value) into a number of levels, keeping hue and saturation. | `GPU_Color/Luminance Posterize.fs` |
| Night Vision | Filter | Night-vision goggles look: boosts dark areas, adds flickering grain and tints everything. | `GPU_Color/Night Vision.fs` |
| RGB Invert | Filter | Inverts the chosen channels. | `GPU_Color/RGB Invert.fs` |
| RGB to HSV | Filter | Outputs the hue, saturation and value of each pixel in the red, green and blue channels. | `GPU_Color/RGBtoHSV.fs` |
| RGBA Swap | Filter | Rebuilds each output channel from any input channel or the average brightness. | `GPU_Color/RGBA Swap.fs` |
| Solarize | Filter | Solarizes the image by folding its brightness around a centre value, with optional colourisation. | `GPU_Color/Solarize.fs` |
| Thermal Camera | Filter | False-colour thermal camera look: slightly blurred luminance mapped from black through blue and green to red. | `GPU_Color/Thermal Camera.fs` |
| Threshold | Filter | Turns the image black and white around a luminance threshold, with optional soft edges. | `GPU_Color/Threshold.fs` |
| Trio Tone | Filter | Maps luminance onto a black, dark, mid, bright colour ramp. | `GPU_Color/Trio Tone.fs` |

### Distortion (`distortion/`, 7)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Boxinator | Filter | Splits the image into a grid of boxes and floods them with animated simplex noise driven by the image colours. | `GPU_Distortion/Boxinator.fs` |
| Bump Distortion | Filter | Bends the image inside a circle: positive levels magnify the centre, negative levels pinch it. | `GPU_Distortion/Bump Distortion.fs` |
| Circle Warp | Filter | Warps the image to fit in a circle by fitting the height of the image to the height of the circle. | `GPU_Distortion/Circle Warp.fs` |
| Noise Displace | Filter | Displaces the image randomly, in rows and columns that change over time. | `GPU_Distortion/Noise Displace.fs` |
| Shake | Filter | Random camera shake: zooms in slightly and jitters the image. | `GPU_Distortion/Shake.fs` |
| Shape Morph Wrap | Filter | Wraps the image into a shape made by morphing two primitive shapes together. | `GPU_Distortion/Shape Morph Wrap.fs` |
| Vertex Manipulator | Filter | Moves the corners of the image to the given positions without perspective correction. | `GPU_Distortion/Vertex Manipulator.fs` |

### Stylise (`stylise/`, 13)

| Label | Role | Description | ISF original |
|---|---|---|---|
| ASCII Art | Filter | Redraws the image as a grid of ASCII characters picked by brightness, optionally tinted. | `GPU_Stylise/ASCII Art.fs` |
| Dot Screen | Filter | Halftone dot screen: sharpens the image and thresholds it against a rotated dot grid. | `GPU_Stylise/Dot Screen.fs` |
| Edges | Filter | Edge detection (Sobel or Prewitt): keeps the image colour only along its edges. | `GPU_Stylise/Edges.fs` |
| Hatch | Filter | Pen-and-ink cross-hatching: stroke layers at different angles build up in darker areas. | `GPU_Stylise/Hatch.fs` |
| Kuwahara | Filter | Painterly Kuwahara filter: each pixel takes the mean colour of its least varied neighbouring quadrant. | `GPU_Stylise/Kuwahara.fs` |
| Line Screen | Filter | Halftone line screen: sharpens the image and thresholds it against rotated parallel lines. | `GPU_Stylise/Line Screen.fs` |
| Neon | Filter | Glowing neon outlines: edge detection plus radial light rays, tinted with one colour. | `GPU_Stylise/Neon.fs` |
| Noise Pixellate | Filter | Pixellates the image into cells, then dithers each cell with per-pixel noise. | `GPU_Stylise/Noise Pixellate.fs` |
| Quad Tile | Filter | Mirrored quad tiling with per-half sliding, rotation and a polar twist. | `GPU_Stylise/Quad Tile.fs` |
| Sharpen Luminance | Filter | Sharpens the image by scaling its colour with the local luminance contrast. | `GPU_Stylise/Sharpen Luminance.fs` |
| Sharpen RGB | Filter | Laplacian sharpening with a separate strength for each colour channel. | `GPU_Stylise/Sharpen RGB.fs` |
| Triangles | Filter | Turns the image into a mosaic of flat-coloured triangles. | `GPU_Generator/Triangles.fs` |
| Truchet Tile | Generator | Generates a random two-colour Truchet tile pattern of diagonal triangles or lines. | `GPU_Stylise/Truchet Tile.fs` |

### Glitch (`glitch/`, 4)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Bad TV | Filter | Analogue TV look: wobbling horizontal distortion, vertical roll, scan lines and static noise. | `GPU_Glitch/Bad TV.fs` |
| Glitch Shifter | Mixer | Randomly shifts and zooms horizontal or vertical bands of the image, optionally swapping in a second image. | `GPU_Glitch/Glitch Shifter.fs` |
| Pixel Shifter | Filter | Shifts rows and columns of pixels along a sine or linear ramp, with optional random jitter and mirroring. | `GPU_Glitch/Pixel Shifter.fs` |
| Poly Glitch | Filter | Breaks the image into random overlapping triangles, each filled with the colour at its centre. | `GPU_Glitch/Poly Glitch.fs` |

### FX (`fx/`, 4)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Double Vision | Filter | Overlays two shifted copies of the image, blended as lighten/darken with each other and with the original. | `GPU_FX/Double Vision.fs` |
| Interlace Mirror | Filter | Mirrors every other line (and/or column) of the image, interlacing it with its reflection. | `GPU_FX/Interlace Mirror.fs` |
| Mirror Edge | Filter | Rotates, offsets and mirrors the image into four reflected tiles. | `GPU_FX/Mirror Edge.fs` |
| Triple Rotate | Filter | Rotates concentric rings of the image by different angles. | `GPU_FX/Triple Rotate.fs` |

### Processing (`processing/`, 3)

| Label | Role | Description | ISF original |
|---|---|---|---|
| 3D Rotate | Filter | Rotates the image as a flat card in 3D space, seen through a perspective camera. | `GPU_Processing/3d Rotate.fs` |
| Bit Crush | Filter | Reduces each colour channel to 2^level steps, like a low bit-depth display. | `GPU_Processing/Bit Crush.fs` |
| Collage | Filter | Cuts the image into a grid and shuffles the cells at random, optionally flipping them. | `GPU_Processing/Collage.fs` |

### Tools (`tools/`, 5)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Histogram Viewer | Mixer | Draws RGB histogram bars from a histogram image (one row of per-column channel heights). | `GPU_Tools/Histogram Viewer.fs` |
| Layer Position | Filter | Moves the image around the frame, optionally repeating it to fill the gaps. | `GPU_Tools/Layer Position.fs` |
| Meta Image | Filter | Tiles the frame with small copies of the image, each tinted by (or mixed with) the average colour of its cell. | `GPU_Tools/Meta Image.fs` |
| Side Scroller and Flip | Filter | Scrolls the image horizontally and vertically with wrap-around, optionally mirroring the wrapped copy. | `GPU_Tools/Side Scroller And Flip.fs` |
| Transform | Filter | Moves, scales, rotates and flips the image, with a choice of how the edges are filled. | `GPU_Tools/Transform v2.fs` |

### Blend (`blend/`, 2)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Auto Chroma Key | Filter | Chroma key that detects the background colour automatically and removes it, with spill suppression. | `GPU_Blend/Auto Chroma Key.fs` |
| Quad Mask | Filter | Masks the image to the quadrilateral pt1-pt2-pt3-pt4 (or outside it when inverted). | `GPU_Blend/Quad Mask.fs` |

### Transition (`transition/`, 19)

| Label | Role | Description | ISF original |
|---|---|---|---|
| Burn | Transition | Crossfades through a flash of the chosen colour, strongest halfway. | `GPU_Transition/Burn.fs` |
| Cube | Transition | Rotates a cube to bring in the next image, with a floor reflection. | `GPU_Transition/Cube.fs` |
| Directional Warp | Transition | Warps one image into the other along a soft edge sweeping in the chosen direction. | `GPU_Transition/Directional Warp.fs` |
| Doom Screen | Transition | Melts the first image down in columns, like the Doom screen wipe. | `GPU_Transition/Doom Screen Transition.fs` |
| Fade | Transition | Crossfades from one image to the other. | `GPU_Transition/Fade.fs` |
| Glitch Displace | Transition | Each image displaces the other by its own colours, through a grey glitch, while they swap. | `GPU_Transition/Glitch Displace.fs` |
| Glitch Memories | Transition | Crossfades while the red, green and blue channels jump apart and settle back. | `GPU_Transition/Glitch Memories.fs` |
| Hexagonalize | Transition | Breaks the image into growing hexagons, swaps, and resolves back. | `GPU_Transition/Hexagonalize.fs` |
| Kaleidoscope Transition | Transition | Folds both images into a spinning kaleidoscope that peaks halfway. | `GPU_Transition/Kaleidoscope Transition.fs` |
| Linear Blur | Transition | Crossfades through a box blur that is strongest halfway. | `GPU_Transition/Linear Blur.fs` |
| Morph | Transition | Crossfades while pushing both images along an offset taken from their colours. | `GPU_Transition/Morph.fs` |
| Pixelize | Transition | Pixelates into ever larger squares, swaps, and sharpens back. | `GPU_Transition/Pixelize.fs` |
| Polar Function | Transition | Reveals the next image inside a growing flower-shaped curve. | `GPU_Transition/Polar Function.fs` |
| Ripple | Transition | Ripples the first image outwards from the centre while it fades into the next. | `GPU_Transition/Ripple Transition.fs` |
| Simple Zoom | Transition | Zooms into the first image, then fades to the next. | `GPU_Transition/Simple Zoom Transition.fs` |
| Swirl | Transition | Twists both images into a whirlpool that peaks halfway while they crossfade. | `GPU_Transition/Swirl.fs` |
| Window Blinds | Transition | Crossfades in horizontal bands, every other band ahead of the rest. | `GPU_Transition/Window Blinds.fs` |
| Window Slice | Transition | Opens the next image through vertical slats that widen from left to right. | `GPU_Transition/Window Slice.fs` |
| Wipe | Transition | Hard-edged wipe in any direction: angle 0 sweeps left to right, 0.25 bottom to top, 0.5 right to left, 0.75 top to bottom. | `GPU_Transition/Wipe.fs` |

Notes:

- **Triangles** is in the ISF `GPU_Generator` folder but takes an input image, so it is a Filter; it lives in
  `stylise/` (category Stylise) so the Generators group only holds generators.
- **Truchet Tile** is in the ISF `GPU_Stylise` folder but takes no image, so it is a Generator in the Stylise group.
- **Random Noise** is ISF `Noise.fs`, renamed because Noise is a built-in label.
- **Glitch Shifter** (`image` + `altImage`) and **Histogram Viewer** (`histogramImage`) have textures other than
  a single `image`, so they are Mixers.
- **Night Vision** used an imported `noise2d.png` texture; the port uses procedural value noise instead.
- **Hatch**'s `jitter` input has no visible effect (it was a no-op in the original too) and is kept for compatibility.
- **Boxinator** is licensed CC BY-NC-SA 3.0 by its author (mojovideotech); the other ports are MIT or uncredited ISF.

## Deferred ISF shaders

Not ported yet. Tessera shaders are single-pass, with no persistent buffers and no array inputs.

| ISF file | Why |
|---|---|
| `GPU_Color/Auto Color Tone.fs` | multi-pass (3 passes) |
| `GPU_Color/Color Replacement.fs` | multi-pass (5 passes) |
| `GPU_Distortion/Optical Flow Distort.fs` | multi-pass (3 passes, 2 persistent buffers) |
| `GPU_Distortion/Shockwave.fs` | excluded by the user for now (single-pass) |
| `GPU_Distortion/Shockwave Pulse.fs` | excluded by the user for now; also multi-pass (5 passes) |
| `GPU_FX/Comet Tails.fs` | persistent feedback buffer |
| `GPU_FX/Gloom.fs` | multi-pass (7 passes) |
| `GPU_FX/Lens Flare.fs` | multi-pass (4 passes) |
| `GPU_FX/Strobe.fs` | multi-pass (2 passes, 1 persistent buffer) |
| `GPU_Generator/Life.fs` | persistent buffer (Game of Life state) |
| `GPU_Glitch/HorizVertHold.fs` | multi-pass (2 passes, 1 persistent buffer) |
| `GPU_Glitch/Key Frame Artifacts.fs` | multi-pass (4 passes, 3 persistent buffers) |
| `GPU_Glitch/Sorting Smear.fs` | persistent buffer |
| `GPU_Glitch/Time Glitch RGB.fs` | multi-pass (10 passes, 9 persistent frame buffers) |
| `GPU_Processing/Disctance Field.fs` | multi-pass (11 passes, jump flooding); will be ported as "Distance Field" |
| `GPU_Stylise/Classified document.fs` | multi-pass (2 passes) |
| `GPU_Stylise/Erode.fs` | multi-pass (2 passes) |
| `GPU_Stylise/Erode-Fast.fs` | multi-pass (4 passes) |
| `GPU_Stylise/Flipbook.fs` | multi-pass (4 persistent buffers) |
| `GPU_Stylise/Motion Heat Map.fs` | multi-pass (3 passes, 1 persistent buffer) |
| `GPU_Stylise/Motion Mask.fs` | multi-pass (7 passes, 1 persistent buffer) |
| `GPU_Stylise/Noise Adapt.fs` | multi-pass (2 passes, 1 persistent buffer) |
| `GPU_Stylise/Optical Flow Generator.fs` | multi-pass (3 passes, 1 persistent buffer) |
| `GPU_Tools/Freeze Frame.fs` | persistent buffer |
| `GPU_Multi/Shockwave Pulse.fs` | array inputs (up to 32 wave sources); excluded by the user for now |

## Open decisions

- Glitch Shifter: stay a Mixer (with `altImage`) or become a Filter (drop or make optional the second image).
- Quad Mask: its "Set Alpha" option is identical to "Apply Mask" with premultiplied alpha; keep, change or remove it.
- Blend shaders (Auto Chroma Key, Quad Mask): keep the Blend folder/group or move them elsewhere.
- Histogram Viewer: Mixer (`histogramImage`) or Filter (rename the input to `image`).
- Hatch: keep or remove the no-op `jitter` input.
- Boxinator: its CC BY-NC-SA 3.0 (non-commercial) licence.
- Night Vision: procedural noise instead of the missing `noise2d.png`.
- Meta Image: input names (`cellCountWidth` / `cellCountHeight`, `mixAmt`, `zoomTile`).
- Strobe, HorizVertHold, Gloom and Lens Flare could be rewritten as single-pass shaders later.
- Truchet Tile is a Generator shown in the Stylise group (the same situation as Triangles, reversed).
