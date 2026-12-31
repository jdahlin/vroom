/*
 * The vas-obj suite: whole-object parity of the assembler with clang -c on small .s files
 * (src/test/vas-obj).  Each NAME.s (NAME.S: preprocessed first) is assembled in process for its target (x86-*.s: x86-64 ELF,
 * win64-*.s: x86_64-w64-mingw32 COFF, winarm64-*.s: aarch64-pc-windows-msvc COFF, the rest: arm64 ELF); NAME.s.object holds clang's object's
 * SHA-256 and size, or `failed` and the FILE:LINE of the errors clang reported (the assembler
 * must fail at the same lines).  `# vas-obj-flags:` lines of the source are clang's target features.
 */
#include "collect.h"
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* cc1as's producer of the clang the -g expectations were made with (clang --version's first line) */
constexpr const char *clang_producer =
    "Ubuntu clang version 23.1.6 "
    "(++20261116013916+5b10d2d74929-1~exp1~20261116133927.96)";

void collect_vas_obj(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/vas-obj", h.source_root);
    common::vector<char *> names;
    for (const char *suffix : {".s", ".S"}) {
        char **found = nullptr;
        int n = directory_names(dir, suffix, &found);
        for (int i = 0; i < n; i++)
            names.push_back(found[i]);
    }
    Collector collector;
    for (char *name : names) {
        /* (the WebAssembly sources are suite vas-obj-wasm's) */
        if (!strncmp(name, "wasm32-", 7) || !strncmp(name, "wasm64-", 7))
            continue;
        char *path = text_format("%s/%s", dir, name);
        const char *target = "--target=aarch64-linux-gnu";
        if (!strncmp(name, "x86-", 4))
            target = "--target=x86_64-linux-gnu";
        if (!strncmp(name, "win64-", 6))
            target = "--target=x86_64-w64-mingw32";
        if (!strncmp(name, "winarm64-", 9))
            target = "--target=aarch64-pc-windows-msvc";
        char *expect = text_format("%s.object", path);
        char *debug_expect = text_format("%s.g.object", path);
        /* (a source whose object names the current directory has the -g object alone) */
        if (file_exists(expect) || !file_exists(debug_expect))
            collector.test(name).source(path).probe(
                {.argv = {"v++", target, "-c", name, "-o", "@OBJECT@"},
                 .format = ProbeFormat::Assembled,
                 .output_file = "@OBJECT@",
                 .expectation = expect});
        char *stack_expect = text_format("%s.noexecstack.object", path);
        if (file_exists(stack_expect))
            collector.test(text_format("%s -Wa,--noexecstack", name))
                .source(path)
                .probe({.argv = {"v++", target,
                                 "-Wa,--fatal-warnings,--noexecstack", "-c",
                                 name, "-o", "@OBJECT@"},
                        .format = ProbeFormat::Assembled,
                        .output_file = "@OBJECT@",
                        .expectation = stack_expect});
        char *marked_expect = text_format("%s.bti.object", path);
        if (file_exists(marked_expect))
            collector.test(text_format("%s -mmark-bti-property", name))
                .source(path)
                .probe({.argv = {"v++", target, "-mmark-bti-property", "-c",
                                 name, "-o", "@OBJECT@"},
                        .format = ProbeFormat::Assembled,
                        .output_file = "@OBJECT@",
                        .expectation = marked_expect});
        /* -g: MC's debug information for an assembler source, with the producer and compilation directory the
           expected object was made with; a source clang rejects has no -g object */
        if (!file_exists(debug_expect))
            continue;
        Test &debug =
            collector.test(text_format("%s -g", name))
                .source(path)
                .probe({.argv = {"v++", target, "-g",
                                 "-fdebug-compilation-dir=/vtest",
                                 "-dwarf-debug-producer", clang_producer, "-c",
                                 name, "-o", "@OBJECT@"},
                        .format = ProbeFormat::Assembled,
                        .output_file = "@OBJECT@",
                        .expectation = debug_expect});
        if (!strcmp(name, "symver.s"))
            debug.xfail("#2142: .symver names are in the symbol table "
                        "before the -g sections' symbols (MC: after)");
    }
    collector_cases("vas-obj", collector, h, o, out);
    free(dir);
}

Suite vas_obj_suite = {
    .name = "vas-obj",
    .covers = "src/arch/a64 src/arch/x64 src/as src/test/vas-obj",
    .about =
        "assembler objects = clang's (SHA-256 checked in), src/test/vas-obj",
    .collect = collect_vas_obj,
    .snapshot = true};
SuiteRegistration vas_obj_registration(&vas_obj_suite);

} // namespace

} // namespace vtest_suite
