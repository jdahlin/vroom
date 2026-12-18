/*
 * The cxx-include-guard suite: the C++ preprocessor's multiple-include guard skip,
 * src/test/cxx/include-guard (README.md there).  Each directory has a main.cpp (and a LINKS
 * file of hard links to make: `NEW EXISTING`); v++ -fcxx-dump=preprocessed on it must write
 * the tokens and the warnings and errors main.expect holds (clang -E -P's, checked once).
 */
#include "collect.h"
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

void collect_include_guard(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/include-guard", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *main_path = text_format("%s/%s/main.cpp", dir, names[i]);
        if (!file_exists(main_path))
            continue;
        collector.test(names[i]).source(main_path).probe(
            {.argv = {"v++", "-x", "c++", "-std=gnu++20", "-Wall", "-Wextra",
                      "-Wunused-macros", "-fsyntax-only",
                      "-fcxx-dump=preprocessed", "main.cpp"},
             .format = ProbeFormat::TokensAndDiagnostics,
             .copy_directory = text_format("%s/%s", dir, names[i])});
    }
    collector_cases("cxx-include-guard", collector, h, o, out);
    free(dir);
}

Suite include_guard_suite = {.name = "cxx-include-guard",
                             .covers =
                                 "src/frontend/cplusplus src/frontend/lex "
                                 "src/frontend/pp src/test/cxx/include-guard",
                             .about = "the C++ preprocessor's include guard "
                                      "skip (src/test/cxx/include-guard)",
                             .collect = collect_include_guard,
                             .snapshot = true};
SuiteRegistration include_guard_registration(&include_guard_suite);

} // namespace

} // namespace vtest_suite
