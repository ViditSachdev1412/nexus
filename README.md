# Nexus

> A fast, modeless terminal text editor written in pure C for Windows.


Nexus is a keyboard-driven terminal text editor built from scratch in pure C — no heavy dependencies, no runtime bloat. It targets daily use for C/C++ development with syntax highlighting, incremental search, undo/redo, and a flicker-free rendering pipeline.

---

## Features

- **Modeless editing** — start typing immediately, no mode switching
- **Syntax highlighting** — C and C++ out of the box
- **Incremental search** — real-time match highlighting with `Ctrl+F`
- **Undo / Redo** — full history via `Ctrl+Z` / `Ctrl+Y`
- **Line numbers** — always-visible gutter
- **Flicker-free rendering** — full frame assembled in a pre-allocated buffer, flushed in a single `WriteConsoleA` call
- **Zero CPU at idle** — blocking `ReadConsoleInput`, no polling
- **Crash-safe** — terminal state restored on exit, Ctrl+C, window close, and system shutdown
- **Zero warnings** — compiled clean under `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wmissing-prototypes`

---

## Requirements

- **Windows 10 build 1607+** or **Windows 11**
- **Windows Terminal**, **ConEmu**, or **Windows Console Host v2**
- **MinGW GCC** (for building from source)

> Nexus requires Virtual Terminal Processing support. It will hard-fail with a clear message if unavailable — ANSI sequences are fundamental to the renderer and graceful degradation is not possible.

---

## Installation

### Download (pre-built)

Grab the latest `nexus.exe` from the [Releases](../../releases) page and run it directly — no installation needed.

### Build from source

**Option A — GCC directly**
```bash
gcc -std=c99 -Wall -Wextra -O2 -o nexus.exe \
    main.c terminal.c buffer.c syntax.c history.c \
    input.c editor.c render.c -lkernel32
```

**Option B — Makefile**
```bash
make              # release build
make debug        # debug build with LOG() tracing → nexus_debug.log
make clean        # remove build artifacts
```

**Option C — Batch script**
```bat
build.bat         # release
build.bat debug   # debug
build.bat clean
```

---

## Usage

```bash
nexus.exe                  # open empty buffer
nexus.exe myfile.c         # open existing file
nexus.exe newfile.txt      # create new file (saved on Ctrl+S)
```

---

## Keybindings

### Navigation
| Key | Action |
|-----|--------|
| `↑ ↓ ← →` | Move cursor |
| `Ctrl+← / Ctrl+→` | Jump word boundary |
| `Home` / `End` | Start / end of line |
| `Page Up` / `Page Down` | Scroll full screen |
| `Ctrl+U` | Jump to top |
| `Ctrl+D` | Jump to bottom |

### Editing
| Key | Action |
|-----|--------|
| Any printable key | Insert character |
| `Enter` | Split line / insert newline |
| `Tab` | Insert soft tab (4 spaces) |
| `Backspace` | Delete left / merge rows |
| `Delete` | Delete at cursor |
| `Ctrl+K` | Delete entire line |

### File
| Key | Action |
|-----|--------|
| `Ctrl+S` | Save (prompts filename if unnamed) |
| `Ctrl+W` | Save As |
| `Ctrl+Q` | Quit (confirms if unsaved changes) |

### Search
| Key | Action |
|-----|--------|
| `Ctrl+F` | Open incremental search |
| `↑ / ↓` *(in search)* | Previous / next match |
| `Enter` | Confirm, stay at match |
| `Escape` | Cancel, restore cursor |

### History
| Key | Action |
|-----|--------|
| `Ctrl+Z` | Undo |
| `Ctrl+Y` | Redo |

### Misc
| Key | Action |
|-----|--------|
| `Ctrl+L` | Force full screen refresh |
| `Escape` | Cancel current prompt |

---

## Architecture

Nexus is structured as a set of focused modules, each with a single owner. All state lives in one `EditorState` struct passed explicitly to every function — no hidden globals.

```
nexus.h          ← Central EditorState + all shared types & enums
  │
  ├── terminal.c/h  ← Raw mode, VT enable, crash-safe restore
  ├── buffer.c/h    ← Array-of-lines text engine, tab expansion, file I/O
  ├── syntax.c/h    ← C/C++ highlighting, per-row hl[], comment cascade
  ├── history.c/h   ← Undo/redo linked-list stack
  ├── input.c/h     ← ReadConsoleInput key normalization, resize events
  ├── editor.c/h    ← Cursor movement, editing ops, incremental search
  ├── render.c/h    ← Full-frame renderer, preallocated abuf, gutter
  └── main.c        ← Entry point and event loop
```

For a detailed breakdown of design decisions, see [walkthrough.md](walkthrough.md).

---

## Roadmap

- [ ] Undo grouping (coalesce consecutive inserts)
- [ ] Windows clipboard integration (`Ctrl+C` / `Ctrl+V`)
- [ ] Search and replace
- [ ] Multiple open buffers / tab bar
- [ ] More syntax languages (Python, Rust, JS, Markdown)
- [ ] Mouse support
- [ ] UTF-8 / Unicode
- [ ] Config file (`nexus.conf`)
- [ ] LSP client

---

## License

MIT — see [LICENSE](LICENSE)
