/*
 * vtest gen diagids [--check]: src/diag/diagnostic-ids.inc matches the sources, without clang.
 *
 * The table is checked in: DID(name, class, group) rows for the ids and DFMT("format", id) rows
 * for the formats the compiler's diagnostic calls pass, both sorted by strcmp (diag/record.cpp
 * binary-searches them).  The check holds what needs no clang: the DIDs are sorted and unique;
 * the DFMTs (escapes decoded) are sorted and unique; every DFMT names an id that is a DID; and
 * every format literal a diagnostic call of the sources passes (the calls and argument positions
 * of CALLS, as bench/vcc-diagcov.py found them) has a DFMT row.  Rows no call passes any more
 * are not an error (the table is regenerated, not trimmed by hand).
 *
 * Regenerating the table after a change to the messages (or to clang's) is the developer-only
 * snapshot `vtest snapshot diagids` = src/tools/gen-diagids.py, which reads clang's
 * Diagnostic*.td (bench/clangdiag.py fetch) to name each format's id; that is the one place
 * the Python stays, as the .td files are clang's and not in the tree.
 */
#include <algorithm>
#include <array>
#include <ctype.h>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Call {
    const char *name;
    int format;   /* the index of the format argument */
    bool pp_only; /* PP_ERROR and friends: only in frontend/pp and diag */
};

constexpr std::array<Call, 28> calls = {{
    {.name = "cc_report_fatal", .format = 2, .pp_only = false},
    {.name = "cc_report_note", .format = 2, .pp_only = false},
    {.name = "cc_report_error", .format = 2, .pp_only = false},
    {.name = "cc_report_flag_error", .format = 6, .pp_only = false},
    {.name = "fatal", .format = 2, .pp_only = false},
    {.name = "note", .format = 2, .pp_only = false},
    {.name = "report", .format = 7, .pp_only = false},
    {.name = "cc_report_warning", .format = 9, .pp_only = false},
    {.name = "cc_report_runtime_defer", .format = 8, .pp_only = false},
    {.name = "cc_format_check_report", .format = 7, .pp_only = false},
    {.name = "cc_report_warning_begin", .format = 5, .pp_only = false},
    {.name = "warn_at", .format = 4, .pp_only = false},
    {.name = "pp_diag", .format = 3, .pp_only = false},
    {.name = "pp_diagx", .format = 2, .pp_only = false},
    {.name = "pp_warnx", .format = 5, .pp_only = false},
    {.name = "CC_REPORT_EXTENSION", .format = 4, .pp_only = false},
    {.name = "CC_REPORT_EXTENSION_MICROSOFT", .format = 5, .pp_only = false},
    {.name = "CC_REPORT_EXTENSION_DELETE", .format = 6, .pp_only = false},
    {.name = "cc_report_extension", .format = 4, .pp_only = false},
    {.name = "ediag", .format = 2, .pp_only = false},
    {.name = "eerror", .format = 2, .pp_only = false},
    {.name = "efatal", .format = 2, .pp_only = false},
    {.name = "pp_macro_note_at", .format = 3, .pp_only = false},
    {.name = "pp_diag_begin", .format = 3, .pp_only = false},
    {.name = "pp_diag_note", .format = 3, .pp_only = false},
    {.name = "PP_ERROR", .format = 2, .pp_only = true},
    {.name = "PP_FATAL", .format = 2, .pp_only = true},
    {.name = "PP_WARN", .format = 2, .pp_only = true},
}};

constexpr std::array<const char *, 7> directories = {
    "src/frontend/pp/",      "src/diag/",   "src/frontend/c/",  "src/codegen/",
    "src/arch/a64/codegen/", "src/driver/", "src/frontend/lex/"};

struct Span {
    const char *begin = nullptr;
    const char *end = nullptr;
};

Span trimmed(const char *b, const char *e)
{
    while (b < e && is_space(*b))
        b++;
    while (e > b && is_space(e[-1]))
        e--;
    return {.begin = b, .end = e};
}

/* the arguments of the call whose '(' is s[i]: trimmed, nested brackets and literals kept whole */
void split_args(const char *n, const char *i, Array<Span> *args)
{
    int depth = 0;
    const char *cur = i;
    for (const char *j = i; j < n;) {
        char ch = *j;
        if (ch == '"' || ch == '\'') {
            const char *k = j + 1;
            while (k < n && *k != ch) {
                if (*k == '\\')
                    k += 2;
                else
                    k++;
            }
            k = std::min(k, n);
            j = k + 1;
            continue;
        }
        if (ch == '(' || ch == '[' || ch == '{') {
            depth++;
            if (depth == 1 && ch == '(') {
                j++;
                cur = j;
                continue;
            }
        } else if (ch == ')' || ch == ']' || ch == '}') {
            depth--;
            if (depth == 0) {
                args->add() = trimmed(cur, j);
                return;
            }
        } else if (ch == ',' && depth == 1) {
            args->add() = trimmed(cur, j);
            j++;
            cur = j;
            continue;
        }
        j++;
    }
}

/* Python's unicode_escape, for what format strings use */
void decode_into(const char *b, const char *e, Array<char> *out)
{
    for (const char *p = b; p < e; p++) {
        if (*p != '\\' || p + 1 >= e) {
            out->add() = *p;
            continue;
        }
        p++;
        char ch = *p;
        char v = ch;
        switch (ch) {
        case 'n':
            v = '\n';
            break;
        case 't':
            v = '\t';
            break;
        case 'r':
            v = '\r';
            break;
        case 'a':
            v = '\a';
            break;
        case 'b':
            v = '\b';
            break;
        case 'f':
            v = '\f';
            break;
        case 'v':
            v = '\v';
            break;
        case '\n':
            continue;
        case 'x': {
            int val = 0, k = 0;
            while (k < 2 && p + 1 < e &&
                   isxdigit(static_cast<unsigned char>(p[1]))) {
                char d = *++p;
                if (d >= 'a')
                    d = static_cast<char>(d - 'a' + 10);
                else if (d >= 'A')
                    d = static_cast<char>(d - 'A' + 10);
                else
                    d = static_cast<char>(d - '0');
                val = val * 16 + d;
                k++;
            }
            v = static_cast<char>(val);
            break;
        }
        case '\\':
        case '\'':
        case '"':
            break;
        default:
            if (ch >= '0' && ch <= '7') {
                int val = ch - '0', k = 1;
                while (k < 3 && p + 1 < e && p[1] >= '0' && p[1] <= '7') {
                    val = val * 8 + (*++p - '0');
                    k++;
                }
                v = static_cast<char>(val);
            } else {
                out->add() = '\\';
            }
            break;
        }
        out->add() = v;
    }
}

/* ("..."\s*)+ at p: decoded into OUT, the end of the sequence, or null when there is no literal */
const char *literals_parse(const char *p, const char *end, Array<char> *out)
{
    const char *q = p;
    bool any = false;
    while (q < end && *q == '"') {
        const char *s = q + 1;
        const char *e = s;
        while (e < end && *e != '"') {
            if (*e == '\\' && e + 1 < end)
                e++;
            e++;
        }
        if (e >= end)
            return nullptr;
        decode_into(s, e, out);
        any = true;
        q = skip_space(e + 1, end);
    }
    if (!any)
        return nullptr;
    return q;
}

/* the argument without its comments, trimmed, NUL ended */
char *comment_free(Span a, size_t *length)
{
    char *r =
        static_cast<char *>(malloc(static_cast<size_t>(a.end - a.begin) + 1));
    size_t k = 0;
    for (const char *p = a.begin; p < a.end;) {
        if (p + 1 < a.end && p[0] == '/' && p[1] == '*') {
            const char *q = p + 2;
            while (q + 1 < a.end && !(q[0] == '*' && q[1] == '/'))
                q++;
            if (q + 1 < a.end) {
                p = q + 2;
                continue;
            }
        }
        r[k++] = *p++;
    }
    Span t = trimmed(r, r + k);
    k = static_cast<size_t>(t.end - t.begin);
    memmove(r, t.begin, k);
    r[k] = 0;
    *length = k;
    return r;
}

char *array_text(Array<char> *a)
{
    char *r = static_cast<char *>(malloc(static_cast<size_t>(a->n) + 1));
    if (a->n)
        memcpy(r, a->v, static_cast<size_t>(a->n));
    r[a->n] = 0;
    return r;
}

/* the formats an argument is made of: one literal, or both arms of `c ? "a" : "b"` */
void formats_of(Span a, Array<char *> *out)
{
    size_t n = 0;
    char *s = comment_free(a, &n);
    const char *end = s + n;
    Array<char> one;
    const char *q = literals_parse(s, end, &one);
    if (q == end && n) {
        out->add() = array_text(&one);
        return;
    }
    const char *m = s;
    while (m < end && *m != '"' && *m != '?')
        m++;
    if (m >= end || *m != '?')
        return;
    m = skip_space(m + 1, end);
    Array<char> first, second;
    q = literals_parse(m, end, &first);
    if (!q || q >= end || *q != ':')
        return;
    q = skip_space(q + 1, end);
    const char *r = literals_parse(q, end, &second);
    if (r != end)
        return;
    out->add() = array_text(&first);
    out->add() = array_text(&second);
}

bool format_call_found(const char *p, size_t length, const Call **found)
{
    for (const Call &c : calls) {
        if (word_is(p, length, c.name)) {
            *found = &c;
            return true;
        }
    }
    return false;
}

/* the definition itself: `void name(`, `bool`, `int`, `vdiag` (as a suffix) and stars before it */
bool is_definition(const char *text, const char *at)
{
    const char *e = at;
    while (e > text && e[-1] == '*')
        e--;
    if (e <= text || !is_space(e[-1]))
        return false;
    while (e > text && is_space(e[-1]))
        e--;
    constexpr std::array<const char *, 4> types = {"void", "bool", "int",
                                                   "vdiag"};
    bool hit = false;
    for (size_t i = 0; i < types.size() && !hit; i++) {
        size_t k = strlen(types[i]);
        hit = static_cast<size_t>(e - text) >= k && !memcmp(e - k, types[i], k);
    }
    return hit;
}

struct Site {
    char *format = nullptr;
    const char *path = nullptr;
    int line = 0;
};

void sites_collect(Context &c, Array<Site> *sites)
{
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        bool wanted = ends_with(f.path, ".cpp");
        bool in_pp = false;
        const char *dir = nullptr;
        if (wanted) {
            wanted = false;
            for (const char *d : directories) {
                if (starts_with(f.path, d)) {
                    wanted = true;
                    dir = d;
                }
            }
        }
        if (!wanted)
            continue;
        in_pp = !strcmp(dir, "src/frontend/pp/") || !strcmp(dir, "src/diag/");
        const char *end = f.text + f.size;
        for (const char *p = f.text; p < end;) {
            if (!is_word(*p) || (p > f.text && is_word(p[-1]))) {
                p++;
                continue;
            }
            const char *w = word_end(p, end);
            const Call *call = nullptr;
            const char *after = skip_space(w, end);
            if (after < end && *after == '(' &&
                format_call_found(p, static_cast<size_t>(w - p), &call)) {
                const char *pre = p;
                const char *from = f.text;
                if (p - f.text > 40)
                    from = p - 40;
                if (!is_definition(from, pre) && (!call->pp_only || in_pp)) {
                    Array<Span> args;
                    split_args(end, after, &args);
                    if (args.n > call->format) {
                        const Span a = args[call->format];
                        auto len = static_cast<size_t>(a.end - a.begin);
                        bool wrapper =
                            (len == 3 && !memcmp(a.begin, "fmt", 3)) ||
                            (len == 3 && !memcmp(a.begin, "msg", 3));
                        if (!wrapper) {
                            Array<char *> fmts;
                            formats_of(a, &fmts);
                            int line = 1;
                            for (const char *q = f.text; q < p; q++) {
                                if (*q == '\n')
                                    line++;
                            }
                            for (int k = 0; k < fmts.n; k++) {
                                Site &s = sites->add();
                                s.format = fmts[k];
                                s.path = f.path;
                                s.line = line;
                            }
                        }
                    }
                    free(args.v);
                }
            }
            p = w;
        }
    }
}

struct FormatRow {
    char *text = nullptr;
    char *id = nullptr;
    int line = 0;
};

char *copy_n(const char *s, size_t n)
{
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

int run_diagids(Context &c)
{
    size_t length = 0;
    char *text =
        vtest_suite::file_text(c.path("src/diag/diagnostic-ids.inc"), &length);
    if (!text) {
        c.print("gen-diagids: cannot read src/diag/diagnostic-ids.inc");
        return 1;
    }
    Array<char *> ids;
    Array<int> id_lines;
    Array<FormatRow> formats;
    int line = 0;
    for (const char *p = text; *p;) {
        line++;
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        if (!strncmp(p, "DID(", 4)) {
            const char *end = p + 4;
            while (end < p + n && *end != ',')
                end++;
            ids.add() = copy_n(p + 4, static_cast<size_t>(end - p - 4));
            id_lines.add() = line;
        } else if (!strncmp(p, "DFMT(\"", 6)) {
            const char *s = p + 6;
            const char *q = s;
            while (q < p + n && *q != '"') {
                if (*q == '\\')
                    q++;
                q++;
            }
            const char *after = q + 1;
            while (after < p + n && (*after == ',' || *after == ' '))
                after++;
            const char *close = p + n;
            while (close > after && *(close - 1) != ')')
                close--;
            FormatRow &r = formats.add();
            r.text = copy_n(s, static_cast<size_t>(q - s));
            size_t k = 0;
            for (size_t m = 0; r.text[m]; m++) {
                if (r.text[m] == '\\' && r.text[m + 1])
                    m++;
                r.text[k++] = r.text[m];
            }
            r.text[k] = 0;
            r.id = copy_n(after, static_cast<size_t>(close - 1 - after));
            r.line = line;
        }
        if (!e)
            break;
        p = e + 1;
    }
    int bad = 0;
    for (int i = 1; i < ids.n; i++) {
        int cmp = strcmp(ids[i - 1], ids[i]);
        if (cmp == 0) {
            c.print("src/diag/diagnostic-ids.inc:%d: DID(%s) is a duplicate",
                    id_lines[i], ids[i]);
            bad++;
        } else if (cmp > 0) {
            c.print("src/diag/diagnostic-ids.inc:%d: DID(%s) is out of order",
                    id_lines[i], ids[i]);
            bad++;
        }
    }
    for (int i = 0; i < formats.n; i++) {
        FormatRow r = formats[i];
        if (i) {
            int cmp = strcmp(formats[i - 1].text, r.text);
            if (cmp == 0) {
                c.print("src/diag/diagnostic-ids.inc:%d: DFMT is a duplicate",
                        r.line);
                bad++;
            } else if (cmp > 0) {
                c.print("src/diag/diagnostic-ids.inc:%d: DFMT is out of order",
                        r.line);
                bad++;
            }
        }
    }
    for (int i = 0; i < formats.n; i++) {
        bool found = false;
        for (int k = 0; k < ids.n && !found; k++)
            found = !strcmp(ids[k], formats[i].id);
        if (!found) {
            c.print("src/diag/diagnostic-ids.inc:%d: DFMT names %s, which is "
                    "no DID",
                    formats[i].line, formats[i].id);
            bad++;
        }
    }
    Array<Site> sites;
    sites_collect(c, &sites);
    if (c.verbose) {
        for (int i = 0; i < sites.n; i++)
            c.print("FMT %s", sites[i].format);
    }
    for (int i = 0; i < sites.n; i++) {
        bool found = false;
        for (int k = 0; k < formats.n && !found; k++)
            found = !strcmp(formats[k].text, sites[i].format);
        if (!found) {
            c.print("%s:%d: the format \"%s\" has no DFMT row (run "
                    "vtest snapshot diagids)",
                    sites[i].path, sites[i].line, sites[i].format);
            bad++;
        }
    }
    if (bad)
        return 1;
    return 0;
}

Check gen_diagids = {.name = "gen-diagids",
                     .about = "diagnostic-ids.inc: sorted, unique, ids exist, "
                              "every source format has a row",
                     .run = run_diagids,
                     .in_all = false};
CheckRegistration gen_diagids_registration(&gen_diagids);

} // namespace

} // namespace vtest_check
