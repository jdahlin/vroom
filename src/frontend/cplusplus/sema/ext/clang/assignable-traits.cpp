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

namespace
{
enum class Triviality { Trivial, NotTrivial, Unknown };
}

/* [meta.unary.prop] is_trivially_assignable: whether the analysed
   expression calls no function (a conversion function, an operator
   function): the built-in operations and the implicit trivial assignment
   of a class are not calls */
static Triviality assignment_triviality(const semantic_analysis &a,
                                        uint32_t node)
{
    OwnedArray<uint32_t> work;
    work.append(node);
    while (!work.empty()) {
        uint32_t k = work.back();
        work.resize(work.size() - 1);
        /* an operand with no node of its own (declval<T>()) calls nothing */
        if (!k)
            continue;
        const SemanticNode s = a.semantics[k];
        switch (s.kind) {
        case SemanticNode::Kind::constant:
        case SemanticNode::Kind::entity:
        case SemanticNode::Kind::zero:
            break;
        case SemanticNode::Kind::conversion:
        case SemanticNode::Kind::unary:
        case SemanticNode::Kind::address:
        case SemanticNode::Kind::indirection:
        case SemanticNode::Kind::bind_reference:
        case SemanticNode::Kind::member:
            work.append(s.a);
            break;
        case SemanticNode::Kind::assignment:
            work.append(s.a);
            work.append(s.b);
            break;
        case SemanticNode::Kind::call:
            /* [class.copy.assign]/12: a trivial implicit assignment is
               represented as semantic_node::Kind::assignment, not a call; any
               call (including a memberwise implicit assignment) is
               non-trivial */
            return Triviality::NotTrivial;
        case SemanticNode::Kind::construct: {
            /* the object an assignment converts its right operand to
               (T = U through a converting constructor): the constructor is
               an operation the assignment calls, trivial only where it is
               an implicit copy or move of a trivially copyable class */
            entity_index constructor = s.entity_b();
            if (!constructor)
                return Triviality::Unknown;
            const entity &ce = a.entity_table[constructor];
            if (!ce.implicit || !a.trivial_copy_constructor(ce.enclosing))
                return Triviality::NotTrivial;
            CheckedSpan<const uint32_t> items = a.semantics.items(s.first);
            for (uint32_t i = 0; i < s.count; i++)
                work.append(items[i]);
            break;
        }
        default:
            return Triviality::Unknown;
        }
    }
    return Triviality::Trivial;
}

/* [class.copy.assign]/12, [dcl.stc]/9: a mutable member of a const source
   is not const, so a template operator=(T &) of its class binds it better
   than the implicit X &operator=(const X &) does: no trivial assignment */
bool semantic_analysis::mutable_member_assigns_by_template(entity_index c)
{
    const entity &x = entity_table[c];
    for (entity_index member_index : members_of(x)) {
        const entity &m = entity_table[member_index];
        if (!m.mutable_member)
            continue;
        entity_index k = element_class(m.type);
        if (!k)
            continue;
        LookupResult found =
            lookup_qualified(k, operator_name(preprocessing_op_or_punc::EQUAL),
                             LookupFilter::Any);
        /* (a member template, and a name analysis does not follow, are
           lookup's unknown entity) */
        if (found.unknown_entity)
            return true;
    }
    return false;
}

/* ( type-id , type-id ): which is 0 __is_assignable, 1
   __is_nothrow_assignable, 2 __is_trivially_assignable */
analysis_result semantic_analysis::clang_assignable_trait(SyntaxRef n,
                                                          int which,
                                                          ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(n[2]));
    VTRY_VALUE(u, type_id(n[4]));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "an assignability trait of a dependent type");
    bool value = false;
    ExpressionMeaning left = declval_meaning(t);
    ExpressionMeaning right = declval_meaning(u);
    const struct type lk = type_table[left.type.unqualified()];
    /* the operands have no syntax to analyse again (the overload rules
       would): each a node of its own, as an operand analysed once */
    left.node =
        expression_node(SemanticNode::Kind::constant, left, n.first_token());
    right.node =
        expression_node(SemanticNode::Kind::constant, right, n.first_token());
    bool void_operand = fundamental_of(left.type) == FundamentalType::void_ ||
                        fundamental_of(right.type) == FundamentalType::void_;
    /* [expr.ass]/1: the left operand is a modifiable lvalue: no function
       and no array is ("nonmodifiable" [basic.lval]/10, [dcl.array]) */
    bool unassignable =
        lk.kind == type::Kind::Function || lk.kind == type::Kind::array;
    if (!void_operand && !unassignable) {
        if (lk.kind == type::Kind::ClassType) {
            require_complete(lk.entity);
            if (!entity_table[lk.entity].details().size)
                return not_supported_because(n, "expr.ass",
                                             "an assignability trait whose "
                                             "left operand class has no size");
            /* [over.match.funcs]/5: an operator= without a reference
               qualifier takes an rvalue object */
            left.category = ValueCategory::Lvalue;
        }
        ExpressionMeaning result;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        unevaluated++;
        analysis_result r = assignment_of(
            n, n.first_token(), preprocessing_op_or_punc::EQUAL,
            SyntaxElement{}, SyntaxElement{}, left, right, result);
        unevaluated--;
        substituting--;
        if (r == analysis_result::ill_formed) {
            if (!undo_substitution(mark))
                return r;
        } else if (r == analysis_result::WellFormed) {
            value = true;
            if (which == 1) {
                bool throwing = false;
                VTRY_SET(r, potentially_throwing(n, result.node, throwing));
                value = !throwing;
            } else if (which == 2) {
                Triviality k = assignment_triviality(*this, result.node);
                if (k == Triviality::Unknown)
                    return not_supported_because(
                        n, "meta.unary.prop",
                        "a trivial-assignment trait whose assignment's "
                        "triviality is unknown");
                value = k == Triviality::Trivial &&
                        !(lk.kind == type::Kind::ClassType &&
                          left.type.unqualified() == right.type.unqualified() &&
                          type_table[u.unqualified()].kind ==
                              type::Kind::LvalueReference &&
                          mutable_member_assigns_by_template(lk.entity));
            }
        } else if (which == 2 && lk.kind == type::Kind::ClassType &&
                   left.type.unqualified() == right.type.unqualified() &&
                   ((!assigned_bitwise(lk.entity) &&
                     !(right.category != ValueCategory::Lvalue &&
                       moved_bitwise(lk.entity))) ||
                    (right.category != ValueCategory::Lvalue &&
                     !right.type.cv().has(cv_const) &&
                     subobject_moved_by_template(lk.entity)))) {
            /* an implicit assignment that calls a non-trivial member operator=
               is never trivial */
            if (!undo_substitution(mark))
                return r;
            value = false;
        } else {
            return r;
        }
    }
    m = integer_constant(FundamentalType::bool_, value, n.first_token());
    return analysis_result::WellFormed;
}

/* ( type-id , type-id ): [meta.unary.prop] reference_constructs_from_temporary
   (which 0) and reference_converts_from_temporary (which 2): "T is a
   reference type, and the initialization T t(declval<U>()) (T t =
   declval<U>()) is well-formed and binds t to a temporary object whose
   lifetime is not extended"; clang takes U as a prvalue when it is no
   reference.  The binding is analysed as the program's: a temporary is a
   bind_reference whose operand is a prvalue ([dcl.init.ref]/5.4). */
analysis_result
semantic_analysis::clang_reference_temporary_trait(SyntaxRef n, int which,
                                                   ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(n[2]));
    VTRY_VALUE(u, type_id(n[4]));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "a reference-temporary trait of a dependent type");
    bool value = false;
    const struct type tk = type_table[t.unqualified()];
    const struct type uk = type_table[u.unqualified()];
    bool reference = tk.kind == type::Kind::LvalueReference ||
                     tk.kind == type::Kind::RvalueReference;
    bool u_reference = uk.kind == type::Kind::LvalueReference ||
                       uk.kind == type::Kind::RvalueReference;
    if (reference && fundamental_of(u) != FundamentalType::void_ &&
        uk.kind != type::Kind::Function && uk.kind != type::Kind::array) {
        ExpressionMeaning from = declval_meaning(u);
        if (!u_reference) {
            from.category = ValueCategory::Prvalue;
            /* [expr.type]/2: a non-class prvalue has no cv-qualifiers */
            if (type_table[from.type.unqualified()].kind !=
                type::Kind::ClassType)
                from.type =
                    qualified_type::make(from.type.unqualified(), cv_none);
        }
        if (from.type.unqualified() &&
            type_table[from.type.unqualified()].kind == type::Kind::ClassType) {
            require_complete(type_table[from.type.unqualified()].entity);
            entity_index uc = type_table[from.type.unqualified()].entity;
            if (!entity_table[uc].details().size)
                return not_supported_because(n, "dcl.init.ref",
                                             "a reference-temporary trait from "
                                             "a class that has no size");
            /* before C++17 a class prvalue is copied or moved: not
               followed for a class that cannot be */
            if (!u_reference)
                for (entity_index k : constructors_of(uc))
                    if (entity_table[k].deleted &&
                        copy_or_move_constructor(uc, k))
                        return not_supported_because(
                            n, "dcl.init.ref",
                            "a reference-temporary trait of a class with a "
                            "deleted copy or move constructor");
            /* [over.match.ref]/1: a direct-initialization also considers
               the explicit conversion functions, which the binding does
               not */
            qualified_type target_referred =
                type_table[t.unqualified()].operand;
            for (entity_index overload :
                 overloads_of(own_conversion_functions(uc))) {
                if (which != 2 && entity_table[overload].explicit_) {
                    qualified_type ret =
                        type_table[entity_table[overload].type.unqualified()]
                            .operand;
                    const struct type &rr = type_table[ret.unqualified()];
                    if (rr.kind == type::Kind::LvalueReference ||
                        rr.kind == type::Kind::RvalueReference)
                        ret = rr.operand;
                    if (ret.unqualified() == target_referred.unqualified())
                        return not_supported_because(
                            n, "over.match.ref",
                            "a reference-temporary trait through an explicit "
                            "conversion function");
                }
            }
        }
        from.node = expression_node(SemanticNode::Kind::constant, from,
                                    n.first_token());
        InitializedValue made;
        bool ok = false;
        VTRY(r, try_initialization(n, from, t,
                                   initialization_form(which != 2, false), made,
                                   ok));
        if (ok) {
            if (!made.node ||
                semantics[made.node].kind != SemanticNode::Kind::bind_reference)
                return not_supported_because(
                    n, "dcl.init.ref",
                    "a reference-temporary trait whose initialization is not a "
                    "reference binding");
            uint32_t target = semantics[made.node].a;
            /* a derived-to-base conversion of a temporary binds to it */
            while (target &&
                   (semantics[target].kind == SemanticNode::Kind::conversion ||
                    semantics[target].kind == SemanticNode::Kind::member) &&
                   semantics[target].category != ValueCategory::Prvalue &&
                   type_table[semantics[target].type.unqualified()].kind ==
                       type::Kind::ClassType)
                target = semantics[target].a;
            value =
                target && semantics[target].category == ValueCategory::Prvalue;
        }
    }
    m = integer_constant(FundamentalType::bool_, value, n.first_token());
    return analysis_result::WellFormed;
}

} // namespace cplusplus
