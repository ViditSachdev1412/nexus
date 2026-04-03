/*
 * terminal.c — Windows-native terminal management for nexus.
 *
 * Uses SetConsoleMode to enter raw mode and enable ANSI/VT processing.
 * Crash-safe restoration is achieved via:
 *   1. atexit() — normal process exit
 *   2. SetConsoleCtrlHandler — Ctrl+C, Ctrl+Break, window close, logoff, shutdown
 *
 * No POSIX termios or signal() is used.
 */

#include "terminal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * MinGW 6.x does not define these Windows 10 (build 1607+) console flags.
 * Define them manually if the SDK headers have not already done so.
 */
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif

/* ─── Module-private state for cleanup ────────────────────── */
/*
 * We keep a pointer to the EditorState for cleanup purposes.
 * This is the only "global" in the codebase and is strictly
 * scoped to terminal.c for restoration purposes only.
 */
static EditorState *s_cleanup_state = NULL;
static int          s_raw_active    = 0;

/* ─── atexit handler ──────────────────────────────────────── */
void terminal_restore(void)
{
    if (!s_raw_active || !s_cleanup_state) return;
    s_raw_active = 0;

    /* Restore original console input mode */
    SetConsoleMode(s_cleanup_state->h_in, s_cleanup_state->orig_in_mode);
    /* Restore original console output mode */
    SetConsoleMode(s_cleanup_state->h_out, s_cleanup_state->orig_out_mode);

    /* Move cursor to a known safe position and show it */
    WriteConsoleA(s_cleanup_state->h_out, "\x1b[?25h\x1b[H", 9, NULL, NULL);

    LOG("terminal_restore: console modes restored");
}

/* ─── Windows Ctrl handler ────────────────────────────────── */
/*
 * Called by the OS on control events (Ctrl+C, close button, etc.).
 * We restore the terminal and allow the default handler to run.
 */
static BOOL WINAPI ctrl_handler(DWORD ctrl_type)
{
    (void)ctrl_type;
    terminal_restore();
    return FALSE; /* let default handler run (terminates process) */
}

/* ─── Main init ───────────────────────────────────────────── */
int terminal_init(EditorState *E)
{
    /* Open the actual console, bypassing any redirection */
    E->h_in  = CreateFileA("CONIN$",  GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, 0, NULL);
    E->h_out = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, 0, NULL);

    if (E->h_in == INVALID_HANDLE_VALUE || E->h_out == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "nexus: failed to open console handles\n");
        return -1;
    }

    /* Save original modes */
    if (!GetConsoleMode(E->h_in,  &E->orig_in_mode) ||
        !GetConsoleMode(E->h_out, &E->orig_out_mode)) {
        fprintf(stderr, "nexus: failed to query console modes\n");
        return -1;
    }

    /* ── Configure output: enable VT processing ── */
    DWORD out_mode = E->orig_out_mode
                   | ENABLE_VIRTUAL_TERMINAL_PROCESSING
                   | DISABLE_NEWLINE_AUTO_RETURN;

    if (!SetConsoleMode(E->h_out, out_mode)) {
        fprintf(stderr,
                "nexus: Virtual Terminal Processing is not available on this system.\n"
                "         Please update Windows 10 (build 1607+) or use Windows Terminal.\n");
        return -1;
    }

    /* ── Configure input: raw mode ── */
    /*
     * Disable:
     *   ENABLE_ECHO_INPUT     — don't echo typed chars
     *   ENABLE_LINE_INPUT     — deliver keys immediately, not line-by-line
     *   ENABLE_PROCESSED_INPUT — let us handle Ctrl+C ourselves via ctrl_handler
     * Enable:
     *   ENABLE_WINDOW_INPUT   — receive resize events
     */
    DWORD in_mode = (E->orig_in_mode
                    & ~(DWORD)ENABLE_ECHO_INPUT
                    & ~(DWORD)ENABLE_LINE_INPUT
                    & ~(DWORD)ENABLE_PROCESSED_INPUT)
                  | ENABLE_WINDOW_INPUT;

    if (!SetConsoleMode(E->h_in, in_mode)) {
        fprintf(stderr, "nexus: failed to set raw input mode\n");
        return -1;
    }

    /* Register cleanup paths */
    s_cleanup_state = E;
    s_raw_active    = 1;

    if (!SetConsoleCtrlHandler(ctrl_handler, TRUE)) {
        fprintf(stderr, "nexus: warning — could not register ctrl handler\n");
        /* Non-fatal; atexit will still run */
    }

    if (atexit(terminal_restore) != 0) {
        fprintf(stderr, "nexus: warning — atexit registration failed\n");
    }

    LOG("terminal_init: raw mode active");
    return 0;
}

/* ─── Terminal size ───────────────────────────────────────── */
int terminal_get_size(EditorState *E)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(E->h_out, &csbi)) {
        return -1;
    }

    E->screen_cols = csbi.srWindow.Right  - csbi.srWindow.Left + 1;
    E->screen_rows = csbi.srWindow.Bottom - csbi.srWindow.Top  + 1;

    /* Reserve 2 rows: 1 status bar + 1 message bar */
    if (E->screen_rows > 2)
        E->screen_rows -= 2;

    LOG("terminal_get_size: %dx%d (usable %d rows)",
        E->screen_cols, E->screen_rows + 2, E->screen_rows);
    return 0;
}

/* ─── Write helpers ───────────────────────────────────────── */
void terminal_write(EditorState *E, const char *buf, int len)
{
    DWORD written;
    WriteConsoleA(E->h_out, buf, (DWORD)len, &written, NULL);
}

void terminal_write_str(EditorState *E, const char *s)
{
    terminal_write(E, s, (int)strlen(s));
}
