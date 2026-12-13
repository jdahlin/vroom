// The cxx-sema suite: the C++ front end's analysis against clang's verdicts on clang's own C++ tests
// (clang/test/CXX, SemaCXX, SemaTemplate: work/testsuites/llvm, bench/fetch-testsuites.sh llvm, required) and
// src/test/cxx/sema/{spec,gram}.  Per run (a %clang_cc1 RUN line of a test): `vpp -fcxx-dump=analysis,check-tree`
// on the test, and per declaration that starts in the test file its result against the lines where clang reported
// an error.  Clang's answers are recorded, converted once: src/test/cxx/sema/clang-oracle.tsv (one line per run:
// error lines, syntax-error lines, the fatal and crash lines).  No clang runs.
//
//   agree        well-formed and clang has no error in the declaration's lines, or ill-formed and clang has one
//   we reject    ill-formed, clang accepts: a failure `verdict`, unless known-differences.txt has the line
//   we accept    well-formed, clang rejects: must be listed in clang-accepted.txt (new and stale lines fail)
//   unsupported, not parsed, after a fatal error or where clang crashed: nothing concluded
//   crash        vpp ends by a signal; tree: the semantic tree of a well-formed definition is incomplete
//
// The expectation is clang-failures.txt (the lines of kind verdict, tree and crash: a failure not listed fails,
// a listed one that no longer happens fails) and clang-accepted.txt.  The claim checks that ask clang about
// generated claim text (declared, types, lookup, layout, symbols, lowering) are bench/cxx-sema.py, a developer tool.
#include "check.h"
#include <array>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct SemaRun {
    char *rel = nullptr;
    char *opts = nullptr;
    char *skip = nullptr;
    Array<int> errors, syntax;
    int fatal = 0, crash = 0;
};

struct SemaContext {
    char *root = nullptr;
    char *tests = nullptr;
    char *resource = nullptr;
    Array<SemaRun> runs;
    Array<char *> failures;    /* known lines of kind verdict, tree, crash */
    Array<char *> accepted;    /* known lines TEST:LINE OPTS */
    Array<char *> differences; /* TEST:LINE of known-differences.txt */
    CheckCases cases = {};
};

SemaContext sema;

const char *const canonical_resource = "/usr/lib/llvm-23/lib/clang/23/include";

void numbers_parse(const char *text, Array<int> *out)
{
    for (const char *p = text; *p;) {
        out->add() = atoi(p);
        const char *comma = strchr(p, ',');
        if (!comma)
            break;
        p = comma + 1;
    }
}

bool has(const Array<int> &a, int v)
{
    for (int i = 0; i < a.n; i++)
        if (a.v[i] == v)
            return true;
    return false;
}

char *replace_text(const char *text, const char *from, const char *to)
{
    char *out = text_dup("");
    size_t n = strlen(from);
    for (const char *p = text; *p;) {
        if (!strncmp(p, from, n)) {
            out = text_format("%s%s", out, to);
            p += n;
        } else {
            out = text_format("%s%c", out, *p);
            p++;
        }
    }
    return out;
}

bool oracle_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line != '#' && *line) {
            std::array<char *, 3> f = {};
            size_t k = 0;
            char *rest = line;
            while (rest && k < 3) {
                f[k++] = rest;
                char *tab = nullptr;
                if (k < 3)
                    tab = strchr(rest, '\t');
                rest = nullptr;
                if (tab) {
                    *tab = 0;
                    rest = tab + 1;
                }
            }
            if (k == 3) {
                SemaRun &r = sema.runs.add();
                r.rel = f[0];
                r.opts = f[1];
                char *data = f[2];
                /* the rest of the line holds the other tab-separated fields */
                char *more = data;
                while (more) {
                    char *tab = strchr(more, '\t');
                    char *field = more;
                    more = nullptr;
                    if (tab) {
                        *tab = 0;
                        more = tab + 1;
                    }
                    if (!strncmp(field, "skip=", 5))
                        r.skip = field + 5;
                    else if (!strncmp(field, "err=", 4))
                        numbers_parse(field + 4, &r.errors);
                    else if (!strncmp(field, "syn=", 4))
                        numbers_parse(field + 4, &r.syntax);
                    else if (!strncmp(field, "fatal=", 6))
                        r.fatal = atoi(field + 6);
                    else if (!strncmp(field, "crash=", 6))
                        r.crash = atoi(field + 6);
                }
            }
        }
        line = next;
    }
    return true;
}

/* the lines of a file that do not start with # */
void lines_read(const char *path, Array<char *> *out, const char *kinds)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line && *line != '#') {
            bool keep = !kinds;
            if (kinds) {
                const char *space = strchr(line, ' ');
                if (space) {
                    char *kind = text_format(
                        "%.*s", static_cast<int>(space - line), line);
                    char *needle = text_format(" %s ", kind);
                    keep = strstr(kinds, needle) != nullptr;
                }
            }
            if (keep)
                out->add() = line;
        }
        line = next;
    }
}

bool starts_with(const char *s, const char *prefix)
{
    return !strncmp(s, prefix, strlen(prefix));
}

/* the part of a dump named NAME in the `#cxx-dump NAME` sections of OUT: malloc'ed, empty when missing */
char *section_of(const char *out, const char *name)
{
    char *body = text_dup("");
    bool inside = false;
    for (const char *line = out; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        if (!strncmp(line, "#cxx-dump ", 10)) {
            inside =
                n - 10 == strlen(name) && !strncmp(line + 10, name, n - 10);
        } else if (inside) {
            body = text_format("%s%.*s\n", body, static_cast<int>(n), line);
        }
        line = next;
    }
    return body;
}

/* FILE:L:C then a space: the file, the line, and the text after the space; null when it is not that */
const char *position_parse(const char *start, std::array<char, 256> *file,
                           int *l)
{
    const char *end = strchr(start, ' ');
    if (!end)
        return nullptr;
    const char *c = end;
    while (c > start && c[-1] >= '0' && c[-1] <= '9')
        c--;
    if (c == start || c[-1] != ':' || c == end)
        return nullptr;
    const char *lcolon = c - 1;
    const char *l0 = lcolon;
    while (l0 > start && l0[-1] >= '0' && l0[-1] <= '9')
        l0--;
    if (l0 == start || l0[-1] != ':' || l0 == lcolon)
        return nullptr;
    size_t n = static_cast<size_t>(l0 - 1 - start);
    if (n >= file->size())
        n = file->size() - 1;
    memcpy(file->data(), start, n);
    (*file)[n] = 0;
    *l = atoi(l0);
    return end + 1;
}

/* `KIND FILE:L:C FILE:L:C RESULT[=[..]]`: false when the line is not that */
bool analysis_parse(const char *line, const char *name, int *first, int *last,
                    char *result, size_t result_size, bool *ours)
{
    const char *p = strchr(line, ' ');
    if (!p)
        return false;
    p++;
    std::array<char, 256> f1 = {}, f2 = {};
    int l1 = 0, l2 = 0;
    const char *after = position_parse(p, &f1, &l1);
    if (!after)
        return false;
    after = position_parse(after, &f2, &l2);
    if (!after)
        return false;
    const char *r = after;
    const std::array<const char *, 4> results = {"well-formed", "ill-formed",
                                                 "not-parsed", "unsupported"};
    bool known = false;
    for (const char *w : results) {
        size_t n = strlen(w);
        if (!strncmp(r, w, n) && (r[n] == 0 || r[n] == '=')) {
            snprintf(result, result_size, "%s", w);
            known = true;
        }
    }
    if (!known)
        return false;
    *ours = !strcmp(f1.data(), name) && !strcmp(f2.data(), name);
    *first = l1;
    *last = l2;
    return true;
}

void failure_add(Array<char *> *failed, const SemaRun &r, const char *kind,
                 const char *why)
{
    char *opts = replace_text(r.opts, "@RESOURCE@", canonical_resource);
    char *key = text_format("%s %s %s: %s", kind, r.rel, opts, why);
    for (char *p = key; *p; p++)
        if (*p == '\n')
            *p = ' ';
    failed->add() = key;
}

int compare_text(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

char *judge_sema(void *, int index)
{
    const SemaRun &r = sema.runs.v[index];
    if (r.skip)
        return nullptr;
    char *path = nullptr;
    if (starts_with(r.rel, "src/test/"))
        path = text_format("%s/%s", sema.root, r.rel);
    else
        path = text_format("%s/%s", sema.tests, r.rel);
    const char *slash = strrchr(path, '/');
    char *dir = text_format("%.*s", static_cast<int>(slash - path), path);
    const char *name = slash + 1;
    Array<char *> args;
    for (const char *a : std::array<const char *, 7>{
             "-x", "c++", "-fsyntax-only", "-nostdinc",
             "--target=aarch64-unknown-linux-gnu",
             "-fcxx-dump=analysis,check-tree,declaration-claims,type-claims,"
             "lookup-claims,layout-claims,symbols",
             "-fcxx-dump-sections"})
        args.add() = text_dup(a);
    char *opts = replace_text(r.opts, "@RESOURCE@", sema.resource);
    char *rest = opts;
    for (char *w = nullptr; (w = strsep(&rest, " "));)
        if (*w)
            args.add() = w;
    args.add() = text_dup(name);
    char *err = nullptr, *out = nullptr;
    int status = compile_capture(dir, args.v, args.n, &err, &out);
    if (status != 0 && strstr(err, "invalid value '") && strstr(err, "-std="))
        return nullptr; /* an edition vcc does not have */
    Array<char *> failed;
    if (status != 0 && status != 1) {
        failure_add(&failed, r, "crash", text_format("status %d", status));
        out = text_dup("");
    }
    char *analysis = section_of(out, "analysis");
    char *tree = section_of(out, "check-tree");
    char *all = text_format("%s%s", analysis, tree);
    Array<int> rejected, accepted;
    for (const char *line = all; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        if (starts_with(copy, "tree ")) {
            failure_add(&failed, r, "tree", copy + 5);
            continue;
        }
        int first = 0, last = 0;
        std::array<char, 16> result = {};
        bool ours = false;
        if (!analysis_parse(copy, name, &first, &last, result.data(),
                            result.size(), &ours)) {
            failure_add(&failed, r, "crash",
                        text_format("-dump-analysis: '%s'", copy));
            break;
        }
        if (!ours)
            continue;
        bool any_syntax = false, clang_rejects = false;
        bool known_difference = false;
        for (int l = first; l <= last; l++) {
            if (has(r.syntax, l))
                any_syntax = true;
            if (has(r.errors, l))
                clang_rejects = true;
            char *needle = text_format("%s:%d", r.rel, l);
            for (int k = 0; k < sema.differences.n; k++)
                if (!strcmp(sema.differences.v[k], needle))
                    known_difference = true;
            free(needle);
        }
        if (r.fatal && first > r.fatal)
            continue;
        if (r.crash && last >= r.crash)
            continue;
        if (!strcmp(result.data(), "not-parsed") || any_syntax)
            continue;
        if (!strcmp(result.data(), "unsupported"))
            continue;
        bool ill = !strcmp(result.data(), "ill-formed");
        if (ill == clang_rejects)
            continue;
        if (ill) {
            if (!known_difference)
                rejected.add() = first;
        } else
            accepted.add() = first;
    }
    if (rejected.n)
        failure_add(&failed, r, "verdict",
                    text_format("ill-formed for us, accepted by clang: line %d "
                                "(%d declarations)",
                                rejected.v[0], rejected.n));
    /* the failures against clang-failures.txt, kinds verdict, tree and crash */
    char *problems = nullptr;
    char *prefix = text_format(
        "%s %s", r.rel, replace_text(r.opts, "@RESOURCE@", canonical_resource));
    for (int i = 0; i < failed.n; i++) {
        bool listed = false;
        for (int k = 0; k < sema.failures.n; k++)
            if (!strcmp(sema.failures.v[k], failed.v[i]))
                listed = true;
        if (!listed) {
            char *piece = text_format("NEW %s", failed.v[i]);
            if (problems)
                problems = text_format("%s; %s", problems, piece);
            else
                problems = piece;
        }
    }
    for (int k = 0; k < sema.failures.n; k++) {
        const char *line = sema.failures.v[k];
        const char *space = strchr(line, ' ');
        if (!space || strncmp(space + 1, prefix, strlen(prefix)) ||
            space[1 + strlen(prefix)] != ':')
            continue;
        bool now = false;
        for (int i = 0; i < failed.n; i++)
            if (!strcmp(failed.v[i], line))
                now = true;
        if (!now) {
            char *piece = text_format("STALE %s", line);
            if (problems)
                problems = text_format("%s; %s", problems, piece);
            else
                problems = piece;
        }
    }
    /* the declarations we accept and clang rejects, as a multiset of `TEST:LINE OPTS` */
    Array<char *> now_accepted;
    for (int i = 0; i < accepted.n; i++)
        now_accepted.add() =
            text_format("%s:%d %s", r.rel, accepted.v[i],
                        replace_text(r.opts, "@RESOURCE@", canonical_resource));
    Array<char *> listed_accepted;
    for (int k = 0; k < sema.accepted.n; k++) {
        const char *line = sema.accepted.v[k];
        /* TEST:LINE OPTS: the test path has no ':' */
        const char *colon = strchr(line, ':');
        const char *space = strchr(line, ' ');
        if (!colon || !space || colon > space)
            continue;
        size_t rel_length = static_cast<size_t>(colon - line);
        if (rel_length != strlen(r.rel) || strncmp(line, r.rel, rel_length))
            continue;
        if (strcmp(space + 1,
                   replace_text(r.opts, "@RESOURCE@", canonical_resource)))
            continue;
        listed_accepted.add() = const_cast<char *>(line);
    }
    qsort(now_accepted.v, static_cast<size_t>(now_accepted.n), sizeof(char *),
          compare_text);
    qsort(listed_accepted.v, static_cast<size_t>(listed_accepted.n),
          sizeof(char *), compare_text);
    int a = 0, b = 0;
    while (a < now_accepted.n || b < listed_accepted.n) {
        int order = 0;
        if (a >= now_accepted.n)
            order = 1;
        else if (b >= listed_accepted.n)
            order = -1;
        else
            order = strcmp(now_accepted.v[a], listed_accepted.v[b]);
        char *piece = nullptr;
        if (order < 0)
            piece = text_format("NEW ACCEPT %s", now_accepted.v[a++]);
        else if (order > 0) {
            /* a stale line of a run where clang crashed is not stale: it stopped before the place */
            if (!r.crash)
                piece = text_format("STALE ACCEPT %s", listed_accepted.v[b]);
            b++;
        } else {
            a++;
            b++;
        }
        if (piece) {
            if (problems)
                problems = text_format("%s; %s", problems, piece);
            else
                problems = piece;
        }
    }
    return problems;
}

/* clang's resource include directory: the first lib/clang/N/include below $LLVM (default /usr/lib/llvm-23) */
char *resource_find()
{
    const char *llvm = getenv("LLVM");
    if (!llvm || !*llvm)
        llvm = "/usr/lib/llvm-23";
    char *base = text_format("%s/lib/clang", llvm);
    DIR *d = opendir(base);
    if (!d)
        return nullptr;
    char *found = nullptr;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.')
            continue;
        char *candidate = text_format("%s/%s/include", base, e->d_name);
        struct stat st = {};
        if (!stat(candidate, &st))
            found = candidate;
    }
    closedir(d);
    return found;
}

int run_sema(const Host &h, const Options &o)
{
    sema.root = text_dup(h.source_root);
    sema.tests =
        text_format("%s/work/testsuites/llvm/clang/test", h.source_root);
    struct stat st = {};
    if (stat(sema.tests, &st)) {
        fprintf(stderr, "no %s: bench/fetch-testsuites.sh llvm\n", sema.tests);
        return 1;
    }
    sema.resource = resource_find();
    if (!sema.resource) {
        fprintf(stderr, "no clang resource include directory (LLVM=DIR: "
                        "DIR/lib/clang/N/include)\n");
        return 1;
    }
    char *base = text_format("%s/src/test/cxx/sema", h.source_root);
    char *oracle = text_format("%s/clang-oracle.tsv", base);
    if (!oracle_read(oracle)) {
        fprintf(stderr, "cannot read %s\n", oracle);
        return 1;
    }
    lines_read(text_format("%s/clang-failures.txt", base), &sema.failures,
               " verdict tree crash ");
    lines_read(text_format("%s/clang-accepted.txt", base), &sema.accepted,
               nullptr);
    Array<char *> diff_lines;
    lines_read(text_format("%s/known-differences.txt", base), &diff_lines,
               nullptr);
    for (int i = 0; i < diff_lines.n; i++) {
        char *space = strchr(diff_lines.v[i], ' ');
        if (space) {
            *space = 0;
            sema.differences.add() = diff_lines.v[i];
        }
    }
    for (int i = 0; i < sema.runs.n; i++)
        sema.cases.names.add() =
            text_format("%s %s", sema.runs.v[i].rel, sema.runs.v[i].opts);
    sema.cases.suite = "cxx-sema";
    sema.cases.judge = judge_sema;
    sema.cases.forked = true;
    return check_run(&sema.cases, o);
}

Suite sema_suite = {.name = "cxx-sema",
                    .about = "the C++ analysis's verdicts against clang's, on "
                             "clang's C++ tests (recorded answers)",
                    .run = run_sema};
SuiteRegistration sema_registration(&sema_suite);

} // namespace

} // namespace vtest_suite
