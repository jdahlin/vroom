/*
 * The atomic suite: whole-object atomics (src/test/atomic), hosted: built by vcc at -std=c2y, linked with
 * libatomic and run on this host (pthread is in glibc).  A test exits 0 and prints nothing.
 */
#include "collect.h"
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
    for (const char *name :
         {"complex_concurrent", "wide", "lock_free_runtime"}) {
        if (!h.libatomic) {
            case_drop(out, name, "no libatomic");
            continue;
        }
        char *path = text_format("%s/%s.c", dir, name);
        Array<char *> flags;
        flags.add() = text_dup("-std=c2y");
        flags.add() = text_dup("-O2");
        native_case_add(h, o, out, "atomic", name, path, flags, true);
    }
}

Suite atomic_suite = {.name = "atomic",
                      .covers = "src/frontend/c src/test/atomic",
                      .about =
                          "whole-object atomics with libatomic and threads",
                      .collect = collect_atomic,
                      .native_c = true,
                      .link_atomic = true};
SuiteRegistration atomic_registration(&atomic_suite);

} // namespace

} // namespace vtest_suite
