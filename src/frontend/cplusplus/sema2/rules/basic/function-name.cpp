/*
 * function-name.cpp: [ext:clang_predefined_names] a function's name, and the
 * signature clang prints for __PRETTY_FUNCTION__: the types as the model
 * has them, not as written.
 */
#include "function-name.h"

namespace cplusplus::sema2
{

static void append_name(Context &context, DiagnosticText &out, Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    out.append(spelled, length);
}

void append_function_name(Context &context, DiagnosticText &out, Declaration in)
{
    auto function = in.as_function();
    if (!function) {
        append_name(context, out, in.name());
        return;
    }
    if (auto owner = function->member_of()) {
        if (function->is_constructor()) {
            append_name(context, out, owner->name());
            return;
        }
        if (function->name().is_destructor()) {
            out.append("~");
            append_name(context, out, owner->name());
            return;
        }
    }
    append_name(context, out, function->name());
    context.append_conversion_type(out, *function);
}

/* the scopes `d` is a member of are namespaces and classes that clang
   spells as their names alone */
static bool plainly_named(Declaration d)
{
    for (auto owner = d.scope().owner(); owner;
         owner = owner->scope().owner()) {
        if (auto space = owner->as_namespace()) {
            if (space->is_inline())
                return false;
        } else if (auto c = owner->as_class()) {
            if (c->specialization() || c->is_closure())
                return false;
        } else {
            return false;
        }
    }
    return true;
}

/* a class or enumeration of a namespace or class may be written without
   its qualification, which the model does not keep: clang prints what is
   written */
static bool written_as_named(Type type)
{
    while (true) {
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        else if (auto reference = type.as_reference())
            type = reference->referred();
        else if (auto array = type.as_array())
            type = array->element();
        else
            break;
    }
    if (type.as_function_type() || type.as_member_pointer())
        return false;
    Optional<Declaration> named;
    if (auto c = type.as_class())
        named = *c;
    else if (auto e = type.as_enumeration())
        named = *e;
    return !named || !named->scope().owner();
}

static void append_parameters(Context &context, DiagnosticText &out,
                              ParameterList parameters)
{
    out.append("(");
    bool first = true;
    for (Parameter parameter : parameters) {
        if (!first)
            out.append(", ");
        first = false;
        context.append_type(out, parameter.type);
    }
    if (parameters.variadic()) {
        if (!first)
            out.append(", ");
        out.append("...");
    }
    out.append(")");
}

static void append_member_qualifiers(DiagnosticText &out, FunctionQualifiers of)
{
    if (!of.of_object())
        return;
    out.append(" ");
    out.append(cv_spelling(of.cv));
    if (of.cv.any() && of.ref != RefQualifier::None)
        out.append(" ");
    if (of.ref == RefQualifier::Lvalue)
        out.append("&");
    if (of.ref == RefQualifier::Rvalue)
        out.append("&&");
}

bool append_pretty_function_name(Context &context, DiagnosticText &out,
                                 Declaration in)
{
    if (!plainly_named(in))
        return false;
    if (auto c = in.as_class()) {
        /* (an implicit default constructor) */
        if (c->specialization() || c->is_closure())
            return false;
        context.append_qualified_name(out, in);
        out.append("::");
        append_name(context, out, in.name());
        out.append("()");
        return true;
    }
    Function f = *in.as_function();
    ParameterList parameters = f.parameters();
    if (f.specialization() || f.is_templated() || f.inherited_from())
        return false;
    for (Parameter parameter : parameters)
        if (!written_as_named(parameter.type))
            return false;
    if (!written_as_named(f.declared_return_type()))
        return false;
    DiagnosticText declarator;
    if (auto owner = f.scope().owner()) {
        context.append_qualified_name(declarator, *owner);
        declarator.append("::");
    }
    append_function_name(context, declarator, f);
    append_parameters(context, declarator, parameters);
    append_member_qualifiers(declarator, parameters.object_qualifiers());
    if (f.is_static_member())
        out.append("static ");
    if (f.is_virtual())
        out.append("virtual ");
    if (f.is_constructor() || f.name().is_destructor())
        out.append(declarator);
    else
        context.append_declaration(out, f.declared_return_type(), declarator);
    return true;
}

} // namespace cplusplus::sema2
