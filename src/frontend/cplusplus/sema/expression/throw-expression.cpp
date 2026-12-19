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
AnalysisResult SemanticAnalysis::throw_expression(ThrowExpression n,
                                                  ExpressionMeaning &m)
{
    SemanticIndex initialization = {};
    QualifiedType object;
    if (n.size() > 1) {
        ExpressionMeaning operand;
        VTRY(r, expression(first_element(n.elements(1)), operand));
        object = decayed(operand.type);
        const struct Type &k = type_table[object.unqualified()];
        if (k.kind == Type::Kind::Fundamental &&
            k.fundamental == FundamentalType::Void)
            return ill_formed(n, "cannot throw an object of type void",
                              "expr.throw");
        if (k.kind == Type::Kind::Pointer &&
            type_table[k.operand.unqualified()].kind == Type::Kind::ClassType &&
            !require_complete(k.operand))
            return ill_formed(n,
                              "cannot throw a pointer to an object of "
                              "incomplete type",
                              "except.throw");
        if (k.kind == Type::Kind::ClassType) {
            if (!require_complete(object))
                return ill_formed(n,
                                  "cannot throw an object of incomplete type",
                                  "expr.throw");
            /* [class.copy.elision]/3: "An implicitly movable entity ... If the expression in a throw-expression
               is an id-expression that names an implicitly movable entity ... overload resolution to select the
               constructor for the copy is first performed as if the expression were an rvalue" */
            Optional<sema::Variable> movable =
                implicitly_movable(first_element(n.elements(1)));
            if (movable && movable->index().index() >= try_entities &&
                operand.category == ValueCategory::Lvalue &&
                operand.type.unqualified() == object.unqualified() &&
                declares_move_constructor(class_of(object)))
                operand.category = ValueCategory::Xvalue;
        } else {
            VTRY_SET(r, operand_value(n, operand));
        }
        /* the object's memory, which the initialization is of */
        ExpressionMeaning pointer;
        pointer.type =
            QualifiedType::make(type_table.pointer_to(object), cv_none);
        pointer.category = ValueCategory::Prvalue;
        pointer.evaluation = Constness::NotConstant;
        pointer.node = expression_node(SemanticNode::Kind::Allocated, pointer,
                                       n.first_token());
        ExpressionMeaning place;
        place.type = object;
        place.category = ValueCategory::Lvalue;
        place.evaluation = Constness::NotConstant;
        place.node = expression_node(SemanticNode::Kind::Indirection, place,
                                     n.first_token(), pointer.node);
        VTRY_VALUE(value, initialize_with(n, operand, object, InitForm::Copy));
        if (value.node) {
            const SemanticNode &v = semantics[value.node];
            if (v.kind == SemanticNode::Kind::Construct)
                value.node =
                    semantics.with(value.node, [&](SemanticNode &changed) {
                        changed.edit<SemanticNode::Kind::Construct>()
                            .set_object(place.node);
                    });
            else if (k.kind == Type::Kind::ClassType &&
                     v.kind != SemanticNode::Kind::InitializerList &&
                     v.kind != SemanticNode::Kind::Call &&
                     v.kind != SemanticNode::Kind::Zero &&
                     !(v.kind == SemanticNode::Kind::Conversion &&
                       v.op == static_cast<uint8_t>(
                                   ConversionKind::LvalueToRvalue)))
                /* a prvalue of the class, stored in the object it
                   initializes: not lowered */
                return not_supported_because(
                    n, "expr.throw",
                    "a throw operand not initialized by a constructor or a "
                    "plain copy");
        }
        initialization = value.node;
    }
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                                 cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    NodeOperands thrown = {.computation = object};
    if (n.size() > 1)
        thrown.value = 1;
    m.node = expression_node(SemanticNode::Kind::ThrowException, m,
                             n.first_token(), initialization, 0, 0, &thrown);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
