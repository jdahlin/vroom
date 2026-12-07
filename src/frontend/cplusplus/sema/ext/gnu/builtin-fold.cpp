/*
 * builtin-fold.cpp: [ext:gnu_library_builtins] the builtins a constant
 * expression evaluates, as clang's ExprConstant.cpp does: the bit
 * operations, the overflow builtins, the classifications of floating
 * values and the string and memory functions on arrays of constant
 * objects.  evaluate_call looks the builtin up in the registry
 * (builtin-registry.cpp) and calls evaluate_builtin_fold; a call whose
 * arguments are not constants, or that clang does not fold, is not a
 * constant expression.
 */
#include <array>
#include <bit>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include <math.h>

namespace cplusplus
{

/* the width in bits of an integer type, a bool's being its byte */
static unsigned integer_bits(const implementation_defined_behavior &b,
                             fundamental_type f)
{
    if (f == fundamental_type::bool_)
        return 8;
    return fundamental_type_width(b, f);
}

/* the operation of frontend/builtin-fold.h that a registry row's number
   names */
static int shared_integer_operation(builtin_integer_op op)
{
    switch (op) {
    case builtin_integer_op::clz:
        return vfold_clz;
    case builtin_integer_op::ctz:
        return vfold_ctz;
    case builtin_integer_op::popcount:
        return vfold_popcount;
    case builtin_integer_op::ffs:
        return vfold_ffs;
    case builtin_integer_op::parity:
        return vfold_parity;
    case builtin_integer_op::clrsb:
        return vfold_clrsb;
    case builtin_integer_op::bswap:
        return vfold_bswap;
    case builtin_integer_op::bitreverse:
        return vfold_bitreverse;
    case builtin_integer_op::rotate_left:
        return vfold_rotate_left;
    case builtin_integer_op::rotate_right:
        return vfold_rotate_right;
    case builtin_integer_op::absolute:
        return vfold_absolute;
    case builtin_integer_op::expect:
        return vfold_expect;
    }
    return vfold_none;
}

/* [expr.const]: the integer builtins, on the first argument's width */
constness semantic_analysis::evaluate_integer_builtin(
    constant_evaluation &state, const gnu_builtin &b, const semantic_node &call,
    constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    std::array<constant_value, 2> x;
    for (uint32_t i = 0; i < call.count && i < 2; i++) {
        constness c = evaluate_node(state, items[i], x[i]);
        if (c != constness::constant)
            return c;
        if (x[i].kind != constant_value::Kind::integer)
            return constness::unknown;
    }
    fundamental_type f = fundamental_of(semantics[items[0]].type);
    if (f == fundamental_type::none)
        return constness::unknown;
    unsigned width = integer_bits(tokens.files.behavior, f);
    unsigned __int128 result = 0;
    int operation =
        shared_integer_operation(static_cast<builtin_integer_op>(b.which));
    switch (operation) {
    case vfold_rotate_left:
    case vfold_rotate_right:
        if (call.count != 2)
            return constness::unknown;
        result = vfold_rotate(x[0].integer, width, x[1].integer,
                              operation == vfold_rotate_right);
        break;
    case vfold_expect:
        result = x[0].integer;
        break;
    default:
        /* clang: "__builtin_clz(0)" is not a constant (undefined) */
        if (!vfold_integer(operation, x[0].integer, width, &result))
            return constness::not_constant;
        break;
    }
    fundamental_type r = fundamental_of(call.type);
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    v.integer = integer_wrap(tokens.files.behavior, r, result);
    return constness::constant;
}

/* a floating value of a float argument kept as the double it converts to */
static bool is_single(fundamental_type f)
{
    return f == fundamental_type::float_;
}

/* the classes of fpclassify, in clang's order of its five arguments */
enum class FpClass : uint8_t { nan, infinite, normal, subnormal, zero };

static FpClass classify_floating_value(double d, bool single)
{
    if (isnan(d))
        return FpClass::nan;
    if (isinf(d))
        return FpClass::infinite;
    if (d == 0)
        return FpClass::zero;
    double least = 2.2250738585072014e-308;
    if (single)
        least = 1.17549435082228750797e-38;
    if (fabs(d) < least)
        return FpClass::subnormal;
    return FpClass::normal;
}

constness semantic_analysis::evaluate_floating_classification(
    constant_evaluation &state, const gnu_builtin &b, const semantic_node &call,
    constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    uint32_t last = call.count - 1;
    std::array<constant_value, 2> x;
    /* fpclassify's five leading arguments are the classes' values */
    uint32_t first = 0;
    if (static_cast<builtin_float_op>(b.which) == builtin_float_op::fpclassify)
        first = 5;
    uint32_t operands = call.count - first;
    if (operands < 1 || operands > 2)
        return constness::unknown;
    (void)last;
    bool single = true;
    for (uint32_t i = 0; i < operands; i++) {
        constness c = evaluate_node(state, items[first + i], x[i]);
        if (c != constness::constant)
            return c;
        fundamental_type f = fundamental_of(semantics[items[first + i]].type);
        if (!fundamental_type_is_floating(f) &&
            !fundamental_type_is_integral(f))
            return constness::unknown;
        if (!is_single(f))
            single = false;
        if (x[i].kind == constant_value::Kind::integer)
            x[i].floating =
                static_cast<double>(static_cast<__int128>(x[i].integer));
        else if (x[i].kind != constant_value::Kind::floating)
            return constness::unknown;
    }
    double a = x[0].floating, c2 = x[1].floating;
    FpClass k = classify_floating_value(a, single);
    bool unordered = isnan(a) || isnan(c2);
    long result = 0;
    switch (static_cast<builtin_float_op>(b.which)) {
    case builtin_float_op::isnan:
        result = k == FpClass::nan;
        break;
    case builtin_float_op::isinf:
        result = k == FpClass::infinite;
        break;
    case builtin_float_op::isfinite:
        result = k != FpClass::nan && k != FpClass::infinite;
        break;
    case builtin_float_op::isnormal:
        result = k == FpClass::normal;
        break;
    case builtin_float_op::signbit:
        result = signbit(a) != 0;
        break;
    case builtin_float_op::isinf_sign:
        if (k == FpClass::infinite)
            result = 1;
        if (k == FpClass::infinite && signbit(a))
            result = -1;
        break;
    case builtin_float_op::fpclassify: {
        /* the argument of the class: nan, infinite, normal, subnormal,
           zero */
        constant_value chosen;
        constness c =
            evaluate_node(state, items[std::to_underlying(k)], chosen);
        if (c != constness::constant)
            return c;
        v = chosen;
        return constness::constant;
    }
    case builtin_float_op::isgreater:
        result = !unordered && a > c2;
        break;
    case builtin_float_op::isgreaterequal:
        result = !unordered && a >= c2;
        break;
    case builtin_float_op::isless:
        result = !unordered && a < c2;
        break;
    case builtin_float_op::islessequal:
        result = !unordered && a <= c2;
        break;
    case builtin_float_op::islessgreater:
        result = !unordered && a != c2;
        break;
    case builtin_float_op::isunordered:
        result = unordered;
        break;
    case builtin_float_op::iszero:
        result = k == FpClass::zero;
        break;
    case builtin_float_op::issubnormal:
        result = k == FpClass::subnormal;
        break;
    case builtin_float_op::isfpclass: {
        /* LLVM's FPClassTest bits: signalling and quiet NaN, then negative
           infinity, normal, subnormal, zero and the positive ones; a NaN
           is signalling when the quiet bit of its double is clear */
        auto bits = std::bit_cast<uint64_t>(a);
        bool negative = (bits >> 63) != 0;
        unsigned selected = 0;
        switch (k) {
        case FpClass::nan:
            selected = 1;
            if ((bits >> 51) & 1)
                selected = 2;
            break;
        case FpClass::infinite:
            selected = 0x200;
            if (negative)
                selected = 0x4;
            break;
        case FpClass::normal:
            selected = 0x100;
            if (negative)
                selected = 0x8;
            break;
        case FpClass::subnormal:
            selected = 0x80;
            if (negative)
                selected = 0x10;
            break;
        case FpClass::zero:
            selected = 0x40;
            if (negative)
                selected = 0x20;
            break;
        }
        result = (static_cast<unsigned>(c2) & selected) != 0;
        break;
    }
    case builtin_float_op::fabs:
        v = constant_value();
        v.kind = constant_value::Kind::floating;
        v.floating = fabs(a);
        return constness::constant;
    case builtin_float_op::copysign:
        v = constant_value();
        v.kind = constant_value::Kind::floating;
        v.floating = copysign(a, c2);
        return constness::constant;
    }
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    v.integer = static_cast<unsigned __int128>(static_cast<__int128>(result));
    return constness::constant;
}

/*
 * The string and memory builtins on a pointer into an array of constant
 * objects ([expr.const]; clang's ExprConstant.cpp, evaluating strlen,
 * strcmp, strncmp, memcmp, memchr, __builtin_char_memchr and the wide
 * forms): the element values are the array's, an access past the end is not
 * a constant expression.
 */
constness semantic_analysis::evaluate_string_builtin(constant_evaluation &state,
                                                     const gnu_builtin &b,
                                                     const semantic_node &call,
                                                     constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    /* (memcmp and memchr take void pointers: the pointer is the argument
       before the conversions to void and from a more cv-qualified type,
       which is the same address, and its type tells the elements') */
    std::array<uint32_t, 3> nodes = {0, 0, 0};
    std::array<constant_value, 3> x;
    for (uint32_t i = 0; i < call.count && i < 3; i++) {
        nodes[i] = items[i];
        while (semantics[nodes[i]].kind == semantic_node::Kind::conversion &&
               (static_cast<conversion_kind>(semantics[nodes[i]].op) ==
                    conversion_kind::pointer ||
                static_cast<conversion_kind>(semantics[nodes[i]].op) ==
                    conversion_kind::qualification_cast))
            nodes[i] = semantics[nodes[i]].a;
        constness c = evaluate_node(state, nodes[i], x[i]);
        if (c != constness::constant)
            return c;
    }
    auto op = static_cast<builtin_string_op>(b.which);
    auto element_at = [&state](const constant_value &pointer, uint64_t i,
                               uint64_t &value) {
        if (!pointer.count || !pointer.extent ||
            pointer.offset + i >= pointer.extent)
            return false;
        /* an array the evaluation holds no values of (a variable that is
           not constexpr) has its extent but a base past every element
           (evaluate_array_pointer): nothing to read */
        const uint64_t at = pointer.base + pointer.offset + i;
        /* (an indeterminate element, a bit-cast's padding, has no
           value to read) */
        if (at >= state.elements.size() ||
            state.elements[at].kind == constant_value::Kind::none)
            return false;
        value = static_cast<uint64_t>(state.elements[at].integer);
        return true;
    };
    qualified_type from = semantics[nodes[0]].type;
    qualified_type element;
    if (is_pointer(from))
        element = type_table[from.unqualified()].operand;
    else
        return constness::unknown;
    fundamental_type f = fundamental_of(element);
    if (f == fundamental_type::none)
        return constness::unknown;
    unsigned width = integer_bits(tokens.files.behavior, f);
    bool narrow = op != builtin_string_op::wcslen &&
                  op != builtin_string_op::wmemcmp &&
                  op != builtin_string_op::wmemchr;
    if (narrow && width != 8)
        return constness::unknown;
    uint64_t mask = ~static_cast<uint64_t>(0);
    if (width < 64)
        mask = (static_cast<uint64_t>(1) << width) - 1;
    bool wide_signed = fundamental_type_is_signed(tokens.files.behavior, f);
    auto signed_value = [&](uint64_t u) -> int64_t {
        u &= mask;
        if (!narrow && wide_signed && width < 64 && (u >> (width - 1)))
            return static_cast<int64_t>(u | ~mask);
        return static_cast<int64_t>(u);
    };
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    if (op == builtin_string_op::strlen || op == builtin_string_op::wcslen) {
        uint64_t n = 0, e = 0;
        for (;; n++) {
            if (!element_at(x[0], n, e))
                return constness::not_constant;
            if ((e & mask) == 0)
                break;
        }
        v.integer = n;
        return constness::constant;
    }
    if (op == builtin_string_op::strcmp || op == builtin_string_op::strncmp) {
        uint64_t limit = ~static_cast<uint64_t>(0);
        if (op == builtin_string_op::strncmp)
            limit = static_cast<uint64_t>(x[2].integer);
        for (uint64_t n = 0; n < limit; n++) {
            uint64_t a = 0, c = 0;
            if (!element_at(x[0], n, a) || !element_at(x[1], n, c))
                return constness::not_constant;
            if ((a & mask) != (c & mask)) {
                int sign = 1;
                if ((a & mask) < (c & mask))
                    sign = -1;
                v.integer =
                    static_cast<unsigned __int128>(static_cast<__int128>(sign));
                return constness::constant;
            }
            if ((a & mask) == 0)
                break;
        }
        v.integer = 0;
        return constness::constant;
    }
    if (op == builtin_string_op::memcmp || op == builtin_string_op::wmemcmp) {
        auto limit = static_cast<uint64_t>(x[2].integer);
        for (uint64_t n = 0; n < limit; n++) {
            uint64_t a = 0, c = 0;
            if (!element_at(x[0], n, a) || !element_at(x[1], n, c))
                return constness::not_constant;
            int64_t l = signed_value(a), r = signed_value(c);
            if (l != r) {
                int sign = 1;
                if (l < r)
                    sign = -1;
                v.integer =
                    static_cast<unsigned __int128>(static_cast<__int128>(sign));
                return constness::constant;
            }
        }
        v.integer = 0;
        return constness::constant;
    }
    /* memchr, __builtin_char_memchr, wmemchr: the pointer to the first
       element equal to the value, null if none in the first n */
    uint64_t wanted = static_cast<uint64_t>(x[1].integer) & mask;
    auto limit = static_cast<uint64_t>(x[2].integer);
    for (uint64_t n = 0; n < limit; n++) {
        uint64_t e = 0;
        if (!element_at(x[0], n, e))
            return constness::not_constant;
        if ((e & mask) == wanted)
            return offset_pointer(x[0], static_cast<__int128>(n), v);
    }
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    return constness::constant;
}

/*
 * __builtin_classify_type (e): the class number of the type of e, which is
 * not evaluated (GCC's type_class values, clang's): 0 void, 1 an integer
 * type, 3 an enumeration, 4 bool, 5 a pointer, array or function, 8 a
 * floating type, 12 a class, 13 a union.  A type this front end has no
 * number for yet is not a constant.
 */
constness
semantic_analysis::evaluate_classify_type_builtin(const semantic_node &call,
                                                  constant_value &v)
{
    if (call.count != 1)
        return constness::unknown;
    qualified_type t = semantics[semantics.items(call.first)[0]].type;
    const struct type &r = type_table[t.unqualified()];
    int number = -1;
    switch (r.kind) {
    case type::Kind::fundamental: {
        fundamental_type f = fundamental_of(t);
        if (f == fundamental_type::void_)
            number = 0;
        else if (f == fundamental_type::bool_)
            number = 4;
        else if (fundamental_type_is_floating(f))
            number = 8;
        else if (fundamental_type_is_integral(f))
            number = 1;
        break;
    }
    case type::Kind::enumeration:
        number = 3;
        break;
    case type::Kind::pointer:
    case type::Kind::array:
    case type::Kind::function:
        number = 5;
        break;
    case type::Kind::class_type:
        number = 12;
        if (entity_table[r.entity].union_)
            number = 13;
        break;
    default:
        break;
    }
    if (number < 0)
        return constness::unknown;
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    v.integer = static_cast<unsigned __int128>(number);
    return constness::constant;
}

/* whether evaluating the expression n changes nothing: names, constants
   and the operators that only compute (no assignment, increment or call) */
bool semantic_analysis::effect_free(uint32_t n) const
{
    const semantic_node &x = semantics[n];
    switch (x.kind) {
    case semantic_node::Kind::constant:
    case semantic_node::Kind::string_literal:
    case semantic_node::Kind::entity:
    case semantic_node::Kind::zero:
        return true;
    case semantic_node::Kind::conversion:
    case semantic_node::Kind::unary:
    case semantic_node::Kind::address:
    case semantic_node::Kind::indirection:
    case semantic_node::Kind::member:
        return effect_free(x.a);
    case semantic_node::Kind::binary:
    case semantic_node::Kind::subscript:
    case semantic_node::Kind::logical_and:
    case semantic_node::Kind::logical_or:
    case semantic_node::Kind::comma:
        return effect_free(x.a) && effect_free(x.b);
    case semantic_node::Kind::conditional:
        return effect_free(x.a) && effect_free(x.b) && effect_free(x.c);
    default:
        return false;
    }
}

bool semantic_analysis::reads_a_value(uint32_t n) const
{
    if (!n)
        return false;
    const semantic_node &x = semantics[n];
    switch (x.kind) {
    case semantic_node::Kind::conversion:
        if (static_cast<conversion_kind>(x.op) ==
                conversion_kind::lvalue_to_rvalue &&
            !semantics[x.a].type.cv().has(cv_const))
            return true;
        return reads_a_value(x.a);
    case semantic_node::Kind::unary:
    case semantic_node::Kind::address:
    case semantic_node::Kind::indirection:
    case semantic_node::Kind::member:
        return reads_a_value(x.a);
    case semantic_node::Kind::binary:
    case semantic_node::Kind::subscript:
    case semantic_node::Kind::logical_and:
    case semantic_node::Kind::logical_or:
    case semantic_node::Kind::comma:
        return reads_a_value(x.a) || reads_a_value(x.b);
    case semantic_node::Kind::conditional:
        return reads_a_value(x.a) || reads_a_value(x.b) || reads_a_value(x.c);
    default:
        return false;
    }
}

/*
 * __builtin_object_size (p, type) as clang's ExprConstant.cpp answers it:
 * the bytes from the pointer to the end of the variable it points into
 * (types 0 and 2) or of the array whose element it points to (types 1 and
 * 3; the variable for a pointer to it), 0 past it; a string literal has
 * the closest-subobject types only.  Any other call is not a constant
 * here.
 */
constness
semantic_analysis::evaluate_object_size_builtin(constant_evaluation &state,
                                                const semantic_node &call,
                                                bool dynamic, constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    if (call.count != 2)
        return constness::unknown;
    /* (the pointer as written, before the conversion to const void *) */
    uint32_t node = items[0];
    while (semantics[node].kind == semantic_node::Kind::conversion &&
           (static_cast<conversion_kind>(semantics[node].op) ==
                conversion_kind::pointer ||
            static_cast<conversion_kind>(semantics[node].op) ==
                conversion_kind::qualification_cast))
        node = semantics[node].a;
    /* [impl.clang] the operand is not evaluated for its effects: clang
       finds the object while ignoring them (here: the right operand of a
       comma; another operand with an effect has no answer) */
    bool skipped = false;
    while (!effect_free(node) &&
           semantics[node].kind == semantic_node::Kind::comma) {
        node = semantics[node].b;
        skipped = true;
    }
    constant_value pointer, type;
    if (!effect_free(node)) {
        /* [ext:gnu_library_builtins] of a pointer into what a call
           returned: one the evaluation can run designates its object, as
           below; of another, clang's answer is the unknown size,
           "(size_t)-1" for the maximum estimates (types 0 and 1), 0 for
           the minimum ones (2 and 3); __builtin_dynamic_object_size is
           left unanswered */
        uint32_t root = node;
        while (semantics[root].kind == semantic_node::Kind::conversion ||
               semantics[root].kind == semantic_node::Kind::address ||
               semantics[root].kind == semantic_node::Kind::member ||
               semantics[root].kind == semantic_node::Kind::indirection ||
               semantics[root].kind == semantic_node::Kind::subscript)
            root = semantics[root].a;
        if (dynamic || semantics[root].kind != semantic_node::Kind::call)
            return constness::unknown;
        /* (the run below is in the caller's evaluation, which the operand
           must not change: only a free function of no arguments, which
           reaches none of the caller's objects, is run or answered) */
        uint32_t callee = semantics[root].a;
        if (semantics[callee].kind == semantic_node::Kind::conversion)
            callee = semantics[callee].a;
        if (semantics[root].b || semantics[root].count ||
            semantics[callee].kind != semantic_node::Kind::entity)
            return constness::unknown;
        if (evaluate_node(state, node, pointer) != constness::constant) {
            constant_value which;
            if (evaluate_node(state, items[1], which) != constness::constant ||
                which.kind != constant_value::Kind::integer ||
                which.integer > 3)
                return constness::unknown;
            v = constant_value();
            v.kind = constant_value::Kind::integer;
            if (!(which.integer & 2))
                v.integer = ~uint64_t{0};
            return constness::constant;
        }
    }
    /* (a value read after the skipped effects may be one they changed:
       clang's answer is then the unknown size, -1 for types 0 and 1, 0 for
       2 and 3) */
    if (skipped && reads_a_value(node)) {
        constness t = evaluate_node(state, items[1], type);
        if (t != constness::constant)
            return t;
        if (type.kind != constant_value::Kind::integer)
            return constness::unknown;
        v = constant_value();
        v.kind = constant_value::Kind::integer;
        v.integer = 0;
        if (type.integer < 2)
            v.integer = ~uint64_t{0};
        return constness::constant;
    }
    constness c = evaluate_node(state, node, pointer);
    /* (the pointer is not evaluated for its value, as clang's: a pointer
       that is no constant makes the answer one the compiler does not know,
       not a program that is not constant) */
    if (c == constness::not_constant)
        return constness::unknown;
    if (c != constness::constant)
        return c;
    c = evaluate_node(state, items[1], type);
    if (c != constness::constant)
        return c;
    qualified_type from = semantics[node].type;
    if (pointer.kind != constant_value::Kind::pointer ||
        type.kind != constant_value::Kind::integer || !pointer.count ||
        !is_pointer(from))
        return constness::unknown;
    bool closest = type.integer & 1;
    uint64_t offset = 0, step = 0, end = 0;
    if (entity_index e = pointed_variable(state, pointer, offset, step)) {
        end = size_of_type(entity_table[e].type);
        if (closest && pointer.extent && pointer.offset <= pointer.extent &&
            step < end)
            end = offset + (pointer.extent - pointer.offset) * step;
    } else if (pointer.literal && pointer.extent && closest) {
        /* (clang folds the closest-subobject types 1 and 3 of a literal;
           the whole-object types 0 and 2 it leaves to run time) */
        fundamental_type f =
            fundamental_of(type_table[from.unqualified()].operand);
        if (f == fundamental_type::none)
            return constness::unknown;
        step = integer_bits(tokens.files.behavior, f) / 8;
        offset = pointer.offset * step;
        end = pointer.extent * step;
    } else {
        return constness::unknown;
    }
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    if (end > offset)
        v.integer = end - offset;
    return constness::constant;
}

/*
 * __builtin_add_overflow (a, b, &r) and the subtraction and multiplication
 * ones, typed forms included: r gets the exact result converted to its
 * type; the value is whether that changed it.  A constant expression
 * writes the object the pointer designates.
 */
constness semantic_analysis::evaluate_overflow_builtin(
    constant_evaluation &state, const gnu_builtin &b, const semantic_node &call,
    constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    if (call.count != 3)
        return constness::unknown;
    std::array<constant_value, 3> x;
    for (uint32_t i = 0; i < 3; i++) {
        constness c = evaluate_node(state, items[i], x[i]);
        if (c != constness::constant)
            return c;
    }
    if (x[0].kind != constant_value::Kind::integer ||
        x[1].kind != constant_value::Kind::integer ||
        x[2].kind != constant_value::Kind::pointer || !x[2].count ||
        x[2].extent > 1)
        return constness::unknown;
    fundamental_type fa = fundamental_of(semantics[items[0]].type);
    fundamental_type fb = fundamental_of(semantics[items[1]].type);
    fundamental_type fr = fundamental_of(
        type_table[semantics[items[2]].type.unqualified()].operand);
    if (fa == fundamental_type::none || fb == fundamental_type::none ||
        fr == fundamental_type::none ||
        fundamental_type_width(tokens.files.behavior, fa) > 64 ||
        fundamental_type_width(tokens.files.behavior, fb) > 64 ||
        fundamental_type_width(tokens.files.behavior, fr) > 64)
        return constness::unknown;
    __int128 l =
        integer_value(tokens.files.behavior, fa,
                      integer_wrap(tokens.files.behavior, fa, x[0].integer));
    __int128 r =
        integer_value(tokens.files.behavior, fb,
                      integer_wrap(tokens.files.behavior, fb, x[1].integer));
    __int128 exact = 0;
    switch (b.which) {
    case 1:
        exact = l + r;
        break;
    case 2:
        exact = l - r;
        break;
    default:
        exact = l * r;
        break;
    }
    /* the products of two 64-bit values may not fit 128 bits as the
       unsigned ones; the operands here are at most 64 bits wide, and
       unsigned 64-bit ones the __int128 holds */
    uint64_t kept = integer_wrap(tokens.files.behavior, fr,
                                 static_cast<unsigned __int128>(exact));
    __int128 stored = integer_value(tokens.files.behavior, fr, kept);
    constant_value result = value_of(fr, kept);
    uint32_t place = x[2].first;
    if (place_read_only(state, place))
        return constness::not_constant;
    place_value(state, place) = result;
    v = constant_value();
    v.kind = constant_value::Kind::integer;
    v.integer = stored != exact;
    return constness::constant;
}

/*
 * [ext:clang_builtin_functions] __builtin_addc (a, b, carry_in, &carry_out) and
 * __builtin_subc, of unsigned operands of one type: the sum a + b +
 * carry_in (the difference a - b - carry_in) modulo 2^N, and carry_out 1
 * when either step carried (borrowed).  A constant expression writes the
 * object the pointer designates.
 */
constness semantic_analysis::evaluate_carry_builtin(constant_evaluation &state,
                                                    const gnu_builtin &b,
                                                    const semantic_node &call,
                                                    constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    if (call.count != 4)
        return constness::unknown;
    std::array<constant_value, 4> x;
    for (uint32_t i = 0; i < 4; i++) {
        constness c = evaluate_node(state, items[i], x[i]);
        if (c != constness::constant)
            return c;
    }
    fundamental_type t = fundamental_of(call.type);
    if (x[0].kind != constant_value::Kind::integer ||
        x[1].kind != constant_value::Kind::integer ||
        x[2].kind != constant_value::Kind::integer ||
        x[3].kind != constant_value::Kind::pointer || !x[3].count ||
        x[3].extent > 1 || t == fundamental_type::none ||
        fundamental_type_width(tokens.files.behavior, t) > 64)
        return constness::unknown;
    const implementation_defined_behavior &behavior = tokens.files.behavior;
    unsigned __int128 l = integer_wrap(behavior, t, x[0].integer);
    unsigned __int128 r = integer_wrap(behavior, t, x[1].integer);
    unsigned __int128 in = integer_wrap(behavior, t, x[2].integer);
    unsigned __int128 first = 0, result = 0;
    bool carried = false;
    if (b.which == 1) {
        first = integer_wrap(behavior, t, l + r);
        result = integer_wrap(behavior, t, first + in);
        carried = first < l || result < first;
    } else {
        first = integer_wrap(behavior, t, l - r);
        result = integer_wrap(behavior, t, first - in);
        carried = l < r || first < in;
    }
    uint32_t place = x[3].first;
    if (place_read_only(state, place))
        return constness::not_constant;
    place_value(state, place) = value_of(t, static_cast<uint64_t>(carried));
    v = value_of(t, static_cast<uint64_t>(result));
    return constness::constant;
}

constness semantic_analysis::evaluate_builtin_fold(constant_evaluation &state,
                                                   const gnu_builtin &b,
                                                   const semantic_node &call,
                                                   constant_value &v)
{
    switch (b.fold) {
    case builtin_fold::integer:
        return evaluate_integer_builtin(state, b, call, v);
    case builtin_fold::floating:
        return evaluate_floating_classification(state, b, call, v);
    case builtin_fold::string:
        return evaluate_string_builtin(state, b, call, v);
    case builtin_fold::overflow:
        return evaluate_overflow_builtin(state, b, call, v);
    case builtin_fold::carry:
        return evaluate_carry_builtin(state, b, call, v);
    case builtin_fold::object_size:
        return evaluate_object_size_builtin(state, call,
                                            strstr(b.name, "dynamic"), v);
    case builtin_fold::classify_type:
        return evaluate_classify_type_builtin(call, v);
    default:
        break;
    }
    return constness::unknown;
}

} // namespace cplusplus
