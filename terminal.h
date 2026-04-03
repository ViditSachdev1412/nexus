/*
 * terminal.h — Terminal layer for nexus (Windows native).
 *
 * Provides:
 *   - Raw mode enable/disable via Windows Console API
 *   - Terminal size querying
 *   - Cursor position helpers
 *   - SetConsoleCtrlHandler + atexit registration for cleanup
 *   - Virtual Terminal Processing setup
 */

#ifndef TERMINAL_H
#define TERMINAL_H

#include "nexus.h"

/*
 * terminal_init()
 * ---------------
 * Opens console handles, saves original console modes, enables
 * raw mode and VT processing. Registers atexit + ctrl handler.
 * Returns 0 on success, -1 on failure (VT unavailable → hard fail).
 */
int terminal_init(EditorState *E);

/*
 * terminal_restore()
 * ------------------
 * Restores the original console modes exactly. Safe to call multiple
 * times (idempotent). Called by atexit handler and ctrl handler.
 */
void terminal_restore(void);

/*
 * terminal_get_size()
 * -------------------
 * Queries the current console window size and updates E->screen_rows
 * and E->screen_cols. Subtracts 2 rows for the status bar.
 * Returns 0 on success, -1 on failure.
 */
int terminal_get_size(EditorState *E);

/*
 * terminal_write()
 * ----------------
 * Writes len bytes of buf to the console output handle.
 * Used by the renderer; wraps WriteConsoleA.
 */
void terminal_write(EditorState *E, const char *buf, int len);

/*
 * terminal_write_str()
 * --------------------
 * Convenience: writes a NUL-terminated string.
 */
void terminal_write_str(EditorState *E, const char *s);

#endif /* TERMINAL_H */
