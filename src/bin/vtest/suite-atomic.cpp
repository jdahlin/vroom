/*
 * The atomic suite: whole-object atomics (src/test/atomic), hosted: built by vcc at -std=c2y, linked with
 * libatomic and run on this host (pthread is in glibc).  A test exits 0 and prints nothing.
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

void collect_atomic(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/atomic", h.source_root);
    Collector collector;
    /* (a wasm target: threads are an option of the compile, and the link is the sysroot's -pthread variant) */
    const char *threads = choose_text(h.wasm_bits != 0, "-pthread", "-O2");
    for (const char *name :
         {"complex_concurrent", "wide", "lock_free_runtime"}) {
        if (!h.libatomic) {
            case_drop(out, name, "no libatomic");
            continue;
        }
        char *path = text_format("%s/%s.c", dir, name);
        size_t length = 0;
        DirectiveSpec spec;
        if (!source_directives(h, o, collector, name, path,
                               file_text(path, &length), &spec))
            continue;
        collector.test(name).source(path).native({"-std=c2y", "-O2", threads},
                                                 true);
    }
    if (h.libatomic)
        collector.test("cxx_wide")
            .source(text_format("%s/cxx_wide.cpp", dir))
            .native({"-std=c++20", "-O2", threads}, true);
    else
        case_drop(out, "cxx_wide", "no libatomic");
    collector_cases("atomic", collector, h, o, out);
}

Suite atomic_suite = {.name = "atomic",
                      .covers = "src/frontend/c src/frontend/cplusplus/sema2 "
                                "src/test/atomic",
                      .about =
                          "whole-object atomics with libatomic and threads",
                      .collect = collect_atomic,
                      .native_c = true,
                      .link_atomic = true};
SuiteRegistration atomic_registration(&atomic_suite);

} // namespace

} // namespace vtest_suite
