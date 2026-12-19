/*
 * sema/enum-properties.h: what an enumeration's declarations determine
 * (sema/enum.h's Enumeration reads it, its declaration and definition write
 * it; semantic_analysis keeps the records).
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_PROPERTIES_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_PROPERTIES_H

#include <type_traits>
#include "frontend/cplusplus/cplusplus.h"

namespace cplusplus
{

/* [dcl.enum]/2: the enum-key: "enum" declares an unscoped enumeration, "enum
   class" or "enum struct" a scoped one */
enum class EnumKind : uint8_t { Unscoped, Scoped };

/* [dcl.enum]/1: what declares an enumeration: an enum-specifier, or an
   opaque-enum-declaration (its enum-head and no enumerator-list, [dcl.enum]/3) */
enum class EnumDeclarationKind : uint8_t { Specifier, Opaque };

/* [ext:gnu_attributes] packed on an enumeration: its underlying type is the
   smallest that holds its values, from char up, not from int up */
enum class EnumPacking : uint8_t { Natural, Packed };

/*
 * [dcl.enum]: what an enumeration's declarations determine.  Its
 * enum-specifier (enum-specifier.cpp) works a record out and
 * sema::EnumerationDeclaration publishes it whole at two points: the enum-head
 * (enum-key, enum-base) and the closing brace; nothing else writes one, and
 * a published record is never changed (a copy of the entity, an
 * instantiation's, keeps it).  semantic_analysis::properties(e) reads it.
 */
struct EnumProperties {
    /* whether it is scoped ([dcl.enum]/2) and whether its underlying type
       is fixed ([dcl.enum]/5) */
    EnumKind kind = EnumKind::Unscoped;
    bool fixed_underlying = false;
    /* its underlying type once it is complete (none before: [dcl.enum]/6, a
       fixed one is complete after its enum-base) */
    FundamentalType underlying = FundamentalType::None;
    /* the type it promotes to ([conv.prom]/4: a fixed underlying type's
       promotion, else the first of int, unsigned int, ... holding its
       values), none while it is incomplete */
    FundamentalType promoted = FundamentalType::None;
    /* its underlying type not fixed: the bits of its values' range
       ([dcl.enum]/8): of the largest enumerator value and of the most
       negative one (0: none negative) */
    uint8_t positive_bits = 0, negative_bits = 0;
    /* a definition analysis gave up in: incomplete because its values are
       not known, not because the program left it so */
    bool abandoned = false;
    /* its enumerators ([dcl.enum]/2), in the order they were declared: a run
       of the analysis's enumerator_lists, empty until its enumerator-list is
       analysed */
    uint32_t first_enumerator = 0, enumerator_count = 0;

    /* [dcl.enum]/6: complete once its underlying type is known */
    bool complete() const
    {
        return underlying != FundamentalType::None;
    }
};

/* a record moves to an arena as it is: no owner, no destructor to run */
static_assert(std::is_trivially_destructible_v<EnumProperties> &&
                  std::is_trivially_copyable_v<EnumProperties>,
              "EnumProperties is a plain record");

} // namespace cplusplus

#endif
