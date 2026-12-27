/*
 * vtest --gen diagids [--check]: src/diag/diagnostic-ids.h, regenerated from the sources, without clang.
 *
 * The header is checked in: diagnostic_ids' rows (name, class, group) for the ids and format_ids'
 * rows (format, id) for the formats the compiler's diagnostic calls pass, both sorted by strcmp
 * (diag/record.cpp binary-searches the formats).  Without --check the table is rewritten from
 *   - the format literals the calls of CALLS (the diagnostic functions of the sources, with the
 *     argument that is the format) pass,
 *   - the ids the sources set themselves (`d->id = "name"`),
 *   - clang's names, classes, -W groups and templates, recorded in src/diag/clang-diagnostic-names.tsv
 *     by `vtest --snapshot diagids` (src/scripts/clangdiag.py names; the one place clang's .td files are read),
 *   - the table as it stands: a format already in it keeps its id (the match of a vcc format to a
 *     clang diagnostic is a judgement made once, by hand or by the earlier matcher); a format new to it
 *     gets the clang diagnostic whose template reads the same, else `vcc_` and its words.
 * Rows no call passes any more are dropped.  --check holds the table's own consistency (sorted,
 * unique, every format's id is an id), that every format has its row and that regenerating gives the file.
 */
#include <algorithm>
#include <array>
#include <ctype.h>
#include <stdio.h>
#include "common/format.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Call {
    const char *name;
    int format; /* the index of the format argument */
    const char *
        kind; /* the class of the diagnostic it reports: "?" when the call says */
    bool pp_only; /* PP_ERROR and friends: only in frontend/pp and diag */
};

/* the diagnostic calls of today's sources (VFORMAT(n, m) of each declaration: format index n - 1),
   and PP_ERROR and friends (frontend/pp/pp-internal.h) */
constexpr std::array<Call, 26> calls = {{
    {.name = "report_fatal", .format = 2, .kind = "error", .pp_only = false},
    {.name = "report_note", .format = 2, .kind = "note", .pp_only = false},
    {.name = "report_error", .format = 2, .kind = "error", .pp_only = false},
    {.name = "report_flag_error",
     .format = 6,
     .kind = "error",
     .pp_only = false},
    {.name = "report", .format = 7, .kind = "?", .pp_only = false},
    {.name = "report_warning",
     .format = 9,
     .kind = "warning",
     .pp_only = false},
    {.name = "report_runtime_defer",
     .format = 8,
     .kind = "warning",
     .pp_only = false},
    {.name = "report_extension",
     .format = 4,
     .kind = "warning",
     .pp_only = false},
    {.name = "report_warning_begin",
     .format = 5,
     .kind = "warning",
     .pp_only = false},
    {.name = "format_check_report",
     .format = 7,
     .kind = "warning",
     .pp_only = false},
    {.name = "CC_REPORT_EXTENSION",
     .format = 4,
     .kind = "warning",
     .pp_only = false},
    {.name = "CC_REPORT_EXTENSION_MICROSOFT",
     .format = 5,
     .kind = "warning",
     .pp_only = false},
    {.name = "CC_REPORT_EXTENSION_DELETE",
     .format = 6,
     .kind = "warning",
     .pp_only = false},
    {.name = "codegen_diagnostic_report",
     .format = 2,
     .kind = "?",
     .pp_only = false},
    {.name = "codegen_error_report",
     .format = 2,
     .kind = "error",
     .pp_only = false},
    {.name = "codegen_fatal_report",
     .format = 2,
     .kind = "error",
     .pp_only = false},
    {.name = "codegen_assembler_error_report",
     .format = 1,
     .kind = "error",
     .pp_only = false},
    {.name = "report_at", .format = 3, .kind = "?", .pp_only = false},
    {.name = "report_extended", .format = 2, .kind = "?", .pp_only = false},
    {.name = "warning_report",
     .format = 5,
     .kind = "warning",
     .pp_only = false},
    {.name = "record_begin", .format = 3, .kind = "?", .pp_only = false},
    {.name = "record_note_add", .format = 3, .kind = "note", .pp_only = false},
    {.name = "macro_note_at", .format = 3, .kind = "note", .pp_only = false},
    {.name = "PP_ERROR", .format = 2, .kind = "error", .pp_only = true},
    {.name = "PP_FATAL", .format = 2, .kind = "error", .pp_only = true},
    {.name = "PP_WARN", .format = 2, .kind = "warning", .pp_only = true},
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
void split_args(const char *n, const char *i, common::vector<Span> *args)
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
                args->push_back(trimmed(cur, j));
                return;
            }
        } else if (ch == ',' && depth == 1) {
            args->push_back(trimmed(cur, j));
            j++;
            cur = j;
            continue;
        }
        j++;
    }
}

/* Python's unicode_escape, for what format strings use */
void decode_into(const char *b, const char *e, common::vector<char> *out)
{
    for (const char *p = b; p < e; p++) {
        if (*p != '\\' || p + 1 >= e) {
            out->push_back(*p);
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
                val = val * 16 + common::hex_digit_value(*++p);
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
                out->push_back('\\');
            }
            break;
        }
        out->push_back(v);
    }
}

/* ("..."\s*)+ at p: decoded into OUT, the end of the sequence, or null when there is no literal */
const char *literals_parse(const char *p, const char *end,
                           common::vector<char> *out)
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
        if (p + 1 < a.end && p[0] == '\\' &&
            p[1] == '\n') { /* a macro's line continuation */
            p += 2;
            continue;
        }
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

char *array_text(common::vector<char> *a)
{
    char *r = static_cast<char *>(malloc(a->size() + 1));
    if (!a->empty())
        memcpy(r, a->data(), a->size());
    r[a->size()] = 0;
    return r;
}

/* the formats an argument is made of: one literal, or both arms of `c ? "a" : "b"` */
void formats_of(Span a, common::vector<char *> *out)
{
    size_t n = 0;
    char *s = comment_free(a, &n);
    const char *end = s + n;
    common::vector<char> one;
    const char *q = literals_parse(s, end, &one);
    if (q == end && n) {
        out->push_back(array_text(&one));
        return;
    }
    const char *m = s;
    while (m < end && *m != '"' && *m != '?')
        m++;
    if (m >= end || *m != '?')
        return;
    m = skip_space(m + 1, end);
    common::vector<char> first, second;
    q = literals_parse(m, end, &first);
    if (!q || q >= end || *q != ':')
        return;
    q = skip_space(q + 1, end);
    const char *r = literals_parse(q, end, &second);
    if (r != end)
        return;
    out->push_back(array_text(&first));
    out->push_back(array_text(&second));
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
    const char *kind = "?";
    const char *path = nullptr;
    int line = 0;
};

/* whether a file is in one of the scanned directories */
bool directory_of(const char *path, const char **dir)
{
    size_t i = 0;
    while (i < directories.size() && !starts_with(path, directories[i]))
        i++;
    if (i == directories.size())
        return false;
    *dir = directories[i];
    return true;
}

void sites_collect(Context &c, common::vector<Site> *sites)
{
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        bool wanted = ends_with(f.path, ".cpp");
        bool in_pp = false;
        const char *dir = nullptr;
        if (wanted)
            wanted = directory_of(f.path, &dir);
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
                    common::vector<Span> args;
                    split_args(end, after, &args);
                    if (std::ssize(args) > call->format) {
                        const Span a = args[call->format];
                        auto len = static_cast<size_t>(a.end - a.begin);
                        bool wrapper =
                            (len == 3 && !memcmp(a.begin, "fmt", 3)) ||
                            (len == 3 && !memcmp(a.begin, "msg", 3));
                        if (!wrapper) {
                            common::vector<char *> fmts;
                            formats_of(a, &fmts);
                            int line = 1;
                            for (const char *q = f.text; q < p; q++) {
                                if (*q == '\n')
                                    line++;
                            }
                            for (int k = 0; k < std::ssize(fmts); k++) {
                                Site &s = sites->emplace_back();
                                s.format = fmts[k];
                                s.kind = call->kind;
                                s.path = f.path;
                                s.line = line;
                            }
                        }
                    }
                    free(args.data());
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

/* formats that are no row: the call site sets the id itself (the format serves several) */
constexpr std::array<const char *, 5> formats_without_row = {
    "%.*s", "%s%sinitializing '%s' with an expression of type '%s'%s",
    "%s%spassing '%s' to parameter of type '%s'%s",
    "%s%sreturning '%s' from a function with result type '%s'%s",
    "%s%sassigning to '%s' from '%s'%s"};

bool format_has_no_row(const char *format)
{
    size_t i = 0;
    while (i < formats_without_row.size() &&
           strcmp(formats_without_row[i], format))
        i++;
    return i < formats_without_row.size();
}

constexpr char conversion_mark = '\x01';

/* a vcc format as text: printf conversions become the mark, clang's " [-Wflag]" suffix goes */
void format_normalize(const char *s, common::vector<char> *out)
{
    size_t n = strlen(s);
    for (size_t i = 0; i < n; i++) {
        if (s[i] != '%') {
            out->push_back(s[i]);
            continue;
        }
        if (i + 1 < n && s[i + 1] == '%') {
            out->push_back('%');
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < n && strchr("-+ #0", s[j]))
            j++;
        if (j < n && s[j] == '*')
            j++;
        else
            while (j < n && isdigit(static_cast<unsigned char>(s[j])))
                j++;
        if (j < n && s[j] == '.') {
            j++;
            if (j < n && s[j] == '*')
                j++;
            else
                while (j < n && isdigit(static_cast<unsigned char>(s[j])))
                    j++;
        }
        while (j < n && strchr("hlzjtL", s[j]))
            j++;
        if (j < n && s[j] && strchr("diouxXeEfgGcsp", s[j])) {
            out->push_back(conversion_mark);
            i = j;
        } else {
            out->push_back('%');
        }
    }
    if (!out->empty() && out->back() == ']') {
        int open = static_cast<int>(out->size()) - 1;
        while (open >= 0 && (*out)[open] != '[')
            open--;
        if (open >= 0) {
            int len = static_cast<int>(out->size()) - 2 - open;
            bool flag =
                len >= 2 && (*out)[open + 1] == '-' && (*out)[open + 2] == 'W';
            bool mark = len == 1 && (*out)[open + 1] == conversion_mark;
            if (flag || mark) {
                out->resize(static_cast<size_t>(open));
                while (!out->empty() && is_space(out->back()))
                    out->pop_back();
            }
        }
    }
}

/* a clang template as text, conversions (%0, %q1) the mark; false for a template with %select and friends */
bool template_normalize(const char *s, common::vector<char> *out)
{
    for (const char *p = s; *p; p++) {
        if (*p != '%') {
            out->push_back(*p);
            continue;
        }
        p++;
        if (*p == '%') {
            out->push_back('%');
            continue;
        }
        const char *q = p;
        while (*q >= 'a' && *q <= 'z')
            q++;
        if (!isdigit(static_cast<unsigned char>(*q)))
            return false;
        out->push_back(conversion_mark);
        p = q;
    }
    return true;
}

struct ClangName {
    char *name = nullptr;
    char *kind = nullptr;
    char *group = nullptr;
    char *text = nullptr;
};

/* the next tab separated field of a line, NUL ended in place */
char *field_next(char **p)
{
    char *start = *p;
    char *tab = strchr(start, '\t');
    if (tab) {
        *tab = 0;
        *p = tab + 1;
    } else {
        *p = start + strlen(start);
    }
    return start;
}

void template_unescape(char *s)
{
    char *w = s;
    for (const char *r = s; *r; r++) {
        if (*r == '\\' && r[1] == 'n') {
            *w++ = '\n';
            r++;
        } else if (*r == '\\' && r[1] == 't') {
            *w++ = '\t';
            r++;
        } else if (*r == '\\' && r[1] == '\\') {
            *w++ = '\\';
            r++;
        } else {
            *w++ = *r;
        }
    }
    *w = 0;
}

/* clang-diagnostic-names.tsv: the version (first line), then name, class, group, template */
bool names_load(Context &c, common::vector<ClangName> *names, char **version)
{
    size_t length = 0;
    char *text = vtest_suite::file_text(
        c.path("src/diag/clang-diagnostic-names.tsv"), &length);
    if (!text) {
        c.print("gen-diagids: cannot read src/diag/clang-diagnostic-names.tsv "
                "(vtest --snapshot diagids)");
        return false;
    }
    *version = copy_n("", 0);
    for (char *p = text; *p;) {
        char *e = strchr(p, '\n');
        if (e)
            *e = 0;
        if (*p == '#') {
            const char *v = strstr(p, "clang ");
            const char *colon = nullptr;
            if (v)
                colon = strchr(v, ':');
            if (colon)
                *version = copy_n(v + 6, static_cast<size_t>(colon - v - 6));
        } else if (*p) {
            char *q = p;
            ClangName &n = names->emplace_back();
            n.name = field_next(&q);
            n.kind = field_next(&q);
            n.group = field_next(&q);
            n.text = field_next(&q);
            template_unescape(n.text);
        }
        if (!e)
            break;
        p = e + 1;
    }
    return true;
}

/* a clang class a call of that kind can report */
bool kind_fits(const char *clang, const char *kind)
{
    if (!strcmp(kind, "?"))
        return true;
    if (!strcmp(kind, "warning"))
        return !strcmp(clang, "warning") || !strcmp(clang, "extension");
    return !strcmp(clang, kind);
}

/* the id of the clang diagnostic whose template reads as the format (the first by name), or null */
const char *clang_match(const common::vector<ClangName> &names,
                        const char *format, const char *kind)
{
    common::vector<char> want;
    format_normalize(format, &want);
    want.push_back(0);
    for (int i = 0; i < std::ssize(names); i++) {
        common::vector<char> have;
        if (!template_normalize(names[i].text, &have))
            continue;
        have.push_back(0);
        if (!strcmp(want.data(), have.data()) && kind_fits(names[i].kind, kind))
            return names[i].name;
    }
    return nullptr;
}

/* "vcc_" and the first seven words of the format, made unique among USED */
char *slug_make(const char *format, const common::vector<char *> &used)
{
    common::vector<char> text;
    format_normalize(format, &text);
    text.push_back(0);
    common::vector<char> out;
    for (const char *b = "vcc"; *b; b++)
        out.push_back(*b);
    int words = 0;
    for (const char *p = text.data(); *p && words < 7;) {
        if (!isalnum(static_cast<unsigned char>(*p))) {
            p++;
            continue;
        }
        out.push_back('_');
        while (isalnum(static_cast<unsigned char>(*p)))
            out.push_back(static_cast<char>(tolower(*p++)));
        words++;
    }
    if (!words) {
        for (const char *b = "_diag"; *b; b++)
            out.push_back(*b);
    }
    out.push_back(0);
    char *base = out.data();
    char *name = base;
    for (int i = 2;; i++) {
        bool taken = false;
        for (int k = 0; k < std::ssize(used) && !taken; k++)
            taken = !strcmp(used[k], name);
        if (!taken)
            return name;
        name = vtest_suite::text_format("%s_%d", base, i);
    }
}

/* the ids the sources set themselves: `->id = "name"` */
void explicit_ids(Context &c, common::vector<char *> *ids)
{
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        const char *dir = nullptr;
        if (!ends_with(f.path, ".cpp") || !directory_of(f.path, &dir))
            continue;
        const char *end = f.text + f.size;
        for (const char *p = f.text; p + 8 < end; p++) {
            if (memcmp(p, "->id = \"", 8))
                continue;
            const char *w = p + 8;
            const char *e = word_end(w, end);
            if (e < end && *e == '"' && e > w)
                ids->push_back(copy_n(w, static_cast<size_t>(e - w)));
        }
    }
}

void quoted_append(common::vector<char> *out, const char *s)
{
    out->push_back('"');
    for (const char *p = s; *p; p++) {
        auto ch = static_cast<unsigned char>(*p);
        if (ch == '"' || ch == '\\') {
            out->push_back('\\');
            out->push_back(static_cast<char>(ch));
        } else if (ch >= 32 && ch < 127) {
            out->push_back(static_cast<char>(ch));
        } else {
            out->push_back('\\');
            out->push_back(static_cast<char>('0' + (ch >> 6)));
            out->push_back(static_cast<char>('0' + ((ch >> 3) & 7)));
            out->push_back(static_cast<char>('0' + (ch & 7)));
        }
    }
    out->push_back('"');
}

/* how a row of each of the header's tables starts, up to its first string's text */
constexpr const char *id_row_start = "    {.name = \"";
constexpr const char *format_row_start = "    {.fmt = \"";

void text_append(common::vector<char> *out, const char *s)
{
    for (const char *p = s; *p; p++)
        out->push_back(*p);
}

bool text_less(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

bool index_has(const common::vector<char *> &a, const char *s)
{
    for (int i = 0; i < std::ssize(a); i++) {
        if (!strcmp(a[i], s))
            return true;
    }
    return false;
}

/* the table's text from the sources, the names and the table as it stands */
bool table_generate(Context &c, const common::vector<char *> &old_ids,
                    const common::vector<FormatRow> &old_formats,
                    const common::vector<Site> &sites,
                    common::vector<char> *out)
{
    common::vector<ClangName> names;
    char *version = nullptr;
    if (!names_load(c, &names, &version))
        return false;
    common::vector<char *> formats;
    common::vector<const char *> kinds;
    for (int i = 0; i < std::ssize(sites); i++) {
        if (!format_has_no_row(sites[i].format) &&
            !index_has(formats, sites[i].format))
            formats.push_back(sites[i].format);
    }
    std::sort(formats.begin(), formats.end(), text_less);
    for (int i = 0; i < std::ssize(formats);
         i++) { /* the class of its first call that says one */
        const char *kind = "?";
        for (int k = 0; k < std::ssize(sites); k++) {
            if (!strcmp(sites[k].format, formats[i]) && !strcmp(kind, "?"))
                kind = sites[k].kind;
        }
        kinds.push_back(kind);
    }
    common::vector<char *> ids; /* the id of formats[i] */
    common::vector<char *> used;
    for (int i = 0; i < std::ssize(formats); i++) {
        char *id = nullptr;
        for (int k = 0; k < std::ssize(old_formats) && !id; k++) {
            if (!strcmp(old_formats[k].text, formats[i]))
                id = old_formats[k].id;
        }
        ids.push_back(id);
        if (id)
            used.push_back(id);
    }
    for (int i = 0; i < std::ssize(old_ids); i++) {
        if (!index_has(used, old_ids[i]))
            used.push_back(old_ids[i]);
    }
    for (int i = 0; i < std::ssize(formats); i++) {
        if (ids[i])
            continue;
        const char *clang = clang_match(names, formats[i], kinds[i]);
        if (clang) {
            ids[i] = copy_n(clang, strlen(clang));
        } else {
            ids[i] = slug_make(formats[i], used);
            used.push_back(ids[i]);
        }
        if (c.verbose)
            c.print("new: %s -> %s", formats[i], ids[i]);
    }
    common::vector<char *> did;
    for (int i = 0; i < std::ssize(ids); i++) {
        if (!index_has(did, ids[i]))
            did.push_back(ids[i]);
    }
    common::vector<char *> own;
    explicit_ids(c, &own);
    for (int i = 0; i < std::ssize(own); i++) {
        if (!index_has(did, own[i]))
            did.push_back(own[i]);
    }
    std::sort(did.begin(), did.end(), text_less);
    text_append(out, "/* generated by vtest --gen diagids from clang ");
    text_append(out, version);
    text_append(out, "'s Diagnostic*.td (src/diag/clang-diagnostic-names.tsv) "
                     "and vcc's sources: do not edit */\n"
                     "#pragma once\n"
                     "#include <array>\n\n"
                     "namespace diag\n"
                     "{\n\n");
    text_append(out,
                "/* an id: its name, clang's class (\"vcc\": vcc's own), -W "
                "group (\"\": none) */\n"
                "struct DiagnosticId {\n"
                "    const char *name, *kind, *group;\n"
                "};\n"
                "inline constexpr auto diagnostic_ids = "
                "std::to_array<DiagnosticId>({\n");
    for (int i = 0; i < std::ssize(did); i++) {
        const ClangName *clang = nullptr;
        for (int k = 0; k < std::ssize(names) && !clang; k++) {
            if (!strcmp(names[k].name, did[i]))
                clang = &names[k];
        }
        text_append(out, id_row_start);
        text_append(out, did[i]);
        text_append(out, "\", .kind = ");
        if (clang) {
            quoted_append(out, clang->kind);
            text_append(out, ", .group = ");
            quoted_append(out, clang->group);
        } else {
            text_append(out, R"("vcc", .group = "")");
        }
        text_append(out, "},\n");
    }
    text_append(out,
                "});\n\n"
                "/* every format vcc reports, sorted by strcmp: its id */\n"
                "struct FormatIdEntry {\n"
                "    const char *fmt, *id;\n"
                "};\n"
                "/* NOLINTBEGIN(modernize-raw-string-literal): every format "
                "is escaped the same way */\n"
                "inline constexpr auto format_ids = "
                "std::to_array<FormatIdEntry>({\n");
    for (int i = 0; i < std::ssize(formats); i++) {
        text_append(out, format_row_start);
        out->pop_back(); /* (quoted_append writes the quote) */
        quoted_append(out, formats[i]);
        text_append(out, ", .id = \"");
        text_append(out, ids[i]);
        text_append(out, "\"},\n");
    }
    text_append(out, "});\n"
                     "/* NOLINTEND(modernize-raw-string-literal) */\n\n"
                     "} // namespace diag\n");
    return true;
}

int run_diagids(Context &c)
{
    size_t length = 0;
    char *text =
        vtest_suite::file_text(c.path("src/diag/diagnostic-ids.h"), &length);
    if (!text) {
        c.print("gen-diagids: cannot read src/diag/diagnostic-ids.h");
        return 1;
    }
    common::vector<char *> ids;
    common::vector<int> id_lines;
    common::vector<FormatRow> formats;
    int line = 0;
    for (const char *p = text; *p;) {
        line++;
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        if (!strncmp(p, id_row_start, strlen(id_row_start))) {
            const char *s = p + strlen(id_row_start);
            const char *end = s;
            while (end < p + n && *end != '"')
                end++;
            ids.push_back(copy_n(s, static_cast<size_t>(end - s)));
            id_lines.push_back(line);
        } else if (!strncmp(p, format_row_start, strlen(format_row_start))) {
            const char *s = p + strlen(format_row_start);
            const char *q = s;
            while (q < p + n && *q != '"') {
                if (*q == '\\')
                    q++;
                q++;
            }
            /* , .id = "ID"}, */
            const char *after = q + 1;
            while (after < p + n && *after != '"')
                after++;
            if (after < p + n)
                after++;
            const char *close = after;
            while (close < p + n && *close != '"')
                close++;
            FormatRow &r = formats.emplace_back();
            r.text = copy_n(s, static_cast<size_t>(q - s));
            size_t k = 0;
            for (size_t m = 0; r.text[m]; m++) {
                if (r.text[m] == '\\' && r.text[m + 1])
                    m++;
                r.text[k++] = r.text[m];
            }
            r.text[k] = 0;
            r.id = copy_n(after, static_cast<size_t>(close - after));
            r.line = line;
        }
        if (!e)
            break;
        p = e + 1;
    }
    int bad = 0;
    for (int i = 1; i < std::ssize(ids); i++) {
        int cmp = strcmp(ids[i - 1], ids[i]);
        if (cmp == 0) {
            c.print("src/diag/diagnostic-ids.h:%d: the id %s is a duplicate",
                    id_lines[i], ids[i]);
            bad++;
        } else if (cmp > 0) {
            c.print("src/diag/diagnostic-ids.h:%d: the id %s is out of order",
                    id_lines[i], ids[i]);
            bad++;
        }
    }
    for (int i = 0; i < std::ssize(formats); i++) {
        FormatRow r = formats[i];
        if (i) {
            int cmp = strcmp(formats[i - 1].text, r.text);
            if (cmp == 0) {
                c.print(
                    "src/diag/diagnostic-ids.h:%d: the format is a duplicate",
                    r.line);
                bad++;
            } else if (cmp > 0) {
                c.print(
                    "src/diag/diagnostic-ids.h:%d: the format is out of order",
                    r.line);
                bad++;
            }
        }
    }
    for (int i = 0; i < std::ssize(formats); i++) {
        bool found = false;
        for (int k = 0; k < std::ssize(ids) && !found; k++)
            found = !strcmp(ids[k], formats[i].id);
        if (!found) {
            c.print("src/diag/diagnostic-ids.h:%d: the format names %s, which "
                    "is no id",
                    formats[i].line, formats[i].id);
            bad++;
        }
    }
    common::vector<Site> sites;
    sites_collect(c, &sites);
    if (c.verbose) {
        for (int i = 0; i < std::ssize(sites); i++)
            c.print("FMT %s", sites[i].format);
    }
    for (int i = 0; i < std::ssize(sites); i++) {
        bool found = format_has_no_row(sites[i].format);
        for (int k = 0; k < std::ssize(formats) && !found; k++)
            found = !strcmp(formats[k].text, sites[i].format);
        if (!found) {
            c.print("%s:%d: the format \"%s\" has no row (run "
                    "vtest --gen diagids)",
                    sites[i].path, sites[i].line, sites[i].format);
            bad++;
        }
    }
    common::vector<char> regenerated;
    if (!table_generate(c, ids, formats, sites, &regenerated))
        return 1;
    if (!c.check) {
        FILE *f = fopen(c.path("src/diag/diagnostic-ids.h"), "w");
        if (!f)
            return 2;
        fwrite(regenerated.data(), 1, regenerated.size(), f);
        fclose(f);
        c.print("src/diag/diagnostic-ids.h: %d sites",
                static_cast<int>(sites.size()));
        return 0;
    }
    if (regenerated.size() != length ||
        memcmp(regenerated.data(), text, length)) {
        c.print("src/diag/diagnostic-ids.h is out of date: run vtest --gen "
                "diagids");
        bad++;
    }
    if (bad)
        return 1;
    return 0;
}

Check gen_diagids = {.name = "gen-diagids",
                     .about = "diagnostic-ids.h: sorted, unique, ids exist, "
                              "every source format has a row",
                     .run = run_diagids,
                     .in_all = false};
CheckRegistration gen_diagids_registration(&gen_diagids);

} // namespace

} // namespace vtest_check
