/*
 * throw-expression.cpp: [expr.throw] Throwing an exception.
 *
 *     throw-expression:
 *         throw assignment-expression_opt
 *
 * [expr.ass]/1 makes it one of the assignment-expressions.  The operand is
 * absent when what follows cannot begin an assignment-expression: the end
 * of the enclosing expression, statement or initializer ([expr.throw]/4: "A
 * throw-expression with no operand rethrows the currently handled
 * exception").
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.throw]/1: "A throw-expression is of type void."  It is a prvalue
 * ([basic.lval]/1: a void expression is one).  /4: without an operand it
 * rethrows.  /3: "Evaluating a throw-expression with an operand throws an
 * exception object ... The type of the exception object is determined by
 * removing any top-level cv-qualifiers from the static type of the operand
 * and adjusting the type from 'array of T' or function type T to 'pointer
 * to T'"; the object is "copy-initialized from the operand".  Not
 * analysed: [except.throw]/5's check of the destructor.
 */
analysis_result semantic_analysis::throw_expression(ThrowExpression n,
                                                    expression_meaning &m)
{
    uint32_t initialization = 0;
    qualified_type object;
    if (n.size() > 1) {
        expression_meaning operand;
        VTRY(r, expression(n[1], operand));
        object = decayed(operand.type);
        const struct type &k = type_table[object.unqualified()];
        if (k.kind == type::Kind::fundamental &&
            k.fundamental == fundamental_type::void_)
            return ill_formed(n, "cannot throw an object of type void",
                              "expr.throw");
        if (k.kind == type::Kind::pointer &&
            type_table[k.operand.unqualified()].kind ==
                type::Kind::class_type &&
            !require_complete(k.operand))
            return ill_formed(n,
                              "cannot throw a pointer to an object of "
                              "incomplete type",
                              "except.throw");
        if (k.kind == type::Kind::class_type) {
            if (!require_complete(object))
                return ill_formed(n,
                                  "cannot throw an object of incomplete type",
                                  "expr.throw");
            /* [class.copy.elision]/3: "An implicitly movable entity ... If the expression in a throw-expression
               is an id-expression that names an implicitly movable entity ... overload resolution to select the
               constructor for the copy is first performed as if the expression were an rvalue" */
            entity_index movable = implicitly_movable(n[1]);
            if (movable && movable.index() >= try_entities &&
                operand.category == value_category::lvalue &&
                operand.type.unqualified() == object.unqualified() &&
                declares_move_constructor(k.entity))
                operand.category = value_category::xvalue;
        } else {
            VTRY_SET(r, operand_value(n, operand));
        }
        /* the object's memory, which the initialization is of */
        expression_meaning pointer;
        pointer.type =
            qualified_type::make(type_table.pointer_to(object), cv_none);
        pointer.category = value_category::prvalue;
        pointer.evaluation = constness::not_constant;
        pointer.node = expression_node(semantic_node::Kind::allocated, pointer,
                                       n.first_token());
        expression_meaning place;
        place.type = object;
        place.category = value_category::lvalue;
        place.evaluation = constness::not_constant;
        place.node = expression_node(semantic_node::Kind::indirection, place,
                                     n.first_token(), pointer.node);
        VTRY_VALUE(value, initialize_with(n, operand, object, InitForm::copy));
        if (value.node) {
            semantic_node &v = semantics[value.node];
            if (v.kind == semantic_node::Kind::construct)
                v.a = place.node;
            else if (k.kind == type::Kind::class_type &&
                     v.kind != semantic_node::Kind::initializer_list &&
                     v.kind != semantic_node::Kind::call &&
                     !(v.kind == semantic_node::Kind::conversion &&
                       v.op == static_cast<uint8_t>(
                                   conversion_kind::lvalue_to_rvalue)))
                /* a prvalue of the class, stored in the object it
                   initializes: not lowered */
                return not_supported_because(
                    n, "expr.throw",
                    "a throw operand not initialized by a constructor or a "
                    "plain copy");
        }
        initialization = value.node;
    }
    m = expression_meaning();
    m.type = qualified_type::make(
        type_table.fundamental(fundamental_type::void_), cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::not_constant;
    m.node = expression_node(semantic_node::Kind::throw_exception, m,
                             n.first_token(), initialization);
    semantics[m.node].computation = object;
    if (n.size() > 1)
        semantics[m.node].value = 1;
    return analysis_result::well_formed;
}

} // namespace cplusplus
