# Omapis — read-only Papis GUI for Omarchy

Omapis is a minimal, keyboard-first [Papis](https://github.com/papis/papis) GUI and literature browser for Omarchy — a read-only reference manager and PDF reader built with C++ and Qt Quick. It reads your Papis SQLite cache directly without locking or duplicating your library.

- **Read-only by design**: reads your Papis SQLite cache (`database-backend = sqlite`) without locking or duplicating data, and watches the database and `~/.config/omapis/journals.json` for live reloads.
- **Four-pane grouped layout**: `(1)` collapsible collection tree with **Include subfolders** toggle, `(2)` compact two-line paper list with document-type icons, pinned items, normalized journal abbreviations, and folded-corner file indicators, `(3)` collapsible PDF outline (hidden by default), and `(4)` asynchronous `Qt6::Pdf` (PDFium) reader with single-page/continuous modes, logical page input, in-PDF search, and external-open menu.
- **Native Omarchy integration**: follows the active Omarchy theme (light or dark), Hyprland window rounding, and desktop language live.

## Shortcuts

| Key | Action |
| :--- | :--- |
| `j` / `k` or `↓` / `↑` | Move selection or scroll/flip PDF |
| `h` / `l` or `←` / `→` | Switch pane or expand/collapse collection |
| `Tab` / `Shift+Tab` | Cycle active pane |
| `/` or `Ctrl+F` | Search papers |
| `f` or `Ctrl+Shift+F` | Find text in current PDF |
| `n` / `N` | Next / previous PDF search match |
| `p` | Pin or unpin current paper across collections |
| `s` | Toggle include subfolders |
| `t` | Toggle PDF outline pane |
| `v` | Toggle single-page / continuous PDF view |
| `o` or `Enter` | Open PDF externally (`sioyek` / `xdg-open`) |
| `i` | Toggle paper details / PDF preview |
| `+` / `-` / `0` | Zoom PDF in / out / fit |
| `Space` / `PgDn` / `PgUp` | Page through PDF |
| `[` / `]` | Hide or show left tree / right preview group |
| `r` | Reload library & journal overrides |
| `?` | Show or hide shortcuts |
| `q` or `Ctrl+Q` | Quit |

## Build & Install

On Arch/Omarchy, install the build and runtime dependencies:

```bash
sudo pacman -S --needed base-devel cmake pkgconf qt6-base qt6-declarative qt6-svg qt6-webengine sqlite
```

`qt6-webengine` provides Qt PDF (`Qt6::Pdf`) on Arch; `qt6-svg` supplies the SVG icon engine at runtime.

Then build, test, and install:

```bash
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```
