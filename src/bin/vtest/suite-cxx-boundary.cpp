/*
 * The cxx-boundary suite: a C++ compile that stops at the boundary (driver::Environment::cxx_boundary,
 * doc/PLAN-header-sharing.md HS1) gives what the same command line gives without one.  Each test of
 * src/test/cxx/run that includes a header is compiled three times in this process, with its own #include
 * lines as the file P of `-include P`:
 *
 *   plain    v++ -include P -MD -MT unit -c TEST -o plain.o -MF plain.d
 *   stop     the same with a boundary that changes nothing
 *   renamed  ... -c EMPTY -o unused.o -MF unused.d, whose boundary names TEST, renamed.o and renamed.d
 *
 * The three must agree in exit status and diagnostics, and the objects and depfiles byte for byte, at the
 * suite's level without and with -g (whose file name is the main file's).
 *
 * A stopped compile may instead say that it is not the plain one (Environment::cxx_boundary_missed: the
 * main file declares what a template definition made before the stop would have found).  A test says so
 * with `cxx-boundary: missed` in a comment; one that compiles and misses without it fails, and so does one
 * that has it and does not miss.
 */
#include "check.h"
#include "check-internal.h"
#include "collect.h"
#include "collector.h"
#include "driver/driver.h"
#include "port/fd.h"
#include "port/tree.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct BoundarySuite {
    const Host *host = nullptr;
    const Options *options = nullptr;
    char *directory = nullptr; /* the tests' */
    char *scratch = nullptr;
};
BoundarySuite suite;

/* what a boundary gives the job, or nothing; and that it was called */
struct Renamed {
    const char *main_file = nullptr;
    const char *output_file = nullptr;
    const char *depfile = nullptr;
    int calls = 0;
    bool missed = false;
};

void boundary(void *context, driver::BoundaryFiles *files)
{
    auto *renamed = static_cast<Renamed *>(context);
    renamed->calls++;
    if (!renamed->main_file)
        return;
    files->main_file = renamed->main_file;
    files->output_file = renamed->output_file;
    files->depfile = renamed->depfile;
}

struct Compiled {
    int status = 0;
    char *diagnostics = nullptr;
    char *object = nullptr;
    size_t object_length = 0;
    char *depfile = nullptr;
};

/* one job; `stop`: with the boundary, which gives it `stop`'s names */
Compiled compile(const common::vector<const char *> &flags, const char *main,
                 const char *output, const char *depfile, Renamed *stop)
{
    static thread_local int scratch_err = -1;
    if (scratch_err < 0) {
        std::array<char, 4096> path = {};
        scratch_err =
            port::file_temporary("diagnostics", path.data(), path.size());
    }
    if (ftruncate(scratch_err, 0) == 0)
        port::file_seek(scratch_err, 0, SEEK_SET);
    common::vector<char *> argv;
    argv.push_back(const_cast<char *>("v++"));
    for (const char *flag : flags)
        argv.push_back(const_cast<char *>(flag));
    for (const char *word : {"-c", main, "-o", output, "-MF", depfile})
        argv.push_back(const_cast<char *>(word));
    driver::Environment e = {.cwd = nullptr,
                             .outfd = 1,
                             .errfd = scratch_err,
                             .direct_output = true};
    const char *written = output, *dependencies = depfile;
    if (stop) {
        e.cxx_boundary = boundary;
        e.cxx_boundary_context = stop;
        e.cxx_boundary_missed = &stop->missed;
        if (stop->output_file) {
            written = stop->output_file;
            dependencies = stop->depfile;
        }
    }
    remove(written);
    remove(dependencies);
    Compiled made;
    made.status =
        driver::job_run(static_cast<int>(argv.size()), argv.data(), &e);
    size_t length = 0;
    made.diagnostics = bytes_of(scratch_err, &length);
    made.object = file_text(written, &made.object_length);
    made.depfile = file_text(dependencies, &length);
    return made;
}

void release(Compiled &c)
{
    free(c.diagnostics);
    free(c.object);
    free(c.depfile);
}

/* null when `other` is what `plain` is */
char *difference(const Compiled &plain, const Compiled &other, const char *what)
{
    if (plain.status != other.status)
        return text_format("%s: exit status %d, plain %d\n%s", what,
                           other.status, plain.status, other.diagnostics);
    if (strcmp(plain.diagnostics, other.diagnostics))
        return text_format("%s: diagnostics differ\n--- plain\n%s--- %s\n%s",
                           what, plain.diagnostics, what, other.diagnostics);
    if (!plain.object != !other.object)
        return text_format("%s: an object from one compile only", what);
    if (plain.object &&
        (plain.object_length != other.object_length ||
         memcmp(plain.object, other.object, plain.object_length)))
        return text_format("%s: objects differ (%zu bytes, plain %zu)", what,
                           other.object_length, plain.object_length);
    if (!plain.depfile != !other.depfile)
        return text_format("%s: a depfile from one compile only", what);
    if (plain.depfile && strcmp(plain.depfile, other.depfile))
        return text_format("%s: depfiles differ\n--- plain\n%s--- %s\n%s", what,
                           plain.depfile, what, other.depfile);
    return nullptr;
}

/* the test's #include lines as a file of their own; false: it has none */
bool write_includes(const char *source, const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return false;
    bool any = false;
    for (const char *line = source; *line;) {
        const char *end = strchr(line, '\n');
        size_t length = strlen(line);
        if (end)
            length = static_cast<size_t>(end - line) + 1;
        if (!strncmp(line, "#include", 8)) {
            fwrite(line, 1, length, f);
            any = true;
        }
        line += length;
    }
    fputc('\n', f);
    fclose(f);
    return any;
}

char *judge_level(const char *name, const char *source, const char *test,
                  const char *level, bool debug, const char *tag)
{
    const Host &h = *suite.host;
    char *includes = text_format("%s/%s.%s.h", suite.scratch, name, tag);
    if (!write_includes(source, includes))
        return text_format("cannot write %s", includes);
    char *runtime_headers =
        text_format("%s/src/test/rt/include", h.source_root);
    char *headers = text_format("%s/freestanding", h.headers);
    common::vector<const char *> flags;
    for (const char *flag :
         {"-nostdinc", "-I", static_cast<const char *>(runtime_headers),
          "-isystem", static_cast<const char *>(headers), "-x", "c++",
          "-std=c++20", "-w", "-fno-PIE", "-MD", "-MT", "unit", level,
          "-iquote", static_cast<const char *>(suite.directory), "-include",
          static_cast<const char *>(includes)})
        flags.push_back(flag);
    if (debug)
        flags.push_back("-g");
    common::vector<char *> own;
    directive_words(source, "cxx-run-flags", &own);
    for (char *word : own)
        flags.push_back(word);
    /* the files of the three compiles: object and depfile; and the main
       file the third starts with */
    std::array<char *, 9> made = {};
    const std::array<const char *, 9> suffixes = {
        "plain.o",  "plain.d",   "stop.o",    "stop.d",   "unused.o",
        "unused.d", "renamed.o", "renamed.d", "empty.cpp"};
    for (size_t i = 0; i < made.size(); i++)
        made[i] =
            text_format("%s/%s.%s.%s", suite.scratch, name, tag, suffixes[i]);
    FILE *empty = fopen(made[8], "w");
    if (empty)
        fclose(empty);

    Compiled plain = compile(flags, test, made[0], made[1], nullptr);
    Renamed nothing;
    Compiled stopped = compile(flags, test, made[2], made[3], &nothing);
    Renamed names = {
        .main_file = test, .output_file = made[6], .depfile = made[7]};
    Compiled renamed = compile(flags, made[8], made[4], made[5], &names);

    char *why = nullptr;
    /* (a compile that fails may end before its stop) */
    if (!plain.status && (nothing.calls != 1 || names.calls != 1))
        why = text_format("%s: the boundary was called %d and %d times", level,
                          nothing.calls, names.calls);
    /* (one that the plain compile rejects may miss: its errors were met
       early) */
    const bool expected = strstr(source, "cxx-boundary: missed") != nullptr;
    if (!why && nothing.missed != names.missed)
        why = text_format("%s: one of the stopped compiles missed", level);
    if (!why && !plain.status && nothing.missed != expected)
        why = text_format("%s: missed %d, the test says %d", level,
                          nothing.missed, expected);
    if (!why && !nothing.missed)
        why = difference(plain, stopped, "stop");
    if (!why && !names.missed)
        why = difference(plain, renamed, "renamed");
    release(plain);
    release(stopped);
    release(renamed);
    for (char *text : {includes, runtime_headers, headers})
        free(text);
    for (char *text : made)
        free(text);
    return why;
}

char *judge_boundary(void *, const Instance &instance)
{
    char *test = text_format("%s/%s", suite.directory, instance.test);
    size_t length = 0;
    char *source = file_text(test, &length);
    if (!source)
        return text_format("cannot read %s", test);
    /* (a scratch file's name: the test's, without its directories) */
    char *name = text_dup(instance.test);
    for (char *c = name; *c; c++)
        if (*c == '/')
            *c = '.';
    char *why =
        judge_level(name, source, test, suite.options->level, false, "level");
    if (!why)
        why = judge_level(name, source, test, suite.options->level, true, "g");
    free(name);
    free(source);
    free(test);
    return why;
}

int run_boundary(const Host &h, const Options &o)
{
    suite.host = &h;
    suite.options = &o;
    suite.directory = text_format("%s/src/test/cxx/run", h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    suite.scratch = text_format("%s/cxx-boundary", scratch);
    if (!port::tree_make(suite.scratch)) {
        fprintf(stderr, "vtest: cannot make %s\n", suite.scratch);
        return 1;
    }
    Collector collector;
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(suite.directory, suffixes.data(), 1, &files);
    for (char *file : files) {
        size_t length = 0;
        char *text =
            file_text(text_format("%s/%s", suite.directory, file), &length);
        if (text &&
            (!strncmp(text, "#include", 8) || strstr(text, "\n#include")))
            collector.test(file);
        free(text);
    }
    return collector_run("cxx-boundary", collector, judge_boundary, nullptr, o);
}

Suite boundary_suite = {
    .name = "cxx-boundary",
    .covers = "src/driver src/frontend/cplusplus src/frontend/pp",
    .about = "a C++ compile stopped at the boundary after its -include "
             "files = one without the stop (src/test/cxx/run)",
    .run = run_boundary};
SuiteRegistration boundary_registration(&boundary_suite);

} // namespace

} // namespace vtest_suite
