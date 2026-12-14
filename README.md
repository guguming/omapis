# Omapis

A minimal, keyboard-first three-pane literature browser for [Papis](https://github.com/papis/papis), built for Omarchy with C++ and Qt Quick.

- **Read-only by design**: reads your existing Papis SQLite cache (`database-backend = sqlite`) without locking or duplicating data, and watches the database for live reloads whenever `papis` or an AI agent updates your library.
- **Three-pane layout**: collapsible collection tree (with an **Include subfolders** toggle), compact two-line paper list prioritizing year and journal abbreviation / university, and an asynchronous `poppler-qt6` PDF preview with metadata fallback.
- **Native Omarchy integration**: follows the active Omarchy theme (light or dark), Hyprland window rounding, and desktop language live.

## Shortcuts

| Key | Action |
| :--- | :--- |
| `j` / `k` or `↓` / `↑` | Move selection or scroll PDF |
| `h` / `l` or `←` / `→` | Switch pane or expand/collapse collection |
| `Tab` / `Shift+Tab` | Cycle active pane |
| `/` or `Ctrl+F` | Search papers |
| `s` | Toggle include subfolders |
| `o` or `Enter` | Open PDF externally (`sioyek` / `xdg-open`) |
| `i` | Toggle paper details / PDF preview |
| `+` / `-` / `0` | Zoom PDF in / out / fit width |
| `Space` / `PgDn` / `PgUp` | Page through PDF |
| `[` / `]` | Show or hide left / right pane |
| `r` | Reload Papis database |
| `?` | Show or hide shortcuts |
| `q` or `Ctrl+Q` | Quit |

## Build & Install

```bash
./bin/build
./bin/test
cmake --install build --prefix ~/.local
```
