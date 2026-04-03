# Nexus — Terminal Text Editor
### A high-performance, modeless text editor written in pure C for Windows

---

## Build Status
✅ **Zero warnings. Zero errors.**
Compiled with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wmissing-prototypes` on MinGW GCC 6.3.0 (Windows native).

---

## Build Instructions

### Option A — GCC directly
```bash
gcc -std=c99 -Wall -Wextra -O2 -o nexus.exe \
    main.c terminal.c buffer.c syntax.c history.c \
    input.c editor.c render.c -lkernel32
```

### Option B — Makefile
```bash
make              # release build  →  nexus.exe
make debug        # debug build    →  nexus.exe + nexus_debug.log tracing
make clean        # remove all artifacts
```

### Option C — Batch script (no make required)
```bash
build.bat         # release
build.bat debug   # debug with LOG() tracing
build.bat clean
```

> [!IMPORTANT]
> Requires **Windows 10 build 1607+** or **Windows 11** for Virtual Terminal Processing.
> Works in **Windows Terminal**, **ConEmu**, **Windows Console Host** (v2).
> Nexus performs a **hard fail** with a clear message if VT processing is unavailable — downgrading gracefully is not architecturally possible since ANSI sequences are fundamental to the renderer.

---

## Usage

```bash
nexus.exe                  # empty buffer
nexus.exe myfile.c         # open existing file
nexus.exe newfile.txt      # create new file (saved on Ctrl+S)
```

---

## Keybinding Reference

### Navigation

| Key | Action |
|---|---|
| `↑ ↓ ← →` | Move cursor |
| `Ctrl+← / Ctrl+→` | Jump to previous / next word boundary |
| `Home` / `End` | Start / end of current line |
| `Page Up` / `Page Down` | Scroll one full screen |
| `Ctrl+U` | Jump to top of file |
| `Ctrl+D` | Jump to bottom of file |

### Editing

| Key | Action |
|---|---|
| Any printable key | Insert character at cursor |
| `Enter` | Split line / insert newline |
| `Tab` | Insert soft tab (4 spaces) |
| `Backspace` | Delete character to the left; merge rows if at column 0 |
| `Delete` | Delete character at cursor |
| `Ctrl+K` | Delete entire current line |

### File Operations

| Key | Action |
|---|---|
| `Ctrl+S` | Save (prompts for filename if buffer is unnamed) |
| `Ctrl+W` | Save As (enter a new filename) |
| `Ctrl+Q` | Quit (requests confirmation once if there are unsaved changes) |

### Search

| Key | Action |
|---|---|
| `Ctrl+F` | Open incremental search prompt |
| `↑ / ↓` *(in search)* | Previous / next match |
| `Enter` | Confirm and stay at match |
| `Escape` | Cancel search, restore original cursor position |

### History

| Key | Action |
|---|---|
| `Ctrl+Z` | Undo last action |
| `Ctrl+Y` | Redo last undone action |

### Misc

| Key | Action |
|---|---|
| `Ctrl+L` | Force full screen refresh |
| `Escape` | Cancel current prompt |
| `F1–F5` | Reserved for future use |

---

## Architecture Overview

### Design Philosophy
> *Clarity over cleverness. Every function is small and composable. Every module has one owner. No hidden globals.*

The entire editor state lives in a single `EditorState` struct, passed **explicitly** to every function in every module. This makes data flow transparent, testable, and free of hidden coupling.

---

### Buffer Design — Array of Lines

Each line is an independently heap-allocated `EditorRow`:

```c
typedef struct {
    int            size;               // logical char count (excl. NUL)
    char          *chars;              // heap-allocated logical text
    int            rsize;              // rendered char count (tabs expanded)
    char          *render;             // visual representation for display
    unsigned char *hl;                 // per-render-char HighlightType
    int            hl_open_comment;    // multiline comment state at row end
    int            prev_hl_open_comment; // cached for cascade detection
} EditorRow;
```

**Why Array-of-Lines over Gap Buffer or Piece Table?**

| Criterion | Array-of-Lines | Gap Buffer | Piece Table |
|---|---|---|---|
| Random line access | **O(1)** | O(n) | O(log n) |
| Line-level rendering | **Native** | Requires scan | Requires scan |
| Syntax per-line | **Trivial** | Complex | Complex |
| Insert at cursor | O(1) amortised | **O(1)** | O(log n) |
| Large file load | Row-by-row | Single alloc | Two-piece |

Terminal editors are inherently line-oriented. O(1) row access is essential for scrolling, syntax highlighting, and status bar updates. The tradeoff — slightly slower single-character insert than a gap buffer — is imperceptible at human typing speeds.

**Exponential growth:** `row_cap *= 2` guarantees amortised O(1) row insertion, preventing O(n²) behaviour on large pastes.

---

### Module Map

```
nexus.h          ← Central EditorState + all shared types & enums
  │
  ├── terminal.c/h  ← Console raw mode, VT enable, crash-safe restore
  ├── buffer.c/h    ← Array-of-lines, tab expansion, file I/O
  ├── syntax.c/h    ← C/C++ highlighting, per-row hl[], comment cascade
  ├── history.c/h   ← Single-action undo/redo linked-list stack
  ├── input.c/h     ← ReadConsoleInput key normalization, resize events
  ├── editor.c/h    ← Cursor movement, editing ops, search, key dispatcher
  ├── render.c/h    ← Pre-allocated abuf, full-frame render, gutter
  └── main.c        ← Entry point and event loop
```

**Memory ownership rules:**
| Module | Owns |
|---|---|
| `buffer.c` | `row->chars`, `row->render`, `row->hl`, `E->rows[]` array |
| `render.c` | `E->abuf` (append buffer) |
| `history.c` | All `UndoAction` nodes and their `text` fields |
| `editor.c` | `E->search.saved_hl` (search match snapshot) |

---

### Rendering Pipeline

Every frame is a full redraw, assembled into a pre-allocated append buffer and flushed in a **single `WriteConsoleA` call** — zero partial updates, zero flicker.

```
render_screen(E)
 │
 ├─ editor_scroll(E)         ← adjust row/col offsets to keep cursor visible
 ├─ E->abuf_len = 0          ← reset buffer (reuse allocation, no malloc)
 ├─ "\x1b[?25l"              ← hide cursor before drawing
 ├─ "\x1b[H"                 ← move to top-left (explicit reset)
 │
 ├─ for each visible row:
 │    ├─ "\x1b[K"            ← erase to end-of-line (clean background)
 │    ├─ gutter              ← right-aligned line number in dim grey
 │    └─ text content        ← syntax color state machine (emit ANSI only on change)
 │
 ├─ status bar               ← reversed-video: filename, filetype, line/col
 ├─ message bar              ← status messages (5s timeout) or keybinding hint
 ├─ "\x1b[row;colH"          ← explicit cursor reposition (prevents desyncs)
 ├─ "\x1b[?25h"              ← show cursor
 └─ WriteConsoleA(abuf)      ← single flush
```

**abuf preallocation:**
```
capacity = (screen_rows + 2) × (screen_cols + ANSI_OVERHEAD)
```
Sized at startup and grown automatically on `WINDOW_BUFFER_SIZE_EVENT` — no allocation inside the render loop under normal conditions.

---

### Input Handling

Uses `ReadConsoleInput` **exclusively** — a blocking system call that keeps CPU usage at zero when the editor is idle. No escape-sequence parser. No polling loop.

```
ReadConsoleInput(h_in, &rec, 1, &n_read)
  │
  ├─ KEY_EVENT (bKeyDown == TRUE)
  │    ├─ VK_UP/DOWN/LEFT/RIGHT  → KEY_ARROW_*
  │    ├─ VK_HOME/END/PRIOR/NEXT → KEY_HOME/END/PAGE_*
  │    ├─ VK_DELETE/BACK/RETURN  → KEY_DELETE/BACKSPACE/ENTER
  │    ├─ Ctrl + letter          → KEY_CTRL_A … KEY_CTRL_Z
  │    └─ Printable UnicodeChar  → raw codepoint
  │
  ├─ WINDOW_BUFFER_SIZE_EVENT
  │    └─ update screen_rows/cols, realloc abuf, return KEY_NULL (triggers redraw)
  │
  └─ All other events → ignored
```

Modifier state (Ctrl/Shift/Alt) read directly from `dwControlKeyState` — no guesswork.

---

### Undo / Redo (Phase 1 — Single-Action)

```
undo_head → [N] → [N-1] → [N-2] → ... → NULL
redo_head → [N+1] → [N+2] → ... → NULL
```

Every reversible edit pushes one `UndoAction` node containing the exact cursor position and data needed for its inverse:

| Action | Inverse |
|---|---|
| `INSERT_CHAR` | Delete the inserted char at (cx, cy) |
| `DELETE_CHAR` | Re-insert the deleted char at (cx, cy) |
| `INSERT_NEWLINE` | Merge row cy+1 back into row cy |
| `DELETE_NEWLINE` | Re-split row cy at saved split point |

On any new edit, the redo stack is cleared (future is invalidated).
Row splits and merges store the full split-off text so they are **exactly reversible** with no approximation.

---

### Syntax Highlighting

- **Per-row `hl[]` array** — parallel to `render[]`, same length, each byte is a `HighlightType` enum value.
- **Lazy computation** — `hl` is built on the row's first render. Any call to `buffer_row_update()` frees it, forcing recomputation next frame.
- **Multi-line comment cascade** — each row tracks `hl_open_comment` (current) and `prev_hl_open_comment` (last computed). If they differ after highlighting, row N+1 is re-highlighted recursively until the state stabilises (typically 1–2 rows past a `*/`).
- **Render color state machine** — ANSI color sequences are emitted only when `HighlightType` changes between characters, minimising output bytes.

**Supported:** C, C++ (`.c`, `.h`, `.cpp`, `.cxx`, `.cc`, `.hpp`, `.hxx`)
**Adding a language:** Add an `EditorSyntax` entry to `s_syntaxes[]` in `syntax.c` — no other changes needed.

---

### Crash Safety

Terminal state is restored on **all** exit paths:

| Event | Handler |
|---|---|
| Normal `return` from `main()` | `atexit(terminal_restore)` |
| `Ctrl+C` | `SetConsoleCtrlHandler` → `terminal_restore()` then default handler |
| Window close button | `SetConsoleCtrlHandler` (CTRL_CLOSE_EVENT) |
| System logoff / shutdown | `SetConsoleCtrlHandler` (CTRL_LOGOFF_EVENT / CTRL_SHUTDOWN_EVENT) |

`terminal_restore()` is **idempotent** — guarded by an `s_raw_active` flag so double-calls are safe.

---

## File Tree

```
ceditor/
├── nexus.h        ← Central state, all types/enums, LOG() inline
├── terminal.c/h   ← Console raw mode, VT flags, crash-safe restore
├── buffer.c/h     ← Array-of-lines text engine, tab expansion, file I/O
├── syntax.c/h     ← C/C++ highlighter, per-row hl[], comment propagation
├── history.c/h    ← Phase-1 undo/redo stack
├── input.c/h      ← ReadConsoleInput, key normalisation, resize events
├── editor.c/h     ← Cursor, editing ops, preferred_col, incremental search
├── render.c/h     ← Full-frame renderer, preallocated abuf, gutter, bars
├── main.c         ← Entry point, init sequence, event loop
├── Makefile       ← make / make debug / make clean
└── build.bat      ← Batch build for environments without make
```

---

## Future Improvements

| Area | Idea |
|---|---|
| **Undo grouping** | Phase 2: coalesce consecutive same-type inserts into one macro action |
| **Dirty-region rendering** | Per-row dirty flags — skip unchanged rows for sub-1ms frames on large files |
| **Multiple buffers** | Tab bar with multiple open files |
| **Config file** | `~/.nexus` or `nexus.conf` — tab size, color scheme, key rebinds |
| **More languages** | Python, Rust, JS, Markdown, JSON — add to `s_syntaxes[]` in `syntax.c` |
| **Mouse support** | `ENABLE_MOUSE_INPUT` via `MOUSE_EVENT` records in `ReadConsoleInput` |
| **Selection + clipboard** | Visual selection region + `SetClipboardData` / `GetClipboardData` |
| **Unicode** | UTF-8 full support via `MultiByteToWideChar` for multi-byte characters |
| **LSP client** | Language Server Protocol over stdin/stdout for completion and diagnostics |
| **Plugin system** | Dynamic `.dll` loading keyed to `EditorState*` for custom commands |
