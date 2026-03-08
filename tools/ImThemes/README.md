# ImThemes Integration

This folder tracks the external theme authoring tool used to shape the editor style.

- Upstream: <https://github.com/Patitotective/ImThemes>
- Pinned source commit: `60ef0149806c8dcdb1c481343d93bbe6af5fdfb2`
- Runtime status: not linked into `OpenGLEngine`

## What lives here

- `UPSTREAM_README.md`: upstream usage snapshot
- `LICENSE`: upstream license snapshot

## How this project uses ImThemes

`ImThemes` is treated as a design/export tool, not a runtime dependency.

The current editor theme is implemented in `src/engine/editor/editor_theme.cpp`.
Use `ImThemes` when you want to explore palettes or export a new baseline, then merge the exported values into that file and keep any project-specific font or host-toolbar tweaks in place.

## Export workflow

1. Open `ImThemes` separately.
2. Start from a dark base.
3. Export the theme as C++ style assignments.
4. Merge the exported values into `editor_theme.cpp`.
5. Preserve local font loading, multi-viewport handling, and host toolbar helpers.
