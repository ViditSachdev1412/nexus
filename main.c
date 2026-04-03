/*
 * main.c — Entry point for nexus.
 *
 * Responsibilities:
 *   1. Parse command-line arguments
 *   2. Initialise terminal (raw mode, VT processing)
 *   3. Initialise editor state
 *   4. Allocate render buffer
 *   5. Load file (if specified)
 *   6. Select syntax highlighting rules
 *   7. Run the main event loop
 *   8. Clean up (terminal_restore is also called via atexit)
 *
 * The main loop is deliberately simple:
 *   render → read key → process key → repeat
 * There is no threading; the blocking ReadConsoleInput keeps CPU idle.
 */

#include "nexus.h"
#include "terminal.h"
#include "render.h"
#include "editor.h"
#include "buffer.h"
#include "syntax.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ─── Debug log handle (only used when DEBUG_LOG is defined) ─ */
#ifdef DEBUG_LOG
FILE *g_debug_log = NULL;
#endif

/* ─── main ────────────────────────────────────────────────── */
int main(int argc, char *argv[])
{
#ifdef DEBUG_LOG
    g_debug_log = fopen("nexus_debug.log", "w");
    if (!g_debug_log)
        fprintf(stderr, "nexus: warning — could not open debug log\n");
#endif

    /* ── Step 1: Initialise editor state ── */
    EditorState E;
    editor_init(&E);

    /* ── Step 2: Initialise terminal (must happen before any render) ── */
    if (terminal_init(&E) != 0) {
        fprintf(stderr, "nexus: terminal initialisation failed. Exiting.\n");
        return EXIT_FAILURE;
    }

    /* ── Step 3: Query terminal dimensions ── */
    if (terminal_get_size(&E) != 0) {
        fprintf(stderr, "nexus: could not determine terminal size.\n");
        return EXIT_FAILURE;
    }

    /* ── Step 4: Allocate render buffer ── */
    render_init(&E);

    /* ── Step 5: Load file ── */
    if (argc >= 2) {
        strncpy(E.filename, argv[1], sizeof(E.filename) - 1);
        E.filename[sizeof(E.filename) - 1] = '\0';

        if (buffer_load_file(&E) != 0) {
            /* Non-fatal: user is creating a new file */
            editor_set_status(&E, "New file: '%s'", E.filename);
        }
    } else {
        editor_set_status(&E, "nexus %s  —  Ctrl+S save  Ctrl+Q quit  "
                          "Ctrl+F find  Ctrl+Z undo", NEXUS_VERSION);
    }

    /* ── Step 6: Select syntax highlighting ── */
    syntax_select(&E);

    /* ── Step 7: Initial render ── */
    render_screen(&E);

    /* ── Step 8: Main event loop ── */
    for (;;) {
        /* Render first, then block for input.
         * render_screen() calls editor_scroll() internally. */
        render_screen(&E);

        int should_quit = editor_process_key(&E);
        if (should_quit) break;
    }

    /* ── Step 9: Cleanup ── */
    editor_free(&E);
    /*
     * terminal_restore() is already registered via atexit() in terminal_init.
     * We call it explicitly here for clarity, but it is idempotent.
     */
    terminal_restore();

    /* Clear the screen on exit for a clean shell return */
    terminal_write_str(&E, "\x1b[2J\x1b[H");

#ifdef DEBUG_LOG
    if (g_debug_log) fclose(g_debug_log);
#endif

    return EXIT_SUCCESS;
}
