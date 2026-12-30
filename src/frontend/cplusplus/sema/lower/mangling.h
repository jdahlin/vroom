/*
 * mangling.h: [abi:mangling] the symbols of sema's entities, one method per
 * production of the grammar, written with the shared Itanium writer
 * (frontend/itanium/writer.h).
 */
#pragma once

#include "vtable-layout.h"

namespace cplusplus::sema
{

/* [abi:mangling-operator]: the code of a built-in operator */
itanium::OperatorName operator_of(BinaryOperator op);
itanium::OperatorName operator_of(UnaryOperator op);
/* [ext:gnu_complex]: __real__ or __imag__ */
constexpr bool names_part(UnaryOperator op)
{
    return op == UnaryOperator::Real || op == UnaryOperator::Imag;
}

class Mangler
{
  public:
    Mangler(Context &context, common::Buffer *out)
        : context(context), out(out), writer(out)
    {
    }
    /* the entity's symbol: its <mangled-name>, or the identifier where the
       ABI exempts it */
    void symbol(Declaration entity);
    /* [abi:mangling-scope]: the symbol of a variable of static storage
       duration local to function, after earlier ones of its name there */
    void local_symbol(Function function, Declaration entity, uint32_t earlier);
    /* [abi:mangling-special-ctor-dtor]: a constructor's complete object
       constructor (C1) symbol, a destructor's complete object destructor
       (D1); symbol() gives the base object one's (C2, D2) */
    void complete_constructor_symbol(Function constructor)
    {
        complete_constructor = true;
        symbol(constructor);
    }
    /* [class.default.ctor]/4, [class.dtor]/10: the implicitly-defined
       default constructor or destructor of `c`, _ZN <prefix> C2 E v or
       _ZN <prefix> D2 E v by its `variant` (C1, C2, D0, D1, D2) */
    void implicit_member_symbol(Class c, itanium::Terminal variant);
    /* [abi:mangling-special-ctor-dtor]: a virtual destructor's deleting
       destructor (D0) symbol */
    void deleting_destructor_symbol(Function destructor)
    {
        deleting_destructor = true;
        symbol(destructor);
    }
    /* [abi:mangling-special-thunks]: the symbol of the thunk `thunk` of
       `function`, or (`of` alone) of the implicit destructor of `of`; a
       destructor's `variant` D1 or D0 */
    void thunk_symbol(Optional<Function> function, Class of,
                      itanium::Terminal variant, const Thunk &thunk);
    /* [impl.clang]: the construction virtual table of the base class
       subobject of class `base` at `offset` in `c`: _Z TC <type> <offset>
       _ <base type> */
    void construction_vtable_symbol(Class c, uint64_t offset, Class base);
    /* [abi:mangling-special-vtables]: _Z TV <type> or _Z TT <type> of class
       `c` (`which`; a type_info's are TypeInfoName's) */
    void special_symbol(itanium::Terminal which, Class c);
    /* the <type> of class `c` alone: a type_info's name ([abi:rtti-layout]) */
    void type_name(Class c)
    {
        type_name(Type::of_class(c));
    }
    /* ... of any type */
    void type_name(Type of);

    /* [impl.clang]: the function that initializes the module unit `module`
       (a partition's name with its colon) */
    void module_initializer_symbol(Name module);

    /* the symbol written names an entity unique to the translation unit
       ([basic.link]): it is local to the object file */
    bool unit_local() const
    {
        return names_unit_local;
    }

  private:
    bool names_unit_local = false;
    /* [abi:mangling-scope]: the closure type around `entity`, or itself,
       written in a function (the innermost; none: `entity` is of no
       function's scope) */
    static Optional<Closure> local_closure(Declaration entity);
    void closure_scope(Closure closure);
    void local_name(Closure closure, Declaration entity,
                    Optional<Specialization> dependent);
    void function_scope(Function function);
    /* [abi:closure-types] */
    void closure_type_name(Closure closure);
    /* [abi:mangling-special-thunks]: h <offset> _, or v <offset> _
       <virtual offset> _ */
    void call_offset(int64_t constant, int64_t entry);
    void implicit_member_encoding(Class c, itanium::Terminal variant);
    /* [abi:mangling-structure] */
    bool is_exempt(Declaration entity) const;
    void mangled_name(Declaration entity);
    void encoding(Declaration entity);
    void specialization_encoding(Specialization specialization, Function made,
                                 Optional<Function> inheriting = {});
    /* [impl.clang]: a function's trailing requires-clause, Q <expression>
       after its type */
    void requires_clause(Optional<Expression> trailing, Function of);
    /* [impl.clang]: in the requires-clause of a member of a class template's
       specialization, a call of a member template of the class, written by
       name and template-arguments as in the template (false: not one) */
    bool member_template_call(Expression e);
    /* (`constrained`: a function template's, its parameters'
       type-constraints and its requires-clause written too; `from`: the
       arguments before it left out) */
    void template_args(Specialization specialization,
                       Optional<Template> constrained = none_value,
                       uint32_t from = 0);
    /* [impl.clang]: of a template-id in an expression, the arguments as
       written, those of a pack not J <template-arg>* E */
    /* (`count`: those written, the rest default arguments) */
    void written_args(Specialization written, uint32_t from = 0,
                      uint32_t count = UINT32_MAX,
                      Optional<Expression> id = none_value);
    /* a DependentName's <unqualified-name> and its <template-args> */
    void dependent_unqualified(const Type::DependentNameParts &parts);
    void template_arg(TemplateArgument argument, bool exact = false);
    /* (mangling-value.cpp) */
    void value_argument(Type of, ConstantValue held, bool exact);
    void scalar_value(Type of, ConstantValue held, bool exact);
    void object_value(Type of, Specialization values, uint32_t first);
    void parameter_object(Variable object);
    struct Referent {
        Type type;
        bool whole = true;
        bool same_type = false;
    };
    Referent referent(ConstantAddress address, Type referent) const;
    void union_selectors(ConstantAddress address, Type type);
    /* a template template-argument's or -parameter's name */
    void template_name(Template of);
    void template_parameter(TemplateParameterPosition position,
                            bool names_template = false);
    void write_parameter(TemplateParameterPosition position);
    void non_type_parameter_type(const TemplateParameter &parameter);
    bool same_signature(Closure a, Closure b) const;
    void lambda_signature(Closure closure);
    void template_param_decl(const TemplateParameter &parameter);
    bool same_constraint(Optional<Expression> a, Optional<Expression> b) const;
    Optional<Expression>
    constraint_of(const TemplateParameter &parameter) const;
    bool takes_parameters_of(Template parameter,
                             const TemplateArgument &argument) const;
    TemplateParameterPosition
    encoded_position(TemplateParameterPosition position) const;
    /* a constraint, of the template declared and not of the member template
       its class's specialization has: its parameters are written with
       their levels ([abi:mangle.template-param]) */
    bool in_constraint = false;
    /* [temp.expl.spec]/16: ... of an explicit specialization, under whose
       `template<>`s its parameters are of level 0 ([impl.clang]) */
    bool in_specialized_head = false;
    /* the constraint of the placeholder in the type written */
    Optional<Expression> placeholder_constraint;
    /* the depth of the function template whose signature is written */
    uint16_t signature_depth = 0;
    /* [impl.clang]: a type-constraint: <name> [<template-args>] */
    void concept_name(Expression constraint);
    /* (`id`: the concept-id it is written as) */
    void concept_name(Specialization written,
                      Optional<Expression> id = none_value);
    void expr_primary(Type of, ConstantValue held);
    void expr_primary(Type of, uint64_t value)
    {
        expr_primary(of, ConstantValue::of(value));
    }
    /* [abi:expressions] (mangling-expression.cpp) */
    void expression(Expression e);
    void operands(Expression e);
    void literal(Expression e);
    void floating(Type of, ConstantValue value);
    void floating_digits(Type of, ConstantValue value);
    void imaginary_literal(Expression e);
    void written_as_list(Expression e, Expression list);
    void listed(Expression made, Expression list);
    void entity_reference(Declaration named);
    bool requirement_parameter(Variable variable);
    void function_parameter(Variable variable);
    void parameter_number(uint32_t level, uint32_t position, Type type);
    /* (`alias`: the alias its innermost type is written by) */
    void unresolved_scope(Type qualifier, WrittenQualifier before,
                          WrittenAlias alias = {});
    void written_members(Type qualifier, uint32_t count,
                         uint32_t arguments = UINT32_MAX);
    void written_scope(Scope region, WrittenQualifier written);
    void qualifier_levels(Scope region, uint8_t levels, bool injected = false);
    bool is_signature_class(Scope region, WrittenQualifier written) const;
    void member_access(Expression object, Name name, bool arrow);
    bool init_capture(Expression member);
    void member_object(Expression object, bool arrow);
    bool parameter_qualifier(Type qualifier);
    /* a DependentMember: [sr <qualifier> E] <base-unresolved-name> */
    void dependent_member_access(Expression member);
    /* a DependentName's <base-unresolved-name> [<template-args>] */
    void dependent_base_name(Type named);
    void dependent(Expression e);
    void fold(Expression e);
    void written_cast(WrittenCast written, Type to);
    void operator_expression(Expression call);
    static itanium::OperatorName allocation_name(Name name);
    void later_arguments(Expression call, uint32_t from);
    void new_operation(Expression e);
    void delete_operation(Expression e);
    void destroy_operation(Expression e);
    bool single_function_reference(Expression named);
    bool builtin_reference(Expression unresolved);
    void requires_expression(Expression e);
    void measured(Expression e);
    void vendor_operator(const char *name, Optional<Expression> operand,
                         Type of);
    void decltype_type(Expression operand);
    /* the requires-expressions around the expression being written,
       outermost first */
    OwnedArray<Expression> requirements;
    /* a template-head's requires-clause, before the function's type */
    bool in_template_head = false;
    /* the function template whose signature is written, whether one of its
       parameters' types is, and the function types around */
    Optional<Function> signature_of;
    Optional<Template> signature_template;
    bool in_parameters = false;
    uint32_t prototypes = 0;
    /* [impl.clang]: clang's enable_if */
    void enable_if_qualifier(Function f);
    static bool is_condition_primary(Expression e);
    void condition(Expression converted);
    void sizeof_value(Expression e, Type type);
    void parameter(Variable of);
    /* [abi:mangle.abi-tag]: the tags written after `entity`'s name, its
       own and derived_tags */
    void abi_tags(Declaration entity, Optional<Name> own);
    void unqualified_name_without_tags(Declaration entity);
    /* [impl.clang]: the tags of the names written: `used` has a namespace's
       too, which is not spelled */
    struct AbiTags {
        OwnedArray<Name> used, spelled;
        void truncate(size_t used_count, size_t spelled_count)
        {
            used.truncate(used_count);
            spelled.truncate(spelled_count);
        }
    };
    AbiTags written_tags;
    /* the tags that the entity being encoded has from its type, until the
       name of `derived_for` (its template, when it is a specialization) is
       written */
    OwnedArray<Name> derived_tags;
    Optional<Declaration> derived_for;
    /* a trial encoding finds what tags are written: no name has any from
       its type in it */
    bool finding_tags = false;
    /* whether the type of the entity being encoded has tags: [impl.clang]
       its function's signature is then written once, without derived tags of
       the functions that it names, and kept */
    bool type_tagged = false;
    bool plain_signature = false;
    /* the entity's encoding, or in `local_to` (local_symbol) its name there */
    void find_derived_tags(Declaration entity, Optional<Function> local_to);
    void encoding_with_tags(Declaration entity);
    bool type_has_tags(Type of) const;
    /* [abi:mangle.name] */
    /* (`dependent`: the template's dependent simple-template-id, of a
       function template's signature) */
    void name(Declaration entity,
              Optional<Specialization> dependent = none_value);
    void local_name(Declaration entity, Declaration local,
                    Optional<Specialization> dependent);
    void local_function(Declaration local);
    void local_discriminator(Declaration local);
    void function_encoding(Function function);
    void unscoped_name(Declaration entity, Optional<Specialization> dependent);
    void nested_name(Declaration entity, Optional<Specialization> dependent);
    void prefix(Declaration enclosing);
    void unqualified_name(Declaration entity);
    Optional<Declaration> module_member(Declaration entity) const;
    void module_name(Name module);
    void module_prefix(Declaration entity);
    void module_subnames(Name module, std::string_view name);
    void unnamed_type_name(Declaration entity);
    void entity_name(Declaration entity,
                     Optional<Specialization> dependent = none_value);
    /* [abi:mangling-operator] */
    Type converted_type(Function f);
    itanium::OperatorName operator_name(Name name, uint32_t operands);
    void source_name(Name identifier);
    void base_unresolved_name(Name name);
    /* how many arguments the dependent call has whose callee is written */
    uint32_t callee_arguments = 0;
    /* a DependentName's qualifier as a <prefix>: a template parameter, a
       dependent template-id, or another DependentName's parts */
    void nested_prefix(Type qualifier);
    bool complete_constructor = false;
    bool deleting_destructor = false;
    /* [abi:mangle.function-type] */
    void bare_function_type(Function function);
    void pass_object_size_qualifier(uint8_t object_size);
    /* [abi:mangling-type] */
    void type(Type written);
    void compound_type(Type written);
    /* [abi:mangle.function-type]: F <return type> <bare-function-type> E */
    void function_type(FunctionType function);
    void cv_qualifiers(CvQualifiers cv);
    void ref_qualifier(RefQualifier ref);
    /* [abi:mangling-compression]: a type written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Type written);
    void dependent_member(const Type::DependentNameParts &parts);
    bool template_prefix(Type named);
    /* whether two types of dependent expressions are one, written apart */
    struct Candidate;
    bool same_encoding(const Candidate &earlier, Type b);
    void written_by_alias(Type written, const Context::WrittenByAlias &kept);
    /* a parameter's type kept as written (Context::written_parameter) */
    bool in_written_parameter = false;
    void write_in_full(Type written, common::Buffer *to);
    /* [abi:mangling-compression]: an entity written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Declaration entity);
    bool is_candidate(Declaration entity) const;
    bool is_named(Declaration entity, const char *spelled) const;
    /* "<substitution> ::= Sa # ::std::allocator" and the others */
    Optional<itanium::Terminal> abbreviation(Declaration entity) const;
    /* [abi:mangling-compression]: the region is ::std's, written St */
    bool is_std(Scope region) const;
    bool is_std(Declaration entity) const;

    Context &context;
    common::Buffer *out;
    itanium::Writer writer;
    /* [abi:mangling-compression]: the substitution candidates, in the order
       they were written: the prefixes and class types, as declarations,
       and the other types but the builtin ones */
    struct Candidate {
        bool is_type = false;
        /* (none: a component that is no candidate for another) */
        Optional<DeclarationIndex> declaration;
        StoredType type;
        /* (written in a constraint, where parameters have levels) */
        bool leveled = false;
        /* ... and the depth of the template whose signature it was in */
        uint16_t signature_depth = 0;
        /* a template-parameter, a template template-parameter if
           `names_template`: never the same candidate as a type's */
        Optional<TemplateParameterPosition> parameter;
        bool names_template = false;
        /* a dependent <template-prefix>, `type` its member's name */
        bool prefix = false;
        /* the first `module_length` characters of a module's name */
        Optional<Name> module;
        uint32_t module_length = 0;
    };
    OwnedArray<Candidate> candidates;
    /* same_encoding's: no <substitution> is written */
    bool in_full = false;
    /* the class of the member whose requires-clause is written */
    Optional<Class> clause_class;
    /* the function whose enable_if is written */
    Optional<Function> condition_of;
    /* what is written is a part of a type or an expression that encodable()
       allowed */
    bool is_encodable = false;
    /* where the entity symbol() names is declared */
    Optional<Location> named_at;
};

/* [abi:rtti-layout]: a type's <type> encoding, which its type_info holds
   and the two symbols end in, written once */
class TypeInfoName
{
  public:
    TypeInfoName(Context &context, Type type);
    /* `encoding`: a type's */
    explicit TypeInfoName(std::string_view encoding);
    /* the string held, without its '\0' */
    const OwnedBuffer &text() const
    {
        return encoding;
    }
    /* [abi:mangling-special-vtables]: _Z TI <type> or _Z TS <type>, into
       `out` */
    void symbol(itanium::Terminal which, OwnedBuffer &out) const;
    /* the type is unique to the translation unit ([basic.link]) */
    bool unit_local() const
    {
        return names_unit_local;
    }

  private:
    OwnedBuffer encoding;
    bool names_unit_local = false;
};

} // namespace cplusplus::sema
