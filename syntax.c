/*
 * syntax.c — Character-by-character syntax highlighter for nexus.
 *
 * Supports C/C++ as the baseline language with:
 *   - // single-line comments
 *   - block comments that span multiple rows (state propagates across rows)
 *   - String and character literals
 *   - Integer and float number literals
 *   - Two tiers of keywords: control-flow (HL_KEYWORD1) and types (HL_KEYWORD2)
 *
 * Multi-line comment propagation:
 *   When highlight_row is called for row N, it checks if the resulting
 *   hl_open_comment differs from prev_hl_open_comment. If so, row N+1 is
 *   recursively re-highlighted, cascading until state stabilizes.
 */

#include "syntax.h"
#include "buffer.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

/* ─── C/C++ keyword tables ────────────────────────────────── */

static const char *c_keywords1[] = {
    "if", "else", "for", "while", "do", "switch", "case", "break",
    "continue", "return", "goto", "default", "sizeof", "typedef",
    "struct", "union", "enum", "extern", "static", "inline",
    "const", "volatile", "register", "auto", "restrict",
    "#include", "#define", "#ifdef", "#ifndef", "#endif",
    "#else", "#elif", "#undef", "#pragma", "#error",
    "nullptr", "new", "delete", "class", "public", "private",
    "protected", "virtual", "override", "template", "namespace",
    "using", "try", "catch", "throw", "noexcept",
    NULL
};

static const char *c_keywords2[] = {
    "int", "long", "short", "unsigned", "signed", "char",
    "float", "double", "void", "bool", "size_t", "ssize_t",
    "int8_t", "int16_t", "int32_t", "int64_t",
    "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "ptrdiff_t", "intptr_t", "uintptr_t",
    "FILE", "NULL", "true", "false",
    "wchar_t", "char16_t", "char32_t",
    NULL
};

static const char *c_extensions[] = {
    ".c", ".h", ".cpp", ".cxx", ".cc", ".hpp", ".hxx", NULL
};

static EditorSyntax c_syntax = {
    "C/C++",
    c_extensions,
    c_keywords1,
    c_keywords2,
    "//",
    "/*",
    "*/",
    0
};

/* Registry of all known syntaxes */
static EditorSyntax *s_syntaxes[] = { &c_syntax, NULL };

/* ─── syntax_select ───────────────────────────────────────── */
void syntax_select(EditorState *E)
{
    E->syntax = NULL;
    if (E->filename[0] == '\0') return;

    /* Find extension */
    const char *dot = strrchr(E->filename, '.');
    if (!dot) return;

    for (int i = 0; s_syntaxes[i] != NULL; i++) {
        EditorSyntax *syn = s_syntaxes[i];
        for (int j = 0; syn->extensions[j] != NULL; j++) {
            if (strcmp(dot, syn->extensions[j]) == 0) {
                E->syntax = syn;
                LOG("syntax_select: matched '%s' → %s", dot, syn->filetype);
                return;
            }
        }
    }
}

/* ─── syntax_color ────────────────────────────────────────── */
const char *syntax_color(HighlightType hl)
{
    switch (hl) {
        case HL_COMMENT:   return "\x1b[38;5;244m"; /* grey        */
        case HL_MLCOMMENT: return "\x1b[38;5;244m"; /* grey        */
        case HL_KEYWORD1:  return "\x1b[38;5;81m";  /* cyan        */
        case HL_KEYWORD2:  return "\x1b[38;5;214m"; /* orange      */
        case HL_STRING:    return "\x1b[38;5;114m"; /* pale green  */
        case HL_NUMBER:    return "\x1b[38;5;204m"; /* pink-red    */
        case HL_MATCH:     return "\x1b[30;48;5;220m"; /* black on yellow */
        default:           return "\x1b[0m";
    }
}

const char *syntax_reset_color(void) { return "\x1b[0m"; }

/* ─── Internal: keyword check ─────────────────────────────── */
/*
 * Returns HL_KEYWORD1, HL_KEYWORD2, or HL_NORMAL for the word starting
 * at `word` of length `len`. Requires the character after the word to
 * not be alphanumeric/underscore (word boundary check).
 */
static HighlightType match_keyword(EditorSyntax *syn,
                                   const char *word, int len)
{
    /* keyword must be followed by a non-identifier char */
    char after = word[len];
    if (isalnum((unsigned char)after) || after == '_') return HL_NORMAL;

    for (int i = 0; syn->keywords1[i]; i++) {
        if ((int)strlen(syn->keywords1[i]) == len &&
            strncmp(word, syn->keywords1[i], (size_t)len) == 0)
            return HL_KEYWORD1;
    }
    for (int i = 0; syn->keywords2[i]; i++) {
        if ((int)strlen(syn->keywords2[i]) == len &&
            strncmp(word, syn->keywords2[i], (size_t)len) == 0)
            return HL_KEYWORD2;
    }
    return HL_NORMAL;
}

/* ─── syntax_highlight_row ────────────────────────────────── */
void syntax_highlight_row(EditorState *E, int row_idx)
{
    if (row_idx < 0 || row_idx >= E->num_rows) return;
    EditorRow *row = &E->rows[row_idx];

    /* Ensure hl array is allocated and zeroed */
    row->hl = realloc(row->hl, (size_t)row->rsize);
    if (!row->hl && row->rsize > 0) { perror("syntax hl alloc"); return; }
    if (row->rsize > 0) memset(row->hl, HL_NORMAL, (size_t)row->rsize);

    if (!E->syntax) return; /* no syntax defined; leave as HL_NORMAL */

    EditorSyntax *syn = E->syntax;
    const char *render = row->render;
    int rsize = row->rsize;

    /* Inherit multi-line comment state from the previous row */
    int in_comment = (row_idx > 0) ? E->rows[row_idx - 1].hl_open_comment : 0;

    int i = 0;
    int prev_sep = 1; /* treat start-of-line as separator */

    while (i < rsize) {
        unsigned char c = (unsigned char)render[i];
        unsigned char prev_hl = (i > 0) ? row->hl[i - 1] : HL_NORMAL;

        /* ── Multi-line comment ── */
        if (in_comment) {
            row->hl[i] = HL_MLCOMMENT;
            /* Look for closing delimiter */
            if (strncmp(&render[i], syn->multiline_comment_end,
                        strlen(syn->multiline_comment_end)) == 0) {
                int mlen = (int)strlen(syn->multiline_comment_end);
                for (int k = 1; k < mlen; k++)
                    if (i + k < rsize) row->hl[i + k] = HL_MLCOMMENT;
                i += mlen;
                in_comment = 0;
            } else {
                i++;
            }
            prev_sep = 0;
            continue;
        }

        /* ── Single-line comment ── */
        if (syn->singleline_comment &&
            strncmp(&render[i], syn->singleline_comment,
                    strlen(syn->singleline_comment)) == 0) {
            /* Rest of line is comment */
            for (; i < rsize; i++) row->hl[i] = HL_COMMENT;
            break;
        }

        /* ── Start of multi-line comment ── */
        if (syn->multiline_comment_start &&
            strncmp(&render[i], syn->multiline_comment_start,
                    strlen(syn->multiline_comment_start)) == 0) {
            int mlen = (int)strlen(syn->multiline_comment_start);
            for (int k = 0; k < mlen && i + k < rsize; k++)
                row->hl[i + k] = HL_MLCOMMENT;
            i += mlen;
            in_comment = 1;
            prev_sep = 0;
            continue;
        }

        /* ── String literal ── */
        if (c == '"' || c == '\'') {
            char quote = (char)c;
            row->hl[i++] = HL_STRING;
            while (i < rsize) {
                row->hl[i] = HL_STRING;
                char cur = render[i++];
                if (cur == '\\' && i < rsize) {
                    /* escape sequence */
                    row->hl[i++] = HL_STRING;
                    continue;
                }
                if (cur == quote) break;
            }
            prev_sep = 0;
            continue;
        }

        /* ── Number literal ── */
        if ((isdigit(c) && (prev_sep || prev_hl == HL_NUMBER)) ||
            (c == '.' && prev_hl == HL_NUMBER)) {
            row->hl[i++] = HL_NUMBER;
            /* consume hex prefix, digits, dots, suffixes */
            while (i < rsize) {
                unsigned char nc = (unsigned char)render[i];
                if (isalnum(nc) || nc == '.' || nc == '_') {
                    row->hl[i++] = HL_NUMBER;
                } else break;
            }
            prev_sep = 0;
            continue;
        }

        /* ── Keyword ── */
        if (prev_sep) {
            /* Find end of token */
            int klen = 0;
            while (i + klen < rsize &&
                   (isalnum((unsigned char)render[i + klen]) ||
                    render[i + klen] == '_' || render[i + klen] == '#'))
                klen++;

            if (klen > 0) {
                HighlightType khl = match_keyword(syn, &render[i], klen);
                if (khl != HL_NORMAL) {
                    for (int k = 0; k < klen; k++)
                        row->hl[i + k] = khl;
                    i += klen;
                    prev_sep = 0;
                    continue;
                }
            }
        }

        /* ── Default: advance ── */
        prev_sep = !isalnum(c) && c != '_';
        i++;
    }

    /* Save open-comment state and detect change */
    int new_open = in_comment;
    row->prev_hl_open_comment = row->hl_open_comment;
    row->hl_open_comment = new_open;

    /*
     * Cascade: if the comment state changed, the next row's highlighting
     * may be wrong — re-highlight it. This propagates until state stabilizes
     * (typically 1–2 rows after a comment delimiter).
     */
    if (row->hl_open_comment != row->prev_hl_open_comment &&
        row_idx + 1 < E->num_rows) {
        LOG("syntax: cascade re-highlight from row %d", row_idx + 1);
        syntax_highlight_row(E, row_idx + 1);
    }
}
