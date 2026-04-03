/*
 * syntax.h — Syntax highlighting engine for nexus.
 *
 * Design:
 *   - Each EditorRow carries a parallel `unsigned char *hl` array (same
 *     length as render) where each byte is a HighlightType value.
 *   - Highlighting runs character-by-character (no regex).
 *   - Multi-line comment state propagates via hl_open_comment flags.
 *     Each row tracks both its current and previous state so that
 *     downstream rows are only re-highlighted when state actually changes.
 *   - Only the modified row (and any that cascade from it) are re-highlighted.
 */

#ifndef SYNTAX_H
#define SYNTAX_H

#include "nexus.h"

/*
 * syntax_select()
 * ---------------
 * Inspects E->filename and selects the matching EditorSyntax definition,
 * storing it in E->syntax. Sets E->syntax to NULL if no match.
 */
void syntax_select(EditorState *E);

/*
 * syntax_highlight_row()
 * ----------------------
 * Rebuilds the hl[] array for row at index `row_idx`.
 * Also updates row->hl_open_comment and propagates downstream if
 * hl_open_comment changed from last run (prev_hl_open_comment).
 *
 * Safe to call with E->syntax == NULL (sets everything to HL_NORMAL).
 */
void syntax_highlight_row(EditorState *E, int row_idx);

/*
 * syntax_color()
 * --------------
 * Returns the ANSI foreground color code string for a HighlightType.
 * e.g. HL_KEYWORD1 → "\x1b[33m" (yellow)
 */
const char *syntax_color(HighlightType hl);

/*
 * syntax_reset_color()
 * --------------------
 * Returns the ANSI reset sequence.
 */
const char *syntax_reset_color(void);

#endif /* SYNTAX_H */
