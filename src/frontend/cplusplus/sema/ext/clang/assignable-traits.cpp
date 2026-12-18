/*
 * assignable-traits.cpp: [ext:clang_type_traits] __is_assignable(T, U),
 * __is_nothrow_assignable(T, U) and __is_trivially_assignable(T, U), the
 * traits libc++'s <__type_traits/is_assignable.h> and its relatives use when
 * __has_builtin says they exist.
 *
 * [meta.unary.prop] is_assignable: "the expression declval<T>() =
 * declval<U>() is well-formed when treated as an unevaluated operand";
 * is_nothrow_assignable: "is_assignable is true and the assignment is known
 * not to throw any exceptions"; is_trivially_assignable: "is_assignable is
 * true and the assignment, as defined by is_assignable, is known to call no
 * operation that is not trivial".  The assignment is analysed as the
 * program's (assignment_of: operator functions by overload resolution, the
 * built-in assignment otherwise) and what makes it ill-formed is no error
 * but "false" ([temp.deduct]/8's way: the diagnostics are taken back).
 * What the analysis has no rule for is unsupported, not a guess.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [meta.unary.prop] is_trivially_assignable, is_trivially_constructible:
   whether the analysed expression or initialization calls no function (a conversion function, an operator
   function): the built-in operations and the implicit trivial assignment
   of a class are not calls */
SemanticAnalysis::Triviality
SemanticAnalysis::operation_triviality(SemanticIndex node) const
{
    OwnedArray<SemanticIndex> work;
    work.append(node);
    while (!work.empty()) {
        SemanticIndex k = work.back();
        work.resize(work.size() - 1);
        /* an operand with no node of its own (declval<T>()) calls nothing */
        if (!k)
            continue;
        const SemanticNode s = semantics[k];
        switch (s.kind) {
        case SemanticNode::Kind::Constant:
        case SemanticNode::Kind::Entity:
        case SemanticNode::Kind::Zero:
            break;
        case SemanticNode::Kind::Conversion:
        case SemanticNode::Kind::Unary:
        case SemanticNode::Kind::Address:
        case SemanticNode::Kind::Indirection:
        case SemanticNode::Kind::BindReference:
        case SemanticNode::Kind::Member:
            work.append(s.children()[0]);
            break;
        case SemanticNode::Kind::Assignment:
            work.append(s.as<SemanticNode::Kind::Assignment>().left());
            work.append(s.as<SemanticNode::Kind::Assignment>().right());
            break;
        case SemanticNode::Kind::InitializerList: {
            auto list = s.as<SemanticNode::Kind::InitializerList>();
            NodeList elements = semantics.nodes(list.elements_first());
            for (uint32_t i = 0; i < list.elements_count(); i++)
                work.append(elements[i]);
            break;
        }
        case SemanticNode::Kind::Construct:
            /* (a trivial one that is not public is a call, for its access) */
            if (!entity_table[s.entity_b()].trivial)
                return Triviality::NotTrivial;
            break;
        case SemanticNode::Kind::Call:
            /* (a trivial member copies the bytes, and is no call) */
            return Triviality::NotTrivial;
        default:
            return Triviality::Unknown;
        }
    }
    return Triviality::Trivial;
}

/* ( type-id , type-id ): which is 0 __is_assignable, 1
   __is_nothrow_assignable, 2 __is_trivially_assignable */
AnalysisResult SemanticAnalysis::clang_assignable_trait(SyntaxRef n, int which,
                                                        ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(first_element(n.elements(2))));
    VTRY_VALUE(u, type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "an assignability trait of a dependent type");
    bool value = false;
    ExpressionMeaning left = declval_meaning(t);
    ExpressionMeaning right = declval_meaning(u);
    const struct Type lk = type_table[left.type.unqualified()];
    /* the operands have no syntax to analyse again (the overload rules
       would): each a node of its own, as an operand analysed once */
    left.node =
        expression_node(SemanticNode::Kind::Constant, left, n.first_token());
    right.node =
        expression_node(SemanticNode::Kind::Constant, right, n.first_token());
    bool void_operand = fundamental_of(left.type) == FundamentalType::Void ||
                        fundamental_of(right.type) == FundamentalType::Void;
    /* [expr.ass]/1: the left operand is a modifiable lvalue: no function
       and no array is ("nonmodifiable" [basic.lval]/10, [dcl.array]) */
    bool unassignable =
        lk.kind == Type::Kind::Function || lk.kind == Type::Kind::Array;
    if (!void_operand && !unassignable) {
        if (lk.kind == Type::Kind::ClassType) {
            require_complete(declared_or_none(lk.entity));
            if (!entity_table[lk.entity].details().size)
                return not_supported_because(n, "expr.ass",
                                             "an assignability trait whose "
                                             "left operand class has no size");
            /* [over.match.funcs]/5: an operator= without a reference
               qualifier takes an rvalue object */
            left.category = ValueCategory::Lvalue;
        }
        ExpressionMeaning result;
        bool ok = false;
        AnalysisResult r = with_value(unrelated_access_context, true, [&]() {
            return try_unevaluated(
                [&]() {
                    return assignment_of(
                        n, n.first_token(), PreprocessingOpOrPunc::Equal,
                        SyntaxElement{}, SyntaxElement{}, left, right, result);
                },
                ok);
        });
        if (r != AnalysisResult::WellFormed)
            return r;
        if (ok) {
            value = true;
            if (which == 1) {
                bool throwing = false;
                VTRY_SET(r, potentially_throwing(n, result.node, throwing));
                value = !throwing;
            } else if (which == 2) {
                Triviality k = operation_triviality(result.node);
                if (k == Triviality::Unknown)
                    return not_supported_because(
                        n, "meta.unary.prop",
                        "a trivial-assignment trait whose assignment's "
                        "triviality is unknown");
                value = k == Triviality::Trivial;
            }
        }
    }
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

/* ( type-id , type-id ): [meta.unary.prop] reference_constructs_from_temporary
   (which 0) and reference_converts_from_temporary (which 2): "T is a
   reference type, and the initialization T t(declval<U>()) (T t =
   declval<U>()) is well-formed and binds t to a temporary object whose
   lifetime is not extended"; clang takes U as a prvalue when it is no
   reference.  The binding is analysed as the program's: a temporary is a
   bind_reference whose operand is a prvalue ([dcl.init.ref]/5.4). */
AnalysisResult
SemanticAnalysis::clang_reference_temporary_trait(SyntaxRef n, int which,
                                                  ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(first_element(n.elements(2))));
    VTRY_VALUE(u, type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "a reference-temporary trait of a dependent type");
    bool value = false;
    const struct Type tk = type_table[t.unqualified()];
    const struct Type uk = type_table[u.unqualified()];
    bool reference = tk.kind == Type::Kind::LvalueReference ||
                     tk.kind == Type::Kind::RvalueReference;
    bool u_reference = uk.kind == Type::Kind::LvalueReference ||
                       uk.kind == Type::Kind::RvalueReference;
    if (reference && fundamental_of(u) != FundamentalType::Void &&
        uk.kind != Type::Kind::Function && uk.kind != Type::Kind::Array) {
        ExpressionMeaning from = declval_meaning(u);
        if (!u_reference) {
            from.category = ValueCategory::Prvalue;
            /* [expr.type]/2: a non-class prvalue has no cv-qualifiers */
            if (type_table[from.type.unqualified()].kind !=
                Type::Kind::ClassType)
                from.type =
                    QualifiedType::make(from.type.unqualified(), cv_none);
        }
        if (from.type.unqualified() &&
            type_table[from.type.unqualified()].kind == Type::Kind::ClassType) {
            require_complete(
                declared_or_none(type_table[from.type.unqualified()].entity));
            const sema::Class uc =
                class_of(type_table[from.type.unqualified()].entity);
            if (!uc.complete()) {
                /* [dcl.init.ref]/5.1: an lvalue of the referred type, or of
                   a type reference-related to it, is bound directly, and
                   clang asks nothing of an incomplete class then
                   (unique_ptr<Incomplete>::operator*) */
                QualifiedType referred = type_table[t.unqualified()].operand;
                if (u_reference &&
                    uk.operand.unqualified() == referred.unqualified()) {
                    m = integer_constant(FundamentalType::Bool, false,
                                         n.first_token());
                    return AnalysisResult::WellFormed;
                }
                return not_supported_because(n, "dcl.init.ref",
                                             "a reference-temporary trait from "
                                             "a class that has no size");
            }
            /* before C++17 a class prvalue is copied or moved: not
               followed for a class that cannot be */
            if (!u_reference)
                for (sema::Function ctor : uc.constructors())
                    if (ctor.deleted() && copy_or_move_constructor(uc, ctor))
                        return not_supported_because(
                            n, "dcl.init.ref",
                            "a reference-temporary trait of a class with a "
                            "deleted copy or move constructor");
            /* [over.match.ref]/1: a direct-initialization also considers
               the explicit conversion functions, which the binding does
               not */
            QualifiedType target_referred = type_table[t.unqualified()].operand;
            for (EntityIndex overload :
                 overloads_of(own_conversion_functions(uc))) {
                if (which != 2 && entity_table[overload].explicit_) {
                    QualifiedType ret = signature(overload).result();
                    const struct Type &rr = type_table[ret.unqualified()];
                    if (rr.kind == Type::Kind::LvalueReference ||
                        rr.kind == Type::Kind::RvalueReference)
                        ret = rr.operand;
                    if (ret.unqualified() == target_referred.unqualified())
                        return not_supported_because(
                            n, "over.match.ref",
                            "a reference-temporary trait through an explicit "
                            "conversion function");
                }
            }
        }
        from.node = expression_node(SemanticNode::Kind::Constant, from,
                                    n.first_token());
        InitializedValue made;
        bool ok = false;
        VTRY(r, try_initialization(n, from, t,
                                   initialization_form(which != 2, false), made,
                                   ok));
        if (ok) {
            if (!made.node ||
                semantics[made.node].kind != SemanticNode::Kind::BindReference)
                return not_supported_because(
                    n, "dcl.init.ref",
                    "a reference-temporary trait whose initialization is not a "
                    "reference binding");
            SemanticIndex target = semantics[made.node]
                                       .as<SemanticNode::Kind::BindReference>()
                                       .operand();
            /* a derived-to-base conversion of a temporary binds to it */
            while (target &&
                   (semantics[target].kind == SemanticNode::Kind::Conversion ||
                    semantics[target].kind == SemanticNode::Kind::Member) &&
                   semantics[target].category != ValueCategory::Prvalue &&
                   type_table[semantics[target].type.unqualified()].kind ==
                       Type::Kind::ClassType)
                target = semantics[target].children()[0];
            value =
                target && semantics[target].category == ValueCategory::Prvalue;
        }
    }
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
