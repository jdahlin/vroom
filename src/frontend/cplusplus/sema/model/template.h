/*
 * template.h: [temp.pre] the semantic model's templates
 * (doc/PLAN-sema.md).  A Template is the family its template-declarations
 * declare; what it declares (a function, a variable) is its templated
 * kind.  Templates generate no code until instantiated ([temp.inst]).
 */
#pragma once

#include "constant-value.h"
#include "declaration.h"
#include "type.h"
#include "iterator.h"
#include "instantiation.h"
#include "expression.h"

namespace cplusplus::sema
{

class Context;

/* [temp.param]/1: the three kinds of template-parameter */
enum class TemplateParameterKind : uint8_t {
    Type,     /* type-parameter */
    NonType,  /* parameter-declaration */
    Template, /* type-parameter with a template-head */
};

/* [temp.param]: one template-parameter of a template-head */
struct TemplateParameter {
    TemplateParameterKind kind{};
    /* [temp.param]/2: its identifier, when it has one */
    Optional<Name> name;
    Location where;
    /* its depth and place among its template-head's parameters */
    TemplateParameterPosition position;
    /* [temp.param]/6: a non-type parameter's type (adjusted, /10) */
    StoredType type;
    /* ... which is written with a dependent template-id of an alias
       template and is the same whatever its arguments ([temp.alias]/2) */
    bool type_written_dependent = false;
    /* [dcl.spec.auto]/2: of a parameter declared with auto */
    bool invented = false;
    /* [temp.param]/18: a template parameter pack */
    bool pack = false;
    /* [temp.param]/12: where its default template-argument is, from this
       declaration or a prior one ([temp.param]/13) */
    Optional<Location> default_argument;
    /* ... which was in error: the template is one all the same, and what uses
       the default refused */
    bool default_refused = false;
    /* [temp.param]/12: the default analysed in the template's parameter
       scope ([temp.local]/6, earlier parameters named in it): a type
       parameter's type, a non-type parameter's expression (none: not
       analysed) */
    StoredType default_type;
    Optional<ExpressionIndex> default_value;
    /* [temp.param]/4: a type-constraint's immediately-declared constraint
       (a concept-id, the parameter its first argument) */
    Optional<ExpressionIndex> type_constraint;
    /* [temp.param]/1: a template template-parameter as a template of its
       own parameters (Template::parameter_position), and its default */
    Optional<DeclarationIndex> template_;
    Optional<DeclarationIndex> default_template;
    /* [temp.param]/17: of a pack that is an expansion, with the arguments
       around it: a Pack of each parameter's type, or template */
    Optional<SpecializationIndex> expanded;
};

/* [temp.arg]/1: "There are three forms of template-argument,
   corresponding to the three forms of template-parameter: type, non-type
   and template" */
/* [temp.constr.atomic]/3: whether constraints are satisfied; where not,
   whether by an assignability that clang performs again to explain */
enum class Satisfaction : uint8_t {
    Satisfied,
    Unsatisfied,
    UnsatisfiedByAssignment,
};
constexpr bool holds(Satisfaction s)
{
    return s == Satisfaction::Satisfied;
}

enum class TemplateArgumentKind : uint8_t {
    Type,
    Value,
    /* [temp.dep.constexpr]: a value-dependent non-type argument, the
       expression in `dependent`, its parameter's type in `type` */
    Expression,
    /* [temp.arg.template]: a class or alias template */
    Template,
    /* [temp.dep]: T::template X of a dependent T, a DependentName type in
       `type` */
    DependentTemplate,
    /* [temp.variadic]/3: a template parameter pack's elements, a list of
       their own: a specialization's arguments are one for each of its
       template's parameters */
    Pack,
};

/* [temp.arg]: one template-argument: a type, or a non-type parameter's
   value (its converted constant value, [temp.arg.nontype]/2, the bits of
   its type) */
/* [temp.over.link]/5: whether two types or expressions involving
   template parameters are equivalent; Unknown: of a form not compared
   yet */
enum class Equivalence : uint8_t { Same, Different, Unknown };

struct TemplateArgument {
    TemplateArgumentKind kind{};
    /* a Type's type; a Value's type */
    StoredType type;
    uint32_t low = 0, high = 0;
    /* [temp.variadic]/5: a pack expansion, the rest its pattern (an
       element of a Pack; at the top of a list, one whose elements are not
       known to be one parameter's: the list is arranged when they are) */
    bool expansion = false;
    static TemplateArgument of_type(Type type)
    {
        return {.kind = TemplateArgumentKind::Type, .type = type.stored()};
    }
    /* a Value of what a record keeps of it (Context::value_argument,
       Context::value_of) */
    static TemplateArgument of_kept(Type type, uint64_t value)
    {
        return {.kind = TemplateArgumentKind::Value,
                .type = type.stored(),
                .low = static_cast<uint32_t>(value),
                .high = static_cast<uint32_t>(value >> 32)};
    }
    /* an Expression's expression */
    Optional<ExpressionIndex> dependent;
    static TemplateArgument of_expression(Type type, ExpressionIndex e)
    {
        return {.kind = TemplateArgumentKind::Expression,
                .type = type.stored(),
                .dependent = e};
    }
    /* what the record keeps of a Value */
    constexpr uint64_t kept() const
    {
        return uint64_t{high} << 32 | low;
    }
    static TemplateArgument of_dependent_template(Type named)
    {
        return {.kind = TemplateArgumentKind::DependentTemplate,
                .type = named.stored()};
    }
    static TemplateArgument of_template(DeclarationIndex named)
    {
        return {.kind = TemplateArgumentKind::Template, .low = named.number};
    }
    /* a Template's template */
    DeclarationIndex template_index() const
    {
        check_element(kind == TemplateArgumentKind::Template);
        return DeclarationIndex::at(low - 1);
    }
    static TemplateArgument of_pack(SpecializationIndex elements)
    {
        return {.kind = TemplateArgumentKind::Pack, .low = elements.number};
    }
    /* a Pack's elements, the arguments of the list recorded there */
    SpecializationIndex pack() const
    {
        check_element(kind == TemplateArgumentKind::Pack);
        return SpecializationIndex::at(low - 1);
    }
    /* [temp.type]/2: "Two values are template-argument-equivalent if they
       are of the same type and ... have the same value" */
    friend bool operator==(const TemplateArgument &,
                           const TemplateArgument &) = default;
};

/* [temp.constr.decl]/3: a template-head's constraints: its associated
   constraints (the type-constraints and both requires-clauses joined),
   its requires-clause and a function template's trailing one as written */
struct TemplateConstraints {
    Optional<Expression> joined, requires_clause, trailing;
};

/* [over.match.class.deduct]/1: what a guide of a class template is formed
   from, the ones [over.match.best]/2.10 to /2.12 prefers last */
enum class GuideKind : uint8_t {
    None,
    ConstructorTemplate,
    /* a constructor, or the hypothetical C() */
    Constructor,
    /* the aggregate deduction candidate */
    Aggregate,
    /* the copy deduction candidate */
    Copy,
    /* a deduction-guide */
    Written,
};

class Template : public Declaration
{
    SEMA_HANDLE_OPTIONAL(Template)
    Template(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [temp.inst]/3: the template declared: of a class template
       specialization's member template, the class template's */
    Template origin() const;
    /* [temp.constr.decl]: the declaration whose template-head and trailing
       requires-clause this one's constraints are written in: origin(), or
       the explicit specialization of a member template
       ([temp.expl.spec]/16) */
    Template constraints_written() const;
    /* [temp.friend]/1: the template whose pattern has its definition: a
       friend declaration's in a class template, else itself */
    Template definition() const;
    /* [temp.pre]/1: what the family's members are */
    inline DeclarationKind templated() const;
    /* [temp.param]: its template-parameters, in order */
    inline uint32_t parameter_count() const;
    inline TemplateParameter parameter(uint32_t i) const;
    /* [temp.variadic]/1: where its first template parameter pack is */
    Optional<uint32_t> first_pack() const;
    /* [temp.param]/1: a template template-parameter's, its position in the
       template-head that declares it */
    inline Optional<TemplateParameterPosition> parameter_position() const;
    using Parameters =
        Positions<Template, TemplateParameter, &Template::parameter,
                  &Template::parameter_count>;
    /* [temp.pre]: the declaration its template-declarations declare, of
       dependent types, which each specialization is made from: a
       function, class or variable (none: not declared yet) */
    inline Optional<Declaration> pattern() const;
    /* [dcl.type.elab]: a class template's class-key, a declaration's where
       no definition has one */
    ClassKey declared_key() const;
    /* [temp.concept]/1 */
    bool is_concept() const;
    /* [temp.constr.decl]/3: its associated constraints (none: it has
       none) */
    Optional<Expression> constraint() const;
    /* its requires-clause after the template-parameter-list, and a function
       template's trailing requires-clause, as written */
    Optional<Expression> requires_clause() const;
    Optional<Expression> trailing_requires_clause() const;
    /* [temp.param]: its parameters' depth, one more than the
       template-heads around it */
    inline uint16_t depth() const;
    /* ... of an explicit specialization a class template keeps
       ([temp.expl.spec]/3): its primary template's */
    uint16_t depth_without_parameters() const;
    Parameters parameters() const
    {
        return Parameters(*this);
    }
    /* [temp.class.spec]/1: a class template's first partial
       specialization, and the one after this one */
    inline Optional<Template> first_partial() const;
    Optional<Template> next_partial() const;
    /* constraint(), requires_clause(), trailing_requires_clause() */
    TemplateConstraints constraints() const
    {
        return {.joined = constraint(),
                .requires_clause = requires_clause(),
                .trailing = trailing_requires_clause()};
    }
    /* [temp.class.spec]/1: a partial specialization's template-id, its
       arguments dependent on its own parameters (none: a primary
       template) */
    Optional<Type> partial_of() const;
    /* the alias arguments to hold valid (a partial specialization's or a
       function template's) */
    uint32_t obligation_count() const;
    Type obligation(uint32_t i) const;
    Optional<uint32_t> obligation_default(uint32_t i) const;
    /* [over.match.class.deduct]/1.1: the constructor, or constructor
       template, that this function template is the guide of */
    Optional<Declaration> guide_of() const;

    /* its mutations (context/template.cpp) */
    /* [temp.pre]: the declaration its specializations are made from */
    void set_pattern(Context &context, Declaration pattern) const;
    /* [temp.friend]/1: `friend_` defines it */
    void define_by(Context &context, Template friend_) const;
    void specialize_by(Context &context, Template head) const;
    /* [temp.concept]/1: it is a concept */
    void mark_concept(Context &context) const;
    /* [temp.constr.decl]/3: the constraints of its first declaration's
       template-head, primary or partial ([temp.over.link]/6: a
       redeclaration's are the same) */
    void constrain(Context &context, const TemplateConstraints &head) const;
    void declare_key(Context &context, ClassKey key) const;
    void mark_guide_of(Context &context, Declaration constructor) const;

  private:
    auto &mutable_record(Context &context) const;
};

/* [temp.spec]/4: a specialization of a template: the template, its
   arguments and the declaration made for them.  Its arguments are read by
   position from their table at each read, so a range over them stays
   valid while specializations made meanwhile grow the table */
class Specialization : public Handle<SpecializationIndex>
{
    SEMA_HANDLE_OPTIONAL(Specialization)
    Specialization(const Storage &storage, SpecializationIndex record)
        : Handle<SpecializationIndex>(storage, record)
    {
    }
    inline Template of() const;
    /* the class or function made (a dependent specialization's: the
       template, never defined) */
    Declaration declaration() const;
    inline uint32_t argument_count() const;
    /* a concept's or variable template's written template-id: how many of
       its arguments come before the default ones */
    uint32_t written_argument_count() const;
    /* a class template's: how many of its last arguments the first
       template-id that names it leaves to their defaults (none: no
       template-id does) */
    Optional<uint16_t> left_out() const;
    inline TemplateArgument argument(uint32_t i) const;
    /* a Value argument's value */
    ConstantValue argument_value(uint32_t i) const;
    /* its i-th argument's type (a type argument's, a value's type) */
    Type argument_type(uint32_t i) const;
    /* [impl.clang] the i-th argument's type is no part of the template
       (template <auto V>): shown with the value */
    bool typed_argument(uint32_t i) const;
    /* its i-th argument, a Template's template; a Pack's elements */
    Template argument_template(uint32_t i) const;
    /* a non-null pointer's or reference's: the variable (which it may
       designate a part of) or function; a pointer to member's: the member
       (none: an object that is no variable) */
    Optional<Declaration> argument_referent(uint32_t i) const;
    Specialization elements(uint32_t i) const;
    using Arguments =
        Positions<Specialization, TemplateArgument, &Specialization::argument,
                  &Specialization::argument_count>;
    Arguments arguments() const
    {
        return Arguments(*this);
    }
};

} // namespace cplusplus::sema
