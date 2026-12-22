/*
 * linkage.cpp: which symbols are local to the object file, see linkage.h.
 */
#include "linkage.h"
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

static bool local_arguments(Optional<Specialization> specialization)
{
    if (!specialization)
        return false;
    for (uint32_t i = 0; i < specialization->argument_count(); i++)
        if (specialization->argument(i).kind == TemplateArgumentKind::Type &&
            local_type(specialization->argument_type(i)))
            return true;
    return false;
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
        if (local_arguments(function->specialization()))
            return true;
    if (auto variable = in.as_variable())
        if (local_arguments(variable->specialization()))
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
        if (local_arguments(class_->specialization()))
            return true;
    }
    if (entity.as_enumeration() && entity.name() == Name(0) &&
        in.kind() == ScopeKind::Namespace)
        return true;
    if (auto function = entity.as_function()) {
        if (local_arguments(function->specialization()))
            return true;
        if (local_type(function->return_type()))
            return true;
        for (Parameter parameter : function->parameters())
            if (local_type(parameter.type))
                return true;
    }
    if (auto variable = entity.as_variable();
        variable && (local_arguments(variable->specialization()) ||
                     local_type(variable->type())))
        return true;
    return owner && owner->as_class() && has_local_symbol(*owner);
}

} // namespace cplusplus::sema2
