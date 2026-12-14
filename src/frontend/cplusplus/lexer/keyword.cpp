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
 * keyword.inc is clang's table, with the conditions under which each
 * spelling is a keyword; keyword_status() is clang's reading of them
 * (IdentifierTable.cpp, getKeywordStatus).
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "../cplusplus-internal.h"
#include "common/span.h"

namespace cplusplus
{

namespace
{

enum class KeywordFlag : uint32_t {
    Keyall = 1u << 0,
    Keyc99 = 1u << 1,
    Keyc23 = 1u << 2,
    Keycxx = 1u << 3,
    Keycxx11 = 1u << 4,
    Keycxx20 = 1u << 5,
    Keygnu = 1u << 6,
    Keyms = 1u << 7,
    Keymscompat = 1u << 8,
    Keynocxx = 1u << 9,
    Keynoms18 = 1u << 10,
    Keycoroutines = 1u << 11,
    Keymodules = 1u << 12,
    Boolsupport = 1u << 13,
    Wcharsupport = 1u << 14,
    Char8support = 1u << 15,
    Halfsupport = 1u << 16,
    /* [lex.key]/2, Table 6: an alternative representation of an operator */
    OperatorName = 1u << 17,
    /* OpenCL, HLSL, CUDA, AltiVec, Objective-C, ...: never C++ here */
    Other = 1u << 18,
};

} // namespace

template <> inline constexpr bool is_flag_enum<KeywordFlag> = true;

namespace
{

struct KeywordDescription {
    const char *spelling;
    const char *clang_name;
    Flags<KeywordFlag> flags;
    uint16_t length;
};

constexpr KeywordDescription keyword_descriptions[] = {
#define KEYWORD(spelling, clang_name, flags)                                   \
    {spelling, clang_name, flags, sizeof(spelling) - 1},
#include "keyword.inc"
#undef KEYWORD
};

constexpr int keyword_count =
    sizeof keyword_descriptions / sizeof *keyword_descriptions;

/* Build the table from keyword.inc so its indices remain the keyword IDs. */
constexpr uint32_t keyword_hash(const char *spelling, size_t length)
{
    uint32_t h = 2166136261u;
    for (auto entry : common::vspan(spelling, length))
        h = (h ^ static_cast<unsigned char>(entry)) * 16777619u;
    return h;
}

constexpr size_t keyword_slot_count = 1024;
struct KeywordIndex {
    std::array<uint16_t, keyword_slot_count> slots;
};

constexpr KeywordIndex make_keyword_index()
{
    KeywordIndex index{};
    for (int i = 0; i < keyword_count; i++) {
        const KeywordDescription &keyword = keyword_descriptions[i];
        size_t slot = keyword_hash(keyword.spelling, keyword.length) &
                      (keyword_slot_count - 1);
        while (index.slots[slot])
            slot = (slot + 1) & (keyword_slot_count - 1);
        index.slots[slot] = static_cast<uint16_t>(i + 1);
    }
    return index;
}

static_assert(keyword_count < keyword_slot_count);
constexpr KeywordIndex keyword_slots = make_keyword_index();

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

VPRIV int lookup_keyword(const ImplementationDefinedBehavior &behavior,
                         const char *spelling, size_t length)
{
    size_t slot = keyword_hash(spelling, length) & (keyword_slot_count - 1);
    for (;;) {
        uint16_t entry = keyword_slots.slots[slot];
        if (!entry)
            return -1;
        int index = entry - 1;
        const KeywordDescription &keyword = keyword_descriptions[index];
        if (keyword.length == length &&
            !memcmp(keyword.spelling, spelling, length)) {
            /* [ext:clang_no_operator_names]: -fno-operator-names
               makes and, or, ... identifiers */
            if (keyword.flags.has(KeywordFlag::OperatorName) &&
                !behavior.operator_names)
                return -1;
            KeywordStatus status = keyword_status_of(behavior, keyword.flags);
            if (status == KeywordStatus::Enabled ||
                status == KeywordStatus::Extension)
                return index;
            /* [ext:microsoft_declspec] clang's DeclSpecKeyword (-fms-extensions
               or -fdeclspec): __declspec has no flag in TokenKinds.def */
            if (!keyword.flags &&
                (behavior.microsoft_extensions || behavior.declspec_keyword) &&
                !strcmp(keyword.clang_name, "kw___declspec"))
                return index;
            return -1;
        }
        slot = (slot + 1) & (keyword_slot_count - 1);
    }
}

/* the entry of the keyword table spelled so, whatever the edition and
   extensions (the parser's table of what each entry is: parser::parser) */
VPRIV int keyword_of_spelling(const char *spelling)
{
    size_t length = strlen(spelling);
    size_t slot = keyword_hash(spelling, length) & (keyword_slot_count - 1);
    for (;;) {
        uint16_t entry = keyword_slots.slots[slot];
        if (!entry)
            return -1;
        int index = entry - 1;
        if (keyword_descriptions[index].length == length &&
            !memcmp(keyword_descriptions[index].spelling, spelling, length))
            return index;
        slot = (slot + 1) & (keyword_slot_count - 1);
    }
}

VPRIV const char *keyword_clang_name(int keyword)
{
    return keyword_descriptions[keyword].clang_name;
}

VPRIV int keyword_table_size()
{
    return keyword_count;
}

VPRIV bool keyword_is_alternative_representation(int keyword,
                                                 PreprocessingOpOrPunc *op)
{
    if (!keyword_descriptions[keyword].flags.has(KeywordFlag::OperatorName))
        return false;
    for (int i = 0; i < static_cast<int>(PreprocessingOpOrPunc::Count); i++)
        if (!strcmp(preprocessing_op_or_punc_clang_name(
                        static_cast<PreprocessingOpOrPunc>(i)),
                    keyword_descriptions[keyword].clang_name)) {
            *op = preprocessing_op_or_punc_primary(
                static_cast<PreprocessingOpOrPunc>(i));
            return true;
        }
    return false;
}

} // namespace cplusplus
