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
#include "../overload/user-conversion.h"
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

/* [expr.delete]/1: "If of class type, the operand is contextually
   implicitly converted ([conv]) to a pointer to object type."; [conv]/5:
   "There shall be exactly one such T."  [impl.clang]: the non-explicit
   conversion functions, not templates, to a pointer to object type, cv of
   the pointer apart */
Analysed<Expression>
ExpressionRules::delete_operand_of_class(Location at, Expression operand,
                                         Class c)
{
    if (Checked made = TemplateRules(context).complete(operand.type()); !made)
        return made.failure();
    if (!operand.type().is_complete())
        return context.ill_formed(at, "expr.delete",
                                  "cannot delete expression of type '{}'",
                                  operand.type());
    UserConversionRules conversions(context, false);
    OwnedArray<Declaration> visible;
    if (Checked found = conversions.visible(c, visible); !found)
        return found.failure();
    Optional<Type> target;
    bool several = false;
    for (Declaration d : visible) {
        auto f = d.as_function();
        if (!f || f->is_explicit())
            continue;
        Type yields = UserConversionRules::yielded(context, *f);
        auto pointer = yields.as_pointer();
        /* (a pointer to void is GNU's to delete, and clang's to consider
           [impl.clang]) */
        if (!pointer || pointer->pointee().as_function_type())
            continue;
        yields = yields.unqualified();
        if (target && !(*target == yields))
            several = true;
        target = yields;
    }
    if (!target)
        return context.ill_formed(at, "expr.delete",
                                  "cannot delete expression of type '{}'",
                                  operand.type());
    if (several)
        return context.ill_formed(at, "expr.delete",
                                  "ambiguous conversion of delete expression "
                                  "of type '{}' to a pointer",
                                  operand.type());
    InitializationRules initialization(context);
    return initialization.conversion_result(*target, operand);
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
        return new (context)
            DeleteNode(at, operand, operand.type(), form, none_value);
    }
    if (auto c = operand.type().as_class()) {
        auto converted = delete_operand_of_class(at, operand, *c);
        if (!converted)
            return converted.failure();
        operand = *converted;
    }
    Type type = operand.type();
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
        context.extension_warning(
            at, "delete-incomplete",
            "cannot delete expression with pointer-to-'void' type "
            "'{}'",
            type);
    if (!pointee.is_void())
        if (Checked made = TemplateRules(context).complete(pointee, at); !made)
            return made.failure();
    bool complete = !pointee.is_void() && pointee.is_complete();
    Type object = pointee.element_type();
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
    form.replaceable = function->is_replaceable_allocation();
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
                at, *c, AccessRules::Destroyed::Deleted);
            !checked)
            return checked.failure();
        form.virtual_ = !array && dispatches_destructor(*c);
    }
    /* [expr.delete]/10: the destroying function is given the operand
       converted to its parameter's type, whose access is checked */
    if (c && form.usual.destroying && !form.virtual_) {
        Type parameter = (*function->parameters().begin()).type;
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Parameter, .place = at});
        /* (/1 Note: a pointer to a cv-qualified object can be deleted) */
        Expression unqualified = new (context) ConversionExpression(
            at, *pointer, context.pointer_to(object.unqualified()),
            ConversionKind::Qualification, WrittenCast::Implicit);
        auto converted = initialization.copy_initialize(parameter, unqualified);
        if (!converted)
            return converted.failure();
        pointer = *converted;
    }
    return new (context) DeleteNode(at, *pointer, pointee, form, *function);
}

} // namespace cplusplus::sema2
