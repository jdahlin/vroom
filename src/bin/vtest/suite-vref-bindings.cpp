// The vref-bindings suite: vpp -fcxx-dump=bindings (what vref reads of the C++ front end) on
// src/test/vref/bindings/*.cpp against the .bindings snapshot beside each: every identifier token with
// its role and its entity's key.  --bless rewrites the snapshots (review the diff).
#include "collect.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void collect_bindings(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/vref/bindings", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        Case &c = case_add(out, "vref-bindings", names[i], path, o, true);
        for (char *p = c.id; *p; p++)
            if (*p == '.')
                *p = '_';
        c.cwd = dir;
        const std::array<const char *, 6> argv = {
            "vpp",           "-x",
            "c++",           "-std=c++20",
            "-fsyntax-only", "-fcxx-dump=bindings"};
        Array<char *> args;
        for (const char *a : argv)
            args.add() = text_dup(a);
        args.add() = names[i];
        char *expect = text_format("%.*s.bindings",
                                   static_cast<int>(strlen(path) - 4), path);
        Probe &p = probe_add(&c, args.v, args.n, expect);
        p.format = ProbeFormat::Stdout;
    }
}

Suite bindings_suite = {.name = "vref-bindings",
                        .about = "vpp -fcxx-dump=bindings: each identifier "
                                 "token's role and entity (src/test/vref)",
                        .collect = collect_bindings,
                        .snapshot = true};
SuiteRegistration bindings_registration(&bindings_suite);

} // namespace

} // namespace vtest_suite
