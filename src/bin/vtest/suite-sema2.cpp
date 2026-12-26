/*
 * The sema2 suite: the C++ analysis (doc/PLAN-sema2.md) on the C++20 runs of
 * clang's tests: clang/test/CXX, SemaCXX and SemaTemplate (work/testsuites/llvm,
 * src/scripts/fetch-testsuites.sh llvm) and src/test/cxx/sema.  Clang's answers are the recorded
 * src/test/cxx/sema/clang-oracle.tsv (the lines where clang reported an error); no clang runs.  A run
 * is an oracle line whose last -std= is C++20 (c++20, gnu++20, c++2a, gnu++2a;
 * and clang's builtin tests without one, recorded at C++20 in
 * src/test/cxx/sema2/clang-builtins.tsv), compiled with `v++ -std=MODE -fsyntax-only`, for
 * arm64 Linux and with clang's resource headers alone where the oracle is (the builtins: for x86-64), and the line's -D and -U options.  Its outcome:
 *
 *   agree      no refusal, and the error lines are clang's
 *   not-yet    sema2 refused something (has no rule yet): the first refused subclause is recorded
 *   not-parsed the parser reported errors (the parser's to fix, not sema2's): sema2 checked what
 *              parsed, and its lines are not yet clang's
 *   wrong      no refusal, and the error lines differ from clang's: always a failure
 *   crash      v++ ended by a signal: always a failure
 *
 * A line of src/test/cxx/sema/known-differences.txt (a mistake of clang 23's, with the reason) may
 * differ, and one the test marks "0+ {{}}" need not have an error: whatever is said there passes it (a
 * test that the front end does not crash).  A line that no run needs any more fails a run of the
 * whole suite: it goes.  src/test/cxx/sema2/clang-cxx20.tsv is the expectation: a run that agreed there must agree now, and
 * a run that agrees now and did not there asks for `vtest sema2 --bless` in the commit that made
 * the fix.  The summary counts the outcomes and the subclauses most refused: what to write next.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include "sema2-inventory.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* clang's include directory (LLVM=DIR: DIR/lib/clang/N/include), or null */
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

enum class Outcome : uint8_t { Agree, NotYet, NotParsed, Wrong, Crash };

constexpr std::array<const char *, 5> outcome_names = {
    "agree", "not-yet", "not-parsed", "wrong", "crash"};

/* what goes before the `at`th item of a comma-separated list */
const char *separator(int at)
{
    if (at == 0)
        return "";
    return ",";
}

struct Run {
    char *test = nullptr;       /* the oracle's TEST */
    char *name = nullptr;       /* TEST, or TEST#N for its Nth C++20 run */
    char *path = nullptr;       /* the test's file */
    char *standard = nullptr;   /* -std=c++20 or -std=gnu++20 */
    char *defines = nullptr;    /* its -D and -U options, space-separated */
    bool arm64 = false;         /* recorded for arm64 Linux */
    common::vector<int> errors; /* clang's error lines */
    common::vector<int>
        syntax; /* ... of those its parser reports: an error of ours there is right */
    common::vector<int> excused; /* the known differences it needed */
    int fatal = 0; /* the line of clang's fatal error, which ends its run */
    int crash = 0; /* the line clang crashed at: it judged none from there on */
    Outcome outcome = Outcome::NotYet;
    char *detail = nullptr; /* not-yet: the subclause; wrong: the lines */
    InventoryUnit unit;     /* every refusal, a header's too */
};

struct Sema2Suite {
    char *tests = nullptr;    /* clang/test */
    char *root = nullptr;     /* the checkout */
    char *resource = nullptr; /* clang's include directory */
    /* known-differences.txt: a "TEST:LINE" a line, where clang 23 departs
       from the standard or from its own test, and why */
    char *differences = nullptr;
    common::vector<Run> runs;
    char *expectation = nullptr; /* the expectation file's text, "\n" first */
};

Sema2Suite suite;

/* clang's verdict on the line is a documented mistake */
bool differs(const Run &r, int line)
{
    char *entry = text_format("\n%s:%d ", r.test, line);
    return suite.differences && strstr(suite.differences, entry);
}

/* the test takes any answer on the line: its directive is "0+ {{}}", none
   or more diagnostics of any text */
bool any_answer(const Run &r, int line)
{
    char *text = file_text(r.path, nullptr);
    const char *at = text;
    for (int i = 1; at && i < line; i++) {
        at = strchr(at, '\n');
        if (at)
            at++;
    }
    bool any = false;
    if (at) {
        const char *directive = strstr(at, " 0+ {{}}");
        any = directive && directive < at + strcspn(at, "\n");
    }
    free(text);
    return any;
}

/* [N,N,...] -> numbers */
void numbers_read(const char *field, common::vector<int> *out)
{
    for (const char *p = field; *p;) {
        char *end = nullptr;
        long v = strtol(p, &end, 10);
        if (end == p)
            break;
        out->push_back(static_cast<int>(v));
        p = end;
        if (*p == ',')
            p++;
    }
}

bool contains(const common::vector<int> &a, int v)
{
    for (int i = 0; i < std::ssize(a); i++)
        if (a[i] == v)
            return true;
    return false;
}

/* the run's -std= option when its last one is C++20, else null */
char *cxx20(const char *options)
{
    const char *last = nullptr;
    for (const char *p = strstr(options, "-std="); p;
         p = strstr(p + 5, "-std="))
        last = p;
    if (!last)
        return nullptr;
    size_t n = strcspn(last, " ");
    char *mode = text_format("%.*s", static_cast<int>(n), last);
    for (const char *edition : {"-std=c++20", "-std=c++2a"})
        if (!strcmp(mode, edition))
            return text_dup("-std=c++20");
    for (const char *edition : {"-std=gnu++20", "-std=gnu++2a"})
        if (!strcmp(mode, edition))
            return text_dup("-std=gnu++20");
    return nullptr;
}

/* the -D, -U, -I, -isystem, -Wno-, -Werror=,
   -fblocks, -fenable-matrix, -fms- and -pedantic-errors options of a RUN line's options (-I and -isystem with
   their directory as the next word) */
char *defines_of(const char *options)
{
    char *out = text_dup("");
    for (const char *p = options; *p;) {
        while (*p == ' ')
            p++;
        const char *end = strchr(p, ' ');
        if (!end)
            end = p + strlen(p);
        auto n = static_cast<size_t>(end - p);
        bool include = (n == 8 && !memcmp(p, "-isystem", 8)) ||
                       (n == 2 && !memcmp(p, "-I", 2));
        if (include && *end) {
            /* the option and its directory */
            const char *word = end + 1;
            end = strchr(word, ' ');
            if (!end)
                end = word + strlen(word);
            n = static_cast<size_t>(end - p);
        }
        /* -DX, -UX, -IDIR, -isystemDIR, or one with its word */
        bool joined =
            n > 2 && p[0] == '-' && (p[1] == 'D' || p[1] == 'U' || p[1] == 'I');
        joined = joined || (n > 8 && !memcmp(p, "-isystem", 8));
        /* -Wno-X, -Werror=X and -pedantic-errors decide which of clang's
           warnings are errors */
        joined = joined || (n == 16 && !memcmp(p, "-pedantic-errors", 16)) ||
                 (n > 5 && !memcmp(p, "-Wno-", 5)) ||
                 (n > 8 && !memcmp(p, "-Werror=", 8)) ||
                 (n == 8 && !memcmp(p, "-fblocks", 8)) ||
                 (n == 15 && !memcmp(p, "-fenable-matrix", 15)) ||
                 (n > 5 && !memcmp(p, "-fms-", 5));
        if (include || joined)
            out = text_format("%s %.*s", out, static_cast<int>(n), p);
        p = end;
    }
    return out;
}

/* the language and the RUN line's options of a run */
common::vector<char *> run_options(const Run &r)
{
    common::vector<char *> args;
    args.push_back(text_dup("-x"));
    args.push_back(text_dup("c++"));
    args.push_back(r.standard);
    for (char *p = r.defines; *p;) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        char *end = strchr(p, ' ');
        if (end)
            *end = 0;
        args.push_back(text_dup(p));
        if (!end)
            break;
        *end = ' ';
        p = end;
    }
    return args;
}

/* the test's directory: its options name ./Inputs and the like */
char *run_directory(const Run &r)
{
    char *directory = text_dup(r.path);
    *strrchr(directory, '/') = 0;
    return directory;
}

/* whether the line at `line` is another "in instantiation of" note */
static bool next_line_instantiation(const char *line)
{
    const char *end = strchr(line, '\n');
    const char *note = strstr(line, ": note: in instantiation of ");
    const char *evaluation = strstr(line, ": note: in evaluation of ");
    const char *substituting = strstr(line, ": note: while substituting ");
    const char *checking = strstr(line, ": note: while checking ");
    return (note && (!end || note < end)) ||
           (substituting && (!end || substituting < end)) ||
           (checking && (!end || checking < end)) ||
           (evaluation && (!end || evaluation < end));
}

void run_one(Run &r)
{
    common::vector<char *> args = run_options(r);
    for (const char *option :
         {"-fsyntax-only", "-fcxx-analysis-notes", "-fno-color-diagnostics",
          "-fno-caret-diagnostics"})
        args.push_back(text_dup(option));
    if (r.arm64) {
        args.push_back(text_dup("--target=aarch64-linux-gnu"));
        if (suite.resource) {
            args.push_back(text_dup("-isystem"));
            args.push_back(suite.resource);
        }
    }
    args.push_back(r.path);
    char *diagnostics = nullptr;
    char *directory = run_directory(r);
    int status =
        compile_capture(directory, args.data(), static_cast<int>(args.size()),
                        &diagnostics, nullptr);
    r.unit.name = r.name;
    r.unit.program = r.name;
    refusals_read(diagnostics, directory, suite.root, &r.unit.refusals);
    r.unit.status = unit_status(status, diagnostics, !r.unit.refusals.empty());
    if (r.unit.status == UnitStatus::Internal) {
        r.outcome = Outcome::Crash;
        r.detail = text_format("status %d", status);
        return;
    }
    /* a refusal anywhere (a header's too) decides: sema2 has no rule yet;
       those in the test's file are tallied */
    const char *name = strrchr(r.path, '/') + 1;
    size_t name_length = strlen(name);
    if (!r.unit.refusals.empty()) {
        r.outcome = Outcome::NotYet;
        r.detail = r.unit.refusals[0].subclause;
        return;
    }
    /* sema2 did not run: the parser's or the preprocessor's errors */
    bool stopped = strstr(diagnostics, ": fatal error: ");
    if (strstr(diagnostics, "note: not analysed after syntax errors") ||
        (stopped && !r.fatal)) {
        r.outcome = Outcome::NotParsed;
        return;
    }
    /* [.../]NAME:LINE:COL: error: MESSAGE, NAME the test's file; an error
       elsewhere counts as line 0, as clang's in the record.  A note "in
       instantiation of ... requested here" is an error line too: the
       oracle's err= lists an instantiation's point with its error (inst=),
       of notes one after another the last one's, the outermost */
    common::vector<int> lines;
    /* (asked before the lines are cut apart below) */
    bool in_error = strstr(diagnostics, "note: analysed what parsed");
    /* (the record has the errors of the main file alone: one in a copy the
       file includes of itself, which has its name, is left out by the
       include stack printed before the first of them) */
    bool included = false;
    bool in_copy = false;
    /* the last warning's PATH:LINE:COL; the last error is at the same */
    const char *warned = nullptr;
    size_t warned_length = 0;
    bool after_warning = false;
    for (char *line = diagnostics; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        char *error = strstr(line, ": error: ");
        bool of_warning = false;
        if (char *warning = strstr(line, ": warning: ")) {
            warned = line;
            warned_length = static_cast<size_t>(warning - line);
        }
        if (error)
            after_warning =
                warned && warned_length == static_cast<size_t>(error - line) &&
                !memcmp(warned, line, warned_length);
        if (!error)
            if (char *note = strstr(line, ": note: in instantiation of "))
                if (!next || !next_line_instantiation(next + 1)) {
                    error = note;
                    /* (clang prints it with the instantiation's first
                       diagnostic, which may be the warning) */
                    of_warning = after_warning;
                }
        /* (an implicit constructor's exception specification too) */
        if (!error)
            error = strstr(line, ": note: in evaluation of exception ");
        if (!error)
            if (char *note = strstr(line, ": note: while substituting "))
                if (!next || !next_line_instantiation(next + 1))
                    error = note;
        /* (a comparison's operator<=>, whose result it compares) */
        if (!error)
            error = strstr(line, ": note: while rewriting comparison ");
        /* (a constraint's check and a concept's too) */
        if (!error)
            if (char *note = strstr(line, ": note: while checking "))
                if (strstr(note, " requested here") ||
                    strstr(note, " required here") ||
                    strstr(note, " for virtual destructor"))
                    error = note;
        /* (and the use of a defaulted comparison, of its definition's: clang
           prints it with the definition's first diagnostic, which may be a
           warning, whose notes the record has not) */
        if (!error)
            for (const char *how : {": note: in defaulted ",
                                    ": note: in implicit default constructor "})
                if (char *note = strstr(line, how);
                    note && !error && strstr(note, " first required here") &&
                    !after_warning)
                    error = note;
        if (error) {
            *error = 0;
            /* PATH:LINE:COL */
            char *column = strrchr(line, ':');
            int number = 0;
            if (column) {
                *column = 0;
                char *row = strrchr(line, ':');
                if (row) {
                    *row = 0;
                    size_t n = strlen(line);
                    bool ours =
                        n >= name_length &&
                        !strcmp(line + n - name_length, name) &&
                        (n == name_length || line[n - name_length - 1] == '/');
                    if (ours)
                        number = atoi(row + 1);
                    in_copy = ours && (included || in_copy);
                }
            }
            bool judged = !r.crash || number < r.crash;
            /* (a fatal error stops clang there, in a header included at the
               line perhaps: neither goes on to be compared) */
            if (r.fatal && (!number || number > r.fatal))
                judged = false;
            if (of_warning && !contains(r.errors, number))
                judged = false;
            if (!in_copy && judged && !contains(lines, number))
                lines.push_back(number);
        }
        included = !strncmp(line, "In file included from ", 22);
        if (!next)
            break;
        line = next + 1;
    }
    int counted = 0;
    for (int number : lines) {
        if (contains(r.errors, number))
            counted++;
        else if (contains(r.syntax, number))
            continue;
        else if (differs(r, number))
            r.excused.push_back(number);
        else
            counted++;
    }
    bool same = true;
    for (int i = 0; i < std::ssize(r.errors); i++) {
        bool ours = contains(lines, r.errors[i]);
        /* (clang's own mistake, which sema2 need not make) */
        if (!ours && differs(r, r.errors[i])) {
            r.excused.push_back(r.errors[i]);
            counted++;
        } else if (!ours && any_answer(r, r.errors[i])) {
            counted++;
        } else {
            same = same && ours;
        }
    }
    same = same && counted == std::ssize(r.errors);
    if (same) {
        r.outcome = Outcome::Agree;
        return;
    }
    /* after syntax errors the lines are the parser's to fix first */
    if (in_error || stopped) {
        r.outcome = Outcome::NotParsed;
        return;
    }
    r.outcome = Outcome::Wrong;
    char *ours = text_dup("");
    for (int i = 0; i < std::ssize(lines); i++)
        ours = text_format("%s%s%d", ours, separator(i), lines[i]);
    char *clangs = text_dup("");
    for (int i = 0; i < std::ssize(r.errors); i++)
        clangs = text_format("%s%s%d", clangs, separator(i), r.errors[i]);
    r.detail = text_format("errors on lines [%s], clang's [%s]", ours, clangs);
}

/* the run agreed in the expectation */
bool agreed_before(const Run &r)
{
    char *needle = text_format("\n%s\tagree\n", r.name);
    bool found = strstr(suite.expectation, needle) != nullptr;
    free(needle);
    return found;
}

char *judge_run(void *, const Instance &instance)
{
    Run &r = suite.runs[instance.index];
    run_one(r);
    switch (r.outcome) {
    case Outcome::Crash:
        return text_format("crash: %s", r.detail);
    case Outcome::Wrong:
        return text_format("wrong: %s", r.detail);
    case Outcome::NotParsed:
    case Outcome::NotYet:
        if (agreed_before(r))
            return text_format("LOST: agreed, now %s",
                               outcome_names[static_cast<size_t>(r.outcome)]);
        return nullptr;
    case Outcome::Agree:
        if (!agreed_before(r))
            return text_dup("GAINED: agrees now, rerun with --bless");
        return nullptr;
    }
    return nullptr;
}

/* SUBCLAUSE's count in the tally, made 0 when new */
int &tally_of(common::vector<char *> *subclauses, common::vector<int> *counts,
              const char *subclause)
{
    int k = 0;
    while (k < std::ssize(*subclauses) && strcmp((*subclauses)[k], subclause))
        k++;
    if (k == std::ssize(*subclauses)) {
        subclauses->push_back(text_dup(subclause));
        counts->push_back(0);
    }
    return (*counts)[k];
}

/* the tally, most first, at most twenty */
void tally_print(const char *heading, common::vector<char *> &subclauses,
                 common::vector<int> &counts)
{
    for (int a = 1; a < std::ssize(counts); a++)
        for (int b = a; b > 0 && counts[b - 1] < counts[b]; b--) {
            std::swap(counts[b - 1], counts[b]);
            std::swap(subclauses[b - 1], subclauses[b]);
        }
    printf("sema2: %s:", heading);
    for (int k = 0; k < std::ssize(subclauses) && k < 20; k++)
        printf(" [%s] %d", subclauses[k], counts[k]);
    printf("\n");
}

void summary_print()
{
    std::array<int, 5> counts = {};
    common::vector<char *> first, every;
    common::vector<int> first_counts, every_counts;
    int refusals = 0;
    for (int i = 0; i < std::ssize(suite.runs); i++) {
        const Run &r = suite.runs[i];
        counts[static_cast<size_t>(r.outcome)]++;
        if (r.outcome != Outcome::NotYet)
            continue;
        tally_of(&first, &first_counts, r.detail)++;
        const char *name = strrchr(r.path, '/') + 1;
        for (const Refusal &refusal : r.unit.refusals) {
            const char *slash = strrchr(refusal.file, '/');
            const char *base = refusal.file;
            if (slash)
                base = slash + 1;
            if (strcmp(base, name))
                continue;
            tally_of(&every, &every_counts, refusal.subclause)++;
            refusals++;
        }
    }
    printf("sema2: %d C++20 runs (clang/test/CXX, SemaCXX, SemaTemplate, "
           "src/test/cxx/sema): %d agree, %d not yet, %d not parsed, %d wrong, "
           "%d crash; %d refusals in the tests' files\n",
           static_cast<int>(suite.runs.size()), counts[0], counts[1], counts[2],
           counts[3], counts[4], refusals);
    tally_print("runs by first refusal", first, first_counts);
    tally_print("refusals by subclause", every, every_counts);
}

/* the known differences that no run needed, printed; how many */
int stale_differences()
{
    int stale = 0;
    for (const char *row = suite.differences; row; row = strchr(row, '\n')) {
        row++;
        const char *line = row + strcspn(row, " \n");
        while (line > row && *line != ':')
            line--;
        if (line == row)
            continue;
        int number = atoi(line + 1);
        bool needed = false;
        for (const Run &r : suite.runs)
            needed =
                needed || (strlen(r.test) == static_cast<size_t>(line - row) &&
                           !strncmp(r.test, row, strlen(r.test)) &&
                           contains(r.excused, number));
        if (needed)
            continue;
        printf("FAIL known-differences.txt: %.*s:%d is no difference any "
               "more: remove its line\n",
               static_cast<int>(line - row), row, number);
        stale++;
    }
    return stale;
}

/* the C++20 runs of the record at `relative`, taken for arm64 Linux or for x86-64 */
bool record_load(const Host &h, const char *relative, bool arm64)
{
    char *oracle_path = text_format("%s/%s", h.source_root, relative);
    size_t n = 0;
    char *oracle = file_text(oracle_path, &n);
    if (!oracle) {
        fprintf(stderr, "cannot read %s\n", oracle_path);
        return false;
    }
    for (char *line = oracle; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next = 0;
        /* TEST TAB OPTIONS TAB err=LINES|skip=WHY [TAB syn=LINES ...] */
        std::array<char *, 8> f = {};
        size_t k = 0;
        for (char *rest = line; rest && k < f.size();) {
            f[k++] = rest;
            char *tab = strchr(rest, '\t');
            rest = nullptr;
            if (tab) {
                *tab = 0;
                rest = tab + 1;
            }
        }
        char *standard = nullptr;
        if (*line != '#' && k >= 3)
            standard = cxx20(f[1]);
        if (standard && !strncmp(f[2], "err=", 4)) {
            int same_test = 0;
            for (int i = 0; i < std::ssize(suite.runs); i++)
                same_test += !strcmp(suite.runs[i].test, f[0]);
            Run &r = suite.runs.emplace_back();
            r.test = text_dup(f[0]);
            r.name = text_dup(f[0]);
            if (same_test)
                r.name = text_format("%s#%d", f[0], same_test + 1);
            /* src/... is this checkout's, the rest clang's */
            if (!strncmp(f[0], "src/", 4))
                r.path = text_format("%s/%s", h.source_root, f[0]);
            else
                r.path = text_format("%s/%s", suite.tests, f[0]);
            r.standard = standard;
            r.arm64 = arm64;
            r.defines = defines_of(f[1]);
            numbers_read(f[2] + 4, &r.errors);
            if (f[3] && !strncmp(f[3], "syn=", 4))
                numbers_read(f[3] + 4, &r.syntax);
            for (const char *field : f) {
                if (field && !strncmp(field, "crash=", 6))
                    r.crash = atoi(field + 6);
                if (field && !strncmp(field, "fatal=", 6))
                    r.fatal = atoi(field + 6);
            }
        }
        if (!next)
            break;
        line = next + 1;
    }
    return true;
}

/* the oracle's C++20 runs; false when clang's tests are not here */
bool runs_load(const Host &h)
{
    suite.root = text_dup(h.source_root);
    suite.tests =
        text_format("%s/work/testsuites/llvm/clang/test", h.source_root);
    suite.resource = clang_resource_find();
    size_t length = 0;
    if (char *known =
            file_text(text_format("%s/src/test/cxx/sema/known-differences.txt",
                                  h.source_root),
                      &length))
        suite.differences = text_format("\n%s", known);
    struct stat st = {};
    if (stat(suite.tests, &st)) {
        fprintf(stderr, "no %s: src/scripts/fetch-testsuites.sh llvm\n",
                suite.tests);
        return false;
    }
    /* the oracle's C++20 runs, then clang's builtin tests that have none */
    return record_load(h, "src/test/cxx/sema/clang-oracle.tsv", true) &&
           record_load(h, "src/test/cxx/sema2/clang-builtins.tsv", false);
}

int run_sema2(const Host &h, const Options &o)
{
    if (!runs_load(h))
        return 1;
    char *expectation_path =
        text_format("%s/src/test/cxx/sema2/clang-cxx20.tsv", h.source_root);
    size_t n = 0;
    suite.expectation =
        text_format("\n%s", text_or_empty(file_text(expectation_path, &n)));
    Collector collector;
    for (int i = 0; i < std::ssize(suite.runs); i++)
        collector.test(suite.runs[i].name);
    /* judged in this process: the summary reads every run's outcome */
    int status =
        collector_run("sema2", collector, judge_run, nullptr, o, false);
    if (o.list)
        return status;
    /* (a selection's other runs have no outcome to count) */
    bool partial = static_cast<int>(o.filters.size()) || !o.nodes.empty() ||
                   o.markers || o.failed_only || o.replay;
    if (!partial) {
        summary_print();
        if (stale_differences())
            status = 1;
    }
    if (o.inventory) {
        common::vector<const InventoryUnit *> units;
        for (const Run &r : suite.runs)
            units.push_back(&r.unit);
        if (inventory_write(o.inventory, "sema2", units, partial))
            return 1;
    }
    if (!o.bless)
        return status;
    if (partial) {
        fprintf(stderr, "sema2: --bless needs every run\n");
        return 1;
    }
    FILE *out = fopen(expectation_path, "wb");
    if (!out)
        return 1;
    fputs("# RUN\toutcome [subclause]: the C++20 runs of clang/test/CXX; "
          "vtest sema2 --bless\n",
          out);
    for (int i = 0; i < std::ssize(suite.runs); i++) {
        const Run &r = suite.runs[i];
        fprintf(out, "%s\t%s", r.name,
                outcome_names[static_cast<size_t>(r.outcome)]);
        if (r.outcome == Outcome::NotYet)
            fprintf(out, "\t%s", r.detail);
        fputc('\n', out);
    }
    fclose(out);
    return 0;
}

Suite sema2_suite = {.name = "sema2",
                     .covers = "src/frontend/cplusplus/sema2 "
                               "src/test/cxx/sema2",
                     .about = "the analysis on the C++20 runs of clang's C++ "
                              "tests, against clang's recorded error lines",
                     .run = run_sema2};
SuiteRegistration sema2_registration(&sema2_suite);

} // namespace

} // namespace vtest_suite
