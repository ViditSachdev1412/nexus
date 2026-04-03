/*
 * buffer.h — Text buffer management for nexus.
 *
 * Design: Array-of-Lines
 * ----------------------
 * Each line is an independently heap-allocated EditorRow.
 * The row array itself grows exponentially (cap *= 2) to ensure
 * amortized O(1) row insertion.
 *
 * Each EditorRow maintains two representations:
 *   chars  — logical text (what the file actually contains)
 *   render — expanded text (tabs → spaces, used for display/syntax)
 *
 * Logical content is NEVER truncated. Rendering clips to the scroll
 * window at draw time, leaving chars/render intact.
 */

#ifndef BUFFER_H
#define BUFFER_H

#include "nexus.h"

/* ─── Row-level operations ────────────────────────────────── */

/*
 * buffer_row_update()
 * -------------------
 * Recomputes the render string from chars (expands tabs).
 * Must be called after any mutation to a row's chars.
 */
void buffer_row_update(EditorRow *row);

/*
 * buffer_row_free()
 * -----------------
 * Frees all heap memory owned by a row.
 */
void buffer_row_free(EditorRow *row);

/*
 * buffer_row_insert_char()
 * ------------------------
 * Inserts character c at position col in the given row.
 * Shifts subsequent characters right. Updates render.
 * col is clamped to [0, row->size].
 */
void buffer_row_insert_char(EditorRow *row, int col, char c);

/*
 * buffer_row_delete_char()
 * ------------------------
 * Deletes the character at position col. No-op if col is out of range.
 * Updates render.
 */
void buffer_row_delete_char(EditorRow *row, int col);

/*
 * buffer_row_append_string()
 * --------------------------
 * Appends a string of length len to the end of the given row.
 * Updates render.
 */
void buffer_row_append_string(EditorRow *row, const char *s, int len);

/* ─── Buffer-level operations ─────────────────────────────── */

/*
 * buffer_insert_row()
 * -------------------
 * Inserts a new row at position idx in E->rows[], containing text s
 * of length len. Grows the row array exponentially if needed.
 * Marks the editor dirty.
 */
void buffer_insert_row(EditorState *E, int idx, const char *s, int len);

/*
 * buffer_delete_row()
 * -------------------
 * Removes the row at position idx, freeing its memory and shifting
 * subsequent rows up. Marks the editor dirty.
 */
void buffer_delete_row(EditorState *E, int idx);

/*
 * buffer_load_file()
 * ------------------
 * Opens and reads the file at E->filename into E->rows[].
 * Reads line-by-line to avoid a single large allocation.
 * Returns 0 on success, -1 on failure.
 */
int buffer_load_file(EditorState *E);

/*
 * buffer_save_file()
 * ------------------
 * Writes the buffer back to E->filename (overwrites).
 * Returns 0 on success, -1 on failure.
 */
int buffer_save_file(EditorState *E);

/*
 * buffer_save_file_as()
 * ---------------------
 * Saves to a new filename (stored in E->filename after success).
 * Returns 0 on success, -1 on failure.
 */
int buffer_save_file_as(EditorState *E, const char *new_filename);

/*
 * buffer_free()
 * -------------
 * Releases all row memory. Does not free E itself.
 */
void buffer_free(EditorState *E);

/*
 * buffer_cx_to_rx()
 * -----------------
 * Converts a logical char index (cx) in a row to a rendered column
 * index (rx), accounting for tab expansion.
 */
int buffer_cx_to_rx(EditorRow *row, int cx);

/*
 * buffer_rx_to_cx()
 * -----------------
 * Inverse: converts a rendered column (rx) back to a logical char index.
 */
int buffer_rx_to_cx(EditorRow *row, int rx);

#endif /* BUFFER_H */
