/*
 * The WebAssembly targets of `vtest SUITE --target wasm32|wasm64` (doc/PLAN-wasm.md W3): programs for
 * wasm32-unknown-emscripten and wasm64-unknown-emscripten, linked as emscripten's standalone modules (`_start`,
 * WASI imports, no JavaScript of emscripten's) against the sysroot that `src/scripts/fetch-testsuites.sh
 * emscripten` builds in work/emscripten, and run by work/node through src/test/rt/wasm-run.mjs, many modules to
 * a node process.
 *
 * The link line is wasm-ld's, which vlink's `-m wasm32|wasm64` takes too (`--linker wasm-ld` until it does):
 *
 *   -m wasm32 -o ID.exe --stack-first -z stack-size=8388608 --initial-heap=16777216 --max-memory=2147483648
 *   LIB/crt1.o OBJECT... [LIB/libc++abi-legacyexcept.a] LIB/libunwind-legacyexcept.a
 *   LIB/libstandalonewasm-memgrow-pure.a LIB/libprintf_long_double.a LIB/libc.a LIB/libdlmalloc.a
 *   LIB/libstubs.a LIB/libclang_rt.builtins-legacysjlj.a LIB/libc.a
 *
 * and with threads (-pthread: shared memory, the launcher starts a worker per thread) `--import-memory
 * --shared-memory --export-table --export=...` for what a new thread calls first, --initial-memory in place of
 * --initial-heap, LIB/crtbegin-mt.o before crt1.o and the -mt variant of each archive.
 */
#include "suite.h"
#include "collect.h"
#include "port/fd.h"
#include "port/process.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* "STACK,SIZE": the offsets of struct pthread's stack and stack_size in emscripten's own table of them */
char *pthread_layout(const char *emscripten, int bits)
{
    char *path = text_format("%s/src/struct_info_generated%s.json", emscripten,
                             choose_text(bits == 64, "_wasm64", ""));
    size_t length = 0;
    char *text = file_text(path, &length);
    free(path);
    if (!text)
        return nullptr;
    const char *at = strstr(text, "\"pthread\": {");
    const char *stack = nullptr, *size = nullptr;
    if (at) {
        stack = strstr(at, "\"stack\": ");
        size = strstr(at, "\"stack_size\": ");
    }
    char *layout = nullptr;
    if (stack && size)
        layout = text_format("%d,%d", atoi(stack + 9), atoi(size + 14));
    free(text);
    return layout;
}

} // namespace

/* the wasm target of --target NAME: what is in work/ of it; a part that is missing stays null, and the suites
   drop their cases with the reason (host_has_native_runtime) */
void host_probe_wasm(Host *h, const char *target)
{
    h->wasm_bits = 32;
    h->cpu = "wasm32";
    h->triple = "wasm32-unknown-emscripten";
    if (!strcmp(target, "wasm64")) {
        h->wasm_bits = 64;
        h->cpu = "wasm64";
        h->triple = "wasm64-unknown-emscripten";
    }
    h->os = "emscripten";
    h->native_triple = h->triple;
    h->dynamic_linker = nullptr;
    h->intrinsics_include = nullptr;
    expect_arch = h->cpu;
    char *work = work_directory(*h);
    char *node = text_format("%s/node/bin/node", work);
    if (access(node, X_OK) == 0)
        h->node = node;
    h->wasm_launcher =
        text_format("%s/src/test/rt/wasm-run.mjs", h->source_root);
    char *emscripten = text_format("%s/emscripten/emscripten", work);
    h->wasm_sysroot = text_format("%s/cache/sysroot", emscripten);
    char *lib = text_format("%s/lib/%s-emscripten", h->wasm_sysroot, h->cpu);
    char *crt1 = text_format("%s/crt1.o", lib);
    if (file_exists(crt1))
        h->wasm_lib = lib;
    free(crt1);
    h->wasm_pthread_layout = pthread_layout(emscripten, h->wasm_bits);
    if (h->wasm_lib) {
        /* what the suites ask the host for by a Linux name: the C++ run time of a program with exceptions
           (libc++abi), and the wide atomics (compiler-rt's builtins, in every link) */
        h->libstdcxx = text_format("%s/libc++abi-legacyexcept.a", h->wasm_lib);
        h->libatomic =
            text_format("%s/libclang_rt.builtins-legacysjlj-mt.a", h->wasm_lib);
    }
    free(emscripten);
    free(work);
}

void wasm_link_prefix(const Host &h, bool threads, common::vector<char *> *out)
{
    out->push_back(text_dup("--stack-first"));
    out->push_back(text_dup("-z"));
    out->push_back(text_dup(
        "stack-size=8388608")); /* (the 8 MB of a Linux process: the tests recurse) */
    out->push_back(text_dup("--max-memory=2147483648"));
    if (threads) {
        out->push_back(text_dup("--initial-memory=67108864"));
        out->push_back(text_dup("--import-memory"));
        out->push_back(text_dup("--shared-memory"));
        /* what the launcher calls in a new thread's instance before its entry point (wasm-run.mjs) */
        out->push_back(text_dup("--export-table"));
        /* (and what the library imports of it to start one) */
        out->push_back(text_format(
            "--allow-undefined-file=%s/src/test/rt/wasm-thread-imports.txt",
            h.source_root));
        for (const char *name :
             {"_emscripten_thread_init", "_emscripten_tls_init",
              "emscripten_stack_set_limits", "_emscripten_stack_restore",
              "_emscripten_thread_exit"})
            out->push_back(text_format("--export=%s", name));
        out->push_back(text_format("%s/crtbegin-mt.o", h.wasm_lib));
    } else {
        out->push_back(text_dup("--initial-heap=16777216"));
    }
    out->push_back(text_format("%s/crt1.o", h.wasm_lib));
}

void wasm_link_libraries(const Host &h, bool threads, bool cxx,
                         common::vector<char *> *out)
{
    const char *mt = choose_text(threads, "-mt", "");
    /* wasm exceptions as clang 23 emits them (legacy try/catch): __cxa_throw and the personality are libc++abi's,
       which a C++ program with exceptions names itself (Host::libstdcxx, as libstdc++ on Linux: the C++ tests
       without exceptions define parts of that run time themselves); the tag and _Unwind_CallPersonality are
       libunwind's */
    if (cxx)
        out->push_back(
            text_format("%s/libc++abi%s-legacyexcept.a", h.wasm_lib, mt));
    /* (std::nothrow) */
    out->push_back(text_format("%s/libc++%s-legacyexcept.a", h.wasm_lib, mt));
    out->push_back(
        text_format("%s/libunwind%s-legacyexcept.a", h.wasm_lib, mt));
    out->push_back(
        text_format("%s/libstandalonewasm%s-memgrow-pure.a", h.wasm_lib, mt));
    /* (before libc: its printf formats long double in full) */
    out->push_back(text_format("%s/libprintf_long_double%s.a", h.wasm_lib, mt));
    out->push_back(text_format("%s/libc%s.a", h.wasm_lib, mt));
    out->push_back(text_format("%s/libdlmalloc%s.a", h.wasm_lib, mt));
    out->push_back(text_format("%s/libstubs.a", h.wasm_lib));
    /* the compiler's helpers, and setjmp and longjmp over wasm exceptions: __wasm_setjmp, __wasm_setjmp_test,
       __wasm_longjmp, the tag __c_longjmp */
    out->push_back(
        text_format("%s/libclang_rt.builtins-legacysjlj%s.a", h.wasm_lib, mt));
    out->push_back(text_format("%s/libc%s.a", h.wasm_lib, mt));
}

int wasm_launcher_run(const char *node, const char *launcher, int bits,
                      const char *pthread_layout_text, const char *manifest,
                      const char *results)
{
    common::vector<char *> argv;
    argv.push_back(text_dup(node));
    argv.push_back(text_dup(launcher));
    if (bits == 64)
        argv.push_back(text_dup("--wasm64"));
    if (pthread_layout_text && *pthread_layout_text) {
        argv.push_back(text_dup("--pthread-layout"));
        argv.push_back(text_dup(pthread_layout_text));
    }
    argv.push_back(text_dup("--results"));
    argv.push_back(text_dup(results));
    argv.push_back(text_dup(manifest));
    argv.push_back(nullptr);
    return port::process_run(node, argv.data());
}

} // namespace vtest_suite
