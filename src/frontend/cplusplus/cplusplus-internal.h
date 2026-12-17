/*
 * cplusplus-internal.h: what the files of the C++ front end share.
 *
 * Each file compiles alone; a helper one file defines for another is VPRIV (extern).
 */
#ifndef VCC_CPLUSPLUS_INTERNAL_H
#define VCC_CPLUSPLUS_INTERNAL_H

#include <stdlib.h>
#include <string.h>
#include <type_traits>
#include <utility>

#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/parse.h"

#define VPRIV

namespace cplusplus
{

/*
 * [lex.phases]/1.1-1.2 as one step: a character of a logical source line and
 * the number of physical source file characters it was made of: more than one
 * for a trigraph, or when splices come before it.
 */
struct Lexer::TranslationCharacter {
    unsigned char character;
    uint32_t extent;
};

/* phases 1 and 2 at a position that holds a backslash or a '?', or past the
   end (lexer/translation-phases.cpp) */
VPRIV Lexer::TranslationCharacter translate(const Lexer &l, uint32_t at,
                                            bool issue);

/* OPTIMIZATION: inline, as the lexer reads every character through these */
inline Lexer::TranslationCharacter Lexer::peek(uint32_t at) const
{
    unsigned char c = file.physical_characters[at];
    if (c != '\\' && c != '?' && at < file.size)
        return {.character = c, .extent = 1};
    return translate(*this, at, false);
}

inline Lexer::TranslationCharacter Lexer::read(uint32_t at)
{
    unsigned char c = file.physical_characters[at];
    if (c != '\\' && c != '?' && at < file.size)
        return {.character = c, .extent = 1};
    return translate(*this, at, diagnostics.suppressed == 0);
}

/* RAII: the lexer looks ahead without issuing diagnostics */
struct DiagnosticsSuppressed {
    DiagnosticConsumer &consumer;
    explicit DiagnosticsSuppressed(DiagnosticConsumer &c) : consumer(c)
    {
        consumer.suppressed++;
    }
    ~DiagnosticsSuppressed()
    {
        consumer.suppressed--;
    }
};

/* RAII: diagnostics_suppressed when on is true */
struct DiagnosticsSuppressedIf {
    DiagnosticConsumer &consumer;
    bool on;
    DiagnosticsSuppressedIf(DiagnosticConsumer &c, bool quiet)
        : consumer(c), on(quiet)
    {
        if (on)
            consumer.suppressed++;
    }
    ~DiagnosticsSuppressedIf()
    {
        if (on)
            consumer.suppressed--;
    }
};

/* ---- [lex.ppnumber] --------------------------------------------------- */

/* a pp-number read by the grammars of [lex.icon] and [lex.fcon] */
struct Lexer::PpNumberAnalysis {
    const char *spelling = "";
    size_t length = 0;
    /* [lex.icon]/1 Table 7: the base N of the digits (10 for a decimal
       floating-point-literal, 16 for a hexadecimal one) */
    unsigned base = 10;
    /* the digits without the prefix: [digits_begin, suffix_begin) */
    size_t digits_begin = 0, suffix_begin = 0;
    bool period = false, exponent = false, floating = false;
    /* integer-suffix and floating-point-suffix, and clang's extensions */
    bool unsigned_suffix = false, long_suffix = false, long_long_suffix = false;
    bool size_suffix = false, float_suffix = false, float16_suffix = false;
    bool quad_suffix = false; /* [ext:gnu_float128] q or Q: __float128 */
    bool imaginary = false, bit_precise_suffix = false;
    uint8_t microsoft_integer_bits = 0;
    /* [lex.ext]: the suffix is a ud-suffix */
    bool ud_suffix = false;
    bool error = false;
};

VPRIV bool is_valid_ud_suffix(const ImplementationDefinedBehavior &b,
                              const char *s, size_t n);

/* ---- [lex.ccon], [lex.string] ----------------------------------------- */

/* the meaning of one c-char or s-char: a code unit (an escape-sequence) or a
   code point the encoding turns into code units */
struct Lexer::CChar {
    uint32_t value = 0;
    bool is_code_point = false;
    /* bytes that are not UTF-8: value is the byte */
    bool invalid_encoding = false;
    bool error = false;
};

VPRIV uint32_t largest_code_unit(const ImplementationDefinedBehavior &b,
                                 EncodingPrefix prefix);

/* ---- [lex.charset] ----------------------------------------------------- */

struct CodePointRange {
    uint32_t first, last;
};

VPRIV bool code_point_in(const CodePointRange *ranges, size_t count,
                         uint32_t code_point);
/* UTF-8, the encoding this implementation reads physical source files in
   ([lex.phases]/1.1): the length of the sequence at bytes (0: not UTF-8) */
VPRIV uint32_t decode_utf8(const unsigned char *bytes, uint32_t available,
                           uint32_t *code_point);

/* ---- [lex.name] -------------------------------------------------------- */

constexpr bool is_nondigit(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
constexpr bool is_digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}
constexpr bool is_hexadecimal_digit(unsigned char c)
{
    return is_digit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f');
}
/* [lex.charset]/1: space, horizontal tab, vertical tab, form feed, new-line */
constexpr bool is_white_space_character(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\n' ||
           c == '\r';
}

VPRIV uint32_t code_point_of_unicode_name(const char *name, size_t n);
VPRIV size_t format_code_point(uint32_t code_point, char out[12]);
/* clang's extension: white space other than [lex.charset]/1's (U+00A0 ...) */
VPRIV bool is_unicode_white_space(uint32_t code_point);
/* [ext:gnu_asm_labels] the general register a local register variable's
   asm label names (sema/ext/gnu/asm-statement.cpp): its number, or one of
   these */
constexpr int gnu_register_unknown = -1;
constexpr int gnu_register_other = -2;
constexpr int gnu_register_foreign = -3;
VPRIV int gnu_register_variable_number(bool x64, const char *name,
                                       size_t length);

/* ---- [lex.operators] --------------------------------------------------- */

VPRIV const char *preprocessing_op_or_punc_clang_name(PreprocessingOpOrPunc op);

/* ---- [lex.key] --------------------------------------------------------- */

/* the keyword table index of a spelling in this edition and mode, or -1 */
VPRIV int lookup_keyword(const ImplementationDefinedBehavior &behavior,
                         const char *spelling, size_t length);
VPRIV const char *keyword_clang_name(int keyword);
/* the keyword table: its size, and an entry's spelling */
VPRIV int keyword_table_size();
VPRIV int keyword_of_spelling(const char *spelling);
/* [lex.key]/2: and, or, ...: the operator they stand for */
VPRIV bool keyword_is_alternative_representation(int keyword,
                                                 PreprocessingOpOrPunc *op);

/* ---- [cpp] ------------------------------------------------------------ */

inline bool is_operator(const PreprocessingToken &t, PreprocessingOpOrPunc op)
{
    return t.kind == PreprocessingTokenKind::PreprocessingOpOrPunc &&
           preprocessing_op_or_punc_primary(t.op_or_punc) == op;
}
inline bool is_identifier(const PreprocessingToken &t)
{
    return t.kind == PreprocessingTokenKind::Identifier;
}
/* the end of a directive's line, as preprocessor::directive_token gives it */
inline bool is_end(const PreprocessingToken &t)
{
    return t.kind == PreprocessingTokenKind::EndOfFile;
}
/* where tokens[i] is, or `otherwise` when there are not that many */
inline SourceLocation location_of(const PreprocessingToken *tokens,
                                  size_t count, size_t i,
                                  SourceLocation otherwise)
{
    if (i < count)
        return tokens[i].location;
    return otherwise;
}
inline bool is_string_literal(const PreprocessingToken &t)
{
    return t.kind == PreprocessingTokenKind::StringLiteral ||
           t.kind == PreprocessingTokenKind::UserDefinedStringLiteral;
}

/* whether a token is the identifier word */
VPRIV bool spelled_as(const SourceFiles &files, const PreprocessingToken &t,
                      const char *word);
VPRIV DirectiveKind find_directive(const ImplementationDefinedBehavior &b,
                                   const char *spelling, size_t n);

/* a spelling's identifier, the hash the table keys on */
VPRIV uint32_t hash_spelling(const char *s, size_t n);

/* [cpp.cond]/6: __has_cpp_attribute's value of an attribute-token (0: none) */
VPRIV int64_t cpp_attribute_value(const ImplementationDefinedBehavior &b,
                                  const char *scope, size_t scope_length,
                                  const char *name, size_t name_length);
/* a string literal of s's characters, " and \ escaped */
VPRIV void string_literal_of(const char *s, common::Buffer *out);
/* [ext.clang]: clang's __has_feature (extension false) and __has_extension */
VPRIV bool has_feature(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length, bool extension);
VPRIV int64_t has_gnu_attribute(const ImplementationDefinedBehavior &b,
                                const char *name, size_t length);
VPRIV int64_t clang_cpp_attribute_value(const ImplementationDefinedBehavior &b,
                                        const char *operand, size_t length,
                                        bool c_attribute);
VPRIV int64_t clang_declspec_attribute_value(
    const ImplementationDefinedBehavior &b, const char *name, size_t length);
VPRIV bool has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length);
/* whether clang has a builtin (function, type trait or keyword) of this
   name, by clang's own __has_builtin answers (this front end's not
   counted) */
VPRIV bool clang_has_builtin(const ImplementationDefinedBehavior &b,
                             const char *name, size_t length);

/* ---- parse ------------------------------------------------------------- */

/* [ext.gnu] the attribute-specifier-seq at n is GCC's __attribute__ alone */
/* ... of a GNU or clang attribute (ext/gnu/attribute.cpp; the name with or
   without its __ before and after) */
VPRIV AttributeRule gnu_attribute_rule_named(const char *name, size_t length);

/* a GNU attribute name the standard syntax's rules take as having no
   effect (declaration/attribute-specifier.cpp) */
VPRIV bool gnu_attribute_without_effect(const char *name);
VPRIV bool gnu_attribute_has_rule(const char *name, size_t length);
VPRIV bool gnu_attribute_rule_has_effect(const char *name, size_t length);
VPRIV bool only_gnu_attributes(const SyntaxTree &tree, NodeIndex n);
/* ... has one of GCC's */
VPRIV bool has_gnu_attribute(const SyntaxTree &tree, NodeIndex n);

/* [dcl.type.simple]: the simple-type-specifiers that are one keyword */
VPRIV bool is_simple_type_keyword(StandardKeyword k);

/* tokens [first, end) of a statement that did not parse use grammar a
   later step of doc/PLAN-cxx-parse.md writes (simple-declaration.cpp) */
VPRIV bool statement_uses_later_grammar(Parser &p, TokenIndex first,
                                        TokenIndex end);

/* what is between the '(' just consumed and its ')' outside other
   brackets: how many ';' (an init-statement ends with one), and whether a
   ':' that is no conditional-expression's follows the last of them (a
   range-based for statement's, [stmt.iter]) */
struct ParenthesizedParts {
    unsigned semicolons = 0;
    bool range_colon = false;
};
VPRIV ParenthesizedParts scan_parenthesized(Parser &p);

/* RAII: a declarative region of kind in declared_names for as long as the
   object lives; the region that was current is current again after it */
struct DeclarativeRegion {
    DeclaredNames &names;
    ScopeIndex enclosing;
    DeclarativeRegion(DeclaredNames &names, ScopeKind kind)
        : names(names), enclosing(names.current())
    {
        names.enter(kind);
    }
    ~DeclarativeRegion()
    {
        names.reenter(enclosing);
    }
    DeclarativeRegion(const DeclarativeRegion &) = delete;
    DeclarativeRegion &operator=(const DeclarativeRegion &) = delete;
};

/* RAII: a complete-class context ([class.mem]/6) for as long as the object
   lives: the class's members declared after it are found */
struct CompleteClassContext {
    DeclaredNames &names;
    explicit CompleteClassContext(DeclaredNames &names) : names(names)
    {
        names.complete_contexts++;
    }
    ~CompleteClassContext()
    {
        names.complete_contexts--;
    }
    CompleteClassContext(const CompleteClassContext &) = delete;
    CompleteClassContext &operator=(const CompleteClassContext &) = delete;
};

/* RAII: a variable (of the parser or the analysis) set to value for as
   long as the object lives, its earlier value restored after, by every
   path out of the block (llvm::SaveAndRestore).  The value converts to the
   variable's type (T is deduced from the variable alone), and a guard
   discarded as a statement, restored at once, is an error under -Werror */
template <typename T> class ScopedValue
{
  public:
    [[nodiscard]] ScopedValue(T &variable, std::type_identity_t<T> value)
        : variable(variable), was(variable)
    {
        variable = value;
    }
    /* only keeps the earlier value: the block sets the variable itself */
    [[nodiscard]] explicit ScopedValue(T &variable)
        : variable(variable), was(variable)
    {
    }
    ~ScopedValue()
    {
        variable = was;
    }
    ScopedValue(const ScopedValue &) = delete;
    ScopedValue &operator=(const ScopedValue &) = delete;

  private:
    T &variable;
    T was;
};
using FlagSet = ScopedValue<bool>;

/* call() with variable set to value, then restored: the expression form
   of scoped_value for one call */
template <typename T, typename F>
inline auto with_value(T &variable, std::type_identity_t<T> value, F &&call)
{
    ScopedValue<T> set(variable, value);
    return call();
}

/* [lex.operators]: whether a token is the operator or punctuator op, in
   either of its spellings ([lex.digraph]) */
inline bool is_operator(const Token &t, PreprocessingOpOrPunc op)
{
    return t.kind == TokenKind::OperatorOrPunctuator &&
           preprocessing_op_or_punc_primary(t.op_or_punc) == op;
}

/* [lex.operators]: the bracket that closes the one opening at t, ( [ or {;
   count if t opens none */
inline PreprocessingOpOrPunc closing_bracket(const Token &t)
{
    if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis))
        return PreprocessingOpOrPunc::RightParenthesis;
    if (is_operator(t, PreprocessingOpOrPunc::LeftBracket))
        return PreprocessingOpOrPunc::RightBracket;
    if (is_operator(t, PreprocessingOpOrPunc::LeftBrace))
        return PreprocessingOpOrPunc::RightBrace;
    return PreprocessingOpOrPunc::Count;
}

/* whether t closes a bracket: ) ] or } */
inline bool is_closing_bracket(const Token &t)
{
    return is_operator(t, PreprocessingOpOrPunc::RightParenthesis) ||
           is_operator(t, PreprocessingOpOrPunc::RightBracket) ||
           is_operator(t, PreprocessingOpOrPunc::RightBrace);
}

VPRIV bool is_comparison(PreprocessingOpOrPunc op);

/* [expr.ass]/6: the binary operator of a compound assignment op=, or
   count for = */
inline PreprocessingOpOrPunc
compound_assignment_operator(PreprocessingOpOrPunc o)
{
    switch (o) {
    case PreprocessingOpOrPunc::PlusEqual:
        return PreprocessingOpOrPunc::Plus;
    case PreprocessingOpOrPunc::MinusEqual:
        return PreprocessingOpOrPunc::Minus;
    case PreprocessingOpOrPunc::StarEqual:
        return PreprocessingOpOrPunc::Star;
    case PreprocessingOpOrPunc::SlashEqual:
        return PreprocessingOpOrPunc::Slash;
    case PreprocessingOpOrPunc::PercentEqual:
        return PreprocessingOpOrPunc::Percent;
    case PreprocessingOpOrPunc::LessLessEqual:
        return PreprocessingOpOrPunc::LessLess;
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return PreprocessingOpOrPunc::GreaterGreater;
    case PreprocessingOpOrPunc::AmpersandEqual:
        return PreprocessingOpOrPunc::Ampersand;
    case PreprocessingOpOrPunc::CaretEqual:
        return PreprocessingOpOrPunc::Caret;
    case PreprocessingOpOrPunc::BarEqual:
        return PreprocessingOpOrPunc::Bar;
    default:
        return PreprocessingOpOrPunc::Count;
    }
}

/* [expr.ass]: assignment-operator, one of = *= /= %= += -= >>= <<= &= ^= |= */
inline bool is_assignment_operator(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (preprocessing_op_or_punc_primary(t.op_or_punc)) {
    case PreprocessingOpOrPunc::Equal:
    case PreprocessingOpOrPunc::StarEqual:
    case PreprocessingOpOrPunc::SlashEqual:
    case PreprocessingOpOrPunc::PercentEqual:
    case PreprocessingOpOrPunc::PlusEqual:
    case PreprocessingOpOrPunc::MinusEqual:
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
    case PreprocessingOpOrPunc::LessLessEqual:
    case PreprocessingOpOrPunc::AmpersandEqual:
    case PreprocessingOpOrPunc::CaretEqual:
    case PreprocessingOpOrPunc::BarEqual:
        return true;
    default:
        return false;
    }
}

} // namespace cplusplus

#endif
