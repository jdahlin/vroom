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
#include <array>
#include "../cplusplus-internal.h"
#include "common/span.h"

namespace cplusplus
{

namespace
{

enum class KeywordFlag : uint32_t {
    keyall = 1u << 0,
    keyc99 = 1u << 1,
    keyc23 = 1u << 2,
    keycxx = 1u << 3,
    keycxx11 = 1u << 4,
    keycxx20 = 1u << 5,
    keygnu = 1u << 6,
    keyms = 1u << 7,
    keymscompat = 1u << 8,
    keynocxx = 1u << 9,
    keynoms18 = 1u << 10,
    keycoroutines = 1u << 11,
    keymodules = 1u << 12,
    boolsupport = 1u << 13,
    wcharsupport = 1u << 14,
    char8support = 1u << 15,
    halfsupport = 1u << 16,
    /* [lex.key]/2, Table 6: an alternative representation of an operator */
    operator_name = 1u << 17,
    /* OpenCL, HLSL, CUDA, AltiVec, Objective-C, ...: never C++ here */
    other = 1u << 18,
};

}

template <> inline constexpr bool is_flag_enum<KeywordFlag> = true;

namespace
{

struct keyword_description {
    const char *spelling;
    const char *clang_name;
    Flags<KeywordFlag> flags;
    uint16_t length;
};

constexpr keyword_description keyword_descriptions[] = {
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
struct keyword_index {
    std::array<uint16_t, keyword_slot_count> slots;
};

constexpr keyword_index make_keyword_index()
{
    keyword_index index{};
    for (int i = 0; i < keyword_count; i++) {
        const keyword_description &keyword = keyword_descriptions[i];
        size_t slot = keyword_hash(keyword.spelling, keyword.length) &
                      (keyword_slot_count - 1);
        while (index.slots[slot])
            slot = (slot + 1) & (keyword_slot_count - 1);
        index.slots[slot] = static_cast<uint16_t>(i + 1);
    }
    return index;
}

static_assert(keyword_count < keyword_slot_count);
constexpr keyword_index keyword_slots = make_keyword_index();

/* clang's KeywordStatus, in its order: the strongest condition wins */
enum class keyword_status { unknown, disabled, future, extension, enabled };

keyword_status flag_status(const implementation_defined_behavior &b,
                           KeywordFlag flag)
{
    switch (flag) {
    case KeywordFlag::keycxx:
    case KeywordFlag::operator_name:
    case KeywordFlag::boolsupport:
    case KeywordFlag::wcharsupport:
        return keyword_status::enabled;
    case KeywordFlag::keycxx11:
        if (b.has(language_feature::cplusplus_11_keywords))
            return keyword_status::enabled;
        return keyword_status::future;
    case KeywordFlag::keycxx20:
        if (b.has(language_feature::cplusplus_20_keywords))
            return keyword_status::enabled;
        return keyword_status::future;
    case KeywordFlag::keycoroutines:
        if (b.has(language_feature::cplusplus_20_keywords))
            return keyword_status::enabled;
        return keyword_status::unknown;
    case KeywordFlag::keygnu:
        if (b.gnu_extensions)
            return keyword_status::extension;
        return keyword_status::unknown;
    case KeywordFlag::keyms:
        if (b.microsoft_extensions)
            return keyword_status::extension;
        return keyword_status::unknown;
    case KeywordFlag::keymscompat:
        if (b.microsoft_compatibility)
            return keyword_status::enabled;
        return keyword_status::unknown;
    case KeywordFlag::char8support:
        if (b.char8_t_keyword)
            return keyword_status::enabled;
        if (b.has(language_feature::char8_t_type))
            return keyword_status::unknown;
        return keyword_status::future;
    default:
        /* KEYC99, KEYC23, KEYNOCXX (C only), KEYMODULES (clang makes import
           and module identifiers and handles them in phase 4), HALFSUPPORT
           (OpenCL), KEYNOMS18 (only disables) and the other languages' */
        return keyword_status::unknown;
    }
}

keyword_status keyword_status_of(const implementation_defined_behavior &b,
                                 Flags<KeywordFlag> flags)
{
    if (flags == KeywordFlag::keyall)
        return keyword_status::enabled;
    keyword_status status = keyword_status::unknown;
    for (Flags<KeywordFlag> f = flags; f; f -= f.lowest()) {
        keyword_status s = flag_status(b, f.lowest());
        if (s > status)
            status = s;
    }
    if (flags.has(KeywordFlag::keyall))
        status = keyword_status::enabled;
    if (status == keyword_status::unknown)
        return keyword_status::disabled;
    return status;
}

} // namespace

VPRIV int lookup_keyword(const implementation_defined_behavior &behavior,
                         const char *spelling, size_t length)
{
    size_t slot = keyword_hash(spelling, length) & (keyword_slot_count - 1);
    for (;;) {
        uint16_t entry = keyword_slots.slots[slot];
        if (!entry)
            return -1;
        int index = entry - 1;
        const keyword_description &keyword = keyword_descriptions[index];
        if (keyword.length == length &&
            !memcmp(keyword.spelling, spelling, length)) {
            /* [ext:clang_no_operator_names]: -fno-operator-names
               makes and, or, ... identifiers */
            if (keyword.flags.has(KeywordFlag::operator_name) &&
                !behavior.operator_names)
                return -1;
            keyword_status status = keyword_status_of(behavior, keyword.flags);
            if (status == keyword_status::enabled ||
                status == keyword_status::extension)
                return index;
            /* [ext:microsoft_declspec] clang's DeclSpecKeyword (-fms-extensions
               or -fdeclspec): __declspec has no flag in TokenKinds.def */
            if (!keyword.flags && behavior.microsoft_extensions &&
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
                                                 preprocessing_op_or_punc *op)
{
    if (!keyword_descriptions[keyword].flags.has(KeywordFlag::operator_name))
        return false;
    for (int i = 0; i < static_cast<int>(preprocessing_op_or_punc::count); i++)
        if (!strcmp(preprocessing_op_or_punc_clang_name(
                        static_cast<preprocessing_op_or_punc>(i)),
                    keyword_descriptions[keyword].clang_name)) {
            *op = preprocessing_op_or_punc_primary(
                static_cast<preprocessing_op_or_punc>(i));
            return true;
        }
    return false;
}

} // namespace cplusplus
