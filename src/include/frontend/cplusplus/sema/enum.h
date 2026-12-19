/*
 * sema/enum.h: enumerations in semantic analysis ([dcl.enum]): the handles of
 * an enumeration, its declaration and its definition.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUM_H

#include "common/int128.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

/*
 * [dcl.enum]/1: an enumeration.  It answers what the rules ask of one: what
 * its declarations determine so far (its EnumProperties, kept in
 * semantic_analysis::enum_records), its scopes and its enumerators.  What an
 * enum-specifier records is EnumerationDeclaration's, the enumerator-list's
 * state EnumerationDefinition's.
 */
class Enumeration : public Declared
{
  public:
    Enumeration() = default;
    friend bool operator==(Enumeration a, Enumeration b)
    {
        return a.id == b.id;
    }
    /* what its declarations determine so far */
    const EnumProperties &properties() const;
    EnumKind kind() const
    {
        return properties().kind;
    }
    bool scoped() const
    {
        return kind() == EnumKind::Scoped;
    }
    /* [dcl.enum]/5: its underlying type is fixed */
    bool fixed_underlying() const
    {
        return properties().fixed_underlying;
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
    /* [basic.scope.enum]: the scope it introduces */
    Scope scope() const;
    /* [dcl.enum]/11: the scope its enumerators' names are declared in: the
       one that encloses an unscoped enumeration, its own otherwise */
    Scope enumerator_home() const;
    /* [dcl.enum]/8: whether n is a value of it: in the smallest bit-field
       that holds every enumerator value ([expr.static.cast]/10); every value
       of one whose underlying type is fixed or that is not defined */
    bool holds(common::Int128 n) const;
    /* [dcl.enum]/4: whether it was declared directly in the class or
       namespace, or in an element of its inline namespace set: neither
       inherited nor introduced by a using-declaration, as found_in, the scope
       a lookup found its name bound in, shows */
    bool declared_directly_in(Scope class_or_namespace, Scope found_in) const
    {
        return found_in == enclosing() &&
               enclosing().in_inline_namespace_set_of(class_or_namespace);
    }
    /* its enumerators ([dcl.enum]/2), in the order they were declared */
    TableRun<const OwnedArray<Enumerator>, const Enumerator>
    enumerators() const;
    /* its enumerator-list begins ([dcl.enum]/2) */
    EnumerationDefinition begin_definition(SemanticAnalysis &analysis) const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class EnumerationDeclaration;
    friend class EnumerationDefinition;
};

/* what records an enumeration's declaration: made with a new enumeration, or
   of one an enum-specifier or opaque-enum-declaration declares again */
class EnumerationDeclaration : public Declaring<Enumeration>
{
  public:
    /* [basic.link]/4, /5: its name has the linkage of the scope it is in,
       or of the class being defined */
    void declare_linkage_in(Scope scope, Optional<Class> defining) const;
    /* declared at the current declaration: its name bound in scope, or,
       hiding the name hider (a variable, function or enumerator of that
       scope), hidden by it ([basic.scope.hiding]/2) */
    void declare_in(Scope scope, SyntaxRef node,
                    Optional<Declared> hider) const;
    /* the enum-head (enum-key, enum-base): [dcl.enum]/6, a fixed underlying
       type, if there is one, makes it complete */
    void declare_head(EnumKind kind, Optional<FundamentalType> fixed) const;
    /* another declaration of it, at the current declaration */
    void redeclare() const;
    /* a definition analysis gave up in leaves it incomplete */
    void abandon() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class EnumerationDefinition;
    using Declaring::Declaring;
    /* the records are one of the properties' kept whole: a new one replaces
       it, one published is never changed */
    void publish(const EnumProperties &replacement) const;
};

/* what an enumerator-definition gives its enumerator ([dcl.enum]/2, /5): the
   value, in the type before the closing brace, and whether it is known (not
   after an initializer analysis refused) */
struct EnumeratorValue {
    common::Int128 value = 0;
    FundamentalType type = FundamentalType::Int;
    bool unknown = false;
};

/*
 * The state of one enumerator-list while it is analysed ([dcl.enum]/2, /5,
 * /7): the previous enumerator's value and type, the bits the values need
 * and the enumerators declared so far.  Its steps are the rules in the order
 * the list runs them: an enumerator's value (next_value, converted_value,
 * unknown_value), its declaration (declare) and the closing brace (finish).
 * Whatever the list got to is the enumeration's enumerators ([dcl.enum]/2)
 * when the definition ends, finished or not.
 */
class EnumerationDefinition
{
  public:
    EnumerationDefinition(const EnumerationDefinition &) = delete;
    EnumerationDefinition &operator=(const EnumerationDefinition &) = delete;
    ~EnumerationDefinition();
    /* [dcl.enum]/5: the fixed underlying type, if there is one */
    Optional<FundamentalType> fixed_underlying() const
    {
        return fixed_type;
    }
    /* [dcl.enum]/2: the value of an enumerator-definition without an
       initializer: zero for the first, else the previous enumerator's plus
       one, in its type or, [dcl.enum]/5, one that holds it (the type of
       what a fixed underlying type holds: no other) */
    Analysed<EnumeratorValue> next_value(TokenIndex at);
    /* [dcl.enum]/5: an initializer's value, an integral constant expression
       of type given_type; with a fixed underlying type a converted constant
       expression of it */
    Analysed<EnumeratorValue> converted_value(TokenIndex initializer,
                                              common::Int128 given,
                                              FundamentalType given_type);
    /* an initializer analysis refused ([dcl.enum]/2): the enumerator has no
       known value, nor has one after it that has no initializer; the list
       goes on, but the enumeration is not complete */
    EnumeratorValue unknown_value();
    /* [dcl.enum]/2, /11: declares the enumerator at (a token) with its
       value, its name in the scope of [dcl.enum]/11 */
    AnalysisResult declare(SyntaxRef n, TokenIndex at,
                           const EnumeratorValue &value);
    /* [dcl.enum]/5, /7: the closing brace: the enumeration is defined, its
       underlying type chosen where it is not fixed (clang's: the first that
       holds the bits of the largest and the most negative enumerator value;
       packed, [ext:gnu_attributes]: from char up) and each of the
       enumerators takes its value in it and the type of its enumeration; an
       enumeration whose list had an unknown value stays incomplete, and the
       result is Unsupported */
    AnalysisResult finish(EnumPacking packing, TokenIndex name_at);

  private:
    friend class Enumeration;
    EnumerationDefinition(SemanticAnalysis &context, Enumeration begun);
    /* [basic.scope.declarative]/4, [basic.scope.hiding]/2: whether the name
       may be declared in the enumerators' scope; hidden is the class or
       enumeration name it will hide */
    AnalysisResult check_name(SyntaxRef n, TokenIndex at, uint32_t name,
                              Optional<Declared> &hidden) const;
    /* the enumerator with its value, type, access and names, all declared */
    Enumerator make_enumerator(uint32_t name, const EnumeratorValue &value,
                               Optional<Declared> hidden) const;
    /* [dcl.enum]/7: the underlying type of known from the bits, false when
       none holds them (the widest of the signedness is used) */
    bool choose_underlying(EnumProperties &known, EnumPacking packing) const;
    /* [dcl.enum]/5: each enumerator has the type of its enumeration */
    void type_enumerators() const;
    /* an enumerator's value in the underlying type once chosen */
    void wrap_value(Enumerator enumerator, FundamentalType into) const;
    /* the enumerators declared so far are the enumeration's */
    void record_enumerators(EnumProperties &known);

    SemanticAnalysis &analysis;
    Enumeration enumeration;
    EnumerationDeclaration declaration;
    OwnedArray<Enumerator> declared;
    /* what the previous enumerator was ([dcl.enum]/2, /5): before the first,
       -1 of type int; one after a refused initializer, with none of its
       own, has no known value either (unknown) */
    EnumeratorValue previous = {.value = -1};
    Optional<FundamentalType> fixed_type;
    bool gave_up = false;
    bool recorded = false;
    unsigned positive_bits = 0, negative_bits = 0;
};

inline Optional<Enumeration> Enumerator::enumeration() const
{
    return current_analysis().as_enumeration(type());
}
inline bool Enumerator::is_same_constant_as(Declared other) const
{
    if (other == *this)
        return true;
    const Optional<Enumerator> held =
        current_analysis().as_enumerator(other.index());
    const Optional<Enumeration> mine = enumeration();
    return held && mine && held->enumeration() &&
           held->enumeration().value() == mine.value();
}

inline Optional<Enumeration> Declared::as_enumeration() const
{
    return current_analysis().as_enumeration(id);
}

inline Optional<Enumerator> Declared::as_enumerator() const
{
    return current_analysis().as_enumerator(id);
}
inline Optional<Enumeration> Scope::as_enumeration() const
{
    if (is_global())
        return {};
    return declared().as_enumeration();
}

inline const EnumProperties &Enumeration::properties() const
{
    const SemanticAnalysis &analysis = current_analysis();
    return analysis
        .enum_records[analysis.entity_table[id].details().properties - 1];
}
inline Scope Enumeration::scope() const
{
    return current_analysis().scope_at(id);
}
inline Scope Enumeration::enumerator_home() const
{
    if (scoped())
        return scope();
    return enclosing();
}
inline TableRun<const OwnedArray<Enumerator>, const Enumerator>
Enumeration::enumerators() const
{
    const EnumProperties &known = properties();
    return current_analysis().enumerator_lists.run(known.first_enumerator,
                                                   known.enumerator_count);
}

inline void
EnumerationDeclaration::publish(const EnumProperties &replacement) const
{
    uint32_t next = writer->enum_records.size() + 1;
    writer->enum_records.append(replacement);
    writer->entity_table.set(record(), &EntityDetails::properties, next);
}
inline void EnumerationDeclaration::redeclare() const
{
    add_declaration(writer->current_declaration);
}
inline void
EnumerationDeclaration::declare_linkage_in(Scope scope,
                                           Optional<Class> defining) const
{
    if (scope.namespace_scope()) {
        declare_linkage(Entity::Linkage::External);
        if (scope.within_unnamed_namespace())
            declare_linkage(Entity::Linkage::Internal);
    } else if (defining) {
        declare_linkage(defining.value().linkage_of_name());
    }
}
inline void EnumerationDeclaration::declare_in(Scope scope, SyntaxRef node,
                                               Optional<Declared> hider) const
{
    add_declaration(node);
    if (hider && scope.bound_by_using(name()))
        /* the hider is a using-declaration's, shared with its own scope:
           the scope's binding keeps what it hides */
        writer->hide_type_by_using(scope, name(), *this);
    else if (hider)
        writer->declaration_of(hider.value()).declare_hidden_type(*this);
    else if (name())
        bind_in(scope);
}

} // namespace cplusplus::sema

namespace cplusplus
{

inline sema::EnumerationDeclaration
SemanticAnalysis::new_enumeration(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumeration, name, scope)};
}
inline sema::EnumerationDeclaration
SemanticAnalysis::declaring(sema::Enumeration enumeration)
{
    return {*this, enumeration.index()};
}

} // namespace cplusplus

#endif
