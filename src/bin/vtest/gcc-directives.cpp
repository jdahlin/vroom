#include "gcc-directives.h"
#include "collect.h"
#include <ctype.h>
#include <host/posix.h>
#include "port/glob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <array>

namespace vtest_suite
{

namespace
{

/* the triple selectors are matched against: the target's, as GCC's config.guess would say */
const char *host_triple()
{
    if (expect_arch)
        return "aarch64-unknown-linux-gnu";
    return "x86_64-pc-linux-gnu";
}

/* TEXT has PREFIX at AT (no exception for an AT past the end) */
constexpr size_t not_found = static_cast<size_t>(-1);

bool starts_with_at(const char *text, size_t size, size_t at,
                    const char *prefix)
{
    size_t length = strlen(prefix);
    return at <= size && size - at >= length &&
           !memcmp(text + at, prefix, length);
}

/* the first C at or after FROM, or not_found */
size_t find_char(const char *text, size_t size, size_t from, char c)
{
    for (size_t i = from; i < size; i++)
        if (text[i] == c)
            return i;
    return not_found;
}

bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v';
}

/* Tcl list words of [begin, end): nested braces, quoted words, no expansion */
bool words_read(const char *begin, const char *end, Array<Word> *out)
{
    const char *p = begin;
    while (p < end) {
        if (is_blank(*p)) {
            p++;
            continue;
        }
        Word &w = out->add();
        if (*p == '{') {
            int depth = 1;
            const char *start = ++p;
            while (p < end && depth) {
                if (*p == '\\') {
                    p += 2;
                    continue;
                }
                if (*p == '{')
                    depth++;
                if (*p == '}')
                    depth--;
                p++;
            }
            if (depth)
                return false;
            w.is_list = true;
            if (!words_read(start, p - 1, &w.kids))
                return false;
        } else if (*p == '"') {
            const char *start = ++p;
            while (p < end && *p != '"') {
                if (*p == '\\')
                    p++;
                p++;
            }
            if (p >= end)
                return false;
            w.text = text_format("%.*s", static_cast<int>(p - start), start);
            p++;
        } else {
            const char *start = p;
            while (p < end && !is_blank(*p) && *p != '}')
                p++;
            if (start == p)
                return false;
            w.text = text_format("%.*s", static_cast<int>(p - start), start);
        }
    }
    return true;
}

bool word_is(const Word &w, const char *text)
{
    return !w.is_list && w.text && !strcmp(w.text, text);
}

Tri tri_and(Tri a, Tri b)
{
    if (a == Tri::No || b == Tri::No)
        return Tri::No;
    if (a == Tri::Unknown || b == Tri::Unknown)
        return Tri::Unknown;
    return Tri::Yes;
}

Tri tri_or(Tri a, Tri b)
{
    if (a == Tri::Yes || b == Tri::Yes)
        return Tri::Yes;
    if (a == Tri::Unknown || b == Tri::Unknown)
        return Tri::Unknown;
    return Tri::No;
}

bool in_list(const char *name, std::initializer_list<const char *> list)
{
    bool found = false;
    for (const char *n : list)
        found |= !strcmp(name, n);
    return found;
}

Tri selector_text(const char *expr)
{
    int dashes = 0;
    for (const char *p = expr; *p; p++)
        dashes += *p == '-';
    if (strstr(expr, "-*-") || !strcmp(expr, "*-*-*") || dashes >= 2) {
        if (port::glob_match(expr, host_triple()))
            return Tri::Yes;
        return Tri::No;
    }
    if (in_list(expr, {"indirect_calls",
                       "indirect_jumps",
                       "nonlocal_goto",
                       "label_values",
                       "untyped_assembly",
                       "non_strict_prototype",
                       "int32plus",
                       "ptr32plus",
                       "size32plus",
                       "int128",
                       "double64",
                       "double64plus",
                       "lp64",
                       "exceptions",
                       "named_sections",
                       "fpic",
                       "large_initializer",
                       "alloca",
                       "return_address",
                       "c99_runtime",
                       "int32",
                       "stdint_types",
                       "inf",
                       "inff"}))
        return Tri::Yes;
    if (!strcmp(expr, "sse2_runtime")) {
        if (expect_arch)
            return Tri::No;
        return Tri::Yes;
    }
    if (in_list(expr, {"ia32", "ilp32", "newlib_nano_io", "freestanding",
                       "stack_size"}))
        return Tri::No;
    return Tri::Unknown;
}

/* the selector in WORDS[from, to): a list of words */
Tri selector_words(Array<Word> &words, int from, int to)
{
    if (from < to && word_is(words[from], "target"))
        from++;
    if (from >= to)
        return Tri::Unknown;
    for (int i = from; i < to; i++)
        if (word_is(words[i], "||"))
            return tri_or(selector_words(words, from, i),
                          selector_words(words, i + 1, to));
    for (int i = from; i < to; i++)
        if (word_is(words[i], "&&"))
            return tri_and(selector_words(words, from, i),
                           selector_words(words, i + 1, to));
    if (word_is(words[from], "!")) {
        Tri v = selector_words(words, from + 1, to);
        if (v == Tri::Unknown)
            return v;
        if (v == Tri::Yes)
            return Tri::No;
        return Tri::Yes;
    }
    Tri value = Tri::No;
    for (int i = from; i < to; i++) {
        if (words[i].is_list)
            value = tri_or(value,
                           selector_words(words[i].kids, 0, words[i].kids.n));
        else
            value = tri_or(value, selector_text(words[i].text));
    }
    return value;
}

Tri selector(Word &w)
{
    if (!w.is_list)
        return selector_text(w.text);
    return selector_words(w.kids, 0, w.kids.n);
}

/* shlex.split for option strings: blanks, quotes and backslashes */
void shell_split(const char *text, Array<char *> *out)
{
    const char *p = text;
    while (*p) {
        while (is_blank(*p))
            p++;
        if (!*p)
            break;
        char *word = static_cast<char *>(malloc(strlen(p) + 1));
        size_t n = 0;
        while (*p && !is_blank(*p)) {
            if (*p == '"' || *p == '\'') {
                char quote = *p++;
                while (*p && *p != quote) {
                    if (quote == '"' && *p == '\\' && p[1])
                        p++;
                    word[n++] = *p++;
                }
                if (*p)
                    p++;
            } else if (*p == '\\' && p[1]) {
                word[n++] = p[1];
                p += 2;
            } else
                word[n++] = *p++;
        }
        word[n] = 0;
        out->add() = word;
    }
}

} // namespace

bool dg_directives(const char *source, Array<Word> *out)
{
    const char *line = source;
    while (*line) {
        const char *end = strchr(line, '\n');
        size_t length = 0;
        if (end)
            length = static_cast<size_t>(end - line);
        else
            length = strlen(line);
        const char *text = line;
        size_t size = length;
        for (size_t at = find_char(text, size, 0, '{'); at != not_found;
             at = find_char(text, size, at + 1, '{')) {
            size_t p = at + 1;
            while (p < size && is_blank(text[p]))
                p++;
            if (!starts_with_at(text, size, p, "dg-"))
                continue;
            size_t q = p + 3;
            while (q < size && (isalnum(static_cast<unsigned char>(text[q])) ||
                                text[q] == '-' || text[q] == '_'))
                q++;
            int depth = 0;
            bool quoted = false;
            size_t finish = not_found;
            for (size_t i = at; i < size; i++) {
                if (i && text[i - 1] == '\\')
                    continue;
                if (text[i] == '"')
                    quoted = !quoted;
                if (!quoted) {
                    if (text[i] == '{')
                        depth++;
                    if (text[i] == '}')
                        depth--;
                    if (!depth) {
                        finish = i + 1;
                        break;
                    }
                }
            }
            if (finish == not_found)
                return false;
            const char *rest = text + finish;
            size_t rest_size = size - finish;
            size_t again = find_char(rest, rest_size, 0, '{');
            while (again != not_found) {
                size_t r = again + 1;
                while (r < rest_size && is_blank(rest[r]))
                    r++;
                if (starts_with_at(rest, rest_size, r, "dg-"))
                    return false;
                again = find_char(rest, rest_size, again + 1, '{');
            }
            Word &list = out->add();
            list.is_list = true;
            if (!words_read(line + at, line + finish, &list.kids))
                return false;
            /* the directive is the one braced word the scan read: its words are the list's first kid */
            Array<Word> inner;
            if (list.kids.n != 1 || !list.kids[0].is_list)
                return false;
            inner = list.kids[0].kids;
            list.kids = inner;
            break;
        }
        if (!end)
            break;
        line = end + 1;
    }
    return true;
}

namespace
{

bool has_target_changing(Array<char *> &opts)
{
    bool found = false;
    for (int i = 0; i < opts.n; i++)
        found |= in_list(opts[i],
                         {"-m32", "-mx32", "-mbig-endian", "-mlittle-endian"});
    return found;
}

/* one directive of an action; null when it applies (flags added), else why not */
const char *directive_apply(Array<Word> &d, const char *action,
                            Array<char *> *flags)
{
    const char *name = d[0].text;
    int argc = d.n - 1;
    if (!strcmp(name, "dg-options") || !strcmp(name, "dg-additional-options")) {
        if (argc < 1 || argc > 2 || d[1].is_list)
            return "malformed options";
        Tri applies = Tri::Yes;
        if (argc == 2)
            applies = selector(d[2]);
        if (applies == Tri::Unknown)
            return "unknown options selector";
        if (applies == Tri::Yes) {
            Array<char *> opts;
            shell_split(d[1].text, &opts);
            if (has_target_changing(opts))
                return "unsupported target-changing options";
            if (!strcmp(name, "dg-options"))
                flags->n = 0;
            for (int i = 0; i < opts.n; i++)
                flags->add() = opts[i];
        }
        return nullptr;
    }
    if (!strcmp(name, "dg-do")) {
        if (argc < 1 || argc > 2 || d[1].is_list || strcmp(d[1].text, action))
            return "unsupported dg-do action";
        Tri applies = Tri::Yes;
        if (argc == 2)
            applies = selector(d[2]);
        if (applies == Tri::No)
            return "dg-do target mismatch";
        if (applies == Tri::Unknown)
            return "unknown dg-do selector";
        return nullptr;
    }
    if (!strcmp(name, "dg-require-effective-target")) {
        Tri applies = selector_words(d, 1, d.n);
        if (applies == Tri::Yes)
            return nullptr;
        if (applies == Tri::No)
            return "unavailable effective target";
        return "unsupported effective target";
    }
    if (!strcmp(name, "dg-skip-if") || !strcmp(name, "dg-xfail-if")) {
        if (argc < 2 || argc > 4)
            return "malformed dg-skip-if/dg-xfail-if";
        Tri applies = selector(d[2]);
        if (applies == Tri::No)
            return nullptr;
        if (applies == Tri::Unknown || argc > 2)
            return "unsupported dg-skip-if/dg-xfail-if selector or flags";
        if (!strcmp(name, "dg-skip-if"))
            return "dg-skip-if applies";
        return nullptr; /* an applicable xfail is still run: the verdict is pass or fail */
    }
    if ((!strcmp(name, "dg-require-alias") ||
         !strcmp(name, "dg-require-weak")) &&
        argc == 1 && !d[1].is_list && !*d[1].text)
        return nullptr;
    if (!strcmp(name, "dg-require-stack-size") && argc == 1)
        return nullptr;
    if (!strcmp(name, "dg-add-options") && argc == 1 && !d[1].is_list &&
        (!strcmp(d[1].text, "ieee") || !strcmp(d[1].text, "stack_size")))
        return nullptr;
    return "unsupported directive";
}

} // namespace

bool dg_replaces_default_options(const char *source)
{
    Array<Word> ds;
    if (!dg_directives(source, &ds))
        return false;
    for (int i = 0; i < ds.n; i++) {
        Array<Word> &d = ds[i].kids;
        if (d.n < 2 || !word_is(d[0], "dg-options"))
            continue;
        if (d.n == 2 || selector(d[2]) == Tri::Yes)
            return true;
    }
    return false;
}

void dg_configure(const char *source, bool torture, DgConfiguration *out,
                  const char *default_action)
{
    Array<Word> ds;
    if (!dg_directives(source, &ds)) {
        out->reason = "malformed or unsupported directive syntax";
        return;
    }
    const char *action = default_action;
    int actions = 0;
    for (int i = 0; i < ds.n; i++)
        if (ds[i].kids.n && word_is(ds[i].kids[0], "dg-do")) {
            actions++;
            if (ds[i].kids.n > 1)
                action = ds[i].kids[1].text;
            else
                action = nullptr;
        }
    if (actions > 1) {
        out->reason = "multiple dg-do directives";
        return;
    }
    if (!action || !in_list(action, {"compile", "assemble", "link", "run"})) {
        out->reason = "unsupported dg-do action";
        return;
    }
    Array<char *> flags;
    for (int i = 0; i < ds.n; i++) {
        Array<Word> &d = ds[i].kids;
        if (!d.n || d[0].is_list) {
            out->reason = "malformed or unsupported directive syntax";
            return;
        }
        if (!strcmp(d[0].text, "dg-additional-sources")) {
            if (d.n < 2 || d.n > 3 || d[1].is_list) {
                out->reason = "malformed dg-additional-sources";
                return;
            }
            Tri applies = Tri::Yes;
            if (d.n == 3)
                applies = selector(d[2]);
            if (applies == Tri::Unknown) {
                out->reason = "unknown additional-sources selector";
                return;
            }
            if (applies == Tri::Yes)
                shell_split(d[1].text, &out->companions);
            continue;
        }
        if (const char *why = directive_apply(d, action, &flags)) {
            out->reason = why;
            return;
        }
    }
    if (!torture && !dg_replaces_default_options(source)) {
        out->flags.add() = text_dup("-ansi");
        out->flags.add() = text_dup("-pedantic-errors");
    }
    for (int i = 0; i < flags.n; i++)
        out->flags.add() = flags[i];
    out->action = action;
}

namespace
{

/* TEXT with every FROM removed (in place) */
void remove_all(char *text, const char *from)
{
    size_t n = strlen(from);
    for (char *at = nullptr; (at = strstr(text, from));)
        memmove(at, at + n, strlen(at + n) + 1);
}

} // namespace

const char *dg_legacy_options(const char *path, const char *opt,
                              Array<char *> *flags, bool *present)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    *present = text != nullptr;
    if (!text)
        return nullptr;
    /* the script without comments and blank lines, each line trimmed, joined by newlines */
    char *body = static_cast<char *>(malloc(length + 2));
    size_t n = 0;
    char *rest = text;
    for (char *line = nullptr; (line = strsep(&rest, "\n"));) {
        while (is_blank(*line))
            line++;
        size_t l = strlen(line);
        while (l && is_blank(line[l - 1]))
            line[--l] = 0;
        if (!l || *line == '#')
            continue;
        if (n)
            body[n++] = '\n';
        memcpy(body + n, line, l);
        n += l;
    }
    body[n] = 0;
    const char *src = body;
    const char *prefix = "load_lib target-supports.exp\n";
    if (!strncmp(src, prefix, strlen(prefix)))
        src += strlen(prefix);
    char *work = text_dup(src);
    remove_all(
        work,
        "if { ! [check_effective_target_nonlocal_goto] } {\nreturn 1\n}\n");
    remove_all(work, "if [istarget \"epiphany-*-*\"] {\nreturn 1\n}\n");
    remove_all(work, "if [istarget \"nvptx-*-*\"] {\nreturn 1\n}\n");
    remove_all(
        work, "if { [check_effective_target_freestanding] } {\nreturn 1;\n}\n");
    if (!strcmp(work, "return 0") || !strcmp(work, "return 0;"))
        return nullptr;
    const char *set_flags = "set additional_flags ";
    if (!strncmp(work, set_flags, strlen(set_flags))) {
        char *tail = work + strlen(set_flags);
        char *ret = strstr(tail, "\nreturn 0");
        if (ret && !ret[strlen("\nreturn 0")]) {
            Array<Word> parsed;
            if (words_read(tail, ret, &parsed) && parsed.n == 1 &&
                !parsed[0].is_list) {
                shell_split(parsed[0].text, flags);
                return nullptr;
            }
        }
    }
    static constexpr std::array<const char *, 2> patterns = {"*-flto*",
                                                             "*-Og*"};
    char *level = text_format("-O%s", opt);
    for (const char *pattern : patterns) {
        char *expected =
            text_format("set torture_eval_before_compile {\nif {[string match "
                        "{%s} \"$option\"]} {\ncontinue\n}\n}\nreturn 0",
                        pattern);
        if (!strcmp(work, expected) && !port::glob_match(pattern, level))
            return nullptr;
    }
    return "unsupported legacy .x script";
}

} // namespace vtest_suite
