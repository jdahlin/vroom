/*
 * binary-expression.cpp: [expr.compound] Compound expressions: the binary
 * operators of [expr.mptr.oper] to [expr.log.or], each subclause one
 * production of the same form, and [expr.comma] and [expr.const], which are
 * too small for a file of their own.
 *
 *     pm-expression:
 *         cast-expression
 *         pm-expression .* cast-expression
 *         pm-expression ->* cast-expression
 *
 *     multiplicative-expression:
 *         pm-expression
 *         multiplicative-expression * pm-expression
 *         multiplicative-expression / pm-expression
 *         multiplicative-expression % pm-expression
 *
 *     additive-expression:
 *         multiplicative-expression
 *         additive-expression + multiplicative-expression
 *         additive-expression - multiplicative-expression
 *
 *     shift-expression:
 *         additive-expression
 *         shift-expression << additive-expression
 *         shift-expression >> additive-expression
 *
 *     compare-expression:
 *         shift-expression
 *         compare-expression <=> shift-expression
 *
 *     relational-expression:
 *         compare-expression
 *         relational-expression < compare-expression
 *         relational-expression > compare-expression
 *         relational-expression <= compare-expression
 *         relational-expression >= compare-expression
 *
 *     equality-expression:
 *         relational-expression
 *         equality-expression == relational-expression
 *         equality-expression != relational-expression
 *
 *     and-expression:
 *         equality-expression
 *         and-expression & equality-expression
 *
 *     exclusive-or-expression:
 *         and-expression
 *         exclusive-or-expression ^ and-expression
 *
 *     inclusive-or-expression:
 *         exclusive-or-expression
 *         inclusive-or-expression | exclusive-or-expression
 *
 *     logical-and-expression:
 *         inclusive-or-expression
 *         logical-and-expression && inclusive-or-expression
 *
 *     logical-or-expression:
 *         logical-and-expression
 *         logical-or-expression || logical-and-expression
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

#include <math.h>

namespace cplusplus
{

/*
 * The operators of [expr.mul], [expr.add] (on arithmetic operands),
 * [expr.shift], [expr.bit.and], [expr.xor] and [expr.or]: the operands are
 * prvalues; the result is a prvalue of their common type.
 */
AnalysisResult SemanticAnalysis::arithmetic(SyntaxRef n,
                                            PreprocessingOpOrPunc op,
                                            ExpressionMeaning &left,
                                            ExpressionMeaning &right,
                                            ExpressionMeaning &m)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    bool integral_only = op != PreprocessingOpOrPunc::Star &&
                         op != PreprocessingOpOrPunc::Slash &&
                         op != PreprocessingOpOrPunc::Plus &&
                         op != PreprocessingOpOrPunc::Minus;
    /* [ext:gnu_complex] two operands of one complex type (libc++'s
       complex<T>::operator* and / on __builtin()): the result is of that
       type, computed when the program runs; the usual arithmetic
       conversions to a complex type are not analysed */
    auto complex = [&](const ExpressionMeaning &x) {
        return type_table[x.type.unqualified()].kind == Type::Kind::Complex;
    };
    if (!integral_only && complex(left) && complex(right) &&
        left.type.unqualified() == right.type.unqualified()) {
        m = ExpressionMeaning();
        m.type = QualifiedType::make(left.type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = combined_constness(left.evaluation, right.evaluation);
        if (m.evaluation == Constness::Constant)
            m.evaluation = Constness::Unknown;
        return AnalysisResult::WellFormed;
    }
    /* [ext:clang_matrix_type] */
    if (type_table[left.type.unqualified()].kind == Type::Kind::Matrix ||
        type_table[right.type.unqualified()].kind == Type::Kind::Matrix)
        return matrix_arithmetic(n, op, left, right, m);
    bool allowed = is_arithmetic(left.type) && is_arithmetic(right.type);
    if (integral_only)
        allowed = is_integral(left.type) && is_integral(right.type);
    if (!allowed) {
        auto known = [&](const ExpressionMeaning &x) {
            return fundamental_of(x.type) != FundamentalType::None ||
                   is_pointer(x.type) || class_operand(x) ||
                   type_table[x.type.unqualified()].kind ==
                       Type::Kind::Enumeration;
        };
        if (!known(left) || !known(right))
            return not_supported_because(
                n, "expr.compound",
                "an operator on an operand of an unhandled type");
        switch (op) {
        case PreprocessingOpOrPunc::Star:
        case PreprocessingOpOrPunc::Slash:
        case PreprocessingOpOrPunc::Percent:
            /* [expr.mul]/2 */
            return ill_formed(n,
                              "the operands of * and / shall have arithmetic "
                              "or unscoped enumeration type; the operands of "
                              "% shall have integral or unscoped enumeration "
                              "type",
                              "expr.mul");
        case PreprocessingOpOrPunc::LessLess:
        case PreprocessingOpOrPunc::GreaterGreater:
            /* [expr.shift]/1 */
            return ill_formed(n,
                              "the operands shall be of integral or unscoped "
                              "enumeration type",
                              "expr.shift");
        case PreprocessingOpOrPunc::Ampersand:
            return ill_formed(n,
                              "the operands shall be of integral or unscoped "
                              "enumeration type",
                              "expr.bit.and");
        case PreprocessingOpOrPunc::Caret:
            return ill_formed(n,
                              "the operands shall be of integral or unscoped "
                              "enumeration type",
                              "expr.xor");
        case PreprocessingOpOrPunc::Bar:
            return ill_formed(n,
                              "the operands shall be of integral or unscoped "
                              "enumeration type",
                              "expr.or");
        default:
            /* [expr.add]/1: "For addition, either both operands shall have
               arithmetic or unscoped enumeration type, or one operand shall
               be a pointer to a completely-defined object type and the
               other shall have integral or unscoped enumeration type." */
            return ill_formed(n,
                              "both operands shall have arithmetic or "
                              "unscoped enumeration type, or one shall be a "
                              "pointer to a completely-defined object type "
                              "and the other integral",
                              "expr.add");
        }
    }
    FundamentalType t{};
    bool shift = op == PreprocessingOpOrPunc::LessLess ||
                 op == PreprocessingOpOrPunc::GreaterGreater;
    if (shift) {
        /* [expr.shift]/1: "The operands shall be of integral or unscoped
           enumeration type and integral promotions are performed.  The type
           of the result is that of the promoted left operand." */
        promote(left);
        promote(right);
        t = fundamental_of(left.type);
    } else {
        t = usual_arithmetic_conversions(left, right);
    }
    m = ExpressionMeaning();
    m.type = left.type;
    m.category = ValueCategory::Prvalue;
    m.beyond_integral_constant =
        left.beyond_integral_constant || right.beyond_integral_constant;
    m.evaluation = combined_constness(left.evaluation, right.evaluation);
    if (m.evaluation != Constness::Constant)
        return AnalysisResult::WellFormed;
    m.evaluation = fold_binary(b, floating_pragma_here(), op, t,
                               fundamental_of(right.type), left.value,
                               right.value, m.value);
    return AnalysisResult::WellFormed;
}

/*
 * [conv.qual]/3 with [expr.type]/3.6: the cv-combined type of "pointer to x"
 * and "pointer to y" whose pointees are themselves pointers, of similar
 * types: the union of the cv-qualifiers at each level, and const at every
 * level above one where the union differs from either type's.  False when
 * the types are not similar (the last pointee, not a pointer, differs).
 */
bool SemanticAnalysis::composite_multilevel(QualifiedType x, QualifiedType y,
                                            QualifiedType &composite)
{
    constexpr size_t max_levels = 16;
    std::array<Qualifiers, max_levels> cx;
    std::array<Qualifiers, max_levels> cy;
    std::array<Qualifiers, max_levels> cu;
    size_t depth = 0;
    QualifiedType px = x, py = y;
    for (;;) {
        if (depth == max_levels)
            return false;
        cx[depth] = px.cv();
        cy[depth] = py.cv();
        depth++;
        if (!is_pointer(px) || !is_pointer(py))
            break;
        px = type_table[px.unqualified()].operand;
        py = type_table[py.unqualified()].operand;
    }
    if (px.unqualified() != py.unqualified() ||
        type_table[px.unqualified()].kind == Type::Kind::Array)
        return false;
    for (size_t k = 0; k < depth; k++)
        cu[k] = cx[k] | cy[k];
    for (size_t k = 0; k < depth; k++)
        if (cu[k] != cx[k] || cu[k] != cy[k])
            for (size_t j = 0; j < k; j++)
                cu[j] |= cv_const;
    QualifiedType t = QualifiedType::make(px.unqualified(), cu[depth - 1]);
    for (size_t k = depth - 1; k-- > 0;)
        t = QualifiedType::make(type_table.pointer_to(t), cu[k]);
    composite = QualifiedType::make(type_table.pointer_to(t), cv_none);
    return true;
}

/*
 * [conv.qual]/3: the cv-combined type T3 of T1 = cv1_0 P1_1 cv1_1 ... U and
 * T2 = cv2_0 P2_1 cv2_1 ... U, of the same levels (each a pointer, or a
 * pointer to member), U the same: cv3_j is the union of cv1_j and cv2_j,
 * and where it differs from either, const is added to every cv3_k between
 * the top and j.  [impl.clang] the classes of a level of pointers to
 * members may differ when one derives from the other, the derived one
 * taken (CWG1512's const int *A::* and volatile int *B::*).
 */
SemanticAnalysis::Similarity
SemanticAnalysis::cv_combined_levels(QualifiedType x, QualifiedType y,
                                     QualifiedType &composite)
{
    constexpr size_t max_levels = 16;
    std::array<Qualifiers, max_levels + 1> c3{};
    std::array<bool, max_levels + 1> differs{};
    std::array<EntityIndex, max_levels + 1> member_of{};
    size_t n = 0;
    QualifiedType px = x, py = y;
    for (;;) {
        bool pointers = is_pointer(px) && is_pointer(py);
        bool members = is_member_pointer(px) && is_member_pointer(py);
        if (!pointers && !members)
            break;
        if (n == max_levels)
            return Similarity::Unknown;
        n++;
        member_of[n] = EntityIndex{};
        if (members) {
            EntityIndex cx = type_table[px.unqualified()].entity;
            EntityIndex cy = type_table[py.unqualified()].entity;
            bool complete = entity_table[cx].details().size &&
                            entity_table[cy].details().size;
            if (cx == cy || (complete && base_subobjects(cx, cy)))
                member_of[n] = cx;
            else if (complete && base_subobjects(cy, cx))
                member_of[n] = cy;
            else if (complete)
                return Similarity::No;
            else
                return Similarity::Unknown;
        }
        px = type_table[px.unqualified()].operand;
        py = type_table[py.unqualified()].operand;
        c3[n] = px.cv() | py.cv();
        differs[n] = c3[n] != px.cv() || c3[n] != py.cv();
    }
    if (!n)
        return Similarity::Unknown;
    if (type_table[px.unqualified()].kind == Type::Kind::Array ||
        type_table[py.unqualified()].kind == Type::Kind::Array)
        return Similarity::Unknown;
    /* (function types that differ, as by noexcept: [conv.fctptr] is not
       followed here) */
    if (px.unqualified() != py.unqualified() &&
        (type_table[px.unqualified()].kind == Type::Kind::Function ||
         type_table[py.unqualified()].kind == Type::Kind::Function))
        return Similarity::Unknown;
    if (px.unqualified() != py.unqualified())
        return Similarity::No;
    for (size_t j = 1; j <= n; j++)
        if (differs[j])
            for (size_t k = 1; k < j; k++)
                c3[k] |= cv_const;
    QualifiedType t = QualifiedType::make(px.unqualified(), c3[n]);
    for (size_t i = n; i >= 1; i--) {
        Qualifiers outer = cv_none;
        if (i > 1)
            outer = c3[i - 1];
        if (member_of[i])
            t = QualifiedType::make(
                type_table.pointer_to_member(member_of[i], t), outer);
        else
            t = QualifiedType::make(type_table.pointer_to(t), outer);
    }
    composite = t;
    return Similarity::Yes;
}

/*
 * [expr.type]/3: "The composite pointer type of two operands p1 and p2
 * having types T1 and T2, respectively, where at least one is a pointer or
 * pointer-to-member type or std::nullptr_t, is:
 *   - if both p1 and p2 are null pointer constants, std::nullptr_t;
 *   - if either p1 or p2 is a null pointer constant, T2 or T1,
 *     respectively;
 *   - if T1 or T2 is "pointer to cv1 void" and the other type is "pointer
 *     to cv2 T", where T is an object type or void, "pointer to cv12
 *     void", where cv12 is the union of cv1 and cv2;
 *   ...
 *   - if T1 and T2 are similar types, the cv-combined type of T1 and T2;
 *   - otherwise, a program that necessitates the determination of a
 *     composite pointer type is ill-formed."
 * Analysis writes the cv-combined type of one level of pointers.
 */
bool SemanticAnalysis::known_bases(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType)
        return false;
    return x.details().size || (!x.defined && !x.instantiation);
}

AnalysisResult SemanticAnalysis::composite_pointer_type(SyntaxRef at,
                                                        ExpressionMeaning &a,
                                                        ExpressionMeaning &b)
{
    auto null = [&](const ExpressionMeaning &x) {
        return x.zero_literal ||
               fundamental_of(x.type) == FundamentalType::StdNullptrT;
    };
    QualifiedType composite;
    if (null(a) && null(b)) {
        composite = QualifiedType::make(
            type_table.fundamental(FundamentalType::StdNullptrT), cv_none);
    } else if (null(a) && (is_pointer(b.type) || is_member_pointer(b.type))) {
        composite = b.type;
    } else if (null(b) && (is_pointer(a.type) || is_member_pointer(a.type))) {
        composite = a.type;
    } else if (is_member_pointer(a.type) && is_member_pointer(b.type)) {
        /* "if T1 is "pointer to member of C1 of type cv1 U" and T2 is
           "pointer to member of C2 of type cv2 U", for some non-function
           type U, where C1 is reference-related to C2 or C2 is
           reference-related to C1, the cv-combined type of T2 and T1 or
           the cv-combined type of T1 and T2, respectively": the same U
           here, of one level: the derived class's type, U with the union
           of cv1 and cv2 */
        const struct Type x = type_table[a.type.unqualified()];
        const struct Type y = type_table[b.type.unqualified()];
        Type::Kind u = type_table[x.operand.unqualified()].kind;
        bool combined = false;
        if (a.type.unqualified() == b.type.unqualified())
            composite = a.type;
        /* (a function type U too [impl.clang]: the example's pb == pl,
           [expr.eq]/4 Example 2; a function type has no cv) */
        else if (x.operand.unqualified() != y.operand.unqualified() ||
                 u == Type::Kind::Array) {
            /* the cv-combined type, if they are similar; "otherwise, a
               program that necessitates the determination of a composite
               pointer type is ill-formed" */
            Similarity similar = cv_combined_levels(a.type, b.type, composite);
            if (similar == Similarity::No)
                return ill_formed(at,
                                  "a composite pointer type of pointers to "
                                  "members that are not similar",
                                  "expr.type");
            if (similar == Similarity::Unknown)
                return not_supported_because(
                    at, "expr.type",
                    "member pointers to different or array member types");
            combined = true;
        } else if (base_subobjects(x.entity, y.entity) || x.entity == y.entity)
            composite = a.type;
        else if (base_subobjects(y.entity, x.entity))
            composite = b.type;
        else if (entity_table[x.entity].details().size &&
                 entity_table[y.entity].details().size)
            return ill_formed(at,
                              "a composite pointer type of pointers to "
                              "members of unrelated classes",
                              "expr.type");
        else
            return not_supported_because(
                at, "expr.type", "member pointers to unrelated classes");
        if (a.type.unqualified() != b.type.unqualified() && !combined) {
            const struct Type c = type_table[composite.unqualified()];
            composite = QualifiedType::make(
                type_table.pointer_to_member(
                    c.entity,
                    QualifiedType::make(x.operand.unqualified(),
                                        x.operand.cv() | y.operand.cv())),
                cv_none);
        }
    } else if (is_pointer(a.type) && is_pointer(b.type)) {
        QualifiedType x = type_table[a.type.unqualified()].operand;
        QualifiedType y = type_table[b.type.unqualified()].operand;
        bool x_void = fundamental_of(x) == FundamentalType::Void;
        bool y_void = fundamental_of(y) == FundamentalType::Void;
        if (a.type.unqualified() == b.type.unqualified()) {
            composite = a.type;
        } else if ((x_void && (is_object_pointer(b.type) || y_void)) ||
                   (y_void && is_object_pointer(a.type))) {
            QualifiedType v = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), x.cv() | y.cv());
            composite = QualifiedType::make(type_table.pointer_to(v), cv_none);
        } else if (x.unqualified() == y.unqualified() &&
                   type_table[x.unqualified()].kind != Type::Kind::Array) {
            QualifiedType c =
                QualifiedType::make(x.unqualified(), x.cv() | y.cv());
            composite = QualifiedType::make(type_table.pointer_to(c), cv_none);
        } else if (is_pointer(x) && is_pointer(y) &&
                   !composite_multilevel(x, y, composite)) {
            return not_supported_because(
                at, "expr.type",
                "pointers to pointers that are not similar in a composite "
                "pointer type");
        } else if (is_pointer(x) && is_pointer(y)) {
            /* (the cv-combined type, composite_multilevel) */
        } else if (type_table[x.unqualified()].kind == Type::Kind::ClassType &&
                   type_table[y.unqualified()].kind == Type::Kind::ClassType) {
            /* "if T1 is "pointer to cv1 C1" and T2 is "pointer to cv2 C2",
               where C1 is reference-related to C2 or C2 is
               reference-related to C1, the cv-combined type of T2 and T1 or
               the cv-combined type of T1 and T2, respectively": the base
               class's */
            EntityIndex cx = type_table[x.unqualified()].entity;
            EntityIndex cy = type_table[y.unqualified()].entity;
            bool ambiguous = false;
            QualifiedType base = x;
            if (base_step(cx, cy, ambiguous))
                base = y;
            else if (!base_step(cy, cx, ambiguous) && !ambiguous &&
                     known_bases(cx) && known_bases(cy))
                /* [expr.type]/3: no composite pointer type of pointers to
                   unrelated classes (an incomplete one has no bases) */
                return ill_formed(at,
                                  "a composite pointer type of pointers to "
                                  "unrelated classes",
                                  "expr.type");
            else if (!base_step(cy, cx, ambiguous))
                return not_supported_because(at, "expr.type",
                                             "pointers to unrelated classes in "
                                             "a composite pointer type");
            if (ambiguous)
                return not_supported_because(
                    at, "expr.type",
                    "pointers with an ambiguous base class in a composite "
                    "pointer type");
            QualifiedType c =
                QualifiedType::make(base.unqualified(), x.cv() | y.cv());
            composite = QualifiedType::make(type_table.pointer_to(c), cv_none);
        } else if (function_pointer_convertible(a.type, b.type)) {
            /* [expr.type]/3.5: "if T1 or T2 is "pointer to noexcept
               function" and the other type is "pointer to function", where
               the function types are otherwise the same", the latter */
            composite = b.type;
        } else if (function_pointer_convertible(b.type, a.type)) {
            composite = a.type;
        } else if (arithmetic_or_enumeration(x) &&
                   arithmetic_or_enumeration(y)) {
            /* /3.8: two such types, not the same one, are not similar and
               neither converts to the other (int * and char *, in a
               requirement or an immediate context) */
            return ill_formed(at, "operands have no composite pointer type",
                              "expr.type");
        } else {
            return not_supported_because(
                at, "expr.type",
                "a composite pointer type of pointees that have no rules");
        }
    } else {
        /* [expr.type]/3.8: "otherwise, a program that necessitates the
           determination of a composite pointer type is ill-formed" (e.g.
           comparing a pointer with a non-null-pointer-constant integer) */
        return ill_formed(at, "operands have no composite pointer type",
                          "expr.type");
    }
    AnalysisResult r = implicit_conversion(at, a, composite, false);
    if (r == AnalysisResult::WellFormed)
        r = implicit_conversion(at, b, composite, false);
    if (r == AnalysisResult::IllFormed)
        return not_supported_because(
            at, "expr.type",
            "an operand that does not convert to the composite pointer type");
    return r;
}

/* [basic.fundamental]: t is a fundamental type but void, or an
   enumeration */
bool SemanticAnalysis::arithmetic_or_enumeration(QualifiedType t) const
{
    if (type_table[t.unqualified()].kind == Type::Kind::Fundamental)
        return fundamental_of(t) != FundamentalType::Void;
    return type_table[t.unqualified()].kind == Type::Kind::Enumeration;
}

/* whether operand m has class type */
bool SemanticAnalysis::class_operand(const ExpressionMeaning &m) const
{
    return type_table[m.type.unqualified()].kind == Type::Kind::ClassType;
}

/*
 * [expr.rel] and [expr.eq]: the operands are prvalues; the result is a
 * bool.
 */
AnalysisResult SemanticAnalysis::comparison(SyntaxRef n,
                                            PreprocessingOpOrPunc op,
                                            ExpressionMeaning &left,
                                            ExpressionMeaning &right,
                                            ExpressionMeaning &m)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    bool equality = op == PreprocessingOpOrPunc::EqualEqual ||
                    op == PreprocessingOpOrPunc::ExclamationEqual;
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                                 cv_none);
    m.category = ValueCategory::Prvalue;
    m.beyond_integral_constant =
        left.beyond_integral_constant || right.beyond_integral_constant;
    if (is_arithmetic(left.type) && is_arithmetic(right.type)) {
        /* [expr.rel]/3, [expr.eq]/7: "the usual arithmetic conversions are
           performed"; [expr.rel]/6: "each of the operators shall yield true
           if the specified relationship is true and false if it is false" */
        FundamentalType t = usual_arithmetic_conversions(left, right);
        m.evaluation = combined_constness(left.evaluation, right.evaluation);
        if (m.evaluation != Constness::Constant)
            return AnalysisResult::WellFormed;
        m.evaluation =
            fold_binary(b, SourceFiles::FloatingRoundingMode::Default, op, t, t,
                        left.value, right.value, m.value);
        return AnalysisResult::WellFormed;
    }
    bool pointers = is_pointer(left.type) || is_pointer(right.type) ||
                    (equality && (is_member_pointer(left.type) ||
                                  is_member_pointer(right.type)));
    bool nullptrs = fundamental_of(left.type) == FundamentalType::StdNullptrT ||
                    fundamental_of(right.type) == FundamentalType::StdNullptrT;
    if (!pointers && !nullptrs) {
        /* [expr.rel]/2: a relational operator's operands are of
           arithmetic, enumeration or pointer type: a pointer to member
           is none of them */
        if (!equality && !class_operand(left) && !class_operand(right) &&
            (is_member_pointer(left.type) || is_member_pointer(right.type)))
            return ill_formed(n,
                              "the operands of a relational operator shall "
                              "be of arithmetic, enumeration, or pointer "
                              "type",
                              "expr.rel");
        /* (an operand of class type: no operator function was viable, and
           no conversion function makes a built-in one so) */
        if (!class_operand(left) && !class_operand(right) &&
            (fundamental_of(left.type) == FundamentalType::None ||
             fundamental_of(right.type) == FundamentalType::None))
            return not_supported_because(
                n, "expr.compound",
                "a comparison with an operand of an unhandled type");
        if (equality)
            return ill_formed(n,
                              "the converted operands shall have arithmetic, "
                              "enumeration, pointer, or pointer-to-member "
                              "type, or type std::nullptr_t",
                              "expr.eq");
        return ill_formed(n,
                          "the converted operands shall have arithmetic, "
                          "enumeration, or pointer type",
                          "expr.rel");
    }
    if (!equality && !(is_pointer(left.type) && is_pointer(right.type)))
        /* /2: after the array-to-pointer conversions both operands of a
           relational operator are of one pointer type: no null pointer
           conversion is applied (DR583) */
        return ill_formed(n,
                          "a relational comparison of a pointer with an "
                          "operand that is not one",
                          "expr.rel");
    VTRY(r, composite_pointer_type(n, left, right));
    m.evaluation = combined_constness(left.evaluation, right.evaluation);
    if (fundamental_of(left.type) == FundamentalType::StdNullptrT &&
        m.evaluation == Constness::Constant) {
        /* [expr.eq]/5: "Two operands of type std::nullptr_t or one operand
           of type std::nullptr_t and the other a null pointer constant
           compare equal." */
        m.value = op == PreprocessingOpOrPunc::EqualEqual;
        return AnalysisResult::WellFormed;
    }
    /* addresses are not modelled */
    if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    return AnalysisResult::WellFormed;
}

/*
 * [expr.spaceship]/3-7: p <=> q of arithmetic, enumeration or object
 * pointer operands, a prvalue of std::strong_ordering or
 * std::partial_ordering (/9: <compare> shall have been included).  Its
 * value is the category's own constants; operand types the rules judge by a narrowing
 * conversion or by a composite type that is not an object pointer type
 * are refused.
 */
AnalysisResult SemanticAnalysis::three_way_comparison(SyntaxRef n,
                                                      ExpressionMeaning &left,
                                                      ExpressionMeaning &right,
                                                      ExpressionMeaning &m)
{
    const char *name = "strong_ordering";
    if (is_arithmetic(left.type) && is_arithmetic(right.type)) {
        bool left_bool = fundamental_of(left.type) == FundamentalType::Bool;
        bool right_bool = fundamental_of(right.type) == FundamentalType::Bool;
        if (left_bool != right_bool)
            return ill_formed(n,
                              "if one of the operands is of type bool and "
                              "the other is not, the program is ill-formed",
                              "expr.spaceship");
        FundamentalType t = usual_arithmetic_conversions(left, right);
        bool floating = is_floating(left.type) || is_floating(right.type);
        if (floating)
            name = "partial_ordering";
        /* (a conversion between integral types may be narrowing) */
        else if (fundamental_of(left.type) != fundamental_of(right.type) ||
                 fundamental_of(left.type) != t)
            return not_supported_because(
                n, "expr.spaceship",
                "a three-way comparison with no matching comparison category");
    } else if (is_pointer(left.type) && is_pointer(right.type)) {
        VTRY(r, composite_pointer_type(n, left, right));
        /* ([basic.compound]/3: an object pointer type includes cv void *) */
        QualifiedType x = type_table[left.type.unqualified()].operand;
        QualifiedType y = type_table[right.type.unqualified()].operand;
        if (type_table[x.unqualified()].kind == Type::Kind::Function ||
            type_table[y.unqualified()].kind == Type::Kind::Function)
            return not_supported_because(
                n, "expr.spaceship",
                "a three-way comparison of function pointers");
    } else if ((!class_operand(left) && !class_operand(right)) &&
               (fundamental_of(left.type) == FundamentalType::None ||
                fundamental_of(right.type) == FundamentalType::None ||
                is_pointer(left.type) || is_pointer(right.type))) {
        return not_supported_because(
            n, "expr.spaceship",
            "a three-way comparison of operands of unhandled types");
    } else {
        return ill_formed(n,
                          "the operands shall have arithmetic, enumeration "
                          "or pointer type",
                          "expr.spaceship");
    }
    EntityIndex std_ = entity_table.find(0, tokens.pp.identifier("std", 3) + 1);
    EntityIndex category = 0;
    if (std_ && is_namespace(std_) && std_namespace(std_)) {
        /* (a name of an inline namespace of std too, [namespace.def]/5) */
        LookupResult found = lookup_qualified(
            std_,
            tokens.pp.identifier(name, static_cast<uint32_t>(strlen(name))) + 1,
            LookupFilter::Any);
        if (found.ambiguous)
            return not_supported_because(
                n, "namespace.qual",
                "an ambiguous lookup of a comparison category type in std");
        category = found.entity;
    }
    require_complete(category);
    if (!category || entity_table[category].kind != Entity::Kind::ClassType ||
        !entity_table[category].details().size)
        return ill_formed(n,
                          "the header <compare> shall be included before a "
                          "use of the built-in three-way comparison",
                          "expr.spaceship");
    /* (the category's values, computed here once: the evaluator and the
       lowering read them) */
    ordering_values(category);
    m = ExpressionMeaning();
    m.type =
        QualifiedType::make(entity_table[category].type.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    return AnalysisResult::WellFormed;
}

/* a binary operation analysed (well-formed): its node, of the converted
   operands */
AnalysisResult SemanticAnalysis::binary_built(AnalysisResult r, TokenIndex at,
                                              PreprocessingOpOrPunc op,
                                              const ExpressionMeaning &left,
                                              const ExpressionMeaning &right,
                                              ExpressionMeaning &m)
{
    if (r != AnalysisResult::WellFormed)
        return r;
    m.node = expression_node(SemanticNode::Kind::Binary, m, at, left.node,
                             right.node, static_cast<uint8_t>(op));
    return r;
}

/*
 * The binary operators of [expr.mul] to [expr.log.or]: E1 op E2.
 */
AnalysisResult SemanticAnalysis::binary(SyntaxRef n, ExpressionMeaning &m)
{
    if (n.size() != 3 || !first_element(n.elements(1)).is_token())
        return not_supported_because(
            n, "expr.compound",
            "a binary expression not made of two operands and an operator");
    const Token &t = tokens[first_element(n.elements(1)).token()];
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return not_supported_because(
            n, "expr.compound",
            "a binary expression whose operator is not punctuation");
    PreprocessingOpOrPunc op = preprocessing_op_or_punc_primary(t.op_or_punc);
    TokenIndex at = first_element(n.elements(1)).token();
    ExpressionMeaning left, right;
    VTRY(r, expression(first_element(n.elements()), left));
    if (type_table[left.type.unqualified()].kind == Type::Kind::ClassType &&
        overload_set_operand(first_element(n.elements(2)), right)) {
        /* [over.over]/1: the name of an overload set as the right operand
           of an operator function (a manipulator: os << endl) is resolved
           for the parameter of the function chosen */
        bool handled = false;
        VTRY_SET(r, binary_operator_function(
                        n, at, op, first_element(n.elements()), left,
                        first_element(n.elements(2)), right, handled, m));
        if (!handled)
            return not_supported_because(
                n, "over.over",
                "an overload set operand that no operator function accepts");
        return r;
    }
    VTRY_SET(r, expression(first_element(n.elements(2)), right));
    return binary_of(n, at, op, first_element(n.elements()), left,
                     first_element(n.elements(2)), right, m);
}

AnalysisResult
SemanticAnalysis::binary_of(SyntaxRef n, TokenIndex at,
                            PreprocessingOpOrPunc op, SyntaxElement left_syntax,
                            ExpressionMeaning &left, SyntaxElement right_syntax,
                            ExpressionMeaning &right, ExpressionMeaning &m)
{
    /* [over.match.oper]/2: an operand of class or enumeration type (.*
       is not overloadable) */
    bool handled = false;
    if (op != PreprocessingOpOrPunc::DotStar) {
        AnalysisResult r = binary_operator_function(
            n, at, op, left_syntax, left, right_syntax, right, handled, m);
        if (r != AnalysisResult::WellFormed || handled)
            return r;
    }
    return builtin_binary(n, at, op, left, right, m);
}

/* the built-in operator of E1 op E2, its operands analysed */
AnalysisResult SemanticAnalysis::builtin_binary(SyntaxRef n, TokenIndex at,
                                                PreprocessingOpOrPunc op,
                                                ExpressionMeaning &left,
                                                ExpressionMeaning &right,
                                                ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (op == PreprocessingOpOrPunc::DotStar ||
        op == PreprocessingOpOrPunc::ArrowStar)
        /* the built-in pointer-to-member operators
           (pointer-to-member-operator.cpp) */
        return member_pointer_operator(
            n, at, op == PreprocessingOpOrPunc::ArrowStar, left, right, m);
    if ((op == PreprocessingOpOrPunc::AmpersandAmpersand ||
         op == PreprocessingOpOrPunc::BarBar) &&
        (is_vector_kind(type_table[left.type.unqualified()].kind) ||
         is_vector_kind(type_table[right.type.unqualified()].kind)))
        return vector_logical(n, at, op, left, right, m);
    if (op == PreprocessingOpOrPunc::AmpersandAmpersand ||
        op == PreprocessingOpOrPunc::BarBar) {
        /* [expr.log.and]/1: "The operands are both contextually converted
           to bool.  The result is true if both operands are true and false
           otherwise. ... the second operand is not evaluated if the first
           operand is false."  [expr.log.or]/1 likewise: "the second operand
           is not evaluated if the first operand evaluates to true." */
        VTRY_SET(r, contextual_bool(n, left));
        VTRY_SET(r, contextual_bool(n, right));
        bool is_and = op == PreprocessingOpOrPunc::AmpersandAmpersand;
        m = ExpressionMeaning();
        m.type = left.type;
        m.category = ValueCategory::Prvalue;
        m.beyond_integral_constant =
            left.beyond_integral_constant || right.beyond_integral_constant;
        if (left.evaluation == Constness::Constant &&
            (left.value != 0) != is_and) {
            m.evaluation = Constness::Constant;
            m.value = left.value;
        } else {
            m.evaluation =
                combined_constness(left.evaluation, right.evaluation);
            m.value = right.value;
        }
        SemanticNode::Kind kind = SemanticNode::Kind::LogicalOr;
        if (is_and)
            kind = SemanticNode::Kind::LogicalAnd;
        m.node = expression_node(kind, m, at, left.node, right.node);
        return AnalysisResult::WellFormed;
    }
    r = operand_value(n, left);
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(n, right));
    /* [ext:gnu_vector_size] an operand that is a vector: lane by lane */
    if (r == AnalysisResult::WellFormed &&
        (is_vector_kind(type_table[left.type.unqualified()].kind) ||
         is_vector_kind(type_table[right.type.unqualified()].kind)))
        return vector_binary(n, at, op, left, right, m);
    /* [expr.arith.conv]/1, [expr.add]/1, [expr.shift]/1: unscoped
       enumeration operands are promoted; two of one scoped enumeration
       type are compared ([expr.rel]/3, [expr.eq]/7) */
    enumeration_operands(left, right,
                         op == PreprocessingOpOrPunc::Less ||
                             op == PreprocessingOpOrPunc::Greater ||
                             op == PreprocessingOpOrPunc::LessEqual ||
                             op == PreprocessingOpOrPunc::GreaterEqual ||
                             op == PreprocessingOpOrPunc::EqualEqual ||
                             op == PreprocessingOpOrPunc::ExclamationEqual ||
                             op == PreprocessingOpOrPunc::Spaceship);
    switch (op) {
    case PreprocessingOpOrPunc::Spaceship:
        r = three_way_comparison(n, left, right, m);
        return binary_built(r, at, op, left, right, m);
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
        r = comparison(n, op, left, right, m);
        return binary_built(r, at, op, left, right, m);
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
        break;
    default:
        r = arithmetic(n, op, left, right, m);
        return binary_built(r, at, op, left, right, m);
    }
    bool lp = is_pointer(left.type), rp = is_pointer(right.type);
    if (!lp && !rp) {
        r = arithmetic(n, op, left, right, m);
        return binary_built(r, at, op, left, right, m);
    }
    /* [expr.add]: pointer arithmetic */
    auto complete_object = [&](const ExpressionMeaning &x) {
        if (!is_object_pointer(x.type))
            return false;
        QualifiedType pointee = type_table[x.type.unqualified()].operand;
        QualifiedType element = pointee;
        while (type_table[element.unqualified()].kind == Type::Kind::Array)
            element = type_table[element.unqualified()].operand;
        const struct Type &last = type_table[element.unqualified()];
        /* [temp.inst]/2: a specialization is completed where its size is
           needed */
        if (last.kind == Type::Kind::ClassType)
            require_complete(last.entity);
        return size_of_type(pointee) != 0;
    };
    auto incomplete_class_pointer = [&](const ExpressionMeaning &x) {
        if (!is_object_pointer(x.type))
            return false;
        const struct Type &p =
            type_table[type_table[x.type.unqualified()].operand.unqualified()];
        return p.kind == Type::Kind::ClassType &&
               entity_table[p.entity].kind == Entity::Kind::ClassType &&
               !entity_table[p.entity].details().size;
    };
    const char *rule = "one operand shall be a pointer to a "
                       "completely-defined object type and the other shall "
                       "have integral or unscoped enumeration type";
    m = ExpressionMeaning();
    m.category = ValueCategory::Prvalue;
    m.evaluation = combined_constness(left.evaluation, right.evaluation);
    if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    if (lp && rp) {
        /* [expr.add]/2: "For subtraction, one of the following shall hold:
           both operands have arithmetic or unscoped enumeration type; or
           both operands are pointers to cv-qualified or cv-unqualified
           versions of the same completely-defined object type; or the left
           operand is a pointer to a completely-defined object type and the
           right operand has integral or unscoped enumeration type." */
        QualifiedType x = type_table[left.type.unqualified()].operand;
        QualifiedType y = type_table[right.type.unqualified()].operand;
        if (op == PreprocessingOpOrPunc::Plus)
            return ill_formed(n, rule, "expr.add");
        if (!complete_object(left) || !complete_object(right)) {
            /* [expr.add]/2: a pointer to an incomplete class (one being
               defined) is no completely-defined object type: in a
               substitution, a deduction failure ([temp.deduct]/8) */
            if (substituting && incomplete_class_pointer(left) &&
                incomplete_class_pointer(right))
                return AnalysisResult::IllFormed;
            /* (a pointer to a function or to void is no pointer to an
               object type: [impl.clang] "arithmetic on pointers to the
               function type", "to void") */
            if (type_table[x.unqualified()].kind == Type::Kind::Function ||
                type_table[y.unqualified()].kind == Type::Kind::Function ||
                fundamental_of(x) == FundamentalType::Void ||
                fundamental_of(y) == FundamentalType::Void)
                return ill_formed(n,
                                  "pointer subtraction needs two pointers to "
                                  "one completely-defined object type",
                                  "expr.add");
            return not_supported_because(
                n, "expr.add",
                "pointer subtraction of pointees that have no rules");
        }
        if (x.unqualified() != y.unqualified())
            return ill_formed(n,
                              "both operands shall be pointers to "
                              "cv-qualified or cv-unqualified versions of the "
                              "same completely-defined object type",
                              "expr.add");
        /* [expr.add]/5: std::ptrdiff_t in the target data model. */
        m.type = QualifiedType::make(
            type_table.fundamental(ptrdiff_fundamental_type()), cv_none);
        return binary_built(AnalysisResult::WellFormed, at, op, left, right, m);
    }
    ExpressionMeaning *pointer_operand = &right, *integer_operand = &left;
    if (lp) {
        pointer_operand = &left;
        integer_operand = &right;
    }
    const ExpressionMeaning &pointer = *pointer_operand;
    const ExpressionMeaning &integer = *integer_operand;
    if (!is_integral(integer.type)) {
        /* (a complete class with no conversion function has no
           conversion to an integral type: no built-in candidate takes it,
           [over.built]/14) */
        const struct Type &it = type_table[integer.type.unqualified()];
        if (it.kind == Type::Kind::ClassType &&
            entity_table[it.entity].kind == Entity::Kind::ClassType &&
            entity_table[it.entity].defined &&
            entity_table[it.entity].details().size &&
            !has_conversion_functions(it.entity))
            return ill_formed(n, rule, "expr.add");
        if (fundamental_of(integer.type) == FundamentalType::None)
            return not_supported_because(
                n, "expr.add",
                "pointer arithmetic with an offset of an unhandled type");
        return ill_formed(n, rule, "expr.add");
    }
    if (rp && op == PreprocessingOpOrPunc::Minus)
        return ill_formed(n, rule, "expr.add");
    if (!complete_object(pointer))
        /* void * and function pointers: GCC's extensions */
        return not_supported_because(
            n, "expr.add",
            "pointer arithmetic on a pointer without a complete object type");
    /* [expr.add]/4: "When an expression J that has integral type is added
       to or subtracted from an expression P of pointer type, the result has
       the type of P." */
    m.type = pointer.type;
    return binary_built(AnalysisResult::WellFormed, at, op, left, right, m);
}

/*
 * [expr.cond]/1: "The first expression is contextually converted to bool.
 * It is evaluated and if it is true, the result of the conditional
 * expression is the value of the second expression, otherwise that of the
 * third expression."
 */
/* [expr.cond]/1: a conditional whose condition analysis did not fold:
   only the operand the condition chooses is evaluated, so the other's not
   being constant does not decide (std::is_constant_evaluated() ? 4 :
   dummy, evaluated where it is manifestly constant-evaluated) */
static Constness unchosen_constness(const ExpressionMeaning &c,
                                    const ExpressionMeaning &e2,
                                    const ExpressionMeaning &e3)
{
    if (c.evaluation == Constness::NotConstant ||
        (e2.evaluation == Constness::NotConstant &&
         e3.evaluation == Constness::NotConstant))
        return Constness::NotConstant;
    return Constness::Unknown;
}

AnalysisResult SemanticAnalysis::conditional(SyntaxRef n, ExpressionMeaning &m)
{
    if (n.size() == 4)
        return gnu_conditional_omitted(n, m);
    if (n.size() != 5)
        return not_supported_because(
            n, "expr.cond", "a conditional expression of an unhandled form");
    ExpressionMeaning c, e2, e3;
    AnalysisResult r = expression(first_element(n.elements()), c);
    /* [ext:gnu_vector_size] a vector condition selects lane by lane: not
       converted to bool */
    if (r == AnalysisResult::WellFormed &&
        is_vector_kind(type_table[c.type.unqualified()].kind))
        return not_supported_because(
            n, "ext.gnu",
            "a conditional expression with a vector condition or operands "
            "of different vector types");
    VTRY_SET(r, contextual_bool(n, c));
    VTRY_SET(r, expression(first_element(n.elements(2)), e2));
    VTRY_SET(r, expression(first_element(n.elements(4)), e3));
    /* [ext:gnu_vector_size] ([impl.clang] the operands' vector rules, as
       a binary operator's, with lax vector conversions as the implicit
       conversion sequences have them, -cc1's =all; between two extended
       vectors too, which no initialization converts): vectors of
       different types of one size meet in the extended vector a GCC
       vector of the same lanes is, or else in the second operand's type,
       the other one's bits reinterpreted */
    const struct Type &second = type_table[e2.type.unqualified()];
    const struct Type &third = type_table[e3.type.unqualified()];
    if (r == AnalysisResult::WellFormed && is_vector_kind(second.kind) &&
        is_vector_kind(third.kind) &&
        e2.type.unqualified() != e3.type.unqualified() &&
        fundamental_of(second.operand) != FundamentalType::Bool &&
        fundamental_of(third.operand) != FundamentalType::Bool &&
        vector_value_bytes(e2.type) == vector_value_bytes(e3.type)) {
        bool to_third = vectors_compatible(e2.type, e3.type) &&
                        third.kind == Type::Kind::ExtVector;
        ExpressionMeaning *converted = &e3;
        QualifiedType to = QualifiedType::make(e2.type.unqualified(), cv_none);
        if (to_third) {
            converted = &e2;
            to = QualifiedType::make(e3.type.unqualified(), cv_none);
        }
        VTRY_SET(r, operand_value(n, *converted));
        vector_converted(*converted, to, ConversionKind::VectorCast);
    }
    auto operands = std::to_array<const ExpressionMeaning *>({&c, &e2, &e3});
    for (const ExpressionMeaning *x : operands)
        if (is_vector_kind(type_table[x->type.unqualified()].kind) &&
            (is_vector_kind(type_table[c.type.unqualified()].kind) ||
             e2.type.unqualified() != e3.type.unqualified()))
            return not_supported_because(
                n, "ext.gnu",
                "a conditional expression with a vector condition or operands "
                "of different vector types");
    return conditional_operands(n, c, e2, e3, m);
}

/*
 * [expr.cond]/2: "If either the second or the third operand has type void,
 * one of the following shall hold: (2.1) The second or the third operand
 * (but not both) is a throw-expression; the result is of the type and value
 * category of the other.  (2.2) Both the second and the third operands have
 * type void; the result is of type void and is a prvalue."  Called with at
 * least one void operand.
 */
AnalysisResult SemanticAnalysis::conditional_void_operand(
    SyntaxRef n, const ExpressionMeaning &c, const ExpressionMeaning &e2,
    const ExpressionMeaning &e3, ExpressionMeaning &m)
{
    bool void2 = fundamental_of(e2.type) == FundamentalType::Void;
    bool void3 = fundamental_of(e3.type) == FundamentalType::Void;
    bool throw2 = semantics[e2.node].kind == SemanticNode::Kind::ThrowException;
    bool throw3 = semantics[e3.node].kind == SemanticNode::Kind::ThrowException;
    if (throw2 == throw3 && !(void2 && void3))
        return ill_formed(n,
                          "one operand has type void, so the other is a "
                          "throw-expression or also has type void",
                          "expr.cond");
    /* the operand that is not the throw-expression (the second when both
       are, or neither is) */
    const ExpressionMeaning *kept_operand = &e2;
    if (throw2 && !throw3)
        kept_operand = &e3;
    const ExpressionMeaning &kept = *kept_operand;
    bool thrown_chosen = false;
    if (c.evaluation == Constness::Constant) {
        thrown_chosen = throw3;
        if (c.value)
            thrown_chosen = throw2;
    }
    m = ExpressionMeaning();
    m.type = kept.type;
    m.category = kept.category;
    m.bit_field_width = kept.bit_field_width;
    m.beyond_integral_constant = c.beyond_integral_constant ||
                                 e2.beyond_integral_constant ||
                                 e3.beyond_integral_constant;
    /* a throw-expression is never constant: only the other operand chosen
       by a constant condition keeps the result's constness */
    if (void2 && void3) {
        m.evaluation = Constness::NotConstant;
    } else if (c.evaluation == Constness::Constant && !thrown_chosen) {
        m.evaluation = kept.evaluation;
        m.entity = kept.entity;
        m.value = kept.value;
    } else if (thrown_chosen) {
        m.evaluation = Constness::NotConstant;
    } else {
        m.evaluation = Constness::Unknown;
    }
    const NodeOperands third = {.c = e3.node};
    m.node = expression_node(SemanticNode::Kind::Conditional, m,
                             n.first_token(), c.node, e2.node, 0, &third);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.cond]/4: "an attempt is made to form an implicit conversion sequence
 * from each of these operands to the type of the other": whether the operand
 * from converts to match to, and its conversion.  "(4.1) If E2 is an lvalue,
 * the target type is 'lvalue reference to T2', subject to the constraint that
 * in the conversion the reference must bind directly to an lvalue": a class
 * lvalue converts to a base class lvalue.  "(4.3) if E2 is a prvalue or if
 * neither of the conversion sequences above can be formed and at least one of
 * the operands has (possibly cv-qualified) class type: (4.3.1) if T1 and T2
 * are the same class type ... (4.3.2) otherwise, if T2 is a base class of T1,
 * the target type is cv1 T2 ... (4.3.3) otherwise, the target type is the
 * type that E2 would have after applying the lvalue-to-rvalue,
 * array-to-pointer, and function-to-pointer standard conversions."  "If E1
 * and E2 have class type, and the underlying class types are the same or one
 * is a base class of the other: E1 can be converted to match E2 if the class
 * of T2 is the same type as, or a base class of, the class of T1, and the
 * cv-qualification of T2 is the same cv-qualification as, or a greater
 * cv-qualification than, the cv-qualification of T1."  Applied (apply) it
 * makes the converted operand; else only whether it can.
 */
AnalysisResult SemanticAnalysis::conditional_conversion(
    SyntaxRef n, const ExpressionMeaning &from, const ExpressionMeaning &to,
    bool apply, bool &possible, ExpressionMeaning &converted)
{
    possible = false;
    /* (copies: analysis below can move the type table) */
    const struct Type source = type_table[from.type.unqualified()];
    const struct Type target = type_table[to.type.unqualified()];
    bool source_class = source.kind == Type::Kind::ClassType;
    bool target_class = target.kind == Type::Kind::ClassType;
    bool ambiguous = false;
    bool to_is_base = source_class && target_class &&
                      base_step(source.entity, target.entity, ambiguous) != 0;
    bool from_is_base = source_class && target_class &&
                        base_step(target.entity, source.entity, ambiguous) != 0;
    bool cv_included = !from.type.cv().without(to.type.cv());
    if (ambiguous)
        return not_supported_because(
            n, "class.member.lookup",
            "a conditional operand conversion to an ambiguous base class");
    /* /4.2: "If E2 is an xvalue, the target type is 'rvalue reference to
       T2', subject to the constraint that the reference must bind
       directly": an lvalue does not; a class rvalue binds to its base; a
       conversion function may yield what binds (not analysed).  Where
       none does, /4.3 */
    if (to.category == ValueCategory::Xvalue && source_class && !to_is_base &&
        has_conversion_functions(source.entity) &&
        conversion_may_yield_rvalue(source.entity, to.type))
        return not_supported_because(n, "expr.cond",
                                     "a conditional operand converted to an "
                                     "xvalue by a conversion function");
    if (to.category == ValueCategory::Lvalue && source_class && !to_is_base &&
        converts_to_lvalue_reference(source.entity))
        /* /4.1 through a conversion function returning an lvalue reference */
        return not_supported_because(n, "over.match.ref",
                                     "a conditional operand bound to a "
                                     "reference by a conversion function");
    bool binds_lvalue = to.category == ValueCategory::Lvalue &&
                        from.category == ValueCategory::Lvalue;
    bool binds_xvalue = to.category == ValueCategory::Xvalue &&
                        from.category != ValueCategory::Lvalue;
    if (to_is_base && cv_included && (binds_lvalue || binds_xvalue)) {
        possible = true;
        if (!apply)
            return AnalysisResult::WellFormed;
        converted = from;
        VTRY(r, to_base(n.first_token(), target.entity, converted, true, true));
        converted.type =
            QualifiedType::make(converted.type.unqualified(), to.type.cv());
        return AnalysisResult::WellFormed;
    }
    QualifiedType wanted = to.type;
    if (to_is_base || from_is_base) {
        /* related classes: only the derived class converts, to its base
           class, with at least its cv-qualification */
        if (!to_is_base || !cv_included)
            return AnalysisResult::WellFormed;
    } else if (!target_class) {
        /* [impl.clang] clang forms no conversion sequence to an array or
           function type: it does not apply /4.3.3's array-to-pointer and
           function-to-pointer conversions to the target (conditional-expr.cpp:
           String and "" convert only one way) */
        if (target.kind == Type::Kind::Array ||
            target.kind == Type::Kind::Function)
            return AnalysisResult::WellFormed;
        ExpressionMeaning decayed = to;
        VTRY(r, operand_value(n, decayed));
        wanted = decayed.type;
    }
    /* what no constructor or conversion function of a class can do */
    if (!to_is_base && target_class &&
        !entity_table[target.entity].details().first_constructor &&
        !entity_table[target.entity].details().constructor_templates &&
        !(source_class && has_conversion_functions(source.entity)))
        return AnalysisResult::WellFormed;
    if (!to_is_base && source_class && !target_class &&
        !has_conversion_functions(source.entity))
        return AnalysisResult::WellFormed;
    ExpressionMeaning operand = from;
    InitializedValue made;
    if (!apply) {
        bool ok = false;
        VTRY(r,
             try_initialization(n, operand, wanted, InitForm::Copy, made, ok));
        possible = ok;
        return AnalysisResult::WellFormed;
    }
    VTRY(r, initialize_with(n, operand, wanted, InitForm::Copy).into(made));
    possible = true;
    converted = operand;
    converted.node = made.node;
    converted.category = ValueCategory::Prvalue;
    if (target_class) {
        converted.type = wanted;
        converted.evaluation = Constness::NotConstant;
        converted.value = 0;
        converted.entity = 0;
        converted.zero_literal = false;
        converted.bit_field_width = 0;
    }
    return AnalysisResult::WellFormed;
}

/* the arithmetic type an operand of [expr.cond]/6 takes in the built-in
   candidate: its own when arithmetic or an unscoped enumeration; for a
   class, the one arithmetic type its implicit conversion functions yield
   (false when none, several, or a conversion template) */
bool SemanticAnalysis::arithmetic_conversion_of(const ExpressionMeaning &e,
                                                QualifiedType &to)
{
    const struct Type &t = type_table[e.type.unqualified()];
    if (t.kind != Type::Kind::ClassType) {
        to = e.type;
        return arithmetic_or_enumeration(e.type);
    }
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(t.entity, functions, templates) ||
        !templates.empty())
        return false;
    QualifiedType found;
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_)
            continue;
        ExpressionMeaning result = conversion_function_result(f);
        if (!is_arithmetic(result.type))
            continue;
        QualifiedType plain =
            QualifiedType::make(result.type.unqualified(), cv_none);
        if (found.unqualified() && found.unqualified() != plain.unqualified())
            return false;
        found = plain;
    }
    to = found;
    return static_cast<bool>(found.unqualified());
}

/*
 * [expr.cond]/4 for operands of different types, one a class: "If exactly one
 * conversion sequence can be formed, that conversion is applied to the chosen
 * operand and the converted operand is used in place of the original operand
 * for the remainder of this subclause.  Otherwise, if both sequences can be
 * formed, or one can be formed but it is the ambiguous conversion sequence,
 * the program is ill-formed."  If neither can, /6's built-in candidates
 * ([over.match.oper]) are for operands with conversion functions only.
 */
AnalysisResult
SemanticAnalysis::conditional_class_operands(SyntaxRef n, ExpressionMeaning &e2,
                                             ExpressionMeaning &e3)
{
    bool second = false, third = false;
    ExpressionMeaning converted2, converted3;
    VTRY(r, conditional_conversion(n, e2, e3, false, second, converted2));
    VTRY_SET(r, conditional_conversion(n, e3, e2, false, third, converted3));
    if (second && third)
        return ill_formed(n, "each operand converts to the type of the other",
                          "expr.cond");
    if (!second && !third) {
        bool conversions = false;
        const struct Type t2 = type_table[e2.type.unqualified()];
        const struct Type t3 = type_table[e3.type.unqualified()];
        if (t2.kind == Type::Kind::ClassType)
            conversions = has_conversion_functions(t2.entity);
        if (t3.kind == Type::Kind::ClassType)
            conversions = conversions || has_conversion_functions(t3.entity);
        /* [expr.cond]/5, [over.match.oper]/3.3: the built-in candidate
           T operator?:(bool, T, T) for a pointer type T, where one operand
           is a class converting to T by a conversion function and the other
           is a pointer (or an array, which decays) of type T: that
           candidate is the one viable (a flag's operator const char *() and
           "gc") */
        bool class_second = t2.kind == Type::Kind::ClassType &&
                            t3.kind != Type::Kind::ClassType;
        bool class_third = t3.kind == Type::Kind::ClassType &&
                           t2.kind != Type::Kind::ClassType;
        if (conversions && (class_second || class_third)) {
            QualifiedType other_type = e3.type;
            if (class_third)
                other_type = e2.type;
            const struct Type pt = type_table[other_type.unqualified()];
            QualifiedType to;
            if (pt.kind == Type::Kind::Pointer)
                to = QualifiedType::make(other_type.unqualified(), cv_none);
            else if (pt.kind == Type::Kind::Array)
                to = QualifiedType::make(type_table.pointer_to(pt.operand),
                                         cv_none);
            if (to.unqualified()) {
                bool converted_class = false;
                ExpressionMeaning candidate = e2;
                if (class_third)
                    candidate = e3;
                VTRY(cf, conversion_function_call(n, candidate, to, false)
                             .into(converted_class));
                if (converted_class) {
                    if (class_third)
                        e3 = candidate;
                    else
                        e2 = candidate;
                    return AnalysisResult::WellFormed;
                }
            }
        }
        /* [expr.cond]/6, [over.built]/27: the candidates
           LR operator?:(bool, L, R) for promoted arithmetic types L and R;
           a class operand whose one implicit conversion function (no
           template) yields an arithmetic type converts to it, the other
           operand is arithmetic or converts the same way, and /7.3's usual
           arithmetic conversions follow (LLVM's ELF.h: two
           packed_endian_specific_integral of different widths) */
        if (conversions) {
            QualifiedType to2, to3;
            bool one2 = arithmetic_conversion_of(e2, to2);
            bool one3 = arithmetic_conversion_of(e3, to3);
            if (one2 && one3) {
                bool converted = true;
                if (t2.kind == Type::Kind::ClassType) {
                    VTRY_VALUE(made_e2,
                               conversion_function_call(n, e2, to2, false));
                    converted = made_e2;
                }
                if (converted && t3.kind == Type::Kind::ClassType) {
                    VTRY_VALUE(made_e3,
                               conversion_function_call(n, e3, to3, false));
                    converted = made_e3;
                }
                if (converted) {
                    /* the built-in candidates take promoted types: two
                       bool conversions give an int */
                    if (is_arithmetic(e2.type) && is_arithmetic(e3.type))
                        usual_arithmetic_conversions(e2, e3);
                    return AnalysisResult::WellFormed;
                }
            }
        }
        if (conversions)
            return not_supported_because(
                n, "over.match.oper",
                "conditional operands of class type needing built-in operator "
                "candidates");
        return ill_formed(n,
                          "the operands cannot be converted to a common type",
                          "expr.cond");
    }
    if (second) {
        VTRY_SET(r,
                 conditional_conversion(n, e2, e3, true, second, converted2));
        e2 = converted2;
        return AnalysisResult::WellFormed;
    }
    VTRY_SET(r, conditional_conversion(n, e3, e2, true, third, converted3));
    e3 = converted3;
    return AnalysisResult::WellFormed;
}

/* a glvalue m as a glvalue of the type target, which is
   reference-compatible with its type ([dcl.init.ref]/4): the object
   designated through its address converted ([conv.qual]) */
AnalysisResult SemanticAnalysis::glvalue_as(SyntaxRef n, ExpressionMeaning &m,
                                            QualifiedType target)
{
    TokenIndex t = n.first_token();
    ExpressionMeaning address;
    address.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    address.category = ValueCategory::Prvalue;
    address.evaluation = Constness::Unknown;
    if (m.evaluation == Constness::NotConstant)
        address.evaluation = Constness::NotConstant;
    address.node =
        expression_node(SemanticNode::Kind::Address, address, t, m.node);
    VTRY(r, pointer_conversion(
                n, QualifiedType::make(type_table.pointer_to(target), cv_none),
                address, CastKind::Static));
    ValueCategory category = m.category;
    m = ExpressionMeaning();
    m.type = target;
    m.category = category;
    m.evaluation = address.evaluation;
    m.node =
        expression_node(SemanticNode::Kind::Indirection, m, t, address.node);
    return AnalysisResult::WellFormed;
}

/* [expr.cond]/2-7: the conditional expression of condition c (converted
   to bool) and operands e2 and e3, analysed */
AnalysisResult SemanticAnalysis::conditional_operands(
    SyntaxRef n, const ExpressionMeaning &c, ExpressionMeaning e2,
    ExpressionMeaning e3, ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (fundamental_of(e2.type) == FundamentalType::Void ||
        fundamental_of(e3.type) == FundamentalType::Void)
        return conditional_void_operand(n, c, e2, e3, m);
    if (e2.type.unqualified() != e3.type.unqualified() &&
        (is_class_type(e2.type) || is_class_type(e3.type))) {
        /* [expr.cond]/4: the conversions look at the class's members:
           a class only named is completed ([temp.inst]/2) */
        require_complete(e2.type);
        require_complete(e3.type);
        VTRY_SET(r, conditional_class_operands(n, e2, e3));
    }
    /* [expr.cond]/4.1: glvalues of the same value category, pointers of
       different types: one converts to "reference to" the other's type
       if it binds directly, so when its type is reference-compatible
       with the other's ([dcl.init.ref]/4, CWG2352: int ** to
       const int *const *const); then both have that type */
    if (e2.category != ValueCategory::Prvalue && e2.category == e3.category &&
        is_pointer(e2.type) && is_pointer(e3.type) &&
        e2.type.unqualified() != e3.type.unqualified() && !e2.bit_field_width &&
        !e3.bit_field_width) {
        bool into3 = reference_compatible(e3.type, e2.type);
        bool into2 = reference_compatible(e2.type, e3.type);
        if (into3 != into2) {
            ExpressionMeaning *from = &e3;
            QualifiedType target = e2.type;
            if (into3) {
                from = &e2;
                target = e3.type;
            }
            VTRY_SET(r, glvalue_as(n, *from, target));
        }
    }
    bool chosen_known = c.evaluation == Constness::Constant;
    ExpressionMeaning *chosen_operand = &e3;
    if (c.value)
        chosen_operand = &e2;
    const ExpressionMeaning &chosen = *chosen_operand;
    /* [expr.cond]/4: glvalues of the same value category and the same type
       except for cv-qualification: each converts to "lvalue reference to"
       the other's type if it binds directly, which needs the target's
       cv-qualifiers to include the source's */
    if (e2.category != ValueCategory::Prvalue && e2.category == e3.category &&
        e2.type.unqualified() == e3.type.unqualified()) {
        Qualifiers cv2 = e2.type.cv(), cv3 = e3.type.cv();
        /* a bit-field converted to the other's more cv-qualified type does
           not bind directly ([dcl.init.ref]/5.2's temporary) */
        bool bit_field_converted =
            (cv2 != cv3 && !cv2.without(cv3) && e2.bit_field_width) ||
            (cv2 != cv3 && !cv3.without(cv2) && e3.bit_field_width);
        if (!bit_field_converted && (!cv2.without(cv3) || !cv3.without(cv2))) {
            /* [expr.cond]/5: "If the second and third operands are
               glvalues of the same value category and have the same type,
               the result is of that type and value category" */
            m = ExpressionMeaning();
            m.type = QualifiedType::make(e2.type.unqualified(), cv2 | cv3);
            m.category = e2.category;
            m.beyond_integral_constant = c.beyond_integral_constant ||
                                         e2.beyond_integral_constant ||
                                         e3.beyond_integral_constant;
            if (chosen_known) {
                m.evaluation = chosen.evaluation;
                m.entity = chosen.entity;
            } else {
                m.evaluation = unchosen_constness(c, e2, e3);
            }
            const NodeOperands third = {.c = e3.node};
            m.node =
                expression_node(SemanticNode::Kind::Conditional, m,
                                n.first_token(), c.node, e2.node, 0, &third);
            return AnalysisResult::WellFormed;
        }
    }
    /* [impl.clang] two function lvalues whose types differ only in
       noexcept: clang's result is an lvalue of the type without it, where
       [expr.cond]/7 would make a prvalue pointer that no function
       reference binds (clang calls that a defect) */
    if (e2.category == ValueCategory::Lvalue &&
        e3.category == ValueCategory::Lvalue &&
        noexcept_function_pair(e2.type, e3.type)) {
        QualifiedType plain = e2.type;
        if (type_table[e2.type.unqualified()].non_throwing)
            plain = e3.type;
        m = ExpressionMeaning();
        m.type = plain;
        m.category = ValueCategory::Lvalue;
        m.beyond_integral_constant = c.beyond_integral_constant ||
                                     e2.beyond_integral_constant ||
                                     e3.beyond_integral_constant;
        if (chosen_known) {
            m.evaluation = chosen.evaluation;
            m.entity = chosen.entity;
        } else {
            m.evaluation = unchosen_constness(c, e2, e3);
        }
        const NodeOperands third = {.c = e3.node};
        m.node = expression_node(SemanticNode::Kind::Conditional, m,
                                 n.first_token(), c.node, e2.node, 0, &third);
        return AnalysisResult::WellFormed;
    }
    if (is_class_type(e2.type) &&
        e2.type.unqualified() == e3.type.unqualified()) {
        /* [expr.cond]/6: "the result is a prvalue", whose object is
           initialized from the selected operand: a glvalue operand is
           copied (a move from an xvalue) */
        Qualifiers cv2 = e2.type.cv(), cv3 = e3.type.cv();
        if (cv2.without(cv3) && cv3.without(cv2))
            return ill_formed(n,
                              "the class operands' cv-qualifications are not "
                              "ordered",
                              "expr.cond");
        QualifiedType common =
            QualifiedType::make(e2.type.unqualified(), cv2 | cv3);
        std::array<ExpressionMeaning *, 2> operands = {&e2, &e3};
        for (ExpressionMeaning *operand : operands) {
            if (operand->category == ValueCategory::Prvalue)
                continue;
            VTRY_VALUE(copy,
                       initialize_with(n, *operand, common, InitForm::Copy));
            operand->node = copy.node;
            operand->type = common;
            operand->category = ValueCategory::Prvalue;
            operand->evaluation = Constness::NotConstant;
            operand->value = 0;
            operand->entity = 0;
            operand->bit_field_width = 0;
        }
    }
    /* [expr.cond]/6: "Otherwise, the result is a prvalue."  /7:
       "Lvalue-to-rvalue, array-to-pointer, and function-to-pointer standard
       conversions are performed on the second and third operands." */
    /* (an array operand becomes a prvalue pointer: no lvalue result) */
    r = operand_value(n, e2);
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(n, e3));
    bool zero2 = e2.zero_literal, zero3 = e3.zero_literal;
    /* [expr.cond]/7.3: "The second and third operands have arithmetic or
       enumeration type; the usual arithmetic conversions are performed" */
    if (e2.type.unqualified() != e3.type.unqualified())
        enumeration_operands(e2, e3, false);
    if (e2.type.unqualified() == e3.type.unqualified()) {
        /* "The second and third operands have the same type; the result is
           of that type" */
    } else if (is_arithmetic(e2.type) && is_arithmetic(e3.type)) {
        /* "the usual arithmetic conversions are performed to bring them to
           a common type" */
        usual_arithmetic_conversions(e2, e3);
    } else if (is_pointer(e2.type) || is_pointer(e3.type) ||
               is_member_pointer(e2.type) || is_member_pointer(e3.type) ||
               fundamental_of(e2.type) == FundamentalType::StdNullptrT ||
               fundamental_of(e3.type) == FundamentalType::StdNullptrT) {
        /* "pointer conversions, function pointer conversions, and
           qualification conversions are performed to bring them to their
           composite pointer type"; "Both the second and third operands have
           type std::nullptr_t or one has that type and the other is a null
           pointer constant." */
        auto pointer_like = [&](const ExpressionMeaning &x, bool zero) {
            return is_pointer(x.type) || is_member_pointer(x.type) || zero ||
                   fundamental_of(x.type) == FundamentalType::StdNullptrT;
        };
        if (!pointer_like(e2, zero2) || !pointer_like(e3, zero3)) {
            if (is_arithmetic(e2.type) || is_arithmetic(e3.type))
                return ill_formed(n,
                                  "a pointer and an operand that is not a "
                                  "null pointer constant have no composite "
                                  "pointer type",
                                  "expr.type");
            return not_supported_because(n, "expr.cond",
                                         "a conditional of a pointer and an "
                                         "operand that is not pointer-like");
        }
        VTRY_SET(r, composite_pointer_type(n, e2, e3));
    } else {
        if (fundamental_of(e2.type) == FundamentalType::None ||
            fundamental_of(e3.type) == FundamentalType::None)
            return not_supported_because(
                n, "expr.cond", "conditional operands of unhandled types");
        return ill_formed(n,
                          "after the conversions, the operands have the same "
                          "type, arithmetic types, pointer types or "
                          "std::nullptr_t",
                          "expr.cond");
    }
    m = ExpressionMeaning();
    m.type = e2.type;
    if (is_class_type(e2.type))
        /* [expr.cond]/4.3: the operand of the less cv-qualified class type
           is converted to the other's type */
        m.type = QualifiedType::make(e2.type.unqualified(),
                                     e2.type.cv() | e3.type.cv());
    m.category = ValueCategory::Prvalue;
    m.beyond_integral_constant = c.beyond_integral_constant ||
                                 e2.beyond_integral_constant ||
                                 e3.beyond_integral_constant;
    if (chosen_known) {
        m.evaluation = chosen.evaluation;
        m.value = chosen.value;
    } else {
        m.evaluation = unchosen_constness(c, e2, e3);
    }
    /* clang folds the arm a __builtin_constant_p condition chooses (the
       evaluator's conditional): not decided here */
    if (m.evaluation == Constness::NotConstant && constant_p_call(c.node))
        m.evaluation = Constness::Unknown;
    const NodeOperands third = {.c = e3.node};
    m.node = expression_node(SemanticNode::Kind::Conditional, m,
                             n.first_token(), c.node, e2.node, 0, &third);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.comma]/1: "A pair of expressions separated by a comma is evaluated
 * left-to-right; the left expression is a discarded-value expression. ...
 * The type and value of the result are the type and value of the right
 * operand; the result is of the same value category as its right operand".
 */
AnalysisResult SemanticAnalysis::comma(SyntaxRef n, ExpressionMeaning &m)
{
    Constness so_far = Constness::Constant;
    bool any = false;
    OwnedArray<SyntaxElement> operand;
    listed_elements(n, operand);
    for (uint32_t i = 0; i < n.size(); i++) {
        if (operand[i].is(PreprocessingOpOrPunc::Comma))
            continue;
        ExpressionMeaning e;
        VTRY(r, expression(operand[i], e));
        if (any) {
            /* [over.match.oper]/2: an operand of class or enumeration type;
               the left operand is the comma expression before ((a, b), c) */
            SyntaxElement left = {};
            if (i == 2)
                left = first_element(n.elements());
            bool handled = false;
            ExpressionMeaning result;
            VTRY_SET(r, binary_operator_function(n, operand[i - 1].token(),
                                                 PreprocessingOpOrPunc::Comma,
                                                 left, m, operand[i], e,
                                                 handled, result));
            if (handled) {
                so_far = combined_constness(so_far, m.evaluation);
                m = result;
                continue;
            }
        }
        SemanticIndex previous = m.node;
        if (any) {
            /* a discarded class prvalue is not "constant" as a value
               (class_prvalue), though it may be evaluated in a constant
               expression: the evaluator's */
            Constness left = m.evaluation;
            if (m.category == ValueCategory::Prvalue && m.node &&
                type_table[m.type.unqualified()].kind ==
                    Type::Kind::ClassType &&
                left == Constness::NotConstant)
                left = Constness::Unknown;
            so_far = combined_constness(so_far, left);
        }
        m = e;
        /* the left operand is evaluated first ([expr.comma]/1) */
        if (any)
            m.node = expression_node(SemanticNode::Kind::Comma, e,
                                     first_token(operand[i]), previous, e.node);
        any = true;
    }
    if (!any)
        return not_supported_because(n, "expr.comma",
                                     "a comma expression with no operands");
    /* the left operands are evaluated: one that is no constant expression
       makes the whole none */
    if (so_far != Constness::Constant) {
        if (so_far == Constness::NotConstant ||
            m.evaluation != Constness::NotConstant)
            m.evaluation = so_far;
        m.entity = 0;
    }
    m.beyond_integral_constant = true;
    m.zero_literal = false;
    m.string_literal = 0;
    if (m.node && n.size() > 1)
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.evaluation = m.evaluation;
        });
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
