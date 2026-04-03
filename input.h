/*
 * input.h — Input layer for nexus (Windows native).
 *
 * Uses ReadConsoleInput exclusively to receive key events.
 * This provides:
 *   - Reliable modifier state (Ctrl, Shift, Alt)
 *   - Proper virtual key codes for navigation keys
 *   - Window resize events
 *   - No escape-sequence parsing required
 *
 * All keys are normalized to the internal EditorKey enum (defined
 * in nexus.h) before being returned to the caller.
 */

#ifndef INPUT_H
#define INPUT_H

#include "nexus.h"

/*
 * input_read_key()
 * ----------------
 * Blocks (with near-zero CPU usage) until a key is pressed.
 * Returns the normalized EditorKey value. Regular printable characters
 * are returned as their Unicode codepoint (fits in the EditorKey int).
 *
 * Window resize events are handled internally: E->screen_rows and
 * E->screen_cols are updated and KEY_NULL is returned so the caller
 * triggers a redraw.
 */
int input_read_key(EditorState *E);

#endif /* INPUT_H */
