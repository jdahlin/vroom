/*
 * simple-type-keywords.h: a decl-specifier-seq's simple-type-specifier keywords,
 * [dcl.type.simple].
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [dcl.type.simple]/3: the simple-type-specifier keywords of a
   decl-specifier-seq as a multiset ("freely intermixed ... in any order":
   only how often each keyword appears matters) */
class SimpleTypeKeywords
{
  public:
    /* false: a keyword no row of Table 14 has */
    bool add(StandardKeyword keyword);
    /* the spelling of short, signed or unsigned there already ("": not) */
    const char *repeated(StandardKeyword keyword) const;
    /* [ext:gnu_int128] __int128 (a row's keyword), [ext:clang_float16]
       _Float16 and __bf16 (each a type alone); false: another */
    bool add(ExtensionKeyword keyword);
    /* [ext:gnu_complex]: _Complex is among them, type() the type of its
       parts */
    bool is_complex() const
    {
        return complexes != 0;
    }
    /* [ext:clang_bit_int]: none, or signed or unsigned alone, as beside a
       _BitInt */
    /* no keyword at all */
    bool none() const
    {
        return key == 0 && alone_count == 0 && complexes == 0;
    }
    bool signedness_only() const;
    /* Table 14: the type of the row the keywords are, if one is */
    Optional<FundamentalType> type() const;

  private:
    /* each keyword's count in a 2-bit field (long long: two) */
    uint32_t key = 0;
    /* the keywords that are a type alone, and how many were written */
    FundamentalType alone = FundamentalType::None;
    uint8_t alone_count = 0;
    uint8_t complexes = 0;
};

} // namespace cplusplus::sema2
