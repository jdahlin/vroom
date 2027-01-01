/*
 * substitution.cpp: [temp.inst] the substitution of a specialization's
 * template arguments into its pattern's types, expressions and
 * statements.
 *
 * A dependent node ([temp.dep]) is rebuilt by the rule that built it, on
 * the substituted operands: [temp.res]/1's two phases, the names that do
 * not depend bound where the template is defined, the others where it is
 * instantiated.  A node that does not depend is kept, or copied with the
 * children that changed (a pattern's variable is the instantiation's).
 * The order and the limits are instantiation.cpp's.
 *
 * Here: the expressions, dispatched by kind.  Beside it, by what is
 * substituted: type-substitution.cpp, argument-substitution.cpp (template
 * arguments), name-substitution.cpp (qualified names),
 * dependent-substitution.cpp (operations that waited for their operands'
 * types), statement-substitution.cpp, pack-expansion.cpp, and
 * instance-bindings.cpp (what a pattern's declaration is in the
 * instantiation).
 */
module;

#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_expression;
import :context;
import :rules_template;
import :rules_conversion;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :rules_initialization;
import :rules_overload;
import :rules_statement;

extern "C++" {

namespace cplusplus::sema
{

/* [over.over]: the functions are as they were named; the explicit
   arguments substituted, a template-id may name one function now */
Analysed<Expression> Substitution::overload_set(Expression pattern)
{
    Location at = pattern.where();
    auto written = pattern.overload_arguments();
    if ((!written || !pattern.is_type_dependent()) && instances.empty() &&
        !outside_of)
        return pattern;
    /* ([temp.dep.type]/1: the current instantiation's members are the
       specialization's) */
    ScratchFrame<Declaration> candidates(context.scratch);
    for (uint32_t i = 0; i < pattern.overload_count(); i++) {
        auto mapped = declaration(pattern.overload(i));
        if (!mapped)
            return context.not_yet(at, "over.over",
                                   "an overload set of the current "
                                   "instantiation's members");
        candidates.append(*mapped);
    }
    if (!written)
        return new (context) OverloadSetNode(at, candidates.span(), none_value,
                                             pattern.overload_address(), false,
                                             pattern.written_qualifier());
    ScratchFrame<TemplateArgument> made(context.scratch);
    auto valid = substituted_written_arguments(*written, made);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "an explicit template argument invalid "
                                  "with the template's arguments");
    bool dependent = false;
    for (TemplateArgument argument : made)
        dependent = dependent || context.awaits_instantiation(argument);
    Expression set = new (context) OverloadSetNode(
        at, candidates.span(),
        Specializations(context).written(context.specialization(*written).of(),
                                         made.span()),
        pattern.overload_address(), dependent, pattern.written_qualifier());
    if (dependent)
        return set;
    return OverloadedAddress(context).alone(set);
}

/* [temp.inst]/7: the specialization of the substituted arguments */
Analysed<Expression> Substitution::variable_template_id(Expression pattern)
{
    Location at = pattern.where();
    ScratchFrame<TemplateArgument> made(context.scratch);
    auto valid =
        substituted_complete_arguments(pattern.written_variable(), made);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return invalid_type(context, at, "temp.deduct",
                            "a variable template-id invalid with the "
                            "template's arguments");
    /* [temp.dep.type]/1: a member template of the current instantiation is
       the specialization's */
    Specialization id = context.specialization(pattern.written_variable());
    Template of = id.of();
    if (Checked found = member_specialization(of); !found)
        return found.failure();
    if (auto mapped = declaration(of)->as_template())
        of = *mapped;
    bool dependent = false;
    for (TemplateArgument argument : made)
        dependent = dependent || context.is_dependent(argument);
    if (dependent || (keep_concepts && of.is_concept())) {
        Expression kept = new (context) VariableTemplateIdNode(
            at, pattern.type(),
            Specializations(context).written(
                of, made.span(),
                static_cast<uint16_t>(id.argument_count() -
                                      id.written_argument_count())),
            pattern.category(), pattern.written_qualifier());
        if (of.is_concept())
            return context.copy_written_values(kept, pattern);
        return kept;
    }
    if (of.is_concept()) {
        auto satisfied =
            TemplateRules(context).concept_satisfied(of, made.span(), at);
        if (!satisfied)
            return satisfied.failure();
        return TemplateRules(context).concept_value(at, *satisfied, of,
                                                    made.span());
    }
    auto variable =
        TemplateRules(context).variable_specialization(of, made.span(), at);
    if (!variable)
        return variable.failure();
    return new (context) VariableName(at, *variable);
}

/* [temp.dep.constexpr]: asked again of the substituted types */
Analysed<Expression> Substitution::type_trait(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    OwnedArray<Type> types;
    for (uint32_t i = 0; i < pattern.trait_arity(); i++) {
        auto made = TemplateRules(context).expanded(
            *this, pattern.trait_argument(i), types);
        if (!made)
            return made.failure();
        if (!*made)
            return invalid_type(context, at, "temp.inst",
                                "a type invalid with the template's "
                                "arguments");
    }
    if (auto written = pattern.trait_operand()) {
        Deeper unevaluated(context.within.unevaluated);
        auto dimension = expression(*written);
        if (!dimension)
            return dimension.failure();
        return ExpressionRules(context).extent_value(at, types[0], *dimension);
    }
    return ExpressionRules(context).trait_value(at, pattern.trait(),
                                                {types.data(), types.size()});
}

/* [temp.dep.constexpr]/3: measured again, of the substituted type or
   operand */
Analysed<Expression> Substitution::size_of(Expression pattern)
{
    Location at = pattern.where();
    /* [temp.dep.constexpr]/3: measured again, of the substituted type
       or operand */
    if (pattern.counts_pack()) {
        if (keeps_pack_counts)
            return pattern;
        return pack_count(pattern);
    }
    /* (an operand of a value-dependent part is analysed again too: what it
       needs, each specialization's default member initializers among them,
       is needed then) */
    if (!pattern.is_value_dependent() &&
        !(pattern.measured_operand() &&
          pattern.measured_operand()->is_value_dependent()))
        return pattern;
    Optional<Expression> measured;
    Optional<Type> operand;
    AliasAlignment alias;
    if (auto e = pattern.measured_operand()) {
        /* [expr.sizeof]/1: unevaluated, where a non-static member may be
           named alone */
        Deeper unevaluated(context.within.unevaluated);
        auto made = expression(*e);
        if (!made)
            return made.failure();
        measured = *made;
        operand = made->type();
        /* [ext:gnu_attributes] as ExpressionRules::size_of's */
        if (pattern.measures_alignment() &&
            made->kind() != ExpressionKind::Name &&
            made->kind() != ExpressionKind::Member &&
            !made->is_type_dependent()) {
            auto carried = expression_alias(context, *made);
            if (!carried)
                return context.not_yet(at, "temp.inst",
                                       "__alignof__ of an expression that may "
                                       "be of a typedef-name of another "
                                       "alignment");
            alias = *carried;
        }
    } else {
        auto measured_type = type_keeping(pattern.measured_type(), alias);
        /* (a typedef-name's alignment changes no size) */
        if (!pattern.measures_alignment())
            alias = {};
        if (!measured_type)
            return measured_type.failure();
        operand = *measured_type;
    }
    if (!operand)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    return ExpressionRules(context).measure(
        at, at, pattern.measures_alignment(), *operand, measured, false,
        pattern.spelled_vendor_alignof(), alias.bytes);
}

Analysed<Substitution::VariableBound>
Substitution::variable_bound(ExpressionIndex from)
{
    for (const VariableBound &held : variable_bounds)
        if (held.from == from)
            return held;
    auto made = expression(context.expression(from));
    if (!made)
        return made.failure();
    VariableBound held{.from = from, .to = *made};
    bool dependent = context.vla.is_dependent_bound(from);
    bool refused = context.vla.is_refused_bound(from);
    if (dependent || refused) {
        held.run_time = false;
        if (made->is_value_dependent()) {
            /* (of a member template: substituted again) */
            if (dependent)
                context.vla.dependent.append(made->index());
            else
                context.vla.refused.append(made->index());
        } else {
            auto size = run_time_bound(*made);
            if (!size)
                return size.failure();
            if (*size) {
                held.to = **size;
                held.run_time = true;
            }
        }
    }
    variable_bounds.append(held);
    return held;
}

Analysed<Optional<Substitution::VariableBound>>
Substitution::signature_bound(ExpressionIndex from)
{
    Diagnostics::Trap trap(context);
    auto held = variable_bound(from);
    if (held)
        return Optional<VariableBound>(*held);
    if (held.failure().why != Failure::Diagnosed || !trap.sprung())
        return held.failure();
    trap.answered();
    return Optional<VariableBound>();
}

/* [dcl.array]/1, [ext:clang_vla]: as the bound of a declarator outside a
   template is converted; a bound of no integral type is left to be the
   converted constant expression's error */
Analysed<Optional<Expression>> Substitution::run_time_bound(Expression bound)
{
    if (bound.type().as_class()) {
        auto converted = InitializationRules(context).conversion_result(
            Type::fundamental(context.size_type()), bound);
        if (!converted)
            return converted.failure();
        bound = *converted;
    }
    Type read = bound.type().loaded_type();
    if (!read.is_integral() && !read.is_unscoped_enumeration())
        return Optional<Expression>();
    auto constant = InitializationRules(context).promoted_value(bound);
    if (!constant)
        return constant.failure();
    if (*constant)
        return Optional<Expression>();
    return Optional<Expression>(
        ConversionRules(context).integral(bound, context.size_type()));
}

/* the node `pattern` of its substituted operands (`changed`: one is not the
   pattern's) */
Analysed<Expression>
Substitution::of_operands(Expression pattern,
                          const ScratchFrame<Expression> &substituted,
                          bool changed)
{
    Location at = pattern.where();
    if (pattern.kind() == ExpressionKind::Dependent ||
        pattern.kind() == ExpressionKind::DependentMember)
        return dependent(pattern, substituted);
    /* [dcl.init.list]: a braced-init-list has no type, a designated clause
       its initializer's */
    if (pattern.kind() == ExpressionKind::BracedList ||
        pattern.kind() == ExpressionKind::Designated) {
        if (!changed)
            return pattern;
        Type none = Type::fundamental(FundamentalType::Void);
        if (pattern.kind() == ExpressionKind::Designated)
            none = substituted[0].type();
        return context.rebuilt(pattern, substituted.span(), none, none_value);
    }
    /* [ext:clang_vla]: the bounds of a cast's type-id, before the cast: a
       constant's, no part of it, the cast is what it is without them */
    if (pattern.kind() == ExpressionKind::Comma &&
        substituted[0].kind() == ExpressionKind::VariableBound) {
        Expression bound = substituted[0].operand();
        if (bound.kind() == ExpressionKind::Literal)
            return substituted[1];
    }
    /* [over.over]/1: a static member function named through an object, which
       the arguments chose now */
    if (pattern.kind() == ExpressionKind::Comma &&
        pattern.right().kind() == ExpressionKind::OverloadSet) {
        auto chosen = OverloadedAddress(context).settled(substituted[1]);
        if (!chosen)
            return chosen.failure();
        return new (context) CommaResult(at, substituted[0], *chosen);
    }
    /* (a node of the current instantiation: its type and the member it
       names are the specialization's) */
    Optional<Declaration> named = pattern.declaration();
    Optional<Declaration> renamed;
    /* [temp.inst]/2: a member access completes the object's class, whose
       members are the specialization's only then (a call of one passes the
       object's address) */
    bool calls_member = pattern.kind() == ExpressionKind::MemberCall;
    if (calls_member || pattern.kind() == ExpressionKind::Member) {
        Type of = substituted[0].type();
        if (auto pointer = of.as_pointer();
            pointer && (calls_member || pattern.through_arrow()))
            of = pointer->pointee();
        if (auto c = of.unqualified().as_class())
            if (Checked complete = TemplateRules(context).complete(*c);
                !complete)
                return complete.failure();
    }
    /* [over.match.class.deduct]/1: a call of a static member function of the
       class that is deduced, chosen once the class is known */
    if (outside_of && outside_of->named.is_dependent() &&
        pattern.kind() == ExpressionKind::Call && named &&
        within_outside(*named)) {
        auto qualifier = type_outside(*named->scope().owner());
        if (!qualifier)
            return qualifier.failure();
        if (!*qualifier)
            return invalid_arguments(at);
        ScratchFrame<Expression> operands(context.scratch);
        operands.append(new (context) DependentScopeNameNode(
            at, context.dependent_name_type(**qualifier, named->name()),
            {.levels = 1}));
        for (Expression argument : substituted)
            operands.append(argument);
        return ExpressionRules(context).made_dependent(
            at, DependentForm::Call, 0, operands.span(), none_value);
    }
    if (named) {
        if (Checked found = member_specialization(*named); !found)
            return found.failure();
        renamed = declaration(*named);
    }
    auto substituted_type = type(pattern.type());
    if (!substituted_type)
        return substituted_type.failure();
    Optional<Type> made_type = *substituted_type;
    if (!made_type)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    /* [expr.ref]/6: the member's type may be a reference now, and the
       object's class one with bases */
    if (pattern.kind() == ExpressionKind::Member)
        return ExpressionRules(context).data_member_access(
            at, substituted[0], *renamed->as_data_member(),
            pattern.through_arrow());
    bool same_declaration = !named || *renamed == *named;
    /* [temp.inst]/4: a function the pattern calls is used, its definition
       instantiated: the template's own definition used none */
    if (renamed)
        if (auto function = renamed->as_function();
            function && (!function->is_pure() || pattern.is_qualified_call()))
            if (Checked defined = TemplateRules(context).use(*function, at);
                !defined)
                return defined.failure();
    if (renamed) {
        if (auto variable = renamed->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable, at);
                !defined)
                return defined.failure();
            /* (the bound its definition gave it) */
            if (!same_declaration && made_type->as_array())
                made_type = variable->type();
        }
    }
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    /* [expr.ref]/6.1, [expr.prim.id.unqual]/2: a member or variable of a
       reference type the arguments gave: an lvalue of what it refers to */
    if (auto reference = made_type->as_reference(); reference && renamed) {
        auto member = renamed->as_data_member();
        if (member && pattern.kind() == ExpressionKind::Member)
            return new (context) DataMemberAccess(
                at, substituted[0], *member, reference->referred(),
                ValueCategory::Lvalue, pattern.through_arrow());
        auto variable = renamed->as_variable();
        if (variable && pattern.kind() == ExpressionKind::Name)
            return new (context) VariableName(at, *variable);
    }
    /* [expr.call]/13: a call whose dependent return type became a
       reference is a glvalue of what it refers to */
    if (made_type->as_reference() && renamed && renamed->as_function() &&
        (calls_member || pattern.kind() == ExpressionKind::Call)) {
        ScratchFrame<Expression> passed(context.scratch);
        for (uint32_t i = calls_member; i < substituted.size(); i++)
            passed.append(substituted[i]);
        if (calls_member)
            return Expression(new (context) MemberCall(
                at, *renamed->as_function(), substituted[0], passed,
                pattern.is_qualified_call()));
        return Expression(
            new (context) CallExpression(at, *renamed->as_function(), passed,
                                         false, pattern.is_qualified_call()));
    }
    Expression made =
        context.rebuilt(pattern, substituted.span(), *made_type, renamed);
    if (made.kind() == ExpressionKind::Construct &&
        made.called().is_defaulted() && made.argument_count() == 0)
        if (Checked used = InitializationRules(context).use_default_constructor(
                *made_type->as_class(), at);
            !used)
            return used.failure();
    if (made.kind() == ExpressionKind::Call)
        if (Checked constants =
                ExpressionRules(context).constant_operands(at, made);
            !constants)
            return constants.failure();
    /* [expr.const]/13: an immediate invocation no longer value-dependent */
    if (made.kind() == ExpressionKind::Call ||
        made.kind() == ExpressionKind::MemberCall ||
        made.kind() == ExpressionKind::Construct)
        if (Function called = made.called();
            called.constexpr_kind() == ConstexprKind::Consteval)
            return ConstantExpressionRules(context).immediate(at, made, called);
    return made;
}

/* (its parts are functions of their own: what one keeps on the stack is not
   kept through each operand's instantiations, [temp.inst]/16) */
/* [expr.typeid]: identified again */
Analysed<Expression> Substitution::type_identity(Expression pattern)
{
    Location at = pattern.where();
    auto object = pattern.identified_object();
    if (object) {
        /* [expr.typeid]/3: unevaluated until its type is known to be a
           polymorphic class, as in type_identification() */
        {
            Deeper unevaluated(context.within.unevaluated);
            auto made = expression(*object);
            if (!made)
                return made.failure();
            if (pattern.identifies_guid())
                return ExpressionRules(context).guid_of(at, made->type(),
                                                        *made);
            auto identity =
                ExpressionRules(context).typeid_value(at, made->type(), *made);
            if (!identity || !identity->identifies_dynamic_type())
                return identity;
        }
        auto made = expression(*object);
        if (!made)
            return made.failure();
        return ExpressionRules(context).typeid_value(at, made->type(), *made);
    }
    auto identified = type(pattern.identified_type());
    if (!identified)
        return identified.failure();
    if (!*identified)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    if (pattern.identifies_guid())
        return ExpressionRules(context).guid_of(at, **identified, none_value);
    return ExpressionRules(context).typeid_value(at, **identified, none_value);
}

/* the name of `variable` where `pattern` names what it is made from: const
   where the pattern's is, a copy in a closure object
   ([expr.prim.id.unqual]/2) */
static Expression name_like(Context &context, Location at, Expression pattern,
                            Variable variable)
{
    Type type = VariableName::referred(variable.type());
    Type declared =
        VariableName::referred(pattern.named().as_variable()->type());
    if (pattern.type().is_const() && !declared.is_const())
        type = context.qualified(type, CvQualifiers{.const_ = true});
    return new (context) VariableName(at, variable, type);
}

/* [basic.def.odr]/4: `name`, in a lambda-expression's body, of a variable
   around it that is usable in constant expressions: an odr-use of it, known
   once the body is made, captures it.  One written in front of the
   lambda-expression is a template argument's of an alias declared there, which
   the body names: no name in the body */
Expression Substitution::constant_named(Expression name)
{
    auto lambda = context.active_lambda();
    Variable variable = *name.named().as_variable();
    if (lambda && context.within.unevaluated == 0)
        if (auto object = LambdaRules::static_referent(variable))
            return new (context) VariableName(name.where(), *object);
    if (lambda && context.within.unevaluated == 0 &&
        variable.storage_duration() == StorageDuration::Automatic &&
        !Declaration(lambda->closure).index().precedes(name.named().index()) &&
        name.named().scope().is_block() &&
        !(variable.is_constexpr() &&
          context.precedes(name.where(), lambda->introducer)))
        context.constant_names.append({.name = name});
    return name;
}

/* the variable `pattern` names in the instantiation (none: its operands, of
   which it has none, say what it is) */
Analysed<Optional<Expression>> Substitution::named(Expression pattern)
{
    Location at = pattern.where();
    /* the pattern's parameter or local variable is the
       instantiation's */
    Declaration from = pattern.named();
    if (Checked declared = bind_declared_parameters(from); !declared)
        return declared.failure();
    if (auto bound = renamed(from))
        if (auto variable = bound->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable, at);
                !defined)
                return defined.failure();
            /* (a T that is a reference here: as LocalClassRules::named has it) */
            if (!context.within.unevaluated && from.as_variable() &&
                from.as_variable()->type().is_dependent()) {
                LocalClassRules local(context);
                /* (a const one: LocalClassRules::definition) */
                if (!variable->type().is_const())
                    if (Checked checked = local.named(at, *variable); !checked)
                        return checked.failure();
                if (auto object = local.constant_reference(*variable))
                    return object;
            }
            return Optional<Expression>(
                constant_named(name_like(context, at, pattern, *variable)));
        }
    /* (a function that a block of the pattern declares, whose type depended on
       the arguments) */
    if (auto bound = renamed(from); bound && pattern.is_type_dependent())
        if (auto function = bound->as_function();
            function && !function->object_class()) {
            if (Checked defined = TemplateRules(context).use(*function, at);
                !defined)
                return defined.failure();
            return Optional<Expression>(
                Expression(new (context) FunctionName(at, *function)));
        }
    /* ([temp.inst]: ... of a generic lambda's body, whose call operator is
       instantiated apart from the body around it) */
    if (auto local = from.as_variable())
        if (auto made = enclosing_instance(*local))
            return Optional<Expression>(
                constant_named(name_like(context, at, pattern, *made)));
    /* (of a function that is no template's: the variable itself) */
    if (auto local = from.as_variable();
        local && context.active_lambda() && !from.is_pattern() &&
        from.scope().is_block() && !(context.within.unevaluated > 0) &&
        local->is_potentially_constant())
        return Optional<Expression>(
            constant_named(name_like(context, at, pattern, *local)));
    /* (one the pattern failed to capture, which its instantiations report
       again as clang's do) */
    if (auto local = from.as_variable();
        local && context.errors() != 0 && context.active_lambda() &&
        context.within.unevaluated == 0 && from.scope().is_block() &&
        local->storage_duration() == StorageDuration::Automatic &&
        !local->is_potentially_constant()) {
        auto captured = LambdaRules(context).named(at, from);
        if (!captured)
            return captured.failure();
        return Optional<Expression>(*captured);
    }
    /* (a constraint's or another unevaluated operand's name of a constant that
       is the same in each instantiation, or of a variable whose value no
       constant expression reads; not of an array whose bound its initializer
       gives, whose name is type-dependent, ExpressionRules::variable_name) */
    if (auto local = from.as_variable();
        local && !local->type().is_dependent() &&
        !pattern.is_type_dependent() &&
        !ExpressionRules::associates_current_instantiation(local->type()) &&
        (context.within.unevaluated > 0 || context.constraint_depth > 0)) {
        bool same = local->storage_duration() == StorageDuration::Automatic &&
                    !local->is_potentially_constant();
        if (local->is_constexpr() && local->initializer())
            same = !local->initializer()->is_value_dependent();
        if (same)
            return Optional<Expression>(pattern);
    }
    /* (a default argument's of a local class, used after the body that
       has the variable was made) */
    if (from.scope().is_block() && from.scope().function() && from.is_pattern())
        return context.not_yet(at, "temp.inst",
                               "a variable of a template's body named "
                               "outside it");
    if (Checked found = member_specialization(from); !found)
        return found.failure();
    if (outside_of && within_outside(from)) {
        auto qualifier = type_outside(*from.scope().owner());
        if (!qualifier)
            return qualifier.failure();
        if (!*qualifier)
            return invalid_arguments(at);
        auto made = scoped_name(new (context) DependentScopeNameNode(
            at, context.dependent_name_type(**qualifier, from.name()),
            {.levels = 1}));
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    if (instances.empty()) {
        if (auto function = from.as_function())
            if (Checked defined = TemplateRules(context).use(*function, at);
                !defined)
                return defined.failure();
        if (auto variable = from.as_variable())
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable, at);
                !defined)
                return defined.failure();
        return Optional<Expression>(pattern);
    }
    /* (its type, the instantiation's: a bound its definition gives) */
    if (pattern.is_type_dependent())
        if (auto variable = declaration(from)->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable, at);
                !defined)
                return defined.failure();
            return Optional<Expression>(
                name_like(context, at, pattern, *variable));
        }
    return Optional<Expression>();
}

/* whether `c` is a specialization whose first arguments are `given` */
static bool specialized_with(Class c, CheckedSpan<const TemplateArgument> given)
{
    auto of = c.specialization();
    if (!of || given.size() > of->argument_count())
        return false;
    uint32_t i = 0;
    for (const TemplateArgument &one : given)
        if (!(of->argument(i++) == one))
            return false;
    return true;
}

/* [class.dtor], [expr.prim.id.dtor]: a dependent destructor call, analysed
   again of the substituted object */
Analysed<Expression> Substitution::destroyed(Expression pattern)
{
    Location at = pattern.where();
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    /* (a name found nowhere at the definition: the object's class
       has to have it) */
    if (auto unfound = pattern.destroyed_type().as_dependent_name();
        unfound && unfound->qualifier.is_placeholder()) {
        auto c = made->type().as_class();
        bool named_it = c && Declaration(*c).name() == unfound->name;
        if (named_it && unfound->arguments) {
            ScratchFrame<TemplateArgument> given(context.scratch);
            auto valid =
                substituted_written_arguments(*unfound->arguments, given);
            if (!valid)
                return valid.failure();
            named_it = *valid && specialized_with(*c, given.span());
        }
        if (c && !named_it)
            for (Declaration d : context.lookup_in(c->members(), unfound->name))
                if (auto alias = d.as_type_alias())
                    named_it = alias->as_class() == c;
        if (!named_it && !made->is_type_dependent())
            return context.ill_formed(at, "class.dtor",
                                      "'{}' does not name the type of "
                                      "the object being destroyed",
                                      unfound->name);
        if (!named_it)
            return ExpressionRules(context).destructor_values(
                at, *made, pattern.destroyed_type(),
                !pattern.destroys_virtually());
        return ExpressionRules(context).destructor_values(
            at, *made, made->type().unqualified(),
            !pattern.destroys_virtually());
    }
    auto named = type(pattern.destroyed_type());
    if (!named)
        return named.failure();
    if (!*named)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    return ExpressionRules(context).destructor_values(
        at, *made, **named, !pattern.destroys_virtually());
}

/* (its rules' state is not on the stack of what nests: place()) */
[[gnu::noinline]] static Analysed<Expression>
used_again(Context &context, Expression made, bool same)
{
    return ConstantExpressionRules(context).used_again(made, same);
}

/* [temp.inst]/4: the objects an expression makes and destroys are the
   instantiation's, the template's own definition made none; `made` may be the
   template's expression, which nothing analyses again */
void Substitution::mark_objects(Expression pattern, Expression made)
{
    Location at = pattern.where();
    /* (a new-expression destroys no object, and a constructor the class
       declares makes its subobjects where it is defined) */
    bool of_new = new_initializer && *new_initializer == pattern;
    ObjectUse use = ObjectUse::MadeAndDestroyed;
    if (of_new)
        use = ObjectUse::Made;
    /* ([stmt.return]/2: the object a return statement initializes is its
       caller's, which destroys it) */
    bool returned =
        pattern.kind() == ExpressionKind::Dependent &&
        pattern.dependent_form() == DependentForm::Initialize &&
        static_cast<InitializedEntity::Kind>(pattern.dependent_operator()) ==
            InitializedEntity::Kind::Return;
    if (made.is_prvalue() && !returned)
        if (auto c = made.type().as_class();
            c && !(of_new && c->is_constructed_elsewhere()))
            context.mark_constructed(*c, at, use);
    switch (made.kind()) {
    case ExpressionKind::Construct:
        if (made.called().is_defaulted() && made.argument_count() == 0)
            context.mark_default_constructor_used(*made.type().as_class(), at);
        break;
    case ExpressionKind::ValueInitialize:
        if (auto c = made.type().element_type().as_class())
            context.mark_default_constructor_used(*c, at);
        break;
    case ExpressionKind::New: {
        /* [expr.new]/24: the destructor is potentially invoked for the
           elements of an array */
        Type allocated = made.type().as_pointer()->pointee();
        bool array = made.new_form().counted || allocated.as_array();
        auto c = allocated.element_type().as_class();
        if (!array)
            use = ObjectUse::Made;
        if (c && (array || !c->is_constructed_elsewhere()))
            context.mark_constructed(*c, at, use);
        if (c && !made.object_initializer())
            context.mark_default_constructor_used(*c, at);
        break;
    }
    case ExpressionKind::Delete: {
        /* [expr.delete]/7: but by a destroying operator delete, of an object
           whose destructor is not virtual */
        DeleteForm form = made.delete_form();
        auto pointer = made.operand().type().as_pointer();
        if (!pointer || (form.usual.destroying && !form.virtual_))
            break;
        if (auto c = pointer->pointee().element_type().as_class())
            context.mark_constructed(*c, at, ObjectUse::Destroyed);
        break;
    }
    case ExpressionKind::Destroy:
        if (auto c = made.destroyed_type().as_class();
            c && !c->is_pattern() && !c->is_destroyed_elsewhere())
            context.mark_constructed(*c, at, ObjectUse::Destroyed);
        break;
    default:
        break;
    }
}

Analysed<Expression> Substitution::expression(Expression pattern)
{
    auto made = place(pattern);
    bool named_again = made && *made == pattern &&
                       made->kind() == ExpressionKind::Name &&
                       made->named().as_function();
    if (made && (named_again || made->kind() == ExpressionKind::Call ||
                 made->kind() == ExpressionKind::MemberCall ||
                 made->kind() == ExpressionKind::Construct ||
                 made->kind() == ExpressionKind::ValueInitialize)) {
        made = used_again(context, *made, *made == pattern);
        if (!made)
            return made;
    }
    if (made && !context.within.unevaluated)
        mark_objects(pattern, *made);
    /* [dcl.type.decltype]/1: a parenthesized id-expression or member access
       stays one, whatever it names with the arguments */
    if (made && pattern.parentheses() != 0 && made->parentheses() == 0 &&
        (made->kind() == ExpressionKind::Name ||
         made->kind() == ExpressionKind::Member))
        context.parenthesized(*made);
    /* [ext:microsoft_declspec]: a property used as a value is read */
    if (made && made->kind() == ExpressionKind::Property) {
        ExpressionRules expressions(context);
        made = expressions.property_read(*made);
    }
    if (made)
        if (Checked known = ExpressionRules::no_narrow_pointer(
                context, made->where(), *made);
            !known)
            return known.failure();
    return made;
}

Analysed<Expression> Substitution::place(Expression pattern)
{
    if (shared && shared->from == pattern)
        return shared->to;
    /* (each in a frame of its own, ended before the operands': what nests
       deeply, a specialization naming the next, needs little stack) */
    switch (pattern.kind()) {
    case ExpressionKind::VariableTemplateId:
        return variable_template_id(pattern);
    case ExpressionKind::DependentScopeName:
        return scoped_name(pattern);
    case ExpressionKind::OverloadSet:
        return overload_set(pattern);
    case ExpressionKind::TypeTrait:
        return type_trait(pattern);
    case ExpressionKind::SizeOf:
        return size_of(pattern);
    case ExpressionKind::VariableBound:
        return variable_bound_value(pattern);
    case ExpressionKind::VariableSize:
        return variable_size(pattern);
    case ExpressionKind::BitCast:
        return bit_cast(pattern);
    case ExpressionKind::OffsetOf:
        return offset_of(pattern);
    case ExpressionKind::Assigned:
        return assigned_value(pattern);
    case ExpressionKind::StatementExpression:
        return statement_expression(pattern);
    default:
        break;
    }
    SubstitutedByKind special = of_kind(pattern);
    if (!special.of_operands())
        return special.made();
    return of_substituted_operands(pattern);
}

Analysed<Expression> Substitution::variable_bound_value(Expression pattern)
{
    Location at = pattern.where();
    auto bound = variable_bound(pattern.operand().index());
    if (!bound)
        return bound.failure();
    /* (a constant's: nothing of it is used) */
    Expression count = bound->to;
    if (!bound->run_time && !count.is_value_dependent())
        count = Expression(new (context) LiteralExpression(
            at, Type::fundamental(context.size_type()), 0,
            LiteralCategory::Integer));
    return Expression(new (context) VariableBoundNode(at, count));
}

Analysed<Expression> Substitution::variable_size(Expression pattern)
{
    Location at = pattern.where();
    auto measured = type(pattern.measured_type());
    if (!measured)
        return measured.failure();
    if (!*measured)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    return Expression(new (context)
                          VariableSizeNode(at, pattern.type(), **measured));
}

/* [ext:clang_bit_cast]: made again */
Analysed<Expression> Substitution::bit_cast(Expression pattern)
{
    Location at = pattern.where();
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    auto to = type(pattern.type());
    if (!to)
        return to.failure();
    if (!*to)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    if (*made == pattern.operand() && **to == pattern.type())
        return pattern;
    return ExpressionRules(context).bit_cast(at, **to, *made);
}

/* [ext:gnu_offsetof]: made again */
Analysed<Expression> Substitution::offset_of(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    /* [temp.inst]/2: the class is completed before its member is found,
       which nothing else may have asked for */
    Expression object = pattern.operand().designated_object();
    if (object.kind() == ExpressionKind::Assigned) {
        auto queried = type(object.type());
        if (!queried)
            return queried.failure();
        if (*queried)
            if (Checked completed = TemplateRules(context).complete(**queried);
                !completed)
                return completed.failure();
    }
    auto made = expression(pattern.operand());
    if (!made)
        return made.failure();
    return ExpressionRules(context).offset_of(at, *made);
}

Analysed<Expression> Substitution::assigned_value(Expression pattern)
{
    Location at = pattern.where();
    /* (a member or local class of the pattern too: offsetof's) */
    if (!pattern.type().is_instantiation_dependent())
        return pattern;
    auto declared = type(pattern.type());
    if (!declared)
        return declared.failure();
    if (!*declared)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    return new (context) DeclaredValue(at, **declared, pattern.category());
}

/* the other kinds substituted by a rule of their own (place has those that
   are a function each) */
SubstitutedByKind Substitution::of_kind(Expression pattern)
{
    Location at = pattern.where();
    auto location = SourceLocationRules(context).substituted(pattern);
    if (!location)
        return location.failure();
    if (*location)
        return **location;
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue: {
        /* [temp.param]/8: what the parameter names with its argument */
        TemplateParameterPosition position = pattern.template_parameter();
        Optional<TemplateArgument> found = argument(position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Value &&
            argument.kind != TemplateArgumentKind::Expression)
            return context.ill_formed(at, "temp.arg.nontype",
                                      "a type for a non-type parameter");
        Expression value =
            TemplateRules(context).argument_expression(argument, at);
        /* [temp.inst]/4: the function an argument is, used here */
        Expression named = value;
        while (named.kind() == ExpressionKind::Conversion ||
               named.kind() == ExpressionKind::AddressOf)
            named = named.operand();
        if (named.kind() == ExpressionKind::Name)
            if (auto function = named.named().as_function())
                if (Checked defined = TemplateRules(context).use(*function, at);
                    !defined)
                    return defined.failure();
        /* [temp.arg.nontype]/2: one still dependent is converted when its
           value is known, but what the parameter names has its type */
        Type to = context.unqualified(pattern.type());
        if (argument.kind != TemplateArgumentKind::Expression ||
            !to.is_integral() || context.unqualified(value.type()) == to)
            return value;
        if (value.is_type_dependent())
            return ExpressionRules(context).made_dependent(
                at, DependentForm::Cast,
                static_cast<uint8_t>(WrittenCast::Implicit),
                CheckedSpan<const Expression>(&value, 1), to);
        if (value.type().is_integral())
            return InitializationRules(context).copy_initialize(to, value);
        return value;
    }
    /* ([temp.dep.type]/1: an object of the current instantiation: the
       specialization's default constructor makes it) */
    case ExpressionKind::ValueInitialize: {
        if (!pattern.type().as_class())
            break;
        auto of = type(pattern.type());
        if (!of)
            return of.failure();
        if (!*of || **of == pattern.type())
            break;
        /* (a mem-initializer's W(), W the class being instantiated) */
        InitializedEntity entity{.kind = InitializedEntity::Kind::Variable,
                                 .written = {}};
        if (subobject_type && *subobject_type == pattern.type())
            entity.kind = InitializedEntity::Kind::Base;
        return InitializationRules(context, entity).value_initialize(**of, at);
    }
    case ExpressionKind::Lambda:
        return LambdaRules(context).instantiated(
            at, *pattern.lambda_type().closure(), *this);
    /* [expr.unary.op]/3: &T::m, a pointer to member when T has a
       non-static m (/4: not in parentheses) */
    case ExpressionKind::Dependent:
        if (pattern.dependent_form() == DependentForm::Fold)
            return fold(pattern);
        if (pattern.dependent_form() == DependentForm::PackIndex)
            return pack_indexed(pattern);
        if (pattern.dependent_form() == DependentForm::AddressOf) {
            Expression named = pattern.operand(0);
            if (named.kind() == ExpressionKind::DependentScopeName &&
                named.parentheses() == 0) {
                auto member = scoped_member_address(at, named);
                if (!member)
                    return member.failure();
                if (*member)
                    return **member;
            }
        }
        break;
    /* [expr.prim.req]/6: its value, the requirements substituted */
    case ExpressionKind::Requires:
        return requires_expression(pattern);
    case ExpressionKind::Requirement:
        VBUG("a requirement substituted apart from its requires-expression");
    case ExpressionKind::BlockLiteral: {
        auto closure = expression(pattern.operand());
        if (!closure)
            return closure.failure();
        return LambdaRules(context).block_of(at, *closure);
    }
    case ExpressionKind::LabelAddress:
        return StatementRules(context).address_of_label(at,
                                                        pattern.label().name());
    /* [impl.clang]: probed again of the substituted operand */
    case ExpressionKind::ConstantProbe: {
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        if (*made == pattern.operand() && !pattern.is_value_dependent())
            return pattern;
        return ExpressionRules(context).constant_probe(at, *made);
    }
    /* [expr.unary.noexcept]/3: of the substituted operand, unevaluated */
    case ExpressionKind::Noexcept: {
        Deeper operand_of(context.within.unevaluated);
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).noexcept_of(at, *made);
    }
    case ExpressionKind::Name: {
        auto made = named(pattern);
        if (!made)
            return made.failure();
        if (*made)
            return **made;
        break;
    }
    /* (a closure type's: of the type the instantiation's capture has) */
    case ExpressionKind::Member: {
        auto bound = renamed(pattern.accessed_member());
        /* (a capture of a lambda with an explicit object parameter: of the
           type that gives it) */
        bool of_parameter = pattern.object().kind() == ExpressionKind::Name &&
                            pattern.object().type().is_dependent();
        if (!bound && !of_parameter)
            break;
        Declaration member = pattern.accessed_member();
        if (bound)
            member = *bound;
        auto object = expression(pattern.object());
        if (!object)
            return object.failure();
        if (object->type().is_dependent())
            return pattern;
        return ExpressionRules(context).data_member_access(
            at, *object, *member.as_data_member(), false);
    }
    /* (its type is the instantiation's enumeration, or its value's before
       that is complete) */
    case ExpressionKind::Enumerator: {
        if (Checked found = member_specialization(pattern.named()); !found)
            return found.failure();
        auto instance = declaration(pattern.named());
        if (*instance == pattern.named())
            return pattern;
        return new (context) EnumeratorName(at, *instance->as_enumerator());
    }
    case ExpressionKind::UnresolvedName:
        return context.not_yet(at, "temp.dep.candidate",
                               "a dependent name outside a call");
    case ExpressionKind::New:
        if (pattern.new_form().dependent)
            return dependent_new(pattern);
        break;
    /* (each analysed again of the substituted operand) */
    case ExpressionKind::Delete: {
        /* (an object of the current instantiation, or of a member class of
           it: the class instantiated has a destructor and a deallocation
           function of its own, which this uses) */
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        if (!pattern.delete_form().dependent &&
            made->type() == pattern.operand().type())
            return new (context) DeleteNode(at, *made, pattern.deleted_type(),
                                            pattern.delete_form(),
                                            pattern.deallocation_function());
        return ExpressionRules(context).delete_value(
            at, pattern.delete_form().global, pattern.delete_form().array,
            *made);
    }
    case ExpressionKind::Destroy:
        if (pattern.destroys_dependent())
            return destroyed(pattern);
        break;
    case ExpressionKind::Throw: {
        if (Checked allowed = exceptions_available(context, at, "throw");
            !allowed)
            return allowed.failure();
        auto thrown = pattern.thrown();
        if (!thrown || !thrown->is_type_dependent())
            break;
        auto made = expression(*thrown);
        if (!made)
            return made.failure();
        return ExpressionRules(context).throw_value(at, *made);
    }
    case ExpressionKind::TypeId: {
        auto object = pattern.identified_object();
        if (!pattern.identified_type().is_instantiation_dependent() &&
            !(object && object->is_type_dependent()))
            break;
        return type_identity(pattern);
    }
    default:
        break;
    }
    return SubstitutedByKind::from_operands();
}

/* the place among the parameters of the function `call` calls of the one
   whose default argument `argument` is (converted to its type, it is where
   the default argument is written) */
static Optional<uint32_t> default_argument_place(Expression call,
                                                 Expression argument)
{
    if (call.kind() != ExpressionKind::Call &&
        call.kind() != ExpressionKind::MemberCall &&
        call.kind() != ExpressionKind::Construct)
        return none_value;
    const Function called = call.called();
    uint32_t place = 0;
    for (Parameter parameter : called.parameters()) {
        if (parameter.default_argument &&
            parameter.default_argument->where() == argument.where())
            return place;
        place++;
    }
    return none_value;
}

/* [dcl.fct.default]/9: the default argument `written` of a call in a template
   is the one of the function that the instantiation calls: a
   lambda-expression of it is one closure type, whoever calls (none: `written`
   is no default argument, or the function is the same) */
Analysed<Optional<Expression>>
Substitution::default_argument(Expression call, Expression written)
{
    auto place = default_argument_place(call, written);
    /* (std::source_location::current() is of the place of the call) */
    if (!place || SourceLocationRules(context).names_place(written))
        return Optional<Expression>();
    if (Checked found = member_specialization(call.called()); !found)
        return found.failure();
    auto instance = instance_of(call.called());
    if (!instance || !instance->as_function() ||
        *instance == Declaration(call.called()))
        return Optional<Expression>();
    Function called = *instance->as_function();
    auto made = ExpressionRules(context).default_argument_of(called, *place,
                                                             call.where());
    if (!made)
        return made.failure();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = SyntaxElement(),
                  .place = call.where()});
    uint32_t at = 0;
    for (Parameter parameter : called.parameters())
        if (at++ == *place)
            made = initialization.copy_initialize(parameter.type, *made);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

Analysed<Expression> Substitution::of_substituted_operands(Expression pattern)
{
    ScratchFrame<Expression> substituted(context.scratch);
    Restore<Optional<SharedOperand>> operand(shared, shared);
    Restore<Optional<Expression>> object(new_initializer, none_value);
    if (pattern.kind() == ExpressionKind::New)
        new_initializer = pattern.object_initializer();
    bool assignment = pattern.kind() == ExpressionKind::Assignment;
    bool changed = false;
    /* (a call's callee, unresolved or a dependent member access, is
       looked up by the call) */
    bool call = pattern.kind() == ExpressionKind::Dependent &&
                pattern.dependent_form() == DependentForm::Call;
    bool conditional = pattern.kind() == ExpressionKind::Conditional;
    /* (the first operand of an operation that writes or subscripts it) */
    bool places = pattern.kind() == ExpressionKind::Dependent &&
                  (pattern.dependent_form() == DependentForm::Assignment ||
                   pattern.dependent_form() == DependentForm::Increment ||
                   pattern.dependent_form() == DependentForm::Subscript);
    /* [temp.deduct]/7: "The substitution proceeds in lexical order": of a
       reversed candidate's arguments ([over.match.oper]/3.4), the second
       first */
    Optional<Expression> second;
    uint32_t last = pattern.operand_count() - 1;
    if (pattern.kind() == ExpressionKind::Call && pattern.operand_count() > 1 &&
        pattern.operand(last).kind() != ExpressionKind::Dependent &&
        SourceReader::precedes(pattern.operand(last).where(),
                               pattern.operand(last - 1).where())) {
        auto made = expression(pattern.operand(last));
        if (!made)
            return made.failure();
        second = *made;
    }
    for (Expression child : pattern.operands()) {
        if (second && child == pattern.operand(last)) {
            changed = changed || !(*second == child);
            substituted.append(*second);
            continue;
        }
        if (child.kind() == ExpressionKind::UnresolvedName ||
            ((child.kind() == ExpressionKind::DependentMember ||
              child.kind() == ExpressionKind::DependentScopeName) &&
             call && substituted.empty())) {
            substituted.append(child);
            continue;
        }
        if (child.kind() == ExpressionKind::Dependent &&
            child.dependent_form() == DependentForm::Expansion) {
            if (Checked expanded = expand(child, substituted); !expanded)
                return expanded.failure();
            changed = true;
            continue;
        }
        auto by_default = default_argument(pattern, child);
        if (!by_default)
            return by_default.failure();
        Analysed<Expression> made = Failed{Failure::Diagnosed};
        if (*by_default)
            made = **by_default;
        else if (places && substituted.empty())
            made = place(child);
        else
            made = expression(child);
        if (!made)
            return made.failure();
        /* [temp.param]/8: a parameter given a dependent argument (an alias
           template's) is still a prvalue of its type to the built-in
           operation around it: converted when the argument is known */
        if (child.kind() == ExpressionKind::TemplateParameterValue &&
            child.is_prvalue() &&
            made->kind() != ExpressionKind::TemplateParameterValue &&
            (made->is_type_dependent() ||
             (made->is_value_dependent() && !made->is_prvalue())) &&
            pattern.kind() != ExpressionKind::Dependent &&
            pattern.kind() != ExpressionKind::DependentMember) {
            Expression converted = *made;
            made = ExpressionRules(context).made_dependent(
                child.where(), DependentForm::Cast,
                static_cast<uint8_t>(WrittenCast::Static),
                CheckedSpan<const Expression>(&converted, 1), child.type());
        }
        changed = changed || !(*made == child);
        substituted.append(*made);
        if ((assignment && child == pattern.assigned_operand()) ||
            (conditional && pattern.common_operand() == child))
            shared = SharedOperand{.from = child, .to = *made};
    }
    return of_operands(pattern, substituted, changed);
}

} // namespace cplusplus::sema

} // extern "C++"
