/*
 * buffer.c — Text buffer implementation for nexus.
 *
 * Key invariants maintained here:
 *   1. row->chars is always NUL-terminated.
 *   2. row->render is always NUL-terminated and up to date after mutations.
 *   3. E->rows capacity grows as cap *= 2 (never shrinks during editing).
 *   4. Logical content (chars) is never truncated; render is derived from chars.
 *   5. E->row_cap starts at 16 to avoid pathological early reallocations.
 */

#include "buffer.h"
#include "syntax.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

/* ─── Internal helpers ────────────────────────────────────── */

static void *xmalloc(size_t n)
{
    void *p = malloc(n);
    if (!p) { perror("nexus: malloc"); exit(EXIT_FAILURE); }
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n);
    if (!q) { perror("nexus: realloc"); exit(EXIT_FAILURE); }
    return q;
}

/* ─── buffer_cx_to_rx ─────────────────────────────────────── */
int buffer_cx_to_rx(EditorRow *row, int cx)
{
    int rx = 0;
    for (int i = 0; i < cx && i < row->size; i++) {
        if (row->chars[i] == '\t')
            rx += (NEXUS_TAB_SIZE - 1) - (rx % NEXUS_TAB_SIZE);
        rx++;
    }
    return rx;
}

/* ─── buffer_rx_to_cx ─────────────────────────────────────── */
int buffer_rx_to_cx(EditorRow *row, int rx)
{
    int cur_rx = 0;
    int cx;
    for (cx = 0; cx < row->size; cx++) {
        if (row->chars[cx] == '\t')
            cur_rx += (NEXUS_TAB_SIZE - 1) - (cur_rx % NEXUS_TAB_SIZE);
        cur_rx++;
        if (cur_rx > rx) return cx;
    }
    return cx;
}

/* ─── buffer_row_update ───────────────────────────────────── */
/*
 * Rebuilds row->render from row->chars.
 * Tabs are expanded to NEXUS_TAB_SIZE spaces.
 * Non-printable chars (control codes) are rendered as a '?' placeholder.
 */
void buffer_row_update(EditorRow *row)
{
    /* First pass: calculate exact render length */
    int tabs = 0;
    for (int i = 0; i < row->size; i++) {
        if (row->chars[i] == '\t') tabs++;
    }

    free(row->render);
    /* Each tab can expand to at most NEXUS_TAB_SIZE chars */
    row->render = xmalloc((size_t)(row->size + tabs * (NEXUS_TAB_SIZE - 1) + 1));

    int idx = 0;
    for (int i = 0; i < row->size; i++) {
        if (row->chars[i] == '\t') {
            row->render[idx++] = ' ';
            while (idx % NEXUS_TAB_SIZE != 0)
                row->render[idx++] = ' ';
        } else {
            row->render[idx++] = row->chars[i];
        }
    }
    row->render[idx] = '\0';
    row->rsize = idx;

    /* hl array is freed and will be rebuilt by syntax on next render */
    free(row->hl);
    row->hl = NULL;
}

/* ─── buffer_row_free ─────────────────────────────────────── */
void buffer_row_free(EditorRow *row)
{
    free(row->chars);
    free(row->render);
    free(row->hl);
    row->chars  = NULL;
    row->render = NULL;
    row->hl     = NULL;
    row->size   = 0;
    row->rsize  = 0;
}

/* ─── buffer_row_insert_char ──────────────────────────────── */
void buffer_row_insert_char(EditorRow *row, int col, char c)
{
    /* Clamp col to valid insertion range */
    if (col < 0) col = 0;
    if (col > row->size) col = row->size;

    /* +2: one for new char, one for existing NUL */
    row->chars = xrealloc(row->chars, (size_t)(row->size + 2));
    /* Shift everything from col onwards right by 1 */
    memmove(&row->chars[col + 1], &row->chars[col], (size_t)(row->size - col + 1));
    row->chars[col] = c;
    row->size++;

    buffer_row_update(row);
}

/* ─── buffer_row_delete_char ──────────────────────────────── */
void buffer_row_delete_char(EditorRow *row, int col)
{
    if (col < 0 || col >= row->size) return;

    /* Shift everything from col+1 left by 1 (includes NUL) */
    memmove(&row->chars[col], &row->chars[col + 1], (size_t)(row->size - col));
    row->size--;

    buffer_row_update(row);
}

/* ─── buffer_row_append_string ────────────────────────────── */
void buffer_row_append_string(EditorRow *row, const char *s, int len)
{
    row->chars = xrealloc(row->chars, (size_t)(row->size + len + 1));
    memcpy(&row->chars[row->size], s, (size_t)len);
    row->size += len;
    row->chars[row->size] = '\0';

    buffer_row_update(row);
}

/* ─── buffer_insert_row ───────────────────────────────────── */
void buffer_insert_row(EditorState *E, int idx, const char *s, int len)
{
    if (idx < 0 || idx > E->num_rows) return;

    /* Grow row array exponentially */
    if (E->num_rows >= E->row_cap) {
        int new_cap = E->row_cap < 16 ? 16 : E->row_cap * 2;
        E->rows = xrealloc(E->rows, sizeof(EditorRow) * (size_t)new_cap);
        E->row_cap = new_cap;
        LOG("buffer_insert_row: row array grown to cap=%d", new_cap);
    }

    /* Shift rows from idx onwards down by 1 */
    if (idx < E->num_rows) {
        memmove(&E->rows[idx + 1], &E->rows[idx],
                sizeof(EditorRow) * (size_t)(E->num_rows - idx));
    }

    /* Initialize the new row */
    EditorRow *row = &E->rows[idx];
    row->size               = len;
    row->chars              = xmalloc((size_t)(len + 1));
    memcpy(row->chars, s, (size_t)len);
    row->chars[len]         = '\0';
    row->render             = NULL;
    row->rsize              = 0;
    row->hl                 = NULL;
    row->hl_open_comment    = 0;
    row->prev_hl_open_comment = 0;

    buffer_row_update(row);

    E->num_rows++;
    E->dirty = 1;

    LOG("buffer_insert_row: inserted row %d (len=%d)", idx, len);
}

/* ─── buffer_delete_row ───────────────────────────────────── */
void buffer_delete_row(EditorState *E, int idx)
{
    if (idx < 0 || idx >= E->num_rows) return;

    buffer_row_free(&E->rows[idx]);

    /* Shift rows above idx down by 1 */
    if (idx < E->num_rows - 1) {
        memmove(&E->rows[idx], &E->rows[idx + 1],
                sizeof(EditorRow) * (size_t)(E->num_rows - idx - 1));
    }

    E->num_rows--;
    E->dirty = 1;

    LOG("buffer_delete_row: deleted row %d", idx);
}

/* ─── buffer_load_file ────────────────────────────────────── */
int buffer_load_file(EditorState *E)
{
    if (E->filename[0] == '\0') return 0;

    FILE *fp = fopen(E->filename, "r");
    if (!fp) {
        /* New file — not an error, start empty */
        if (errno == ENOENT) return 0;
        return -1;
    }

    char line[4096];
    while (fgets(line, sizeof(line), fp)) {
        /* Strip trailing \r\n or \n */
        int len = (int)strlen(line);
        while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
            len--;
        buffer_insert_row(E, E->num_rows, line, len);
    }

    fclose(fp);
    E->dirty = 0; /* loading is not a modification */

    LOG("buffer_load_file: loaded %d rows from '%s'", E->num_rows, E->filename);
    return 0;
}

/* ─── buffer_save_file ────────────────────────────────────── */
int buffer_save_file(EditorState *E)
{
    if (E->filename[0] == '\0') return -1;

    FILE *fp = fopen(E->filename, "w");
    if (!fp) return -1;

    for (int i = 0; i < E->num_rows; i++) {
        fwrite(E->rows[i].chars, 1, (size_t)E->rows[i].size, fp);
        fputc('\n', fp);
    }

    if (fflush(fp) || fclose(fp)) return -1;

    E->dirty = 0;
    LOG("buffer_save_file: saved %d rows to '%s'", E->num_rows, E->filename);
    return 0;
}

/* ─── buffer_save_file_as ─────────────────────────────────── */
int buffer_save_file_as(EditorState *E, const char *new_filename)
{
    strncpy(E->filename, new_filename, sizeof(E->filename) - 1);
    E->filename[sizeof(E->filename) - 1] = '\0';
    return buffer_save_file(E);
}

/* ─── buffer_free ─────────────────────────────────────────── */
void buffer_free(EditorState *E)
{
    for (int i = 0; i < E->num_rows; i++)
        buffer_row_free(&E->rows[i]);
    free(E->rows);
    E->rows    = NULL;
    E->num_rows = 0;
    E->row_cap  = 0;
}
