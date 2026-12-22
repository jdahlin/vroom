/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"
#include "linkage.h"
#include "../context/encodable.h"
#include "../model/type-trait.h"

#include "common/fail.h"

#include <array>
#include <string.h>

namespace cplusplus::sema2
{

static constexpr std::array<char, 13> unnamed_namespace = {"_GLOBAL__N_1"};

/*
 * [abi:mangling-structure]: the section exempts the names of entities with
 * C language linkage and of variables of the global namespace: their
 * symbol is the identifier.  main is not mangled either: its symbol is the
 * one the C run time calls ([basic.start.main]/1; every Itanium
 * implementation spells it main).
 */
bool Mangler::is_exempt(Declaration entity) const
{
    /* [dcl.link]/1: C language linkage, of external linkage */
    if (entity.has_c_language_linkage() && !entity.has_internal_linkage() &&
        !entity.symbol_attributes().overloadable)
        return true;
    if (auto function = entity.as_function())
        return function->is_main();
    /* (a variable template's specialization is named by its template-id) */
    if (auto variable = entity.as_variable();
        variable && variable->specialization())
        return false;
    /* (a structured binding declaration's variable has no name) */
    if (auto variable = entity.as_variable();
        variable && !variable->binding()) {
        auto after = entity.scope().members_after(entity);
        if (!(after.begin() == after.end()))
            if (auto next = (*after.begin()).as_variable();
                next && next->binding())
                return false;
    }
    return entity.scope().is_global() && !entity.declared_internal();
}

void Mangler::implicit_member_symbol(Class c, itanium::Terminal variant)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    implicit_member_encoding(c, variant);
}

void Mangler::implicit_member_encoding(Class c, itanium::Terminal variant)
{
    auto local = c.local_type();
    if (local)
        local_function(*local);
    writer.write(itanium::Terminal::NNestedName);
    prefix(c);
    writer.write(variant);
    writer.write(itanium::Terminal::EEnd);
    if (local)
        local_discriminator(*local);
    writer.write(itanium::Builtin::Void);
}

void Mangler::call_offset(int64_t constant, int64_t entry)
{
    if (entry)
        writer.write(itanium::Terminal::VVirtualOffset);
    else
        writer.write(itanium::Terminal::HNonVirtualOffset);
    writer.signed_number(constant);
    writer.write(itanium::Terminal::Underscore);
    if (!entry)
        return;
    writer.signed_number(entry);
    writer.write(itanium::Terminal::Underscore);
}

/* a covariant thunk's adjustments of `this`, then of the result */
void Mangler::thunk_symbol(Optional<Function> function, Class of,
                           itanium::Terminal variant, const Thunk &thunk)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::TThunk);
    if (thunk.adjusts_result())
        writer.write(itanium::Terminal::CCovariant);
    call_offset(thunk.this_constant, thunk.this_entry);
    if (thunk.adjusts_result())
        call_offset(thunk.result_constant, thunk.result_entry);
    if (!function) {
        implicit_member_encoding(of, variant);
        return;
    }
    deleting_destructor = variant == itanium::Terminal::D0DeletingDestructor;
    complete_constructor = variant == itanium::Terminal::D1CompleteDestructor;
    encoding(*function);
}

void Mangler::construction_vtable_symbol(Class c, uint64_t offset, Class base)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::TCConstructionVirtualTable);
    type(Type::of_class(c));
    writer.number(offset);
    writer.write(itanium::Terminal::Underscore);
    type(Type::of_class(base));
}

/* [abi:mangling-special-vtables]: the <special-name> of a virtual table
   (TV <type>), a typeinfo structure (TI <type>) and a typeinfo name (TS
   <type>) */
void Mangler::special_symbol(itanium::Terminal which, Class c)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(which);
    type(Type::of_class(c));
}

void Mangler::type_name(Class c)
{
    type(Type::of_class(c));
}

void Mangler::symbol(Declaration entity)
{
    /* [ext:gnu_asm_labels]: the name given, as it is */
    if (auto label = entity.symbol_attributes().asm_label) {
        size_t length = 0;
        const char *given = context.spelling(*label, &length);
        common::buffer_append(out, given, length);
        return;
    }
    if (is_exempt(entity)) {
        size_t length = 0;
        const char *identifier = context.spelling(entity.name(), &length);
        common::buffer_append(out, identifier, length);
        return;
    }
    mangled_name(entity);
}

/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *     <discriminator> ::= _ <non-negative number>
 *
 * "the first occurrence of an entity name is not given a discriminator,
 * the second _0, the third _1"; the name is a <mangled-name>'s <encoding>
 * (a <data name>)
 */
void Mangler::local_symbol(Function function, Declaration entity,
                           uint32_t earlier)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::ZLocalName);
    function_encoding(function);
    writer.write(itanium::Terminal::EEnd);
    unqualified_name(entity);
    if (earlier)
        writer.discriminator(earlier - 1);
}

/* the <function encoding> of a <local-name> */
void Mangler::function_encoding(Function function)
{
    /* [impl.clang] (and GCC): the encoding of main, and of a function of C
       language linkage, is its name alone, as its symbol is
       ([abi:mangling-structure] exempts it): _ZZ4mainE1k; of a constructor
       or destructor, the complete object one's */
    if (is_exempt(function)) {
        name(function);
        return;
    }
    bool complete = complete_constructor;
    bool deleting = deleting_destructor;
    complete_constructor = true;
    deleting_destructor = false;
    encoding(function);
    complete_constructor = complete;
    deleting_destructor = deleting;
}

/* [abi:mangling-scope]: a <local-name>: the entity relative to the
   closest function around it */
void Mangler::local_name(Declaration entity, Declaration local,
                         Optional<Specialization> dependent)
{
    local_function(local);
    if (entity == local)
        unqualified_name(entity);
    else
        nested_name(entity, dependent);
    local_discriminator(local);
}

/* ... Z <function encoding> E, of the function `local` is a class or
   enumeration of */
void Mangler::local_function(Declaration local)
{
    auto function = local.scope().function();
    if (!function || function->is_templated()) {
        context.not_yet(local.where(), "abi:mangling-scope",
                        "a local class of a template in a mangled name");
        return;
    }
    writer.write(itanium::Terminal::ZLocalName);
    function_encoding(*function);
    writer.write(itanium::Terminal::EEnd);
}

/* ... its <discriminator> (an unnamed one's number is in its name) */
void Mangler::local_discriminator(Declaration local)
{
    if (local.name() == Name(0))
        return;
    /* [impl.clang]: one of this translation unit alone, which no other names,
       is numbered as its members are met: of a function of external linkage
       by its body's uses, of another by the classes' definitions */
    uint32_t number = 0;
    bool unit = has_local_symbol(local);
    if (unit && !has_local_symbol(*local.scope().function()))
        number = context.local_unit_number(local);
    else
        number = context.local_number(local, unit);
    if (number)
        writer.discriminator(number - 1);
}

/*
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 */
void Mangler::mangled_name(Declaration entity)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    encoding(entity);
}

/*
 * [abi:mangling-structure]:
 *
 *     <encoding> ::= <function name> <bare-function-type>
 *                ::= <data name>
 *                ::= <special-name>
 */
void Mangler::encoding(Declaration entity)
{
    if (auto function = entity.as_function())
        if (auto specialization = function->specialization()) {
            specialization_encoding(*specialization);
            return;
        }
    /* (a variable template's specialization: its template's name and
       arguments) */
    if (auto variable = entity.as_variable())
        if (auto specialization = variable->specialization()) {
            name(specialization->of(), *specialization);
            return;
        }
    name(entity);
    if (auto function = entity.as_function())
        bare_function_type(*function);
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <unscoped-template-name> <template-args>
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <template-prefix> <template-args> E
 *     <unscoped-template-name> ::= <unscoped-name>
 *                              ::= <substitution>
 *
 * [abi:mangle.function-type]: "the return types of template functions
 * are encoded" (the first <type> of the <bare-function-type>); the
 * signature is the template's, its parameters written T_, T0_, ...
 * ([abi:mangle.template-param])
 */
void Mangler::specialization_encoding(Specialization specialization)
{
    Template of = specialization.of();
    Function pattern = *of.pattern()->as_function();
    Scope region = of.scope();
    bool nested = !region.is_global() && !is_std(region);
    if (nested) {
        writer.write(itanium::Terminal::NNestedName);
        /* [abi:mangle.name]: a member function template's
           <CV-qualifiers> */
        if (pattern.object_class()) {
            cv_qualifiers(pattern.object_qualifiers());
            ref_qualifier(pattern.ref_qualifier());
        }
        prefix(*region.owner());
    } else if (is_std(region)) {
        writer.write(itanium::Terminal::StStdPrefix);
    }
    unqualified_name(pattern);
    /* [abi:mangling-compression]: "<unscoped-template-name>" and
       "<template-prefix>" are substitution candidates */
    candidates.append({.declaration = of.index()});
    template_args(specialization, of);
    if (nested)
        writer.write(itanium::Terminal::EEnd);
    /* [abi:mangle.function-type]: "The exceptions mentioned in (1) and (2)
       above, for which the return type is never included, are":
       "Constructors.", conversion operator functions */
    if (!pattern.is_constructor() && !pattern.name().is_conversion())
        type(pattern.declared_return_type());
    bare_function_type(pattern);
    /* [impl.clang]: a trailing requires-clause, Q <expression> after the
       function's type */
    if (Optional<Expression> trailing = of.trailing_requires_clause()) {
        writer.write(itanium::Terminal::QRequiresClause);
        expression(*trailing);
    }
}

/*
 * [abi:mangle.template-arg]:
 *
 *     <template-args> ::= I <template-arg>+ E
 *     <template-arg> ::= <type>
 *                    ::= <expr-primary>
 *
 * [abi:mangling.literal]: "<expr-primary> ::= L <type> <value number> E",
 * "false and true ... are encoded as 0 and 1"
 */
void Mangler::template_args(Specialization specialization,
                            Optional<Template> constrained, uint32_t from)
{
    writer.write(itanium::Terminal::ITemplateArgs);
    /* [abi:mangle.template-arg]: "<template-arg> ::= J <template-arg>*
       E", an argument pack */
    Optional<uint32_t> pack = specialization.of().trailing_pack();
    uint32_t i = 0;
    for (TemplateArgument argument : specialization.arguments()) {
        if (pack && i == *pack)
            writer.write(itanium::Terminal::JTemplateArgPack);
        i++;
        if (i <= from)
            continue;
        /* [impl.clang]: <template-arg> ::= Tk <type-constraint> <type>, of
           a parameter declared with a type-constraint */
        if (constrained)
            if (auto constraint =
                    constrained
                        ->parameter(
                            std::min(i - 1, constrained->parameter_count() - 1))
                        .type_constraint)
                type_constraint(context.expression(*constraint));
        Type argument_type = context.bound_type(argument.type);
        if (argument.kind == TemplateArgumentKind::Type) {
            /* [abi:mangling-type]: Dp of a pack expansion */
            if (argument.expansion)
                writer.write(itanium::Terminal::DpPackExpansion);
            type(argument_type);
            continue;
        }
        /* [abi:mangle.template-arg]: "<template-arg> ::= X <expression>
           E", of a template parameter its <template-param> */
        if (argument.kind == TemplateArgumentKind::Expression) {
            Expression e = context.expression(*argument.dependent);
            writer.write(itanium::Terminal::XTemplateArgExpression);
            expression(e);
            writer.write(itanium::Terminal::EEnd);
            continue;
        }
        expr_primary(argument_type, argument.value());
    }
    if (pack) {
        if (i == *pack)
            writer.write(itanium::Terminal::JTemplateArgPack);
        writer.write(itanium::Terminal::EEnd);
    }
    /* [impl.clang]: <template-args> ::= I <template-arg>+ Q
       <requires-clause expression> E */
    if (constrained)
        if (Optional<Expression> clause = constrained->requires_clause()) {
            writer.write(itanium::Terminal::QRequiresClause);
            expression(*clause);
        }
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang]: <type-constraint> ::= <name> [<template-args>]: the
   concept's name (resolved: St of ::std's, else a <nested-name> of a
   namespace's), the arguments after the constrained parameter */
void Mangler::type_constraint(Expression constraint)
{
    writer.write(itanium::Terminal::TkConstrainedParameterDecl);
    Specialization written =
        context.specialization(constraint.written_variable());
    Template concept_ = written.of();
    Scope region = concept_.scope();
    if (is_std(region)) {
        writer.write(itanium::Terminal::StStdPrefix);
        source_name(concept_.name());
    } else if (region.is_global()) {
        source_name(concept_.name());
    } else {
        writer.write(itanium::Terminal::NNestedName);
        prefix(*region.owner());
        source_name(concept_.name());
        writer.write(itanium::Terminal::EEnd);
    }
    if (written.argument_count() > 1)
        template_args(written, none_value, 1);
}

/* [impl.clang]: a concept-id written with a nested-name-specifier,
   [gs] sr <unresolved-qualifier-level>+ E: the `levels` namespaces around
   the concept that were written, outermost first */
void Mangler::qualifier_levels(Scope region, uint8_t levels)
{
    if (levels == 0 || region.is_global())
        return;
    Declaration owner = *region.owner();
    qualifier_levels(owner.scope(), static_cast<uint8_t>(levels - 1));
    source_name(owner.name());
}

/* [abi:mangling.literal]: "<expr-primary> ::= L <type> <value number> E" */
void Mangler::expr_primary(Type of, uint64_t value)
{
    writer.write(itanium::Terminal::LExprPrimary);
    type(of);
    FundamentalType representation = of.representation();
    unsigned width = context.width(representation);
    if (context.is_signed(representation) && width < 64 &&
        (value >> (width - 1) & 1) != 0)
        value |= ~uint64_t{0} << width;
    if (context.is_signed(representation))
        writer.signed_number(static_cast<int64_t>(value));
    else
        writer.number(value);
    writer.write(itanium::Terminal::EEnd);
}

/*
 * [abi:expressions]:
 *
 *     <expression> ::= <unary operator-name> <expression>
 *                  ::= <binary operator-name> <expression> <expression>
 *                  ::= <template-param>
 *                  ::= <expr-primary>
 *
 * and the ternary operator's (qu, then its three operands), of the expressions encodable_expression accepts (context/encodable.h)
 */
void Mangler::expression(Expression e)
{
    /* [impl.clang]: the expressions of a constraint (encodable_constraint):
       a concept-id as its <unresolved-name>, sizeof of a type, a type
       trait as a vendor extended expression, && and || */
    switch (e.kind()) {
    case ExpressionKind::VariableTemplateId: {
        Specialization written = context.specialization(e.written_variable());
        WrittenQualifier qualifier = e.written_qualifier();
        if (qualifier.global)
            writer.write(itanium::Terminal::GsGlobalScope);
        if (qualifier.levels != 0) {
            writer.write(itanium::Terminal::SrUnresolvedScope);
            qualifier_levels(written.of().scope(), qualifier.levels);
            writer.write(itanium::Terminal::EEnd);
        }
        source_name(written.of().name());
        template_args(written);
        return;
    }
    case ExpressionKind::SizeOf:
        writer.write(itanium::Terminal::StSizeofType);
        type(e.measured_type());
        return;
    case ExpressionKind::TypeTrait:
        writer.write(itanium::Terminal::UVendorType);
        writer.source_name(type_trait_keyword(e.trait()));
        for (Type argument : e.trait_arguments())
            type(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Logical:
        if (e.is_logical_and())
            writer.write(itanium::OperatorName::AaLogicalAnd);
        else
            writer.write(itanium::OperatorName::OoLogicalOr);
        expression(e.left());
        expression(e.right());
        return;
    default:
        break;
    }
    if (e.kind() == ExpressionKind::TemplateParameterValue) {
        writer.write(itanium::Terminal::TTemplateParam);
        writer.ordinal_underscore(e.template_parameter().index);
        return;
    }
    if (e.kind() == ExpressionKind::Literal) {
        expr_primary(e.type(), e.value());
        return;
    }
    if (e.kind() == ExpressionKind::Conversion) {
        expression(e.operand());
        return;
    }
    if (!encodable_expression(e) && !encodable_constraint(context, e)) {
        context.not_yet(e.where(), "abi:mangle.expression",
                        "this expression in a mangled name");
        return;
    }
    static constexpr auto binary = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::MlMultiply,
        itanium::OperatorName::DvDivide,
        itanium::OperatorName::RmRemainder,
        itanium::OperatorName::PlPlus,
        itanium::OperatorName::MiMinus,
        itanium::OperatorName::LsLeftShift,
        itanium::OperatorName::RsRightShift,
        itanium::OperatorName::LtLess,
        itanium::OperatorName::GtGreater,
        itanium::OperatorName::LeLessEqual,
        itanium::OperatorName::GeGreaterEqual,
        itanium::OperatorName::EqEqual,
        itanium::OperatorName::NeNotEqual,
        itanium::OperatorName::AnBitwiseAnd,
        itanium::OperatorName::EoExclusiveOr,
        itanium::OperatorName::OrBitwiseOr,
    });
    static constexpr auto unary = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::PsUnaryPlus,
        itanium::OperatorName::NgNegate,
        itanium::OperatorName::NtLogicalNot,
        itanium::OperatorName::CoComplement,
    });
    if (e.kind() == ExpressionKind::Binary) {
        writer.write(binary[static_cast<uint32_t>(e.binary_operator())]);
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
    if (e.kind() == ExpressionKind::Unary) {
        writer.write(unary[static_cast<uint32_t>(e.unary_operator())]);
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
    switch (e.dependent_form()) {
    case DependentForm::Binary:
        writer.write(binary[e.dependent_operator()]);
        break;
    case DependentForm::Unary:
        writer.write(unary[e.dependent_operator()]);
        break;
    case DependentForm::Logical:
        if (e.dependent_operator() == 1)
            writer.write(itanium::OperatorName::AaLogicalAnd);
        else
            writer.write(itanium::OperatorName::OoLogicalOr);
        break;
    default:
        writer.write(itanium::OperatorName::QuConditional);
        break;
    }
    for (Expression operand : e.operands())
        expression(operand);
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <nested-name>
 *            ::= <unscoped-name>
 *            ::= <unscoped-template-name> <template-args>
 *            ::= <local-name>
 *
 * a member of the global namespace or of ::std is an <unscoped-name>, of
 * another namespace a <nested-name>
 */
void Mangler::name(Declaration entity, Optional<Specialization> dependent)
{
    Scope region = entity.scope();
    if (auto local = entity.local_type())
        local_name(entity, *local, dependent);
    else if (region.is_global() || is_std(region))
        unscoped_name(entity, dependent);
    else
        nested_name(entity, dependent);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-name> ::= <unqualified-name>
 *                     ::= St <unqualified-name>   # ::std::
 */
void Mangler::unscoped_name(Declaration entity,
                            Optional<Specialization> dependent)
{
    if (is_std(entity.scope()))
        writer.write(itanium::Terminal::StStdPrefix);
    entity_name(entity, dependent);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-template-name> <template-args>
 *     <template-prefix> <template-args>
 *
 * a class template specialization's name: the template's (a
 * substitution candidate, [abi:mangling-compression]) and its arguments;
 * another entity's <unqualified-name>
 */
void Mangler::entity_name(Declaration entity,
                          Optional<Specialization> dependent)
{
    Optional<Specialization> specialization = dependent;
    if (auto c = entity.as_class(); c && !specialization)
        specialization = c->specialization();
    if (!specialization) {
        unqualified_name(entity);
        return;
    }
    Template of = specialization->of();
    if (!substitution(of)) {
        unqualified_name(entity);
        candidates.append({.declaration = of.index()});
    }
    template_args(*specialization);
}

/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *
 * the <CV-qualifiers> and <ref-qualifier> of a non-static member function
 */
void Mangler::nested_name(Declaration entity,
                          Optional<Specialization> dependent)
{
    writer.write(itanium::Terminal::NNestedName);
    if (auto function = entity.as_function();
        function && function->object_class()) {
        cv_qualifiers(function->object_qualifiers());
        ref_qualifier(function->ref_qualifier());
    }
    if (auto owner = entity.scope().owner())
        prefix(*owner);
    entity_name(entity, dependent);
    writer.write(itanium::Terminal::EEnd);
}

/*
 * [abi:mangle.name]:
 *
 *     <prefix> ::= <unqualified-name>
 *              ::= <prefix> <unqualified-name>
 *              ::= <substitution>
 *
 * the namespaces and classes around the entity, outermost first; ::std is
 * the <substitution> St ([abi:mangling-compression]).  An inline namespace
 * is written as any other.  Each prefix is a substitution candidate: one
 * written before is its <substitution>.
 */
void Mangler::prefix(Declaration enclosing)
{
    Scope region = enclosing.scope();
    if (is_std(enclosing)) {
        writer.write(itanium::Terminal::StStdPrefix);
        return;
    }
    if (substitution(enclosing))
        return;
    /* (a class of a block: relative to the function) */
    if (auto owner = region.owner(); owner && !region.is_global())
        prefix(*owner);
    entity_name(enclosing);
    candidates.append({.declaration = enclosing.index()});
}

/*
 * [abi:mangling-compression]:
 *
 *     <substitution> ::= S_
 *                    ::= S <seq-id> _
 *
 * "Logically, the substitutable components of a mangled name are
 * considered left-to-right ... each component is numbered": the first is
 * S_, the next S0_
 */
bool Mangler::substitution(Declaration entity)
{
    /* (its number: the candidates before it) */
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (!candidate.is_type && candidate.declaration == entity.index()) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    return false;
}

/* (the types of one storage are interned: equal types are one stored
   value) */
bool Mangler::substitution(Type written)
{
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.is_type && candidate.type == written.stored()) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    return false;
}

/* [abi:mangling-compression]: "<substitution> ::= St # ::std::" */
bool Mangler::is_std(Scope region) const
{
    auto owner = region.owner();
    return owner && is_std(*owner);
}

bool Mangler::is_std(Declaration entity) const
{
    if (!entity.as_namespace() || !entity.scope().is_global())
        return false;
    size_t length = 0;
    if (entity.name() == Name(0))
        return false;
    const char *spelled = context.spelling(entity.name(), &length);
    return length == 3 && !memcmp(spelled, "std", 3);
}

/* the name of the first named data member of the anonymous union `c`, one of
   an anonymous struct or union in it in its place */
static Optional<Name> first_member_name(Class c)
{
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (!(member->name() == Name(0)))
            return member->name();
        if (auto inner = member->anonymous_class())
            if (auto name = first_member_name(*inner))
                return name;
    }
    return none_value;
}

/*
 * [abi:mangle.name]:
 *
 *     <unqualified-name> ::= <operator-name> [<abi-tags>]
 *                        ::= <ctor-dtor-name>
 *                        ::= <source-name>
 *                        ::= <unnamed-type-name>
 *                        ::= DC <source-name>+ E
 *
 * a name that is an identifier: <source-name>; [impl.clang] (and GCC):
 * L before the name of a function or variable of internal linkage, so
 * that it differs from an external one of another unit
 */
void Mangler::unqualified_name(Declaration entity)
{
    /* [abi:mangling-special-ctor-dtor]: "<ctor-dtor-name> ::= C1  #
       complete object constructor ::= C2  # base object constructor" */
    if (entity.name().is_constructor()) {
        Function inherited = *entity.as_function();
        while (auto from = inherited.inherited_from())
            inherited = *from;
        /* "::= CI1 <base class type>", "::= CI2 <base class type>": the
           class that declares the inherited one */
        if (Declaration(inherited) != entity) {
            if (complete_constructor)
                writer.write(
                    itanium::Terminal::CI1CompleteInheritingConstructor);
            else
                writer.write(itanium::Terminal::CI2BaseInheritingConstructor);
            type(Type::of_class(*inherited.object_class()));
            return;
        }
        if (complete_constructor)
            writer.write(itanium::Terminal::C1CompleteConstructor);
        else
            writer.write(itanium::Terminal::C2BaseConstructor);
        return;
    }
    /* "::= D1  # complete object destructor ::= D2  # base object
       destructor" */
    if (entity.name().is_destructor()) {
        if (deleting_destructor)
            writer.write(itanium::Terminal::D0DeletingDestructor);
        else if (complete_constructor)
            writer.write(itanium::Terminal::D1CompleteDestructor);
        else
            writer.write(itanium::Terminal::D2BaseDestructor);
        return;
    }
    /* [abi:mangle.name], [impl.clang]: an unnamed namespace's name */
    if (entity.as_namespace() && entity.name() == Name(0)) {
        writer.source_name(unnamed_namespace.data(),
                           unnamed_namespace.size() - 1);
        return;
    }
    if ((entity.as_class() || entity.as_enumeration()) &&
        entity.name() == Name(0)) {
        unnamed_type_name(entity);
        return;
    }
    /* [impl.clang]: L for one declared so, not for a member of an unnamed
       namespace, an operator or an anonymous union's variable */
    bool internal = entity.declared_internal();
    if (auto t = entity.as_template())
        if (auto pattern = t->pattern())
            internal = pattern->declared_internal();
    bool plain = !entity.name().is_operator() &&
                 !(entity.as_variable() && entity.name() == Name(0));
    if (internal && plain && !entity.scope().in_unnamed_namespace())
        writer.write(itanium::Terminal::LInternalLinkage);
    /* [abi:mangling-operator]: "<operator-name>": an operator function's
       name, by its operator and (of + - * &) whether it is unary */
    if (entity.name().is_operator()) {
        writer.write(operator_name(*entity.as_function()));
        return;
    }
    /* "::= cv <type>  # (cast)", the type converted to */
    if (entity.name().is_conversion()) {
        writer.write(itanium::Terminal::CvCast);
        type(entity.as_function()->declared_return_type());
        return;
    }
    /* [abi:mangle.name]: "<unqualified-name> ::= DC <source-name>+ E", the
       variable of a structured binding declaration: its bindings' names,
       declared after it */
    if (entity.as_variable() && !entity.as_variable()->binding()) {
        bool bindings = false;
        for (Declaration next : entity.scope().members_after(entity)) {
            auto variable = next.as_variable();
            if (!variable || !variable->binding())
                break;
            if (!bindings)
                writer.write(itanium::Terminal::DCStructuredBinding);
            bindings = true;
            source_name(next.name());
        }
        if (bindings) {
            writer.write(itanium::Terminal::EEnd);
            return;
        }
    }
    /* [impl.clang]: an anonymous union variable has its first named member's
       name */
    if (auto variable = entity.as_variable();
        variable && entity.name() == Name(0)) {
        auto union_ = variable->type().as_class();
        Optional<Name> first;
        if (union_ && union_->anonymous_object())
            first = first_member_name(*union_);
        if (first) {
            source_name(*first);
            return;
        }
    }
    if (entity.name() == Name(0)) {
        context.not_yet(entity.where(), "abi:mangling-unnamed",
                        "an unnamed class or enumeration in a mangled name");
        return;
    }
    source_name(entity.name());
}

/* [abi:mangling.named]: "<unnamed-type-name> ::= Ut [ <nonnegative number> ]
   _", numbered in its class or function; [impl.clang]: one of this
   translation unit alone is $_N, in the order symbols name them */
void Mangler::unnamed_type_name(Declaration entity)
{
    Scope in = entity.scope();
    if (in.kind() == ScopeKind::Namespace ||
        (in.is_block() && has_local_symbol(entity))) {
        /* (`$_` and at most ten digits) */
        std::array<char, 16> spelled{'$', '_'};
        size_t length = 2;
        uint32_t number = context.unit_number(entity);
        uint32_t scale = 1;
        while (number / scale >= 10)
            scale *= 10;
        for (; scale; scale /= 10)
            spelled[length++] = static_cast<char>('0' + number / scale % 10);
        writer.source_name(spelled.data(), length);
        return;
    }
    uint64_t before = 0;
    if (in.is_block()) {
        writer.write(itanium::Terminal::UtUnnamedType);
        writer.ordinal_underscore(context.local_number(entity, false));
        return;
    }
    for (Declaration other : in) {
        if (other == entity)
            break;
        if (other.name() == Name(0) &&
            (other.as_class() || other.as_enumeration()))
            before++;
    }
    writer.write(itanium::Terminal::UtUnnamedType);
    writer.ordinal_underscore(before);
}

/* the <operator-name> of the operator function `f`: the row of
   operators.inc of its operator and operand count (the object operand of
   a non-static member function counted); () and [] by their first
   token */
itanium::OperatorName Mangler::operator_name(Function f)
{
    struct Row {
        itanium::OperatorName name;
        uint32_t arity;
        PreprocessingOpOrPunc token;
    };
    static constexpr auto rows = std::to_array<Row>({
    // NOLINTNEXTLINE(cppcoreguidelines-macro-usage): operators.inc's rows
#define ITANIUM_OPERATOR(name, code, arity, token)                             \
    {itanium::OperatorName::name, arity, PreprocessingOpOrPunc::token},
#include "frontend/itanium/operators.inc"
#undef ITANIUM_OPERATOR
    });
    uint32_t operands = f.parameters().size();
    if (f.member_of() && !f.is_static_member())
        operands++;
    PreprocessingOpOrPunc token = f.name().operator_token();
    Optional<itanium::OperatorName> any;
    for (const Row &row : rows) {
        if (row.token != token)
            continue;
        if (row.arity == operands)
            return row.name;
        if (!any)
            any = row.name;
    }
    if (!any)
        VBUG("an operator function of no operator name");
    return *any;
}

/*
 * [abi:mangle.name]:
 *
 *     <source-name> ::= <positive length number> <identifier>
 */
void Mangler::nested_prefix(Type qualifier)
{
    if (auto inner = qualifier.as_dependent_name()) {
        nested_prefix(inner->qualifier);
        source_name(inner->name);
        return;
    }
    type(qualifier);
}

void Mangler::source_name(Name identifier)
{
    size_t length = 0;
    const char *spelled = context.spelling(identifier, &length);
    writer.source_name(spelled, length);
}

/*
 * [abi:mangle.function-type]:
 *
 *     <bare-function-type> ::= <signature type>+
 *
 * "the types of the function's parameters ... When the function takes no
 * parameters, ... a single v is used."  The return type is not encoded for
 * a function that is no template.
 */
void Mangler::bare_function_type(Function function)
{
    ParameterList parameters = function.parameters();
    if (parameters.empty() && !parameters.variadic()) {
        writer.write(itanium::Builtin::Void);
        return;
    }
    /* [abi:mangle.function-type]: "cv-qualifiers ... on parameter types
       are not part of the function type" ([dcl.fct]/5) */
    for (Parameter parameter : parameters)
        type(parameter.type.unqualified());
    /* [abi:mangling-builtin]: "<builtin-type> ::= z  # ellipsis" */
    if (parameters.variadic())
        writer.write(itanium::Terminal::ZEllipsis);
}

/* [abi:mangling-builtin]: the code of a fundamental type sema2 declares
   ([dcl.type.simple] Table 14) */
static itanium::Builtin builtin(FundamentalType which)
{
    switch (which) {
    case FundamentalType::Void:
        return itanium::Builtin::Void;
    case FundamentalType::WcharT:
        return itanium::Builtin::WcharT;
    case FundamentalType::Bool:
        return itanium::Builtin::Bool;
    case FundamentalType::Char:
        return itanium::Builtin::Char;
    case FundamentalType::SignedChar:
        return itanium::Builtin::SignedChar;
    case FundamentalType::UnsignedChar:
        return itanium::Builtin::UnsignedChar;
    case FundamentalType::ShortInt:
        return itanium::Builtin::ShortInt;
    case FundamentalType::UnsignedShortInt:
        return itanium::Builtin::UnsignedShortInt;
    case FundamentalType::Int:
        return itanium::Builtin::Int;
    case FundamentalType::UnsignedInt:
        return itanium::Builtin::UnsignedInt;
    case FundamentalType::LongInt:
        return itanium::Builtin::LongInt;
    case FundamentalType::UnsignedLongInt:
        return itanium::Builtin::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return itanium::Builtin::LongLongInt;
    case FundamentalType::UnsignedLongLongInt:
        return itanium::Builtin::UnsignedLongLongInt;
    /* [ext:gnu_int128] */
    case FundamentalType::Int128:
        return itanium::Builtin::Int128;
    case FundamentalType::UnsignedInt128:
        return itanium::Builtin::UnsignedInt128;
    case FundamentalType::Float:
        return itanium::Builtin::Float;
    case FundamentalType::Double:
        return itanium::Builtin::Double;
    case FundamentalType::LongDouble:
        return itanium::Builtin::LongDouble;
    /* [ext:clang_float16]: DF16_ (Itanium's DF <number> _) and DF16b */
    case FundamentalType::Float16:
        return itanium::Builtin::Float16;
    case FundamentalType::Bfloat16:
        return itanium::Builtin::Bfloat16;
    /* [ext:gnu_float128] */
    case FundamentalType::Float128:
        return itanium::Builtin::Float128;
    case FundamentalType::Char32T:
        return itanium::Builtin::Char32T;
    case FundamentalType::Char16T:
        return itanium::Builtin::Char16T;
    case FundamentalType::Char8T:
        return itanium::Builtin::Char8T;
    case FundamentalType::StdNullptrT:
        return itanium::Builtin::StdNullptrT;
    default:
        VBUG("a fundamental type Table 14 has no row of");
    }
}

/*
 * [abi:mangling-type]:
 *
 *     <type> ::= <builtin-type>
 *            ::= <qualified-type>
 *            ::= <function-type>
 *            ::= <class-enum-type>
 *            ::= <array-type>
 *            ::= P <type>        # pointer
 *            ::= R <type>        # l-value reference
 *            ::= O <type>        # r-value reference (C++11)
 *            ::= <substitution>
 *
 * [abi:mangle.qualified-type]:
 *
 *     <qualified-type> ::= <qualifiers> <type>
 *     <CV-qualifiers> ::= [r] [V] [K]
 *
 * [abi:mangling-compression]: "<builtin-type> is not a substitution
 * candidate"; every other type is, once written, its parts first: a
 * cv-qualified type after its unqualified one.  [abi:mangling.named]:
 * "<class-enum-type> ::= <name>"; a class type is the candidate of its
 * declaration, as when it is a prefix.  An array's cv-qualifiers are its
 * element's ([basic.type.qualifier]/3).
 */
void Mangler::type(Type written)
{
    CvQualifiers cv = written.qualifiers();
    bool qualified = cv.any() && !written.as_array();
    /* [abi:mangling-builtin]: Da is auto, Dc is decltype(auto) */
    if (written.is_placeholder() && !qualified) {
        writer.write(itanium::Terminal::DaAutoType);
        return;
    }
    if (written.is_decltype_auto() && !qualified) {
        writer.write(itanium::Terminal::DcDecltypeAutoType);
        return;
    }
    if (written.form() == TypeForm::Fundamental && !qualified) {
        writer.write(builtin(written.fundamental_type()));
        return;
    }
    if ((written.form() == TypeForm::Class ||
         written.form() == TypeForm::Enumeration) &&
        !qualified) {
        Optional<Declaration> named;
        if (auto class_ = written.as_class())
            named = *class_;
        if (auto enumeration = written.as_enumeration())
            named = *enumeration;
        if (substitution(*named))
            return;
        name(*named);
        candidates.append({.declaration = named->index()});
        return;
    }
    if (substitution(written))
        return;
    if (qualified) {
        cv_qualifiers(cv);
        type(written.unqualified());
    } else {
        compound_type(written);
    }
    candidates.append({.is_type = true, .type = written.stored()});
}

/* the <type> of an unqualified compound type, its own production */
void Mangler::compound_type(Type written)
{
    if (auto pointer = written.as_pointer()) {
        writer.write(itanium::Terminal::PPointer);
        type(pointer->pointee());
        return;
    }
    /* [abi:mangle.pointer-to-member-type]:
     *
     *     <pointer-to-member-type> ::= M <class type> <member type>
     */
    if (auto member = written.as_member_pointer()) {
        writer.write(itanium::Terminal::MPointerToMember);
        type(member->class_type());
        /* [abi:mangling-compression]: a non-static member function's type
           is another component than a function's that looks the same: it is
           numbered, and never written as a substitution ([impl.clang]) */
        if (member->member_type().as_function_type()) {
            compound_type(member->member_type());
            candidates.append({});
            return;
        }
        type(member->member_type());
        return;
    }
    /* [abi:mangling-type]: "<type> ::= C <type>  # complex pair (C99)" */
    if (auto complex = written.as_complex()) {
        writer.write(itanium::Terminal::CComplexPair);
        type(complex->part());
        return;
    }
    if (auto reference = written.as_reference()) {
        if (reference->is_lvalue())
            writer.write(itanium::Terminal::RLvalueReference);
        else
            writer.write(itanium::Terminal::ORvalueReference);
        type(reference->referred());
        return;
    }
    /* [abi:mangle.array-type]:
     *
     *     <array-type> ::= A [<array bound number>] _ <element type>
     *                  ::= A <instantiation-dependent array bound expression> _ <element type>
     *
     * (a value-dependent bound as its expression, a template parameter
     * T_: context/encodable.h's, checked where the template is declared)
     */
    if (auto array = written.as_array()) {
        writer.write(itanium::Terminal::AArrayType);
        if (array->has_dependent_bound())
            expression(context.expression(array->dependent_bound()));
        else if (array->has_bound())
            writer.number(array->bound());
        writer.write(itanium::Terminal::Underscore);
        type(array->element());
        return;
    }
    if (auto function = written.as_function_type()) {
        function_type(*function);
        return;
    }
    /* [abi:mangle.template-param]:
     *
     *     <template-param> ::= T_       # first template parameter
     *                      ::= T <parameter-2 non-negative number> _
     */
    if (auto position = written.as_template_parameter()) {
        writer.write(itanium::Terminal::TTemplateParam);
        writer.ordinal_underscore(position->index);
        return;
    }
    /* [abi:mangling.named]: "<class-enum-type> ::= <name>", a dependent
       simple-template-id's the template's name and its arguments */
    if (auto specialization = written.as_dependent_specialization()) {
        Specialization s = context.specialization(*specialization);
        name(s.of(), s);
        return;
    }
    /* [abi:mangle.name]: "<nested-name> ::= N <prefix>
       <unqualified-name> E", "<prefix> ::= <template-param>" (and a
       dependent template-id's class, its <template-prefix> and
       <template-args>): typename T::type is NT_4typeE */
    if (auto dependent = written.as_dependent_name()) {
        writer.write(itanium::Terminal::NNestedName);
        nested_prefix(dependent->qualifier);
        source_name(dependent->name);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    /* [abi:mangling-type]: "<type> ::= u <source-name> [<template-args>]"
       (clang's, of a transformation) */
    if (auto made = written.as_transformation()) {
        writer.write(itanium::Terminal::UVendorType);
        const char *keyword =
            type_transformation_names[static_cast<size_t>(made->which)];
        writer.source_name(keyword, strlen(keyword));
        writer.write(itanium::Terminal::ITemplateArgs);
        type(made->operand);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    VBUG("a compound type the mangler has no production for");
}

/*
 * [abi:mangle.function-type]:
 *
 *     <function-type> ::= [<CV-qualifiers>] [<exception-spec>] [Dx] F [Y] <bare-function-type> [<ref-qualifier>] E
 *     <exception-spec> ::= Do
 *
 * "the return type ... is the first <type> of the <bare-function-type>"
 * of a function type; no parameters is v, the ellipsis z; Do a
 * non-throwing exception specification
 */
void Mangler::function_type(FunctionType function)
{
    /* [abi:mangle.function-type]: "<CV-qualifiers>, if present, are ...
       of the implicit object parameter's", and the ref-qualifier last */
    FunctionQualifiers of = function.qualifiers();
    cv_qualifiers(of.cv);
    if (of.non_throwing)
        writer.write(itanium::Terminal::DoNonThrowing);
    writer.write(itanium::Terminal::FFunctionType);
    type(function.return_type());
    FunctionType::ParameterTypes parameters = function.parameter_types();
    if (parameters.empty() && !function.is_variadic())
        writer.write(itanium::Builtin::Void);
    for (Type parameter : parameters)
        type(parameter);
    if (of.variadic)
        writer.write(itanium::Terminal::ZEllipsis);
    ref_qualifier(of.ref);
    writer.write(itanium::Terminal::EEnd);
}

/* [abi:mangle.qualified-type]: <CV-qualifiers> ::= [r] [V] [K] */
void Mangler::cv_qualifiers(CvQualifiers cv)
{
    if (cv.restrict_)
        writer.write(itanium::Terminal::RRestrictQualifier);
    if (cv.volatile_)
        writer.write(itanium::Terminal::VVolatileQualifier);
    if (cv.const_)
        writer.write(itanium::Terminal::KConstQualifier);
}

/* [abi:mangle.name]: "<ref-qualifier> ::= R # & ref-qualifier ::= O #
   && ref-qualifier" */
void Mangler::ref_qualifier(RefQualifier ref)
{
    if (ref == RefQualifier::Lvalue)
        writer.write(itanium::Terminal::RLvalueReference);
    if (ref == RefQualifier::Rvalue)
        writer.write(itanium::Terminal::ORvalueReference);
}

} // namespace cplusplus::sema2
