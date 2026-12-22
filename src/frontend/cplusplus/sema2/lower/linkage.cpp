/*
 * linkage.cpp: which symbols are local to the object file, see linkage.h.
 */
#include "linkage.h"
#include "../storage/constant-address.h"
#include "../context/context.h"
#include "../model/class.h"
#include "../model/closure.h"
#include "../model/enumeration.h"
#include "../model/function.h"
#include "../model/scope.h"
#include "../model/template.h"
#include "../model/variable.h"

namespace cplusplus::sema2
{

/* `type` names a class or enumeration of this translation unit alone */
static bool local_type(Type type)
{
    if (auto pointer = type.as_pointer())
        return local_type(pointer->pointee());
    if (auto reference = type.as_reference())
        return local_type(reference->referred());
    if (auto array = type.as_array())
        return local_type(array->element());
    if (auto function = type.as_function_type()) {
        for (Type parameter : function->parameter_types())
            if (local_type(parameter))
                return true;
        return local_type(function->return_type());
    }
    if (auto class_ = type.as_class())
        return has_local_symbol(*class_);
    if (auto enumeration = type.as_enumeration())
        return has_local_symbol(*enumeration);
    return false;
}

static bool local_arguments(Specialization of);

/* ([impl.clang]: the least linkage of a specialization's arguments) */
static bool local_argument(Specialization of, uint32_t i)
{
    TemplateArgument argument = of.argument(i);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        return local_type(of.argument_type(i));
    case TemplateArgumentKind::Value: {
        Type type = of.argument_type(i);
        if (type.as_enumeration())
            return local_type(type);
        if (!type.as_pointer() && !type.as_reference())
            return false;
        ConstantAddress address = ConstantAddress::from_value(argument.value());
        if (address.base() != ConstantAddress::Base::Variable &&
            address.base() != ConstantAddress::Base::Function)
            return false;
        return has_local_symbol(of.argument_referent(i));
    }
    case TemplateArgumentKind::Template:
        return has_local_symbol(of.argument_template(i));
    case TemplateArgumentKind::Pack:
        return local_arguments(of.elements(i));
    case TemplateArgumentKind::Expression:
        break;
    }
    return false;
}

static bool local_arguments(Specialization of)
{
    for (uint32_t i = 0; i < of.argument_count(); i++)
        if (local_argument(of, i))
            return true;
    return false;
}

/* a specialization of a template, or with an argument, of this translation
   unit alone */
static bool local_specialization(Optional<Specialization> specialization)
{
    return specialization && (local_arguments(*specialization) ||
                              has_local_symbol(specialization->of()));
}

/* [abi:closure-types]: a closure type the units do not name alike, or of a
   function or variable of this unit alone (whose own type may be the closure
   type) */
static bool local_closure(Closure closure)
{
    if (!Context::closure_numbered(closure))
        return true;
    Declaration in = *closure.context();
    if (in.has_internal_linkage())
        return true;
    if (auto function = in.as_function())
        if (local_specialization(function->specialization()))
            return true;
    if (auto variable = in.as_variable())
        if (local_specialization(variable->specialization()))
            return true;
    auto owner = in.scope().owner();
    return owner && owner->as_class() && has_local_symbol(*owner);
}

bool has_local_symbol(Declaration entity)
{
    if (auto class_ = entity.as_class(); class_ && class_->is_closure())
        return local_closure(*class_->closure());
    /* [dcl.link]/6: a name with C language linkage is the same entity
       whatever its namespace */
    if (entity.has_internal_linkage())
        return true;
    if (entity.has_c_language_linkage())
        return false;
    Scope in = entity.scope();
    auto owner = in.owner();
    if (auto class_ = entity.as_class()) {
        /* [basic.link]/4.3, /8: an unnamed class of a namespace, with no
           typedef-name for linkage purposes, has no linkage */
        if (class_->name() == Name(0) && in.kind() == ScopeKind::Namespace)
            return true;
        if (local_specialization(class_->specialization()))
            return true;
    }
    if (entity.as_enumeration() && entity.name() == Name(0) &&
        in.kind() == ScopeKind::Namespace)
        return true;
    if (auto function = entity.as_function()) {
        if (local_specialization(function->specialization()))
            return true;
        if (local_type(function->return_type()))
            return true;
        for (Parameter parameter : function->parameters())
            if (local_type(parameter.type))
                return true;
    }
    if (auto variable = entity.as_variable();
        variable && (local_specialization(variable->specialization()) ||
                     local_type(variable->type())))
        return true;
    return owner && owner->as_class() && has_local_symbol(*owner);
}

} // namespace cplusplus::sema2
