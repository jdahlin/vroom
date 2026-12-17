/*
 * assignment-expression.cpp: [expr.ass] Assignment and compound assignment
 * operators, with [expr.cond] Conditional operator, whose production is the
 * other half of assignment-expression.
 *
 *     assignment-expression:
 *         conditional-expression
 *         yield-expression
 *         throw-expression
 *         logical-or-expression assignment-operator initializer-clause
 *
 *     assignment-operator: one of
 *         = *= /= %= += -= >>= <<= &= ^= |=
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [expr.ass]/1: "The assignment operator (=) and the compound assignment
 * operators all group right-to-left.  All require a modifiable lvalue as
 * their left operand; their result is an lvalue referring to the left
 * operand."  The left operand is modified: no constant expression here
 * ([expr.const]/5.16).
 */
AnalysisResult SemanticAnalysis::assignment(SyntaxRef n, ExpressionMeaning &m)
{
    if (n.size() != 3 || !first_element(n.elements(1)).is_token())
        return not_supported_because(
            n, "expr.ass",
            "an assignment not made of two operands and an operator");
    PreprocessingOpOrPunc op = preprocessing_op_or_punc_primary(
        tokens[first_element(n.elements(1)).token()].op_or_punc);
    ExpressionMeaning left, right;
    /* [ext:clang_atomic] an atomic object is assigned (written with one
       atomic store or read-modify-write, C's code generator) */
    atomic_object_operand = true;
    /* [ext:microsoft_declspec] (a property on the left is the call of its
       put= function with the right operand: property_use) */
    ScopedValue<PropertyWrite> assigned(property_write, PropertyWrite());
    bool to_property =
        !first_element(n.elements(2)).is(SyntaxKind::BracedInitList);
    if (to_property)
        property_write = {.expression = n,
                          .operand = first_element(n.elements()),
                          .right = first_element(n.elements(2)),
                          .op = op};
    AnalysisResult r = expression(first_element(n.elements()), left);
    if (r != AnalysisResult::WellFormed)
        return r;
    if (to_property && !property_write.expression) {
        m = left;
        return r;
    }
    property_write = PropertyWrite();
    if (first_element(n.elements(2)).is(SyntaxKind::BracedInitList)) {
        /* [expr.ass]/8: a braced-init-list on the right of '=' initializes a
           temporary of the left operand's type, which is then assigned; of a
           class it is the argument of the operator function, compound ones
           too (Example 1: z += {1, 2} is z.operator+=({1, 2});
           [impl.clang] a non-member operator+= takes it as well) */
        if (type_table[left.type.unqualified()].kind == Type::Kind::ClassType)
            return braced_assignment(n, op, left, m);
        /* [impl.clang] a scalar's E1 op= {v} is E1 op= T{v}, T the left
           operand's type */
        right.type = QualifiedType::make(left.type.unqualified(), cv_none);
        InitializedValue value;
        VTRY_SET(r, list_initialization(first_element(n.elements(2)),
                                        right.type, false, value));
        right.category = ValueCategory::Prvalue;
        right.node = value.node;
        return assignment_of(n, first_element(n.elements(1)).token(), op,
                             first_element(n.elements()),
                             first_element(n.elements(2)), left, right, m);
    }
    /* [over.over]/1: "the left side of an assignment" */
    if (op == PreprocessingOpOrPunc::Equal)
        r = target_expression(first_element(n.elements(2)), left.type, right);
    else
        r = expression(first_element(n.elements(2)), right);
    if (r != AnalysisResult::WellFormed)
        return r;
    return assignment_of(n, first_element(n.elements(1)).token(), op,
                         first_element(n.elements()),
                         first_element(n.elements(2)), left, right, m);
}

/* [expr.ass]/8: x = {v} of a class means x.operator=({v}), x op= {v}
   x.operator op=({v}): the operator functions are the candidates and the list is the argument, which
   initializes the chosen one's parameter ([over.ics.list]) */
AnalysisResult SemanticAnalysis::braced_assignment(SyntaxRef n,
                                                   PreprocessingOpOrPunc op,
                                                   ExpressionMeaning &left,
                                                   ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> operands;
    syntax.append(first_element(n.elements()));
    operands.append(left);
    syntax.append(first_element(n.elements(2)));
    operands.append(ExpressionMeaning());
    bool handled = false;
    AnalysisResult r =
        overloaded_operator(n, first_element(n.elements(1)).token(), op, false,
                            syntax, operands, handled, m);
    if (r == AnalysisResult::WellFormed && handled)
        sequence_right_first(m);
    if (r != AnalysisResult::WellFormed || handled)
        return r;
    /* [over.match.oper]/9: a class has no built-in compound assignment */
    if (op != PreprocessingOpOrPunc::Equal)
        return ill_formed(n,
                          "no operator function for a compound assignment to "
                          "a class",
                          "over.match.oper");
    /* [expr.ass]/8: x = {v} is x.operator=({v}); no declared operator= takes
       the list, so the implicit copy or move assignment operator does, its
       parameter initialized from the list ([over.ics.list]/7, a constructor
       of the class): the temporary the list initializes is assigned */
    ExpressionMeaning right;
    right.type = QualifiedType::make(left.type.unqualified(), cv_none);
    InitializedValue value;
    VTRY(listed, list_initialization(first_element(n.elements(2)), right.type,
                                     false, value));
    right.category = ValueCategory::Prvalue;
    right.node = value.node;
    return assignment_of(n, first_element(n.elements(1)).token(), op,
                         first_element(n.elements()),
                         first_element(n.elements(2)), left, right, m);
}

/* [over.match.oper]/2: the operands of the operator function's call m are
   sequenced as the built-in operator's, the right one first ([expr.ass]/1) */
void SemanticAnalysis::sequence_right_first(ExpressionMeaning &m)
{
    if (semantics[m.node].kind == SemanticNode::Kind::Call)
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.edit<SemanticNode::Kind::Call>().set_right_first(true);
        });
}

/* [expr.ass] of the analysed operands: the operator function the overload
   rules select, or the built-in assignment (the traits ask it of declval
   operands too) */
AnalysisResult SemanticAnalysis::assignment_of(
    SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op,
    SyntaxElement left_syntax, SyntaxElement right_syntax,
    ExpressionMeaning &left, ExpressionMeaning &right, ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    /* [over.match.oper]/2: an operand of class or enumeration type */
    bool handled = false;
    r = binary_operator_function(n, at, op, left_syntax, left, right_syntax,
                                 right, handled, m);
    if (r == AnalysisResult::WellFormed && handled)
        sequence_right_first(m);
    if (r != AnalysisResult::WellFormed || handled)
        return r;
    /* [ext:clang_atomic] an atomic object is assigned a value of its value
       type */
    QualifiedType assigned_type = left.type;
    if (TypeIndex value = atomic_value_type(left.type))
        assigned_type = QualifiedType::make(value, left.type.cv());
    const struct Type record = type_table[assigned_type.unqualified()];
    if (record.kind == Type::Kind::ClassType)
        return class_assignment(n, op, left, right, m);
    /* [ext:clang_atomic] an atomic object of a trivially copyable class:
       [impl.clang] the right operand converted to the class and stored,
       its bytes copied (no operator function of the class is called) */
    if (record.kind == Type::Kind::Atomic &&
        op == PreprocessingOpOrPunc::Equal &&
        type_table[record.operand.unqualified()].kind ==
            Type::Kind::ClassType) {
        const sema::Class c =
            class_of(type_table[record.operand.unqualified()].entity);
        if (entity_table[c].kind == Entity::Kind::ClassType) {
            require_complete(c);
            if (class_trivially_copyable(c)) {
                ExpressionMeaning value = left;
                value.type = QualifiedType::make(record.operand.unqualified(),
                                                 left.type.cv());
                VTRY(assigned, class_assignment(n, op, value, right, m));
                m.type = left.type;
                return AnalysisResult::WellFormed;
            }
        }
    }
    if (record.kind != Type::Kind::Fundamental &&
        record.kind != Type::Kind::Pointer &&
        !(record.kind == Type::Kind::PointerToMember &&
          op == PreprocessingOpOrPunc::Equal) &&
        !is_vector_kind(record.kind) &&
        !(record.kind == Type::Kind::Matrix &&
          op == PreprocessingOpOrPunc::Equal) &&
        !(record.kind == Type::Kind::Enumeration &&
          enumeration_of(assigned_type)))
        return not_supported_because(
            n, "expr.ass",
            "an assignment to a left operand of an unhandled type");
    /* [basic.lval]/10: "An lvalue is modifiable unless its type is
       const-qualified or is a function type." */
    if (left.category != ValueCategory::Lvalue || left.type.cv().has(cv_const))
        return ill_formed(n,
                          "the assignment operators require a modifiable "
                          "lvalue as their left operand",
                          "expr.ass");
    QualifiedType target =
        QualifiedType::make(assigned_type.unqualified(), cv_none);
    if (op == PreprocessingOpOrPunc::Equal &&
        type_table[right.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY(conversion,
             conversion_function_call(n, right, target, false).result());
    }
    VTRY_SET(r, operand_value(n, right));
    /* E1 op= E2: the type E1 op E2 is computed in */
    QualifiedType computation = target;
    if (op == PreprocessingOpOrPunc::Equal) {
        /* [expr.ass]/3: "If the right operand is an expression, it is
           implicitly converted to the cv-unqualified type of the left
           operand." */
        VTRY_SET(r, implicit_conversion(n, right, target, false));
    } else {
        /* [expr.ass]/6: "The behavior of an expression of the form E1 op= E2
           is equivalent to E1 = E1 op E2 except that E1 is evaluated only
           once. ... For += and -=, E1 shall either have arithmetic type or
           be a pointer to a possibly cv-qualified completely-defined object
           type.  In all other cases, E1 shall have arithmetic type." */
        PreprocessingOpOrPunc arithmetic_op = compound_assignment_operator(op);
        if (arithmetic_op == PreprocessingOpOrPunc::Count)
            return not_supported_because(
                n, "expr.ass", "an unrecognised compound assignment operator");
        bool additive = arithmetic_op == PreprocessingOpOrPunc::Plus ||
                        arithmetic_op == PreprocessingOpOrPunc::Minus;
        /* [expr.ass]/6: "E1 shall have arithmetic type": an enumeration
           has none */
        if (record.kind == Type::Kind::Enumeration)
            return ill_formed(n,
                              "in all cases other than += and -=, E1 shall "
                              "have arithmetic type",
                              "expr.ass");
        promote_enumeration(right);
        if (is_pointer(assigned_type)) {
            if (!additive)
                return ill_formed(n,
                                  "in all cases other than += and -=, E1 "
                                  "shall have arithmetic type",
                                  "expr.ass");
            if (!is_object_pointer(assigned_type) ||
                !size_of_type(type_table[assigned_type.unqualified()].operand))
                return not_supported_because(
                    n, "expr.ass",
                    "a compound assignment to a pointer without a sized object "
                    "type");
            if (!is_integral(right.type)) {
                if (fundamental_of(right.type) == FundamentalType::None &&
                    !is_pointer(right.type))
                    return not_supported_because(
                        n, "expr.ass",
                        "a pointer += or -= with a right operand of an "
                        "unhandled type");
                return ill_formed(n,
                                  "for += and -= of a pointer, E2 shall have "
                                  "integral or unscoped enumeration type",
                                  "expr.add");
            }
        } else {
            ExpressionMeaning value = left, result;
            r = operand_value(n, value);
            if (r == AnalysisResult::WellFormed &&
                is_vector_kind(record.kind)) {
                /* [ext:gnu_vector_size] E1 = E1 op E2 lane by lane;
                   [ext:clang_ext_vector_type] a compatible E2 counts as
                   E1's type, which the result has */
                if (vectors_compatible(value.type, right.type))
                    right.type = value.type;
                r = vector_binary(n, at, arithmetic_op, value, right, result);
            } else if (r == AnalysisResult::WellFormed &&
                       is_arithmetic(value.type) &&
                       is_vector_kind(
                           type_table[right.type.unqualified()].kind)) {
                /* [ext:gnu_vector_size] E1 op E2 is a vector, which a
                   scalar E1 cannot be assigned from (clang's "assigning to
                   ... from incompatible type") */
                return ill_formed(n,
                                  "a compound assignment to a scalar from a "
                                  "vector operand",
                                  "ext.gnu");
            } else if (r == AnalysisResult::WellFormed)
                r = arithmetic(n, arithmetic_op, value, right, result);
            computation = result.type;
            if (r != AnalysisResult::WellFormed)
                return r;
            VTRY_SET(r, implicit_conversion(n, result, target, false));
        }
    }
    /* [except.spec]/5 of C++14: to a variable that is a pointer to
       function */
    if (r == AnalysisResult::WellFormed && op == PreprocessingOpOrPunc::Equal &&
        left.entity &&
        entity_table[index_of(left.entity)].kind == Entity::Kind::Variable)
        VTRY_SET(r, pointer_exceptions_superset(
                        n, entity_table[index_of(left.entity)].exceptions,
                        right.node));
    SemanticIndex assigned = left.node;
    m = left;
    m.evaluation = Constness::NotConstant;
    m.entity = {};
    m.beyond_integral_constant = true;
    const NodeOperands computed = {.computation = computation};
    m.node = expression_node(SemanticNode::Kind::Assignment, m, at, assigned,
                             right.node, static_cast<uint8_t>(op), &computed);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.ass]/4: "If the left operand is of class type, the class shall be
 * complete.  Assignment to objects of a class is defined by the copy/move
 * assignment operator ([class.copy.assign], [over.ass])."  The
 * implicitly-declared copy assignment operator ([class.copy.assign]/2) of
 * the classes analysis has is trivial ([class.copy.assign]/9): it copies
 * the object representation; /7: it is defined as deleted if the class has
 * "a non-static data member of const non-class type (or array thereof)".
 * Its result is the left operand, an lvalue ([class.copy.assign]/12:
 * "returns an lvalue reference to the object assigned to").
 */
AnalysisResult SemanticAnalysis::class_assignment(SyntaxRef n,
                                                  PreprocessingOpOrPunc op,
                                                  ExpressionMeaning &left,
                                                  ExpressionMeaning &right,
                                                  ExpressionMeaning &m)
{
    /* [over.match.oper]/3.3, /4: no operator function was viable, and no
       built-in candidate takes a class left operand (no temporary and no
       user-defined conversion is applied to it): ill-formed */
    if (op != PreprocessingOpOrPunc::Equal)
        return ill_formed(n,
                          "no operator function for a compound assignment to "
                          "a class",
                          "over.match.oper");
    const Optional<sema::Class> c_class =
        as_class(type_table[left.type.unqualified()].entity);
    if (!c_class)
        return not_supported_because(
            n, "class.pre",
            "an assignment to a class type whose entity is not a class");
    const sema::Class c = c_class.value();
    require_complete(c);
    if (!c.size(*this))
        return ill_formed(n,
                          "if the left operand is of class type, the class "
                          "shall be complete",
                          "expr.ass");
    /* [class.copy.assign]/1: the copy assignment operator's parameter is
       "X, const X&, ..." and the move's "X&&": a right operand of another
       type is converted to the class ([over.match.oper]/3.3 with
       [over.best.ics]) by a converting constructor or conversion function
       ([over.ics.user]; an explicit constructor does not take part), or is
       an object of a derived class, bound to the base's parameter
       ([over.best.ics]/6); the temporary is assigned, which for the
       bitwise-assigned classes below has the effect of the selected
       operator.  An assignment operator that is not trivial is
       binary_operator_function's. */
    if (right.type.unqualified() != left.type.unqualified()) {
        EntityIndex derived;
        if (type_table[right.type.unqualified()].kind == Type::Kind::ClassType)
            derived = type_table[right.type.unqualified()].entity;
        if (right.category != ValueCategory::Prvalue && derived &&
            derived_from(class_of(derived), c)) {
            /* [dcl.init.ref]/5: the parameter binds the base subobject of a
               derived glvalue; no copy is made */
            VTRY(r, to_base(n.first_token(), c, right));
        } else {
            VTRY_VALUE(converted,
                       initialize_with(n, right,
                                       QualifiedType::make(
                                           left.type.unqualified(), cv_none),
                                       InitForm::Copy));
            right.type = QualifiedType::make(left.type.unqualified(), cv_none);
            right.category = ValueCategory::Prvalue;
            right.node = converted.node;
        }
    }
    /* [class.copy.assign]/2: the implicit operators take const X& and
       X&&, which bind no volatile X ([dcl.init.ref]/5) */
    if (right.type.cv().has(cv_volatile))
        return ill_formed(n,
                          "overload resolution fails when there is no viable "
                          "function, and the invocation is ill-formed",
                          "over.match");
    static_cast<void>(cxx03_assignment_used(c));
    /* [over.match.viable]: the implicit object parameter of the copy
       assignment operator, which is not const, binds only to a non-const
       object; an rvalue binds to it too ([over.match.funcs]/5) */
    if (left.type.cv().has(cv_const))
        return ill_formed(n,
                          "the copy assignment operator of a class cannot be "
                          "called on a const object",
                          "over.match.viable");
    if (left.type.cv().has(cv_volatile))
        return not_supported_because(
            n, "class.copy.assign",
            "a class assignment to a volatile or non-lvalue left operand");
    /* [class.copy.assign]/12 (a member function, [over.match.oper]/3.2),
       [basic.lval]/7: a prvalue left operand (getFlags() = Flags::Err) is
       the object expression of the call: the temporary materialization
       conversion makes it an xvalue, and the operator returns an lvalue:
       the object's address, and the object through it */
    if (left.category == ValueCategory::Prvalue) {
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(left.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::NotConstant;
        address.node = expression_node(SemanticNode::Kind::Address, address,
                                       n.first_token(), left.node);
        left.category = ValueCategory::Lvalue;
        left.evaluation = Constness::NotConstant;
        left.node = expression_node(SemanticNode::Kind::Indirection, left,
                                    n.first_token(), address.node);
    }
    if (left.category == ValueCategory::Xvalue)
        left.category = ValueCategory::Lvalue;
    if (left.category != ValueCategory::Lvalue)
        return not_supported_because(
            n, "class.copy.assign",
            "a class assignment to a volatile or non-lvalue left operand");
    VTRY(r, operand_value(n, right));
    SemanticIndex assigned = left.node;
    m = left;
    m.evaluation = Constness::NotConstant;
    m.entity = {};
    m.beyond_integral_constant = true;
    const NodeOperands computed = {.computation = left.type};
    m.node = expression_node(SemanticNode::Kind::Assignment, m, n.first_token(),
                             assigned, right.node, static_cast<uint8_t>(op),
                             &computed);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
