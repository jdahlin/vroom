/*
 * conditional-operator.cpp: [expr.cond] Conditional operator, and GNU's
 * a ?: b ([ext:gnu_conditional_omitted]).  The rule leaves both operands
 * of the result's type and value category, so constant evaluation and
 * lowering only choose one.
 */
#include "../../context/expression-nodes.h"
#include "../conversion/composite-types.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "../overload/built-in-candidates.h"
#include "../overload/implicit-conversion-sequence.h"
#include "../overload/user-conversion.h"
#include "../template/templates.h"
#include "expressions.h"

namespace cplusplus::sema2
{

/* [expr.cond]/1: "The first expression is contextually converted to
   bool" */
Analysed<Expression>
ExpressionRules::conditional_operation(ConditionalOperation written)
{
    auto parts = written.conditional();
    Failures failures;
    auto condition = expression(parts.condition());
    failures.add(condition);
    Optional<Expression> if_true;
    if (parts.then()) {
        auto analysed = expression(parts.then());
        failures.add(analysed);
        if (analysed)
            if_true = *analysed;
    }
    auto if_false = expression(parts.otherwise());
    failures.add(if_false);
    if (failures)
        return failures.failed();
    Location question = context.location(syntax::conditional_question(written));
    if (if_true) {
        if (auto dependent =
                dependent_operation(written, DependentForm::Conditional, 0,
                                    *condition, *if_true, *if_false))
            return *dependent;
        return conditional_values(context.location(written), question,
                                  *condition, *if_true, *if_false);
    }
    if (auto dependent = dependent_operation(
            written, DependentForm::Conditional, 1, *condition, *if_false))
        return *dependent;
    return omitted_conditional_values(context.location(written), question,
                                      *condition, *if_false);
}

/* [ext:gnu_conditional_omitted] "x ? : y has the value of x if that is
   nonzero; otherwise, the value of y ... x is evaluated once": x is the
   common operand, which the condition and the second operand are made
   of.  [impl.clang]: x is converted as a unary operator's operand before,
   but not when x and y are glvalues of one type, and a class prvalue is
   materialized */
Analysed<Expression>
ExpressionRules::omitted_conditional_values(Location at, Location question,
                                            Expression first, Expression second)
{
    Expression common = first;
    bool glvalues = !first.is_prvalue() && !second.is_prvalue() &&
                    first.type() == second.type();
    if (!glvalues) {
        if (first.type().as_class()) {
            if (first.is_prvalue()) {
                Expression object = new (context) Materialize(first);
                common = new (context) XvalueOf(object);
            }
        } else {
            auto value = InitializationRules(context).pointer_value(first);
            if (!value)
                return value.failure();
            common = *value;
            if (common.type().is_unscoped_enumeration() ||
                common.type().is_integral()) {
                ConversionRules conversions(context);
                common = conversions.integral(
                    conversions.promote_enumeration(common),
                    conversions.promoted(
                        conversions.promote_enumeration(common)));
            }
        }
    }
    return conditional_values(at, question, common, common, second, common);
}

/* what of `from` [expr.cond]/4 forms an implicit conversion sequence to,
   for the type of `to`; none where none is formed */
struct ConditionalSequence {
    Optional<Type> parameter;
    bool ambiguous = false;
};

/* [expr.cond]/4: "If E2 is an lvalue, the target type is "lvalue reference
   to T2", subject to the constraint that in the conversion the reference
   must bind directly"; an xvalue's an rvalue reference; else, of a class
   operand, the type E2 would have after the lvalue transformations.
   [impl.clang]: no array or function type is such a target */
static Analysed<ConditionalSequence>
conditional_sequence(Context &context, Expression from, Expression to)
{
    ConversionSequenceRules ranking(context);
    Type t1 = from.type();
    Type t2 = to.type();
    if (Checked made = ranking.complete_inspected(t1, t2, from.where()); !made)
        return made.failure();
    bool class_ = t1.as_class() || t2.as_class();
    if (!to.is_prvalue()) {
        Type reference = context.reference_to(t2, to.is_lvalue());
        auto made = ranking.implicit(from, reference);
        if (!made)
            return made.failure();
        /* (a glvalue the reference binds to, not a temporary of a
           prvalue's) */
        bool direct =
            made->form != ConversionSequence::Form::Bad && !made->temporary;
        if (made->form == ConversionSequence::Form::Standard &&
            from.is_prvalue())
            direct = false;
        if (made->form == ConversionSequence::Form::User && to.is_lvalue() &&
            !(made->by && yields_lvalue(*made->by)))
            direct = false;
        /* ([impl.clang]: nor to an xvalue's the prvalue a conversion function
           returns) */
        if (made->form == ConversionSequence::Form::User && made->by &&
            !made->by->return_type().as_reference())
            direct = false;
        if (direct || (made->ambiguous && class_))
            return ConditionalSequence{.parameter = reference,
                                       .ambiguous = made->ambiguous};
    }
    if (!class_)
        return ConditionalSequence{};
    auto a = t1.as_class();
    auto b = t2.as_class();
    if (a && b && (*a == *b || a->derives_from(*b) || b->derives_from(*a))) {
        /* "if T1 and T2 are the same class type ... and T2 is at least as
           cv-qualified as T1, the target type is T2, otherwise, if T2 is a
           base class of T1, the target type is cv1 T2" ([impl.clang]: with
           T2 at least as cv-qualified) */
        CvQualifiers x = t1.qualifiers();
        CvQualifiers y = t2.qualifiers();
        if (!x.within(y) || !(*a == *b || a->derives_from(*b)))
            return ConditionalSequence{};
        return ConditionalSequence{.parameter = t2};
    }
    if (!b && (t2.as_array() || t2.as_function_type()))
        return ConditionalSequence{};
    Type target = t2;
    if (!b)
        target = t2.unqualified();
    auto made = ranking.implicit(from, target);
    if (!made)
        return made.failure();
    if (made->form == ConversionSequence::Form::Bad)
        return ConditionalSequence{};
    return ConditionalSequence{.parameter = target,
                               .ambiguous = made->ambiguous};
}

/* `made`, a glvalue, of the type `to`, which differs in cv-qualification
   or noexcept */
Expression ExpressionRules::glvalue_of_type(Location at, Expression made,
                                            Type to)
{
    if (made.type() == to)
        return made;
    ConversionKind kind = ConversionKind::Qualification;
    if (to.as_function_type())
        kind = ConversionKind::Identity;
    return new (context)
        GlvalueCast(at, made, to, made.category(), kind, WrittenCast::Implicit);
}

/* /4: the conversion of `operand` to `parameter` applied: a glvalue of the
   referred type, or a prvalue */
Analysed<Expression> ExpressionRules::conditional_converted(Location at,
                                                            Expression operand,
                                                            Type parameter)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto reference = parameter.as_reference();
    if (!reference)
        return initialization.copy_initialize(parameter, operand);
    auto bound = initialization.bind_reference(*reference, operand);
    if (!bound)
        return bound.failure();
    Expression made = *bound;
    if (reference->is_lvalue() != made.is_lvalue())
        made = new (context) XvalueOf(made);
    return glvalue_of_type(at, made, reference->referred());
}

Failed ExpressionRules::incompatible_operands(Location question,
                                              Expression if_true,
                                              Expression if_false)
{
    return context.ill_formed(question, "expr.cond",
                              "incompatible operand types ('{}' and '{}')",
                              if_true.type(), if_false.type());
}

/* /4: of operands of different types one of which is a class, exactly one
   converted to the other; neither when none does */
Checked ExpressionRules::match_class_operands(Location question,
                                              Expression &if_true,
                                              Expression &if_false)
{
    auto second = conditional_sequence(context, if_true, if_false);
    if (!second)
        return second.failure();
    auto third = conditional_sequence(context, if_false, if_true);
    if (!third)
        return third.failure();
    for (bool first : {true, false}) {
        ConditionalSequence made = *second;
        Expression from = if_true;
        Expression to = if_false;
        if (!first) {
            made = *third;
            from = if_false;
            to = if_true;
        }
        if (made.ambiguous && !(second->parameter && third->parameter))
            return context.ill_formed(question, "over.best.ics",
                                      "conversion from '{}' to '{}' is "
                                      "ambiguous",
                                      from.type(), to.type());
    }
    if (second->parameter && third->parameter)
        return context.ill_formed(question, "expr.cond",
                                  "conditional expression is ambiguous; '{}' "
                                  "can be converted to '{}' and vice versa",
                                  if_true.type(), if_false.type());
    if (second->parameter) {
        auto made =
            conditional_converted(question, if_true, *second->parameter);
        if (!made)
            return made.failure();
        if_true = *made;
    }
    if (third->parameter) {
        auto made =
            conditional_converted(question, if_false, *third->parameter);
        if (!made)
            return made.failure();
        if_false = *made;
    }
    return done;
}

/* /6: "overload resolution is used to determine the conversions (if any)
   to be applied to the operands ([over.match.oper], [over.built])" */
Checked ExpressionRules::conditional_candidates(Location question,
                                                Expression &if_true,
                                                Expression &if_false)
{
    BuiltInCandidates candidates(context, PreprocessingOpOrPunc::Question,
                                 if_true, if_false);
    auto chosen = candidates.best();
    if (!chosen)
        return chosen.failure();
    if (chosen->types[0].is_void())
        return incompatible_operands(question, if_true, if_false);
    if (chosen->ambiguous)
        return context.ill_formed(question, "over.match.oper",
                                  "conditional expression is ambiguous; '{}' "
                                  "and '{}' can be converted to several "
                                  "common types",
                                  if_true.type(), if_false.type());
    auto first = candidates.converted(*chosen, if_true, true);
    if (!first)
        return first.failure();
    auto second = candidates.converted(*chosen, if_false, false);
    if (!second)
        return second.failure();
    if_true = *first;
    if_false = *second;
    return done;
}

/* [impl.clang]: two values of vector types no operator takes together: of
   two extended ones of one size the first's type is the result's */
Analysed<Type> ExpressionRules::vectors_chosen(Location question,
                                               Expression if_true,
                                               Expression &if_false)
{
    Type x = if_true.type().unqualified();
    Type y = if_false.type().unqualified();
    VectorType a = *x.as_vector();
    VectorType b = *y.as_vector();
    if (is_bool_vector(a) || is_bool_vector(b))
        return invalid_operands(question, if_true, if_false);
    if (!a.is_extended() || !b.is_extended())
        return context.ill_formed(question, "ext:gnu_vector_size",
                                  "cannot convert between vector type '{}' and "
                                  "vector type '{}' as implicit conversion "
                                  "would cause truncation",
                                  y, x);
    if (context.layout(x)->size != context.layout(y)->size)
        return context.ill_formed(question, "ext:clang_ext_vector_type",
                                  "cannot convert between vector values of "
                                  "different size ('{}' and '{}')",
                                  x, y);
    if_false = new (context)
        ConversionExpression(if_false, x, ConversionKind::VectorBits);
    return x;
}

/* /7: "Lvalue-to-rvalue, array-to-pointer, and function-to-pointer
   standard conversions are performed on the second and third operands",
   which then have the same type, or are brought to one, the result's */
Analysed<Type> ExpressionRules::conditional_prvalues(Location at,
                                                     Location question,
                                                     Expression &if_true,
                                                     Expression &if_false)
{
    Type written_true = if_true.type();
    Type written_false = if_false.type();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    Type x = context.unqualified(written_true);
    /* a class result: "the result object is initialized using the selected
       operand", a glvalue one copied or moved */
    if (x.as_class() && x == context.unqualified(written_false)) {
        CvQualifiers a = written_true.qualifiers();
        CvQualifiers b = written_false.qualifiers();
        Type common = context.qualified(
            x, CvQualifiers{.const_ = a.const_ || b.const_,
                            .volatile_ = a.volatile_ || b.volatile_});
        for (Expression *operand : {&if_true, &if_false}) {
            if (operand->is_prvalue())
                continue;
            auto copy = initialization.copy_initialize(common, *operand);
            if (!copy)
                return copy.failure();
            *operand = *copy;
        }
        return common;
    }
    auto first = initialization.pointer_value(if_true);
    if (!first)
        return first.failure();
    auto second = initialization.pointer_value(if_false);
    if (!second)
        return second.failure();
    if_true = *first;
    if_false = *second;
    x = if_true.type().unqualified();
    Type y = if_false.type().unqualified();
    if (x == y && !x.as_class())
        return x;
    /* [impl.clang]: vectors as a binary operator's operands, two extended
       ones of one size too */
    if (x.as_vector() || y.as_vector()) {
        auto common = vector_operands(at, if_true, if_false);
        if (!common)
            return common.failure();
        if (!*common)
            return vectors_chosen(question, if_true, if_false);
        return if_true.type();
    }
    Type null = Type::fundamental(FundamentalType::StdNullptrT);
    if (x.as_pointer() || y.as_pointer() || x.as_member_pointer() ||
        y.as_member_pointer() || x == null || y == null) {
        auto composite = composite_converted(at, if_true, if_false);
        if (!composite)
            return composite.failure();
        if (!*composite)
            return incompatible_operands(question, if_true, if_false);
        return **composite;
    }
    /* "arithmetic or enumeration type; the usual arithmetic conversions";
       [expr.arith.conv]/1.1: none of a scoped enumeration */
    if (!(x.is_arithmetic() || x.is_unscoped_enumeration() || x.as_complex()) ||
        !(y.is_arithmetic() || y.is_unscoped_enumeration() || y.as_complex()))
        return context.ill_formed(question, "expr.cond",
                                  "incompatible operand types ('{}' and '{}')",
                                  written_true, written_false);
    ConversionRules conversions(context);
    if_true = conversions.promote_enumeration(if_true);
    if_false = conversions.promote_enumeration(if_false);
    auto common = conversions.usual_arithmetic(if_true, if_false);
    if (!common)
        return common.failure();
    /* [ext:gnu_complex]: the result of one complex operand is complex */
    if (common->as_complex()) {
        for (Expression *operand : {&if_true, &if_false}) {
            auto converted = conversions.to_complex(*operand, *common);
            if (!converted)
                return converted.failure();
            *operand = *converted;
        }
    }
    return *common;
}

/* the same of operands analysed already, the ? at `question` */
Analysed<Expression> ExpressionRules::conditional_values(
    Location at, Location question, Expression condition, Expression if_true,
    Expression if_false, Optional<Expression> common)
{
    /* (a vector of integers chooses lane by lane) */
    if (auto vector = condition.type().as_vector();
        vector && vector->element().is_integral()) {
        /* (a ?: b: the condition and the second operand are one node,
           which is evaluated once) */
        if (common) {
            auto value = InitializationRules(context).pointer_value(condition);
            if (!value)
                return value.failure();
            condition = *value;
            if_true = *value;
        }
        return vector_conditional(at, condition, if_true, if_false);
    }
    auto converted = contextually_converted(condition.where(), condition);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return not_contextually_bool(condition.where(), condition);
    Expression chooses = **converted;
    /* /2: "If either the second or the third operand has type void": one
       a throw-expression, whose result is the other's, or both void */
    bool throws_first = if_true.kind() == ExpressionKind::Throw;
    if (throws_first != (if_false.kind() == ExpressionKind::Throw)) {
        Expression other = if_true;
        if (throws_first)
            other = if_false;
        return new (context)
            ConditionalChoice(at, chooses, if_true, if_false, other.type(),
                              other.category(), common);
    }
    Type t = if_true.type();
    Type f = if_false.type();
    if (t.is_void() || f.is_void()) {
        if (!t.is_void())
            return context.ill_formed(question, "expr.cond",
                                      "right operand to ? is void, but left "
                                      "operand is of type '{}'",
                                      t);
        if (!f.is_void())
            return context.ill_formed(question, "expr.cond",
                                      "left operand to ? is void, but right "
                                      "operand is of type '{}'",
                                      f);
        return new (context) ConditionalChoice(
            at, chooses, if_true, if_false, t, ValueCategory::Prvalue, common);
    }
    /* /4 [dcl.init.ref]/4: glvalues of one category and reference-related
       types differing in qualification: the less qualified one is taken as
       the more qualified.  [impl.clang]: not of a bit-field, and /3 (cv
       T of two bit-fields) is not applied */
    if (!if_true.is_prvalue() && if_true.category() == if_false.category() &&
        !(t == f)) {
        /* (a bit-field's glvalue is not converted) */
        bool into_false = !designates_bit_field(if_true) &&
                          reference_compatible(context, f, t);
        bool into_true = !designates_bit_field(if_false) &&
                         reference_compatible(context, t, f);
        if (into_false != into_true) {
            if (into_false)
                if_true = glvalue_of_type(at, if_true, f);
            else
                if_false = glvalue_of_type(at, if_false, t);
            t = if_true.type();
            f = if_false.type();
        }
    }
    if (!(t == f) && (t.as_class() || f.as_class()))
        if (Checked matched = match_class_operands(question, if_true, if_false);
            !matched)
            return matched.failure();
    t = if_true.type();
    f = if_false.type();
    /* /5: "If the second and third operands are glvalues of the same value
       category and have the same type, the result is of that type and
       value category" */
    if (!if_true.is_prvalue() && if_true.category() == if_false.category() &&
        t == f)
        return new (context) ConditionalChoice(at, chooses, if_true, if_false,
                                               t, if_true.category(), common);
    if ((t.as_class() || f.as_class()) &&
        !(context.unqualified(t) == context.unqualified(f)))
        if (Checked resolved =
                conditional_candidates(question, if_true, if_false);
            !resolved)
            return resolved.failure();
    auto result = conditional_prvalues(at, question, if_true, if_false);
    if (!result)
        return result.failure();
    return new (context)
        ConditionalChoice(at, chooses, if_true, if_false, *result,
                          ValueCategory::Prvalue, common);
}

} // namespace cplusplus::sema2
