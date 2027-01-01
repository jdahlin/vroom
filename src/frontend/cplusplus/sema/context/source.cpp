/*
 * source.cpp: the translation unit as written: the lexer's answers.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/big-integer.h"

module cplusplus;

import :context;
import :model;
import :syntax;
import :internal;

extern "C++" {

namespace cplusplus::sema
{

bool SourceReader::is_error(DiagnosticId id, Location at) const
{
    if (!severities)
        return true;
    if (severities->system_header_suppressed(id, tokens.location(at.token)))
        return false;
    DiagnosticSeverity severity =
        severities->severity_at_token(id, at.token.index());
    return severity == DiagnosticSeverity::Error ||
           severity == DiagnosticSeverity::Fatal;
}

bool SourceReader::is_warning(DiagnosticId id, Location at) const
{
    return severities &&
           !severities->system_header_suppressed(id,
                                                 tokens.location(at.token)) &&
           severities->severity_at_token(id, at.token.index()) ==
               DiagnosticSeverity::Warning;
}

DiagnosticSeverity SourceReader::severity(const DiagnosticNature &d,
                                          Location at) const
{
    if (!severities)
        return DiagnosticSeverity::Warning;
    tokens.files.prefix_diagnostics_read(tokens.location(at.token));
    return severities->severity_at_token(d, at.token.index());
}

bool SourceReader::in_system_header(Location at) const
{
    return severities && severities->files &&
           severities->files->in_system_header(tokens.location(at.token) +
                                               severities->location_base);
}

Location SourceReader::behind_precompiled(TokenIndex from, TokenIndex to) const
{
    while (from != to && tokens.files.is_precompiled(tokens.location(from)))
        from++;
    return Location(from);
}

void SourceReader::prefix_declared_in_scope(TokenIndex at) const
{
    if (severities && severities->files)
        severities->files->prefix_declared_in_scope(tokens.location(at) +
                                                    severities->location_base);
}

Optional<const char *> SourceReader::prefix_file(TokenIndex at) const
{
    if (!severities || !severities->files)
        return none_value;
    return severities->files->prefix_file(tokens.location(at) +
                                          severities->location_base);
}

uint64_t SourceReader::prefix_section(TokenIndex at) const
{
    if (!severities || !severities->files)
        return UINT64_MAX;
    return severities->files->prefix_section(tokens.location(at) +
                                             severities->location_base);
}

uint64_t SourceReader::prefix_order(uint64_t section) const
{
    return severities->files->prefix_order(section);
}

bool SourceReader::in_system_macro(Location at) const
{
    return tokens.spelled_in_system_header(at.token);
}

bool SourceReader::from_macro(Location at) const
{
    return static_cast<bool>(tokens.expansion(at.token));
}

bool SourceReader::in_macro_body(Location at) const
{
    return tokens.in_macro_body(at.token);
}

Name SourceReader::indexed_pack_name(Location index)
{
    TokenIndex at = index.token;
    while (at.index() > 2 && !tokens.spells(at, "["))
        at = at - 1;
    return name(SyntaxElement::from_token(at - 2));
}

bool SourceReader::reads_as_declaration(Location name) const
{
    Location start = qualified_start(name);
    if (start == name || !start.token.index())
        return false;
    TokenIndex before = start.token - 1;
    if (!tokens.spells(before, ";") && !tokens.spells(before, "{") &&
        !tokens.spells(before, "}"))
        return false;
    TokenIndex at = name.token + 1;
    bool enclosed = tokens.spells(at, "(");
    if (enclosed)
        at++;
    bool pointer = tokens.spells(at, "*") || tokens.spells(at, "&");
    if (pointer)
        at++;
    if (!enclosed && !pointer)
        return false;
    /* (a declarator-id may be qualified) */
    if (tokens.spells(at, "::"))
        at++;
    while (SyntaxElement::from_token(at).is_identifier() &&
           tokens.spells(at + 1, "::"))
        at = at + 2;
    if (!SyntaxElement::from_token(at).is_identifier())
        return false;
    at++;
    if (enclosed && tokens.spells(at, "["))
        at = list_end(Location(at)).token;
    if (enclosed && !tokens.spells(at, ")"))
        return false;
    if (enclosed)
        at++;
    return tokens.spells(at, ";") || tokens.spells(at, ",") ||
           tokens.spells(at, "=") || tokens.spells(at, "(") ||
           tokens.spells(at, "[") || tokens.spells(at, "{");
}

Location SourceReader::qualified_start(Location name) const
{
    Location start = name;
    while (start.token.index() && tokens.spells(start.token - 1, "::")) {
        TokenIndex i = start.token - 1;
        start.token = i;
        if (!i.index())
            break;
        i = i - 1;
        if (tokens.spells(i, ">")) {
            uint32_t open = 0;
            for (; i.index() && !tokens.spells(i, ";"); i = i - 1) {
                if (tokens.spells(i, ">"))
                    open++;
                else if (tokens.spells(i, ">>"))
                    open += 2;
                else if (tokens.spells(i, "<"))
                    open--;
                if (!open)
                    break;
            }
            i = i - 1;
        }
        if (!tokens.identifier(i))
            break;
        start.token = i;
    }
    return start;
}

Location SourceReader::list_end(Location inside) const
{
    Location end = inside;
    uint32_t open = 0;
    for (TokenIndex i = inside.token; !tokens.spells(i, ";"); i = i + 1) {
        end.token = i;
        if (tokens.spells(i, "(") || tokens.spells(i, "{"))
            open++;
        else if (tokens.spells(i, ")") || tokens.spells(i, "}")) {
            if (!open)
                return end;
            open--;
        }
    }
    return end;
}

SourceLocation SourceReader::invocation_end(Location at) const
{
    return tokens.invocation_end(at.token);
}

SourceFiles::FloatingRoundingMode SourceReader::rounding_at(Location at) const
{
    using Mode = SourceFiles::FloatingRoundingMode;
    Mode mode = Mode::Default;
    if (tokens.files.floating_point_pragma_seen)
        mode = tokens.floating_pragma_at(at.token);
    if (mode == Mode::Default &&
        tokens.files.behavior.floating_environment_read)
        return Mode::Unknown;
    return mode;
}

SourceFiles::Contraction SourceReader::contraction_at(Location at) const
{
    if (!tokens.files.contraction_pragmas)
        return SourceFiles::Contraction::Default;
    return tokens.contraction_at(at.token);
}

SourcePosition SourceReader::position(Location at) const
{
    return tokens.position(at.token);
}

SourcePosition SourceReader::named_position(Location at) const
{
    tokens.files.prefix_path_read(tokens.location(at.token));
    return position(at);
}

SourcePosition SourceReader::named_position(SourceLocation at) const
{
    tokens.files.prefix_path_read(at);
    return position(at);
}

SourcePosition SourceReader::position(SourceLocation at) const
{
    return tokens.files.position(at);
}

SourceLocation SourceReader::source_location(Location at) const
{
    return tokens.location(at.token);
}

SourceLocation SourceReader::engine_location(Location at) const
{
    return tokens.files.c_location(source_location(at));
}

/* [over.oper]/1: an operator-function-id's spelling, operator and the
   operator's (of () and [], both tokens) */
using OperatorSpelling = std::array<char, 16>;
using OperatorSpellings =
    std::array<OperatorSpelling, op_or_punc_descriptions.size()>;

/* "operator" before each spelling of the lexer's table (a spelling too
   long for OperatorSpelling does not compile) */
static constexpr OperatorSpellings make_operator_spellings()
{
    OperatorSpellings spellings{};
    for (size_t i = 0; i < spellings.size(); i++) {
        size_t n = 0;
        for (const char *s = "operator"; *s; s++)
            spellings[i][n++] = *s;
        for (const char *s = op_or_punc_descriptions[i].spelling; *s; s++)
            spellings[i][n++] = *s;
        spellings[i][n] = 0;
    }
    return spellings;
}

static const char *operator_spelling(PreprocessingOpOrPunc op)
{
    static constexpr OperatorSpellings spellings = make_operator_spellings();
    if (op == PreprocessingOpOrPunc::Count)
        return "operator co_await";
    if (op == PreprocessingOpOrPunc::LeftParenthesis)
        return "operator()";
    if (op == PreprocessingOpOrPunc::LeftBracket)
        return "operator[]";
    return spellings[static_cast<size_t>(op)].data();
}

const char *SourceReader::spelling(Name name, size_t *length) const
{
    if (name.is_conversion()) {
        const char *text = "operator";
        *length = strlen(text);
        return text;
    }
    if (name.is_allocation()) {
        const char *text = "operator new";
        if (name.is_deallocation() && name.is_array_allocation())
            text = "operator delete[]";
        else if (name.is_deallocation())
            text = "operator delete";
        else if (name.is_array_allocation())
            text = "operator new[]";
        *length = strlen(text);
        return text;
    }
    if (name.is_operator()) {
        const char *text = operator_spelling(name.operator_token());
        *length = strlen(text);
        return text;
    }
    /* (the member of a closure type a capture makes has no name) */
    if (name == Name(0)) {
        *length = 0;
        return "";
    }
    /* (the type is the function's: Diagnostics::append_function_name) */
    if (name.is_conversion()) {
        *length = strlen("operator");
        return "operator";
    }
    /* (nor have the constructors and destructor of a class without one) */
    if (name.identifier_name() == Name(0)) {
        *length = 0;
        return "";
    }
    /* (the table's number is one less than the token's, 0 being none) */
    return tokens.files.identifiers.spelling(
        name.identifier_name().identifier - 1, length);
}

bool SourceReader::is_reserved(Name name) const
{
    size_t length = 0;
    const char *text = spelling(name, &length);
    if (length >= 2 && text[0] == '_' && text[1] >= 'A' && text[1] <= 'Z')
        return true;
    for (size_t i = 0; i + 1 < length; i++)
        if (text[i] == '_' && text[i + 1] == '_')
            return true;
    return false;
}

bool SourceReader::is_builtin_of_clang(Name name) const
{
    size_t length = 0;
    const char *text = spelling(name, &length);
    return is_reserved(name) &&
           clang_has_builtin(tokens.files.behavior, text, length);
}

Location SourceReader::location(SyntaxElement written) const
{
    if (written.is_token())
        return Location(written.token());
    return Location(written.first_token());
}

Location SourceReader::last_token(SyntaxElement written) const
{
    if (written.is_token())
        return Location(written.token());
    TokenIndex last = written.end_token();
    if (written.first_token() < last)
        last--;
    return Location(last);
}

LayoutPragmas SourceReader::layout_pragmas(SyntaxElement written) const
{
    if (written.is_token())
        return tokens.layout_pragma_at(written.token());
    return tokens.layout_pragma_at(written.first_token());
}

LayoutPragmas SourceReader::layout_pragmas(Location at) const
{
    return tokens.layout_pragma_at(at.token);
}

bool SourceReader::writes_bits(Location at) const
{
    OwnedBuffer text;
    size_t n = tokens.spelling(at.token, text.get());
    return n > 1 && text.data()[0] == '0';
}

Optional<Name> SourceReader::target_features(SyntaxRef written,
                                             Optional<Name> own)
{
    uint32_t pragma = tokens.target_pragma_at(written.first_token());
    if (!pragma)
        return own;
    OwnedBuffer features;
    const char *text = tokens.files.target_strings.data() + pragma - 1;
    common::buffer_append(features.get(), text, strlen(text));
    if (own) {
        size_t length = 0;
        const char *asked = spelling(*own, &length);
        common::buffer_append(features.get(), ",", 1);
        common::buffer_append(features.get(), asked, length);
    }
    common::buffer_append(features.get(), "", 1);
    return name_of(features.data());
}

SymbolVisibility SourceReader::pragma_visibility(Location at)
{
    switch (tokens.visibility_pragma_at(at.token)) {
    case PragmaVisibility::None:
        break;
    case PragmaVisibility::Default:
        return SymbolVisibility::Default;
    case PragmaVisibility::Protected:
        return SymbolVisibility::Protected;
    case PragmaVisibility::Hidden:
        return SymbolVisibility::Hidden;
    }
    return SymbolVisibility::Unsaid;
}

void SourceReader::attributed_namespace(SyntaxRef written)
{
    tokens.attributed_namespace(written.first_token(), written.end_token());
}

size_t SourceReader::symbol_pragma_count() const
{
    return tokens.files.symbol_pragmas.size();
}

size_t SourceReader::symbol_pragmas_before(SyntaxRef written)
{
    return tokens.symbol_pragmas_before(written.first_token());
}

SymbolPragma SourceReader::symbol_pragma(size_t i) const
{
    return tokens.files.symbol_pragmas[i];
}

void SourceReader::report(const SymbolPragma &pragma, DiagnosticId id)
{
    size_t length = 0;
    const char *name =
        tokens.files.identifiers.spelling(pragma.name - 1, &length);
    tokens.pp.diagnostics.issue(id, pragma.at).text(name, length);
}

void SourceReader::report_not_applied(const SymbolPragma &pragma, bool variable)
{
    size_t length = 0;
    const char *name =
        tokens.files.identifiers.spelling(pragma.name - 1, &length);
    (tokens.pp.diagnostics.issue(DiagnosticId::RedefineExtnameNotApplied,
                                 pragma.at)
     << static_cast<int>(variable))
        .text(name, length);
}

Location SourceReader::location(SyntaxRef written) const
{
    return Location(written.first_token());
}

Location SourceReader::location_after(SyntaxRef written) const
{
    return Location(written.end_token());
}

Location SourceReader::last_location(SyntaxRef written) const
{
    return Location(written.end_token() - 1);
}

bool SourceReader::assigned_by_statement(Location at) const
{
    if (tokens[at.token + 1].op_or_punc != PreprocessingOpOrPunc::Equal)
        return false;
    PreprocessingOpOrPunc before = tokens[at.token - 1].op_or_punc;
    return before == PreprocessingOpOrPunc::Semicolon ||
           before == PreprocessingOpOrPunc::LeftBrace ||
           before == PreprocessingOpOrPunc::RightBrace;
}

bool SourceReader::is_before_parenthesis(Location at) const
{
    return tokens[at.token + 1].op_or_punc ==
           PreprocessingOpOrPunc::LeftParenthesis;
}

uint32_t SourceReader::written_argument_count(Location at) const
{
    TokenIndex first = at.token + 2;
    uint32_t depth = 0, commas = 0;
    for (TokenIndex i = first; tokens[i].kind != TokenKind::EndOfFile; i++) {
        switch (tokens[i].op_or_punc) {
        case PreprocessingOpOrPunc::LeftParenthesis:
        case PreprocessingOpOrPunc::LeftBracket:
        case PreprocessingOpOrPunc::LeftBrace:
            depth++;
            break;
        case PreprocessingOpOrPunc::RightParenthesis:
        case PreprocessingOpOrPunc::RightBracket:
        case PreprocessingOpOrPunc::RightBrace:
            if (depth == 0)
                return i == first ? 0 : commas + 1;
            depth--;
            break;
        case PreprocessingOpOrPunc::Comma:
            commas += depth == 0;
            break;
        default:
            break;
        }
    }
    return commas;
}

bool SourceReader::ends_statement(Location from, Location to) const
{
    for (TokenIndex at = from.token; at < to.token; at = at + 1)
        if (tokens[at].op_or_punc == PreprocessingOpOrPunc::Semicolon)
            return true;
    return false;
}

Location SourceReader::closing_brace(Location open) const
{
    TokenIndex at = open.token;
    if (tokens[at].op_or_punc != PreprocessingOpOrPunc::LeftBrace)
        return open;
    for (uint32_t depth = 0;; at++) {
        if (tokens[at].kind == TokenKind::EndOfFile)
            return open;
        if (tokens[at].op_or_punc == PreprocessingOpOrPunc::LeftBrace)
            depth++;
        if (tokens[at].op_or_punc == PreprocessingOpOrPunc::RightBrace &&
            !--depth)
            return Location(at);
    }
}

/* a token's spelling without the __ before and after it ([lex.name]/3
   reserves such names to the implementation), into `out` */
static size_t unreserved_spelling(TokenStream &tokens, TokenIndex token,
                                  std::array<char, 64> &out)
{
    OwnedBuffer spelled;
    size_t n = tokens.spelling(token, spelled.get());
    if (n >= out.size())
        return 0;
    memcpy(out.data(), spelled.data(), n);
    if (n > 4 && out[0] == '_' && out[1] == '_' && out[n - 1] == '_' &&
        out[n - 2] == '_') {
        memmove(out.data(), out.data() + 2, n - 4);
        n -= 4;
    }
    out[n] = '\0';
    return n;
}

SourceReader::AttributeToken
SourceReader::attribute_token(const syntax::SyntaxAttribute &a)
{
    AttributeToken made;
    made.length = unreserved_spelling(tokens, a.name.token(), made.identifier);
    /* [ext:clang_c11_keywords] */
    if (a.name.extension_keyword() == ExtensionKeyword::Noreturn)
        made.length = made.identifier_set("noreturn");
    if (a.gnu || a.declspec)
        made.scope = AttributeNamespace::Gnu;
    if (!a.scope)
        return made;
    AttributeToken scope;
    scope.length =
        unreserved_spelling(tokens, a.scope.token(), scope.identifier);
    made.scope = AttributeNamespace::Other;
    if (scope.names("gnu"))
        made.scope = AttributeNamespace::Gnu;
    if (scope.names("clang") || scope.names("_Clang"))
        made.scope = AttributeNamespace::Clang;
    if (scope.names("gsl"))
        made.scope = AttributeNamespace::Gsl;
    if (scope.names("msvc"))
        made.scope = AttributeNamespace::Msvc;
    return made;
}

const char *SourceReader::annotation_name(SyntaxElement name)
{
    TokenIndex at = name.token();
    if (tokens[at - 1].op_or_punc != PreprocessingOpOrPunc::ColonColon)
        return "annotate";
    AttributeToken scope;
    scope.length = unreserved_spelling(tokens, at - 2, scope.identifier);
    if (scope.names("gnu"))
        return "gnu::annotate";
    return "clang::annotate";
}

bool SourceReader::names_register(Name name) const
{
    size_t length = 0;
    const char *given = spelling(name, &length);
    std::array<char, 16> word{};
    if (length >= word.size())
        return false;
    memcpy(word.data(), given, length);
    return frontend::assembly_register_is_known(is_x86_64(), word.data());
}

Optional<uint32_t> SourceReader::general_register(const char *name) const
{
    int number = gnu_register_variable_number(is_x86_64(), name, strlen(name));
    if (number < 0)
        return none_value;
    return static_cast<uint32_t>(number);
}

Name SourceReader::name(SyntaxElement identifier)
{
    /* [over.oper]/1: operator @ */
    if (!identifier.is_token() &&
        OperatorFunctionId::accepts(identifier.kind())) {
        OperatorFunctionId written(identifier);
        if (auto allocation = syntax::allocation_function_words(written))
            return Name::allocation(allocation->delete_, allocation->array);
        return Name::operator_of(*syntax::operator_function_operator(written));
    }
    if (!identifier.is_token() &&
        ConversionFunctionId::accepts(identifier.kind()))
        return Name::conversion_function();
    if (!identifier.is_token() &&
        LiteralOperatorId::accepts(identifier.kind())) {
        /* [over.literal]/1: operator "" X, or operator ""X */
        LiteralOperatorId written(identifier);
        SyntaxElement suffix = written.suffix_identifier();
        if (!suffix.is_token())
            suffix = written.literal();
        OwnedBuffer text;
        size_t n = tokens.spelling(suffix.token(), text.get());
        size_t from = n;
        while (from > 0 && text.data()[from - 1] != '"')
            from--;
        return literal_operator_name({text.data() + from, n - from});
    }
    /* [class.dtor]/1: ~ class-name, a destructor's name */
    if (!identifier.is_token() &&
        DestructorTypeId::accepts(identifier.kind())) {
        DestructorTypeId destructor(identifier);
        SyntaxElement of = destructor.identifier();
        if (!of && syntax::is_template_id(destructor[1]))
            of = syntax::unqualified_name(destructor[1]).name;
        return Name::destructor_of(name(of));
    }
    return Name(tokens.identifier(identifier.token()));
}

Name SourceReader::literal_operator_name(std::string_view suffix)
{
    std::array<char, 264> text{'o', 'p', 'e', 'r', 'a',
                               't', 'o', 'r', '"', '"'};
    constexpr size_t prefix = 10;
    size_t n = std::min(suffix.size(), text.size() - prefix);
    std::copy_n(suffix.data(), n, text.data() + prefix);
    return Name::literal_operator(
        Name(tokens.files.identifiers.intern(text.data(), prefix + n) + 1));
}

size_t SourceReader::literal_suffix_offset(SyntaxElement literal) const
{
    return tokens.files.value_of(tokens[literal.token()]).ud_suffix_offset;
}

void SourceReader::string_literal_suffix(SyntaxElement literal,
                                         common::Buffer *out) const
{
    size_t count = 0;
    tokens.pieces(literal.token(), &count);
    for (size_t k = 0; k < count; k++) {
        OwnedBuffer text;
        tokens.piece_spelling(literal.token(), k, text.get());
        std::string_view piece(text.data(), text.size());
        size_t at = piece.find_last_of('"') + 1;
        if (at < piece.size()) {
            common::buffer_append(out, piece.data() + at, piece.size() - at);
            return;
        }
    }
}

ConstantValue SourceReader::long_double_of(std::string_view digits) const
{
    return ConstantValue::of_bits(common::softfloat_parse_with_precision(
        digits.data(), digits.size(),
        tokens.files.behavior.long_double_fraction_bits));
}

Name SourceReader::name_of(const char *spelled)
{
    return Name(tokens.files.identifiers.intern(spelled, strlen(spelled)) + 1);
}

size_t SourceReader::spelling(SyntaxElement token, common::Buffer *out) const
{
    return tokens.spelling(token.token(), out);
}

void SourceReader::tokens_spelled(SyntaxRef written, common::Buffer *out) const
{
    for (TokenIndex at = written.first_token(); at < written.end_token(); at++)
        tokens.spelling(at, out);
}

static bool is_word_character(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* one of a declaration's specifiers that is no part of its type's name, as
   clang names the type in an error */
static bool is_plain_specifier(TokenStream &tokens, TokenIndex t)
{
    static constexpr std::array words{"static",    "inline",       "extern",
                                      "constinit", "thread_local", "struct",
                                      "class",     "union"};
    for (const char *word : words)
        if (tokens.spells(t, word))
            return true;
    return false;
}

/* one more token of a type, spaced as clang prints a type; false when the
   type is not named by what is written */
static bool append_type_token(TokenStream &tokens, TokenIndex t,
                              DiagnosticText &out)
{
    if (tokens.spells(t, "auto") || tokens.spells(t, "decltype") ||
        tokens.spells(t, "typename") || tokens.spells(t, "[") ||
        tokens.spells(t, "operator"))
        return false;
    if (out.empty() && is_plain_specifier(tokens, t))
        return true;
    /* ([dcl.constexpr]/7: a constexpr object is const) */
    if (tokens.spells(t, "constexpr") || tokens.spells(t, "const")) {
        if (out.empty())
            out.append("const");
        return !strcmp(out.text(), "const");
    }
    OwnedBuffer spelling;
    size_t length = tokens.spelling(t, spelling.get());
    std::string_view text(spelling->p, length);
    if (text.empty())
        return false;
    char last = out.last();
    bool after_name = is_word_character(last) || last == '>';
    if (last == ',' ||
        (is_word_character(last) && is_word_character(text.front())) ||
        (after_name &&
         (text == "*" || text == "&" || text == "&&" || text == "(")))
        out.append(" ");
    out.append(text.data(), text.size());
    return true;
}

bool SourceReader::written_type_before(Location id, DiagnosticText &out)
{
    TokenIndex first = id.token;
    uint32_t open = 0;
    while (first.index()) {
        TokenIndex before = first - 1;
        /* (a template-parameter's ends at the < or , before it) */
        bool opens = tokens.spells(before, "(") || tokens.spells(before, "<");
        if (tokens.spells(before, ">>"))
            open += 2;
        else if (tokens.spells(before, ")") || tokens.spells(before, ">"))
            open++;
        else if (open)
            open -= static_cast<uint32_t>(opens);
        else if (opens || tokens.spells(before, ",") ||
                 tokens.spells(before, ";") || tokens.spells(before, "{") ||
                 tokens.spells(before, "}") || tokens.spells(before, ":") ||
                 tokens.spells(before, "]"))
            break;
        first = before;
    }
    for (TokenIndex t = first; t < id.token; t++)
        if (!append_type_token(tokens, t, out))
            return false;
    char last = out.last();
    return first < id.token && (is_word_character(last) || last == '>');
}

bool SourceReader::written_type_from(Location first, DiagnosticText &out,
                                     bool braced)
{
    TokenIndex t = first.token;
    /* (a named cast begins with its keyword) */
    if (tokens.spells(t, "static_cast"))
        return false;
    /* (::new) */
    if (tokens.spells(t, "::") && tokens.spells(t + 1, "new"))
        t++;
    bool allocated = tokens.spells(t, "new");
    if (allocated)
        t++;
    /* (a new-placement) */
    if (allocated && tokens.spells(t, "("))
        t = list_end(Location(t + 1)).token + 1;
    int angles = 0;
    for (;; t++) {
        if (!angles &&
            (tokens.spells(t, "(") || tokens.spells(t, "{") ||
             (allocated && (tokens.spells(t, ";") || tokens.spells(t, ",") ||
                            tokens.spells(t, ")") || tokens.spells(t, "}")))))
            return !out.empty() && !(braced && tokens.spells(t, "("));
        if (tokens.spells(t, "<"))
            angles++;
        else if (tokens.spells(t, ">"))
            angles--;
        else if (tokens.spells(t, ">>"))
            angles -= 2;
        else if (tokens.spells(t, ";") || tokens.spells(t, "}"))
            return false;
        /* (no T(...) after all; the end of the file is spelled as nothing) */
        if (angles < 0 || !append_type_token(tokens, t, out))
            return false;
    }
}

bool SourceReader::written_arguments(Location name, DiagnosticText &out) const
{
    TokenIndex t = name.token + 1;
    if (!tokens.spells(t, "<"))
        return false;
    int angles = 0;
    for (;; t++) {
        if (tokens.spells(t, "<"))
            angles++;
        else if (tokens.spells(t, ">"))
            angles--;
        else if (tokens.spells(t, ">>"))
            angles -= 2;
        else if (tokens.spells(t, ";") || tokens.spells(t, "{") ||
                 tokens.spells(t, "("))
            return false;
        /* (`>>` that ends an enclosing list too is no list's own end) */
        if (angles < 0 || !append_type_token(tokens, t, out))
            return false;
        if (!angles)
            return true;
    }
}

/* (spaced as clang prints an expression: around a binary operator, after a
   comma) */
Location SourceReader::written_requirement(Location first,
                                           DiagnosticText &out) const
{
    TokenIndex t = first.token;
    bool compound = tokens.spells(t, "{");
    if (compound)
        t++;
    uint32_t open = 0;
    uint32_t angles = 0;
    bool operand = false;
    for (; open || !tokens.spells(t, ";"); t++) {
        OwnedBuffer spelling;
        size_t length = tokens.spelling(t, spelling.get());
        std::string_view text(spelling->p, length);
        if (text.empty() || (compound && !open && text == "}"))
            break;
        if (text == "(" || text == "[" || text == "{")
            open++;
        if (text == ")" || text == "]" || text == "}")
            open--;
        bool closes = angles && (text == ">" || text == ">>");
        bool opens = text == "<" && operand && opens_arguments(t);
        if (closes)
            angles -= static_cast<uint32_t>(text.size());
        angles += static_cast<uint32_t>(opens);
        bool word = is_word_character(text.front());
        bool begins = word || text.front() == '"' || text.front() == '\'';
        bool ends =
            begins || text == ")" || text == "]" || text == "}" || closes;
        bool joins = ends || text == "(" || text == "[" || text == "{" ||
                     text == "," || text == "." || text == "->" ||
                     text == "::" || text == "++" || text == "--" || opens;
        if (!joins && operand) {
            out.append(" ");
            out.append(text.data(), text.size());
            if (!angles)
                out.append(" ");
            operand = false;
            continue;
        }
        if (word && !out.empty() && is_word_character(out.last()))
            out.append(" ");
        out.append(text.data(), text.size());
        if (text == ",")
            out.append(" ");
        if (text != "++" && text != "--")
            operand = ends;
    }
    if (compound)
        t++;
    return Location(t);
}

/* [temp.names]/3: the < at `t`, after a name, begins a
   template-argument-list: a > ends it in the same expression */
bool SourceReader::opens_arguments(TokenIndex t) const
{
    if (!tokens.identifier(t - 1))
        return false;
    uint32_t angles = 0;
    uint32_t open = 0;
    for (; open || !tokens.spells(t, ";"); t++) {
        if (tokens.spells(t, "(") || tokens.spells(t, "{"))
            open++;
        else if (!open && (tokens.spells(t, ")") || tokens.spells(t, "}")))
            return false;
        else if (tokens.spells(t, ")") || tokens.spells(t, "}"))
            open--;
        else if (!open && tokens.spells(t, "<"))
            angles++;
        else if (!open && tokens.spells(t, ">"))
            angles--;
        else if (!open && tokens.spells(t, ">>"))
            angles -= std::min(angles, 2U);
        if (!angles)
            return true;
    }
    return false;
}

bool SourceReader::spells(SyntaxElement identifier, const char *text)
{
    return tokens.spells(identifier.token(), text);
}

bool SourceReader::nullable_class(SyntaxRef written, SyntaxElement name)
{
    if (!name)
        return false;
    TokenIndex end = location(name).token;
    for (TokenIndex at = written.first_token() + 1; at < end; at++)
        if (tokens.spells(at, "_Nullable"))
            return true;
    return false;
}

LiteralKind SourceReader::literal_kind(SyntaxElement literal)
{
    return tokens[literal.token()].literal;
}

bool SourceReader::is_embedded(SyntaxElement clause) const
{
    return clause.is_token() && tokens[clause.token()].is_embedded();
}

Type SourceReader::integer_literal_type(SyntaxElement literal)
{
    return Type::fundamental(tokens[literal.token()].type());
}

bool SourceReader::integer_literal_known(SyntaxElement literal)
{
    return tokens[literal.token()].value_known;
}

uint64_t SourceReader::integer_literal_value(SyntaxElement literal)
{
    return tokens.files.value_of(tokens[literal.token()]).value;
}

/* [lex.icon]/1, /2 */
common::BigInteger
SourceReader::integer_literal_number(SyntaxElement literal) const
{
    OwnedBuffer text;
    (void)spelling(literal, text.get());
    std::string_view digits(text.data(), text.size());
    unsigned base = 10;
    if (digits.starts_with("0x") || digits.starts_with("0X"))
        base = 16;
    else if (digits.starts_with("0b") || digits.starts_with("0B"))
        base = 2;
    else if (digits.starts_with("0"))
        base = 8;
    if (base == 16 || base == 2)
        digits.remove_prefix(2);
    return common::BigInteger::of_digits(digits, base);
}

FundamentalType SourceReader::string_literal_type(SyntaxElement literal) const
{
    return tokens[literal.token()].type();
}

StringUnits SourceReader::string_literal_units(SyntaxElement literal) const
{
    const LiteralValue &value = tokens.files.value_of(tokens[literal.token()]);
    return {.first = value.string_offset, .count = value.string_length};
}

StringUnits SourceReader::synthesized_units(const char *text, size_t length)
{
    return {.first = tokens.files.add_code_units(text, length),
            .count = static_cast<uint32_t>(length)};
}

void SourceReader::characters(StringUnits units, common::Buffer *out) const
{
    for (uint32_t i = 0; i < units.count; i++) {
        char c = static_cast<char>(code_unit(units, i));
        common::buffer_append(out, &c, 1);
    }
}

void SourceReader::write_units(StringUnits units, uint32_t count, uint32_t size,
                               uint8_t *bytes) const
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t unit = code_unit(units, i);
        memcpy(bytes + size_t{i} * size, &unit, size);
    }
}

uint32_t SourceReader::code_unit(StringUnits units, uint32_t i) const
{
    return tokens.files.phase7().string_code_units()[units.first + i];
}

Optional<Name> SourceReader::string_name(SyntaxElement literal)
{
    if (!literal || !literal.is_token() ||
        literal_kind(literal) != LiteralKind::StringLiteral ||
        string_literal_type(literal) != FundamentalType::Char)
        return none_value;
    StringUnits units = string_literal_units(literal);
    std::array<char, 1024> text{};
    size_t length = 0;
    for (uint32_t i = 0; i < units.count; i++) {
        uint32_t unit = code_unit(units, i);
        /* (the terminating null character, if the units have it) */
        if (unit == 0 && i + 1 == units.count)
            break;
        if (unit == 0 || length + 32 > text.size())
            return none_value;
        text[length++] = static_cast<char>(unit);
    }
    return Name(tokens.files.identifiers.intern(text.data(), length) + 1);
}

Optional<ConstantValue>
SourceReader::floating_literal_value(SyntaxElement literal)
{
    const Token &token = tokens[literal.token()];
    if (!token.value_known)
        return none_value;
    const LiteralValue &value = tokens.files.value_of(token);
    switch (token.type()) {
    case FundamentalType::Float16:
        return ConstantValue::of(half_kept(
            static_cast<uint16_t>(value.floating_bits_low), token.type()));
    /* (a float literal's bits are a float's 32: kept as the double of the
       same value) */
    case FundamentalType::Float:
        return ConstantValue::of(common::kept_of_float(
            static_cast<uint32_t>(value.floating_bits_low)));
    case FundamentalType::Double:
        return ConstantValue::of(value.floating_bits_low);
    case FundamentalType::LongDouble:
    case FundamentalType::Float128:
        /* (one a double holds, else the binary128 value rounded to the
           type's format by the lexer) */
        if (value.long_double_in_double)
            return ConstantValue::of_bits(common::softfloat_of_double(
                std::bit_cast<double>(value.long_double_bits)));
        return ConstantValue{.low = value.wide_bits_low,
                             .high = value.wide_bits_high};
    default:
        return none_value;
    }
}

/* [basic.fundamental]/1, /2: the standard integer types' widths are
   the target's, at least those of Table 11; char and its signed and
   unsigned types and char8_t have 8 bits ([basic.fundamental]/7, /9),
   char16_t and char32_t those of uint_least16_t and uint_least32_t, and
   wchar_t's is the target's (/8); bool has one value bit (/10:
   [impl.clang] its width).  (A switch on the target's data: no table
   to load, nothing allocated; called for each conversion decided.) */
unsigned SourceReader::width(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    if (is_bit_int(type))
        return bit_int_width(type);
    switch (type) {
    case FundamentalType::Bool:
        return 1;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return 8;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Char16T:
        return 16;
    case FundamentalType::Char32T:
        return 32;
    case FundamentalType::WcharT:
        return target.wchar_t_width;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return target.int_width;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return target.long_width;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return target.long_long_width;
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return 128;
    default:
        return 0;
    }
}

Optional<ObjectLayout>
SourceReader::fundamental_layout(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    /* [ext:clang_bit_int]: the next power of two of bytes; wider than 64
       bits, 16 bytes, aligned as clang aligns them on the target; than 128,
       whole words */
    if (is_big_integer(type))
        return ObjectLayout{.size = (bit_int_width(type) + 63) / 64 * 8,
                            .alignment = 8};
    if (is_bit_int(type)) {
        uint32_t size = std::bit_ceil((bit_int_width(type) + 7) / 8);
        uint32_t alignment = size;
        if (size == 16 && (is_x86_64() || is_wasm()))
            alignment = 8;
        return ObjectLayout{.size = size, .alignment = alignment};
    }
    uint32_t bytes = 0;
    switch (type) {
    case FundamentalType::Bool:
        bytes = 1;
        break;
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
    case FundamentalType::Fp16:
        bytes = 2;
        break;
    case FundamentalType::Float:
        bytes = 4;
        break;
    case FundamentalType::Double:
        bytes = 8;
        break;
    /* [basic.fundamental]/12: binary64 where long double is double
       (Windows, Apple's arm64), else binary128 or x87's 80 bits, kept in
       16 bytes */
    case FundamentalType::LongDouble:
        bytes = 16;
        if (target.long_double_fraction_bits == 52)
            bytes = 8;
        break;
    case FundamentalType::Float128:
        bytes = 16;
        break;
    case FundamentalType::StdNullptrT:
        return pointer_layout();
    /* (of its local alone: nothing can ask for it) */
    case FundamentalType::Externref:
        bytes = 8;
        break;
    /* [impl.clang]: 24 bytes (psABI 3.5.7) and 32 (AAPCS64 B.3) */
    case FundamentalType::BuiltinVaListTag:
        return ObjectLayout{.size = 24, .alignment = 8};
    case FundamentalType::BuiltinVaList:
        return ObjectLayout{.size = 32, .alignment = 8};
    default:
        bytes = width(type) / 8;
        break;
    }
    if (!bytes)
        return none_value;
    uint32_t alignment = bytes;
    if (type == FundamentalType::LongDouble && target.long_double_alignment)
        alignment = target.long_double_alignment;
    return ObjectLayout{.size = bytes, .alignment = alignment};
}

unsigned SourceReader::long_double_fraction_bits() const
{
    return tokens.files.behavior.long_double_fraction_bits;
}

bool SourceReader::has_float128() const
{
    return tokens.files.behavior.has_float128();
}

bool SourceReader::vector_alignment_uncapped() const
{
    return tokens.files.behavior.vector_alignment_uncapped;
}

uint32_t SourceReader::bit_int_maximum() const
{
    return tokens.files.behavior.bit_precise_maximum_width;
}

bool SourceReader::is_wasm() const
{
    return tokens.files.behavior.wasm;
}

bool SourceReader::has_tail_calls() const
{
    return !is_wasm() || tokens.files.behavior.wasm_tail_calls;
}

bool SourceReader::is_arm64() const
{
    return !is_x86_64() && !is_wasm();
}

bool SourceReader::is_x86_64() const
{
    return tokens.files.behavior.x86_64;
}

/* (of the targets, the one whose long is narrower than a pointer) */
frontend::FormatTarget SourceReader::format_target() const
{
    const auto &behavior = tokens.files.behavior;
    return frontend::format_target(behavior.target, true,
                                   !behavior.plain_char_is_signed);
}

bool SourceReader::is_windows() const
{
    return tokens.files.behavior.long_width <
           tokens.files.behavior.pointer_width;
}

bool SourceReader::is_imported(Declaration declared) const
{
    if (!is_windows())
        return false;
    if (declared.asks(SymbolRequest::Imported))
        return true;
    /* (a template's specializations are, but for an explicit one) */
    Optional<Specialization> made;
    Explicitly explicitly = Explicitly::No;
    if (auto f = declared.as_function()) {
        made = f->specialization();
        explicitly = f->explicitly();
    } else if (auto v = declared.as_variable()) {
        made = v->specialization();
        explicitly = v->explicitly();
    }
    if (!made || explicitly == Explicitly::Specialized)
        return false;
    auto pattern = made->of().pattern();
    return pattern && pattern->asks(SymbolRequest::Imported);
}

bool SourceReader::exceptions() const
{
    return tokens.files.behavior.exceptions;
}

bool SourceReader::rtti() const
{
    return tokens.files.behavior.rtti;
}

bool SourceReader::builtin_memcpy() const
{
    return tokens.files.behavior.builtin_memcpy;
}

bool SourceReader::builtin_alloca() const
{
    return tokens.files.behavior.builtin_alloca;
}

VaListForm SourceReader::va_list_form() const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    if (target.va_list_is_pointer || target.microsoft_abi)
        return VaListForm::CharPointer;
    if (target.va_list_is_array)
        return VaListForm::TagArray;
    return VaListForm::Struct;
}

bool SourceReader::has_narrow_pointers() const
{
    return is_windows() && is_x86_64();
}

bool SourceReader::microsoft_layout() const
{
    return tokens.files.behavior.microsoft_abi;
}

uint8_t SourceReader::strict_flexible_arrays() const
{
    return tokens.files.behavior.strict_flexible_arrays;
}

bool SourceReader::microsoft_bit_fields() const
{
    return tokens.files.behavior.microsoft_bit_fields;
}

bool SourceReader::apple_layout() const
{
    return tokens.files.behavior.apple_layout;
}

bool SourceReader::microsoft_extensions() const
{
    return tokens.files.behavior.microsoft_extensions;
}

bool SourceReader::unnamed_bit_fields_align() const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    return !target.x86_64 && !target.va_list_is_pointer;
}

ObjectLayout SourceReader::pointer_layout() const
{
    uint32_t bytes = tokens.files.behavior.pointer_width / 8u;
    return {.size = bytes, .alignment = bytes};
}

Optional<cc::OsLogLayout> SourceReader::os_log_layout(Expression format,
                                                      uint32_t arguments) const
{
    Expression literal = format.without_conversions();
    if (literal.kind() != ExpressionKind::StringLiteral)
        return none_value;
    auto characters = literal.type().as_array();
    if (!characters || characters->element().unqualified() !=
                           Type::fundamental(FundamentalType::Char))
        return none_value;
    StringUnits units = literal.string_units();
    OwnedArray<char> text;
    /* (to its first null character, as clang reads a format) */
    bool ended = false;
    for (uint32_t i = 0; i < units.count; i++) {
        auto unit = static_cast<char>(code_unit(units, i));
        ended = ended || !unit;
        if (!ended)
            text.append(unit);
    }
    return cc::os_log_layout({text.data(), text.size()}, arguments);
}

/* [basic.fundamental]/1: the signed integer types; /7: whether char is
   signed is the implementation's; /8: wchar_t's underlying type */
Optional<uint64_t> SourceReader::nan_payload(Expression argument) const
{
    Expression text = argument.without_conversions();
    if (text.kind() != ExpressionKind::StringLiteral)
        return none_value;
    StringUnits units = text.string_units();
    uint64_t base = 10;
    uint64_t value = 0;
    uint32_t digits = 0;
    uint32_t i = 0;
    if (units.count != 0 && code_unit(units, 0) == '0') {
        base = 8;
        digits = 1;
        i = 1;
        if (units.count > 1 && (code_unit(units, 1) | 0x20) == 'x') {
            base = 16;
            digits = 0;
            i = 2;
        }
    }
    for (; i < units.count; i++, digits++) {
        const auto digit = static_cast<uint32_t>(
            common::hex_digit_value(static_cast<int>(code_unit(units, i))));
        if (digit >= base)
            return none_value;
        value = value * base + digit;
    }
    if (units.count != 0 && digits == 0)
        return none_value;
    return value;
}

FundamentalType SourceReader::size_type() const
{
    if (is_windows())
        return FundamentalType::UnsignedLongLongInt;
    return FundamentalType::UnsignedLongInt;
}

/* (Apple's is unsigned long long, though its long has 64 bits) */
FundamentalType SourceReader::uint64_type() const
{
    if (tokens.files.behavior.va_list_is_pointer)
        return FundamentalType::UnsignedLongLongInt;
    return size_type();
}

FundamentalType SourceReader::difference_type() const
{
    if (is_windows())
        return FundamentalType::LongLongInt;
    return FundamentalType::LongInt;
}

bool SourceReader::is_signed(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    if (is_bit_int(type))
        return !bit_int_is_unsigned(type);
    switch (type) {
    case FundamentalType::Char:
        return target.plain_char_is_signed;
    case FundamentalType::WcharT:
        return target.wchar_t_is_signed;
    case FundamentalType::SignedChar:
    case FundamentalType::ShortInt:
    case FundamentalType::Int:
    case FundamentalType::LongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::Int128:
        return true;
    default:
        return false;
    }
}

bool SourceReader::represents_all(FundamentalType to, FundamentalType from,
                                  unsigned from_width) const
{
    if (from == FundamentalType::Bool)
        return true;
    if (to == FundamentalType::Bool)
        return !is_signed(from) && from_width == 1;
    if (is_signed(from) == is_signed(to))
        return width(to) >= from_width;
    return !is_signed(from) && width(to) > from_width;
}

CheckedSpan<const Name> SourceReader::preferred_names()
{
    if (!preferred_found) {
        preferred_found = true;
        for (auto i = TokenIndex(0); !tokens.at_end(i); i++) {
            if (!tokens.identifier(i) ||
                (!tokens.spells(i, "preferred_name") &&
                 !tokens.spells(i, "__preferred_name__")))
                continue;
            /* the last identifier of N or ns::N, before ")" */
            Optional<TokenIndex> named;
            TokenIndex k = i;
            for (k++; !tokens.at_end(k) && !tokens.spells(k, ")"); k++)
                if (tokens.identifier(k))
                    named = k;
            if (named)
                preferred.append(name(SyntaxElement::from_token(*named)));
        }
    }
    return {preferred.begin(), preferred.size()};
}

} // namespace cplusplus::sema

} // extern "C++"
