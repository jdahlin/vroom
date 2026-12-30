/*
 * instance-bindings.cpp: [temp.inst] what a declaration of a pattern is in
 * an instantiation: the parameters and local variables made so far
 * (Substitution::rename), and the members of the specialization the
 * pattern's class became ([temp.dep.type]/1), declared when they are named.
 */
module;

#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_expression;
import :rules_basic;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema
{

/* whether a lambda names `pattern` without a capture: of static storage
   duration, or a constant */
static bool named_uncaptured(Variable pattern)
{
    return pattern.storage_duration() != StorageDuration::Automatic ||
           pattern.is_constexpr() || pattern.type().qualifiers().const_;
}

void Substitution::record_local(Variable pattern, Variable instance)
{
    context.record_local_instance(pattern, instance);
}

/* the variable that the body around the lambda-expressions being
   instantiated has for the pattern's */
Optional<Variable> Substitution::enclosing_instance(Variable pattern) const
{
    /* ([expr.prim.lambda.capture]/7: an unevaluated operand captures
       nothing) */
    if (!named_uncaptured(pattern) && context.within.unevaluated == 0)
        return none_value;
    if (auto instance = instance_around(pattern))
        return instance->as_variable();
    return none_value;
}

Optional<Declaration> Substitution::instance_around(Declaration pattern) const
{
    Optional<Function> function = context.scope().function();
    while (function) {
        if (auto instance = context.local_instance(pattern, *function))
            return instance;
        auto member_of = function->member_of();
        if (!member_of || !member_of->is_closure())
            break;
        auto around = member_of->closure()->context();
        if (!around)
            break;
        function = around->as_function();
    }
    return none_value;
}

Optional<Declaration> Substitution::renamed(Declaration from) const
{
    for (uint32_t i = bindings.size(); i > 0; i--)
        if (bindings[i - 1].from == from)
            return bindings[i - 1].to;
    /* [temp.variadic]/3: a function parameter pack's element */
    auto pack = variables_of(from);
    if (pack && !element && pack->count == 1 &&
        names_pack(pack_variables[pack->first]))
        return pack_variables[pack->first];
    if (!pack || !element || *element >= pack->count)
        return none_value;
    return pack_variables[pack->first + *element];
}

/* `member` of an instance is the pattern's `from`: made from it, or both
   from one member of a member template's own pattern */
static bool same_member(Declaration member, Declaration from)
{
    auto origin = member.instantiated_from();
    if (!origin)
        return false;
    if (*origin == from)
        return true;
    auto shared = from.instantiated_from();
    return shared && *shared == *origin;
}

/* [temp.inst]/3: the member, among `members` of an instantiation, made
   from the pattern's member `from` */
static Optional<Declaration> member_instance(const Context &context,
                                             Scope members, Declaration from)
{
    /* (a member typedef keeps no record of what it is instantiated from:
       it is where that is) */
    bool by_place = from.as_type_alias().has_value();
    if (!(from.name() == Name(0))) {
        for (Declaration member : context.lookup_in(members, from.name()))
            if ((by_place && member.kind() == from.kind()) ||
                same_member(member, from))
                return member;
        /* ([basic.scope.hiding]/2: a class or enumeration a data member of
           its name hides, `union content { ... } content;`, is on no
           name's chain) */
        if (auto hidden = members.class_or_enumeration(from.name());
            hidden && same_member(*hidden, from))
            return hidden;
        return none_value;
    }
    for (Declaration member : members)
        if (same_member(member, from))
            return member;
    return none_value;
}

Optional<Declaration> Substitution::instance_of(Declaration pattern) const
{
    for (const Instance &current : instances)
        if (pattern == Declaration(current.pattern))
            return Declaration(current.instance);
    if (auto local = renamed(pattern))
        return local;
    auto owner = pattern.scope().owner();
    if (!owner || !owner->as_class())
        return none_value;
    auto around = instance_of(*owner);
    if (!around)
        return none_value;
    return member_instance(context, around->as_class()->members(), pattern);
}

Checked Substitution::member_specialization(Declaration named)
{
    /* [class.local]: a class of the body, or a member of one */
    if (auto local = named.local_type(); local && local->as_class() &&
                                         !instance_of(*local) &&
                                         local->is_pattern())
        if (auto made =
                TemplateRules(context).local_class(*this, *local->as_class());
            !made)
            return made.failure();
    /* ... and an enumeration of it, by its name or an enumerator's */
    Optional<Enumeration> enumeration = named.as_enumeration();
    if (auto enumerator = named.as_enumerator())
        enumeration = enumerator->enumeration();
    if (enumeration && enumeration->scope().is_block() &&
        enumeration->is_pattern() && !instance_of(*enumeration))
        if (Checked made =
                TemplateRules(context).local_enumeration(*this, *enumeration);
            !made)
            return made;
    /* (a member template's specialization, in the constraint of a guide whose
       arguments are known) */
    known_outside(named);
    if (instances.empty())
        return done;
    if (instance_of(named))
        return done;
    Optional<Class> c = named.as_class();
    Optional<Specialization> specialization;
    if (c)
        specialization = c->specialization();
    else if (auto function = named.as_function())
        specialization = function->specialization();
    else if (auto variable = named.as_variable())
        specialization = variable->specialization();
    if (!specialization) {
        auto owner = named.scope().owner();
        if (!owner || !owner->as_class())
            return done;
        if (Checked found = member_specialization(*owner); !found)
            return found;
        /* [temp.inst]/2: a type or static data member of a member class,
           named by it before anything else needed that complete */
        auto around = instance_of(*owner);
        if (!around || !around->as_class() || *around == *owner ||
            (!c && !named.as_enumeration() && !named.as_variable()))
            return done;
        if (Checked complete =
                TemplateRules(context).complete(*around->as_class());
            !complete)
            return complete;
        /* ([temp.inst]/2: its members are declared in order, and this one's
           place is not reached) */
        if (named.as_variable() &&
            !Type::of_class(*around->as_class()).is_complete()) {
            Failed failed = context.ill_formed(
                point, "temp.inst",
                "no member '{}' in '{}'; it has not yet been instantiated",
                named.name(), *around);
            context.note(named.where(),
                         "not-yet-instantiated member is declared here");
            return failed;
        }
        return done;
    }
    Template of = specialization->of();
    if (Checked found = member_specialization(of); !found)
        return found;
    Optional<Template> mapped = declaration(of)->as_template();
    if (!mapped || *mapped == of)
        return done;
    /* [temp.inst]/2: the arguments too are the specialization's: a
       default of a member template of the current instantiation names its
       class's parameters.  (Read by position: a specialization made below
       appends to their table) */
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (uint32_t i = 0; i < specialization->argument_count(); i++) {
        TemplateArgument argument = specialization->argument(i);
        if (c) {
            given.append(argument);
            continue;
        }
        auto substituted =
            substituted_argument(argument, ArgumentMatching::Matched);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return context.not_yet(point, "temp.inst",
                                   "a member template's argument invalid "
                                   "with the class's arguments");
        given.append(**substituted);
    }
    if (named.as_variable()) {
        auto made = TemplateRules(context).variable_specialization(
            *mapped, given.span(), point);
        if (!made)
            return made.failure();
        rename(named, *made);
        return done;
    }
    if (!c) {
        auto made = TemplateRules(context).function_specialization(
            *mapped, given.span());
        if (!made)
            return made.failure();
        if (!*made)
            return context.not_yet(point, "temp.inst",
                                   "a member function template's "
                                   "specialization invalid with the class's "
                                   "arguments");
        rename(named, **made);
        return done;
    }
    auto instance = TemplateRules(context).class_specialization(
        *mapped, given.span(), point);
    if (!instance)
        return instance.failure();
    if (Checked complete = TemplateRules(context).complete(*instance);
        !complete)
        return complete;
    current_instantiation(*c, *instance);
    return done;
}

/* a member of the class outside() maps is named: the member of its
   specialization, which is instantiated for it ([temp.inst]/2), when the
   class is known */
void Substitution::instantiate_outside()
{
    auto c = outside_of->named.as_class();
    if (!c || outside_of->named.is_dependent() ||
        !TemplateRules(context).complete(*c)) {
        names_member = true;
        return;
    }
    current_instantiation(outside_of->pattern, *c);
}

void Substitution::map_outside(Declaration named)
{
    if (within_outside(named) && !instance_of(outside_of->pattern))
        instantiate_outside();
}

/* ... when the class is known */
void Substitution::known_outside(Declaration named)
{
    if (outside_of && !outside_of->named.is_dependent())
        map_outside(named);
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto bound = renamed(from))
        return bound;
    /* [temp.friend], [temp.inst]/3: a friend a definition in the class
       template first declares: the one its specialization has */
    if (from.as_function() && from.is_hidden())
        for (const Instance &current : instances)
            for (Optional<FriendIndex> f = current.instance.first_friend();
                 f;) {
                Declaration made = context.next_friend(f);
                if (made.instantiated_from() == Optional<Declaration>(from))
                    return made;
            }
    map_outside(from);
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    /* (an unscoped enumeration's enumerator is a member of the class, a
       scoped one's of the enumeration) */
    auto instance = instance_of(*owner);
    if (!instance)
        return from;
    Scope members = from.scope();
    if (auto c = instance->as_class())
        members = c->members();
    else if (auto enumeration = instance->as_enumeration()) {
        /* [temp.inst]/3: named: defined (a failure is reported there) */
        (void)TemplateRules(context).define(*enumeration);
        members = enumeration->members();
    }
    if (auto member = member_instance(context, members, from))
        return member;
    /* [temp.inst]/2: a member class named for its member: instantiated (a
       failure is reported there) */
    if (auto c = instance->as_class(); c && !Type::of_class(*c).is_complete()) {
        (void)TemplateRules(context).complete(Type::of_class(*c), from.where());
        if (auto member = member_instance(context, c->members(), from))
            return member;
    }
    return from;
}

} // namespace cplusplus::sema

} // extern "C++"
