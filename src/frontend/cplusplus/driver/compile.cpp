/* compile.cpp: one C++ translation unit for the driver (parse, analyse, lower, write). */
module;

#include <optional>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "codegen/emit.h"
#include "port/fd.h"

module cplusplus;

import :internal;
import :context;
import :sema2;

extern "C++" {
#include "../dump/dump.h"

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
 * dump/dump.h), come in o->options, or as words in o->arguments.
 */

namespace cplusplus
{

static bool compile_write(int fd, const OwnedBuffer &b);

/* the implementation's choices for the target the driver compiles for */
static void message_say(const CplusplusCompileOptions *o,
                        common::MessageLevel level, const char *text)
{
    if (o->messages)
        o->messages->take(o->messages->context, {.level = level, .text = text});
    else
        dprintf(o->errfd, "vcc: %s: %s\n",
                level == common::MessageLevel::Note ? "note" : "error", text);
}

static void error_say(const CplusplusCompileOptions *o, const char *text)
{
    message_say(o, common::MessageLevel::Error, text);
}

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
    /* (-verify compares with clang, which analyses every template) */
    b.check_uninstantiated_templates =
        o->search && o->search->verify_prefix_count;
    b.builtin_memcpy = cc::builtin_is_enabled(co, "memcpy", 6);
    b.builtin_alloca = o->gnu && cc::builtin_is_enabled(co, "alloca", 6);
    b.objective_c = o->objective_cxx != 0;
    if (co->target == pp::PpDarwin) {
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 52;
        b.apple_layout = true;
        b.va_list_is_pointer = true;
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
    if (co->target == pp::PpWasm32 || co->target == pp::PpWasm64) {
        /* emscripten: wchar_t is int, long double binary128, va_list a
           pointer; wasm32 is ILP32 */
        b.wasm = true;
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 112;
        if (co->emscripten)
            b.long_double_alignment = 8;
        b.vector_alignment_uncapped = true;
        b.va_list_is_pointer = true;
        if (co->target == pp::PpWasm32) {
            b.long_width = 32;
            b.pointer_width = 32;
        }
    }
    if (pp::target_is_windows(co->target)) {
        /* Windows is LLP64; MinGW uses x87 long double, unlike MSVC. */
        b.x86_64 = co->target == pp::PpWin64;
        if (b.x86_64)
            b.bit_precise_maximum_width = 8388608;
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
    if (b.x86_64 && co->x86_features_set)
        b.x86_features = co->x86_features;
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

/* the unit's messages in the toolchain's own diagnostic engine (diag/), which
   quotes the source line under each in the style and colours asked for */
class Reporter final : public sema2::DiagnosticSink
{
  public:
    Reporter(pp::Context *p, const SourceFiles &files) : p(p), files(files)
    {
        diag::fatal_returns_set(pp::diagnostics(p));
    }

    void report(int level, SourceLocation location, const char *text,
                size_t length, const char *flag = "")
    {
        diag::record_emit(pp::diagnostics(p),
                          diag::record_text_begin(pp::diagnostics(p), level,
                                                  place(location), text, length,
                                                  flag));
    }

    /* the preprocessor's and the parser's, kept until asked for: each
       reported once */
    void messages(DiagnosticConsumer &diagnostics)
    {
        for (const DiagnosticMessage &m : diagnostics.messages) {
            if (m.severity == DiagnosticSeverity::Ignored)
                continue;
            OwnedBuffer text;
            diagnostic_text(m, text.get());
            report(level_of(m.severity), m.location, text.data(), text.size(),
                   diagnostic_group(m.id));
        }
        diagnostics.messages.clear();
    }

    /* sema2's, as each is made */
    void report(const Report &made) override
    {
        diag::Record *d = diag::record_text_begin(
            pp::diagnostics(p), level_of(made.severity), place(made.at),
            made.message, strlen(made.message), made.group);
        if (made.promoted)
            diag::record_promoted_set(d);
        diag::record_emit(pp::diagnostics(p), d);
    }

  private:
    static int level_of(DiagnosticSeverity severity)
    {
        switch (severity) {
        case DiagnosticSeverity::Ignored:
        case DiagnosticSeverity::Note:
            return diag::LevelNote;
        case DiagnosticSeverity::Remark:
            return diag::LevelRemark;
        case DiagnosticSeverity::Warning:
            return diag::LevelWarning;
        case DiagnosticSeverity::Error:
            break;
        case DiagnosticSeverity::Fatal:
            return diag::LevelFatal;
        }
        return diag::LevelError;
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
        uint32_t base = pp::source_add(
            p, file.name, chars_of(file.physical_characters), file.size);
        for (size_t i = 0; i < file.line_directive_count(); i++) {
            SourceFile::LineDirective d = file.line_directive(i);
            pp::source_line_mark(p, base, d.offset, d.physical_line + 1, d.line,
                                 d.name);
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

/* Pass: codegen and emit (VIR optimization, target lowering, assembly/object
   emission) for the lowered unit. */
static bool pass_codegen_and_emit(Optional<cc::Unit &> lowered)
{
    if (!lowered)
        return true;
    bool emitted = !codegen::codegen_built_unit_emit(&*lowered);
    codegen::codegen_built_unit_close(&*lowered);
    return emitted;
}

/* phase 7's syntax: the translation unit's tree, with what made it (the
   parser's own lookup, and the parser, whose keyword tables the tree's
   views read) */
struct Parse {
    Parse(TokenStream &tokens, DiagnosticConsumer &diagnostics,
          const DumpRequest &request)
        : parser(tokens, *tree, *names, diagnostics)
    {
        /* the parser's statistics count them */
        (*names).record_lookups = request.phase() == DumpPhase::Parsing;
        (*parser).debug_fallbacks = request.debug_fallbacks;
        if (request.speculation_limit)
            (*parser).speculation_limit = request.speculation_limit;
    }
    OwnedObject<SyntaxTree> tree;
    OwnedObject<DeclaredNames> names;
    OwnedObject<Parser> parser;
};

/* the code generator's unit the analysis lowers into */
static cc::Unit &open_unit(pp::Context *p, const cc::Options *co,
                           SourceFiles &files)
{
    cc::Unit &unit = *cc::ast_builder_open(p, co);
    if (files.floating_point_pragma_seen)
        cc::ast_builder_floating_environment(&unit);
    if (co->debug)
        cc::ast_builder_location_describer(&unit, describe_location, &files);
    return unit;
}

/* what the boundary's step left for the rest of the compile */
struct LeadingPart {
    /* the main file */
    const char *path = "";
    /* the lines run before it, or null */
    const char *definitions = {};
    /* the syntax the analysis read, of which it kept no copy */
    SyntaxRelease::Kept kept = {};
    /* the errors the analysis reported: no syntax errors */
    unsigned analysis_errors = 0;
    /* the analysis has leading declarations; and told that it missed */
    bool analysed = false;
    bool missed = false;
};

/* compile.h, prefix_watch: the files the unit reaches, each with the number
   of tokens the unit had when it did, told as Reached; and for the
   preprocessor, what the front end has in effect at an #include, of the unit
   or of an -include file (pp::PrefixWithin) */
struct PrefixReached {
    const CplusplusCompileOptions *options;
    TokenStream &tokens;
    /* the braces open after the tokens below `counted`: each as what a
       declaration in them has of it */
    static constexpr uint32_t LinkageCplusplus = 0, LinkageC = 1, Other = 2;
    OwnedArray<uint32_t> braces;
    uint32_t counted = 0;
    /* the #includes at file scope, or in a linkage-specification: where a
       declaration has to begin (begins_declarations) */
    struct Include {
        const char *path; /* the file's, of one the unit reaches */
        uint32_t position;
    };
    OwnedArray<Include> includes;
    /* from the boundary on: the #pragma weak and redefine_extname before it,
       of the -include files */
    bool in_unit = false;
    size_t symbol_pragmas = 0;

    static uint32_t shown(void *context, const char *path, bool macros_changed,
                          bool path_differs, bool within_differs)
    {
        auto &reached = *static_cast<PrefixReached *>(context);
        auto position = static_cast<uint32_t>(reached.tokens.made());
        reached.includes.append({.path = path, .position = position});
        reached.tell(cplusplus::PrefixFact::Reached, path, position);
        if (macros_changed)
            reached.tell(cplusplus::PrefixFact::ReachedAfterMacros, path,
                         position);
        if (path_differs)
            reached.tell(cplusplus::PrefixFact::ReachedByOtherPath, path,
                         position);
        if (within_differs)
            reached.tell(cplusplus::PrefixFact::ReachedWithin, path, position);
        return position;
    }
    void tell(cplusplus::PrefixFact fact, const char *path, uint32_t position)
    {
        options->prefix_watch->tell(fact, path, position);
    }

    static pp::PrefixWithin within(void *context)
    {
        return static_cast<PrefixReached *>(context)->now();
    }
    /* the pragmas, and [dcl.link], [namespace.def]: what is open around the
       next token.  Two places in linkage-specifications of one language are
       the same; any other place in braces, or in the middle of a declaration,
       is only itself */
    pp::PrefixWithin now()
    {
        const auto made = static_cast<uint32_t>(tokens.made());
        for (; counted < made; counted++) {
            PreprocessingOpOrPunc punctuator =
                tokens[TokenIndex(counted)].op_or_punc;
            if (punctuator == PreprocessingOpOrPunc::LeftBrace)
                braces.append(brace(counted));
            else if (punctuator == PreprocessingOpOrPunc::RightBrace &&
                     !braces.empty())
                braces.resize(braces.size() - 1);
        }
        uint32_t scope = LinkageCplusplus;
        for (uint32_t open : braces) {
            scope = open;
            if (open >= Other)
                break;
        }
        if (scope < Other && !between_declarations(made))
            scope = Other + made;
        if (scope < Other && !in_unit)
            includes.append({.path = "", .position = made});
        size_t asked = 0;
        if (in_unit)
            asked = tokens.files.symbol_pragmas.size() - symbol_pragmas;
        uint32_t other = 0;
        if (scope >= Other)
            other = scope;
        return {.in_effect =
                    common::hash_combine(common::hash_combine(other, asked),
                                         tokens.files.pragmas_hash()),
                .tokens = made,
                .c_linkage = scope == LinkageC,
                .visibility = tokens.files.visibility_hash()};
    }
    /* [dcl.link]/1: functions and variables have a language linkage.  A file
       has none for certain when it is typedefs, and classes and enumerations
       without a friend, a template or a declarator (/5: the members' names
       have none) */
    bool begins_members(uint32_t before_brace) const
    {
        const TokenIndex at(before_brace);
        if (tokens.spells(at, "struct") || tokens.spells(at, "union") ||
            tokens.spells(at, "enum"))
            return true;
        return tokens[at].kind == TokenKind::Identifier &&
               !tokens.spells(at, "const") && !tokens.spells(at, "override") &&
               !tokens.spells(at, "final") && !tokens.spells(at, "noexcept") &&
               !tokens.spells(at, "volatile") && !tokens.spells(at, "try") &&
               !tokens.spells(at, "mutable") && !tokens.spells(at, "do") &&
               !tokens.spells(at, "else");
    }
    static bool has_linkage(const PrefixReached &reached, uint32_t from)
    {
        TokenStream &tokens = reached.tokens;
        const auto made = static_cast<uint32_t>(tokens.made());
        while (from < made) {
            if (tokens.spells(TokenIndex(from), "__extension__")) {
                from++;
                continue;
            }
            const bool names_type = tokens.spells(TokenIndex(from), "typedef");
            if (!names_type && !tokens.spells(TokenIndex(from), "struct") &&
                !tokens.spells(TokenIndex(from), "union") &&
                !tokens.spells(TokenIndex(from), "enum"))
                return true;
            const uint32_t first = from;
            uint32_t depth = 0;
            for (;; from++) {
                if (from == made || tokens.spells(TokenIndex(from), "friend") ||
                    tokens.spells(TokenIndex(from), "template"))
                    return true;
                PreprocessingOpOrPunc punctuator =
                    tokens[TokenIndex(from)].op_or_punc;
                /* a function's body, which may declare another in a block:
                   each other brace here follows a name or a class-key */
                if (punctuator == PreprocessingOpOrPunc::Arrow ||
                    (punctuator == PreprocessingOpOrPunc::LeftBrace &&
                     (from == first || !reached.begins_members(from - 1))))
                    return true;
                if (punctuator == PreprocessingOpOrPunc::LeftBrace)
                    depth++;
                else if (punctuator == PreprocessingOpOrPunc::RightBrace)
                    depth--;
                else if (punctuator == PreprocessingOpOrPunc::Semicolon &&
                         !depth)
                    break;
            }
            /* `struct A;`, `struct A { ... };` */
            if (!names_type && from != first + 2 &&
                tokens[TokenIndex(from - 1)].op_or_punc !=
                    PreprocessingOpOrPunc::RightBrace)
                return true;
            from++;
        }
        return false;
    }
    /* a typedef has no visibility; a class or enumeration does, also one a
       typedef is the first to name */
    static bool has_visibility(const PrefixReached &reached, uint32_t from)
    {
        TokenStream &tokens = reached.tokens;
        const auto made = static_cast<uint32_t>(tokens.made());
        bool begins = true;
        for (; from < made; from++) {
            const TokenIndex at(from);
            if (begins && !tokens.spells(at, "typedef") &&
                !tokens.spells(at, "__extension__"))
                return true;
            if (tokens.spells(at, "struct") || tokens.spells(at, "class") ||
                tokens.spells(at, "union") || tokens.spells(at, "enum") ||
                tokens[at].op_or_punc == PreprocessingOpOrPunc::LeftBrace)
                return true;
            begins =
                tokens[at].op_or_punc == PreprocessingOpOrPunc::Semicolon ||
                (begins && tokens.spells(at, "__extension__"));
        }
        return false;
    }
    static pp::PrefixDeclares declares(void *context, uint32_t from)
    {
        const auto &reached = *static_cast<PrefixReached *>(context);
        return {.linkage = has_linkage(reached, from),
                .visibility = has_visibility(reached, from)};
    }
    uint32_t brace(uint32_t at)
    {
        if (at < 2 || !tokens.spells(TokenIndex(at - 2), "extern"))
            return Other + at;
        if (tokens.spells(TokenIndex(at - 1), "\"C\""))
            return LinkageC;
        if (tokens.spells(TokenIndex(at - 1), "\"C++\""))
            return LinkageCplusplus;
        return Other + at;
    }
    /* the token before `at` can end a declaration */
    bool between_declarations(uint32_t at)
    {
        if (!at)
            return true;
        PreprocessingOpOrPunc last = tokens[TokenIndex(at - 1)].op_or_punc;
        return last == PreprocessingOpOrPunc::Semicolon ||
               last == PreprocessingOpOrPunc::RightBrace ||
               last == PreprocessingOpOrPunc::LeftBrace;
    }
    /* ... and once the declarations are parsed: an #include behind a `}` that
       did not end one (`struct A {}`, #include, `a;`).  Gives its file, or
       none */
    Optional<const char *> in_declaration(const SyntaxTree &tree,
                                          const OwnedArray<NodeIndex> &of) const
    {
        uint32_t i = 0;
        for (const Include &include : includes) {
            while (i < of.size() &&
                   tree[of[i]].end_token.index() <= include.position)
                i++;
            if (i < of.size() && is_within(tree, of[i], include.position))
                return include.path;
        }
        return none_value;
    }
    static bool is_within(const SyntaxTree &tree, NodeIndex node, uint32_t at)
    {
        const SyntaxNode &n = tree[node];
        if (at <= n.first_token.index() || at >= n.end_token.index())
            return false;
        if (n.kind != SyntaxKind::LinkageSpecification &&
            n.kind != SyntaxKind::DeclarationSeq)
            return true;
        for (uint32_t i = 0; i < n.child_count; i++) {
            SyntaxChild child = tree.children(node)[i];
            if (!child.is_token() && is_within(tree, child.node(), at))
                return true;
        }
        return false;
    }
};

/* the boundary (compile.h; doc/PLAN-header-sharing.md, I1).  The tokens end
   after the predefines and the -include files: their declarations are
   parsed and, when they parsed, analysed; then the caller's stop, and the
   main file it names entered behind them.  After an error in them nothing
   is analysed here, and the translation unit's analysis does all of it, as
   without a boundary.  false: the main file cannot be read (reported) */
static bool leading_part(const CplusplusCompileOptions *o, pp::Context *p,
                         TokenStream &tokens, DiagnosticConsumer &diagnostics,
                         Parse &parse, Reporter &reporter,
                         sema2::Analysis &analysis, LeadingPart &part,
                         PrefixReached &reached)
{
    if (o->prefix_watch) {
        pp::prefix_track(p);
        pp::prefix_around_set(p, {.within = PrefixReached::within,
                                  .declares = PrefixReached::declares,
                                  .context = &reached});
        analysis.watched_by(*o->prefix_watch);
    }
    OwnedArray<NodeIndex> leading;
    if (o->units_ahead)
        (*parse.parser).units_ahead(&leading);
    else
        (*parse.parser).prefix_declarations(&leading);
    if (!diagnostics.error_count && !diagnostics.fatal_count &&
        !pp::error_count(p)) {
        diag::fatal_returns_set(pp::diagnostics(p));
        /* (the parser's messages so far before the analysis's; those of
           the main file's parse come after these, not before) */
        reporter.messages(diagnostics);
        if (o->units_ahead)
            analysis.units_ahead(leading);
        else
            analysis.leading_declarations(leading);
        diag::fatal_returns_set(pp::diagnostics(p), false);
        part.kept = SyntaxRelease::so_far(*parse.tree);
        part.analysis_errors = static_cast<unsigned>(pp::error_count(p));
        part.analysed = true;
        if (analysis.leading_missed()) {
            part.missed = true;
            *o->boundary_missed = true;
        }
    }
    /* (the unit's own import finds a unit read, whose analysis is here) */
    if (o->units_ahead && !part.analysed) {
        part.missed = true;
        *o->boundary_missed = true;
    }
    /* (what a file leaves in effect would be in effect in a unit that does
       not include that file) */
    if (o->prefix_watch &&
        (tokens.files.pragmas_in_effect() || pp::pragmas_in_effect(p) ||
         pp::prefix_unbalanced(p) ||
         reached.in_declaration(*parse.tree, leading))) {
        part.missed = true;
        *o->boundary_missed = true;
    }
    /* (only what was analysed is told of: else the unit's analysis does
       all of it, and the caller is told that it missed) */
    if (o->prefix_watch && part.analysed) {
        pp::prefix_hide(p);
        pp::prefix_shown_set(p, PrefixReached::shown, &reached);
        const auto first = static_cast<uint32_t>(tokens.made());
        reached.includes.resize(0);
        reached.in_unit = true;
        reached.symbol_pragmas = tokens.files.symbol_pragmas.size();
        analysis.unit_begins(first);
    }
    /* (the text styles keep the last message back until the next) */
    diag::pending_text_flush(pp::diagnostics(p));
    o->boundary(o->boundary_context, &part.path, &part.definitions);
    /* (no text: read from its path; no search path of its own) */
    pp::LaterMain main = {};
    main.path = part.path;
    if (part.definitions) {
        main.definitions = part.definitions;
        main.definitions_length = strlen(part.definitions);
    }
    if (part.path == o->path) {
        main.text = o->text;
        main.text_length = o->text_length;
    }
    if (!pp::main_enter(p, main)) {
        std::array<char, 4352> text;
        snprintf(text.data(), text.size(), "cannot read %s", part.path);
        error_say(o, text.data());
        return false;
    }
    tokens.resume();
    return true;
}

/* (98 and 3 are the oldest editions) */
static bool older_than_cplusplus20(int edition)
{
    return edition < 20 || edition >= 98;
}

/* phases 7 to 9 up to the lowered unit, a step after the other: the parse,
   the analysis, and unless -fsyntax-only the lowering into *lowered (nothing
   there after an error); the developer outputs of the parse or of the
   analysis on out */
static int
analyse_translation_unit(const CplusplusCompileOptions *o, pp::Context *p,
                         const cc::Options *co, const DumpRequest &request,
                         TokenStream &tokens, DiagnosticConsumer &diagnostics,
                         common::Buffer *out, Optional<cc::Unit &> &lowered)
{
    Parse parse(tokens, diagnostics, request);
    /* (the analysis's messages after the parser's: it reports none before
       the parse is over, but for what the boundary has it analyse) */
    Reporter reporter(p, tokens.files);
    diag::fatal_returns_set(pp::diagnostics(p), false);
    sema2::Analysis analysis(
        *parse.parser, reporter,
        {.statistics = tokens.files.behavior.analysis_statistics,
         .errfd = o->errfd});
    LeadingPart leading = {.path = o->path};
    PrefixReached reached = {.options = o, .tokens = tokens};
    if (o->boundary && !leading_part(o, p, tokens, diagnostics, parse, reporter,
                                     analysis, leading, reached))
        return 1;
    /* 1: the parse */
    (*parse.parser).translation_unit();
    if (o->prefix_watch) {
        OwnedArray<NodeIndex> declarations;
        (*parse.tree).declarations(&declarations);
        if (auto path = reached.in_declaration(*parse.tree, declarations))
            reached.tell(cplusplus::PrefixFact::ReachedWithin, *path, 0);
        const char *macro = pp::prefix_hidden_macro(p);
        if (!*macro && leading.analysed)
            macro = pp::prefix_macro_read_otherwise(p);
        if (*macro)
            reached.tell(cplusplus::PrefixFact::MacroUsed, macro, 0);
    }
    if (request.phase() == DumpPhase::Parsing) {
        dump_parsing(request, *parse.tree, tokens, *parse.parser, out);
        return 0;
    }
    /* after syntax errors, what parsed is checked all the same; there is
       nothing to lower or to claim then, nor anything to read after a fatal
       one */
    const bool syntax_errors =
        diagnostics.error_count != 0 ||
        static_cast<unsigned>(pp::error_count(p)) != leading.analysis_errors;
    const bool claims = request.phase() == DumpPhase::Analysis;
    const bool notes = tokens.files.behavior.analysis_notes;
    if (diagnostics.fatal_count || (syntax_errors && (co->emit || claims))) {
        if (notes)
            message_say(o, common::MessageLevel::Note,
                        "not analysed after syntax errors");
        return 1;
    }
    if (syntax_errors && notes)
        message_say(o, common::MessageLevel::Note,
                    "analysed what parsed, after syntax errors");
    /* (the parser's messages before the analysis's) */
    diag::fatal_returns_set(pp::diagnostics(p));
    reporter.messages(diagnostics);

    /* the preprocessor read its last file: what the lexer keeps of every
       file for the jobs after this one is given back when there are none
       (an eighth of what the analysis of a large unit then peaks at); a
       diagnostic's line and a location's line number read a file again.
       And the parser's own lookup, which nothing asks again: a region and
       its few declarations per scope, small blocks all over the heap that
       the analysis does not allocate in place of, so their pages go back
       too (html_element.cc of Blink: 56 MB of 902).  Not after a boundary:
       what was made before it is its caller's to keep (a process forked
       there shares those pages, and giving them back costs 22 M
       instructions on ten library headers for nothing) */
    if (process_ends_after_job && !o->boundary) {
        pp::line_tables_complete(p);
        lex::cache_contents_release();
        (*parse.names).release();
        port::heap_freed_pages_drop();
    }

    /* 2: the analysis */
    /* the syntax of what the analysis is past goes back too, where nothing
       reads it after the analysis: no developer output does here.  (Not in a
       process forked at the boundary: the tree would first be copied to get
       room, all of the -include files' for the little of the unit's.) */
    if (claims || (o->boundary && process_ends_after_job)) {
        analysis.translation_unit(none_value);
    } else {
        SyntaxRelease release(*parse.tree, leading.kept);
        analysis.translation_unit(release);
    }
    if (leading.analysed && !leading.missed && analysis.leading_missed()) {
        *o->boundary_missed = true;
        return 1;
    }
    if (claims)
        analysis.write_claims(
            {.declarations = request.has(DumpOutput::DeclarationClaims),
             .lookups = request.has(DumpOutput::LookupClaims),
             .layouts = request.has(DumpOutput::LayoutClaims)},
            out);

    /* 3: the lowering, of a well-formed translation unit */
    if (co->emit && !analysis.errors()) {
        cc::Unit &unit = open_unit(p, co, tokens.files);
        analysis.lower(unit, leading.path);
        if (analysis.errors())
            codegen::codegen_built_unit_close(&unit);
        else
            lowered = unit;
    }
    if (o->prefix_watch)
        if (const char *path = pp::prefix_path_misread(p))
            reached.tell(cplusplus::PrefixFact::ReachedByOtherPath, path, 0);
    if (analysis.errors() && older_than_cplusplus20(o->edition))
        diag::closing_note_set(
            pp::diagnostics(p),
            "vcc's C++ analysis has the rules of C++20 and later only; an "
            "older -std= is analysed by C++20's");
    if (analysis.errors() || syntax_errors)
        return 1;
    return 0;
}

/* the number in decimal at the start of s (an option's value) */
static uint64_t decimal_at(const char *s)
{
    /* (strtoul's end, which no caller reads) */
    char unread = 0;
    char *end = &unread;
    return strtoul(s, &end, 10);
}

size_t limit_name_length(const char *argument)
{
    constexpr std::array<std::string_view, 3> names{
        "-ftemplate-depth", "-fconstexpr-depth", "-fconstexpr-steps"};
    for (std::string_view name : names)
        if (!strncmp(argument, name.data(), name.size()) &&
            (argument[name.size()] == '=' ||
             (argument[name.size()] == '-' && name == names[0])))
            return name.size();
    return 0;
}

bool limit_value(const char *argument, uint32_t &limit)
{
    const char *digit = argument + limit_name_length(argument) + 1;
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
        const auto one = static_cast<uint32_t>(common::hex_digit_value(*digit));
        if (one >= radix)
            return false;
        value = value * radix + one;
        if (value > UINT32_MAX)
            return false;
    }
    limit = static_cast<uint32_t>(value);
    return true;
}

/* -fNAME or -fno-NAME in `choice`; false: `word` is neither */
static bool toggle_read(std::string_view word, std::string_view name,
                        std::optional<bool> &choice)
{
    if (!word.starts_with("-f"))
        return false;
    word.remove_prefix(2);
    const bool is_on = word == name;
    if (!is_on) {
        if (!word.starts_with("no-"))
            return false;
        word.remove_prefix(3);
        if (word != name)
            return false;
    }
    choice = is_on;
    return true;
}

bool language_word_read(const char *word, FrontEndOptions &options)
{
    const std::string_view text = word;
    if (text == "-fms-compatibility") {
        options.microsoft_extensions = options.microsoft_compatibility = true;
    } else if (text == "-trigraphs") {
        options.trigraphs = true;
    } else if (text == "-fenable-matrix") {
        options.matrix_types = true;
    } else if (text == "-fno-operator-names") {
        options.operator_names = false;
    } else if (constexpr std::string_view padding =
                   "-fsanitize-address-field-padding=";
               text.starts_with(padding)) {
        options.address_field_padding = decimal_at(word + padding.size()) > 0;
    } else if (limit_name_length(word)) {
        /* (the driver refused a value that is none) */
        uint32_t limit = 0;
        if (!limit_value(word, limit))
            return true;
        if (text.starts_with("-ftemplate-depth"))
            options.template_depth = limit;
        else if (text.starts_with("-fconstexpr-depth"))
            options.constexpr_depth = limit;
        else
            options.constexpr_steps = limit;
    } else {
        return toggle_read(text, "ms-extensions",
                           options.microsoft_extensions) ||
               toggle_read(text, "declspec", options.declspec) ||
               toggle_read(text, "blocks", options.blocks) ||
               toggle_read(text, "trigraphs", options.trigraphs) ||
               toggle_read(text, "dollars-in-identifiers",
                           options.dollar_in_identifiers) ||
               toggle_read(text, "char8_t", options.char8_type) ||
               toggle_read(text, "aligned-new", options.aligned_new) ||
               toggle_read(text, "aligned-allocation", options.aligned_new) ||
               toggle_read(text, "sized-deallocation",
                           options.sized_deallocation) ||
               toggle_read(text, "check-uninstantiated-templates",
                           options.uninstantiated_templates_checked);
    }
    return true;
}

/* the outputs named in `list`; false after an error, or the help */
static bool outputs_read(const CplusplusCompileOptions *o,
                         std::string_view list, DumpRequest &request)
{
    if (list == "help") {
        OwnedBuffer help;
        dump_help(help.get());
        (void)!write(o->errfd, help.data(), help.size());
        return false;
    }
    std::string_view bad;
    if (dump_request_parse(list, request, bad))
        return true;
    std::array<char, 1024> text;
    snprintf(text.data(), text.size(),
             "unknown output '%.*s' in -fcxx-dump=%.*s "
             "(-fcxx-dump=help lists them)",
             static_cast<int>(bad.size()), bad.data(),
             static_cast<int>(list.size()), list.data());
    error_say(o, text.data());
    return false;
}

/* a command's words in `options` and `warnings`, which the options then name;
   the outputs, which several words can add to, in `request`.  False after an
   error */
static bool words_read(const CplusplusCompileOptions *o,
                       FrontEndOptions &options,
                       OwnedArray<diag::WarningChoice> &warnings,
                       DumpRequest &request)
{
    constexpr std::string_view outputs = "-fcxx-dump=";
    constexpr std::string_view speculation = "-fcxx-speculation-limit=";
    for (const char *word : common::vspan(o->arguments, o->argument_count)) {
        std::string_view text = word;
        diag::WarningChoice choice;
        if (language_word_read(word, options))
            continue;
        if (text.starts_with("--pedantic"))
            text.remove_prefix(1);
        if (text.starts_with(outputs)) {
            if (!outputs_read(o, word + outputs.size(), request))
                return false;
        } else if (text == "-fcxx-phase4-diagnostics-only") {
            options.only_lexical_diagnostics = true;
        } else if (text == "-fcxx-debug-fallbacks") {
            options.parser_fallbacks = true;
        } else if (text == "-fcxx-analysis-statistics") {
            options.analysis_statistics = true;
        } else if (text == "-fcxx-analysis-notes") {
            options.analysis_notes = true;
        } else if (text.starts_with(speculation)) {
            options.speculation_limit =
                static_cast<uint32_t>(decimal_at(word + speculation.size()));
        } else if (text.starts_with("-fcxx-")) {
            std::array<char, 1024> unknown;
            snprintf(unknown.data(), unknown.size(), "unknown argument: '%s'",
                     word);
            error_say(o, unknown.data());
            return false;
        } else if (text == "-w") {
            options.warnings_off = true;
        } else if (text == "-pedantic") {
            warnings.append({.group = "pedantic"});
        } else if (text == "-pedantic-errors") {
            options.pedantic_errors = true;
        } else if (diag::warning_choice_read(word, choice)) {
            warnings.append(choice);
        }
    }
    options.warnings = {warnings.begin(), warnings.end()};
    return true;
}

/* what the options change in the edition's and the target's behavior */
static void language_apply(const FrontEndOptions &options,
                           ImplementationDefinedBehavior &behavior)
{
    if (options.microsoft_compatibility)
        behavior.microsoft_extensions = behavior.microsoft_compatibility = true;
    if (options.microsoft_extensions)
        behavior.microsoft_extensions = *options.microsoft_extensions;
    if (options.declspec)
        behavior.declspec_keyword = *options.declspec;
    if (options.blocks)
        behavior.blocks = *options.blocks;
    if (options.trigraphs)
        behavior.trigraphs = *options.trigraphs;
    if (options.dollar_in_identifiers)
        behavior.dollar_in_identifier = *options.dollar_in_identifiers;
    if (options.char8_type)
        behavior.char8_t_keyword = *options.char8_type;
    if (options.aligned_new)
        behavior.aligned_new = *options.aligned_new;
    if (options.sized_deallocation)
        behavior.sized_deallocation = *options.sized_deallocation;
    if (options.uninstantiated_templates_checked)
        behavior.check_uninstantiated_templates =
            *options.uninstantiated_templates_checked;
    if (!options.operator_names)
        behavior.operator_names = false;
    if (options.matrix_types)
        behavior.enable_matrix = true;
    behavior.address_field_padding = options.address_field_padding;
    if (options.template_depth)
        behavior.template_depth = *options.template_depth;
    if (options.constexpr_depth)
        behavior.constexpr_depth = *options.constexpr_depth;
    if (options.constexpr_steps)
        behavior.constexpr_steps = *options.constexpr_steps;
    behavior.analysis_statistics = options.analysis_statistics;
    behavior.analysis_notes = options.analysis_notes;
}

/* the front end's own options (compile.h), given or as words: what they change
   in behavior and settings, the outputs they ask for; false after an error.  `warnings` holds what was read of the words */
static bool options_apply(const CplusplusCompileOptions *o,
                          OwnedArray<diag::WarningChoice> &warnings,
                          ImplementationDefinedBehavior &behavior,
                          DiagnosticOptions &settings, DumpRequest &r)
{
    FrontEndOptions options;
    if (o->options)
        options = *o->options;
    else if (!words_read(o, options, warnings, r))
        return false;
    if (!options.outputs.empty() && !outputs_read(o, options.outputs, r))
        return false;
    language_apply(options, behavior);
    r.phase4_diagnostics_only = options.only_lexical_diagnostics;
    r.debug_fallbacks = options.parser_fallbacks;
    r.speculation_limit = options.speculation_limit.value_or(0);
    for (const diag::WarningChoice &choice : options.warnings) {
        settings.add(choice);
        /* (turned on by any of them: which analysis is made, not what is said) */
        const bool is_on = choice.state == diag::WarningState::On ||
                           choice.state == diag::WarningState::Error;
        if (is_on && (choice.group.starts_with("thread-safety") ||
                      choice.group == "everything"))
            behavior.thread_safety = true;
    }
    settings.no_warnings = options.warnings_off;
    if (options.pedantic_errors)
        settings.pedantic = settings.pedantic_errors = true;
    /* the outputs of one phase: each takes the translation unit as far as
       its phase, and parser-tokens stops before the parse */
    DumpPhase phase = r.phase();
    for (size_t i = 0; i < 32; i++) {
        DumpRequest one;
        one.outputs = r.outputs & (1u << i);
        if (one.outputs && one.phase() != phase &&
            one.phase() != DumpPhase::None) {
            error_say(o, "-fcxx-dump= asks for outputs of different phases");
            return false;
        }
    }
    if (r.has(DumpOutput::ParserTokens) &&
        r.outputs != (1u << static_cast<uint32_t>(DumpOutput::ParserTokens))) {
        error_say(o, "-fcxx-dump=parser-tokens goes alone");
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

/* Pass: configure preprocessor options (predefines, search path). */
static void pass_preprocess_configure(const CplusplusCompileOptions *o,
                                      pp::Context *p,
                                      PreprocessorOptions &options)
{
    options.predefined_macros = false;
    options.dependency = PreprocessorHook<const char *, bool>{
        .call = compile_dependency, .context = p};
    compile_predefines(o, options);
    compile_main_text(o, options);
    compile_search_path(o->search, options);
    for (const auto &embed_directory :
         common::vspan(o->embed_directories, o->embed_directory_count))
        options.embed_directories.append(embed_directory);
}

static int compile(const CplusplusCompileOptions *o, pp::Context *p,
                   const cc::Options *co)
{
    if (co->target != pp::PpLinuxAarch64 && co->target != pp::PpDarwin &&
        co->target != pp::PpLinuxX8664 && co->target != pp::PpWin64 &&
        co->target != pp::PpWasm32 && co->target != pp::PpWasm64 &&
        co->target != pp::PpWinArm64) {
        error_say(o, "C++ is not compiled for this target yet");
        return 1;
    }
    /* analysed, not lowered: MinGW's names are Itanium's on Windows' calling
       convention, which the lowering does not have together */
    if (co->emit && co->target == pp::PpWin64 && !co->microsoft_abi) {
        error_say(o, "C++ code is not generated for this target yet "
                     "(-fsyntax-only analyses it)");
        return 1;
    }
    OwnedObject<DiagnosticOptions> settings_object;
    DiagnosticOptions &settings = *settings_object;
    OwnedObject<ImplementationDefinedBehavior> behavior_object(
        compile_behavior(o, co));
    ImplementationDefinedBehavior &behavior = *behavior_object;
    DumpRequest request;
    OwnedArray<diag::WarningChoice> warnings;
    if (!options_apply(o, warnings, behavior, settings, request))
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

    OwnedObject<SourceFiles> files_object(behavior, diagnostics);
    SourceFiles &files = *files_object;
    if (o->directory)
        files.directory = o->directory;
    diagnostics.files = files;
    files.file_options.preprocessed_input = o->preprocessed_input != 0;

    OwnedObject<PreprocessorOptions> options_object;
    PreprocessorOptions &options = *options_object;
    pass_preprocess_configure(o, p, options);

    OwnedObject<Preprocessor> pp_object(files, options);
    Preprocessor &pp = *pp_object;
    if (phase == DumpPhase::Preprocessing) {
        OwnedObject<TokenStream> tokens_object(pp);
        (*tokens_object).read_c_preprocessor(*p);
        dump_preprocessed(*tokens_object, out.get());
    } else {
        Optional<cc::Unit &> lowered;
        {
            OwnedObject<TokenStream> tokens_object(pp);
            TokenStream &tokens = *tokens_object;
            tokens.read_c_preprocessor(*p);
            tokens.follows_modules = behavior.has(LanguageFeature::Modules);
            tokens.modules.configure(
                {o->arguments, static_cast<size_t>(o->argument_count)},
                o->directory, o->edition);
            if (request.has(DumpOutput::ParserTokens))
                dump_parser_tokens(request, files, tokens, diagnostics,
                                   out.get());
            else
                status = analyse_translation_unit(
                    o, p, co, request, tokens, diagnostics, out.get(), lowered);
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

int cplusplus_compile(const CplusplusCompileOptions *o, pp::Context *p,
                      const cc::Options *co)
{
    return cplusplus::compile_pipeline(o, p, co);
}

} // extern "C++"
