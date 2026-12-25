/*
 * job.c: one compile job from a clang command line (driver_job_run): parse the options, then run one of
 * four modes (--cmp token comparison, -S/-c compile, assembler source, plain -E) and write the output.
 *
 * Callers: v++, one
 * job per call and per thread.  The job is thread safe and touches no process state: the working
 * directory, environment and file descriptors come in through driver_environment (driver.h).  The only per-thread state is the buffer regions (job-buffer.c) and the
 * object state (output.c: one assembler, one ElfObj, one output buffer per thread).
 *
 * The order in driver_job_run_one matters: the option loop (cmdline.c) and its checks come first, defaults
 * that depend on the target (PIE, CFI) are fixed after them, and the search paths and predefined
 * macros are built before pp_open lexes the main file.  A job ends by setting job->status
 * (0 ok, 1 failed, 2 usage error) and jumping to `out`; a full table or an overflow in the
 * preprocessor, assembler or ELF writer longjmps to the job's jmp_buf, so a failed job returns
 * status 1 and the thread goes on with the next.
 *
 *   VXX_TIME=1   report the preprocessing time on the error fd
 */
#include "port/file.h"
#include "port/path.h"
#include "port/clock.h"
#include "port/phase-times.h"
#include <array>
#include "port/fd.h"
#include "common/attributes.h"
#include "driver-internal.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/pp/dircache.h"
#include "frontend/rust/compile.h"

namespace driver
{

/* -g's compilation directory: the job's own or the process' (into buf) */
static const char *debug_directory(const driver::Job *job,
                                   const driver::Environment *env, char *buf,
                                   size_t size)
{
    if (job->debug_compilation_dir)
        return job->debug_compilation_dir;
    if (env->cwd) {
        return env->cwd;
    }
    return port::path_current_directory(buf, size);
}

/* a variable of the job's environment: the job's own */
VPRIV const char *environment_get(const driver::Environment *env,
                                  const char *name)
{
    size_t l = strlen(name);

    if (!env->envp)
        return getenv(name);
    for (char **e = env->envp; *e; e++)
        if (!strncmp(*e, name, l) && (*e)[l] == '=')
            return *e + l + 1;
    return nullptr;
}

/* Assemble text in memory into the job's object file (shared by .s and .S). */
static void job_assemble_buffer(driver::Job *job,
                                const driver::Environment *env,
                                const char *text, size_t len)
{
    const char *msg = nullptr;
    std::array<char, 4096> cwd;

    as::include_directory_set(driver::assembler, env->cwd);
    as::dwarf_producer_set(driver::assembler, job->dwarf_producer);
    as::dwarf_version_set(driver::assembler, job->dwarf_version);
    const char *debug_directory = nullptr;
    if (job->debug)
        debug_directory =
            driver::debug_directory(job, env, cwd.data(), sizeof cwd);
    as::debug_directory_set(driver::assembler, debug_directory);
    if (job->target_x64)
        obj::elf_set_machine(driver::object, obj::EmX8664);
    else
        obj::elf_set_machine(driver::object, obj::EmAarch64);
    if (job->target_win64)
        obj::set_format(driver::object, obj::ObjCoff);
    else
        obj::set_format(driver::object, obj::ObjElf);
    obj::set_coff_msvc(driver::object, job->target_msvc);

    char *translated = nullptr;
    size_t asm_len = len;
    if (job->darwin)
        translated = as::macho_dialect_translate(text, len, &asm_len);
    const char *asm_text = text;
    if (translated)
        asm_text = translated;

    if (as::run(driver::assembler, driver::object, asm_text, asm_len,
                job->main_file, &msg)) {
        dprintf(job->errfd, "vcc: error: %s\n", msg);
        job->status = 1;
    } else {
        job->status = driver::object_write(env->cwd, job->output_file,
                                           env->outfd, job->errfd, job->darwin);
    }
    free(translated);
}

/* a .s file (or -x assembler): straight to the assembler, as clang */
static void source_assemble(driver::Job *job, const driver::Environment *env)
{
    std::array<char, 4096> path;

    driver::object_state_acquire();
    if (!job->output_file)
        job->output_file =
            driver::object_name(job->main_file, job->object_name_buffer,
                                sizeof(job->object_name_buffer));
    bool use_cwd = !port::path_is_absolute(job->main_file) && env->cwd;
    snprintf(path.data(), sizeof(path), "%s%s%s", use_cwd ? env->cwd : "",
             use_cwd ? "/" : "", job->main_file);
    port::File fd = port::file_open_read(path.data());
    port::FileStat st;

    if (fd < 0 || fd.stat(&st)) {
        dprintf(job->errfd, "vcc: error: no such file or directory: '%s'\n",
                job->main_file);
        job->status = 1;
        return;
    }
    /* padded: the lexer reads 16 bytes past the end */
    common::AutoFree t =
        static_cast<char *>(calloc(1, static_cast<size_t>(st.st_size) + 64));
    ptrdiff_t got = t ? fd.read(t, static_cast<size_t>(st.st_size)) : -1;
    fd.close();
    if (got != st.st_size) {
        dprintf(job->errfd, "vcc: error: cannot read '%s'\n", job->main_file);
        job->status = 1;
        return;
    }
    job_assemble_buffer(job, env, t, static_cast<size_t>(got));
}

/* whether sema2 analyses this C++ unit, or the old analysis: the last of
   -fsema2 and -fno-sema2, else sema2, but the old one for what sema2 does not
   have (doc/PLAN-sema2-migration.md, "Switching"): editions before C++20, a
   prefix, the claims and trees of -fcxx-dump=, and the Windows and Apple
   targets */
static bool uses_sema2(const driver::Job *job)
{
    /* (98 and 3 are the oldest editions) */
    bool chosen = job->cxx >= 20 && job->cxx < 98 && !job->target_msvc &&
                  !job->target_win64 && !job->darwin;
    const auto arguments =
        common::vspan(job->cxx_arguments, job->cxx_argument_count);

    for (const char *a : arguments)
        if (!strncmp(a, "-fcxx-prefix=", 13) || !strncmp(a, "-fcxx-dump=", 11))
            chosen = false;
    for (const char *a : arguments)
        if (!strcmp(a, "-fsema2") || !strcmp(a, "-fno-sema2"))
            chosen = a[2] == 's';
    return chosen;
}

/* the first half of pp_opts: the directories' lists, the language switches, the epoch */
static void job_pp_options_prepare(driver::Job *job,
                                   const driver::Environment *env)
{
    job->pp_options.c23 = job->standard == 23;
    job->pp_options.c89 = job->standard == 89 && job->strict_standard;
    job->pp_options.no_digraphs = job->pp_options.c89 && !job->standard_version;
    job->pp_options.deps =
        job->dependency_print_mode || job->depfile || job->pch_build;
    job->pp_options.show_includes = job->show_includes;
    job->pp_options.comments = job->comments;
    job->pp_options.dump_defines = job->dump_defines;
    job->target_linux = !job->darwin && !job->target_x64;
    job->pp_options.fatal_continue = !job->emit_assembly && !job->object_mode &&
                                     !job->syntax_only && !job->layout_checks &&
                                     !job->token_hash;
    for (int i = 0; i < job->cxx_argument_count; i++)
        if (!strcmp(job->cxx_arguments[i], "-fno-operator-names"))
            job->pp_options.no_operator_names = 1;
    if (job->trigraphs >= 0) {
        job->pp_options.trigraphs = job->trigraphs;
    } else {
        bool removed = job->standard == 23;

        if (job->cxx) /* C++98 is 98; C++17 removed them */
            removed = job->cxx >= 17 && job->cxx < 98;
        job->pp_options.trigraphs =
            static_cast<int>(job->strict_standard && !removed);
    } /* clang: strict modes before C23 and C++17 */
    {
        const char *ep = driver::environment_get(env, "SOURCE_DATE_EPOCH");
        char *end;

        if (ep && *ep) {
            job->pp_options.epoch = strtoll(ep, &end, 10);
            job->pp_options.has_epoch = !*end;
        }
    }
}

/* the second half: what follows the predefine text (markers, the main file, diagnostics, -fmacro-prefix-map) */
static void job_pp_options_finish(driver::Job *job,
                                  const driver::Environment *env, int argc,
                                  char **argv)
{
    if (job->no_line_markers || job->compare_file ||
        !job->pp_options.fatal_continue || job->dump_macros) {
        job->pp_options.markers = 0;
    } else if (job->undefine_predefined) {
        job->pp_options.markers = 2;
    } else {
        job->pp_options.markers = 1;
    }
    job->pp_options.predef_cmdl = static_cast<unsigned>(job->predefines.length);
    if (job->target_win64 &&
        job->unicode) /* clang's driver: -municode is -DUNICODE, before the user's -D */
        driver::buffer_append_string(&job->predefines, "#define UNICODE 1\n");
    size_t before_header = job->command_line_defines.length;
    if (job->pch_header[0])
        before_header = job->pch_defines_length;
    if (before_header)
        driver::buffer_append(&job->predefines, job->command_line_defines.data,
                              before_header);
    job->pp_options.predef_incl = static_cast<unsigned>(job->predefines.length);
    if (job->pch_header[0]) { /* -include-pch: first of all (clang) */
        driver::buffer_append_string(&job->predefines, job->pch_header.data());
        size_t length = 0;
        char *own = driver::pch_own_defines(job, &length);
        driver::buffer_append(&job->predefines, own, length);
        free(own);
    }
    if (job->include_macros_text.length)
        driver::buffer_append(&job->predefines, job->include_macros_text.data,
                              job->include_macros_text.length);
    if (job->include_text.length)
        driver::buffer_append(&job->predefines, job->include_text.data,
                              job->include_text.length);
    job->pp_options.imacros = job->include_macros_text.length != 0;
    /* -fcxx-prefix=P: the C preprocessor reads P as an -include and pauses
       before the main file (main_enter) */
    bool prefix_read = false;
    bool c_preprocessor = job->cxx;
    job->pp_options.no_header_cache =
        c_preprocessor && !job->preprocess_explicit;
    if (c_preprocessor) {
        cplusplus_feature_checks(&job->pp_options, !job->strict_standard,
                                 uses_sema2(job), job->cxx_arguments,
                                 job->cxx_argument_count);
        if (job->no_exceptions)
            job->pp_options.cxx_dialect |= pp::CxxDialectNoExceptions;
        if (job->no_rtti)
            job->pp_options.cxx_dialect |= pp::CxxDialectNoRtti;

        const char *prefix =
            cplusplus_prefix(job->cxx_arguments, job->cxx_argument_count);

        /* (-E prints the main file: nothing would enter it after P) */
        /* (a unit sharing an in-process prefix takes its state, and reads
           P no more) */
        prefix_read = *prefix != 0 && (job->syntax_only || env->cxx_prefix);
        if (prefix_read && !env->cxx_prefix) {
            driver::buffer_append_string(&job->predefines, "#include \"");
            driver::buffer_append_string(&job->predefines, prefix);
            driver::buffer_append_string(&job->predefines, "\"\n");
        }
    }
    driver::buffer_append(&job->predefines, "", 1);
    job->pp_options.predef = job->predefines.data;
    /* (a named pipe's bytes are in stdin_src too; it keeps its name, so a
       quoted include is looked for beside it) */
    if (job->stdin_src && !strcmp(job->main_file, "-")) {
        job->pp_options.main = "<stdin>";
    } else {
        job->pp_options.main = job->main_file;
    }
    job->pp_options.main_src = job->stdin_src,
    job->pp_options.main_len = job->stdin_len;
    if (prefix_read) {
        job->pp_options.main_src = "";
        job->pp_options.main_len = 0;
    }
    if (job->cxx && job->syntax_only && !c_preprocessor) {
        /* a C++ compile: the C++ front end reads the file and the
           predefines itself (driver_job_compile_cplusplus); C's
           preprocessor only reports the code generator's diagnostics, so it
           reads neither (a C rule must not end the C++ job); unless it
           parses this preprocessor's tokens */
        job->pp_options.predef = "";
        job->pp_options.main_src = "";
        job->pp_options.main_len = 0;
    }
    if (job->rust) {
        /* (it only reports the code generator's diagnostics) */
        job->pp_options.predef = "";
        job->pp_options.main_src = "";
        job->pp_options.main_len = 0;
    }
    if (job->unsigned_char >= 0) {
        job->pp_options.unsigned_char = job->unsigned_char;
    } else {
        job->pp_options.unsigned_char = job->target_linux;
    }
    job->pp_options.cwd = env->cwd;
    job->pp_options.errfd = job->errfd;
    if (job->diagnostic_color) {
        job->pp_options.diag_color = job->diagnostic_color;
    } else {
        job->pp_options.diag_color = 0;
    }
    job->pp_options.diag_nocaret = job->no_caret;
    job->pp_options.diag_show_id = job->show_diagnostic_id;
    job->pp_options.diag_style = job->diagnostic_style;
    job->pp_options.diag_unicode = job->diagnostic_unicode;
    job->pp_options.diag_format = job->diagnostic_format;
    job->pp_options.argv = argv;
    job->pp_options.argc = argc;
    job->pp_options.error_limit = job->error_limit;
    job->pp_options.macro_bt_limit = job->macro_backtrace_limit;
    job->pp_options.spell_limit = job->spell_checking_limit;
    job->pp_options.wargs = job->warning_arguments,
    job->pp_options.nwargs = job->warning_argument_count;
    job->pp_options.asm_mode = job->asm_mode;
    job->pp_options.split_dollars = job->asm_mode;
    for (int i = 0; i < job->cxx_argument_count; i++)
        if (!strcmp(job->cxx_arguments[i], "-fdollars-in-identifiers"))
            job->pp_options.split_dollars = 0;
        else if (!strcmp(job->cxx_arguments[i], "-fno-dollars-in-identifiers"))
            job->pp_options.split_dollars = job->asm_mode;
    if (job->prefix_map) {
        char *eq = strchr(job->prefix_map, '=');

        if (eq) {
            *eq = 0;
            job->pp_options.prefix_from = job->prefix_map;
            job->pp_options.prefix_to = eq + 1;
        }
    }
}

static void job_init(driver::Job *job, port::JobRegion *br,
                     const driver::Environment *env);

static void job_defaults(driver::Job *job)
{
    /* Linux defaults as clang's: PIE, asynchronous unwind tables (CFI); Windows has neither (its
	   unwind tables are SEH's, PLAN-win64.md WIN3) */
    {
        int hl = !job->darwin && !job->target_win64;

        /* Windows: SEH unless -fno-asynchronous-unwind-tables without -funwind-tables (clang) */
        job->no_seh =
            job->target_win64 && job->cfi == 0 && job->unwind_tables != 1;
        if (job->pie < 0) {
            if (hl && !job->pic) {
                job->pie = 2;
            } else {
                job->pie = 0;
            }
        }
        if (job->cfi < 0)
            job->cfi = hl && !job->freestanding;
        /* exceptions need unwind tables, whatever -f[no-]asynchronous-unwind-tables said (clang) */
        if (hl && driver::exceptions(job))
            job->cfi = 1;
    }
}

#ifdef __cplusplus
struct CxxBoundary {
    driver::Job *job;
    const driver::Environment *env;
    pp::Context *p;
    int delta_argc;
    char **delta_argv;
    cc::Options
        *options; /* the code generator's, whose -g file name is the unit's */
    /* the unit's own command line parsed again (cxx_delta), until the
       translation unit is compiled */
    driver::Job *delta_job;
    port::JobRegion *delta_regions;
    char *defines; /* the macros of the delta (cxx_delta) */
    static constexpr size_t defines_capacity = 1 << 16;
};

static void cxx_delta_release(driver::CxxBoundary *b)
{
    if (!b->delta_regions)
        return;
    driver::Job *j = b->delta_job;
    if (j) {
        free(j->warning_arguments);
        free(j->cxx_arguments);
        driver::buffer_free(&j->predefines);
        driver::buffer_free(&j->command_line_defines);
        driver::buffer_free(&j->include_text);
        driver::buffer_free(&j->include_macros_text);
        driver::buffer_free(&j->rust_configuration);
        driver::buffer_free(&j->rust_externals);
        free(j);
    }
    free(b->defines);
    b->defines = nullptr;
    port::job_region_pool_give(&driver::buffer_pool, b->delta_regions);
    b->delta_job = nullptr;
    b->delta_regions = nullptr;
}

/* the unit's own command line after a precompiled header's prefix: the job
   it describes is parsed once more, checked against the PCH as at the start
   of any use, and gives the include path, warnings and the macros the prefix
   did not have (CplusplusDelta) */
static int cxx_delta(void *context, CplusplusDelta *out)
{
    auto *b = static_cast<driver::CxxBoundary *>(context);
    if (!b->delta_argc)
        return 1;
    driver::cxx_delta_release(b); /* (once per unit) */
    /* the job lives until the unit is compiled (the path and arguments
       given out are in it): cxx_delta_release, after cplusplus_compile */
    auto *j = static_cast<driver::Job *>(calloc(1, sizeof(driver::Job)));
    b->delta_regions = port::job_region_pool_take(&driver::buffer_pool);
    b->delta_job = j;
    b->defines = static_cast<char *>(malloc(b->defines_capacity));
    if (!j || !b->defines) {
        dprintf(b->job->errfd, "vcc: error: out of memory\n");
        return 0;
    }
    driver::job_init(j, b->delta_regions, b->env);
    j->pch_cwd = b->env->cwd;
    driver::searchpath_alloc(j, b->delta_argc, b->env);
    if (driver::cmdline_parse(j, b->delta_argc, b->delta_argv) ||
        driver::cmdline_check(j, b->env->outfd))
        return 0;
    driver::job_defaults(j);
    driver::pch_implicit(j);
    if (j->pch_path && driver::pch_use(j))
        return 0;
    driver::searchpath_build(j, b->env);
    driver::job_pp_options_prepare(j, b->env);
    out->search = &j->pp_options;
    out->arguments = j->cxx_arguments;
    out->argument_count = j->cxx_argument_count;
    /* what the unit's command line defines that the prefix's does not,
       whole lines (a macro's last) in the order given */
    size_t n = defines_delta(
        b->job->command_line_defines.data, b->job->command_line_defines.length,
        j->command_line_defines.data, j->command_line_defines.length,
        b->defines, b->defines_capacity);
    if (n == SIZE_MAX) {
        dprintf(b->job->errfd,
                "vcc: error: the macros of the command line are more than %zu "
                "bytes\n",
                b->defines_capacity);
        return 0;
    }
    out->defines = b->defines;
    out->defines_length = n;
    return 1;
}

static void cxx_boundary_reached(void *context, const char **path)
{
    auto *b = static_cast<driver::CxxBoundary *>(context);

    driver::Files f = {.main_file = b->job->main_file,
                       .output_file = b->job->output_file,
                       .depfile = b->job->depfile,
                       .depfile_target = b->job->depfile_target};

    b->env->cxx_boundary(b->env->cxx_boundary_context, &f);
    b->delta_argc = f.delta_argc;
    b->delta_argv = f.delta_argv;
    if (strcmp(f.main_file, b->job->main_file))
        pp::dependency_main_set(b->p, f.main_file);
    b->job->main_file = f.main_file;
    b->options->dbg_name = f.main_file;
    b->job->output_file = f.output_file;
    b->job->depfile = f.depfile;
    b->job->depfile_target = f.depfile_target;
    *path = f.main_file;
}
#endif

/* a C++ translation unit (frontend/cplusplus):
   the predefines and search path the driver resolved, the code generator's
   options C has; the C preprocessor p only reports the code generator's
   diagnostics */
static int job_compile_cplusplus(driver::Job *job, pp::Context *p,
                                 const driver::Environment *env,
                                 cc::Options *co)
{
#ifdef __cplusplus
    const char *main = job->main_file;

    /* (stdin_src also holds a named pipe's bytes, which keeps its name) */
    if (!strcmp(main, "-"))
        main = "<stdin>";
    CplusplusCompileOptions o = {};
    o.text = job->stdin_src;
    o.text_length = job->stdin_len;
    o.path = main;
    o.directory = env->cwd;
    o.edition = job->cxx;
    o.gnu = !job->strict_standard;
    o.sema2 = uses_sema2(job);
    o.predefines = job->predefines.data;
    o.predefines_length = job->predefines.length - 1; /* (its '\0') */
    o.search = &job->pp_options;
    o.errfd = job->errfd;
    o.arguments = job->cxx_arguments;
    o.argument_count = job->cxx_argument_count;
    o.embed_directories = job->embed_directories;
    o.embed_directory_count = job->embed_count;
    {
        size_t l = strlen(main);
        o.preprocessed_input = (l > 2 && !strcmp(main + l - 2, ".i")) ||
                               (l > 3 && !strcmp(main + l - 3, ".ii"));
    }
    driver::CxxBoundary boundary = {
        .job = job, .env = env, .p = p, .options = co};
    o.probe = env->cxx_probe;
    o.probe_context = env->cxx_probe_context;
    if (env->cxx_boundary) {
        o.boundary = driver::cxx_boundary_reached;
        o.boundary_context = &boundary;
        o.delta = driver::cxx_delta;
        o.delta_context = &boundary;
    }
    int failed = 0;
    if (env->cxx_prefix_out) {
        *env->cxx_prefix_out = cplusplus_prefix_build(&o, p, co);
        failed = (*env->cxx_prefix_out == nullptr) || pp::error_count(p);
    } else if (env->cxx_prefix) {
        failed = cplusplus_compile_with_prefix(env->cxx_prefix, &o, p, co) ||
                 pp::error_count(p);
    } else {
        failed = cplusplus::compile_pipeline(&o, p, co) || pp::error_count(p);
    }
    pp::options_restore(p, &job->pp_options);
    driver::cxx_delta_release(&boundary);
    return failed;
#else
    (void)job, (void)p, (void)env, (void)co;
    return 1;
#endif
}

/* a Rust crate (frontend/rust, doc/PLAN-rust.md) */
static int job_compile_rust(const driver::Job *job, pp::Context *p,
                            const driver::Environment *env,
                            const cc::Options &co)
{
    rust::CompileOptions o;
    o.path = job->main_file;
    if (!strcmp(o.path, "-"))
        o.path = "<stdin>";
    o.text = job->stdin_src;
    o.text_length = job->stdin_len;
    o.directory = env->cwd;
    o.sysroot = job->sysroot;
    o.is_msvc = job->target_msvc;
    o.errfd = job->errfd;
    o.is_library = job->rust_library;
    o.is_test = job->rust_test;
    if (job->rust_configuration.length)
        o.configuration = {job->rust_configuration.data,
                           job->rust_configuration.length};
    if (job->rust_externals.length)
        o.externals = {job->rust_externals.data, job->rust_externals.length};
    if (job->rust_edition)
        o.edition = static_cast<uint32_t>(job->rust_edition);
    int failed = rust::compile(o, p, &co);
    if (pp::error_count(p))
        failed = 1;
    return failed;
}

/* whether a loop that does nothing may be taken to end: -f[no-]finite-loops, else C11 and
   later and C++, as clang */
static int job_finite_loops(const driver::Job *job)
{
    if (job->finite_loops)
        return job->finite_loops > 0;
    return job->cxx || (job->standard != 89 && job->standard != 99);
}

/* Build the code generator and front-end options from the parsed job. */
static cc::Options job_build_cc_options(const driver::Job *job,
                                        const driver::Environment *env,
                                        char *dbgdir, size_t dbgdir_size)
{
    cc::Options co = {
        .target = job->pp_options.target,
        .microsoft_abi = job->target_msvc,
        .unsigned_char = job->pp_options.unsigned_char,
        .ms_anon = job->ms_anonymous_structs || job->target_msvc,
        .strict_flex_arrays = job->strict_flex_arrays,
        .short_wchar = job->short_wchar || job->target_win64,
        .ms_bitfields =
            job->ms_bitfields >= 0 ? job->ms_bitfields : job->target_win64,
        .std = job->standard,
        .implicit_int = job->standard == 89 || job->allow_implicit_int,
        .gnu89_inline = job->gnu89_inline,
        .instrument = job->instrument_functions,
        .vcc_kernel = job->vcc_kernel,
        .lse = job->lse,
        .x86_features = job->x64_features,
        .x86_disabled = job->x64_features_disabled,
        .x86_raw = job->x64_features_raw,
        .x86_override_on = job->x64_features_forced_on,
        .x86_override_off = job->x64_features_forced_off,
        .x86_features_set = job->target_x64,
        .strict_align = job->strict_align,
        .general_regs_only = job->general_regs_only ||
                             (job->target_x64 && (job->no_sse || job->no_sse2)),
        .no_red_zone = job->no_red_zone,
        .fast_math = job->fast_math && (job->math_flags & 7) == 7,
        .fp_environment = job->rounding_math || job->strict_exceptions,
        .no_math_errno = !!(job->math_flags & 2),
        .no_fp_contract = job->no_fp_contract,
        .no_jump_tables = job->no_jump_tables,
        .no_builtin = job->freestanding || job->no_builtin,
        .implicit_fn = job->standard == 89 || job->allow_implicit_function,
        .c2y = job->standard == 23 && job->standard_version &&
               !strcmp(job->standard_version, "202400L"),
        .strict_std = job->strict_standard,
        .conv_warn = job->conversion_warning_flags,
        .dump_layouts = job->layout_checks,
        .omit_frame_pointer =
            job->target_x64 &&
            (job->omit_frame_pointer < 0 ? job->optimization_level > 0
                                         : job->omit_frame_pointer),
        .sibling_calls = job->sibling_calls,
        .outfd = env->outfd,
        .lint = job->lint,
        .opt = job->optimization_level,
        .minimum_size = job->optimize_minimum_size,
        .optimize = driver::optimization_resolve(job),
        .vir_aid = job->vir_aid,
        .wrapv = job->wrapv,
        .finite_loops = job_finite_loops(job),
        .sections = job->function_data_sections,
        .debug = job->debug,
        .dbg_version = job->dwarf_version,
        .cfi = job->cfi > 0,
        .eh = driver::exceptions(job) && !job->darwin && !job->target_win64 &&
              job->cfi > 0,
        .ms_eh = driver::exceptions(job) && job->target_win64,
        .rtti = !job->no_rtti,
        .no_exceptions = job->no_exceptions,
        /* [ext:microsoft_seh] the exception handler is registered by the SEH tables: exceptions keep them */
        .no_seh =
            job->no_seh && !(driver::exceptions(job) && job->target_win64),
        .dbg_name = job->main_file,
        .fail_walk = job->fail_walk,
        .tlsmodel = job->tls_model,
        .pic = job->target_win64 ? 0
               : job->pic        ? 2
               : job->pie        ? 1
                                 : 0,
        .default_visibility = job->default_visibility,
        .inlines_hidden = job->inlines_hidden,
        .pfe_m = job->patchable_entry_before,
        .sprot = job->stack_protector,
        .sp_gs = job->stack_protector_guard_gs,
        .autozero = job->auto_variables_zero,
        .sp_sym = job->stack_protector_guard_symbol,
        .sp_sysreg = job->stack_protector_guard_sysreg,
        .sp_off = job->stack_protector_guard_offset,
        .sp_reg = job->stack_protector_guard_register};

    if (job->target_x64) {
        co.xcf = job->x64_hardening_flags;
        co.pfe_n = job->patchable_entry_count;
    }
    memcpy(co.disabled_builtins, job->disabled_builtins,
           sizeof job->disabled_builtins);
    co.vir_aid.dump_fd = job->errfd + 1;
    co.emit = job->emit_assembly;
    if (job->debug) {
        co.dbg_dir = env->cwd;
        if (!co.dbg_dir)
            co.dbg_dir = port::path_current_directory(dbgdir, dbgdir_size);
    }
    if (job->codegen_threads > 0) {
        co.nthreads = job->codegen_threads;
    } else {
        const char *threads_env = driver::environment_get(env, "VCC_THREADS");
        co.nthreads = 1;
        if (threads_env)
            co.nthreads = atoi(threads_env);
    }
    co.obj = driver::object;
    co.as = driver::assembler;
    return co;
}

/* -fsyntax-only, -S, -c of C and C++: the front end and code generator,
   then the output files */
static void job_compile(driver::Job *job, pp::Context *p,
                        const driver::Environment *env)
{
#ifndef __cplusplus
    if (job->cxx) { /* the C++ front end is C++: a C-hosted vcc has none */
        dprintf(job->errfd, "vcc: error: C++ needs a C++-hosted vcc\n");
        job->status = 1;
        return;
    }
#endif
    std::array<char, 4096> dbgdir;
    cc::Options co =
        job_build_cc_options(job, env, dbgdir.data(), dbgdir.size());
    int fd = -1;
    std::array<char, 4096> outpath;
    std::array<char, 4200> outtmp;
    bool outrename = false;
    if ((job->layout_checks || job->emit_assembly == 1) && job->output_file &&
        strcmp(job->output_file, "-")) {
        std::array<char, 4096> path;

        if (!port::path_is_absolute(job->output_file) && env->cwd)
            snprintf(path.data(), sizeof(path), "%s/%s", env->cwd,
                     job->output_file);
        else
            snprintf(path.data(), sizeof(path), "%s", job->output_file);
        snprintf(outpath.data(), sizeof(outpath), "%s", path.data());
        outrename = driver::output_temporary_name(outtmp.data(), sizeof(outtmp),
                                                  path.data());
        fd = port::file_create(outtmp.data(), 0666);
        if (fd < 0) {
            dprintf(job->errfd, "vcc: error: cannot open %s\n",
                    job->output_file);
            job->status = 1;
            return;
        }
        co.outfd = fd;
        if (outrename) {
            job->output_temporary = outtmp;
            job->output_temporary_fd = fd;
        }
    }
    {
        unsigned long long t1 = driver::clock_nanoseconds();
        port::Perf v1 = port::performance_now();

        if (job->rust)
            job->status = driver::job_compile_rust(job, p, env, co);
        else if (job->cxx)
            job->status = driver::job_compile_cplusplus(job, p, env, &co);
        else {
            if (cc::translation_unit_run(p, &co) || pp::error_count(p)) {
                job->status = 1;
            } else {
                job->status = 0;
            }
        }
        port::compile_nanoseconds += driver::clock_nanoseconds() - t1;
        port::phase_add(port::PhaseCompile, v1);
        driver::tokens_taken += pp::token_count(p);
        driver::tokens_skipped += pp::skipped_token_count(p);
    }
    job->output_temporary_fd = -1;
    if (fd >= 0) {
        if (port::file_close(fd) ||
            (!job->status && outrename &&
             port::path_rename(outtmp.data(), outpath.data()))) {
            dprintf(job->errfd, "vcc: error: cannot write %s: %s\n",
                    job->output_file, strerror(errno));
            job->status = 1;
        }
        if (job->status && outrename)
            port::path_remove(outtmp.data());
    }
    if (!job->status && job->emit_assembly == 2)
        job->status = driver::object_write(env->cwd, job->output_file,
                                           env->outfd, job->errfd, job->darwin);
    if (!job->status && job->depfile &&
        (job->emit_assembly || (job->syntax_only_given && !job->pch_build)))
        job->status = driver::depfile_write(
            p, env->cwd, job->depfile, job->depfile_target,
            job->depfile_omit_system, job->dependency_phony,
            job->depfile_first_input, nullptr, -1, job->errfd);
    if (job->report_time)
        dprintf(job->errfd, "vcc: %.1f ms\n",
                (port::clock_seconds() - job->start_time) * 1e3);
}

/* -E, -dM, -M, and -c of preprocessed assembler */
static void job_preprocess(driver::Job *job, pp::Context *p,
                           const driver::Environment *env)
{
    driver::Buffer o = {.data = nullptr};

    {
        const char *s;
        size_t l;

        pp::text_render(p, &s, &l);
        o.data = VUNCONST(char *, s);
        o.length = l;
        if (job->dump_macros) {
            char *m;

            pp::macros_dump(p, &m, &l);
            o.data = m; /* freed with the process or the next job: small */
            o.length = l;
        }
    }
    if (job->report_time) {
        dprintf(job->errfd,
                "v++: %.1f ms, %zu bytes out; include candidates %lu, %lu "
                "ruled out by the directory cache (%lu dirs probed)\n",
                (port::clock_seconds() - job->start_time) * 1e3, o.length,
                std::atomic_load(&pp::include_lookup_count),
                std::atomic_load(&pp::include_guard_skip_count),
                std::atomic_load(&pp::directory_probe_count));
    }
    if (pp::error_count(p)) {
        /* clang: -E to stdout still prints the text; with -o it writes no file */
        if (!job->compare_file && !job->object_mode &&
            !job->dependency_print_mode &&
            (!job->output_file ||
             !strcmp(job->output_file, "-"))) /* -M: nothing */
            driver::output_write(env->cwd, job->output_file, env->outfd, o.data,
                                 o.length, job->errfd);
        job->status = 1;
    } else if (job->compare_file) {
        job->status = driver::tokens_compare(
            o.data, o.length, job->compare_file, !job->compare_no_cache);
    } else if (job->object_mode) {
        job_assemble_buffer(job, env, o.data, o.length);
        if (!job->status && job->depfile)
            job->status = driver::depfile_write(
                p, env->cwd, job->depfile, job->depfile_target,
                job->depfile_omit_system, job->dependency_phony,
                job->depfile_first_input, nullptr, -1, job->errfd);
    } else {
        if (job->dependency_print_mode)
            job->status = driver::depfile_write(
                p, env->cwd, job->depfile, job->depfile_target,
                job->depfile_omit_system, job->dependency_phony,
                job->depfile_first_input, job->output_file, env->outfd,
                job->errfd);
        else
            job->status =
                driver::output_write(env->cwd, job->output_file, env->outfd,
                                     o.data, o.length, job->errfd);
        if (!job->status && job->depfile && !job->dependency_print_mode)
            job->status = driver::depfile_write(
                p, env->cwd, job->depfile, job->depfile_target,
                job->depfile_omit_system, job->dependency_phony,
                job->depfile_first_input, nullptr, -1, job->errfd);
    }
}

static VNOINLINE int job_run_one(int argc, char **argv,
                                 const driver::Environment *env);
static void job_cleanup(driver::Job *job, port::JobRegion *br);

/* (--explain apart: a call at the top of driver_job_run_one costs its token loop registers) */
/* a unit of a precompiled header, here: the prefix path with the unit's
   own command line as the delta (what a worker's child does) */
static void pch_boundary(void *context, driver::Files *files)
{
    auto *given = static_cast<driver::Files *>(context);

    files->delta_argc = given->delta_argc;
    files->delta_argv = given->delta_argv;
}

/* more than one job may be asked for: several arguments look like inputs (an
   option's value may be among them), or an -x comes after one */
static bool several_inputs_possible(int argc, char **argv)
{
    int count = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (a[0] != '-' || !a[1])
            count++;
        else if (count && !strncmp(a, "-x", 2))
            return true;
        else if (driver::option_takes_value(a))
            i++;
    }
    return count > 1;
}

/* a job for each input, as clang: the options are for all of them, an -x for
   the inputs after it, and one that fails does not stop the others */
static int job_run_inputs(InputWords *given, const driver::Environment *env)
{
    common::AutoFree arguments = static_cast<char **>(
        calloc(static_cast<size_t>(given->count) + 1, sizeof(char *)));
    int status = 0;

    if (!arguments)
        common::out_of_memory();
    /* (only read where it is false: other threads may run jobs then) */
    if (cplusplus::process_ends_after_job)
        cplusplus::process_ends_after_job = false;
    for (int input = 1; input < given->count; input++) {
        int language = 0, n = 0;

        if (given->kinds[input] != InputWordKind::Input)
            continue;
        for (int i = 1; i < input; i++)
            if (given->kinds[i] == InputWordKind::Language &&
                !strncmp(given->words[i], "-x", 2))
                language = i; /* the last one before the input */
        for (int i = 0; i < given->count; i++) {
            bool kept = given->kinds[i] == InputWordKind::Option;

            if (i == input || (language && i == language))
                kept = true;
            if (language && i == language + 1 && !given->words[language][2])
                kept = true; /* (its value) */
            if (kept)
                arguments[n++] = given->words[i];
        }
        arguments[n] = nullptr;
        int result = driver::job_run(n, arguments, env);
        if (!status)
            status = result;
    }
    return status;
}

/* a command line with several inputs: run, with *STATUS; false: one input, and
   *STATUS is as it was */
static bool job_run_several(int argc, char **argv,
                            const driver::Environment *env, int *status)
{
    if (!several_inputs_possible(argc, argv))
        return false;
    /* only the parser knows what every option takes */
    common::AutoFree words = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(char *)));
    common::AutoFree kinds = static_cast<InputWordKind *>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(InputWordKind)));
    if (!words || !kinds)
        common::out_of_memory();
    InputWords given = {
        .words = words, .kinds = kinds, .count = 0, .inputs = 0};
    port::JobRegion *regions = driver::buffer_region =
        port::job_region_pool_take(&driver::buffer_pool);
    driver::Job job;

    driver::job_init(&job, regions, env);
    job.input_words = &given;
    driver::searchpath_alloc(&job, argc, env);
    bool ended = driver::cmdline_parse(&job, argc, argv) != 0;
    bool one_output =
        job.output_file && (job.preprocess_explicit || !job.syntax_only_given);
    int parse_status = job.status;
    driver::job_cleanup(&job, regions);
    if (ended) {
        *status = parse_status;
        return true;
    }
    int last = 0, unused = 0; /* the last input, and an -x after it */
    for (int i = 1; i < given.count; i++) {
        if (given.kinds[i] == InputWordKind::Input)
            last = i;
        else if (given.kinds[i] == InputWordKind::Language && last < i &&
                 !strncmp(given.words[i], "-x", 2))
            unused = i;
    }
    if (!last || (given.inputs < 2 && unused < last))
        return false;
    if (unused > last) {
        const char *language = given.words[unused] + 2;

        if (!*language)
            language = given.words[unused + 1];
        dprintf(env->errfd,
                "vcc: warning: '-x %s' after last input file has no effect\n",
                language);
    }
    if (given.inputs > 1 && one_output) {
        dprintf(env->errfd, "vcc: error: cannot specify -o when generating "
                            "multiple output files\n");
        *status = 1;
        return true;
    }
    *status = driver::job_run_inputs(&given, env);
    return true;
}

/* whether sema2 analyses the unit of this command line: it has no prefix, so
   it reads the header of an -include-pch as an -include (doc/PLAN-pch.md) */
static bool unit_for_sema2(int argc, char **argv,
                           const driver::Environment *env)
{
    port::JobRegion *regions = driver::buffer_region =
        port::job_region_pool_take(&driver::buffer_pool);
    driver::Environment quiet = *env;
    driver::Job job;

    quiet.errfd = -1; /* the job itself says what is wrong */
    driver::job_init(&job, regions, &quiet);
    driver::searchpath_alloc(&job, argc, &quiet);
    bool sema2 =
        !driver::cmdline_parse(&job, argc, argv) && driver::uses_sema2(&job);
    driver::job_cleanup(&job, regions);
    return sema2;
}

int job_run(int argc, char **argv, const driver::Environment *env)
{
    int x = driver::explain_run(argc, argv, env);

    if (x < 0 && driver::job_run_several(argc, argv, env, &x))
        return x;

    if (x < 0 && !env->cxx_boundary) {
        driver::PchPrefix prefix = {};
        std::array<char, 4096> here;
        const char *cwd = env->cwd;

        if (!cwd && port::path_current_directory(here.data(), here.size()))
            cwd = here.data();
        bool opened = cwd && driver::pch_prefix_open(cwd, argc, argv, &prefix);

        if (opened && driver::unit_for_sema2(argc, argv, env)) {
            driver::pch_prefix_close(&prefix);
            opened = false;
        }
        if (opened) {
            driver::Environment e = *env;
            driver::Files unit = {.delta_argc = argc, .delta_argv = argv};

            e.cxx_boundary = driver::pch_boundary;
            e.cxx_boundary_context = &unit;
            x = driver::job_run_one(prefix.argc, prefix.argv, &e);
            driver::pch_prefix_close(&prefix);
            return x;
        }
    }

    if (x >= 0) {
        return x;
    }
    return driver::job_run_one(argc, argv, env);
}

/* a job before its command line: the defaults the options start from */
static void job_init(driver::Job *job, port::JobRegion *br,
                     const driver::Environment *env)
{
    *job = driver::Job{
        .errfd = env->errfd,
        .predefines = {.region = &br[0]},
        .command_line_defines = {.region = &br[1]},
        .include_text = {.region = &br[2]},
        .include_macros_text = {.region = &br[3]},
#if defined(__x86_64__) && !defined(__APPLE__)
        .target_x64 = 1,
#endif
        .ms_bitfields = -1,
        .hosted = 1,
        .raw_assembler = -1,
        .march_has_lse = -1,
        .mcpu_has_lse = -1,
        .pie = -1,
        .unwind_tables = -1,
        .cfi = -1,
        .x64_cpu = "x86-64",
        .omit_frame_pointer = -1,
        .unsigned_char = -1,
        .trigraphs = -1,
    /* no --target: the host's own userland (Darwin on a Mac, glibc aarch64 or x86-64 on Linux) */
#ifdef __APPLE__
        .darwin = 1,
#endif
#if defined(__x86_64__) && !defined(__APPLE__)
        .gnu89_inline = -1, /* x86_64-linux-gnu */
#endif
    };
}

/* Stage 1: parse command-line options, check target features and warnings. */
static bool job_parse_and_validate(driver::Job *job, int argc, char **argv,
                                   const driver::Environment *env)
{
    driver::searchpath_alloc(job, argc, env);
    if (driver::cmdline_parse(job, argc, argv))
        return false;
    if (driver::target_features_check(job, argc, argv))
        return false;
    common::job_fail_fd = job->errfd;
    common::job_name = job->main_file;
    common::job_internal_error = false;
    if (driver::cmdline_check(job, env->outfd))
        return false;
    if (driver::warning_groups_check(job))
        return false;
    return true;
}

/* Stage 2: resolve compilation mode, read stdin if needed, and compute default
   output file names.  Returns false if the job already ended or failed. */
static bool job_resolve_mode_and_outputs(driver::Job *job,
                                         const driver::Environment *env)
{
    if (job->preprocess_explicit) { /* clang: -E wins over -c, -S, -fsyntax-only */
        job->object_mode = 0;
        job->emit_assembly = 0;
        job->syntax_only = job->layout_checks || job->lint;
        job->pch_build = 0;
    }
    if (job->pch_build) {
        job->object_mode = 0;
        job->emit_assembly = 0;
        job->syntax_only = 1;
    }
    if (job->syntax_only_given) { /* (and -fsyntax-only over -c and -S) */
        job->object_mode = 0;
        job->emit_assembly = 0;
        if (job->raw_assembler == 1) {
            dprintf(job->errfd, "vcc: warning: %s: 'assembler' input unused\n",
                    job->main_file);
            return false;
        }
        if (job->asm_mode) /* a .S is preprocessed, as in clang */
            job->syntax_only = 0;
    }
    if (job->target_without_code &&
        (job->object_mode || job->emit_assembly == 1)) {
        dprintf(job->errfd, "vcc: error: unsupported target '%s'\n",
                job->target_name);
        job->status = 1;
        return false;
    }
    if (driver::input_read(job, env))
        return false;
    if (job->pch_build && !job->output_file) {
        if (snprintf(job->object_name_buffer, sizeof job->object_name_buffer,
                     "%s.gch", job->main_file) >=
            static_cast<int>(sizeof job->object_name_buffer)) {
            dprintf(job->errfd, "vcc: error: the name of %s.gch is too long\n",
                    job->main_file);
            job->status = 1;
            return false;
        }
        job->output_file = job->object_name_buffer;
    }
    if (job->emit_assembly == 1 && !job->object_mode && !job->output_file &&
        !job->layout_checks) {
        job->output_file =
            driver::object_name(job->main_file, job->object_name_buffer,
                                sizeof(job->object_name_buffer));
        job->object_name_buffer[strlen(job->object_name_buffer) - 1] = 's';
    }
    if (job->raw_assembler == 1 && !job->object_mode) {
        dprintf(job->errfd, "vcc: error: %s: assembler input needs -c\n",
                job->main_file);
        job->status = 2;
        return false;
    }
    if (job->object_mode && job->raw_assembler != 1) {
        driver::object_state_acquire();
        if (!job->output_file)
            job->output_file =
                driver::object_name(job->main_file, job->object_name_buffer,
                                    sizeof(job->object_name_buffer));
        if (!job->asm_mode) {
            job->syntax_only = 1;
            job->emit_assembly = 2;
        }
    }
    return true;
}

/* Stage 3: resolve depfile names, target defaults, PCH, search paths,
   predefined macros, and pp::Opts. */
static bool job_prepare_preprocessor(driver::Job *job,
                                     const driver::Environment *env, int argc,
                                     char **argv)
{
    driver::depfile_names(job);
    driver::job_defaults(job);
    job->pch_cwd = env->cwd;
    driver::pch_implicit(job);
    if (job->pch_path && !job->pch_ignore && driver::pch_use(job)) {
        job->status = 1;
        return false;
    }
    driver::searchpath_build(job, env);
    driver::job_pp_options_prepare(job, env);
    driver::predef_build(job);
    driver::job_pp_options_finish(job, env, argc, argv);
    return true;
}

/* Stage 4: execute the resolved action (token hash, compile, or preprocess). */
static void job_execute(driver::Job *job, pp::Context *p,
                        const driver::Environment *env, int argc, char **argv)
{
    if (job->token_hash) {
        driver::tokens_hash_run(job, p, env);
        return;
    }
    if (job->syntax_only) {
        driver::job_compile(job, p, env);
        if (job->pch_build && !job->status)
            job->status = driver::pch_write(job, p, env->cwd, job->output_file,
                                            argc, argv);
        if (job->pch_build && !job->status && job->depfile)
            job->status = driver::depfile_write(
                p, env->cwd, job->depfile, job->depfile_target,
                job->depfile_omit_system, job->dependency_phony,
                job->depfile_first_input, nullptr, -1, job->errfd);
        return;
    }
    driver::job_preprocess(job, p, env);
}

/* Stage 5: release job buffers, regions, and per-thread object state. */
static void job_cleanup(driver::Job *job, port::JobRegion *br)
{
    common::job_fail_fd = 2;
    common::job_name = nullptr;
    free(job->warning_arguments);
    free(job->cxx_arguments);
    job->warning_arguments = nullptr;
    job->cxx_arguments = nullptr;
    driver::buffer_free(&job->predefines);
    driver::buffer_free(&job->command_line_defines);
    driver::buffer_free(&job->include_text);
    driver::buffer_free(&job->include_macros_text);
    driver::buffer_free(&job->rust_configuration);
    driver::buffer_free(&job->rust_externals);
    port::job_region_pool_give(&driver::buffer_pool, br);
    driver::buffer_region = nullptr;
    driver::object_state_release();
}

static VNOINLINE int job_run_one(int argc, char **argv,
                                 const driver::Environment *env)
{
    port::JobRegion *br = driver::buffer_region =
        port::job_region_pool_take(&driver::buffer_pool);
    driver::Job jobstore, *job = &jobstore;
    driver::direct_output = env->direct_output;
    driver::job_init(job, br, env);

    if (!job_parse_and_validate(job, argc, argv, env) ||
        !job_resolve_mode_and_outputs(job, env)) {
        job_cleanup(job, br);
        return job->status;
    }
    if (job->raw_assembler == 1) {
        driver::source_assemble(job, env);
        job_cleanup(job, br);
        return job->status;
    }
    if (!job_prepare_preprocessor(job, env, argc, argv)) {
        job_cleanup(job, br);
        return job->status;
    }

    job->start_time = port::clock_seconds();
    pp::Context *p = nullptr;
    {
        /* pp_open lexes the main file: a full identifier table ends the job. */
        static thread_local jmp_buf jo;
        const void *saved_cxx_binding = cplusplus_analysis_binding_save();
        const int held = port::mutexes_held();
        if (setjmp(jo)) {
            port::mutexes_release(held);
            common::job_jb = nullptr;
            cplusplus_analysis_binding_restore(saved_cxx_binding);
            job->status = common::job_failure_status();
            job_cleanup(job, br);
            return job->status;
        }
        common::job_jb = &jo;
        p = pp::pp_open(&job->pp_options);
        common::job_jb = nullptr;
        VCHECK(cplusplus_analysis_binding_save() == saved_cxx_binding);
    }
    if (!p) {
        job->status = 1;
        job_cleanup(job, br);
        return job->status;
    }

    if (job->cxx &&
        (env->cxx_prefix_out ||
         cplusplus_prefix_checked(job->cxx_arguments, job->cxx_argument_count)))
        pp::prefix_track(p);

    jmp_buf jb;
    pp::fatal_jump_set(p, &jb);
    const void *saved_cxx_binding = cplusplus_analysis_binding_save();
    const int held = port::mutexes_held();
    if (setjmp(jb)) {
        port::mutexes_release(held);
        common::job_jb = nullptr;
        cplusplus_analysis_binding_restore(saved_cxx_binding);
        job->status = common::job_failure_status();
        if (job->output_temporary_fd >= 0) {
            port::file_close(job->output_temporary_fd);
            port::path_remove(job->output_temporary.data());
            job->output_temporary_fd = -1;
        }
    } else {
        common::job_jb = &jb;
        job_execute(job, p, env, argc, argv);
        VCHECK(cplusplus_analysis_binding_save() == saved_cxx_binding);
    }

    common::job_jb = nullptr;
    if (common::job_internal_error)
        job->status = common::job_failure_status();
    pp::diag_summary_print(p);
    if (env->cxx_prefix_out && *env->cxx_prefix_out)
        cplusplus_prefix_keep_context(*env->cxx_prefix_out, &job->pp_options);
    else
        pp::pp_close(p);
    job_cleanup(job, br);
    return job->status;
}

} // namespace driver
