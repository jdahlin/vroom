/*
 * driver-internal.h: what the files of the compile job share: the job's
 * parsed command line (struct driver_job), its text buffer, the output and
 * object state, and the functions that cross a file.
 */
module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <ctype.h>
#include <errno.h>
#include <initializer_list>
#include <limits.h>
#include <limits>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <type_traits>
#include <utility>

module driver:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "port/intern.h"
#include "common/fail.h"
#include "frontend/pp/pp.h"
#include "frontend/c/cc.h"
#include "as/as.h"
#include "obj/obj.h"
#include "port/job-regions.h"
#include "common/digest.h"
#include "common/buffer.h"
#include "common/scoped-cleanup.h"
#include "arch/x64/tuning.h"
#include "arch/x64/x86features.h"
#include "frontend/cplusplus/prefix-fact.h"
#include "common/hash-table.h"
#include "common/attributes.h"
#include "common/cmdlib.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/rust/compile.h"
#include "driver/options-help.h"
#include "driver/clang-options.h"
#include "ld/usage.h"
#include "port/fd.h"
#include "port/path.h"
#include "port/file.h"
#include "common/vector.h"
#include "port/clock.h"
#include "port/phase-times.h"
#include "arch/wasm/as/wasmas.h"
#include "arch/wasm/features.h"
#include "port/response-files.h"
#include "codegen/emit.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/pp/dircache.h"
#include "common/block-arena.h"
#include "port/process.h"
#include "port/resources.h"
#include "common/span.h"
#include "frontend/cplusplus/module-file.h"
#include "common/literal.h"
#include "common/bytes.h"
#include "port/memory.h"
#include "port/sync.h"
#include "port/reserve.h"
#include "common/indexed-table.h"
#include "port/msvc-toolchain.h"
#include "port/x86native.h"
#include "common/hash.h"
#include "diag/diag.h"
#include "driver/driver.h"
#include "codegen/link-unit.h"
#include "driver/link-time.h"
#include "port/task.h"

namespace driver
{

/* what each argument is, for a command line with several inputs (job_run) */
enum class InputWordKind : uint8_t {
    Option,
    Input,
    Language, /* -x with its value, one word or two: for the inputs after it */
};
struct InputWords {
    char **words; /* the arguments without -Xclang */
    InputWordKind *kinds;
    int count, inputs;
};

inline constexpr size_t max_unimplemented_options = 32;

/* One job's parsed command line and the state its pieces share: what driver_job_run_one held as
   locals before it was cut by job (Q-drv-02). */
struct Job {
    common::vector<const char *> absent; /* BoundaryFiles::absent */
    /* search path lists (searchpath.c): each holds at most argc entries */
    const char **quote_directories, **include_directories, **system_directories,
        **after_directories, **search_directories;
    int quote_count, include_count, system_count, after_count, search_count,
        embed_count;
    const char *embed_directories[64]; /* --embed-dir */
    const char *cpath_value,
        *c_include_path_value; /* CPATH, C_INCLUDE_PATH of the job's environment */
    const char *compare_file, *fail_walk, *output_file, *main_file, *depfile,
        *dependency_target;
    /* the output's temporary while the compile writes it (job_compile):
       removed by job_run when the job is left through its jump buffer */
    std::array<char, 4200> output_temporary;
    int output_temporary_fd = -1; /* -1: none */
    const char *stdin_src;        /* the input `-`, read whole */
    size_t stdin_len;
    int errfd, status, dependency_file_mode, dependency_print_mode,
        dependency_phony, diagnostic_color, no_caret, error_limit,
        macro_backtrace_limit, spell_checking_limit, show_diagnostic_id,
        diagnostic_format, warning_argument_count, diagnostic_style,
        diagnostic_unicode;
    common::vector<char *> verify_prefixes;
    int verify_problems = -1; /* -verify: what it found; -1: not run */
    const char
        *bad_value_option; /* an option with a value clang would reject */
    const char **warning_arguments;
    /* the options the C++ front end reads itself, in order
       (cplusplus_compile_options): warnings, -pedantic, -w, -fms-*,
       char8_t, trigraphs, dollars, operator names, -fcxx-* */
    const char **cxx_arguments;
    int cxx_argument_count;
    char prefix_map_buffer[4096];
    /* precompiled headers (pch.cpp): -include-pch's file, the header it names, -emit-pch / -x HEADER */
    const char *pch_path,
        *pch_cwd; /* pch_cwd: the job's directory (NULL: the process's) */
    std::array<char, 8192>
        pch_header; /* #include lines of the PCH's header and its parents */
    size_t
        pch_defines_length; /* the PCH's part of command_line_defines, first */
    int pch_build, pch_emit, pch_no_validate, pch_ignore, pch_content,
        include_file_count; /* pch_emit: -emit-pch (pch_build: also a header language) */
    const char *
        include_first; /* the first -include: F.pch / F.gch beside it is an implicit PCH */
    std::array<const char *, 16>
        include_later; /* the others (clang warns when one of them has such a file) */
    /* C++20 modules (module-interface.cpp): the input is a module unit
       (-x c++-module, .cppm), --precompile, -fmodule-output[=FILE] */
    int module_unit, precompile, module_output;
    const char *module_output_file;
    /* the input is a module file (.pcm): the unit's text is compiled from it */
    bool module_file_input;
    bool
        module_scan; /* the modules it provides and needs, as P1689 (module-scan.cpp) */
    common::Buffer predefines, command_line_defines, include_text,
        include_macros_text;
    common::Buffer link_command; /* cc::Options::link_command */
    /* no --target: the host's own userland (Darwin on a Mac, glibc aarch64 or x86-64 on Linux) */
    int darwin;
    int target_x64; /* the x86-64 CPU: x86_64-linux-gnu, or Windows x64 (with target_windows) */
    int target_windows; /* Windows, LLP64: with target_x64 x86_64-w64-mingw32 (PLAN-win64.md) or the MSVC target,
                           without it aarch64-pc-windows-msvc (PLAN-win-arm64.md) */
    int target_msvc;    /* Microsoft's ABI; target_windows is set too */
    int ms_bitfields; /* -mms-bitfields / -mno-ms-bitfields; -1: the target's default (on for Windows) */
    const char *sysroot;       /* --sysroot=, -isysroot */
    const char *rust_option;   /* the last -C or -Z option */
    int rust_edition;          /* --edition=, or 0 */
    int rust_library;          /* --crate-type=lib */
    int rust_macros;           /* --crate-type=proc-macro */
    int rust_test;             /* --test */
    int rust_panic_aborts;     /* -Cpanic=abort */
    int rust_overflow_checks;  /* -Coverflow-checks=: 1 on, 2 off; 0: by -O */
    int rust_debug_assertions; /* -Cdebug-assertions=, likewise */
    int rust_contract_checks;  /* -Zcontract-checks=: 1 on */
    int rust_ub_checks;        /* -Zub-checks=: 1 on, 2 off; 0: as assertions */
    int rust_debug_format;     /* -Zfmt-debug=: a rust::DebugFormat */
    common::Buffer rust_externals;     /* CompileOptions::externals */
    common::Buffer rust_configuration; /* --cfg, each with its NUL */
    common::Buffer rust_levels;        /* --deny and its like, as those */
    common::Buffer rust_attributes;    /* -Zcrate-attr=, as those */
    const char *
        resource_dir; /* -resource-dir=: Windows takes DIR/include in place of vcc's own headers */
    int no_builtin_includes; /* -nobuiltininc: Windows leaves out vcc's own headers (or DIR/include) */
    int verbose; /* -v: with no input, the version banner configure scripts read (cmdline.c) */
    int print_targets;
    int print_triple; /* -dumpmachine, -print-target-triple */
    int version; /* --version: the same banner on stdout, whatever else is given */
    int print_resource_dir; /* -print-resource-dir */
    int linker_version; /* 1: -Wl,--version, 2: -Wl,--help: with no input, the
                           linker's banner or options */
    const char *target_name; /* --target=T as given */
    int syntax_only_given; /* -fsyntax-only; syntax_only is also -S and others */
    bool target_without_code; /* ... and vcc generates no code for it */
    InputWords *input_words;  /* filled when the inputs are counted */
    char sysroot_directories
        [5]
        [4200]; /* the system directories under it, and for Windows -resource-dir's include (searchpath.cpp) */
    int unicode;      /* -municode (Windows: UNICODE) */
    int target_linux; /* aarch64 Linux */
    int target_wasm; /* 32 or 64: wasm32-* / wasm64-* (doc/PLAN-wasm.md); 0 otherwise */
    int target_wasm_os;     /* WasmOs*: the triple's OS */
    uint32_t wasm_features; /* wasm::Feature bits: -mcpu= and the -m switches */
    int wasm_threads;       /* -pthread: shared memory */
    int wasm_exceptions;    /* -fwasm-exceptions */
    int ignore_exceptions;  /* -fignore-exceptions */
    int wasm_sjlj; /* -mllvm -wasm-enable-sjlj: setjmp/longjmp through wasm exceptions */
    int hosted, target_linux_gnu, no_standard_includes, asm_mode,
        undefine_predefined, raw_assembler,
        language_given;    /* raw_asm -1: by the suffix; xlang: -x given */
    int objective_cxx = 0; /* -x objective-c++, or a .mm: its macros */
    const char *
        debug_compilation_dir; /* -fdebug-compilation-dir=DIR: the compilation directory -g records (NULL: the job's directory) */
    const char *
        dwarf_producer; /* -dwarf-debug-producer TEXT (cc1as's): the producer of an assembler source's -g debug info; NULL: "vcc" */
    int march_has_lse, mcpu_has_lse, lse;
    int optimize, optimization_level, optimize_size,
        optimize_minimum_size, /* -Oz: the loop vectorizer off by default, as clang */
        pie, pic, tls_model, function_data_sections, debug, dwarf_version,
        no_executable_stack, /* -Wa,--noexecstack */
        unwind_tables, no_seh, freestanding, no_builtin, no_jump_tables,
        instrument_functions, cfi, strict_align, code_model_tiny,
        general_regs_only, wrapv,
        finite_loops, /* -ffinite-loops 1, -fno-finite-loops -1; 0: by the language */
        no_red_zone, /* -mno-red-zone: nothing below the stack pointer (x86-64) */
        default_visibility, /* -fvisibility=: STV_*; internal is hidden, as clang */
        has_visibility,     /* -fvisibility= was given */
        inlines_hidden,     /* -f[no-]visibility-inlines-hidden */
        merge_constants; /* -f[no-]merge-all-constants (C++) */
    X86Features x64_features, x64_features_disabled, x64_features_raw,
        x64_features_forced_on, x64_features_forced_off;
    const char *x64_cpu;
    x64::Tuning x64_tuning;
    int no_sse, no_sse2,
        no_mmx; /* x86-64: -mno-sse, -mno-sse2, -mno-mmx (last one wins) */
    uint64_t disabled_builtins[cc::CcDisabledBuiltinWords];
    /* optimization.c: per row of CC_OPTIMIZATIONS, 1 -fNAME, -1 -fno-NAME, 0 the level decides; the -fvir-* aids */
    signed char optimization[cc::CcOptimizationCount];
    cc::VirAids vir_aid;
    int omit_frame_pointer; /* unspecified: x86 enables omission above -O0 */
    int sibling_calls; /* explicit sibling-call flags are ordered independently of -O */
    int x64_hardening_flags, patchable_entry_count, patchable_entry_before,
        stack_protector, stack_protector_guard_gs, auto_variables_zero;
    const char *
        stack_protector_guard_symbol; /* x86-64 hardening (cc_options.xcf ...) */
    /* arm64: -mstack-protector-guard=sysreg, -reg=NAME (sp_el0), -offset=N */
    const char *stack_protector_guard_register;
    int stack_protector_guard_sysreg, stack_protector_guard_offset;
    pp::Opts pp_options;
    char *prefix_map;
    double start_time;
    int comments, no_line_markers;
    int dump_macros, show_includes, show_skipped_includes, dump_defines,
        syntax_only, preprocess_explicit, layout_checks, lint,
        ms_anonymous_structs,
        ms_extensions, /* 0: the target's default, -1: none */
        short_wchar, strict_flex_arrays,
        frame_size_limited, /* -Wframe-larger-than=, its N below */
        /* array-bounds among -fsanitize= and among -fsanitize-trap= */
        sanitize_array_bounds, sanitize_trap_array_bounds, token_hash,
        token_count_only, compare_no_cache, report_time, codegen_threads,
        emit_assembly, object_mode;
    /* unimplemented-options.cpp: the arguments, by its table's row, and a bit
       for each -fsanitize= name */
    std::array<const char *, max_unimplemented_options> unimplemented_options;
    uint64_t unimplemented_sanitizers;
    uint64_t frame_size_limit;
    int unused_arguments_quiet; /* -Qunused-arguments */
    const char *standard_version, *macos_minimum_version;
    int fast_math, no_fp_contract, rounding_math, strict_exceptions;
    int macos_minimum_source, unsigned_char,
        math_flags; /* fmath: 1 finite-only, 2 no errno, 4 __FAST_MATH__, 8 -pthread, 16 errno, 32 __ARM_FP_FAST */
    /* C++: cxx is the standard's year (98 .. 26), 0 for C; cxx_given: -std=c++NN seen */
    int cxx, cxx_given, cxx_libcxx, no_exceptions, no_rtti,
        no_standard_cxx_includes;
    int rust; /* a Rust crate (frontend/rust): -x rust or a .rs file */
    int c_exceptions; /* C: -fexceptions (clang: off by default; C++ uses no_exceptions) */
    int async_exceptions; /* -fasync-exceptions, which is refused */
    int trigraphs, standard, strict_standard, allow_implicit_int,
        allow_implicit_function, gnu89_inline, vcc_kernel,
        conversion_warning_flags;
    char object_name_buffer[1024];
    /* dependency rules (depfile.c) */
    char dependency_target_buffer[4096], depfile_name_buffer[4200];
    const char *depfile_target;
    int depfile_omit_system;
    const char *depfile_first_input;
};

/* output.c: the job's object state (assembler, ELF writer, serialised output) */
extern thread_local as::Context *assembler;
extern thread_local obj::ElfObj *object;
extern thread_local uint8_t *object_buffer;

/* predef.cpp */
void define_append(common::Buffer *b, const char *d);
/* output.c */
const char *path_resolve(const char *cwd, const char *path, char *buf,
                               size_t cap);
bool output_temporary_name(char *t, size_t cap, const char *f);
extern thread_local bool direct_output;
int output_file_write(const char *cwd, const char *path, const char *s,
                            size_t n, int errfd);
int output_write(const char *cwd, const char *out, int outfd,
                       const char *s, size_t n, int errfd);
unsigned long long clock_nanoseconds();
void object_state_acquire();
void object_state_release();
int object_write(const char *cwd, const char *out, int outfd, int errfd,
                       int macho);
const char *object_name(const char *main_file, char *buf, size_t cap);
/* depfile.c */
int depfile_write(const pp::Context *p, const char *cwd,
                        const char *depfile, const char *target, int nosys,
                        int phony, const char *first, const char *out,
                        int outfd, int errfd);
/* a definition's visibility where no attribute gives it: clang's driver makes
   it hidden for WebAssembly */
inline int symbol_visibility(const struct driver::Job *job)
{
    if (job->target_wasm && !job->has_visibility)
        return obj::StvHidden;
    return job->default_visibility;
}

/* exceptions on: C++ unless -fno-exceptions, C with -fexceptions (clang's defaults) */
inline int exceptions(const struct driver::Job *job)
{
    if (job->cxx)
        return !job->no_exceptions;
    return job->c_exceptions;
}

void depfile_names(driver::Job *job);
/* tokcmp.c */
void tokens_hash_run(driver::Job *job, pp::Context *p,
                           const driver::Environment *env);
/* searchpath.c */
void searchpath_alloc(driver::Job *job, int argc,
                            const driver::Environment *env);
void searchpath_build(driver::Job *job, const driver::Environment *env);
/* the macOS SDK: NAMED (-isysroot, --sysroot), else SDKROOT, else the installed
   one of the command line tools or of Xcode */
const char *darwin_sdk(const char *named, const driver::Environment *env);
/* predef.c */
void predef_build(driver::Job *job);
/* target-a64.c, target-x64.c */
int target_lse_detect(const char *v, bool cpu);
int target_features_check(driver::Job *job, int argc, char **argv);
/* target-wasm.cpp */
enum { WasmOsNone, WasmOsEmscripten, WasmOsWasi };
bool target_wasm_set(driver::Job *job, const char *triple);
int target_wasm_features_check(driver::Job *job, int argc, char **argv);
void target_wasm_predef_append(driver::Job *job);
/* input.c */
int input_read(driver::Job *job, const driver::Environment *env);
/* explain.c */
int explain_run(int argc, char **argv, const driver::Environment *env);
/* cmdline.cpp: 0 to continue, 1 to end the job (job->status is set) */
int cmdline_parse(driver::Job *job, int argc, char **argv);
/* the target as written, or the default one's triple */
const char *selected_triple(const driver::Job &job);
int cmdline_check(driver::Job *job, int outfd);
/* whether option a, written so, has its value in the next argument
   (-isystem DIR, not -isystemDIR) */
bool option_value_follows(const char *a);
/* optimization.c */
int optimization_level(const char *s);
void unimplemented_option_note(driver::Job *job, const char *argument);
void unimplemented_options_report(const driver::Job *job, pp::Context *p);
/* -flto, of a job whose object can hold its unit */
bool link_units_wanted(const driver::Job *job);
/* link-time.cpp: cc::Options::link_command of the job; and a job at link time: its options without the files they
   name, and its compile */
void link_command_make(const driver::Job *job,
                             const driver::Environment *env,
                             common::Buffer *out);
uint64_t link_options_hash(const driver::Job *job);
void link_time_job_set(driver::Job *job);
int job_compile_link_unit(const driver::Job *job, pp::Context *p,
                                const driver::Environment *env,
                                const cc::Options *co);
/* output.cpp: the job's object, laid out, to the link */
int object_give(driver::LinkTimeJob *job, int errfd);
bool unimplemented_link_option_report(int argc, char **argv, int errfd,
                                            const char *option,
                                            const char *instead);
/* -fsanitize=undefined is given, and reported as unimplemented */
bool sanitizes_undefined(const driver::Job *job);
int pch_write(const Job *job, const pp::Context *p, const char *cwd,
                    const char *output, int argc, char **argv);
int pch_use(Job *job);
int module_file_write(const Job *job, const Environment *env);
/* module-scan.cpp: `text` is the unit's -E output */
int module_scan_write(const Job *job, const Environment *env,
                            std::string_view text);
/* cmdline.cpp: the suffixes clang takes for module units (.cppm, ...) */
bool has_module_suffix(const char *path);
/* and for module files (.pcm) */
bool has_module_file_suffix(const char *path);
size_t defines_delta(const char *prefix, size_t prefix_length,
                           const char *unit, size_t unit_length, char *out,
                           size_t cap);
void pch_own_defines(const Job *job, common::Buffer *lines);
void pch_implicit(Job *job);
bool optimization_option(driver::Job *job, const char *a);
cc::Optimizations optimization_resolve(const struct driver::Job *job);
/* warning-groups.c */
int warning_groups_check(driver::Job *job);
/* job.c */
const char *environment_get(const driver::Environment *env,
                                  const char *name);

} // namespace driver

} // extern "C++"
