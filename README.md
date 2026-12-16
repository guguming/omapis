# Omapis — Papis GUI for Omarchy

A minimal, keyboard-first [Papis](https://github.com/papis/papis) GUI for Omarchy, built with C++ and Qt Quick. It reads your Papis SQLite cache directly — no locking, no duplicating your library.

![Omapis main view](assets/screenshots/overview.png)

*Collections, papers, and PDF preview. `t` toggles the outline; `i` toggles paper details.*

| Collections | Paper details |
| :--- | :--- |
| <img src="assets/screenshots/collections.png" alt="Collection tree and filtered paper list"> | <img src="assets/screenshots/details.png" alt="Paper details pane"> |
| *Pick a folder to filter; pinned papers stay on top.* | *Metadata, tags, files, and abstract in one place.* |

## Highlights

- **Read-only**: reads the Papis SQLite cache (`database-backend = sqlite`) and live-reloads when the database or `~/.config/omapis/journals.json` changes.
- **Four panes**: collection tree with **Include subfolders**, compact paper list (type icons, pins, journal abbreviations, file indicators), collapsible PDF outline, and PDFium reader or details pane.
- **PDF reader**: single-page/continuous modes, page input, in-PDF search, text selection copy, zoom, external open.
- **Omarchy native**: follows the active theme, Hyprland window rounding, and desktop language live.

## Library & config

Omapis finds your library through `~/.config/papis/config`; set `OMAPIS_DB` to point at another SQLite cache. Its own state lives outside the library (respecting `XDG_CONFIG_HOME` / `XDG_STATE_HOME`): pins in `omapis/pins.json`, reading positions in `omapis/reading_state.json`, journal overrides in `omapis/journals.json`.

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

On Arch/Omarchy:

```bash
sudo pacman -S --needed base-devel cmake pkgconf qt6-base qt6-declarative qt6-svg qt6-webengine sqlite
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```

`qt6-webengine` provides Qt PDF (`Qt6::Pdf`); `qt6-svg` supplies the SVG icon engine at runtime.
