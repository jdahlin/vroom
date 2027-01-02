/*
 * The vir-equiv and vir-equiv-a64 suites: every pass of the compiler's pass table checked on the functions of the C
 * and C++ suites (doc/PLAN-invariants.md IV9).  A case is a source file, compiled with -fvir-dump-after=all for
 * x86-64 or arm64 Linux at the level given by -O: each function's VIR after each row that ran.  Where a row changed
 * the function, VIR's interpreter runs it as it was and as it is on the same arguments and memory
 * (virtest::equiv_dump): the calls, volatile accesses, results and bytes written outside the frame must be equal.
 *
 * No pass is named here: a new row of the table (codegen/vir/pass-table.cpp) is checked from the day it is added.
 * A run of vir-equiv over every source (no name given) also fails for a row that has no function it changed and the
 * interpreter could compare: such a pass is not tested, and needs a source in src/test/vir-shape that it changes.
 * (The rows on x86's own instructions and on asm statements, which the interpreter does not run, need only the change:
 * opaque_row.)  A source v++ rejects at these flags is not a failure (its own suite reports that).
 */
#include "common/fail.h"
#include "../virtest/virtest.h"
#include "check.h"
#include "collector.h"
#include "collect.h"
#include "port/fd.h"
#include "port/thread.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct EquivContext {
    const char *name = nullptr, *triple = nullptr;
    char *root = nullptr, *headers = nullptr;
    const char *level = "-O2";
    common::vector<char *> flags; /* --vflags */
    port::Mutex lock = PORT_MUTEX_INIT;
    virtest::PassResults results = {}; /* of the whole run (under lock) */
    int rejected = 0;                  /* (under lock) */
};

EquivContext x86_equiv = {.name = "vir-equiv", .triple = "x86_64-linux-gnu"};
EquivContext a64_equiv = {.name = "vir-equiv-a64",
                          .triple = "aarch64-linux-gnu"};

/* the rows whose changes are to x86 instructions (Op::X86), which the interpreter does not model: a run that
   reaches one is not compared, so they need a function they change, not one shown equal.  lane-moves-joined takes
   apart the joins that x86-operators makes; its pass is compared in the row lane-moves.  inline-found puts bodies
   in place of calls, which the interpreter's stubs cannot follow.  sorted-table rewrites by the contents of a
   constant table, which the compiler knows and the interpreter does not: a run that reads a symbol is not
   compared for it (its run tests are vcc/sorted_table_search and cxx/run/sorted-table-search) */
bool opaque_row(const char *name)
{
    return !strcmp(name, "sorted-table") || !strcmp(name, "x86-operators") ||
           !strcmp(name, "x86-vector-elements") ||
           !strcmp(name, "x86-vector-elements-below-o2") ||
           !strcmp(name, "lane-moves-joined") ||
           !strcmp(name, "inline-found") || !strcmp(name, "late-errors");
}

void results_add(virtest::PassResults *to, const virtest::PassResults &from)
{
    for (uint32_t i = 0; i < from.count; i++) {
        const virtest::PassResult &r = from.pass[i];
        uint32_t k = 0;
        while (k < to->count &&
               strcmp(to->pass[k].name.data(), r.name.data()) != 0)
            k++;
        if (k == to->count) {
            if (k == to->pass.size())
                VBUG("more pass rows than PassResults holds");
            to->pass[to->count++] = r;
            continue;
        }
        to->pass[k].functions += r.functions;
        to->pass[k].changed += r.changed;
        to->pass[k].equal += r.equal;
        to->pass[k].failed += r.failed;
    }
}

char *judge_equiv(void *context, const Instance &instance)
{
    auto *d = static_cast<EquivContext *>(context);
    const char *relative = instance.test;
    char *source = text_format("%s/src/test/%s", d->root, relative);
    size_t length = strlen(relative);
    bool cxx = length > 4 && !strcmp(relative + length - 4, ".cpp");
    common::vector<char *> args;
    args.push_back(text_format("--target=%s", d->triple));
    args.push_back(text_dup(d->level));
    args.push_back(text_dup("-nostdinc"));
    args.push_back(text_format("-I%s/src/test/rt/include", d->root));
    args.push_back(text_format("-isystem%s/freestanding", d->headers));
    for (const char *f :
         {"-fno-PIE", "-w", "-fno-strict-aliasing", "-ffp-contract=off"})
        args.push_back(text_dup(f));
    if (cxx) {
        args.push_back(text_dup("-std=c++20"));
        size_t size = 0;
        if (char *text = file_text(source, &size)) {
            const char *program_path = source;
            run_flag_words(text, program_path, &args);
            free(text);
        }
    } else {
        for (const char *f :
             {"-Wno-error=implicit-function-declaration",
              "-Wno-error=implicit-int", "-Wno-error=int-conversion",
              "-Wno-error=incompatible-pointer-types", "-Wno-error=return-type",
              "-Wno-error=incompatible-function-pointer-types"})
            args.push_back(text_dup(f));
    }
    for (int i = 0; i < std::ssize(d->flags); i++)
        args.push_back(text_dup(d->flags[i]));
    for (const char *f : {"-fvir-dump-after=all", "-fvir-dump-only", "-S", "-o",
                          port::NULL_DEVICE})
        args.push_back(text_dup(f));
    args.push_back(source);
    char *dump = nullptr;
    int status = compile_capture(d->root, args.data(),
                                 static_cast<int>(args.size()), &dump);
    for (int i = 0; i < std::ssize(args); i++)
        free(args[i]);
    char *why = nullptr;
    if (!status) {
        virtest::PassResults results = {};
        size_t why_length = 0;
        FILE *out = open_memstream(&why, &why_length);
        virtest::equiv_dump(dump, strlen(dump), 8, &results, out);
        fclose(out);
        port::mutex_lock(&d->lock);
        results_add(&d->results, results);
        port::mutex_unlock(&d->lock);
        if (why_length > 2000)
            why[2000] = 0;
    } else {
        port::mutex_lock(&d->lock);
        d->rejected++;
        port::mutex_unlock(&d->lock);
    }
    free(dump);
    if (why && !why[0]) {
        free(why);
        why = nullptr;
    }
    return why;
}

int run_equiv(EquivContext *d, const Host &h, const Options &o)
{
    Collector collector;
    d->root = text_dup(h.source_root);
    d->headers = text_dup(h.headers);
    d->level = o.level;
    d->flags = o.vflags;
    const std::array<const char *, 7> suites = {
        "vcc",       "gcc-torture", "tcc-tests2", "c90",
        "vir-shape", "vectorize",   "cxx/run"};
    const std::array<const char *, 2> suffixes = {".c", ".cpp"};
    int source_count = 0;
    for (const char *s : suites) {
        char *directory = text_format("%s/src/test/%s", h.source_root, s);
        common::vector<char *> files;
        files_below(directory, suffixes.data(), 2, &files);
        for (int i = 0; i < std::ssize(files); i++)
            collector.test(text_format("%s/%s", s, files[i]));
        source_count += static_cast<int>(std::ssize(files));
        free(directory);
    }
    int status = collector_run(d->name, collector, judge_equiv, d, o, false);
    if (o.list)
        return status;
    bool whole = o.filters.empty() && o.nodes.empty() && !o.failed_only;
    if (whole && !d->results.count) {
        printf("FAIL %s: v++ rejected every source, nothing was compared\n",
               d->name);
        status = 1;
    }
    /* (some sources are errors, or for another target; were most of them, little is compared) */
    if (whole && d->rejected > source_count / 10) {
        printf("FAIL %s: v++ rejected %d of %d sources\n", d->name, d->rejected,
               source_count);
        status = 1;
    }
    for (uint32_t i = 0; i < d->results.count; i++) {
        const virtest::PassResult &r = d->results.pass[i];
        bool untested = !r.equal && strcmp(r.name.data(), "canon") != 0;
        if (opaque_row(r.name.data()))
            untested = !r.changed;
        /* (it rounds a sum twice that was rounded once, as the source allows: equal only where nothing is
           rounded, which src/test/vir/pass/fused-chains runs) */
        if (!strcmp(r.name.data(), "fused-chains"))
            untested = false;
        /* (only a function that is optimized leaves a question open, or an operand for what inlining finds) */
        if (!strcmp(d->level, "-O0") &&
            (!strcmp(r.name.data(), "constant-questions") ||
             !strcmp(r.name.data(), "late-errors")))
            untested = false;
        if (whole)
            printf("%s: %-30s %7u functions, %6u changed, %6u equal, %u "
                   "failed\n",
                   d->name, r.name.data(), r.functions, r.changed, r.equal,
                   r.failed);
        /* (some rows do nothing on arm64, and none works there alone) */
        if (whole && d == &x86_equiv && untested) {
            printf("FAIL %s at %s: no function of the suites shows that it "
                   "keeps what a function does\n",
                   r.name.data(), d->level);
            status = 1;
        }
    }
    if (whole)
        printf("%s: %d sources rejected\n", d->name, d->rejected);
    return status;
}

int run_x86(const Host &h, const Options &o)
{
    return run_equiv(&x86_equiv, h, o);
}

int run_a64(const Host &h, const Options &o)
{
    return run_equiv(&a64_equiv, h, o);
}

Suite x86_suite = {.name = "vir-equiv",
                   .covers = "src/vir",
                   .about = "every pass on VIR: the suites' functions run the "
                            "same before and after it (x86-64)",
                   .run = run_x86};
SuiteRegistration x86_registration(&x86_suite);
Suite a64_suite = {.name = "vir-equiv-a64",
                   .covers = "src/vir",
                   .about = "the same for arm64",
                   .run = run_a64};
SuiteRegistration a64_registration(&a64_suite);

} // namespace

} // namespace vtest_suite
