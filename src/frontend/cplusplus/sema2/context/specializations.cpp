/*
 * specializations.cpp: the specializations as they are published
 * (specializations.h).
 */
#include "specializations.h"
#include "../storage/specialization-keys.h"

namespace cplusplus::sema2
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
                              CheckedSpan<const TemplateArgument> arguments)
{
    Storage &storage = context.storage;
    Optional<SpecializationIndex> s =
        SpecializationKeys::find(storage, of.index(), arguments, true);
    /* (its record's made is the template: nothing is instantiated from
       it) */
    if (!s)
        s = SpecializationKeys::add(storage, of.index(), arguments, of.index(),
                                    true);
    return Type::dependent_specialization(storage, *s);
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

Optional<bool>
Specializations::satisfied(Template of,
                           CheckedSpan<const TemplateArgument> arguments)
{
    Storage &storage = context.storage;
    auto s = SpecializationKeys::find(storage, of.index(), arguments, true);
    if (!s)
        return none_value;
    return storage.specializations[*s].satisfied;
}

void Specializations::satisfied(Template of,
                                CheckedSpan<const TemplateArgument> arguments,
                                bool result)
{
    Storage &storage = context.storage;
    auto s = SpecializationKeys::find(storage, of.index(), arguments, true);
    if (!s)
        s = SpecializationKeys::add(storage, of.index(), arguments, of.index(),
                                    true);
    storage.specializations[*s].satisfied = result;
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
}

void Specializations::instantiation(Variable v, Instantiation state)
{
    Storage &storage = context.storage;
    storage.variables[storage.declarations[v.index()].detail.variable_record()]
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
    auto from = member.instantiated_from();
    auto f = member.as_function();
    if (f && from && from->as_function() && from->as_function()->body() &&
        f->explicitly() == Explicitly::No)
        explicitly(*f, Explicitly::InstantiatedElsewhere);
    auto v = member.as_variable();
    if (v && from && v->explicitly() == Explicitly::No)
        explicitly(*v, Explicitly::InstantiatedElsewhere);
}

void Specializations::declare_explicitly(Declaration of, Explicitly &kind,
                                         Explicitly declared)
{
    bool defined_here = declared == Explicitly::Instantiated ||
                        declared == Explicitly::Specialized;
    bool was =
        kind == Explicitly::Instantiated || kind == Explicitly::Specialized;
    kind = declared;
    if (defined_here && !was)
        context.explicit_instantiations.append(of.index());
}

void Specializations::explicitly(Class c, Explicitly declared)
{
    Storage &storage = context.storage;
    Explicitly &kind =
        storage.classes[storage.declarations[c.index()].detail.class_record()]
            .explicitly;
    /* (its members are ordinary ones, defined outside it perhaps:
       [temp.expl.spec]/5) */
    if (declared == Explicitly::Specialized && kind != declared)
        context.explicit_instantiations.append(c.index());
    kind = declared;
}

} // namespace cplusplus::sema2
