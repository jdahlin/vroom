/*
 * The gcc, inline and alias suites: GCC's torture execute tests (src/test/gcc-torture/execute) and
 * the inlining/IPA and strict-aliasing run tests, built for and run on this host.  A test is
 * self-checking (exit 0, abort() on failure) unless a NAME.expect says what it prints.
 * dg-options of the test steer its flags.  A `//%` directive before the first line of a source (directive.h)
 * says what is known to fail (xfail) and what can say nothing here (skip).
 */
#include "collect.h"
#include "collector.h"
#include "gcc-directives.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* every .c of DIR (case name PREFIX plus the stem) */
void collect_directory(const Host &h, const Options &o, Collected *out,
                       const char *suite, const char *dir, const char *prefix,
                       bool filter)
{
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *name = text_format("%s%s", prefix, stem);
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        DirectiveSpec spec;
        if (!source_directives(h, o, collector, name, path, source, &spec)) {
            free(source);
            free(stem);
            continue;
        }
        common::vector<char *> all, flags;
        dg_flags_add(source, &all);
        for (int k = 0; k < std::ssize(all); k++)
            if (!filter || inline_flag_wanted(all[k]))
                flags.push_back(all[k]);
        Test &test = collector.test(name)
                         .source(path)
                         .native({}, false)
                         .settings_from_source();
        for (char *flag : flags)
            if (!is_gcc_option(flag))
                test.native_flag(flag);
        test.xfail(spec, h, o);
        free(source);
        free(stem); /* (the test keeps NAME and PATH) */
    }
    collector_cases(suite, collector, h, o, out);
}

void collect_gcc(const Host &h, const Options &o, Collected *out)
{
    char *base = text_format("%s/src/test/gcc-torture", h.source_root);
    char *dir = text_format("%s/execute", base);
    collect_directory(h, o, out, "gcc", dir, "", false);
}

void collect_inline(const Host &h, const Options &o, Collected *out)
{
    char *base = text_format("%s/src/test/inline", h.source_root);
    char *gcc_dir = text_format("%s/gcc", base);
    collect_directory(h, o, out, "inline", gcc_dir, "gcc/", true);
    char *llvm_dir = text_format("%s/llvm", base);
    collect_directory(h, o, out, "inline", llvm_dir, "llvm/", true);
}

void collect_alias(const Host &h, const Options &o, Collected *out)
{
    char *base = text_format("%s/src/test/alias", h.source_root);
    char *dir = text_format("%s/gcc", base);
    collect_directory(h, o, out, "alias", dir, "gcc/", true);
}

Suite gcc_suite = {.name = "gcc",
                   .covers = "src/codegen src/frontend/cplusplus/c",
                   .about = "GCC torture execute tests (src/test/gcc-torture)",
                   .collect = collect_gcc,
                   .native_c = true};
SuiteRegistration gcc_registration(&gcc_suite);
Suite inline_suite = {
    .name = "inline",
    .covers = "src/codegen src/frontend/cplusplus/c",
    .about = "gcc/llvm inlining and IPA run tests (src/test/inline)",
    .collect = collect_inline,
    .native_c = true};
SuiteRegistration inline_registration(&inline_suite);
Suite alias_suite = {.name = "alias",
                     .covers = "src/codegen src/frontend/cplusplus/c",
                     .about = "GCC strict-aliasing run tests (src/test/alias)",
                     .collect = collect_alias,
                     .native_c = true};
SuiteRegistration alias_registration(&alias_suite);

} // namespace

} // namespace vtest_suite
