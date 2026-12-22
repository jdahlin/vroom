/*
 * linkage.cpp: [basic.link], [abi:vague]: the instantiated entities whose
 * symbols are this translation unit's alone.
 */
#include "linkage.h"

namespace cplusplus::sema2
{
namespace
{

bool named_here(const Context &context, Type type);
bool named_here(const Context &context, Specialization s);

bool named_here(const Context &context, Specialization of, uint32_t i)
{
    TemplateArgument argument = of.argument(i);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        return named_here(context, of.argument_type(i));
    case TemplateArgumentKind::Value: {
        Type type = of.argument_type(i);
        if (type.as_enumeration())
            return named_here(context, type);
        if (!type.as_pointer() && !type.as_reference())
            return false;
        ConstantAddress address = ConstantAddress::from_value(argument.value());
        if (address.base() != ConstantAddress::Base::Variable &&
            address.base() != ConstantAddress::Base::Function)
            return false;
        return unit_local(context, of.argument_referent(i));
    }
    case TemplateArgumentKind::Template:
        return unit_local(context, of.argument_template(i));
    case TemplateArgumentKind::Pack:
        return named_here(context, context.specialization(argument.pack()));
    case TemplateArgumentKind::Expression:
        break;
    }
    return false;
}

bool named_here(const Context &context, Specialization s)
{
    for (uint32_t i = 0; i < s.argument_count(); i++)
        if (named_here(context, s, i))
            return true;
    return false;
}

bool named_here(const Context &context, Type type)
{
    if (auto pointer = type.as_pointer())
        return named_here(context, pointer->pointee());
    if (auto reference = type.as_reference())
        return named_here(context, reference->referred());
    if (auto array = type.as_array())
        return named_here(context, array->element());
    if (auto function = type.as_function_type()) {
        for (Type parameter : function->parameter_types())
            if (named_here(context, parameter))
                return true;
        return named_here(context, function->return_type());
    }
    if (auto class_ = type.as_class())
        return unit_local(context, *class_);
    if (auto enumeration = type.as_enumeration())
        return unit_local(context, *enumeration);
    return false;
}

} // namespace

bool unit_local(const Context &context, Declaration d)
{
    for (Optional<Declaration> entity = d; entity;) {
        if (entity->has_internal_linkage())
            return true;
        Optional<Specialization> s;
        if (auto function = entity->as_function())
            s = function->specialization();
        else if (auto variable = entity->as_variable())
            s = variable->specialization();
        else if (auto class_ = entity->as_class())
            s = class_->specialization();
        if (s && (named_here(context, *s) || unit_local(context, s->of())))
            return true;
        entity = entity->scope().owner();
    }
    return false;
}

} // namespace cplusplus::sema2
