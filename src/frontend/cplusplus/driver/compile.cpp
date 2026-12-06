#include <stdlib.h>
/*
 * compile.cpp: one C++ translation unit for the driver
 * (include/frontend/cplusplus/compile.h; doc/PLAN-cxx-sema.md S1e).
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
#include "frontend/cplusplus/lower.h"
#include "common/span.h"

namespace cplusplus
{

static bool compile_write(int fd, const owned_buffer &b);

/* the implementation's choices for the target the driver compiles for */
static implementation_defined_behavior
compile_behavior(const cplusplus_compile_options *o, const cc::Options *co)
{
    standard_edition edition = standard_edition::cplusplus_17;
    switch (o->edition) {
    case 98:
    case 3:
        edition = standard_edition::cplusplus_98;
        break;
    case 11:
        edition = standard_edition::cplusplus_11;
        break;
    case 14:
        edition = standard_edition::cplusplus_14;
        break;
    case 20:
        edition = standard_edition::cplusplus_20;
        break;
    case 23:
        edition = standard_edition::cplusplus_23;
        break;
    case 26:
        edition = standard_edition::cplusplus_26;
        break;
    default:
        break;
    }
    implementation_defined_behavior b =
        implementation_defined_behavior::for_edition(edition, o->gnu != 0);
    /* [basic.fundamental]/7, /8, /12: the target's char, wchar_t and long
       double, as clang's target info has them */
    b.plain_char_is_signed = !co->unsigned_char;
    if (co->target == pp::PP_DARWIN) {
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 52;
    } else if (co->target == pp::PP_LINUX_X86_64) {
        b.wchar_t_is_signed = true;
        b.long_double_fraction_bits = 63;
        b.vector_alignment_uncapped = true;
        b.va_list_is_array = true;
        b.claims_musttail = true;
        b.bit_precise_maximum_width = 8388608;
    }
    if (co->target == pp::PP_WIN64 || PP_IS_WASM(co->target))
        b.claims_preserve_most = false;
    b.inline_under_explicit_declaration = co->opt > 0;
    return b;
}

/* the driver's search path: dirs[0..nquote) for "" only, then -I, then the
   system directories from nsys1 - 1 (-isystem, -idirafter: one search) */
static void compile_search_path(const pp::Opts *s, preprocessor_options &pp)
{
    for (int i = 0; i < s->ndirs; i++) {
        include_search search = include_search::angled;
        if (i < s->nquote)
            search = include_search::quote;
        else if (s->nsys1 && i >= s->nsys1 - 1)
            search = include_search::system;
        pp.include_directories.append({.path = s->dirs[i], .search = search});
    }
}

/* the driver's predefine text: its built-in part (before the command
   line's -D/-U) after the preprocessor's own "<built-in>" macros, less
   those it defines itself without its predefined ones ([cpp.predefined]/1:
   __cplusplus, __STDC* ...), which would be redefinitions; the rest as the
   command line */
static void compile_predefines(const cplusplus_compile_options *o,
                               preprocessor_options &pp)
{
    const char *s = o->predefines, *end = s + o->predefines_length;
    const char *builtin_end = s + o->search->predef_cmdl;
    while (s < end) {
        const char *eol = static_cast<const char *>(
            memchr(s, '\n', static_cast<size_t>(end - s)));
        const char *next = end;
        if (eol)
            next = eol + 1;
        static const char define[] = "#define ";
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
/* vcc's source file under src/ */
static const char *under_src(const char *path)
{
    const char *file = strstr(path, "/src/");
    if (file)
        return file + 5;
    return path;
}

static void report_failure(int fd, token_stream &tokens,
                           const lowering_failure &why)
{
    source_position at = tokens.position(why.at);
    if (why.subclause && why.detail && *why.detail)
        dprintf(fd,
                "%s:%u:%u: error: the rules of [%s] are not implemented "
                "yet: %s\n",
                at.file_name, at.line, at.column, why.subclause, why.detail);
    else if (why.subclause)
        dprintf(fd,
                "%s:%u:%u: error: the rules of [%s] are not implemented "
                "yet\n",
                at.file_name, at.line, at.column, why.subclause);
    else if (why.front_end)
        dprintf(fd,
                "%s:%u:%u: error: the C++ front end does not handle %s "
                "yet\n",
                at.file_name, at.line, at.column, why.what);
    else if (why.entity_text[0])
        /* (which entity, and the first construct its symbol or definition
           needs that has no rule yet) */
        dprintf(fd,
                "%s:%u:%u: error: C++ code generation does not handle %s "
                "yet: %s\n",
                at.file_name, at.line, at.column, why.what, why.entity_text);
    else
        dprintf(fd,
                "%s:%u:%u: error: C++ code generation does not handle %s "
                "yet\n",
                at.file_name, at.line, at.column, why.what);
    if (why.entity_at) {
        source_position declared = tokens.position(why.entity_at);
        dprintf(fd, "%s:%u:%u: note: declared here\n", declared.file_name,
                declared.line, declared.column);
    }
    if (why.file && *why.file) {
        const char *file = under_src(why.file);
        dprintf(fd, "%s:%u:%u: note: refused by vcc's %s:%u (%s)\n",
                at.file_name, at.line, at.column, file, why.line, why.function);
    }
    if (*why.cause_subclause) {
        source_position cause = tokens.position(why.cause_at);
        dprintf(fd,
                "%s:%u:%u: note: caused by [%s], refused by vcc's %s:%u: %s\n",
                cause.file_name, cause.line, cause.column, why.cause_subclause,
                under_src(why.cause_file), why.cause_line, why.cause_detail);
    }
    if (why.expected) {
        /* where the parse of a declaration kept as tokens stopped: the
           grammar a later step parses, or tokens it could not read */
        source_position stop = tokens.position(why.parse_at);
        owned_buffer spelling;
        tokens.spelling(why.parse_at, spelling.get());
        dprintf(fd, "%s:%u:%u: note: the parser stopped at '%.*s': ",
                stop.file_name, stop.line, stop.column,
                static_cast<int>(spelling.size()), spelling.data());
        if (why.later_step)
            dprintf(fd, "grammar it does not parse yet");
        else
            dprintf(fd, "expected %s", why.expected);
        if (why.parse_subclause && *why.parse_subclause)
            dprintf(fd, " ([%s])", why.parse_subclause);
        dprintf(fd, "\n");
    }
}

/* -Wpsabi, found by the code generator: true if it is an error */
static bool report_psabi(void *context, uint32_t location, const char *text)
{
    diagnostic_consumer &diagnostics =
        *static_cast<diagnostic_consumer *>(context);
    diagnostic_message &m =
        diagnostics.issue(diagnostic_id::sema_psabi, location);
    m << text;
    return m.severity == diagnostic_severity::error;
}

/* -g: a location of the lowered AST (0: none, a node the lowering made up) */
static bool describe_location(void *context, uint32_t location,
                              const char **name, uint32_t *line,
                              uint32_t *column)
{
    if (!location)
        return false;
    source_position p =
        static_cast<source_files *>(context)->position(location);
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

/* phases 7 to 9 up to the lowered C AST: the parse, the analysis, and
   unless -fsyntax-only the lowering into *lowered (nothing there after an
   error); the developer outputs of the parse or of the analysis on out */
static int analyse_translation_unit(
    const cplusplus_compile_options *o, pp::Context *p, const cc::Options *co,
    const dump_request &request, token_stream &tokens,
    diagnostic_consumer &diagnostics, const char *prefix, bool prefix_lazy,
    bool prefix_early, common::Buffer *out, cc::Context *&lowered,
    preprocessor_options &pp_options, diagnostic_options &settings)
{
    syntax_tree tree;
    declared_names names;
    parser parse(tokens, tree, names, diagnostics);
    parse.debug_fallbacks = request.debug_fallbacks;
    if (request.speculation_limit)
        parse.speculation_limit = request.speculation_limit;
    owned_array<node_index> prefix_nodes;
    if (prefix)
        parse.prefix_declarations(&prefix_nodes);
    else
        parse.translation_unit();
    if (request.phase() == dump_phase::parsing) {
        dump_parsing(request, tree, tokens, parse, out);
        return 0;
    }
    semantic_analysis analysis(tree, tokens, parse, diagnostics);
    analysis.keep_instantiation_uses = request.has(dump_output::bindings);
    analysis.analyse_all_templates = analysis.keep_instantiation_uses;
    const char *path = o->path;
    if (!prefix)
        analysis.translation_unit();
    else {
        analysis.begin_translation_unit();
        analysis.analyse_declarations(prefix_nodes.data(), prefix_nodes.size());
        /* what the prefix already wants, once rather than in every child of
           a fork: functions are emitted in another order than with -include
           (doc/PLAN-cxx-snapshot.md CS4) */
        analysis.instantiate_so_far(prefix_early);
        uint32_t answered = analysis.allocation_names_answered;
        analysis.note_prefix_end(tokens.made(), prefix_lazy);
        if (o->boundary)
            o->boundary(o->boundary_context, &path);
        if (o->delta) {
            /* a precompiled header's use: the unit's include path and
               warnings; the prefix's own messages stay with its build */
            CplusplusDelta d = {};
            if (!o->delta(o->delta_context, &d))
                return 1;
            if (d.search) {
                pp_options.include_directories.clear();
                compile_search_path(d.search, pp_options);
                diagnostic_options changed;
                for (auto argument :
                     common::vspan(d.arguments, d.argument_count))
                    changed.parse(argument);
                /* an error of the prefix (a header changed under
                   -fno-validate-pch) is the unit's: its warnings only stay
                   with the build of the prefix */
                if (diagnostics.error_count || diagnostics.fatal_count) {
                    owned_buffer text;
                    for (const diagnostic_message &m : diagnostics.messages)
                        diagnostics.render(m, text.get());
                    compile_write(o->errfd, text);
                    return 1;
                }
                settings = changed;
                diagnostics.settings_replaced();
                diagnostics.messages.clear();
                diagnostics.error_count = diagnostics.warning_count =
                    diagnostics.fatal_count = 0;
                if (d.defines_length)
                    tokens.pp.define_after_prefix(d.defines, d.defines_length);
            }
        }
        if (!tokens.pp.enter_main(path)) {
            dprintf(o->errfd, "vcc: error: cannot read %s\n", path);
            return 1;
        }
        tokens.resume();
        /* the parser reads no view of the analysis, whose arrays move */
        const SyntaxContext *ambient = syntax_ambient;
        syntax_ambient = nullptr;
        parse.translation_unit();
        syntax_ambient = ambient;
        analysis.tree_grew();
        owned_array<node_index> all;
        tree.declarations(&all);
        analysis.analyse_declarations(all.data() + prefix_nodes.size(),
                                      all.size() - prefix_nodes.size());
        analysis.end_translation_unit();
        if (prefix_early && analysis.early_instantiation_changed()) {
            dprintf(o->errfd,
                    "vcc: error: -fcxx-prefix-early: %s declares what the "
                    "prefix's instantiations should have seen\n",
                    path);
            return 1;
        }
        /* [basic.stc.dynamic.allocation] a rule asked about the operator
           new tokens of the whole translation unit before they were made */
        if (answered != UINT32_MAX &&
            answered != analysis.allocation_names_spelled()) {
            dprintf(o->errfd,
                    "vcc: error: -fcxx-prefix=: %s declares an "
                    "allocation function the prefix asked about\n",
                    path);
            return 1;
        }
    }
    if (request.phase() == dump_phase::analysis) {
        if (request.has(dump_output::type_claims))
            analysis.evaluate_analysed_expressions();
        dump_analysis(request, analysis, tree, tokens, out);
    }

    int status = 0;
    /* -fsyntax-only: no code, but a declaration analysis has no rules for
       is reported as -c reports it (the developer outputs report their
       own) */
    if (!diagnostics.error_count && !co->emit &&
        request.phase() == dump_phase::none) {
        lowering_failure why;
        if (!analysis_complete(analysis, why)) {
            report_failure(o->errfd, tokens, why);
            status = 1;
        }
    }
    if (!diagnostics.error_count && co->emit) {
        cc::Context *c = cc::ast_builder_open(p, co);
        cc::ast_builder_psabi_reporter(c, report_psabi, &diagnostics);
        if (co->debug)
            cc::ast_builder_location_describer(c, describe_location,
                                               &tokens.files);
        lowering_failure why;
        if (!lower_translation_unit(analysis, tokens, c, co->target, why, path,
                                    co->rtti != 0, co->inlines_hidden != 0,
                                    co->default_visibility)) {
            report_failure(o->errfd, tokens, why);
            status = 1;
            cc::ast_builder_close(c);
        } else
            lowered = c;
    }
    return status;
}

/* the front end's own options (compile.h): what they change in behavior
   and settings, the outputs they ask for; false after an error on errfd */
static bool compile_arguments(const cplusplus_compile_options *o,
                              implementation_defined_behavior &behavior,
                              diagnostic_options &settings, dump_request &r,
                              const char *&prefix, bool &prefix_lazy,
                              bool &prefix_early)
{
    for (auto argument : common::vspan(o->arguments, o->argument_count)) {
        const char *a = argument;
        const char *bad = nullptr;
        if (!strncmp(a, "-fcxx-dump=", 11)) {
            if (!strcmp(a + 11, "help")) {
                owned_buffer help;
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
        } else if (!strncmp(a, "-fcxx-prefix=", 13))
            prefix = a + 13;
        else if (!strcmp(a, "-fcxx-prefix-early"))
            prefix_early = true;
        else if (!strcmp(a, "-fno-cxx-prefix-lazy"))
            prefix_lazy = false;
        else if (!strcmp(a, "-fcxx-phase4-diagnostics-only"))
            r.phase4_diagnostics_only = true;
        else if (!strcmp(a, "-fcxx-dump-sections"))
            r.sections = true;
        else if (!strncmp(a, "-fcxx-dump-names=", 17))
            r.names = a + 17;
        else if (!strcmp(a, "-fcxx-debug-fallbacks"))
            r.debug_fallbacks = true;
        else if (!strncmp(a, "-fcxx-speculation-limit=", 24))
            r.speculation_limit =
                static_cast<uint32_t>(strtoul(a + 24, nullptr, 10));
        else if (!strncmp(a, "-fcxx-", 6)) {
            dprintf(o->errfd, "vcc: error: unknown argument: '%s'\n", a);
            return false;
        } else if (!strncmp(a, "-fsanitize-address-field-padding=", 33))
            behavior.address_field_padding = strtoul(a + 33, nullptr, 10) > 0;
        else if (!strcmp(a, "-fms-extensions"))
            behavior.microsoft_extensions = true;
        else if (!strcmp(a, "-fms-compatibility"))
            behavior.microsoft_extensions = behavior.microsoft_compatibility =
                true;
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
    /* the outputs of one phase: each takes the translation unit as far as
       its phase, and parser-tokens stops before the parse */
    dump_phase phase = r.phase();
    for (size_t i = 0; i < 32; i++) {
        dump_request one;
        one.outputs = r.outputs & (1u << i);
        if (one.outputs && one.phase() != phase &&
            one.phase() != dump_phase::none) {
            dprintf(o->errfd, "vcc: error: -fcxx-dump= asks for outputs of "
                              "different phases\n");
            return false;
        }
    }
    if (r.has(dump_output::parser_tokens) &&
        r.outputs !=
            (1u << static_cast<uint32_t>(dump_output::parser_tokens))) {
        dprintf(o->errfd, "vcc: error: -fcxx-dump=parser-tokens goes alone\n");
        return false;
    }
    return true;
}

static bool compile_write(int fd, const owned_buffer &b)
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

static int compile(const cplusplus_compile_options *o, pp::Context *p,
                   const cc::Options *co)
{
    if (co->target != pp::PP_LINUX_AARCH64 && co->target != pp::PP_DARWIN &&
        co->target != pp::PP_LINUX_X86_64) {
        dprintf(o->errfd, "vcc: error: C++ is not compiled for this target "
                          "yet\n");
        return 1;
    }
    diagnostic_options settings;
    implementation_defined_behavior behavior = compile_behavior(o, co);
    dump_request request;
    const char *prefix = nullptr;
    bool prefix_lazy = true, prefix_early = false;
    if (!compile_arguments(o, behavior, settings, request, prefix, prefix_lazy,
                           prefix_early))
        return 1;
    behavior.pedantic_errors = settings.pedantic_errors;
    owned_buffer out, messages;
    int status = 0;
    if (request.has(dump_output::selftest)) {
        if (!dump_selftest(out.get()))
            status = 1;
        if (!compile_write(co->outfd, out))
            status = 1;
        if (request.phase() == dump_phase::none)
            return status;
    }
    diagnostic_consumer diagnostics(settings);
    dump_phase phase = request.phase();
    if (phase == dump_phase::lexing) {
        owned_buffer storage;
        source_files where(behavior, diagnostics);
        where.directory = o->directory;
        if (!dump_raw_tokens(where.on_disk(o->path, storage), behavior,
                             diagnostics, out.get(), messages.get())) {
            dprintf(o->errfd, "vcc: error: cannot read %s\n", o->path);
            return 1;
        }
        if (!compile_write(co->outfd, out) ||
            !compile_write(o->errfd, messages) || diagnostics.error_count)
            status = 1;
        return status;
    }
    /* (source_files keeps a reference) */
    source_files files(behavior, diagnostics);
    files.directory = o->directory;
    diagnostics.files = &files;
    files.file_options.preprocessed_input = o->preprocessed_input != 0;
    preprocessor_options options;
    options.predefined_macros = false;
    options.dependency = compile_dependency;
    options.dependency_context = p;
    compile_predefines(o, options);
    if (prefix && phase != dump_phase::none) {
        dprintf(o->errfd, "vcc: error: -fcxx-prefix= takes no -fcxx-dump=\n");
        return 1;
    }
    if (prefix) {
        /* the meaning of -include PREFIX, with a stop after it */
        owned_buffer line;
        common::buffer_format_append(line.get(), "#include \"%s\"\n", prefix);
        memcpy(options.command_line.extend(line.size()), line.data(),
               line.size());
        options.stop_before_main = true;
        options.probe = o->probe;
        options.probe_context = o->probe_context;
    }
    compile_search_path(o->search, options);
    for (auto &embed_directory :
         common::vspan(o->embed_directories, o->embed_directory_count))
        options.embed_directories.append(embed_directory);
    preprocessor pp(files, options);
    if (!pp.start(o->path)) {
        dprintf(o->errfd, "vcc: error: cannot read %s\n", o->path);
        return 1;
    }
    if (phase == dump_phase::preprocessing)
        dump_preprocessing(request, files, pp, diagnostics, out.get());
    else {
        /* the code is made once the tokens, the parse and the analysis
           are gone: the C AST holds all the code generator reads (-g's
           locations are the source files'), and their memory need not
           stay resident under its own */
        cc::Context *lowered = nullptr;
        {
            token_stream tokens(pp);
            if (request.has(dump_output::parser_tokens))
                dump_parser_tokens(request, files, tokens, diagnostics,
                                   out.get());
            else
                status = analyse_translation_unit(
                    o, p, co, request, tokens, diagnostics, prefix, prefix_lazy,
                    prefix_early, out.get(), lowered, options, settings);
        }
        if (lowered) {
            if (cc::ast_builder_emit(lowered))
                status = 1;
            cc::ast_builder_close(lowered);
        }
    }
    for (const diagnostic_message &m : diagnostics.messages)
        diagnostics.render(m, messages.get());
    if (!compile_write(co->outfd, out) || !compile_write(o->errfd, messages) ||
        diagnostics.error_count)
        status = 1;
    return status;
}

} // namespace cplusplus

int cplusplus_compile(const cplusplus_compile_options *o, pp::Context *p,
                      const cc::Options *co)
{
    return cplusplus::compile(o, p, co);
}
