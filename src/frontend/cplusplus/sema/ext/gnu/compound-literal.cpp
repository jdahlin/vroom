/*
 * compound-literal.cpp: [ext:gnu_compound_literals] (GCC manual 6.30,
 * Compound Literals): C99's compound literal (C17 6.5.2.5), which GCC and
 * clang take in C++ too:
 *
 *     postfix-expression:
 *         gnu-compound-literal
 *
 *     gnu-compound-literal:
 *         ( type-id ) braced-init-list
 *
 * "In C, a compound literal designates an unnamed object with static or
 * automatic storage duration.  In C++, a compound literal designates a
 * temporary object that only lives until the end of its full-expression."
 * Where the standard has a cast-expression, ( type-id ) followed by a '{'
 * is one (ambiguity-resolution.cpp), and the postfix-expression's suffixes may
 * follow it: (struct s){1, 2}.x.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the object of vector, scalar or aggregate type initialized by the braced
   list; arrays and other classes are not analysed */
AnalysisResult SemanticAnalysis::gnu_compound_literal(SyntaxRef n,
                                                      ExpressionMeaning &m)
{
    if (n.size() != 4 || !first_element(n.elements(1)).is(SyntaxKind::TypeId) ||
        !first_element(n.elements(3)).is(SyntaxKind::BracedInitList))
        return not_supported_because(
            n, "ext.gnu",
            "a compound literal that is not ( type-id ) braced-init-list");
    /* [ext:clang_vla] the type may be variably modified in a function
       ((int (*)[n]){0}) */
    variable_type_id = true;
    VTRY_VALUE(to, type_id(first_element(n.elements(1))));
    const struct Type &t = type_table[to.unqualified()];
    bool vector = is_vector_kind(t.kind);
    bool scalar = is_arithmetic(to) || t.kind == Type::Kind::Pointer;
    /* (an aggregate whose temporary needs no destruction) */
    bool aggregate = false;
    if (t.kind == Type::Kind::ClassType) {
        require_complete(declared_or_none(t.entity));
        aggregate = entity_table[t.entity].defined &&
                    is_aggregate(class_of(t.entity)) &&
                    !entity_table[t.entity].details().destructor;
    }
    if (!vector && !scalar && !aggregate)
        return not_supported_because(
            n, "ext.gnu",
            "a compound literal of a type that is not a vector, scalar or "
            "aggregate without a destructor");
    InitializedValue result;
    VTRY(r,
         list_initialization(first_element(n.elements(3)), to, true, result));
    m = ExpressionMeaning();
    m.type = to;
    /* [ext:gnu_compound_literals], [impl.clang]: in C++ a compound literal
       outside file scope is a prvalue (decltype((char){0}) is char); only an
       unevaluated operand shows it here */
    m.category = ValueCategory::Lvalue;
    if (unevaluated_operator)
        m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::CompoundLiteral, m,
                             n.first_token(), result.node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
