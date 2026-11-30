# Fonts

Embedded into the binary at build time (`cmake/EmbedFiles.cmake`).

| File | Source | License |
|---|---|---|
| `Inter-Regular.ttf`, `Inter-SemiBold.ttf` | [Inter 4.1](https://github.com/rsms/inter), subset to Latin-1 and common punctuation | SIL OFL 1.1 (`Inter-LICENSE.txt`) |
| `lucide-subset.ttf` | [lucide-static 1.84.0](https://lucide.dev) icon font, subset to the icons in `src/ui/Icons.h` | ISC (`Lucide-LICENSE.txt`) |

## Regenerating the subsets

```sh
# Inter
pyftsubset Inter-Regular.ttf --unicodes="U+0020-007E,U+00A0-00FF,U+2010-2027,U+2030-203A,U+2190-2195,U+2212" \
  --layout-features="kern" --output-file=Inter-Regular.ttf   # same for SemiBold

# Lucide: its ligature table breaks pyftsubset, so drop the layout tables first
python3 -c "from fontTools.ttLib import TTFont; f=TTFont('lucide.ttf'); [f.__delitem__(t) for t in ('GSUB','GPOS','GDEF') if t in f]; f.save('lucide-nolayout.ttf')"
pyftsubset lucide-nolayout.ttf --unicodes="<codepoints of the icons used>" --output-file=lucide-subset.ttf
```

To add an icon: look up its codepoint in `lucide-static/font/codepoints.json`, add it to
`src/ui/Icons.h`, and add the codepoint to the subset.
