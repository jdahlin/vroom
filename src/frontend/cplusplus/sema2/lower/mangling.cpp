/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"
#include "../context/restore.h"
#include "../context/encodable.h"
#include "../model/type-trait.h"

#include "common/fail.h"
#include "frontend/cplusplus/print.h"

#include <array>
#include <ranges>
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
    if (auto closure = local_closure(c))
        function_scope(*closure->context()->as_function());
    writer.write(itanium::Terminal::NNestedName);
    prefix(c);
    writer.write(variant);
    writer.write(itanium::Terminal::EEnd);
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
void Mangler::special_symbol(itanium::Terminal which, Type of)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(which);
    type(of);
}

void Mangler::type_name(Type of)
{
    type(of);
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
    function_scope(function);
    unqualified_name(entity);
    if (earlier)
        writer.discriminator(earlier - 1);
}

/* Z <function encoding> E */
void Mangler::function_scope(Function function)
{
    writer.write(itanium::Terminal::ZLocalName);
    /* [impl.clang] (and GCC): main's encoding is its name alone, as its
       symbol is ([abi:mangling-structure] exempts it): _ZZ4mainE1k */
    /* [impl.clang]: a constructor's or destructor's is the complete object
       one's, whichever it is in */
    Restore<bool> complete(complete_constructor, true);
    if (function.is_main())
        name(function);
    else
        encoding(function);
    writer.write(itanium::Terminal::EEnd);
}

/* whether two types are written alike: the same type, or template
   parameters of one index ([abi:mangle.template-param]: <template-param>
   has no depth, and the parameters of a generic lambda in a template's
   instantiation follow none of the template's), through pointers,
   references and arrays */
static bool written_alike(Type a, Type b)
{
    if (a == b)
        return true;
    if (!(a.qualifiers() == b.qualifiers()) || !a.is_dependent() ||
        !b.is_dependent())
        return false;
    if (auto x = a.as_reference()) {
        auto y = b.as_reference();
        return y && x->is_lvalue() == y->is_lvalue() &&
               written_alike(x->referred(), y->referred());
    }
    if (auto x = a.as_pointer()) {
        auto y = b.as_pointer();
        return y && written_alike(x->pointee(), y->pointee());
    }
    if (auto x = a.as_array()) {
        auto y = b.as_array();
        return y && x->has_bound() && y->has_bound() &&
               x->bound() == y->bound() &&
               written_alike(x->element(), y->element());
    }
    /* (an array's cv-qualifiers are its elements') */
    if (b.as_array())
        return false;
    auto p = a.unqualified().as_template_parameter();
    auto q = b.unqualified().as_template_parameter();
    return p && q && p->index == q->index;
}

Optional<Closure> Mangler::local_closure(Declaration entity)
{
    Optional<Declaration> at = entity;
    while (at) {
        if (auto c = at->as_class(); c && c->is_closure()) {
            Closure closure = *c->closure();
            auto context = closure.context();
            if (context && context->as_function())
                return closure;
        }
        Scope region = at->scope();
        while (region.is_template_parameters())
            region = *region.enclosing();
        at = region.owner();
    }
    return none_value;
}

/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *
 * [abi:closure-types]:
 *
 *     <local-name> ::= Z <function encoding> Ed [ <parameter number> ] _ <entity name>
 *
 * of a closure type of the function, or a member of one
 */
void Mangler::local_name(Closure closure, Declaration entity,
                         Optional<Specialization> dependent)
{
    function_scope(*closure.context()->as_function());
    if (uint32_t parameter = closure.default_argument_of()) {
        writer.write(itanium::Terminal::DDefaultArgument);
        if (parameter > 1)
            writer.number(parameter - 2);
        writer.write(itanium::Terminal::Underscore);
    }
    if (entity == Declaration(closure.type()))
        entity_name(entity, dependent);
    else
        nested_name(entity, dependent);
}

static bool same_signature(Closure a, Closure b)
{
    ParameterList x = a.call_function()->parameters();
    ParameterList y = b.call_function()->parameters();
    if (x.size() != y.size() || x.variadic() != y.variadic())
        return false;
    bool alike = true;
    for (auto [p, q] : std::views::zip(x, y))
        alike =
            alike && written_alike(p.type.unqualified(), q.type.unqualified());
    return alike;
}

/*
 * [abi:closure-types]:
 *
 *     <closure-type-name> ::= Ul <lambda-sig> E [ <nonnegative number> ] _
 *     <lambda-sig> ::= <parameter type>+
 *
 * "The number is omitted for the first closure type with a given
 * <lambda-sig> in a given context; it is n-2 for the nth closure type (in
 * lexical order) with that same <lambda-sig> and context."; [impl.clang]:
 * one unique to the translation unit is the <source-name> $_N, and a
 * generic lambda's <lambda-sig> begins with its written template
 * parameters' <template-param-decl>s
 */
void Mangler::closure_type_name(Closure closure)
{
    if (!context.closure_numbered(closure)) {
        names_unit_local = true;
        OwnedBuffer written;
        print(written.get(), "$_",
              static_cast<unsigned long long>(
                  context.unit_closure_number(closure)));
        writer.source_name(written.data(), written.size());
        return;
    }
    /* [impl.clang] (the ABI's later <closure-prefix>): in the initializer of
       a variable or data member, its name and M */
    if (auto entity = closure.context(); !entity->as_function()) {
        source_name(entity->name());
        writer.write(itanium::Terminal::MClosurePrefix);
        candidates.append({.declaration = entity->index()});
    }
    writer.write(itanium::Terminal::UlClosureType);
    if (auto generic = closure.call_operator()->as_template())
        for (uint32_t i = 0; i < generic->parameter_count(); i++) {
            TemplateParameter parameter = generic->parameter(i);
            if (parameter.invented)
                continue;
            if (parameter.pack)
                writer.write(itanium::Terminal::TpPackParameterDecl);
            if (parameter.kind == TemplateParameterKind::Type) {
                writer.write(itanium::Terminal::TyTypeParameterDecl);
            } else {
                writer.write(itanium::Terminal::TnNonTypeParameterDecl);
                type(context.bound_type(parameter.type));
            }
        }
    bare_function_type(*closure.call_function());
    writer.write(itanium::Terminal::EEnd);
    uint64_t earlier = 0;
    for (auto other = closure.previous(); other; other = other->previous())
        if (other->default_argument_of() == closure.default_argument_of() &&
            other->call_operator() && same_signature(*other, closure))
            earlier++;
    if (earlier)
        writer.number(earlier - 1);
    writer.write(itanium::Terminal::Underscore);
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
            specialization_encoding(*specialization, *function);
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
    if (auto function = entity.as_function()) {
        enable_if_qualifier(*function);
        bare_function_type(*function);
    }
}

/* [abi:mangling-operator]: the code of a built-in binary operator */
static itanium::OperatorName binary_operator(BinaryOperator op)
{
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
        itanium::OperatorName::SsThreeWayCompare,
    });
    return binary[static_cast<uint32_t>(op)];
}

static itanium::OperatorName unary_operator(UnaryOperator op)
{
    static constexpr auto unary = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::PsUnaryPlus,
        itanium::OperatorName::NgNegate,
        itanium::OperatorName::NtLogicalNot,
        itanium::OperatorName::CoComplement,
    });
    return unary[static_cast<uint32_t>(op)];
}

/* [impl.clang]: <type-qualifier> ::= U <source-name> <template-args>: a
   function's enable_if conditions as they are written, each a
   <template-arg>, between its <name> and its <bare-function-type> */
void Mangler::enable_if_qualifier(Function f)
{
    Optional<EnableIfIndex> at = f.declared_parameters().conditions;
    if (!at)
        return;
    /* (a condition names functions, which may have their own) */
    Restore<Optional<Function>> outer(condition_of, f);
    /* ([impl.clang]: what one names does not give the function internal
       linkage) */
    Restore<bool> named_before(names_unit_local, names_unit_local);
    writer.write(itanium::Terminal::UVendorQualifier);
    writer.write(itanium::Terminal::A9enableIfAttribute);
    writer.write(itanium::Terminal::ITemplateArgs);
    for (; at; at = context.enable_if(*at).next) {
        const EnableIf &one = context.enable_if(*at);
        if (one.dependent) {
            context.not_yet(f.where(), "abi:mangle.expression",
                            "a dependent enable_if condition in a mangled "
                            "name");
            return;
        }
        Expression e = context.expression(one.condition);
        if (is_condition_primary(e)) {
            condition(e);
            continue;
        }
        writer.write(itanium::Terminal::XTemplateArgExpression);
        condition(e);
        writer.write(itanium::Terminal::EEnd);
    }
    writer.write(itanium::Terminal::EEnd);
}

/* what the source wrote, without the implicit conversions around it */
static Expression as_written(Expression e)
{
    while (e.kind() == ExpressionKind::LvalueToRvalue ||
           (e.kind() == ExpressionKind::Conversion &&
            e.written_cast() == WrittenCast::Implicit))
        e = e.operand();
    return e;
}

/* an <expr-primary>, which needs no X ... E around it */
bool Mangler::is_condition_primary(Expression e)
{
    e = as_written(e);
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        return true;
    case ExpressionKind::Name:
        return e.named().scope().kind() != ScopeKind::FunctionParameters;
    default:
        return false;
    }
}

void Mangler::sizeof_value(Expression e, Type type)
{
    uint64_t value = e.value();
    if (type.representation() == FundamentalType::Bool)
        value = static_cast<uint64_t>(value != 0);
    expr_primary(type, value);
}

/* [impl.clang]: an expression of no dependent type, as clang writes it:
   sizeof as its value, of the type an implicit conversion gives it; a
   parameter as one of the outer level ([abi:mangle.function-param]) */
void Mangler::condition(Expression converted)
{
    Expression e = as_written(converted);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        if (e.literal_category() == LiteralCategory::Pointer) {
            writer.write(itanium::Terminal::LExprPrimary);
            writer.write(itanium::Builtin::StdNullptrT);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        if (!encodable_expression(e))
            break;
        expr_primary(e.type(), e.value());
        return;
    case ExpressionKind::Enumerator:
        expr_primary(e.type(), e.value());
        return;
    /* [abi:expressions]: a cast, cv of the notations without a name */
    case ExpressionKind::Conversion: {
        itanium::Terminal cast = itanium::Terminal::CvCast;
        if (e.written_cast() == WrittenCast::Static)
            cast = itanium::Terminal::ScStaticCast;
        else if (e.written_cast() != WrittenCast::Notation &&
                 e.written_cast() != WrittenCast::Functional)
            break;
        writer.write(cast);
        type(e.type());
        /* (a sizeof in it is converted by it) */
        if (Expression inner = as_written(e.operand());
            inner.kind() == ExpressionKind::SizeOf) {
            sizeof_value(inner, e.type());
            return;
        }
        condition(e.operand());
        return;
    }
    /* (. alone: sema2 has no -> left) */
    case ExpressionKind::Member:
        if (as_written(e.object()).kind() == ExpressionKind::Indirection)
            break;
        writer.write(itanium::Terminal::DtMemberAccess);
        condition(e.object());
        source_name(e.accessed_member().name());
        return;
    case ExpressionKind::SizeOf: {
        /* (the innermost conversion's) */
        Type type = e.type();
        for (Expression at = converted; !(at == e); at = at.operand())
            type = at.type();
        sizeof_value(e, type);
        return;
    }
    case ExpressionKind::Name:
        if (e.named().scope().kind() == ScopeKind::FunctionParameters) {
            parameter(*e.named().as_variable());
            return;
        }
        writer.write(itanium::Terminal::LExprPrimary);
        mangled_name(e.named());
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Binary:
        writer.write(binary_operator(e.binary_operator()));
        condition(e.left());
        condition(e.right());
        return;
    case ExpressionKind::Unary:
        writer.write(unary_operator(e.unary_operator()));
        condition(e.operand());
        return;
    case ExpressionKind::Logical:
        if (e.is_logical_and())
            writer.write(itanium::OperatorName::AaLogicalAnd);
        else
            writer.write(itanium::OperatorName::OoLogicalOr);
        condition(e.left());
        condition(e.right());
        return;
    case ExpressionKind::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        for (Expression operand : e.operands())
            condition(operand);
        return;
    case ExpressionKind::Comma:
        writer.write(itanium::OperatorName::CmComma);
        condition(e.left());
        condition(e.right());
        return;
    /* (of a sum it may be a subscript, written otherwise) */
    case ExpressionKind::Indirection:
        if (as_written(e.operand()).kind() == ExpressionKind::Binary)
            break;
        writer.write(itanium::OperatorName::DeDereference);
        condition(e.operand());
        return;
    case ExpressionKind::Call:
        /* (a member's callee: other forms; a defaulted argument is none
           written) */
        if (e.called().member_of() ||
            e.arguments().size() != e.called().parameters().size() ||
            e.called().parameters().required() != e.arguments().size())
            break;
        writer.write(itanium::OperatorName::ClCall);
        writer.write(itanium::Terminal::LExprPrimary);
        /* (a function of C language linkage, as a built-in one, has no
           parameter types) */
        if (e.called().builtin() != BuiltinId::None ||
            e.called().has_c_language_linkage()) {
            writer.write(itanium::Terminal::UnderscoreZMangledName);
            source_name(e.called().name());
        } else {
            mangled_name(e.called());
        }
        writer.write(itanium::Terminal::EEnd);
        for (Expression argument : e.arguments())
            condition(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    default:
        break;
    }
    context.not_yet(e.where(), "abi:mangle.expression",
                    "this enable_if condition in a mangled name");
}

/* [abi:mangle.function-param]: fL <L-1> p <top-level CV-qualifiers>
   [<parameter-2 number>] _ */
void Mangler::parameter(Variable of)
{
    uint32_t position = 0;
    for (Parameter each : condition_of->parameters()) {
        if (each.name && *each.name == of.name())
            break;
        position++;
    }
    writer.write(itanium::Terminal::FLOuterFunctionParam);
    writer.number(0);
    writer.write(itanium::Terminal::PParameterOfLevel);
    cv_qualifiers(of.type().qualifiers());
    if (position > 0)
        writer.number(position - 1);
    writer.write(itanium::Terminal::Underscore);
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
void Mangler::specialization_encoding(Specialization specialization,
                                      Function made)
{
    Template of = specialization.of();
    Function pattern = *of.pattern()->as_function();
    /* [impl.clang]: a generic closure type's static __invoke and its
       conversion function are written as specializations of its
       operator() */
    Function named = pattern;
    if (!(made.name() == pattern.name()))
        named = made;
    Scope region = of.scope();
    /* (a generic lambda's operator() in a function) */
    if (auto closure = local_closure(of))
        function_scope(*closure->context()->as_function());
    bool nested = !region.is_global() && !is_std(region);
    if (nested) {
        writer.write(itanium::Terminal::NNestedName);
        /* [abi:mangle.name]: a member function template's
           <CV-qualifiers> */
        if (named.object_class()) {
            cv_qualifiers(named.object_qualifiers());
            ref_qualifier(named.ref_qualifier());
        }
        prefix(*region.owner());
    } else if (is_std(region)) {
        writer.write(itanium::Terminal::StStdPrefix);
    }
    unqualified_name(named);
    /* [abi:mangling-compression]: "<unscoped-template-name>" and
       "<template-prefix>" are substitution candidates */
    candidates.append({.declaration = of.index()});
    /* [impl.clang]: the constraints of a generic lambda's head are part of
       its closure type's name alone */
    Optional<Template> constrained = of;
    if (auto c = pattern.object_class(); c && c->is_closure())
        constrained = none_value;
    template_args(specialization, constrained);
    if (nested)
        writer.write(itanium::Terminal::EEnd);
    enable_if_qualifier(made);
    /* (a generic closure type's: its pattern is the operator()'s) */
    if (named.name().is_conversion() && !pattern.name().is_conversion()) {
        bare_function_type(named);
        return;
    }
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
    if (e.kind() == ExpressionKind::Binary) {
        writer.write(binary_operator(e.binary_operator()));
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
    if (e.kind() == ExpressionKind::Unary) {
        writer.write(unary_operator(e.unary_operator()));
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
    switch (e.dependent_form()) {
    case DependentForm::Binary:
        writer.write(binary_operator(
            static_cast<BinaryOperator>(e.dependent_operator())));
        break;
    case DependentForm::Unary:
        writer.write(
            unary_operator(static_cast<UnaryOperator>(e.dependent_operator())));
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
 * no template, no local entity yet: a member of the global namespace or of
 * ::std is an <unscoped-name>, of another namespace a <nested-name>
 */
void Mangler::name(Declaration entity, Optional<Specialization> dependent)
{
    if (auto closure = local_closure(entity)) {
        local_name(*closure, entity, dependent);
        return;
    }
    Scope region = entity.scope();
    if (auto c = entity.as_class(); c && c->is_closure()) {
        /* (an inline variable's is a member of the <closure-prefix>) */
        auto within = c->closure()->context();
        if (within) {
            nested_name(entity, dependent);
            return;
        }
    }
    if (region.is_global() || is_std(region))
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

/* the region whose owner is the <prefix> of `entity`: of a closure type in
   the initializer of a variable or data member, that one's
   (<closure-prefix>) */
static Scope enclosing_region(Declaration entity)
{
    auto c = entity.as_class();
    if (!c || !c->is_closure())
        return entity.scope();
    auto within = c->closure()->context();
    if (within && !within->as_function())
        return within->scope();
    /* (in a default argument outside a class: no context of its own, so the
       namespace the function's parameters are in) */
    if (entity.scope().kind() == ScopeKind::FunctionParameters)
        return entity.scope().namespace_or_block();
    return entity.scope();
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
    Scope region = enclosing_region(entity);
    if (auto owner = region.owner())
        prefix(*owner);
    else if (!region.is_global())
        local_entity = true;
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
    Scope region = enclosing_region(enclosing);
    if (is_std(enclosing)) {
        writer.write(itanium::Terminal::StStdPrefix);
        return;
    }
    if (substitution(enclosing))
        return;
    /* (a closure type of a function: the <local-name>'s first) */
    bool local = false;
    if (auto c = enclosing.as_class(); c && c->is_closure()) {
        auto within = c->closure()->context();
        local = within && within->as_function();
    }
    if (!region.is_global() && !local && !region.owner()) {
        context.not_yet(enclosing.where(), "abi:mangling-scope",
                        "a local class in a mangled name");
        return;
    }
    if (!region.is_global() && !local)
        prefix(*region.owner());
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

/* a type made of a dependent expression, or that may be: an array's bound,
   a vector's size, a template argument */
static bool may_name_expression(Type type)
{
    while (!type.as_array()) {
        type = type.unqualified();
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        else if (auto reference = type.as_reference())
            type = reference->referred();
        else
            break;
    }
    return type.is_instantiation_dependent() && !type.as_template_parameter();
}

bool Mangler::same_encoding(Type a, Type b)
{
    if (a.qualifiers() != b.qualifiers() || a.form() != b.form())
        return false;
    OwnedBuffer of_a, of_b;
    Mangler first(context, of_a.get());
    first.in_full = true;
    first.type(a);
    Mangler second(context, of_b.get());
    second.in_full = true;
    second.type(b);
    return of_a.size() == of_b.size() &&
           !memcmp(of_a.data(), of_b.data(), of_a.size());
}

/* (the types of one storage are interned: equal types are one stored
   value, but those of an expression, one for each place it is written) */
bool Mangler::substitution(Type written)
{
    if (in_full)
        return false;
    bool dependent = written.is_dependent();
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.is_type &&
            (candidate.type == written.stored() ||
             (dependent &&
              written_alike(context.bound_type(candidate.type), written)))) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    if (!may_name_expression(written))
        return false;
    number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.is_type) {
            Type earlier = context.bound_type(candidate.type);
            if (may_name_expression(earlier) &&
                same_encoding(earlier, written)) {
                writer.substitution(number);
                return true;
            }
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
    if (auto c = entity.as_class(); c && c->is_closure()) {
        closure_type_name(*c->closure());
        return;
    }
    /* [abi:mangle.name], [impl.clang]: an unnamed namespace's name */
    if (entity.as_namespace() && entity.name() == Name(0)) {
        names_unit_local = true;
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
    if (internal && !entity.scope().in_unnamed_namespace())
        names_unit_local = true;
    if (internal && plain && !entity.scope().in_unnamed_namespace())
        writer.write(itanium::Terminal::LInternalLinkage);
    /* [abi:mangling-operator]: "<operator-name>": an operator function's
       name, by its operator and (of + - * &) whether it is unary */
    if (entity.name().is_allocation()) {
        itanium::OperatorName name = itanium::OperatorName::NwNew;
        if (entity.name().is_deallocation() &&
            entity.name().is_array_allocation())
            name = itanium::OperatorName::DaDeleteArray;
        else if (entity.name().is_deallocation())
            name = itanium::OperatorName::DlDelete;
        else if (entity.name().is_array_allocation())
            name = itanium::OperatorName::NaNewArray;
        writer.write(name);
        return;
    }
    /* "::= cv <type>  # (cast)", a conversion function's */
    if (entity.name().is_conversion()) {
        writer.write(itanium::Terminal::CvCast);
        type(converted_type(*entity.as_function()));
        return;
    }
    if (entity.name().is_operator()) {
        writer.write(operator_name(*entity.as_function()));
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

/* the <type> of a conversion function's name; of a template's specialization
   the template's, of a generic closure type's its operator()'s */
Type Mangler::converted_type(Function f)
{
    auto specialization = f.specialization();
    auto of = f.object_class();
    if (!specialization || !of || !of->is_closure())
        return f.declared_return_type();
    Function pattern = *specialization->of().pattern()->as_function();
    /* (a pointer to the function alone: no const of the operator()) */
    FunctionParameters parameters = pattern.declared_parameters();
    parameters.object_cv = {};
    return context.pointer_to(
        context.function_type(pattern.declared_return_type(), parameters));
}

/* [abi:mangling.named]: "<unnamed-type-name> ::= Ut [ <nonnegative number> ]
   _", numbered in its class; [impl.clang]: one of a namespace is unique to
   the translation unit, $_N in the order symbols name them */
void Mangler::unnamed_type_name(Declaration entity)
{
    Scope in = entity.scope();
    if (in.kind() == ScopeKind::Namespace) {
        names_unit_local = true;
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
    /* [abi:mangle.vector-type]:
     *
     *     <type> ::= <vector-type>
     *     <vector-type> ::= Dv <positive dimension number> _ <extended element type>
     *                   ::= Dv [<dimension expression>] _ <element type>
     *
     * (either kind of vector the same, [impl.clang])
     */
    if (auto vector = written.as_vector()) {
        writer.write(itanium::Terminal::DvVector);
        if (vector->has_dependent_size())
            expression(context.expression(vector->dependent_size()));
        else
            writer.number(vector->lanes());
        writer.write(itanium::Terminal::Underscore);
        type(vector->element());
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
