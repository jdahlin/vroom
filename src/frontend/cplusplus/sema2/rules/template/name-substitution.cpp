/*
 * name-substitution.cpp: [temp.dep.expr]/3, [temp.res]: a name in a
 * dependent scope, looked up in what its qualifier is with the arguments:
 * the value, the overload set or the pointer to member it names, and a call
 * of it.
 */
#include "../../context/specializations.h"
#include "templates.h"
#include "../basic/argument-dependent-lookup.h"
#include "../expression/lambda.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../overload/overloaded-address.h"

namespace cplusplus::sema2
{

/* (scoped_member's lookup, the qualifier complete; its own frame, out of
   the instantiations' recursion) */
[[gnu::noinline]] Analysed<Substitution::ScopedMember>
Substitution::looked_up_member(ScopedMember member, Location at)
{
    auto parts = member.named.as_dependent_name();
    Optional<QualifiedRegion> region;
    if (member.of) {
        region = QualifiedRegion::of_class(*member.of);
    } else if (auto e = parts->qualifier.as_enumeration()) {
        region = QualifiedRegion::of_enumeration(*e);
    }
    if (!region)
        return context.ill_formed(at, "basic.lookup.qual",
                                  "'{}' is not a class, namespace, or "
                                  "enumeration",
                                  parts->qualifier);
    if (parts->name.is_conversion()) {
        Type to = context.specialization(*parts->arguments).argument_type(0);
        auto found =
            ExpressionRules(context).conversion_lookup(at, *member.of, to);
        if (!found)
            return found.failure();
        member.found = *found;
        return member;
    }
    auto found = QualifiedNameRules(context).lookup(*region, parts->name,
                                                    SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Class> of = member.of;
    if (member.address)
        of = none_value;
    /* [class.access.base]/5: E::e is named in no class */
    if (!found->empty() && member.of)
        if (Checked checked = ExpressionRules(context).qualified_member_access(
                at, *found, of);
            !checked)
            return checked.failure();
    /* [temp.dep.type]/6: a member of an unknown specialization still: of the
       current instantiation with a dependent base */
    if (found->empty() && member.of && member.of->is_pattern() &&
        member.of->dependent_base_count()) {
        member.waits = true;
        return member;
    }
    if (found->empty() && member.of && is_undefined_specialization(*member.of))
        return incomplete_variable_type(context, at,
                                        Type::of_class(*member.of));
    if (found->empty() && member.of && member.of->may_lack_members())
        return Failed{Failure::Diagnosed};
    if (found->empty())
        return context.ill_formed(at, "basic.lookup.qual",
                                  "no member named '{}' in '{}'", parts->name,
                                  parts->qualifier);
    member.found = *found;
    return member;
}

Analysed<Substitution::ScopedMember>
Substitution::scoped_member(Expression pattern, Location at, bool address)
{
    /* (what the name's specializations require is reported where it is
       written, not at the pattern's place) */
    Restore<Location> written_at(point, at);
    auto named = written_name(pattern.dependent_named());
    if (!named)
        return named.failure();
    if (!*named)
        return invalid_type(context, at, "temp.inst",
                            "a nested-name-specifier invalid with the "
                            "template's arguments");
    auto parts = (*named)->as_dependent_name();
    ScopedMember member{.named = **named, .address = address};
    /* ([temp.dep.expr]/3: or a conversion-function-id of a dependent type) */
    if (parts->qualifier.is_dependent() ||
        (parts->name.is_conversion() &&
         context.specialization(*parts->arguments)
             .argument_type(0)
             .is_dependent())) {
        member.waits = true;
        return member;
    }
    if (auto c = parts->qualifier.as_class()) {
        if (Checked complete = TemplateRules(context).complete(*c); !complete)
            return complete.failure();
        member.of = *c;
    }
    return looked_up_member(member, at);
}

/* [temp.arg.explicit]/3: the set of `found` with `arguments`, which are
   read against the first template */
Analysed<Expression>
Substitution::explicit_overload_set(const LookupResult &found,
                                    SpecializationIndex written, Location at,
                                    bool address)
{
    ScratchFrame<Declaration> candidates(context.scratch);
    Optional<Template> first;
    for (Declaration d : found) {
        if (auto t = d.as_template())
            if (!first)
                first = *t;
        /* [temp.arg.explicit]: a template-id names templates alone */
        if (d.as_template())
            candidates.append(d);
    }
    if (!first)
        return context.ill_formed(at, "temp.names",
                                  "'{}' following the 'template' keyword does "
                                  "not refer to a template",
                                  found.first()->name());
    /* (kept as written: each template converts them) */
    ScratchFrame<TemplateArgument> read(context.scratch);
    bool dependent = false;
    for (TemplateArgument argument :
         context.specialization(written).arguments()) {
        read.append(argument);
        dependent = dependent || context.awaits_instantiation(argument);
    }
    Expression set = new (context)
        OverloadSetNode(at, candidates.span(),
                        Specializations(context).written(*first, read.span()),
                        address, dependent);
    if (dependent || address)
        return set;
    return OverloadedAddress(context).alone(set);
}

/* how many names a qualifier that names all of `region` has */
static uint8_t levels_of(Scope region)
{
    uint8_t levels = 0;
    for (Scope around = region; !around.is_global() && around.owner();
         around = around.owner()->scope())
        levels++;
    return levels;
}

Analysed<Expression> Substitution::scoped_value(const ScopedMember &member,
                                                Location at)
{
    auto parts = member.named.as_dependent_name();
    Optional<Declaration> first = member.found.first();
    ExpressionRules expressions(context);
    if (parts->arguments && !parts->name.is_conversion()) {
        Optional<Template> of;
        if (auto t = first->as_template())
            of = *t;
        if (of && of->templated() == DeclarationKind::Variable) {
            ScratchFrame<TemplateArgument> given(context.scratch);
            for (TemplateArgument argument :
                 context.specialization(*parts->arguments).arguments())
                given.append(argument);
            uint32_t written = given.size();
            auto valid = TemplateRules(context).arranged(*of, given, at);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return context.ill_formed(at, "temp.names",
                                          "template arguments invalid for "
                                          "template '{}'",
                                          of->name());
            /* [temp.dep.expr]/3: one of arguments still dependent, those of
               a member template's own parameters */
            bool dependent = false;
            for (TemplateArgument argument : given)
                dependent = dependent || context.is_dependent(argument);
            /* ([impl.clang]: mangled with the class the qualifier now is) */
            WrittenQualifier qualifier{.levels = levels_of(of->scope())};
            /* (none by default of a parameter pack's) */
            uint32_t defaulted = 0;
            if (given.size() > written)
                defaulted = given.size() - written;
            if (dependent)
                return new (context) VariableTemplateIdNode(
                    at, context.dependent_type(),
                    Specializations(context).written(
                        *of, given.span(), static_cast<uint16_t>(defaulted)),
                    ValueCategory::Lvalue, qualifier);
            auto variable = TemplateRules(context).variable_specialization(
                *of, given.span(), at);
            if (!variable)
                return variable.failure();
            return new (context) VariableName(at, *variable);
        }
        return explicit_overload_set(member.found, *parts->arguments, at,
                                     false);
    }
    if (auto variable = first->as_variable()) {
        if (Checked defined =
                TemplateRules(context).variable_named(*variable, at);
            !defined)
            return defined.failure();
        Expression name = new (context) VariableName(at, *variable);
        if (member.of)
            context.name_through(name, *member.of);
        return name;
    }
    if (auto enumerator = first->as_enumerator())
        return new (context) EnumeratorName(at, *enumerator);
    if (auto data_member = first->as_data_member()) {
        auto object = expressions.implicit_object(at, *data_member);
        if (!object)
            return object.failure();
        return expressions.data_member_access(at, *object, *data_member, false);
    }
    uint32_t declarations = 0;
    for (Declaration d : member.found) {
        (void)d;
        declarations++;
    }
    if (auto function = first->as_function()) {
        if (declarations == 1)
            return expressions.function_value(at, *function);
    }
    if (first->as_function() || first->as_template()) {
        ScratchFrame<Declaration> candidates(context.scratch);
        for (Declaration d : member.found)
            candidates.append(d);
        return Expression(new (context) OverloadSetNode(
            at, candidates.span(), none_value, false, false));
    }
    /* [temp.res]/6: a type named where a value is meant */
    return context.ill_formed(at, "temp.res",
                              "a type named by a qualified-id that is not "
                              "prefixed by 'typename'");
}

/* [temp.res]/9: a call no lookup at the definition serves and
   argument-dependent lookup finds nothing for, of a name declared only
   after the template (clang's words) */
Checked
Substitution::declared_too_late(Expression callee,
                                const ScratchFrame<Expression> &call_arguments,
                                Location at)
{
    EnteredScope defined_in(context, callee.unresolved_scope());
    Name name = callee.unresolved_name();
    LookupResult none;
    if (ArgumentDependentLookup(context, name, none, call_arguments).next())
        return done;
    auto later = NameLookup(context).unqualified(name, at);
    if (!later)
        return later.failure();
    if (later->empty())
        return done;
    return context.ill_formed(at, "temp.dep.candidate",
                              "call to function '{}' that is neither visible "
                              "in the template definition nor found by "
                              "argument-dependent lookup",
                              name);
}

/* [temp.dep.expr]/3: a call of a member of a dependent qualifier: the
   functions the substituted class has by the name, or the object's value
   called */
Analysed<Expression>
Substitution::scoped_call(Expression callee, Location at,
                          const ScratchFrame<Expression> &call_arguments,
                          const ScratchFrame<SyntaxElement> &written)
{
    auto member = scoped_member(callee, at);
    if (!member)
        return member.failure();
    if (member->waits)
        return context.not_yet(at, "temp.dep.expr",
                               "a call of a dependent callee");
    auto parts = member->named.as_dependent_name();
    ExpressionRules expressions(context);
    if (!member->found.all_functions() || !member->of) {
        auto target = scoped_value(*member, at);
        if (!target)
            return target.failure();
        return expressions.called_value(
            {.callee = {}, .at = at, .parenthesis = at, .closing = at}, *target,
            call_arguments, written);
    }
    /* (copied: the call's specializations append to their table) */
    ScratchFrame<TemplateArgument> explicit_(context.scratch);
    Optional<CheckedSpan<const TemplateArgument>> substituted;
    if (parts->arguments && !parts->name.is_conversion()) {
        for (TemplateArgument argument :
             context.specialization(*parts->arguments).arguments())
            explicit_.append(argument);
        substituted = explicit_.span();
    }
    /* [temp.dep.expr]/3: of arguments still dependent, chosen later */
    bool waits = false;
    for (TemplateArgument argument : explicit_) {
        /* (of a template not yet known, a value is its expression) */
        if (argument.kind == TemplateArgumentKind::Expression) {
            Expression value = context.expression(*argument.dependent);
            waits = waits || value.is_value_dependent();
        } else
            waits = waits || context.is_dependent(argument);
    }
    for (Expression argument : call_arguments)
        waits = waits || argument.is_type_dependent();
    Optional<Function> only;
    if (!parts->arguments)
        only = member->found.only_function();
    if (waits) {
        auto alias = written_alias(callee.scoped_alias());
        if (!alias)
            return alias.failure();
        return expressions.dependent_call(
            at,
            new (context) DependentScopeNameNode(
                at, member->named, callee.written_qualifier(), only, *alias),
            call_arguments);
    }
    Name name = parts->name;
    if (names_non_static_member(member->found) &&
        expressions.implies_object(*member->found.first())) {
        auto object = expressions.implied_object(at, member->found);
        if (!object)
            return object.failure();
        auto target = expressions.member_lookup(
            at, SyntaxElement(), at, **object, name, false, *member->of);
        if (!target)
            return target.failure();
        return expressions.member_function_call(
            SyntaxElement(), at, name, target->object, target->found,
            call_arguments, written, at, none_value, substituted, true,
            target->through);
    }
    return expressions.named_call(SyntaxElement(), at, name, member->found,
                                  false, call_arguments, written, none_value,
                                  substituted);
}

Analysed<Expression> Substitution::scoped_name(Expression pattern)
{
    Location at = pattern.where();
    auto member = scoped_member(pattern, at);
    if (!member)
        return member.failure();
    if (member->waits) {
        auto alias = written_alias(pattern.scoped_alias());
        if (!alias)
            return alias.failure();
        return new (context) DependentScopeNameNode(
            at, member->named, pattern.written_qualifier(), *alias);
    }
    return scoped_value(*member, at);
}

Analysed<Optional<Expression>>
Substitution::scoped_member_address(Location at, Expression named)
{
    auto member = scoped_member(named, at, true);
    if (!member)
        return member.failure();
    auto parts = member->named.as_dependent_name();
    if (member->waits || !member->of)
        return Optional<Expression>();
    if (parts->name.is_conversion())
        return ExpressionRules(context).conversion_address(
            at, named.where(), *member->of,
            context.specialization(*parts->arguments).argument_type(0));
    /* &T::template f<args>: the address of the set ([over.over]/1) */
    if (parts->arguments && !parts->name.is_conversion()) {
        /* (beside functions that are no templates) */
        bool of_functions = false;
        for (Declaration d : member->found)
            if (auto t = d.as_template())
                of_functions =
                    of_functions || t->templated() == DeclarationKind::Function;
        if (!of_functions)
            return Optional<Expression>();
        auto set = explicit_overload_set(member->found, *parts->arguments,
                                         named.where(), true);
        if (!set)
            return set.failure();
        if (set->is_type_dependent())
            return Optional<Expression>(*set);
        /* /3: a template-id of one specialization names it */
        auto single = OverloadedAddress(context).alone(*set);
        if (!single)
            return single.failure();
        return Optional<Expression>(*single);
    }
    return ExpressionRules(context).member_address(at, named.where(),
                                                   member->found, *member->of);
}

} // namespace cplusplus::sema2
