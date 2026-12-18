/*
 * builtin-candidates.cpp: [over.built] Built-in operators.
 *
 * [over.built]/1: "The candidate operator functions that represent the
 * built-in operators defined in [expr.compound] are specified in this
 * subclause.  These candidate functions participate in the operator overload
 * resolution process as described in [over.match.oper] and are used for no
 * other purpose."
 *
 * A candidate is an OverloadCandidate without a function: only its parameter
 * types matter.  The subclause lists them for every type; those formed here
 * are the ones that can be the best.  The types come from the operands and
 * from what a class operand's conversion functions yield ([impl.clang] not
 * from its conversion function templates).  Of the candidates with a pair of
 * promoted arithmetic types (/12-/18), whose operands convert independently,
 * only those with the type each operand is promoted to are formed: every
 * other one converts the operand worse, where one conversion function makes
 * it.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* the operators of [expr.rel], [expr.eq] and [expr.spaceship] */
bool is_comparison(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
        return true;
    default:
        return false;
    }
}

/* what one operand gives the built-in candidates, each type once */
struct SemanticAnalysis::BuiltinOperand {
    /* the promoted arithmetic types it converts to best, and
       ([ext:gnu_vector_size]) vectors */
    OwnedArray<QualifiedType> arithmetic;
    OwnedArray<QualifiedType> pointers, member_pointers, enumerations;
    /* references to the arithmetic and pointer objects it designates */
    OwnedArray<QualifiedType> objects;
    bool null_pointer = false;
    /* every promoted arithmetic type may be as good a match: from an implicit
       conversion function template, or from several conversion functions,
       whose conversions do not compare ([over.best.ics]/10) */
    bool any_arithmetic = false;
};

namespace
{

void add_once(OwnedArray<QualifiedType> &types, QualifiedType t)
{
    for (QualifiedType have : types)
        if (have == t)
            return;
    types.append(t);
}

/* both operands' types */
OwnedArray<QualifiedType> of_both(const OwnedArray<QualifiedType> &left,
                                  const OwnedArray<QualifiedType> &right)
{
    OwnedArray<QualifiedType> both;
    for (QualifiedType t : left)
        add_once(both, t);
    for (QualifiedType t : right)
        add_once(both, t);
    return both;
}

/* /12-/18's promoted arithmetic types */
constexpr auto promoted_types = std::to_array<FundamentalType>({
    FundamentalType::Int,
    FundamentalType::LongInt,
    FundamentalType::LongLongInt,
    FundamentalType::UnsignedInt,
    FundamentalType::UnsignedLongInt,
    FundamentalType::UnsignedLongLongInt,
    FundamentalType::Float,
    FundamentalType::Double,
    FundamentalType::LongDouble,
});

QualifiedType fundamental(Types &types, FundamentalType t)
{
    return QualifiedType::make(types.fundamental(t), cv_none);
}

} // namespace

/* the types of value, an operand or what a conversion function yields */
void SemanticAnalysis::add_builtin_types(const ExpressionMeaning &value,
                                         BuiltinOperand &types)
{
    const struct Type t = type_table[value.type.unqualified()];
    const QualifiedType plain =
        QualifiedType::make(value.type.unqualified(), cv_none);
    const bool arithmetic = is_arithmetic(value.type);
    const bool object = arithmetic || t.kind == Type::Kind::Pointer ||
                        t.kind == Type::Kind::BitInt || is_vector_kind(t.kind);
    if (arithmetic) {
        add_once(types.arithmetic,
                 fundamental(type_table, integral_promotion(value)));
    } else if (t.kind == Type::Kind::Pointer) {
        add_once(types.pointers, plain);
    } else if (t.kind == Type::Kind::Array || t.kind == Type::Kind::Function) {
        QualifiedType pointee = plain;
        if (t.kind == Type::Kind::Array)
            pointee = t.operand;
        add_once(types.pointers,
                 QualifiedType::make(type_table.pointer_to(pointee), cv_none));
    } else if (t.kind == Type::Kind::PointerToMember) {
        add_once(types.member_pointers, plain);
    } else if (auto enumeration = enumeration_of(value.type)) {
        add_once(types.enumerations, plain);
        const FundamentalType promoted =
            enumeration->properties(*this).promoted;
        if (!enumeration->scoped(*this) && promoted != FundamentalType::None)
            add_once(types.arithmetic, fundamental(type_table, promoted));
    } else if (fundamental_of(value.type) == FundamentalType::StdNullptrT) {
        types.null_pointer = true;
    } else if (object) {
        add_once(types.arithmetic, plain);
    }
    if (object && value.category == ValueCategory::Lvalue)
        add_once(types.objects,
                 QualifiedType::make(type_table.lvalue_reference_to(value.type),
                                     cv_none));
}

AnalysisResult SemanticAnalysis::builtin_operand(SyntaxRef n,
                                                 const ExpressionMeaning &m,
                                                 BuiltinOperand &types)
{
    const struct Type t = type_table[m.type.unqualified()];
    if (t.kind != Type::Kind::ClassType) {
        if (t.kind != Type::Kind::None)
            add_builtin_types(m, types);
        return AnalysisResult::WellFormed;
    }
    OwnedArray<sema::Function> functions;
    OwnedArray<EntityIndex> templates;
    if (!visible_conversion_functions(class_of(t.entity), functions, templates))
        return not_supported_because(n, "over.built",
                                     "a built-in operator on a class whose "
                                     "conversion functions are unknown");
    size_t arithmetic = 0;
    for (sema::Function f : functions) {
        if (entity_table[f].explicit_)
            continue;
        const ExpressionMeaning yields =
            conversion_function_result(function_of(f));
        add_builtin_types(yields, types);
        arithmetic += arithmetic_or_enumeration(yields.type);
    }
    types.any_arithmetic = arithmetic > 1;
    for (EntityIndex held : templates)
        types.any_arithmetic = types.any_arithmetic ||
                               implicit_conversion_template(declared_of(held));
    return AnalysisResult::WellFormed;
}

/* a candidate with the parameter types first and second (none: a unary one) */
void SemanticAnalysis::add_builtin_candidate(
    QualifiedType first, QualifiedType second,
    OwnedArray<OverloadCandidate> &candidates,
    OverloadCandidate::Builtin builtin)
{
    const auto parameters = std::to_array<QualifiedType>({first, second});
    size_t count = 1;
    if (second.unqualified())
        count = 2;
    OverloadCandidate c;
    c.type = QualifiedType::make(
        type_table.function(fundamental(type_table, FundamentalType::Void),
                            {parameters.data(), count}, false),
        cv_none);
    c.builtin = builtin;
    candidates.append(c);
}

/* /3-/10: the candidates of a prefix or postfix operator */
void SemanticAnalysis::unary_builtin_candidates(
    PreprocessingOpOrPunc op, bool postfix, const BuiltinOperand &operand,
    OwnedArray<OverloadCandidate> &candidates)
{
    if (op == PreprocessingOpOrPunc::Exclamation)
        add_builtin_candidate(fundamental(type_table, FundamentalType::Bool),
                              {}, candidates,
                              OverloadCandidate::Builtin::ContextualBool);
    if (op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus) {
        QualifiedType zero;
        if (postfix)
            zero = fundamental(type_table, FundamentalType::Int);
        for (QualifiedType t : operand.objects)
            add_builtin_candidate(t, zero, candidates);
    }
    const bool star = op == PreprocessingOpOrPunc::Star;
    const bool tilde = op == PreprocessingOpOrPunc::Tilde;
    if (star || op == PreprocessingOpOrPunc::Plus)
        for (QualifiedType t : operand.pointers)
            if (!star || fundamental_of(type_table[t.unqualified()].operand) !=
                             FundamentalType::Void)
                add_builtin_candidate(t, {}, candidates);
    if (tilde || op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus)
        for (QualifiedType t : operand.arithmetic)
            if (!tilde || !is_floating(t))
                add_builtin_candidate(t, {}, candidates);
}

/* the operands' pointer types, each also with the more qualified pointees that
   the qualifiers in use allow: two pointers convert to the type that has the
   qualifiers of both */
OwnedArray<QualifiedType>
SemanticAnalysis::builtin_pointer_types(const BuiltinOperand &left,
                                        const BuiltinOperand &right)
{
    OwnedArray<QualifiedType> types = of_both(left.pointers, right.pointers);
    Qualifiers seen = cv_none;
    for (QualifiedType t : types)
        seen = seen | type_table[t.unqualified()].operand.cv();
    const auto added = std::to_array<Qualifiers>({cv_const, cv_volatile, seen});
    const size_t written = types.size();
    for (size_t i = 0; i < written; i++) {
        const QualifiedType pointee =
            type_table[types[i].unqualified()].operand;
        for (Qualifiers more : added)
            if (!more.without(seen))
                add_once(types,
                         QualifiedType::make(
                             type_table.pointer_to(QualifiedType::make(
                                 pointee.unqualified(), pointee.cv() | more)),
                             cv_none));
    }
    return types;
}

/* /15, /16, /28: the candidates with two parameters of one type T */
void SemanticAnalysis::same_type_builtin_candidates(
    PreprocessingOpOrPunc op, const BuiltinOperand &left,
    const BuiltinOperand &right, OwnedArray<OverloadCandidate> &candidates)
{
    OwnedArray<QualifiedType> types = builtin_pointer_types(left, right);
    const bool equality = op == PreprocessingOpOrPunc::EqualEqual ||
                          op == PreprocessingOpOrPunc::ExclamationEqual;
    if (equality || op == PreprocessingOpOrPunc::Question)
        for (QualifiedType t :
             of_both(left.member_pointers, right.member_pointers))
            types.append(t);
    if (equality && (left.null_pointer || right.null_pointer))
        types.append(fundamental(type_table, FundamentalType::StdNullptrT));
    for (QualifiedType t : of_both(left.enumerations, right.enumerations)) {
        if (op == PreprocessingOpOrPunc::Question && !scoped_enumeration(t))
            continue;
        /* [over.match.oper]/3.3.4: none with "the same parameter-type-list
           as any non-member candidate that is not a function template
           specialization" */
        bool declared = false;
        for (const OverloadCandidate &c : candidates) {
            const CheckedSpan<const QualifiedType> p =
                type_table.parameters(c.type.unqualified());
            if (!c.member && !c.template_index && p.size() == 2 &&
                p[0].unqualified() == t.unqualified() &&
                p[1].unqualified() == t.unqualified())
                declared = true;
        }
        if (!declared)
            types.append(t);
    }
    for (QualifiedType t : types)
        add_builtin_candidate(t, t, candidates);
}

/* [over.built]/11-/18, /23, /27-/28, /18-/22: the candidates of a binary
   operator and of the second and third operands of ?: */
void SemanticAnalysis::binary_builtin_candidates(
    PreprocessingOpOrPunc op, const BuiltinOperand &left,
    const BuiltinOperand &right, OwnedArray<OverloadCandidate> &candidates)
{
    PreprocessingOpOrPunc applied = compound_assignment_operator(op);
    const bool assignment = applied != PreprocessingOpOrPunc::Count;
    if (!assignment)
        applied = op;
    /* the left parameter: a reference to an object it designates (/18-/22),
       or a type it converts to */
    const OwnedArray<QualifiedType> *left_arithmetic = &left.arithmetic;
    const OwnedArray<QualifiedType> *left_pointers = &left.pointers;
    if (assignment)
        left_arithmetic = left_pointers = &left.objects;
    bool integral = false, arithmetic = true;
    switch (applied) {
    case PreprocessingOpOrPunc::AmpersandAmpersand:
    case PreprocessingOpOrPunc::BarBar: {
        const QualifiedType t = fundamental(type_table, FundamentalType::Bool);
        add_builtin_candidate(t, t, candidates,
                              OverloadCandidate::Builtin::ContextualBool);
        return;
    }
    case PreprocessingOpOrPunc::Percent:
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Caret:
    case PreprocessingOpOrPunc::Bar:
        integral = true;
        break;
    case PreprocessingOpOrPunc::LeftBracket:
    case PreprocessingOpOrPunc::ArrowStar:
        arithmetic = false;
        break;
    default:
        break;
    }
    if (arithmetic)
        for (QualifiedType l : *left_arithmetic)
            for (QualifiedType r : right.arithmetic) {
                const QualifiedType to = referenced_type(l);
                /* ([impl.clang] a vector with a vector only) */
                const bool mixed =
                    is_vector_kind(type_table[to.unqualified()].kind) !=
                    is_vector_kind(type_table[r.unqualified()].kind);
                if (!mixed && !is_pointer(to) &&
                    (!integral || (!is_floating(to) && !is_floating(r))))
                    add_builtin_candidate(l, r, candidates);
            }
    const QualifiedType difference =
        fundamental(type_table, ptrdiff_fundamental_type());
    /* /13, /19: a pointer to an object and an integer */
    if (applied == PreprocessingOpOrPunc::Plus ||
        applied == PreprocessingOpOrPunc::Minus ||
        applied == PreprocessingOpOrPunc::LeftBracket) {
        for (QualifiedType p : *left_pointers)
            if (is_object_pointer(referenced_type(p)))
                add_builtin_candidate(p, difference, candidates);
        if (!assignment && op != PreprocessingOpOrPunc::Minus)
            for (QualifiedType p : right.pointers)
                if (is_object_pointer(p))
                    add_builtin_candidate(difference, p, candidates);
    }
    /* /14 */
    if (op == PreprocessingOpOrPunc::Minus)
        for (QualifiedType p : builtin_pointer_types(left, right))
            if (is_object_pointer(p))
                add_builtin_candidate(p, p, candidates);
    if (is_comparison(op) || op == PreprocessingOpOrPunc::Question)
        same_type_builtin_candidates(op, left, right, candidates);
    /* /11: C1 * and T C2::*, where C1 is C2 or derives from it */
    if (op == PreprocessingOpOrPunc::ArrowStar)
        for (QualifiedType p : left.pointers)
            for (QualifiedType member : right.member_pointers) {
                const struct Type pointee =
                    type_table[type_table[p.unqualified()]
                                   .operand.unqualified()];
                const EntityIndex of = type_table[member.unqualified()].entity;
                bool ambiguous = false;
                if (pointee.kind == Type::Kind::ClassType &&
                    (pointee.entity == of ||
                     base_step(class_or_none(pointee.entity), class_of(of),
                               ambiguous)))
                    add_builtin_candidate(p, member, candidates);
            }
}

/* [over.match.oper]/3.3: the built-in candidates of op for the operands,
   after the operator functions already among the candidates */
AnalysisResult SemanticAnalysis::builtin_candidates(
    SyntaxRef n, PreprocessingOpOrPunc op, bool postfix,
    const OwnedArray<ExpressionMeaning> &operands,
    OwnedArray<OverloadCandidate> &candidates)
{
    BuiltinOperand left, right;
    VTRY(r, builtin_operand(n, operands[0], left));
    if (operands.size() == 2)
        VTRY_SET(r, builtin_operand(n, operands[1], right));
    if (!left.arithmetic.empty() || !right.arithmetic.empty())
        for (BuiltinOperand *one : {&left, &right})
            if (one->any_arithmetic)
                for (FundamentalType f : promoted_types)
                    add_once(one->arithmetic, fundamental(type_table, f));
    if (operands.size() == 1)
        unary_builtin_candidates(op, postfix, left, candidates);
    else
        binary_builtin_candidates(op, left, right, candidates);
    return AnalysisResult::WellFormed;
}

/*
 * [over.call.object]/2: for each non-explicit conversion function of the
 * object's class to a pointer or reference to function of (P1, ..., Pn)
 * returning R "a surrogate call function with the unique name call-function
 * and having the form R call-function ( conversion-type-id F, P1 a1, ...,
 * Pn an) { return F (a1, ..., an); } is also considered as a candidate
 * function".  [impl.clang] A conversion function template makes none.
 */
AnalysisResult SemanticAnalysis::surrogate_candidates(
    SyntaxRef n, sema::Class c, OwnedArray<OverloadCandidate> &candidates)
{
    OwnedArray<sema::Function> functions;
    OwnedArray<EntityIndex> templates;
    if (!visible_conversion_functions(c, functions, templates))
        return not_supported_because(n, "over.call.object",
                                     "a call of an object whose conversion "
                                     "functions are unknown");
    for (sema::Function f : functions) {
        if (entity_table[f].explicit_)
            continue;
        const ExpressionMeaning yields =
            conversion_function_result(function_of(f));
        QualifiedType to =
            QualifiedType::make(yields.type.unqualified(), cv_none);
        const struct Type t = type_table[to.unqualified()];
        QualifiedType called = to;
        if (t.kind == Type::Kind::Pointer)
            called = t.operand;
        else if (t.kind == Type::Kind::Function)
            to = QualifiedType::make(type_table.lvalue_reference_to(to),
                                     cv_none);
        const Optional<sema::FunctionType> function = as_function_type(called);
        if (!function)
            continue;
        OwnedArray<QualifiedType> parameters;
        parameters.append(to);
        for (QualifiedType p : type_table.parameters(called.unqualified()))
            parameters.append(p);
        OverloadCandidate one;
        one.type = QualifiedType::make(
            type_table.function(function->result(),
                                {parameters.data(), parameters.size()},
                                function->variadic()),
            cv_none);
        one.builtin = OverloadCandidate::Builtin::Surrogate;
        candidates.append(one);
    }
    return AnalysisResult::WellFormed;
}

/* [over.match.oper]/11: the built-in candidate chosen: "the operands of class
   type are converted to the types of the corresponding parameters of the
   selected operation function, except that the second standard conversion
   sequence of a user-defined conversion sequence is not applied" */
AnalysisResult
SemanticAnalysis::convert_for_builtin(SyntaxRef n, const OverloadCandidate &c,
                                      OwnedArray<ExpressionMeaning> &operands)
{
    /* (the caller's operator converts to bool, [conv]/4) */
    if (c.builtin == OverloadCandidate::Builtin::ContextualBool)
        return AnalysisResult::WellFormed;
    /* (a surrogate's own arguments are converted by the call) */
    size_t count = operands.size();
    if (c.builtin == OverloadCandidate::Builtin::Surrogate)
        count = 1;
    for (size_t i = 0; i < count; i++) {
        if (!class_operand(operands[i]))
            continue;
        const QualifiedType parameter =
            type_table.parameters(c.type.unqualified())[i];
        const ConversionSequence s =
            implicit_conversion_sequence(operands[i], parameter, true);
        if (!s.function || !entity_table[s.function].conversion_function)
            return not_supported_because(
                n, "over.built",
                "a built-in operator whose class operand no conversion "
                "function converts");
        VTRY(r, call_conversion_function(n, operands[i],
                                         function_of(s.function), false));
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
