// The cxx-mangle-unit suite: the Itanium mangler's unit tests (src/test/cxx/mangle, one file per
// section of the ABI's mangling grammar, and the C front end's overloadable functions, a .c file)
// and the Microsoft mangler's (src/test/cxx/mangle-ms, whose symbols are read in the assembly).
// Each `// MANGLE: SYMBOL` line of a file is a symbol the object of `v++ -c` must have (defined or
// referenced); `// MANGLE-XFAIL: SYMBOL reason` one it is known not to have yet (an error once it
// has it).  The expectations are clang's: they were checked with clang++ -c when written, and
// `src/scripts/cxx-mangle.py` still compares against it; this suite needs no other compiler.
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the directory above the units' and the scratch directory of the objects */
struct MangleContext {
    char *directory = nullptr;
    char *scratch = nullptr;
};

Host suite_host;
Options suite_options;
FixtureRef<MangleContext> workspace;

const char *workspace_up(FixtureFrame &, MangleContext &c)
{
    c.directory = text_format("%s/src/test/cxx", suite_host.source_root);
    char *scratch = text_format("%s/build", suite_host.source_root);
    if (suite_options.out_directory)
        scratch = text_dup(suite_options.out_directory);
    c.scratch = text_format("%s/cxx-mangle-unit", scratch);
    if (!port::tree_make(c.scratch))
        return "cannot make the scratch directory";
    return nullptr;
}

bool ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s);
    size_t k = strlen(suffix);
    return n >= k && !strcmp(s + n - k, suffix);
}

constexpr const char *itanium_units = "mangle/";
constexpr const char *microsoft_units = "mangle-ms/";

char *judge_mangle(void *, const Instance &instance)
{
    const MangleContext &mangle = instance.get(workspace);
    const char *name = instance.test;
    int index = instance.index;
    const char *within = itanium_units;
    const char *target = "--target=aarch64-linux-gnu";
    const char *output = "-c";
    /* (what is around a symbol where it is read) */
    const char *before_symbol = "\n";
    const char *after_symbol = "\n";
    bool microsoft = !strncmp(name, microsoft_units, strlen(microsoft_units));
    if (microsoft) {
        within = "";
        target = "--target=x86_64-pc-windows-msvc";
        output = "-S";
        before_symbol = "\"";
        after_symbol = "\"";
    }
    char *source = text_format("%s/%s%s", mangle.directory, within, name);
    char *object = text_format("%s/mangle-%d.o", mangle.scratch, index);
    size_t length = 0;
    char *text = file_text(source, &length);
    if (!text)
        return text_format("cannot read %s", source);
    common::vector<char *> args;
    for (const char *f : std::array<const char *, 7>{target, "-nostdinc", "-O0",
                                                     "-w", output, "-x", "c++"})
        args.push_back(text_dup(f));
    if (ends_with(name, ".c")) {
        free(args[6]);
        args[6] = text_dup("c");
        args.push_back(text_dup("-std=c11"));
    } else {
        args.push_back(text_dup("-std=c++20"));
        args.push_back(text_dup("-fno-exceptions"));
    }
    args.push_back(source);
    args.push_back(text_dup("-o"));
    args.push_back(object);
    char *diagnostics = nullptr;
    int status =
        compile_capture(mangle.directory, args.data(),
                        static_cast<int>(args.size()), &diagnostics, nullptr);
    char *problems = nullptr;
    char *have = nullptr;
    if (status) {
        char *eol = strchr(diagnostics, '\n');
        if (eol)
            *eol = 0;
        problems = text_format("v++ -c failed: %s", diagnostics);
        have = text_dup("\n");
    } else if (microsoft)
        have = file_text(object, &length);
    else
        have = object_all_names(object);
    unlink(object);
    if (!have)
        return text_dup("the object has no readable symbol table");
    for (const char *line = text; line && *line;) {
        const char *next = strchr(line, '\n');
        const char *p = line;
        if (p[0] == '/' && p[1] == '/') {
            p += 2;
            while (*p == ' ' || *p == '\t')
                p++;
            if (!strncmp(p, "MANGLE", 6)) {
                p += 6;
                bool xfail = false;
                if (!strncmp(p, "-XFAIL", 6)) {
                    xfail = true;
                    p += 6;
                }
                if (*p == ':') {
                    p++;
                    while (*p == ' ' || *p == '\t')
                        p++;
                    const char *end = p;
                    while (*end && *end != ' ' && *end != '\t' && *end != '\n')
                        end++;
                    if (end > p) {
                        const char *left = before_symbol;
                        const char *right = after_symbol;
                        if (microsoft && *p != '?') {
                            /* (a C name is not in quotes) */
                            left = "\n";
                            right = ":";
                        }
                        char *needle =
                            text_format("%s%.*s%s", left,
                                        static_cast<int>(end - p), p, right);
                        bool found = strstr(have, needle);
                        const char *kind = nullptr;
                        if (xfail && found)
                            kind = "XPASS";
                        else if (!xfail && !found)
                            kind = "missing";
                        if (kind) {
                            const char *before = "";
                            if (problems)
                                before = problems;
                            problems = text_format(
                                "%s%s%s %.*s", before,
                                choose_text(problems != nullptr, "; ", ""),
                                kind, static_cast<int>(end - p), p);
                        }
                        free(needle);
                    }
                }
            }
        }
        if (!next)
            break;
        line = next + 1;
    }
    return problems;
}

int run_mangle(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<MangleContext, workspace_up>(
        "workspace", FixtureSuite);
    char *cxx = text_format("%s/src/test/cxx", h.source_root);
    const std::array<const char *, 2> suffixes = {".cpp", ".c"};
    common::vector<char *> files;
    files_below(text_format("%s/%s", cxx, itanium_units), suffixes.data(), 2,
                &files);
    for (char *file : files)
        collector.test(file).uses({workspace});
    common::vector<char *> microsoft;
    files_below(text_format("%s/%s", cxx, microsoft_units), suffixes.data(), 1,
                &microsoft);
    for (char *file : microsoft)
        collector.test(text_format("%s%s", microsoft_units, file))
            .uses({workspace});
    return collector_run("cxx-mangle-unit", collector, judge_mangle, nullptr, o,
                         true);
}

Suite mangle_suite = {.name = "cxx-mangle-unit",
                      .covers = "src/frontend/cplusplus "
                                "src/test/cxx/mangle src/test/cxx/mangle-ms",
                      .about = "the Itanium mangler's symbols, one file per "
                               "ABI section (src/test/cxx/mangle), and the "
                               "Microsoft mangler's (src/test/cxx/mangle-ms)",
                      .run = run_mangle};
SuiteRegistration mangle_registration(&mangle_suite);

} // namespace

} // namespace vtest_suite
