/*
 * input.c — Windows-native keyboard input for nexus.
 *
 * ReadConsoleInput delivers INPUT_RECORD structures that contain:
 *   - EventType (KEY_EVENT, WINDOW_BUFFER_SIZE_EVENT, etc.)
 *   - For KEY_EVENT: bKeyDown, wVirtualKeyCode, uChar.UnicodeChar,
 *     dwControlKeyState (modifier flags)
 *
 * We only process KEY_EVENT records where bKeyDown == TRUE.
 * This eliminates the need for any escape-sequence parser.
 *
 * Modifier detection:
 *   CTRL pressed  → dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)
 *   SHIFT pressed → dwControlKeyState & SHIFT_PRESSED
 *   ALT pressed   → dwControlKeyState & (LEFT_ALT_PRESSED  | RIGHT_ALT_PRESSED)
 *
 * CPU usage: ReadConsoleInput is a blocking system call. The process
 * sleeps in the kernel while no input events are available — no busy loop.
 */

#include "input.h"
#include "terminal.h"
#include <stdlib.h>

/* ─── Internal: check modifier state ─────────────────────── */
static inline int is_ctrl(DWORD state)
{
    return (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
}

static inline int is_shift(DWORD state)
{
    return (state & SHIFT_PRESSED) != 0;
}

/* ─── input_read_key ──────────────────────────────────────── */
int input_read_key(EditorState *E)
{
    INPUT_RECORD rec;
    DWORD n_read;

    for (;;) {
        /* Blocking read — zero CPU while waiting */
        if (!ReadConsoleInputA(E->h_in, &rec, 1, &n_read)) {
            /* Handle may have been closed; return quit signal */
            return KEY_CTRL_Q;
        }
        if (n_read == 0) continue;

        /* ── Window resize ── */
        if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            terminal_get_size(E);
            /* Realloc render buffer for new dimensions */
            int needed = (E->screen_rows + 2) * (E->screen_cols + ANSI_OVERHEAD);
            if (needed > E->abuf_cap) {
                char *nb = realloc(E->abuf, (size_t)needed);
                if (nb) {
                    E->abuf     = nb;
                    E->abuf_cap = needed;
                }
            }
            LOG("input: resize → %dx%d", E->screen_cols, E->screen_rows);
            return KEY_NULL; /* trigger redraw */
        }

        /* ── Only process key-down events ── */
        if (rec.EventType != KEY_EVENT) continue;
        if (!rec.Event.KeyEvent.bKeyDown) continue;

        DWORD  ctrl_state  = rec.Event.KeyEvent.dwControlKeyState;
        WORD   vk          = rec.Event.KeyEvent.wVirtualKeyCode;
        WCHAR  uch         = rec.Event.KeyEvent.uChar.UnicodeChar;

        int ctrl  = is_ctrl(ctrl_state);
        int shift = is_shift(ctrl_state);

        LOG("input: vk=0x%04X uch=%d ctrl=%d shift=%d", vk, uch, ctrl, shift);

        /* ── Navigation / special virtual keys ── */
        switch (vk) {
            case VK_UP:
                return ctrl ? KEY_CTRL_ARROW_UP : KEY_ARROW_UP;
            case VK_DOWN:
                return ctrl ? KEY_CTRL_ARROW_DOWN : KEY_ARROW_DOWN;
            case VK_LEFT:
                if (ctrl)  return KEY_CTRL_ARROW_LEFT;
                if (shift) return KEY_SHIFT_ARROW_LEFT;
                return KEY_ARROW_LEFT;
            case VK_RIGHT:
                if (ctrl)  return KEY_CTRL_ARROW_RIGHT;
                if (shift) return KEY_SHIFT_ARROW_RIGHT;
                return KEY_ARROW_RIGHT;
            case VK_HOME:   return KEY_HOME;
            case VK_END:    return KEY_END;
            case VK_PRIOR:  return KEY_PAGE_UP;
            case VK_NEXT:   return KEY_PAGE_DOWN;
            case VK_DELETE: return KEY_DELETE;
            case VK_BACK:   return KEY_BACKSPACE;
            case VK_RETURN: return KEY_ENTER;
            case VK_TAB:    return KEY_TAB;
            case VK_ESCAPE: return KEY_ESC;
            case VK_F1:     return KEY_F1;
            case VK_F2:     return KEY_F2;
            case VK_F3:     return KEY_F3;
            case VK_F4:     return KEY_F4;
            case VK_F5:     return KEY_F5;
            default:
                break;
        }

        /* ── Ctrl + letter combos ── */
        if (ctrl && vk >= 'A' && vk <= 'Z') {
            /*
             * Ctrl+A = 1, Ctrl+B = 2, ... Ctrl+Z = 26
             * The EditorKey enum maps these directly.
             */
            return vk - 'A' + 1;
        }

        /*
         * ── Printable Unicode character ──
         * If we reach here with a non-zero Unicode char, return it directly.
         * This handles standard letters, digits, and all printable symbols
         * across keyboard layouts without any special-casing.
         */
        if (uch >= 0x20 && uch != 0x7F) {
            /* Return low-byte for ASCII (nexus only handles ASCII files) */
            return (int)(unsigned char)(uch & 0xFF);
        }

        /* Ignore all other events (modifier-only keypresses, etc.) */
    }
}
