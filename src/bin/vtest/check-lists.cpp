/*
 * vtest --check list-files: no tab separated file, no baseline and no list of known failures in src/, packages/ and
 * doc/ (doc/STYLE.md, "Files").  What is known of a test is in the test, a table is a constexpr array, and a check's
 * findings are fixed before the check is on.
 *
 * vtest --list-xfails [TEXT...] (--check xfails): every expected failure a test declares, `file:line: marker`; with
 * TEXT only the lines that contain one of them: an issue (#2136), a directory, a target (win64).
 */
#include <array>
#include <host/posix.h>
#include "port/fd.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

/* ---- list-files ---- */

/* the name of a file that lists what fails, whatever its format */
bool name_is_of_failures(const char *name)
{
    for (const char *part : {"baseline", "known-fail", "known_fail",
                             "expected-fail", "expected_fail"})
        if (strcasestr(name, part))
            return true;
    for (const char *stem : {"xfail.", "xfails.", "skips.", "skiplist."})
        if (starts_with(name, stem))
            return true;
    return false;
}

/* the list files below DIRECTORY, printed; how many */
int list_files_report(Context &c, const char *directory)
{
    int found = 0;
    port::DirList entries(c.path(directory));
    if (!entries)
        return 0;
    while (const char *name = entries.next()) {
        if (name[0] == '.')
            continue;
        char *relative = vtest_suite::text_format("%s/%s", directory, name);
        struct stat st = {};
        if (lstat(c.path(relative), &st) == 0 && S_ISDIR(st.st_mode)) {
            /* (this check's own fixture) */
            if (strcmp(relative, "src/test/check/list-files") != 0)
                found += list_files_report(c, relative);
        } else if (ends_with(name, ".tsv")) {
            c.print("%s: no .tsv file: put a test's data in the test, a table "
                    "in a constexpr array",
                    relative);
            found++;
        } else if (name_is_of_failures(name)) {
            c.print("%s: no baseline and no list of known failures: fix what "
                    "it lists, or mark the test itself (//%% xfail)",
                    relative);
            found++;
        }
    }
    return found;
}

int run_list_files(Context &c)
{
    int found = 0;
    for (const char *directory : {"src", "packages", "doc"})
        found += list_files_report(c, directory);
    return verdict(found > 0);
}

/* ---- xfails ---- */

/* inputs of vtest's own tests, whose markers are not failures of ours */
constexpr std::array<const char *, 2> not_tests = {"src/test/check/",
                                                   "src/test/directives/"};

/* the line declares an expected failure: `//% xfail ...`, or `SUITE-xfail:` and `SUITE-xfail-TARGET:` in a comment */
bool xfail_declared(const char *line, const char *end)
{
    /* (after the code of a line, in the sema suite's tests) */
    for (const char *p = line; p < end; p++)
        if (starts_with(p, "/*% xfail "))
            return true;
    line = skip_space(line, end);
    if (end - line < 3 || line[0] != '/')
        return false;
    bool directive = starts_with(line, "//%");
    const char *word = skip_space(line + 2 + directive, end);
    if (directive)
        return starts_with(word, "xfail ");
    const char *last = word;
    while (last < end && (is_word(*last) || *last == '-'))
        last++;
    if (last == end || *last != ':')
        return false;
    for (const char *p = word; p < last; p++)
        if (starts_with(p, "-xfail") && (p[6] == ':' || p[6] == '-'))
            return true;
    return false;
}

bool wanted(const Context &c, const char *text)
{
    for (const char *filter : c.files)
        if (strstr(text, filter))
            return true;
    return c.files.empty();
}

int run_xfails(Context &c)
{
    /* (a listing: nothing to check) */
    if (c.check && !c.partial)
        return 0;
    int count = 0;
    for (const SourceFile &f : c.tree) {
        if (!starts_with(f.path, "src/test/") || ends_with(f.path, ".md"))
            continue;
        bool test = true;
        for (const char *directory : not_tests)
            test = test && (c.partial || !starts_with(f.path, directory));
        if (!test)
            continue;
        const char *end = f.text + f.size;
        int number = 1;
        for (const char *line = f.text; line < end; number++) {
            const char *next = line;
            while (next < end && *next != '\n')
                next++;
            if (xfail_declared(line, next)) {
                char *text = vtest_suite::text_format(
                    "%s:%d: %.*s", f.path, number,
                    static_cast<int>(next - line), line);
                if (wanted(c, text)) {
                    c.print("%s", text);
                    count++;
                }
                free(text);
            }
            line = next + 1;
        }
    }
    c.print("%d expected failures", count);
    return 0;
}

Check list_files = {.name = "list-files",
                    .about = "no .tsv file, no baseline, no list of known "
                             "failures: a test says it itself",
                    .run = run_list_files};
CheckRegistration register_list_files(&list_files);

Check xfails = {.name = "xfails",
                .about = "the expected failures the tests declare "
                         "(vtest --list-xfails [TEXT...])",
                .run = run_xfails};
CheckRegistration register_xfails(&xfails);

} // namespace

} // namespace vtest_check
