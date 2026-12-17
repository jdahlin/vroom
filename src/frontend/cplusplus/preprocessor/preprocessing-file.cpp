/*
 * preprocessing-file.cpp: [cpp.pre] Preamble: the groups of a preprocessing
 * file, where its preprocessing tokens come from, and which ones begin a
 * directive.  Also [cpp.null], too small for a file of its own.
 *
 *     preprocessing-file:
 *         group_opt
 *         module-file
 *
 *     group-part:
 *         control-line
 *         if-section
 *         text-line
 *         '#' conditionally-supported-directive
 *
 * [cpp.pre]/6: "The implementation can process and skip sections of source
 * files conditionally, include other source files, import macros from header
 * units, and replace macros.  These capabilities are called preprocessing".
 * Phase 4 reads the preprocessing tokens of phase 3 ([lex.phases]/1.4) one
 * at a time: preprocessor::next() returns the tokens of text-lines, macros
 * replaced, and executes the directives it meets on the way.
 */
#include <array>
#include <stdio.h>
#include <time.h>

#include "port/fd.h"
#include "../cplusplus-internal.h"

namespace cplusplus
{

Preprocessor::Preprocessor(SourceFiles &f, const PreprocessorOptions &o)
    : files(f), options(o), behavior(f.behavior), diagnostics(f.diagnostics),
      condition_behavior(f.behavior),
      condition_lexer(condition_file, condition_behavior, f.diagnostics)
{
    /* [cpp.cond]/12: "all signed and unsigned integer types act as if they
       have the same representation as, respectively, intmax_t or
       uintmax_t": a literal's type is found as if every integer type were
       64 bits wide */
    condition_behavior.int_width = condition_behavior.long_width =
        condition_behavior.long_long_width = 64;
    condition_file.from_memory("", "", 0);
    condition_lexer.files = files;
    memset(date, 0, sizeof date);
    memset(time_of_day, 0, sizeof time_of_day);
}

void Preprocessor::share_from(const Preprocessor &base)
{
    identifiers.clone_from(base.identifiers);
    identifier_states.clone_from(base.identifier_states);
    identifier_spellings.clone_from(base.identifier_spellings);
    identifier_slots.clone_from(base.identifier_slots);
    predefines_file = base.predefines_file;
    started = base.started;
    once_files.clone_from(base.once_files);
    prefix_files.clone_from(base.prefix_files);
    include_edges.clone_from(base.include_edges);
    hidden_files.clone_from(base.hidden_files);
    hiding = base.hiding;
    entered_files.clone_from(base.entered_files);
    include_limit_reached = base.include_limit_reached;
    guarded_files.clone_from(base.guarded_files);
    main_pending = base.main_pending;
    macros.clone_from(base.macros);
    elements.clone_from(base.elements);
    parameters.clone_from(base.parameters);
    definition_order.clone_from(base.definition_order);
    pushed_macros.clone_from(base.pushed_macros);
    pragma_end = base.pragma_end;
    counter = base.counter;
    memcpy(date, base.date, sizeof date);
    memcpy(time_of_day, base.time_of_day, sizeof time_of_day);
    inclusions.clone_from(base.inclusions);
    directive_end = base.directive_end;
    last_file_token = base.last_file_token;
    collecting_arguments = base.collecting_arguments;
    in_condition = base.in_condition;
    read_from_file = base.read_from_file;
    stop_at_file_end = base.stop_at_file_end;
    conditionals.clone_from(base.conditionals);
    defined_condition_operand = base.defined_condition_operand;
    unused_candidates.clone_from(base.unused_candidates);
    contexts.clone_from(base.contexts);
    context_tokens.clone_from(base.context_tokens);
    variadic_elided = base.variadic_elided;
    pending_flags = base.pending_flags;
    pending_start_of_line = base.pending_start_of_line;
    pending_white_space = base.pending_white_space;
    trailing_space = base.trailing_space;
    embed_continues_line = base.embed_continues_line;
}

/* [cpp.pre]: the directive names "appearing after a # in the syntax";
   elifdef, elifndef and warning are C++23's (P2334R1, P2437R1), whose use
   in earlier editions clang accepts with a warning
   ([ext:clang_later_edition_features], directive_elif_else) */
DirectiveKind find_directive(const ImplementationDefinedBehavior &b,
                             const char *s, size_t n)
{
    static constexpr struct {
        const char *name;
        DirectiveKind kind;
    } names[] = {
        {.name = "include", .kind = DirectiveKind::Include},
        {.name = "define", .kind = DirectiveKind::Define},
        {.name = "undef", .kind = DirectiveKind::Undef},
        {.name = "line", .kind = DirectiveKind::Line},
        {.name = "error", .kind = DirectiveKind::Error},
        {.name = "warning", .kind = DirectiveKind::Warning},
        {.name = "pragma", .kind = DirectiveKind::Pragma},
        {.name = "if", .kind = DirectiveKind::If},
        {.name = "ifdef", .kind = DirectiveKind::Ifdef},
        {.name = "ifndef", .kind = DirectiveKind::Ifndef},
        {.name = "elif", .kind = DirectiveKind::Elif},
        {.name = "elifdef", .kind = DirectiveKind::Elifdef},
        {.name = "elifndef", .kind = DirectiveKind::Elifndef},
        {.name = "else", .kind = DirectiveKind::Else},
        {.name = "endif", .kind = DirectiveKind::Endif},
    };
    for (const auto &d : names)
        if (strlen(d.name) == n && !memcmp(d.name, s, n))
            return d.kind;
    /* [cpp.pre]/2: conditionally-supported-directives, the extensions'
       (ext/) */
    static constexpr struct {
        const char *name;
        DirectiveKind kind;
        Extension e;
    } extended[] = {
        {.name = "include_next",
         .kind = DirectiveKind::IncludeNext,
         .e = Extension::GnuIncludeNext},
        {.name = "ident",
         .kind = DirectiveKind::Ident,
         .e = Extension::GnuIdentDirective},
        {.name = "sccs",
         .kind = DirectiveKind::Ident,
         .e = Extension::GnuIdentDirective},
        {.name = "import",
         .kind = DirectiveKind::Import,
         .e = Extension::ClangImportDirective},
        {.name = "embed",
         .kind = DirectiveKind::Embed,
         .e = Extension::ClangEmbed},
    };
    for (const auto &d : extended)
        if (strlen(d.name) == n && !memcmp(d.name, s, n) && b.has(d.e))
            return d.kind;
    return DirectiveKind::Unknown;
}

/* the text of a file of directives (the predefined macros, the command
   line's) executed before the main file: it has no text-lines */
void Preprocessor::execute_definitions(SourceFiles::Entry &file)
{
    inclusions.clear();
    inclusions.append({.file = file,
                       .directory = -1,
                       .conditional_depth = 0,
                       .included_at = 0,
                       .system_header = false,
                       .has_lookahead = false,
                       .lookahead = PreprocessingToken()});
    for (PreprocessingToken t = next();
         t.kind != PreprocessingTokenKind::EndOfFile; t = next())
        ;
    inclusions.clear();
    contexts.clear();
    context_tokens.clear();
}

bool Preprocessor::system_header_at(SourceLocation location) const
{
    Optional<const SourceFiles::Entry &> e = files.find(location);
    return e && e->system_header;
}

void Preprocessor::set_translation_time()
{
    /* [cpp.predefined]/1: "The date of translation of the source file" */
    time_t now = 0;
    ::time(&now);
    tm local;
    localtime_r(&now, &local);
    static constexpr auto months =
        std::to_array<const char *>({"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"});
    snprintf(date, sizeof date, "\"%s %2d %d\"",
             months[static_cast<size_t>(local.tm_mon)], local.tm_mday,
             local.tm_year + 1900);
    snprintf(time_of_day, sizeof time_of_day, "\"%02d:%02d:%02d\"",
             local.tm_hour, local.tm_min, local.tm_sec);
}

bool Preprocessor::start(const char *path)
{
    define_dynamic_macros();
    /* [cpp.predefined]/1-2 and clang's own, as clang's "<built-in>" file */
    OwnedBuffer text;
    write_predefined_macros(text.get());
    if (!options.built_in.empty())
        common::buffer_append(text.get(), options.built_in.data(),
                              options.built_in.size());
    SourceFiles::Entry &built_in =
        files.add_text("<built-in>", text.data(), text.size(), false);
    predefines_file = built_in.index;
    execute_definitions(built_in);
    /* [cpp.include]: clang reads -include FILE as an #include at the top of
       the main file, so the file's tokens are the translation unit's (the
       parser declares its names); the command line's text is then read
       before the main file's, not executed and dropped.  Without an
       #include it only defines macros: executed now. */
    Optional<SourceFiles::Entry &> command_line_file;
    const char *command_text = options.command_line.data();
    size_t command_length = options.command_line.size();
    /* -imacros FILE: the driver's `#__include_macros "FILE"` line and a
       `##` line after it (clang's own form, where the file's tokens end).
       What -D and -U came before it is executed first, then the file as an
       #include whose tokens are dropped: only its macros stay */
    for (const char *line = command_text, *end = command_text + command_length;
         line < end;) {
        static constexpr const char *directive = "#__include_macros \"";
        static constexpr size_t directive_length = 19;
        const char *eol = static_cast<const char *>(
            memchr(line, '\n', static_cast<size_t>(end - line)));
        const char *next = end;
        if (eol)
            next = eol + 1;
        if (static_cast<size_t>(end - line) <= directive_length ||
            memcmp(line, directive, directive_length)) {
            line = next;
            continue;
        }
        if (line > command_text) {
            SourceFiles::Entry &before =
                files.add_text("<command line>", command_text,
                               static_cast<size_t>(line - command_text), false);
            execute_definitions(before);
        }
        std::array<char, 4200> include;
        int quoted = static_cast<int>(
            (next - line) - static_cast<ptrdiff_t>(
                                directive_length)); /* (up to the new-line) */
        int length = snprintf(include.data(), include.size(), "#include %.*s\n",
                              quoted, line + directive_length - 1);
        SourceFiles::Entry &imacros =
            files.add_text("<command line>", include.data(),
                           static_cast<size_t>(length), false);
        execute_definitions(imacros);
        if (next < end && !strncmp(next, "##", 2) && next + 2 <= end) {
            const char *after = static_cast<const char *>(
                memchr(next, '\n', static_cast<size_t>(end - next)));
            next = end;
            if (after)
                next = after + 1;
        }
        command_text = next;
        line = next;
    }
    command_length =
        static_cast<size_t>(options.command_line.data() +
                            options.command_line.size() - command_text);
    if (command_length) {
        SourceFiles::Entry &command_line = files.add_text(
            "<command line>", command_text, command_length, false);
        if (memmem(command_text, command_length, "#include", 8))
            command_line_file = command_line;
        else
            execute_definitions(command_line);
    }
    if (options.stop_before_main) {
        /* the main file's place on the stack: include depths are the same */
        SourceFiles::Entry &pending =
            files.add_text("<main file pending>", "", 0, false);
        inclusions.append({.file = pending,
                           .directory = -1,
                           .conditional_depth = 0,
                           .included_at = 0,
                           .system_header = false,
                           .has_lookahead = false,
                           .lookahead = PreprocessingToken()});
        main_pending = true;
    } else {
        inclusions.append({.file = none_value,
                           .directory = -1,
                           .conditional_depth = 0,
                           .included_at = 0,
                           .system_header = false,
                           .has_lookahead = false,
                           .lookahead = PreprocessingToken()});
        if (!enter_main(path))
            return false;
    }
    if (command_line_file)
        inclusions.append({.file = command_line_file,
                           .directory = -1,
                           .conditional_depth = 0,
                           .included_at = 0,
                           .system_header = false,
                           .has_lookahead = false,
                           .lookahead = PreprocessingToken()});

    set_translation_time();
    started = true;
    return true;
}

void Preprocessor::define_after_prefix(const char *text, size_t length)
{
    SourceFiles::Entry &file =
        files.add_text("<command line>", text, length, false);
    execute_definitions(file);
    /* the main file's place on the stack, as start() leaves it */
    SourceFiles::Entry &pending =
        files.add_text("<main file pending>", "", 0, false);
    inclusions.append({.file = pending,
                       .directory = -1,
                       .conditional_depth = 0,
                       .included_at = 0,
                       .system_header = false,
                       .has_lookahead = false,
                       .lookahead = PreprocessingToken()});
    main_pending = true;
}

bool Preprocessor::enter_main(const char *path)
{
    if (options.main_from_memory)
        main_file = files.add_text(path, options.main_text, options.main_length,
                                   false, files.file_options);
    else
        main_file = files.open(path);
    if (!main_file)
        return false;
    main_file->main = true;
    port::FileStat st;
    if (!options.main_from_memory && stat_file(path, &st) == 0)
        entered_files.append({.device = st.st_dev, .inode = st.st_ino});
    inclusions[0] = {.file = main_file,
                     .directory = -1,
                     .conditional_depth = 0,
                     .included_at = 0,
                     .system_header = false,
                     .has_lookahead = false,
                     .lookahead = PreprocessingToken()};
    if (main_pending) /* (a server's stop may be long ago) */
        set_translation_time();
    main_pending = false;
    return true;
}

/*
 * [cpp.pre]/1: "At the start of translation phase 4, the first token in the
 * sequence, referred to as a directive-introducing token, begins with the
 * first character in the source file (optionally after white space
 * containing no new-line characters) or follows white space containing at
 * least one new-line character, and is a # preprocessing token".  Only a
 * token read from a source file can be one ([cpp.rescan]/4: a replacement
 * "is not processed as a preprocessing directive even if it resembles one").
 */
bool Preprocessor::at_directive(const PreprocessingToken &t)
{
    return t.at_start_of_line && is_operator(t, PreprocessingOpOrPunc::Hash);
}

/*
 * The next preprocessing token of the current source file, past the
 * directives, which are executed, and the groups they skip; at the end of
 * an included file, the includer's next ([cpp.include]/2: the directive is
 * replaced "by the entire contents of the header").
 */
PreprocessingToken Preprocessor::read_file_token(bool header_name_permitted)
{
    for (;;) {
        Inclusion &in = inclusions.back();
        PreprocessingToken t;
        if (in.has_lookahead) {
            t = in.lookahead;
            in.has_lookahead = false;
        } else {
            t = files.next(*in.file, header_name_permitted);
            /* (its number, once: preprocessing_token::identifier; read
               where it is in the file when phases 1 and 2 left it as
               written and it has no universal-character-name) */
            if (t.kind == PreprocessingTokenKind::Identifier) {
                const SourceFiles::Entry &e = *in.file;
                if (!t.spelling_differs && !e.scratch) {
                    /* (the file's bytes, unsigned char, read as char) */
                    const char *s = static_cast<const char *>(
                        static_cast<const void *>(e.file.physical_characters +
                                                  (t.location - e.base)));
                    if (!memchr(s, '\\', t.extent))
                        t.identifier = identifier(s, t.extent) + 1;
                }
                if (!t.identifier)
                    t.identifier = identifier(t) + 1;
            }
        }
        last_file_token = t;
        if (at_directive(t)) {
            /* [cpp.replace]/13: "If there are sequences of preprocessing
               tokens within the list of arguments that would otherwise act
               as preprocessing directives, the behavior is undefined"; as
               [impl.clang] they act as directives */
            if (collecting_arguments)
                diagnostics.issue(DiagnosticId::ExtEmbeddedDirective,
                                  t.location);
            size_t depth = contexts.size();
            execute_directive(t);
            /* a directive that made tokens (#embed): they are read first */
            if (contexts.size() > depth) {
                PreprocessingToken none;
                none.kind = PreprocessingTokenKind::Placemarker;
                return none;
            }
            continue;
        }
        if (t.kind != PreprocessingTokenKind::EndOfFile)
            guard_token(); /* OPTIMIZATION: the multiple-include guard */
        if (t.kind == PreprocessingTokenKind::EndOfFile) {
            if (stop_at_file_end && inclusions.size() > 1) {
                unread_file_token(t);
                return t;
            }
            if (main_pending && inclusions.size() == 1)
                return t;
            Optional<SourceFiles::Entry &> left = in.file;
            leave_file();
            if (!inclusions.empty())
                continue;
            if (left == main_file)
                warn_unused_macros();
            /* the end of the main file stays the end */
            inclusions.append({.file = main_file,
                               .directory = -1,
                               .conditional_depth = 0,
                               .included_at = 0,
                               .system_header = false,
                               .has_lookahead = true,
                               .lookahead = t});
        }
        return t;
    }
}

void Preprocessor::unread_file_token(const PreprocessingToken &t)
{
    Inclusion &in = inclusions.back();
    in.lookahead = t;
    in.has_lookahead = true;
}

/* the end of a source file: [cpp.pre]'s if-section ends with its endif-line
   in the same file */
void Preprocessor::leave_file()
{
    Inclusion &in = inclusions.back();
    while (conditionals.size() > in.conditional_depth) {
        diagnostics.issue(DiagnosticId::ErrPpUnterminatedConditional,
                          conditionals[conditionals.size() - 1].location);
        conditionals.resize(conditionals.size() - 1);
    }
    guard_end_of_file(); /* OPTIMIZATION: the multiple-include guard */
    inclusions.resize(inclusions.size() - 1);
}

/*
 * The next preprocessing token of the directive being executed, or its end:
 * [cpp.pre]/1 "The last token in the sequence is the first token within the
 * sequence that is immediately followed by whitespace containing a new-line
 * character."  The token after the end is kept for read_file_token.
 */
PreprocessingToken Preprocessor::directive_token(bool header_name_permitted)
{
    Inclusion &in = inclusions.back();
    PreprocessingToken t;
    if (in.has_lookahead) {
        t = in.lookahead;
        in.has_lookahead = false;
    } else
        t = files.next(*in.file, header_name_permitted);
    if (t.at_start_of_line || t.kind == PreprocessingTokenKind::EndOfFile) {
        in.lookahead = t;
        in.has_lookahead = true;
        PreprocessingToken end;
        end.kind = PreprocessingTokenKind::EndOfFile;
        end.location = directive_end;
        return end;
    }
    directive_end = t.location + t.extent;
    return t;
}

void Preprocessor::skip_rest_of_directive()
{
    while (!is_end(directive_token()))
        ;
}

/* footnote 2 of [cpp.cond]: "a preprocessing token shall not follow a #else
   or #endif directive before the terminating new-line character"; [impl.clang] clang
   warns of the extra tokens there and after other directives' operands */
void Preprocessor::expect_end_of_directive(const char *directive)
{
    PreprocessingToken t = directive_token();
    if (is_end(t))
        return;
    diagnostics.issue(DiagnosticId::ExtPpExtraTokensAtEol, t.location)
        << directive;
    skip_rest_of_directive();
}

/*
 *     control-line:
 *         '# include' pp-tokens new-line
 *         ...
 *         '#' new-line
 *
 * [cpp.replace]/9: "If a # preprocessing token, followed by an identifier,
 * occurs lexically at the point at which a preprocessing directive could
 * begin, the identifier is not subject to macro replacement."
 */
void Preprocessor::execute_directive(const PreprocessingToken &hash)
{
    directive_end = hash.location + hash.extent;
    PreprocessingToken name = directive_token();
    /* [cpp.null]/1: "A preprocessing directive of the form # new-line has
       no effect." */
    if (is_end(name))
        return;
    /* [ext:gnu_line_marker]: # digit-sequence "s-char-sequence" flags */
    if (name.kind == PreprocessingTokenKind::PpNumber &&
        behavior.has(Extension::GnuLineMarker)) {
        guard_directive(DirectiveKind::Line); /* OPTIMIZATION: the guard */
        gnu_line_marker(name);
        return;
    }
    DirectiveKind kind = DirectiveKind::Unknown;
    OwnedBuffer spelling;
    if (is_identifier(name)) {
        files.spelling(name, spelling.get());
        kind = find_directive(behavior, spelling.data(), spelling.size());
    }
    /* [cpp.replace]/13's undefined behavior: [impl.clang] #include and
       #pragma in a macro's arguments are errors, the others are executed */
    if (collecting_arguments &&
        (kind == DirectiveKind::Include || kind == DirectiveKind::IncludeNext ||
         kind == DirectiveKind::Import || kind == DirectiveKind::Pragma)) {
        (diagnostics.issue(DiagnosticId::ErrEmbeddedDirective, name.location)
         << 1)
            .text(spelling.data(), spelling.size());
        skip_rest_of_directive();
        return;
    }
    guard_directive(kind); /* OPTIMIZATION: the multiple-include guard */
    switch (kind) {
    case DirectiveKind::Include:
    case DirectiveKind::IncludeNext:
    case DirectiveKind::Import:
        directive_include(name, kind);
        return;
    case DirectiveKind::Define:
        directive_define(name);
        return;
    case DirectiveKind::Undef:
        directive_undef(name);
        return;
    case DirectiveKind::Line:
        directive_line(name);
        return;
    case DirectiveKind::Error:
    case DirectiveKind::Warning:
        directive_error(name, kind == DirectiveKind::Warning);
        return;
    case DirectiveKind::Pragma:
        directive_pragma(name);
        return;
    case DirectiveKind::If:
    case DirectiveKind::Ifdef:
    case DirectiveKind::Ifndef:
        directive_if(name, kind);
        return;
    case DirectiveKind::Elif:
    case DirectiveKind::Elifdef:
    case DirectiveKind::Elifndef:
    case DirectiveKind::Else:
        directive_elif_else(name, kind);
        return;
    case DirectiveKind::Endif:
        directive_endif(name);
        return;
    case DirectiveKind::Ident: /* [ext.gnu] */
        gnu_ident_directive(name);
        return;
    case DirectiveKind::Embed: /* [ext.clang] */
        clang_embed_directive(name);
        return;
    default:
        /* [cpp.pre]/2: "A conditionally-supported-directive is
           conditionally-supported with implementation-defined semantics":
           [impl.clang] none is supported, as in clang */
        diagnostics.issue(DiagnosticId::ErrPpInvalidDirective, name.location)
            << 0;
        skip_rest_of_directive();
        return;
    }
}

/* [lex.phases]/1.4: phase 4's output */
PreprocessingToken Preprocessor::next()
{
    PreprocessingToken t;
    for (;;) {
        read_unexpanded(t);
        if (embed_continues_line && read_from_file) {
            t.at_start_of_line = false;
            embed_continues_line = false;
        }
        if (pending_flags) {
            /* a macro replaced by nothing leaves its line start and white
               space to the next token on its line ([impl.clang]) */
            if (!(read_from_file && t.at_start_of_line)) {
                t.at_start_of_line |= pending_start_of_line;
                t.after_white_space |= pending_white_space;
            }
            pending_flags = false;
        }
        if (t.kind == PreprocessingTokenKind::Identifier) {
            if (!t.expansion && t.at_start_of_line &&
                behavior.has(LanguageFeature::Modules) &&
                module_or_import_directive(t))
                break;
            if (t.not_replaceable)
                break;
            uint32_t id = identifier(t);
            /* [impl.clang] only as written in a source file */
            if (identifier_states[id].poisoned && !t.expansion)
                diagnostics.issue(DiagnosticId::ErrPpUsedPoisonedId,
                                  t.location);
            int32_t m = identifier_states[id].macro;
            if (m < 0 && identifier_states[id].undefined_at)
                note_undefined(id);
            if (m >= 0 && replace_macro(t, m))
                continue;
        }
        break;
    }
    return t;
}

} // namespace cplusplus
