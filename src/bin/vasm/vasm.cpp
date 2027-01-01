/*
 * vasm: assembler driver.  vasm [-o out.o] in.s  (input: preprocessed text)
 *       vasm --target=x86_64-linux-gnu [-o out.o] in.s  (x86-64 AT&T syntax, an ELF object; default is arm64 ELF)
 *       vasm --target=arm64-pc-windows-msvc [-o out.o] in.s  (arm64 for Windows: the same)
 *       vasm --target=x86_64-w64-mingw32 [-o out.o] in.s  (x86-64 for Windows: a COFF object, .seh_* unwind tables)
 *       vasm --target=arm64-apple-macos [-o out.o] in.s  (Apple's syntax, a Mach-O object)
 *       vasm --bench N in.s...  (assemble each file N times, report MB/s)
 */
#include "common/hash.h"
#include "port/clock.h"
#include <algorithm>
#include <array>
#include "port/fd.h"
#include "arch/wasm/as/wasmas.h"
#include "as/as.h"
#include "common/cmdlib.h"
#include "port/command-line-help.h"
#include "common/vector.h"
#include "obj/obj.h"
#include "port/performance-counters.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace vasm
{

static const char *vasm_file_map(const char *path, size_t *n)
{
    int fd = port::file_open_read(path);
    if (fd < 0) {
        perror(path);
        exit(1);
    }
    port::FileStat st{};
    port::file_stat(fd, &st);
    *n = static_cast<size_t>(st.st_size);
    const void *p = "";
    if (*n && !port::file_map_read(fd, *n, &p))
        p = "";
    port::file_close(fd);
    return static_cast<const char *>(p);
}

static constexpr int OptBench = 1, OptTrace = 2, OptTraceAll = 3, OptOutput = 4,
                     OptDebug = 5, OptProducer = 6, OptDwarf = 7, OptTarget = 8;

static constexpr auto vasm_options = std::to_array<common::CmdlibOption>(
    {{.id = OptBench,
      .spelling = "--bench",
      .metavar = "N",
      .description =
          "As the first option, assemble the remaining files N times "
          "and report throughput and a hash.",
      .attached = false},
     {.id = OptTrace,
      .spelling = "--trace",
      .metavar = nullptr,
      .description = "As the first option, enable assembler tracing.",
      .attached = false},
     {.id = OptTraceAll,
      .spelling = "--trace-all",
      .metavar = nullptr,
      .description = "As the first option, enable full assembler tracing.",
      .attached = false},
     {.id = OptOutput,
      .spelling = "-o",
      .metavar = "FILE",
      .description = "Write the object to FILE (default: a.out).",
      .attached = false},
     {.id = OptDebug,
      .spelling = "-g",
      .metavar = nullptr,
      .description = "Record the compilation directory for debug information.",
      .attached = false},
     {.id = OptProducer,
      .spelling = "-dwarf-debug-producer",
      .metavar = "TEXT",
      .description = "Set the DWARF producer string.",
      .attached = false},
     {.id = OptDwarf,
      .spelling = "-gdwarf-",
      .metavar = "N",
      .description = "Select DWARF version 2, 3, 4, or 5.",
      .attached = true},
     {.id = OptTarget,
      .spelling = "--target=",
      .metavar = "TRIPLE",
      .description = "Select arm64 ELF (default), x86-64 ELF, x86-64 Windows "
                     "COFF, Apple arm64 Mach-O, or WebAssembly (when enabled).",
      .attached = true},
     {.id = 0,
      .spelling = nullptr,
      .metavar = nullptr,
      .description = nullptr,
      .attached = false}});

static int vasm_run_benchmark(int repetitions, int file_count, char **files)
{
    as::Context *a = as::as_new();
    obj::ElfObj *o = obj::elf_new();
    /* inputs mapped once and touched, so this measures the assembler */
    const char **ps = static_cast<const char **>(
        calloc(static_cast<size_t>(file_count), sizeof *ps));
    size_t *ns = static_cast<size_t *>(
               calloc(static_cast<size_t>(file_count), sizeof *ns)),
           tin = 0, tout = 0;
    common::vector<uint8_t> buf;
    volatile unsigned sink = 0;
    for (int i = 0; i < file_count; i++) {
        ps[i] = vasm_file_map(files[i], &ns[i]);
        for (size_t j = 0; j < ns[i]; j += 4096)
            sink += static_cast<unsigned char>(ps[i][j]);
    }
    double best = 1e9;
    port::Perf vbest = {.ins = ~0ull, .cyc = ~0ull};
    uint64_t h = common::fnv1a_seed;
    for (int r = 0; r < repetitions; r++) {
        double t0 = port::clock_seconds();
        port::Perf v0 = port::performance_now();
        for (int i = 0; i < file_count; i++) {
            const char *msg{};
            if (as::run(a, o, ps[i], ns[i], files[i], &msg)) {
                fprintf(stderr, "%s\n", msg);
                return 1;
            }
            size_t k = obj::elf_finish(o);
            buf.resize_for_overwrite(k);
            obj::elf_emit(o, buf.data());
            if (!r) {
                tin += ns[i];
                tout += k;
                h = common::hash_fnv1a(buf.data(), k, h);
            }
        }
        v0 = port::performance_subtract(port::performance_now(), v0);
        if (r) { /* the first pass also hashes the objects */
            vbest.ins = std::min(v0.ins, vbest.ins);
            vbest.cyc = std::min(v0.cyc, vbest.cyc);
        }
        double t = port::clock_seconds() - t0;
        best = std::min(t, best);
    }
    uint64_t st{}, sb{};
    as::statistics_get(a, &st, &sb);
    st /= static_cast<uint64_t>(repetitions);
    sb /= static_cast<uint64_t>(repetitions);
    printf("%.3f ms/pass (best of %d): in %zu B %.1f MB/s, out %zu B %.1f "
           "MB/s, %llu statements %.1f M/s, %.1f MB/s expanded\n",
           best * 1e3, repetitions, tin, tin / best / 1e6, tout,
           tout / best / 1e6, static_cast<unsigned long long>(st),
           st / best / 1e6, sb / best / 1e6);
    printf("perf: %llu instructions, %llu cycles (min of %d passes after "
           "the first)\nhash: %016llx\n",
           static_cast<unsigned long long>(vbest.ins),
           static_cast<unsigned long long>(vbest.cyc), repetitions - 1,
           static_cast<unsigned long long>(h));
    return 0;
}

static int run(int argc, char **argv)
{
    const char *out = "a.out", *in = nullptr, *value{};
    static std::array<char, 4096> debug_directory;
    int mode =
        common::cmdlib_match(vasm_options.data(), argc - 1, argv + 1, &value);
    if (mode == OptBench) {
        int repetitions = atoi(value);
        if (repetitions)
            return vasm_run_benchmark(repetitions, argc - 3, argv + 3);
    }
    if (mode == OptTrace || mode == OptTraceAll) {
        if (mode == OptTrace) {
            as::trace_level = 1;
        } else {
            as::trace_level = 2;
        }
        argv++;
        argc--;
    }
    as::Context *a = as::as_new();
    obj::ElfObj *o = obj::elf_new();
    int macho = 0;
    bool wasm = false;
    wasm::AssembleOptions wasm_options;
    for (int i = 1; i < argc; i++) {
        int option = common::cmdlib_match(vasm_options.data(), argc - i,
                                          argv + i, &value);
        if (!strcmp(argv[i], "--help")) {
            port::cmdlib_print_help(
                "Usage: vasm [OPTIONS] INPUT\n       vasm --bench N FILE...",
                vasm_options.data());
            return 0;
        }
        if (option == OptOutput)
            out = argv[++i];
        else if (option == OptDebug)
            as::debug_directory_set(
                a, port::path_current_directory(debug_directory.data(),
                                                sizeof debug_directory));
        else if (option == OptProducer)
            as::dwarf_producer_set(a, argv[++i]);
        else if (option == OptDwarf && value[0] >= '2' && value[0] <= '5' &&
                 !value[1])
            as::dwarf_version_set(a, value[0] - '0');
        else if (option == OptTarget && !strncmp(value, "wasm", 4)) {
            /* LLVM's wasm syntax to a wasm object (arch/wasm/as) */
            wasm = true;
            wasm_options.wasm32 = !strncmp(value, "wasm32", 6);
            wasm_options.emscripten = strstr(value, "emscripten") != nullptr;
        } else if (option == OptTarget && !strncmp(value, "x86_64", 6)) {
            obj::elf_set_machine(o, obj::EmX8664);
            if (strstr(argv[i], "mingw") ||
                strstr(argv[i],
                       "windows")) /* x86_64-w64-mingw32: a COFF object */
                obj::set_format(o, obj::ObjCoff);
        } else if (option == OptTarget && strstr(argv[i], "windows")) {
            obj::set_format(o, obj::ObjCoff); /* arm64-pc-windows-msvc */
            obj::set_coff_msvc(o, 1);
        } else if (option == OptTarget &&
                   (strstr(argv[i], "darwin") || strstr(argv[i], "apple") ||
                    strstr(argv[i], "macos")))
            macho = 1;
        else
            in = argv[i];
    }
    if (!in) {
        fprintf(
            stderr,
            "usage: vasm "
            "[--target=wasm32-...|wasm64-...|arm64-apple-macos|x86_64-linux-"
            "gnu|x86_64-w64-mingw32] [-g [-dwarf-debug-producer "
            "S]] [-gdwarf-N] [-o out.o] in.s\n");
        return 2;
    }
    size_t n{};
    const char *p = vasm_file_map(in, &n);
    const char *msg{};
    if (wasm) {
        uint8_t *object{};
        size_t object_size{};
        std::array<char, 512> error{};
        if (wasm::assemble_with(p, n, wasm_options, &object, &object_size,
                                error.data(), error.size())) {
            fprintf(stderr, "%s: %s\n", in, error.data());
            return 1;
        }
        FILE *f = fopen(out, "wb");
        if (!f || fwrite(object, 1, object_size, f) != object_size ||
            fclose(f)) {
            perror(out);
            return 1;
        }
        free(object);
        return 0;
    }
    if (macho) {
        /* Apple's dialect, as v++ -c for a Darwin target: back to ours, then the Mach-O writer */
        size_t dn{};
        char *d = as::macho_dialect_translate(p, n, &dn);
        obj::set_format(o, obj::ObjMachO);
        if (as::run(a, o, d, dn, in, &msg)) {
            fprintf(stderr, "%s\n", msg);
            return 1;
        }
        size_t on = obj::macho_finish(o);
        if (!on || o->has_err) {
            const char *selected{};
            if (o->err[0]) {
                selected = o->err.data();
            } else {
                selected = "cannot lay out the object";
            }
            fprintf(stderr, "%s: %s\n", in, selected);
            return 1;
        }
        auto *ob = static_cast<uint8_t *>(malloc(on));
        FILE *f = fopen(out, "wb");
        if (!ob)
            return 1;
        obj::macho_emit(o, ob);
        if (!f || fwrite(ob, 1, on, f) != on || fclose(f)) {
            perror(out);
            return 1;
        }
        free(ob);
        free(d);
        return 0;
    }
    if (as::run(a, o, p, n, in, &msg)) {
        fprintf(stderr, "%s\n", msg);
        return 1;
    }
    if (obj::elf_write_file(o, out)) {
        fprintf(stderr, "%s: %s\n", in, o->err.data());
        return 1;
    }
    return 0;
}

} // namespace vasm

int main(int argc, char **argv)
{
    return vasm::run(argc, argv);
}
