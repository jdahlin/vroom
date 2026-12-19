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

class EnumeratorRange;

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
    Declared declared() const;
    /* the scope it is declared in, and its own ([basic.scope.enum]) */
    Scope enclosing() const;
    Scope scope() const;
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
    /* its enumerators ([dcl.enum]/2), in the order they were declared */
    EnumeratorRange enumerators() const;
    /* [basic.scope.enum]/1: the scope its enumerators' names are declared
       in: the one that encloses an unscoped enumeration, its own otherwise */
    Scope enumerator_home() const;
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
    friend class EnumeratorRange;
    Enum(Indexed, EntityIndex enumeration) : id(enumeration)
    {
    }
    /* [basic.scope.declarative]/4, [basic.scope.hiding]/2: whether the name
       may be declared in enumerator_home(); hidden is the class or
       enumeration name it will hide */
    AnalysisResult check_enumerator_name(SemanticAnalysis &analysis,
                                         SyntaxRef n, TokenIndex at,
                                         uint32_t name,
                                         Optional<Declared> &hidden) const;
    /* the enumerator with its value, type, access and names, all declared */
    Enumerator make_enumerator(SemanticAnalysis &analysis, uint32_t name,
                               FundamentalType value_type, common::Int128 value,
                               bool value_unknown,
                               Optional<Declared> hidden) const;
    /* the enumerator whose entity is number n, none for another entity
       (an unscoped enumeration's are declared in the scope that encloses
       it, but have its type) */
    Optional<Enumerator> enumerator_numbered(uint32_t n) const;
    void mark_defined(SemanticAnalysis &analysis) const;
    /* an enumerator's value in the underlying type once chosen */
    void wrap_value(SemanticAnalysis &analysis, Enumerator enumerator,
                    FundamentalType into) const;
    /* its name, brought into scope by a using-enum-declaration */
    void introduce(SemanticAnalysis &analysis, Enumerator enumerator,
                   Scope scope) const;
    /* the records are one of the properties' kept whole: a new one replaces
       it, one published is never changed */
    void publish(SemanticAnalysis &analysis,
                 const EnumProperties &replacement) const;
    EntityIndex id;
};

/* the enumerators of one enumeration */
class EnumeratorRange
{
  public:
    class Iterator
    {
      public:
        Enumerator operator*() const
        {
            return current.value();
        }
        Iterator &operator++()
        {
            seek(number + 1);
            return *this;
        }
        friend bool operator==(const Iterator &a, const Iterator &b)
        {
            return a.number == b.number;
        }

      private:
        friend class EnumeratorRange;
        Iterator(Enum owner_, uint32_t from) : owner(owner_)
        {
            seek(from);
        }
        void seek(uint32_t from)
        {
            const uint32_t end = current_analysis().entity_table.size();
            number = from;
            current = {};
            while (number < end &&
                   !(current = owner.enumerator_numbered(number)))
                number++;
        }
        Enum owner;
        uint32_t number = 0;
        Optional<Enumerator> current;
    };
    Iterator begin() const
    {
        return {owner, owner.index().index() + 1};
    }
    Iterator end() const
    {
        return {owner, current_analysis().entity_table.size()};
    }

  private:
    friend class Enum;
    explicit EnumeratorRange(Enum enumeration) : owner(enumeration)
    {
    }
    Enum owner;
};

/* what a name found in a scope is: the questions the rules of [basic.scope.*]
   ask of one ([dcl.enum] among them) */
inline Entity::Kind kind_of(Declared d)
{
    return current_analysis().entity_table[d].kind;
}
/* a declaration analysis did not follow holds the name */
inline bool is_unanalysed(Declared d)
{
    return kind_of(d) == Entity::Kind::None;
}
/* a variable, function or enumerator: what hides a class or enumeration
   name of the same declarative region ([basic.scope.hiding]/2) */
inline bool is_value_name(Declared d)
{
    const Entity::Kind k = kind_of(d);
    return k == Entity::Kind::Variable || k == Entity::Kind::Function ||
           k == Entity::Kind::Enumerator;
}
inline bool is_class_or_enumeration_name(Declared d)
{
    const Entity::Kind k = kind_of(d);
    return k == Entity::Kind::ClassType || k == Entity::Kind::Enumeration;
}
/* a class, namespace or template name: it conflicts with an enumeration name
   of its scope ([basic.scope.declarative]/4) */
inline bool is_class_namespace_or_template_name(Declared d)
{
    const Entity::Kind k = kind_of(d);
    return k == Entity::Kind::ClassType || k == Entity::Kind::NamespaceEntity ||
           k == Entity::Kind::TemplateEntity;
}
/* the class or enumeration name a variable, function or enumerator hides */
inline Optional<Declared> type_name_hidden_by(Declared d)
{
    const SemanticAnalysis &analysis = current_analysis();
    return analysis.declared_or_none(
        analysis.entity_table[d].details().hidden_type);
}
/* [enum.udecl]/1: a typedef-name of an enumeration type */
inline bool names_enumeration_through_typedef(Declared d)
{
    const SemanticAnalysis &analysis = current_analysis();
    const QualifiedType named = d.type();
    return kind_of(d) == Entity::Kind::TypedefName && !named.cv() &&
           analysis.type_table[named.unqualified()].kind ==
               Type::Kind::Enumeration;
}
/* [dcl.type.elab]/3: a class, class template or typedef-name of a type that
   is no enumeration: what an enum keyword cannot elaborate */
inline bool names_other_kind_of_type(Declared d)
{
    const Entity::Kind k = kind_of(d);
    if (k == Entity::Kind::ClassType || k == Entity::Kind::TemplateEntity)
        return true;
    if (k != Entity::Kind::TypedefName)
        return false;
    const Type::Kind named =
        current_analysis().type_table[d.type().unqualified()].kind;
    return named == Type::Kind::Fundamental || named == Type::Kind::ClassType ||
           named == Type::Kind::Pointer || named == Type::Kind::Array ||
           named == Type::Kind::Function ||
           named == Type::Kind::LvalueReference ||
           named == Type::Kind::RvalueReference ||
           named == Type::Kind::PointerToMember;
}
/* the scope a class or namespace entity is: the global one for none */
inline Scope scope_declared_by(Optional<Declared> d)
{
    if (!d)
        return {};
    return current_analysis().scope_at(d.value());
}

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
inline Declared Enum::declared() const
{
    return current_analysis().declared_of(id);
}
inline Scope Enum::enclosing() const
{
    return declared().enclosing();
}
inline Scope Enum::scope() const
{
    return current_analysis().scope_at(id);
}
inline EnumeratorRange Enum::enumerators() const
{
    return EnumeratorRange(*this);
}
inline Scope Enum::enumerator_home() const
{
    if (scoped())
        return scope();
    return enclosing();
}
inline void Enum::publish(SemanticAnalysis &analysis,
                          const EnumProperties &replacement) const
{
    uint32_t next = analysis.enum_records.size() + 1;
    analysis.enum_records.append(replacement);
    analysis.entity_table.set(analysis.entity_table[id],
                              &EntityDetails::properties, next);
}
inline void Enum::mark_defined(SemanticAnalysis &analysis) const
{
    analysis.entity_table[id].defined = true;
}
inline void Enum::redeclare(SemanticAnalysis &analysis) const
{
    analysis.entity_table.add_declaration(id, analysis.current_declaration);
}
inline void
Enum::type_enumerators(SemanticAnalysis &analysis,
                       const OwnedArray<Enumerator> &enumerators) const
{
    for (Enumerator enumerator : enumerators)
        analysis.entity_table[enumerator].type = type();
}
inline Optional<Enumerator> Enum::enumerator_numbered(uint32_t n) const
{
    Optional<Enumerator> found =
        current_analysis().as_enumerator(EntityIndex{n});
    if (found && (found->enclosing() == scope() ||
                  found->type().unqualified() == type().unqualified()))
        return found;
    return {};
}
inline void Enum::wrap_value(SemanticAnalysis &analysis, Enumerator enumerator,
                             FundamentalType into) const
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    Entity &constant = analysis.entity_table[enumerator];
    common::Int128 value = integer_value(
        b, analysis.fundamental_of(constant.type), constant.value);
    constant.value = integer_wrap(b, into, static_cast<common::UInt128>(value));
}
inline void Enum::introduce(SemanticAnalysis &analysis, Enumerator enumerator,
                            Scope into) const
{
    analysis.entity_table.bind(into, enumerator.name(), enumerator, true,
                               analysis.declaration_access);
}
inline Enumerator
Enum::make_enumerator(SemanticAnalysis &analysis, uint32_t name,
                      FundamentalType value_type, common::Int128 value,
                      bool value_unknown, Optional<Declared> hidden) const
{
    auto &entities = analysis.entity_table;
    Enumerator made = analysis.enumerator_of(
        entities.make(Entity::Kind::Enumerator, name, enumerator_home()));
    Entity &y = entities[made];
    /* "If the underlying type is fixed, the type of each enumerator prior to
       the closing brace is the underlying type" */
    y.type = QualifiedType::make(analysis.type_table.fundamental(value_type),
                                 cv_none);
    y.value = integer_wrap(analysis.tokens.files.behavior, value_type,
                           static_cast<common::UInt128>(value));
    y.usable = Constness::Constant;
    if (value_unknown)
        y.usable = Constness::Unknown;
    y.defined = true;
    y.access = access();
    if (hidden)
        entities.set(y, &EntityDetails::hidden_type, hidden->index());
    entities.add_declaration(made, analysis.current_declaration);
    /* [basic.scope.pdecl]/5: "The point of declaration for an enumerator is
       immediately after its enumerator-definition."  [expr.prim.id.qual]/4:
       an unscoped enumerator is also named by a qualified-id of its
       enumeration */
    if (!scoped())
        entities.bind(enumerator_home(), name, made);
    entities.bind(id, name, made);
    return made;
}
inline bool Enum::defined() const
{
    return current_analysis().entity_table[id].defined;
}
inline QualifiedType Enum::type() const
{
    return current_analysis().entity_table[id].type;
}
inline Access Enum::access() const
{
    return current_analysis().entity_table[id].access;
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
  public:
    /* [basic.link]/4, /5: its name has the linkage of the scope it is in,
       or of the class being defined */
    void declare_linkage_in(Scope scope, Optional<Class> defining) const;
    /* declared at node: its name bound in scope, or, hiding the name hider
       (a variable, function or enumerator of that scope), hidden by it
       ([basic.scope.hiding]/2) */
    void declare_in(Scope scope, SyntaxRef node,
                    Optional<Declared> hider) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline void
sema::EnumerationDeclaration::declare_linkage_in(Scope scope,
                                                 Optional<Class> defining) const
{
    if (scope.namespace_scope()) {
        declare_linkage(Entity::Linkage::External);
        if (scope.within_unnamed_namespace())
            declare_linkage(Entity::Linkage::Internal);
    } else if (defining) {
        declare_linkage(
            writer->entity_table[writer->scope_of(defining)].linkage_of_name);
    }
}
inline void
sema::EnumerationDeclaration::declare_in(Scope scope, SyntaxRef node,
                                         Optional<Declared> hider) const
{
    auto &entities = writer->entity_table;
    entities.add_declaration(id, node);
    if (hider)
        entities.set(entities[hider.value()], &EntityDetails::hidden_type, id);
    else if (name())
        entities.bind(scope, name(), id);
}

inline sema::EnumerationDeclaration
SemanticAnalysis::new_enumeration(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumeration, name, scope)};
}

} // namespace cplusplus

#endif
