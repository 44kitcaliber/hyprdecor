# Third-party notices

This repository is licensed under the GNU General Public License v3.0 or later (`GPL-3.0-or-later`, [`LICENSE`](LICENSE)).
Authorship details are in [`AUTHORS.md`](AUTHORS.md).

## Bundled material

| Component | Origin | License | Notes | Notice |
| --- | --- | --- | --- | --- |
| Window button glyph outlines (`src/HugeiconsGlyphs.hpp`) | [Hugeicons](https://hugeicons.com) (Stroke Rounded) | MIT, Copyright (c) 2024 Halal Labs | Generated SVG path header embedded in the title bar renderer. | [`LICENSES/MIT-Hugeicons.txt`](LICENSES/MIT-Hugeicons.txt) |

## Build-time dependencies (not vendored)

| Dependency | Origin | License | Use |
| --- | --- | --- | --- |
| Hyprland plugin API headers | [Hyprland](https://github.com/hyprwm/Hyprland) / `hyprlerp` | BSD-3-Clause | Compiled against at build time via `pkg-config hyprland`; no Hyprland source is vendored here. |
