/*
 * sema/enum.h: enumerations in semantic analysis ([dcl.enum]): the typed
 * indexes of an enumeration and of an enumerator, and Enum, one enumeration.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

using EnumIndex = EntityIndexOf<entity::Kind::enumeration>;
using EnumeratorIndex = EntityIndexOf<entity::Kind::enumerator>;

namespace sema
{

/*
 * [dcl.enum]: one enumeration, as the analysis sees it: a handle of the
 * context and the EnumIndex (small, passed by value; records store the
 * EnumIndex).  It answers what enumeration code asks of the enumeration, its
 * EnumProperties (kept in semantic_analysis::enum_records) and the entity's
 * own facts, and does its enum-specifier steps, so enumeration code reads no
 * entity_table.  semantic_analysis::as_enumeration makes one.
 */
class Enum
{
  public:
    Enum() = default;
    Enum(semantic_analysis &context, EnumIndex enumeration)
        : analysis(&context), id(enumeration)
    {
    }
    EnumIndex index() const
    {
        return id;
    }
    friend bool operator==(Enum a, Enum b)
    {
        return a.id == b.id;
    }
    /* what its declarations determine so far */
    const EnumProperties &properties() const;
    bool scoped() const
    {
        return properties().scoped;
    }
    bool complete() const
    {
        return properties().complete();
    }
    /* [dcl.enum]/6: incomplete as the program has it (in its own
       enumerator-list, or declared by no enum-specifier yet), not because
       analysis gave up in its definition */
    bool known_incomplete() const
    {
        return !properties().complete() && !properties().abandoned;
    }
    /* none while it is incomplete */
    fundamental_type underlying() const
    {
        return properties().underlying;
    }
    /* the entity's own facts (inline below semantic_analysis) */
    bool defined() const;
    qualified_type type() const;
    Access access() const;
    /* its own scope, for a name looked up in it: where enumeration code
       meets the rest of the analysis */
    entity_index as_scope() const
    {
        return id.index();
    }
    /* [dcl.enum]/8: whether n is a value of it: in the smallest bit-field
       that holds every enumerator value ([expr.static.cast]/10); every value
       of one whose underlying type is fixed or that is not defined */
    bool holds(__int128 n) const;
    /* the enum-head (enum-key, enum-base): [dcl.enum]/6, a fixed underlying
       type makes it complete (fixed is none for another) */
    void declare(bool scoped, bool is_fixed, fundamental_type fixed) const;
    /* [dcl.enum]/5, /7: the closing brace: it is defined, its underlying
       type chosen where it is not fixed (clang's: the first that holds the
       bits of the largest and the most negative enumerator value, false if
       none does, which leaves long long or unsigned long long; packed,
       [ext:gnu_attributes]: from char up) and each of the enumerators takes
       its value in it and its type */
    bool define(unsigned positive_bits, unsigned negative_bits, bool packed,
                const owned_array<EnumeratorIndex> &enumerators) const;
    /* [dcl.enum]/5: after the closing brace each enumerator has the type of
       its enumeration, however far the definition got */
    void
    type_enumerators(const owned_array<EnumeratorIndex> &enumerators) const;
    /* another declaration of it */
    void redeclare() const;
    /* [dcl.enum]/2: declares the enumerator at (a token) with its value
       (unknown after a refused initializer) and binds its name; added is
       it, the enumerators declared so far being the caller's */
    analysis_result add_enumerator(SyntaxRef n, token_index at,
                                   fundamental_type value_type, __int128 value,
                                   bool value_unknown,
                                   EnumeratorIndex &added) const;
    /* [enum.udecl]/2: its enumerators' names brought into scope */
    analysis_result introduce_enumerators(SyntaxRef n,
                                          entity_index scope) const;
    /* a definition analysis gave up in leaves it incomplete */
    void abandon() const;

  private:
    /* the records are one of the properties' kept whole: a new one replaces
       it, one published is never changed */
    void publish(const EnumProperties &replacement) const;
    semantic_analysis *analysis{};
    EnumIndex id;
};

/* a name's declaration in a scope: the enumeration it is, or another entity
   (other), and the variable, function or enumerator that hides it */
struct PriorDeclaration {
    optional<Enum> enumeration;
    bool other = false;
    entity_index hider{}, other_entity{};
};

inline const EnumProperties &Enum::properties() const
{
    return analysis
        ->enum_records[analysis->entity_table[id.index()].details().properties -
                       1];
}
inline bool Enum::defined() const
{
    return analysis->entity_table[id.index()].defined;
}
inline qualified_type Enum::type() const
{
    return analysis->entity_table[id.index()].type;
}
inline Access Enum::access() const
{
    return analysis->entity_table[id.index()].access;
}
} // namespace sema

} // namespace cplusplus

#endif
