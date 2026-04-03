/*
 * editor.c — Core editing logic for nexus.
 *
 * Cursor invariant is maintained after every mutation:
 *   cy ∈ [0, num_rows]
 *   cx ∈ [0, rows[cy].size]  (0 when cy == num_rows)
 *
 * preferred_cx:
 *   Updated on horizontal move or character insert/delete.
 *   Restored on vertical move to prevent horizontal drift
 *   when traversing lines of differing lengths.
 *
 * Word-boundary definition for Ctrl+Arrow:
 *   A word boundary is where the character class changes between:
 *     - whitespace
 *     - alphanumeric / underscore (identifier chars)
 *     - other punctuation
 */

#include "editor.h"
#include "buffer.h"
#include "history.h"
#include "render.h"
#include "input.h"
#include "syntax.h"
#include "terminal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <time.h>

/* ─── editor_init ─────────────────────────────────────────── */
void editor_init(EditorState *E)
{
    E->cx = E->cy           = 0;
    E->preferred_cx         = 0;
    E->row_offset           = 0;
    E->col_offset           = 0;
    E->num_rows             = 0;
    E->row_cap              = 0;
    E->rows                 = NULL;
    E->filename[0]          = '\0';
    E->dirty                = 0;
    E->syntax               = NULL;
    E->undo_head            = NULL;
    E->redo_head            = NULL;
    E->abuf                 = NULL;
    E->abuf_len             = 0;
    E->abuf_cap             = 0;
    E->status_msg[0]        = '\0';
    E->status_msg_time      = 0;
    E->search.last_match_row = -1;
    E->search.last_match_col = -1;
    E->search.direction      = 1;
    E->search.active         = 0;
    E->search.saved_hl       = NULL;
    E->search.saved_hl_row   = -1;
    E->search.query[0]       = '\0';
}

/* ─── editor_free ─────────────────────────────────────────── */
void editor_free(EditorState *E)
{
    buffer_free(E);
    history_free(E);
    free(E->search.saved_hl);
    E->search.saved_hl = NULL;
    free(E->abuf);
    E->abuf     = NULL;
    E->abuf_cap = 0;
    E->abuf_len = 0;
}

/* ─── editor_set_status ───────────────────────────────────── */
void editor_set_status(EditorState *E, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E->status_msg, sizeof(E->status_msg), fmt, ap);
    va_end(ap);
    E->status_msg_time = time(NULL);
}

/* ─── Clamp cursor to valid position ─────────────────────── */
static void clamp_cx(EditorState *E)
{
    int max_cx = (E->cy < E->num_rows) ? E->rows[E->cy].size : 0;
    if (E->cx < 0)      E->cx = 0;
    if (E->cx > max_cx) E->cx = max_cx;
}

/* ─── editor_scroll ───────────────────────────────────────── */
void editor_scroll(EditorState *E)
{
    /* Compute render-x (accounts for tab expansion) */
    int rx = 0;
    if (E->cy < E->num_rows)
        rx = buffer_cx_to_rx(&E->rows[E->cy], E->cx);

    /* Vertical scroll */
    if (E->cy < E->row_offset)
        E->row_offset = E->cy;
    if (E->cy >= E->row_offset + E->screen_rows)
        E->row_offset = E->cy - E->screen_rows + 1;

    /* Clamp row_offset to valid range */
    if (E->row_offset < 0) E->row_offset = 0;
    int max_row_off = E->num_rows > E->screen_rows
                    ? E->num_rows - E->screen_rows : 0;
    if (E->row_offset > max_row_off) E->row_offset = max_row_off;

    /* Horizontal scroll */
    if (rx < E->col_offset)
        E->col_offset = rx;
    if (rx >= E->col_offset + E->screen_cols)
        E->col_offset = rx - E->screen_cols + 1;
    if (E->col_offset < 0) E->col_offset = 0;
}

/* ─── Word-boundary classification ───────────────────────── */
typedef enum { WC_SPACE, WC_IDENT, WC_PUNCT } WordClass;

static WordClass char_class(char c)
{
    if (isspace((unsigned char)c))                   return WC_SPACE;
    if (isalnum((unsigned char)c) || c == '_')       return WC_IDENT;
    return WC_PUNCT;
}

/* ─── editor_move_cursor ──────────────────────────────────── */
void editor_move_cursor(EditorState *E, int key)
{
    EditorRow *row = (E->cy < E->num_rows) ? &E->rows[E->cy] : NULL;

    switch (key) {
        case KEY_ARROW_LEFT:
            if (E->cx > 0) {
                E->cx--;
            } else if (E->cy > 0) {
                /* Wrap to end of previous line */
                E->cy--;
                E->cx = E->rows[E->cy].size;
            }
            E->preferred_cx = E->cx;
            break;

        case KEY_ARROW_RIGHT:
            if (row && E->cx < row->size) {
                E->cx++;
            } else if (row && E->cx == row->size && E->cy < E->num_rows - 1) {
                /* Wrap to start of next line */
                E->cy++;
                E->cx = 0;
            }
            E->preferred_cx = E->cx;
            break;

        case KEY_ARROW_UP:
            if (E->cy > 0) E->cy--;
            /* Restore preferred column, clamped to new row length */
            E->cx = E->preferred_cx;
            clamp_cx(E);
            break;

        case KEY_ARROW_DOWN:
            if (E->cy < E->num_rows) E->cy++;
            E->cx = E->preferred_cx;
            clamp_cx(E);
            break;

        case KEY_HOME:
            E->cx = 0;
            E->preferred_cx = 0;
            break;

        case KEY_END:
            E->cx = row ? row->size : 0;
            E->preferred_cx = E->cx;
            break;

        case KEY_PAGE_UP: {
            int times = E->screen_rows;
            while (times-- > 0 && E->cy > 0) E->cy--;
            E->cx = E->preferred_cx;
            clamp_cx(E);
            break;
        }

        case KEY_PAGE_DOWN: {
            int times = E->screen_rows;
            while (times-- > 0 && E->cy < E->num_rows) E->cy++;
            E->cx = E->preferred_cx;
            clamp_cx(E);
            break;
        }

        /* ── Ctrl+Left: jump to start of previous word ── */
        case KEY_CTRL_ARROW_LEFT: {
            if (E->cx == 0 && E->cy > 0) {
                E->cy--;
                E->cx = E->rows[E->cy].size;
            }
            row = (E->cy < E->num_rows) ? &E->rows[E->cy] : NULL;
            if (row) {
                /* Skip trailing whitespace, then skip the word */
                while (E->cx > 0 && char_class(row->chars[E->cx - 1]) == WC_SPACE)
                    E->cx--;
                WordClass wc = E->cx > 0 ? char_class(row->chars[E->cx - 1]) : WC_SPACE;
                while (E->cx > 0 && char_class(row->chars[E->cx - 1]) == wc)
                    E->cx--;
            }
            E->preferred_cx = E->cx;
            break;
        }

        /* ── Ctrl+Right: jump to start of next word ── */
        case KEY_CTRL_ARROW_RIGHT: {
            row = (E->cy < E->num_rows) ? &E->rows[E->cy] : NULL;
            if (row) {
                /* Skip current word */
                WordClass wc = E->cx < row->size
                             ? char_class(row->chars[E->cx]) : WC_SPACE;
                while (E->cx < row->size && char_class(row->chars[E->cx]) == wc)
                    E->cx++;
                /* Skip whitespace */
                while (E->cx < row->size && char_class(row->chars[E->cx]) == WC_SPACE)
                    E->cx++;
            }
            if (E->cx == (row ? row->size : 0) && E->cy < E->num_rows - 1) {
                E->cy++;
                E->cx = 0;
            }
            E->preferred_cx = E->cx;
            break;
        }

        default:
            break;
    }

    /* Final clamp after any move */
    clamp_cx(E);
}

/* ─── editor_insert_char ──────────────────────────────────── */
void editor_insert_char(EditorState *E, char c)
{
    /* If cursor is past the last row, append a blank row first */
    if (E->cy == E->num_rows)
        buffer_insert_row(E, E->num_rows, "", 0);

    history_push_insert_char(E, E->cx, E->cy, c);
    buffer_row_insert_char(&E->rows[E->cy], E->cx, c);
    syntax_highlight_row(E, E->cy);
    E->cx++;
    E->preferred_cx = E->cx;
    E->dirty = 1;
}

/* ─── editor_insert_tab ───────────────────────────────────── */
void editor_insert_tab(EditorState *E)
{
    /* Soft tabs: insert spaces to next tab stop */
    int spaces = NEXUS_TAB_SIZE - (E->cx % NEXUS_TAB_SIZE);
    for (int i = 0; i < spaces; i++)
        editor_insert_char(E, ' ');
}

/* ─── editor_insert_newline ───────────────────────────────── */
void editor_insert_newline(EditorState *E)
{
    if (E->cy == E->num_rows) {
        /* Cursor is on the virtual empty line below last row */
        buffer_insert_row(E, E->num_rows, "", 0);
        history_push_insert_newline(E, E->cx, E->cy);
        E->cy++;
        E->cx = 0;
        E->preferred_cx = 0;
        return;
    }

    history_push_insert_newline(E, E->cx, E->cy);

    EditorRow *row = &E->rows[E->cy];

    /* Insert new row containing everything after the cursor */
    buffer_insert_row(E, E->cy + 1, &row->chars[E->cx], row->size - E->cx);

    /* Truncate current row at cursor */
    row = &E->rows[E->cy]; /* re-fetch: insert_row may realloc */
    row->size = E->cx;
    row->chars[row->size] = '\0';
    buffer_row_update(row);
    syntax_highlight_row(E, E->cy);
    syntax_highlight_row(E, E->cy + 1);

    E->cy++;
    E->cx = 0;
    E->preferred_cx = 0;
    E->dirty = 1;
}

/* ─── editor_delete_char ──────────────────────────────────── */
void editor_delete_char(EditorState *E)
{
    /* Nothing to delete at start of buffer */
    if (E->cy == E->num_rows) return;
    if (E->cx == 0 && E->cy == 0) return;

    if (E->cx > 0) {
        /* Simple character delete to the left */
        char deleted = E->rows[E->cy].chars[E->cx - 1];
        history_push_delete_char(E, E->cx - 1, E->cy, deleted);
        buffer_row_delete_char(&E->rows[E->cy], E->cx - 1);
        syntax_highlight_row(E, E->cy);
        E->cx--;
        E->preferred_cx = E->cx;
    } else {
        /*
         * Backspace at column 0: merge current row into previous.
         * Save the entire text of the current row for history so
         * undo can re-split it exactly.
         */
        int prev_len = E->rows[E->cy - 1].size;
        history_push_delete_newline(E, prev_len, E->cy,
                                    E->rows[E->cy].chars,
                                    E->rows[E->cy].size);
        buffer_row_append_string(&E->rows[E->cy - 1],
                                  E->rows[E->cy].chars,
                                  E->rows[E->cy].size);
        buffer_delete_row(E, E->cy);
        E->cy--;
        E->cx = prev_len;
        E->preferred_cx = E->cx;
        syntax_highlight_row(E, E->cy);
    }
    E->dirty = 1;
}

/* ─── editor_delete_char_forward ─────────────────────────── */
void editor_delete_char_forward(EditorState *E)
{
    if (E->cy == E->num_rows) return;
    EditorRow *row = &E->rows[E->cy];
    if (E->cx == row->size) {
        /* At end of row: merge next row (same as backspace at col 0 of next) */
        if (E->cy + 1 < E->num_rows) {
            E->cy++;
            E->cx = 0;
            editor_delete_char(E);
        }
        return;
    }
    char deleted = row->chars[E->cx];
    history_push_delete_char(E, E->cx, E->cy, deleted);
    buffer_row_delete_char(row, E->cx);
    syntax_highlight_row(E, E->cy);
    /* cursor_x stays the same; no preferred_cx update */
    E->dirty = 1;
}

/* ─── editor_delete_line ──────────────────────────────────── */
void editor_delete_line(EditorState *E)
{
    if (E->num_rows == 0) return;
    if (E->cy >= E->num_rows) return;
    buffer_delete_row(E, E->cy);
    if (E->cy >= E->num_rows && E->cy > 0) E->cy--;
    E->cx = 0;
    E->preferred_cx = 0;
    clamp_cx(E);
    editor_set_status(E, "Line deleted");
    E->dirty = 1;
}

/* ─── editor_prompt ───────────────────────────────────────── */
char *editor_prompt(EditorState *E, const char *prompt,
                    void (*callback)(EditorState *, const char *, int))
{
    static char buf[512];
    int buf_len = 0;
    buf[0] = '\0';

    for (;;) {
        editor_set_status(E, "%s%s  (ESC=cancel, Enter=confirm)", prompt, buf);
        render_screen(E);

        int c = input_read_key(E);

        if (c == KEY_ESC) {
            editor_set_status(E, "");
            if (callback) callback(E, buf, c);
            return NULL;
        } else if (c == KEY_ENTER) {
            if (buf_len > 0) {
                editor_set_status(E, "");
                if (callback) callback(E, buf, c);
                char *result = malloc((size_t)(buf_len + 1));
                if (result) { memcpy(result, buf, (size_t)(buf_len + 1)); }
                return result;
            }
        } else if (c == KEY_BACKSPACE && buf_len > 0) {
            buf[--buf_len] = '\0';
        } else if (c >= 0x20 && c < 0x7F && buf_len < (int)sizeof(buf) - 1) {
            buf[buf_len++] = (char)c;
            buf[buf_len]   = '\0';
        }

        if (callback) callback(E, buf, c);
    }
}

/* ─── Search callback ─────────────────────────────────────── */
static void search_callback(EditorState *E, const char *query, int key)
{
    /* Restore previous match highlight */
    if (E->search.saved_hl) {
        EditorRow *r = &E->rows[E->search.saved_hl_row];
        memcpy(r->hl, E->search.saved_hl, (size_t)r->rsize);
        free(E->search.saved_hl);
        E->search.saved_hl     = NULL;
        E->search.saved_hl_row = -1;
    }

    if (key == KEY_ENTER || key == KEY_ESC) {
        E->search.last_match_row = -1;
        E->search.direction      = 1;
        return;
    }

    if (key == KEY_ARROW_RIGHT || key == KEY_ARROW_DOWN) {
        E->search.direction = 1;
    } else if (key == KEY_ARROW_LEFT || key == KEY_ARROW_UP) {
        E->search.direction = -1;
    } else {
        /* New keystroke: reset and search from current position */
        E->search.last_match_row = -1;
        E->search.direction = 1;
    }

    if (query[0] == '\0') return;

    int qlen = (int)strlen(query);
    int current = E->search.last_match_row;
    if (current == -1) current = E->cy; /* start from cursor */

    for (int i = 0; i < E->num_rows; i++) {
        int row_idx = (current + E->search.direction * i + E->num_rows) % E->num_rows;
        /* On first iteration, adjust direction */
        if (i == 0 && E->search.direction == -1) {
            row_idx = (current - 1 + E->num_rows) % E->num_rows;
        } else if (i == 0) {
            row_idx = current;
        }

        EditorRow *row = &E->rows[row_idx];
        if (!row->render) continue;

        /* Ensure row is highlighted so hl is valid */
        if (!row->hl) syntax_highlight_row(E, row_idx);

        char *match = strstr(row->render, query);
        if (match) {
            E->search.last_match_row = row_idx;
            E->cy = row_idx;
            E->cx = buffer_rx_to_cx(row, (int)(match - row->render));
            E->row_offset = E->num_rows; /* force scroll recalc */

            /* Highlight the match */
            E->search.saved_hl_row = row_idx;
            E->search.saved_hl = malloc((size_t)row->rsize);
            if (E->search.saved_hl)
                memcpy(E->search.saved_hl, row->hl, (size_t)row->rsize);

            int match_col = (int)(match - row->render);
            for (int k = match_col; k < match_col + qlen && k < row->rsize; k++)
                row->hl[k] = HL_MATCH;

            break;
        }
    }
}

/* ─── editor_search ───────────────────────────────────────── */
void editor_search(EditorState *E)
{
    /* Save cursor position to restore on cancel */
    int saved_cx  = E->cx, saved_cy  = E->cy;
    int saved_roff = E->row_offset, saved_coff = E->col_offset;

    char *query = editor_prompt(E, "Search (↑↓=prev/next): ",
                                search_callback);

    if (!query) {
        /* Cancelled: restore position */
        E->cx         = saved_cx;
        E->cy         = saved_cy;
        E->row_offset = saved_roff;
        E->col_offset = saved_coff;
    }
    free(query);
}

/* ─── editor_process_key ──────────────────────────────────── */
int editor_process_key(EditorState *E)
{
    static int quit_confirm = 0;

    int c = input_read_key(E);

    switch (c) {
        /* ── Quit ── */
        case KEY_CTRL_Q:
            if (E->dirty && !quit_confirm) {
                quit_confirm = 1;
                editor_set_status(E, "WARNING: Unsaved changes. "
                                  "Press Ctrl+Q again to quit.");
                return 0;
            }
            return 1; /* signal quit to main loop */

        /* ── Save ── */
        case KEY_CTRL_S:
            quit_confirm = 0;
            if (E->filename[0] == '\0') {
                char *name = editor_prompt(E, "Save as: ", NULL);
                if (!name) {
                    editor_set_status(E, "Save cancelled.");
                    return 0;
                }
                strncpy(E->filename, name, sizeof(E->filename) - 1);
                free(name);
                syntax_select(E);
            }
            if (buffer_save_file(E) == 0)
                editor_set_status(E, "Saved '%s'.", E->filename);
            else
                editor_set_status(E, "ERROR: Could not save '%s'.", E->filename);
            break;

        /* ── Save as ── */
        case KEY_CTRL_W: {
            quit_confirm = 0;
            char *name = editor_prompt(E, "Save as: ", NULL);
            if (name) {
                if (buffer_save_file_as(E, name) == 0) {
                    editor_set_status(E, "Saved as '%s'.", E->filename);
                    syntax_select(E);
                } else {
                    editor_set_status(E, "ERROR: Could not save.");
                }
                free(name);
            }
            break;
        }

        /* ── Undo / Redo ── */
        case KEY_CTRL_Z:
            quit_confirm = 0;
            history_undo(E);
            editor_set_status(E, "Undo");
            break;

        case KEY_CTRL_Y:
            quit_confirm = 0;
            history_redo(E);
            editor_set_status(E, "Redo");
            break;

        /* ── Search ── */
        case KEY_CTRL_F:
            quit_confirm = 0;
            editor_search(E);
            break;

        /* ── Delete line ── */
        case KEY_CTRL_K:
            quit_confirm = 0;
            editor_delete_line(E);
            break;

        /* ── Go to beginning / end of file ── */
        case KEY_CTRL_U:
            quit_confirm = 0;
            E->cy = 0; E->cx = 0; E->preferred_cx = 0;
            break;

        case KEY_CTRL_D:
            quit_confirm = 0;
            E->cy = E->num_rows > 0 ? E->num_rows - 1 : 0;
            E->cx = E->rows[E->cy].size;
            E->preferred_cx = E->cx;
            break;

        /* ── Navigation ── */
        case KEY_ARROW_UP:
        case KEY_ARROW_DOWN:
        case KEY_ARROW_LEFT:
        case KEY_ARROW_RIGHT:
        case KEY_HOME:
        case KEY_END:
        case KEY_PAGE_UP:
        case KEY_PAGE_DOWN:
        case KEY_CTRL_ARROW_LEFT:
        case KEY_CTRL_ARROW_RIGHT:
            quit_confirm = 0;
            editor_move_cursor(E, c);
            break;

        /* ── Delete ── */
        case KEY_BACKSPACE:
        case KEY_CTRL_H:
            quit_confirm = 0;
            editor_delete_char(E);
            break;

        case KEY_DELETE:
            quit_confirm = 0;
            editor_delete_char_forward(E);
            break;

        /* ── Enter ── */
        case KEY_ENTER:
            quit_confirm = 0;
            editor_insert_newline(E);
            break;

        /* ── Tab (soft) ── */
        case KEY_TAB:
            quit_confirm = 0;
            editor_insert_tab(E);
            break;

        /* ── Refresh screen ── */
        case KEY_CTRL_L:
        case KEY_NULL:
            /* Triggered by resize or explicit refresh — just redraw */
            break;

        /* ── Escape — ignored in modeless mode ── */
        case KEY_ESC:
            break;

        /* ── Printable character ── */
        default:
            quit_confirm = 0;
            if (c >= 0x20 && c < 0x7F)
                editor_insert_char(E, (char)c);
            break;
    }

    return 0;
}
