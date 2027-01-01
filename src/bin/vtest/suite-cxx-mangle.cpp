// The cxx-mangle suite: vcc's Itanium mangling against clang's own mangling tests
// (work/testsuites/llvm/clang/test/CodeGenCXX, src/scripts/fetch-testsuites.sh llvm, required: the suite fails
// without it).  The files are the ones whose `_Z` symbols (defined and referenced) v++ -c gives are
// clang++ -O0 -c's.  src/test/cxx/mangle-clang/NAME.expect holds clang's answer, converted once: the
// first line `TARGET FLAGS` (`@SUITE@` is the CodeGenCXX directory), then the sorted symbols.  A file
// that stops passing is an error; a file that starts passing is added by writing its .expect.
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "port/tree.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* the fixture: clang's tests, the expectations checked in and the scratch directory */
struct MangleClangContext {
    char *root = nullptr;
    char *expectations = nullptr;
    char *sources = nullptr;
    char *scratch = nullptr;
};

Host suite_host;
Options suite_options;
FixtureRef<MangleClangContext> workspace;

const char *workspace_up(FixtureFrame &, MangleClangContext &c)
{
    c.root = text_dup(suite_host.source_root);
    c.expectations =
        text_format("%s/src/test/cxx/mangle-clang", suite_host.source_root);
    c.sources = text_format("%s/work/testsuites/llvm/clang/test/CodeGenCXX",
                            suite_host.source_root);
    char *scratch = text_format("%s/build", suite_host.source_root);
    if (suite_options.out_directory)
        scratch = text_dup(suite_options.out_directory);
    c.scratch = text_format("%s/cxx-mangle", scratch);
    if (!port::tree_make(c.scratch))
        return "cannot make the scratch directory";
    return nullptr;
}

/* the sorted `_Z` names of the object, '\n' after each */
char *mangled_names(const char *object)
{
    char *all = object_all_names(object);
    if (!all)
        return nullptr;
    common::vector<char *> names;
    for (char *line = all; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (line[0] == '_' && line[1] == 'Z')
            names.push_back(line);
        line = next;
    }
    for (int a = 1; a < std::ssize(names); a++)
        for (int b = a; b > 0 && strcmp(names[b - 1], names[b]) > 0; b--) {
            char *t = names[b];
            names[b] = names[b - 1];
            names[b - 1] = t;
        }
    char *text = text_dup("");
    for (int i = 0; i < std::ssize(names); i++)
        if (!i || strcmp(names[i], names[i - 1]))
            text = text_format("%s%s\n", text, names[i]);
    return text;
}

char *judge_clang_mangle(void *, const Instance &instance)
{
    const MangleClangContext &clang_mangle = instance.get(workspace);
    const char *name = instance.test;
    int index = instance.index;
    char *expect_path =
        text_format("%s/%s.expect", clang_mangle.expectations, name);
    size_t length = 0;
    char *expect = file_text(expect_path, &length);
    if (!expect)
        return text_format("cannot read %s", expect_path);
    char *eol = strchr(expect, '\n');
    if (!eol)
        return text_dup("no flags line");
    *eol = 0;
    const char *wanted = eol + 1;
    common::vector<char *> args;
    args.push_back(text_dup("-x"));
    args.push_back(text_dup("c++"));
    char *rest = expect;
    int word = 0;
    for (char *w = nullptr; (w = strsep(&rest, " "));) {
        if (!*w)
            continue;
        if (!word++)
            args.push_back(text_format("--target=%s", w));
        else {
            char *at = strstr(w, "@SUITE@");
            if (at)
                w = text_format("%.*s%s%s", static_cast<int>(at - w), w,
                                clang_mangle.sources, at + 7);
            args.push_back(w);
        }
    }
#ifdef __APPLE__
    /* (the targets are Linux's, whose compiler headers a Mac has in clang's directory only) */
    if (char *resource = clang_resource_find()) {
        args.push_back(text_dup("-isystem"));
        args.push_back(resource);
    }
#else
    /* (<stdarg.h>, whichever host this is: the target's system headers are
       only found on a host of its own) */
    args.push_back(text_dup("-isystem"));
    args.push_back(text_format("%s/freestanding", suite_host.headers));
#endif
    for (const char *f : std::array<const char *, 3>{"-O0", "-w", "-c"})
        args.push_back(text_dup(f));
    args.push_back(text_format("%s/%s", clang_mangle.sources, name));
    char *object =
        text_format("%s/mangle-clang-%d.o", clang_mangle.scratch, index);
    args.push_back(text_dup("-o"));
    args.push_back(object);
    char *err = nullptr;
    int status = compile_capture(clang_mangle.sources, args.data(),
                                 static_cast<int>(args.size()), &err, nullptr);
    if (status) {
        char *nl = strchr(err, '\n');
        if (nl)
            *nl = 0;
        return text_format("v++ -c failed: %s", err);
    }
    char *got = mangled_names(object);
    unlink(object);
    if (!got)
        return text_dup("no readable object");
    if (strcmp(got, wanted))
        return text_format(
            "the _Z symbols differ from clang's:\nvcc:\n%sclang:\n%s", got,
            wanted);
    return nullptr;
}

int run_clang_mangle(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    char *sources = text_format("%s/work/testsuites/llvm/clang/test/CodeGenCXX",
                                h.source_root);
    struct stat st = {};
    if (stat(sources, &st)) {
        fprintf(stderr, "no %s: src/scripts/fetch-testsuites.sh llvm\n",
                sources);
        return exit_nothing_run;
    }
    Collector collector;
    workspace = collector.fixtures().add<MangleClangContext, workspace_up>(
        "workspace", FixtureSuite);
    char *expectations =
        text_format("%s/src/test/cxx/mangle-clang", h.source_root);
    common::vector<char *> files;
    const std::array<const char *, 1> suffixes = {".expect"};
    files_below(expectations, suffixes.data(), 1, &files);
    for (char *file : files) {
        file[strlen(file) - 7] = 0;
        collector.test(file).uses({workspace});
    }
    return collector_run("cxx-mangle", collector, judge_clang_mangle, nullptr,
                         o, true);
}

Suite clang_mangle_suite = {.name = "cxx-mangle",
                            .covers = "src/frontend/cplusplus "
                                      "src/test/cxx/mangle-clang",
                            .about = "vcc's _Z symbols = clang's on clang's "
                                     "CodeGenCXX mangling tests",
                            .run = run_clang_mangle};
SuiteRegistration clang_mangle_registration(&clang_mangle_suite);

} // namespace

} // namespace vtest_suite
