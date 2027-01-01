/*
 * expression.cpp: [expr.pre] the expressions by their form.
 */
module;

#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_class;
import :rules_basic;
import :rules_expression;
import :rules_overload;
import :rules_declaration;
import :context;
import :model;
import :rules_conversion;
import :rules_initialization;
import :rules_statement;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

Analysed<Expression> ExpressionRules::expression(SyntaxElement written)
{
    auto analysed = operand_of_target(written);
    if (analysed && analysed->kind() == ExpressionKind::OverloadSet &&
        !analysed->is_type_dependent())
        return OverloadedAddress(context).without_target(*analysed);
    return analysed;
}

/* [ext:clang_matrix_type]: the types are known, what is done with their
   values is not */
static Checked known_type(Context &context, SyntaxElement written, Expression e)
{
    /* (what a __ptr32 pointer points to has its address space) */
    if (e.type().fundamental_type() != FundamentalType::None &&
        !e.type().qualifiers().space)
        return done;
    if (e.type().matrix_column())
        return context.not_yet(written, "ext:clang_matrix_type",
                               "an expression of matrix type");
    return ExpressionRules::no_narrow_pointer(context,
                                              context.location(written), e);
}

Failed ExpressionRules::narrow_pointer(Context &context, Location at)
{
    return context.not_yet(at, "ext:microsoft_calling_convention",
                           "an expression with a __ptr32 pointer in its "
                           "type");
}

Checked ExpressionRules::no_narrow_pointer(Context &context, Location at,
                                           Expression e)
{
    if (context.involves_narrow_pointer(e.type()))
        return narrow_pointer(context, at);
    return done;
}

/* [ext:microsoft_calling_convention]: one that names a __ptr32 pointer may be
   cast to an integer, as <basetsd.h> does in Ptr32ToPtr */
Analysed<Expression> ExpressionRules::operand_of_cast(SyntaxElement written,
                                                      Type to)
{
    if (!to.is_integral())
        return operand_of_target(written);
    auto analysed = unconverted_operand(written);
    if (analysed && analysed->kind() == ExpressionKind::Name &&
        analysed->type().is_narrow_pointer())
        return analysed;
    return known_operand(written, analysed);
}

Analysed<Expression> ExpressionRules::operand_of_target(SyntaxElement written)
{
    return known_operand(written, unconverted_operand(written));
}

Analysed<Expression>
ExpressionRules::known_operand(SyntaxElement written,
                               Analysed<Expression> analysed)
{
    if (analysed && analysed->kind() == ExpressionKind::Property)
        analysed = property_read(*analysed);
    if (analysed)
        if (Checked known = known_type(context, written, *analysed); !known)
            return known.failure();
    return analysed;
}

Analysed<Expression> ExpressionRules::place_operand(SyntaxElement written)
{
    auto analysed = unconverted_operand(written);
    if (analysed && analysed->kind() == ExpressionKind::OverloadSet &&
        !analysed->is_type_dependent())
        return OverloadedAddress(context).without_target(*analysed);
    if (analysed)
        if (Checked known = known_type(context, written, *analysed); !known)
            return known.failure();
    return analysed;
}

Analysed<Expression> ExpressionRules::unconverted_operand(SyntaxElement written)
{
    using Result = Analysed<sema::Expression>;
    if (context.doomed())
        return context.doomed_failure();
    if (written.is_token())
        return primary_token(written);
    /* [implimits]/2.1: "Nesting levels of parenthesized expressions" and the
       operands of the other operators recurse here */
    if (port::stack_guard_low())
        return context.not_yet(written, "implimits",
                               "an expression nested deeper than the stack "
                               "allows");
    return syntax::Expression(written).visit(Overloaded{
        [&](syntax::Expression e) -> Result {
            return context.not_yet(e, "expr.pre", "this expression");
        },
        /* [expr.prim] */
        /* [expr.prim.paren]/1: "A parenthesized expression (E) is a
           primary expression whose type, value, and value category are
           identical to those of E." */
        [&](ParenthesizedOrThis e) -> Result {
            if (auto inner = e.parenthesized()) {
                auto analysed = unconverted_operand(inner.expression());
                if (analysed)
                    context.parenthesized(*analysed);
                return analysed;
            }
            return StatementRules(context).statement_expression(e);
        },
        [&](QualifiedId e) -> Result { return qualified_id(e); },
        [&](DestructorTypeId e) -> Result {
            return context.not_yet(e, "expr.prim.id.unqual",
                                   "an unqualified-id");
        },
        [&](OperatorFunctionId e) -> Result {
            if (!names_function(e))
                return context.not_yet(e, "over.oper",
                                       "this operator-function-id");
            return id_expression(e);
        },
        [&](LiteralOperatorId e) -> Result { return id_expression(e); },
        [&](ConversionFunctionId e) -> Result {
            return context.not_yet(e, "class.conv.fct",
                                   "a conversion-function-id");
        },
        [&](SimpleTemplateId e) -> Result { return template_id(e); },
        [&](OperatorTemplateId e) -> Result {
            SyntaxElement id = syntax::unqualified_name(e).name;
            auto found = NameLookup(context).unqualified(context.name(id), id);
            if (!found)
                return found.failure();
            return overload_set(e, *found, SyntaxElement(e), none_value, {});
        },
        [&](LambdaExpression e) -> Result {
            return LambdaRules(context).expression(e);
        },
        [&](FoldExpression e) -> Result { return fold_expression(e); },
        [&](RequiresExpression e) -> Result { return requires_expression(e); },
        /* [expr.compound] */
        [&](PostfixOperation e) -> Result { return postfix_operation(e); },
        [&](UnaryOperation e) -> Result { return unary_operation(e); },
        [&](NoexceptExpression e) -> Result { return noexcept_expression(e); },
        [&](AwaitExpression e) -> Result {
            return CoroutineRules(context, e).await(e);
        },
        [&](NewExpression e) -> Result { return new_expression(e); },
        [&](DeleteExpression e) -> Result { return delete_expression(e); },
        [&](CastNotation e) -> Result { return cast_notation(e); },
        [&](PointerToMemberOperation e) -> Result {
            return pointer_to_member_operation(e);
        },
        [&](MultiplicativeOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](AdditiveOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](ShiftOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](ThreeWayComparison e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](RelationalOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](EqualityOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](AndOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](ExclusiveOrOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](InclusiveOrOperation e) -> Result {
            return binary_operation(operands_of(e));
        },
        [&](LogicalAndOperation e) -> Result {
            return logical_operation(e, true);
        },
        [&](LogicalOrOperation e) -> Result {
            return logical_operation(e, false);
        },
        [&](ConditionalOperation e) -> Result {
            return conditional_operation(e);
        },
        [&](YieldExpression e) -> Result {
            return CoroutineRules(context, e).yield(e);
        },
        [&](ThrowExpression e) -> Result { return throw_expression(e); },
        [&](Assignment e) -> Result { return assignment(e); },
        [&](CommaExpression e) -> Result {
            auto parts = e.comma();
            return comma_operation(e, {.left = parts.left(),
                                       .op = parts.op(),
                                       .right = parts.right()});
        },
        /* extensions */
        [&](GnuExtensionExpression e) -> Result {
            return unconverted_operand(syntax::extended(e));
        },
        [&](GnuCompoundLiteral e) -> Result { return compound_literal(e); },
        [&](GnuLabelAddress e) -> Result {
            return StatementRules(context).label_address(e);
        },
        [&](GnuOffsetofExpression e) -> Result { return offset_of(e); },
        [&](GnuVaArgExpression e) -> Result { return va_arg_expression(e); },
        [&](ClangTypeTraitExpression e) -> Result { return type_trait(e); },
        [&](ClangBitCastExpression e) -> Result { return bit_cast(e); },
        [&](ClangConvertvectorExpression e) -> Result {
            return convert_vector(e);
        },
        [&](ClangGenericSelection e) -> Result { return generic_selection(e); },
        [&](ClangSourceLocationExpression e) -> Result {
            return SourceLocationRules(context).written(e);
        },
        [&](MicrosoftUuidofExpression e) -> Result { return uuidof(e); },
        [&](ClangPackIndexExpression e) -> Result {
            return pack_index_expression(e);
        },
        [&](ClangBlockLiteral e) -> Result {
            return LambdaRules(context).block(e);
        },
    });
}

/* [expr.prim]: the primary-expressions the parser leaves as one token */
/* [expr.prim.id.unqual]/2: "The result is the entity denoted by the
   unqualified-id ([basic.lookup.unqual])", "an lvalue if the entity is a
   function, variable, structured binding, data member, or template
   parameter object" */
/* [temp.names]/1: a template-id as an id-expression: of a variable
   template, its specialization's variable ([temp.inst]/7); with a
   dependent argument, made at instantiation */
Analysed<Expression> ExpressionRules::template_id(SimpleTemplateId written)
{
    SyntaxElement id = written.template_id().name();
    Name name = context.name(id);
    auto looked_up = NameLookup(context).unqualified(name, id);
    if (!looked_up)
        return looked_up.failure();
    return variable_template_id(written, *looked_up, WrittenQualifier());
}

/* [dcl.spec.auto]/11: a specialization of `of` named in the initializer its
   declaration deduces its type from */
Checked ExpressionRules::specialization_not_being_deduced(
    SimpleTemplateId written, Template of,
    CheckedSpan<const TemplateArgument> arguments)
{
    Optional<Context::DeducingSpecialization> deducing =
        context.deducing_specialization;
    if (!deducing || !(Declaration(deducing->of) == Declaration(of)) ||
        deducing->arguments.size() != arguments.size())
        return done;
    TemplateRules templates(context);
    OwnedArray<TemplateArgument> named;
    for (TemplateArgument argument : arguments)
        named.append(argument);
    for (uint32_t i = 0; i < named.size(); i++)
        if (templates.equivalent(deducing->arguments[i], named[i]) !=
            Equivalence::Same)
            return done;
    const char *what = "explicit";
    if (deducing->partial)
        what = "partial";
    return context.ill_formed(written, "dcl.spec.auto",
                              "variable template {} specialization of '{}' "
                              "declared with deduced type 'auto' cannot appear "
                              "in its own initializer",
                              what, of.name());
}

/* ... of the templates `found` names */
Analysed<Expression> ExpressionRules::variable_template_id(
    SimpleTemplateId written, LookupResult found, WrittenQualifier qualifier)
{
    Optional<Template> of;
    if (auto first = found.first())
        of = first->as_template();
    if (!of || of->templated() != DeclarationKind::Variable)
        return overload_set(written, found, SyntaxElement(written), none_value,
                            qualifier);
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (SyntaxElement list = written.template_id().arguments())
        template_argument_items(list, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    uint32_t values = context.written_values.size();
    DeclarationRules declarations(context);
    if (Checked checked =
            TemplateArgumentRules(declarations)
                .template_arguments(*of, items, written, &given, false);
        !checked)
        return checked.failure();
    bool dependent = false;
    for (TemplateArgument argument : given)
        dependent = dependent || context.is_dependent(argument);
    if (Checked checked =
            specialization_not_being_deduced(written, *of, given.span());
        !checked)
        return checked.failure();
    /* [temp.names]/8: a concept-id is a bool prvalue, its satisfaction */
    if (of->is_concept()) {
        Type bool_ = Type::fundamental(FundamentalType::Bool);
        if (dependent || in_constraint) {
            Expression id = new (context) VariableTemplateIdNode(
                written, bool_,
                Specializations(context).written(
                    *of, given.span(),
                    TemplateArgumentRules::defaulted_arguments(*of, items)),
                ValueCategory::Prvalue, qualifier);
            return context.keep_written_values(id, values);
        }
        context.written_values.resize(values);
        auto satisfied = TemplateRules(context).concept_satisfied(
            *of, given.span(), context.location(written));
        if (!satisfied)
            return satisfied.failure();
        return TemplateRules(context).concept_value(
            context.location(written), *satisfied, *of, given.span());
    }
    /* [temp.dep.expr]: a specialization may have another type */
    if (dependent) {
        return new (context) VariableTemplateIdNode(
            written, context.dependent_type(),
            Specializations(context).written(
                *of, given.span(),
                TemplateArgumentRules::defaulted_arguments(*of, items)),
            ValueCategory::Lvalue, qualifier);
    }
    auto variable = TemplateRules(context).variable_specialization(
        *of, given.span(), context.location(written));
    if (!variable)
        return variable.failure();
    if (Checked usable =
            available(context, context.location(written), *variable);
        !usable)
        return usable.failure();
    return new (context) VariableName(written, *variable);
}

/* [over.oper]/1: an identifier, or the operator-function-id of an
   overloadable operator, whose name looks its functions up as an
   identifier's does ([over.oper]/4: "Operator functions ... can be
   explicitly called, though, using the operator-function-id as the name
   of the function in the function call syntax") */
bool ExpressionRules::names_function(SyntaxElement id)
{
    if (id.is_token())
        return id.is_identifier();
    /* ([over.literal]/7 Note 1: "they can be called explicitly",
       N::operator""_x(1)) */
    if (LiteralOperatorId::accepts(id.kind()))
        return true;
    if (!OperatorFunctionId::accepts(id.kind()))
        return false;
    OperatorFunctionId written(id);
    /* ([basic.stc.dynamic]/2: the global ones are declared implicitly) */
    if (syntax::allocation_function_words(written)) {
        AllocationRules(context).implicit_declarations(context.location(id));
        return true;
    }
    return static_cast<bool>(syntax::operator_function_operator(written));
}

Analysed<Expression> ExpressionRules::id_expression(SyntaxElement identifier)
{
    Name name = context.name(identifier);
    auto looked_up = NameLookup(context).unqualified(name, identifier);
    if (!looked_up)
        return looked_up.failure();
    auto found = looked_up->first();
    if (Checked checked = not_being_deduced(identifier, name, found); !checked)
        return checked.failure();
    /* [basic.lookup]/1: the name is declared before its use (clang:
       "use of undeclared identifier"); [lex.name]/3: a reserved one is
       the implementation's, a builtin sema declares none of yet */
    /* [impl.clang]: a builtin function has no address or value */
    if (!found && is_builtin_function(context, name))
        return context.ill_formed(identifier, "expr.prim.id",
                                  "builtin functions must be directly "
                                  "called");
    if (!found && context.is_builtin_of_clang(name))
        return context.not_yet(identifier, "lex.name",
                               "a builtin of the implementation");
    if (!found) {
        if (auto member = unknown_base_member(identifier, name))
            return *member;
        return undeclared(identifier, name);
    }
    if (context.is_refused_parameter(*found))
        return context.refused_quietly(context.last_report());
    if (auto variable = found->as_variable();
        variable && is_named_plainly(*variable)) {
        const Type type = variable->type();
        if (!type.as_array() && !type.as_reference() &&
            !type.as_pack_expansion()) {
            auto class_ = type.as_class();
            if (!class_ || !class_->specialization()) {
                if (!class_ && context.checks_uninitialized() &&
                    !variable->initializer())
                    context.followed_name(*variable,
                                          context.location(identifier));
                context.reference(*variable);
                return new (context) VariableName(identifier, *variable, type);
            }
        }
    }
    return named_entity(identifier, *looked_up, WrittenQualifier());
}

/* OPTIMIZATION: whether none of what named_entity asks of a variable can
   apply to `variable`, named here: no lambda-expression or default argument
   around the name, no class between it and the block that declares the
   variable, and a declaration that nothing more is to be made of (its
   type is the caller's to look at) */
bool ExpressionRules::is_named_plainly(Variable variable) const
{
    if (context.lambda_body || context.lambda_declarator ||
        context.within.in_default_argument ||
        context.within.default_argument_of || context.watch() ||
        !variable.is_plain_variable() ||
        (variable.storage_duration() != StorageDuration::Automatic &&
         !variable.is_defined()))
        return false;
    Scope home = variable.scope();
    if (home.is_block())
        return context.scope().is_in_blocks_of(home);
    return home.kind() == ScopeKind::Namespace;
}

/* [impl.clang]: with -fms-compatibility, the undeclared `name` is a member of
   a dependent base of the class: (*this).name, or the class's where there is
   no object */
Optional<Expression> ExpressionRules::unknown_base_member(SyntaxElement id,
                                                          Name name)
{
    DependentBaseLookup bases(context);
    if (!context.microsoft_compatible() || bases.names_known_type(name))
        return none_value;
    Optional<Class> of;
    auto object = this_object();
    if (object)
        of = object->as_class();
    else if (auto function = context.enclosing_function())
        of = function->member_of();
    if (!of || !of->is_pattern() || !of->dependent_base_count())
        return none_value;
    bases.warn_undeclared(id, *of);
    Location at = context.location(id);
    if (object)
        if (auto pointer = this_expression(at))
            return Expression(new (context) DependentMemberNode(
                at, *pointer,
                context.dependent_name_type(Type::placeholder(), name), true));
    return Expression(new (context) DependentScopeNameNode(
        id, context.dependent_name_type(Type::of_class(*of), name),
        WrittenQualifier()));
}

/* [basic.scope.pdecl]/1: "The point of declaration for a name is
   immediately after its complete declarator and before its initializer
   (if any)"; [dcl.spec.auto]/11: "If the name of an entity with an
   undeduced placeholder type appears in an expression, the program is
   ill-formed": the variable being deduced is what the lookup of its name
   finds unless it found a declaration in a scope inside the variable's
   (one that hides it) */
Checked ExpressionRules::not_being_deduced(SyntaxElement identifier, Name name,
                                           Optional<Declaration> found)
{
    Optional<Context::Deducing> deducing = context.deducing;
    if (!deducing || !(deducing->name == name))
        return done;
    if (found) {
        Scope home = found->scope();
        bool hidden = false;
        for (Optional<Scope> s = deducing->scope; s; s = s->enclosing())
            if (*s == home)
                hidden = true;
        if (!hidden)
            return done;
    }
    return context.ill_formed(identifier, "dcl.spec.auto",
                              "variable '{}' declared with deduced type "
                              "'auto' cannot appear in its own initializer",
                              name);
}

/* [temp.dep.expr]: the name `id` that a using-declaration `found` brings from
   a dependent base, known in each specialization: (*this).id of the class
   whose member this is; an enclosing class's, or where there is no object,
   the class's */
Expression ExpressionRules::dependent_base_member(SyntaxElement id,
                                                  const LookupResult &found)
{
    Class declaring = *found.first()->scope().owner()->as_class();
    Location at = context.location(id);
    Name name = context.name(id);
    Optional<Class> innermost;
    Optional<Class> of;
    for (Optional<Scope> s = context.scope(); s && !of; s = s->enclosing()) {
        auto owner = s->owner();
        if (!owner || !owner->as_class() || owner->as_class()->is_closure())
            continue;
        Class c = *owner->as_class();
        if (!innermost)
            innermost = c;
        if (Declaration(c) == Declaration(declaring) ||
            c.derives_from(declaring))
            of = c;
    }
    if (!of)
        of = innermost;
    if (this_object() && Declaration(*of) == Declaration(*innermost))
        if (auto object = this_expression(at))
            return new (context) DependentMemberNode(
                at, *object,
                context.dependent_name_type(Type::placeholder(), name), true);
    return new (context) DependentScopeNameNode(
        id, context.dependent_name_type(Type::of_class(*of), name),
        WrittenQualifier());
}

/* [expr.prim.id.unqual]/2, [expr.prim.id.qual]/2: the entity a lookup
   found for the name `identifier` */
Analysed<Expression> ExpressionRules::named_entity(SyntaxElement identifier,
                                                   LookupResult found,
                                                   WrittenQualifier before)
{
    bool unqualified = before.levels == 0 && !before.global;
    auto variable = found.first()->as_variable();
    /* [temp.dep.type]/6: a using-declaration's of a dependent base (a
       class's member: not beside a block's variable) */
    if (!(variable && variable->scope().is_block()) && found.base_using())
        return dependent_base_member(identifier, found);
    /* [ext:microsoft_declspec]: a property named alone is (*this)'s */
    if (auto property = found.first()->as_property()) {
        auto object = implicit_object(context.location(identifier), *property);
        if (!object)
            return object.failure();
        if (auto naming = object->type().as_class(); unqualified && naming)
            if (Checked checked = AccessRules(context).accessible(
                    identifier, *property, *naming);
                !checked)
                return checked.failure();
        return property_node(context.location(identifier), *property, *object);
    }
    /* [class.mfct.non-static]/3: a non-static data member's name is
       (*this).name, named in the object's class ([class.access.base]/5,
       [class.protected]/1) */
    if (auto data_member = found.first()->as_data_member()) {
        if (Checked usable =
                available(context, context.location(identifier), *data_member);
            !usable)
            return usable.failure();
        /* (an init-capture, the member of a closure type) */
        if (auto of = data_member->scope().owner()->as_class();
            of && of->is_closure())
            return LambdaRules(context).named(context.location(identifier),
                                              *data_member);
        /* [class.union.anon]/1: "the members of the anonymous union are
           considered to have been defined in the scope in which the
           anonymous union is declared": of a variable, a namespace's or a
           block's */
        Class of = data_member->scope().owner()->as_class()->enclosing_named();
        if (auto holder = of.anonymous_object()) {
            Location at = context.location(identifier);
            if (Checked checked =
                    LocalClassRules(context).named(at, *holder->as_variable());
                !checked)
                return checked.failure();
            Expression object =
                new (context) VariableName(at, *holder->as_variable());
            return data_member_access(at, object, *data_member, false);
        }
        auto object =
            implicit_object(context.location(identifier), *data_member);
        if (!object)
            return object.failure();
        /* (with no `this`, in the class the name is found in) */
        Checked checked = done;
        if (auto naming = object->type().as_class(); unqualified && naming) {
            if (implies_object(*data_member))
                checked = AccessRules(context).accessible(
                    identifier, *data_member, *naming);
            else
                checked =
                    AccessRules(context).accessible_found(identifier, found);
        }
        if (!checked)
            return checked.failure();
        return data_member_access(context.location(identifier), *object,
                                  *data_member, false);
    }
    /* [class.access]/4: the other members by the lookup's entry */
    if (unqualified)
        if (Checked checked =
                AccessRules(context).accessible_found(identifier, found);
            !checked)
            return checked.failure();
    if (variable) {
        /* [impl.clang]: a variable of a class that was not instantiated
           whole, which was reported, is invalid, and its uses are silent */
        if (auto c = variable->type().element_type().as_class();
            c && c->specialization() && c->has_lost_members() &&
            !context.is_trapping())
            return Failed{Failure::Diagnosed};
        /* [dcl.fct.default]/9: "A parameter shall not appear as a
           potentially-evaluated expression in a default argument." */
        if (context.within.default_argument_of && !context.within.unevaluated &&
            variable->scope() == *context.within.default_argument_of)
            return context.ill_formed(identifier, "dcl.fct.default",
                                      "default argument references parameter "
                                      "'{}'",
                                      variable->name());
        if (Checked usable =
                available(context, context.location(identifier), *variable);
            !usable)
            return usable.failure();
        if (Checked checked = LocalClassRules(context).named(
                context.location(identifier), *variable);
            !checked)
            return checked.failure();
        if (!context.within.unevaluated && variable->type().as_reference())
            if (auto object =
                    LocalClassRules(context).constant_reference(*variable))
                return *object;
        if (Checked defined = TemplateRules(context).variable_named(
                *variable, context.location(identifier));
            !defined)
            return defined.failure();
        if (auto array = variable->type().as_array();
            array && !array->is_variable() && array->has_bound() &&
            context.declared_unbounded(*variable))
            return new (context)
                VariableName(identifier, *variable,
                             context.array_of(array->element(), none_value));
        auto value =
            LambdaRules(context).named(context.location(identifier), *variable);
        if (!value || value->kind() != ExpressionKind::Name ||
            !(value->declaration() == *variable))
            return value;
        return variable_name(*value, *variable);
    }
    /* [temp.param]/8: a non-type template parameter's name is a prvalue
       of its type (value-dependent, [temp.dep.constexpr]/2) */
    if (found.first()->as_template_parameter() ==
        TemplateParameterKind::NonType) {
        TemplateParameter parameter = found.first()->template_parameter();
        return new (context) TemplateParameterValueNode(
            identifier, parameter, context.value_type(parameter));
    }
    /* [expr.prim.id.unqual]/2: an enumerator's name is a prvalue (none of
       the lvalue entities) */
    if (auto enumerator = found.first()->as_enumerator()) {
        if (Checked usable =
                available(context, context.location(identifier), *enumerator);
            !usable)
            return usable.failure();
        return new (context) EnumeratorName(identifier, *enumerator);
    }
    /* a function's name, the only declaration found ([over.over]: the
       address of an overload set is chosen by its target) */
    auto function = found.first()->as_function();
    uint32_t declarations = 0;
    for (Declaration d : found) {
        (void)d;
        declarations++;
    }
    if (declarations != 1 || !function)
        return overload_set(identifier, found, none_value, none_value, before);
    if (function->object_class())
        return non_static_named(identifier);
    return function_value(context.location(identifier), *function);
}

/* [expr.prim.id.unqual]/2: the function `function`, the only declaration
   of its name found */
Analysed<Expression> ExpressionRules::function_value(Location at,
                                                     Function function)
{
    if (function.object_class())
        return context.ill_formed(at, "expr.prim.id",
                                  "reference to non-static member function "
                                  "must be called");
    if (Checked checked = not_deleted(at, function); !checked)
        return checked.failure();
    auto satisfied = TemplateRules(context).satisfies(function, at);
    if (!satisfied)
        return satisfied.failure();
    if (!*satisfied)
        return unsatisfied(at, function);
    if (Checked checked = EnableIfRules(context).addressable(at, function);
        !checked)
        return checked.failure();
    if (function.is_main())
        MainFunction(context).used(at);
    /* [except.spec]/13.1: "in an expression, the function is the unique
       lookup result": its type has the exception specification */
    if (Checked known = TemplateRules(context).exception_needed(function);
        !known)
        return known.failure();
    if (!exception_state_usable(function.parameters().exception_state()))
        return exception_unknown(at, function);
    ComparisonRules::needed(context, function, at);
    /* [temp.dep.expr]/3: the name of a member function "of the current
       instantiation declared with a return type that contains a placeholder
       type" is type-dependent: each specialization names its own, deduced
       then ([dcl.spec.auto]/12) */
    if (function.has_undeduced_return() && function.is_templated())
        if (auto owner = function.scope().owner())
            if (auto of = owner->as_class())
                return Expression(new (context) DependentScopeNameNode(
                    at,
                    context.dependent_name_type(Type::of_class(*of),
                                                function.name()),
                    WrittenQualifier()));
    if (Checked deduced =
            PlaceholderRules(context).return_deduced(at, function);
        !deduced)
        return deduced.failure();
    /* [temp.inst]/4: named where its definition is needed */
    if (Checked defined = TemplateRules(context).use(function, at);
        !defined && defined.failure().why != Failure::Diagnosed)
        return defined.failure();
    return new (context) FunctionName(at, function);
}

static const char *kind_of_template(Template t)
{
    if (t.is_concept())
        return "concept";
    if (t.templated() == DeclarationKind::Variable)
        return "variable template";
    if (t.templated() == DeclarationKind::TypeAlias)
        return "alias template";
    return "class template";
}

/* the declaration of a name that is no expression (clang's words) */
Failed ExpressionRules::names_no_value(SyntaxElement at, Declaration named)
{
    static constexpr const char *label = "expr.prim.id.unqual";
    const char *kind = "";
    const char *declared = "declared here";
    Failed failed{Failure::Diagnosed};
    if (named.as_namespace())
        return context.ill_formed(at, label,
                                  "unexpected namespace name '{}': expected "
                                  "expression",
                                  named.name());
    if (named.as_type_alias())
        return context.ill_formed(at, label,
                                  "unexpected type name '{}': expected "
                                  "expression",
                                  named.name());
    if (named.as_template_parameter() == TemplateParameterKind::Template)
        kind = "template template parameter";
    else if (auto t = named.as_template())
        kind = kind_of_template(*t);
    if (*kind) {
        failed = context.ill_formed(at, label,
                                    "use of {} '{}' requires template "
                                    "arguments",
                                    kind, named.name());
        declared = "template is declared here";
    } else {
        failed = context.ill_formed(at, label, "'{}' does not refer to a value",
                                    named.name());
    }
    context.note(named.where(), "{}", declared);
    return failed;
}

/* [expr.prim.id]/2: "An id-expression that denotes a non-static data member
   or non-static member function of a class can only be used" in a class
   member access, to form a pointer to member, ...; [expr.ref]/6.3.2: "The
   expression can be used only as the left-hand operand of a member function
   call" (clang's words) */
Failed ExpressionRules::non_static_named(SyntaxElement at)
{
    return context.ill_formed(at, "expr.prim.id",
                              "reference to non-static member function must "
                              "be called");
}

/* [expr.prim.id]/4: "A program that refers explicitly or implicitly to a
   function with a trailing requires-clause whose constraint-expression is
   not satisfied, other than to declare it, is ill-formed." (clang's words) */
Failed ExpressionRules::unsatisfied(Location at, Function f)
{
    Failed failed = context.ill_formed(at, "expr.prim.id",
                                       "invalid reference to function '{}': "
                                       "constraints not satisfied",
                                       f.name());
    context.note(f.where(), "'{}' declared here", f.name());
    return failed;
}

/* [over.over]/1: "A use of a function name without arguments is resolved
   to a function, a pointer to function, or a pointer to member function
   for a specific function that is chosen from a set of selected functions
   determined based on the target type required in the context (if any)" */
Analysed<Expression> ExpressionRules::overload_set(
    SyntaxElement at, LookupResult found, Optional<SyntaxElement> written,
    Optional<Location> address_of_member, WrittenQualifier before)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (written)
        if (SyntaxElement list = syntax::unqualified_name(*written).arguments)
            template_argument_items(list, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    ExplicitEnds ends;
    Optional<SyntaxElement> specified;
    if (written)
        specified = at;
    if (Checked checked = explicit_arguments(context.location(at), specified,
                                             found, items, given, ends);
        !checked)
        return checked.failure();
    ScratchFrame<Declaration> candidates(context.scratch);
    Optional<Type> arguments;
    bool dependent = false;
    uint32_t templates = 0;
    uint32_t of_objects = 0;
    for (Declaration d : found) {
        auto function = d.as_function();
        if (auto t = d.as_template()) {
            if (auto pattern = t->pattern())
                function = pattern->as_function();
            uint32_t i = templates++;
            if (written && (ends[i] & invalid_arguments))
                continue;
            /* (the templates of one name that take the list read it alike) */
            if (written && !arguments) {
                auto mine = explicit_of(given.span(), ends, i);
                for (TemplateArgument argument : mine)
                    dependent = dependent || context.is_dependent(argument);
                arguments = Specializations(context).written(*t, mine);
            }
        } else if (written) {
            continue;
        }
        if (!function)
            return names_no_value(at, d);
        if (function->object_class())
            of_objects++;
        /* [temp.dep.expr]/3: a template-id of a member template of the
           current instantiation with a placeholder in its return type */
        if (written && function->has_undeduced_return() &&
            d.scope().is_templated())
            if (auto owner = d.scope().owner())
                dependent = dependent || owner->as_class().has_value();
        candidates.append(d);
    }
    if (arguments) {
        /* [temp.arg.explicit]: kept as written; whoever takes a template
           of the set converts them to its parameters */
        Template of =
            context.specialization(*arguments->as_dependent_specialization())
                .of();
        OwnedArray<TemplateArgument> kept;
        if (Checked read = written_arguments_of(
                syntax::unqualified_name(*written).arguments, of, kept);
            !read)
            return read.failure();
        arguments =
            Specializations(context).written(of, {kept.data(), kept.size()});
    }
    if (of_objects && of_objects == candidates.size() && !address_of_member)
        return non_static_named(at);
    if (candidates.empty()) {
        if (written && found.empty())
            return undeclared(
                at, context.name(syntax::unqualified_name(*written).name));
        /* [impl.clang]: (its words, whatever the class) */
        if (Declaration first = *found.first();
            auto function = first.as_function()) {
            Failed failed = context.ill_formed(
                at, "temp.names",
                "explicit qualification required to use member '{}' from "
                "dependent base class",
                first.name());
            context.note(first.where(), "member is declared here");
            if (context.is_trapping())
                return failed;
            /* (it goes on as the member without its arguments; of a member
               of the current instantiation whose return type is deduced, at
               the instantiation: [temp.dep.expr]/3) */
            if (function->has_undeduced_return() && function->is_templated() &&
                !address_of_member) {
                candidates.append(first);
                return Expression(new (context) OverloadSetNode(
                    context.location(at), candidates.span(), none_value, false,
                    true));
            }
            return overload_set(at, found, none_value, address_of_member,
                                before);
        }
        return context.not_yet(at, "temp.names", "a template-id");
    }
    Expression set = new (context) OverloadSetNode(
        address_of_member.value_or(context.location(at)), candidates.span(),
        arguments, address_of_member.has_value(), dependent, before);
    if (dependent)
        return set;
    return OverloadedAddress(context).alone(set);
}

/* [temp.dep.type]/9: a member class of a template, only declared so far:
   not the class analysis is in the definition of */
bool ExpressionRules::is_unknown_specialization(QualifiedRegion region) const
{
    if (region.kind() != QualifiedRegion::Kind::Class ||
        !region.members().is_templated())
        return false;
    /* /6: the current instantiation's member its dependent bases may
       have */
    Class c = *region.owner()->as_class();
    if (c.is_pattern() && c.dependent_base_count())
        return true;
    if (Type::of_class(c).is_complete())
        return false;
    for (Optional<Scope> at = context.scope(); at; at = at->enclosing())
        if (*at == region.members())
            return false;
    return true;
}

/*
 * [expr.prim.id.qual]/1:
 *
 *     qualified-id:
 *         nested-name-specifier template_opt unqualified-id
 *
 * /4: "The result is the entity denoted by the qualified-id"; of an
 * identifier, the variable, function or enumerator named in the
 * namespace, class or enumeration the nested-name-specifier nominates
 * ([basic.lookup.qual])
 */
Analysed<Expression> ExpressionRules::qualified_id(QualifiedId written)
{
    SyntaxElement unqualified = written.unqualified_id();
    if (!unqualified)
        unqualified = written.identifier();
    if (!unqualified)
        unqualified = syntax::template_of_qualified_id(written);
    if (!unqualified)
        return context.not_yet(written, "expr.prim.id.qual",
                               "a qualified-id of other than an identifier");
    syntax::UnqualifiedName parts = syntax::unqualified_name(unqualified);
    auto named = qualifier(context, written.nested_name_specifier());
    if (!named)
        return named.failure();
    /* [temp.dep.expr]/3: of a dependent qualifier, what it names is known
       at instantiation */
    if (named->dependent) {
        if (parts.template_id)
            if (Checked keyword = TemplateArgumentRules::after_template_keyword(
                    context, parts.name);
                !keyword)
                return keyword.failure();
        DeclarationRules declarations(context);
        auto member = TemplateArgumentRules(declarations)
                          .written_member_name(*named->dependent, parts);
        if (!member)
            return member.failure();
        return new (context) DependentScopeNameNode(
            parts.name, *member, named->written, named->alias);
    }
    /* [temp.dep.expr]/3: a conversion-function-id of a dependent type */
    if (ConversionFunctionId conversion =
            syntax::conversion_declarator_id(unqualified);
        conversion && named->region->kind() == QualifiedRegion::Kind::Class) {
        DeclarationRules declarations(context);
        auto member =
            TemplateArgumentRules(declarations)
                .written_member_name(
                    Type::of_class(*named->region->owner()->as_class()), parts);
        if (!member)
            return member.failure();
        if (member->dependent_name_arguments()->argument_type(0).is_dependent())
            return new (context) DependentScopeNameNode(
                parts.name, *member, named->written, named->alias);
    }
    /* [temp.names]/1: N::v<A>, a variable template of a namespace */
    SyntaxElement identifier = written.identifier();
    if (!identifier && !parts.template_id && names_function(unqualified))
        identifier = unqualified;
    /* [temp.names]/1: N::operator+<T> */
    if (!identifier && parts.template_id && !unqualified.is_token() &&
        unqualified.kind() == SyntaxKind::TemplateId) {
        auto found = QualifiedNameRules(context).lookup(
            *named->region, context.name(parts.name), parts.name);
        if (!found)
            return found.failure();
        if (found->empty())
            return not_found_in(context, parts.name, *named->region, "member");
        return overload_set(unqualified, *found, unqualified, none_value,
                            named->written);
    }
    if (!identifier && !unqualified.is_token() &&
        unqualified.kind() == SyntaxKind::SimpleTemplateId) {
        SimpleTemplateId id(unqualified);
        SyntaxElement template_name = id.template_id().name();
        auto found = QualifiedNameRules(context).lookup(
            *named->region, context.name(template_name), template_name);
        if (!found)
            return found.failure();
        /* [temp.dep.type]/6: a member of an unknown specialization */
        if (found->empty() && is_unknown_specialization(*named->region)) {
            DeclarationRules declarations(context);
            auto member =
                TemplateArgumentRules(declarations)
                    .written_member_name(
                        Type::of_class(*named->region->owner()->as_class()),
                        parts);
            if (!member)
                return member.failure();
            return new (context) DependentScopeNameNode(
                parts.name, *member, named->written, named->alias);
        }
        if (found->empty())
            return not_found_in(context, template_name, *named->region,
                                "member");
        ScratchFrame<SyntaxElement> names(context.scratch);
        syntax::NestedNameParts levels = syntax::nested_name_components(
            SyntaxRef(written.nested_name_specifier()), &names);
        return variable_template_id(
            id, *found,
            {.levels = static_cast<uint8_t>(names.size()),
             .global = levels.global});
    }
    if (!identifier)
        return context.not_yet(written, "expr.prim.id.qual",
                               "a qualified-id of other than an identifier");
    Name name = context.name(identifier);
    Optional<QualifiedRegion> region = named->region;
    auto found = QualifiedNameRules(context).lookup(*region, name, identifier);
    if (!found)
        return found.failure();
    /* [temp.dep.type]/9: a member class of a template that is only declared
       so far: "a member of an unknown specialization" */
    /* ([namespace.udecl]/1: so is what a using-declaration of a dependent
       base names) */
    bool of_dependent_base = !found->empty() && found->first()->as_base_using();
    if (of_dependent_base ||
        (found->empty() && is_unknown_specialization(*region)))
        return new (context) DependentScopeNameNode(
            identifier,
            context.dependent_name_type(
                Type::of_class(*region->owner()->as_class()), name),
            named->written, named->alias);
    if (found->empty())
        return not_found_in(context, identifier, *region, "member");
    Optional<Class> qualifying;
    if (region->kind() == QualifiedRegion::Kind::Class)
        qualifying = *region->owner()->as_class();
    /* [class.access.base]/5: E::e of an enumeration that is a member is named
       in no class */
    if (region->kind() != QualifiedRegion::Kind::Enumeration)
        if (Checked checked = qualified_member_access(
                context.location(identifier), *found, qualifying);
            !checked)
            return checked.failure();
    /* [class.static]/1: a static member is named X::s; a class's other
       members named so wait */
    if (region->kind() == QualifiedRegion::Kind::Class &&
        !found->first()->as_enumerator() && !found->first()->as_variable() &&
        !found->first()->as_function() && !found->first()->as_template() &&
        !found->first()->as_data_member() && !found->first()->as_property()) {
        /* [class.qual]/2: "the name is instead considered to name the
           constructor of class C" */
        if (region->owner()->name() == name)
            return context.ill_formed(identifier, "class.qual",
                                      "qualified reference to '{}' is a "
                                      "constructor name rather than a type in "
                                      "this context",
                                      name);
        return context.not_yet(written, "expr.prim.id.qual",
                               "a qualified-id naming a member of a class");
    }
    /* [expr.ref]/7: the implicit (*this) is converted to the naming class,
       of which the member's class may be one base of several */
    auto data_member = found->first()->as_data_member();
    /* [temp.dep.type]/5: of a class that a dependent base may be: a member
       of the object once the bases are known */
    if (data_member && !context.within.unevaluated &&
        !implies_object(*data_member) && inside_dependent_bases()) {
        Location place = context.location(identifier);
        auto object = this_expression(place);
        if (!object)
            return object.failure();
        return new (context) DependentMemberNode(
            place, *object,
            context.dependent_name_type(
                Type::of_class(*region->owner()->as_class()), name),
            true);
    }
    /* [expr.prim.id]/2.3: in an unevaluated operand, of no object */
    if (data_member && !found->base_using() &&
        (context.within.unevaluated || implies_object(*data_member))) {
        Location place = context.location(identifier);
        auto object = implicit_object(place, *data_member);
        if (!object)
            return object.failure();
        Class naming = *region->owner()->as_class();
        Declaration of = *object->type().as_class();
        if (of != Declaration(naming) &&
            object->type().as_class()->derives_from(naming)) {
            if (Checked checked = InitializationRules(context).base_conversion(
                    place, *object->type().as_class(), naming, false);
                !checked)
                return checked.failure();
            Expression base = new (context) BaseSubobject(*object, naming);
            return data_member_access(place, base, *data_member, false);
        }
    }
    auto value = named_entity(identifier, *found, named->written);
    if (value && qualifying && value->kind() == ExpressionKind::Name)
        context.name_through(*value, *qualifying);
    return value;
}

/* clang: "use of undeclared identifier 'x'" */
Failed ExpressionRules::undeclared(SyntaxElement identifier, Name name)
{
    context.undeclared = context.location(identifier);
    DiagnosticText message;
    context.format(message, "use of undeclared identifier '{}'", name);
    return SpellingRules(context).undeclared(identifier, "basic.lookup.unqual",
                                             message.text(),
                                             SpellingRules::Wanted::Value);
}

Expression
ExpressionRules::made_dependent(Location at, DependentForm form, uint8_t op,
                                CheckedSpan<const Expression> operands,
                                Optional<Type> type)
{
    return new (context)
        DependentOperationNode(at, form, op, operands, type, template_wrote);
}

/* the punctuator of a unary operator */
/* [temp.dep.expr]/3: a variable's name; of an array of unknown bound whose
   initializer is dependent, or a static data member of the current
   instantiation's, its type is the instantiation's */
Expression ExpressionRules::variable_name(Expression name, Variable variable)
{
    auto array = variable.type().as_array();
    if (!array || (array->has_bound() && !variable.is_completed_array()))
        return name;
    auto initializer = variable.initializer();
    Optional<Class> member_of;
    if (auto owner = variable.scope().owner())
        member_of = owner->as_class();
    if ((array->has_bound() || !initializer ||
         initializer->kind() != ExpressionKind::Dependent) &&
        !(member_of && member_of->is_pattern()))
        return name;
    return context.rebuilt(name, {}, context.dependent_type(), variable);
}

static PreprocessingOpOrPunc unary_token(UnaryOperator op)
{
    switch (op) {
    case UnaryOperator::Plus:
        return PreprocessingOpOrPunc::Plus;
    case UnaryOperator::Minus:
        return PreprocessingOpOrPunc::Minus;
    case UnaryOperator::Not:
        return PreprocessingOpOrPunc::Exclamation;
    case UnaryOperator::Complement:
        return PreprocessingOpOrPunc::Tilde;
    case UnaryOperator::Real:
    case UnaryOperator::Imag:
        break;
    }
    VBUG("a unary operator of no punctuator");
}

/* [expr.unary.op]: the unary * and & (the other unary operators come
   later) */
Analysed<Expression> ExpressionRules::unary_operation(UnaryOperation written)
{
    SyntaxElement op = syntax::unary_operator(written);
    /* [ext:gnu_complex] */
    if (op.extension_keyword() == ExtensionKeyword::Real)
        return arithmetic_unary(written, UnaryOperator::Real);
    if (op.extension_keyword() == ExtensionKeyword::Imag)
        return arithmetic_unary(written, UnaryOperator::Imag);
    if (written.of_type() || written.of_expression() || written.sizeof_pack() ||
        written.datasizeof())
        return size_or_alignment(written);
    bool star = op.is(PreprocessingOpOrPunc::Star);
    if (op.is(PreprocessingOpOrPunc::Plus))
        return arithmetic_unary(written, UnaryOperator::Plus);
    if (op.is(PreprocessingOpOrPunc::Minus))
        return arithmetic_unary(written, UnaryOperator::Minus);
    if (op.is(PreprocessingOpOrPunc::Exclamation))
        return arithmetic_unary(written, UnaryOperator::Not);
    if (op.is(PreprocessingOpOrPunc::Tilde))
        return arithmetic_unary(written, UnaryOperator::Complement);
    if (op.is(PreprocessingOpOrPunc::PlusPlus,
              PreprocessingOpOrPunc::MinusMinus))
        return increment(op, syntax::unary_operand(written), false);
    if (!star && !op.is(PreprocessingOpOrPunc::Ampersand))
        return context.not_yet(written, "expr.unary", "a unary-expression");
    if (!star) {
        auto member = address_of_member(written);
        if (!member)
            return member.failure();
        if (*member)
            return **member;
    }
    Analysed<Expression> operand =
        operand_of_target(syntax::unary_operand(written));
    if (!operand)
        return operand.failure();
    /* [over.over]/1: "The overloaded function name can be preceded by the
       & operator." */
    if (operand->kind() == ExpressionKind::OverloadSet && !star)
        return OverloadedAddress(context).with_address(
            context.location(written), *operand);
    DependentForm form = DependentForm::AddressOf;
    if (star)
        form = DependentForm::Indirection;
    if (auto dependent = dependent_operation(written, form, 0, *operand))
        return *dependent;
    Location at = context.location(written);
    return address_or_indirection(at, star, *operand);
}

/* [expr.unary.op]/1, /3: * or & of an analysed operand */
Analysed<Expression> ExpressionRules::address_or_indirection(Location at,
                                                             bool star,
                                                             Expression operand)
{
    /* ([over.over]/1: the operand of * has no target) */
    if (operand.kind() == ExpressionKind::OverloadSet) {
        auto named = OverloadedAddress(context).without_target(operand);
        if (!named)
            return named.failure();
        operand = *named;
    }
    /* [over.match.oper]/1: an operand of class type may find an
       operator function; /12: "If the operator is the operator ,, the
       unary operator &, or the operator ->, and there are no viable
       functions, then the operator is assumed to be the built-in
       operator" */
    if (overloadable(operand)) {
        PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Ampersand;
        if (star)
            op = PreprocessingOpOrPunc::Star;
        auto called = overloaded_operator(at, op, operand, none_value);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        if (star) {
            Optional<Expression> alone;
            if (Checked converted = built_in_converted(at, op, operand, alone);
                !converted)
                return converted.failure();
        }
        if (star &&
            (operand.type().as_class() || operand.type().is_enumeration()))
            return context.ill_formed(at, "expr.unary.op",
                                      "indirection requires pointer operand "
                                      "('{}' invalid)",
                                      operand.type());
    }
    return built_in_address_or_indirection(at, star, operand);
}

Analysed<Expression>
ExpressionRules::built_in_address_or_indirection(Location at, bool star,
                                                 Expression operand)
{
    if (!star) {
        /* /3: "The operand of the unary & operator shall be an lvalue of
           some type T.  The result is a prvalue ... of type 'pointer to
           T'" */
        if (scalar_imaginary_part(operand))
            return context.not_yet(at, "ext:gnu_complex",
                                   "the address of __imag__ of a real value");
        /* [impl.clang]: the address of a class or array prvalue is an
           error that -Wno-error=address-of-temporary makes a warning, the
           pointer then to a temporary of the full-expression */
        bool temporary =
            operand.category() == ValueCategory::Prvalue &&
            (operand.type().as_class() || operand.type().as_array()) &&
            !context.is_error(DiagnosticId::SemaAddressOfTemporary, at);
        if (temporary) {
            if (context.is_warning(DiagnosticId::SemaAddressOfTemporary, at))
                context.extension_warning(
                    at, "address-of-temporary",
                    "taking the address of a temporary object of "
                    "type '{}'",
                    operand.type());
            operand = new (context) Materialize(operand);
        } else if (operand.category() != ValueCategory::Lvalue) {
            return context.ill_formed(operand.where(), "expr.unary.op",
                                      "the address of an rvalue");
        }
        if (operand.type().is_externref())
            return context.ill_formed(at, "impl.clang",
                                      "cannot take address of WebAssembly "
                                      "reference");
        /* [class.bit]/3: "The address-of operator & shall not be applied
           to a bit-field" */
        if (designates_bit_field(operand))
            return context.ill_formed(at, "class.bit",
                                      "address of bit-field requested");
        if (designates_lane(operand))
            return context.ill_formed(at, "ext:gnu_vector_size",
                                      "address of vector element requested");
        ConstantExpressionRules(context).addressed(operand);
        /* (OverloadedAddress::named() let its name pass) */
        if (context.within.unevaluated &&
            operand.kind() == ExpressionKind::Name)
            if (auto f = operand.named().as_function();
                f && is_library_identity(context, *f))
                return library_identity_addressed(context, operand.where());
        return new (context) AddressOf(at, operand);
    }
    /* /1: "The unary * operator performs indirection.  Its operand shall
       be a prvalue of type 'pointer to T', where T is an object or
       function type.  The operator yields an lvalue of type T"; an array
       or function operand is converted to a pointer first ([basic.lval]/6) */
    InitializationRules initialization(context);
    auto pointer = initialization.pointer_value(operand);
    if (!pointer)
        return pointer.failure();
    auto type = pointer->type().as_pointer();
    if (!type)
        return context.ill_formed(operand.where(), "expr.unary.op",
                                  "indirection through an operand that is "
                                  "not a pointer");
    if (type->pointee().is_void())
        return context.ill_formed(operand.where(), "expr.unary.op",
                                  "indirection through a pointer to void");
    return new (context) Indirection(at, *pointer, type->pointee());
}

/* [expr.unary.op]/7-/10: the unary +, -, ! and ~ */
Analysed<Expression> ExpressionRules::arithmetic_unary(UnaryOperation written,
                                                       UnaryOperator op)
{
    auto operand = expression(syntax::unary_operand(written));
    if (!operand)
        return operand.failure();
    /* [temp.res]/6: of a pointer, - and ~ are invalid whatever it points
       to ([expr.unary.op]/8, /10): diagnosed at the definition, as clang
       does, though the pointee is dependent */
    if (operand->type().without_reference().as_pointer() &&
        (op == UnaryOperator::Minus || op == UnaryOperator::Complement))
        return invalid_argument(
            context.location(syntax::unary_operator(written)), *operand);
    if (auto dependent = dependent_operation(
            written, DependentForm::Unary, static_cast<uint8_t>(op), *operand))
        return *dependent;
    return unary_values(context.location(syntax::unary_operator(written)), op,
                        *operand);
}

/* [expr.unary.op]/7-/10 of an analysed operand */
Analysed<Expression>
ExpressionRules::unary_values(Location at, UnaryOperator op, Expression operand)
{
    if (op == UnaryOperator::Real || op == UnaryOperator::Imag)
        return complex_part(at, op, operand);
    /* [over.match.oper]/2: an operand of class type finds an operator
       function, or a built-in one by its conversion functions ([over.unary]/1: "@x" as "x.operator@()" or
       "operator@(x)") */
    if (overloadable(operand)) {
        auto called =
            overloaded_operator(at, unary_token(op), operand, none_value);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        /* ([expr.unary.op]/9: by an explicit conversion function too) */
        if (op == UnaryOperator::Not && operand.type().as_class()) {
            auto truth = contextually_converted(at, operand);
            if (!truth)
                return truth.failure();
            if (*truth)
                operand = **truth;
        }
        Optional<Expression> alone;
        if (Checked converted =
                built_in_converted(at, unary_token(op), operand, alone);
            !converted)
            return converted.failure();
        if (operand.type().as_class())
            return invalid_argument(at, operand);
    }
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(operand);
    if (!value)
        return value.failure();
    Type type = value->type().unqualified();
    if (type.as_vector())
        return vector_unary(at, op, *value);
    ConversionRules conversions(context);
    /* /9: "The operand of the logical negation operator ! is contextually
       converted to bool ([conv]); its value is true if the converted
       operand is false and false otherwise.  The type of the result is
       bool." */
    if (op == UnaryOperator::Not) {
        Type boolean = Type::fundamental(FundamentalType::Bool);
        auto converted = contextually_converted(at, *value);
        if (!converted)
            return converted.failure();
        if (!*converted)
            return invalid_argument(at, operand);
        return new (context) UnaryExpression(at, op, **converted, boolean);
    }
    /* /7: "The operand of the unary + operator shall have arithmetic,
       unscoped enumeration, or pointer type and the result is the value of
       the argument." */
    if (op == UnaryOperator::Plus && type.as_pointer())
        return *value;
    /* [ext:gnu_complex]: + - and ~, the conjugate, of a complex value */
    if (type.as_complex())
        return new (context) UnaryExpression(at, op, *value, type);
    Expression operand_value =
        conversions.promote_half(conversions.promote_enumeration(*value));
    type = operand_value.type().unqualified();
    /* /8: "The operand of the unary - operator shall have arithmetic or
       unscoped enumeration type"; /10: "The operand of ~ shall have
       integral or unscoped enumeration type" */
    if (type.is_floating_point() && op != UnaryOperator::Complement) {
        return new (context) UnaryExpression(at, op, operand_value, type);
    }
    if (!type.is_integral())
        return invalid_argument(at, operand);
    /* "Integral promotion is performed on integral or enumeration operands.
       ... The type of the result is the type of the promoted operand." */
    FundamentalType promoted = conversions.promoted(operand_value);
    return new (context)
        UnaryExpression(at, op, conversions.integral(operand_value, promoted),
                        Type::fundamental(promoted));
}

/* [ext:gnu_complex]: __real__ and __imag__ of a complex value, a part of
   the object, of the operand's category and volatility ([impl.clang]: its
   const is dropped); of a real value __real__ is the operand itself and
   __imag__ zero */
Analysed<Expression>
ExpressionRules::complex_part(Location at, UnaryOperator op, Expression operand)
{
    Type type = operand.type();
    if (auto complex = type.as_complex()) {
        Type part = complex->part().qualified(
            {.volatile_ = type.qualifiers().volatile_});
        return Expression(new (context) UnaryExpression(at, op, operand, part,
                                                        operand.category()));
    }
    if (!type.is_arithmetic())
        return invalid_argument(at, operand);
    if (op == UnaryOperator::Real) {
        /* (of a glvalue, a unary expression of its own, which decltype
           sees as one; [impl.clang]: of a bit-field its value) */
        if (operand.is_prvalue())
            return operand;
        if (designated_bit_field(operand))
            return InitializationRules(context).pointer_value(operand);
        return Expression(new (context) UnaryExpression(at, op, operand, type,
                                                        operand.category()));
    }
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(operand);
    if (!value)
        return value.failure();
    return Expression(new (context)
                          UnaryExpression(at, op, *value, value->type()));
}

bool scalar_imaginary_part(Expression e)
{
    return e.kind() == ExpressionKind::Unary &&
           e.unary_operator() == UnaryOperator::Imag &&
           !e.operand().type().as_complex() &&
           e.operand().kind() == ExpressionKind::LvalueToRvalue;
}

/* clang: "invalid argument type 'T' to unary expression" */
Failed ExpressionRules::invalid_argument(Location at, Expression operand)
{
    return context.ill_formed(at, "expr.unary.op",
                              "invalid argument type '{}' to unary expression",
                              operand.type());
}

Analysed<Expression> ExpressionRules::primary_token(SyntaxElement token)
{
    if (token.is_identifier())
        return id_expression(token);
    if (token.is_literal())
        return literal(token);
    if (context.spells(token, "__FUNCSIG__"))
        return SourceLocationRules(context).predefined(
            SourceLocationKind::MicrosoftSignature, token);
    if (context.spells(token, "__FUNCTION__") && context.microsoft_compatible())
        return SourceLocationRules(context).predefined(
            SourceLocationKind::MicrosoftFunction, token);
    if (context.spells(token, "__func__") ||
        context.spells(token, "__FUNCTION__"))
        return SourceLocationRules(context).predefined(SourceLocationKind::Func,
                                                       token);
    if (context.spells(token, "__PRETTY_FUNCTION__"))
        return SourceLocationRules(context).predefined(
            SourceLocationKind::PrettyFunction, token);
    switch (token.keyword()) {
    case StandardKeyword::This: {
        Location at = context.location(token);
        if (!context.active_lambda() && in_class_of_function())
            return context.ill_formed(at, "expr.prim.this",
                                      "invalid use of 'this' outside of a "
                                      "non-static member function");
        return this_expression(at);
    }
    case StandardKeyword::Nullptr:
    case StandardKeyword::True:
    case StandardKeyword::False:
    case StandardKeyword::None:
        return literal(token);
    default:
        break;
    }
    /* [impl.gnu]: __null, an integer zero of the pointer's width and so
       a null pointer constant */
    if (context.spells(token, "__null")) {
        const uint64_t width = context.pointer_layout().size * 8;
        FundamentalType type = FundamentalType::LongLongInt;
        if (context.width(FundamentalType::LongInt) == width)
            type = FundamentalType::LongInt;
        if (context.width(FundamentalType::Int) == width)
            type = FundamentalType::Int;
        return new (context) LiteralExpression(token, Type::fundamental(type),
                                               0, LiteralCategory::Integer);
    }
    return context.not_yet(token, "expr.prim", "this primary-expression");
}

} // namespace cplusplus::sema

} // extern "C++"
