/*
 * render.h — Screen rendering for nexus.
 *
 * Strategy: Full redraw per frame (Phase 1).
 *   Each call to render_screen() rebuilds the entire visible area into
 *   a single pre-allocated append buffer (abuf) and flushes it in one
 *   WriteConsoleA call to prevent flicker.
 *
 * The append buffer (abuf) is preallocated to:
 *   (screen_rows + 2) * (screen_cols + ANSI_OVERHEAD)
 * This avoids any reallocation during the render loop.
 *
 * Cursor positioning:
 *   The cursor is explicitly set (via ESC[row;colH) before every draw,
 *   and explicitly repositioned at the end of the frame to where the
 *   user's cursor should appear. This prevents desyncs.
 *
 * Line numbers:
 *   Absolute line numbers are drawn in a left gutter of fixed width.
 *   The gutter width is computed once per frame based on num_rows digits.
 */

#ifndef RENDER_H
#define RENDER_H

#include "nexus.h"

/*
 * render_init()
 * -------------
 * Allocates the initial abuf based on current screen dimensions.
 * Must be called after terminal_get_size().
 */
void render_init(EditorState *E);

/*
 * render_screen()
 * ---------------
 * Performs a complete screen redraw:
 *   1. Hide cursor
 *   2. Move to top-left
 *   3. Draw all visible rows (with line numbers and syntax highlighting)
 *   4. Draw status bar
 *   5. Draw message bar
 *   6. Reposition cursor to E->cx, E->cy
 *   7. Show cursor
 *   8. Flush abuf to console
 */
void render_screen(EditorState *E);

#endif /* RENDER_H */
