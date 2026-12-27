/*
 * cleanup-attribute.cpp: [ext:gnu_attributes] cleanup(f) of an automatic
 * variable: "The cleanup attribute runs a function when the variable goes
 * out of scope.  [...] The function must take one parameter, a pointer to a
 * type compatible with the variable" (GCC manual, Common Variable
 * Attributes).  f is one function, named where the attribute is written;
 * the messages are clang's.
 */
#include "declarations.h"
#include "../class/access.h"
#include "../expression/expressions.h"
#include "../overload/overloaded-address.h"
#include "../template/templates.h"
#include "cleanup-attribute.h"

namespace cplusplus::sema2
{

namespace
{

/* [impl.clang]: what clang passes `pointer` to: the conversions of C's
   assignment, qualifiers dropped silently */
bool takes(Context &context, Type parameter, Type variable)
{
    auto pointer = parameter.as_pointer();
    if (!pointer)
        return false;
    Type pointee = pointer->pointee();
    return pointee.is_void() || variable.is_void() ||
           context.unqualified(pointee) == context.unqualified(variable);
}

} // namespace

/* the cleanup function `written` names for `variable`, checked and used */
Checked CleanupRules::cleanup_of(Variable variable, SyntaxElement written)
{
    ExpressionRules expressions(context);
    auto named = expressions.expression(written);
    if (!named)
        return named.failure();
    Location at = context.location(written);
    Expression e = *named;
    if (e.is_type_dependent() || e.is_value_dependent())
        return context.not_yet(written, "ext:gnu_attributes",
                               "a cleanup function a template parameter "
                               "decides");
    if (e.kind() == ExpressionKind::OverloadSet && e.overload_arguments()) {
        auto one = OverloadedAddress(context).single_specialization(e);
        if (!one)
            return one.failure();
        e = *one;
    }
    Optional<Function> f;
    if (e.kind() == ExpressionKind::OverloadSet) {
        if (e.overload_count() == 1 && !e.overload_arguments())
            f = e.overload(0).as_function();
        if (!f)
            return context.ill_formed(
                at, "ext:gnu_attributes",
                "'cleanup' argument '{}' is not a single function",
                e.overload(0).name());
    } else if (auto declared = e.declaration()) {
        f = declared->as_function();
        if (!f)
            return context.ill_formed(
                at, "ext:gnu_attributes",
                "'cleanup' argument '{}' is not a function", declared->name());
    } else {
        return context.not_yet(written, "ext:gnu_attributes",
                               "a cleanup argument that names no function");
    }
    if (f->object_class())
        return context.ill_formed(at, "ext:gnu_attributes",
                                  "call to non-static member function without "
                                  "an object argument");
    if (f->parameters().size() != 1 || f->parameters().variadic())
        return context.ill_formed(at, "ext:gnu_attributes",
                                  "'cleanup' function '{}' must take 1 "
                                  "parameter",
                                  f->name());
    if (f->is_deleted()) {
        Failed failed = context.ill_formed(
            at, "dcl.fct.def.delete", "attempt to use a deleted function{}",
            context.deleted_text(*f));
        context.note(f->where(), "'{}' has been explicitly marked deleted here",
                     Declaration(*f));
        return failed;
    }
    if (f->return_type().as_class())
        return context.not_yet(written, "ext:gnu_attributes",
                               "a cleanup function returning a class");
    if (Checked defined = TemplateRules(context).use(*f, at);
        !defined && defined.failure().why != Failure::Diagnosed)
        return defined.failure();
    if (f->member_of())
        if (Checked checked = AccessRules(context).accessible(at, *f); !checked)
            return checked;
    if (Checked compatible = cleanup_compatible(variable, *f, at); !compatible)
        return compatible;
    SymbolAttributes asked;
    asked.cleanup = f->index();
    variable.add_symbol_attributes(context, asked);
    return done;
}

/* (a dependent variable's: at instantiation) */
Checked CleanupRules::cleanup_compatible(Variable variable, Function f,
                                         Location at)
{
    Type type = variable.type();
    Type parameter = (*f.parameters().begin()).type.unqualified();
    if (type.is_dependent() || parameter.is_dependent())
        return done;
    if (parameter.as_reference())
        return context.not_yet(at, "ext:gnu_attributes",
                               "a cleanup function taking a reference");
    if (auto array = type.as_array(); array && array->is_variable())
        return context.not_yet(at, "ext:gnu_attributes",
                               "a cleanup of a variable length array");
    if (type.as_reference())
        return context.not_yet(at, "ext:gnu_attributes",
                               "a cleanup of a reference");
    /* (the address converted to bool: its value, not its bytes) */
    if (parameter == Type::fundamental(FundamentalType::Bool))
        return context.not_yet(at, "ext:gnu_attributes",
                               "a cleanup function taking a bool");
    if (takes(context, parameter, type))
        return done;
    return context.ill_formed(at, "ext:gnu_attributes",
                              "'cleanup' function '{}' parameter has type '{}' "
                              "which is incompatible with type '{}'",
                              f.name(), parameter, context.pointer_to(type));
}

/* [temp.inst]: the pattern's cleanup, of its instance `made` */
Checked CleanupRules::cleanup_instantiated(Variable pattern, Variable made)
{
    auto asked = pattern.symbol_attributes().cleanup;
    if (!asked)
        return done;
    Function f = *context.declaration(*asked).as_function();
    if (Checked compatible = cleanup_compatible(made, f, made.where());
        !compatible)
        return compatible;
    SymbolAttributes carried;
    carried.cleanup = *asked;
    made.add_symbol_attributes(context, carried);
    return done;
}

} // namespace cplusplus::sema2
