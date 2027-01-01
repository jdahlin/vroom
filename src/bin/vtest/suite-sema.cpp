/*
 * The sema suite: the C++ analysis (doc/PLAN-sema.md) on the C++20 runs of
 * clang's tests: clang/test/CXX, SemaCXX and SemaTemplate (work/testsuites/llvm,
 * src/scripts/fetch-testsuites.sh llvm) and src/test/cxx/sema.  Clang's answers are the recorded
 * src/test/cxx/sema/clang-oracle.tsv (the lines where clang reported an error); no clang runs.  A run
 * is an oracle line whose last -std= is C++20 (c++20, gnu++20, c++2a, gnu++2a;
 * and clang's builtin tests without one, recorded at C++20 in
 * src/test/cxx/sema/clang-builtins.tsv), compiled with `v++ -std=MODE -fsyntax-only`, for
 * arm64 Linux and with clang's resource headers alone where the oracle is (the builtins: for x86-64), and the line's -D and -U options.  Its outcome:
 *
 *   agree      no refusal, and the error lines are clang's
 *   not-yet    sema refused something (has no rule yet): the first refused subclause is named
 *   not-parsed the parser reported errors (the parser's to fix, not sema's): sema checked what
 *              parsed, and its lines are not yet clang's
 *   wrong      no refusal, and the error lines differ from clang's
 *   crash      v++ ended by a signal
 *
 * Every other outcome than "agree" is a failure.  A line may have an error that clang 23 has not
 * when an expected-error of the test's names it (the tests are newer than that clang).  Any other
 * difference is a block comment "% differs why=REASON" on the line: why clang, or the test too, is
 * wrong.  A test that has one is a copy in src/test/cxx/sema/clang, which runs in place of the fetched one.
 * A marker that no run needs fails a run of the whole suite.  The summary counts the outcomes and
 * the subclauses most refused.
 */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "port/tree.h"
#include "sema-inventory.h"
#include "verify-directives.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

char *clang_resource_find_in(const char *llvm)
{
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

} // namespace

char *clang_resource_find()
{
    const char *llvm = getenv("LLVM");
    if (llvm && *llvm)
        return clang_resource_find_in(llvm);
    /* (Debian's, Homebrew's) */
    for (const char *prefix : {"/usr/lib/llvm-23", "/opt/homebrew/opt/llvm@23"})
        if (char *found = clang_resource_find_in(prefix))
            return found;
    return nullptr;
}

namespace
{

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
    char *original = nullptr;   /* ... or what it is a marked copy of */
    char *standard = nullptr;   /* -std=c++20 or -std=gnu++20 */
    char *defines = nullptr;    /* its -D and -U options, space-separated */
    bool arm64 = false;         /* recorded for arm64 Linux */
    common::vector<int> errors; /* clang's error lines */
    common::vector<int>
        syntax; /* ... of those its parser reports: an error of ours there is right */
    common::vector<int> excused; /* the marked lines it needed */
    int fatal = 0; /* the line of clang's fatal error, which ends its run */
    int crash = 0; /* the line clang crashed at: it judged none from there on */
    Outcome outcome = Outcome::NotYet;
    char *detail = nullptr; /* not-yet: the subclause; wrong: the lines */
    InventoryUnit unit;     /* every refusal, a header's too */
};

struct SemaSuite {
    char *tests = nullptr;     /* clang/test */
    char *root = nullptr;      /* the checkout */
    char *resource = nullptr;  /* clang's include directory */
    char *multiarch = nullptr; /* the host's C library headers for its CPU */
    bool other_linux_host = false; /* a Linux host that is not x86-64 */
    common::vector<Run> runs;
    common::vector<char *> dropped; /* "test: why" */
};

SemaSuite suite;

/* LINE of the test's source carries a "differs why=" marker (line 0, an error in no line of the
   test's: the first line does) */
bool marked(const char *source, int line)
{
    if (!line)
        line = 1;
    const char *at = source;
    for (int i = 1; at && i < line; i++) {
        at = strchr(at, '\n');
        if (at)
            at++;
    }
    if (!at)
        return false;
    const char *marker = strstr(at, "/*% differs why=");
    return marker && marker < at + strcspn(at, "\n");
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
    /* (the other runs are recorded for x86-64 Linux) */
    const bool foreign = suite.other_linux_host && !r.arm64;
    if (foreign)
        args.push_back(text_dup("--target=x86_64-linux-gnu"));
    if (r.arm64) {
        args.push_back(text_dup("--target=aarch64-linux-gnu"));
        /* (recorded without a C library: an arm64 host has one) */
        args.push_back(text_dup("-nostdinc"));
    }
    if (r.arm64 || foreign) {
        if (suite.resource) {
            args.push_back(text_dup("-isystem"));
            args.push_back(suite.resource);
        }
        /* (what the tests include of the C library says the same for both) */
        if (foreign)
            for (char *directory :
                 {suite.multiarch, text_dup("/usr/include")}) {
                args.push_back(text_dup("-isystem"));
                args.push_back(directory);
            }
    }
    return args;
}

/* the test's directory, clang's own of a copy: its options and its #include directives name
   ./Inputs and the like */
char *run_directory(const Run &r)
{
    char *directory = text_dup(r.original);
    *strrchr(directory, '/') = 0;
    return directory;
}

/* what is left of the conditional directives of the test's SOURCE in this run */
char *conditions_preprocessed(const Run &r, const char *source)
{
    const char *text = conditional_text(source);
    std::array<char, 4096> path = {};
    int fd = port::file_temporary("conditions", path.data(), path.size());
    (void)port::file_write_all(fd, text, strlen(text));
    /* (macOS's /dev/fd/N shares this descriptor's offset, Linux's opens at 0) */
    port::file_seek(fd, 0, SEEK_SET);
    common::vector<char *> args = run_options(r);
    char *directory = run_directory(r);
    for (const char *option : {"-E", "-P", "-iquote"})
        args.push_back(text_dup(option));
    args.push_back(directory);
    args.push_back(path.data());
    char *diagnostics = nullptr;
    char *out = nullptr;
    compile_capture(directory, args.data(), static_cast<int>(args.size()),
                    &diagnostics, &out);
    port::file_temporary_close(fd, path.data());
    free(diagnostics);
    return out;
}

/* a difference from clang 23's verdict on the line that is not an error: the test's copy here has a
   marker on it, with the reason; or the test says that it may have an error ("0+"), or, of an error
   of OURS that clang has not, that it has one */
bool excused(Run &r, int line, bool ours)
{
    char *source = file_text(r.path, nullptr);
    if (!source)
        return false;
    if (marked(source, line)) {
        /* (line 0's marker is on the first) */
        r.excused.push_back(line + (line == 0));
        free(source);
        return true;
    }
    VerifyLines lines;
    verify_lines_read(source, r.standard, r.defines,
                      conditions_preprocessed(r, source), &lines);
    free(source);
    const LineExpectation said = lines.at(line);
    return said == LineExpectation::Any ||
           (ours && said == LineExpectation::Some);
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

/* the file analysed, `templates` the option that says whether a template that
   is not instantiated is */
int analyse(const Run &r, const char *templates, char *directory,
            char **diagnostics)
{
    common::vector<char *> args = run_options(r);
    for (const char *option :
         {"-fsyntax-only", "-fcxx-analysis-notes", "-fno-color-diagnostics",
          "-fno-caret-diagnostics", "-ferror-limit=0", templates})
        args.push_back(text_dup(option));
    if (strcmp(r.path, r.original)) {
        args.push_back(text_dup("-iquote"));
        args.push_back(directory);
    }
    args.push_back(r.path);
    return compile_capture(directory, args.data(),
                           static_cast<int>(args.size()), diagnostics, nullptr);
}

/* a file sema agrees with clang on, as it is compiled by default: one with
   no error has none either, a body analysed when it is instantiated making
   none of its own (of a file's errors those of templates nothing
   instantiates may be missing) */
void run_by_default(Run &r, char *directory)
{
    char *diagnostics = nullptr;
    int status = analyse(r, "-fno-check-uninstantiated-templates", directory,
                         &diagnostics);
    UnitStatus found = unit_status(status, diagnostics, false);
    if (found == UnitStatus::Internal) {
        r.outcome = Outcome::Crash;
        r.detail = text_format("status %d without "
                               "-fcheck-uninstantiated-templates",
                               status);
    } else if (r.unit.status == UnitStatus::Analysed &&
               found != UnitStatus::Analysed) {
        r.outcome = Outcome::Wrong;
        r.detail = text_dup("refused without -fcheck-uninstantiated-templates");
    }
}

void run_one(Run &r)
{
    char *directory = run_directory(r);
    char *diagnostics = nullptr;
    /* (clang's verdicts are of every template's definition) */
    int status =
        analyse(r, "-fcheck-uninstantiated-templates", directory, &diagnostics);
    r.unit.name = r.name;
    r.unit.program = r.name;
    refusals_read(diagnostics, directory, suite.root, &r.unit.refusals);
    r.unit.status = unit_status(status, diagnostics, !r.unit.refusals.empty());
    if (r.unit.status == UnitStatus::Internal) {
        r.outcome = Outcome::Crash;
        r.detail = text_format("status %d", status);
        return;
    }
    /* a refusal anywhere (a header's too) decides: sema has no rule yet;
       those in the test's file are tallied */
    const char *name = strrchr(r.path, '/') + 1;
    size_t name_length = strlen(name);
    if (!r.unit.refusals.empty()) {
        r.outcome = Outcome::NotYet;
        r.detail = r.unit.refusals[0].subclause;
        return;
    }
    /* sema did not run: the parser's or the preprocessor's errors */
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
        bool clangs = contains(r.errors, number);
        if (!clangs && contains(r.syntax, number))
            continue;
        if (clangs || !excused(r, number, true))
            counted++;
    }
    bool same = true;
    for (int i = 0; i < std::ssize(r.errors); i++) {
        bool ours = contains(lines, r.errors[i]);
        /* (clang's own mistake, which sema need not make) */
        if (!ours && excused(r, r.errors[i], false))
            counted++;
        else
            same = same && ours;
    }
    same = same && counted == std::ssize(r.errors);
    if (same) {
        r.outcome = Outcome::Agree;
        run_by_default(r, directory);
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

char *judge_run(void *, const Instance &instance)
{
    Run &r = suite.runs[instance.index];
    run_one(r);
    const char *outcome = outcome_names[static_cast<size_t>(r.outcome)];
    if (r.outcome == Outcome::Agree)
        return nullptr;
    if (!r.detail)
        return text_dup(outcome);
    return text_format("%s: %s", outcome, r.detail);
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
    printf("sema: %s:", heading);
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
    printf("sema: %d C++20 runs (clang/test/CXX, SemaCXX, SemaTemplate, "
           "src/test/cxx/sema): %d agree, %d not yet, %d not parsed, %d wrong, "
           "%d crash; %d refusals in the tests' files\n",
           static_cast<int>(suite.runs.size()), counts[0], counts[1], counts[2],
           counts[3], counts[4], refusals);
    tally_print("runs by first refusal", first, first_counts);
    tally_print("refusals by subclause", every, every_counts);
}

/* the marked lines that no run needed, printed; how many */
int stale_differences()
{
    int stale = 0;
    for (int i = 0; i < std::ssize(suite.runs); i++) {
        const Run &first = suite.runs[i];
        /* (a test's runs follow each other) */
        if (i && !strcmp(suite.runs[i - 1].test, first.test))
            continue;
        char *source = file_text(first.path, nullptr);
        int line = 0;
        for (const char *at = source; at; at = strchr(at, '\n')) {
            at += line > 0;
            line++;
            if (!marked(at, 1))
                continue;
            bool needed = false;
            for (int k = i; k < std::ssize(suite.runs) &&
                            !strcmp(suite.runs[k].test, first.test);
                 k++)
                needed = needed || contains(suite.runs[k].excused, line);
            if (needed)
                continue;
            printf("FAIL %s:%d: no difference any more: remove the marker\n",
                   first.path, line);
            stale++;
        }
        free(source);
    }
    return stale;
}

/* the C++20 runs of the record at `relative`, taken for arm64 Linux or for x86-64 */
bool record_load(const Host &h, const char *relative, bool arm64)
{
#ifdef __APPLE__
    /* the tests taken for x86-64 Linux whose answers are that system's */
    struct LinuxOnly {
        const char *test;
        const char *why;
    };
    static constexpr std::array<LinuxOnly, 2> linux_only = {
        {{.test = "SemaCXX/builtin-classify-type.cpp",
          .why = "macOS has blocks without -fblocks"},
         {.test = "SemaCXX/builtin-exception-spec.cpp",
          .why = "macOS has no <malloc.h>"}}};
#endif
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
#ifdef __APPLE__
        for (const LinuxOnly &only : linux_only)
            if (standard && !arm64 && !strcmp(only.test, f[0])) {
                suite.dropped.push_back(
                    text_format("%s: %s", only.test, only.why));
                standard = nullptr;
            }
#endif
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
            const char *tests = suite.tests;
            if (!strncmp(f[0], "src/", 4))
                tests = h.source_root;
            r.original = text_format("%s/%s", tests, f[0]);
            r.path = marked_copy(h, "cxx/sema/clang", f[0], r.original);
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
int runs_load(const Host &h)
{
    suite.root = text_dup(h.source_root);
    suite.tests =
        text_format("%s/work/testsuites/llvm/clang/test", h.source_root);
    suite.resource = clang_resource_find();
    suite.other_linux_host =
        !strcmp(h.os, "linux") && strcmp(h.cpu, "x86_64") != 0;
    suite.multiarch = text_format("/usr/include/%s-linux-gnu", h.cpu);
    struct stat st = {};
    if (stat(suite.tests, &st)) {
        fprintf(stderr, "no %s: src/scripts/fetch-testsuites.sh llvm\n",
                suite.tests);
        return exit_nothing_run;
    }
    /* the oracle's C++20 runs, then clang's builtin tests that have none */
    return !record_load(h, "src/test/cxx/sema/clang-oracle.tsv", true) ||
           !record_load(h, "src/test/cxx/sema/clang-builtins.tsv", false);
}

int run_sema(const Host &h, const Options &o)
{
    if (int status = runs_load(h))
        return status;
    Collector collector;
    for (int i = 0; i < std::ssize(suite.runs); i++)
        collector.test(suite.runs[i].name);
    for (char *why : suite.dropped)
        collector.drop(why);
    /* judged in this process: the summary reads every run's outcome */
    int status = collector_run("sema", collector, judge_run, nullptr, o, false);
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
        if (inventory_write(o.inventory, "sema", units, partial))
            return 1;
    }
    return status;
}

Suite sema_suite = {.name = "sema",
                    .covers = "src/frontend/cplusplus/sema "
                              "src/test/cxx/sema",
                    .about = "the analysis on the C++20 runs of clang's C++ "
                             "tests, against clang's recorded error lines",
                    .run = run_sema};
SuiteRegistration sema_registration(&sema_suite);

} // namespace

} // namespace vtest_suite
