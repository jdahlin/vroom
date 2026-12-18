// The cxx-mangle suite: vcc's Itanium mangling against clang's own mangling tests
// (work/testsuites/llvm/clang/test/CodeGenCXX, src/scripts/fetch-testsuites.sh llvm, required: the suite fails
// without it).  The files are the ones whose `_Z` symbols (defined and referenced) v++ -c gives are
// clang++ -O0 -c's.  src/test/cxx/mangle-clang/NAME.expect holds clang's answer, converted once: the
// first line `TARGET FLAGS` (`@SUITE@` is the CodeGenCXX directory), then the sorted symbols.  A file
// that stops passing is an error; a file that starts passing is added by writing its .expect.
#include "check.h"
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

struct MangleClangContext {
    char *root = nullptr;
    char *expectations = nullptr;
    char *sources = nullptr;
    char *scratch = nullptr;
    CheckCases cases = {};
};

MangleClangContext clang_mangle;

/* the sorted `_Z` names of the object, '\n' after each */
char *mangled_names(const char *object)
{
    char *all = object_all_names(object);
    if (!all)
        return nullptr;
    Array<char *> names;
    for (char *line = all; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (line[0] == '_' && line[1] == 'Z')
            names.add() = line;
        line = next;
    }
    for (int a = 1; a < names.n; a++)
        for (int b = a; b > 0 && strcmp(names.v[b - 1], names.v[b]) > 0; b--) {
            char *t = names.v[b];
            names.v[b] = names.v[b - 1];
            names.v[b - 1] = t;
        }
    char *text = text_dup("");
    for (int i = 0; i < names.n; i++)
        if (!i || strcmp(names.v[i], names.v[i - 1]))
            text = text_format("%s%s\n", text, names.v[i]);
    return text;
}

char *judge_clang_mangle(void *, int index)
{
    const char *name = clang_mangle.cases.names.v[index];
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
    Array<char *> args;
    args.add() = text_dup("-x");
    args.add() = text_dup("c++");
    char *rest = expect;
    int word = 0;
    for (char *w = nullptr; (w = strsep(&rest, " "));) {
        if (!*w)
            continue;
        if (!word++)
            args.add() = text_format("--target=%s", w);
        else {
            char *at = strstr(w, "@SUITE@");
            if (at)
                w = text_format("%.*s%s%s", static_cast<int>(at - w), w,
                                clang_mangle.sources, at + 7);
            args.add() = w;
        }
    }
    for (const char *f : std::array<const char *, 3>{"-O0", "-w", "-c"})
        args.add() = text_dup(f);
    args.add() = text_format("%s/%s", clang_mangle.sources, name);
    char *object =
        text_format("%s/mangle-clang-%d.o", clang_mangle.scratch, index);
    args.add() = text_dup("-o");
    args.add() = object;
    char *err = nullptr;
    int status =
        compile_capture(clang_mangle.sources, args.v, args.n, &err, nullptr);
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
    clang_mangle.root = text_dup(h.source_root);
    clang_mangle.expectations =
        text_format("%s/src/test/cxx/mangle-clang", h.source_root);
    clang_mangle.sources = text_format(
        "%s/work/testsuites/llvm/clang/test/CodeGenCXX", h.source_root);
    struct stat st = {};
    if (stat(clang_mangle.sources, &st)) {
        fprintf(stderr, "no %s: src/scripts/fetch-testsuites.sh llvm\n",
                clang_mangle.sources);
        return 1;
    }
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    clang_mangle.scratch = text_format("%s/cxx-mangle", scratch);
    if (!port::tree_make(clang_mangle.scratch))
        return 1;
    Array<char *> files;
    const std::array<const char *, 1> suffixes = {".expect"};
    files_below(clang_mangle.expectations, suffixes.data(), 1, &files);
    for (int i = 0; i < files.n; i++) {
        files.v[i][strlen(files.v[i]) - 7] = 0;
        clang_mangle.cases.names.add() = files.v[i];
    }
    clang_mangle.cases.suite = "cxx-mangle";
    clang_mangle.cases.judge = judge_clang_mangle;
    clang_mangle.cases.forked = true;
    return collector_run_cases(&clang_mangle.cases, o);
}

Suite clang_mangle_suite = {
    .name = "cxx-mangle",
    .covers = "src/frontend/cplusplus src/frontend/cplusplus/abi/itanium "
              "src/test/cxx/mangle-clang",
    .about = "vcc's _Z symbols = clang's on clang's "
             "CodeGenCXX mangling tests",
    .run = run_clang_mangle};
SuiteRegistration clang_mangle_registration(&clang_mangle_suite);

} // namespace

} // namespace vtest_suite
