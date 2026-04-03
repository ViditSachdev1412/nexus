/*
 * history.h — Undo/redo stack for nexus.
 *
 * Phase 1 Design: Single-action undo (one record per keypress).
 * Each reversible user action is stored as an UndoAction node.
 * The undo stack grows upward; redo is a secondary stack that is
 * cleared when new edits are made.
 *
 * Supported action types:
 *   UD_INSERT_CHAR    — a single char was inserted
 *   UD_DELETE_CHAR    — a single char was deleted
 *   UD_INSERT_NEWLINE — Enter was pressed (row split at cy,cx)
 *   UD_DELETE_NEWLINE — Backspace at col 0 (row merge)
 */

#ifndef HISTORY_H
#define HISTORY_H

#include "nexus.h"

/*
 * history_push_insert_char()
 * --------------------------
 * Records that character `ch` was inserted at (cx, cy).
 * Clears the redo stack.
 */
void history_push_insert_char(EditorState *E, int cx, int cy, char ch);

/*
 * history_push_delete_char()
 * --------------------------
 * Records that character `ch` was deleted from (cx, cy).
 * Clears the redo stack.
 */
void history_push_delete_char(EditorState *E, int cx, int cy, char ch);

/*
 * history_push_insert_newline()
 * -----------------------------
 * Records that Enter was pressed at (cx, cy), splitting the row.
 */
void history_push_insert_newline(EditorState *E, int cx, int cy);

/*
 * history_push_delete_newline()
 * -----------------------------
 * Records that the newline at the start of row cy was deleted (merge).
 * `appended_len` is the length of text from the deleted row that was
 * appended to the previous row (needed for exact undo).
 */
void history_push_delete_newline(EditorState *E, int cx, int cy,
                                  const char *text, int len);

/*
 * history_undo()
 * --------------
 * Pops the top of the undo stack and reverses the action.
 * Pushes the reversed action onto the redo stack.
 * No-op if the undo stack is empty.
 */
void history_undo(EditorState *E);

/*
 * history_redo()
 * --------------
 * Pops the top of the redo stack and re-applies the action.
 * Pushes it back onto the undo stack.
 * No-op if redo stack is empty.
 */
void history_redo(EditorState *E);

/*
 * history_free()
 * --------------
 * Frees all nodes in both the undo and redo stacks.
 */
void history_free(EditorState *E);

#endif /* HISTORY_H */
