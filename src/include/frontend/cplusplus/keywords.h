/*
 * keywords.h: [lex.key]/1 Table 5: the keywords, the ones the standard
 * reserves, as the parser names them.  A keyword of the lexer's table that is
 * not one of these (clang's and GNU's __attribute__, _Atomic, ...) is an
 * extension's.  The alternative representations of Table 6 (and, or, ...) are
 * operators by the time the parser sees them ([lex.digraph]).
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace cplusplus
{

enum class StandardKeyword : uint8_t {
    None,
    Alignas,
    Alignof,
    Asm,
    Auto,
    Bool,
    Break,
    Case,
    Catch,
    Char,
    Char8T,
    Char16T,
    Char32T,
    Class,
    Concept,
    Const,
    Consteval,
    Constexpr,
    Constinit,
    ConstCast,
    Continue,
    CoAwait,
    CoReturn,
    CoYield,
    Decltype,
    Default,
    Delete,
    Do,
    Double,
    DynamicCast,
    Else,
    Enum,
    Explicit,
    Export,
    Extern,
    False,
    Float,
    For,
    Friend,
    Goto,
    If,
    Inline,
    Int,
    Long,
    Mutable,
    Namespace,
    New,
    Noexcept,
    Nullptr,
    Operator,
    Private,
    Protected,
    Public,
    Register,
    ReinterpretCast,
    Requires,
    Return,
    Short,
    Signed,
    Sizeof,
    Static,
    StaticAssert,
    StaticCast,
    Struct,
    Switch,
    Template,
    This,
    ThreadLocal,
    Throw,
    True,
    Try,
    Typedef,
    Typeid,
    Typename,
    Union,
    Unsigned,
    Using,
    Virtual,
    Void,
    Volatile,
    WcharT,
    While,
    /* a keyword of the lexer's table that the standard does not reserve:
       an extension's (__attribute__, _Atomic, __int128, ...) */
    Extension,
};

struct StandardKeywordDescription {
    StandardKeyword keyword;
    const char *spelling;
};

// clang-format off
inline constexpr auto standard_keywords = std::to_array<StandardKeywordDescription>({
    {.keyword = StandardKeyword::Alignas, .spelling = "alignas"},
    {.keyword = StandardKeyword::Alignof, .spelling = "alignof"},
    {.keyword = StandardKeyword::Asm, .spelling = "asm"},
    {.keyword = StandardKeyword::Auto, .spelling = "auto"},
    {.keyword = StandardKeyword::Bool, .spelling = "bool"},
    {.keyword = StandardKeyword::Break, .spelling = "break"},
    {.keyword = StandardKeyword::Case, .spelling = "case"},
    {.keyword = StandardKeyword::Catch, .spelling = "catch"},
    {.keyword = StandardKeyword::Char, .spelling = "char"},
    {.keyword = StandardKeyword::Char8T, .spelling = "char8_t"},
    {.keyword = StandardKeyword::Char16T, .spelling = "char16_t"},
    {.keyword = StandardKeyword::Char32T, .spelling = "char32_t"},
    {.keyword = StandardKeyword::Class, .spelling = "class"},
    {.keyword = StandardKeyword::Concept, .spelling = "concept"},
    {.keyword = StandardKeyword::Const, .spelling = "const"},
    {.keyword = StandardKeyword::Consteval, .spelling = "consteval"},
    {.keyword = StandardKeyword::Constexpr, .spelling = "constexpr"},
    {.keyword = StandardKeyword::Constinit, .spelling = "constinit"},
    {.keyword = StandardKeyword::ConstCast, .spelling = "const_cast"},
    {.keyword = StandardKeyword::Continue, .spelling = "continue"},
    {.keyword = StandardKeyword::CoAwait, .spelling = "co_await"},
    {.keyword = StandardKeyword::CoReturn, .spelling = "co_return"},
    {.keyword = StandardKeyword::CoYield, .spelling = "co_yield"},
    {.keyword = StandardKeyword::Decltype, .spelling = "decltype"},
    {.keyword = StandardKeyword::Default, .spelling = "default"},
    {.keyword = StandardKeyword::Delete, .spelling = "delete"},
    {.keyword = StandardKeyword::Do, .spelling = "do"},
    {.keyword = StandardKeyword::Double, .spelling = "double"},
    {.keyword = StandardKeyword::DynamicCast, .spelling = "dynamic_cast"},
    {.keyword = StandardKeyword::Else, .spelling = "else"},
    {.keyword = StandardKeyword::Enum, .spelling = "enum"},
    {.keyword = StandardKeyword::Explicit, .spelling = "explicit"},
    {.keyword = StandardKeyword::Export, .spelling = "export"},
    {.keyword = StandardKeyword::Extern, .spelling = "extern"},
    {.keyword = StandardKeyword::False, .spelling = "false"},
    {.keyword = StandardKeyword::Float, .spelling = "float"},
    {.keyword = StandardKeyword::For, .spelling = "for"},
    {.keyword = StandardKeyword::Friend, .spelling = "friend"},
    {.keyword = StandardKeyword::Goto, .spelling = "goto"},
    {.keyword = StandardKeyword::If, .spelling = "if"},
    {.keyword = StandardKeyword::Inline, .spelling = "inline"},
    {.keyword = StandardKeyword::Int, .spelling = "int"},
    {.keyword = StandardKeyword::Long, .spelling = "long"},
    {.keyword = StandardKeyword::Mutable, .spelling = "mutable"},
    {.keyword = StandardKeyword::Namespace, .spelling = "namespace"},
    {.keyword = StandardKeyword::New, .spelling = "new"},
    {.keyword = StandardKeyword::Noexcept, .spelling = "noexcept"},
    {.keyword = StandardKeyword::Nullptr, .spelling = "nullptr"},
    {.keyword = StandardKeyword::Operator, .spelling = "operator"},
    {.keyword = StandardKeyword::Private, .spelling = "private"},
    {.keyword = StandardKeyword::Protected, .spelling = "protected"},
    {.keyword = StandardKeyword::Public, .spelling = "public"},
    {.keyword = StandardKeyword::Register, .spelling = "register"},
    {.keyword = StandardKeyword::ReinterpretCast, .spelling = "reinterpret_cast"},
    {.keyword = StandardKeyword::Requires, .spelling = "requires"},
    {.keyword = StandardKeyword::Return, .spelling = "return"},
    {.keyword = StandardKeyword::Short, .spelling = "short"},
    {.keyword = StandardKeyword::Signed, .spelling = "signed"},
    {.keyword = StandardKeyword::Sizeof, .spelling = "sizeof"},
    {.keyword = StandardKeyword::Static, .spelling = "static"},
    {.keyword = StandardKeyword::StaticAssert, .spelling = "static_assert"},
    {.keyword = StandardKeyword::StaticCast, .spelling = "static_cast"},
    {.keyword = StandardKeyword::Struct, .spelling = "struct"},
    {.keyword = StandardKeyword::Switch, .spelling = "switch"},
    {.keyword = StandardKeyword::Template, .spelling = "template"},
    {.keyword = StandardKeyword::This, .spelling = "this"},
    {.keyword = StandardKeyword::ThreadLocal, .spelling = "thread_local"},
    {.keyword = StandardKeyword::Throw, .spelling = "throw"},
    {.keyword = StandardKeyword::True, .spelling = "true"},
    {.keyword = StandardKeyword::Try, .spelling = "try"},
    {.keyword = StandardKeyword::Typedef, .spelling = "typedef"},
    {.keyword = StandardKeyword::Typeid, .spelling = "typeid"},
    {.keyword = StandardKeyword::Typename, .spelling = "typename"},
    {.keyword = StandardKeyword::Union, .spelling = "union"},
    {.keyword = StandardKeyword::Unsigned, .spelling = "unsigned"},
    {.keyword = StandardKeyword::Using, .spelling = "using"},
    {.keyword = StandardKeyword::Virtual, .spelling = "virtual"},
    {.keyword = StandardKeyword::Void, .spelling = "void"},
    {.keyword = StandardKeyword::Volatile, .spelling = "volatile"},
    {.keyword = StandardKeyword::WcharT, .spelling = "wchar_t"},
    {.keyword = StandardKeyword::While, .spelling = "while"},
});
// clang-format on

/* whether the table has a row per keyword between None and Extension, in
   the enumeration's order */
consteval bool standard_keywords_follow_enumerators()
{
    size_t count = standard_keywords.size();
    if (count + 1 != static_cast<size_t>(StandardKeyword::Extension))
        return false;
    for (size_t i = 0; i < count; i++)
        if (static_cast<size_t>(standard_keywords[i].keyword) != i + 1)
            return false;
    return true;
}
static_assert(standard_keywords_follow_enumerators(),
              "standard_keywords has a row per StandardKeyword, in its order");

} // namespace cplusplus
