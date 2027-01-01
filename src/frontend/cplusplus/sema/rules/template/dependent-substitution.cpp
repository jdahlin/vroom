/*
 * dependent-substitution.cpp: [temp.dep.expr], [temp.dep.candidate] an
 * operation whose meaning waited for its operands' types: built by the rule
 * of its form on the substituted operands, or kept while they are dependent
 * still (a member template's own parameters).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_basic;
import :rules_template;
import :rules_expression;
import :rules_class;
import :rules_declaration;
import :rules_initialization;
import :rules_overload;

extern "C++" {

namespace cplusplus::sema
{

/* the callee of a dependent call with what it depends on substituted, the
   name still to be looked up */
Analysed<Expression> Substitution::callee(Expression pattern)
{
    Location at = pattern.where();
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto object = expression(pattern.dependent_object());
        if (!object)
            return object.failure();
        member_object =
            SharedOperand{.from = pattern.dependent_object(), .to = *object};
        auto named = written_name(pattern.dependent_named());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return new (context) DependentMemberNode(at, *object, **named,
                                                 pattern.is_dependent_arrow(),
                                                 pattern.written_qualifier());
    }
    if (pattern.kind() == ExpressionKind::DependentScopeName) {
        if (pattern.only_function())
            return pattern;
        auto named = written_name(pattern.dependent_named());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        /* (a class that a template-id named is one more level written) */
        WrittenQualifier written = pattern.written_qualifier();
        if ((*named)->as_dependent_name()->qualifier.as_class() &&
            pattern.scoped_qualifier().as_dependent_specialization())
            written.levels++;
        auto alias = written_alias(pattern.scoped_alias());
        if (!alias)
            return alias.failure();
        return new (context)
            DependentScopeNameNode(at, **named, written, *alias);
    }
    if (pattern.kind() != ExpressionKind::UnresolvedName)
        return pattern;
    if (pattern.type().as_dependent_name()) {
        auto named = written_name(pattern.type());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return new (context) UnresolvedNameNode(
            at, pattern.unresolved_name(), pattern.unresolved_scope(),
            pattern.unresolved_before(), **named, pattern.written_qualifier());
    }
    auto specified = pattern.type().as_dependent_specialization();
    if (!specified)
        return pattern;
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_written_arguments(*specified, given);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "an explicit template argument invalid "
                                  "with the template's arguments");
    return new (context) UnresolvedNameNode(
        at, pattern.unresolved_name(), pattern.unresolved_scope(),
        pattern.unresolved_before(),
        Specializations(context).written(
            context.specialization(*specified).of(), given.span()),
        pattern.written_qualifier());
}

/* the alias a qualifier that still depends is written by, with the arguments
   substituted (one invalid makes no name: the qualifier is what it stands
   for) */
Analysed<WrittenAlias> Substitution::written_alias(WrittenAlias pattern)
{
    if (!pattern.template_id)
        return pattern;
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_written_arguments(*pattern.template_id, given);
    if (!valid)
        return valid.failure();
    WrittenAlias made{.members = pattern.members};
    if (*valid)
        made.template_id =
            Specializations(context)
                .written(context.specialization(*pattern.template_id).of(),
                         given.span())
                .as_dependent_specialization();
    return made;
}

/* [temp.dep.expr]: whether an argument of a call, its operands after the
   callee, is type-dependent */
static bool waits_for_arguments(const ScratchFrame<Expression> &operands)
{
    for (uint32_t i = 1; i < operands.size(); i++)
        if (operands[i].is_type_dependent())
            return true;
    return false;
}

/* the callee `target` of a call that waits for its arguments' types, with
   the one function its qualifier, which depends on nothing now, names */
Analysed<Expression> Substitution::waiting_callee(Expression target)
{
    if (target.kind() != ExpressionKind::DependentScopeName ||
        target.only_function() || target.scoped_qualifier().is_dependent() ||
        target.dependent_named().as_dependent_name()->arguments)
        return target;
    Location at = target.where();
    auto member = scoped_member(target, at);
    if (!member)
        return member.failure();
    auto only = member->found.only_function();
    if (!only)
        return target;
    return new (context) DependentScopeNameNode(
        at, member->named, target.written_qualifier(), only);
}

Failed Substitution::invalid_arguments(Location at)
{
    return invalid_type(context, at, "temp.inst",
                        "a type invalid with the template's arguments");
}

/* [temp.dep.expr]/5: whether a member's written name still depends: its
   qualifier or an argument of its template-id */
bool Substitution::waits(Type named) const
{
    auto parts = named.as_dependent_name();
    if (!parts->qualifier.is_placeholder() && parts->qualifier.is_dependent() &&
        !in_object_class(parts->qualifier))
        return true;
    if (parts->arguments)
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            if (context.awaits_instantiation(argument))
                return true;
    return false;
}

/* [temp.dep.candidate]/1: "the candidate functions are found using the usual
   lookup rules from the template definition context": the declarations of
   `callee`'s name made before it (argument-dependent lookup adds those of the
   instantiation context, Note 1); of a namespace's member written qualified,
   those of that namespace alone ([namespace.qual]/2) */
Analysed<LookupResult> Substitution::found_at_definition(
    Expression callee, Location at,
    Optional<CheckedSpan<const Expression>> called_with)
{
    Name name = callee.unresolved_name();
    Scope region = callee.unresolved_scope();
    WrittenQualifier qualifier = callee.written_qualifier();
    EnteredScope defined_in(context, region);
    NameLookup as_at_definition(context);
    as_at_definition.before(callee.unresolved_before());
    Optional<Scope> qualified;
    if ((qualifier.levels != 0 || qualifier.global) &&
        region.kind() == ScopeKind::Namespace)
        qualified = region;
    if (context.watch()) {
        /* (else only a class's member is asked for) */
        Context::SearchedWith searched = {.waits = !called_with};
        if (called_with) {
            searched = ArgumentDependentLookup::searched_by_call(context,
                                                                 *called_with);
            if (auto named = callee.type().as_dependent_specialization())
                searched.specified =
                    context.specialization(*named).argument_count();
            if (callee.type().as_dependent_name())
                searched.specified = UINT8_MAX;
        }
        return ArgumentDependentLookup::found_for(
            context, as_at_definition, qualified, name, at, searched,
            callee.where().token_number());
    }
    if (qualified)
        return as_at_definition.in_namespace(*qualified, name, at);
    return as_at_definition.unqualified(name, at);
}

/* [temp.dep.type]/5: `callee`, the name of a call that still depends, looked
   up from now on in the specialization of the class it is a member of, which
   a later substitution does not know */
Analysed<Expression> Substitution::member_of_instance(Expression callee)
{
    if (instances.empty())
        return callee;
    Name name = callee.unresolved_name();
    auto found = found_at_definition(callee, callee.where());
    if (!found)
        return found.failure();
    auto first = found->first();
    if (!first)
        return callee;
    Optional<Declaration> owner = first->scope().owner();
    if (auto naming = found->naming())
        owner = Declaration(*naming);
    if (!owner)
        return callee;
    auto instance = instance_of(*owner);
    if (!instance || !instance->as_class())
        return callee;
    return new (context) UnresolvedNameNode(
        callee.where(), name, instance->as_class()->members(),
        context.next_declaration(), callee.type(), callee.written_qualifier());
}

/* [temp.mem], [temp.alias]/2: an operation whose operands still depend
   on a template's parameters this substitution leaves, or on the
   template's the arguments came from: made again as it is, on the
   substituted operands (none: nothing does) */
Analysed<Optional<Expression>>
Substitution::still_dependent(Expression pattern,
                              const ScratchFrame<Expression> &operands)
{
    bool call = pattern.dependent_form() == DependentForm::Call;
    bool dependent = false;
    ScratchFrame<Expression> made(context.scratch);
    for (Expression operand : operands) {
        if (!call || !made.empty()) {
            dependent = dependent || operand.is_type_dependent();
            made.append(operand);
            continue;
        }
        auto target = callee(operand);
        if (target && waits_for_arguments(operands))
            target = waiting_callee(*target);
        if (target && target->kind() == ExpressionKind::UnresolvedName)
            target = member_of_instance(*target);
        if (!target)
            return target.failure();
        made.append(*target);
        if (target->kind() == ExpressionKind::DependentMember)
            dependent = target->dependent_object().is_type_dependent() ||
                        waits(target->dependent_named());
        else if (target->kind() == ExpressionKind::DependentScopeName)
            dependent = target->scoped_qualifier().is_dependent();
        else if (auto specified = target->type().as_dependent_specialization())
            for (TemplateArgument argument :
                 context.specialization(*specified).arguments())
                dependent = dependent || context.awaits_instantiation(argument);
        else if (target->kind() != ExpressionKind::UnresolvedName)
            dependent = target->is_type_dependent();
        else if (target->type().as_dependent_name())
            dependent = waits(target->type());
    }
    Type result = pattern.type();
    if ((pattern.dependent_form() == DependentForm::Cast ||
         pattern.dependent_form() == DependentForm::Construct ||
         pattern.dependent_form() == DependentForm::Initialize) &&
        !pattern.is_decay_copy()) {
        auto to = type(result);
        if (!to)
            return to.failure();
        if (!*to)
            return invalid_arguments(pattern.where());
        result = **to;
        /* ([dcl.type.class.deduct]: deduced now from the operands) */
        dependent = dependent || ClassDeduction::at_instantiation(result);
    }
    if (!dependent)
        return Optional<Expression>();
    if (call && ExpressionRules::never_called(made[0]))
        return ExpressionRules(context).not_a_function(pattern.where(),
                                                       made[0].type());
    return Optional<Expression>(
        context.rebuilt(pattern, made.span(), result, none_value));
}

/* [temp.dep.expr]: the operation of a dependent node, analysed on its
   substituted operands by its own rule */
Analysed<Expression>
Substitution::dependent(Expression pattern,
                        const ScratchFrame<Expression> &operands)
{
    Location at = pattern.where();
    ExpressionRules expressions(context);
    if (pattern.kind() == ExpressionKind::DependentMember) {
        member_object = SharedOperand{.from = pattern.dependent_object(),
                                      .to = operands[0]};
        auto member = dependent_member(pattern);
        if (!member)
            return member.failure();
        return expressions.member_expression(*member);
    }
    /* (deduced as its operand, the New, was substituted) */
    if (pattern.dependent_form() == DependentForm::DeducedNew)
        return operands[0];
    if (pattern.dependent_form() == DependentForm::Suspend) {
        Optional<Expression> operand;
        if (!operands.empty())
            operand = operands[0];
        return CoroutineRules(context, at, pattern.operator_lookup_point())
            .instantiated(
                static_cast<CoroutineKeyword>(pattern.dependent_operator()),
                operand);
    }
    if (pattern.dependent_form() == DependentForm::GenericSelection ||
        pattern.dependent_form() == DependentForm::GenericAssociation) {
        /* (a default association's or a controlling expression's: no type of
           its own) */
        Type of = pattern.type();
        if (!pattern.dependent_operator()) {
            auto named = type(of);
            if (!named)
                return named.failure();
            if (!*named)
                return invalid_arguments(at);
            of = **named;
        }
        if (pattern.dependent_form() == DependentForm::GenericSelection) {
            ScratchFrame<Expression> associations(context.scratch);
            for (Expression operand : operands)
                associations.append(operand);
            Optional<Expression> controlling;
            if (pattern.dependent_operator()) {
                controlling = operands[operands.size() - 1];
                associations.truncate(operands.size() - 1);
                auto control = expressions.controlling_type(*controlling);
                if (!control)
                    return control.failure();
                of = *control;
            }
            return expressions.generic_selection(at, of, controlling,
                                                 associations);
        }
        return Expression(
            context.rebuilt(pattern, operands.span(), of, none_value));
    }
    auto kept = still_dependent(pattern, operands);
    if (!kept)
        return kept.failure();
    if (*kept)
        return **kept;
    uint8_t op = pattern.dependent_operator();
    expressions.template_wrote = pattern.operator_lookup_point();
    switch (pattern.dependent_form()) {
    case DependentForm::Binary:
        return expressions.binary_values(at, static_cast<BinaryOperator>(op),
                                         operands[0], operands[1]);
    case DependentForm::Unary:
        return expressions.unary_values(at, static_cast<UnaryOperator>(op),
                                        operands[0]);
    case DependentForm::Assignment: {
        Optional<BinaryOperator> compound;
        if (op != 0)
            compound = static_cast<BinaryOperator>(op - 1);
        return expressions.assignment_values(at, compound, operands[0],
                                             operands[1]);
    }
    case DependentForm::Increment:
        return expressions.increment_values(at, op, operands[0]);
    case DependentForm::Logical:
        return expressions.logical_values(at, op != 0, operands[0],
                                          operands[1]);
    case DependentForm::Comma:
        return expressions.comma_values(at, operands[0], operands[1]);
    case DependentForm::MemberPointer:
        return expressions.member_pointer_values(at, op != 0, operands[0],
                                                 operands[1]);
    case DependentForm::Conditional:
        if (op != 0)
            return expressions.omitted_conditional_values(at, at, operands[0],
                                                          operands[1]);
        return expressions.conditional_values(at, at, operands[0], operands[1],
                                              operands[2]);
    case DependentForm::Subscript:
        return expressions.subscripts_values(at, operands);
    case DependentForm::AddressOf:
        /* [over.over]/1: the address of an overload set waits for its
           target */
        if (operands[0].kind() == ExpressionKind::OverloadSet)
            return OverloadedAddress(context).with_address(at, operands[0]);
        return expressions.address_or_indirection(at, false, operands[0]);
    case DependentForm::Indirection: {
        if (pattern.dependent_operator() == 0)
            return expressions.address_or_indirection(at, true, operands[0]);
        /* [over.ref]/1: x->~T() of a class is (x.operator->())->~T() */
        auto pointer = expressions.arrow_operand(at, operands[0]);
        if (!pointer)
            return pointer.failure();
        if (pointer->type().as_class())
            return context.ill_formed(
                at, "expr.ref",
                "member reference type '{}' is not a pointer; did you mean "
                "to use '.'?",
                pointer->type());
        return expressions.address_or_indirection(at, true, *pointer);
    }
    case DependentForm::VaArg: {
        auto named = type(pattern.type());
        if (!named)
            return named.failure();
        if (!*named)
            return invalid_arguments(at);
        return expressions.va_arg_value(at, SyntaxElement(), operands[0],
                                        **named);
    }
    case DependentForm::Cast: {
        /* [expr.cast], [expr.type.conv]/2, the named casts: the cast
           written, to the substituted type */
        auto to_substituted = type(pattern.type());
        if (!to_substituted)
            return to_substituted.failure();
        Optional<Type> to = *to_substituted;
        if (!to)
            return invalid_type(context, at, "temp.inst",
                                "a type invalid with the template's "
                                "arguments");
        auto written = static_cast<WrittenCast>(pattern.dependent_operator());
        if (written == WrittenCast::ConvertVector)
            return expressions.convert_vector(at, *to, operands[0]);
        if (written == WrittenCast::Implicit)
            return InitializationRules(context).copy_initialize(*to,
                                                                operands[0]);
        /* [expr.type.conv]/2: T(e) of a class type direct-initializes */
        if (written == WrittenCast::Functional && to->as_class()) {
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Temporary,
                          .place = at,
                          .cast = cast_spelling(WrittenCast::Functional)});
            ScratchFrame<Expression> given(context.scratch);
            given.append(operands[0]);
            auto made = initialization.of_type(
                initialization.direct_initialize(*to, at, given), *to);
            if (made)
                context.constructed(*made, written, given.span());
            return made;
        }
        return expressions.explicit_conversion(at, *to, operands[0], written);
    }
    case DependentForm::Construct: {
        /* [dcl.init]/17.6.2, /16.3: T(args) direct-initialized */
        auto written =
            static_cast<DependentConstruct>(pattern.dependent_operator());
        if (written == DependentConstruct::DecayCopy ||
            written == DependentConstruct::BracedDecayCopy)
            return ExpressionRules(context).decay_copy(
                at, operands[0],
                written == DependentConstruct::BracedDecayCopy);
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return invalid_type(context, at, "temp.inst",
                                "a type invalid with the template's "
                                "arguments");
        /* [expr.type.conv]/2: an object of the type: a complete one */
        if (Checked made = TemplateRules(context).complete(*destination, at);
            !made)
            return made.failure();
        if (destination->as_class() && !destination->is_complete())
            return context.ill_formed(at, "expr.type.conv",
                                      "'{}' is an incomplete type",
                                      *destination);
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (written == DependentConstruct::Subobject ||
            written == DependentConstruct::BracedSubobject)
            kind = InitializedEntity::Kind::Base;
        InitializedEntity entity{.kind = kind, .place = at};
        /* (T{args}'s destructor is potentially invoked, [class.dtor]/15) */
        if (written == DependentConstruct::Cast ||
            (written == DependentConstruct::Braced &&
             pattern.is_written_object())) {
            entity.kind = InitializedEntity::Kind::Temporary;
            entity.cast = cast_spelling(WrittenCast::Functional);
        }
        InitializationRules initialization(context, entity);
        /* [dcl.init.list]/3: T{args} */
        if (written == DependentConstruct::Braced ||
            written == DependentConstruct::BracedSubobject) {
            auto made =
                initialization.of_type(initialization.list_initialize(
                                           *destination, operands[0], false),
                                       *destination);
            if (!made)
                return made.failure();
            /* (part of a symbol the outer arguments alone are known of) */
            if (written == DependentConstruct::Braced &&
                operands[0].kind() == ExpressionKind::BracedList)
                context.braced(*made, operands[0].operand_count());
            if (pattern.is_written_object())
                InitializationRules(context).written_object(*made);
            return ExpressionRules(context).braced_as_written(
                *made, *destination, operands[0]);
        }
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
        auto made = initialization.of_type(
            initialization.direct_initialize(*destination, at, given),
            *destination);
        if (made && kind != InitializedEntity::Kind::Base)
            context.constructed(*made, WrittenCast::Functional, given.span());
        return made;
    }
    case DependentForm::Initialize: {
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return invalid_type(context, at, "temp.inst",
                                "a type invalid with the template's "
                                "arguments");
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (static_cast<InitializedEntity::Kind>(
                pattern.dependent_operator()) ==
            InitializedEntity::Kind::Return)
            kind = InitializedEntity::Kind::Return;
        InitializedEntity entity{.kind = kind, .place = at};
        if (kind == InitializedEntity::Kind::Return)
            entity.returned = destination->as_class();
        InitializationRules initialization(context, entity);
        if (kind == InitializedEntity::Kind::Return)
            return initialization.returned_value(*destination, operands[0]);
        return initialization.copy_initialize(*destination, operands[0]);
    }
    case DependentForm::Call: {
        /* [temp.dep.candidate]: "the usual lookup rules ... from the
           template definition context" and argument-dependent lookup from
           both contexts (the instantiation's: the functions declared
           before the end of the translation unit, [temp.point]/7) */
        Expression callee = operands[0];
        ScratchFrame<Expression> call_arguments(context.scratch);
        for (uint32_t i = 1; i < operands.size(); i++)
            call_arguments.append(operands[i]);
        ScratchFrame<SyntaxElement> written(context.scratch);
        if (callee.kind() == ExpressionKind::DependentMember) {
            auto member = dependent_member(callee);
            if (!member)
                return member.failure();
            if (member->found.empty() || !member->found.all_functions()) {
                auto target = expressions.member_expression(*member);
                if (target && target->kind() == ExpressionKind::Property)
                    target = expressions.property_read(*target);
                if (!target)
                    return target.failure();
                return expressions.called_value(
                    {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                    *target, call_arguments, written);
            }
            /* (copied: the call's specializations append to their
               table) */
            ScratchFrame<TemplateArgument> explicit_(context.scratch);
            Optional<CheckedSpan<const TemplateArgument>> substituted;
            if (member->substituted) {
                for (TemplateArgument argument :
                     context.specialization(*member->substituted).arguments())
                    explicit_.append(argument);
                substituted = explicit_.span();
            }
            return expressions.member_function_call(
                SyntaxElement(), at, member->name, member->object,
                member->found, call_arguments, written, at, none_value,
                substituted, member->qualified, member->through);
        }
        if (callee.kind() == ExpressionKind::DependentScopeName)
            return scoped_call(callee, at, call_arguments, written);
        /* [over.call.func]: (&f)(...), of the overload set the callee
           became */
        if (callee.kind() == ExpressionKind::OverloadSet &&
            !callee.is_type_dependent())
            return expressions.overload_set_call(SyntaxElement(), at, callee,
                                                 call_arguments, written);
        /* (a callee of any other form is substituted already) */
        if (callee.kind() != ExpressionKind::UnresolvedName)
            return expressions.called_value(
                {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                callee, call_arguments, written);
        Name name = callee.unresolved_name();
        bool parenthesized = static_cast<DependentCallee>(op) ==
                             DependentCallee::ParenthesizedName;
        auto looked_up = found_at_definition(callee, at, call_arguments.span());
        if (!looked_up)
            return looked_up.failure();
        LookupResult found = *looked_up;
        /* (functions the body declares, bound to the instance's: those its
           own block has declared so far) */
        bool of_block = false;
        for (Declaration d : found)
            for (const Binding &made : bindings)
                of_block = of_block || (d.as_function() && made.from == d);
        if (of_block) {
            auto declared = NameLookup(context).unqualified(name, at);
            if (!declared)
                return declared.failure();
            found = *declared;
        }
        /* (... and to that of the body around a generic lambda, whose call
           operator is instantiated apart from it) */
        ScratchFrame<Declaration> around(context.scratch);
        bool instantiated = false;
        for (Declaration d : found) {
            auto instance = Optional<Declaration>();
            if (!of_block && d.as_function())
                instance = instance_around(d);
            instantiated = instantiated || instance.has_value();
            around.append(instance.value_or(d));
        }
        if (instantiated)
            found = context.found_together(around.span());
        /* [temp.dep.type]/5: a member of the current instantiation: the
           specialization's */
        /* (the class the name was looked up in: the member's own, or a
           base's, [class.access.base]/5 naming the derived class) */
        if (auto first = found.first()) {
            Optional<Declaration> owner = first->scope().owner();
            if (auto naming = found.naming())
                owner = Declaration(*naming);
            if (owner)
                known_outside(*owner);
            if (owner)
                if (auto instance = instance_of(*owner);
                    instance && instance->as_class()) {
                    if (Checked made = TemplateRules(context).complete(
                            *instance->as_class());
                        !made)
                        return made.failure();
                    auto members = MemberLookupRules(context).lookup(
                        *instance->as_class(), name, at);
                    if (!members)
                        return members.failure();
                    found = members->found;
                }
        }
        /* (of a template-id lookup found no template for) */
        bool unfound = callee.type().as_dependent_name().has_value();
        if (unfound && !parenthesized)
            found = template_candidates(found);
        for (Declaration d : found)
            if (!d.as_function() && !d.as_template())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a dependent call through an object");
        if (found.empty() && !parenthesized) {
            auto builtin = expressions.builtin_call(
                SyntaxElement(), at, name, call_arguments, written, at);
            if (!builtin)
                return builtin.failure();
            if (*builtin)
                return **builtin;
            /* [lex.name]/3: a reserved name nothing declares; with an
               argument of a class type, the classes' friends were asked
               ([basic.lookup.argdep]) and the call is simply invalid */
            bool of_classes = false;
            for (Expression argument : call_arguments) {
                Type type = argument.type();
                while (auto pointer = type.as_pointer())
                    type = pointer->pointee();
                of_classes = of_classes || type.as_class().has_value();
            }
            if (context.is_builtin_of_clang(name) && !of_classes &&
                !ArgumentDependentLookup(context, name, found, call_arguments)
                     .finds_any())
                return context.not_yet(at, "lex.name",
                                       "a builtin of the implementation");
        }
        /* [temp.arg.explicit]: a template-id's explicit arguments,
           substituted */
        ScratchFrame<TemplateArgument> specified(context.scratch);
        auto explicit_ = callee.type().as_dependent_specialization();
        if (explicit_) {
            auto valid = substituted_written_arguments(*explicit_, specified);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return context.ill_formed(at, "temp.deduct",
                                          "an explicit template argument "
                                          "invalid with the template's "
                                          "arguments");
        }
        if (unfound) {
            auto named = written_name(callee.type());
            if (!named)
                return named.failure();
            if (!*named)
                return invalid_arguments(at);
            for (TemplateArgument argument :
                 (*named)->dependent_name_arguments()->arguments())
                specified.append(argument);
        }
        /* ([basic.lookup.argdep]/1: an unqualified name's alone, that is
           not in parentheses) */
        WrittenQualifier qualifier = callee.written_qualifier();
        bool unqualified = qualifier.levels == 0 && !qualifier.global;
        /* [temp.dep]/3: a member of a dependent base, which the lookup of an
           unqualified name does not find */
        if (unqualified && !parenthesized && found.empty() &&
            !ArgumentDependentLookup(context, name, found, call_arguments)
                 .finds_any()) {
            auto members = unfound_member(callee, at);
            if (!members)
                return members.failure();
            found = *members;
        }
        if (found.empty() && !parenthesized) {
            if (Checked visible = declared_too_late(callee, call_arguments, at);
                !visible)
                return visible.failure();
        }
        Optional<CheckedSpan<const TemplateArgument>> given;
        if (explicit_ || unfound)
            given = CheckedSpan<const TemplateArgument>(specified.span());
        /* [class.mfct.non-static]/3: a member of the instance */
        auto call = [&](const LookupResult &candidates,
                        Optional<bool &> none_viable) -> Analysed<Expression> {
            auto object = expressions.implied_object(at, candidates);
            if (!object)
                return object.failure();
            if (*object)
                return expressions.member_function_call(
                    SyntaxElement(), at, name, **object, candidates,
                    call_arguments, written, at, none_value, given);
            if (Checked checked = expressions.defined_builtin_call(
                    at, name, candidates, call_arguments, written, at);
                !checked)
                return checked.failure();
            return expressions.named_call(SyntaxElement(), at, name, candidates,
                                          unqualified && !parenthesized,
                                          call_arguments, written, none_value,
                                          given, none_viable);
        };
        /* [impl.clang]: with -fms-compatibility, a dependent base's member
           where no function found takes the arguments */
        if (!unqualified || !context.microsoft_compatible())
            return call(found, none_value);
        bool none_viable = false;
        auto made = call(found, none_viable);
        if (!none_viable)
            return made;
        auto members = unfound_member(callee, at);
        if (!members)
            return members.failure();
        if (members->empty())
            return call(found, none_value);
        return call(*members, none_value);
    }
    default:
        return context.not_yet(at, "temp.inst",
                               "this dependent expression instantiated");
    }
}

/* [temp.dep]/3: the members of the classes around the call of the name
   `callee`, which its lookup did not find: those of dependent bases */
Analysed<LookupResult> Substitution::unfound_member(Expression callee,
                                                    Location at)
{
    LookupResult found;
    for (Optional<Scope> s = callee.unresolved_scope(); s && found.empty();
         s = s->enclosing()) {
        auto owner = s->owner();
        if (!owner || !owner->as_class())
            continue;
        known_outside(*owner);
        auto instance = instance_of(*owner);
        if (!instance || !instance->as_class())
            continue;
        Class c = *instance->as_class();
        if (Checked made = TemplateRules(context).complete(c); !made)
            return made.failure();
        auto members = DependentBaseLookup(context).called_member(
            c, callee.unresolved_name(), at);
        if (!members)
            return members.failure();
        found = *members;
    }
    return found;
}

/* [temp.dep.expr]/5: E1.name, E1 substituted, the name looked up in its
   class */
Analysed<MemberLookup> Substitution::dependent_member(Expression pattern)
{
    Location at = pattern.where();
    Optional<Expression> made;
    if (member_object && member_object->from == pattern.dependent_object())
        made = member_object->to;
    member_object = none_value;
    if (!made) {
        auto object = expression(pattern.dependent_object());
        if (!object)
            return object.failure();
        made = *object;
    }
    Expression object = *made;
    auto named = written_name(pattern.dependent_named());
    if (!named)
        return named.failure();
    if (!*named)
        return invalid_arguments(at);
    auto parts = (*named)->as_dependent_name();
    bool arrow = pattern.is_dependent_arrow();
    MemberLookup still{.object = object,
                       .place = at,
                       .name = parts->name,
                       .found = {},
                       .arrow = arrow,
                       .dependent = true,
                       .written = **named,
                       .written_qualifier = pattern.written_qualifier()};
    bool of_object = in_object_class(parts->qualifier);
    if (object.is_type_dependent() ||
        (!parts->qualifier.is_placeholder() && !of_object &&
         parts->qualifier.is_dependent()))
        return still;
    Optional<Class> naming;
    if (of_object) {
        auto qualified = object_class_member(
            at, object, parts->qualifier.as_dependent_name()->name, arrow);
        if (!qualified)
            return qualified.failure();
        naming = *qualified;
    } else if (!parts->qualifier.is_placeholder()) {
        naming = parts->qualifier.as_class();
        if (!naming)
            return context.ill_formed(at, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      parts->qualifier);
    }
    Optional<Type> converts_to;
    if (parts->name.is_conversion()) {
        converts_to =
            context.specialization(*parts->arguments).argument_type(0);
        if (converts_to->is_dependent())
            return still;
    }
    auto found = ExpressionRules(context).member_lookup(
        at, SyntaxElement(), at, object, parts->name, arrow, naming,
        converts_to);
    if (!found)
        return found.failure();
    MemberLookup looked_up = *found;
    if (looked_up.dependent) {
        looked_up.written = **named;
        return looked_up;
    }
    looked_up.qualified = naming.has_value();
    if (!converts_to)
        looked_up.substituted = parts->arguments;
    return looked_up;
}

/* [expr.new]: a dependent one, analysed again of the substituted type,
   bound, new-placement and clauses */
/* one expression of an expression-list, or the elements of a pack
   expansion ([temp.variadic]/5) */
Checked Substitution::operand_of_list(Expression operand,
                                      ScratchFrame<Expression> &made)
{
    if (operand.kind() == ExpressionKind::Dependent &&
        operand.dependent_form() == DependentForm::Expansion)
        return expand(operand, made);
    auto one = expression(operand);
    if (!one)
        return one.failure();
    made.append(*one);
    return done;
}

Analysed<Expression> Substitution::dependent_new(Expression pattern)
{
    Location at = pattern.where();
    NewForm form = pattern.new_form();
    auto allocated = type(pattern.type().as_pointer()->pointee());
    if (!allocated)
        return allocated.failure();
    if (!*allocated)
        return invalid_type(context, at, "temp.inst",
                            "a type invalid with the template's "
                            "arguments");
    if (form.unbounded)
        allocated = Optional<Type>(context.array_of(**allocated, none_value));
    NewParts parts{.written = {},
                   .at = at,
                   .global = form.global,
                   .allocated = **allocated,
                   .count = none_value,
                   .form = form.written,
                   .braced = {}};
    if (auto count = pattern.element_count()) {
        auto made = expression(*count);
        if (!made)
            return made.failure();
        parts.count = *made;
    }
    /* (a frame is filled while it is the top one: the clauses, then the
       new-placement's arguments before them) */
    uint32_t start = pattern.placement_start();
    ScratchFrame<Expression> clauses(context.scratch);
    uint32_t position = 0;
    for (Expression operand : pattern.operands())
        if (position++ >= start + form.placement) {
            if (Checked made = operand_of_list(operand, clauses); !made)
                return made.failure();
        }
    ScratchFrame<Expression> placement(context.scratch);
    position = 0;
    for (Expression operand : pattern.operands()) {
        if (position >= start && position < start + form.placement) {
            if (Checked made = operand_of_list(operand, placement); !made)
                return made.failure();
        }
        position++;
    }
    return ExpressionRules(context).new_values(parts, placement, clauses);
}

} // namespace cplusplus::sema

} // extern "C++"
