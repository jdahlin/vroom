/*
 * The vir-roundtrip and vir-roundtrip-x86 suites: the functions of the C suites (src/test/vcc, gcc-torture, tcc-tests2,
 * c90) dumped as VIR units after the last row of the builder (-fvir-dump-after=canon, doc/PLAN-vir-passes.md P0)
 * and read back by virtest: each unit must parse, verify and print again identically, and run in VIR's
 * interpreter before and after `compact,redundant-extensions` with the same result (virtest --equiv).  One
 * case per source file (aarch64-linux-gnu, or x86_64-linux-gnu for vir-roundtrip-x86); a file the compiler rejects is
 * not a failure here (the suites report those).  The cases are the sources of vir-roundtrip-corpus-{a64,x64}.h: the
 * fewest that between them have every (op, type, flags) triple the C suites produce (--coverage FILE with -j 1
 * writes the list again; --full runs every source).  Cases run in this process, on the pool.
 */
#include "../virtest/virtest.h"
#include "vir-roundtrip-corpus-a64.h"
#include "vir-roundtrip-corpus-x64.h"
#include "port/tree.h"
#include "port/fd.h"
#include "check.h"
#include "collector.h"
#include "option.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
/* (after the headers: vir/module.h imports a module that has their
   declarations too) */
#include "vir-coverage.h"

namespace vtest_suite
{

namespace
{

OptionSpec after_option = {.key = "vir-roundtrip.after",
                           .about = "the pass the units are dumped after",
                           .is_text = true,
                           .initial = "canon"};
OptionRegistration after_option_registration(&after_option);

OptionSpec save_option = {.key = "vir-roundtrip.save",
                          .about = "keep each unit as DIR/TEST.FUNCTION.vir",
                          .is_text = true,
                          .initial = ""};
OptionRegistration save_option_registration(&save_option);

struct DumpContext {
    const char *coverage = nullptr; /* --coverage FILE */
    bool full = false;              /* --full */
    const char *const *corpus =
        nullptr; /* the sources that cover every triple (empty: all) */
    size_t corpus_count = 0;
    const char *name = nullptr;
    const char *triple = nullptr;
    char *root = nullptr;
    char *headers = nullptr;
    const char *level = "-O2";
    const char *after = nullptr; /* the row to dump after */
    const char *save = nullptr;  /* null, or virtest --equiv's corpus */
};

DumpContext aarch64_dump = {.corpus = vir_roundtrip_corpus_a64.data(),
                            .corpus_count = vir_roundtrip_corpus_a64.size(),
                            .name = "vir-roundtrip",
                            .triple = "aarch64-linux-gnu"};
DumpContext x86_dump = {.corpus = vir_roundtrip_corpus_x64.data(),
                        .corpus_count = vir_roundtrip_corpus_x64.size(),
                        .name = "vir-roundtrip-x86",
                        .triple = "x86_64-linux-gnu"};

/* what virtest prints goes to memory streams of the call's own, so cases run side by side on the pool */
/* virtest on a unit's text: its status and what it printed */
int virtest_unit(const char *text, size_t length, bool equivalence, char **out,
                 char **err)
{
    *out = text_dup("");
    *err = text_dup("");
    std::array<char *, 8> arguments = {const_cast<char *>("virtest")};
    int count = 1;
    if (equivalence) {
        arguments[static_cast<size_t>(count++)] = const_cast<char *>("--equiv");
        arguments[static_cast<size_t>(count++)] =
            const_cast<char *>("--passes");
        arguments[static_cast<size_t>(count++)] =
            const_cast<char *>("compact,redundant-extensions");
        arguments[static_cast<size_t>(count++)] = const_cast<char *>("--seeds");
        arguments[static_cast<size_t>(count++)] = const_cast<char *>("1");
    }
    arguments[static_cast<size_t>(count++)] = const_cast<char *>("unit.vir");
    char *out_text = nullptr, *err_text = nullptr;
    size_t out_size = 0, err_size = 0;
    FILE *out_stream = open_memstream(&out_text, &out_size);
    FILE *err_stream = open_memstream(&err_text, &err_size);
    int status = virtest::run_text(count, arguments.data(), text, length,
                                   out_stream, err_stream);
    fclose(out_stream);
    fclose(err_stream);
    free(*out);
    free(*err);
    *out = out_text;
    *err = err_text;
    return status;
}

char *judge_dump(void *context, const Instance &instance)
{
    auto *d = static_cast<DumpContext *>(context);
    const char *relative = instance.test;
    char *source = text_format("%s/src/test/%s", d->root, relative);
    common::vector<char *> args;
    args.push_back(text_format("--target=%s", d->triple));
    args.push_back(text_dup(d->level));
    args.push_back(text_dup("-nostdinc"));
    args.push_back(text_format("-I%s/src/test/rt/include", d->root));
    args.push_back(text_format("-isystem%s/freestanding", d->headers));
    const std::array<const char *, 10> lenient = {
        "-fno-PIE",
        "-w",
        "-Wno-error=implicit-function-declaration",
        "-Wno-error=implicit-int",
        "-Wno-error=int-conversion",
        "-Wno-error=incompatible-pointer-types",
        "-Wno-error=return-type",
        "-Wno-error=incompatible-function-pointer-types",
        "-fno-strict-aliasing",
        "-ffp-contract=off"};
    for (const char *f : lenient)
        args.push_back(text_dup(f));
    args.push_back(text_format("-fvir-dump-after=%s", d->after));
    args.push_back(text_dup("-fvir-dump-only"));
    args.push_back(text_dup("-S"));
    args.push_back(text_dup("-o"));
    args.push_back(text_dup(port::NULL_DEVICE));
    args.push_back(source);
    /* (the job's own descriptors: the dump and the diagnostics come back together, in order) */
    char *dump = nullptr;
    int status = compile_capture(d->root, args.data(),
                                 static_cast<int>(args.size()), &dump);
    if (status)
        return nullptr; /* (rejected: other harnesses report it) */
    char *problems = text_dup("");
    bool added = false;
    for (char *at = strstr(dump, "; function "); at;) {
        char *name = at + 11;
        char *space = strchr(name, ' ');
        char *line_end = strchr(name, '\n');
        if (!space || !line_end)
            break;
        char *function =
            static_cast<char *>(malloc(static_cast<size_t>(space - name) + 1));
        memcpy(function, name, static_cast<size_t>(space - name));
        function[space - name] = 0;
        char *body = line_end + 1;
        char *next = strstr(body, "\n; function ");
        char *close_brace = strstr(body, "\n}\n");
        size_t length = strlen(body);
        if (close_brace && (!next || close_brace < next))
            length = static_cast<size_t>(close_brace - body) + 3;
        else if (next)
            length = static_cast<size_t>(next - body) + 1;
        if (!strncmp(body, "}\n", 2))
            length = 2;
        if (d->save) {
            char *flat = text_format("%s.%s", relative, function);
            for (char *c = flat; *c; c++)
                if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                      (*c >= '0' && *c <= '9') || *c == '_' || *c == '.' ||
                      *c == '-'))
                    *c = '_';
            char *file = text_format("%s/%s.vir", d->save, flat);
            if (FILE *f = fopen(file, "wb")) {
                fwrite(body, 1, length, f);
                fclose(f);
            }
            free(file);
            free(flat);
        }
        if (d->coverage) {
            added = coverage_add(body, length) || added;
            free(function);
            at = next;
            if (at)
                at++;
            continue;
        }
        char *uout = nullptr, *uerr = nullptr;
        int unit_status = virtest_unit(body, length, false, &uout, &uerr);
        const char *stage = nullptr;
        if (unit_status) {
            stage = "read back";
        } else {
            unit_status = virtest_unit(body, length, true, &uout, &uerr);
            if (unit_status)
                stage = "equiv";
        }
        if (stage) {
            char *more = text_format("%s%s %s: %.400s%.200s\n", problems,
                                     function, stage, uout, uerr);
            free(problems);
            problems = more;
        }
        free(function);
        at = next;
        if (at)
            at++; /* past the newline */
    }
    if (added && coverage_state().chosen_count < coverage_state().chosen.size())
        coverage_state().chosen[coverage_state().chosen_count++] = relative;
    if (!problems[0]) {
        free(problems);
        return nullptr;
    }
    return problems;
}

/* the sources of the C suites below src/test */
int run_dump(DumpContext *d, const Host &h, const Options &o)
{
    Collector collector;
    int sources = 0;
    d->root = text_dup(h.source_root);
    d->headers = text_dup(h.headers);
    d->level = o.level;
    d->coverage = o.coverage;
    d->full = o.full;
    d->after = option_text("vir-roundtrip.after");
    if (*option_text("vir-roundtrip.save")) {
        d->save = option_text("vir-roundtrip.save");
        if (!port::tree_make(d->save))
            return 2;
    }
    const std::array<const char *, 4> suites = {"vcc", "gcc-torture",
                                                "tcc-tests2", "c90"};
    const std::array<const char *, 1> suffixes = {".c"};
    for (const char *s : suites) {
        char *directory = text_format("%s/src/test/%s", h.source_root, s);
        common::vector<char *> files;
        files_below(directory, suffixes.data(), 1, &files);
        for (int i = 0; i < std::ssize(files); i++) {
            char *name = text_format("%s/%s", s, files[i]);
            bool wanted = !d->corpus_count || d->full || d->coverage;
            for (size_t k = 0; k < d->corpus_count && !wanted; k++)
                wanted = !strcmp(d->corpus[k], name);
            if (wanted) {
                collector.test(name);
                sources++;
            }
        }
    }
    int status = collector_run(d->name, collector, judge_dump, d, o, false);
    if (const char *out = d->coverage) {
        if (FILE *f = fopen(out, "wb")) {
            for (size_t k = 0; k < coverage_state().chosen_count; k++)
                fprintf(f, "    \"%s\",\n", coverage_state().chosen[k]);
            fclose(f);
        }
        fprintf(stderr,
                "vir-roundtrip: %zu of %d sources cover %zu (op, type, flags) "
                "triples\n",
                coverage_state().chosen_count, sources,
                coverage_state().seen_count);
    }
    return status;
}

int run_aarch64(const Host &h, const Options &o)
{
    return run_dump(&aarch64_dump, h, o);
}

int run_x86(const Host &h, const Options &o)
{
    return run_dump(&x86_dump, h, o);
}

Suite aarch64_suite = {.name = "vir-roundtrip",
                       .covers = "src/vir",
                       .about = "the C suites' functions as VIR units (arm64), "
                                "read back and run before and after passes",
                       .run = run_aarch64};
SuiteRegistration aarch64_registration(&aarch64_suite);
Suite x86_suite = {.name = "vir-roundtrip-x86",
                   .covers = "src/arch/x64 src/vir",
                   .about = "the same for x86-64",
                   .run = run_x86};
SuiteRegistration x86_registration(&x86_suite);

} // namespace

} // namespace vtest_suite
