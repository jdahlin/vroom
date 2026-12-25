#ifndef VCC_FRONTEND_CPLUSPLUS_COMPILE_H
#define VCC_FRONTEND_CPLUSPLUS_COMPILE_H
/*
 * compile.h: one C++ translation unit compiled for the driver
 * (driver/job.cpp): preprocessed, parsed and
 * analysed by frontend/cplusplus, lowered to C's AST and compiled by C's
 * code generator.  The interface is C's, so that the driver needs no C++
 * type; only a C++-hosted build (VCC_LANG=c++) has the front end.
 */
#include "frontend/cplusplus/c-front-end.h"

#ifdef __cplusplus
extern "C" {
#endif

struct CplusplusDelta {
    const pp::Opts *search; /* the include path */
    const char *defines;    /* #define / #undef lines to run */
    size_t defines_length;
    const char *const
        *arguments; /* warning options (as cplusplus_compile_options) */
    int argument_count;
};

struct CplusplusCompileOptions {
    const char *path; /* the main file, as the command line names it */
    /* the main file's bytes when it is not read from path (standard input,
       path "<stdin>"), or NULL */
    const char *text;
    size_t text_length;
    /* the directory relative paths are read from, or NULL: the process's */
    const char *directory;
    int edition; /* the standard's year as -std= gives it: 98 .. 26 */
    int gnu;     /* -std=gnu++NN */
    /* the unit is analysed by sema2 (doc/PLAN-sema2.md), else by the old
       analysis: driver/job.cpp's uses_sema2 decides */
    bool sema2;
    /* ... the old one, because of -g alone */
    bool old_for_debug_info;
    /* clang's predefined macros and the command line's -D/-U/-include, as
       #define/#undef/#include lines (the driver's predefine text) */
    const char *predefines;
    size_t predefines_length;
    const pp::Opts *search; /* the include search path (dirs, nquote, ...) */
    int errfd;              /* where diagnostics go */
    /* the options the front end reads itself, in command-line order:
       -W..., -w, -pedantic, -pedantic-errors, -fms-extensions,
       -fms-compatibility, -f[no-]char8_t, -[f][no-]trigraphs,
       -f[no-]dollars-in-identifiers, -fno-operator-names, and the
       developer outputs -fcxx-dump=WHAT[,WHAT...] (`vcc -fcxx-dump=help`) */
    const char *const *arguments;
    int argument_count;
    /* --embed-dir */
    const char *const *embed_directories;
    int embed_directory_count;
    int preprocessed_input; /* the main file is a .i or .ii */
    /* called once with -fcxx-prefix=, after the prefix is analysed and
       before the main file is opened; may change path.  Or NULL */
    void (*boundary)(void *context, const char **path);
    void *boundary_context;
    /* with -fcxx-prefix= from a precompiled header (doc/PLAN-pch.md): called
       after boundary, before the main file: what the translation unit's own
       command line changes of the state the prefix was analysed in (clang's
       rules for a PCH: the include path and warnings are the unit's, its
       extra macros are defined after the PCH's).  Returns 0 on failure */
    int (*delta)(void *context, struct CplusplusDelta *out);
    void *delta_context;
    /* told of every path the preprocessor asks about (the process's view) */
    void (*probe)(void *context, const char *path);
    void *probe_context;
};

/* the C preprocessor's __has_* queries of a C++ unit answered as the front
   end has them: -std=gnu++NN, the analysis and the -f options among its arguments */
void cplusplus_feature_checks(pp::Opts *o, bool gnu, bool sema2,
                              const char *const *arguments, int count);

/* -fcxx-prefix='s file, or "" */
const char *cplusplus_prefix(const char *const *arguments, int count);
/* -fcxx-prefix-checked */
bool cplusplus_prefix_checked(const char *const *arguments, int count);

/* 0 if the translation unit compiled; 1 after an error, a diagnostic on
   errfd (also for a construct lowering has no rule for yet).  With
   -fcxx-dump= the outputs asked for go to co->outfd, the translation unit
   is taken only as far as they need, and code is generated only when -S or
   -c asks for it too */
int cplusplus_compile(const struct CplusplusCompileOptions *o, pp::Context *p,
                      const cc::Options *co);

/* HU3: in-process immutable prefix snapshot (zero fork(), cross-platform).
   Build once per prefix group, compile any number of TUs concurrently on
   worker threads against the read-only prefix, then destroy. */
struct CplusplusPrefix;
struct CplusplusPrefix *
cplusplus_prefix_build(const struct CplusplusCompileOptions *o, pp::Context *p,
                       const cc::Options *co);
/* after a successful build: the prefix takes the job's preprocessor, which
   the job no longer closes */
void cplusplus_prefix_keep_context(struct CplusplusPrefix *prefix,
                                   const pp::Opts *options);
int cplusplus_compile_with_prefix(const struct CplusplusPrefix *prefix,
                                  const struct CplusplusCompileOptions *o,
                                  pp::Context *p, const cc::Options *co);
void cplusplus_prefix_destroy(struct CplusplusPrefix *prefix);

/* Opaque save/restore of the C++ front end's thread-local analysis binding
   across setjmp/longjmp job recovery points. */
const void *cplusplus_analysis_binding_save(void);
void cplusplus_analysis_binding_restore(const void *saved);

/* the text of a file that the front end reads in place of the file's on
   disk, or NULL to read it: vpp --rename-symbol's edited files, read by
   every translation unit of its second pass.  Set while no translation unit
   runs; the hook is called from any thread, and the text must stay as it is
   until the hook is unset */
using CplusplusSourceOverlay = const char *(*)(void *context, const char *path,
                                               size_t *length);
void cplusplus_source_overlay_set(CplusplusSourceOverlay hook, void *context);

#ifdef __cplusplus
}

namespace cplusplus
{

/* -ftemplate-depth=N, or GCC's -ftemplate-depth-N */
bool is_template_depth(const char *argument);
/* its N, as clang reads an unsigned value (decimal, or with a radix
   prefix: 0x, 0b, 0o, 0); false: `argument` names none */
bool template_depth_value(const char *argument, uint32_t &depth);

/* High-level compilation passes of the C++ front end and back end. */
enum class PipelineStage {
    Lex,
    Preprocess,
    Parse,
    Sema,
    Lower,
    CodegenAndEmit,
};

/* Run the C++ compilation pipeline (lex -> pp -> parse -> sema -> lower/mangle
   -> codegen/emit), stopping early when requested by -fsyntax-only or
   -fcxx-dump=.  Returns 0 on success, 1 on error. */
int compile_pipeline(const CplusplusCompileOptions *o, pp::Context *p,
                     const cc::Options *co);

} // namespace cplusplus
#endif

#endif
