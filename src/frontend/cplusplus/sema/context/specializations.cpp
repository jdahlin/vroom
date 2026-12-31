/*
 * specializations.cpp: the specializations as they are published
 * (specializations.h).
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema
{

Optional<Specialization>
Specializations::find(Template of,
                      CheckedSpan<const TemplateArgument> arguments) const
{
    auto s =
        SpecializationKeys::find(context.storage, of.index(), arguments, false);
    if (!s)
        return none_value;
    return context.specialization(*s);
}

Specialization
Specializations::add(Template of, CheckedSpan<const TemplateArgument> arguments,
                     Declaration made)
{
    Storage &storage = context.storage;
    SpecializationIndex s = SpecializationKeys::add(
        storage, of.index(), arguments, made.index(), false);
    const DeclarationDetail &detail = storage.declarations[made.index()].detail;
    if (made.as_function())
        storage.functions[detail.function_record()].specialization = s;
    if (made.as_variable())
        storage.variables[detail.variable_record()].specialization = s;
    if (made.as_class())
        storage.classes[detail.class_record()].specialization = s;
    return context.specialization(s);
}

Type Specializations::written(Template of,
                              CheckedSpan<const TemplateArgument> arguments,
                              uint16_t defaulted)
{
    Storage &storage = context.storage;
    Optional<SpecializationIndex> s = SpecializationKeys::find(
        storage, of.index(), arguments, true, defaulted);
    /* (its record's made is the template: nothing is instantiated from
       it) */
    if (!s)
        s = SpecializationKeys::add(storage, of.index(), arguments, of.index(),
                                    true, defaulted);
    return Type::dependent_specialization(storage, *s);
}

void Specializations::left_out(Type named, uint16_t count)
{
    Storage &storage = context.storage;
    Optional<SpecializationIndex> s = named.as_dependent_specialization();
    if (auto c = named.as_class())
        s = context.get_record(*c).specialization;
    if (s && !storage.specializations[*s].left_out)
        storage.specializations[*s].left_out = count;
}

/* `t` or its partial specialization that `pattern` is the class of */
static Optional<Template> patterned(Template t, Class pattern)
{
    if (t.pattern() == Declaration(pattern))
        return t;
    for (auto partial = t.first_partial(); partial;
         partial = partial->next_partial())
        if (partial->pattern() == Declaration(pattern))
            return *partial;
    return none_value;
}

Optional<Template> Specializations::template_of(Class pattern)
{
    Scope region = Declaration(pattern).scope();
    if (!region.is_template_parameters())
        return none_value;
    for (Declaration found :
         context.declared_in(*region.enclosing(), Declaration(pattern).name()))
        if (auto t = found.as_template())
            if (auto of = patterned(*t, pattern))
                return of;
    /* (a partial specialization declared in a namespace around the
       template's, which a using-directive names it in) */
    if (auto t = pattern.class_template())
        return patterned(*t, pattern);
    return none_value;
}

Optional<Type> Specializations::within_itself(Class pattern)
{
    Optional<Template> of = template_of(pattern);
    if (of && of->partial_of())
        return of->partial_of();
    if (!of)
        return none_value;
    ScratchFrame<TemplateArgument> own(context.scratch);
    for (TemplateParameter parameter : of->parameters()) {
        own.append(naming(parameter));
    }
    return written(*of, own.span());
}

TemplateArgument Specializations::naming(const TemplateParameter &parameter)
{
    TemplateArgument named;
    switch (parameter.kind) {
    case TemplateParameterKind::Type:
        named = TemplateArgument::of_type(
            context.template_parameter_type(parameter.position));
        break;
    case TemplateParameterKind::Template:
        named = TemplateArgument::of_template(*parameter.template_);
        break;
    case TemplateParameterKind::NonType: {
        Expression value = new (context) TemplateParameterValueNode(
            parameter.where, parameter, context.value_type(parameter));
        named = TemplateArgument::of_expression(
            context.bound_type(parameter.type), value.index());
        break;
    }
    }
    if (!parameter.pack)
        return named;
    named.expansion = true;
    std::array elements = {named};
    return pack({elements.data(), elements.size()});
}

TemplateArgument
Specializations::pack(CheckedSpan<const TemplateArgument> elements)
{
    /* (a written list of no template) */
    Storage &storage = context.storage;
    DeclarationIndex none;
    Optional<SpecializationIndex> s =
        SpecializationKeys::find(storage, none, elements, true);
    if (!s)
        s = SpecializationKeys::add(storage, none, elements, none, true);
    return TemplateArgument::of_pack(*s);
}

Optional<Variable>
Specializations::parameter_object(SpecializationIndex values) const
{
    DeclarationIndex made = context.storage.specializations[values].made;
    if (made == DeclarationIndex())
        return none_value;
    return context.declaration(made).as_variable();
}

void Specializations::parameter_object(SpecializationIndex values,
                                       Variable made)
{
    Storage &storage = context.storage;
    storage.specializations[values].made = made.index();
    storage
        .variables[storage.declarations[made.index()].detail.variable_record()]
        .parameter_object = values;
}

Optional<Satisfaction>
Specializations::satisfied(Template of,
                           CheckedSpan<const TemplateArgument> arguments)
{
    Storage &storage = context.storage;
    auto s = SpecializationKeys::find(storage, of.index(), arguments, true);
    if (!s)
        return none_value;
    if (storage.watch && storage.specializations[*s].satisfied)
        (*storage.watch).uses_answer(KeptAnswer::satisfaction(*s));
    return storage.specializations[*s].satisfied;
}

SpecializationIndex
Specializations::satisfied(Template of,
                           CheckedSpan<const TemplateArgument> arguments,
                           Satisfaction result)
{
    Storage &storage = context.storage;
    auto s = SpecializationKeys::find(storage, of.index(), arguments, true);
    if (!s)
        s = SpecializationKeys::add(storage, of.index(), arguments, of.index(),
                                    true);
    storage.specializations[*s].satisfied = result;
    return *s;
}

void Specializations::instantiation(Function f, Instantiation state)
{
    Storage &storage = context.storage;
    storage.functions[storage.declarations[f.index()].detail.function_record()]
        .instantiation = state;
}

void Specializations::instantiation(Class c, Instantiation state)
{
    Storage &storage = context.storage;
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .instantiation = state;
    if (hack_sema && state != Instantiation::NotBegun && state != Instantiation::Used)
        hack_settle(storage.declarations[c.index()].detail.class_record().hashed() - 1);
}

void Specializations::instantiation(Variable v, Instantiation state)
{
    Storage &storage = context.storage;
    storage.variables[storage.declarations[v.index()].detail.variable_record()]
        .instantiation = state;
}

void Specializations::instantiation(Enumeration e, Instantiation state)
{
    Storage &storage = context.storage;
    storage
        .enumerations[storage.declarations[e.index()]
                          .detail.enumeration_record()]
        .instantiation = state;
}

void Specializations::instantiation(DataMember member, Instantiation state)
{
    Storage &storage = context.storage;
    storage
        .variables[storage.declarations[member.index()]
                       .detail.variable_record()]
        .instantiation = state;
}

void Specializations::explicitly(Function f, Explicitly declared)
{
    Storage &storage = context.storage;
    declare_explicitly(
        f,
        storage
            .functions[storage.declarations[f.index()].detail.function_record()]
            .explicitly,
        declared);
}

void Specializations::explicitly(Variable v, Explicitly declared)
{
    Storage &storage = context.storage;
    declare_explicitly(
        v,
        storage
            .variables[storage.declarations[v.index()].detail.variable_record()]
            .explicitly,
        declared);
}

void Specializations::instantiated_elsewhere(Declaration member)
{
    if (member.asks(SymbolRequest::Excluded))
        return;
    auto from = member.instantiated_from();
    auto f = member.as_function();
    /* (also of a member whose definition is only seen later) */
    if (f && from && from->as_function() &&
        !from->as_function()->is_defaulted() &&
        !from->as_function()->is_deleted() && f->explicitly() == Explicitly::No)
        explicitly(*f, Explicitly::InstantiatedElsewhere);
    auto v = member.as_variable();
    if (v && from && v->explicitly() == Explicitly::No)
        explicitly(*v, Explicitly::InstantiatedElsewhere);
    /* (a member class's own, when it is instantiated) */
    auto c = member.as_class();
    if (c && from && from->as_class() && c->explicitly() == Explicitly::No)
        explicitly(*c, Explicitly::InstantiatedElsewhere);
}

void Specializations::declare_explicitly(Declaration of, Explicitly &kind,
                                         Explicitly declared)
{
    bool defined_here = declared == Explicitly::Instantiated ||
                        declared == Explicitly::Specialized;
    bool was =
        kind == Explicitly::Instantiated || kind == Explicitly::Specialized;
    if (defined_here && kind == Explicitly::No && context.watch())
        (*context.watch()).made_late(of.index().hashed());
    kind = declared;
    /* (a member instantiated with its class has it from the class) */
    auto owner = of.scope().owner();
    if (declared != Explicitly::InstantiatedElsewhere || !owner ||
        !owner->as_class() || owner->as_class()->explicitly() != declared)
        context.altered_explicitly(of);
    /* (whose object has it) */
    if (defined_here && context.storage.module_units.several)
        context.storage.module_units.share(
            of.index(), context.storage.module_units.current(),
            context.exports());
    if (defined_here && !was)
        context.made_explicitly(of);
}

void Specializations::explicitly(Class c, Explicitly declared)
{
    Storage &storage = context.storage;
    Explicitly &kind =
        storage.classes[storage.declarations[c.index()].detail.class_record()]
            .explicitly;
    /* (a specialized one's members are ordinary ones, defined outside it
       perhaps: [temp.expl.spec]/5; an instantiated one's virtual tables are
       this unit's to define) */
    declare_explicitly(c, kind, declared);
}

} // namespace cplusplus::sema

} // extern "C++"
