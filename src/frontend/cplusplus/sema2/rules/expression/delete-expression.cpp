/*
 * delete-expression.cpp: [expr.delete].  Ported from the old analysis's
 * delete_expression (sema/expression/delete-expression.cpp).
 */
#include "../../context/expression-nodes.h"
#include "../../syntax/new-expression.h"
#include "../basic/allocation-functions.h"
#include "../class/access.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "expressions.h"

namespace cplusplus::sema2
{

Analysed<Expression>
ExpressionRules::delete_expression(DeleteExpression written)
{
    syntax::DeleteExpressionParts parts =
        syntax::delete_expression_parts(written);
    auto operand = expression(parts.operand);
    if (!operand)
        return operand.failure();
    return delete_value(context.location(SyntaxElement(written)), parts.global,
                        parts.array, *operand);
}

/* [expr.delete]/1: "The operand shall be of pointer to object type or of
   class type.  If of class type, the operand is contextually implicitly
   converted ... to a pointer to object type."; /5: "If the object being
   deleted has incomplete class type at the point of deletion and the
   complete class has a non-trivial destructor or a deallocation function,
   the behavior is undefined." */
Analysed<Expression> ExpressionRules::delete_value(Location at, bool global,
                                                   bool array,
                                                   Expression operand)
{
    DeleteForm form{.array = array, .global = global};
    if (operand.is_type_dependent()) {
        form.dependent = true;
        return new (context) DeleteNode(at, operand, form, none_value);
    }
    Type type = operand.type();
    if (type.as_class())
        return context.not_yet(at, "class.conv.fct",
                               "a delete-expression of class type");
    auto pointer = InitializationRules(context).pointer_value(operand);
    if (!pointer)
        return pointer.failure();
    auto to = pointer->type().as_pointer();
    if (!to || to->pointee().as_function_type())
        return context.ill_formed(
            at, "expr.delete", "cannot delete expression of type '{}'", type);
    Type pointee = to->pointee();
    /* (clang's: /2 makes a pointer to void ill-formed, compilers call the
       global function) */
    if (pointee.is_void())
        context.warning(at, "delete-incomplete",
                        "cannot delete expression with pointer-to-'void' type "
                        "'{}'",
                        type);
    if (!pointee.is_void())
        if (Checked made = TemplateRules(context).complete(pointee); !made)
            return made.failure();
    bool complete = !pointee.is_void() && pointee.is_complete();
    Type object = pointee;
    while (auto elements = object.as_array())
        object = elements->element();
    auto c = object.as_class();
    if (c && !complete) {
        context.warning(at, "delete-incomplete",
                        "deleting pointer to incomplete type '{}' may cause "
                        "undefined behavior",
                        object.unqualified());
        context.note(c->where(), "forward declaration of '{}'",
                     Declaration(*c));
        c = none_value;
    }
    AllocationRules rules(context);
    if (array && c)
        form.cookie = rules.array_cookie(object);
    Optional<Class> lookup = c;
    if (global)
        lookup = none_value;
    /* /10: "If more than one function is a usual deallocation function":
       clang gives an array's size only when it knows it, by the cookie */
    auto function =
        rules.usual({.of = lookup,
                     .aligned = complete && rules.new_extended(object),
                     .array = array,
                     .sized = complete && (!array || form.cookie),
                     .destroying = !array},
                    at);
    if (!function)
        return function.failure();
    auto usual = usual_parameters(*function, allocation_types(context));
    form.usual = *usual;
    form.replaceable = replaceable_function(context, *function);
    /* /7: "the delete-expression will invoke the destructor (if any) for the
       object or the elements of the array"; [impl.clang]: a destroying
       operator delete does instead, unless the destructor is virtual, which
       finds the dynamic type's operator delete */
    if (c && (!form.usual.destroying || virtual_destructor(*c))) {
        if (auto destructor = c->destructor();
            destructor && destructor->is_deleted()) {
            Failed failed = context.ill_formed(
                at, "dcl.fct.def.delete", "attempt to use a deleted function");
            context.note(destructor->where(),
                         "'{}' has been explicitly marked deleted here",
                         Declaration(*destructor));
            return failed;
        }
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, *c, AccessRules::Destroyed::Variable);
            !checked)
            return checked.failure();
        form.virtual_ = !array && virtual_destructor(*c);
    }
    return new (context) DeleteNode(at, *pointer, form, *function);
}

} // namespace cplusplus::sema2
