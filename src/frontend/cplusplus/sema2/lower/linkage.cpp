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

/* one question of has_local_symbol: a class already met is not asked again
   (nested template arguments name the same ones, each level twice): were it
   local, the answer would be known */
struct LocalNames {
    OwnedArray<DeclarationIndex> classes;

    bool entity(Declaration of);
    bool local_type(Type type);
    bool local_argument(Specialization of, uint32_t i);
    bool local_arguments(Specialization of);
    bool local_specialization(Optional<Specialization> specialization);
    bool local_closure(Closure closure);
};

/* `type` names a class or enumeration of this translation unit alone */
bool LocalNames::local_type(Type type)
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
    if (auto member = type.as_member_pointer())
        return local_type(member->class_type()) ||
               local_type(member->member_type());
    if (auto class_ = type.as_class())
        return entity(*class_);
    if (auto enumeration = type.as_enumeration())
        return entity(*enumeration);
    return false;
}

/* ([impl.clang]: the least linkage of a specialization's arguments) */
bool LocalNames::local_argument(Specialization of, uint32_t i)
{
    TemplateArgument argument = of.argument(i);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
    case TemplateArgumentKind::DependentTemplate:
        return local_type(of.argument_type(i));
    case TemplateArgumentKind::Value: {
        Type type = of.argument_type(i);
        if (type.as_enumeration())
            return local_type(type);
        if (!type.as_pointer() && !type.as_reference())
            return false;
        if (!argument.kept())
            return false;
        auto referent = of.argument_referent(i);
        return referent && entity(*referent);
    }
    case TemplateArgumentKind::Template:
        return entity(of.argument_template(i));
    case TemplateArgumentKind::Pack:
        return local_arguments(of.elements(i));
    case TemplateArgumentKind::Expression:
        break;
    }
    return false;
}

bool LocalNames::local_arguments(Specialization of)
{
    for (uint32_t i = 0; i < of.argument_count(); i++)
        if (local_argument(of, i))
            return true;
    return false;
}

/* a specialization of a template, or with an argument, of this translation
   unit alone */
bool LocalNames::local_specialization(Optional<Specialization> specialization)
{
    return specialization &&
           (local_arguments(*specialization) || entity(specialization->of()));
}

/* [abi:closure-types]: a closure type the units do not name alike, or of a
   function or variable of this unit alone (whose own type may be the closure
   type) */
bool LocalNames::local_closure(Closure closure)
{
    if (!Context::closure_numbered(closure))
        return true;
    Declaration in = *closure.context();
    if (in.as_class())
        return entity(in);
    if (in.has_internal_linkage())
        return true;
    if (auto function = in.as_function())
        if (local_specialization(function->specialization()))
            return true;
    if (auto variable = in.as_variable())
        if (local_specialization(variable->specialization()))
            return true;
    auto owner = in.scope().owner();
    return owner && owner->as_class() && entity(*owner);
}

/* [basic.def.odr]/12: `f` may be defined in several translation units: the
   types of its body are one in the program */
static bool defined_in_each_unit(Function f)
{
    bool instantiated = f.explicitly() != Explicitly::Specialized &&
                        (f.specialization() || f.instantiated_from());
    return f.is_inline() || f.constexpr_kind() != ConstexprKind::None ||
           instantiated;
}

bool LocalNames::entity(Declaration of)
{
    if (of.as_class()) {
        for (DeclarationIndex met : classes)
            if (met == of.index())
                return false;
        classes.append(of.index());
    }
    if (auto class_ = of.as_class(); class_ && class_->is_closure())
        return local_closure(*class_->closure());
    /* a static variable of a block: of the units that define its function
       ([impl.clang]) */
    if (auto variable = of.as_variable();
        variable && of.scope().is_block() && variable->is_defined()) {
        auto f = of.scope().function();
        return !f || !defined_in_each_unit(*f) || entity(*f);
    }
    /* [dcl.link]/6: a name with C language linkage is the same entity
       whatever its namespace */
    if (of.has_internal_linkage())
        return true;
    if (of.has_c_language_linkage())
        return false;
    Scope in = of.scope();
    auto owner = in.owner();
    if (auto class_ = of.as_class()) {
        /* [basic.link]/4.3, /8: an unnamed class of a namespace, with no
           typedef-name for linkage purposes, has no linkage */
        if (class_->name() == Name(0) && in.kind() == ScopeKind::Namespace)
            return true;
        if (local_specialization(class_->specialization()))
            return true;
    }
    /* [basic.link]/8: a class or enumeration of a block has no linkage */
    if ((of.as_class() || of.as_enumeration()) && in.is_block()) {
        auto f = in.function();
        return !f || !defined_in_each_unit(*f) || entity(*f);
    }
    if (of.as_enumeration() && of.name() == Name(0) &&
        in.kind() == ScopeKind::Namespace)
        return true;
    if (auto function = of.as_function()) {
        if (local_specialization(function->specialization()))
            return true;
        /* (a deduced one may be a class of the function itself: [impl.clang],
           no part of what names it) */
        if (!function->declared_return_type().has_placeholder() &&
            local_type(function->return_type()))
            return true;
        for (Parameter parameter : function->parameters())
            if (local_type(parameter.type))
                return true;
    }
    if (auto variable = of.as_variable();
        variable && (local_specialization(variable->specialization()) ||
                     local_type(variable->type())))
        return true;
    return owner && owner->as_class() && entity(*owner);
}

bool has_local_symbol(Declaration entity)
{
    LocalNames names;
    return names.entity(entity);
}

bool names_local_type(Type type)
{
    LocalNames names;
    return names.local_type(type);
}

uint32_t unit_local_number(const Context &context, Declaration entity)
{
    /* (each counts among the unit's) */
    uint32_t number = context.unit_number(entity);
    if (entity.scope().function())
        number = context.unit_number_in_function(entity);
    return number;
}

} // namespace cplusplus::sema2
