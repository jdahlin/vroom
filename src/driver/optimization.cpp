/*
 * optimization.c: the -O levels and the options that turn one optimization on or off.
 *
 * A level is a number, 0 to 3 (driver_optimization_level), and what it turns on is the table
 * CC_OPTIMIZATIONS (frontend/c/cc.h): a row is on from its level up, unless -fNAME or
 * -fno-NAME says otherwise (the last one given wins, wherever -O stands).  doc/OPTIMIZATION.md
 * is the same in prose, with what a level contains that has no option.
 *
 * Every function goes through VIR (codegen/vir/) at every level; what VIR cannot compile
 * is an error.
 *   -O0            VIR with its required construction passes
 *   -O1 -Og -O     VIR and the walker's local optimizations
 *   -O2 -Os -Oz    ... and VIR's optimizations, with the loop vectorizer (not at -Oz, as clang)
 *   -O3 -Ofast     as -O2
 *
 * The -fvir-* options (cc_vir_aids) are the developer's aids, taken here too: they select
 * nothing a user needs.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "frontend/c/cc.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

enum { /* a row's index */
#define X(field, name, level) DRIVER_OPT_##field,
       CC_OPTIMIZATIONS(X)
#undef X
};

static const struct {
    const char *name;
    int level;
} optimizations[cc::CcOptimizationCount] = {
#define X(field, name, level) {name, level},
    CC_OPTIMIZATIONS(X)
#undef X
};

/* gcc's names for a row, which clang takes too */
static const struct {
    const char *alias;
    int row;
} optimization_aliases[] = {
    {.alias = "tree-vectorize", .row = driver::DRIVER_OPT_vectorize},
    {.alias = "tree-slp-vectorize", .row = driver::DRIVER_OPT_slp_vectorize},
};

/* the level of -O<s>: clang's reading (-O is -O1, a number above 3 is 3) */
int optimization_level(const char *s)
{
    if (!*s || !strcmp(s, "1") || !strcmp(s, "g"))
        return 1;
    if (!strcmp(s, "0"))
        return 0;
    if (!strcmp(s, "2") || !strcmp(s, "s") || !strcmp(s, "z"))
        return 2;
    return 3;
}

static int optimization_find(const char *name)
{
    for (int i = 0; i < cc::CcOptimizationCount; i++)
        if (!strcmp(name, driver::optimizations[i].name))
            return i;
    for (auto alias : driver::optimization_aliases)
        if (!strcmp(name, alias.alias))
            return alias.row;
    return -1;
}

/* a is an option of this file: it is recorded in job (a bad value: job->bad_value_option); false: not one */
bool optimization_option(driver::Job *job, const char *a)
{
    cc::VirAids *v = &job->vir_aid;
    const char *name = nullptr;
    bool no = false;
    int row = 0;

    if (strncmp(a, "-f", 2))
        return false;
    no = !strncmp(a + 2, "no-", 3);
    name = a + (no ? 5 : 2);
    if (!strcmp(name, "vir-verify"))
        v->verify = !no;
    else if (!strcmp(name, "vir-reread"))
        v->reread = !no;
    else if (!strcmp(name, "vir-dump"))
        v->dump = !no;
    else if (!strcmp(name, "vir-report"))
        v->report = !no;
    else if (!strcmp(name, "vir-check"))
        v->no_check = no;
    else if (!strcmp(name, "vir-stats"))
        v->stats = !no;
    else if (!strcmp(name, "vir-vectorize-report"))
        v->vectorize_report = !no;
    else if (!strcmp(name, "vir-cxx-skip-body")) {
        /* (the only way: C++ is built as VIR from the analysis, no C body;
           accepted for the command lines that still say it) */
    } else if (!no && !strncmp(name, "vir-cxx=", 8)) {
        if (strcmp(name + 8, "only"))
            job->bad_value_option = a;
    } else if (!no && !strncmp(name, "vir-ccmp=", 9)) {
        const char *m = name + 9;

        if (!strcmp(m, "all")) {
            v->ccmp = cc::CcCcmpAll;
        } else if (!strcmp(m, "none")) {
            v->ccmp = cc::CcCcmpNone;
        } else {
            v->ccmp = cc::CcCcmpSelect;
        }
        if (v->ccmp == cc::CcCcmpSelect && strcmp(m, "select"))
            job->bad_value_option = a;
    } else if (!no && !strncmp(name, "vir-probe=", 10)) {
        char *end = nullptr;
        long mask = strtol(name + 10, &end, 0);

        if (end == name + 10 || *end || mask < 0 || mask > 0xffff)
            job->bad_value_option = a;
        v->probe = static_cast<int>(mask);
    } else if (!strcmp(name, "vir-map"))
        v->map = !no;
    else if (!no && !strncmp(name, "vir-map-function=", 17))
        v->map_function = name + 17;
    else if (!no && !strncmp(name, "vir-passes=", 11))
        v->passes = name + 11;
    else if (!no && !strncmp(name, "vir-bisect-limit=", 17)) {
        char *end = nullptr;
        unsigned long n = strtoul(name + 17, &end, 0);

        if (end == name + 17 || *end || n > 0x7fffffffu)
            job->bad_value_option = a;
        v->bisect = true;
        v->bisect_limit = static_cast<uint32_t>(n);
    } else if (!strcmp(name, "vir-bisect-print"))
        v->bisect_print = !no;
    else if (!no && !strncmp(name, "vir-bisect-function=", 20))
        v->bisect_function = name + 20;
    else if (!strcmp(name, "vir-dump-only"))
        v->dump_only = !no;
    else if (!no && !strncmp(name, "vir-dump-after=", 15))
        v->dump_after = name + 15;
    else if ((row = driver::optimization_find(name)) >= 0) {
        if (no) {
            job->optimization[row] = static_cast<signed char>(-1);
        } else {
            job->optimization[row] = 1;
        }
    } else
        return false;
    return true;
}

cc::Optimizations optimization_resolve(const struct driver::Job *job)
{
    std::array<bool, cc::CcOptimizationCount> on;
    for (int i = 0; i < cc::CcOptimizationCount; i++) {
        if (job->optimization[i]) {
            on[static_cast<size_t>(i)] =
                job->optimization[static_cast<size_t>(i)] > 0;
        } else {
            on[static_cast<size_t>(i)] =
                job->optimization_level >=
                driver::optimizations[static_cast<size_t>(i)].level;
        }
    }
    /* -Oz: clang runs no loop vectorizer by default (-Os does) */
    if (job->optimize_minimum_size && !job->optimization[DRIVER_OPT_vectorize])
        on[DRIVER_OPT_vectorize] = false;
    /* -Os and -Oz: nor does it make loops longer */
    if (job->optimize_size && !job->optimization[DRIVER_OPT_unroll_loops])
        on[DRIVER_OPT_unroll_loops] = false;
    /* Microsoft's compilers do not reason from types, so neither does clang
       for their target unless told to */
    if (job->target_msvc && !job->optimization[DRIVER_OPT_strict_aliasing])
        on[DRIVER_OPT_strict_aliasing] = false;
    /* as clang: -finline and -fno-inline decide before -f[no-]inline-functions,
       whatever their order */
    if (!job->optimization[DRIVER_OPT_inlining])
        on[DRIVER_OPT_inlining] = on[DRIVER_OPT_inline_functions];
    cc::Optimizations result = {
#define X(field, name, level) .field = on[DRIVER_OPT_##field],
        CC_OPTIMIZATIONS(X)
#undef X
    };
    return result;
}

} // namespace driver

} // extern "C++"
