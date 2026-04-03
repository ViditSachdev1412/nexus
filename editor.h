/*
 * editor.h — Core editing operations for nexus.
 *
 * This module owns:
 *   - Character and newline insert/delete
 *   - Cursor movement (with preferred_col tracking)
 *   - Word-boundary jumps (Ctrl+Arrow)
 *   - Scroll offset computation
 *   - Search/replace (incremental, forward+backward)
 *   - Prompt helper (reads user input in the status bar)
 *
 * Cursor invariant (enforced after every movement):
 *   0 <= cy <= num_rows
 *   0 <= cx <= current_row.size  (or 0 if cy == num_rows)
 */

#ifndef EDITOR_H
#define EDITOR_H

#include "nexus.h"

/*
 * editor_init()
 * -------------
 * Zeroes/initialises all fields of EditorState that are not
 * handled by terminal_init() or buffer_load_file().
 */
void editor_init(EditorState *E);

/*
 * editor_free()
 * -------------
 * Releases all resources owned by the editor (buffer, history,
 * search hl, abuf). Does NOT close console handles (terminal_restore does).
 */
void editor_free(EditorState *E);

/*
 * editor_set_status()
 * -------------------
 * Sets the status bar message (printf-style). Timestamps the message
 * so the renderer can fade it after a timeout.
 */
void editor_set_status(EditorState *E, const char *fmt, ...);

/*
 * editor_scroll()
 * ---------------
 * Adjusts row_offset and col_offset so the cursor is always visible.
 * Must be called before every render.
 */
void editor_scroll(EditorState *E);

/*
 * editor_move_cursor()
 * --------------------
 * Moves the cursor by the given key. Handles:
 *   KEY_ARROW_UP/DOWN/LEFT/RIGHT, KEY_HOME, KEY_END,
 *   KEY_PAGE_UP/DOWN, KEY_CTRL_ARROW_LEFT/RIGHT
 * preferred_cx is updated on horizontal moves and restored on vertical.
 */
void editor_move_cursor(EditorState *E, int key);

/*
 * editor_insert_char()
 * --------------------
 * Inserts character c at the current cursor position.
 * Records the action in history.
 */
void editor_insert_char(EditorState *E, char c);

/*
 * editor_insert_tab()
 * -------------------
 * Inserts NEXUS_TAB_SIZE spaces (soft tabs).
 */
void editor_insert_tab(EditorState *E);

/*
 * editor_insert_newline()
 * -----------------------
 * Splits the current row at the cursor and moves down.
 * Records the action in history.
 */
void editor_insert_newline(EditorState *E);

/*
 * editor_delete_char()
 * --------------------
 * Deletes the character to the left of the cursor (backspace).
 * If at col 0, merges current row with the previous one.
 * Records the action in history.
 */
void editor_delete_char(EditorState *E);

/*
 * editor_delete_char_forward()
 * ----------------------------
 * Deletes the character at the cursor (Delete key).
 */
void editor_delete_char_forward(EditorState *E);

/*
 * editor_delete_line()
 * --------------------
 * Deletes the entire current line (Ctrl+K).
 */
void editor_delete_line(EditorState *E);

/*
 * editor_search()
 * ---------------
 * Opens incremental search prompt (Ctrl+F).
 * Arrow keys navigate matches; Escape cancels.
 */
void editor_search(EditorState *E);

/*
 * editor_prompt()
 * ---------------
 * Displays a prompt in the status bar and collects a string from the user.
 * `callback` is called on each keypress (may be NULL) for incremental use.
 * Returns a heap-allocated string the caller must free, or NULL on cancel.
 */
char *editor_prompt(EditorState *E, const char *prompt,
                    void (*callback)(EditorState *, const char *, int));

/*
 * editor_process_key()
 * --------------------
 * Main key dispatcher. Called once per keypress from the main loop.
 * Returns 1 if the editor should quit, 0 otherwise.
 */
int editor_process_key(EditorState *E);

#endif /* EDITOR_H */
