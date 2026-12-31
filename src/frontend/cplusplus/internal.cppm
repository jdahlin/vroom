/*
 * cplusplus-internal.h: what the files of the C++ front end share.
 *
 * Each file compiles alone; a helper one file defines for another is (extern).
 */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <errno.h>
#include <limits.h>
#include <limits>
#include <setjmp.h>
#include <source_location>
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

module cplusplus:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "frontend/lex/character-names.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/parse.h"
#include "common/print.h"
#include "frontend/cplusplus/syntax.h"
#include "frontend/cplusplus/flags.h"
#include "frontend/cplusplus/extensions.h"
#include "common/fail.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "common/complex-arithmetic.h"
#include "common/constant-arithmetic.h"
#include "frontend/wasm-builtins.h"
#include "common/int128.h"
#include "frontend/cplusplus/hash-table.h"
#include "port/clock.h"
#include "port/performance-counters.h"
#include "frontend/cplusplus/c/os-log.h"
#include "common/bytes.h"
#include "common/utf8.h"
#include "common/buffer.h"
#include "frontend/itanium/writer.h"
#include "frontend/cplusplus/prefix-fact.h"
#include "frontend/sema-builtins.h"
#include "frontend/cplusplus/standard-iterator.h"
#include "common/hash.h"
#include "frontend/assembly-constraint.h"
#include "frontend/cplusplus/module-imports.h"
#include "port/fd.h"
#include "common/format.h"
#include "frontend/cplusplus/compile.h"
#include "common/span.h"
#include "port/reserve.h"
#include "frontend/cplusplus/module-file.h"
#include "frontend/pp/cxx.h"
#include "arch/x64/x86-builtins.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/sema-x86-builtins.h"
#include "common/keep-extremum.h"
#include "frontend/cplusplus/c-headers.h"
#include "common/hash-table.h"
#include "frontend/pp/pp.h"
#include "port/memory.h"
#include "port/path.h"
#include "port/file.h"
#include "common/softfloat.h"
#include "frontend/vector-layout.h"
#include "frontend/atomic-builtins.h"
#include "frontend/builtin-arguments.h"
#include "frontend/builtin-bodies.h"
#include "frontend/builtin-fold.h"
#include "port/intern.h"
#include "port/stack-guard.h"
#include "arch/wasm/vector-operators.h"
#include "frontend/lex/lex.h"
#include "common/digest.h"
#include "frontend/cplusplus/c/cpu-supports.h"

namespace cplusplus
{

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

lex::LiteralDialect literal_dialect(const ImplementationDefinedBehavior &b);
bool is_valid_ud_suffix(const ImplementationDefinedBehavior &b,
                              const char *s, size_t n);

/* ---- [lex.ccon], [lex.string] ----------------------------------------- */

uint32_t largest_code_unit(const ImplementationDefinedBehavior &b,
                                 EncodingPrefix prefix);

/* ---- [lex.charset] ----------------------------------------------------- */

struct CodePointRange {
    uint32_t first, last;
};

bool code_point_in(const CodePointRange *ranges, size_t count,
                         uint32_t code_point);
/* (physical source files are UTF-8, [lex.phases]/1.1: common::utf8_decode) */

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

/* the length of the universal-character-name at s[i] of n characters, and its
   code point; 0: none, or of no character */
size_t universal_character_name(const char *s, size_t n, size_t i,
                                      uint32_t *c);
size_t format_code_point(uint32_t code_point, char out[12]);
/* clang's extension: white space other than [lex.charset]/1's (U+00A0 ...) */
bool is_unicode_white_space(uint32_t code_point);
/* [ext:gnu_asm_labels] the general register a local register variable's
   asm label names (ext/gnu/register-names.cpp): its number, or one of
   these */
inline constexpr int gnu_register_unknown = -1;
inline constexpr int gnu_register_other = -2;
inline constexpr int gnu_register_foreign = -3;
int gnu_register_variable_number(bool x64, const char *name,
                                       size_t length);

/* ---- [lex.operators] --------------------------------------------------- */

const char *preprocessing_op_or_punc_clang_name(PreprocessingOpOrPunc op);

/* ---- [lex.key] --------------------------------------------------------- */

/* the keyword table index of a spelling in this edition and mode, or -1 */
int lookup_keyword(const ImplementationDefinedBehavior &behavior,
                         const char *spelling, size_t length);
const char *keyword_clang_name(int keyword);
/* the keyword table: its size, and an entry's spelling */
int keyword_table_size();
int keyword_of_spelling(const char *spelling);
/* [lex.key]/2: and, or, ...: the operator they stand for */
bool keyword_is_alternative_representation(int keyword,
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
bool spelled_as(const SourceFiles &files, const PreprocessingToken &t,
                      const char *word);
/* a spelling's identifier, the hash the table keys on */
uint32_t hash_spelling(const char *s, size_t n);

/* [cpp.cond]/6: __has_cpp_attribute's value of an attribute-token (0: none) */
int64_t cpp_attribute_value(const ImplementationDefinedBehavior &b,
                                  const char *scope, size_t scope_length,
                                  const char *name, size_t name_length);
/* [ext.clang]: clang's __has_feature (extension false) and __has_extension */
bool has_feature(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length, bool extension);
/* ... whether clang has the GNU attribute, also where __has_attribute's
   answer is no because vcc lacks it on the target */
bool gnu_attribute_known_to_clang(const ImplementationDefinedBehavior &b,
                                        const char *name, size_t length);
int64_t has_gnu_attribute(const ImplementationDefinedBehavior &b,
                                const char *name, size_t length);
int64_t clang_cpp_attribute_value(const ImplementationDefinedBehavior &b,
                                        const char *operand, size_t length,
                                        bool c_attribute);
int64_t clang_declspec_attribute_value(
    const ImplementationDefinedBehavior &b, const char *name, size_t length);
int64_t has_builtin(const ImplementationDefinedBehavior &b,
                          const char *name, size_t length);
/* whether clang has a builtin (function, type trait or keyword) of this
   name, by clang's own __has_builtin answers (this front end's not
   counted) */
bool clang_has_builtin(const ImplementationDefinedBehavior &b,
                             const char *name, size_t length);

/* ---- parse ------------------------------------------------------------- */

/* whether the attribute of this spelling (with or without its __) has a
   meaning, and whether that is more than the standard syntax's rules give
   (ext/gnu/attribute-rules.cpp) */
bool gnu_attribute_has_rule(const char *name, size_t length);
bool gnu_attribute_rule_has_effect(const char *name, size_t length);
/* [ext.gnu] the attribute-specifier-seq at n is GCC's __attribute__ alone */
bool only_gnu_attributes(const SyntaxTree &tree, NodeIndex n);
/* ... has one of GCC's */
bool has_gnu_attribute(const SyntaxTree &tree, NodeIndex n);

/* [dcl.type.simple]: the simple-type-specifiers that are one keyword */
bool is_simple_type_keyword(StandardKeyword k);

/* what is between the '(' just consumed and its ')' outside other
   brackets: how many ';' (an init-statement ends with one), and whether a
   ':' that is no conditional-expression's follows the last of them (a
   range-based for statement's, [stmt.iter]) */
struct ParenthesizedParts {
    unsigned semicolons = 0;
    bool range_colon = false;
};
ParenthesizedParts scan_parenthesized(Parser &p);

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
   either of its spellings ([lex.digraph]): a token's op_or_punc is the
   primary's already (Lexer::convert_from_into) */
inline bool is_operator(const Token &t, PreprocessingOpOrPunc op)
{
    return t.kind == TokenKind::OperatorOrPunctuator && t.op_or_punc == op;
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

/* [expr.ass]: assignment-operator, one of = *= /= %= += -= >>= <<= &= ^= |= */
inline bool is_assignment_operator(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (t.op_or_punc) {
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

} // extern "C++"
