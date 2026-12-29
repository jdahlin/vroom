#ifndef VCC_FRONTEND_CPLUSPLUS_COMPILE_H
#define VCC_FRONTEND_CPLUSPLUS_COMPILE_H
/*
 * compile.h: one C++ translation unit compiled for the driver
 * (driver/job.cpp): preprocessed, parsed and analysed by
 * frontend/cplusplus, lowered to VIR (sema2/lower/) and compiled by the
 * code generator.
 */
#include "frontend/cplusplus/prefix-fact.h"
#include "frontend/cplusplus/c-front-end.h"

#include "common/message.h"
#include "diag/warning-choice.h"

#include <optional>
#include <string_view>

namespace cplusplus
{

/* What a command chooses of the language, its diagnostics and the developer
   outputs, beside the edition.  Empty: not said, so the edition or the target
   decides.  Strings belong to who fills it */
struct FrontEndOptions {
    std::optional<bool> microsoft_extensions;
    bool microsoft_compatibility = false; /* with them */
    std::optional<bool> declspec;         /* the keyword */
    std::optional<bool> blocks;
    std::optional<bool> trigraphs;
    std::optional<bool> dollar_in_identifiers;
    std::optional<bool> char8_type; /* the keyword char8_t */
    std::optional<bool> aligned_new;
    std::optional<bool> sized_deallocation;
    std::optional<bool> uninstantiated_templates_checked;
    bool operator_names = true; /* `and`, `or`, `not` are operators */
    bool matrix_types = false;
    bool address_field_padding = false; /* -fsanitize-address-field-padding */
    /* implementation limits ([implimits]) */
    std::optional<uint32_t> template_depth;
    std::optional<uint32_t> constexpr_depth;
    std::optional<uint32_t> constexpr_steps;

    common::VspanRange<const diag::WarningChoice> warnings; /* in order */
    bool warnings_off = false;
    bool pedantic_errors = false; /* what the standard has not is an error */

    /* for developers: names of outputs, by commas (dump/dump.h; "help": the
       list), and what changes them */
    std::string_view outputs;
    bool only_lexical_diagnostics = false; /* none of phase 7 */
    bool parser_fallbacks = false; /* declarations kept as tokens are told */
    bool analysis_statistics = false;
    bool analysis_notes = false;
    std::optional<uint32_t> speculation_limit; /* the parser's tries */
};

/* a command's word that says one of the first fields above, up to the limits;
   false: it says none */
bool language_word_read(const char *word, FrontEndOptions &options);

} // namespace cplusplus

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
    /* clang's predefined macros and the command line's -D/-U/-include, as
       #define/#undef/#include lines (the driver's predefine text) */
    const char *predefines;
    size_t predefines_length;
    const pp::Opts *search; /* the include search path (dirs, nquote, ...) */
    /* who takes the messages that are at no place in a source; NULL: they are
       written to errfd */
    const common::MessageSink *messages;
    int errfd; /* what developers ask for beside co->outfd's, and the above */
    const cplusplus::FrontEndOptions *options; /* NULL: in `arguments` */
    /* the options as a command's words, in order:
       -W..., -w, -pedantic, -pedantic-errors, -fms-extensions,
       -fms-compatibility, -f[no-]char8_t, -[f][no-]trigraphs,
       -f[no-]dollars-in-identifiers, -fno-operator-names, and the
       developer outputs -fcxx-dump=WHAT[,WHAT...] (`vcc -fcxx-dump=help`) */
    const char *const *arguments;
    int argument_count;
    /* --embed-dir */
    const char *const *embed_directories;
    int embed_directory_count;
    int objective_cxx;      /* -x objective-c++, or a .mm */
    int preprocessed_input; /* the main file is a .i or .ii */
    /* the boundary (doc/PLAN-header-sharing.md, I1), or NULL.  The
       preprocessor p was opened without the main file (main_src "",
       main_len 0), so its tokens end after the predefines and the -include
       files.  Their declarations are parsed and analysed, then this is
       called once, with the analysis at rest and the main file not opened:
       it may name another main file in *path (which is then read from
       there, not from `text`), and give lines of #define and #undef in
       *definitions, which are run before it.  The translation unit goes on
       with that file.  What the compile gives is that of the same command
       line without a boundary */
    void (*boundary)(void *context, const char **path,
                     const char **definitions);
    void *boundary_context;
    /* set when that does not hold, and the unit is to be compiled without a
       boundary: before the call when it holds for no main file (an error in
       a template definition made for the -include files), else by the end
       of the compile, which then fails without an output (the main file
       declares what such a definition would have found).  Not NULL when
       there is a boundary */
    bool *boundary_missed;
    /* with boundary, or NULL: the unit may not include the -include files
       itself, and what it reaches and depends on of them is told
       (frontend/cplusplus/prefix-fact.h).  The files it does not reach are no
       dependencies of the compile */
    cplusplus::PrefixWatch *prefix_watch;
    /* with boundary: what `text` has before it are the module- and
       import-declarations the main file has too (doc/PLAN-modules.md, MO6).
       The units they import are analysed; the main file is read from its
       first line, and sees of them what it imports */
    int units_ahead;
    int module_unit; /* -x c++-module: it must have a module-declaration */
};

/* the C preprocessor's __has_* queries of a C++ unit answered as the front
   end has them, with -std=gnu++NN and its options */
void cplusplus_feature_checks(pp::Opts *o, bool gnu,
                              const cplusplus::FrontEndOptions &options);

/* 0 if the translation unit compiled; 1 after an error, a diagnostic on
   errfd (also for a construct lowering has no rule for yet).  With
   -fcxx-dump= the outputs asked for go to co->outfd, the translation unit
   is taken only as far as they need, and code is generated only when -S or
   -c asks for it too */
int cplusplus_compile(const struct CplusplusCompileOptions *o, pp::Context *p,
                      const cc::Options *co);

namespace cplusplus
{

/* -ftemplate-depth=N (or GCC's -ftemplate-depth-N), -fconstexpr-depth=N,
   -fconstexpr-steps=N, the limits a program may ask for: how long the
   option's name is, before the = (0: another option) */
size_t limit_name_length(const char *argument);
/* its N, as clang reads an unsigned value (decimal, or with a radix
   prefix: 0x, 0b, 0o, 0); false: `argument` names none */
bool limit_value(const char *argument, uint32_t &limit);

/* Run the C++ compilation pipeline (lex -> pp -> parse -> sema -> lower/mangle
   -> codegen/emit), stopping early when requested by -fsyntax-only or
   -fcxx-dump=.  Returns 0 on success, 1 on error. */
int compile_pipeline(const CplusplusCompileOptions *o, pp::Context *p,
                     const cc::Options *co);

} // namespace cplusplus

#endif
