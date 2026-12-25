/*
 * The gcc, inline and alias suites: GCC's torture execute tests (src/test/gcc-torture/execute) and
 * the inlining/IPA and strict-aliasing run tests, built for and run on this host.  A test is
 * self-checking (exit 0, abort() on failure) unless a NAME.expect says what it prints.
 * dg-options of the test steer its flags.  skip.tsv in each suite's directory lists
 * what the host or the tool cannot run (drop) and known vcc gaps (xfail, TODO.md item).
 */
#include "collect.h"
#include "collector.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* every .c of DIR (case name PREFIX plus the stem) */
void collect_directory(const Host &h, const Options &o, Collected *out,
                       common::vector<SkipEntry> &table, const char *suite,
                       const char *dir, const char *prefix, bool filter)
{
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    Collector collector;
    collector.skip_table(&table);
    for (int i = 0; i < n; i++) {
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *name = text_format("%s%s", prefix, stem);
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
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
            test.native_flag(flag);
        free(source);
        free(stem); /* (the test keeps NAME and PATH) */
    }
    collector_cases(suite, collector, h, o, out);
}

void collect_gcc(const Host &h, const Options &o, Collected *out)
{
    common::vector<SkipEntry> table;
    char *base = text_format("%s/src/test/gcc-torture", h.source_root);
    char *skip = text_format("%s/skip.tsv", base);
    skip_table_read(skip, &table);
    char *dir = text_format("%s/execute", base);
    collect_directory(h, o, out, table, "gcc", dir, "", false);
}

void collect_inline(const Host &h, const Options &o, Collected *out)
{
    common::vector<SkipEntry> table;
    char *base = text_format("%s/src/test/inline", h.source_root);
    char *skip = text_format("%s/skip.tsv", base);
    skip_table_read(skip, &table);
    char *gcc_dir = text_format("%s/gcc", base);
    collect_directory(h, o, out, table, "inline", gcc_dir, "gcc/", true);
    char *llvm_dir = text_format("%s/llvm", base);
    collect_directory(h, o, out, table, "inline", llvm_dir, "llvm/", true);
}

void collect_alias(const Host &h, const Options &o, Collected *out)
{
    common::vector<SkipEntry> table;
    char *base = text_format("%s/src/test/alias", h.source_root);
    char *skip = text_format("%s/skip.tsv", base);
    skip_table_read(skip, &table);
    char *dir = text_format("%s/gcc", base);
    collect_directory(h, o, out, table, "alias", dir, "gcc/", true);
}

Suite gcc_suite = {.name = "gcc",
                   .covers = "src/codegen src/frontend/c",
                   .about = "GCC torture execute tests (src/test/gcc-torture)",
                   .collect = collect_gcc,
                   .native_c = true};
SuiteRegistration gcc_registration(&gcc_suite);
Suite inline_suite = {
    .name = "inline",
    .covers = "src/codegen src/frontend/c",
    .about = "gcc/llvm inlining and IPA run tests (src/test/inline)",
    .collect = collect_inline,
    .native_c = true};
SuiteRegistration inline_registration(&inline_suite);
Suite alias_suite = {.name = "alias",
                     .covers = "src/codegen src/frontend/c",
                     .about = "GCC strict-aliasing run tests (src/test/alias)",
                     .collect = collect_alias,
                     .native_c = true};
SuiteRegistration alias_registration(&alias_suite);

} // namespace

} // namespace vtest_suite
