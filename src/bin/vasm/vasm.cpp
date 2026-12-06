/*
 * vasm: assembler driver.  vasm [-o out.o] in.s  (input: preprocessed text)
 *       vasm --target=x86_64-linux-gnu [-o out.o] in.s  (x86-64 AT&T syntax, an ELF object; default is arm64 ELF)
 *       vasm --target=x86_64-w64-mingw32 [-o out.o] in.s  (x86-64 for Windows: a COFF object, .seh_* unwind tables)
 *       vasm --target=wasm64-unknown-emscripten [-o out.o] in.s  (LLVM's wasm syntax; only with make VCC_WASM=1)
 *       vasm --target=arm64-apple-macos [-o out.o] in.s  (Apple's syntax, a Mach-O object)
 *       vasm --bench N in.s...  (assemble each file N times, report MB/s)
 */
#include <array>
#include "as/as.h"
#include "common/cmdlib.h"
#ifdef VCC_WASM
#include "arch/wasm/as/wasmas.h"
#endif
#include "obj/obj.h"
#include "port/performance-counters.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *vasm_file_map(const char *path, size_t *n)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror(path);
        exit(1);
    }
    struct stat st;
    fstat(fd, &st);
    *n = static_cast<size_t>(st.st_size);
    const char *p = static_cast<const char *>(
        *n ? mmap(nullptr, *n, PROT_READ, MAP_PRIVATE, fd, 0) : "");
    close(fd);
    return p;
}

static double vasm_clock_seconds()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

enum vasm_option {
    OPT_BENCH = 1,
    OPT_TRACE,
    OPT_TRACE_ALL,
    OPT_OUTPUT,
    OPT_DEBUG,
    OPT_PRODUCER,
    OPT_DWARF,
    OPT_TARGET
};

static const common::cmdlib_option vasm_options[] = {
    {.id = OPT_BENCH,
     .spelling = "--bench",
     .metavar = "N",
     .description = "As the first option, assemble the remaining files N times "
                    "and report throughput and a hash.",
     .attached = false},
    {.id = OPT_TRACE,
     .spelling = "--trace",
     .metavar = nullptr,
     .description = "As the first option, enable assembler tracing.",
     .attached = false},
    {.id = OPT_TRACE_ALL,
     .spelling = "--trace-all",
     .metavar = nullptr,
     .description = "As the first option, enable full assembler tracing.",
     .attached = false},
    {.id = OPT_OUTPUT,
     .spelling = "-o",
     .metavar = "FILE",
     .description = "Write the object to FILE (default: a.out).",
     .attached = false},
    {.id = OPT_DEBUG,
     .spelling = "-g",
     .metavar = nullptr,
     .description = "Record the compilation directory for debug information.",
     .attached = false},
    {.id = OPT_PRODUCER,
     .spelling = "-dwarf-debug-producer",
     .metavar = "TEXT",
     .description = "Set the DWARF producer string.",
     .attached = false},
    {.id = OPT_DWARF,
     .spelling = "-gdwarf-",
     .metavar = "N",
     .description = "Select DWARF version 2, 3, 4, or 5.",
     .attached = true},
    {.id = OPT_TARGET,
     .spelling = "--target=",
     .metavar = "TRIPLE",
     .description = "Select arm64 ELF (default), x86-64 ELF, x86-64 Windows "
                    "COFF, Apple arm64 Mach-O, or WebAssembly (when enabled).",
     .attached = true},
    {.id = 0,
     .spelling = nullptr,
     .metavar = nullptr,
     .description = nullptr,
     .attached = false}};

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
    static uint8_t *buf;
    static size_t cap;
    volatile unsigned sink = 0;
    for (int i = 0; i < file_count; i++) {
        ps[i] = vasm_file_map(files[i], &ns[i]);
        for (size_t j = 0; j < ns[i]; j += 4096)
            sink += static_cast<unsigned char>(ps[i][j]);
    }
    double best = 1e9;
    port::Perf vbest = {.ins = ~0ull, .cyc = ~0ull};
    uint64_t h = 1469598103934665603ull;
    for (int r = 0; r < repetitions; r++) {
        double t0 = vasm_clock_seconds();
        port::Perf v0 = port::performance_now();
        for (int i = 0; i < file_count; i++) {
            const char *msg;
            if (as::run(a, o, ps[i], ns[i], files[i], &msg)) {
                fprintf(stderr, "%s\n", msg);
                return 1;
            }
            size_t k = obj::elf_finish(o);
            if (k > cap) {
                cap = k * 2;
                buf = static_cast<uint8_t *>(realloc(buf, cap));
            }
            obj::elf_emit(o, buf);
            if (!r) {
                tin += ns[i];
                tout += k;
                for (size_t b = 0; b < k; b++)
                    h = (h ^ buf[b]) * 1099511628211ull;
            }
        }
        v0 = port::performance_subtract(port::performance_now(), v0);
        if (r) { /* the first pass also hashes the objects */
            if (v0.ins < vbest.ins) {
                vbest.ins = v0.ins;
            }
            if (v0.cyc < vbest.cyc) {
                vbest.cyc = v0.cyc;
            }
        }
        double t = vasm_clock_seconds() - t0;
        if (t < best)
            best = t;
    }
    uint64_t st, sb;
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

int main(int argc, char **argv)
{
    const char *out = "a.out", *in = nullptr, *value;
    static std::array<char, 4096> debug_directory;
    int mode = common::cmdlib_match(vasm_options, argc - 1, argv + 1, &value);
    if (mode == OPT_BENCH) {
        int repetitions = atoi(value);
        if (repetitions)
            return vasm_run_benchmark(repetitions, argc - 3, argv + 3);
    }
    if (mode == OPT_TRACE || mode == OPT_TRACE_ALL) {
        if (mode == OPT_TRACE) {
            as::trace_level = 1;
        } else {
            as::trace_level = 2;
        }
        argv++;
        argc--;
    }
    as::Context *a = as::as_new();
    obj::ElfObj *o = obj::elf_new();
    int wasm = 0, macho = 0;
    for (int i = 1; i < argc; i++) {
        int option =
            common::cmdlib_match(vasm_options, argc - i, argv + i, &value);
        if (!strcmp(argv[i], "--help")) {
            common::cmdlib_print_help(
                "Usage: vasm [OPTIONS] INPUT\n       vasm --bench N FILE...",
                vasm_options);
            return 0;
        } else if (option == OPT_OUTPUT)
            out = argv[++i];
        else if (option == OPT_DEBUG)
            as::debug_directory_set(
                a, getcwd(debug_directory.data(), sizeof debug_directory));
        else if (option == OPT_PRODUCER)
            as::dwarf_producer_set(a, argv[++i]);
        else if (option == OPT_DWARF && value[0] >= '2' && value[0] <= '5' &&
                 !value[1])
            as::dwarf_version_set(a, value[0] - '0');
        else if (option == OPT_TARGET && !strncmp(value, "wasm", 4)) {
            if (strncmp(value + 4, "32", 2)) {
                wasm = 64;
            } else {
                wasm = 32;
            }
        } else if (option == OPT_TARGET && !strncmp(value, "x86_64", 6)) {
            obj::elf_set_machine(o, obj::EM_X86_64);
            if (strstr(argv[i], "mingw") ||
                strstr(argv[i],
                       "windows")) /* x86_64-w64-mingw32: a COFF object */
                obj::set_format(o, obj::OBJ_COFF);
        } else if (option == OPT_TARGET &&
                   (strstr(argv[i], "darwin") || strstr(argv[i], "apple") ||
                    strstr(argv[i], "macos")))
            macho = 1;
        else
            in = argv[i];
    }
    if (!in) {
        fprintf(stderr, "usage: vasm "
                        "[--target=wasm64-...|arm64-apple-macos|x86_64-linux-"
                        "gnu|x86_64-w64-mingw32] [-g [-dwarf-debug-producer "
                        "S]] [-gdwarf-N] [-o out.o] in.s\n");
        return 2;
    }
    size_t n;
    const char *p = vasm_file_map(in, &n);
    const char *msg;
#ifndef VCC_WASM
    if (wasm) {
        fprintf(stderr, "vcc: error: this build has no WebAssembly support "
                        "(make VCC_WASM=1)\n");
        return 1;
    }
#else
    if (wasm) {
        /* LLVM's wasm .s to a wasm object (arch/wasm/as, platform/wasm) */
        uint8_t *ob;
        size_t on;
        char err[512];
        if (wasm_assemble(p, n, wasm == 32, &ob, &on, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", in, err);
            return 1;
        }
        FILE *f = fopen(out, "wb");
        if (!f || fwrite(ob, 1, on, f) != on || fclose(f)) {
            perror(out);
            return 1;
        }
        free(ob);
        return 0;
    }
#endif
    if (macho) {
        /* Apple's dialect, as vpp -c for a Darwin target: back to ours, then the Mach-O writer */
        size_t dn;
        char *d = as::macho_dialect_translate(p, n, &dn);
        if (as::run(a, o, d, dn, in, &msg)) {
            fprintf(stderr, "%s\n", msg);
            return 1;
        }
        size_t on = obj::macho_finish(o);
        if (!on || o->has_err) {
            const char *selected;
            if (o->err[0]) {
                selected = o->err;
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
        fprintf(stderr, "%s: %s\n", in, o->err);
        return 1;
    }
    return 0;
}
