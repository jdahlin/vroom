/*
 * What every suite's collection shares: adding a case, dropping one with its
 * reason, the directives a test's comments carry, the flags the C suites use.
 */
#include "collect.h"
#include "directive.h"
#include "collector.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
#include "port/fd.h"

namespace vtest_suite
{

static Collector &collected_tests(Collected *c)
{
    if (!c->tests)
        c->tests = new (malloc(sizeof(Collector)))
            Collector; // (no C++ runtime: placement new, never freed)
    return *c->tests;
}

void case_drop(Collected *c, const char *name, const char *why)
{
    Dropped &d = c->dropped.emplace_back();
    d.name = text_dup(name);
    d.why = why;
    collected_tests(c).drop(text_format("%s: %s", name, why));
}

void compile_add(Case *c, const char *const *argv, int argc)
{
    Compile &k = c->sources.emplace_back();
    k.argv = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(char *)));
    for (int i = 0; i < argc; i++)
        k.argv[k.argc++] = text_dup(argv[i]);
}

Case &case_add(Collected *c, const char *suite, const char *name,
               const char *path, const Options &, bool plain_ok,
               bool read_expect)
{
    Case &k = c->cases.emplace_back();
    collected_tests(c).test(text_format("%s/%s", suite, name));
    k.id = text_format("%s__%s", suite, name);
    for (char *p = k.id; *p; p++)
        if (*p == '/')
            *p = '_';
    k.name = text_format("%s/%s", suite, name);
    k.path = text_dup(path);
    char *dir = text_dup(path);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = 0;
    k.cwd = dir;
    if (read_expect) {
        const char *dot = strrchr(path, '.');
        size_t stem = strlen(path);
        if (dot)
            stem = static_cast<size_t>(dot - path);
        k.expect_path =
            text_format("%.*s.expect", static_cast<int>(stem), path);
        if (expect_arch) { /* NAME.aarch64.expect: what an arm64 run prints where it differs from x86-64's (long double, NaN signs) */
            char *own = text_format("%.*s.%s.expect", static_cast<int>(stem),
                                    path, expect_arch);
            if (file_exists(own))
                k.expect_path = own;
        }
        expectation_read(k.expect_path, &k.expect, plain_ok);
    }
    return k;
}

/* the text of the first comment slash-star DIRECTIVE: ... star-slash, or null (malloc'ed, trimmed) */
char *directive_text(const char *source, const char *directive)
{
    char *needle = text_format("%s:", directive);
    const char *at = source;
    char *found = nullptr;
    while ((at = strstr(at, needle))) {
        /* only inside a comment that opens before it on the same line or the lines above */
        const char *open = at;
        while (open > source && !(open[0] == '/' && open[1] == '*') &&
               at - open < 200)
            open--;
        bool closed_before =
            false; /* a comment that ended before the directive is not the one it is in */
        for (const char *p = open + 2; open[0] == '/' && p + 1 < at; p++)
            if (p[0] == '*' && p[1] == '/')
                closed_before = true;
        if (open[0] == '/' && open[1] == '*' && !closed_before) {
            const char *start = at + strlen(needle);
            const char *end = strstr(start, "*/");
            if (end) {
                auto n = static_cast<size_t>(end - start);
                found = static_cast<char *>(malloc(n + 1));
                memcpy(found, start, n);
                found[n] = 0;
                break;
            }
        }
        at += strlen(needle);
    }
    free(needle);
    if (!found)
        return nullptr;
    char *begin = found;
    while (*begin == ' ' || *begin == '\t' || *begin == '\n')
        begin++;
    size_t n = strlen(begin);
    while (n && (begin[n - 1] == ' ' || begin[n - 1] == '\t' ||
                 begin[n - 1] == '\n'))
        begin[--n] = 0;
    char *r = text_dup(begin);
    free(found);
    return r;
}

/* the flags a cxx-run program declares: `cxx-run-flags`, `cxx-run-vflags` and `//% flags` (an error in the directives is the suite's to report) */
void run_flag_words(const char *source, const char *path,
                    common::vector<char *> *flags)
{
    directive_words(source, "cxx-run-flags", flags);
    directive_words(source, "cxx-run-vflags", flags);
    DirectiveSpec spec;
    char *error = nullptr;
    if (directives_parse(source, path, &spec, &error))
        directive_row_flags(spec, 0, flags);
}

/* words of the first DIRECTIVE comment onto flags */
void directive_words(const char *source, const char *directive,
                     common::vector<char *> *flags)
{
    char *text = directive_text(source, directive);
    if (!text)
        return;
    char *rest = text;
    for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
        if (*w)
            flags->push_back(text_dup(w));
    free(text);
}

void words_add(char **list_flags, int *count, const char *text)
{
    char *copy = text_dup(text);
    for (char *rest = copy, *w = nullptr; (w = strsep(&rest, " \t\n"));)
        if (*w)
            list_flags[(*count)++] = text_dup(w);
    free(copy);
}

/* the sorted names in DIR ending in SUFFIX */
int directory_names(const char *dir, const char *suffix, char ***names)
{
    port::DirList entries(dir);
    if (!entries)
        return 0;
    common::vector<char *> list;
    size_t sl = strlen(suffix);
    while (const char *name = entries.next()) {
        size_t n = strlen(name);
        if (n > sl && !strcmp(name + n - sl, suffix))
            list.push_back(text_dup(name));
    }
    if (std::ssize(list) >
        1) /* (qsort of a null array is undefined, even of no elements) */
        qsort(list.data(), list.size(), sizeof(char *),
              [](const void *a, const void *b) {
                  return strcmp(*static_cast<char *const *>(a),
                                *static_cast<char *const *>(b));
              });
    *names = list.data();
    return static_cast<int>(list.size());
}

/* the flags the C suites share for one native x86-64 Linux test: freestanding headers, the test
   runtime's libc declarations, no clang resource directory */
void c_native_flags(const Host &h, const Options &o,
                    common::vector<char *> *flags, bool hosted, bool lenient,
                    bool run)
{
    const bool windows = run && !strcmp(h.os, "windows");
    flags->push_back(text_format("--target=%s", h.triple));
    if (run)
        flags->back() = text_format("--target=%s", h.native_triple);
    if (windows ||
        (run &&
         !strcmp(
             h.os,
             "darwin"))) /* the SDK's and the CRT's headers (the registry; the SDK on macOS: the test runtime's are glibc's) */
        hosted = true;
    if (!hosted) { /* the test runtime's libc declarations; a hosted test reads the system's */
        flags->push_back(text_dup("-nostdinc"));
        flags->push_back(text_dup("-I"));
        flags->push_back(text_format("%s/src/test/rt/include", h.source_root));
    }
    flags->push_back(text_dup("-isystem"));
    flags->push_back(text_format("%s/freestanding", h.headers));
    const bool arm64 = !strcmp(h.cpu, "aarch64");
    if (arm64) { /* vcc's own <arm_neon.h>, <arm_sve.h>, <arm_acle.h> */
        flags->push_back(text_dup("-isystem"));
        flags->push_back(text_dup(h.headers));
    }
    if (arm64 &&
        h.libgcc) { /* gcc's <unwind.h> (x86-64's default directories have it), last in the search */
        char *include = text_dup(h.libgcc);
        *strrchr(include, '/') = 0;
        flags->push_back(text_dup("-idirafter"));
        flags->push_back(text_format("%s/include", include));
        free(include);
    }
    if (arm64 &&
        hosted) { /* the target's glibc headers (host.cpp: the sysroot's, else this system's) */
        flags->push_back(text_dup("-isystem"));
        flags->push_back(text_dup(h.arch_include));
        flags->push_back(text_dup("-isystem"));
        flags->push_back(text_dup(h.system_include));
    }
    flags->push_back(text_dup(o.pic));
    flags->push_back(text_dup(o.level));
    /* clang's leniency for old code: the tests were written for gcc -w */
    static constexpr std::array<const char *, 9> lenient_flags = {
        "-w",
        "-Wno-error=implicit-function-declaration",
        "-Wno-error=implicit-int",
        "-Wno-error=int-conversion",
        "-Wno-error=incompatible-pointer-types",
        "-Wno-error=return-type",
        "-Wno-error=incompatible-function-pointer-types",
        "-fno-strict-aliasing",
        "-ffp-contract=off"};
    for (const char *f : lenient_flags) {
        if (lenient)
            flags->push_back(text_dup(f));
    }
}

/* every case also compiles the test runtime's assert.c (__rt_assert) into its image */
void runtime_source_add(const Host &h, Case *c)
{
    if (!strcmp(h.os, "darwin"))
        return; /* (the SDK's assert.h) */
    char *assert_c = text_format("%s/src/test/rt/assert.c", h.source_root);
    char *headers = text_format("%s/freestanding", h.headers);
    char *runtime_headers =
        text_format("%s/src/test/rt/include", h.source_root);
    char *target = text_format("--target=%s", h.native_triple);
    common::vector<const char *> argv;
    argv.push_back(target);
    if (strcmp(
            h.os,
            "windows")) { /* (Windows: the SDK's headers, found through the registry) */
        argv.push_back("-nostdinc");
        argv.push_back("-I");
        argv.push_back(runtime_headers);
    }
    argv.push_back("-isystem");
    argv.push_back(headers);
    argv.push_back("-O2");
    argv.push_back(assert_c);
    compile_add(c, argv.data(), static_cast<int>(argv.size()));
    free(runtime_headers);
    free(headers);
    free(assert_c);
    free(target);
}

} // namespace vtest_suite

namespace vtest_suite
{

namespace
{
const char *skip_blanks(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
        p++;
    return p;
}

bool selector_applies(const char *begin, const char *end)
{
    static constexpr std::array<const char *, 5> words = {
        "aarch64", "*-*-*", "lp64", "int128", "!"};
    bool found = false;
    for (const char *w : words)
        found |= memmem(begin, static_cast<size_t>(end - begin), w,
                        strlen(w)) != nullptr;
    return found;
}
} // namespace

/* { dg-options [{] "FLAGS" [}] [{SELECTOR}] }: the selector must name aarch64, all targets, lp64,
   int128 or negate (the filter vcc-ctests.py used); -m, -fno-tree, -ftree and -fdump flags are gcc's */
void dg_flags_add(const char *source, common::vector<char *> *flags)
{
    static constexpr std::array<const char *, 2> names = {
        "dg-options", "dg-additional-options"};
    for (const char *at = source; (at = strchr(at, '{')); at++) {
        const char *p = skip_blanks(at + 1);
        size_t name_length = 0;
        for (const char *n : names)
            if (!strncmp(p, n, strlen(n)))
                name_length = strlen(n);
        if (!name_length)
            continue;
        p += name_length;
        if (*p != ' ' && *p != '\t' && *p != '\n')
            continue;
        p = skip_blanks(p);
        bool brace = *p == '{';
        if (brace)
            p = skip_blanks(p + 1);
        if (*p != '"')
            continue;
        const char *flags_begin = p + 1;
        const char *flags_end = strchr(flags_begin, '"');
        if (!flags_end)
            continue;
        p = skip_blanks(flags_end + 1);
        if (brace) {
            if (*p != '}')
                continue;
            p = skip_blanks(p + 1);
        }
        bool applies = true;
        if (*p == '{') {
            const char *close = strchr(p, '}');
            if (!close)
                continue;
            applies = selector_applies(p, close);
            p = skip_blanks(close + 1);
        }
        if (*p != '}')
            continue;
        if (!applies)
            continue;
        char *text = text_format(
            "%.*s", static_cast<int>(flags_end - flags_begin), flags_begin);
        char *rest = text;
        for (char *w = nullptr; (w = strsep(&rest, " \t\n"));) {
            if (!*w || !strncmp(w, "-m", 2) || !strncmp(w, "-fno-tree", 9) ||
                !strncmp(w, "-ftree", 6) || !strncmp(w, "-fdump", 6))
                continue;
            flags->push_back(text_dup(w));
        }
        free(text);
        at = p;
    }
}

bool inline_flag_wanted(const char *f)
{
    if (!strncmp(f, "-O", 2) || !strncmp(f, "-W", 2) || !strcmp(f, "-w"))
        return true;
    if ((!strncmp(f, "-D", 2) || !strncmp(f, "-U", 2)) && f[2])
        return true;
    if (!strncmp(f, "-std=", 5) && f[5])
        return true;
    if (strncmp(f, "-f", 2))
        return false;
    const char *name = f + 2;
    if (!strncmp(name, "no-", 3))
        name += 3;
    static constexpr std::array<const char *, 11> known = {
        "inline",
        "inline-functions",
        "inline-small-functions",
        "strict-aliasing",
        "wrapv",
        "builtin",
        "gnu89-inline",
        "common",
        "unroll-loops",
        "omit-frame-pointer",
        "signed-char"};
    for (const char *k : known)
        if (!strcmp(k, name))
            return true;
    return !strcmp(name, "unsigned-char");
}

void skip_table_read(const char *path, common::vector<SkipEntry> *table)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return;
    char *rest = text;
    for (char *line = nullptr; (line = strsep(&rest, "\n"));) {
        if (!*line || *line == '#')
            continue;
        char *name = strsep(&line, "\t");
        char *verb = strsep(&line, "\t");
        if (!verb || !line) {
            fprintf(stderr, "vtest: %s: bad line for %s\n", path, name);
            exit(2);
        }
        if (!strcmp(
                verb,
                "unlist")) { /* (arm64's file: this x86-64 entry does not hold there) */
            for (int i = 0; i < std::ssize(*table); i++)
                if (!strcmp((*table)[i].name, name))
                    (*table)[i].name = text_dup("");
            continue;
        }
        SkipEntry &e = table->emplace_back();
        e.name = text_dup(name);
        e.verb = text_dup(verb);
        e.why = text_dup(line);
    }
    free(text);
    /* an arm64 target also reads skip-aarch64.tsv beside it: what only that target cannot run */
    const char *tail = strstr(path, "skip.tsv");
    if (expect_arch && tail && !tail[8]) {
        char *own =
            text_format("%.*sskip-%s.tsv", static_cast<int>(tail - path), path,
                        expect_arch);
        skip_table_read(own, table);
    }
}

const SkipEntry *skip_find(common::vector<SkipEntry> &table, const char *name)
{
    for (int i = 0; i < std::ssize(table); i++)
        if (!strcmp(table[i].name, name))
            return &table[i];
    return nullptr;
}

bool source_directives(const Host &h, const Options &o, Collector &collector,
                       const char *name, const char *path, const char *source,
                       DirectiveSpec *spec)
{
    char *error = nullptr;
    if (!directives_parse(source, path, spec, &error)) {
        fprintf(stderr, "vtest: collection error: %s\n", error);
        exit(2);
    }
    const char *unmet = directive_unmet(*spec, h, o);
    if (unmet)
        collector.drop(text_format("%s: %s", name, unmet));
    return !unmet;
}

Case &native_case_add(const Host &h, const Options &o, Collected *out,
                      const char *suite, const char *name, const char *path,
                      const common::vector<char *> &flags_in, bool hosted,
                      bool plain_ok, const common::vector<char *> *companions,
                      bool lenient)
{
    Case &c = case_add(out, suite, name, path, o, plain_ok);
    common::vector<char *> flags;
    c_native_flags(h, o, &flags, hosted, lenient);
    for (int i = 0; i < std::ssize(flags_in); i++)
        flags.push_back(flags_in[i]);
    for (int k = 0; k < std::ssize(o.vflags); k++)
        flags.push_back(text_dup(o.vflags[k]));
    /* the sources by file name: the case's cwd is its directory, and __FILE__ stays the same wherever the checkout is */
    common::vector<char *> sources;
    sources.push_back(text_dup(path));
    if (companions)
        for (int i = 0; i < std::ssize(*companions); i++)
            sources.push_back((*companions)[i]);
    for (int i = 0; i < std::ssize(sources); i++) {
        const char *slash = strrchr(sources[i], '/');
        if (!slash || i > 0) {
            flags.push_back(sources[i]);
        } else {
            flags.push_back(text_dup(slash + 1));
        }
        compile_add(&c, flags.data(), static_cast<int>(flags.size()));
        flags.pop_back();
    }
    runtime_source_add(h, &c);
    return c;
}

Case *table_case_add(const Host &h, const Options &o, Collected *out,
                     common::vector<SkipEntry> &table, const char *suite,
                     const char *name, const char *path,
                     const common::vector<char *> &flags, bool plain_ok)
{
    const SkipEntry *e = skip_find(table, name);
    if (e && !strcmp(e->verb, "drop")) {
        case_drop(out, name, e->why);
        return nullptr;
    }
    Case &c =
        native_case_add(h, o, out, suite, name, path, flags, false, plain_ok);
    if (e) {
        c.xfail = text_dup(e->why);
        if (!strncmp(e->verb, "xfail@", 6))
            c.xfail_stage = text_dup(e->verb + 6);
    }
    return &c;
}

} // namespace vtest_suite

namespace vtest_suite
{

void case_settings_read(Case *c, const char *source)
{
    if (char *text = directive_text(source, "vcc-stdin")) {
        char *out = static_cast<char *>(malloc(strlen(text) + 1));
        size_t n = 0;
        for (const char *p = text; *p; p++) {
            if (*p == '\\' && p[1] == 'n') {
                out[n++] = '\n';
                p++;
            } else if (*p == '\\' && p[1] == 't') {
                out[n++] = '\t';
                p++;
            } else
                out[n++] = *p;
        }
        out[n] = 0;
        c->stdin_text = out;
        free(text);
    }
    if (char *text = directive_text(source, "vcc-require")) {
        if (strcmp(text, "program=process")) {
            fprintf(stderr,
                    "vtest: %s: unknown requirement 'vcc-require: %s' (only "
                    "program=process)\n",
                    c->id, text);
            exit(2);
        }
        c->needs_process = true;
        free(text);
    }
    if (char *text = directive_text(source, "vcc-args")) {
        char *rest = text;
        for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
            if (*w)
                c->args.push_back(text_dup(w));
        free(text);
    }
    if (char *text = directive_text(source, "vcc-timeout")) {
        int scale = 1;
        if (const char *s = getenv("VCC_TIMEOUT_SCALE"))
            scale = atoi(s);
        scale = std::max(scale, 1);
        c->timeout_milliseconds = atoi(text) * 1000 * scale;
        free(text);
    }
}

} // namespace vtest_suite

namespace vtest_suite
{

/* work/ of this checkout, else the main checkout's ($VROOM_WORK): where fetched suites live */
char *work_directory(const Host &h)
{
    if (const char *w = getenv("VROOM_WORK"))
        return text_dup(w);
    char *own = text_format("%s/work", h.source_root);
    if (file_exists(own))
        return own;
    const char *marker = strstr(h.source_root, "/.claude/worktrees/");
    if (marker)
        return text_format("%.*s/work",
                           static_cast<int>(marker - h.source_root),
                           h.source_root);
    return own;
}

} // namespace vtest_suite

namespace vtest_suite
{

namespace
{

/* -k EXPRESSION, as pytest's: `and`, `or`, `not`, parentheses, a word matches when it is a substring of the case id, ignoring case */
struct Select {
    const char *at = nullptr;
    const char *name = nullptr; /* lower case */
    const common::vector<char *> *tags =
        nullptr; /* -m: a word is one of these, exactly */
    const char *error = nullptr;
};

bool select_or(Select *s);

void select_space(Select *s)
{
    while (*s->at == ' ' || *s->at == '\t' || *s->at == '\n')
        s->at++;
}

size_t select_word_length(const char *at)
{
    size_t n = 0;
    while (at[n] && at[n] != ' ' && at[n] != '\t' && at[n] != '\n' &&
           at[n] != '(' && at[n] != ')')
        n++;
    return n;
}

bool select_word_is(const char *at, const char *word)
{
    size_t n = select_word_length(at);
    return n == strlen(word) && !strncmp(at, word, n);
}

bool select_not(Select *s)
{
    select_space(s);
    if (select_word_is(s->at, "not")) {
        s->at += 3;
        return !select_not(s);
    }
    if (*s->at == '(') {
        s->at++;
        bool value = select_or(s);
        select_space(s);
        if (*s->at != ')') {
            if (!s->error)
                s->error = "a ( without its )";
            return value;
        }
        s->at++;
        return value;
    }
    size_t n = select_word_length(s->at);
    if (!n || select_word_is(s->at, "and") || select_word_is(s->at, "or")) {
        if (!s->error)
            s->error = "a word is missing";
        return false;
    }
    char *word = static_cast<char *>(malloc(n + 1));
    memcpy(word, s->at, n);
    word[n] = 0;
    s->at += n;
    bool found = false;
    if (s->tags) {
        for (const char *tag : *s->tags)
            found |= !strcmp(tag, word);
    } else {
        for (char *p = word; *p; p++)
            if (*p >= 'A' && *p <= 'Z')
                *p = static_cast<char>(*p - 'A' + 'a');
        found = strstr(s->name, word) != nullptr;
    }
    free(word);
    return found;
}

bool select_and(Select *s)
{
    bool value = select_not(s);
    for (;;) {
        select_space(s);
        if (!select_word_is(s->at, "and"))
            return value;
        s->at += 3;
        bool right = select_not(
            s); /* (both sides are read: a syntax error is found whatever the case) */
        value = value && right;
    }
}

bool select_or(Select *s)
{
    bool value = select_and(s);
    for (;;) {
        select_space(s);
        if (!select_word_is(s->at, "or"))
            return value;
        s->at += 2;
        bool right = select_and(s);
        value = value || right;
    }
}

bool select_evaluate(const char *expression, const char *name,
                     const char **error,
                     const common::vector<char *> *tags = nullptr)
{
    Select s;
    s.tags = tags;
    char *lower = text_dup(name);
    for (char *p = lower; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p = static_cast<char>(*p - 'A' + 'a');
    s.at = expression;
    s.name = lower;
    select_space(&s);
    if (!*s.at) { /* an empty expression selects everything, as pytest's */
        if (error)
            *error = nullptr;
        return true;
    }
    bool value = select_or(&s);
    select_space(&s);
    if (*s.at && !s.error)
        s.error = "unexpected text after the expression";
    if (error)
        *error = s.error;
    return value;
}

} // namespace

/* null when EXPRESSION is well formed, else what is wrong with it */
const char *select_error(const char *expression)
{
    const char *error = nullptr;
    select_evaluate(expression, "", &error);
    return error;
}

bool select_matches(const char *expression, const char *name)
{
    return select_evaluate(expression, name, nullptr);
}

const char *marker_error(const char *expression)
{
    const char *error = nullptr;
    common::vector<char *> none;
    select_evaluate(expression, "", &error, &none);
    return error;
}

namespace
{
struct TagRow {
    char *test = nullptr;
    common::vector<char *> tags;
};
common::vector<TagRow> tag_rows;
} // namespace

void case_tag_add(const char *test, const char *tag)
{
    for (TagRow &r : tag_rows)
        if (!strcmp(r.test, test)) {
            r.tags.push_back(text_dup(tag));
            return;
        }
    TagRow &r = tag_rows.emplace_back();
    r.test = text_dup(test);
    r.tags.push_back(text_dup(tag));
}

/* a pytest node id selects a case named NODE or NODE[params], whatever suite or directory comes before it */
static bool node_matches(const char *node, const char *name)
{
    if (node[0] ==
        '\x01') { /* SUITE::ID: the whole id, with or without the suite's own directory before it */
        size_t whole = strlen(node + 1);
        return !strncmp(name, node + 1, whole) &&
               (name[whole] == 0 || name[whole] == '[');
    }
    size_t length = strlen(node);
    for (const char *at = name; *at; at++) {
        if (at != name && at[-1] != '/')
            continue;
        if (!strncmp(at, node, length) &&
            (at[length] == 0 || at[length] == '['))
            return true;
    }
    return false;
}

bool case_selected(const Options &o, const char *name)
{
    if (o.markers) {
        common::vector<char *> tags;
        for (const TagRow &r : tag_rows)
            if (node_matches(r.test, name))
                for (char *t : r.tags)
                    tags.push_back(t);
        if (!select_evaluate(o.markers, name, nullptr, &tags))
            return false;
    }
    if (!o.nodes.empty()) {
        bool listed = false;
        for (int i = 0; i < std::ssize(o.nodes) && !listed; i++)
            listed = node_matches(o.nodes[i], name);
        if (!listed)
            return false;
    }
    if (o.replay) { /* the exact ids of the replay file (a rerun of one recorded case) */
        size_t length = 0;
        char *text = file_text(o.replay, &length);
        bool listed = false;
        for (char *rest = text, *line = nullptr;
             text && (line = strsep(&rest, "\n"));) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' '))
                line[--n] = 0;
            listed |= *line && !strcmp(line, name);
        }
        free(text);
        return listed;
    }
    if (o.failed_only) {
        bool known = false;
        for (int i = 0; i < std::ssize(o.failed_names); i++)
            known |= !strcmp(o.failed_names[i], name);
        if (!known)
            return false;
    }
    if (o.filters.empty())
        return true;
    return select_matches(o.filters[0], name);
}

void failures_record(const Options &o, const common::vector<char *> &selected,
                     const common::vector<char *> &failed)
{
    if (!o.failed_file)
        return;
    common::vector<char *> keep;
    for (
        int i = 0; i < std::ssize(o.failed_names);
        i++) { /* (read only with --failed: earlier failures of cases not run now) */
        bool covered = false;
        for (int k = 0; k < std::ssize(selected); k++)
            covered |= !strcmp(selected[k], o.failed_names[i]);
        if (!covered)
            keep.push_back(o.failed_names[i]);
    }
    port::tree_make("build/vtest-failed");
    FILE *f = fopen(o.failed_file, "wb");
    if (!f)
        return;
    for (int i = 0; i < std::ssize(keep); i++)
        fprintf(f, "%s\n", keep[i]);
    for (int i = 0; i < std::ssize(failed); i++)
        fprintf(f, "%s\n", failed[i]);
    fclose(f);
}

} // namespace vtest_suite
