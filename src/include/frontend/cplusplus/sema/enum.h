/*
 * sema/enum.h: enumerations in semantic analysis ([dcl.enum]): Enum, one
 * enumeration.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H

#include "common/int128.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

/*
 * [dcl.enum]: one enumeration, as the analysis sees it: a handle of the
 * context and the entity (small, passed by value; records store the
 * EntityIndex).  It answers what enumeration code asks of the enumeration, its
 * EnumProperties (kept in semantic_analysis::enum_records) and the entity's
 * own facts, and does its enum-specifier steps, so enumeration code reads no
 * entity_table.  Only semantic_analysis::as_enumeration (a check of the
 * entity's kind) makes one, so a function taking an Enum checks nothing.
 */
class Enum
{
  public:
    Enum() = default;
    EntityIndex index() const
    {
        return id;
    }
    /* the entity's own handle */
    Declared declared() const;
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
        const EnumProperties &p = properties();
        return !p.complete() && !p.abandoned;
    }
    /* none while it is incomplete */
    FundamentalType underlying() const
    {
        return properties().underlying;
    }
    /* the entity's own facts (inline below semantic_analysis) */
    bool defined() const;
    QualifiedType type() const;
    Access access() const;
    /* [dcl.enum]/8: whether n is a value of it: in the smallest bit-field
       that holds every enumerator value ([expr.static.cast]/10); every value
       of one whose underlying type is fixed or that is not defined */
    bool holds(common::Int128 n) const;
    /* the enum-head (enum-key, enum-base): [dcl.enum]/6, a fixed underlying
       type makes it complete (fixed is none for another) */
    void declare(SemanticAnalysis &analysis, bool scoped, bool is_fixed,
                 FundamentalType fixed) const;
    /* [dcl.enum]/5, /7: the closing brace: it is defined, its underlying
       type chosen where it is not fixed (clang's: the first that holds the
       bits of the largest and the most negative enumerator value, false if
       none does, which leaves long long or unsigned long long; packed,
       [ext:gnu_attributes]: from char up) and each of the enumerators takes
       its value in it and its type */
    bool define(SemanticAnalysis &analysis, unsigned positive_bits,
                unsigned negative_bits, bool packed,
                const OwnedArray<Enumerator> &enumerators) const;
    /* [dcl.enum]/5: after the closing brace each enumerator has the type of
       its enumeration, however far the definition got */
    void type_enumerators(SemanticAnalysis &analysis,
                          const OwnedArray<Enumerator> &enumerators) const;
    /* another declaration of it */
    void redeclare(SemanticAnalysis &analysis) const;
    /* [dcl.enum]/2: declares the enumerator at (a token) with its value
       (unknown after a refused initializer) and binds its name; added is
       it, the enumerators declared so far being the caller's */
    AnalysisResult add_enumerator(SemanticAnalysis &analysis, SyntaxRef n,
                                  TokenIndex at, FundamentalType value_type,
                                  common::Int128 value, bool value_unknown,
                                  Enumerator &added) const;
    /* [enum.udecl]/2: its enumerators' names brought into scope */
    AnalysisResult introduce_enumerators(SemanticAnalysis &analysis,
                                         SyntaxRef n, sema::Scope scope) const;
    /* a definition analysis gave up in leaves it incomplete */
    void abandon(SemanticAnalysis &analysis) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    Enum(Indexed, EntityIndex enumeration) : id(enumeration)
    {
    }
    /* the records are one of the properties' kept whole: a new one replaces
       it, one published is never changed */
    void publish(SemanticAnalysis &analysis,
                 const EnumProperties &replacement) const;
    EntityIndex id;
};

/* a name's declaration in a scope: the enumeration it is, or another entity
   (other), and the variable, function or enumerator that hides it */
struct PriorDeclaration {
    Optional<Enum> enumeration;
    bool other = false;
    Optional<Declared> hider, other_entity;
};

inline const EnumProperties &Enum::properties() const
{
    const SemanticAnalysis &analysis = current_analysis();
    return analysis
        .enum_records[analysis.entity_table[id].details().properties - 1];
}
inline void Enum::publish(SemanticAnalysis &analysis,
                          const EnumProperties &replacement) const
{
    uint32_t next = analysis.enum_records.size() + 1;
    analysis.enum_records.append(replacement);
    analysis.entity_table.set(analysis.entity_table[id],
                              &EntityDetails::properties, next);
}
inline Declared Enum::declared() const
{
    return current_analysis().declared_of(id);
}
inline bool Enum::defined() const
{
    return declared().defined();
}
inline QualifiedType Enum::type() const
{
    return declared().type();
}
inline Access Enum::access() const
{
    return declared().access();
}
} // namespace cplusplus::sema

namespace cplusplus::sema
{

/* an enumeration being declared; sema::Enum answers for one */
class Enumeration : public Declared
{
  public:
    Enumeration() = default;
    /* [basic.scope]: the scope it introduces */
    Scope scope() const;
    friend bool operator==(Enumeration a, Enumeration b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};
inline Scope Enumeration::scope() const
{
    return current_analysis().scope_at(id);
}

class EnumerationDeclaration : public Declaring<Enumeration>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline sema::EnumerationDeclaration
SemanticAnalysis::new_enumeration(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumeration, name, scope)};
}

} // namespace cplusplus

#endif
