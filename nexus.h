/*
 * nexus.h — Central header for the nexus terminal text editor.
 *
 * Defines the EditorState struct (the single source of truth passed
 * explicitly to every module) and all shared enums, constants, and types.
 *
 * Architecture note:
 *   ALL functions in every module accept EditorState* explicitly.
 *   No hidden global state is permitted outside this struct.
 */

#ifndef NEXUS_H
#define NEXUS_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* ─── Version ─────────────────────────────────────────────── */
#define NEXUS_VERSION "1.0.0"
#define NEXUS_TAB_SIZE 4

/* ─── Debug logging ────────────────────────────────────────── */
/* Compile with -DDEBUG_LOG to enable trace output to nexus_debug.log */
#ifdef DEBUG_LOG
#include <stdio.h>
#include <stdarg.h>
extern FILE *g_debug_log;  /* opened in main.c */
/* Static inline so the compiler can apply -Wformat and there are
 * zero variadic-macro pedantic warnings under strict C99.           */
static inline void nexus_log(const char *file, int line,
                               const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static inline void nexus_log(const char *file, int line,
                               const char *fmt, ...)
{
    if (!g_debug_log) return;
    va_list ap;
    fprintf(g_debug_log, "[%s:%d] ", file, line);
    va_start(ap, fmt);
    vfprintf(g_debug_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_debug_log);
    fflush(g_debug_log);
}
#define LOG(...) nexus_log(__func__, __LINE__, __VA_ARGS__)
#else
/* Non-debug path: replace with a proper static inline that the
 * compiler will eliminate entirely at -O2. No variadic macros needed. */
#include <stdarg.h>
static inline void nexus_log(const char *file, int line,
                               const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static inline void nexus_log(const char *file, int line,
                               const char *fmt, ...)
{
    (void)file; (void)line; (void)fmt;
}
#define LOG(...) nexus_log(__func__, __LINE__, __VA_ARGS__)
#endif

/* ─── ANSI rendering overhead estimate (per line) ─────────── */
/*   ~40 bytes for color codes, cursor pos, reset sequences   */
#define ANSI_OVERHEAD 64

/* ─── Highlight types ──────────────────────────────────────── */
typedef enum {
    HL_NORMAL = 0,
    HL_COMMENT,
    HL_MLCOMMENT,
    HL_KEYWORD1,   /* control flow keywords */
    HL_KEYWORD2,   /* type keywords          */
    HL_STRING,
    HL_NUMBER,
    HL_MATCH        /* search match           */
} HighlightType;

/* ─── Editor key codes ──────────────────────────────────────── */
/*
 * Internal key representation after normalization from ReadConsoleInput.
 * Values above 0x10000 are editor-defined virtual codes so they never
 * collide with real Unicode codepoints.
 */
typedef enum {
    KEY_NULL        = 0,
    KEY_CTRL_A      = 1,
    KEY_CTRL_C      = 3,
    KEY_CTRL_D      = 4,
    KEY_CTRL_E      = 5,
    KEY_CTRL_F      = 6,
    KEY_CTRL_H      = 8,
    KEY_TAB         = 9,
    KEY_CTRL_K      = 11,
    KEY_CTRL_L      = 12,
    KEY_ENTER       = 13,
    KEY_CTRL_Q      = 17,
    KEY_CTRL_R      = 18,
    KEY_CTRL_S      = 19,
    KEY_CTRL_U      = 21,
    KEY_CTRL_W      = 23,
    KEY_CTRL_X      = 24,
    KEY_CTRL_Y      = 25,
    KEY_CTRL_Z      = 26,
    KEY_ESC         = 27,
    KEY_BACKSPACE   = 127,

    /* Extended codes — above the Unicode BMP private area */
    KEY_ARROW_LEFT  = 0x10001,
    KEY_ARROW_RIGHT,
    KEY_ARROW_UP,
    KEY_ARROW_DOWN,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_DELETE,
    KEY_CTRL_ARROW_LEFT,
    KEY_CTRL_ARROW_RIGHT,
    KEY_CTRL_ARROW_UP,
    KEY_CTRL_ARROW_DOWN,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_SHIFT_ARROW_LEFT,
    KEY_SHIFT_ARROW_RIGHT,
} EditorKey;

/* ─── Syntax definition ─────────────────────────────────────── */
typedef struct {
    const char  *filetype;          /* e.g. "C/C++"          */
    const char **extensions;        /* e.g. {".c",".h",NULL} */
    const char **keywords1;         /* control-flow words    */
    const char **keywords2;         /* type words            */
    const char  *singleline_comment;       /* e.g. "//"         */
    const char  *multiline_comment_start;  /* block comment start */
    const char  *multiline_comment_end;    /* block comment end   */
    int          flags;
} EditorSyntax;

/* ─── A single row of text ──────────────────────────────────── */
typedef struct {
    int     size;           /* length of chars (excl. NUL)         */
    char   *chars;          /* logical text (heap-allocated)        */
    int     rsize;          /* length of render string              */
    char   *render;         /* expanded-tab / visible render string */
    unsigned char *hl;      /* highlight type per render char       */
    int     hl_open_comment;     /* 1 if this row ends inside a block comment */
    int     prev_hl_open_comment; /* cached value from last highlight pass */
} EditorRow;

/* ─── Undo action types ─────────────────────────────────────── */
typedef enum {
    UD_INSERT_CHAR,
    UD_DELETE_CHAR,
    UD_INSERT_NEWLINE,
    UD_DELETE_NEWLINE,  /* merge rows */
    UD_INSERT_STRING,   /* for future grouping */
    UD_DELETE_STRING,
} UndoType;

/* ─── Single undo record ────────────────────────────────────── */
typedef struct UndoAction {
    UndoType type;
    int      cx, cy;      /* cursor position when action was taken */
    char    *text;        /* heap-allocated; may be NULL for char ops */
    char     ch;          /* for single-char ops                   */
    struct UndoAction *prev; /* undo stack (linked list)           */
    struct UndoAction *next; /* redo stack                         */
} UndoAction;

/* ─── Search state ──────────────────────────────────────────── */
typedef struct {
    char  query[256];
    int   last_match_row;  /* -1 = no match */
    int   last_match_col;
    int   direction;       /* 1 = forward, -1 = backward */
    int   active;          /* 1 while search mode is open */
    /* saved hl for restoring after match highlight clears */
    unsigned char *saved_hl;
    int            saved_hl_row;
} SearchState;

/* ─── Central editor state ──────────────────────────────────── */
typedef struct {
    /* Terminal dimensions */
    int screen_rows;
    int screen_cols;

    /* Cursor position (in logical chars) */
    int cx, cy;

    /* Preferred column for vertical navigation (vim-style) */
    int preferred_cx;

    /* Scroll offsets */
    int row_offset;  /* first visible row index */
    int col_offset;  /* first visible column index */

    /* Text buffer */
    int        num_rows;
    int        row_cap;    /* allocated capacity of rows[]   */
    EditorRow *rows;

    /* File metadata */
    char  filename[512];
    int   dirty;           /* 1 if unsaved changes exist    */

    /* Syntax */
    EditorSyntax *syntax;

    /* Undo/redo */
    UndoAction *undo_head; /* top of undo stack */
    UndoAction *redo_head; /* top of redo stack */

    /* Input handles */
    HANDLE h_in;           /* Console input handle           */
    HANDLE h_out;          /* Console output handle          */

    /* Saved console modes for restoration */
    DWORD  orig_in_mode;
    DWORD  orig_out_mode;

    /* Append buffer for rendering (preallocated) */
    char  *abuf;
    int    abuf_len;
    int    abuf_cap;

    /* Search/replace */
    SearchState search;

    /* Status message */
    char status_msg[256];
    time_t status_msg_time;
} EditorState;

/* ─── Module forward declarations ─────────────────────────── */
/* (each module's own header provides the full declarations)   */

#endif /* NEXUS_H */
