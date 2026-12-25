/*
 * The cxx-spec suite: vcc on the C++ standard's examples (doc/PLAN-spec-examples.md).  The
 * examples are rendered into work/spec/conformance-examples/DRAFT by src/tools/gen-spec-examples.py
 * --render; their verdict lines (accept, reject) are the manifest in src/test/cxx/spec/DRAFT, and
 * results.tsv there is the expectation: the outcome (pass, refused, wrong) of every verdict line.
 * A line that passes there must pass now, and a line listed as failing must not pass now (then
 * `vtest cxx-spec --bless` rewrites the file, in the commit that made the fix).
 *
 * Per example: the example with every error line blanked scores the accept lines and the example as
 * a whole; then one variant per error line, the other error lines blanked (vcc may stop at a
 * function's first error).  A refusal (vcc says it lacks the rule) is not a verdict.  This is
 * src/scripts/cxx-spec-conformance.py, which it replaced.  The compiles run in a child per example.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

constexpr const char *draft_name = "n4861";

struct Piece {
    const char *p = nullptr;
    size_t n = 0;
};

struct Entry {
    char *file = nullptr;
    common::vector<int> accept, reject,
        marked; /* marked: accept, reject, ifndr and ub lines */
};

struct Outcome {
    int line = 0;
    int kind = 0; /* 0 pass, 1 refused, 2 wrong */
};

struct Verdicts {
    common::vector<Outcome> lines;
    char *why = nullptr;
};

struct Error {
    int line = 0;
    char *message = nullptr;
};

struct SpecContext {
    char *root = nullptr;
    char *examples = nullptr;
    char *library = nullptr;
    char *work = nullptr;
    char *expectation_text = nullptr;
    common::vector<Entry> entries;
    common::vector<Verdicts>
        results; /* by index; filled by an unforked run (--bless) */
};

SpecContext spec;

const std::array<const char *, 3> kind_names = {"pass", "refused", "wrong"};

bool is_refusal(const char *m)
{
    if (strstr(m, "are not implemented yet"))
        return true;
    const char *at = strstr(m, "does not handle ");
    return at && strstr(at + 16, " yet");
}

void numbers_read(const char *field, common::vector<int> *out)
{
    if (!strcmp(field, "-"))
        return;
    for (const char *p = field; *p;) {
        out->push_back(atoi(p));
        const char *comma = strchr(p, ',');
        if (!comma)
            break;
        p = comma + 1;
    }
}

bool has(const common::vector<int> &a, int v)
{
    for (int i = 0; i < std::ssize(a); i++)
        if (a[i] == v)
            return true;
    return false;
}

/* the source split at '\n' (the pieces keep nothing of it) */
void split_lines(const char *text, common::vector<Piece> *out)
{
    const char *start = text;
    for (const char *p = text;; p++) {
        if (*p == '\n' || !*p) {
            Piece &l = out->emplace_back();
            l.p = start;
            l.n = static_cast<size_t>(p - start);
            start = p + 1;
            if (!*p)
                break;
        }
    }
}

/* the line without its // comment and the space around the rest */
Piece code_of(Piece l)
{
    for (size_t i = 0; i + 1 < l.n; i++)
        if (l.p[i] == '/' && l.p[i + 1] == '/') {
            l.n = i;
            break;
        }
    while (l.n && (l.p[0] == ' ' || l.p[0] == '\t')) {
        l.p++;
        l.n--;
    }
    while (l.n && (l.p[l.n - 1] == ' ' || l.p[l.n - 1] == '\t' ||
                   l.p[l.n - 1] == '\r'))
        l.n--;
    return l;
}

int count_of(Piece l, char c)
{
    int n = 0;
    for (size_t i = 0; i < l.n; i++)
        if (l.p[i] == c)
            n++;
    return n;
}

/* the lines of a reject line's span: the line, or through the matching brace */
struct Span {
    int line = 0;
    int last = 0; /* 0: not blankable */
};

void spans_find(const common::vector<Piece> &src, const Entry &e,
                common::vector<Span> *out)
{
    for (int k = 0; k < std::ssize(e.reject); k++) {
        int l = e.reject[k];
        Span &s = out->emplace_back();
        s.line = l;
        Piece prev;
        for (int i = l - 2; i >= 0; i--) {
            Piece c = code_of(src[i]);
            if (c.n) {
                prev = c;
                break;
            }
        }
        if (prev.n && !strchr(";{}:", prev.p[prev.n - 1]) && prev.p[0] != '#')
            continue;
        Piece c = code_of(src[l - 1]);
        int depth = count_of(c, '(') - count_of(c, ')') + count_of(c, '[') -
                    count_of(c, ']') + count_of(c, '{') - count_of(c, '}');
        if (depth == 0) {
            s.last = l;
            continue;
        }
        if (depth < 0 || count_of(c, '{') <= count_of(c, '}'))
            continue;
        int d = count_of(c, '{') - count_of(c, '}');
        int i = l;
        bool clash = false;
        while (d > 0 && i < std::ssize(src)) {
            i++;
            Piece x = code_of(src[i - 1]);
            d += count_of(x, '{') - count_of(x, '}');
            if (has(e.accept, i) || has(e.reject, i))
                clash = true;
        }
        if (d == 0 && !clash)
            s.last = i;
    }
}

/* the example with the error lines but KEEP blanked (keep 0: all of them) */
char *variant_make(const common::vector<Piece> &src,
                   const common::vector<Span> &spans, int keep)
{
    size_t total = 1;
    for (int i = 0; i < std::ssize(src); i++)
        total += src[i].n + 1;
    char *out = static_cast<char *>(malloc(total));
    size_t at = 0;
    for (int i = 0; i < std::ssize(src); i++) {
        bool gone = false;
        for (int k = 0; k < std::ssize(spans); k++) {
            const Span &s = spans[k];
            if (s.last && s.line != keep && i + 1 >= s.line && i + 1 <= s.last)
                gone = true;
        }
        if (!gone) {
            memcpy(out + at, src[i].p, src[i].n);
            at += src[i].n;
        }
        if (i + 1 < std::ssize(src))
            out[at++] = '\n';
    }
    out[at] = 0;
    return out;
}

/* vcc's errors on one variant of the example: line (0: a crash) and message */
bool variant_compile(const char *standard, const char *directory,
                     const char *name, const char *text,
                     common::vector<Error> *errors)
{
    char *path = text_format("%s/%s", directory, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        return true;
    fputs(text, f);
    fclose(f);
    free(path);
    common::vector<char *> args;
    args.push_back(text_dup("-x"));
    args.push_back(text_dup("c++"));
    args.push_back(text_format("-std=%s", standard));
    args.push_back(text_dup("-nostdinc++"));
    args.push_back(text_dup("-isystem"));
    args.push_back(spec.library);
    args.push_back(text_dup("-fsyntax-only"));
    args.push_back(const_cast<char *>(name));
    char *diagnostics = nullptr;
    int status =
        compile_capture(directory, args.data(), static_cast<int>(args.size()),
                        &diagnostics, nullptr);
    bool crashed = status != 0 && status != 1;
    size_t name_length = strlen(name);
    for (char *line = diagnostics; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        /* [^:\n]*NAME:LINE:COL: (fatal )?error: MESSAGE */
        const char *colon = strchr(line, ':');
        const char *at = strstr(line, name);
        if (at && (!colon || colon >= at + name_length) &&
            at[name_length] == ':') {
            const char *p = at + name_length + 1;
            char *end = nullptr;
            long ln = strtol(p, &end, 10);
            if (end != p && *end == ':') {
                p = end + 1;
                long col = strtol(p, &end, 10);
                if (end != p && !strncmp(end, ": ", 2)) {
                    p = end + 2;
                    if (!strncmp(p, "fatal ", 6))
                        p += 6;
                    if (!strncmp(p, "error: ", 7)) {
                        const char *m = p + 7;
                        if (col == 1 && strstr(m, "expected"))
                            ln--;
                        Error &er = errors->emplace_back();
                        er.line = static_cast<int>(ln);
                        er.message = text_dup(m);
                    }
                }
            }
        }
        if (!next)
            break;
        line = next + 1;
    }
    if (crashed && errors->empty()) {
        size_t n = strlen(diagnostics);
        Error &er = errors->emplace_back();
        er.line = 0;
        const char *tail = diagnostics;
        if (n > 200)
            tail = diagnostics + n - 200;
        er.message = text_dup(tail);
        if (!er.message[0])
            er.message = text_dup("crashed");
    }
    return crashed;
}

void outcome_set(Verdicts *v, int line, int kind)
{
    Outcome &o = v->lines.emplace_back();
    o.line = line;
    o.kind = kind;
}

bool in_errors(const common::vector<Error> &e, int line, bool refusals_too)
{
    for (int i = 0; i < std::ssize(e); i++)
        if (e[i].line == line && (refusals_too || !is_refusal(e[i].message)))
            return true;
    return false;
}

void example_run(int index, Verdicts *v)
{
    const Entry &e = spec.entries[index];
    char *path = text_format("%s/%s", spec.examples, e.file);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text) {
        v->why = text_format("%s: unreadable", e.file);
        return;
    }
    const char *tag = strstr(text, "// spec-std: ");
    std::array<char, 16> standard = {'c', '+', '+', '2', '0'};
    if (tag) {
        size_t k = 0;
        for (const char *p = tag + 13; *p && *p != '\n' && *p != ' ' && k < 15;)
            standard[k++] = *p++;
        standard[k] = 0;
    }
    common::vector<Piece> src;
    split_lines(text, &src);
    common::vector<Span> spans;
    spans_find(src, e, &spans);
    char *directory = text_format("%s/example-%d", spec.work, index);
    mkdir(directory, 0777);
    const char *name = strrchr(e.file, '/');
    if (name)
        name++;
    else
        name = e.file;

    common::vector<Error> full, errs;
    bool full_crash =
        variant_compile(standard.data(), directory, name, text, &full);
    char *blank = variant_make(src, spans, 0);
    bool crashed =
        variant_compile(standard.data(), directory, name, blank, &errs);
    free(blank);
    crashed = crashed || full_crash;
    int ex = 0;
    bool stray = crashed;
    char *why = nullptr;
    for (int k = 0; k < std::ssize(e.accept); k++) {
        /* an accept line fails only when the error is there as written and with the error lines gone */
        int l = e.accept[k];
        int kind = 0;
        if (crashed || (in_errors(errs, l, false) &&
                        (in_errors(full, l, false) || l == 0)))
            kind = 2;
        for (int i = 0; i < std::ssize(errs); i++)
            if (errs[i].line == l && is_refusal(errs[i].message))
                kind = 1;
        outcome_set(v, l, kind);
    }
    /* stray: a real error on an unmarked line */
    for (int i = 0; i < std::ssize(errs); i++) {
        int l = errs[i].line;
        if (is_refusal(errs[i].message) || has(e.marked, l))
            continue;
        if (l == 0 || in_errors(full, l, false)) {
            stray = true;
            if (!why)
                why = errs[i].message;
        }
    }
    if (stray)
        ex = 2;
    else {
        for (int i = 0; i < std::ssize(errs); i++)
            if (is_refusal(errs[i].message) && !has(e.marked, errs[i].line)) {
                ex = 1;
                why = errs[i].message;
                break;
            }
    }
    int whole = ex;
    for (int k = 0; k < std::ssize(e.reject); k++) {
        int l = e.reject[k];
        char *one = variant_make(src, spans, l);
        common::vector<Error> er;
        variant_compile(standard.data(), directory, name, one, &er);
        free(one);
        bool hit = false;
        for (int i = 0; i < std::ssize(er) && !hit; i++)
            if (er[i].line == l && !is_refusal(er[i].message))
                hit = true;
        for (int i = 0; i < std::ssize(full) && !hit; i++)
            if (full[i].line == l && !is_refusal(full[i].message))
                hit = true;
        for (int i = 0; i < std::ssize(er) && !hit; i++) {
            int line = er[i].line;
            bool in_base = in_errors(errs, line, true);
            bool other_marked = has(e.marked, line) && line != l;
            if (!in_base && !other_marked && !is_refusal(er[i].message))
                hit = true;
        }
        int kind = 2;
        if (hit)
            kind = 0;
        else if (!er.empty()) {
            bool all = true;
            for (int i = 0; i < std::ssize(er); i++)
                if (!is_refusal(er[i].message))
                    all = false;
            if (all)
                kind = 1;
        }
        outcome_set(v, l, kind);
    }
    if (e.accept.empty() && e.reject.empty())
        outcome_set(v, 0, whole);
    free(text);
    free(directory);
    free(path);
}

/* the expectation of one line: -1 when results.tsv has none */
int expected_kind(const char *file, int line)
{
    char *key = text_format("\n%s:%d\t", file, line);
    const char *at = strstr(spec.expectation_text, key);
    free(key);
    if (!at)
        return -1;
    at = strchr(at + 1, '\t') + 1;
    for (size_t k = 0; k < kind_names.size(); k++)
        if (!strncmp(at, kind_names[k], strlen(kind_names[k])) &&
            (at[strlen(kind_names[k])] == '\n' || !at[strlen(kind_names[k])]))
            return static_cast<int>(k);
    return -1;
}

char *judge_example(void *, const Instance &instance)
{
    int index = instance.index;
    Verdicts local;
    Verdicts *v = &local;
    if (spec.results.data())
        v = &spec.results[index];
    example_run(index, v);
    const Entry &e = spec.entries[index];
    if (v->why && v->lines.empty())
        return text_dup(v->why);
    char *problem = nullptr;
    for (int i = 0; i < std::ssize(v->lines); i++) {
        int now = v->lines[i].kind;
        int before = expected_kind(e.file, v->lines[i].line);
        /* an unlisted line counts as passing, as in the Python's check */
        char *piece = nullptr;
        if (before == 0 && now != 0)
            piece = text_format("LOST %s:%d: %s", e.file, v->lines[i].line,
                                kind_names[static_cast<size_t>(now)]);
        else if (before > 0 && now == 0)
            piece = text_format("GAINED %s:%d: passes now, rerun with --bless",
                                e.file, v->lines[i].line);
        if (!piece)
            continue;
        if (problem)
            problem = text_format("%s; %s", problem, piece);
        else
            problem = piece;
    }
    return problem;
}

int run_spec(const Host &h, const Options &o)
{
    spec.root = text_dup(h.source_root);
    const char *spec_env = getenv("VCC_SPEC");
    char *work = text_format("%s/work/spec", h.source_root);
    if (spec_env && *spec_env) {
        free(work);
        work = text_dup(spec_env);
    }
    spec.examples = text_format("%s/conformance-examples/%s", work, draft_name);
    const char *lib = getenv("LIBCXX_INC");
    if (lib && *lib)
        spec.library = text_dup(lib);
    else
        spec.library = text_dup("/usr/lib/llvm-23/include/c++/v1");
    struct stat st = {};
    if (stat(spec.examples, &st)) {
        fprintf(stderr,
                "no %s: src/scripts/fetch-testsuites.sh spec (or "
                "vtest --gen spec-examples)\n",
                spec.examples);
        return 1;
    }
    if (stat(spec.library, &st)) {
        fprintf(stderr, "no libc++ headers in %s (LIBCXX_INC)\n", spec.library);
        return 1;
    }
    char *base =
        text_format("%s/src/test/cxx/spec/%s", h.source_root, draft_name);
    char *manifest_path = text_format("%s/manifest.tsv", base);
    char *results_path = text_format("%s/results.tsv", base);
    size_t n = 0;
    char *manifest = file_text(manifest_path, &n);
    char *old = file_text(results_path, &n);
    if (!manifest || !old) {
        fprintf(stderr, "cannot read %s or %s\n", manifest_path, results_path);
        return 1;
    }
    spec.expectation_text = text_format("\n%s", old);
    for (char *line = manifest; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        if (*line != '#' && *line) {
            std::array<char *, 9> f = {};
            size_t k = 0;
            char *rest = line;
            while (k < f.size() && rest) {
                f[k++] = rest;
                char *tab = strchr(rest, '\t');
                if (tab)
                    *tab = 0;
                rest = nullptr;
                if (tab)
                    rest = tab + 1;
            }
            if (k == 9) {
                Entry &e = spec.entries.emplace_back();
                e.file = text_dup(f[0]);
                numbers_read(f[5], &e.accept);
                numbers_read(f[6], &e.reject);
                for (int i = 0; i < std::ssize(e.accept); i++)
                    e.marked.push_back(e.accept[i]);
                for (int i = 0; i < std::ssize(e.reject); i++)
                    e.marked.push_back(e.reject[i]);
                numbers_read(f[7], &e.marked);
                numbers_read(f[8], &e.marked);
            }
        }
        if (!next)
            break;
        line = next + 1;
    }
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    spec.work = text_format("%s/cxx-spec-work", scratch);
    if (!port::tree_make(spec.work))
        return 1;
    Collector collector;
    for (int i = 0; i < std::ssize(spec.entries); i++)
        collector.test(spec.entries[i].file);
    for (int i = 0; i < std::ssize(spec.entries) && o.bless; i++)
        spec.results.emplace_back();
    int status = collector_run("cxx-spec", collector, judge_example, nullptr, o,
                               !o.bless);
    if (o.bless && !o.list) {
        FILE *f = fopen(results_path, "wb");
        if (!f)
            return 1;
        fputs("# FILE:LINE (0: the example as a whole)\toutcome; vtest "
              "cxx-spec --bless\n",
              f);
        /* the manifest order is the file order; lines sorted as text, as the Python did */
        common::vector<char *> rows;
        for (int i = 0; i < std::ssize(spec.results); i++)
            for (int k = 0; k < std::ssize(spec.results[i].lines); k++)
                rows.push_back(
                    text_format("%s:%d\t%s\n", spec.entries[i].file,
                                spec.results[i].lines[k].line,
                                kind_names[static_cast<size_t>(
                                    spec.results[i].lines[k].kind)]));
        for (int a = 1; a < std::ssize(rows); a++)
            for (int b = a; b > 0 && strcmp(rows[b - 1], rows[b]) > 0; b--) {
                char *t = rows[b];
                rows[b] = rows[b - 1];
                rows[b - 1] = t;
            }
        for (int i = 0; i < std::ssize(rows); i++)
            fputs(rows[i], f);
        fclose(f);
        return 0;
    }
    return status;
}

Suite spec_suite = {.name = "cxx-spec",
                    .covers =
                        "src/frontend/cplusplus src/frontend/cplusplus/parser "
                        "src/frontend/cplusplus/sema2 src/test/cxx/spec",
                    .about = "vcc against the C++ standard's own verdicts on "
                             "its examples (src/test/cxx/spec)",
                    .run = run_spec};
SuiteRegistration spec_registration(&spec_suite);

} // namespace

} // namespace vtest_suite
