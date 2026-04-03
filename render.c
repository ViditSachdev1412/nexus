/*
 * render.c — Full-redraw renderer for nexus.
 *
 * Append Buffer (abuf):
 *   All output is first assembled into E->abuf (a pre-allocated char array)
 *   and flushed in a single WriteConsoleA call. This eliminates the partial-
 *   update flicker that would occur with multiple small writes.
 *
 *   abuf_append() asserts that we never exceed the preallocated capacity.
 *   If we somehow do (e.g. after a terminal resize race), it falls back to
 *   a safe extend rather than crashing.
 *
 * Gutter:
 *   Line numbers are rendered in a right-aligned gutter. The gutter width
 *   is calculated once per frame from the number of digits in num_rows.
 *   Minimum gutter width is 4 (for files with <1000 lines).
 *
 * Syntax colors:
 *   Colors are applied per-character from row->hl[]. A state machine
 *   tracks the current_hl to emit color-change sequences only when the
 *   highlight type changes (avoiding redundant ANSI codes).
 */

#include "render.h"
#include "editor.h"
#include "buffer.h"
#include "syntax.h"
#include "terminal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ─── Append buffer helpers ───────────────────────────────── */

static void abuf_append(EditorState *E, const char *s, int len)
{
    /* Grow if needed (should rarely happen after render_init) */
    if (E->abuf_len + len > E->abuf_cap) {
        int new_cap = (E->abuf_cap + len) * 2;
        char *nb = realloc(E->abuf, (size_t)new_cap);
        if (!nb) return;
        E->abuf     = nb;
        E->abuf_cap = new_cap;
        LOG("render: abuf grew to %d bytes", new_cap);
    }
    memcpy(E->abuf + E->abuf_len, s, (size_t)len);
    E->abuf_len += len;
}

static void abuf_appendstr(EditorState *E, const char *s)
{
    abuf_append(E, s, (int)strlen(s));
}

/* ─── render_init ─────────────────────────────────────────── */
void render_init(EditorState *E)
{
    /*
     * Pre-allocate to (screen_rows + 2) * (screen_cols + ANSI_OVERHEAD).
     * The +2 accounts for the status bar and message bar rows.
     */
    int cap = (E->screen_rows + 2) * (E->screen_cols + ANSI_OVERHEAD);
    E->abuf     = malloc((size_t)cap);
    E->abuf_cap = cap;
    E->abuf_len = 0;
    if (!E->abuf) { perror("render_init: abuf malloc"); exit(EXIT_FAILURE); }
    LOG("render_init: abuf preallocated %d bytes", cap);
}

/* ─── Gutter width calculation ────────────────────────────── */
static int gutter_width(int num_rows)
{
    int w = 1, n = num_rows;
    while (n >= 10) { w++; n /= 10; }
    return w < 4 ? 4 : w; /* minimum 4 digits */
}

/* ─── Draw a single text row ──────────────────────────────── */
static void draw_row(EditorState *E, int file_row, int gutter_w)
{
    char   tmp[32];
    int    len;

    /* ── Gutter: line number ── */
    /* Dim grey for line numbers */
    abuf_appendstr(E, "\x1b[38;5;239m");
    len = snprintf(tmp, sizeof(tmp), "%*d ", gutter_w, file_row + 1);
    abuf_append(E, tmp, len);
    abuf_appendstr(E, "\x1b[0m"); /* reset after gutter */

    if (file_row >= E->num_rows) {
        /* Rows past the end of the file — show tilde */
        abuf_appendstr(E, "\x1b[38;5;236m~\x1b[0m");
        return;
    }

    EditorRow *row = &E->rows[file_row];

    /* Ensure syntax is applied */
    if (!row->hl && E->syntax)
        syntax_highlight_row(E, file_row);

    /*
     * Render only the portion of the row visible in the scroll window.
     * col_offset is in render-column units.
     * We never modify row->render or row->chars — only our view of them changes.
     */
    int rx_start = E->col_offset;
    int rx_end   = E->col_offset + E->screen_cols - gutter_w - 1;

    int    current_hl = HL_NORMAL;
    int    prev_col_reset = 0; /* track whether we emitted reset */

    for (int rx = rx_start; rx < row->rsize && rx <= rx_end; rx++) {
        char c    = row->render[rx];
        int  hl   = row->hl ? (int)row->hl[rx] : HL_NORMAL;

        /* Emit color change sequence only when highlight type changes */
        if (hl != current_hl) {
            if (current_hl != HL_NORMAL)
                abuf_appendstr(E, syntax_reset_color());
            if (hl != HL_NORMAL)
                abuf_appendstr(E, syntax_color((HighlightType)hl));
            current_hl = hl;
            prev_col_reset = (hl == HL_NORMAL);
        }

        abuf_append(E, &c, 1);
    }

    /* Always reset color at end of row to prevent bleed into gutter */
    if (current_hl != HL_NORMAL)
        abuf_appendstr(E, syntax_reset_color());
    (void)prev_col_reset;
}

/* ─── Draw status bar ─────────────────────────────────────── */
static void draw_status_bar(EditorState *E, int gutter_w)
{
    (void)gutter_w;
    /* Inverted colors for status bar */
    abuf_appendstr(E, "\x1b[7m"); /* reverse video */

    char left[128], right[64];
    const char *filetype = E->syntax ? E->syntax->filetype : "plain text";
    const char *modified = E->dirty ? " [+]" : "";

    int left_len = snprintf(left, sizeof(left),
                            " %.50s%s — %s",
                            E->filename[0] ? E->filename : "[No Name]",
                            modified, filetype);

    int right_len = snprintf(right, sizeof(right),
                             "%d/%d  %d:%d ",
                             E->cy + 1, E->num_rows,
                             E->cy + 1, E->cx + 1);

    /* Truncate left side if too long */
    if (left_len > E->screen_cols - right_len)
        left_len = E->screen_cols - right_len;
    if (left_len < 0) left_len = 0;

    abuf_append(E, left, left_len);

    /* Pad middle */
    int pad = E->screen_cols - left_len - right_len;
    for (int i = 0; i < pad; i++) abuf_append(E, " ", 1);

    abuf_append(E, right, right_len);
    abuf_appendstr(E, "\x1b[m"); /* end reverse video */
}

/* ─── Draw message bar ────────────────────────────────────── */
static void draw_message_bar(EditorState *E)
{
    /* Clear the message bar line */
    abuf_appendstr(E, "\x1b[K");

    if (E->status_msg[0] && time(NULL) - E->status_msg_time < 5) {
        /* Dim the message slightly */
        abuf_appendstr(E, "\x1b[38;5;252m");
        int len = (int)strlen(E->status_msg);
        if (len > E->screen_cols) len = E->screen_cols;
        abuf_append(E, E->status_msg, len);
        abuf_appendstr(E, "\x1b[0m");
    } else {
        /* No active message: show keybinding hint */
        const char *hint = "Ctrl+S Save  Ctrl+Q Quit  Ctrl+F Find  "
                           "Ctrl+Z Undo  Ctrl+Y Redo  Ctrl+K Del Line";
        int hlen = (int)strlen(hint);
        if (hlen > E->screen_cols) hlen = E->screen_cols;
        abuf_appendstr(E, "\x1b[38;5;238m");
        abuf_append(E, hint, hlen);
        abuf_appendstr(E, "\x1b[0m");
    }
}

/* ─── render_screen ───────────────────────────────────────── */
void render_screen(EditorState *E)
{
    /* Update scroll offsets so cursor stays in view */
    editor_scroll(E);

    /* Reset abuf to empty (reuse allocation) */
    E->abuf_len = 0;

    int gw = gutter_width(E->num_rows > 0 ? E->num_rows : 1);

    /* ── 1. Hide cursor to prevent flicker during draw ── */
    abuf_appendstr(E, "\x1b[?25l");

    /* ── 2. Move to top-left of terminal ── */
    abuf_appendstr(E, "\x1b[H");

    /* ── 3. Draw each visible text row ── */
    for (int y = 0; y < E->screen_rows; y++) {
        int file_row = y + E->row_offset;

        /* Erase to end of line before drawing (clean background) */
        abuf_appendstr(E, "\x1b[K");

        draw_row(E, file_row, gw);

        /* Move to next line */
        abuf_appendstr(E, "\r\n");
    }

    /* ── 4. Status bar ── */
    draw_status_bar(E, gw);
    abuf_appendstr(E, "\r\n");

    /* ── 5. Message bar ── */
    draw_message_bar(E);

    /* ── 6. Reposition cursor ──
     *
     * Compute the terminal row/col for the logical cursor (E->cx, E->cy).
     * rx = rendered x position (after tab expansion)
     * Terminal uses 1-based coordinates.
     */
    int rx = 0;
    if (E->cy < E->num_rows)
        rx = buffer_cx_to_rx(&E->rows[E->cy], E->cx);

    int term_row = (E->cy - E->row_offset) + 1;
    int term_col = (rx - E->col_offset) + gw + 1 + 1; /* +gw for gutter, +1 for 1-based */

    char pos[32];
    int pos_len = snprintf(pos, sizeof(pos), "\x1b[%d;%dH", term_row, term_col);
    abuf_append(E, pos, pos_len);

    /* ── 7. Show cursor ── */
    abuf_appendstr(E, "\x1b[?25h");

    /* ── 8. Single flush to console ── */
    terminal_write(E, E->abuf, E->abuf_len);

    LOG("render_screen: flushed %d bytes, cursor at term(%d,%d)",
        E->abuf_len, term_row, term_col);
}
