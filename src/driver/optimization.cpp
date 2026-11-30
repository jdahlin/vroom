/*
 * optimization.c: the -O levels and the options that turn one optimization on or off.
 *
 * A level is a number, 0 to 3 (driver_optimization_level), and what it turns on is the table
 * CC_OPTIMIZATIONS (frontend/c/cc.h): a row is on from its level up, unless -fNAME or
 * -fno-NAME says otherwise (the last one given wins, wherever -O stands).  doc/OPTIMIZATION.md
 * is the same in prose, with what a level contains that has no option.
 *
 *   -O0            VIR with its required construction passes
 *   -O1 -Og -O     VIR and the walker's local optimizations
 *   -O2 -Os -Oz    functions go through VIR (codegen/vir/); what VIR cannot build is -O1's code
 *   -O3 -Ofast     ... with the loop vectorizer
 *
 * The -fvir-* options (cc_vir_aids) are the developer's aids, taken here too: they select
 * nothing a user needs and are not in vccd's capability table.
 */
#include "common/literal.h"
#include "driver-internal.h"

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
} optimizations[cc::CC_OPTIMIZATION_COUNT] = {
#define X(field, name, level) {name, level},
    CC_OPTIMIZATIONS(X)
#undef X
};

/* gcc's names for a row, which clang takes too */
static const struct {
    const char *alias;
    int row;
} optimization_aliases[] = {
    {"tree-vectorize", driver::DRIVER_OPT_vectorize},
};

/* the level of -O<s>: clang's reading (-O is -O1, a number above 3 is 3) */
VPRIV int optimization_level(const char *s)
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
    for (int i = 0; i < cc::CC_OPTIMIZATION_COUNT; i++)
        if (!strcmp(name, driver::optimizations[i].name))
            return i;
    for (auto alias : driver::optimization_aliases)
        if (!strcmp(name, alias.alias))
            return alias.row;
    return -1;
}

/* a is an option of this file: it is recorded in job (a bad value: job->bad_value_option); false: not one */
VPRIV bool optimization_option(driver::Job *job, const char *a)
{
    cc::VirAids *v = &job->vir_aid;
    const char *name;
    bool no;
    int row;

    if (strncmp(a, "-f", 2))
        return false;
    no = !strncmp(a + 2, "no-", 3);
    name = a + (no ? 5 : 2);
    if (!strcmp(name, "a64-walker"))
        v->a64_walker = !no;
    else if (!strcmp(name, "vir-lower"))
        v->build_only = no;
    else if (!strcmp(name, "vir-ssa-dominators"))
        v->ssa_dominators = !no;
    else if (!strcmp(name, "vir-verify"))
        v->verify = !no;
    else if (!strcmp(name, "vir-dump"))
        v->dump = !no;
    else if (!strcmp(name, "vir-report"))
        v->report = !no;
    else if (!strcmp(name, "vir-check"))
        v->check = !no;
    else if (!strcmp(name, "vir-stats"))
        v->stats = !no;
    else if (!strcmp(name, "vir-vectorize-report"))
        v->vectorize_report = !no;
    else if (!no && !strncmp(name, "vir-ccmp=", 9)) {
        const char *m = name + 9;

        if (!strcmp(m, "all")) {
            v->ccmp = cc::CC_CCMP_ALL;
        } else if (!strcmp(m, "none")) {
            v->ccmp = cc::CC_CCMP_NONE;
        } else {
            v->ccmp = cc::CC_CCMP_SELECT;
        }
        if (v->ccmp == cc::CC_CCMP_SELECT && strcmp(m, "select"))
            job->bad_value_option = a;
    } else if (!no && !strncmp(name, "vir-probe=", 10)) {
        char *end;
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
    else if (!no && !strncmp(name, "vir-functions=", 14))
        v->functions = name + 14;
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

/* what the job's level and options turn on */
VPRIV cc::Optimizations optimization_resolve(const struct driver::Job *job)
{
    bool on[cc::CC_OPTIMIZATION_COUNT];
    bool vir;

    for (int i = 0; i < cc::CC_OPTIMIZATION_COUNT; i++) {
        if (job->optimization[i]) {
            on[i] = job->optimization[i] > 0;
        } else {
            on[i] = job->optimization_level >= driver::optimizations[i].level;
        }
    }
    vir = on[driver::DRIVER_OPT_vir];
    cc::Optimizations result = {
#define X(field, name, level) .field = vir && on[DRIVER_OPT_##field],
        CC_OPTIMIZATIONS(X)
#undef X
    };
    return result;
}

} // namespace driver
