/*
 * standard-conversions.cpp: [conv] Standard conversions, and [expr.arith.conv]
 * the usual arithmetic conversions, for the types analysis has rules for: the
 * fundamental types, pointers to them and to functions.
 *
 * [conv]/1: "Standard conversions are implicit conversions with built-in
 * meaning."  A conversion here changes an expression_meaning: its type,
 * its value category and, when it is a constant, its value.
 */
#include "common/int128.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

#include <math.h>

namespace cplusplus
{

FundamentalType SemanticAnalysis::fundamental_of(QualifiedType t) const
{
    const struct Type record = type_table[t.unqualified()];
    if (record.kind != Type::Kind::Fundamental)
        return FundamentalType::None;
    return record.fundamental;
}

bool SemanticAnalysis::is_integral(QualifiedType t) const
{
    return fundamental_type_is_integral(fundamental_of(t));
}

bool SemanticAnalysis::is_floating(QualifiedType t) const
{
    /* [ext:gnu_float128] a floating-point type too (its values are not
       folded: fold_binary, expression) */
    FundamentalType f = fundamental_of(t);
    return fundamental_type_is_floating(f) || f == FundamentalType::Float128;
}

bool SemanticAnalysis::is_arithmetic(QualifiedType t) const
{
    /* [basic.fundamental]/12: "Integral and floating-point types are
       collectively called arithmetic types." */
    return is_integral(t) || is_floating(t);
}

bool SemanticAnalysis::is_pointer(QualifiedType t) const
{
    return type_table[t.unqualified()].kind == Type::Kind::Pointer;
}

bool SemanticAnalysis::is_object_pointer(QualifiedType t) const
{
    if (!is_pointer(t))
        return false;
    QualifiedType pointee = type_table[t.unqualified()].operand;
    const struct Type record = type_table[pointee.unqualified()];
    return record.kind != Type::Kind::Function &&
           !(record.kind == Type::Kind::Fundamental &&
             record.fundamental == FundamentalType::Void);
}

/*
 * [basic.lval]/6: "Whenever a glvalue appears as an operand of an operator
 * that expects a prvalue for that operand, the lvalue-to-rvalue,
 * array-to-pointer, or function-to-pointer standard conversions are
 * applied to convert the expression to a prvalue."
 */
AnalysisResult SemanticAnalysis::operand_value(SyntaxRef at,
                                               ExpressionMeaning &m)
{
    if (m.node &&
        semantics[m.node].kind == SemanticNode::Kind::BoundMemberFunction)
        /* [expr.ref]/6.3.2: "The expression can be used only as the
           left-hand operand of a member function call." */
        return ill_formed(at,
                          "a non-static member function named by a class "
                          "member access can be used only as the left-hand "
                          "operand of a member function call",
                          "expr.ref");
    if (m.node &&
        semantics[m.node].kind == SemanticNode::Kind::MemberPointerAccess &&
        type_table[m.type.unqualified()].kind == Type::Kind::Function)
        /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function,
           then that result can be used only as the operand for the
           function call operator ()." */
        return ill_formed(at,
                          "if the result of .* or ->* is a function, then "
                          "that result can be used only as the operand for "
                          "the function call operator ()",
                          "expr.mptr.oper");
    /* [ext:gnu_vector_size] an operand's value: no xvalue any more */
    m.xvalue_lane = false;
    const struct Type record = type_table[m.type.unqualified()];
    /* [conv.array]/1: an rvalue of array type decays too (a temporary
       array, materialized) */
    if (m.category == ValueCategory::Prvalue &&
        record.kind != Type::Kind::Array)
        return AnalysisResult::WellFormed;
    /* [basic.def.odr]/5: a glvalue conditional's operands are potential
       results of it: the lvalue-to-rvalue conversion applied to it reads
       each operand, and one that names a constant variable is not
       odr-used (`s ? t : kBad`, kBad a static const member with no
       definition): the conversion is made on each operand [impl.clang]
       (clang rebuilds the potential results of a non-odr-use) */
    if (m.node && m.category != ValueCategory::Prvalue &&
        semantics[m.node].kind == SemanticNode::Kind::Conditional &&
        semantics[m.node].as<SemanticNode::Kind::Conditional>().when_true() &&
        !m.type.cv().has(cv_volatile) &&
        (record.kind == Type::Kind::Fundamental ||
         record.kind == Type::Kind::Enumeration ||
         record.kind == Type::Kind::Pointer)) {
        auto chosen = semantics[m.node].as<SemanticNode::Kind::Conditional>();
        std::array<SemanticIndex, 2> operands{chosen.when_true(),
                                              chosen.when_false()};
        std::array<SemanticIndex, 2> values{};
        for (size_t i = 0; i < 2; i++) {
            const SemanticNode &x = semantics[operands[i]];
            ExpressionMeaning arm;
            arm.type = x.type;
            arm.category = x.category;
            arm.evaluation = x.evaluation;
            arm.node = operands[i];
            /* (a reference names its object, not a value of its own: no
               entity, as named_entity leaves it) */
            if (x.kind == SemanticNode::Kind::Entity) {
                const sema::Declared named = x.declared_a();
                const Type::Kind declared =
                    type_table[entity_table[named].type.unqualified()].kind;
                if (declared != Type::Kind::LvalueReference &&
                    declared != Type::Kind::RvalueReference)
                    arm.entity = named;
            }
            VTRY(read, operand_value(at, arm));
            values[i] = arm.node;
        }
        SemanticIndex condition = chosen.condition();
        m.type = QualifiedType::make(m.type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::Unknown;
        m.entity = {};
        const NodeOperands third = {.c = values[1]};
        m.node = expression_node(SemanticNode::Kind::Conditional, m,
                                 semantics[condition].at, condition, values[0],
                                 0, &third);
        return AnalysisResult::WellFormed;
    }
    Constness address = Constness::Unknown;
    if (m.evaluation == Constness::NotConstant)
        address = Constness::NotConstant;
    ConversionKind kind = ConversionKind::LvalueToRvalue;
    if (record.kind == Type::Kind::Array) {
        kind = ConversionKind::ArrayToPointer;
        /* [conv.array]/1: "An lvalue or rvalue of type "array of N T" or
           "array of unknown bound of T" can be converted to a prvalue of
           type "pointer to T"." */
        m.type =
            QualifiedType::make(type_table.pointer_to(record.operand), cv_none);
        m.evaluation = address;
    } else if (record.kind == Type::Kind::Function) {
        VTRY(named, immediate_function_named(at, m.node));
        kind = ConversionKind::FunctionToPointer;
        /* [conv.func]/1: "An lvalue of function type T can be converted to
           a prvalue of type "pointer to T"." */
        m.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
        m.evaluation = address;
    } else {
        /* [conv.lval]/1: "A glvalue of a non-function, non-array type T can
           be converted to a prvalue. ... If T is a non-class type, the type
           of the prvalue is the cv-unqualified version of T." */
        for (PendingUse &u : pending_uses)
            if (u.node == m.node)
                u.read = true;
        Constness read = Constness::Unknown;
        if (m.evaluation == Constness::NotConstant)
            read = Constness::NotConstant;
        else if (m.entity &&
                 entity_table[m.entity].kind == Entity::Kind::Variable) {
            /* [expr.const]/5.8: "an lvalue-to-rvalue conversion unless it
               is applied to a non-volatile glvalue that refers to an object
               that is usable in constant expressions" */
            const Entity &e = entity_table[m.entity];
            read = e.usable;
            if (index_of(m.entity) == index_of(initializing_variable))
                read = Constness::NotConstant;
            if (e.usable == Constness::Constant)
                m.value = e.value;
            if (m.type.cv().has(cv_volatile))
                read = Constness::NotConstant;
        }
        /* (a class prvalue keeps its cv) */
        if (record.kind != Type::Kind::ClassType)
            m.type = QualifiedType::make(m.type.unqualified(), cv_none);
        m.evaluation = read;
        /* [ext:clang_atomic] an atomic object's value is of its value
           type (lowered as C's atomic load; a constant's is folded, as
           clang folds a constexpr atomic's) */
        if (record.kind == Type::Kind::Atomic)
            m.type = QualifiedType::make(record.operand.unqualified(), cv_none);
    }
    m.category = ValueCategory::Prvalue;
    converted(m, kind);
    m.entity = {};
    /* the pointer a string literal converts to keeps the literal: C++03's
       conversion to a pointer to non-const characters needs it */
    if (record.kind != Type::Kind::Array)
        m.string_literal = {};
    m.zero_literal = false;
    return AnalysisResult::WellFormed;
}

namespace
{

/* [conv.rank]/1: the ranks of the integer types after promotion, and of
   those below int */
unsigned integer_rank(FundamentalType t)
{
    switch (t) {
    case FundamentalType::Bool:
        return 0;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return 1;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
        return 2;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return 3;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return 4;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return 5;
    /* [conv.rank]/1.3: "The rank of long long int shall be greater than
       the rank of long int"; /1.7 an extended type's rank relative to
       another of the same width is implementation-defined, and wider is
       greater (/1.1 [impl.clang]) */
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return 6;
    default:
        return 3;
    }
}

FundamentalType unsigned_of(FundamentalType t)
{
    switch (t) {
    case FundamentalType::Int:
        return FundamentalType::UnsignedInt;
    case FundamentalType::LongInt:
        return FundamentalType::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return FundamentalType::UnsignedLongLongInt;
    case FundamentalType::Int128:
        return FundamentalType::UnsignedInt128;
    default:
        return t;
    }
}

/* [conv.prom]: the type an integral type promotes to */
FundamentalType promoted_type(const ImplementationDefinedBehavior &b,
                              FundamentalType t)
{
    switch (t) {
    case FundamentalType::Bool:
        /* [conv.prom]/6: "A prvalue of type bool can be converted to a
           prvalue of type int" */
        return FundamentalType::Int;
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT: {
        /* [conv.prom]/2: "the first of the following types that can
           represent all the values of its underlying type: int, unsigned
           int, long, unsigned long, long long, or unsigned long long" */
        static const auto order = std::to_array<const FundamentalType>({
            FundamentalType::Int,
            FundamentalType::UnsignedInt,
            FundamentalType::LongInt,
            FundamentalType::UnsignedLongInt,
            FundamentalType::LongLongInt,
            FundamentalType::UnsignedLongLongInt,
        });
        unsigned width = fundamental_type_width(b, t);
        bool is_signed = fundamental_type_is_signed(b, t);
        for (FundamentalType candidate : order) {
            unsigned w = fundamental_type_width(b, candidate);
            bool s = fundamental_type_is_signed(b, candidate);
            if ((s && is_signed && w >= width) ||
                (s && !is_signed && w > width) ||
                (!s && !is_signed && w >= width))
                return candidate;
        }
        return t;
    }
    default:
        /* [conv.prom]/1: "A prvalue of an integer type other than bool,
           char16_t, char32_t, or wchar_t whose integer conversion rank is
           less than the rank of int can be converted to a prvalue of type
           int if int can represent all the values of the source type" */
        if (integer_rank(t) < integer_rank(FundamentalType::Int))
            return FundamentalType::Int;
        return t;
    }
}

} // namespace

FundamentalType SemanticAnalysis::promotion_of(FundamentalType t) const
{
    return promoted_type(tokens.files.behavior, t);
}

void SemanticAnalysis::promote(ExpressionMeaning &m)
{
    FundamentalType t = fundamental_of(m.type);
    if (!fundamental_type_is_integral(t))
        return;
    FundamentalType to = integral_promotion(m);
    if (to != t)
        convert_arithmetic(m, to);
}

FundamentalType
SemanticAnalysis::integral_promotion(const ExpressionMeaning &m) const
{
    FundamentalType t = fundamental_of(m.type);
    if (!fundamental_type_is_integral(t))
        return t;
    FundamentalType to = promoted_type(tokens.files.behavior, t);
    if (m.bit_field_width && t != FundamentalType::Bool) {
        /* [conv.prom]/5: "A prvalue for an integral bit-field can be
           converted to a prvalue of type int if int can represent all the
           values of the bit-field; otherwise, it can be converted to
           unsigned int if unsigned int can represent all the values of the
           bit-field.  If the bit-field is larger yet, no integral promotion
           applies to it." */
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        unsigned width = m.bit_field_width;
        unsigned int_width = fundamental_type_width(b, FundamentalType::Int);
        bool is_signed = fundamental_type_is_signed(b, t);
        if (width < int_width || (is_signed && width == int_width))
            to = FundamentalType::Int;
        else if (!is_signed && width <= int_width)
            to = FundamentalType::UnsignedInt;
        else
            to = t;
    }
    return to;
}

Optional<sema::Enumeration>
SemanticAnalysis::as_enumeration(EntityIndex e) const
{
    if (entity_table[e].kind != Entity::Kind::Enumeration)
        return none_value;
    return sema::Enumeration(sema::indexed, e);
}

Optional<sema::Enumeration>
SemanticAnalysis::as_enumeration(sema::Declared d) const
{
    if (d.entity().kind != Entity::Kind::Enumeration)
        return none_value;
    return sema::Enumeration(sema::indexed, d);
}

Optional<sema::Enumeration>
SemanticAnalysis::as_enumeration(Optional<sema::Declared> d) const
{
    if (!d)
        return none_value;
    return as_enumeration(d.value());
}

Optional<sema::Enumeration>
SemanticAnalysis::as_enumeration(QualifiedType t) const
{
    const struct Type &record = type_table[t.unqualified()];
    if (record.kind != Type::Kind::Enumeration)
        return none_value;
    return as_enumeration(record.entity);
}

Optional<sema::Enumeration>
SemanticAnalysis::enumeration_of(QualifiedType t) const
{
    auto found = as_enumeration(t);
    if (found && !found->complete())
        return none_value;
    return found;
}

bool SemanticAnalysis::scoped_enumeration(QualifiedType t) const
{
    auto enumeration = as_enumeration(t);
    return enumeration && enumeration->scoped();
}

bool SemanticAnalysis::unscoped_enumeration(QualifiedType t) const
{
    auto enumeration = as_enumeration(t);
    return enumeration && !enumeration->scoped();
}

/* the value is unchanged: an enumeration's value is kept as its
   underlying type's is */
bool SemanticAnalysis::enumeration_as_underlying(ExpressionMeaning &m)
{
    auto enumeration = enumeration_of(m.type);
    if (!enumeration)
        return false;
    m.type = QualifiedType::make(
        type_table.fundamental(enumeration->underlying()), cv_none);
    m.zero_literal = false;
    converted(m, ConversionKind::Integral);
    return true;
}

/*
 * [conv.prom]/4: "A prvalue of an unscoped enumeration type whose
 * underlying type is not fixed can be converted to a prvalue of the first
 * of the following types that can represent all the values of the
 * enumeration: int, unsigned int, long int, unsigned long int, long long
 * int, or unsigned long long int."  The underlying type chosen for such an
 * enumeration is that type (enum_specifier).  /5: "A prvalue of an
 * unscoped enumeration type whose underlying type is fixed can be
 * converted to a prvalue of its underlying type.  Moreover, if integral
 * promotion can be applied to its underlying type, a prvalue of an
 * unscoped enumeration type whose underlying type is fixed can also be
 * converted to a prvalue of the promoted underlying type."
 */
bool SemanticAnalysis::promote_enumeration(ExpressionMeaning &m)
{
    auto enumeration = enumeration_of(m.type);
    if (!enumeration)
        return false;
    const EnumProperties &p = enumeration->properties();
    if (p.kind == EnumKind::Scoped)
        return false;
    enumeration_as_underlying(m);
    /* (a fixed one's bit-field promotes as [conv.prom]/5 says) */
    if (p.fixed_underlying)
        promote(m);
    else
        convert_arithmetic(m, p.promoted);
    return true;
}

void SemanticAnalysis::enumeration_operands(ExpressionMeaning &a,
                                            ExpressionMeaning &b,
                                            bool comparison)
{
    Optional<sema::Enumeration> x = enumeration_of(a.type),
                                y = enumeration_of(b.type);
    if (comparison && x && x == y && scoped_enumeration(a.type)) {
        enumeration_as_underlying(a);
        enumeration_as_underlying(b);
        return;
    }
    promote_enumeration(a);
    promote_enumeration(b);
}

void SemanticAnalysis::convert_arithmetic(ExpressionMeaning &m,
                                          FundamentalType to)
{
    FundamentalType from = fundamental_of(m.type);
    arithmetic_value(m, to);
    /* a converted value is no bit-field's, of the same type too (a cast
       to the bit-field's type) */
    m.bit_field_width = 0;
    if (from == to)
        return;
    /* ([ext:gnu_float128] a floating-point type here) */
    auto floating = [](FundamentalType f) {
        return fundamental_type_is_floating(f) ||
               f == FundamentalType::Float128;
    };
    ConversionKind kind = ConversionKind::Integral;
    if (to == FundamentalType::Bool)
        kind = ConversionKind::Boolean;
    else if (floating(from) && floating(to))
        kind = ConversionKind::Floating;
    else if (floating(from) || floating(to))
        kind = ConversionKind::FloatingIntegral;
    converted(m, kind);
}

void SemanticAnalysis::arithmetic_value(ExpressionMeaning &m,
                                        FundamentalType to)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    FundamentalType from = fundamental_of(m.type);
    m.type = QualifiedType::make(type_table.fundamental(to), cv_none);
    m.zero_literal = false;
    if (fundamental_type_is_floating(to) || to == FundamentalType::Float128)
        m.beyond_integral_constant = true;
    if (m.evaluation != Constness::Constant || from == to)
        return;
    /* [ext:gnu_float128] its values are not kept */
    if (from == FundamentalType::Float128 || to == FundamentalType::Float128) {
        m.evaluation = Constness::Unknown;
        return;
    }
    if ((fundamental_type_is_floating(from) &&
         fundamental_type_is_floating(to) &&
         floating_pragma_here() !=
             SourceFiles::FloatingRoundingMode::Default)) {
        /* not evaluated here: a conversion whose rounding a
           pragma may change (to an integer it truncates whatever the mode;
           from an integer: below) */
        m.evaluation = Constness::Unknown;
        return;
    }
    if (fundamental_type_is_integral(from)) {
        common::Int128 v = integer_value(b, from, m.value);
        if (fundamental_type_is_integral(to)) {
            /* [conv.integral]/3 */
            if (!integer_kept_exactly(b, to, static_cast<common::UInt128>(v))) {
                m.evaluation = Constness::Unknown;
                return;
            }
            m.value = integer_wrap(b, to, static_cast<common::UInt128>(v));
            return;
        }
        /* [conv.fpint]/2: "If the value being converted is in the range of
           values that can be represented but the value cannot be
           represented exactly, it is an implementation-defined choice of
           either the next lower or higher representable value": the
           nearest, as the target's conversion instructions round */
        double d = 0;
        if (fundamental_type_is_signed(b, from))
            d = static_cast<double>(static_cast<int64_t>(v));
        else
            d = static_cast<double>(static_cast<uint64_t>(v));
        if (to == FundamentalType::Float) {
            float f = 0;
            if (fundamental_type_is_signed(b, from))
                f = static_cast<float>(static_cast<int64_t>(v));
            else
                f = static_cast<float>(static_cast<uint64_t>(v));
            d = f;
        } else if (to == FundamentalType::Float16) {
            d = half_rounded(d);
        }
        /* an inexact value depends on the rounding mode; a long double is
           evaluated only when a double holds it */
        if ((floating_pragma_here() !=
                 SourceFiles::FloatingRoundingMode::Default ||
             to == FundamentalType::LongDouble) &&
            (!isfinite(d) || static_cast<common::Int128>(d) != v)) {
            m.evaluation = Constness::Unknown;
            return;
        }
        m.value = floating_kept(d);
        return;
    }
    double d = floating_value(m.value);
    if (to == FundamentalType::Bool) {
        /* [conv.bool]/1 */
        m.value = integer_wrap(b, to, d != 0);
        return;
    }
    if (fundamental_type_is_integral(to)) {
        /* [conv.fpint]/1: "The conversion truncates; that is, the
           fractional part is discarded.  The behavior is undefined if the
           truncated value cannot be represented in the destination type." */
        double t = trunc(d);
        if (!(t > -18446744073709551616.0 && t < 18446744073709551616.0) ||
            !integer_holds(b, to, static_cast<common::Int128>(t))) {
            m.evaluation = Constness::NotConstant;
            return;
        }
        if (!integer_kept_exactly(
                b, to,
                static_cast<common::UInt128>(static_cast<common::Int128>(t)))) {
            m.evaluation = Constness::Unknown;
            return;
        }
        m.value = integer_wrap(
            b, to,
            static_cast<common::UInt128>(static_cast<common::Int128>(t)));
        return;
    }
    /* [impl.clang] a conversion between different floating types quiets a
       signaling NaN (its payload kept), as the hardware's does; the same
       type keeps it */
    if (from != to && fundamental_type_is_floating(to) &&
        floating_is_signaling_nan(m.value)) {
        m.value |= UINT64_C(0x0008000000000000);
        /* (the narrowing below reads the quieted NaN) */
        d = floating_value(m.value);
    }
    if (to == FundamentalType::Float) {
        /* [conv.double]/1: "If the source value can be exactly represented
           in the destination type, the result of the conversion is that
           exact representation.  If the source value is between two
           adjacent destination values, the result of the conversion is an
           implementation-defined choice of either of those values.
           Otherwise, the behavior is undefined." (a value beyond float's
           range is the infinity, as clang folds it: no diagnostic) [impl.clang] */
        auto f = static_cast<float>(d);
        m.value = floating_kept(f);
    } else if (to == FundamentalType::Float16) {
        m.value = floating_kept(half_rounded(d));
    }
}

namespace
{

/* a floating-point type analysis evaluates in a double: its significand's
   bits (the leading one counted), and the frexp exponents of its largest
   finite and smallest normal values; false for another type */
bool floating_format(FundamentalType t, int &precision, int &max_exponent,
                     int &min_exponent)
{
    switch (t) {
    case FundamentalType::Float16:
        precision = 11;
        max_exponent = 16;
        min_exponent = -13;
        return true;
    case FundamentalType::Float:
        precision = 24;
        max_exponent = 128;
        min_exponent = -125;
        return true;
    case FundamentalType::Double:
        precision = 53;
        max_exponent = 1024;
        min_exponent = -1021;
        return true;
    default:
        return false;
    }
}

/* whether the finite d (not 0) is a value of the format: its magnitude
   below 2^max_exponent, its significand in the bits the exponent leaves
   (fewer below the normal range) */
bool floating_holds(double d, int precision, int max_exponent, int min_exponent)
{
    int exponent = 0;
    double significand = frexp(fabs(d), &exponent);
    if (exponent > max_exponent)
        return false;
    int bits = precision;
    if (exponent < min_exponent)
        bits -= min_exponent - exponent;
    if (bits <= 0)
        return false;
    double scaled = ldexp(significand, bits);
    return scaled == trunc(scaled);
}

} // namespace

/*
 * Whether the arithmetic constant m is exactly a value of arithmetic type
 * to ([conv.integral]/3, [conv.double]/1, [conv.fpint]/2: the conversion
 * keeps it): exact is the answer; false when analysis cannot tell (m not a
 * constant, a type it does not evaluate: long double, __float128, __bf16;
 * a floating value to an integer type).  An infinity or a NaN is a value
 * of every floating-point type.
 */
bool SemanticAnalysis::constant_representable(const ExpressionMeaning &m,
                                              FundamentalType to,
                                              bool &exact) const
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    exact = false;
    if (m.evaluation != Constness::Constant)
        return false;
    FundamentalType from = fundamental_of(m.type);
    if (fundamental_type_is_integral(from) &&
        fundamental_type_is_integral(to)) {
        exact = integer_holds(b, to, integer_value(b, from, m.value));
        return true;
    }
    int precision = 0, max_exponent = 0, min_exponent = 0;
    if (!floating_format(to, precision, max_exponent, min_exponent))
        return false;
    if (fundamental_type_is_integral(from)) {
        common::Int128 v = integer_value(b, from, m.value);
        auto magnitude = static_cast<common::UInt128>(v);
        if (fundamental_type_is_signed(b, from) && v < 0)
            magnitude = -magnitude;
        exact = true;
        if (!magnitude)
            return true;
        int high_bit = 127, low_bit = 0;
        while (!((magnitude >> high_bit) & 1))
            high_bit--;
        while (!((magnitude >> low_bit) & 1))
            low_bit++;
        exact = high_bit - low_bit + 1 <= precision && high_bit < max_exponent;
        return true;
    }
    int from_precision = 0, from_max = 0, from_min = 0;
    if (!floating_format(from, from_precision, from_max, from_min))
        return false;
    double d = floating_value(m.value);
    exact = true;
    if (d == 0 || isinf(d) || isnan(d))
        return true;
    exact = floating_holds(d, precision, max_exponent, min_exponent);
    return true;
}

/*
 * [expr.arith.conv]/1: "Many binary operators that expect operands of
 * arithmetic or enumeration type cause conversions and yield result types
 * in a similar way.  The purpose is to yield a common type, which is also
 * the type of the result."
 */
FundamentalType
SemanticAnalysis::usual_arithmetic_conversions(ExpressionMeaning &a,
                                               ExpressionMeaning &b)
{
    const ImplementationDefinedBehavior &behavior = tokens.files.behavior;
    FundamentalType x = fundamental_of(a.type), y = fundamental_of(b.type);
    FundamentalType common = FundamentalType::None;
    /* "If either operand is of type long double, the other shall be
       converted to long double.  Otherwise, if either operand is double,
       the other shall be converted to double.  Otherwise, if either
       operand is float, the other shall be converted to float." */
    /* [ext:gnu_float128] above double (x87's long double and __float128
       together are refused by binary128_conversion, as by clang) */
    if ((x == FundamentalType::Float128 || y == FundamentalType::Float128) &&
        x != FundamentalType::LongDouble && y != FundamentalType::LongDouble)
        common = FundamentalType::Float128;
    else if (x == FundamentalType::LongDouble ||
             y == FundamentalType::LongDouble)
        common = FundamentalType::LongDouble;
    else if (x == FundamentalType::Double || y == FundamentalType::Double)
        common = FundamentalType::Double;
    else if (x == FundamentalType::Float || y == FundamentalType::Float)
        common = FundamentalType::Float;
    /* [ext:clang_float16] below float: an integer converts to it */
    else if (x == FundamentalType::Float16 || y == FundamentalType::Float16)
        common = FundamentalType::Float16;
    if (common == FundamentalType::None) {
        /* "Otherwise, the integral promotions shall be performed on both
           operands." */
        promote(a);
        promote(b);
        x = fundamental_of(a.type);
        y = fundamental_of(b.type);
        bool xs = fundamental_type_is_signed(behavior, x);
        bool ys = fundamental_type_is_signed(behavior, y);
        if (x == y) {
            common = x;
        } else if (xs == ys) {
            /* "the operand with the type of lesser integer conversion rank
               shall be converted to the type of the operand with greater
               rank" */
            common = x;
            if (integer_rank(y) > integer_rank(x))
                common = y;
        } else {
            FundamentalType u = x, s = y;
            if (xs) {
                u = y;
                s = x;
            }
            if (integer_rank(u) >= integer_rank(s))
                common = u;
            else if (fundamental_type_width(behavior, s) >
                     fundamental_type_width(behavior, u))
                common = s;
            else
                common = unsigned_of(s);
        }
    }
    convert_arithmetic(a, common);
    convert_arithmetic(b, common);
    return common;
}

/*
 * [conv.qual]/2: "Two types T1 and T2 are similar if they have
 * cv-decompositions with the same n such that corresponding P_i components
 * are either the same or one is "array of N_i" and the other is "array of
 * unknown bound of", and the types denoted by U are the same."
 */
bool SemanticAnalysis::similar(QualifiedType a, QualifiedType b) const
{
    if (a.unqualified() == b.unqualified())
        return true;
    const struct Type x = type_table[a.unqualified()];
    const struct Type y = type_table[b.unqualified()];
    if (same_pointer_level(x, y))
        return similar(x.operand, y.operand);
    if (x.kind == Type::Kind::Array && y.kind == Type::Kind::Array) {
        /* [ext:clang_vla] two variable length array types are different
           ([impl.clang] even of the same bound expression) */
        if (x.variable_bound || y.variable_bound)
            return false;
        if (x.bound_known && y.bound_known && x.bound != y.bound)
            return false;
        return similar(x.operand, y.operand);
    }
    return false;
}

/*
 * [conv.qual]/1: a P_i of a cv-decomposition is "pointer to" or "pointer
 * to member of class C_i of type": the same P_i in both types
 */
bool SemanticAnalysis::same_pointer_level(const struct Type &x,
                                          const struct Type &y) const
{
    if (x.kind == Type::Kind::Pointer && y.kind == Type::Kind::Pointer)
        return true;
    return x.kind == Type::Kind::PointerToMember &&
           y.kind == Type::Kind::PointerToMember && x.entity == y.entity;
}

Qualifiers SemanticAnalysis::qualifiers_through_arrays(QualifiedType t) const
{
    Qualifiers cv = t.cv();
    for (QualifiedType e = t;
         type_table[e.unqualified()].kind == Type::Kind::Array;) {
        e = type_table[e.unqualified()].operand;
        cv |= e.cv();
    }
    return cv;
}

/*
 * [conv.qual]/3: "A prvalue of type T1 can be converted to type T2 if the
 * cv-combined type of T1 and T2 is T2."  The cv-combined type T3 has, at
 * each level j > 0, the union of the cv-qualifiers; an array of unknown
 * bound where either has one; and "if cv3_j or P3_j is different from
 * cv1_j or P1_j, then const is added to every cv3_k for 0 < k < j".  An
 * array's cv-qualifiers are its elements' ([basic.type.qualifier]/3).
 */
bool SemanticAnalysis::destroyed_temporary(const ExpressionMeaning &m) const
{
    const struct Type t = type_table[m.type.unqualified()];
    /* (a call's result is destroyed by lowering: its temporary is the
       call's own) */
    if (m.node && semantics[m.node].kind == SemanticNode::Kind::Call)
        return false;
    return m.category == ValueCategory::Prvalue &&
           t.kind == Type::Kind::ClassType &&
           entity_table[t.entity].kind == Entity::Kind::ClassType &&
           entity_table[t.entity].details().destructor;
}

bool SemanticAnalysis::differ_in_exceptions(QualifiedType a,
                                            QualifiedType b) const
{
    const struct Type x = type_table[a.unqualified()];
    const struct Type y = type_table[b.unqualified()];
    if (x.kind != Type::Kind::Function || y.kind != Type::Kind::Function ||
        x.non_throwing == y.non_throwing || !(x.operand == y.operand) ||
        x.function_cv != y.function_cv || x.function_ref != y.function_ref ||
        x.variadic != y.variadic || x.parameter_count != y.parameter_count ||
        a.cv() != b.cv())
        return false;
    CheckedSpan<const QualifiedType> xp =
        type_table.parameters(a.unqualified());
    CheckedSpan<const QualifiedType> yp =
        type_table.parameters(b.unqualified());
    for (uint32_t i = 0; i < x.parameter_count; i++)
        if (!(xp[i] == yp[i]))
            return false;
    return true;
}

/* whether a and b are function types, one noexcept, otherwise the same
   ([conv.fctptr]/1) */
bool SemanticAnalysis::noexcept_function_pair(QualifiedType a,
                                              QualifiedType b) const
{
    const struct Type x = type_table[a.unqualified()];
    const struct Type y = type_table[b.unqualified()];
    if (x.kind != Type::Kind::Function || y.kind != Type::Kind::Function)
        return false;
    return x.non_throwing != y.non_throwing && differ_in_exceptions(a, b);
}

/* [conv.fctptr]/1: "pointer to member of type noexcept function" to one
   of type function */
bool SemanticAnalysis::member_function_pointer_convertible(
    QualifiedType from, QualifiedType to) const
{
    const struct Type f = type_table[from.unqualified()];
    const struct Type t = type_table[to.unqualified()];
    return f.kind == Type::Kind::PointerToMember &&
           t.kind == Type::Kind::PointerToMember && f.entity &&
           f.entity == t.entity &&
           type_table[f.operand.unqualified()].kind == Type::Kind::Function &&
           type_table[f.operand.unqualified()].non_throwing &&
           !type_table[t.operand.unqualified()].non_throwing &&
           differ_in_exceptions(f.operand, t.operand);
}

bool SemanticAnalysis::function_pointer_convertible(QualifiedType from,
                                                    QualifiedType to) const
{
    /* [conv.fctptr]/1: "A prvalue of type "pointer to noexcept function"
       can be converted to a prvalue of type "pointer to function".  The
       result is a pointer to the function." */
    const struct Type f0 = type_table[from.unqualified()];
    const struct Type t0 = type_table[to.unqualified()];
    if (f0.kind != Type::Kind::Pointer || t0.kind != Type::Kind::Pointer)
        return false;
    return type_table[f0.operand.unqualified()].non_throwing &&
           differ_in_exceptions(f0.operand, t0.operand);
}

/*
 * [conv.qual]/3: "A prvalue of type T1 can be converted to type T2 if the
 * cv-combined type of T1 and T2 is T2", the cv-combined type T3 being,
 * level by level of the cv-decompositions (/1), "for every i > 0, cv3_i is
 * the union of cv1_i and cv2_i"; an array of unknown bound where either
 * is; and "if the resulting cv3_i is different from cv1_i or cv2_i, or the
 * resulting P3_i is different from P1_i or P2_i, then const is added to
 * every cv3_k for 0 < k < i".  So T1 converts when at each level its cv is
 * contained in T2's, a bound becomes unknown only in T2, and a level that
 * differs has const at every level above it (const_above).
 */
bool SemanticAnalysis::qualification_convertible(QualifiedType from,
                                                 QualifiedType to) const
{
    const struct Type f0 = type_table[from.unqualified()];
    const struct Type t0 = type_table[to.unqualified()];
    if (!same_pointer_level(f0, t0))
        return false;
    QualifiedType f = f0.operand, t = t0.operand;
    bool const_above = true;
    /* [basic.type.qualifier]/3: "Cv-qualifiers applied to an array type
       attach to the underlying element type": an array and its element
       are one level of the cv-decomposition */
    bool in_array_level = false;
    for (;;) {
        Qualifiers cvf = f.cv(), cvt = t.cv();
        for (QualifiedType e = f;
             type_table[e.unqualified()].kind == Type::Kind::Array;) {
            e = type_table[e.unqualified()].operand;
            cvf |= e.cv();
        }
        for (QualifiedType e = t;
             type_table[e.unqualified()].kind == Type::Kind::Array;) {
            e = type_table[e.unqualified()].operand;
            cvt |= e.cv();
        }
        /* [ext:microsoft_unaligned] [impl.clang] __unaligned is added and
           dropped at any level (dropping it warns) */
        cvf = cvf.without(cv_unaligned);
        cvt = cvt.without(cv_unaligned);
        if (cvf.without(cvt))
            return false;
        const struct Type pf = type_table[f.unqualified()];
        const struct Type pt = type_table[t.unqualified()];
        bool level_differs = cvf != cvt && !in_array_level, leaf = false;
        if (same_pointer_level(pf, pt)) {
        } else if (pf.kind == Type::Kind::Array &&
                   pt.kind == Type::Kind::Array) {
            if (pf.bound_known && pt.bound_known && pf.bound != pt.bound)
                return false;
            /* [ext:clang_vla] (one variable bound: the same array) */
            if (pf.variable_bound != pt.variable_bound)
                return false;
            if (!pf.bound_known && pt.bound_known)
                return false;
            if (pf.bound_known != pt.bound_known)
                level_differs = true;
        } else {
            if (f.unqualified() != t.unqualified())
                return false;
            leaf = true;
        }
        if (level_differs && !const_above)
            return false;
        if (leaf)
            return true;
        if (!in_array_level)
            const_above = const_above && cvt.has(cv_const);
        in_array_level =
            pf.kind == Type::Kind::Array && pt.kind == Type::Kind::Array;
        f = pf.operand;
        t = pt.operand;
    }
}

/*
 * [dcl.init]/17.9: "A standard conversion sequence will be used, if
 * necessary, to convert the initializer expression to the cv-unqualified
 * version of the destination type; no user-defined conversions are
 * considered.  If the conversion cannot be done, the initialization is
 * ill-formed."  [conv]/3: "An expression E can be implicitly converted to
 * a type T if and only if the declaration T t=E; is well-formed": the
 * other contexts of an implicit conversion use this one.
 */
AnalysisResult SemanticAnalysis::implicit_conversion(SyntaxRef at,
                                                     ExpressionMeaning &m,
                                                     QualifiedType to,
                                                     bool direct)
{
    const char *rule = "a standard conversion sequence converts the "
                       "initializer expression to the cv-unqualified "
                       "destination type, else the initialization is "
                       "ill-formed";
    to = QualifiedType::make(to.unqualified(), cv_none);
    const struct Type target = type_table[to.unqualified()];
    if (binary128_conversion(m.type, to))
        return not_supported_because(at, "ext.gnu",
                                     "a conversion involving __float128");
    if (m.type.unqualified() == to.unqualified() &&
        (binary128_or_complex(to) || is_vector_kind(target.kind))) {
        /* the identity: the value is passed on as it is */
        m.type = to;
        return AnalysisResult::WellFormed;
    }
    if (vectors_compatible(m.type, to)) {
        /* [ext:clang_ext_vector_type] a GCC vector and an extended vector
           of the same elements convert to each other: the same bits */
        m.type = to;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        converted(m, ConversionKind::VectorCast);
        return AnalysisResult::WellFormed;
    }
    if (type_table[m.type.unqualified()].kind == Type::Kind::Enumeration ||
        target.kind == Type::Kind::Enumeration) {
        if (m.type.unqualified() == to.unqualified()) {
            m.type = to;
            return AnalysisResult::WellFormed;
        }
        auto e = enumeration_of(m.type);
        if (target.kind == Type::Kind::Enumeration || !e) {
            if (!enumeration_of(to) && target.kind == Type::Kind::Enumeration)
                return not_supported_because(
                    at, "dcl.enum",
                    "a conversion to an enumeration type that is not known");
            if (!e && type_table[m.type.unqualified()].kind ==
                          Type::Kind::Enumeration)
                return not_supported_because(
                    at, "dcl.enum",
                    "a conversion from an enumeration type that is not known");
            /* [conv.integral]/1: "A prvalue of an integer type can be
               converted to a prvalue of another integer type.": an
               enumeration is none; no standard conversion makes one */
            if (fundamental_of(m.type) == FundamentalType::None &&
                !is_pointer(m.type) &&
                type_table[m.type.unqualified()].kind !=
                    Type::Kind::Enumeration &&
                type_table[m.type.unqualified()].kind != Type::Kind::ClassType)
                return not_supported_because(
                    at, "conv",
                    "an integer or enumeration conversion from an unhandled "
                    "type");
            return ill_formed(at, rule, "dcl.init");
        }
        /* [conv.ptr]/1, [conv.mem]/1: a null pointer constant is an
           integer literal of value zero or a prvalue of type
           std::nullptr_t; no standard conversion makes a pointer or a
           pointer to member of an enumeration (V8's
           is_assignable<Node*&, BranchHint>, answered false) */
        if (target.kind == Type::Kind::Pointer ||
            target.kind == Type::Kind::PointerToMember)
            return ill_formed(at,
                              "no standard conversion converts an "
                              "enumeration to a pointer",
                              "conv");
        if (target.kind != Type::Kind::Fundamental)
            return not_supported_because(
                at, "conv",
                "an enumeration converted to a type that is not fundamental");
        /* [conv.integral]/1: "A prvalue of an unscoped enumeration type
           can be converted to a prvalue of an integer type."; [conv.bool],
           [conv.fpint]/2 likewise.  A scoped one converts implicitly to
           nothing ([dcl.enum]/10) */
        if (scoped_enumeration(m.type))
            return ill_formed(at, rule, "dcl.init");
        enumeration_as_underlying(m);
    }
    FundamentalType from = fundamental_of(m.type);
    if (target.kind == Type::Kind::Fundamental) {
        if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
            /* [conv]/1: the standard conversions are those of [conv.*];
               none takes a class type to an arithmetic, bool or
               std::nullptr_t type, and [over.best.ics]/4 leaves the
               user-defined ones to the caller (a conversion function is
               not analysed here) */
            return ill_formed(at, rule, "dcl.init");
        }
        FundamentalType t = target.fundamental;
        if (fundamental_type_is_integral(t) ||
            fundamental_type_is_floating(t) || t == FundamentalType::Float128) {
            if (is_arithmetic(m.type)) {
                convert_arithmetic(m, t);
                return AnalysisResult::WellFormed;
            }
            if (t == FundamentalType::Bool &&
                (is_pointer(m.type) || is_member_pointer(m.type))) {
                /* [conv.bool]/1: "A prvalue of arithmetic, unscoped
                   enumeration, pointer, or pointer-to-member type can be
                   converted to a prvalue of type bool." */
                m.type = to;
                if (m.evaluation == Constness::Constant)
                    m.evaluation = Constness::Unknown;
                converted(m, ConversionKind::Boolean);
                return AnalysisResult::WellFormed;
            }
            if (t == FundamentalType::Bool &&
                from == FundamentalType::StdNullptrT && direct) {
                /* [dcl.init]/17.8: "if the initialization is
                   direct-initialization, the source type is std::nullptr_t,
                   and the destination type is bool, the initial value of
                   the object being initialized is false" */
                m.type = to;
                m.value = 0;
                converted(m, ConversionKind::Boolean);
                return AnalysisResult::WellFormed;
            }
            /* ([ext:gnu_vector_size] a vector converts to no scalar,
               whatever its size: [impl.clang] lax vector conversions are
               between vectors) */
            if (from == FundamentalType::None &&
                type_table[m.type.unqualified()].kind != Type::Kind::Pointer &&
                !is_vector_kind(type_table[m.type.unqualified()].kind) &&
                type_table[m.type.unqualified()].kind != Type::Kind::Matrix)
                return not_supported_because(
                    at, "conv",
                    "an arithmetic or bool conversion from an unhandled type");
            return ill_formed(at, rule, "dcl.init");
        }
        if (t == FundamentalType::StdNullptrT) {
            /* [conv.ptr]/1: "A null pointer constant of integral type can
               be converted to a prvalue of type std::nullptr_t." */
            if (from == FundamentalType::StdNullptrT || m.zero_literal) {
                bool same = from == FundamentalType::StdNullptrT;
                m.type = to;
                m.zero_literal = false;
                if (!same)
                    converted(m, ConversionKind::NullPointer);
                return AnalysisResult::WellFormed;
            }
            if (is_integral(m.type) && m.evaluation != Constness::NotConstant)
                return not_supported_because(at, "conv.ptr",
                                             "a non-constant-folded integer "
                                             "converted to std::nullptr_t");
            if (from == FundamentalType::None &&
                type_table[m.type.unqualified()].kind != Type::Kind::Pointer)
                return not_supported_because(
                    at, "conv",
                    "a conversion to std::nullptr_t from an unhandled type");
            return ill_formed(at, rule, "dcl.init");
        }
        /* __bf16 takes no arithmetic conversion; its own value is kept */
        if (t == FundamentalType::Bfloat16 &&
            from == FundamentalType::Bfloat16) {
            m.type = to;
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(
            at, "conv", "a conversion to a fundamental type that has no rules");
    }
    bool handled = false;
    AnalysisResult member = member_pointer_conversion(at, m, to, handled);
    if (handled || member != AnalysisResult::WellFormed)
        return member;
    /* [ext:clang_matrix_type] a matrix is converted from its own type only
       (no scalar or other matrix converts to it) */
    if (target.kind == Type::Kind::Matrix &&
        m.type.unqualified() == to.unqualified()) {
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        return AnalysisResult::WellFormed;
    }
    if (target.kind == Type::Kind::Matrix &&
        type_table[m.type.unqualified()].kind != Type::Kind::ClassType &&
        !depends_on_template_parameter(m.type) &&
        !depends_on_template_parameter(to))
        return ill_formed(at, rule, "dcl.init");
    /* [conv.integral] (clang's _BitInt): an integer, enumeration, bool or
       another _BitInt converts to a _BitInt; its value is not folded (the
       width's wrap-around is not known to the evaluator) */
    if (target.kind == Type::Kind::BitInt &&
        (is_integral(m.type) ||
         type_table[m.type.unqualified()].kind == Type::Kind::BitInt ||
         type_table[m.type.unqualified()].kind == Type::Kind::Enumeration)) {
        bool changes = m.type.unqualified() != to.unqualified();
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        if (changes) {
            /* (the evaluator applies the destination's width) */
            m.evaluation = Constness::Unknown;
            converted(m, ConversionKind::Integral);
        }
        return AnalysisResult::WellFormed;
    }
    if (target.kind != Type::Kind::Pointer)
        return not_supported_because(
            at, "conv", "a conversion to a target type that has no rules");
    /* [conv.ptr]/1: "A null pointer constant is an integer literal with
       value zero or a prvalue of type std::nullptr_t.  A null pointer
       constant can be converted to a pointer type" */
    /* (C++03 [conv.ptr]/1: "an integral constant expression rvalue of
       integer type that evaluates to zero", void *p = int();) */
    bool cxx03_zero =
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
        is_integral(m.type) && m.category == ValueCategory::Prvalue &&
        m.evaluation == Constness::Constant && m.value == 0;
    if (m.zero_literal || from == FundamentalType::StdNullptrT || cxx03_zero) {
        null_pointer_constant_to(m, to, ConversionKind::NullPointer);
        return AnalysisResult::WellFormed;
    }
    if (is_pointer(m.type)) {
        QualifiedType pointee = type_table[m.type.unqualified()].operand;
        QualifiedType target_pointee = target.operand;
        bool converts = m.type.unqualified() == to.unqualified() ||
                        qualification_convertible(m.type, to) ||
                        function_pointer_convertible(m.type, to);
        /* [conv.ptr]/2: "A prvalue of type "pointer to cv T", where T is
           an object type, can be converted to a prvalue of type "pointer
           to cv void"", then a qualification conversion */
        const struct Type tp = type_table[target_pointee.unqualified()];
        if (!converts && tp.kind == Type::Kind::Fundamental &&
            tp.fundamental == FundamentalType::Void &&
            is_object_pointer(m.type) &&
            !qualifiers_through_arrays(pointee).without(target_pointee.cv() |
                                                        cv_unaligned))
            converts = true;
        /* [diff.lex]/3: "String literals made const. ... char* p =
           "abc"; // valid in C, invalid in C++": C++03's deprecated
           conversion, clang's extension since C++11 */
        if (!converts && m.string_literal &&
            pointee.unqualified() == target_pointee.unqualified() &&
            !target_pointee.cv()) {
            if (tokens.files.behavior.has(
                    LanguageFeature::ListInitialization)) {
                VTRY(r, extension_used(DiagnosticId::SemaWritableString,
                                       m.string_literal));
            }
            converts = true;
        }
        if (!converts) {
            const struct Type fp = type_table[pointee.unqualified()];
            bool ambiguous = false;
            require_complete(declared_or_none(fp.entity));
            if (fp.kind == Type::Kind::ClassType &&
                tp.kind == Type::Kind::ClassType &&
                entity_table[fp.entity].details().size &&
                !pointee.cv().without(target_pointee.cv() | cv_unaligned) &&
                base_step(class_or_none(pointee), class_of(target_pointee),
                          ambiguous))
                return pointer_to_base(at.first_token(), class_of(pointee),
                                       class_of(target_pointee), to, m);
            /* [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D
               is a complete class type, can be converted to a prvalue of
               type "pointer to cv B", where B is a base class of D": a
               complete class's pointer to that of a class that is none of
               its bases has no conversion (as the implicit conversion
               sequence finds, implicit-conversion-sequence.cpp), and an
               incomplete class's none either */
            if (fp.kind == Type::Kind::ClassType &&
                tp.kind == Type::Kind::ClassType &&
                entity_table[fp.entity].kind == Entity::Kind::ClassType &&
                entity_table[tp.entity].kind == Entity::Kind::ClassType &&
                (!entity_table[fp.entity].details().size ||
                 !base_step(class_or_none(pointee), class_of(target_pointee),
                            ambiguous)))
                return ill_formed(at, rule, "dcl.init");
            /* a function pointer conversion: not analysed yet.  Between other object types (int* to a class
               pointer, an enumeration's to an int's) [conv.ptr] has no
               conversion: libc++'s __has_destroy_v<allocator<node>, T*>
               asks it in a substitution ([temp.deduct]/8) */
            /* [conv.ptr], [conv.fctptr]: two pointers to functions of other
               types (not an exception specification's difference,
               function_pointer_convertible) have no conversion */
            /* (the address of a function written out: a pointer a call's
               explicit template arguments or a deduced pack give a
               parameter is not told apart from it) */
            if (fp.kind == Type::Kind::Function &&
                tp.kind == Type::Kind::Function && m.node &&
                semantics[m.node].kind == SemanticNode::Kind::Address &&
                semantics[semantics[m.node]
                              .as<SemanticNode::Kind::Address>()
                              .operand()]
                        .kind == SemanticNode::Kind::Entity &&
                entity_table[semantics[semantics[m.node]
                                           .as<SemanticNode::Kind::Address>()
                                           .operand()]
                                 .entity_a()]
                        .kind == Entity::Kind::Function)
                return ill_formed(at, rule, "dcl.init");
            /* (a function call's result, std::declval<F *>(): its type is
               the declared one, whatever pointer it is) */
            if (fp.kind == Type::Kind::Function &&
                tp.kind == Type::Kind::Function && m.node) {
                SemanticIndex produced = m.node;
                while (semantics[produced].kind ==
                       SemanticNode::Kind::Conversion)
                    produced = semantics[produced]
                                   .as<SemanticNode::Kind::Conversion>()
                                   .operand();
                if (produced &&
                    semantics[produced].kind == SemanticNode::Kind::Call)
                    return ill_formed(at, rule, "dcl.init");
            }
            /* (a function's name decayed: [conv.func]'s conversion node over
               the entity) */
            if (fp.kind == Type::Kind::Function &&
                tp.kind == Type::Kind::Function && m.node &&
                semantics[m.node].kind == SemanticNode::Kind::Conversion) {
                SemanticIndex operand =
                    semantics[m.node]
                        .as<SemanticNode::Kind::Conversion>()
                        .operand();
                if (operand &&
                    semantics[operand].kind == SemanticNode::Kind::Entity &&
                    semantics[operand].declared_a().entity().kind ==
                        Entity::Kind::Function)
                    return ill_formed(at, rule, "dcl.init");
            }
            if (fp.kind == Type::Kind::Function ||
                tp.kind == Type::Kind::Function ||
                (fp.kind == Type::Kind::ClassType &&
                 tp.kind == Type::Kind::ClassType))
                return not_supported_because(
                    at, "conv.ptr",
                    "a pointer conversion between class, function or "
                    "enumeration pointees");
            return ill_formed(at, rule, "dcl.init");
        }
        bool same = m.type == to;
        m.type = to;
        if (!same)
            converted(m, ConversionKind::Pointer);
        return AnalysisResult::WellFormed;
    }
    /* [conv.ptr]/1: "A null pointer constant is an integer literal with
       value zero or a prvalue of type std::nullptr_t": a constant that is
       not zero is none, in any revision */
    if (is_integral(m.type) && m.evaluation == Constness::Constant &&
        m.value != 0)
        return ill_formed(at, rule, "dcl.init");
    if (is_integral(m.type) && m.evaluation != Constness::NotConstant)
        /* an integral constant expression with value zero: a null pointer
           constant in C++03, clang's extension after */
        return ill_formed(
            at,
            "an integral constant expression used as a null pointer constant",
            "conv.ptr");
    if (from == FundamentalType::None) {
        /* [expr.prim.lambda.closure]/8: a generic lambda without a
           lambda-capture has a conversion function template to pointer to
           function */
        const struct Type source = type_table[m.type.unqualified()];
        if (source.kind == Type::Kind::ClassType && source.entity &&
            entity_table[source.entity].details().lambda &&
            entity_table[source.entity].details().call_operator &&
            entity_table[entity_table[source.entity].details().call_operator]
                    .kind == Entity::Kind::TemplateEntity)
            return generic_closure_conversion(class_of(m.type), to, at, m);
        /* [conv]/1: no standard conversion takes another class type to a
           pointer; a class with conversion functions is not analysed here, and
           [over.best.ics]/4 leaves them to the
           caller */
        const struct Type fc = type_table[m.type.unqualified()];
        if (fc.kind == Type::Kind::ClassType && fc.entity &&
            !has_conversion_functions(class_of(m.type)))
            return ill_formed(at, rule, "dcl.init");
        /* [over.match.conv]/1: nor does a class none of whose conversion
           functions yields what converts to the pointer */
        if (fc.kind == Type::Kind::ClassType && fc.entity) {
            bool several = false, cannot_tell = false;
            const auto found =
                conversion_function_for(m, to, false, several, cannot_tell);
            if (!found && !several && !cannot_tell)
                return ill_formed(at, rule, "dcl.init");
        }
        return not_supported_because(
            at, "conv", "a conversion to pointer from a type with no rules");
    }
    return ill_formed(at, rule, "dcl.init");
}

/* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
   type; the result is the null pointer value of that type"; [conv.mem]/1
   likewise (kind null_member_pointer), whose value analysis does not
   keep */
void SemanticAnalysis::null_pointer_constant_to(ExpressionMeaning &m,
                                                QualifiedType to,
                                                ConversionKind kind)
{
    m.type = to;
    m.zero_literal = false;
    m.value = 0;
    if (kind == ConversionKind::NullMemberPointer)
        m.evaluation = Constness::Unknown;
    else if (m.evaluation == Constness::Unknown)
        m.evaluation = Constness::Constant;
    converted(m, kind);
}

/*
 * [conv]/4: "An expression E appearing in such a context is said to be
 * contextually converted to bool and is well-formed if and only if the
 * declaration bool t(E); is well-formed"
 */
AnalysisResult SemanticAnalysis::contextual_bool(SyntaxRef at,
                                                 ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* bool t(E): direct-initialization, by a conversion function
           ([dcl.init]/17.7) */
        VTRY(conversion,
             conversion_function_call(
                 at, m,
                 QualifiedType::make(
                     type_table.fundamental(FundamentalType::Bool), cv_none),
                 true)
                 .result());
    }
    VTRY_SET(r, operand_value(at, m));
    return implicit_conversion(
        at, m,
        QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                            cv_none),
        true);
}

} // namespace cplusplus
