// The cxx-sema suite: the C++ front end's analysis against clang's verdicts on clang's own C++ tests
// (clang/test/CXX, SemaCXX, SemaTemplate: work/testsuites/llvm, src/scripts/fetch-testsuites.sh llvm, required) and
// src/test/cxx/sema/{spec,gram}.  Per run (a %clang_cc1 RUN line of a test): `v++ -fcxx-dump=analysis,check-tree`
// on the test, and per declaration that starts in the test file its result against the lines where clang reported
// an error.  Clang's answers are recorded, converted once: src/test/cxx/sema/clang-oracle.tsv (one line per run:
// error lines, syntax-error lines, the fatal and crash lines).  No clang runs.
//
//   agree        well-formed and clang has no error in the declaration's lines, or ill-formed and clang has one
//   we reject    ill-formed, clang accepts: a failure `verdict`, unless known-differences.txt has the line
//   we accept    well-formed, clang rejects: must be listed in clang-accepted.txt (new and stale lines fail)
//   unsupported, not parsed, after a fatal error or where clang crashed: nothing concluded
//   crash        v++ ends by a signal; tree: the semantic tree of a well-formed definition is incomplete
//
// The expectation is clang-failures.txt (a failure not listed fails, a listed one that no longer happens
// fails) and clang-accepted.txt.  The claims (declaration, type, value category, constant) are compared with
// clang's canonical types recorded per place in clang-types-*.tsv (sema-claims.cpp), the lowering with the
// recorded -O0 symbols; no clang runs here.
#include "check.h"
#include "sema2-corpus.h"
#include "collector.h"
#include "port/tree.h"
#include "sema-claims.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
#include "port/fd.h"

namespace vtest_suite
{

/* clang's resource include directory: the first lib/clang/N/include below $LLVM (default /usr/lib/llvm-23) */
char *clang_resource_find()
{
    const char *llvm = getenv("LLVM");
    if (!llvm || !*llvm)
        llvm = "/usr/lib/llvm-23";
    char *base = text_format("%s/lib/clang", llvm);
    port::DirList entries(base);
    if (!entries)
        return nullptr;
    char *found = nullptr;
    while (const char *name = entries.next()) {
        if (name[0] == '.')
            continue;
        char *candidate = text_format("%s/%s/include", base, name);
        struct stat st = {};
        if (!stat(candidate, &st))
            found = candidate;
    }
    return found;
}

namespace
{

struct SemaRun {
    char *rel = nullptr;
    char *opts = nullptr;
    char *skip = nullptr;
    common::vector<int> errors, syntax, instantiation;
    int fatal = 0, crash = 0;
    int layout_first = 0,
        layout_count = 0; /* clang's records in SemaContext::layouts */
    bool layout_known = false, layout_timeout = false;
    bool symbols_known = false;
    bool refs_known = false, refs_none = false;
    int refs_first = 0, refs_count = 0; /* uses in SemaContext::uses */
    common::vector<char *>
        symbols; /* what clang -O0's object defines, from clang-symbols.tsv */
};

/* a record clang laid out: name, "sizeof,dsize,align", the components as in clang-layouts.tsv */
struct LayoutRecord {
    char *name = nullptr;
    char *sizes = nullptr;
    common::vector<char *> components;
};

/* what a run produced now: its failure lines and its we-accept lines */
struct Slot {
    common::vector<char *> failed, accepted;
    bool ran = false; /* --by-std: judged (not an edition vcc lacks) */
    int executed =
        0; /* --by-std: how often (a replay file may repeat a case) */
    int agree = 0, unsupported = 0, we_reject = 0, we_accept = 0,
        not_parsed = 0; /* --by-std: the run's declarations by verdict */
};

/* a use of a name in the test file, with the declaration chains of what clang says it refers to */
struct Use {
    int row = 0, column = 0;
    common::vector<char *>
        chains; /* FILE:ROW:COLUMN;... first declaration first */
};

struct SemaContext {
    char *root = nullptr;
    char *tests = nullptr;
    char *resource = nullptr;
    char *scratch = nullptr; /* the objects of the lowering check */
    common::vector<SemaRun> runs;
    bool bless = false;
    bool by_std = false; /* --by-std: count verdicts per -std */
    common::vector<Slot>
        slots; /* --bless, --by-std: what each run produced now */
    common::vector<LayoutRecord> layouts;
    common::vector<Use> uses;
    common::vector<char *>
        failures; /* known lines of kind verdict, tree, crash */
    common::vector<char *> accepted;    /* known lines TEST:LINE OPTS */
    common::vector<char *> differences; /* TEST:LINE of known-differences.txt */
};

SemaContext sema;

const char *const canonical_resource = "/usr/lib/llvm-23/lib/clang/23/include";

void numbers_parse(const char *text, common::vector<int> *out)
{
    for (const char *p = text; *p;) {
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

void failure_add(common::vector<char *> *failed, const SemaRun &r,
                 const char *kind, const char *why);

bool symbols_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    int next_run = 0;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line != '#' && *line) {
            char *rel = line;
            char *tab = strchr(rel, '\t');
            if (!tab)
                return false;
            *tab = 0;
            char *opts = tab + 1;
            tab = strchr(opts, '\t');
            char *rest = nullptr;
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            }
            int run = -1;
            for (int i = next_run; i < std::ssize(sema.runs); i++)
                if (!strcmp(sema.runs[i].rel, rel) &&
                    !strcmp(sema.runs[i].opts, opts)) {
                    run = i;
                    break;
                }
            if (run < 0)
                return false;
            next_run = run + 1;
            SemaRun &r = sema.runs[run];
            r.symbols_known = true;
            while (rest) {
                tab = strchr(rest, '\t');
                char *symbol = rest;
                rest = nullptr;
                if (tab) {
                    *tab = 0;
                    rest = tab + 1;
                }
                if (strcmp(symbol, "!none"))
                    r.symbols.push_back(symbol);
                else
                    r.symbols_known = false;
            }
        }
        line = next;
    }
    return true;
}

/* -fcxx-dump=symbols against the symbols clang -O0's object defines (a symbol of internal linkage clang
   did not emit is not a failure) */
void symbols_check(const SemaRun &r, const char *said,
                   common::vector<char *> *failed)
{
    for (const char *line = said; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        std::array<char *, 4> f = {};
        size_t k = 0;
        for (char *rest = copy; rest && k < f.size();) {
            f[k++] = rest;
            char *tab = strchr(rest, '\t');
            rest = nullptr;
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            }
        }
        if (k != 3 || strcmp(f[1], "defined"))
            continue;
        bool found = false;
        for (int i = 0; i < std::ssize(r.symbols) && !found; i++)
            found = !strcmp(r.symbols[i], f[0]);
        if (!found && !strcmp(f[2], "external"))
            failure_add(
                failed, r, "symbols",
                text_format("%s is not a symbol clang -O0 defines", f[0]));
    }
}

bool references_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    int run = -1, next_run = 0;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line == '#' || !*line) {
            line = next;
            continue;
        }
        if (line[0] == '@' && line[1] == '\t') {
            char *rel = line + 2;
            char *tab = strchr(rel, '\t');
            if (!tab)
                return false;
            *tab = 0;
            run = -1;
            for (int i = next_run; i < std::ssize(sema.runs); i++)
                if (!strcmp(sema.runs[i].rel, rel) &&
                    !strcmp(sema.runs[i].opts, tab + 1)) {
                    run = i;
                    break;
                }
            if (run < 0)
                return false;
            next_run = run + 1;
            sema.runs[run].refs_known = true;
            sema.runs[run].refs_first = static_cast<int>(sema.uses.size());
        } else if (run >= 0 && !strcmp(line, "!none")) {
            sema.runs[run].refs_none = true;
        } else if (run >= 0) {
            Use &u = sema.uses.emplace_back();
            char *rest = line;
            char *tab = strchr(rest, '\t');
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            } else
                rest = nullptr;
            u.row = atoi(line);
            const char *colon = strchr(line, ':');
            u.column = 0;
            if (colon)
                u.column = atoi(colon + 1);
            while (rest) {
                u.chains.push_back(rest);
                tab = strchr(rest, '\t');
                rest = nullptr;
                if (tab) {
                    *tab = 0;
                    rest = tab + 1;
                }
            }
            sema.runs[run].refs_count++;
        }
        line = next;
    }
    return true;
}

bool layouts_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    int run = -1;
    int next_run = 0;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line == '#' || !*line) {
            line = next;
            continue;
        }
        if (line[0] == '@' && line[1] == '\t') {
            char *rel = line + 2;
            char *tab = strchr(rel, '\t');
            if (!tab)
                return false;
            *tab = 0;
            char *opts = tab + 1;
            run = -1;
            for (int i = next_run; i < std::ssize(sema.runs); i++)
                if (!strcmp(sema.runs[i].rel, rel) &&
                    !strcmp(sema.runs[i].opts, opts)) {
                    run = i;
                    break;
                }
            if (run < 0)
                return false;
            next_run = run + 1;
            sema.runs[run].layout_known = true;
            sema.runs[run].layout_first = static_cast<int>(sema.layouts.size());
        } else if (run >= 0 && !strcmp(line, "!timeout")) {
            sema.runs[run].layout_timeout = true;
        } else if (run >= 0) {
            LayoutRecord &rec = sema.layouts.emplace_back();
            char *rest = line;
            rec.name = rest;
            char *tab = strchr(rest, '\t');
            if (tab) {
                *tab = 0;
                rest = tab + 1;
                rec.sizes = rest;
                tab = strchr(rest, '\t');
                rest = nullptr;
                if (tab) {
                    *tab = 0;
                    rest = tab + 1;
                }
                while (rest) {
                    rec.components.push_back(rest);
                    tab = strchr(rest, '\t');
                    rest = nullptr;
                    if (tab) {
                        *tab = 0;
                        rest = tab + 1;
                    }
                }
            }
            sema.runs[run].layout_count++;
        }
        line = next;
    }
    return true;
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
                SemaRun &r = sema.runs.emplace_back();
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
                    else if (!strncmp(field, "inst=", 5))
                        numbers_parse(field + 5, &r.instantiation);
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
void lines_read(const char *path, common::vector<char *> *out,
                const char *kinds)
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
                out->push_back(line);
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
    size_t total = strlen(out);
    char *body = static_cast<char *>(malloc(total + 1));
    size_t used = 0;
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
            memcpy(body + used, line, n);
            used += n;
            body[used++] = '\n';
        }
        line = next;
    }
    body[used] = 0;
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
    auto n = static_cast<size_t>(l0 - 1 - start);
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
    /* an error that is the failure of an instantiation it uses (clang
       reports that inside the instantiation) */
    if (!strncmp(r, "ill-formed=[instantiation]", 26))
        snprintf(result, result_size, "inst-failed");
    *ours = !strcmp(f1.data(), name) && !strcmp(f2.data(), name);
    *first = l1;
    *last = l2;
    return true;
}

void failure_add(common::vector<char *> *failed, const SemaRun &r,
                 const char *kind, const char *why)
{
    char *opts = replace_text(r.opts, "@RESOURCE@", canonical_resource);
    char *key = text_format("%s %s %s: %s", kind, r.rel, opts, why);
    for (char *p = key; *p; p++)
        if (*p == '\n')
            *p = ' ';
    failed->push_back(key);
}

int compare_text(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

/* (an empty array's pointer is null: qsort must not get it) */
void sort_texts(common::vector<char *> &texts,
                int (*compare)(const void *, const void *))
{
    if (std::ssize(texts) > 1)
        qsort(texts.data(), texts.size(), sizeof(char *), compare);
}

/* "1,1,4" as the Python printed the tuple: "(1, 1, 4)" */
char *sizes_tuple(const char *sizes)
{
    char *out = text_dup("(");
    for (const char *p = sizes; *p; p++) {
        if (*p == ',')
            out = text_format("%s, ", out);
        else
            out = text_format("%s%c", out, *p);
    }
    return text_format("%s)", out);
}

/* "vptr\tOFF" ... lines of a layout-claims section as the components of clang-layouts.tsv: kind:numbers:name */
char *component_text(const char *kind, const char *a, const char *b,
                     const char *c)
{
    if (!strcmp(kind, "vptr"))
        return text_format("vptr:%s", a);
    if (!strcmp(kind, "bits"))
        return text_format("bits:%s:%s:%s", a, b, c);
    return text_format("%s:%s:%s", kind, a, b);
}

/* a component "base:0:A" as the Python printed its tuple: "base 0 A" */
char *component_words(const char *component)
{
    char *copy = text_dup(component);
    int splits = 2;
    if (!strncmp(copy, "vptr", 4))
        splits = 1;
    else if (!strncmp(copy, "bits", 4))
        splits = 3;
    for (char *p = copy; *p && splits > 0; p++)
        if (*p == ':') {
            *p = ' ';
            splits--;
        }
    return copy;
}

/* -fcxx-dump=layout-claims against clang's records of the run (a class at a line clang rejects, or whose name
   clang laid out other than once, is not checked) */
void layout_check(const SemaRun &r, const char *name, const char *claims,
                  const common::vector<int> &rejected_lines,
                  common::vector<char *> *failed)
{
    if (r.layout_timeout)
        return;
    struct Claim {
        char *file = nullptr;
        int row = 0;
        char *name = nullptr;
        char *sizes = nullptr;
        common::vector<char *> components;
    };
    common::vector<Claim> found;
    for (const char *line = claims; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        std::array<char *, 8> f = {};
        size_t k = 0;
        for (char *rest = copy; rest && k < f.size();) {
            f[k++] = rest;
            char *tab = strchr(rest, '\t');
            rest = nullptr;
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            }
        }
        if (!strcmp(f[0], "record") && k == 6) {
            /* FILE:L:C */
            char *c = strrchr(f[1], ':');
            if (!c)
                continue;
            *c = 0;
            char *l = strrchr(f[1], ':');
            if (!l)
                continue;
            *l = 0;
            Claim &cl = found.emplace_back();
            cl.file = f[1];
            cl.row = atoi(l + 1);
            cl.name = f[2];
            cl.sizes = text_format("%s,%s,%s", f[3], f[4], f[5]);
        } else if (found.empty()) {
            continue;
        } else if (!strcmp(f[0], "vptr") && k == 2) {
            found.back().components.push_back(
                component_text("vptr", f[1], nullptr, nullptr));
        } else if ((!strcmp(f[0], "base") || !strcmp(f[0], "field")) &&
                   k == 3) {
            found.back().components.push_back(
                component_text(f[0], f[1], f[2], nullptr));
        } else if (!strcmp(f[0], "bits") && k == 4) {
            found.back().components.push_back(
                component_text("bits", f[1], f[2], f[3]));
        }
    }
    for (int i = 0; i < std::ssize(found); i++) {
        const Claim &cl = found[i];
        const LayoutRecord *theirs = nullptr;
        int same = 0;
        for (int j = 0; j < r.layout_count; j++)
            if (!strcmp(sema.layouts[r.layout_first + j].name, cl.name)) {
                theirs = &sema.layouts[r.layout_first + j];
                same++;
            }
        if (same != 1 ||
            (!strcmp(cl.file, name) && has(rejected_lines, cl.row)))
            continue;
        bool equal =
            !strcmp(cl.sizes, theirs->sizes) &&
            std::ssize(cl.components) == std::ssize(theirs->components);
        for (int k = 0; equal && k < std::ssize(cl.components); k++)
            if (strcmp(cl.components[k], theirs->components[k]))
                equal = false;
        if (equal)
            continue;
        char *why = nullptr;
        if (strcmp(cl.sizes, theirs->sizes)) {
            why =
                text_format("sizeof, dsize, align %s, clang %s",
                            sizes_tuple(cl.sizes), sizes_tuple(theirs->sizes));
        } else {
            int common = static_cast<int>(cl.components.size());
            common =
                std::min(static_cast<int>(theirs->components.size()), common);
            for (int k = 0; k < common && !why; k++)
                if (strcmp(cl.components[k], theirs->components[k]))
                    why = text_format("%s, clang %s",
                                      component_words(cl.components[k]),
                                      component_words(theirs->components[k]));
            if (!why)
                why = text_format("%d bases and members, clang %d",
                                  static_cast<int>(cl.components.size()),
                                  static_cast<int>(theirs->components.size()));
        }
        failure_add(
            failed, r, "layout",
            text_format("%d: layout of `%s`: %s", cl.row, cl.name, why));
    }
}

/* the elements of a chain "A;B;C" */
void chain_split(char *chain, common::vector<char *> *out)
{
    for (char *rest = chain; rest;) {
        char *semi = strchr(rest, ';');
        out->push_back(rest);
        rest = nullptr;
        if (semi) {
            *semi = 0;
            rest = semi + 1;
        }
    }
}

/* "FILE:R:C" of the test file as "R:C", another file's stays; a leading ./ goes */
const char *short_form(const char *declaration, const char *name)
{
    if (!strncmp(declaration, "./", 2))
        declaration += 2;
    size_t n = strlen(name);
    if (!strncmp(declaration, name, n) && declaration[n] == ':')
        return declaration + n + 1;
    return declaration;
}

/* "R:C" (the test file) or "FILE:R:C" */
bool in_main_file(const char *place)
{
    const char *colon = strchr(place, ':');
    if (!colon)
        return false;
    return !strchr(colon + 1, ':');
}

/* the "R:C" at the end of a place */
const char *last_two(const char *place)
{
    const char *p = place + strlen(place);
    int colons = 0;
    while (p > place) {
        p--;
        if (*p == ':' && ++colons == 2)
            return p + 1;
    }
    return place;
}

/* the use at ROW:COLUMN of the run (uses are sorted by place) */
const Use *use_find(const SemaRun &r, int row, int column)
{
    int lo = 0, hi = r.refs_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const Use &u = sema.uses[r.refs_first + mid];
        if (u.row == row && u.column == column)
            return &u;
        if (u.row < row || (u.row == row && u.column < column))
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return nullptr;
}

bool line_directive(const char *text)
{
    for (const char *p = text; *p;) {
        const char *q = p;
        while (*q == ' ' || *q == '\t')
            q++;
        if (*q == '#') {
            q++;
            while (*q == ' ' || *q == '\t')
                q++;
            if (!strncmp(q, "line", 4)) {
                q += 4;
                while (*q == ' ' || *q == '\t' || *q == '\f' || *q == '\v')
                    q++;
            }
            if (*q >= '0' && *q <= '9')
                return true;
        }
        const char *eol = strchr(p, '\n');
        if (!eol)
            break;
        p = eol + 1;
    }
    return false;
}

/* the text of line ROW (1-based) up to column COLUMN-1, malloc'ed */
char *line_prefix(const char *text, int row, int column)
{
    const char *p = text;
    for (int i = 1; i < row && p; i++) {
        p = strchr(p, '\n');
        if (p)
            p++;
    }
    if (!p)
        return text_dup("");
    const char *eol = strchr(p, '\n');
    size_t n = strlen(p);
    if (eol)
        n = static_cast<size_t>(eol - p);
    n = std::min(static_cast<size_t>(column - 1), n);
    return text_format("%.*s", static_cast<int>(n), p);
}

bool ends_with_operator(const char *prefix)
{
    size_t n = strlen(prefix);
    while (n > 0 && (prefix[n - 1] == ' ' || prefix[n - 1] == '\t'))
        n--;
    if (n < 8 || strncmp(prefix + n - 8, "operator", 8))
        return false;
    if (n > 8) {
        char c = prefix[n - 9];
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') || c == '_')
            return false;
    }
    return true;
}

/* -fcxx-dump=lookup-claims against the declarations clang's AST says each name use refers to */
void lookup_check(const SemaRun &r, const char *name, const char *source,
                  const char *claims, const common::vector<int> &error_lines,
                  const common::vector<int> &unanalysed,
                  common::vector<char *> *failed)
{
    if (r.refs_none || line_directive(source))
        return;
    for (const char *line = claims; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        std::array<char *, 5> f = {};
        size_t k = 0;
        for (char *rest = copy; rest && k < f.size();) {
            f[k++] = rest;
            char *tab = strchr(rest, '\t');
            rest = nullptr;
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            }
        }
        if (k != 5)
            continue;
        const char *file = f[0];
        if (!strncmp(file, "./", 2))
            file += 2;
        if (strcmp(file, name))
            continue;
        int row = atoi(f[1]);
        const char *colon = strchr(f[1], ':');
        int column = 0;
        if (colon)
            column = atoi(colon + 1);
        const char *declared = short_form(f[4], name);
        const Use *use = use_find(r, row, column);
        char *prefix = line_prefix(source, row, column);
        if (ends_with_operator(prefix) || !use || has(error_lines, row))
            continue;
        common::vector<char *> firsts;
        bool verified = false, skip = false;
        for (int i = 0; i < std::ssize(use->chains); i++) {
            common::vector<char *> chain;
            chain_split(text_dup(use->chains[i]), &chain);
            firsts.push_back(chain[0]);
            if (!strcmp(chain[0], declared))
                verified = true;
        }
        if (verified)
            continue;
        for (int i = 0; i < std::ssize(use->chains) && !skip; i++) {
            common::vector<char *> chain;
            chain_split(text_dup(use->chains[i]), &chain);
            int at = -1;
            for (int j = 1; j < std::ssize(chain); j++)
                if (!strcmp(chain[j], declared))
                    at = j;
            if (at < 0)
                continue;
            /* the earlier declarations all in lines we did not analyse */
            bool all = true;
            for (int j = 0; j < at; j++)
                if (!in_main_file(chain[j]) || !has(unanalysed, atoi(chain[j])))
                    all = false;
            if (all)
                skip = true;
        }
        if (skip)
            continue;
        char *found_text = text_dup("");
        for (int i = 0; i < std::ssize(firsts) && i < 2; i++) {
            const char *p = last_two(firsts[i]);
            if (i)
                found_text = text_format("%s, %s", found_text, p);
            else
                found_text = text_dup(p);
        }
        failure_add(
            failed, r, "lookup",
            text_format(
                "%d:%d: `%s` finds the %s declared at %s, clang the one at %s",
                row, column, f[2], f[3], last_two(declared), found_text));
    }
}

/* "['a', 'b']": the first three of a sorted list, as the old Python check printed them */
char *names_list(const common::vector<char *> &names)
{
    char *out = text_dup("[");
    for (int i = 0; i < std::ssize(names) && i < 3; i++) {
        if (i)
            out = text_format("%s, ", out);
        out = text_format("%s'%s'", out, names[i]);
    }
    return text_format("%s]", out);
}

/* a symbol clang -O0 defines only for exception handling: the personality's reference, the call-site tables and
   the terminate helper (vxx emits no landing pads yet) */
bool exception_handling_symbol(const char *s)
{
    return !strcmp(s, "DW.ref.__gxx_personality_v0") ||
           !strcmp(s, "__clang_call_terminate") ||
           !strncmp(s, "GCC_except_table", 16);
}

/* clang's functions for the parts of a coroutine: await_suspend's call, and the frame's release where the caller
   destroys the coroutine */
bool coroutine_part(const char *s)
{
    if (strstr(s, ".__await_suspend_wrapper__"))
        return true;
    const char *dot = strrchr(s, '.');
    return dot && !strcmp(dot, ".cleanup");
}

/* the functions that initialize variables before main, whose numbers count what clang made before them, and the
   functions that call them.  [basic.start.static]/3 permits an implementation to initialize a variable of dynamic
   initialization statically: one of fewer initializers than clang's is right, one of more is not */
bool dynamic_initializer_symbol(const char *s)
{
    return !strncmp(s, "__cxx_global_var_init", 21) ||
           !strncmp(s, "_GLOBAL__sub_I_", 15);
}

/* the names of `from` left when no more of `made` are dynamic initializers' than of `expected` */
common::vector<char *> compared_names(const common::vector<char *> &from,
                                      const common::vector<char *> &made,
                                      const common::vector<char *> &expected)
{
    int more = 0;
    for (int i = 0; i < std::ssize(made); i++)
        more += dynamic_initializer_symbol(made[i]);
    for (int i = 0; i < std::ssize(expected); i++)
        more -= dynamic_initializer_symbol(expected[i]);
    common::vector<char *> names;
    for (int i = 0; i < std::ssize(from); i++)
        if (more > 0 || !dynamic_initializer_symbol(from[i]))
            names.push_back(from[i]);
    return names;
}

bool in_list(const common::vector<char *> &names, const char *s)
{
    for (int i = 0; i < std::ssize(names); i++)
        if (!strcmp(names[i], s))
            return true;
    return false;
}

int compare_names_text(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

/* The lowering: v++ -c -O0 on a file clang compiles without an error defines exactly the symbols clang -O0's object
   defines (clang-symbols.tsv, the same recorded run as the symbols check).  A run lowering has no rule for (an error)
   is not a failure: what is missing is the front end's list (cxx-unsupported). */
void lowering_check(const SemaRun &r, int index, const char *dir,
                    const char *name, const char *options,
                    common::vector<char *> *failed)
{
    char *object = text_format("%s/lower-%d.o", sema.scratch, index);
    common::vector<char *> args;
    for (const char *a : std::array<const char *, 8>{
             "-x", "c++", "-nostdinc", "--target=aarch64-unknown-linux-gnu",
             "-c", "-O0", "-o", object})
        args.push_back(text_dup(a));
    char *rest = text_dup(options);
    for (char *w = nullptr; (w = strsep(&rest, " "));)
        if (*w)
            args.push_back(w);
    args.push_back(text_dup(name));
    char *err = nullptr;
    int status =
        compile_capture(dir, args.data(), static_cast<int>(args.size()), &err);
    if (status == 1)
        return;
    if (status != 0) {
        failure_add(failed, r, "lower",
                    text_format("v++ -c: status %d", status));
        return;
    }
    char *text = object_defined_names(object);
    unlink(object);
    if (!text)
        return;
    common::vector<char *> made, expected;
    bool coroutines = false;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (line[0] != '$' && strncmp(line, ".L", 2) && !in_list(made, line))
            made.push_back(line);
        line = next;
    }
    for (int i = 0; i < std::ssize(r.symbols); i++) {
        const char *s = r.symbols[i];
        if (s[0] == '$' || !strncmp(s, ".L", 2))
            continue;
        if (coroutine_part(s)) {
            coroutines = true;
            continue;
        }
        expected.push_back(text_dup(s));
    }
    common::vector<char *> all_made = made;
    common::vector<char *> all_expected = expected;
    made = compared_names(all_made, all_made, all_expected);
    expected = compared_names(all_expected, all_made, all_expected);
    /* a landing pad's symbols are no difference of what lowering does */
    common::vector<char *> without_handling;
    for (int i = 0; i < std::ssize(expected); i++)
        if (!exception_handling_symbol(expected[i]))
            without_handling.push_back(expected[i]);
    bool same = std::ssize(made) == std::ssize(expected);
    for (int i = 0; same && i < std::ssize(made); i++)
        same = in_list(expected, made[i]);
    if (same)
        return;
    bool same_without = std::ssize(made) == std::ssize(without_handling);
    for (int i = 0; same_without && i < std::ssize(made); i++)
        same_without = in_list(without_handling, made[i]);
    if (same_without)
        return;
    common::vector<char *> kept;
    for (char *s : expected)
        if (in_list(made, s) || !exception_handling_symbol(s))
            kept.push_back(s);
    common::vector<char *> extra, missing;
    /* (clang splits a coroutine by a pass that drops code not reached, -O0 or not: what only it calls of the
       Promise or promise_type) */
    for (char *s : made)
        if (!in_list(kept, s) &&
            !(coroutines &&
              (strstr(s, "romise") || exception_handling_symbol(s))))
            extra.push_back(s);
    for (char *s : kept)
        if (!in_list(made, s))
            missing.push_back(s);
    if (extra.empty() && missing.empty())
        return;
    sort_texts(extra, compare_names_text);
    sort_texts(missing, compare_names_text);
    failure_add(failed, r, "lower",
                text_format("v++ -c defines %s clang -O0 does not, not %s",
                            names_list(extra), names_list(missing)));
}

char *judge_sema(void *, const Instance &instance)
{
    int index = instance.index;
    const SemaRun &r = sema.runs[index];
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
    common::vector<char *> args;
    for (const char *a : std::array<const char *, 7>{
             "-x", "c++", "-fsyntax-only", "-nostdinc",
             "--target=aarch64-unknown-linux-gnu",
             "-fcxx-dump=analysis,check-tree,declaration-claims,type-claims,"
             "lookup-claims,layout-claims,symbols",
             "-fcxx-dump-sections"})
        args.push_back(text_dup(a));
    char *opts = replace_text(r.opts, "@RESOURCE@", sema.resource);
    char *rest = opts;
    for (char *w = nullptr; (w = strsep(&rest, " "));)
        if (*w)
            args.push_back(w);
    args.push_back(text_dup(name));
    char *err = nullptr, *out = nullptr;
    int status = compile_capture(dir, args.data(),
                                 static_cast<int>(args.size()), &err, &out);
    if (status != 0 && strstr(err, "invalid value '") && strstr(err, "-std="))
        return nullptr; /* an edition vcc does not have */
    Slot *tally = nullptr;
    if (sema.by_std) {
        tally = &sema.slots[index];
        tally->ran = true;
        tally->executed++;
    }
    common::vector<char *> failed;
    if (status != 0 && status != 1) {
        failure_add(&failed, r, "crash", text_format("status %d", status));
        out = text_dup("");
    }
    char *analysis = section_of(out, "analysis");
    char *tree = section_of(out, "check-tree");
    char *all = text_format("%s%s", analysis, tree);
    common::vector<int> rejected, accepted, clang_error_lines,
        clang_all_error_lines, unanalysed;
    for (int i = 0; i < std::ssize(r.errors); i++)
        if (!has(r.instantiation, r.errors[i]))
            clang_all_error_lines.push_back(r.errors[i]);
    for (int i = 0; i < std::ssize(r.syntax); i++)
        clang_all_error_lines.push_back(r.syntax[i]);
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
        bool declaration_rejected = false;
        if (strcmp(result.data(), "well-formed"))
            for (int l = first; l <= last; l++)
                unanalysed.push_back(l);
        for (int l = first; l <= last; l++) {
            if (has(r.syntax, l))
                any_syntax = true;
            if (has(r.errors, l))
                clang_rejects = true;
            if (has(r.errors, l) || has(r.syntax, l))
                declaration_rejected = true;
            char *needle = text_format("%s:%d", r.rel, l);
            for (int k = 0; k < std::ssize(sema.differences); k++)
                if (!strcmp(sema.differences[k], needle))
                    known_difference = true;
            free(needle);
        }
        /* every line of a declaration clang has an error in */
        for (int l = first; declaration_rejected && l <= last; l++)
            if (!has(clang_error_lines, l))
                clang_error_lines.push_back(l);
        if (r.fatal && first > r.fatal)
            continue;
        if (r.crash && last >= r.crash)
            continue;
        if (!strcmp(result.data(), "not-parsed") || any_syntax) {
            if (tally)
                tally->not_parsed++;
            continue;
        }
        if (!strcmp(result.data(), "unsupported")) {
            if (tally)
                tally->unsupported++;
            continue;
        }
        /* the use of a specialization whose instantiation failed: judged
           by the error inside it, unless clang rejects the use itself */
        if (!strcmp(result.data(), "inst-failed")) {
            if (!clang_rejects)
                continue;
            snprintf(result.data(), result.size(), "ill-formed");
        }
        bool ill = !strcmp(result.data(), "ill-formed");
        if (tally) {
            if (ill == clang_rejects)
                tally->agree++;
            else if (ill)
                tally->we_reject++;
            else
                tally->we_accept++;
        }
        if (ill == clang_rejects)
            continue;
        if (ill) {
            if (!known_difference)
                rejected.push_back(first);
        } else
            accepted.push_back(first);
    }
    if (!r.crash && r.refs_known) {
        size_t length = 0;
        char *source = file_text(path, &length);
        if (source)
            lookup_check(r, name, source, section_of(out, "lookup-claims"),
                         clang_all_error_lines, unanalysed, &failed);
    }
    if (!r.crash && r.symbols_known)
        lowering_check(r, index, dir, name,
                       replace_text(r.opts, "@RESOURCE@", sema.resource),
                       &failed);
    if (!r.crash && r.symbols_known) {
        char *said = section_of(out, "symbols");
        if (*said)
            symbols_check(r, said, &failed);
    }
    if (!r.crash && r.layout_known)
        layout_check(r, name, section_of(out, "layout-claims"),
                     clang_error_lines, &failed);
    if (!r.crash) {
        common::vector<ClaimFailure> broken;
        ClaimCounts counts;
        claims_check(r.rel, r.opts, name, section_of(out, "declaration-claims"),
                     section_of(out, "type-claims"), clang_all_error_lines,
                     &broken, &counts);
        for (int i = 0; i < std::ssize(broken); i++)
            failure_add(&failed, r, broken[i].kind, broken[i].text);
    }
    if (!rejected.empty())
        failure_add(&failed, r, "verdict",
                    text_format("ill-formed for us, accepted by clang: line %d "
                                "(%d declarations)",
                                rejected[0],
                                static_cast<int>(rejected.size())));
    /* the failures against clang-failures.txt, kinds verdict, tree and crash */
    char *problems = nullptr;
    char *prefix = text_format(
        "%s %s", r.rel, replace_text(r.opts, "@RESOURCE@", canonical_resource));
    for (int i = 0; i < std::ssize(failed); i++) {
        bool listed = false;
        for (int k = 0; k < std::ssize(sema.failures); k++)
            if (!strcmp(sema.failures[k], failed[i]))
                listed = true;
        if (!listed) {
            char *piece = text_format("NEW %s", failed[i]);
            if (problems)
                problems = text_format("%s; %s", problems, piece);
            else
                problems = piece;
        }
    }
    for (int k = 0; k < std::ssize(sema.failures); k++) {
        const char *line = sema.failures[k];
        const char *space = strchr(line, ' ');
        if (!space || strncmp(space + 1, prefix, strlen(prefix)) ||
            space[1 + strlen(prefix)] != ':')
            continue;
        bool now = false;
        for (int i = 0; i < std::ssize(failed); i++)
            if (!strcmp(failed[i], line))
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
    common::vector<char *> now_accepted;
    for (int i = 0; i < std::ssize(accepted); i++)
        now_accepted.push_back(text_format(
            "%s:%d %s", r.rel, accepted[i],
            replace_text(r.opts, "@RESOURCE@", canonical_resource)));
    if (sema.bless) {
        Slot &slot = sema.slots[index];
        for (int i = 0; i < std::ssize(failed); i++)
            slot.failed.push_back(failed[i]);
        for (int i = 0; i < std::ssize(now_accepted); i++)
            slot.accepted.push_back(now_accepted[i]);
        return nullptr;
    }
    common::vector<char *> listed_accepted;
    for (int k = 0; k < std::ssize(sema.accepted); k++) {
        const char *line = sema.accepted[k];
        /* TEST:LINE OPTS: the test path has no ':' */
        const char *colon = strchr(line, ':');
        const char *space = strchr(line, ' ');
        if (!colon || !space || colon > space)
            continue;
        auto rel_length = static_cast<size_t>(colon - line);
        if (rel_length != strlen(r.rel) || strncmp(line, r.rel, rel_length))
            continue;
        if (strcmp(space + 1,
                   replace_text(r.opts, "@RESOURCE@", canonical_resource)))
            continue;
        listed_accepted.push_back(const_cast<char *>(line));
    }
    sort_texts(now_accepted, compare_text);
    sort_texts(listed_accepted, compare_text);
    int a = 0, b = 0;
    while (a < std::ssize(now_accepted) || b < std::ssize(listed_accepted)) {
        int order = 0;
        if (a >= std::ssize(now_accepted))
            order = 1;
        else if (b >= std::ssize(listed_accepted))
            order = -1;
        else
            order = strcmp(now_accepted[a], listed_accepted[b]);
        char *piece = nullptr;
        if (order < 0)
            piece = text_format("NEW ACCEPT %s", now_accepted[a++]);
        else if (order > 0) {
            /* a stale line of a run where clang crashed is not stale: it stopped before the place */
            if (!r.crash)
                piece = text_format("STALE ACCEPT %s", listed_accepted[b]);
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

/* the run's -std, gnu++ as c++ and an old name as its edition's ("default" without one) */
char *std_mode(const char *opts)
{
    /* (the last one wins: the driver applies them in order) */
    const char *p = strstr(opts, "-std=");
    while (p) {
        const char *later = strstr(p + 5, "-std=");
        if (!later)
            break;
        p = later;
    }
    if (!p)
        return text_dup("default");
    p += 5;
    size_t n = strcspn(p, " ");
    char *mode = text_format("%.*s", static_cast<int>(n), p);
    if (starts_with(mode, "gnu++"))
        mode = text_format("c++%s", mode + 5);
    static const std::array<std::array<const char *, 2>, 6> old_names = {
        {{"c++0x", "c++11"},
         {"c++1y", "c++14"},
         {"c++1z", "c++17"},
         {"c++2a", "c++20"},
         {"c++2b", "c++23"},
         {"c++2c", "c++26"}}};
    for (const auto &[old, edition] : old_names)
        if (!strcmp(mode, old))
            return text_dup(edition);
    return mode;
}

/* the order of the table: c++98 and c++03 before c++11, then by year, others last */
int mode_rank(const char *mode)
{
    if (!starts_with(mode, "c++"))
        return 1000;
    int year = atoi(mode + 3);
    if (year >= 90)
        return year - 100;
    return year;
}

/* --by-std: one row per language mode, a test run in several modes counted in each */
void by_std_print()
{
    common::vector<char *> modes;
    common::vector<Slot> totals;
    common::vector<int> runs;
    for (int i = 0; i < std::ssize(sema.runs); i++) {
        const Slot &s = sema.slots[i];
        if (!s.ran)
            continue;
        char *mode = std_mode(sema.runs[i].opts);
        int k = 0;
        while (k < std::ssize(modes) && strcmp(modes[k], mode))
            k++;
        if (k == std::ssize(modes)) {
            modes.push_back(mode);
            totals.emplace_back();
            runs.push_back(0);
        }
        Slot &t = totals[k];
        runs[k] += s.executed;
        t.agree += s.agree;
        t.unsupported += s.unsupported;
        t.we_reject += s.we_reject;
        t.we_accept += s.we_accept;
        t.not_parsed += s.not_parsed;
    }
    printf("| -std | runs | agree | unsupported | we reject | we accept | not "
           "parsed |\n|---|--:|--:|--:|--:|--:|--:|\n");
    Slot all;
    int all_runs = 0;
    for (int printed = 0; printed < std::ssize(modes); printed++) {
        int k = -1; /* the smallest mode not printed yet */
        for (int j = 0; j < std::ssize(modes); j++)
            if (runs[j] >= 0 &&
                (k < 0 || mode_rank(modes[j]) < mode_rank(modes[k])))
                k = j;
        const Slot &t = totals[k];
        printf("| %s | %d | %d | %d | %d | %d | %d |\n", modes[k], runs[k],
               t.agree, t.unsupported, t.we_reject, t.we_accept, t.not_parsed);
        all_runs += runs[k];
        runs[k] = -1;
        all.agree += t.agree;
        all.unsupported += t.unsupported;
        all.we_reject += t.we_reject;
        all.we_accept += t.we_accept;
        all.not_parsed += t.not_parsed;
    }
    printf("| total | %d | %d | %d | %d | %d | %d |\n", all_runs, all.agree,
           all.unsupported, all.we_reject, all.we_accept, all.not_parsed);
}

/* rewrite clang-failures.txt (every kind) and
   clang-accepted.txt from what the runs produced */
void lists_bless(const char *base)
{
    common::vector<char *> failures, accepted;
    char *failures_path = text_format("%s/clang-failures.txt", base);
    size_t length = 0;
    char *old = file_text(failures_path, &length);
    char *header = text_dup("");
    for (char *line = old; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line == '#')
            header = text_format("%s%s\n", header, line);
        else if (*line) {
            const char *space = strchr(line, ' ');
            char *kind =
                text_format("%.*s", static_cast<int>(space - line), line);
            char *needle = text_format(" %s ", kind);
            if (!strstr(" verdict tree crash layout symbols lookup claims "
                        "types lower ",
                        needle))
                failures.push_back(line);
        }
        line = next;
    }
    for (int i = 0; i < std::ssize(sema.slots); i++) {
        for (int k = 0; k < std::ssize(sema.slots[i].failed); k++)
            if (!starts_with(sema.slots[i].failed[k], "unrecorded "))
                failures.push_back(sema.slots[i].failed[k]);
        for (int k = 0; k < std::ssize(sema.slots[i].accepted); k++)
            accepted.push_back(sema.slots[i].accepted[k]);
    }
    sort_texts(failures, compare_text);
    sort_texts(accepted, compare_text);
    char *accepted_path = text_format("%s/clang-accepted.txt", base);
    size_t accepted_length = 0;
    char *accepted_old = file_text(accepted_path, &accepted_length);
    char *accepted_header = text_dup("");
    for (char *line = accepted_old; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line == '#')
            accepted_header = text_format("%s%s\n", accepted_header, line);
        line = next;
    }
    FILE *f = fopen(failures_path, "w");
    if (!f)
        return;
    fputs(header, f);
    for (int i = 0; i < std::ssize(failures); i++)
        if (i == 0 || strcmp(failures[i], failures[i - 1]))
            fprintf(f, "%s\n", failures[i]);
    fclose(f);
    f = fopen(accepted_path, "w");
    if (!f)
        return;
    fputs(accepted_header, f);
    for (int i = 0; i < std::ssize(accepted); i++)
        fprintf(f, "%s\n", accepted[i]);
    fclose(f);
    fprintf(stderr, "cxx-sema: (up to) %d failures and %d accepts written\n",
            static_cast<int>(failures.size()),
            static_cast<int>(accepted.size()));
}

int run_sema(const Host &h, const Options &o)
{
    sema.root = text_dup(h.source_root);
    sema.tests =
        text_format("%s/work/testsuites/llvm/clang/test", h.source_root);
    struct stat st = {};
    if (stat(sema.tests, &st)) {
        fprintf(stderr, "no %s: src/scripts/fetch-testsuites.sh llvm\n",
                sema.tests);
        return 1;
    }
    sema.scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        sema.scratch = text_dup(o.out_directory);
    sema.scratch = text_format("%s/cxx-sema", sema.scratch);
    if (!port::tree_make(sema.scratch))
        return 1;
    /* (the jobs run in their test's directory) */
    char *absolute = realpath(sema.scratch, nullptr);
    if (!absolute)
        return 1;
    sema.scratch = absolute;
    sema.resource = clang_resource_find();
    if (!sema.resource) {
        fprintf(stderr, "no clang resource include directory (LLVM=DIR: "
                        "DIR/lib/clang/N/include)\n");
        return 1;
    }
    char *base = text_format("%s/src/test/cxx/sema", h.source_root);
    char *oracle = text_format("%s/clang-oracle.tsv", base);
    char *layout_file = text_format("%s/clang-layouts.tsv", base);
    if (!oracle_read(oracle) || !layouts_read(layout_file) ||
        !claims_load(base) ||
        !references_read(text_format("%s/clang-references.tsv", base)) ||
        !symbols_read(text_format("%s/clang-symbols.tsv", base))) {
        fprintf(stderr, "cannot read %s or %s\n", oracle, layout_file);
        return 1;
    }
    lines_read(text_format("%s/clang-failures.txt", base), &sema.failures,
               " verdict tree crash layout symbols lookup claims types lower ");
    lines_read(text_format("%s/clang-accepted.txt", base), &sema.accepted,
               nullptr);
    common::vector<char *> diff_lines;
    lines_read(text_format("%s/known-differences.txt", base), &diff_lines,
               nullptr);
    for (int i = 0; i < std::ssize(diff_lines); i++) {
        char *space = strchr(diff_lines[i], ' ');
        if (space) {
            *space = 0;
            sema.differences.push_back(diff_lines[i]);
        }
    }
    Collector collector;
    for (int i = 0; i < std::ssize(sema.runs); i++)
        collector.test(
            text_format("%s %s", sema.runs[i].rel, sema.runs[i].opts));
    sema.bless = o.bless;
    sema.by_std = o.by_std;
    if (o.bless || o.by_std) {
        for (int i = 0; i < std::ssize(sema.runs); i++)
            sema.slots.emplace_back();
    }
    /* the slots are read here: a child process's would be lost with it */
    bool isolated = !o.bless && !o.by_std;
    int status =
        collector_run("cxx-sema", collector, judge_sema, nullptr, o, isolated);
    if (o.bless)
        lists_bless(base);
    if (o.by_std)
        by_std_print();
    return status;
}

Suite sema_suite = {.name = "cxx-sema",
                    .covers =
                        "src/frontend/cplusplus src/frontend/cplusplus/parser "
                        "src/frontend/cplusplus/sema src/test/cxx/sema",
                    .about = "the C++ analysis's verdicts against clang's, on "
                             "clang's C++ tests (recorded answers)",
                    .run = run_sema};
SuiteRegistration sema_registration(&sema_suite);

} // namespace

} // namespace vtest_suite
