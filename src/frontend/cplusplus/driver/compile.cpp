/* compile.cpp: one C++ translation unit for the driver (parse, analyse, lower, write). */
#include <array>
#include <stdlib.h>
/*
 * compile.cpp: one C++ translation unit for the driver
 * (include/frontend/cplusplus/compile.h).
 *
 * The driver has already resolved the command line as it does for C: the
 * predefined macros (clang++'s, from -std=, -O and the target), -D, -U and
 * -include as the text of "<built-in>", and the include search path.  The
 * C++ preprocessor takes both as they are: its own predefined macros are
 * off (clang's -undef) and the driver's text is its command line, so C and
 * C++ see the same macros and headers.  The options that change how the
 * front end reads the file, and its developer outputs (-fcxx-dump=,
 * dump/dump.h), it reads itself from o->arguments.
 */
#include "../cplusplus-internal.h"
#include "../dump/dump.h"
#include "frontend/cplusplus/compile.h"
#include "../sema2/sema2.h"
#include "frontend/cplusplus/emit-unit.h"
#include "common/span.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

static bool compile_write(int fd, const OwnedBuffer &b);

/* the implementation's choices for the target the driver compiles for */
static ImplementationDefinedBehavior
compile_behavior(const CplusplusCompileOptions *o, const cc::Options *co)
{
    StandardEdition edition = StandardEdition::Cplusplus17;
    switch (o->edition) {
    case 98:
    case 3:
        edition = StandardEdition::Cplusplus98;
        break;
    case 11:
        edition = StandardEdition::Cplusplus11;
        break;
    case 14:
        edition = StandardEdition::Cplusplus14;
        break;
    case 20:
        edition = StandardEdition::Cplusplus20;
        break;
    case 23:
        edition = StandardEdition::Cplusplus23;
        break;
    case 26:
        edition = StandardEdition::Cplusplus26;
        break;
    default:
        break;
    }
    ImplementationDefinedBehavior b =
        ImplementationDefinedBehavior::for_edition(edition, o->gnu != 0);
    /* [basic.fundamental]/7, /8, /12: the target's char, wchar_t and long
       double, as clang's target info has them */
    b.plain_char_is_signed = !co->unsigned_char;
    b.exceptions = !co->no_exceptions;
    std::array<uint64_t, cc::CcDisabledBuiltinWords> memcpy_bit = {};
    cc::builtin_disable(memcpy_bit.data(), "memcpy");
    b.builtin_memcpy = !co->no_builtin;
    for (size_t i = 0; i < memcpy_bit.size(); i++)
        if (memcpy_bit[i] & co->disabled_builtins[i])
            b.builtin_memcpy = false;
    if (co->target == pp::PpDarwin) {
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 52;
        b.array_cookie_has_element_size = true;
        b.packs_non_pod_fields = true;
        b.blocks = true;
    } else if (co->target == pp::PpLinuxX8664) {
        b.x86_64 = true;
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 63;
        b.vector_alignment_uncapped = true;
        b.va_list_is_array = true;
        b.claims_musttail = true;
        b.bit_precise_maximum_width = 8388608;
    }
    if (co->target == pp::PpWin64) {
        /* Windows x64 is LLP64; MinGW uses x87 long double, unlike MSVC. */
        b.x86_64 = true;
        b.long_width = 32;
        b.wchar_t_width = 16;
        b.wchar_t_is_signed = false;
        b.long_double_fraction_bits = 63;
        b.va_list_is_pointer = true;
        if (co->microsoft_abi) {
            b.microsoft_abi = true;
            b.microsoft_extensions = true;
            b.microsoft_compatibility = true;
            b.long_double_fraction_bits = 52;
        }
        b.claims_preserve_most = false;
        b.seh_try = true;
    }
    b.inline_under_explicit_declaration = co->opt > 0;
    return b;
}

/* the driver's search path: dirs[0..nquote) for "" only, then -I, then the
   system directories from nsys1 - 1 (-isystem, -idirafter: one search) */
static void compile_search_path(const pp::Opts *s, PreprocessorOptions &pp)
{
    for (int i = 0; i < s->ndirs; i++) {
        IncludeSearch search = IncludeSearch::Angled;
        if (i < s->nquote)
            search = IncludeSearch::Quote;
        else if (s->nsys1 && i >= s->nsys1 - 1)
            search = IncludeSearch::System;
        pp.include_directories.append({.path = s->dirs[i], .search = search});
    }
}

/* the driver's predefine text: its built-in part (before the command
   line's -D/-U) after the preprocessor's own "<built-in>" macros, less
   those it defines itself without its predefined ones ([cpp.predefined]/1:
   __cplusplus, __STDC* ...), which would be redefinitions; the rest as the
   command line */
static void compile_predefines(const CplusplusCompileOptions *o,
                               PreprocessorOptions &pp)
{
    const char *s = o->predefines, *end = s + o->predefines_length;
    const char *builtin_end = s + o->search->predef_cmdl;
    while (s < end) {
        const char *eol = static_cast<const char *>(
            memchr(s, '\n', static_cast<size_t>(end - s)));
        const char *next = end;
        if (eol)
            next = eol + 1;
        static constexpr char define[] = "#define ";
        const char *name = s + sizeof define - 1;
        bool own =
            s < builtin_end && name < next &&
            !memcmp(s, define, sizeof define - 1) &&
            (!strncmp(name, "__STDC", 6) || !strncmp(name, "__cplusplus ", 12));
        /* the driver's built-in macros in "<built-in>", the command
           line's -D, -U and -include in "<command line>", as clang
           reports their places */
        if (!own && s < builtin_end)
            memcpy(pp.built_in.extend(static_cast<size_t>(next - s)), s,
                   static_cast<size_t>(next - s));
        else if (!own)
            memcpy(pp.command_line.extend(static_cast<size_t>(next - s)), s,
                   static_cast<size_t>(next - s));
        s = next;
    }
}

/*
 * What the analysis or the lowering has no rule for, at its token: the
 * subclause, and in a note the check in vcc that refused it (its source
 * file under src/, line and function), so the gap is found at once.
 */
/* vcc's source file under src/, with '/' (a Windows __FILE__ has '\\') */
struct SourceName {
    std::array<char, 256> text{};
};

static const char *under_src(const char *path, SourceName &name)
{
    size_t n = 0;

    for (; path[n] && n + 1 < name.text.size(); n++) {
        name.text[n] = path[n];
        if (path[n] == '\\')
            name.text[n] = '/';
    }
    name.text[n] = 0;
    const char *file = strstr(name.text.data(), "/src/");
    if (file)
        return file + 5;
    return name.text.data();
}

/* the unit's messages in the toolchain's own diagnostic engine (diag/), which
   quotes the source line under each in the style and colours asked for */
class Reporter final : public sema2::DiagnosticSink
{
  public:
    Reporter(pp::Context *p, const SourceFiles &files) : p(p), files(files)
    {
        pp::diag_fatal_returns(p);
    }

    void report(int level, SourceLocation location, const char *text,
                size_t length, const char *flag = "")
    {
        pp::diag_record_emit(p, pp::diag_record_text_begin(p, level,
                                                           place(location),
                                                           text, length, flag));
    }

    template <class... Parts> void print_note(SourceLocation at, Parts... parts)
    {
        OwnedBuffer text;
        print(text.get(), parts...);
        report(pp::DiagLevelNote, at, text.data(), text.size());
    }

    void messages(const DiagnosticConsumer &diagnostics)
    {
        for (const DiagnosticMessage &m : diagnostics.messages) {
            if (m.severity == DiagnosticSeverity::Ignored)
                continue;
            OwnedBuffer text;
            diagnostic_text(m, text.get());
            report(level_of(m.severity), m.location, text.data(), text.size(),
                   diagnostic_group(m.id));
        }
    }

    /* sema2's, as each is made */
    void report(const Report &made) override
    {
        pp::DiagRecord *d = pp::diag_record_text_begin(
            p, level_of(made.severity), place(made.at), made.message,
            strlen(made.message), made.group);
        if (made.promoted)
            pp::diag_record_promoted_set(d);
        pp::diag_record_emit(p, d);
    }

  private:
    static int level_of(DiagnosticSeverity severity)
    {
        switch (severity) {
        case DiagnosticSeverity::Ignored:
        case DiagnosticSeverity::Note:
            return pp::DiagLevelNote;
        case DiagnosticSeverity::Remark:
            return pp::DiagLevelRemark;
        case DiagnosticSeverity::Warning:
            return pp::DiagLevelWarning;
        case DiagnosticSeverity::Error:
            break;
        case DiagnosticSeverity::Fatal:
            return pp::DiagLevelFatal;
        }
        return pp::DiagLevelError;
    }

    /* the location in the engine's source map, the file added when first
       reported in (0, its start, for one the front end has no file for) */
    uint32_t place(SourceLocation location)
    {
        if (files.c_preprocessor)
            return files.c_location(location); /* the engine's own */
        Optional<const SourceFiles::Entry &> e = files.find(location);
        if (!e)
            return 0;
        for (const Added &a : added)
            if (a.index == e->index)
                return a.base + (location - e->base);
        const SourceFile &file = e->file;
        uint32_t base = pp::diag_source_add(
            p, file.name, chars_of(file.physical_characters), file.size);
        for (size_t i = 0; i < file.line_directive_count(); i++) {
            SourceFile::LineDirective d = file.line_directive(i);
            pp::diag_source_line_mark(p, base, d.offset, d.physical_line + 1,
                                      d.line, d.name);
        }
        added.append({.index = e->index, .base = base});
        return base + (location - e->base);
    }

    struct Added {
        uint32_t index, base;
    };
    pp::Context *p;
    const SourceFiles &files;
    OwnedArray<Added> added;
};

/* (`o`: a unit the new analysis would have taken but for -g is told so) */
static void report_failure(const CplusplusCompileOptions *o, pp::Context *p,
                           TokenStream &tokens, const LoweringFailure &why)
{
    Reporter reporter(p, tokens.files);
    SourceLocation at = tokens.location(why.at);
    OwnedBuffer error;
    if (*why.subclause) {
        print(error.get(), "the rules of [", why.subclause,
              "] are not implemented yet");
        if (*why.detail)
            print(error.get(), ": ", why.detail);
    } else if (why.front_end)
        print(error.get(), "the C++ front end does not handle ", why.what,
              " yet");
    else {
        print(error.get(), "C++ code generation does not handle ", why.what,
              " yet");
        /* (which entity, and the first construct its symbol or definition
           needs that has no rule yet) */
        if (why.entity_text[0])
            print(error.get(), ": ", why.entity_text.data());
    }
    reporter.report(pp::DiagLevelError, at, error.data(), error.size());
    if (why.entity_at)
        reporter.print_note(tokens.location(why.entity_at), "declared here");
    if (*why.file) {
        SourceName name;
        reporter.print_note(at, "refused by vcc's ", under_src(why.file, name),
                            ":", why.line, " (", why.function, ")");
    }
    if (*why.cause_subclause) {
        SourceName cause_name;
        reporter.print_note(tokens.location(why.cause_at), "caused by [",
                            why.cause_subclause, "], refused by vcc's ",
                            under_src(why.cause_file, cause_name), ":",
                            why.cause_line, ": ", why.cause_detail);
    }
    if (*why.expected) {
        /* where the parse of a declaration kept as tokens stopped: the
           grammar a later step parses, or tokens it could not read */
        OwnedBuffer spelling, note;
        tokens.spelling(why.parse_at, spelling.get());
        print(note.get(), "the parser stopped at '");
        common::buffer_append(note.get(), spelling.data(), spelling.size());
        if (why.later_step)
            print(note.get(), "': grammar it does not parse yet");
        else
            print(note.get(), "': expected ", why.expected);
        if (*why.parse_subclause)
            print(note.get(), " ([", why.parse_subclause, "])");
        reporter.report(pp::DiagLevelNote, tokens.location(why.parse_at),
                        note.data(), note.size());
    }
}

/* -Wpsabi, found by the code generator: true if it is an error */
static bool report_psabi(void *context, uint32_t location, const char *text)
{
    DiagnosticConsumer &diagnostics =
        *static_cast<DiagnosticConsumer *>(context);
    DiagnosticMessage &m = diagnostics.issue(DiagnosticId::SemaPsabi, location);
    m << text;
    return m.severity == DiagnosticSeverity::Error;
}

/* -g: a location of the lowered AST (0: none, a node the lowering made up) */
static bool describe_location(void *context, uint32_t location,
                              const char **name, uint32_t *line,
                              uint32_t *column)
{
    if (!location)
        return false;
    SourcePosition p = static_cast<SourceFiles *>(context)->position(location);
    *name = p.file_name;
    *line = p.line;
    *column = p.column;
    return true;
}

/* the driver's C preprocessor p keeps the list -MD writes */
static void compile_dependency(void *context, const char *path, bool system)
{
    pp::dependency_note(static_cast<pp::Context *>(context), path, system);
}

/* what the second half of a translation unit reads of the first: the
   objects of the prefix's analysis */
struct UnitFrame {
    const DumpRequest *request;
    TokenStream *tokens;
    DiagnosticConsumer *diagnostics;
    bool prefix;
    bool prefix_early;
    PreprocessorOptions *pp_options;
    DiagnosticOptions *settings;
    SyntaxTree *tree;
    Parser *parse;
    SemanticAnalysis *analysis;
    OwnedArray<NodeIndex> *prefix_nodes;
    uint32_t answered;
};

/* ... and what it reads of the process that runs it, outside the image */
struct UnitProcess {
    const CplusplusCompileOptions *o;
    pp::Context *p;
    const cc::Options *co;
    const char *path;
    common::Buffer *out;
    /* the lowered C AST, none after an error */
    Optional<cc::Context &> &lowered;
};

/* the main file, after the prefix */
static bool compile_main_enter(const UnitProcess &here, TokenStream &tokens,
                               const char *path, const CplusplusDelta &d)
{
    return pp::main_enter(here.p, {.path = path,
                                   .text = here.o->text,
                                   .text_length = here.o->text_length,
                                   .definitions = d.defines,
                                   .definitions_length = d.defines_length,
                                   .search = d.search});
}

/* Pass: resume preprocessing, parsing, and semantic analysis after a PCH or
   -fcxx-prefix= boundary.  Returns 0 on success, 1 on error. */
static int pass_sema_resume_after_prefix(UnitFrame &f, const UnitProcess &here,
                                         const char *&path)
{
    const CplusplusCompileOptions *o = here.o;
    TokenStream &tokens = *f.tokens;
    DiagnosticConsumer &diagnostics = *f.diagnostics;
    PreprocessorOptions &pp_options = *f.pp_options;
    DiagnosticOptions &settings = *f.settings;
    SyntaxTree &tree = *f.tree;
    Parser &parse = *f.parse;
    SemanticAnalysis &analysis = *f.analysis;
    OwnedArray<NodeIndex> &prefix_nodes = *f.prefix_nodes;

    if (o->boundary)
        o->boundary(o->boundary_context, &path);
    CplusplusDelta d = {};
    if (o->delta) {
        if (!o->delta(o->delta_context, &d))
            return 1;
        if (d.search) {
            pp_options.include_directories.clear();
            compile_search_path(d.search, pp_options);
            DiagnosticOptions changed;
            for (const auto *argument :
                 common::vspan(d.arguments, d.argument_count))
                changed.parse(argument);
            if (diagnostics.error_count || diagnostics.fatal_count) {
                Reporter(here.p, tokens.files).messages(diagnostics);
                return 1;
            }
            settings = std::move(changed);
            diagnostics.settings_replaced();
            diagnostics.messages.clear();
            diagnostics.error_count = diagnostics.warning_count =
                diagnostics.fatal_count = 0;
        }
    }
    if (!compile_main_enter(here, tokens, path, d)) {
        dprintf(o->errfd, "vcc: error: cannot read %s\n", path);
        return 1;
    }
    tokens.resume();
    {
        SyntaxScope no_views(none_value);
        parse.translation_unit();
    }
    analysis.tree_grew();
    OwnedArray<NodeIndex> all;
    tree.declarations(&all);
    analysis.analyse_declarations(all.data() + prefix_nodes.size(),
                                  all.size() - prefix_nodes.size());
    analysis.end_translation_unit();
    if (f.prefix_early && analysis.early_instantiation_changed()) {
        dprintf(o->errfd,
                "vcc: error: -fcxx-prefix-early: %s declares what the "
                "prefix's instantiations should have seen\n",
                path);
        return 1;
    }
    if (f.answered != UINT32_MAX &&
        f.answered != analysis.allocation_names_spelled()) {
        dprintf(o->errfd,
                "vcc: error: -fcxx-prefix=: %s declares an "
                "allocation function the prefix asked about\n",
                path);
        return 1;
    }
    return 0;
}

/* Pass: lower semantic entities (including ABI mangling) into the C AST / VIR
   builder context.  Returns 0 on success, 1 on error. */
static int pass_lower(const CplusplusCompileOptions *o, pp::Context *p,
                      const cc::Options *co, SemanticAnalysis &analysis,
                      TokenStream &tokens, DiagnosticConsumer &diagnostics,
                      const char *path, Optional<cc::Context &> &lowered)
{
    cc::Context *c = cc::ast_builder_open(p, co);
    if (tokens.files.floating_point_pragma_seen)
        cc::ast_builder_floating_environment(c);
    cc::ast_builder_psabi_reporter(c, report_psabi, &diagnostics);
    if (co->debug)
        cc::ast_builder_location_describer(c, describe_location, &tokens.files);
    LoweringFailure why;
    if (!emit_translation_unit(analysis, tokens, c, co->target, why, path,
                               co->rtti != 0, co->inlines_hidden != 0,
                               co->default_visibility)) {
        report_failure(o, p, tokens, why);
        cc::ast_builder_close(c);
        return 1;
    }
    lowered = *c;
    return 0;
}

/* Pass: finish semantic analysis (resuming after prefix if needed), run
   analysis dumps/completeness checks, and lower to IR when emitting code. */
static int finish_unit(UnitFrame &f, const UnitProcess &here)
{
    const CplusplusCompileOptions *o = here.o;
    const cc::Options *co = here.co;
    const DumpRequest &request = *f.request;
    TokenStream &tokens = *f.tokens;
    DiagnosticConsumer &diagnostics = *f.diagnostics;
    const char *path = here.path;
    SemanticAnalysis &analysis = *f.analysis;

    if (f.prefix && pass_sema_resume_after_prefix(f, here, path))
        return 1;

    if (request.phase() == DumpPhase::Analysis) {
        if (request.has(DumpOutput::TypeClaims))
            analysis.evaluate_analysed_expressions();
        dump_analysis(request, analysis, *f.tree, tokens, here.out);
    }

    int status = 0;
    if (!diagnostics.error_count && !co->emit &&
        request.phase() == DumpPhase::None) {
        LoweringFailure why;
        if (!analysis_complete(analysis, why)) {
            report_failure(o, here.p, tokens, why);
            status = 1;
        }
    }
    if (!diagnostics.error_count && co->emit)
        status = pass_lower(o, here.p, co, analysis, tokens, diagnostics, path,
                            here.lowered);
    return status;
}

/* Pass: codegen and emit (VIR optimization, target lowering, assembly/object
   emission) for the lowered unit. */
static bool pass_codegen_and_emit(Optional<cc::Context &> lowered)
{
    if (!lowered)
        return true;
    bool emitted = !cc::ast_builder_emit(&*lowered);
    cc::ast_builder_close(&*lowered);
    return emitted;
}

/* the unit finished, and refused if it used what only a header of its prefix
   that it does not include declares (Preprocessor::hide_prefix_files) */
static int finish_translation_unit(UnitFrame &f, const UnitProcess &here)
{
    int status = finish_unit(f, here);
    const char *used = f.tokens->pp.hidden_use();
    if (!*used)
        used = pp::prefix_hidden_macro(here.p);
    if (!status && used[0]) {
        dprintf(here.o->errfd,
                "vcc: '%s' is declared only in headers this file does not "
                "include (they are in its prefix)\n",
                used);
        status = 1;
    }
    return status;
}

/* phases 7 to 9 up to the lowered C AST: the parse, the analysis, and
   unless -fsyntax-only the lowering into *lowered (nothing there after an
   error); the developer outputs of the parse or of the analysis on out */
static int analyse_translation_unit(
    const CplusplusCompileOptions *o, pp::Context *p, const cc::Options *co,
    const DumpRequest &request, TokenStream &tokens,
    DiagnosticConsumer &diagnostics, const char *prefix, bool prefix_lazy,
    bool prefix_early, common::Buffer *out, Optional<cc::Context &> &lowered,
    PreprocessorOptions &pp_options, DiagnosticOptions &settings)
{
    OwnedObject<SyntaxTree> tree_object;
    SyntaxTree &tree = *tree_object;
    OwnedObject<DeclaredNames> names_object;
    DeclaredNames &names = *names_object;
    /* the parser's statistics count them */
    names.record_lookups = request.phase() == DumpPhase::Parsing;
    OwnedObject<Parser> parse_object(tokens, tree, names, diagnostics);
    Parser &parse = *parse_object;
    parse.debug_fallbacks = request.debug_fallbacks;
    if (request.speculation_limit)
        parse.speculation_limit = request.speculation_limit;
    OwnedObject<OwnedArray<NodeIndex>> prefix_nodes_object;
    OwnedArray<NodeIndex> &prefix_nodes = *prefix_nodes_object;
    if (*prefix)
        parse.prefix_declarations(&prefix_nodes);
    else
        parse.translation_unit();
    if (request.phase() == DumpPhase::Parsing) {
        dump_parsing(request, tree, tokens, parse, out);
        return 0;
    }
    /* -fsema2: the rewritten rules alone, lowered by sema2/lower
       (doc/PLAN-sema2.md) */
    if (tokens.files.behavior.sema2) {
        /* after syntax errors, what parsed is checked all the same; there
           is nothing to lower or to claim then, nor anything to read after a
           fatal one */
        const bool in_error =
            diagnostics.error_count != 0 || pp::error_count(p) != 0;
        if (diagnostics.fatal_count ||
            (in_error &&
             (co->emit || request.phase() == DumpPhase::Analysis))) {
            if (tokens.files.behavior.sema2_notes)
                dprintf(o->errfd, "vcc: note: -fsema2: not analysed after "
                                  "syntax errors\n");
            return 1;
        }
        if (*prefix) {
            dprintf(o->errfd, "vcc: error: -fsema2 has no prefix yet\n");
            return 1;
        }
        if (in_error && tokens.files.behavior.sema2_notes)
            dprintf(o->errfd, "vcc: note: -fsema2: analysed what parsed, "
                              "after syntax errors\n");
        Optional<cc::Context &> unit;
        if (co->emit) {
            unit = *cc::ast_builder_open(p, co);
            if (tokens.files.floating_point_pragma_seen)
                cc::ast_builder_floating_environment(&*unit);
            if (co->debug)
                cc::ast_builder_location_describer(&*unit, describe_location,
                                                   &tokens.files);
        }
        /* (the parser's messages before the analysis's) */
        Reporter reporter(p, tokens.files);
        reporter.messages(diagnostics);
        diagnostics.messages.clear();
        const bool by_default = !tokens.files.behavior.sema2_notes;
        sema2::Analysis analysis(tree, tokens, parse, diagnostics, reporter,
                                 o->errfd,
                                 tokens.files.behavior.sema2_statistics);
        const uint32_t errors = analysis.finish(unit, o->path);
        if (by_default && analysis.refusals())
            pp::diag_closing_note(
                p, "-fno-sema2 selects vcc's previous C++ analysis, which may "
                   "or may not take this code");
        if (!by_default && errors && (o->edition < 20 || o->edition >= 98))
            pp::diag_closing_note(
                p, "-fsema2 has the rules of C++20 and later only");
        if (request.phase() == DumpPhase::Analysis)
            analysis.write_claims(
                {.declarations = request.has(DumpOutput::DeclarationClaims),
                 .lookups = request.has(DumpOutput::LookupClaims),
                 .layouts = request.has(DumpOutput::LayoutClaims)},
                out);
        if (errors || in_error) {
            if (unit)
                cc::ast_builder_close(&*unit);
            return 1;
        }
        lowered = unit;
        return 0;
    }
    OwnedObject<SemanticAnalysis> analysis_object(tree, tokens, parse,
                                                  diagnostics);
    SemanticAnalysis &analysis = *analysis_object;
    return sema::AnalysisBoundary::with(analysis, [&]() -> int {
        analysis.record_claims = request.phase() == DumpPhase::Analysis;
        const char *path = o->path;
        uint32_t answered = UINT32_MAX;
        if (!*prefix)
            analysis.translation_unit();
        else {
            analysis.begin_translation_unit();
            analysis.analyse_declarations(prefix_nodes.data(),
                                          prefix_nodes.size());
            /* what the prefix already wants, once rather than in every child of
               a fork: functions are emitted in another order than with -include */
            analysis.instantiate_so_far(prefix_early);
            answered = analysis.allocation_names_answered;
            analysis.note_prefix_end(tokens.made(), prefix_lazy);
            tokens.pp.hide_prefix_files();
            if (tokens.files.behavior.prefix_checked)
                pp::prefix_hide(p);
            if (getenv("VCC_FREEZE_TEST")) {
                tokens.freeze(true);
                analysis.type_table.freeze(true);
                analysis.entity_table.freeze_details(true);
            }
        }
        UnitFrame frame = {.request = &request,
                           .tokens = &tokens,
                           .diagnostics = &diagnostics,
                           .prefix = *prefix != 0,
                           .prefix_early = prefix_early,
                           .pp_options = &pp_options,
                           .settings = &settings,
                           .tree = &tree,
                           .parse = &parse,
                           .analysis = &analysis,
                           .prefix_nodes = &prefix_nodes,
                           .answered = answered};
        const int status = finish_translation_unit(frame, {.o = o,
                                                           .p = p,
                                                           .co = co,
                                                           .path = path,
                                                           .out = out,
                                                           .lowered = lowered});
        /* (any error may be one of valid code) */
        if ((status || diagnostics.error_count) && o->old_for_debug_info)
            pp::diag_closing_note(
                p, "-g selects vcc's previous C++ analysis; -fsema2 selects "
                   "the one used without -g, whose debug information has "
                   "functions and lines but no variables or types yet");
        return status;
    });
}

/* the number in decimal at the start of s (an option's value) */
static uint64_t decimal_at(const char *s)
{
    /* (strtoul's end, which no caller reads) */
    char unread = 0;
    char *end = &unread;
    return strtoul(s, &end, 10);
}

bool is_template_depth(const char *argument)
{
    return !strncmp(argument, "-ftemplate-depth", 16) &&
           (argument[16] == '=' || argument[16] == '-');
}

bool template_depth_value(const char *argument, uint32_t &depth)
{
    const char *digit = argument + 17;
    uint32_t radix = 10;
    if (digit[0] == '0' && digit[1]) {
        const char mark = static_cast<char>(digit[1] | 0x20);
        radix = 8;
        digit += 1;
        if (mark == 'x')
            radix = 16;
        else if (mark == 'b')
            radix = 2;
        if (mark == 'x' || mark == 'b' || mark == 'o')
            digit += 1;
    }
    if (!*digit)
        return false;
    uint64_t value = 0;
    for (; *digit; digit++) {
        uint32_t one = radix;
        const char letter = static_cast<char>(*digit | 0x20);
        if (*digit >= '0' && *digit <= '9')
            one = static_cast<uint32_t>(*digit - '0');
        else if (letter >= 'a' && letter <= 'f')
            one = static_cast<uint32_t>(letter - 'a' + 10);
        if (one >= radix)
            return false;
        value = value * radix + one;
        if (value > UINT32_MAX)
            return false;
    }
    depth = static_cast<uint32_t>(value);
    return true;
}

/* the front end's own options (compile.h): what they change in behavior
   and settings, the outputs they ask for; false after an error on errfd */
static bool compile_arguments(const CplusplusCompileOptions *o,
                              ImplementationDefinedBehavior &behavior,
                              DiagnosticOptions &settings, DumpRequest &r,
                              const char *&prefix, bool &prefix_lazy,
                              bool &prefix_early)
{
    for (const auto *argument :
         common::vspan(o->arguments, o->argument_count)) {
        const char *a = argument;
        const char *bad = "";
        if (!strncmp(a, "-fcxx-dump=", 11)) {
            if (!strcmp(a + 11, "help")) {
                OwnedBuffer help;
                dump_help(help.get());
                if (write(o->errfd, help.data(), help.size()) < 0)
                    return false;
                return false;
            }
            if (!dump_request_parse(a + 11, r, &bad)) {
                dprintf(o->errfd,
                        "vcc: error: unknown output '%s' in %s "
                        "(-fcxx-dump=help lists them)\n",
                        bad, a);
                return false;
            }
        } else if (!strncmp(a, "-fcxx-prefix=", 13)) {
            prefix = a + 13;
            if (!*prefix) {
                dprintf(o->errfd, "vcc: error: -fcxx-prefix= names no file\n");
                return false;
            }
        } else if (!strcmp(a, "-fcxx-prefix-checked"))
            behavior.prefix_checked = true;
        else if (!strcmp(a, "-fcxx-prefix-early"))
            prefix_early = true;
        else if (!strcmp(a, "-fno-cxx-prefix-lazy"))
            prefix_lazy = false;
        else if (!strcmp(a, "-fcxx-phase4-diagnostics-only"))
            r.phase4_diagnostics_only = true;
        else if (!strcmp(a, "-fcxx-dump-sections"))
            r.sections = true;
        else if (!strcmp(a, "-fcxx-debug-fallbacks"))
            r.debug_fallbacks = true;
        else if (!strcmp(a, "-fcxx-sema2-statistics"))
            behavior.sema2_statistics = true;
        else if (!strncmp(a, "-fcxx-speculation-limit=", 24))
            r.speculation_limit = static_cast<uint32_t>(decimal_at(a + 24));
        else if (!strncmp(a, "-fcxx-", 6)) {
            dprintf(o->errfd, "vcc: error: unknown argument: '%s'\n", a);
            return false;
        } else if (!strncmp(a, "-fsanitize-address-field-padding=", 33))
            behavior.address_field_padding = decimal_at(a + 33) > 0;
        else if (!strcmp(a, "-fsema2") || !strcmp(a, "-fno-sema2"))
            /* (o->sema2 says which) */
            behavior.sema2_notes = a[2] == 's';
        else if (!strcmp(a, "-faligned-new") || !strcmp(a, "-fno-aligned-new"))
            behavior.aligned_new = a[2] == 'a';
        else if (is_template_depth(a))
            /* (the driver refused a value that is none) */
            template_depth_value(a, behavior.template_depth);
        else if (!strcmp(a, "-fms-extensions"))
            behavior.microsoft_extensions = true;
        else if (!strcmp(a, "-fms-compatibility"))
            behavior.microsoft_extensions = behavior.microsoft_compatibility =
                true;
        else if (!strcmp(a, "-fblocks") || !strcmp(a, "-fno-blocks"))
            behavior.blocks = a[2] == 'b';
        else if (!strcmp(a, "-fenable-matrix"))
            behavior.enable_matrix = true;
        else if (!strcmp(a, "-fdeclspec") || !strcmp(a, "-fno-declspec"))
            behavior.declspec_keyword = a[2] == 'd';
        else if (!strcmp(a, "-fchar8_t") || !strcmp(a, "-fno-char8_t"))
            behavior.char8_t_keyword = a[2] == 'c';
        else if (!strcmp(a, "-trigraphs") || !strcmp(a, "-ftrigraphs") ||
                 !strcmp(a, "-fno-trigraphs"))
            behavior.trigraphs = strcmp(a, "-fno-trigraphs") != 0;
        else if (!strcmp(a, "-fdollars-in-identifiers") ||
                 !strcmp(a, "-fno-dollars-in-identifiers"))
            behavior.dollar_in_identifier = a[2] == 'd';
        else if (!strcmp(a, "-fno-operator-names"))
            behavior.operator_names = false;
        else if (!strcmp(a, "--pedantic"))
            settings.parse("-pedantic");
        else if (!strcmp(a, "--pedantic-errors"))
            settings.parse("-pedantic-errors");
        else
            settings.parse(a);
    }
    behavior.sema2 = o->sema2;
    /* the outputs of one phase: each takes the translation unit as far as
       its phase, and parser-tokens stops before the parse */
    DumpPhase phase = r.phase();
    for (size_t i = 0; i < 32; i++) {
        DumpRequest one;
        one.outputs = r.outputs & (1u << i);
        if (one.outputs && one.phase() != phase &&
            one.phase() != DumpPhase::None) {
            dprintf(o->errfd, "vcc: error: -fcxx-dump= asks for outputs of "
                              "different phases\n");
            return false;
        }
    }
    if (r.has(DumpOutput::ParserTokens) &&
        r.outputs != (1u << static_cast<uint32_t>(DumpOutput::ParserTokens))) {
        dprintf(o->errfd, "vcc: error: -fcxx-dump=parser-tokens goes alone\n");
        return false;
    }
    return true;
}

static bool compile_write(int fd, const OwnedBuffer &b)
{
    const char *s = b.data();
    size_t n = b.size();
    while (n) {
        ssize_t k = write(fd, s, n);
        if (k <= 0)
            return false;
        s += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

/* the main file's bytes, when the driver read them already */
static void compile_main_text(const CplusplusCompileOptions *o,
                              PreprocessorOptions &options)
{
    options.main_from_memory = false;
    if (!o->text)
        return;
    options.main_from_memory = true;
    options.main_text = o->text;
    options.main_length = o->text_length;
}

/* Pass: configure preprocessor options (predefines, search path, prefix). */
static void pass_preprocess_configure(const CplusplusCompileOptions *o,
                                      pp::Context *p, const char *prefix,
                                      PreprocessorOptions &options)
{
    options.predefined_macros = false;
    options.dependency = PreprocessorHook<const char *, bool>{
        .call = compile_dependency, .context = p};
    compile_predefines(o, options);
    if (*prefix) {
        OwnedBuffer line;
        print(line.get(), "#include \"", prefix, "\"\n");
        memcpy(options.command_line.extend(line.size()), line.data(),
               line.size());
        options.stop_before_main = true;
        if (o->probe)
            options.probe = PreprocessorHook<const char *>{
                .call = o->probe, .context = o->probe_context};
    }
    compile_main_text(o, options);
    compile_search_path(o->search, options);
    for (const auto &embed_directory :
         common::vspan(o->embed_directories, o->embed_directory_count))
        options.embed_directories.append(embed_directory);
}

static int compile(const CplusplusCompileOptions *o, pp::Context *p,
                   const cc::Options *co)
{
    /* Windows x64 syntax analysis may run before code generation supports
       its target; never emit objects through an unimplemented ABI. */
    if (co->target != pp::PpLinuxAarch64 && co->target != pp::PpDarwin &&
        co->target != pp::PpLinuxX8664 && co->target != pp::PpWin64) {
        dprintf(o->errfd, "vcc: error: C++ is not compiled for this target "
                          "yet\n");
        return 1;
    }
    OwnedObject<DiagnosticOptions> settings_object;
    DiagnosticOptions &settings = *settings_object;
    OwnedObject<ImplementationDefinedBehavior> behavior_object(
        compile_behavior(o, co));
    ImplementationDefinedBehavior &behavior = *behavior_object;
    DumpRequest request;
    const char *prefix = "";
    bool prefix_lazy = true, prefix_early = false;
    if (!compile_arguments(o, behavior, settings, request, prefix, prefix_lazy,
                           prefix_early))
        return 1;
    behavior.pedantic_errors = settings.pedantic_errors;
    OwnedBuffer out, messages;
    int status = 0;
    if (request.has(DumpOutput::Selftest)) {
        if (!dump_selftest(out.get()))
            status = 1;
        if (!compile_write(co->outfd, out))
            status = 1;
        if (request.phase() == DumpPhase::None)
            return status;
    }
    OwnedObject<DiagnosticConsumer> diagnostics_object(settings);
    DiagnosticConsumer &diagnostics = *diagnostics_object;
    DumpPhase phase = request.phase();
    if (*prefix && phase != DumpPhase::None) {
        dprintf(o->errfd, "vcc: error: -fcxx-prefix= takes no -fcxx-dump=\n");
        return 1;
    }

    OwnedObject<SourceFiles> files_object(behavior, diagnostics);
    SourceFiles &files = *files_object;
    if (o->directory)
        files.directory = o->directory;
    diagnostics.files = files;
    files.file_options.preprocessed_input = o->preprocessed_input != 0;

    OwnedObject<PreprocessorOptions> options_object;
    PreprocessorOptions &options = *options_object;
    pass_preprocess_configure(o, p, prefix, options);

    OwnedObject<Preprocessor> pp_object(files, options);
    Preprocessor &pp = *pp_object;
    if (phase == DumpPhase::Preprocessing) {
        OwnedObject<TokenStream> tokens_object(pp);
        (*tokens_object).read_c_preprocessor(*p);
        dump_preprocessed(*tokens_object, out.get());
    } else {
        Optional<cc::Context &> lowered;
        {
            OwnedObject<TokenStream> tokens_object(pp);
            TokenStream &tokens = *tokens_object;
            tokens.read_c_preprocessor(*p);
            if (request.has(DumpOutput::ParserTokens))
                dump_parser_tokens(request, files, tokens, diagnostics,
                                   out.get());
            else
                status = analyse_translation_unit(
                    o, p, co, request, tokens, diagnostics, prefix, prefix_lazy,
                    prefix_early, out.get(), lowered, options, settings);
        }
        if (!pass_codegen_and_emit(lowered))
            status = 1;
    }
    Reporter(p, files).messages(diagnostics);
    if (!compile_write(co->outfd, out) || diagnostics.error_count)
        status = 1;
    return status;
}

int compile_pipeline(const CplusplusCompileOptions *o, pp::Context *p,
                     const cc::Options *co)
{
    return compile(o, p, co);
}

} // namespace cplusplus

const char *cplusplus_prefix(const char *const *arguments, int count)
{
    const char *prefix = "";

    for (int i = 0; i < count; i++)
        if (!strncmp(arguments[i], "-fcxx-prefix=", 13))
            prefix = arguments[i] + 13;
    return prefix;
}

bool cplusplus_prefix_checked(const char *const *arguments, int count)
{
    bool checked = false;

    for (int i = 0; i < count; i++)
        checked |= !strcmp(arguments[i], "-fcxx-prefix-checked");
    return checked;
}

int cplusplus_compile(const CplusplusCompileOptions *o, pp::Context *p,
                      const cc::Options *co)
{
    return cplusplus::compile_pipeline(o, p, co);
}

/* HU3: in-process immutable prefix snapshot (zero fork(), cross-platform). */
// NOLINTNEXTLINE(custom-module-namespace-type): compile.h declares it, global as its API
struct CplusplusPrefix {
    cplusplus::OwnedObject<cplusplus::DiagnosticOptions> settings;
    cplusplus::OwnedObject<cplusplus::ImplementationDefinedBehavior> behavior;
    /* before the members that read the behavior at construction */
    cplusplus::DumpRequest request;
    const char *prefix_header = {};
    bool prefix_lazy = true;
    bool prefix_early = false;
    bool arguments_ok = false;
    cplusplus::OwnedObject<cplusplus::DiagnosticConsumer> diagnostics;
    cplusplus::OwnedObject<cplusplus::SourceFiles> files;
    cplusplus::OwnedObject<cplusplus::PreprocessorOptions> options;
    cplusplus::OwnedObject<cplusplus::Preprocessor> pp;
    cplusplus::OwnedObject<cplusplus::TokenStream> tokens;
    cplusplus::OwnedObject<cplusplus::SyntaxTree> tree;
    cplusplus::OwnedObject<cplusplus::DeclaredNames> names;
    cplusplus::OwnedObject<cplusplus::Parser> parse;
    /* made once the prefix is parsed: it reads the tree as it stands */
    cplusplus::SemanticAnalysis *analysis = {};
    cplusplus::OwnedObject<cplusplus::OwnedArray<cplusplus::NodeIndex>>
        prefix_nodes;
    uint32_t answered = UINT32_MAX;
    /* the files the prefix read, for the members' depfiles: each path with
       its NUL in dependency_paths */
    struct Dependency {
        uint64_t device = 0, inode = 0;
        size_t path = 0;
        bool system = false;
    };
    cplusplus::OwnedArray<Dependency> dependencies;
    cplusplus::OwnedArray<char> dependency_paths;
    pp::Context *context = {};
    /* the builder's job left context open for the members */
    bool owns_context = false;

    CplusplusPrefix(const CplusplusCompileOptions *o, const cc::Options *co)
        : behavior(cplusplus::compile_behavior(o, co)),
          arguments_ok(cplusplus::compile_arguments(o, *behavior, *settings,
                                                    request, prefix_header,
                                                    prefix_lazy, prefix_early)),
          diagnostics(*settings), files(*behavior, *diagnostics),
          pp(*files, *options), tokens(*pp),
          parse(*tokens, *tree, *names, *diagnostics)
    {
    }
    ~CplusplusPrefix()
    {
        if (analysis) {
            analysis->~SemanticAnalysis();
            cplusplus::heap_free(analysis);
        }
    }
    CplusplusPrefix(const CplusplusPrefix &) = delete;
    CplusplusPrefix &operator=(const CplusplusPrefix &) = delete;
};

namespace cplusplus
{
static void prefix_dependency(void *prefix, const char *path, bool system)
{
    auto *built = static_cast<::CplusplusPrefix *>(prefix);
    port::FileStat st = {};
    port::path_stat(path, &st);
    size_t length = strlen(path) + 1;
    size_t at = built->dependency_paths.size();
    memcpy(built->dependency_paths.extend(length), path, length);
    built->dependencies.append({.device = st.st_dev,
                                .inode = st.st_ino,
                                .path = at,
                                .system = system});
    compile_dependency(built->context, path, system);
}

} // namespace cplusplus

struct CplusplusPrefix *
cplusplus_prefix_build(const struct CplusplusCompileOptions *o, pp::Context *p,
                       const cc::Options *co)
{
    auto *mem = static_cast<CplusplusPrefix *>(
        cplusplus::heap_malloc(sizeof(CplusplusPrefix)));
    if (!mem)
        return {};
    auto *built = new (cplusplus::OwnedPlacement{}, mem) CplusplusPrefix(o, co);
    auto destroy = [](CplusplusPrefix *x) {
        x->~CplusplusPrefix();
        cplusplus::heap_free(x);
    };
    const char *prefix = built->prefix_header;
    if (!built->arguments_ok || !prefix) {
        destroy(built);
        return {};
    }
    (*built->behavior).pedantic_errors = (*built->settings).pedantic_errors;
    if (o->directory)
        (*built->files).directory = o->directory;
    (*built->diagnostics).files = *built->files;
    (*built->files).file_options.preprocessed_input =
        o->preprocessed_input != 0;
    (*built->options).predefined_macros = false;
    built->context = p;
    (*built->options).dependency =
        cplusplus::PreprocessorHook<const char *, bool>{
            .call = cplusplus::prefix_dependency, .context = built};
    cplusplus::compile_predefines(o, *built->options);
    cplusplus::OwnedBuffer line;
    cplusplus::print(line.get(), "#include \"", prefix, "\"\n");
    memcpy((*built->options).command_line.extend(line.size()), line.data(),
           line.size());
    (*built->options).stop_before_main = true;
    cplusplus::compile_search_path(o->search, *built->options);
    for (const auto &embed_directory :
         common::vspan(o->embed_directories, o->embed_directory_count))
        (*built->options).embed_directories.append(embed_directory);
    /* the C preprocessor has been given P to read (driver/job.cpp) */
    (*built->tokens).read_c_preprocessor(*p);
    (*built->parse).prefix_declarations(&*built->prefix_nodes);
    void *storage = cplusplus::heap_malloc(sizeof(cplusplus::SemanticAnalysis));
    if (!storage) {
        destroy(built);
        return {};
    }
    built->analysis = new (cplusplus::OwnedPlacement{}, storage)
        cplusplus::SemanticAnalysis(*built->tree, *built->tokens, *built->parse,
                                    *built->diagnostics);
    cplusplus::sema::AnalysisBoundary::with(*built->analysis, [&]() {
        (*built->analysis).begin_translation_unit();
        (*built->analysis)
            .analyse_declarations((*built->prefix_nodes).data(),
                                  (*built->prefix_nodes).size());
        (*built->analysis).instantiate_so_far(built->prefix_early);
        built->answered = (*built->analysis).allocation_names_answered;
        (*built->analysis)
            .note_prefix_end((*built->tokens).made(), built->prefix_lazy);
        (*built->analysis).note_inert_candidates();
        (*built->tokens).pp.hide_prefix_files();
        (*built->tokens).freeze(true);
        (*built->analysis).type_table.freeze(true);
        (*built->analysis).entity_table.freeze_details(true);
    });
    /* a prefix that advances __COUNTER__ would start each member further on
       than its own includes do */
    if ((*built->diagnostics).error_count || pp::counter_value(p)) {
        destroy(built);
        return {};
    }
    return built;
}

int cplusplus_compile_with_prefix(const struct CplusplusPrefix *prefix,
                                  const struct CplusplusCompileOptions *o,
                                  pp::Context *p, const cc::Options *co)
{
    using cplusplus::compile_behavior;
    using cplusplus::compile_dependency;
    using cplusplus::DeclaredNames;
    using cplusplus::DiagnosticConsumer;
    using cplusplus::DiagnosticMessage;
    using cplusplus::DiagnosticOptions;
    using cplusplus::DumpRequest;
    using cplusplus::ImplementationDefinedBehavior;
    using cplusplus::NodeIndex;
    using cplusplus::Optional;
    using cplusplus::OwnedArray;
    using cplusplus::OwnedBuffer;
    using cplusplus::OwnedObject;
    using cplusplus::Parser;
    using cplusplus::Preprocessor;
    using cplusplus::PreprocessorHook;
    using cplusplus::PreprocessorOptions;
    using cplusplus::SemanticAnalysis;
    using cplusplus::SourceFiles;
    using cplusplus::SyntaxTree;
    using cplusplus::TokenStream;
    using cplusplus::UnitFrame;
    if (!prefix)
        return cplusplus_compile(o, p, co);
    OwnedObject<DiagnosticOptions> settings_object;
    DiagnosticOptions &settings = *settings_object;
    OwnedObject<ImplementationDefinedBehavior> behavior_object(
        compile_behavior(o, co));
    ImplementationDefinedBehavior &behavior = *behavior_object;
    DumpRequest request;
    const char *prefix_arg = {};
    bool prefix_lazy = prefix->prefix_lazy;
    bool prefix_early = prefix->prefix_early;
    if (!compile_arguments(o, behavior, settings, request, prefix_arg,
                           prefix_lazy, prefix_early))
        return 1;
    behavior.pedantic_errors = settings.pedantic_errors;
    OwnedBuffer out, messages;
    int status = 0;
    OwnedObject<DiagnosticConsumer> diagnostics_object(settings);
    DiagnosticConsumer &diagnostics = *diagnostics_object;
    OwnedObject<SourceFiles> files_object(behavior, diagnostics);
    SourceFiles &files = *files_object;
    if (o->directory)
        files.directory = o->directory;
    diagnostics.files = files;
    files.share_from(*prefix->files);
    OwnedObject<PreprocessorOptions> options_object;
    PreprocessorOptions &options = *options_object;
    options.predefined_macros = false;
    options.dependency = PreprocessorHook<const char *, bool>{
        .call = compile_dependency, .context = p};
    compile_search_path(o->search, options);
    for (const auto &embed_directory :
         common::vspan(o->embed_directories, o->embed_directory_count))
        options.embed_directories.append(embed_directory);
    OwnedObject<Preprocessor> pp_object(files, options);
    Preprocessor &pp = *pp_object;
    /* the prefix's #pragma diagnostic state, and what it warned of */
    diagnostics.share_from(*prefix->diagnostics);
    Optional<cc::Context &> lowered;
    {
        OwnedObject<TokenStream> tokens_object(pp);
        TokenStream &tokens = *tokens_object;
        tokens.share_from(*prefix->tokens);
        if (prefix->context) {
            pp::prefix_share(p, prefix->context);
            tokens.share_c_preprocessor(*p);
            if (files.behavior.prefix_checked)
                pp::prefix_hide(p);
        }
        OwnedObject<SyntaxTree> tree_object;
        SyntaxTree &tree = *tree_object;
        tree.share_from(*prefix->tree);
        OwnedObject<DeclaredNames> names_object;
        DeclaredNames &names = *names_object;
        names.share_from(*prefix->names);
        OwnedObject<Parser> parse_object(tokens, tree, names, diagnostics);
        Parser &parse = *parse_object;
        parse.share_from(*prefix->parse);
        OwnedObject<SemanticAnalysis> analysis_object(tree, tokens, parse,
                                                      diagnostics);
        SemanticAnalysis &analysis = *analysis_object;
        status =
            cplusplus::sema::AnalysisBoundary::with(analysis, [&]() -> int {
                analysis.share_from(*prefix->analysis);
                OwnedArray<NodeIndex> prefix_nodes;
                prefix_nodes.clone_from(*prefix->prefix_nodes);
                UnitFrame frame = {.request = &request,
                                   .tokens = &tokens,
                                   .diagnostics = &diagnostics,
                                   .prefix = true,
                                   .prefix_early = prefix_early,
                                   .pp_options = &options,
                                   .settings = &settings,
                                   .tree = &tree,
                                   .parse = &parse,
                                   .analysis = &analysis,
                                   .prefix_nodes = &prefix_nodes,
                                   .answered = prefix->answered};
                return finish_translation_unit(frame, {.o = o,
                                                       .p = p,
                                                       .co = co,
                                                       .path = o->path,
                                                       .out = out.get(),
                                                       .lowered = lowered});
            });
        /* the depfile: of the prefix's files, those the unit included */
        for (const auto &d : prefix->dependencies)
            compile_dependency(p, prefix->dependency_paths.data() + d.path,
                               d.system);
    }
    if (!pass_codegen_and_emit(lowered))
        status = 1;
    for (const DiagnosticMessage &m : (*prefix->diagnostics).messages)
        diagnostics.render(m, messages.get());
    for (const DiagnosticMessage &m : diagnostics.messages)
        diagnostics.render(m, messages.get());
    if (!compile_write(co->outfd, out) || !compile_write(o->errfd, messages) ||
        diagnostics.error_count)
        status = 1;
    return status;
}

void cplusplus_prefix_keep_context(struct CplusplusPrefix *prefix,
                                   const pp::Opts *options)
{
    /* (the job's options go with it: none of their strings is read again) */
    static thread_local pp::Opts kept;
    kept = *options;
    kept.cxx_feature = {};
    pp::options_restore(prefix->context, &kept);
    prefix->owns_context = true;
}

void cplusplus_prefix_destroy(struct CplusplusPrefix *prefix)
{
    if (!prefix)
        return;
    pp::Context *context = {};
    if (prefix->owns_context)
        context = prefix->context;
    prefix->~CplusplusPrefix();
    cplusplus::heap_free(prefix);
    if (context)
        pp::pp_close(context);
}

const void *cplusplus_analysis_binding_save(void)
{
    return cplusplus::sema::AnalysisBoundary::save();
}

void cplusplus_analysis_binding_restore(const void *saved)
{
    cplusplus::sema::AnalysisBoundary::restore(saved);
}
