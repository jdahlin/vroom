/*
 * keyword.cpp: [lex.key] Keywords.
 *
 *     keyword:
 *         any identifier listed in Table 5
 *         import-keyword
 *         module-keyword
 *         export-keyword
 *
 * [lex.key]/1: "The identifiers shown in Table 5 are reserved for use as
 * keywords (that is, they are unconditionally treated as keywords in phase
 * 7) except in an attribute-token."  [lex.key]/2: the alternative
 * representations of Table 6 "are reserved and shall not be used otherwise".
 *
 * Table 5 differs by edition (char8_t, concept, consteval, ... are C++20's),
 * and clang adds its extensions' keywords (__attribute__, __is_same, ...).
 * keyword.h is clang's table, with the conditions under which each
 * spelling is a keyword; keyword_status() is clang's reading of them
 * (IdentifierTable.cpp, getKeywordStatus).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {
#include "keyword.h"

namespace cplusplus
{

namespace
{

static constexpr int keyword_count =
    static_cast<int>(keyword_descriptions.size());

/* the table's entry of a keyword's id */
constexpr const KeywordDescription &description_of(int keyword)
{
    return keyword_descriptions[static_cast<size_t>(keyword)];
}

/* the keywords by spelling; an index is the keyword's ID */
constexpr common::FixedHashIndex<1024> make_keyword_index()
{
    common::FixedHashIndex<1024> index;
    for (int i = 0; i < keyword_count; i++) {
        std::string_view spelling = description_of(i).spelling;
        index.insert(common::hash_spelling(spelling.data(), spelling.size()),
                     static_cast<uint32_t>(i));
    }
    return index;
}

static constexpr auto keyword_index = make_keyword_index();

/* the entry of the keyword table spelled so (-1: none) */
int keyword_spelled(const char *spelling, size_t length)
{
    uint32_t at = keyword_index.find(
        common::hash_spelling(spelling, length), [&](uint32_t i) {
            return keyword_descriptions[i].spelling ==
                   std::string_view(spelling, length);
        });
    if (at == common::no_index)
        return -1;
    return static_cast<int>(at);
}

/* clang's KeywordStatus, in its order: the strongest condition wins */
enum class KeywordStatus { Unknown, Disabled, Future, Extension, Enabled };

KeywordStatus flag_status(const ImplementationDefinedBehavior &b,
                          KeywordFlag flag)
{
    switch (flag) {
    case KeywordFlag::Keycxx:
    case KeywordFlag::OperatorName:
    case KeywordFlag::Boolsupport:
    case KeywordFlag::Wcharsupport:
        return KeywordStatus::Enabled;
    case KeywordFlag::Keycxx11:
        if (b.has(LanguageFeature::Cplusplus11Keywords))
            return KeywordStatus::Enabled;
        return KeywordStatus::Future;
    case KeywordFlag::Keycxx20:
        if (b.has(LanguageFeature::Cplusplus20Keywords))
            return KeywordStatus::Enabled;
        return KeywordStatus::Future;
    case KeywordFlag::Keycoroutines:
        if (b.has(LanguageFeature::Cplusplus20Keywords))
            return KeywordStatus::Enabled;
        return KeywordStatus::Unknown;
    case KeywordFlag::Keygnu:
        if (b.gnu_extensions)
            return KeywordStatus::Extension;
        return KeywordStatus::Unknown;
    case KeywordFlag::Keyms:
        if (b.microsoft_extensions)
            return KeywordStatus::Extension;
        return KeywordStatus::Unknown;
    case KeywordFlag::Keymscompat:
        if (b.microsoft_compatibility)
            return KeywordStatus::Enabled;
        return KeywordStatus::Unknown;
    case KeywordFlag::Char8support:
        if (b.char8_t_keyword)
            return KeywordStatus::Enabled;
        if (b.has(LanguageFeature::Char8TType))
            return KeywordStatus::Unknown;
        return KeywordStatus::Future;
    default:
        /* KEYC99, KEYC23, KEYNOCXX (C only), KEYMODULES (clang makes import
           and module identifiers and handles them in phase 4), HALFSUPPORT
           (OpenCL), KEYNOMS18 (only disables) and the other languages' */
        return KeywordStatus::Unknown;
    }
}

KeywordStatus keyword_status_of(const ImplementationDefinedBehavior &b,
                                Flags<KeywordFlag> flags)
{
    if (flags == KeywordFlag::Keyall)
        return KeywordStatus::Enabled;
    KeywordStatus status = KeywordStatus::Unknown;
    for (Flags<KeywordFlag> f = flags; f; f -= f.lowest()) {
        KeywordStatus s = flag_status(b, f.lowest());
        common::keep_max(status, s);
    }
    if (flags.has(KeywordFlag::Keyall))
        status = KeywordStatus::Enabled;
    if (status == KeywordStatus::Unknown)
        return KeywordStatus::Disabled;
    return status;
}

} // namespace

int lookup_keyword(const ImplementationDefinedBehavior &behavior,
                         const char *spelling, size_t length)
{
    int index = keyword_spelled(spelling, length);
    if (index < 0)
        return -1;
    const KeywordDescription &keyword = description_of(index);
    /* [ext:clang_no_operator_names]: -fno-operator-names
       makes and, or, ... identifiers */
    if (keyword.flags.has(KeywordFlag::OperatorName) &&
        !behavior.operator_names)
        return -1;
    KeywordStatus status = keyword_status_of(behavior, keyword.flags);
    if (status == KeywordStatus::Enabled || status == KeywordStatus::Extension)
        return index;
    /* [ext:microsoft_declspec] clang's DeclSpecKeyword (-fms-extensions
       or -fdeclspec): __declspec has no flag in TokenKinds.def */
    if (!keyword.flags &&
        (behavior.microsoft_extensions || behavior.declspec_keyword) &&
        !strcmp(keyword.clang_name, "kw___declspec"))
        return index;
    return -1;
}

/* the entry of the keyword table spelled so, whatever the edition and
   extensions (the parser's table of what each entry is: parser::parser) */
int keyword_of_spelling(const char *spelling)
{
    return keyword_spelled(spelling, strlen(spelling));
}

const char *keyword_clang_name(int keyword)
{
    return description_of(keyword).clang_name;
}

int keyword_table_size()
{
    return keyword_count;
}

bool keyword_is_alternative_representation(int keyword,
                                                 PreprocessingOpOrPunc *op)
{
    if (!description_of(keyword).flags.has(KeywordFlag::OperatorName))
        return false;
    for (int i = 0; i < static_cast<int>(PreprocessingOpOrPunc::Count); i++)
        if (!strcmp(preprocessing_op_or_punc_clang_name(
                        static_cast<PreprocessingOpOrPunc>(i)),
                    description_of(keyword).clang_name)) {
            *op = preprocessing_op_or_punc_primary(
                static_cast<PreprocessingOpOrPunc>(i));
            return true;
        }
    return false;
}

} // namespace cplusplus

} // extern "C++"
