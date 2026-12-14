/*
 * The vir-dump and vir-dump-x86 suites: the functions of the C suites (src/test/vcc, gcc-torture, tcc-tests2,
 * c90) dumped as VIR units after the last row of the builder (-fvir-dump-after=canon, doc/PLAN-vir-passes.md P0)
 * and read back by virtest: each unit must parse, verify and print again identically, and run in VIR's
 * interpreter before and after `compact,redundant-extensions` with the same result (virtest --equiv).  One
 * case per source file (aarch64-linux-gnu, or x86_64-linux-gnu for vir-dump-x86); a file the compiler rejects is
 * not a failure here (the suites report those).  The compile and every unit run in a child of this process.
 */
#include "../virtest/virtest.h"
#include "port/tree.h"
#include "port/fd.h"
#include "check.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct DumpContext {
    const char *name = nullptr;
    const char *triple = nullptr;
    char *root = nullptr;
    char *headers = nullptr;
    const char *level = "-O2";
    const char *after = "canon"; /* VTEST_AFTER: the row to dump after */
    const char *save =
        nullptr; /* VTEST_SAVE: keep every unit as DIR/TEST.FUNCTION.vir (virtest --equiv's corpus) */
    CheckCases cases = {};
};

DumpContext aarch64_dump = {.name = "vir-dump", .triple = "aarch64-linux-gnu"};
DumpContext x86_dump = {.name = "vir-dump-x86", .triple = "x86_64-linux-gnu"};

/* virtest on a unit's text: its status and what it printed */
int virtest_unit(const char *text, size_t length, bool equivalence, char **out,
                 char **err)
{
    std::array<char, 4096> scratch = {};
    int fd = port::file_temporary("unit", scratch.data(), scratch.size());
    if (write(fd, text, length) != static_cast<ssize_t>(length)) {
        port::file_temporary_close(fd, scratch.data());
        *out = text_dup("");
        *err = text_dup("cannot write the unit");
        return 2;
    }
    char *path = scratch.data();
    std::array<char *, 6> arguments = {const_cast<char *>("virtest")};
    int count = 1;
    if (equivalence) {
        arguments[static_cast<size_t>(count++)] = const_cast<char *>("--equiv");
        arguments[static_cast<size_t>(count++)] =
            const_cast<char *>("--passes");
        arguments[static_cast<size_t>(count++)] =
            const_cast<char *>("compact,redundant-extensions");
    }
    arguments[static_cast<size_t>(count++)] = path;
    Capture capture;
    capture_begin(&capture);
    int status = virtest::run(count, arguments.data());
    size_t out_length = 0, err_length = 0;
    capture_end(&capture, out, &out_length, err, &err_length);
    port::file_temporary_close(fd, scratch.data());
    free(path);
    return status;
}

char *judge_dump(void *context, int index)
{
    auto *d = static_cast<DumpContext *>(context);
    const char *relative = d->cases.names[index];
    char *source = text_format("%s/src/test/%s", d->root, relative);
    Array<char *> args;
    args.add() = text_format("--target=%s", d->triple);
    args.add() = text_dup(d->level);
    args.add() = text_dup("-nostdinc");
    args.add() = text_format("-I%s/src/test/rt/include", d->root);
    args.add() = text_format("-isystem%s/freestanding", d->headers);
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
        args.add() = text_dup(f);
    args.add() = text_format("-fvir-dump-after=%s", d->after);
    args.add() = text_dup("-S");
    args.add() = text_dup("-o");
    args.add() = text_dup(port::NULL_DEVICE);
    args.add() = source;
    Capture capture;
    capture_begin(&capture);
    char *diagnostics = nullptr;
    int status = compile_capture(d->root, args.v, args.n, &diagnostics);
    char *out = nullptr, *dump = nullptr;
    size_t out_length = 0, dump_length = 0;
    capture_end(&capture, &out, &out_length, &dump, &dump_length);
    if (status)
        return nullptr; /* (rejected: other harnesses report it) */
    char *problems = text_dup("");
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
    if (!problems[0]) {
        free(problems);
        return nullptr;
    }
    return problems;
}

/* the sources of the C suites below src/test */
int run_dump(DumpContext *d, const Host &h, const Options &o)
{
    d->cases.suite = d->name;
    d->root = text_dup(h.source_root);
    d->headers = text_dup(h.headers);
    d->level = o.level;
    if (const char *after = getenv("VTEST_AFTER"))
        d->after = after;
    d->save = getenv("VTEST_SAVE");
    if (d->save) {
        if (!port::tree_make(d->save))
            return 2;
    }
    const std::array<const char *, 4> suites = {"vcc", "gcc-torture",
                                                "tcc-tests2", "c90"};
    const std::array<const char *, 1> suffixes = {".c"};
    for (const char *s : suites) {
        char *directory = text_format("%s/src/test/%s", h.source_root, s);
        Array<char *> files;
        files_below(directory, suffixes.data(), 1, &files);
        for (int i = 0; i < files.n; i++)
            d->cases.names.add() = text_format("%s/%s", s, files[i]);
    }
    d->cases.judge = judge_dump;
    d->cases.context = d;
    d->cases.forked = true;
    return check_run(&d->cases, o);
}

int run_aarch64(const Host &h, const Options &o)
{
    return run_dump(&aarch64_dump, h, o);
}

int run_x86(const Host &h, const Options &o)
{
    return run_dump(&x86_dump, h, o);
}

Suite aarch64_suite = {.name = "vir-dump",
                       .about = "the C suites' functions as VIR units (arm64), "
                                "read back and run before and after passes",
                       .run = run_aarch64};
SuiteRegistration aarch64_registration(&aarch64_suite);
Suite x86_suite = {
    .name = "vir-dump-x86", .about = "the same for x86-64", .run = run_x86};
SuiteRegistration x86_registration(&x86_suite);

} // namespace

} // namespace vtest_suite
