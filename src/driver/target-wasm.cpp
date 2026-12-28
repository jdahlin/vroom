/*
 * target-wasm.cpp: the WebAssembly targets' part of the command line
 * (doc/PLAN-wasm.md W0): the triple, -mcpu=, the feature switches
 * (-msimd128, -mno-bulk-memory, ...), -pthread and -fwasm-exceptions as
 * clang's driver and WebAssembly.cpp read them, and the predefined macros
 * they add to the tables of ppdata-wasm.inc.
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* the triple's width and OS; false when it is not a wasm triple */
bool target_wasm_set(driver::Job *job, const char *triple)
{
    if (strncmp(triple, "wasm32", 6) && strncmp(triple, "wasm64", 6))
        return false;
    job->target_wasm = 64;
    if (triple[4] == '3')
        job->target_wasm = 32;
    if (strstr(triple, "emscripten"))
        job->target_wasm_os = WasmOsEmscripten;
    else if (strstr(triple, "wasi"))
        job->target_wasm_os = WasmOsWasi;
    else
        job->target_wasm_os = WasmOsNone;
    return true;
}

static const wasm::FeatureName *wasm_feature_find(const char *name)
{
    for (const wasm::FeatureName &f : wasm::feature_names)
        if (!strcmp(f.name, name))
            return &f;
    return nullptr;
}

/* the -mno- options that contradict -pthread, -fwasm-exceptions or -fpic,
   which clang refuses; whether there are none */
static bool wasm_options_agree(driver::Job *job, int argc, char **argv)
{
    struct Contradiction {
        const char *option;
        const char *other;
        bool is_given;
    };
    const auto refused = std::to_array<Contradiction>({
        {.option = "-pthread",
         .other = "-mno-atomics",
         .is_given = job->wasm_threads != 0},
        {.option = "-pthread",
         .other = "-mno-bulk-memory",
         .is_given = job->wasm_threads != 0},
        {.option = "-pthread",
         .other = "-mno-mutable-globals",
         .is_given = job->wasm_threads != 0},
        {.option = "-pthread",
         .other = "-mno-sign-ext",
         .is_given = job->wasm_threads != 0},
        {.option = "-fwasm-exceptions",
         .other = "-mno-exception-handling",
         .is_given = job->wasm_exceptions != 0},
        {.option = "-fPIC",
         .other = "-mno-mutable-globals",
         .is_given = job->pic != 0},
    });

    for (int i = 1; i < argc; i++)
        for (const Contradiction &c : refused)
            if (c.is_given && !strcmp(argv[i], c.other)) {
                dprintf(job->errfd,
                        "vcc: error: invalid argument '%s' not allowed with "
                        "'%s'\n",
                        c.option, c.other);
                job->status = 1;
                return false;
            }
    return true;
}

/* 0 to go on; 1: the job ends (status and message set) */
int target_wasm_features_check(driver::Job *job, int argc, char **argv)
{
    uint32_t features = wasm::features_generic;

    /* the CPU first, whatever its place, then the switches in order (clang) */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-mllvm")) {
            i++;
            continue;
        }
        if (strncmp(a, "-mcpu=", 6))
            continue;
        const char *cpu = a + 6;
        if (!strcmp(cpu, "generic"))
            features = wasm::features_generic;
        else if (!strcmp(cpu, "mvp"))
            features = 0;
        else if (!strcmp(cpu, "lime1"))
            features = wasm::features_lime1;
        else if (!strcmp(cpu, "bleeding-edge"))
            features = wasm::features_bleeding_edge;
        else {
            dprintf(job->errfd,
                    "vcc: error: unsupported WebAssembly target CPU '%s'\n",
                    cpu);
            job->status = 1;
            return 1;
        }
    }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-mllvm")) {
            /* emcc -sSUPPORT_LONGJMP=wasm: setjmp/longjmp through wasm exceptions */
            if (i + 1 < argc && !strcmp(argv[i + 1], "-wasm-enable-sjlj")) {
                features |= wasm::FeatureExceptionHandling; /* (as clang) */
                job->wasm_sjlj = 1;
            }
            /* emcc -fexceptions: calls through JavaScript's invoke_* */
            if (i + 1 < argc &&
                !strcmp(argv[i + 1], "-enable-emscripten-cxx-exceptions")) {
                dprintf(job->errfd,
                        "vcc: error: exceptions through JavaScript are not "
                        "supported: use -fwasm-exceptions\n");
                job->status = 1;
                return 1;
            }
            i++;
            continue;
        }
        if (!strcmp(a, "-pthread")) {
            /* clang: shared memory needs atomics, bulk memory, mutable globals and sign extension */
            features |= wasm::FeatureAtomics | wasm::FeatureBulkMemory |
                        wasm::FeatureBulkMemoryOpt |
                        wasm::FeatureMutableGlobals | wasm::FeatureSignExt;
            job->wasm_threads = 1;
            continue;
        }
        if (!strcmp(a, "-fwasm-exceptions")) {
            features |= wasm::FeatureExceptionHandling;
            job->wasm_exceptions = 1;
            continue;
        }
        if (!strcmp(a, "-fno-wasm-exceptions")) {
            job->wasm_exceptions = 0;
            continue;
        }
        if (strncmp(a, "-m", 2) || !strncmp(a, "-mcpu=", 6))
            continue;
        const bool off = !strncmp(a, "-mno-", 5);
        const char *name = a + 2;
        if (off)
            name = a + 5;
        constexpr std::string_view model = "-mexec-model=";
        const std::string_view option = a;
        const bool is_model = option.starts_with(model);
        if (option.starts_with("-mabi=") ||
            (is_model && !option.ends_with("=command") &&
             !option.ends_with("=reactor"))) {
            dprintf(job->errfd,
                    "vcc: error: unsupported option '%s' for WebAssembly\n", a);
            job->status = 1;
            return 1;
        }
        const wasm::FeatureName *f = wasm_feature_find(name);
        if (!f)
            continue; /* not a feature switch: the option table has it or reports it */
        if (off)
            features &= ~(f->bit | f->implied_by);
        else
            features |= f->bit | f->implies;
    }
    job->wasm_features = features;
    return !wasm_options_agree(job, argc, argv);
}

/* what the features and modes add to the base table (which is -mcpu=generic's) */
void target_wasm_predef_append(driver::Job *job)
{
    std::array<char, 128> line{};

    for (const wasm::FeatureName &f : wasm::feature_names) {
        bool on = job->wasm_features & f.bit,
             base = wasm::features_generic & f.bit;
        if (on == base)
            continue;
        if (on)
            snprintf(line.data(), line.size(), "#define __wasm_%s__ 1\n",
                     f.macro);
        else
            snprintf(line.data(), line.size(), "#undef __wasm_%s__\n", f.macro);
        common::buffer_string_append(&job->predefines, line.data());
    }
    /* C++: atomics make the implementation threaded (clang: ThreadModel posix) */
    if (job->cxx && (job->wasm_features & wasm::FeatureAtomics))
        common::buffer_string_append(
            &job->predefines, "#define __STDCPP_THREADS__ 1\n"
                              "#define __cpp_threadsafe_static_init 200806L\n");
    if (job->wasm_exceptions)
        common::buffer_string_append(&job->predefines,
                                     "#define __WASM_EXCEPTIONS__ 1\n");
    if (job->wasm_threads && job->target_wasm_os == WasmOsEmscripten)
        common::buffer_string_append(&job->predefines,
                                     "#define __EMSCRIPTEN_PTHREADS__ 1\n");
    if (job->target_wasm_os != WasmOsEmscripten) {
        common::buffer_string_append(&job->predefines,
                                     "#undef __EMSCRIPTEN__\n#undef __unix\n"
                                     "#undef __unix__\n#undef unix\n");
        if (job->cxx) /* max_align_t is 16 bytes there, 8 on emscripten */
            common::buffer_string_append(
                &job->predefines,
                "#undef __STDCPP_DEFAULT_NEW_ALIGNMENT__\n"
                "#define __STDCPP_DEFAULT_NEW_ALIGNMENT__ 16UL\n");
        if (job->target_wasm_os == WasmOsWasi)
            common::buffer_string_append(
                &job->predefines, "#define __wasi__ 1\n#define __wasip1__ 1\n");
    }
}

} // namespace driver

} // extern "C++"
