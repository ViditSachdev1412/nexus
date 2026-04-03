/*
 * history.c — Undo/redo implementation for nexus.
 *
 * Stack layout:
 *   undo_head → [action N] → [action N-1] → ... → NULL
 *   redo_head → [action N+1] → ... → NULL
 *
 * When an edit occurs:
 *   1. Redo stack is cleared (future is invalidated)
 *   2. New action is pushed onto undo_head
 *
 * When undo is requested:
 *   1. Top node is popped from undo_head
 *   2. The inverse operation is applied to the buffer
 *   3. The node is pushed onto redo_head
 *
 * When redo is requested:
 *   1. Top node is popped from redo_head
 *   2. The original operation is re-applied
 *   3. The node is pushed back onto undo_head
 */

#include "history.h"
#include "buffer.h"
#include "syntax.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ─── Internal allocation ────────────────────────────────── */

static UndoAction *alloc_action(UndoType type, int cx, int cy, char ch,
                                 const char *text, int len)
{
    UndoAction *a = calloc(1, sizeof(UndoAction));
    if (!a) { perror("history alloc"); return NULL; }
    a->type = type;
    a->cx   = cx;
    a->cy   = cy;
    a->ch   = ch;
    a->prev = NULL;
    a->next = NULL;
    if (text && len > 0) {
        a->text = malloc((size_t)(len + 1));
        if (a->text) {
            memcpy(a->text, text, (size_t)len);
            a->text[len] = '\0';
        }
    }
    return a;
}

/* ─── Clear redo stack ────────────────────────────────────── */
static void clear_redo(EditorState *E)
{
    UndoAction *cur = E->redo_head;
    while (cur) {
        UndoAction *next = cur->next;
        free(cur->text);
        free(cur);
        cur = next;
    }
    E->redo_head = NULL;
}

/* ─── Push to undo stack ──────────────────────────────────── */
static void push_undo(EditorState *E, UndoAction *a)
{
    if (!a) return;
    a->next = E->undo_head;
    if (E->undo_head) E->undo_head->prev = a;
    E->undo_head = a;
    LOG("history: pushed undo type=%d at (%d,%d)", a->type, a->cx, a->cy);
}

/* ─── Public push functions ───────────────────────────────── */

void history_push_insert_char(EditorState *E, int cx, int cy, char ch)
{
    clear_redo(E);
    push_undo(E, alloc_action(UD_INSERT_CHAR, cx, cy, ch, NULL, 0));
}

void history_push_delete_char(EditorState *E, int cx, int cy, char ch)
{
    clear_redo(E);
    push_undo(E, alloc_action(UD_DELETE_CHAR, cx, cy, ch, NULL, 0));
}

void history_push_insert_newline(EditorState *E, int cx, int cy)
{
    clear_redo(E);
    push_undo(E, alloc_action(UD_INSERT_NEWLINE, cx, cy, 0, NULL, 0));
}

void history_push_delete_newline(EditorState *E, int cx, int cy,
                                  const char *text, int len)
{
    clear_redo(E);
    push_undo(E, alloc_action(UD_DELETE_NEWLINE, cx, cy, 0, text, len));
}

/* ─── history_undo ────────────────────────────────────────── */
void history_undo(EditorState *E)
{
    UndoAction *a = E->undo_head;
    if (!a) return; /* nothing to undo */

    /* Pop from undo stack */
    E->undo_head = a->next;
    if (E->undo_head) E->undo_head->prev = NULL;

    LOG("history_undo: type=%d at (%d,%d)", a->type, a->cx, a->cy);

    /* Apply the inverse operation */
    switch (a->type) {
        case UD_INSERT_CHAR:
            /* Inverse of insert: delete the char that was inserted */
            if (a->cy < E->num_rows) {
                buffer_row_delete_char(&E->rows[a->cy], a->cx);
                syntax_highlight_row(E, a->cy);
            }
            E->cx = a->cx;
            E->cy = a->cy;
            break;

        case UD_DELETE_CHAR:
            /* Inverse of delete: re-insert the char that was deleted */
            if (a->cy < E->num_rows) {
                buffer_row_insert_char(&E->rows[a->cy], a->cx, a->ch);
                syntax_highlight_row(E, a->cy);
            }
            E->cx = a->cx + 1;
            E->cy = a->cy;
            break;

        case UD_INSERT_NEWLINE:
            /*
             * Inverse of Enter (row split): merge row a->cy+1 back into row a->cy.
             * Restore cursor to split point.
             */
            if (a->cy + 1 < E->num_rows) {
                EditorRow *next = &E->rows[a->cy + 1];
                buffer_row_append_string(&E->rows[a->cy], next->chars, next->size);
                buffer_delete_row(E, a->cy + 1);
                syntax_highlight_row(E, a->cy);
            }
            E->cx = a->cx;
            E->cy = a->cy;
            break;

        case UD_DELETE_NEWLINE:
            /*
             * Inverse of Backspace-at-col-0 (row merge):
             * Re-split row a->cy at position cx, inserting the saved text
             * as a new row.
             */
            if (a->cy < E->num_rows) {
                EditorRow *cur = &E->rows[a->cy];
                /* Truncate current row back to the merge point */
                int split_len = cur->size - (a->text ? (int)strlen(a->text) : 0);
                if (split_len < 0) split_len = 0;
                /* Insert the split-off portion as next row */
                buffer_insert_row(E, a->cy + 1,
                                   a->text ? a->text : "",
                                   a->text ? (int)strlen(a->text) : 0);
                /* Truncate current row */
                cur->size = split_len;
                cur->chars[split_len] = '\0';
                buffer_row_update(&E->rows[a->cy]);
                syntax_highlight_row(E, a->cy);
                syntax_highlight_row(E, a->cy + 1);
            }
            E->cx = a->cx;
            E->cy = a->cy;
            break;

        default:
            break;
    }

    E->dirty = 1;

    /* Push inverted action onto redo stack */
    a->next = E->redo_head;
    a->prev = NULL;
    if (E->redo_head) E->redo_head->prev = a;
    E->redo_head = a;
}

/* ─── history_redo ────────────────────────────────────────── */
void history_redo(EditorState *E)
{
    UndoAction *a = E->redo_head;
    if (!a) return;

    /* Pop from redo stack */
    E->redo_head = a->next;
    if (E->redo_head) E->redo_head->prev = NULL;

    LOG("history_redo: type=%d at (%d,%d)", a->type, a->cx, a->cy);

    /* Re-apply the original operation */
    switch (a->type) {
        case UD_INSERT_CHAR:
            if (a->cy < E->num_rows) {
                buffer_row_insert_char(&E->rows[a->cy], a->cx, a->ch);
                syntax_highlight_row(E, a->cy);
            }
            E->cx = a->cx + 1;
            E->cy = a->cy;
            break;

        case UD_DELETE_CHAR:
            if (a->cy < E->num_rows) {
                buffer_row_delete_char(&E->rows[a->cy], a->cx);
                syntax_highlight_row(E, a->cy);
            }
            E->cx = a->cx;
            E->cy = a->cy;
            break;

        case UD_INSERT_NEWLINE:
            if (a->cy < E->num_rows) {
                EditorRow *row = &E->rows[a->cy];
                buffer_insert_row(E, a->cy + 1,
                                   &row->chars[a->cx], row->size - a->cx);
                row->size = a->cx;
                row->chars[a->cx] = '\0';
                buffer_row_update(&E->rows[a->cy]);
                syntax_highlight_row(E, a->cy);
                syntax_highlight_row(E, a->cy + 1);
            }
            E->cx = 0;
            E->cy = a->cy + 1;
            break;

        case UD_DELETE_NEWLINE:
            if (a->cy > 0 && a->cy < E->num_rows) {
                EditorRow *prev = &E->rows[a->cy - 1];
                buffer_row_append_string(prev, E->rows[a->cy].chars,
                                          E->rows[a->cy].size);
                buffer_delete_row(E, a->cy);
                syntax_highlight_row(E, a->cy - 1);
            }
            E->cx = a->cx;
            E->cy = a->cy;
            break;

        default:
            break;
    }

    E->dirty = 1;

    /* Push back onto undo stack */
    a->next = E->undo_head;
    a->prev = NULL;
    if (E->undo_head) E->undo_head->prev = a;
    E->undo_head = a;
}

/* ─── history_free ────────────────────────────────────────── */
void history_free(EditorState *E)
{
    UndoAction *cur;

    cur = E->undo_head;
    while (cur) {
        UndoAction *next = cur->next;
        free(cur->text);
        free(cur);
        cur = next;
    }
    E->undo_head = NULL;

    cur = E->redo_head;
    while (cur) {
        UndoAction *next = cur->next;
        free(cur->text);
        free(cur);
        cur = next;
    }
    E->redo_head = NULL;
}
