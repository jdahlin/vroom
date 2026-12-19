/*
 * The complete diff form of a pass fixture (doc/SEP-3.md S3), read by virtest and vtest: a file whose first line
 * is `; FORMAT: diff`.  A later line starting `-` belongs to the input alone, `+` to the expected output alone,
 * any other line to both (the marker stripped).  The reader expands it to the legacy text, the input, a line
 * `; ---` and the expected output, so everything that reads a fixture sees one form.  `diff_form_expand`
 * returns TEXT itself when the file is not in diff form, else a malloc'ed legacy text (TEXT is freed).
 */
#ifndef VCC_VIR_DIFF_FORM_H
#define VCC_VIR_DIFF_FORM_H

#include <stdlib.h>
#include <string.h>

namespace vir
{

inline constexpr const char *diff_form_header = "; FORMAT: diff\n";

inline bool diff_form_is(const char *text)
{
    size_t n =
        strlen(diff_form_header) - 1; /* "; FORMAT: diff", then LF or CRLF */
    return !strncmp(text, diff_form_header, n) &&
           (text[n] == '\n' || (text[n] == '\r' && text[n + 1] == '\n'));
}

/* *EXPANDED is set when the text was converted */
inline char *diff_form_expand(char *text, size_t *length, bool *expanded)
{
    *expanded = false;
    if (!diff_form_is(text))
        return text;
    const char *body = text + strlen(diff_form_header) - 1;
    if (*body == '\r')
        body++;
    body++; /* the LF */
    char *out = static_cast<char *>(malloc(*length + 8));
    char *expected = static_cast<char *>(malloc(*length + 1));
    if (!out || !expected) {
        free(out);
        free(expected);
        return text;
    }
    size_t o = 0, e = 0;
    for (const char *at = body; *at;) {
        size_t n = strcspn(at, "\n");
        bool newline = at[n] == '\n';
        if (*at == '-' || *at == '+') {
            char *to = out;
            size_t *used = &o;
            if (*at == '+') {
                to = expected;
                used = &e;
            }
            memcpy(to + *used, at + 1, n - 1);
            *used += n - 1;
            to[(*used)++] = '\n';
        } else {
            memcpy(out + o, at, n);
            o += n;
            out[o++] = '\n';
            memcpy(expected + e, at, n);
            e += n;
            expected[e++] = '\n';
        }
        at += n + newline;
    }
    char *legacy = static_cast<char *>(malloc(o + 6 + e + 1));
    if (!legacy) {
        free(out);
        free(expected);
        return text;
    }
    memcpy(legacy, out, o);
    memcpy(legacy + o, "; ---\n", 6);
    memcpy(legacy + o + 6, expected, e);
    legacy[o + 6 + e] = 0;
    *length = o + 6 + e;
    free(out);
    free(expected);
    free(text);
    *expanded = true;
    return legacy;
}

} // namespace vir

#endif
