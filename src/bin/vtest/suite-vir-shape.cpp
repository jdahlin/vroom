/*
 * The vir-shape suite: shape tests of the VIR builder's passes (doc/PLAN-vir-passes.md V0).  C in, the
 * function's VIR after canon (-fvir-dump-after=canon) checked, with the verifier after every pass
 * (-fvir-passes=verify).  A test, src/test/vir-shape/NAME.c (or .cpp), says in comments at its top:
 *   // ROW: NAME          the row of codegen/vir/pass-table.cpp whose effect it shows: the checks must hold, and
 *                         must not all hold with -fvir-passes=-NAME (`none`: only compile and match)
 *   // TARGETS: a64 x64   where it runs (default both: aarch64-linux-gnu, x86_64-linux-gnu)
 *   // LEVEL: -O3         (default -O2)
 *   // PASSES: ITEMS      more -fvir-passes items (e.g. -condition-merge)
 *   // FLAGS: FLAGS       more v++ flags for every compile of the test (e.g. -g)
 *   // WITHOUT: FLAGS     v++ flags under which the checks must NOT all hold: the test shows what the option gives
 *   // STAGE: ROW         the function is read after this row (default canon); AFTER: ROW is the same
 *   // CHECK: F: RE       some line of function F's VIR matches RE
 *   // CHECK-NEXT: F: RE  the line right after the previous CHECK's (or CHECK-NEXT's) match
 *   // CHECK-NOT: F: RE   no line of F's VIR matches
 *   // COUNT: F: RE: N    exactly N lines of F's VIR match
 * The expressions are vtest's own subset (regex.h).  The compiles run in this process (driver::job_run).
 */
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "regex.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

enum class CheckKind { Check, Next, Not, Count };

struct Check {
    CheckKind kind = CheckKind::Check;
    char *function = nullptr;
    char *pattern = nullptr;
    Regex *regex = nullptr;
    int count = 0;
};

struct Directives {
    char *row = nullptr;
    bool a64 = true, x64 = true;
    const char *level = "-O2";
    char *stage = nullptr;
    Array<char *> passes, flags, without;
    Array<Check> checks;
    char *error = nullptr;
};

struct Function {
    char *name = nullptr;
    Array<char *> lines;
};

struct ShapeSuite {
    char *directory = nullptr;
    char *root = nullptr;
};

char *trimmed(const char *s, size_t length)
{
    while (length && (*s == ' ' || *s == '\t')) {
        s++;
        length--;
    }
    while (length && (s[length - 1] == ' ' || s[length - 1] == '\t' ||
                      s[length - 1] == '\r'))
        length--;
    char *r = static_cast<char *>(malloc(length + 1));
    memcpy(r, s, length);
    r[length] = 0;
    return r;
}

void words_add(Array<char *> *to, const char *text, char separator)
{
    char *copy = text_dup(text);
    char *rest = copy;
    while (rest) {
        char *w = nullptr;
        if (separator == ' ')
            w = strsep(&rest, " \t");
        else
            w = strsep(&rest, ",");
        if (w && *w)
            to->add() = w;
    }
}

void directives_read(const char *text, Directives *d)
{
    d->stage = text_dup("canon");
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        size_t n = strlen(line);
        if (end)
            n = static_cast<size_t>(end - line);
        const char *p = line;
        const char *stop = line + n;
        while (p < stop && (*p == ' ' || *p == '\t'))
            p++;
        if (stop - p > 2 && p[0] == '/' && p[1] == '/') {
            p += 2;
            while (p < stop && (*p == ' ' || *p == '\t'))
                p++;
            const char *key = p;
            while (p < stop && ((*p >= 'A' && *p <= 'Z') || *p == '-'))
                p++;
            if (p > key && p < stop && *p == ':') {
                char *k = text_dup("");
                free(k);
                k = static_cast<char *>(
                    malloc(static_cast<size_t>(p - key) + 1));
                memcpy(k, key, static_cast<size_t>(p - key));
                k[p - key] = 0;
                char *v = trimmed(p + 1, static_cast<size_t>(stop - p - 1));
                if (!strcmp(k, "ROW"))
                    d->row = v;
                else if (!strcmp(k, "TARGETS")) {
                    d->a64 = strstr(v, "a64") != nullptr;
                    d->x64 = strstr(v, "x64") != nullptr;
                } else if (!strcmp(k, "LEVEL"))
                    d->level = v;
                else if (!strcmp(k, "STAGE") || !strcmp(k, "AFTER"))
                    d->stage = v;
                else if (!strcmp(k, "FLAGS"))
                    words_add(&d->flags, v, ' ');
                else if (!strcmp(k, "WITHOUT"))
                    words_add(&d->without, v, ' ');
                else if (!strcmp(k, "PASSES"))
                    words_add(&d->passes, v, ',');
                else if (!strcmp(k, "CHECK") || !strcmp(k, "CHECK-NEXT") ||
                         !strcmp(k, "CHECK-NOT") || !strcmp(k, "COUNT")) {
                    Check &c = d->checks.add();
                    char *colon = strchr(v, ':');
                    if (!colon) {
                        d->error = text_format("no function in `%s: %s`", k, v);
                    } else {
                        *colon = 0;
                        c.function = trimmed(v, strlen(v));
                        char *rest = colon + 1;
                        if (!strcmp(k, "CHECK-NEXT"))
                            c.kind = CheckKind::Next;
                        else if (!strcmp(k, "CHECK-NOT"))
                            c.kind = CheckKind::Not;
                        else if (!strcmp(k, "COUNT")) {
                            c.kind = CheckKind::Count;
                            char *last = strrchr(rest, ':');
                            if (last) {
                                c.count = atoi(last + 1);
                                *last = 0;
                            }
                        }
                        c.pattern = trimmed(rest, strlen(rest));
                        const char *why = nullptr;
                        c.regex = regex_compile(c.pattern, &why);
                        if (!c.regex)
                            d->error =
                                text_format("pattern %s: %s", c.pattern, why);
                    }
                }
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
}

/* the functions of -fvir-dump-after output: `; function NAME after ROW` up to a line `}` */
void functions_read(char *err, Array<Function> *out)
{
    Function *current = nullptr;
    for (char *line = err; *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        if (!current && !strncmp(line, "; function ", 11)) {
            char *name = line + 11;
            char *space = strchr(name, ' ');
            if (space && !strncmp(space, " after ", 7)) {
                Function &f = out->add();
                f.name = static_cast<char *>(
                    malloc(static_cast<size_t>(space - name) + 1));
                memcpy(f.name, name, static_cast<size_t>(space - name));
                f.name[space - name] = 0;
                current = &f;
            }
        } else if (current) {
            if (!strcmp(line, "}"))
                current = nullptr;
            else
                current->lines.add() = text_dup(line);
        }
        if (!end)
            break;
        line = end + 1;
    }
}

Function *function_find(Array<Function> &fns, const char *name)
{
    Function *found = nullptr;
    for (int i = 0; i < fns.n; i++)
        if (!strcmp(fns[i].name, name))
            found = &fns[i]; /* (the last: a dict keeps the later entry) */
    return found;
}

/* the checks that do not hold */
void failed_checks(Directives &d, Array<Function> &fns, Array<char *> *bad)
{
    Array<int>
        last_names; /* parallel to d.checks: the line CHECK matched, per function name */
    struct Last {
        const char *function;
        int line;
    };
    Array<Last> last;
    for (int ci = 0; ci < d.checks.n; ci++) {
        Check &c = d.checks[ci];
        Function *f = function_find(fns, c.function);
        if (!f) {
            bad->add() = text_format("%s: no VIR for it", c.function);
            continue;
        }
        int hits = 0, first = -1;
        for (int i = 0; i < f->lines.n; i++)
            if (regex_search(c.regex, f->lines[i], strlen(f->lines[i]))) {
                hits++;
                if (first < 0)
                    first = i;
            }
        Last *slot = nullptr;
        for (int i = 0; i < last.n; i++)
            if (!strcmp(last[i].function, c.function))
                slot = &last[i];
        if (!slot) {
            slot = &last.add();
            slot->function = c.function;
            slot->line = -1;
        }
        if (c.kind == CheckKind::Check)
            slot->line = first;
        if (c.kind == CheckKind::Next) {
            int i = slot->line;
            if (i < 0 || i + 1 >= f->lines.n ||
                !regex_search(c.regex, f->lines[i + 1],
                              strlen(f->lines[i + 1]))) {
                bad->add() =
                    text_format("CHECK-NEXT %s: %s", c.function, c.pattern);
                slot->line = -1;
            } else
                slot->line = i + 1;
        } else if (c.kind == CheckKind::Check && !hits)
            bad->add() = text_format("CHECK %s: %s", c.function, c.pattern);
        else if (c.kind == CheckKind::Not && hits)
            bad->add() = text_format("CHECK-NOT %s: %s (%d lines)", c.function,
                                     c.pattern, hits);
        else if (c.kind == CheckKind::Count && hits != c.count)
            bad->add() = text_format("COUNT %s: %s: %d, not %d", c.function,
                                     c.pattern, hits, c.count);
    }
    (void)last_names;
}

/* compile with the dump after the stage; the status, the stderr text */
int shape_compile(const ShapeSuite *s, const char *source, const char *triple,
                  Directives &d, const Array<char *> &items,
                  Array<char *> &more_flags, char **err)
{
    Array<char *> args;
    args.add() = text_format("--target=%s", triple);
    args.add() = text_dup(d.level);
    args.add() = text_dup("-w");
    args.add() = text_format("-I%s/src/test/rt/include", s->root);
    args.add() = text_format("-fvir-dump-after=%s", d.stage);
    for (int i = 0; i < d.flags.n; i++)
        args.add() = d.flags[i];
    for (int i = 0; i < more_flags.n; i++)
        args.add() = more_flags[i];
    char *list = text_dup("");
    if (items.n)
        list = text_dup(items.v[0]);
    for (int i = 1; i < items.n; i++) {
        char *joined = text_format("%s,%s", list, items.v[i]);
        free(list);
        list = joined;
    }
    args.add() = text_format("-fvir-passes=%s", list);
    args.add() = text_dup("-S");
    args.add() = text_dup("-o");
    args.add() = text_dup(port::NULL_DEVICE);
    args.add() = text_dup(source);
    /* the dump goes to the process's standard error: this runs in a child of its own */
    Capture capture;
    capture_begin(&capture);
    char *diagnostics = nullptr;
    int status = compile_capture(s->root, args.v, args.n, &diagnostics);
    char *out = nullptr, *dump = nullptr;
    size_t out_length = 0, dump_length = 0;
    capture_end(&capture, &out, &out_length, &dump, &dump_length);
    *err = text_format("%s%s", dump, diagnostics);
    return status;
}

bool broken(int status, const char *err)
{
    return status || strstr(err, "vir-verify");
}

char *judge_target(const ShapeSuite *s, const char *source, const char *target,
                   const char *triple, Directives &d)
{
    Array<char *> items, none;
    items.add() = text_dup("verify");
    for (int i = 0; i < d.passes.n; i++)
        items.add() = d.passes[i];
    char *err = nullptr;
    int status = shape_compile(s, source, triple, d, items, none, &err);
    if (broken(status, err)) {
        char *first = err;
        if (strlen(first) > 1500)
            first += strlen(first) - 1500;
        return text_format("%s: does not compile cleanly:\n%s", target, first);
    }
    Array<Function> fns;
    functions_read(err, &fns);
    Array<char *> bad;
    failed_checks(d, fns, &bad);
    if (bad.n) {
        char *joined = text_format("%s: %s", target, bad[0]);
        for (int i = 1; i < bad.n; i++) {
            char *more = text_format("%s; %s", joined, bad[i]);
            free(joined);
            joined = more;
        }
        return joined;
    }
    if (d.without.n) {
        char *err2 = nullptr;
        status = shape_compile(s, source, triple, d, items, d.without, &err2);
        if (broken(status, err2))
            return text_format(
                "%s: does not compile cleanly with the WITHOUT flags", target);
        Array<Function> fns2;
        functions_read(err2, &fns2);
        Array<char *> bad2;
        failed_checks(d, fns2, &bad2);
        if (!bad2.n)
            return text_format("%s: the checks hold with the WITHOUT flags "
                               "too: they do not show it",
                               target);
    }
    if (strcmp(d.row, "none")) {
        Array<char *> off;
        off.add() = text_dup("verify");
        off.add() = text_format("-%s", d.row);
        for (int i = 0; i < d.passes.n; i++)
            off.add() = d.passes[i];
        char *err3 = nullptr;
        status = shape_compile(s, source, triple, d, off, none, &err3);
        if (broken(status, err3))
            return text_format(
                "%s: does not compile cleanly with -fvir-passes=-%s", target,
                d.row);
        Array<Function> fns3;
        functions_read(err3, &fns3);
        Array<char *> bad3;
        failed_checks(d, fns3, &bad3);
        if (!bad3.n)
            return text_format("%s: the checks hold with -fvir-passes=-%s too: "
                               "they do not show the row",
                               target, d.row);
    }
    return nullptr;
}

Host suite_host;
FixtureRef<ShapeSuite> workspace;

const char *workspace_up(FixtureFrame &, ShapeSuite &s)
{
    s.root = text_dup(suite_host.source_root);
    s.directory = text_format("%s/src/test/vir-shape", suite_host.source_root);
    return nullptr;
}

char *judge_shape(void *, const Instance &instance)
{
    const ShapeSuite *s = &instance.get(workspace);
    const char *name = instance.test;
    char *source = text_format("%s/%s", s->directory, name);
    size_t length = 0;
    char *text = file_text(source, &length);
    if (!text)
        return text_format("cannot read %s", source);
    Directives d;
    directives_read(text, &d);
    if (d.error)
        return d.error;
    if (!d.row || !d.checks.n)
        return text_dup("no ROW or no CHECK");
    if (d.a64) {
        char *why = judge_target(s, source, "a64", "aarch64-linux-gnu", d);
        if (why)
            return why;
    }
    if (d.x64) {
        char *why = judge_target(s, source, "x64", "x86_64-linux-gnu", d);
        if (why)
            return why;
    }
    return nullptr;
}

int run_shape(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<ShapeSuite, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/vir-shape", h.source_root);
    const std::array<const char *, 2> suffixes = {".c", ".cpp"};
    Array<char *> files;
    files_below(directory, suffixes.data(), 2, &files);
    for (char *file : files) {
        size_t length = 0;
        char *text = file_text(text_format("%s/%s", directory, file), &length);
        /* (the intrinsics headers are clang's, not ours) */
        if (!h.intrinsics_include && text && strstr(text, "mmintrin.h>"))
            collector.drop(
                text_format("%s: needs mmintrin.h>, not on this host", file));
        else
            collector.test(file).uses({workspace});
    }
    return collector_run("vir-shape", collector, judge_shape, nullptr, o, true);
}

Suite shape_suite = {
    .name = "vir-shape",
    .covers = "src/codegen src/test/rt/include src/test/vir-shape src/vir",
    .about = "per pass: C in, VIR after canon checked (src/test/vir-shape)",
    .run = run_shape};
SuiteRegistration shape_registration(&shape_suite);

} // namespace

} // namespace vtest_suite
