# AGENTS.md

**hyprdecor** — Hyprland 0.57+ C++ window decoration plugin (title bars, window buttons, adaptive tinting, genie minimize & motion, plus stock-Hyprland placement/zoom fallbacks).

## Map & Verify

| Area | Path | Verify |
| --- | --- | --- |
| Plugin source | `src/` | `bash build.sh --build-only` (and `PKG_CONFIG_PATH=/usr/share/pkgconfig bash build.sh --build-only` for stock) |
| Unit tests | `tests/` | `bash tests/run.sh` |

## Anti-Slop Rules

- **No banners or Doxygen walls**: never write `// ── ... ──`, `/* === ... === */`, or `/*! ... */` prose blocks restating function signatures.
- **Comment *why*, never *what***: one short line only for compositor ABI quirks, math invariants, or coordinate spaces.
- **Reuse shared helpers**: use `HookHelper.hpp`, `StateFile.hpp`, `WindowLookup.hpp`, and `Style::isLight()` instead of duplicating hook/file/math boilerplate.
- **Zero dead code & zero warnings**: drop unused headers, `#ifdef` branches, fields, and glyphs immediately; keep both builds at `0` compiler warnings.
- **No doc sprawl**: do not add new `.md` files unless asked.

## Invariants

1. **Both build modes pass**: changes must compile cleanly for both stock Hyprland 0.57+ and `LERP_NATIVE` (`hyprlerp`).
2. **No personal paths or secrets** in source or scripts.
3. **Live reload**: build with `bash build.sh`, then `hyprctl plugin unload/load` and `hyprdecor-apply` — never kill the compositor.
4. **Evidence only**: run `bash tests/run.sh` and both build modes before reporting done. Commit only when asked.
