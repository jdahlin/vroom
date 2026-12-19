/*
 * constant-expression.cpp: [expr.const] Constant expressions: the values
 * analysis computes for them.
 *
 * [expr.const]/11: "A constant expression is either a glvalue core constant
 * expression ... or a prvalue core constant expression whose value
 * satisfies the following constraints".  Analysis evaluates the operators
 * of the fundamental types on the target's representation (aarch64 Linux:
 * implementation_defined_behavior) and gives up (constness::unknown) where
 * it does not model a value: long double, addresses, objects read through
 * pointers.  [expr.const]/5.7: "an operation that would have undefined
 * behavior" makes an expression no core constant expression: each
 * operator checks its own (signed overflow, division by zero, shifts).
 */
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <bit>
#include <math.h>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

#include <string.h>

namespace cplusplus
{

bool fundamental_type_is_integral(FundamentalType t)
{
    /* [basic.fundamental]/11: "Types bool, char, wchar_t, char8_t,
       char16_t, char32_t, and the signed and unsigned integer types are
       collectively called integral types." */
    switch (t) {
    case FundamentalType::Bool:
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
    /* [basic.fundamental]/2: "the standard and extended signed integer
       types are collectively called signed integer types" (and /3 the
       unsigned ones) */
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return true;
    default:
        return false;
    }
}

bool fundamental_type_is_floating(FundamentalType t)
{
    /* [basic.fundamental]/12: "There are three floating-point types: float,
       double, and long double." */
    return t == FundamentalType::Float || t == FundamentalType::Double ||
           t == FundamentalType::LongDouble ||
           /* [ext:clang_float16] arithmetic as the others are */
           t == FundamentalType::Float16;
}

uint64_t integer_wrap(const ImplementationDefinedBehavior &behavior,
                      FundamentalType t, common::UInt128 v)
{
    /* [conv.bool]/1: "A zero value ... is converted to false; any other
       value is converted to true." */
    if (t == FundamentalType::Bool) {
        if (v)
            return 1;
        return 0;
    }
    unsigned width = fundamental_type_width(behavior, t);
    auto bits = static_cast<uint64_t>(v);
    if (width < 64)
        bits &= (static_cast<uint64_t>(1) << width) - 1;
    if (fundamental_type_is_signed(behavior, t) && width < 64 &&
        (bits >> (width - 1)) & 1)
        bits |= ~((static_cast<uint64_t>(1) << width) - 1);
    return bits;
}

common::UInt128 evaluated_integer(const ImplementationDefinedBehavior &behavior,
                                  FundamentalType t, common::UInt128 v)
{
    if (fundamental_type_width(behavior, t) >= 128)
        return v;
    return integer_wrap(behavior, t, v);
}

bool integer_holds(const ImplementationDefinedBehavior &behavior,
                   FundamentalType t, common::Int128 v)
{
    if (t == FundamentalType::Bool)
        return v == 0 || v == 1;
    unsigned width = fundamental_type_width(behavior, t);
    common::Int128 one = 1;
    if (width >= 128)
        return fundamental_type_is_signed(behavior, t) || v >= 0;
    if (fundamental_type_is_signed(behavior, t))
        return v >= -(one << (width - 1)) && v < (one << (width - 1));
    return v >= 0 && v < (one << width);
}

common::Int128 integer_value(const ImplementationDefinedBehavior &behavior,
                             FundamentalType t, uint64_t kept)
{
    if (fundamental_type_is_signed(behavior, t))
        return static_cast<int64_t>(kept);
    return kept;
}

bool integer_kept_exactly(const ImplementationDefinedBehavior &behavior,
                          FundamentalType t, common::UInt128 v)
{
    if (fundamental_type_width(behavior, t) < 128)
        return true;
    if (fundamental_type_is_signed(behavior, t))
        return static_cast<common::Int128>(v) ==
               static_cast<int64_t>(static_cast<uint64_t>(v));
    return v == static_cast<uint64_t>(v);
}

Constness combined_constness(Constness a, Constness b)
{
    if (a == Constness::NotConstant || b == Constness::NotConstant)
        return Constness::NotConstant;
    if (a == Constness::Unknown || b == Constness::Unknown)
        return Constness::Unknown;
    return Constness::Constant;
}

double floating_value(uint64_t kept)
{
    return std::bit_cast<double>(kept);
}

bool floating_is_signaling_nan(uint64_t kept)
{
    return (kept & UINT64_C(0x7ff8000000000000)) ==
               UINT64_C(0x7ff0000000000000) &&
           (kept & UINT64_C(0x0007ffffffffffff));
}

common::UInt128 floating_value_bits(double d)
{
    common::UInt128 bits = common::softfloat_of_double(d);
    /* (softfloat quiets every NaN: a signaling one keeps its clear bit) */
    if (floating_is_signaling_nan(std::bit_cast<uint64_t>(d)))
        bits &= ~(static_cast<common::UInt128>(1) << 111);
    return bits;
}

uint32_t float_storage_bits(uint64_t kept)
{
    /* NaNs are stored in a double with the float fraction left-aligned.
       A host floating conversion would quiet a signaling NaN. */
    const uint64_t exponent = UINT64_C(0x7ff) << 52;
    const uint64_t fraction = (UINT64_C(1) << 52) - 1;
    if ((kept & exponent) == exponent && (kept & fraction))
        return (static_cast<uint32_t>(kept >> 32) & UINT32_C(0x80000000)) |
               UINT32_C(0x7f800000) |
               static_cast<uint32_t>((kept & fraction) >> 29);
    auto f = static_cast<float>(floating_value(kept));
    return std::bit_cast<uint32_t>(f);
}

/* [ext:clang_float16] binary16: 11 significand bits, the smallest quantum
   2^-24; a magnitude rounding to 2^16 is the infinity.  Rounded once from
   a double, which is exact for the sum, difference, product and quotient
   of two of its values (53 >= 2 * 11 + 2 bits). */
double half_rounded(double v)
{
    if (!isfinite(v) || v == 0)
        return v;
    int exponent = 0;
    frexp(v, &exponent);
    int quantum = exponent - 11;
    common::keep_max(quantum, -24);
    /* (nearbyint rounds ties to even in the default mode) */
    double r = ldexp(nearbyint(ldexp(v, -quantum)), quantum);
    if (fabs(r) >= 65536.0)
        return copysign(static_cast<double>(INFINITY), v);
    return r;
}

uint64_t floating_kept(double v)
{
    return std::bit_cast<uint64_t>(v);
}

/*
 * [expr.const]/11: "A constant expression is either a glvalue core constant
 * expression that refers to an entity that is a permitted result of a
 * constant expression (as defined below), or a prvalue core constant
 * expression whose value satisfies the following constraints".
 *
 * The one place a construct that requires a constant expression learns
 * whether it has one.  Today the answer is what the operators folded as the
 * expression was analysed (expression_meaning::evaluation); an evaluation
 * analysis could not follow (constness::unknown: a call, an object read
 * through a pointer, a class value) is unsupported here, and is where the
 * evaluator of the semantic tree is to be asked.
 */
AnalysisResult SemanticAnalysis::constant_expression(SyntaxRef at,
                                                     ExpressionMeaning &m,
                                                     bool &constant)
{
    constant = false;
    constant_stop = 0;
    if (m.evaluation == Constness::Unknown) {
        /* what the operators could not fold: the evaluator's */
        if (!m.node) {
            constant_stop = 2;
            return not_supported_because(at, expr_const_reason(),
                                         "an expression with unknown constant "
                                         "value and no semantic node");
        }
        ConstantValue v;
        AnalysisResult r = evaluate_constant(at, m.node, v, constant);
        if (r == AnalysisResult::WellFormed && constant)
            evaluated_meaning(m, v);
        return r;
    }
    constant = m.evaluation == Constness::Constant;
    if (m.evaluation == Constness::NotConstant) {
        constant_stop = 1;
        /* the analysis folded it as not constant without saying by which
           rule: the evaluator applies [expr.const]/5 to the tree, and when
           a rule of it holds as clang applies it the expression is not a
           constant expression [impl.clang] */
        if (m.node && semantics[m.node].evaluation == Constness::NotConstant &&
            refuted_by_rule(m.node))
            constant_stop = 3;
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::not_a_constant_expression(SyntaxRef at)
{
    if (constant_stop == 3 && evaluation_rule_note()[0]) {
        std::array<char, 256> text;
        snprintf(text.data(), sizeof text,
                 "the expression is not a constant expression: %s",
                 evaluation_rule_note());
        return ill_formed(at, text.data(), "expr.const");
    }
    if (constant_stop == 3)
        return ill_formed(at,
                          "the expression is not a constant expression: the "
                          "evaluation applies a rule of [expr.const]/5",
                          "expr.const");
    AnalysisResult refused = not_supported(at, expr_const_reason());
    evaluator_stop_detail();
    return refused;
}

/*
 * [expr.const]/8: "An integral constant expression is an expression of
 * integral or unscoped enumeration type, implicitly converted to a prvalue,
 * where the converted expression is a core constant expression."  The
 * caller has checked the type.
 */
AnalysisResult SemanticAnalysis::integral_constant_expression(
    SyntaxRef at, ExpressionMeaning &m, bool &constant)
{
    AnalysisResult r = constant_expression(at, m, constant);
    if (r != AnalysisResult::WellFormed || !constant)
        return r;
    /* [expr.const]/1 of C++03: "An integral constant-expression can involve
       only literals, enumerators, const variables or static data members of
       integral or enumeration types initialized with constant expressions
       ... Floating literals can appear only if they are cast to integral or
       enumeration types.": what clang folds beyond that is its extension */
    if (!tokens.files.behavior.has(LanguageFeature::ListInitialization) &&
        m.beyond_integral_constant) {
        constant = false;
        return not_supported_because(
            at, expr_const_reason(),
            "a constant expression only an extension folds before C++11");
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.const]/8, [expr.const]/10: the operand of an integral or converted
 * constant expression written as init, its value and type.  A class type's
 * operand is "contextually implicitly converted" ([conv]/5, [expr.const]/8
 * of C++14): by the conversion function [over.match.conv] chooses for the
 * fixed type to, else by a switch condition's ([stmt.switch]/2).  An
 * enumeration still incomplete (an enumerator-list of an enumeration with
 * no fixed type, [dcl.enum]/6) is no integral constant expression.
 */
Analysed<IntegralConstant>
SemanticAnalysis::integral_constant_operand(SyntaxRef at, SyntaxElement init,
                                            Optional<FundamentalType> to)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    ExpressionMeaning m;
    VTRY(r, expression(init, m));
    VTRY_SET(r, operand_value(node_of(init), m));
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        Analysed<bool> converted = false;
        if (to)
            converted = conversion_function_call(
                at, m,
                QualifiedType::make(type_table.fundamental(*to), cv_none),
                false);
        if (converted.result() != AnalysisResult::WellFormed)
            return converted.result();
        if (!converted.value()) {
            VTRY_SET(r, switch_class_condition(at, m));
        }
    }
    if (auto own = as_enumeration(m.type); own && own->known_incomplete())
        return ill_formed_at_token(first_token(init),
                                   "an expression of an incomplete "
                                   "enumeration type is no integral constant "
                                   "expression",
                                   "dcl.enum");
    /* "If the expression has unscoped enumeration type, the enumerator has
       the underlying type of that enumeration type" ([dcl.enum]/5) */
    if (enumeration_of(m.type) && unscoped_enumeration(m.type))
        enumeration_as_underlying(m);
    if (!is_integral(m.type)) {
        Type::Kind kind = type_table[m.type.unqualified()].kind;
        if (kind == Type::Kind::Dependent ||
            kind == Type::Kind::TemplateParameter ||
            kind == Type::Kind::Placeholder ||
            kind == Type::Kind::PackExpansion || kind == Type::Kind::None ||
            (kind == Type::Kind::Enumeration && !scoped_enumeration(m.type)))
            return not_supported_because(
                at, "dcl.enum",
                "an enumerator value of a dependent type or of an "
                "enumeration with no known underlying type");
        /* (a scoped enumeration's value converts to no integer type
           implicitly, [conv.integral]/1) */
        return ill_formed_at_token(first_token(init),
                                   "the constant-expression shall be an "
                                   "integral constant expression",
                                   "dcl.enum");
    }
    bool constant = false;
    VTRY_SET(r, integral_constant_expression(at, m, constant));
    fold_reinterpreted_integer(m, constant);
    if (!constant)
        return not_a_constant_expression(at);
    const FundamentalType type = fundamental_of(m.type);
    return IntegralConstant{.value = integer_value(b, type, m.value),
                            .type = type};
}

Analysed<IntegralConstant>
SemanticAnalysis::integral_constant_expression(SyntaxRef at, SyntaxElement init)
{
    return integral_constant_operand(at, init, {});
}

Analysed<IntegralConstant> SemanticAnalysis::converted_constant_expression(
    SyntaxRef at, SyntaxElement init, FundamentalType to)
{
    return integral_constant_operand(at, init, to);
}

/*
 * [expr.const]/10: "A converted constant expression of type T is an
 * expression, implicitly converted to type T, where the converted
 * expression is a constant expression and the implicit conversion sequence
 * contains only ... integral conversions other than narrowing conversions".
 * m is an integral constant expression; a narrowing conversion is clang's
 * -Wc++11-narrowing, an error by default.
 */
AnalysisResult SemanticAnalysis::converted_constant_expression(
    SyntaxRef at, ExpressionMeaning &m, FundamentalType to, bool &constant)
{
    constant = false;
    if (tokens.files.behavior.has(LanguageFeature::ListInitialization)) {
        bool narrows = false;
        VTRY(r,
             narrowing(at, m,
                       QualifiedType::make(type_table.fundamental(to), cv_none),
                       narrows));
        if (narrows) {
            VTRY_SET(r, extension_used(DiagnosticId::SemaNarrowing,
                                       at.first_token()));
        }
    }
    convert_arithmetic(m, to);
    return constant_expression(at, m, constant);
}

/*
 * [expr.const]/10: "A contextually converted constant expression of type
 * bool is an expression, contextually converted to bool, where the
 * converted expression is a constant expression and the conversion sequence
 * contains only the conversions above."
 */
AnalysisResult SemanticAnalysis::bool_constant_expression(SyntaxRef at,
                                                          SyntaxElement e,
                                                          bool &constant,
                                                          bool &value)
{
    constant = false;
    value = false;
    ExpressionMeaning m;
    VTRY(r, expression(e, m));
    VTRY_SET(r, contextual_bool(at, m));
    VTRY_SET(r, constant_expression(at, m, constant));
    value = constant && m.value != 0;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
