/*
 * standard-conversions.cpp: [conv] Standard conversions, and [expr.arith.conv]
 * the usual arithmetic conversions, for the types analysis has rules for: the
 * fundamental types, pointers to them and to functions.
 *
 * [conv]/1: "Standard conversions are implicit conversions with built-in
 * meaning."  A conversion here changes an expression_meaning: its type,
 * its value category and, when it is a constant, its value.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

#include <math.h>

namespace cplusplus
{

fundamental_type semantic_analysis::fundamental_of(qualified_type t) const
{
    const struct type record = type_table[t.unqualified()];
    if (record.kind != type::Kind::fundamental)
        return fundamental_type::none;
    return record.fundamental;
}

bool semantic_analysis::is_integral(qualified_type t) const
{
    return fundamental_type_is_integral(fundamental_of(t));
}

bool semantic_analysis::is_floating(qualified_type t) const
{
    /* [ext:gnu_float128] a floating-point type too (its values are not
       folded: fold_binary, expression) */
    fundamental_type f = fundamental_of(t);
    return fundamental_type_is_floating(f) || f == fundamental_type::float128;
}

bool semantic_analysis::is_arithmetic(qualified_type t) const
{
    /* [basic.fundamental]/12: "Integral and floating-point types are
       collectively called arithmetic types." */
    return is_integral(t) || is_floating(t);
}

bool semantic_analysis::is_pointer(qualified_type t) const
{
    return type_table[t.unqualified()].kind == type::Kind::pointer;
}

bool semantic_analysis::is_object_pointer(qualified_type t) const
{
    if (!is_pointer(t))
        return false;
    qualified_type pointee = type_table[t.unqualified()].operand;
    const struct type record = type_table[pointee.unqualified()];
    return record.kind != type::Kind::function &&
           !(record.kind == type::Kind::fundamental &&
             record.fundamental == fundamental_type::void_);
}

/*
 * [basic.lval]/6: "Whenever a glvalue appears as an operand of an operator
 * that expects a prvalue for that operand, the lvalue-to-rvalue,
 * array-to-pointer, or function-to-pointer standard conversions are
 * applied to convert the expression to a prvalue."
 */
analysis_result semantic_analysis::operand_value(SyntaxRef at,
                                                 expression_meaning &m)
{
    if (m.node &&
        semantics[m.node].kind == semantic_node::Kind::bound_member_function)
        /* [expr.ref]/6.3.2: "The expression can be used only as the
           left-hand operand of a member function call." */
        return ill_formed(at,
                          "a non-static member function named by a class "
                          "member access can be used only as the left-hand "
                          "operand of a member function call",
                          "expr.ref");
    if (m.node &&
        semantics[m.node].kind == semantic_node::Kind::member_pointer_access &&
        type_table[m.type.unqualified()].kind == type::Kind::function)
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
    if (m.category == value_category::prvalue)
        return analysis_result::well_formed;
    const struct type record = type_table[m.type.unqualified()];
    constness address = constness::unknown;
    if (m.evaluation == constness::not_constant)
        address = constness::not_constant;
    conversion_kind kind = conversion_kind::lvalue_to_rvalue;
    if (record.kind == type::Kind::array) {
        kind = conversion_kind::array_to_pointer;
        /* [conv.array]/1: "An lvalue or rvalue of type "array of N T" or
           "array of unknown bound of T" can be converted to a prvalue of
           type "pointer to T"." */
        m.type = qualified_type::make(type_table.pointer_to(record.operand),
                                      cv_none);
        m.evaluation = address;
    } else if (record.kind == type::Kind::function) {
        VTRY(named, immediate_function_named(at, m.node));
        kind = conversion_kind::function_to_pointer;
        /* [conv.func]/1: "An lvalue of function type T can be converted to
           a prvalue of type "pointer to T"." */
        m.type = qualified_type::make(type_table.pointer_to(m.type), cv_none);
        m.evaluation = address;
    } else {
        /* [conv.lval]/1: "A glvalue of a non-function, non-array type T can
           be converted to a prvalue. ... If T is a non-class type, the type
           of the prvalue is the cv-unqualified version of T." */
        for (pending_use &u : pending_uses)
            if (u.node == m.node)
                u.read = true;
        constness read = constness::unknown;
        if (m.evaluation == constness::not_constant)
            read = constness::not_constant;
        else if (m.entity &&
                 entity_table[m.entity].kind == entity::Kind::variable) {
            /* [expr.const]/5.8: "an lvalue-to-rvalue conversion unless it
               is applied to a non-volatile glvalue that refers to an object
               that is usable in constant expressions" */
            const entity &e = entity_table[m.entity];
            read = e.usable;
            if (e.usable == constness::constant)
                m.value = e.value;
            if (m.type.cv().has(cv_volatile))
                read = constness::not_constant;
        }
        m.type = qualified_type::make(m.type.unqualified(), cv_none);
        m.evaluation = read;
        /* [ext:clang_atomic] an atomic object's value is of its value
           type (lowered as C's atomic load; a constant's is folded, as
           clang folds a constexpr atomic's) */
        if (record.kind == type::Kind::atomic)
            m.type =
                qualified_type::make(record.operand.unqualified(), cv_none);
    }
    m.category = value_category::prvalue;
    converted(m, kind);
    m.entity = 0;
    /* the pointer a string literal converts to keeps the literal: C++03's
       conversion to a pointer to non-const characters needs it */
    if (record.kind != type::Kind::array)
        m.string_literal = 0;
    m.zero_literal = false;
    return analysis_result::well_formed;
}

namespace
{

/* [conv.rank]/1: the ranks of the integer types after promotion, and of
   those below int */
unsigned integer_rank(fundamental_type t)
{
    switch (t) {
    case fundamental_type::bool_:
        return 0;
    case fundamental_type::char_:
    case fundamental_type::signed_char:
    case fundamental_type::unsigned_char:
    case fundamental_type::char8_t_:
        return 1;
    case fundamental_type::short_int:
    case fundamental_type::unsigned_short_int:
        return 2;
    case fundamental_type::int_:
    case fundamental_type::unsigned_int:
        return 3;
    case fundamental_type::long_int:
    case fundamental_type::unsigned_long_int:
        return 4;
    case fundamental_type::long_long_int:
    case fundamental_type::unsigned_long_long_int:
        return 5;
    /* [conv.rank]/1.3: "The rank of long long int shall be greater than
       the rank of long int"; /1.7 an extended type's rank relative to
       another of the same width is implementation-defined, and wider is
       greater (/1.1 [impl.clang]) */
    case fundamental_type::int128:
    case fundamental_type::unsigned_int128:
        return 6;
    default:
        return 3;
    }
}

fundamental_type unsigned_of(fundamental_type t)
{
    switch (t) {
    case fundamental_type::int_:
        return fundamental_type::unsigned_int;
    case fundamental_type::long_int:
        return fundamental_type::unsigned_long_int;
    case fundamental_type::long_long_int:
        return fundamental_type::unsigned_long_long_int;
    case fundamental_type::int128:
        return fundamental_type::unsigned_int128;
    default:
        return t;
    }
}

/* [conv.prom]: the type an integral type promotes to */
fundamental_type promoted_type(const implementation_defined_behavior &b,
                               fundamental_type t)
{
    switch (t) {
    case fundamental_type::bool_:
        /* [conv.prom]/6: "A prvalue of type bool can be converted to a
           prvalue of type int" */
        return fundamental_type::int_;
    case fundamental_type::char16_t_:
    case fundamental_type::char32_t_:
    case fundamental_type::wchar_t_: {
        /* [conv.prom]/2: "the first of the following types that can
           represent all the values of its underlying type: int, unsigned
           int, long, unsigned long, long long, or unsigned long long" */
        static const auto order = std::to_array<const fundamental_type>({
            fundamental_type::int_,
            fundamental_type::unsigned_int,
            fundamental_type::long_int,
            fundamental_type::unsigned_long_int,
            fundamental_type::long_long_int,
            fundamental_type::unsigned_long_long_int,
        });
        unsigned width = fundamental_type_width(b, t);
        bool is_signed = fundamental_type_is_signed(b, t);
        for (fundamental_type candidate : order) {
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
        if (integer_rank(t) < integer_rank(fundamental_type::int_))
            return fundamental_type::int_;
        return t;
    }
}

} // namespace

fundamental_type semantic_analysis::promotion_of(fundamental_type t) const
{
    return promoted_type(tokens.files.behavior, t);
}

void semantic_analysis::promote(expression_meaning &m)
{
    fundamental_type t = fundamental_of(m.type);
    if (!fundamental_type_is_integral(t))
        return;
    fundamental_type to = integral_promotion(m);
    if (to != t)
        convert_arithmetic(m, to);
}

fundamental_type
semantic_analysis::integral_promotion(const expression_meaning &m) const
{
    fundamental_type t = fundamental_of(m.type);
    if (!fundamental_type_is_integral(t))
        return t;
    fundamental_type to = promoted_type(tokens.files.behavior, t);
    if (m.bit_field_width && t != fundamental_type::bool_) {
        /* [conv.prom]/5: "A prvalue for an integral bit-field can be
           converted to a prvalue of type int if int can represent all the
           values of the bit-field; otherwise, it can be converted to
           unsigned int if unsigned int can represent all the values of the
           bit-field.  If the bit-field is larger yet, no integral promotion
           applies to it." */
        const implementation_defined_behavior &b = tokens.files.behavior;
        unsigned width = m.bit_field_width;
        unsigned int_width = fundamental_type_width(b, fundamental_type::int_);
        bool is_signed = fundamental_type_is_signed(b, t);
        if (width < int_width || (is_signed && width == int_width))
            to = fundamental_type::int_;
        else if (!is_signed && width <= int_width)
            to = fundamental_type::unsigned_int;
        else
            to = t;
    }
    return to;
}

optional<sema::Enum> semantic_analysis::as_enumeration(entity_index e) const
{
    if (entity_table[e].kind != entity::Kind::enumeration)
        return none_value;
    /* const_cast: an Enum is a handle that reads the analysis; only its
       declare, define and abandon write, called from analysis code that is
       not const */
    return sema::Enum(const_cast<semantic_analysis &>(*this), EnumIndex(e));
}

optional<sema::Enum> semantic_analysis::as_enumeration(qualified_type t) const
{
    const struct type &record = type_table[t.unqualified()];
    if (record.kind != type::Kind::enumeration)
        return none_value;
    return as_enumeration(record.entity);
}

optional<sema::Enum> semantic_analysis::enumeration_of(qualified_type t) const
{
    auto found = as_enumeration(t);
    if (found && !found->complete())
        return none_value;
    return found;
}

bool semantic_analysis::scoped_enumeration(qualified_type t) const
{
    auto enumeration = as_enumeration(t);
    return enumeration && enumeration->scoped();
}

bool semantic_analysis::unscoped_enumeration(qualified_type t) const
{
    auto enumeration = as_enumeration(t);
    return enumeration && !enumeration->scoped();
}

/* the value is unchanged: an enumeration's value is kept as its
   underlying type's is */
bool semantic_analysis::enumeration_as_underlying(expression_meaning &m)
{
    auto enumeration = enumeration_of(m.type);
    if (!enumeration)
        return false;
    m.type = qualified_type::make(
        type_table.fundamental(enumeration->underlying()), cv_none);
    m.zero_literal = false;
    converted(m, conversion_kind::integral);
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
bool semantic_analysis::promote_enumeration(expression_meaning &m)
{
    auto enumeration = enumeration_of(m.type);
    if (!enumeration)
        return false;
    const EnumProperties &p = enumeration->properties();
    if (p.scoped)
        return false;
    enumeration_as_underlying(m);
    /* (a fixed one's bit-field promotes as [conv.prom]/5 says) */
    if (p.fixed_underlying)
        promote(m);
    else
        convert_arithmetic(m, p.promoted);
    return true;
}

void semantic_analysis::enumeration_operands(expression_meaning &a,
                                             expression_meaning &b,
                                             bool comparison)
{
    optional<sema::Enum> x = enumeration_of(a.type), y = enumeration_of(b.type);
    if (comparison && x && x == y && scoped_enumeration(a.type)) {
        enumeration_as_underlying(a);
        enumeration_as_underlying(b);
        return;
    }
    promote_enumeration(a);
    promote_enumeration(b);
}

void semantic_analysis::convert_arithmetic(expression_meaning &m,
                                           fundamental_type to)
{
    fundamental_type from = fundamental_of(m.type);
    arithmetic_value(m, to);
    /* a converted value is no bit-field's, of the same type too (a cast
       to the bit-field's type) */
    m.bit_field_width = 0;
    if (from == to)
        return;
    /* ([ext:gnu_float128] a floating-point type here) */
    auto floating = [](fundamental_type f) {
        return fundamental_type_is_floating(f) ||
               f == fundamental_type::float128;
    };
    conversion_kind kind = conversion_kind::integral;
    if (to == fundamental_type::bool_)
        kind = conversion_kind::boolean;
    else if (floating(from) && floating(to))
        kind = conversion_kind::floating;
    else if (floating(from) || floating(to))
        kind = conversion_kind::floating_integral;
    converted(m, kind);
}

void semantic_analysis::arithmetic_value(expression_meaning &m,
                                         fundamental_type to)
{
    const implementation_defined_behavior &b = tokens.files.behavior;
    fundamental_type from = fundamental_of(m.type);
    m.type = qualified_type::make(type_table.fundamental(to), cv_none);
    m.zero_literal = false;
    if (fundamental_type_is_floating(to) || to == fundamental_type::float128)
        m.beyond_integral_constant = true;
    if (m.evaluation != constness::constant || from == to)
        return;
    /* [ext:gnu_float128] its values are not kept */
    if (from == fundamental_type::float128 ||
        to == fundamental_type::float128) {
        m.evaluation = constness::unknown;
        return;
    }
    if ((fundamental_type_is_floating(from) &&
         fundamental_type_is_floating(to) && floating_pragma_here())) {
        /* not evaluated here: a conversion whose rounding a
           pragma may change (to an integer it truncates whatever the mode;
           from an integer: below) */
        m.evaluation = constness::unknown;
        return;
    }
    if (fundamental_type_is_integral(from)) {
        __int128 v = integer_value(b, from, m.value);
        if (fundamental_type_is_integral(to)) {
            /* [conv.integral]/3 */
            if (!integer_kept_exactly(b, to,
                                      static_cast<unsigned __int128>(v))) {
                m.evaluation = constness::unknown;
                return;
            }
            m.value = integer_wrap(b, to, static_cast<unsigned __int128>(v));
            return;
        }
        /* [conv.fpint]/2: "If the value being converted is in the range of
           values that can be represented but the value cannot be
           represented exactly, it is an implementation-defined choice of
           either the next lower or higher representable value": the
           nearest, as the target's conversion instructions round */
        double d;
        if (fundamental_type_is_signed(b, from))
            d = static_cast<double>(static_cast<int64_t>(v));
        else
            d = static_cast<double>(static_cast<uint64_t>(v));
        if (to == fundamental_type::float_) {
            float f;
            if (fundamental_type_is_signed(b, from))
                f = static_cast<float>(static_cast<int64_t>(v));
            else
                f = static_cast<float>(static_cast<uint64_t>(v));
            d = f;
        } else if (to == fundamental_type::float16) {
            d = half_rounded(d);
        }
        /* an inexact value depends on the rounding mode; a long double is
           evaluated only when a double holds it */
        if ((floating_pragma_here() || to == fundamental_type::long_double) &&
            (!isfinite(d) || static_cast<__int128>(d) != v)) {
            m.evaluation = constness::unknown;
            return;
        }
        m.value = floating_kept(d);
        return;
    }
    double d = floating_value(m.value);
    if (to == fundamental_type::bool_) {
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
            !integer_holds(b, to, static_cast<__int128>(t))) {
            m.evaluation = constness::not_constant;
            return;
        }
        if (!integer_kept_exactly(
                b, to,
                static_cast<unsigned __int128>(static_cast<__int128>(t)))) {
            m.evaluation = constness::unknown;
            return;
        }
        m.value = integer_wrap(
            b, to, static_cast<unsigned __int128>(static_cast<__int128>(t)));
        return;
    }
    if (to == fundamental_type::float_) {
        /* [conv.double]/1: "If the source value can be exactly represented
           in the destination type, the result of the conversion is that
           exact representation.  If the source value is between two
           adjacent destination values, the result of the conversion is an
           implementation-defined choice of either of those values.
           Otherwise, the behavior is undefined." (a value beyond float's
           range is the infinity, as clang folds it: no diagnostic) [impl.clang] */
        auto f = static_cast<float>(d);
        m.value = floating_kept(f);
    } else if (to == fundamental_type::float16) {
        m.value = floating_kept(half_rounded(d));
    }
}

namespace
{

/* a floating-point type analysis evaluates in a double: its significand's
   bits (the leading one counted), and the frexp exponents of its largest
   finite and smallest normal values; false for another type */
bool floating_format(fundamental_type t, int &precision, int &max_exponent,
                     int &min_exponent)
{
    switch (t) {
    case fundamental_type::float16:
        precision = 11;
        max_exponent = 16;
        min_exponent = -13;
        return true;
    case fundamental_type::float_:
        precision = 24;
        max_exponent = 128;
        min_exponent = -125;
        return true;
    case fundamental_type::double_:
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
bool semantic_analysis::constant_representable(const expression_meaning &m,
                                               fundamental_type to,
                                               bool &exact) const
{
    const implementation_defined_behavior &b = tokens.files.behavior;
    exact = false;
    if (m.evaluation != constness::constant)
        return false;
    fundamental_type from = fundamental_of(m.type);
    if (fundamental_type_is_integral(from) &&
        fundamental_type_is_integral(to)) {
        exact = integer_holds(b, to, integer_value(b, from, m.value));
        return true;
    }
    int precision = 0, max_exponent = 0, min_exponent = 0;
    if (!floating_format(to, precision, max_exponent, min_exponent))
        return false;
    if (fundamental_type_is_integral(from)) {
        __int128 v = integer_value(b, from, m.value);
        auto magnitude = static_cast<unsigned __int128>(v);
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
fundamental_type
semantic_analysis::usual_arithmetic_conversions(expression_meaning &a,
                                                expression_meaning &b)
{
    const implementation_defined_behavior &behavior = tokens.files.behavior;
    fundamental_type x = fundamental_of(a.type), y = fundamental_of(b.type);
    fundamental_type common = fundamental_type::none;
    /* "If either operand is of type long double, the other shall be
       converted to long double.  Otherwise, if either operand is double,
       the other shall be converted to double.  Otherwise, if either
       operand is float, the other shall be converted to float." */
    /* [ext:gnu_float128] above double (x87's long double and __float128
       together are refused by binary128_conversion, as by clang) */
    if ((x == fundamental_type::float128 || y == fundamental_type::float128) &&
        x != fundamental_type::long_double &&
        y != fundamental_type::long_double)
        common = fundamental_type::float128;
    else if (x == fundamental_type::long_double ||
             y == fundamental_type::long_double)
        common = fundamental_type::long_double;
    else if (x == fundamental_type::double_ || y == fundamental_type::double_)
        common = fundamental_type::double_;
    else if (x == fundamental_type::float_ || y == fundamental_type::float_)
        common = fundamental_type::float_;
    /* [ext:clang_float16] below float: an integer converts to it */
    else if (x == fundamental_type::float16 || y == fundamental_type::float16)
        common = fundamental_type::float16;
    if (common == fundamental_type::none) {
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
            fundamental_type u = x, s = y;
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
bool semantic_analysis::similar(qualified_type a, qualified_type b) const
{
    if (a.unqualified() == b.unqualified())
        return true;
    const struct type x = type_table[a.unqualified()];
    const struct type y = type_table[b.unqualified()];
    if (same_pointer_level(x, y))
        return similar(x.operand, y.operand);
    if (x.kind == type::Kind::array && y.kind == type::Kind::array) {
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
bool semantic_analysis::same_pointer_level(const struct type &x,
                                           const struct type &y) const
{
    if (x.kind == type::Kind::pointer && y.kind == type::Kind::pointer)
        return true;
    return x.kind == type::Kind::pointer_to_member &&
           y.kind == type::Kind::pointer_to_member && x.entity == y.entity;
}

/*
 * [conv.qual]/3: "A prvalue of type T1 can be converted to type T2 if the
 * cv-combined type of T1 and T2 is T2."  The cv-combined type T3 has, at
 * each level j > 0, the union of the cv-qualifiers; an array of unknown
 * bound where either has one; and "if cv3_j or P3_j is different from
 * cv1_j or P1_j, then const is added to every cv3_k for 0 < k < j".  An
 * array's cv-qualifiers are its elements' ([basic.type.qualifier]/3).
 */
bool semantic_analysis::destroyed_temporary(const expression_meaning &m) const
{
    const struct type t = type_table[m.type.unqualified()];
    /* (a call's result is destroyed by lowering: its temporary is the
       call's own) */
    if (m.node && semantics[m.node].kind == semantic_node::Kind::call)
        return false;
    return m.category == value_category::prvalue &&
           t.kind == type::Kind::class_type &&
           entity_table[t.entity].kind == entity::Kind::class_type &&
           entity_table[t.entity].details().destructor;
}

bool semantic_analysis::differ_in_exceptions(qualified_type a,
                                             qualified_type b) const
{
    const struct type x = type_table[a.unqualified()];
    const struct type y = type_table[b.unqualified()];
    if (x.kind != type::Kind::function || y.kind != type::Kind::function ||
        x.non_throwing == y.non_throwing || !(x.operand == y.operand) ||
        x.function_cv != y.function_cv || x.function_ref != y.function_ref ||
        x.variadic != y.variadic || x.parameter_count != y.parameter_count ||
        a.cv() != b.cv())
        return false;
    checked_span<const qualified_type> xp =
        type_table.parameters(a.unqualified());
    checked_span<const qualified_type> yp =
        type_table.parameters(b.unqualified());
    for (uint32_t i = 0; i < x.parameter_count; i++)
        if (!(xp[i] == yp[i]))
            return false;
    return true;
}

/* whether a and b are function types, one noexcept, otherwise the same
   ([conv.fctptr]/1) */
bool semantic_analysis::noexcept_function_pair(qualified_type a,
                                               qualified_type b) const
{
    const struct type x = type_table[a.unqualified()];
    const struct type y = type_table[b.unqualified()];
    if (x.kind != type::Kind::function || y.kind != type::Kind::function)
        return false;
    return x.non_throwing != y.non_throwing && differ_in_exceptions(a, b);
}

bool semantic_analysis::function_pointer_convertible(qualified_type from,
                                                     qualified_type to) const
{
    /* [conv.fctptr]/1: "A prvalue of type "pointer to noexcept function"
       can be converted to a prvalue of type "pointer to function".  The
       result is a pointer to the function." */
    const struct type f0 = type_table[from.unqualified()];
    const struct type t0 = type_table[to.unqualified()];
    if (f0.kind != type::Kind::pointer || t0.kind != type::Kind::pointer)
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
bool semantic_analysis::qualification_convertible(qualified_type from,
                                                  qualified_type to) const
{
    const struct type f0 = type_table[from.unqualified()];
    const struct type t0 = type_table[to.unqualified()];
    if (!same_pointer_level(f0, t0))
        return false;
    qualified_type f = f0.operand, t = t0.operand;
    bool const_above = true;
    for (;;) {
        Qualifiers cvf = f.cv(), cvt = t.cv();
        for (qualified_type e = f;
             type_table[e.unqualified()].kind == type::Kind::array;) {
            e = type_table[e.unqualified()].operand;
            cvf |= e.cv();
        }
        for (qualified_type e = t;
             type_table[e.unqualified()].kind == type::Kind::array;) {
            e = type_table[e.unqualified()].operand;
            cvt |= e.cv();
        }
        if (cvf.without(cvt))
            return false;
        const struct type pf = type_table[f.unqualified()];
        const struct type pt = type_table[t.unqualified()];
        bool level_differs = cvf != cvt, leaf = false;
        if (same_pointer_level(pf, pt)) {
        } else if (pf.kind == type::Kind::array &&
                   pt.kind == type::Kind::array) {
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
        const_above = const_above && cvt.has(cv_const);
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
analysis_result semantic_analysis::implicit_conversion(SyntaxRef at,
                                                       expression_meaning &m,
                                                       qualified_type to,
                                                       bool direct)
{
    const char *rule = "a standard conversion sequence converts the "
                       "initializer expression to the cv-unqualified "
                       "destination type, else the initialization is "
                       "ill-formed";
    to = qualified_type::make(to.unqualified(), cv_none);
    const struct type target = type_table[to.unqualified()];
    if (binary128_conversion(m.type, to))
        return not_supported_because(at, "ext.gnu",
                                     "a conversion involving __float128");
    if (m.type.unqualified() == to.unqualified() &&
        (binary128_or_complex(to) || is_vector_kind(target.kind))) {
        /* the identity: the value is passed on as it is */
        m.type = to;
        return analysis_result::well_formed;
    }
    if (vectors_compatible(m.type, to)) {
        /* [ext:clang_ext_vector_type] a GCC vector and an extended vector
           of the same elements convert to each other: the same bits */
        m.type = to;
        m.evaluation = constness::not_constant;
        m.beyond_integral_constant = true;
        converted(m, conversion_kind::vector_cast);
        return analysis_result::well_formed;
    }
    if (type_table[m.type.unqualified()].kind == type::Kind::enumeration ||
        target.kind == type::Kind::enumeration) {
        if (m.type.unqualified() == to.unqualified()) {
            m.type = to;
            return analysis_result::well_formed;
        }
        auto e = enumeration_of(m.type);
        if (target.kind == type::Kind::enumeration || !e) {
            if (!enumeration_of(to) && target.kind == type::Kind::enumeration)
                return not_supported_because(
                    at, "dcl.enum",
                    "a conversion to an enumeration type that is not known");
            if (!e && type_table[m.type.unqualified()].kind ==
                          type::Kind::enumeration)
                return not_supported_because(
                    at, "dcl.enum",
                    "a conversion from an enumeration type that is not known");
            /* [conv.integral]/1: "A prvalue of an integer type can be
               converted to a prvalue of another integer type.": an
               enumeration is none; no standard conversion makes one */
            if (fundamental_of(m.type) == fundamental_type::none &&
                !is_pointer(m.type) &&
                type_table[m.type.unqualified()].kind !=
                    type::Kind::enumeration &&
                type_table[m.type.unqualified()].kind != type::Kind::class_type)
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
        if (target.kind == type::Kind::pointer ||
            target.kind == type::Kind::pointer_to_member)
            return ill_formed(at,
                              "no standard conversion converts an "
                              "enumeration to a pointer",
                              "conv");
        if (target.kind != type::Kind::fundamental)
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
    fundamental_type from = fundamental_of(m.type);
    if (target.kind == type::Kind::fundamental) {
        if (type_table[m.type.unqualified()].kind == type::Kind::class_type) {
            /* [conv]/1: the standard conversions are those of [conv.*];
               none takes a class type to an arithmetic, bool or
               std::nullptr_t type, and [over.best.ics]/4 leaves the
               user-defined ones to the caller (a conversion function is
               not analysed here) */
            return ill_formed(at, rule, "dcl.init");
        }
        fundamental_type t = target.fundamental;
        if (fundamental_type_is_integral(t) ||
            fundamental_type_is_floating(t) ||
            t == fundamental_type::float128) {
            if (is_arithmetic(m.type)) {
                convert_arithmetic(m, t);
                return analysis_result::well_formed;
            }
            if (t == fundamental_type::bool_ &&
                (is_pointer(m.type) || is_member_pointer(m.type))) {
                /* [conv.bool]/1: "A prvalue of arithmetic, unscoped
                   enumeration, pointer, or pointer-to-member type can be
                   converted to a prvalue of type bool." */
                m.type = to;
                if (m.evaluation == constness::constant)
                    m.evaluation = constness::unknown;
                converted(m, conversion_kind::boolean);
                return analysis_result::well_formed;
            }
            if (t == fundamental_type::bool_ &&
                from == fundamental_type::std_nullptr_t && direct) {
                /* [dcl.init]/17.8: "if the initialization is
                   direct-initialization, the source type is std::nullptr_t,
                   and the destination type is bool, the initial value of
                   the object being initialized is false" */
                m.type = to;
                m.value = 0;
                converted(m, conversion_kind::boolean);
                return analysis_result::well_formed;
            }
            if (from == fundamental_type::none &&
                type_table[m.type.unqualified()].kind != type::Kind::pointer)
                return not_supported_because(
                    at, "conv",
                    "an arithmetic or bool conversion from an unhandled type");
            return ill_formed(at, rule, "dcl.init");
        }
        if (t == fundamental_type::std_nullptr_t) {
            /* [conv.ptr]/1: "A null pointer constant of integral type can
               be converted to a prvalue of type std::nullptr_t." */
            if (from == fundamental_type::std_nullptr_t || m.zero_literal) {
                bool same = from == fundamental_type::std_nullptr_t;
                m.type = to;
                m.zero_literal = false;
                if (!same)
                    converted(m, conversion_kind::null_pointer);
                return analysis_result::well_formed;
            }
            if (is_integral(m.type) && m.evaluation != constness::not_constant)
                return not_supported_because(at, "conv.ptr",
                                             "a non-constant-folded integer "
                                             "converted to std::nullptr_t");
            if (from == fundamental_type::none &&
                type_table[m.type.unqualified()].kind != type::Kind::pointer)
                return not_supported_because(
                    at, "conv",
                    "a conversion to std::nullptr_t from an unhandled type");
            return ill_formed(at, rule, "dcl.init");
        }
        /* __bf16 takes no arithmetic conversion; its own value is kept */
        if (t == fundamental_type::bfloat16 &&
            from == fundamental_type::bfloat16) {
            m.type = to;
            return analysis_result::well_formed;
        }
        return not_supported_because(
            at, "conv", "a conversion to a fundamental type that has no rules");
    }
    bool handled = false;
    analysis_result member = member_pointer_conversion(at, m, to, handled);
    if (handled || member != analysis_result::well_formed)
        return member;
    if (target.kind != type::Kind::pointer)
        return not_supported_because(
            at, "conv", "a conversion to a target type that has no rules");
    /* [conv.ptr]/1: "A null pointer constant is an integer literal with
       value zero or a prvalue of type std::nullptr_t.  A null pointer
       constant can be converted to a pointer type" */
    if (m.zero_literal || from == fundamental_type::std_nullptr_t) {
        null_pointer_constant_to(m, to, conversion_kind::null_pointer);
        return analysis_result::well_formed;
    }
    if (is_pointer(m.type)) {
        qualified_type pointee = type_table[m.type.unqualified()].operand;
        qualified_type target_pointee = target.operand;
        bool converts = m.type.unqualified() == to.unqualified() ||
                        qualification_convertible(m.type, to) ||
                        function_pointer_convertible(m.type, to);
        /* [conv.ptr]/2: "A prvalue of type "pointer to cv T", where T is
           an object type, can be converted to a prvalue of type "pointer
           to cv void"", then a qualification conversion */
        const struct type tp = type_table[target_pointee.unqualified()];
        if (!converts && tp.kind == type::Kind::fundamental &&
            tp.fundamental == fundamental_type::void_ &&
            is_object_pointer(m.type) &&
            !pointee.cv().without(target_pointee.cv()))
            converts = true;
        /* [diff.lex]/3: "String literals made const. ... char* p =
           "abc"; // valid in C, invalid in C++": C++03's deprecated
           conversion, clang's extension since C++11 */
        if (!converts && m.string_literal &&
            pointee.unqualified() == target_pointee.unqualified() &&
            !target_pointee.cv()) {
            if (tokens.files.behavior.has(
                    language_feature::list_initialization)) {
                VTRY(r, extension_used(diagnostic_id::sema_writable_string,
                                       m.string_literal));
            }
            converts = true;
        }
        if (!converts) {
            const struct type fp = type_table[pointee.unqualified()];
            bool ambiguous = false;
            require_complete(fp.entity);
            if (fp.kind == type::Kind::class_type &&
                tp.kind == type::Kind::class_type &&
                entity_table[fp.entity].details().size &&
                !pointee.cv().without(target_pointee.cv()) &&
                base_step(fp.entity, tp.entity, ambiguous))
                return pointer_to_base(at.first_token(), fp.entity, tp.entity,
                                       to, m);
            /* [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D
               is a complete class type, can be converted to a prvalue of
               type "pointer to cv B", where B is a base class of D": a
               complete class's pointer to that of a class that is none of
               its bases has no conversion (as the implicit conversion
               sequence finds, implicit-conversion-sequence.cpp) */
            if (fp.kind == type::Kind::class_type &&
                tp.kind == type::Kind::class_type &&
                entity_table[fp.entity].kind == entity::Kind::class_type &&
                entity_table[tp.entity].kind == entity::Kind::class_type &&
                entity_table[fp.entity].details().size &&
                !base_step(fp.entity, tp.entity, ambiguous))
                return ill_formed(at, rule, "dcl.init");
            /* a function pointer conversion, or between classes one of
               which is not complete (whose bases are not known): not
               analysed yet.  Between other object types (int* to a class
               pointer, an enumeration's to an int's) [conv.ptr] has no
               conversion: libc++'s __has_destroy_v<allocator<node>, T*>
               asks it in a substitution ([temp.deduct]/8) */
            /* [conv.ptr], [conv.fctptr]: two pointers to functions of other
               types (not an exception specification's difference,
               function_pointer_convertible) have no conversion */
            /* (the address of a function written out: a pointer a call's
               explicit template arguments or a deduced pack give a
               parameter is not told apart from it) */
            if (fp.kind == type::Kind::function &&
                tp.kind == type::Kind::function && m.node &&
                semantics[m.node].kind == semantic_node::Kind::address &&
                semantics[semantics[m.node].a].kind ==
                    semantic_node::Kind::entity &&
                entity_table[semantics[semantics[m.node].a].entity_a()].kind ==
                    entity::Kind::function)
                return ill_formed(at, rule, "dcl.init");
            if (fp.kind == type::Kind::function ||
                tp.kind == type::Kind::function ||
                (fp.kind == type::Kind::class_type &&
                 tp.kind == type::Kind::class_type))
                return not_supported_because(
                    at, "conv.ptr",
                    "a pointer conversion between class, function or "
                    "enumeration pointees");
            return ill_formed(at, rule, "dcl.init");
        }
        bool same = m.type == to;
        m.type = to;
        if (!same)
            converted(m, conversion_kind::pointer);
        return analysis_result::well_formed;
    }
    /* [conv.ptr]/1: "A null pointer constant is an integer literal with
       value zero or a prvalue of type std::nullptr_t": a constant that is
       not zero is none, in any revision */
    if (is_integral(m.type) && m.evaluation == constness::constant &&
        m.value != 0)
        return ill_formed(at, rule, "dcl.init");
    if (is_integral(m.type) && m.evaluation != constness::not_constant)
        /* an integral constant expression with value zero: a null pointer
           constant in C++03, clang's extension after */
        return ill_formed(
            at,
            "an integral constant expression used as a null pointer constant",
            "conv.ptr");
    if (from == fundamental_type::none) {
        /* [expr.prim.lambda.closure]/8: a generic lambda without a
           lambda-capture has a conversion function template to pointer to
           function */
        const struct type source = type_table[m.type.unqualified()];
        if (source.kind == type::Kind::class_type && source.entity &&
            entity_table[source.entity].details().lambda &&
            entity_table[source.entity].details().call_operator &&
            entity_table[entity_table[source.entity].details().call_operator]
                    .kind == entity::Kind::template_entity)
            return generic_closure_conversion(source.entity, to, at, m);
        /* [conv]/1: no standard conversion takes another class type to a
           pointer; a class with conversion functions is not analysed here, and
           [over.best.ics]/4 leaves them to the
           caller */
        const struct type fc = type_table[m.type.unqualified()];
        if (fc.kind == type::Kind::class_type && fc.entity &&
            !has_conversion_functions(fc.entity))
            return ill_formed(at, rule, "dcl.init");
        /* [over.match.conv]/1: nor does a class none of whose conversion
           functions yields what converts to the pointer */
        if (fc.kind == type::Kind::class_type && fc.entity) {
            bool several = false, cannot_tell = false;
            entity_index found =
                conversion_function_for(m, to, false, several, cannot_tell);
            /* ([temp.deduct.conv]/6's deductions of a pointer are not all
               made here) */
            if (!found && !several && !cannot_tell &&
                (!has_conversion_function_templates(fc.entity) ||
                 conversion_templates_yield_classes(fc.entity)))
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
void semantic_analysis::null_pointer_constant_to(expression_meaning &m,
                                                 qualified_type to,
                                                 conversion_kind kind)
{
    m.type = to;
    m.zero_literal = false;
    m.value = 0;
    if (kind == conversion_kind::null_member_pointer)
        m.evaluation = constness::unknown;
    else if (m.evaluation == constness::unknown)
        m.evaluation = constness::constant;
    converted(m, kind);
}

/*
 * [conv]/4: "An expression E appearing in such a context is said to be
 * contextually converted to bool and is well-formed if and only if the
 * declaration bool t(E); is well-formed"
 */
analysis_result semantic_analysis::contextual_bool(SyntaxRef at,
                                                   expression_meaning &m)
{
    analysis_result r = analysis_result::well_formed;
    if (type_table[m.type.unqualified()].kind == type::Kind::class_type) {
        /* bool t(E): direct-initialization, by a conversion function
           ([dcl.init]/17.7) */
        VTRY(conversion,
             conversion_function_call(
                 at, m,
                 qualified_type::make(
                     type_table.fundamental(fundamental_type::bool_), cv_none),
                 true)
                 .result());
    }
    VTRY_SET(r, operand_value(at, m));
    return implicit_conversion(
        at, m,
        qualified_type::make(type_table.fundamental(fundamental_type::bool_),
                             cv_none),
        true);
}

} // namespace cplusplus
