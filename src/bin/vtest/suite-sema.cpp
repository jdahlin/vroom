/*
 * The sema suite: the C++ analysis (doc/PLAN-sema.md) on tests that say themselves which lines have an error:
 * clang's (src/test/cxx/sema/clang, from clang/test/CXX, SemaCXX and SemaTemplate; ours to change) and ours
 * (src/test/cxx/sema/gram).  A run is a RUN line in C++20, or the `//% run -std=MODE` of a test of clang's that has
 * none; a test without either is one run in C++20.  It is compiled with `v++ -fsyntax-only` for arm64 Linux (for
 * `//% run`: x86-64) and with clang's resource headers alone, with the line's -D, -U, -I and language options.
 *
 * The lines with an error are those of the expected-error comments, as clang's -verify reads them, and those with a
 * marker in a block comment:
 *
 *   % error [run=N]      an error no comment tells of, or the outermost use of an instantiation that has one
 *   % may error [run=N]  there may be one (after a syntax error)
 *   % xfail bug=#N       v++ differs from the test here: a known bug
 *   % differs why=TEXT   v++ differs from the test here, and is right or is not asked the same
 *
 * `//% xfail bug=#N` on a line of its own is for the whole test.  A marker no run needs fails a run of the whole
 * suite.  `vtest --list-xfails` lists the xfails.  The outcomes:
 *
 *   agree      no refusal, and the error lines are the test's
 *   not-yet    sema refused something (has no rule yet): the first refused subclause is named
 *   not-parsed the parser reported errors, and the lines are not the test's
 *   wrong      no refusal, and the error lines differ from the test's
 *   crash      v++ ended by a signal
 *   xfail      another outcome than agree, and the whole test has an xfail
 *
 * Every outcome but "agree" and "xfail" is a failure.  The summary counts the outcomes and the subclauses most refused.
 */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "common/span.h"
#include "port/tree.h"
#include "sema-inventory.h"
#include "verify-directives.h"
#include <algorithm>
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
    /* (Debian's, Homebrew's) */
    for (const char *prefix : {"/usr/lib/llvm-23", "/opt/homebrew/opt/llvm@23"})
        if (char *found = clang_resource_find_in(prefix))
            return found;
    return nullptr;
}

const char *libcxx_headers()
{
    const char *homebrew = "/opt/homebrew/opt/llvm@23/include/c++/v1";
    if (file_exists(homebrew))
        return homebrew;
    return "/usr/lib/llvm-23/include/c++/v1";
}

namespace
{

enum class Outcome : uint8_t { Agree, NotYet, NotParsed, Wrong, Crash, Known };

constexpr std::array<const char *, 6> outcome_names = {
    "agree", "not-yet", "not-parsed", "wrong", "crash", "xfail"};

/* what goes before the `at`th item of a comma-separated list */
const char *separator(int at)
{
    if (at == 0)
        return "";
    return ",";
}

struct Run {
    char *test = nullptr;         /* its path in the checkout */
    char *name = nullptr;         /* TEST, or TEST#N for its Nth C++20 run */
    char *path = nullptr;         /* the test's file */
    int number = 0;               /* N, from 1 */
    char *standard = nullptr;     /* -std=c++20 or -std=gnu++20 */
    char *defines = nullptr;      /* its -D and -U options, space-separated */
    char *xfail = nullptr;        /* the issue that the whole run fails for */
    bool arm64 = false;           /* recorded for arm64 Linux */
    common::vector<int> errors;   /* the lines the test says have an error */
    common::vector<int> optional; /* ... and may have one */
    common::vector<int> excused;  /* the marked lines it needed */
    Outcome outcome = Outcome::NotYet;
    char *detail = nullptr; /* not-yet: the subclause; wrong: the lines */
    InventoryUnit unit;     /* every refusal, a header's too */
};

struct SemaSuite {
    char *root = nullptr;      /* the checkout */
    char *resource = nullptr;  /* clang's include directory */
    char *multiarch = nullptr; /* the host's C library headers for its CPU */
    bool other_linux_host = false; /* a Linux host that is not x86-64 */
    common::vector<Run> runs;
    common::vector<char *> dropped; /* "test: why" */
};

SemaSuite suite;

/* LINE of the test's source carries a "differs why=" or "xfail bug=" marker (line 0, an error in no line of the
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
    const char *end = at + strcspn(at, "\n");
    for (const char *kind : {"/*% differs why=", "/*% xfail bug=#"})
        if (const char *marker = strstr(at, kind); marker && marker < end)
            return true;
    return false;
}

/* [N,N,...] -> numbers */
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
    char *directory = text_dup(r.path);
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

/* a difference from what the test says of the line, which has a marker with the reason */
bool excused(Run &r, const char *source, int line)
{
    if (!marked(source, line))
        return false;
    /* (line 0's marker is on the first) */
    r.excused.push_back(line + (line == 0));
    return true;
}

/* what the test says of its lines in this run: the expected-error comments, and for what they leave out the marker
   on the line, `% error` or `% may error` in a block comment, with `run=N` for one of its runs alone */
void expectations_read(Run &r, const char *source)
{
    VerifyLines said;
    verify_lines_read(source, r.standard, r.defines,
                      conditions_preprocessed(r, source), &said);
    for (int line : said.some)
        if (!contains(r.errors, line))
            r.errors.push_back(line);
    for (int line : said.any)
        r.optional.push_back(line);
    int line = 1;
    for (const char *at = source; *at; at++) {
        line += *at == '\n';
        if (strncmp(at, "/*% ", 4) != 0)
            continue;
        const char *word = at + 4;
        const bool may = !strncmp(word, "may ", 4);
        if (may)
            word += 4;
        if (strncmp(word, "error", 5) != 0)
            continue;
        word += 5;
        int named = line;
        if (!strncmp(word, " elsewhere", 10)) {
            named = 0;
            word += 10;
        }
        /* (of a file with #line directives) */
        if (!strncmp(word, " line=", 6)) {
            named = atoi(word + 6);
            word += 6 + strspn(word + 6, "0123456789");
        }
        if (!strncmp(word, " run=", 5) && atoi(word + 5) != r.number)
            continue;
        if (may)
            r.optional.push_back(named);
        else if (!contains(r.errors, named))
            r.errors.push_back(named);
    }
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
    char *source = file_text(r.path, nullptr);
    expectations_read(r, source);
    /* sema did not run: the parser's or the preprocessor's errors */
    bool stopped = strstr(diagnostics, ": fatal error: ");
    if (strstr(diagnostics, "note: not analysed after syntax errors")) {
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
        if (!error)
            error = strstr(line, ": fatal error: ");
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
            bool judged = true;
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
    bool same = true;
    /* (every marker that is needed is noted, after a difference too) */
    for (int number : lines)
        if (!contains(r.errors, number) && !contains(r.optional, number) &&
            !excused(r, source, number))
            same = false;
    for (int number : r.errors)
        if (!contains(lines, number) && !excused(r, source, number))
            same = false;
    if (same) {
        r.outcome = Outcome::Agree;
        run_by_default(r, directory);
        return;
    }
    /* after syntax errors the lines are the parser's to fix first */
    r.outcome = Outcome::Wrong;
    if (in_error || stopped)
        r.outcome = Outcome::NotParsed;
    char *ours = text_dup("");
    for (int i = 0; i < std::ssize(lines); i++)
        ours = text_format("%s%s%d", ours, separator(i), lines[i]);
    char *clangs = text_dup("");
    for (int i = 0; i < std::ssize(r.errors); i++)
        clangs = text_format("%s%s%d", clangs, separator(i), r.errors[i]);
    r.detail =
        text_format("errors on lines [%s], the test's [%s]", ours, clangs);
}

char *judge_run(void *, const Instance &instance)
{
    Run &r = suite.runs[instance.index];
    run_one(r);
    const char *outcome = outcome_names[static_cast<size_t>(r.outcome)];
    /* (no xfail covers a crash) */
    if (r.xfail && r.outcome != Outcome::Crash) {
        if (r.outcome == Outcome::Agree)
            return text_format("passes: remove its `//%% xfail` (%s)", r.xfail);
        r.outcome = Outcome::Known;
        return nullptr;
    }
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
    std::array<int, 6> counts = {};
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
           "%d crash, %d xfail; %d refusals in the tests' files\n",
           static_cast<int>(suite.runs.size()), counts[0], counts[1], counts[2],
           counts[3], counts[4], counts[5], refusals);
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

bool name_before(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

/* the files and the directories in DIRECTORY, each sorted */
void names_read(const char *directory, common::vector<char *> *files,
                common::vector<char *> *directories)
{
    port::DirList entries(directory);
    if (!entries)
        return;
    while (const char *name = entries.next()) {
        if (name[0] == '.')
            continue;
        struct stat st = {};
        if (stat(text_format("%s/%s", directory, name), &st))
            continue;
        if (S_ISDIR(st.st_mode))
            directories->push_back(text_dup(name));
        else
            files->push_back(text_dup(name));
    }
    std::sort(files->begin(), files->end(), name_before);
    std::sort(directories->begin(), directories->end(), name_before);
}

/* the issue of a `//% xfail bug=#N` line, a known failure of the whole test; null without one */
char *run_xfail(const char *source)
{
    constexpr const char *marker = "\n//% xfail bug=";
    const char *at = strstr(source, marker);
    if (!at)
        return nullptr;
    at += strlen(marker);
    return text_format("%.*s", static_cast<int>(strcspn(at, " \n")), at);
}

/* the runs of the .cpp files below DIRECTORY, a path in the checkout */
void runs_collect(const Host &h, const char *directory)
{
#ifdef __APPLE__
    /* the tests for x86-64 Linux whose answers are that system's */
    struct LinuxOnly {
        const char *test;
        const char *why;
    };
    static constexpr std::array<LinuxOnly, 2> linux_only = {
        {{.test = "/SemaCXX/builtin-classify-type.cpp",
          .why = "macOS has blocks without -fblocks"},
         {.test = "/SemaCXX/builtin-exception-spec.cpp",
          .why = "macOS has no <malloc.h>"}}};
#endif
    common::vector<char *> files;
    common::vector<char *> directories;
    names_read(text_format("%s/%s", h.source_root, directory), &files,
               &directories);
    for (const char *name : files) {
        const size_t n = strlen(name);
        if (n < 4 || strcmp(name + n - 4, ".cpp") != 0)
            continue;
        char *test = text_format("%s/%s", directory, name);
#ifdef __APPLE__
        const char *dropped = nullptr;
        for (const LinuxOnly &only : linux_only)
            if (strstr(test, only.test))
                dropped = only.why;
        if (dropped) {
            suite.dropped.push_back(text_format("%s: %s", test, dropped));
            continue;
        }
#endif
        char *path = text_format("%s/%s", h.source_root, test);
        char *source = file_text(path, nullptr);
        if (!source)
            continue;
        common::vector<TestRun> declared;
        runs_read(source, &declared);
        for (int i = 0; i < std::ssize(declared); i++) {
            Run &r = suite.runs.emplace_back();
            r.test = test;
            r.name = test;
            if (i)
                r.name = text_format("%s#%d", test, i + 1);
            r.number = i + 1;
            r.path = path;
            r.standard = declared[i].standard;
            r.defines = declared[i].defines;
            r.arm64 = !declared[i].x86;
            r.xfail = run_xfail(source);
        }
        free(source);
    }
    for (const char *name : directories)
        runs_collect(h, text_format("%s/%s", directory, name));
}

void runs_load(const Host &h)
{
    suite.root = text_dup(h.source_root);
    suite.resource = clang_resource_find();
    suite.other_linux_host =
        !strcmp(h.os, "linux") && strcmp(h.cpu, "x86_64") != 0;
    suite.multiarch = text_format("/usr/include/%s-linux-gnu", h.cpu);
    for (const char *directory :
         {"src/test/cxx/sema/clang", "src/test/cxx/sema/gram"})
        runs_collect(h, directory);
}

int run_sema(const Host &h, const Options &o)
{
    runs_load(h);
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
                             "tests, against the error lines the tests name",
                    .run = run_sema};
SuiteRegistration sema_registration(&sema_suite);

} // namespace

} // namespace vtest_suite
