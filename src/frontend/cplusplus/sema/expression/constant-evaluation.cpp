/*
 * constant-evaluation.cpp: [expr.const] the evaluation of a core constant
 * expression over the semantic tree.
 *
 * [expr.const]/5: "An expression E is a core constant expression unless
 * the evaluation of E, following the rules of the abstract machine
 * ([intro.execution]), would evaluate one of the following".  Analysis
 * folds the operators of the fundamental types as it builds the tree
 * (expression_meaning::evaluation); this is the evaluator for what it does
 * not fold: invocations of constexpr functions, their statements and
 * objects.
 *
 * What it models: values of the integer types up to 64 bits, bool, the
 * unscoped and scoped enumerations, float and double; objects of those
 * types that are local variables and parameters of the invocations
 * (state.objects, one frame per invocation), and variables usable in
 * constant expressions (entity::usable); arrays, classes, references
 * (the pointer to the object they are bound to) and pointers into one
 * array (null, an element or one past the last: P + J, P - Q, comparisons,
 * ++, [], *), pointers to single objects (a one-element array,
 * [basic.compound]/3.3), to variables of static storage duration and to
 * string literals (one object each, which stays: [lex.string]/9), pointer
 * assignment and `p += n`.  Every other kind of node, type or statement
 * answers unsupported ([expr.const]): a reference to a temporary, long
 * double.
 *
 * Inside an evaluation analysis's not_constant does not decide: it says an
 * assignment or a read of a local is not a constant expression on its own,
 * while [expr.const]/5.8 and /5.16 allow both for an object "whose
 * lifetime began within the evaluation of E".  Only the outermost node's
 * not_constant is taken as it is.
 */
#include <array>
#include <bit>
#include <algorithm>
#include <math.h>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "common/span.h"
#include <math.h>
#include "common/checked-arithmetic.h"

namespace cplusplus
{

namespace
{

enum : uint8_t { jump_none, jump_break, jump_continue };

/* [expr.const]/3, /4: a reference bound to a variable of static storage
   duration is constant-initialized and potentially-constant, so usable in
   constant expressions (C++11 on; C++03's [expr.const]/1 has only const
   integral variables): the variable it designates, else none */
entity_index usable_referent(const implementation_defined_behavior &b,
                             const entity &e)
{
    if (e.kind != entity::Kind::variable ||
        !b.has(language_feature::generalized_constant_expressions))
        return {};
    return e.details().constant_referent;
}

/* [expr.const]/3: from C++11 a reference of static storage duration is
   potentially-constant whether constexpr or not, usable when its
   initializer is a constant expression (a member of a class template's
   specialization is left out: its initializer is instantiated later) */
bool potentially_constant_reference(const implementation_defined_behavior &b,
                                    const entity &e, const entity &enclosing)
{
    return e.kind == entity::Kind::variable && !e.automatic && !e.constexpr_ &&
           b.has(language_feature::generalized_constant_expressions) &&
           !(enclosing.kind == entity::Kind::class_type &&
             enclosing.instantiation);
}

#define CONST_NOT_CONSTANT                                                     \
    (evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = false, constness::not_constant)
/* the same for a rule of [expr.const]/5 that clang applies as it is: the
   declaration that needs a constant expression is ill-formed (not one the
   analysis merely cannot follow) */
#define CONST_NOT_CONSTANT_RULE                                                \
    (evaluation_trace.rule_note = nullptr,                                     \
     evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = true, constness::not_constant)
/* ... with the text of clang's note for it (the diagnostic of a static
   assertion that is not constant says which rule) */
#define CONST_NOT_CONSTANT_NOTE(text)                                          \
    (evaluation_trace.rule_note = text,                                        \
     evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = true, constness::not_constant)

/* the texts of clang's notes for the rules the evaluator applies (a static
   assertion that is not constant says which; static_assert_declaration adds
   "the expression is not a constant expression: ") */
namespace rule_note
{
constexpr const char read_non_constexpr_variable[] =
    "read of non-constexpr variable is not allowed in a constant "
    "expression";
constexpr const char read_mutable_member[] =
    "read of mutable member is not allowed in a constant "
    "expression";
constexpr const char modify_outside_object[] =
    "cannot modify an object that is visible outside the current "
    "evaluation";
constexpr const char read_volatile_object[] =
    "read of volatile object is not allowed in a constant "
    "expression";
constexpr const char assumption_false[] = "assumption evaluated to false";
constexpr const char variable_initializer[] =
    "initializer of variable is not a constant expression";
constexpr const char *read_temporary =
    "read of temporary is not allowed in a constant expression outside the "
    "expression that created the temporary";
constexpr const char *undefined_function =
    "undefined function cannot be used in a constant expression";
constexpr const char *unknown_initializer =
    "initializer of variable is unknown";
constexpr const char *weak_variable_initializer =
    "initializer of weak variable is not considered constant because it "
    "may be different at runtime";
constexpr const char read_non_const_variable[] =
    "read of non-const variable is not allowed in a constant "
    "expression";
constexpr const char cast_dynamic_type[] =
    "cannot cast object of dynamic type to type";
constexpr const char read_past_the_end[] =
    "read of dereferenced one-past-the-end pointer is not allowed "
    "in a constant expression";
constexpr const char modify_outside_lifetime[] =
    "assignment to object outside its lifetime is not allowed in a "
    "constant expression";
constexpr const char read_outside_lifetime[] =
    "read of object outside its lifetime is not allowed in a "
    "constant expression";
constexpr const char index_unknown_bound[] =
    "indexing of array without known bound is not allowed in a "
    "constant expression";
constexpr const char *overlapping_literals =
    "comparison of addresses of potentially overlapping literals has "
    "unspecified value";
constexpr const char *use_of_this =
    "use of 'this' pointer is only allowed within the evaluation of a call "
    "to a 'constexpr' member function";
constexpr const char *compare_past_the_end =
    "comparison against a pointer that points past the end of a complete "
    "object has unspecified value";
constexpr const char compare_unrelated_pointers[] =
    "comparison between pointers to unrelated objects has "
    "unspecified value";
constexpr const char call_non_constexpr_function[] =
    "non-constexpr function cannot be used in a constant "
    "expression";
constexpr const char reference_to_temporary[] =
    "reference to temporary is not a constant expression";
constexpr const char reinterpret_cast_[] =
    "cast that performs the conversions of a reinterpret_cast is not "
    "allowed in a constant expression";
constexpr const char pointer_to_temporary[] =
    "pointer to temporary is not a constant expression";
constexpr const char *read_unknown_value =
    "read of variable whose value is not known";
constexpr const char *reference_outside_lifetime =
    "use of reference outside its lifetime is not allowed in a constant "
    "expression";
constexpr const char *member_call_on_null =
    "member call on dereferenced null pointer is not allowed in a "
    "constant expression";
constexpr const char *member_call_past_the_end =
    "member call on dereferenced one-past-the-end pointer is not allowed "
    "in a constant expression";
constexpr const char *static_definition =
    "control flows through the definition of a static variable";
constexpr const char *thread_local_definition =
    "control flows through the definition of a thread_local variable";
constexpr const char *unknown_dynamic_type =
    "virtual function called on object whose dynamic type is not "
    "constant";
constexpr const char *placement_new_before_cxx26 =
    "this placement new expression is not supported in constant "
    "expressions before C++2c";
constexpr const char *modify_const_object =
    "modification of object of const-qualified type is not allowed in a "
    "constant expression";
constexpr const char *placement_new_changes_type =
    "placement new would change type of storage";
constexpr const char read_inactive_union_member[] =
    "read of member of union with a different active member is not "
    "allowed in a constant expression";
} // namespace rule_note

/* CONST_UNKNOWN for a read of the entity E whose value is unknown because
   of its own declaration: the refusal names that declaration */
#define CONST_UNKNOWN_HELD(e)                                                  \
    (CONST_UNKNOWN, evaluation_trace.unknown_holder = (e).holder.index(),      \
     constness::unknown)

/* The answer "the evaluator has no rules for this": normally just
   constness::unknown.  Compiled with -DVCC_TRACE_UNKNOWN each such answer
   prints "CXXUNK line" to stderr, which tells which refusal an input
   meets (count them: `... 2>&1 | grep CXXUNK | sort | uniq -c`). */

/* VCC_TRACE_UNKNOWN: each "no rules" answer's line on stderr */
#ifdef VCC_TRACE_UNKNOWN
#define CONST_UNKNOWN_TRACE fprintf(stderr, "CXXUNK %d\n", __LINE__),
#else
#define CONST_UNKNOWN_TRACE
#endif
#define CONST_UNKNOWN                                                          \
    (CONST_UNKNOWN_TRACE evaluation_trace.unknown_line = __LINE__,             \
     evaluation_trace.unknown_holder = node_index(), constness::unknown)

/* a class or union object (not an array): the values whose members are
   elements of the evaluation */
bool is_object_value(const constant_value &v)
{
    return v.kind == constant_value::Kind::class_object ||
           v.kind == constant_value::Kind::union_object;
}

/* [expr.const]/5.8: whether a read of the object is refused because it began
   its life outside the evaluation and is not usable in constant expressions
   (the check of a body for a potential constant expression leaves a
   variable it cannot know unusable to the call that needs a value, as clang
   does) [impl.clang] */
template <class State, class Object>
bool unusable_object_read(const State &state, const Object &o)
{
    return (o.static_unusable || o.mutable_temporary) && !state.potential;
}

/* a read or a write of an object whose value the evaluation does not have:
   [expr.const]/5.8, /5.16 make it not constant when the object began its
   life outside the evaluation, unknown otherwise (a parameter of the body a
   potential-constant check looks at) */
template <class Trace, class State, class Object>
constness opaque_access(Trace &evaluation_trace, const State &state,
                        const Object &o)
{
    if (o.outside && o.mutable_temporary && unusable_object_read(state, o))
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_temporary);
    if (o.outside && unusable_object_read(state, o))
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_non_constexpr_variable);
    if (o.outside)
        return CONST_NOT_CONSTANT;
    return CONST_UNKNOWN;
}

bool is_value(const constant_value &v)
{
    return v.kind == constant_value::Kind::integer ||
           v.kind == constant_value::Kind::floating;
}

/* the end of a scope ([basic.stc.auto]/1): its objects and their elements
   go */
/* evaluate_initialization's init for an element no initializer list
   gives: zero-initialized */
constexpr uint32_t zero_initializer = UINT32_MAX;

/* the same for an object that is zero-initialized whatever its
   constructors ([dcl.init]/6: each member, not a constructor's call),
   before a constructor runs on it ([dcl.init]/8.2, construct.op) */
constexpr uint32_t zero_fill = UINT32_MAX - 1;

/* constant_value::base of a pointer to a single object moved by one (its
   one past the end): there is no array whose elements to index */
constexpr uint32_t single_object_base = UINT32_MAX;
/* the base of a pointer to the first element of an array of unknown bound
   ([expr.const]/5.8's "indexing of array without known bound") */
constexpr uint32_t unknown_bound_base = UINT32_MAX - 1;
/* the elements of an array object the evaluation does not hold: places
   above any element of the evaluation, one range per object */
constexpr uint32_t opaque_array_base = 0x40000000u;
/* the version of a string literal's pointers outside any invocation: this
   bit and the literal's token */
constexpr uint32_t literal_version = 0x80000000u;
/* designate_static_part's key for an element of such an array, apart from
   the member and base entities that key the other parts */
constexpr uint32_t opaque_element_key = 0xe0000000u;
constexpr uint64_t opaque_array_limit = 0x10000000u;

/* a read of an indeterminate value ([basic.indet]/2) or of a volatile
   object ([expr.const]/5.8): not constant, but the check of a body for a
   potential constant expression does not count it, [impl.clang] as clang does
   not */
template <class Trace, class state_type>
constness undefined_value(Trace &evaluation_trace, const state_type &state)
{
    if (state.potential)
        return CONST_UNKNOWN;
    return CONST_NOT_CONSTANT_RULE;
}

/* an object of the evaluation, with the serial that tells it from the
   object a later one reuses the place of once its scope has ended
   ([basic.stc.auto]/1): a pointer to it carries the serial */
template <class state_type, class object_type>
void append_object(state_type &state, object_type &o)
{
    o.serial = ++state.serials;
    state.objects.append(o);
}

/* the elements to keep at the end of a scope: all of them when a return
   statement's class object or vector may be among them */
template <class state_type>
size_t kept_elements(const state_type &state, size_t saved, bool returned,
                     const constant_value &result)
{
    if (returned &&
        (is_object_value(result) || result.kind == constant_value::Kind::array))
        return state.elements.size();
    return saved;
}

/* how many elements stay when those from cut on go: also those that an
   element or object below holds (a member a callee gave an older object:
   its elements are the object's, which outlives the scope).  Pointers do
   not count: what they point to has its own lifetime */
template <class state_type>
size_t referenced_elements(const state_type &state, size_t objects, size_t cut)
{
    size_t size = state.elements.size();
    if (cut >= size)
        return cut;
    auto holds = [&](const constant_value &v) {
        if (v.kind != constant_value::Kind::array &&
            v.kind != constant_value::Kind::class_object &&
            v.kind != constant_value::Kind::union_object)
            return;
        size_t end = static_cast<size_t>(v.first) + v.count;
        if (v.first < size && end <= size && end > cut)
            cut = end;
    };
    for (size_t i = 0; i < objects && i < state.objects.size(); i++)
        holds(state.objects[i].value);
    /* (cut grows as the elements kept hold further ones) */
    for (size_t i = 0; i < cut; i++)
        holds(state.elements[i]);
    return cut;
}

/* the end of a scope; what a string literal's object lies above stays
   ([lex.string]/9: static storage duration) */
template <class state_type>
void restore(state_type &state, size_t objects, size_t elements)
{
    if (objects < state.object_floor)
        objects = state.object_floor;
    if (elements < state.element_floor)
        elements = state.element_floor;
    elements = referenced_elements(state, objects, elements);
    state.objects.resize(objects);
    state.elements.resize(elements);
    state.element_read_only.resize(elements);
}

/* an integer type of 128 bits: expression_meaning keeps 64 bits, the
   evaluator's value all of them */
bool wide_integer(fundamental_type t)
{
    return t == fundamental_type::int128 ||
           t == fundamental_type::unsigned_int128;
}

/* [basic.fundamental]/12: long double's value bytes and their bits for the
   double d (the evaluator's long double), in the target's format by its
   fraction bits: 63 x87's 80-bit extended (10 bytes), 112 binary128, 52
   binary64; false: no such format */
bool long_double_encode(uint8_t fraction_bits, double d,
                        unsigned __int128 &bits, uint32_t &value_bytes)
{
    auto b = std::bit_cast<uint64_t>(d);
    if (fraction_bits == 52) {
        bits = b;
        value_bytes = 8;
        return true;
    }
    if (fraction_bits != 63 && fraction_bits != 112)
        return false;
    unsigned __int128 sign = b >> 63;
    uint64_t exponent = b >> 52 & 0x7ff;
    uint64_t fraction = b & ((UINT64_C(1) << 52) - 1);
    uint64_t e = 0;
    unsigned __int128 f = 0;
    if (exponent == 0x7ff) {
        e = 0x7fff;
        f = static_cast<unsigned __int128>(fraction) << (fraction_bits - 52);
    } else if (exponent) {
        e = exponent - 1023 + 16383;
        f = static_cast<unsigned __int128>(fraction) << (fraction_bits - 52);
    } else if (fraction) {
        /* a subnormal double is a normal number in the wider format */
        int top = 63 - std::countl_zero(fraction);
        e = static_cast<uint64_t>(top - 1074 + 16383);
        f = (static_cast<unsigned __int128>(fraction)
             << (fraction_bits - top)) &
            ((static_cast<unsigned __int128>(1) << fraction_bits) - 1);
    }
    /* x87's explicit integer bit: set for a normal number, infinity and
       NaN */
    unsigned __int128 integer_bit = 0;
    if (fraction_bits == 63 && (exponent || fraction))
        integer_bit = static_cast<unsigned __int128>(1) << 63;
    bits = sign << (fraction_bits + 15 + (fraction_bits == 63)) |
           static_cast<unsigned __int128>(e)
               << (fraction_bits + (fraction_bits == 63)) |
           integer_bit | f;
    value_bytes = 16;
    if (fraction_bits == 63)
        value_bytes = 10;
    return true;
}

/* [basic.fundamental]/12: ... and the double whose encoding bits are;
   false: none is (a value a double does not hold, a pseudo-denormal) */
bool long_double_decode(uint8_t fraction_bits, unsigned __int128 bits,
                        double &d)
{
    if (fraction_bits == 52) {
        d = std::bit_cast<double>(static_cast<uint64_t>(bits));
        return true;
    }
    if (fraction_bits != 63 && fraction_bits != 112)
        return false;
    unsigned shift = fraction_bits + (fraction_bits == 63);
    bool negative = (bits >> (shift + 15)) & 1;
    int e = static_cast<int>(bits >> shift & 0x7fff);
    unsigned __int128 f =
        bits & ((static_cast<unsigned __int128>(1) << fraction_bits) - 1);
    double candidate = 0;
    if (e == 0x7fff) {
        auto top = static_cast<uint64_t>(f >> (fraction_bits - 52));
        candidate = std::bit_cast<double>(UINT64_C(0x7ff0000000000000) | top);
    } else {
        /* the significand, the implicit bit of binary128's normal numbers
           added, as two doubles' worth of bits */
        unsigned __int128 significand = f;
        if (fraction_bits == 112 && e)
            significand |= static_cast<unsigned __int128>(1) << 112;
        /* (x87's integer bit is explicit, bit 63) */
        if (fraction_bits == 63)
            significand =
                bits & ((static_cast<unsigned __int128>(1) << 64) - 1);
        int scale = e - 16383 - static_cast<int>(fraction_bits);
        if (!e)
            scale = 1 - 16383 - static_cast<int>(fraction_bits);
        candidate =
            ldexp(static_cast<double>(static_cast<uint64_t>(significand >> 64)),
                  scale + 64) +
            ldexp(static_cast<double>(static_cast<uint64_t>(significand)),
                  scale);
    }
    if (negative)
        candidate = -candidate;
    unsigned __int128 again = 0;
    uint32_t value_bytes = 0;
    if (!long_double_encode(fraction_bits, candidate, again, value_bytes) ||
        again != bits)
        return false;
    d = candidate;
    return true;
}

} // namespace

fundamental_type semantic_analysis::evaluated_type(qualified_type t) const
{
    fundamental_type f = fundamental_of(t);
    if (f == fundamental_type::none) {
        auto enumeration = enumeration_of(t);
        if (!enumeration)
            return fundamental_type::none;
        f = enumeration->underlying();
    }
    if (f == fundamental_type::float_ || f == fundamental_type::double_ ||
        f == fundamental_type::long_double || f == fundamental_type::float16 ||
        f == fundamental_type::bfloat16)
        return f;
    if (!fundamental_type_is_integral(f) ||
        f == fundamental_type::bit_precise_int ||
        f == fundamental_type::unsigned_bit_precise_int)
        return fundamental_type::none;
    return f;
}

uint64_t semantic_analysis::kept_of(fundamental_type t,
                                    const constant_value &v) const
{
    if (v.kind == constant_value::Kind::floating)
        return floating_kept(v.floating);
    return integer_wrap(tokens.files.behavior, t, v.integer);
}

constant_value semantic_analysis::value_of(fundamental_type t,
                                           uint64_t kept) const
{
    constant_value r;
    /* (__bf16, which no arithmetic takes, is kept as a floating value too) */
    if (fundamental_type_is_floating(t) || t == fundamental_type::bfloat16) {
        r.kind = constant_value::Kind::floating;
        r.floating = floating_value(kept);
        return r;
    }
    r.kind = constant_value::Kind::integer;
    r.integer = static_cast<unsigned __int128>(
        integer_value(tokens.files.behavior, t, kept));
    return r;
}

fundamental_type semantic_analysis::unsigned_of_size(uint64_t size) const
{
    const auto candidates = std::to_array<const fundamental_type>(
        {fundamental_type::unsigned_char, fundamental_type::unsigned_short_int,
         fundamental_type::unsigned_int,
         fundamental_type::unsigned_long_long_int,
         fundamental_type::unsigned_int128});
    for (fundamental_type f : candidates)
        if (fundamental_type_width(tokens.files.behavior, f) == size * 8)
            return f;
    return fundamental_type::none;
}

bool semantic_analysis::bit_cast_store(const constant_evaluation &state,
                                       qualified_type t,
                                       const constant_value &v, uint8_t *bytes,
                                       uint8_t *set) const
{
    const struct type &x = type_table[t.unqualified()];
    uint64_t size = size_of_type(t);
    /* [ext:gnu_vector_size] a vector is its lanes, as an array of them */
    if (x.kind == type::Kind::array || is_vector_kind(x.kind)) {
        if ((x.kind == type::Kind::array && !x.bound_known) ||
            v.kind != constant_value::Kind::array || v.count != x.bound)
            return false;
        /* (a bool vector holds one bit a lane: not bytes) */
        if (is_vector_kind(x.kind) &&
            fundamental_of(x.operand) == fundamental_type::bool_)
            return false;
        uint64_t element = size_of_type(x.operand);
        for (uint32_t i = 0; i < v.count; i++)
            if (!bit_cast_store(state, x.operand, state.elements[v.first + i],
                                bytes + i * element, set + i * element))
                return false;
        return true;
    }
    if (x.kind == type::Kind::class_type) {
        const entity &c = entity_table[x.entity];
        if (c.kind != entity::Kind::class_type || c.union_ ||
            c.details().virtual_base_count ||
            v.kind != constant_value::Kind::class_object ||
            v.count != c.member_count)
            return false;
        for (uint32_t i = 0; i < c.member_count; i++) {
            const entity &m = entity_table[class_members[c.first_member + i]];
            if (m.bit_field || m.details().offset + size_of_type(m.type) > size)
                return false;
            if (!bit_cast_store(state, m.type, state.elements[v.first + i],
                                bytes + m.details().offset,
                                set + m.details().offset))
                return false;
        }
        return true;
    }
    fundamental_type f = evaluated_type(t);
    /* ([ext:gnu_float128] binary128, its value a double's here) */
    uint8_t fraction_bits = tokens.files.behavior.long_double_fraction_bits;
    if (fundamental_of(t) == fundamental_type::float128) {
        f = fundamental_type::long_double;
        fraction_bits = 112;
    }
    if (f == fundamental_type::none)
        return false;
    /* an indeterminate value ([basic.indet]) gives no bytes */
    if (v.kind == constant_value::Kind::none)
        return true;
    unsigned __int128 bits = 0;
    if (f == fundamental_type::long_double) {
        /* (x87's padding bytes, past its 10, give no value) */
        uint32_t value_bytes = 0;
        if (v.kind != constant_value::Kind::floating ||
            !long_double_encode(fraction_bits, v.floating, bits, value_bytes) ||
            value_bytes > size)
            return false;
        for (uint32_t i = 0; i < value_bytes; i++) {
            bytes[i] = static_cast<uint8_t>(bits >> (8 * i));
            set[i] = 1;
        }
        return true;
    }
    if (wide_integer(f)) {
        if (v.kind != constant_value::Kind::integer)
            return false;
        bits = v.integer;
    } else {
        fundamental_type u = unsigned_of_size(size);
        uint64_t kept = 0;
        if (u == fundamental_type::none ||
            !bit_cast_kept(tokens.files.behavior, f, u, kept_of(f, v), kept))
            return false;
        bits = kept;
    }
    for (uint64_t i = 0; i < size; i++) {
        bytes[i] = static_cast<uint8_t>(bits >> (8 * i));
        set[i] = 1;
    }
    return true;
}

bool semantic_analysis::bit_cast_load(constant_evaluation &state,
                                      qualified_type t, const uint8_t *bytes,
                                      const uint8_t *set, constant_value &out)
{
    const struct type &x = type_table[t.unqualified()];
    uint64_t size = size_of_type(t);
    if (x.kind == type::Kind::array || is_vector_kind(x.kind) ||
        x.kind == type::Kind::class_type) {
        uint32_t count = 0;
        if (x.kind == type::Kind::class_type) {
            const entity &c = entity_table[x.entity];
            if (c.kind != entity::Kind::class_type || c.union_ ||
                c.details().virtual_base_count)
                return false;
            count = c.member_count;
        } else {
            if ((x.kind == type::Kind::array && !x.bound_known) ||
                x.bound > constant_full_expression_limit ||
                (is_vector_kind(x.kind) &&
                 fundamental_of(x.operand) == fundamental_type::bool_))
                return false;
            count = static_cast<uint32_t>(x.bound);
        }
        auto first = static_cast<uint32_t>(state.elements.size());
        for (uint32_t i = 0; i < count; i++) {
            state.elements.append(constant_value());
            state.element_read_only.append(0);
        }
        for (uint32_t i = 0; i < count; i++) {
            qualified_type et = x.operand;
            uint64_t at = 0;
            if (x.kind != type::Kind::class_type) {
                at = i * size_of_type(x.operand);
            } else {
                const entity &m = entity_table
                    [class_members[entity_table[x.entity].first_member + i]];
                if (m.bit_field ||
                    m.details().offset + size_of_type(m.type) > size)
                    return false;
                et = m.type;
                at = m.details().offset;
            }
            constant_value element;
            if (!bit_cast_load(state, et, bytes + at, set + at, element))
                return false;
            state.elements[first + i] = element;
        }
        out = constant_value();
        out.kind = constant_value::Kind::array;
        if (x.kind == type::Kind::class_type) {
            out.kind = constant_value::Kind::class_object;
            out.designator = x.entity;
        }
        out.first = first;
        out.count = count;
        return true;
    }
    fundamental_type f = evaluated_type(t);
    uint8_t fraction_bits = tokens.files.behavior.long_double_fraction_bits;
    if (fundamental_of(t) == fundamental_type::float128) {
        f = fundamental_type::long_double;
        fraction_bits = 112;
    }
    if (f == fundamental_type::none)
        return false;
    unsigned __int128 bits = 0;
    if (f == fundamental_type::long_double) {
        uint64_t value_bytes = size;
        if (fraction_bits == 63)
            value_bytes = 10;
        for (uint64_t i = 0; i < value_bytes && i < 16; i++) {
            if (!set[i])
                return false;
            bits |= static_cast<unsigned __int128>(bytes[i]) << (8 * i);
        }
        double d = 0;
        if (!long_double_decode(fraction_bits, bits, d))
            return false;
        out = constant_value();
        out.kind = constant_value::Kind::floating;
        out.floating = d;
        return true;
    }
    /* [bit.cast]/2: an unsigned char of padding is indeterminate, which
       is a value only a read of it rejects */
    if (size == 1 && !set[0] &&
        fundamental_of(t) == fundamental_type::unsigned_char) {
        out = constant_value();
        return true;
    }
    for (uint64_t i = 0; i < size; i++) {
        /* [bit.cast]/2: a byte no value gave is indeterminate: not a
           constant ([impl.clang] clang refuses it) */
        if (!set[i])
            return false;
        bits |= static_cast<unsigned __int128>(bytes[i]) << (8 * i);
    }
    if (wide_integer(f)) {
        out = constant_value();
        out.kind = constant_value::Kind::integer;
        out.integer = bits;
        return true;
    }
    fundamental_type u = unsigned_of_size(size);
    uint64_t kept = 0;
    if (u == fundamental_type::none ||
        !bit_cast_kept(tokens.files.behavior, u, f, static_cast<uint64_t>(bits),
                       kept))
        return false;
    out = value_of(f, kept);
    return true;
}

void semantic_analysis::evaluated_meaning(expression_meaning &m,
                                          const constant_value &v)
{
    m.evaluation = constness::constant;
    m.value = kept_of(evaluated_type(m.type), v);
}

bool semantic_analysis::value_kept_exactly(qualified_type t,
                                           const constant_value &v) const
{
    fundamental_type f = evaluated_type(t);
    if (!wide_integer(f))
        return true;
    return v.kind == constant_value::Kind::integer &&
           integer_kept_exactly(tokens.files.behavior, f, v.integer);
}

/* [conv.integral], [conv.double], [conv.fpint], [conv.bool]: the rules
   analysis folds with, on a value */
constness semantic_analysis::evaluate_conversion(constant_value &v,
                                                 fundamental_type from,
                                                 fundamental_type to)
{
    if (from == fundamental_type::none || to == fundamental_type::none)
        return CONST_UNKNOWN;
    if (wide_integer(from) || wide_integer(to)) {
        /* [conv.integral]/2, /3: the value modulo 2^N; /1 for bool (a
           floating operand is not evaluated) */
        if (fundamental_type_is_floating(from) ||
            fundamental_type_is_floating(to) ||
            v.kind != constant_value::Kind::integer)
            return CONST_UNKNOWN;
        if (!wide_integer(to))
            v = value_of(to,
                         integer_wrap(tokens.files.behavior, to, v.integer));
        return constness::constant;
    }
    /* __bf16 converts to nothing but itself here */
    if (from != to && (from == fundamental_type::bfloat16 ||
                       to == fundamental_type::bfloat16))
        return CONST_UNKNOWN;
    expression_meaning m;
    m.type = qualified_type::make(type_table.fundamental(from), cv_none);
    m.evaluation = constness::constant;
    m.value = kept_of(from, v);
    arithmetic_value(m, to);
    if (m.evaluation == constness::constant)
        v = value_of(to, m.value);
    if (m.evaluation == constness::not_constant) {
        /* [conv.fpint]/1: a value that cannot be represented in the integer
           type is undefined behavior ([expr.const]/5.7) */
        if (fundamental_type_is_floating(from) &&
            fundamental_type_is_integral(to))
            return CONST_NOT_CONSTANT_RULE;
        /* (any other answer is not a rule the evaluator knows) */
        return CONST_UNKNOWN;
    }
    return m.evaluation;
}

/*
 * A binary operator on values: folding.cpp's rules, analysis's.  t is the
 * operands' type (a shift's right operand has right), result the
 * operation's (bool for a comparison).
 */
constness semantic_analysis::evaluate_binary(uint8_t op, fundamental_type t,
                                             fundamental_type right,
                                             fundamental_type result,
                                             const constant_value &x,
                                             const constant_value &y,
                                             constant_value &out)
{
    if (wide_integer(t))
        return evaluate_wide_binary(op, t, right, result, x, y, out);
    uint64_t value = 0;
    constness c = fold_binary(tokens.files.behavior, floating_pragma_here(),
                              static_cast<preprocessing_op_or_punc>(op), t,
                              right, kept_of(t, x), kept_of(right, y), value);
    if (c == constness::constant)
        out = value_of(result, value);
    /* [expr.const]/5.7: an integer operation whose result is undefined
       (division by zero, an overflow, a shift out of range); a floating
       one is not decided */
    if (c == constness::not_constant && !fundamental_type_is_floating(t))
        return CONST_NOT_CONSTANT_RULE;
    if (c == constness::unknown)
        return CONST_UNKNOWN;
    return c;
}

/*
 * [expr.mul], [expr.add], [expr.shift], [expr.rel], [expr.eq], [expr.bit.and],
 * [expr.xor] and [expr.or] on operands of a 128-bit integer type (folding.cpp's
 * rules at 128 bits, on the evaluator's values).
 */
constness semantic_analysis::evaluate_wide_binary(
    uint8_t op, fundamental_type t, fundamental_type right,
    fundamental_type result, const constant_value &x, const constant_value &y,
    constant_value &out)
{
    if (x.kind != constant_value::Kind::integer ||
        y.kind != constant_value::Kind::integer)
        return CONST_UNKNOWN;
    auto o = static_cast<preprocessing_op_or_punc>(op);
    bool is_signed = t == fundamental_type::int128;
    unsigned __int128 a = x.integer, b = y.integer;
    auto sa = static_cast<__int128>(a), sb = static_cast<__int128>(b);
    unsigned __int128 r = 0;
    bool less = a < b;
    if (is_signed)
        less = sa < sb;
    switch (o) {
    case preprocessing_op_or_punc::LESS:
    case preprocessing_op_or_punc::GREATER:
    case preprocessing_op_or_punc::LESS_EQUAL:
    case preprocessing_op_or_punc::GREATER_EQUAL:
    case preprocessing_op_or_punc::EQUAL_EQUAL:
    case preprocessing_op_or_punc::EXCLAMATION_EQUAL: {
        /* [expr.rel]/6, [expr.eq] */
        bool equal = a == b;
        bool value = !equal;
        if (o == preprocessing_op_or_punc::LESS)
            value = less;
        else if (o == preprocessing_op_or_punc::GREATER)
            value = !less && !equal;
        else if (o == preprocessing_op_or_punc::LESS_EQUAL)
            value = less || equal;
        else if (o == preprocessing_op_or_punc::GREATER_EQUAL)
            value = !less;
        else if (o == preprocessing_op_or_punc::EQUAL_EQUAL)
            value = equal;
        out = value_of(result, value);
        return constness::constant;
    }
    case preprocessing_op_or_punc::PLUS:
    case preprocessing_op_or_punc::MINUS:
    case preprocessing_op_or_punc::STAR: {
        /* [expr.pre]/4: a signed result not in range is undefined;
           [basic.fundamental]/4: an unsigned one wraps */
        __int128 ignored = 0;
        bool overflow = false;
        if (o == preprocessing_op_or_punc::PLUS) {
            overflow = !common::checked_add(sa, sb, &ignored);
            r = a + b;
        } else if (o == preprocessing_op_or_punc::MINUS) {
            overflow = !common::checked_subtract(sa, sb, &ignored);
            r = a - b;
        } else {
            overflow = !common::checked_multiply(sa, sb, &ignored);
            r = a * b;
        }
        if (is_signed && overflow)
            return CONST_NOT_CONSTANT;
        break;
    }
    case preprocessing_op_or_punc::SLASH:
    case preprocessing_op_or_punc::PERCENT: {
        /* [expr.mul]/4: a zero divisor, or a quotient not representable,
           is undefined */
        if (b == 0)
            return CONST_NOT_CONSTANT;
        if (is_signed) {
            auto least =
                static_cast<__int128>(static_cast<unsigned __int128>(1) << 127);
            if (sa == least && sb == -1)
                return CONST_NOT_CONSTANT;
            if (o == preprocessing_op_or_punc::SLASH)
                r = static_cast<unsigned __int128>(sa / sb);
            else
                r = static_cast<unsigned __int128>(sa % sb);
        } else if (o == preprocessing_op_or_punc::SLASH) {
            r = a / b;
        } else {
            r = a % b;
        }
        break;
    }
    case preprocessing_op_or_punc::AMPERSAND:
        r = a & b;
        break;
    case preprocessing_op_or_punc::CARET:
        r = a ^ b;
        break;
    case preprocessing_op_or_punc::BAR:
        r = a | b;
        break;
    case preprocessing_op_or_punc::LESS_LESS:
    case preprocessing_op_or_punc::GREATER_GREATER: {
        /* [expr.shift]/1: undefined if the right operand is negative or
           not less than the width of the promoted left operand */
        if (wide_integer(right) || fundamental_type_is_floating(right))
            return CONST_UNKNOWN;
        __int128 n =
            integer_value(tokens.files.behavior, right, kept_of(right, y));
        if (n < 0 || n >= 128)
            return CONST_NOT_CONSTANT;
        if (o == preprocessing_op_or_punc::GREATER_GREATER) {
            /* [expr.shift]/3: E1/2^E2, rounded down */
            if (is_signed)
                r = static_cast<unsigned __int128>(sa >> static_cast<int>(n));
            else
                r = a >> static_cast<int>(n);
            break;
        }
        /* [expr.shift]/2: congruent to E1 x 2^E2 modulo 2^N (C++20);
           before, a signed E1 "has ... non-negative value, and E1 x 2^E2
           is representable in the corresponding unsigned type of the
           result type" (C++17 [expr.shift]/2, CWG1457), else undefined:
           no bit set is shifted out of the 128 */
        if (is_signed &&
            !tokens.files.behavior.has(language_feature::modular_left_shift) &&
            (sa < 0 || (n && (a >> (128 - static_cast<int>(n))) != 0)))
            return CONST_NOT_CONSTANT;
        r = a << static_cast<int>(n);
        break;
    }
    default:
        return CONST_UNKNOWN;
    }
    out = constant_value();
    out.kind = constant_value::Kind::integer;
    out.integer = r;
    return constness::constant;
}

void semantic_analysis::evaluate_analysed_expressions()
{
    /* (expressions are recorded in the order of their declarations, as
       dump_type_claims walks them) */
    size_t j = 0;
    for (analysed_expression &x : expressions) {
        while (j < declarations.size() && declarations[j].node != x.declaration)
            j++;
        if (j == declarations.size())
            break;
        expression_meaning &m = x.meaning;
        if (m.category != value_category::prvalue ||
            m.evaluation != constness::unknown || !m.node ||
            evaluated_type(m.type) == fundamental_type::none)
            continue;
        /* the evaluation of an expression of a declaration analysis did
           not finish may run a tree in part */
        if (declarations[j].result != analysis_result::well_formed)
            continue;
        constant_evaluation state;
        state.any_expression = true;
        /* a function defined after the expression is undefined at its
           point ([expr.const]/5.3) */
        if (x.at.is_token())
            state.defined_before = x.at.token();
        else
            state.defined_before = x.at.first_token();
        constant_value v;
        if (evaluate_node(state, m.node, v) == constness::constant &&
            is_value(v) && value_kept_exactly(m.type, v))
            evaluated_meaning(m, v);
    }
}

/* the last refusal recorded: where the evaluator last answered "no
   rules" (its source line), for a constant expression refused outside
   evaluate_constant */
void semantic_analysis::evaluator_stop_detail()
{
    char text[64] = "evaluator answered no value";
    if (constant_stop == 1)
        snprintf(text, sizeof text, "analysis folded it as not constant");
    else if (constant_stop == 2)
        snprintf(text, sizeof text, "no semantic node for the evaluator");
    else if (evaluation_trace.unknown_line)
        snprintf(text, sizeof text, "evaluator met L%u",
                 evaluation_trace.unknown_line);
    else if (evaluation_trace.not_constant_line)
        snprintf(text, sizeof text, "evaluator not_constant L%u",
                 evaluation_trace.not_constant_line);
    last_unsupported_detail(text, strlen(text));
    if (evaluation_trace.unknown_line &&
        evaluation_trace.unknown_holder != node_index())
        unsupported[unsupported.size() - 1].holder =
            SyntaxRef(evaluation_trace.unknown_holder);
}

void semantic_analysis::evaluation_detail(uint32_t node, bool gave_up,
                                          const constant_value &v)
{
    char text[128];
    if (!gave_up) {
        /* the evaluation was constant but its value is not one the
           analysis keeps (or an allocation was left) */
        snprintf(text, sizeof text, "evaluator kept no value (%s, value %d)",
                 semantic_kind_name(semantics[node].kind),
                 static_cast<int>(v.kind));
    } else {
        snprintf(text, sizeof text, "evaluator met L%u (%s)",
                 evaluation_trace.unknown_line,
                 semantic_kind_name(semantics[node].kind));
    }
    last_unsupported_detail(text, strlen(text));
    if (gave_up && evaluation_trace.unknown_holder != node_index())
        unsupported[unsupported.size() - 1].holder =
            SyntaxRef(evaluation_trace.unknown_holder);
}

/* [expr.const]/5.8: the read of a variable that is not usable in constant
   expressions: not_constant when it is a rule clang applies as it is (the
   note says which), unknown when the variable may be one analysis could not
   classify (a later definition, a template's) */
constness semantic_analysis::unusable_variable_read(const entity &e,
                                                    bool potential) const
{
    /* [dcl.constexpr]/10: a constexpr variable whose initializer is no
       constant expression is not usable */
    if (e.unusable_initializer && !potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::variable_initializer);
    /* [impl.clang] a weak variable's initializer, which another
       definition may replace ([ext:gnu_attributes]) */
    if (e.kind == entity::Kind::variable && e.gnu_flags.has(GnuFlag::weak) &&
        !potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::weak_variable_initializer);
    /* [expr.const]/4: only a const or constexpr object may be usable;
       another variable (a reference, a const one) may be one analysis could
       not classify */
    if (e.kind == entity::Kind::variable && !e.automatic && !e.constexpr_ &&
        !e.type.cv().has(cv_const) &&
        evaluated_type(e.type) != fundamental_type::none) {
        if (potential)
            return CONST_NOT_CONSTANT;
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_non_const_variable);
    }
    return constness::unknown;
}

bool semantic_analysis::evaluation_rule_applied() const
{
    return evaluation_trace.not_constant_certain;
}

const char *semantic_analysis::evaluation_rule_note() const
{
    return evaluation_trace.rule_note;
}

bool semantic_analysis::evaluation_read_inactive_member() const
{
    return evaluation_trace.rule_note == rule_note::read_inactive_union_member;
}

/* the node the analysis folded as not constant without saying by which
   rule: the evaluator applies [expr.const]/5 to the tree itself (not
   taking the fold's word), and whether a rule of it holds as clang applies
   it [impl.clang] */
bool semantic_analysis::refuted_by_rule(uint32_t node)
{
    constness folded = semantics[node].evaluation;
    semantics[node].evaluation = constness::unknown;
    constant_value v;
    constness c = evaluate_value(node, v);
    semantics[node].evaluation = folded;
    return c == constness::not_constant && evaluation_rule_applied();
}

bool semantic_analysis::splat_call_value(SyntaxRef at, uint32_t node,
                                         qualified_type type,
                                         initialized_value &m)
{
    const struct type to = type_table[type.unqualified()];
    if (to.kind != type::Kind::ext_vector || !node ||
        semantics[node].kind != semantic_node::Kind::call)
        return false;
    constant_evaluation state;
    state.splats = true;
    evaluation_trace.forget_refusal();
    constant_value v;
    if (evaluate_node(state, node, v) != constness::constant ||
        state.heap_live || !v.splat || !is_value(v) ||
        !value_kept_exactly(to.operand, v))
        return false;
    splat_constant(at, type, to.operand, v, m);
    return true;
}

/* [expr.const]/11: a pointer to an immediate function, which no constant
   expression's result is */
bool semantic_analysis::immediate_function_address(
    const constant_evaluation &state, const constant_value &v) const
{
    if (v.kind != constant_value::Kind::pointer || !v.count ||
        (v.first & element_place) || v.first >= state.objects.size())
        return false;
    entity_index e = state.objects[v.first].entity;
    return e && entity_table[e].kind == entity::Kind::function &&
           entity_table[e].immediate;
}

constness semantic_analysis::evaluate_value(uint32_t node, constant_value &v,
                                            bool manifestly_constant_evaluated)
{
    if (semantics[node].evaluation == constness::not_constant)
        return CONST_NOT_CONSTANT;
    constant_evaluation state;
    state.not_manifest = !manifestly_constant_evaluated;
    evaluation_trace.forget_refusal();
    /* [class.temporary]/4: the temporaries of the full-expression are
       destroyed at its end, after its value is computed */
    state.temporaries_ok++;
    constness c = evaluate_node(state, node, v);
    state.temporaries_ok--;
    if (c == constness::constant && is_value(v))
        c = end_full_expression(state, 0, c, v);
    /* [expr.const]/5.18: an allocation not deallocated in the evaluation:
       whether this expression is the whole of the constant expression is
       not known here (`f(alloc())` has f delete what the consteval alloc
       made), so it is not decided */
    if (c == constness::constant && state.heap_live) {
        c = constness::unknown;
        /* (a result that is, or holds, a pointer may be what an enclosing
           immediate invocation deallocates) */
        if (whole_constant_expression && is_value(v))
            c = CONST_NOT_CONSTANT_RULE;
    }
    /* [expr.const]/11: a constant expression's result is not the address
       of an immediate function (expr.const Example 5's
       constexpr auto e = g()) */
    if (c == constness::constant && whole_constant_expression &&
        immediate_function_address(state, v))
        c = CONST_NOT_CONSTANT_RULE;
    /* (an immediate invocation of a function returning void has none) */
    if (c == constness::constant && !is_value(v) &&
        fundamental_of(semantics[node].type) != fundamental_type::void_)
        c = constness::unknown;
    /* a 128-bit value that expression_meaning's 64 bits do not hold */
    if (c == constness::constant &&
        !value_kept_exactly(semantics[node].type, v))
        c = constness::unknown;
    return c;
}

constness semantic_analysis::fold_constant(uint32_t node, constant_value &v)
{
    constant_evaluation state;
    state.folding = true;
    evaluation_trace.forget_refusal();
    constness c = evaluate_node(state, node, v);
    if (c == constness::constant &&
        (state.heap_live || !is_value(v) ||
         !value_kept_exactly(semantics[node].type, v)))
        c = constness::unknown;
    return c;
}

constness semantic_analysis::evaluate_effects(uint32_t node)
{
    if (semantics[node].evaluation == constness::not_constant)
        return CONST_NOT_CONSTANT;
    constant_evaluation state;
    evaluation_trace.forget_refusal();
    constant_value v;
    constness c = evaluate_node(state, node, v);
    /* [expr.const]/5.18: an allocation not deallocated */
    if (c == constness::constant && state.heap_live)
        c = CONST_NOT_CONSTANT_RULE;
    return c;
}

constness
semantic_analysis::evaluate_object_initializer(constant_evaluation &state,
                                               qualified_type t, uint32_t init)
{
    constant_evaluation::object o;
    append_object(state, o);
    evaluation_trace.forget_refusal();
    return evaluate_initialization(state, t, init, false, 0);
}

unsigned __int128 semantic_analysis::wide_variable_value(entity_index e) const
{
    for (const wide_variable &w : wide_variables)
        if (w.entity == e)
            return w.value;
    return 0;
}

bool semantic_analysis::keep_wide_value(entity_index e, uint32_t node)
{
    if (!node || !wide_integer(evaluated_type(entity_table[e].type)))
        return false;
    constant_evaluation state;
    evaluation_trace.forget_refusal();
    constant_value v;
    if (evaluate_node(state, node, v) != constness::constant ||
        state.heap_live || v.kind != constant_value::Kind::integer ||
        value_kept_exactly(entity_table[e].type, v))
        return false;
    wide_variable w;
    w.entity = e;
    w.value = v.integer;
    wide_variables.append(w);
    entity_table[e].wide_value = true;
    entity_table[e].usable = constness::unknown;
    return true;
}

constness semantic_analysis::evaluate_reference_binding(uint32_t node,
                                                        bool automatic,
                                                        entity_index variable)
{
    if (semantics[node].kind != semantic_node::Kind::bind_reference)
        return constness::unknown;
    uint32_t root = semantics[node].a;
    if (!root)
        return constness::unknown;
    /* [class.temporary]/6: a temporary the binding materializes lives as
       long as the reference: one of static storage duration is a permitted
       result ([expr.const]/13), one of an automatic reference is not */
    if (semantics[root].category == value_category::prvalue) {
        if (automatic)
            return CONST_NOT_CONSTANT_RULE;
        constant_evaluation state;
        evaluation_trace.forget_refusal();
        constant_value v;
        constness c = evaluate_node(state, node, v);
        if (c != constness::constant)
            return c;
        /* [expr.const]/5.18: an allocation not deallocated (the temporary
           holds new int(1)) */
        if (state.heap_live)
            return CONST_NOT_CONSTANT_RULE;
        if (v.kind != constant_value::Kind::pointer || !v.count)
            return constness::unknown;
        return constness::constant;
    }
    /* the entity itself, of static storage duration (a variable, a
       function): [expr.const]/4 */
    /* [basic.life]/1: the reference bound to itself is bound to nothing
       (constexpr int &r = r;) */
    if (variable && semantics[root].kind == semantic_node::Kind::entity &&
        semantics[root].a && semantics[root].entity_a() == variable)
        return CONST_NOT_CONSTANT_NOTE(rule_note::reference_outside_lifetime);
    /* (not a reference, whose binding may be dynamic: int &x = ff();) */
    if (semantics[root].kind == semantic_node::Kind::entity &&
        semantics[root].a &&
        !entity_table[semantics[root].entity_a()].automatic &&
        type_table[entity_table[semantics[root].entity_a()].type.unqualified()]
                .kind != type::Kind::lvalue_reference &&
        type_table[entity_table[semantics[root].entity_a()].type.unqualified()]
                .kind != type::Kind::rvalue_reference)
        return constness::constant;
    /* the object the reference is bound to: a variable, a subobject of one
       (a base class, a member, an array element) */
    /* an element through a pointer: the object is the pointee, not the
       variable the pointer is read from; the evaluation decides */
    bool through_pointer = false;
    for (;;) {
        const semantic_node &r = semantics[root];
        /* (a comma designates its right operand's object, the left one
           evaluated by the evaluation below) */
        if (r.kind == semantic_node::Kind::comma &&
            r.category != value_category::prvalue) {
            root = r.b;
            through_pointer = true;
        } else if (r.kind == semantic_node::Kind::member ||
                   /* [ext:gnu_complex] __real and __imag of a glvalue
                      designate a part of the complex object */
                   (r.kind == semantic_node::Kind::complex_part &&
                    semantics[r.a].category != value_category::prvalue) ||
                   (r.kind == semantic_node::Kind::conversion &&
                    (static_cast<conversion_kind>(r.op) ==
                         conversion_kind::derived_to_base ||
                     static_cast<conversion_kind>(r.op) ==
                         conversion_kind::array_to_pointer)))
            root = r.a;
        else if (r.kind == semantic_node::Kind::subscript) {
            /* an element of an array object: the operand of array type;
               through a pointer the object is whatever it points to, which
               the evaluation decides */
            if (type_table[semantics[r.a].type.unqualified()].kind ==
                type::Kind::array)
                root = r.a;
            else if (type_table[semantics[r.b].type.unqualified()].kind ==
                     type::Kind::array)
                root = r.b;
            else {
                through_pointer = true;
                break;
            }
        } else if (r.kind == semantic_node::Kind::indirection) {
            /* a cast to a reference type ([expr.cast]/4), *(T *)&x: the
               object x, or its base subobject; through another pointer
               the evaluation decides */
            uint32_t q = r.a;
            while (q && semantics[q].kind == semantic_node::Kind::conversion &&
                   (static_cast<conversion_kind>(semantics[q].op) ==
                        conversion_kind::derived_to_base ||
                    static_cast<conversion_kind>(semantics[q].op) ==
                        conversion_kind::qualification_cast))
                q = semantics[q].a;
            if (!q || semantics[q].kind != semantic_node::Kind::address) {
                through_pointer = true;
                break;
            }
            root = semantics[q].a;
        } else if (r.kind == semantic_node::Kind::call &&
                   r.category != value_category::prvalue) {
            /* [expr.call]/14: a call of a function that returns a
               reference is a glvalue designating the object the
               function's result refers to, which the evaluation decides
               ([expr.const]/13: it is not an automatic one, or the call
               is no constant expression) */
            through_pointer = true;
            break;
        } else
            break;
        if (!root)
            return constness::unknown;
    }
    /* [class.temporary]/6: a subobject of the temporary the binding
       materializes extends its life as the whole does (LitType{}.value) */
    if (!through_pointer &&
        semantics[root].category == value_category::prvalue &&
        root != semantics[node].a) {
        if (automatic)
            return CONST_NOT_CONSTANT_RULE;
        constant_evaluation state;
        evaluation_trace.forget_refusal();
        constant_value v;
        constness c = evaluate_node(state, node, v);
        if (c != constness::constant)
            return c;
        if (v.kind != constant_value::Kind::pointer || !v.count)
            return constness::unknown;
        return constness::constant;
    }
    const semantic_node &r = semantics[root];
    if (!through_pointer &&
        (r.kind != semantic_node::Kind::entity || !r.a ||
         entity_table[r.entity_a()].kind != entity::Kind::variable ||
         type_table[entity_table[r.entity_a()].type.unqualified()].kind ==
             type::Kind::lvalue_reference ||
         type_table[entity_table[r.entity_a()].type.unqualified()].kind ==
             type::Kind::rvalue_reference))
        return constness::unknown;
    /* [expr.const]/13.1 (/11 before C++23): a constant expression's result
       does not refer to an object of automatic storage duration (a local
       variable, a parameter; whose address differs per invocation) */
    if (!through_pointer && entity_table[r.entity_a()].automatic)
        return CONST_NOT_CONSTANT_RULE;
    /* the evaluation: a glvalue designating an object of static storage
       duration, a constant ([expr.const]/13) */
    constant_evaluation state;
    state.initialized_variable = variable;
    evaluation_trace.forget_refusal();
    constant_value v;
    constness c = evaluate_node(state, node, v);
    if (c != constness::constant)
        return c;
    if (v.kind != constant_value::Kind::pointer || !v.count)
        return constness::unknown;
    return constness::constant;
}

analysis_result semantic_analysis::evaluate_constant(SyntaxRef at,
                                                     uint32_t node,
                                                     constant_value &v,
                                                     bool &constant)
{
    constant = false;
    evaluation_trace.unknown_line = 0;
    evaluation_failed_body = 0;
    whole_constant_expression = true;
    constness c = evaluate_value(node, v);
    whole_constant_expression = false;
    if (c == constness::unknown) {
        /* (the reason of a refused function the evaluation called is the
           subclause; its detail is where the evaluator stopped: a "no
           rules" answer, or a value the analysis does not keep) */
        const char *reason = expr_const_reason();
        /* the refusal of the body the evaluation could not run, not only
           that it had none */
        if (evaluation_failed_body)
            return not_supported_caused_by(
                at, reason, "a call of a function whose body was not analysed",
                body_failures[evaluation_failed_body - 1]);
        analysis_result refused = not_supported(at, reason);
        evaluation_detail(node, evaluation_trace.unknown_line != 0, v);
        return refused;
    }
    constant = c == constness::constant;
    if (c == constness::not_constant && evaluation_trace.not_constant_certain)
        constant_stop = 3;
    return analysis_result::well_formed;
}

/* [class.mem]/9: whether the class (or an array of it) has a mutable
   non-static data member, in a member or a base subobject */
bool semantic_analysis::has_mutable_subobject(qualified_type type) const
{
    qualified_type object = type;
    while (type_table[object.unqualified()].kind == type::Kind::array)
        object = type_table[object.unqualified()].operand;
    if (type_table[object.unqualified()].kind != type::Kind::class_type)
        return false;
    const entity &k = entity_table[type_table[object.unqualified()].entity];
    for (entity_index member_index : members_of(k)) {
        const entity &m = entity_table[member_index];
        /* (one whose copy reads nothing is not read, [class.copy.ctor]/14:
           of empty classes and unions of no member [impl.clang]; a union's
           copy reads its member) */
        const struct type &t = type_table[m.type.unqualified()];
        if (!k.union_ && t.kind == type::Kind::class_type &&
            copy_reads_nothing(t.entity, true))
            continue;
        if (m.mutable_member || has_mutable_subobject(m.type))
            return true;
    }
    return false;
}

/* [dcl.init]/8: whether value-initializing an object of class c is more
   than zero-initializing it: a member or base with a default member
   initializer is initialized by it after the zeros ([class.mem]/10) */
bool semantic_analysis::has_default_member_initializer(entity_index c) const
{
    const entity &k = entity_table[c];
    for (entity_index member_index : members_of(k)) {
        const entity &m = entity_table[member_index];
        if (m.details().default_initializer)
            return true;
        const struct type *t = &type_table[m.type.unqualified()];
        while (t->kind == type::Kind::array)
            t = &type_table[t->operand.unqualified()];
        if (t->kind == type::Kind::class_type && t->entity != c &&
            has_default_member_initializer(t->entity))
            return true;
    }
    return false;
}

/* whether every default member initializer of class c, and of the classes
   of its members, has only literals and operators (initializer_names_nothing):
   none reads a member, or anything, before its lifetime */
bool semantic_analysis::default_initializers_name_nothing(entity_index c) const
{
    const entity &k = entity_table[c];
    for (entity_index member_index : members_of(k)) {
        const entity &m = entity_table[member_index];
        if (m.details().default_initializer &&
            !initializer_names_nothing(m.details().default_initializer))
            return false;
        const struct type *t = &type_table[m.type.unqualified()];
        while (t->kind == type::Kind::array)
            t = &type_table[t->operand.unqualified()];
        if (t->kind == type::Kind::class_type && t->entity != c &&
            !default_initializers_name_nothing(t->entity))
            return false;
    }
    return true;
}

/* [dcl.init.aggr]/4: whether an element of an initializer list is the
   member's: all but an unnamed bit-field ([class.bit]/2) */
bool semantic_analysis::initializer_member(entity_index member) const
{
    const entity &m = entity_table[member];
    return !(m.bit_field && !m.name);
}

entity_index semantic_analysis::element_destructor(qualified_type type,
                                                   qualified_type &object) const
{
    object = type;
    while (type_table[object.unqualified()].kind == type::Kind::array)
        object = type_table[object.unqualified()].operand;
    if (type_table[object.unqualified()].kind != type::Kind::class_type)
        return 0;
    return entity_table[type_table[object.unqualified()].entity]
        .details()
        .destructor;
}

/* [stmt.dcl]/2, [expr.call]/8: the object just made (the last of the
   evaluation's objects) of this type is destroyed when its scope ends */
void semantic_analysis::add_destroyed(constant_evaluation &state,
                                      qualified_type type, uint32_t object)
{
    constant_evaluation::destruction d;
    d.object = object;
    if (object == last_object)
        d.object = static_cast<uint32_t>(state.objects.size() - 1);
    d.type = type;
    state.destructions.append(d);
}

/* [class.dtor]: the destructor of the object of the type at place, of each
   element of an array from the last ([dcl.init.aggr]/?, [class.dtor]/13:
   reverse order of the construction) */
constness semantic_analysis::destroy_object(constant_evaluation &state,
                                            uint32_t place, qualified_type type)
{
    qualified_type element;
    entity_index destructor = element_destructor(type, element);
    if (!destructor)
        return constness::constant;
    const struct type record = type_table[type.unqualified()];
    if (record.kind == type::Kind::array) {
        const constant_value array = place_value(state, place);
        if (array.kind != constant_value::Kind::array)
            return CONST_UNKNOWN;
        for (uint32_t i = array.count; i-- > 0;) {
            constness c = destroy_object(
                state, element_place | (array.first + i), record.operand);
            if (c != constness::constant)
                return c;
        }
        return constness::constant;
    }
    constant_value self;
    self.kind = constant_value::Kind::pointer;
    self.first = place;
    self.count = 1;
    if (!(place & element_place))
        self.stamp = state.objects[place].serial;
    bool returned = false;
    constant_value result;
    return evaluate_invocation(state, destructor, self, 0, 0, returned, result);
}

/* [intro.execution]/5: the end of a full-expression: the temporaries it
   made are destroyed, last first (the destructions past keep) */
constness semantic_analysis::end_full_expression(constant_evaluation &state,
                                                 size_t keep, constness c,
                                                 constant_value &result)
{
    while (state.destructions.size() > keep) {
        constant_evaluation::destruction d =
            state.destructions[state.destructions.size() - 1];
        state.destructions.resize(state.destructions.size() - 1);
        if (c != constness::constant)
            continue;
        /* (a temporary bound to a reference member by a default member
           initializer is gone with the initialization's objects: clang 23
           runs no destructor for it [impl.clang]) */
        if (!(d.object & element_place) && d.object >= state.objects.size())
            continue;
        scoped_value returned_value(result);
        uint32_t jump = state.jump;
        state.jump = jump_none;
        c = destroy_object(state, d.object, d.type);
        state.jump = static_cast<uint8_t>(jump);
    }
    return c;
}

/* the end of a scope ([basic.stc.auto]/1): the objects declared since
   objects (and their elements) are destroyed, last first, then go.  Only
   an evaluation that is going on has destructors to run. */
constness semantic_analysis::leave_scope(constant_evaluation &state,
                                         size_t objects, size_t elements,
                                         bool &returned, constant_value &result,
                                         constness c)
{
    while (!state.destructions.empty() &&
           state.destructions[state.destructions.size() - 1].object >=
               objects) {
        constant_evaluation::destruction d =
            state.destructions[state.destructions.size() - 1];
        state.destructions.resize(state.destructions.size() - 1);
        if (c != constness::constant)
            continue;
        /* the value a return statement gave stays while they run */
        bool destroyed_returned = false;
        scoped_value returned_value(result);
        uint32_t jump = state.jump;
        state.jump = jump_none;
        c = destroy_object(state, d.object, d.type);
        state.jump = static_cast<uint8_t>(jump);
        (void)destroyed_returned;
    }
    restore(state, objects, kept_elements(state, elements, returned, result));
    return c;
}

/* the objects and elements made so far stay to the end of the evaluation:
   a variable of static storage duration made on its first use inside an
   invocation outlives it (a pointer to it may be the invocation's result) */
void semantic_analysis::pin_objects(constant_evaluation &state) const
{
    state.object_floor = static_cast<uint32_t>(state.objects.size());
    state.element_floor = static_cast<uint32_t>(state.elements.size());
}

/* the object of entity e in the invocation being evaluated, or none */
uint32_t semantic_analysis::frame_object(const constant_evaluation &state,
                                         entity_index e) const
{
    if (!state.frame)
        return no_frame_object;
    for (size_t i = state.objects.size(); i-- > 0;)
        if (state.objects[i].entity == e &&
            state.objects[i].frame == state.frame)
            return static_cast<uint32_t>(i);
    return no_frame_object;
}

constant_value &semantic_analysis::place_value(constant_evaluation &state,
                                               uint32_t place)
{
    if (place & element_place)
        return state.elements[place & ~element_place];
    return state.objects[place].value;
}

const constant_value &
semantic_analysis::place_value(const constant_evaluation &state,
                               uint32_t place) const
{
    if (place & element_place)
        return state.elements[place & ~element_place];
    return state.objects[place].value;
}

bool semantic_analysis::place_read_only(const constant_evaluation &state,
                                        uint32_t place) const
{
    if (place & element_place)
        return state.element_read_only[place & ~element_place] != 0;
    return state.objects[place].read_only;
}

/* [expr.const]/5.16: a place the evaluation may not modify; a speculative
   evaluation (__builtin_constant_p's operand) modifies only what it made */
bool semantic_analysis::place_unmodifiable(const constant_evaluation &state,
                                           uint32_t place) const
{
    if (place & element_place)
        return (place & ~element_place) < state.speculative_elements ||
               place_read_only(state, place);
    return place < state.speculative_objects || place_read_only(state, place);
}

bool semantic_analysis::evaluation_modified_outside_object() const
{
    return evaluation_trace.rule_note == rule_note::modify_outside_object;
}

/*
 * [dcl.init]/7: the object of type t at place initialized by init: a
 * scalar by an expression or zero ([dcl.init]/6); an array or an
 * aggregate class element by element from an initializer list, the
 * elements of an array it does not give zero ([dcl.init.aggr]/5); a class
 * by a constructor ([class.ctor]) or a copy.  No initializer (0) leaves
 * the value indeterminate ([basic.indet]/1); zero_initializer stands for
 * an element no list gives.
 */
constness semantic_analysis::evaluate_initialization(constant_evaluation &state,
                                                     qualified_type t,
                                                     uint32_t init,
                                                     bool read_only,
                                                     uint32_t place)
{
    bool zero = init == zero_initializer || init == zero_fill ||
                (init && semantics[init].kind == semantic_node::Kind::zero);
    const struct type record = type_table[t.unqualified()];
    place = empty_base_target(state, t, place);
    /* [ext:clang_atomic] _Atomic(T) (std::atomic's member) is initialized
       as T is; no constant expression reads it (its loads are not
       constexpr) */
    if (record.kind == type::Kind::atomic)
        return evaluate_initialization(state, record.operand, init, read_only,
                                       place);
    if (record.kind == type::Kind::lvalue_reference ||
        record.kind == type::Kind::rvalue_reference) {
        /* [dcl.init.ref]: the reference is the pointer to the object it
           is bound to */
        /* (a member the constructor's mem-initializer binds later: no
           binding yet, as an indeterminate value, [basic.indet]/1) */
        if (!init && !zero) {
            place_value(state, place) = constant_value();
            return constness::constant;
        }
        if (!init || zero)
            return CONST_UNKNOWN;
        constant_value v;
        constness c = evaluate_node(state, init, v);
        if (c != constness::constant)
            return c;
        if (v.kind != constant_value::Kind::pointer || !v.count)
            return CONST_UNKNOWN;
        place_value(state, place) = v;
        return c;
    }
    if (record.kind == type::Kind::complex) {
        constant_value v;
        if (zero) {
            fundamental_type f = evaluated_type(record.operand);
            if (f == fundamental_type::none)
                return CONST_UNKNOWN;
            constant_value z;
            z.kind = constant_value::Kind::floating;
            z.floating = 0.0;
            v.kind = constant_value::Kind::array;
            v.first = static_cast<uint32_t>(state.elements.size());
            v.count = 2;
            state.elements.append(z);
            state.elements.append(z);
            state.element_read_only.append(read_only);
            state.element_read_only.append(read_only);
        } else {
            constness c = evaluate_node(state, init, v);
            if (c != constness::constant)
                return c;
            if (v.kind != constant_value::Kind::array || v.count != 2)
                return CONST_UNKNOWN;
        }
        place_value(state, place) = v;
        return constness::constant;
    }
    bool lanes = is_vector_kind(record.kind);
    if (record.kind != type::Kind::array &&
        record.kind != type::Kind::class_type && !lanes) {
        constant_value v;
        constness c = constness::constant;
        bool pointer = record.kind == type::Kind::pointer;
        bool to_member = record.kind == type::Kind::pointer_to_member;
        fundamental_type f = evaluated_type(t);
        if (f == fundamental_type::none && !pointer && !to_member)
            return CONST_UNKNOWN;
        /* a null pointer's zero ([conv.ptr]/1) */
        if (zero && pointer)
            v.kind = constant_value::Kind::pointer;
        else if (zero && to_member)
            v.kind = constant_value::Kind::member_pointer;
        else if (zero)
            v = value_of(f, 0);
        else if (init)
            c = evaluate_node(state, init, v);
        if (c == constness::constant)
            place_value(state, place) = v;
        return c;
    }
    uint32_t given = 0;
    checked_span<const uint32_t> items;
    uint32_t count = 0;
    entity_index c_entity = 0;
    if (lanes) {
        /* [ext:gnu_vector_size] the lanes as an array's elements */
        if (record.bound > constant_full_expression_limit)
            return CONST_UNKNOWN;
        count = static_cast<uint32_t>(record.bound);
    } else if (record.kind == type::Kind::array) {
        /* (a flexible array member, clang's and GCC's, initialized by
           nothing: no element; one read is past the end, clang's "array
           member without known bound") */
        bool flexible = !record.bound_known && (!init || zero);
        if ((!record.bound_known && !flexible) ||
            record.bound > constant_full_expression_limit)
            return CONST_UNKNOWN;
        count = static_cast<uint32_t>(record.bound);
        if (flexible)
            count = 0;
    } else {
        c_entity = evaluated_class(t);
        if (!c_entity)
            return CONST_UNKNOWN;
        const entity &c = entity_table[c_entity];
        count = c.member_count;
        /* [dcl.init]/6: to zero-initialize an object of class type is to
           zero-initialize each non-static data member and each base class
           subobject, whatever its constructors (a base with data is a
           member of the list: base-clause.cpp; an empty one has no
           element).  A `zero` that stands for value-initialization of a
           class with a constructor ([dcl.init]/8) runs that constructor,
           which is not this */
        if (zero && init != zero_fill &&
            ((c.details().first_constructor &&
              !trivial_defaulted_default_constructor(c_entity)) ||
             has_default_member_initializer(c_entity)))
            return CONST_UNKNOWN;
    }
    if (init && !zero) {
        semantic_node::Kind k = semantics[init].kind;
        if (k == semantic_node::Kind::construct && c_entity &&
            !semantics[init].a) {
            /* the object is made first, its members indeterminate (zero
               when the construct says so, [dcl.init]/8.2), then the
               constructor runs on it */
            uint32_t first = 0;
            if (semantics[init].op || state.zeroed)
                first = zero_fill;
            constness c =
                evaluate_initialization(state, t, first, read_only, place);
            if (c != constness::constant)
                return c;
            return evaluate_construct(state, init, place);
        }
        /* [dcl.init.general]/7: each element of an array of class type is
           default-initialized, by the one construct node */
        if (k == semantic_node::Kind::construct && !c_entity &&
            !semantics[init].a && record.kind == type::Kind::array) {
            auto first = static_cast<uint32_t>(state.elements.size());
            for (uint32_t i = 0; i < count; i++) {
                state.elements.append(constant_value());
                state.element_read_only.append(read_only);
            }
            constant_value whole;
            whole.kind = constant_value::Kind::array;
            whole.first = first;
            whole.count = count;
            place_value(state, place) = whole;
            for (uint32_t i = 0; i < count; i++) {
                constness c = evaluate_initialization(
                    state, record.operand, init, read_only,
                    element_place | (first + i));
                if (c != constness::constant)
                    return c;
            }
            return constness::constant;
        }
        if (k == semantic_node::Kind::string_literal && !c_entity) {
            /* [dcl.init.string]/1: "An array of ordinary character type
               ... may be initialized by an ordinary string-literal":
               "successive characters of the string-literal initialize the
               elements of the array", the elements the literal does not
               reach are zero-initialized (/3) */
            fundamental_type unit = evaluated_type(record.operand);
            if (unit == fundamental_type::none)
                return CONST_UNKNOWN;
            uint32_t object = 0;
            constness c = evaluate_object(state, init, object);
            if (c != constness::constant)
                return c;
            const constant_value literal = state.objects[object].value;
            if (literal.kind != constant_value::Kind::array ||
                literal.first + literal.count > state.elements.size())
                return CONST_UNKNOWN;
            auto first = static_cast<uint32_t>(state.elements.size());
            for (uint32_t i = 0; i < count; i++) {
                constant_value element = value_of(unit, 0);
                if (i < literal.count)
                    element = state.elements[literal.first + i];
                state.elements.append(element);
                state.element_read_only.append(read_only);
            }
            constant_value whole;
            whole.kind = constant_value::Kind::array;
            whole.first = first;
            whole.count = count;
            place_value(state, place) = whole;
            return constness::constant;
        }
        if (k != semantic_node::Kind::initializer_list && lanes) {
            /* a vector computed: its lanes' own copy */
            constant_value v;
            constness c = evaluate_node(state, init, v);
            if (c != constness::constant)
                return c;
            if (v.kind != constant_value::Kind::array || v.count != count)
                return CONST_UNKNOWN;
            place_value(state, place) = copy_value(state, v, read_only);
            return constness::constant;
        }
        if (k != semantic_node::Kind::initializer_list) {
            /* a copy of a class object ([class.copy.ctor]/14) or a value
               a call returned */
            if (!c_entity)
                return CONST_UNKNOWN;
            constant_value v;
            constness c = evaluate_node(state, init, v);
            if (c != constness::constant)
                return c;
            if (!is_object_value(v))
                return CONST_UNKNOWN;
            place_value(state, place) = copy_value(state, v, read_only);
            return constness::constant;
        }
        given = semantics[init].count;
        items = semantics.items(semantics[init].first);
    }
    /* [dcl.init.aggr]/4: the elements the list covers: an unnamed
       bit-field has no initializer and is zero */
    if (c_entity && entity_table[c_entity].union_)
        return evaluate_union_initialization(
            state, init, zero, given, items.data(), read_only, place, c_entity);
    uint32_t listed = count;
    if (c_entity) {
        listed = 0;
        const entity &x = entity_table[c_entity];
        for (entity_index member : members_of(x))
            if (initializer_member(member))
                listed++;
    }
    /* a list that has an item for each member, the unnamed bit-fields
       too (a constructor's, one per member in order) */
    bool all_members = c_entity && init && listed != count && given == count;
    if (!all_members &&
        (given > listed || (c_entity && init && !zero && given != listed)))
        return CONST_UNKNOWN;
    /* an object made again at its place (a constructor's initialization of
       a member the object's own allocation made) keeps the elements it
       has: those made now would be above the invocation's and go with it
       ([basic.stc.auto]/1) while the object holds them */
    const constant_value held = place_value(state, place);
    auto first = static_cast<uint32_t>(state.elements.size());
    constant_value::Kind shape = constant_value::Kind::array;
    if (c_entity)
        shape = constant_value::Kind::class_object;
    if (held.kind == shape && held.count == count &&
        (!c_entity || held.designator == c_entity) &&
        held.first + count <= state.elements.size()) {
        first = held.first;
        /* (a member that is itself a class keeps its elements for its own
           initialization to find, which clears them: new ones would go
           with the invocation too.  Not one with a destructor, whose
           lifetime the evaluation does not follow through this) */
        for (uint32_t i = 0; i < count; i++) {
            const constant_value kept = state.elements[first + i];
            bool kept_class = kept.kind == constant_value::Kind::class_object &&
                              kept.designator && !destroys(kept.designator);
            bool kept_array = kept.kind == constant_value::Kind::array &&
                              state.reusing_storage;
            if ((init && !state.reusing_storage) ||
                (!kept_class && !kept_array))
                state.elements[first + i] = constant_value();
            state.element_read_only[first + i] = read_only;
        }
    } else {
        for (uint32_t i = 0; i < count; i++) {
            state.elements.append(constant_value());
            state.element_read_only.append(read_only);
        }
    }
    constant_value v;
    v.kind = constant_value::Kind::array;
    if (c_entity) {
        v.kind = constant_value::Kind::class_object;
        v.designator = c_entity;
    }
    v.first = first;
    v.count = count;
    place_value(state, place) = v;
    uint32_t item = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t element = 0;
        bool listed_member = true;
        if (c_entity)
            listed_member = initializer_member(
                class_members[entity_table[c_entity].first_member + i]);
        if (all_members)
            element = items[i];
        else if (!listed_member)
            element = zero_initializer;
        else if (item < given)
            element = items[item++];
        else if (init)
            element = zero_initializer;
        if (init == zero_fill)
            element = zero_fill;
        qualified_type et = record.operand;
        if (c_entity) {
            const entity &x = entity_table[c_entity];
            et = entity_table[class_members[x.first_member + i]].type;
        }
        constness c;
        if (c_entity && element != zero_initializer && element != zero_fill &&
            semantics[element].kind ==
                semantic_node::Kind::default_member_initializer) {
            /* [dcl.init.aggr]/5.1, [class.mem]/6: the default member
               initializer's `this` is the aggregate, whose earlier elements
               are stored; evaluated in a frame of its own */
            const semantic_node wrapper = semantics[element];
            constant_evaluation::object self;
            self.entity = static_cast<entity_index>(wrapper.b);
            self.frame = state.frames + 1;
            self.value.kind = constant_value::Kind::pointer;
            self.value.first = place;
            self.value.count = 1;
            if (!(place & element_place))
                self.value.stamp = state.objects[place].serial;
            size_t saved_objects = state.objects.size();
            uint32_t caller = state.frame, caller_frames = state.frames;
            state.frames = state.frames + 1;
            state.frame = state.frames;
            append_object(state, self);
            c = evaluate_initialization(state, et, wrapper.a, read_only,
                                        element_place | (first + i));
            if (state.objects.size() > saved_objects)
                state.objects.resize(saved_objects);
            state.frame = caller;
            state.frames = caller_frames;
        } else {
            c = evaluate_initialization(state, et, element, read_only,
                                        element_place | (first + i));
        }
        if (c != constness::constant)
            return c;
        /* [class.bit]/1: a bit-field initialized holds the value modulo
           2^width as one assigned does */
        if (c_entity) {
            entity_index member =
                class_members[entity_table[c_entity].first_member + i];
            if (entity_table[member].bit_field)
                place_value(state, element_place | (first + i)) =
                    bit_field_member_stored(
                        member,
                        place_value(state, element_place | (first + i)));
        }
    }
    return constness::constant;
}

/*
 * [class.union]/2, [dcl.init.aggr]/5.2, [dcl.init]/6: the union object at
 * place has one slot, its active member's value: none while no member is
 * active (the object made, a constructor to follow); zero-initialized, the
 * first member is; a list gives the first member or the designated one
 * (the list node's a) its one initializer.
 */
constness semantic_analysis::evaluate_union_initialization(
    constant_evaluation &state, uint32_t init, bool zero, uint32_t given,
    const uint32_t *items, bool read_only, uint32_t place,
    entity_index c_entity)
{
    const entity &u = entity_table[c_entity];
    const constant_value held = place_value(state, place);
    auto first = static_cast<uint32_t>(state.elements.size());
    if (held.kind == constant_value::Kind::union_object &&
        held.designator == c_entity && held.first < state.elements.size()) {
        first = held.first;
        state.elements[first] = constant_value();
        state.element_read_only[first] = read_only;
    } else {
        state.elements.append(constant_value());
        state.element_read_only.append(read_only);
    }
    constant_value v;
    v.kind = constant_value::Kind::union_object;
    v.designator = c_entity;
    v.first = first;
    v.count = 1;
    place_value(state, place) = v;
    if (!init)
        return constness::constant;
    entity_index member = 0;
    uint32_t value = zero_initializer;
    if (!zero) {
        if (semantics[init].kind != semantic_node::Kind::initializer_list ||
            given > 1)
            return CONST_UNKNOWN;
        member = static_cast<entity_index>(semantics[init].a);
        if (given)
            value = items[0];
    }
    /* [dcl.init.aggr]/5.2, [dcl.init]/6: the first member that is not an
       unnamed bit-field */
    for (uint32_t i = 0; !member && i < u.member_count; i++)
        if (initializer_member(class_members[u.first_member + i]))
            member = class_members[u.first_member + i];
    /* (a union of no member, or of unnamed bit-fields only: none is
       initialized, none is active) */
    if (!member)
        return constness::constant;
    place_value(state, place).member = member;
    return evaluate_initialization(state, entity_table[member].type, value,
                                   read_only, element_place | first);
}

entity_index semantic_analysis::evaluated_class(qualified_type t) const
{
    const struct type &record = type_table[t.unqualified()];
    if (record.kind != type::Kind::class_type)
        return 0;
    const entity &x = entity_table[record.entity];
    if (!x.defined || x.details().virtual_base_count)
        return 0;
    return record.entity;
}

/* the value v of a class or array stored in the object at place: the
   elements one by one into those the object has, when it has them (a
   store is not a new object, whose elements would be above the
   invocation's and go with it), else v as it is */
void semantic_analysis::assign_value(constant_evaluation &state, uint32_t place,
                                     const constant_value &v)
{
    const constant_value held = place_value(state, place);
    if (v.kind == constant_value::Kind::union_object &&
        held.kind == constant_value::Kind::union_object &&
        held.designator == v.designator && held.first != v.first &&
        held.count == v.count) {
        /* [class.copy.assign]/10: a union is copied as its object
           representation: the active member of the source becomes the
           target's */
        place_value(state, place).member = v.member;
        const constant_value e = state.elements[v.first];
        state.elements[held.first] = constant_value();
        if (is_object_value(e) || e.kind == constant_value::Kind::array)
            state.elements[held.first] = copy_value(state, e, false);
        else
            state.elements[held.first] = e;
        return;
    }
    if ((v.kind != constant_value::Kind::array &&
         v.kind != constant_value::Kind::class_object) ||
        held.kind != v.kind || held.count != v.count ||
        held.designator != v.designator || held.first == v.first) {
        place_value(state, place) = v;
        return;
    }
    for (uint32_t i = 0; i < v.count; i++) {
        const constant_value e = state.elements[v.first + i];
        assign_value(state, element_place | (held.first + i), e);
    }
}

constant_value semantic_analysis::copy_value(constant_evaluation &state,
                                             const constant_value &v,
                                             bool read_only)
{
    if (v.kind != constant_value::Kind::array &&
        v.kind != constant_value::Kind::class_object &&
        v.kind != constant_value::Kind::union_object)
        return v;
    constant_value r = v;
    r.first = static_cast<uint32_t>(state.elements.size());
    for (uint32_t i = 0; i < v.count; i++) {
        state.elements.append(constant_value());
        state.element_read_only.append(read_only);
    }
    for (uint32_t i = 0; i < v.count; i++) {
        constant_value e = state.elements[v.first + i];
        constant_value copied = copy_value(state, e, read_only);
        state.elements[r.first + i] = copied;
    }
    return r;
}

bool semantic_analysis::function_pointer_type(qualified_type t) const
{
    const struct type &p = type_table[t.unqualified()];
    return p.kind == type::Kind::pointer &&
           type_table[p.operand.unqualified()].kind == type::Kind::function;
}

/*
 * The object a glvalue designates: [expr.const]/5.8's "object whose
 * lifetime began within the evaluation of E", a local variable or
 * parameter of the invocation being evaluated.
 */
/* [expr.mptr.oper]/2, /3: the member E1.*E2 (E1->*E2) designates, of the
   class E1's object has: E2's value, a null one an undefined operation
   ([expr.mptr.oper]/6); one of a base or derived class ([conv.mem]/2,
   [expr.static.cast]/12) is the member of that class's subobject
   (member_class_place) */
constness semantic_analysis::accessed_member(constant_evaluation &state,
                                             uint32_t node,
                                             entity_index &member)
{
    const semantic_node x = semantics[node];
    constant_value p;
    uint32_t outer_reading = state.reading;
    state.reading = 0;
    constness c = evaluate_node(state, x.b, p);
    state.reading = outer_reading;
    if (c != constness::constant)
        return c;
    if (p.kind != constant_value::Kind::member_pointer)
        return CONST_UNKNOWN;
    if (!p.designator)
        return CONST_NOT_CONSTANT;
    const struct type &pointer = type_table[semantics[x.a].type.unqualified()];
    if (pointer.kind != type::Kind::pointer)
        return CONST_UNKNOWN;
    const struct type &object = type_table[pointer.operand.unqualified()];
    if (object.kind != type::Kind::class_type ||
        entity_table[p.designator].virtual_)
        return CONST_UNKNOWN;
    member = p.designator;
    return constness::constant;
}

/* [expr.static.cast]/12: a member pointer converted to one of class
   target "points to the original member" when target is, or is a base or
   derived class of, the member's class; otherwise the behavior is
   undefined.  (A member of a base target has more than one subobject of
   would need the conversion's path: not followed) */
constness
semantic_analysis::converted_member_class(entity_index target,
                                          entity_index member_class) const
{
    if (!target || target == member_class)
        return constness::constant;
    uint32_t below = base_subobjects(target, member_class);
    if (below > 1)
        return CONST_UNKNOWN;
    if (below || base_subobjects(member_class, target))
        return constness::constant;
    return CONST_NOT_CONSTANT_RULE;
}

/* the object of unknown origin the reference e designates
   ([expr.const]/5.12): one per reference, named twice the same */
uint32_t semantic_analysis::unknown_referent_object(constant_evaluation &state,
                                                    entity_index e)
{
    for (size_t i = 0; i < state.objects.size(); i++)
        if (state.objects[i].unknown_referent && state.objects[i].entity == e)
            return static_cast<uint32_t>(i);
    constant_evaluation::object o;
    o.entity = e;
    o.opaque = true;
    o.outside = true;
    /* [expr.const]/5.16: its lifetime did not begin within the
       evaluation, so it is not modified */
    o.read_only = true;
    o.unknown_referent = true;
    /* [expr.const]/5.8: a captured local variable is read as the
       variable, which is not usable in constant expressions */
    o.static_unusable = entity_table[e].captures_object;
    auto object = static_cast<uint32_t>(state.objects.size());
    append_object(state, o);
    return object;
}

/* whether the member node is a lambda's capture by reference, of class
   type, named through a `this` no invocation of the evaluation has (the
   closure object is not known) */
bool semantic_analysis::captured_reference_outside(
    const constant_evaluation &state, uint32_t node) const
{
    const semantic_node x = semantics[node];
    /* (a captured reference's referent is of unknown origin, which
       C++23's P2280R4 allows; a captured object is the object) */
    if (!entity_table[x.entity_b()].captures_object &&
        !tokens.files.behavior.has(
            language_feature::unknown_references_in_constant_expressions))
        return false;
    if (semantics[x.a].kind != semantic_node::Kind::indirection)
        return false;
    uint32_t of = semantics[x.a].a;
    while (semantics[of].kind == semantic_node::Kind::conversion)
        of = semantics[of].a;
    if (semantics[of].kind != semantic_node::Kind::entity || !semantics[of].a)
        return false;
    const entity &self = entity_table[semantics[of].entity_a()];
    if (self.kind != entity::Kind::variable || self.name ||
        !closure_this(self) ||
        frame_object(state, semantics[of].entity_a()) != no_frame_object)
        return false;
    const struct type &member =
        type_table[entity_table[x.entity_b()].type.unqualified()];
    return member.kind == type::Kind::lvalue_reference ||
           member.kind == type::Kind::rvalue_reference;
}

/* whether `this` (the variable e) is a lambda's call operator's: its
   captures are named through it ([expr.prim.lambda.capture]/11), which
   [expr.const]/5.1 does not count as a use of `this` */
bool semantic_analysis::closure_this(const entity &e) const
{
    entity_index scope = e.enclosing;
    while (scope && entity_table[scope].kind != entity::Kind::class_type)
        scope = entity_table[scope].enclosing;
    return scope && entity_table[scope].details().lambda;
}

/* the complete object the pointer p points into or past, as a key: an
   array object's elements (its base) or an object; 0 when it is a
   subobject or not known */
uint64_t semantic_analysis::complete_object_of(const constant_evaluation &state,
                                               const constant_value &p) const
{
    if (p.extent && p.base != single_object_base) {
        if (p.base >= opaque_array_base && p.base < unknown_bound_base)
            return (uint64_t{2} << 32) | p.base;
        for (const auto &o : state.objects)
            if (o.value.kind == constant_value::Kind::array &&
                o.value.first == p.base)
                return (uint64_t{2} << 32) | p.base;
        return 0;
    }
    if (p.first & element_place)
        return 0;
    return (uint64_t{1} << 32) | p.first;
}

/* [expr.mptr.oper]/4 of a complete object of type t (an element of an
   array of t) whose value is not loaded: its class has the member of class
   target, or a base that does */
constness
semantic_analysis::complete_object_has_member(qualified_type t,
                                              entity_index target) const
{
    /* (an array's element: a complete object too) */
    while (type_table[t.unqualified()].kind == type::Kind::array)
        t = type_table[t.unqualified()].operand;
    const struct type &whole = type_table[t.unqualified()];
    if (whole.kind != type::Kind::class_type || !whole.entity)
        return CONST_UNKNOWN;
    if (whole.entity == target)
        return constness::constant;
    if (!base_subobjects(whole.entity, target))
        return CONST_NOT_CONSTANT_RULE;
    return CONST_UNKNOWN;
}

/* [expr.mptr.oper]/4: "If the dynamic type of E1 does not contain the
   member to which E2 refers, the behavior is undefined": the subobject of
   the member's class in the object at place, a base class subobject of it
   or the most derived object it is part of */
constness
semantic_analysis::member_class_place(const constant_evaluation &state,
                                      uint32_t place, entity_index member,
                                      uint32_t &out) const
{
    entity_index target = entity_table[member].enclosing;
    /* (a static object whose value is not loaded: its declared class) */
    if (!(place & element_place) && state.objects[place].opaque &&
        state.objects[place].entity) {
        out = place;
        return complete_object_has_member(
            entity_table[state.objects[place].entity].type, target);
    }
    /* (a base subobject of such a variable: the member is in the complete
       object, [expr.mptr.oper]/4's dynamic type) */
    if (!(place & element_place) && state.objects[place].static_part) {
        uint32_t root = place;
        /* (up through base class links only: a data member is an object
           of its own, with its own offset in the whole) */
        while (state.objects[root].static_part &&
               state.objects[root].part_key <
                   entity_index(opaque_element_key) &&
               entity_table[state.objects[root].part_key].base_subobject)
            root = state.objects[root].part_of;
        entity_index variable = state.objects[root].entity;
        if (variable) {
            const struct type &k =
                type_table[entity_table[variable].type.unqualified()];
            if (k.kind == type::Kind::class_type &&
                (k.entity == target ||
                 base_subobjects(k.entity, target) == 1)) {
                out = root;
                return constness::constant;
            }
        }
    }
    /* (a base of such an object, &t converted: the class of the pointer
       its tree makes) */
    if (!(place & element_place) && state.objects[place].opaque &&
        !state.objects[place].heap && state.objects[place].tree) {
        const struct type &pointer =
            type_table[semantics[state.objects[place].tree].type.unqualified()];
        if (pointer.kind != type::Kind::pointer)
            return CONST_UNKNOWN;
        const struct type &k = type_table[pointer.operand.unqualified()];
        if (k.kind != type::Kind::class_type ||
            (k.entity != target && base_subobjects(k.entity, target) != 1))
            return CONST_UNKNOWN;
        out = place;
        return constness::constant;
    }
    /* (a class with more than one subobject of the member's class: which
       one is the conversions' path, not followed) */
    auto unique = [&](uint32_t at) {
        const constant_value &k = place_value(state, at);
        return k.kind == constant_value::Kind::class_object &&
               (k.designator == target ||
                base_subobjects(k.designator, target) == 1);
    };
    if (unique(place) && subobject_of_class(state, place, target, out))
        return constness::constant;
    uint32_t whole = most_derived_place(state, place, true);
    if (whole != place && unique(whole) &&
        subobject_of_class(state, whole, target, out))
        return constness::constant;
    if (whole != place &&
        place_value(state, whole).kind == constant_value::Kind::class_object &&
        base_subobjects(place_value(state, whole).designator, target))
        return CONST_UNKNOWN;
    const constant_value &o = place_value(state, place);
    if (o.kind == constant_value::Kind::class_object && o.designator &&
        o.designator != target && !base_subobjects(o.designator, target))
        return CONST_NOT_CONSTANT_RULE;
    return CONST_UNKNOWN;
}

/* [expr.context]/2: a discarded-value expression, evaluated for its
   effects; a class prvalue whose class has a destructor is a temporary
   destroyed at the end of the full-expression ([class.temporary]/4) */
constness semantic_analysis::evaluate_discarded(constant_evaluation &state,
                                                uint32_t node)
{
    qualified_type destroyed;
    if (semantics[node].category == value_category::prvalue &&
        evaluated_class(semantics[node].type) &&
        element_destructor(semantics[node].type, destroyed)) {
        uint32_t temporary = 0;
        return evaluate_object(state, node, temporary);
    }
    /* [impl.clang] with P2280R4 (C++23) a static reference named,
       discarded, in its own initializer is no use of it ((rr, y); a local
       one's is, int &x = (x, y)) */
    if (tokens.files.behavior.has(
            language_feature::unknown_references_in_constant_expressions) &&
        semantics[node].kind == semantic_node::Kind::entity &&
        semantics[node].a &&
        semantics[node].category != value_category::prvalue) {
        entity_index named = semantics[node].entity_a();
        if (state.initialized_variable && named == state.initialized_variable)
            return constness::constant;
        /* (or its initializer evaluated again where it is read) */
        for (const auto &o : state.objects)
            if (o.entity == named && !o.frame &&
                o.value.kind == constant_value::Kind::none && !o.opaque)
                return constness::constant;
    }
    /* (a fold discards a pointer converted to an integer as the pointer:
       its value is not needed, ((void)(intptr_t)&t, t)) */
    if (state.folding &&
        semantics[node].kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(semantics[node].op) ==
            conversion_kind::pointer_to_integral)
        node = semantics[node].a;
    constant_value discarded;
    return evaluate_node(state, node, discarded);
}

/* [expr.context]/2: *E as a discarded-value expression (the object
   expression of a static member, [expr.ref]/6.1) reads nothing: E's value
   is evaluated, and a pointer to an object whose lifetime ended designates
   it as well as any (clang: out_of_lifetime({})->k).  False for another
   node, or a pointer that is not to an object */
bool semantic_analysis::discarded_indirection(constant_evaluation &state,
                                              uint32_t node, constness &c)
{
    constant_value p;
    constness pc = constness::unknown;
    uint32_t outer_reading = state.reading;
    state.reading = 0;
    /* (E1[E2] is *(E1 + E2), [expr.sub]/2) */
    if (semantics[node].kind == semantic_node::Kind::indirection)
        pc = evaluate_node(state, semantics[node].a, p);
    else if (semantics[node].kind == semantic_node::Kind::subscript &&
             !is_vector_kind(
                 type_table[semantics[semantics[node].a].type.unqualified()]
                     .kind))
        pc = evaluate_subscript_pointer(state, node, p);
    state.reading = outer_reading;
    if (semantics[node].kind != semantic_node::Kind::indirection &&
        semantics[node].kind != semantic_node::Kind::subscript)
        return false;
    /* (or one past the end of an array, a single object's too: it
       designates no object, and none is read, (&s)[1].k) */
    bool past_the_end = p.extent && p.offset == p.extent;
    if (pc != constness::constant || p.kind != constant_value::Kind::pointer ||
        !p.count || (!p.stamp && !past_the_end))
        return false;
    c = constness::constant;
    return true;
}

constness semantic_analysis::evaluate_object(constant_evaluation &state,
                                             uint32_t node, uint32_t &object)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const semantic_node x = semantics[node];
    scoped_value<token_index> operation_at(floating_at, x.at);
    constness c;
    if (node == state.evaluated_node && node) {
        state.evaluated_node = 0;
        object = state.evaluated_object;
        return constness::constant;
    }
    switch (x.kind) {
    /* [expr.mptr.oper]/2: E1.*E2 to a data member is (*E1).m, m the
       member E2 points to; /4 (C++17): E1 is sequenced before E2 */
    case semantic_node::Kind::member_pointer_access: {
        const struct type &pointer =
            type_table[semantics[x.a].type.unqualified()];
        expression_meaning whole;
        whole.type = pointer.operand;
        whole.category = value_category::lvalue;
        whole.evaluation = constness::unknown;
        uint32_t whole_tree =
            expression_node(semantic_node::Kind::indirection, whole, x.at, x.a);
        uint32_t whole_object = 0;
        c = evaluate_object(state, whole_tree, whole_object);
        if (c != constness::constant)
            return c;
        entity_index member;
        c = accessed_member(state, node, member);
        if (c != constness::constant)
            return c;
        if (entity_table[member].kind == entity::Kind::function)
            return CONST_UNKNOWN;
        c = member_class_place(state, whole_object, member, whole_object);
        if (c != constness::constant)
            return c;
        state.evaluated_node = whole_tree;
        state.evaluated_object = whole_object;
        expression_meaning part;
        part.type = x.type;
        part.category = x.category;
        part.evaluation = constness::unknown;
        uint32_t part_tree = expression_node(semantic_node::Kind::member, part,
                                             x.at, whole_tree, member.index());
        c = evaluate_object(state, part_tree, object);
        state.evaluated_node = 0;
        return c;
    }
    /* [dcl.init.list]/5: the array of a std::initializer_list's backing
       ([ext:clang_initializer_list], analysis makes it a compound literal of
       the array type): a temporary of the evaluation */
    case semantic_node::Kind::compound_literal: {
        constant_evaluation::object o;
        o.frame = state.frame;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        return evaluate_initialization(state, x.type, x.a, false, object);
    }
    case semantic_node::Kind::complex_part: {
        if (x.op != 0 && x.op != 1)
            return CONST_UNKNOWN;
        uint32_t base = 0;
        c = evaluate_object(state, x.a, base);
        if (c != constness::constant)
            return c;
        const constant_value &cv = place_value(state, base);
        if (cv.kind != constant_value::Kind::array || cv.count != 2)
            return CONST_UNKNOWN;
        object = (cv.first + x.op) | element_place;
        return constness::constant;
    }
    case semantic_node::Kind::entity: {
        object = frame_object(state, x.entity_a());
        if (object != no_frame_object) {
            type::Kind rk =
                type_table[entity_table[x.entity_a()].type.unqualified()].kind;
            if (rk != type::Kind::lvalue_reference &&
                rk != type::Kind::rvalue_reference)
                return constness::constant;
            /* [expr.type]/1: a reference designates the object
               it is bound to */
            const constant_evaluation::object &r = state.objects[object];
            /* [basic.life]/1: a reference named in its own initializer
               is bound to nothing yet (int &x = x;) */
            if (!r.opaque && r.value.kind == constant_value::Kind::none &&
                !state.potential)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::reference_outside_lifetime);
            if (r.opaque || r.value.kind != constant_value::Kind::pointer ||
                !r.value.count)
                return CONST_UNKNOWN;
            if (opaque_element_place(state, node, r.value, object))
                return constness::constant;
            return pointed_place(state, r.value, object);
        }
        const entity &e = entity_table[x.entity_a()];
        /* a reference usable in constant expressions designates the
           variable it is bound to ([expr.type]/1) */
        if (entity_index referent = usable_referent(tokens.files.behavior, e)) {
            expression_meaning named;
            named.category = value_category::lvalue;
            named.type = entity_table[referent].type;
            named.evaluation = constness::unknown;
            uint32_t referent_tree = expression_node(
                semantic_node::Kind::entity, named, x.at, referent.index());
            return evaluate_object(state, referent_tree, object);
        }
        type::Kind tk = type_table[e.type.unqualified()].kind;
        bool scalar_variable = tk == type::Kind::pointer ||
                               tk == type::Kind::pointer_to_member ||
                               evaluated_type(e.type) != fundamental_type::none;
        /* a variable of static storage duration of scalar type: its address
           is a permitted result ([expr.const]/11), its value is read only
           when the variable is usable in constant expressions
           ([expr.const]/5.8) */
        /* [expr.const]/13, [expr.eq]/3: a function's address is a permitted
           result, one object per function whose value is not known: equal
           for the same function, unequal for different ones (a weak
           function's address may be null: weak_address) */
        if (x.a && e.kind == entity::Kind::function && e.name) {
            /* [impl.clang] a specialization's linkage is the weakest of its
               arguments': the address of one made with a member of an
               unnamed class computes the class's linkage, before a typedef
               name may give it one (clang's error): not modelled */
            if (e.instantiation) {
                const instantiation_record &made =
                    instantiations[e.instantiation];
                for (uint32_t i = 0; i < made.argument_count; i++) {
                    const template_argument &a =
                        template_arguments[made.first_argument + i];
                    if (a.kind != template_argument::kind_t::type)
                        continue;
                    const struct type &t = type_table[a.type.unqualified()];
                    if (t.kind != type::Kind::class_type &&
                        t.kind != type::Kind::enumeration)
                        continue;
                    for (entity_index c2 = entity_table[t.entity].enclosing; c2;
                         c2 = entity_table[c2].enclosing)
                        if (entity_table[c2].kind == entity::Kind::class_type &&
                            !entity_table[c2].name &&
                            !entity_table[c2].details().lambda &&
                            !entity_table[c2].defined)
                            return CONST_UNKNOWN;
                }
            }
            for (size_t i = 0; i < state.objects.size(); i++)
                if (state.objects[i].entity == x.entity_a() &&
                    !state.objects[i].frame) {
                    object = static_cast<uint32_t>(i);
                    return constness::constant;
                }
            constant_evaluation::object o;
            o.entity = x.entity_a();
            o.opaque = true;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, o);
            pin_objects(state);
            return constness::constant;
        }
        /* a weak variable's address may be null (weak_address; a
           thread-local one's is compared like another's, but is no result:
           permitted_result), and [impl.clang] its initializer, which
           another definition may replace, is not read ("initializer of
           weak variable ... is not considered constant"): a scalar one's
           below, another's is not modelled */
        bool weak =
            e.kind == entity::Kind::variable && e.gnu_flags.has(GnuFlag::weak);
        if (weak && !scalar_variable)
            return CONST_UNKNOWN;
        if (x.a && e.kind == entity::Kind::variable && e.name && !e.automatic &&
            scalar_variable && !(e.constexpr_ && e.definition && !weak)) {
            for (size_t i = 0; i < state.objects.size(); i++)
                if (state.objects[i].entity == x.entity_a() &&
                    !state.objects[i].frame) {
                    object = static_cast<uint32_t>(i);
                    return constness::constant;
                }
            constant_evaluation::object o;
            o.entity = x.entity_a();
            o.read_only = true;
            /* (a variable not classified yet, as one named in its own
               initializer: its address is a permitted result, a read of
               it is not decided) */
            if (e.usable == constness::unknown && !weak)
                o.opaque = true;
            else if (e.usable == constness::constant && !weak &&
                     tk != type::Kind::pointer && !e.type.cv().has(cv_volatile))
                o.value = value_of(evaluated_type(e.type), e.value);
            else if (state.folding && !weak && e.definition &&
                     e.usable == constness::not_constant &&
                     e.type.cv().has(cv_const) &&
                     !e.type.cv().has(cv_volatile) && is_integral(e.type)) {
                /* [impl.clang] a fold reads a const integral variable's
                   initializer as it is now, though it was not a constant
                   expression where it appeared (recurse2 = recurse1, defined
                   later: "variable length array folded to constant array") */
                object = static_cast<uint32_t>(state.objects.size());
                append_object(state, o);
                state.objects[object].read_only = false;
                uint32_t outer_reading = state.reading;
                state.reading = 0;
                constness read = evaluate_initialization(
                    state, e.type, e.definition, false, object);
                state.reading = outer_reading;
                state.objects[object].read_only = true;
                if (read == constness::constant)
                    pin_objects(state);
                return read;
            } else
                o.unusable = true;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, o);
            pin_objects(state);
            return constness::constant;
        }
        /* [expr.const]/4: a constexpr reference (one of static storage
           duration or a local one read outside its function's
           evaluation) is usable in constant expressions: it designates
           the glvalue its initializer bound it to ([expr.type]/1) */
        bool static_reference = potentially_constant_reference(
            tokens.files.behavior, e, entity_table[e.enclosing]);
        if (x.a && e.kind == entity::Kind::variable &&
            (e.constexpr_ || static_reference) && e.definition &&
            (tk == type::Kind::lvalue_reference ||
             tk == type::Kind::rvalue_reference)) {
            uint32_t reference = no_frame_object;
            for (size_t i = 0; i < state.objects.size(); i++)
                if (state.objects[i].entity == x.entity_a() &&
                    !state.objects[i].frame)
                    reference = static_cast<uint32_t>(i);
            if (reference == no_frame_object) {
                constant_evaluation::object o;
                o.entity = x.entity_a();
                reference = static_cast<uint32_t>(state.objects.size());
                append_object(state, o);
                /* (another variable's initializer reads nothing of the
                   object the expression reads: its members designated
                   only are designated, designate_static_part) */
                uint32_t outer_reading = state.reading;
                state.reading = 0;
                size_t elements_before = state.elements.size();
                c = evaluate_initialization(state, e.type, e.definition, false,
                                            reference);
                state.reading = outer_reading;
                /* [expr.const]/2: one whose initializer is not a constant
                   expression is not constant-initialized, so not usable
                   (a constexpr one's declaration was ill-formed) */
                if (c == constness::not_constant && !e.constexpr_) {
                    if (evaluation_trace.not_constant_certain &&
                        !state.potential)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::variable_initializer);
                    return CONST_NOT_CONSTANT;
                }
                if (c != constness::constant)
                    return CONST_UNKNOWN;
                /* [expr.const]/4: a temporary it extends is usable only when
                   of const-qualified type; another is designated only (its
                   address is a constant, a read of it is not, /5.8).  An
                   object the binding did not mark is not followed */
                for (size_t i = reference + 1; i < state.objects.size(); i++) {
                    constant_evaluation::object &t = state.objects[i];
                    if (t.entity || t.literal || t.frame != state.frame)
                        continue;
                    /* (the one the reference is bound to: its address is
                       &r) */
                    const constant_value &bound =
                        state.objects[reference].value;
                    if (t.temporary && !e.automatic && e.definition &&
                        semantics[e.definition].kind ==
                            semantic_node::Kind::bind_reference &&
                        semantics[semantics[e.definition].a].category ==
                            value_category::prvalue &&
                        bound.kind == constant_value::Kind::pointer &&
                        bound.count && bound.first == i) {
                        expression_meaning named;
                        named.type = e.type;
                        named.category = value_category::lvalue;
                        named.entity = x.entity_a();
                        uint32_t name =
                            expression_node(semantic_node::Kind::entity, named,
                                            x.at, x.entity_a().index());
                        expression_meaning address;
                        address.type = qualified_type::make(
                            type_table.pointer_to(
                                type_table[e.type.unqualified()].operand),
                            cv_none);
                        address.category = value_category::prvalue;
                        address.evaluation = constness::unknown;
                        t.tree = expression_node(semantic_node::Kind::address,
                                                 address, x.at, name);
                        t.extended_static = true;
                    }
                    if (t.temporary && t.const_temporary) {
                        t.read_only = true;
                        /* (its members too: a read of a mutable one is not
                           constant, [expr.const]/5.9) */
                        for (size_t k = elements_before;
                             k < state.elements.size(); k++)
                            state.element_read_only[k] = 1;
                    } else if (t.temporary) {
                        t.opaque = true;
                        t.outside = true;
                        t.mutable_temporary = true;
                        t.value = constant_value();
                    } else if (!e.constexpr_) {
                        return CONST_UNKNOWN;
                    }
                }
                pin_objects(state);
            }
            const constant_evaluation::object &r = state.objects[reference];
            if (r.opaque || r.value.kind != constant_value::Kind::pointer ||
                !r.value.count)
                return CONST_UNKNOWN;
            if (opaque_element_place(state, node, r.value, object))
                return constness::constant;
            return pointed_place(state, r.value, object);
        }
        /* [expr.const]/5.12 (before P2280R4): a reference with no preceding
           initialization (extern, defined later) is not usable (a
           specialization's may be instantiated later: not known) */
        if (x.a && e.kind == entity::Kind::variable && static_reference &&
            !e.defined && !e.instantiation &&
            !tokens.files.behavior.has(
                language_feature::unknown_references_in_constant_expressions) &&
            (tk == type::Kind::lvalue_reference ||
             tk == type::Kind::rvalue_reference)) {
            if (state.potential)
                return CONST_NOT_CONSTANT;
            return CONST_NOT_CONSTANT_NOTE(rule_note::unknown_initializer);
        }
        if (x.a && e.kind == entity::Kind::variable &&
            (!e.automatic || e.constexpr_) &&
            (tk == type::Kind::array || tk == type::Kind::class_type ||
             tk == type::Kind::complex || scalar_variable ||
             is_vector_kind(tk))) {
            /* [expr.const]/4: a constexpr array (a local one too, read
               outside its function's evaluation) is usable in constant
               expressions, its elements read as the evaluation needs
               them; another is not ([expr.const]/5.8) */
            /* [basic.life]/7: the variable named in its own initializer
               is the object being initialized */
            if (state.initialized_variable &&
                x.entity_a() == state.initialized_variable &&
                (tk == type::Kind::array ||
                 (tk == type::Kind::class_type &&
                  is_aggregate(type_table[e.type.unqualified()].entity) &&
                  state.objects[0].value.kind != constant_value::Kind::none))) {
                /* (an aggregate its initializer list builds: its members
                   so far; one a constructor makes is not followed) */
                object = 0;
                return constness::constant;
            }
            for (size_t i = 0; i < state.objects.size(); i++)
                if (state.objects[i].entity == x.entity_a() &&
                    !state.objects[i].frame) {
                    object = static_cast<uint32_t>(i);
                    return constness::constant;
                }
            constant_evaluation::object o;
            o.entity = x.entity_a();
            o.read_only = true;
            /* [expr.const]/5.8: a volatile object is never read */
            o.unusable = e.type.cv().has(cv_volatile);
            object = static_cast<uint32_t>(state.objects.size());
            /* [expr.const]/4: another object of static storage duration
               (declared extern, or not constexpr) is not usable in
               constant expressions: its address is a constant
               ([expr.const]/13) and its value is not known (opaque) */
            if (!e.constexpr_ || !e.definition) {
                o.opaque = true;
                /* [expr.const]/5.8: a class or array object that is not
                   constexpr is not usable in constant expressions, and
                   began its life outside the evaluation */
                /* (an empty class's copy reads no value,
                   [class.copy.ctor]/14) */
                o.static_unusable =
                    !e.constexpr_ && e.usable == constness::not_constant &&
                    (tk == type::Kind::array ||
                     !copy_reads_nothing(
                         type_table[e.type.unqualified()].entity));
                o.outside = o.static_unusable;
                append_object(state, o);
                /* (named first inside an invocation, it outlives it: a
                   reference to it may be the invocation's result,
                   IEEEdouble() { return semIEEEdouble; }) */
                if (state.frame)
                    pin_objects(state);
                return constness::constant;
            }
            append_object(state, o);
            /* (its constructor runs on it as on a temporary: a constexpr
               object's members are modified only during its
               construction, [expr.const]/5.16) */
            state.objects[object].read_only = false;
            size_t elements = state.elements.size();
            uint32_t outer_reading = state.reading;
            state.reading = 0;
            c = evaluate_initialization(state, e.type, e.definition, false,
                                        object);
            state.reading = outer_reading;
            state.objects[object].read_only = true;
            for (size_t i = elements; i < state.elements.size(); i++)
                state.element_read_only[i] = 1;
            /* [expr.const]/4: a temporary its reference member extends is
               usable only when of const-qualified type; another is
               designated only, a read or a modification of it not constant
               (/5.8, /5.16: "read of temporary ... outside the expression
               that created the temporary") */
            if (c == constness::constant)
                for (size_t i = object + 1; i < state.objects.size(); i++) {
                    constant_evaluation::object &t = state.objects[i];
                    if (t.entity || t.literal || t.frame != state.frame ||
                        !t.temporary)
                        continue;
                    if (t.const_temporary) {
                        t.read_only = true;
                    } else {
                        t.opaque = true;
                        t.outside = true;
                        t.mutable_temporary = true;
                        t.value = constant_value();
                    }
                }
            /* (an initializer that is not a constant expression made the
               constexpr variable's declaration ill-formed, diagnosed
               there; one the analysis left unsupported is not known) */
            if (c == constness::not_constant)
                return CONST_UNKNOWN;
            if (c == constness::constant)
                pin_objects(state);
            return c;
        }
        /* [expr.const]/5.12 (before P2280R4): "an id-expression that
           refers to a variable or data member of reference type unless the
           reference has a preceding initialization and either it is usable
           in constant expressions or its lifetime began within the
           evaluation of E": a reference parameter of the function whose
           body holds the expression has neither (its value is the
           caller's) */
        if (!tokens.files.behavior.has(
                language_feature::unknown_references_in_constant_expressions) &&
            e.kind == entity::Kind::variable && e.automatic &&
            entity_table[e.enclosing].parameter_scope &&
            (tk == type::Kind::lvalue_reference ||
             tk == type::Kind::rvalue_reference))
            return CONST_NOT_CONSTANT;
        /* an automatic variable whose lifetime did not begin within the
           evaluation: [expr.const]/5.8 forbids an lvalue-to-rvalue
           conversion of it, not designating it (the object expression of
           a member call that reads nothing, [impl.clang] as clang accepts), which the
           evaluation has no object for; a variable of static storage
           duration may not be modified (/5.16): the object of a class or
           array type is designated, opaque and outside */
        if (x.a && e.kind == entity::Kind::variable && e.automatic &&
            !e.constexpr_ &&
            (tk == type::Kind::array || tk == type::Kind::class_type)) {
            /* (an empty class's too: bound to a reference parameter or
               copied, which reads no value ([class.copy.ctor]/14), a
               lambda passed to a constexpr function template) */
            constant_evaluation::object o;
            o.entity = x.entity_a();
            o.opaque = true;
            o.outside = true;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, o);
            return constness::constant;
        }
        /* [expr.const]/5.8: the same for a scalar one not usable in
           constant expressions (expr.const Example 3's incr(k), a
           parameter of the enclosing function named in a constexpr
           variable's initializer): designated, and a read or a write of it
           ([expr.const]/5.16) is not constant */
        if (x.a && e.kind == entity::Kind::variable && e.automatic &&
            !e.constexpr_ && scalar_variable &&
            e.usable == constness::not_constant) {
            constant_evaluation::object o;
            o.entity = x.entity_a();
            o.opaque = true;
            o.outside = true;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, o);
            return constness::constant;
        }
        /* [expr.const]/5.12 (P2280R4): a reference of a function parameter
           (or an extern one with no definition) whose lifetime did not
           begin within the evaluation designates an object of unknown
           origin: named, its address taken, a member function called that
           reads nothing; a read, a virtual call or typeid of it is not
           constant (/5.8, [expr.const]/5.27) */
        if (x.a && e.kind == entity::Kind::variable &&
            tokens.files.behavior.has(
                language_feature::unknown_references_in_constant_expressions) &&
            (tk == type::Kind::lvalue_reference ||
             tk == type::Kind::rvalue_reference) &&
            ((e.automatic && entity_table[e.enclosing].parameter_scope) ||
             (!e.automatic && !e.defined && !e.definition &&
              !e.instantiation))) {
            object = unknown_referent_object(state, x.entity_a());
            return constness::constant;
        }
        /* [basic.life]/1: the reference variable named in its own
           initializer is bound to nothing yet (constexpr int &r = r;) */
        if (state.initialized_variable &&
            x.entity_a() == state.initialized_variable &&
            (tk == type::Kind::lvalue_reference ||
             tk == type::Kind::rvalue_reference) &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::reference_outside_lifetime);
        return CONST_UNKNOWN;
    }
    /* [expr.unary.op]/1: "the result is an lvalue referring to the object
       ... to which the expression points" */
    case semantic_node::Kind::indirection: {
        constant_value p;
        c = evaluate_node(state, x.a, p);
        if (c != constness::constant)
            return c;
        /* [basic.lval]/7, [class.temporary]/2: a class prvalue bound to a
           reference (an empty base of a temporary, to_base's *&object):
           the temporary materialized, its object designated */
        if (p.kind == constant_value::Kind::class_object &&
            type_table[semantics[x.a].type.unqualified()].kind !=
                type::Kind::pointer) {
            constant_evaluation::object o;
            o.frame = state.frame;
            o.value = p;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, o);
            return constness::constant;
        }
        if (p.kind != constant_value::Kind::pointer)
            return CONST_UNKNOWN;
        if (opaque_element_place(state, node, p, object))
            return constness::constant;
        return pointed_place(state, p, object);
    }
    /* [expr.call]/14: a call of a function that returns a reference is a
       glvalue, the object its result refers to ([dcl.ref]/5) */
    case semantic_node::Kind::bind_reference: {
        /* a glvalue reached through a reference binding: its object */
        constant_value bound;
        constness held = evaluate_binding(state, node, bound);
        if (held != constness::constant)
            return held;
        object = bound.first;
        return constness::constant;
    }
    case semantic_node::Kind::call: {
        if (x.category == value_category::prvalue)
            break;
        /* clang's builtins std::move, std::move_if_noexcept,
           std::forward, std::forward_like and std::as_const: the call
           designates its argument's object, whatever the body */
        if (uint32_t argument = std_identity_argument(node))
            return evaluate_object(state, argument, object);
        constant_value p;
        c = evaluate_call(state, node, p);
        if (c != constness::constant)
            return c;
        if (p.kind != constant_value::Kind::pointer || !p.count)
            return CONST_UNKNOWN;
        c = pointed_place(state, p, object);
        /* [class.temporary]/6.9: a temporary an argument materialized
           lives to the end of the caller's full-expression, which the
           evaluation does not model (the call's frame held it) */
        if (c != constness::constant)
            for (uint32_t i = 0; i < x.count; i++)
                if (semantics[semantics.items(x.first)[i]].category ==
                    value_category::prvalue)
                    return CONST_UNKNOWN;
        return c;
    }
    /* [expr.cond]/5: a glvalue conditional designates the object of the
       operand it selects ([ext:gnu_conditional_omitted]: d, the first
       operand, when b is none) */
    case semantic_node::Kind::conditional: {
        constant_value condition;
        c = evaluate_node(state, x.a, condition);
        if (c != constness::constant)
            return c;
        uint32_t second = x.b;
        if (!second)
            second = x.d;
        if (condition.integer != 0)
            return evaluate_object(state, second, object);
        return evaluate_object(state, x.c, object);
    }
    /* [expr.ref]/6.2: "If E2 is a non-static data member ... E1.E2
       designates the corresponding member subobject" */
    case semantic_node::Kind::member: {
        uint32_t whole = 0;
        /* [expr.prim.lambda.capture]/11, [expr.const]/5.12 (P2280R4): an
           entity a lambda captures by reference, named in its body while no
           invocation of the evaluation has the closure object: the
           captured reference designates an object of unknown origin, as a
           reference parameter's does */
        if (captured_reference_outside(state, node)) {
            object = unknown_referent_object(state, x.entity_b());
            return constness::constant;
        }
        /* (a static member reads nothing of the object expression) */
        uint32_t outer_reading = state.reading;
        if (!entity_table[x.entity_b()].nonstatic_member)
            state.reading = 0;
        c = evaluate_object(state, x.a, whole);
        state.reading = outer_reading;
        if (c != constness::constant)
            return c;
        if (!(whole & element_place) && state.objects[whole].opaque) {
            /* an inherited member function called on such an object
               (SkSpan's size()): the base class subobject nothing is read
               through stands as the object (as base_subobject_place); so
               does a member of class type the member function is called
               on (std::array's size() of a local's member,
               static_assert(p.A.size() == p.B.size())): the call takes
               its address, which it does not make the result */
            if (state.member_call_object) {
                object = whole;
                return constness::constant;
            }
            /* a member of an automatic variable of the enclosing function:
               its address is no constant ([expr.const]/13) nor its value
               ([expr.const]/5.8) */
            const auto &w = state.objects[whole];
            if (w.unknown_referent && state.reading)
                return CONST_NOT_CONSTANT_NOTE(rule_note::read_unknown_value);
            if (w.outside && entity_table[w.entity].automatic)
                return CONST_NOT_CONSTANT;
            /* [expr.const]/5.8: the read of a member of a static object
               that is not usable in constant expressions */
            if (state.reading && unusable_object_read(state, w)) {
                if (w.mutable_temporary)
                    return CONST_NOT_CONSTANT_NOTE(rule_note::read_temporary);
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::read_non_constexpr_variable);
            }
            /* (a reference member designates what it is bound to, which
               the object's unknown value holds) */
            type::Kind member_kind =
                type_table[entity_table[x.entity_b()].type.unqualified()].kind;
            if (member_kind == type::Kind::lvalue_reference ||
                member_kind == type::Kind::rvalue_reference)
                return CONST_UNKNOWN;
            /* [expr.const]/13: the address of a member of a static object */
            expression_meaning address;
            address.type =
                qualified_type::make(type_table.pointer_to(x.type), cv_none);
            address.category = value_category::prvalue;
            address.evaluation = constness::unknown;
            uint32_t address_tree = expression_node(
                semantic_node::Kind::address, address, x.at, node);
            if (designate_static_part(state, whole, object, address_tree,
                                      x.entity_b()))
                return constness::constant;
            /* (a variable's own declaration, which left its value unknown,
               is the reason; a temporary has none) */
            if (w.entity && entity_table[w.entity].holder)
                return CONST_UNKNOWN_HELD(entity_table[w.entity]);
            return CONST_UNKNOWN;
        }
        constant_value o = place_value(state, whole);
        if (o.kind == constant_value::Kind::union_object) {
            /* [class.union]/2: only the active member holds a value; an
               assignment to another one makes it active ([class.union]/6) */
            const entity &m = entity_table[x.entity_b()];
            type::Kind mk = type_table[m.type.unqualified()].kind;
            if (m.mutable_member || mk == type::Kind::lvalue_reference ||
                mk == type::Kind::rvalue_reference)
                return CONST_UNKNOWN;
            if (o.member != x.entity_b()) {
                if (!state.writing) {
                    if (state.reading)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::read_inactive_union_member);
                    if (state.designating) {
                        object = element_place | o.first;
                        return constness::constant;
                    }
                    return CONST_UNKNOWN;
                }
                place_value(state, whole).member = x.entity_b();
                state.elements[o.first] = constant_value();
                if (mk == type::Kind::class_type || mk == type::Kind::array) {
                    qualified_type member_type = m.type;
                    c = evaluate_initialization(state, member_type, 0, false,
                                                element_place | o.first);
                    if (c != constness::constant)
                        return c;
                    /* the member's elements are the union's, which may be
                       older than the scope that makes them active: they
                       stay (as a string literal's do) */
                    state.element_floor =
                        static_cast<uint32_t>(state.elements.size());
                }
            }
            object = element_place | o.first;
            return constness::constant;
        }
        /* [intro.object]/9: an empty base of the static variable under
           initialization has no member and no value: its construction (in
           the variable's constructor, abseil's btree EmptyNodeType) goes
           to an object of its own, which nothing reads, so as not to
           replace the variable's value; its address is the variable's
           (base_subobject_place) */
        if (entity_table[x.entity_b()].base_subobject &&
            empty_base_of_initialized_variable(state, whole, x.entity_b())) {
            constant_evaluation::object scratch;
            object = static_cast<uint32_t>(state.objects.size());
            append_object(state, scratch);
            return constness::constant;
        }
        if (o.kind != constant_value::Kind::class_object)
            return CONST_UNKNOWN;
        const entity &k = entity_table[o.designator];
        /* [expr.const]/5.9: reading a mutable subobject of an object that
           is usable in constant expressions is not constant; one of an
           object the evaluation is making (its constructor's
           initialization of the member) is any other member.  Not one of
           a class with a destructor: constant destruction
           ([expr.const]/6) is not checked, where the member is read */
        if (entity_table[x.entity_b()].mutable_member &&
            (place_read_only(state, whole) || destroys(o.designator))) {
            /* a read of it in an object that began its life outside the
               evaluation ([expr.const]/5.9) is not constant; which other
               access this is is not modelled */
            if (state.reading && !state.potential &&
                place_read_only(state, whole))
                return CONST_NOT_CONSTANT_NOTE(rule_note::read_mutable_member);
            return CONST_UNKNOWN;
        }
        for (uint32_t i = 0; i < k.member_count; i++)
            if (class_members[k.first_member + i] == x.entity_b()) {
                object = element_place | (o.first + i);
                type::Kind mk =
                    type_table[entity_table[x.entity_b()].type.unqualified()]
                        .kind;
                if (mk != type::Kind::lvalue_reference &&
                    mk != type::Kind::rvalue_reference)
                    return constness::constant;
                /* [expr.type]/1: a member of reference type designates
                   the object it is bound to */
                const constant_value r = place_value(state, object);
                /* (not bound yet: the mem-initializer binds it) */
                if (r.kind == constant_value::Kind::none && state.writing)
                    return constness::constant;
                if (r.kind != constant_value::Kind::pointer || !r.count)
                    return CONST_UNKNOWN;
                return pointed_place(state, r, object);
            }
        /* [class.derived]/2: a member of a base class subobject, the object
           designated as the derived class (a pointer converted to an
           indirect base in one step) */
        {
            uint32_t inherited = 0;
            type::Kind mk =
                type_table[entity_table[x.entity_b()].type.unqualified()].kind;
            if (find_base_subobject(state, whole, x.entity_b(), inherited)) {
                object = inherited;
                if (mk != type::Kind::lvalue_reference &&
                    mk != type::Kind::rvalue_reference)
                    return constness::constant;
                /* (a reference member designates what it is bound to) */
                const constant_value r = place_value(state, object);
                if (r.kind != constant_value::Kind::pointer || !r.count)
                    return CONST_UNKNOWN;
                return pointed_place(state, r, object);
            }
        }
        return CONST_UNKNOWN;
    }
    /* [conv.ptr]/3's and [expr.static.cast]/2's glvalue forms: the base
       class subobject of the object, or the object it is the base of */
    case semantic_node::Kind::conversion: {
        auto k = static_cast<conversion_kind>(x.op);
        if (k != conversion_kind::derived_to_base &&
            k != conversion_kind::base_to_derived)
            break;
        uint32_t from = 0;
        c = evaluate_object(state, x.a, from);
        if (c != constness::constant)
            return c;
        if (k == conversion_kind::derived_to_base)
            return base_subobject_place(
                state, from, x.entity_b(), object,
                qualified_type::make(type_table.pointer_to(x.type), cv_none),
                x.at);
        return derived_object_place(state, from, x.entity_b(), object);
    }
    case semantic_node::Kind::construct: {
        if (!x.a)
            break;
        state.writing++;
        c = evaluate_object(state, x.a, object);
        state.writing--;
        if (c != constness::constant)
            return c;
        object = empty_base_target(state, semantics[x.a].type, object);
        uint32_t first = 0;
        if (state.zeroed)
            first = zero_fill;
        c = evaluate_initialization(state, semantics[x.a].type, first, false,
                                    object);
        if (c != constness::constant)
            return c;
        return evaluate_construct(state, node, object);
    }
    /* [expr.sub]/1: "The expression E1[E2] is identical (by definition) to
       *((E1)+(E2))": the pointer operand (an array converted) moved by
       the index */
    case semantic_node::Kind::subscript: {
        /* [ext:gnu_vector_size] a lane: an element of the vector object */
        if (is_vector_kind(
                type_table[semantics[x.a].type.unqualified()].kind)) {
            uint32_t whole = 0;
            if (semantics[x.a].category == value_category::prvalue) {
                constant_value made;
                c = evaluate_node(state, x.a, made);
                if (c != constness::constant)
                    return c;
                constant_evaluation::object o;
                o.frame = state.frame;
                o.value = made;
                whole = static_cast<uint32_t>(state.objects.size());
                append_object(state, o);
            } else {
                c = evaluate_object(state, x.a, whole);
                if (c != constness::constant)
                    return c;
            }
            constant_value index;
            c = evaluate_node(state, x.b, index);
            if (c != constness::constant)
                return c;
            const constant_value &lanes = place_value(state, whole);
            fundamental_type f = evaluated_type(semantics[x.b].type);
            if (lanes.kind != constant_value::Kind::array ||
                f == fundamental_type::none ||
                index.kind != constant_value::Kind::integer)
                return CONST_UNKNOWN;
            /* [ext:gnu_vector_size] a lane outside the vector is no object */
            if (index.integer >= lanes.count) {
                if (state.potential)
                    return CONST_UNKNOWN;
                return CONST_NOT_CONSTANT_RULE;
            }
            object = (lanes.first + static_cast<uint32_t>(index.integer)) |
                     element_place;
            return constness::constant;
        }
        constant_value moved;
        c = evaluate_subscript_pointer(state, node, moved);
        if (c != constness::constant)
            return c;
        if (opaque_element_place(state, node, moved, object))
            return constness::constant;
        return pointed_place(state, moved, object);
    }
    case semantic_node::Kind::assignment: {
        /* [dcl.init.string]: an array member initialized by a string
           literal (a mem-initializer or a default member initializer) */
        if (x.d && semantics[x.b].kind == semantic_node::Kind::string_literal &&
            type_table[semantics[x.a].type.unqualified()].kind ==
                type::Kind::array) {
            state.writing++;
            c = evaluate_object(state, x.a, object);
            state.writing--;
            if (c != constness::constant)
                return c;
            if (!(object & element_place) && state.objects[object].opaque)
                return CONST_UNKNOWN;
            return evaluate_initialization(state, semantics[x.a].type, x.b,
                                           false, object);
        }
        /* [expr.ass]/1 (C++17): the right operand is sequenced before the
           left (not an initialization the analysis wrote as one, x.d) */
        constant_value y;
        bool right_first = !x.d && tokens.files.behavior.edition >=
                                       standard_edition::cplusplus_17;
        if (right_first) {
            c = evaluate_node(state, x.b, y);
            if (c != constness::constant)
                return c;
        }
        /* [class.union]/6: `u.m = v` makes m active */
        if (static_cast<preprocessing_op_or_punc>(x.op) ==
            preprocessing_op_or_punc::EQUAL)
            state.writing++;
        c = evaluate_object(state, x.a, object);
        if (static_cast<preprocessing_op_or_punc>(x.op) ==
            preprocessing_op_or_punc::EQUAL)
            state.writing--;
        if (c != constness::constant)
            return c;
        uint32_t target = object;
        /* [expr.const]/5.16: the modification of an object whose lifetime
           did not begin within the evaluation */
        if (place_unmodifiable(state, target)) {
            if (state.potential)
                return CONST_NOT_CONSTANT;
            return CONST_NOT_CONSTANT_NOTE(rule_note::modify_outside_object);
        }
        /* [expr.const]/5.16: a temporary a static reference extends began
           its life outside this evaluation (clang: "assignment to
           temporary is not allowed ... outside the expression that created
           the temporary") */
        if (!(target & element_place) && state.objects[target].outside &&
            state.objects[target].mutable_temporary && !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::modify_outside_object);
        /* [basic.life]/1, [expr.const]/5.8: the member's own initializer
           assigns to it before its initialization has finished (clang:
           "assignment to object outside its lifetime"); since C++20 the
           lifetime of an object with a trivial destructor begins when its
           storage is obtained (CWG 2256), the assignment is fine */
        bool before_lifetime =
            tokens.files.behavior.edition < standard_edition::cplusplus_20;
        for (auto item :
             common::vspan(state.initializing, state.initializing_count))
            if (before_lifetime && item == target && !x.d) {
                if (state.potential)
                    return CONST_NOT_CONSTANT;
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::modify_outside_lifetime);
            }
        bool tracked =
            x.d && state.initializing_count < state.initializing_limit;
        if (tracked)
            state.initializing[state.initializing_count++] = target;
        if (!right_first)
            c = evaluate_node(state, x.b, y);
        if (tracked)
            state.initializing_count--;
        if (c != constness::constant)
            return c;
        /* [dcl.init.ref]: a mem-initializer binds a reference member that has
           no binding yet (it is the pointer to the object) */
        if (x.a && semantics[x.a].kind == semantic_node::Kind::member &&
            y.kind == constant_value::Kind::pointer && y.count &&
            place_value(state, target).kind == constant_value::Kind::none) {
            type::Kind mk = type_table[entity_table[semantics[x.a].entity_b()]
                                           .type.unqualified()]
                                .kind;
            if (mk == type::Kind::lvalue_reference ||
                mk == type::Kind::rvalue_reference) {
                place_value(state, target) = y;
                object = target;
                return constness::constant;
            }
        }
        /* [ext:clang_atomic] an _Atomic(T) member is assigned as T is (a
           mem-initializer of std::atomic's storage) */
        qualified_type assigned = semantics[x.a].type;
        if (type_table[assigned.unqualified()].kind == type::Kind::atomic)
            assigned = type_table[assigned.unqualified()].operand;
        fundamental_type t = evaluated_type(assigned);
        if (is_vector_kind(type_table[assigned.unqualified()].kind)) {
            c = evaluate_vector_assignment(state, x, assigned, target, y);
            object = target;
            return c;
        }
        if (t == fundamental_type::none &&
            type_table[assigned.unqualified()].kind == type::Kind::pointer) {
            /* [expr.ass]/2 on a pointer: the pointer assigned; [expr.add]/4
               for `p += n` and `p -= n` ("E1 = E1 op E2") */
            auto op = static_cast<preprocessing_op_or_punc>(x.op);
            if (y.kind == constant_value::Kind::pointer &&
                op == preprocessing_op_or_punc::EQUAL) {
                place_value(state, target) = y;
                object = target;
                return constness::constant;
            }
            if (y.kind != constant_value::Kind::integer ||
                (op != preprocessing_op_or_punc::PLUS_EQUAL &&
                 op != preprocessing_op_or_punc::MINUS_EQUAL))
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return CONST_UNKNOWN;
            const constant_value old = place_value(state, target);
            if (old.kind != constant_value::Kind::pointer)
                return undefined_value(evaluation_trace, state);
            __int128 n;
            if (!pointer_offset_count(semantics[x.b].type, y, n))
                return CONST_NOT_CONSTANT;
            if (op == preprocessing_op_or_punc::MINUS_EQUAL)
                n = -n;
            constant_value moved;
            c = offset_pointer(old, n, moved);
            if (c != constness::constant)
                return c;
            place_value(state, target) = moved;
            object = target;
            return constness::constant;
        }
        if (t == fundamental_type::none) {
            /* [class.copy.assign]/10: the implicit copy and move
               assignment of a class assigns its members, an array's
               elements, one by one */
            type::Kind tk = type_table[assigned.unqualified()].kind;
            if (static_cast<preprocessing_op_or_punc>(x.op) ==
                    preprocessing_op_or_punc::EQUAL &&
                tk == type::Kind::pointer_to_member &&
                y.kind == constant_value::Kind::member_pointer) {
                if (!(target & element_place) && state.objects[target].opaque)
                    return CONST_UNKNOWN;
                assign_value(state, target, y);
                object = target;
                return constness::constant;
            }
            if (static_cast<preprocessing_op_or_punc>(x.op) !=
                    preprocessing_op_or_punc::EQUAL ||
                (tk != type::Kind::class_type && tk != type::Kind::array) ||
                (!is_object_value(y) && y.kind != constant_value::Kind::array))
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return CONST_UNKNOWN;
            assign_value(state, target, y);
            object = target;
            return constness::constant;
        }
        auto o = static_cast<preprocessing_op_or_punc>(x.op);
        if (o != preprocessing_op_or_punc::EQUAL) {
            /* [expr.ass]/6: "The behavior of an expression of the form E1 op=
               E2 is equivalent to E1 = E1 op E2 except that E1 is evaluated
               only once" */
            preprocessing_op_or_punc binary = compound_assignment_operator(o);
            fundamental_type computation = evaluated_type(x.computation);
            fundamental_type right = evaluated_type(semantics[x.b].type);
            if (binary == preprocessing_op_or_punc::count ||
                computation == fundamental_type::none ||
                right == fundamental_type::none)
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return opaque_access(evaluation_trace, state,
                                     state.objects[target]);
            constant_value old = place_value(state, target);
            if (old.kind == constant_value::Kind::none)
                return undefined_value(evaluation_trace, state);
            c = evaluate_conversion(old, t, computation);
            if (c != constness::constant)
                return c;
            if (binary != preprocessing_op_or_punc::LESS_LESS &&
                binary != preprocessing_op_or_punc::GREATER_GREATER &&
                right != computation) {
                c = evaluate_conversion(y, right, computation);
                if (c != constness::constant)
                    return c;
                right = computation;
            }
            constant_value result;
            c = evaluate_binary(static_cast<uint8_t>(binary), computation,
                                right, computation, old, y, result);
            if (c != constness::constant)
                return c;
            c = evaluate_conversion(result, computation, t);
            if (c != constness::constant)
                return c;
            y = result;
        }
        place_value(state, target) = bit_field_stored(x.a, y);
        object = target;
        return constness::constant;
    }
    case semantic_node::Kind::increment: {
        auto k = static_cast<increment_kind>(x.op);
        if (k != increment_kind::pre_increment &&
            k != increment_kind::pre_decrement)
            return CONST_UNKNOWN;
        /* [expr.pre.incr]/1: the result is the updated operand, the lvalue
           the increment's evaluation wrote */
        constant_value updated;
        c = evaluate_node(state, node, updated);
        if (c != constness::constant)
            return c;
        object = state.incremented;
        return constness::constant;
    }
    case semantic_node::Kind::comma: {
        /* [expr.ref]/6.1: the object expression of a static data member's
           name is evaluated, not read ([expr.context]/2: a discarded-value
           expression applies no lvalue-to-rvalue conversion to a glvalue),
           so a member of an inactive union member breaks no rule
           ([class.union]/2, [expr.const]/5.9) */
        if (discarded_indirection(state, x.a, c)) {
        } else if (semantics[x.a].kind == semantic_node::Kind::member) {
            uint32_t outer_reading = state.reading;
            uint32_t discarded_object = 0;
            state.reading = 0;
            state.designating++;
            c = evaluate_object(state, x.a, discarded_object);
            state.designating--;
            state.reading = outer_reading;
        } else if (semantics[x.a].category != value_category::prvalue &&
                   type_table[semantics[x.a].type.unqualified()].kind ==
                       type::Kind::class_type) {
            /* (a variable of class type, an empty parameter's static
               member func.kBench8: designated as a member call's object
               is, nothing of it read) */
            uint32_t outer_reading = state.reading;
            bool outer_call_object = state.member_call_object;
            uint32_t discarded_object = 0;
            state.reading = 0;
            state.member_call_object = true;
            c = evaluate_object(state, x.a, discarded_object);
            state.member_call_object = outer_call_object;
            state.reading = outer_reading;
        } else {
            /* (a discarded operand is not part of the read) */
            uint32_t outer_reading = state.reading;
            state.reading = 0;
            c = evaluate_discarded(state, x.a);
            state.reading = outer_reading;
        }
        if (c != constness::constant)
            return c;
        return evaluate_object(state, x.b, object);
    }
    /* [lex.string]/9: "Evaluating a string-literal results in a string
       literal object with static storage duration, initialized from the
       given characters", the code units and the terminating zero; "it is
       unspecified whether distinct string-literals are distinct objects"
       (each evaluation makes one) */
    case semantic_node::Kind::predefined_name: {
        /* [dcl.fct.def.general]/8: __func__ is a function-local static
           array of char (and clang's __FUNCTION__ and __PRETTY_FUNCTION__
           like it), the text the lowering emits: read-only elements, so
           that a constant expression reads them (cppgc's GetTypename
           compares __PRETTY_FUNCTION__ with __builtin_strncmp) */
        owned_buffer text;
        if (!predefined_name_text(x.entity_b(),
                                  static_cast<PredefinedNameForm>(x.op), text,
                                  x.at) ||
            text.size() + 1 > constant_full_expression_limit)
            return CONST_UNKNOWN;
        object = text_object(state, text.data(), text.size());
        return constness::constant;
    }
    case semantic_node::Kind::string_literal: {
        /* the same literal evaluated again is the same object */
        for (size_t i = 0; i < state.literals.size(); i++)
            if (state.literals[i].at == x.at) {
                object = state.literals[i].object;
                return constness::constant;
            }
        const struct type &array = type_table[x.type.unqualified()];
        fundamental_type f = evaluated_type(array.operand);
        if (array.kind != type::Kind::array || !array.bound_known ||
            array.bound > constant_full_expression_limit ||
            f == fundamental_type::none)
            return CONST_UNKNOWN;
        const uint32_t *units = tokens.files.phase7().string_code_units();
        const literal_value &lit = tokens.files.value_of(tokens[x.at]);
        auto count = static_cast<uint32_t>(array.bound);
        constant_value a;
        a.kind = constant_value::Kind::array;
        a.first = static_cast<uint32_t>(state.elements.size());
        a.count = count;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t u = 0;
            if (i < lit.string_length)
                u = units[lit.string_offset + i];
            state.elements.append(value_of(f, u));
            state.element_read_only.append(1);
        }
        constant_evaluation::object o;
        o.read_only = true;
        o.literal = true;
        o.value = a;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        constant_evaluation::literal_object entry;
        entry.at = x.at;
        entry.object = object;
        state.literals.append(entry);
        pin_objects(state);
        return constness::constant;
    }
    default:
        break;
    }
    /* [class.temporary]/2: a scalar prvalue where an object is needed
       holds its value */
    if (x.category == value_category::prvalue &&
        function_pointer_type(x.type)) {
        constant_value u;
        constness held = evaluate_node(state, node, u);
        if (held != constness::constant)
            return held;
        constant_evaluation::object o;
        o.frame = state.frame;
        o.value = u;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        pin_objects(state);
        return constness::constant;
    }
    /* [class.temporary]: an array's list temporary */
    if (x.category == value_category::prvalue &&
        type_table[x.type.unqualified()].kind == type::Kind::array) {
        constant_evaluation::object o;
        o.frame = state.frame;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        return evaluate_initialization(state, x.type, node, false, object);
    }
    /* [conv.rval]: a prvalue of class type where an object is needed
       (the object expression of a member access or call) materializes a
       temporary */
    if (x.category != value_category::prvalue || !evaluated_class(x.type))
        return CONST_UNKNOWN;
    /* [class.temporary]/4: the temporary's destructor runs at the end of
       the full-expression, which a statement that makes its own ends
       (temporaries_ok) does */
    qualified_type destroyed;
    bool destructor = element_destructor(x.type, destroyed) != 0;
    if (destructor && !state.temporaries_ok)
        return CONST_UNKNOWN;
    constant_value v;
    c = evaluate_node(state, node, v);
    if (c != constness::constant)
        return c;
    if (!is_object_value(v))
        return CONST_UNKNOWN;
    constant_evaluation::object o;
    o.frame = state.frame;
    o.value = v;
    object = static_cast<uint32_t>(state.objects.size());
    append_object(state, o);
    if (destructor)
        add_destroyed(state, x.type);
    return constness::constant;
}

/* [conv.lval]/3.4: "the object indicated by the glvalue is read" */
constness semantic_analysis::evaluate_read(constant_evaluation &state,
                                           uint32_t node, constant_value &v)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const semantic_node x = semantics[node];
    /* [conv.lval]/3.1: "If T is cv std::nullptr_t, the result is a null
       pointer constant": the object is not accessed (volatile or not) */
    if (fundamental_of(x.type) == fundamental_type::std_nullptr_t) {
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        return constness::constant;
    }
    if (x.type.cv().has(cv_volatile))
        /* [expr.const]/5.8: "a non-volatile glvalue" */
        return undefined_value(evaluation_trace, state);
    /* (a member of a volatile object is volatile, [basic.type.qualifier]/5:
       `r.i` for a reference r to a volatile class) */
    uint32_t chain = node;
    /* (a const_cast of it, which does not make the object non-volatile:
       the cast to a reference is `*const_cast<T *>(&e)`, whose object is
       e's) */
    for (;;) {
        const semantic_node &c = semantics[chain];
        if (c.kind != semantic_node::Kind::indirection || !c.a ||
            semantics[c.a].kind != semantic_node::Kind::conversion ||
            static_cast<conversion_kind>(semantics[c.a].op) !=
                conversion_kind::qualification_cast)
            break;
        uint32_t inner = semantics[c.a].a;
        if (!inner || semantics[inner].kind != semantic_node::Kind::address)
            break;
        chain = semantics[inner].a;
    }
    for (uint32_t m = chain;
         semantics[m].kind == semantic_node::Kind::member;) {
        m = semantics[m].a;
        /* [expr.const]/5.8: a member of a volatile object variable */
        if (semantics[m].kind == semantic_node::Kind::entity &&
            semantics[m].a &&
            entity_table[semantics[m].entity_a()].kind ==
                entity::Kind::variable &&
            entity_table[semantics[m].entity_a()].type.cv().has(cv_volatile) &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_volatile_object);
        if (semantics[m].type.cv().has(cv_volatile))
            return undefined_value(evaluation_trace, state);
        if (semantics[m].kind == semantic_node::Kind::entity &&
            semantics[m].a) {
            const struct type &rt =
                type_table[entity_table[semantics[m].entity_a()]
                               .type.unqualified()];
            if ((rt.kind == type::Kind::lvalue_reference ||
                 rt.kind == type::Kind::rvalue_reference) &&
                rt.operand.cv().has(cv_volatile))
                return undefined_value(evaluation_trace, state);
        }
    }
    type::Kind tk = type_table[x.type.unqualified()].kind;
    bool scalar = evaluated_type(x.type) != fundamental_type::none;
    if (!scalar && tk != type::Kind::pointer && tk != type::Kind::class_type &&
        tk != type::Kind::pointer_to_member)
        return CONST_UNKNOWN;
    bool lazy_pointer = tk == type::Kind::pointer &&
                        x.kind == semantic_node::Kind::entity && x.a &&
                        entity_table[x.entity_a()].constexpr_ &&
                        entity_table[x.entity_a()].definition &&
                        frame_object(state, x.entity_a()) == no_frame_object;
    /* a constexpr reference designates the object it is bound to: the read
       is of that object ([expr.const]/4) */
    bool bound_reference = false;
    if (x.kind == semantic_node::Kind::entity && x.a) {
        type::Kind rk =
            type_table[entity_table[x.entity_a()].type.unqualified()].kind;
        bound_reference =
            entity_table[x.entity_a()].kind == entity::Kind::variable &&
            (((entity_table[x.entity_a()].constexpr_ ||
               potentially_constant_reference(
                   tokens.files.behavior, entity_table[x.entity_a()],
                   entity_table[entity_table[x.entity_a()].enclosing])) &&
              entity_table[x.entity_a()].definition) ||
             usable_referent(tokens.files.behavior,
                             entity_table[x.entity_a()])) &&
            (rk == type::Kind::lvalue_reference ||
             rk == type::Kind::rvalue_reference);
    }
    if ((scalar || tk == type::Kind::pointer) && !lazy_pointer &&
        !bound_reference && x.kind == semantic_node::Kind::entity &&
        frame_object(state, x.entity_a()) == no_frame_object) {
        /* [expr.const]/5.8.1: "a non-volatile glvalue that refers to an
           object that is usable in constant expressions" (a pointer
           variable of the enclosing function, a parameter or a local, is
           one only when constexpr, whose value analysis does not keep:
           unknown) */
        const entity &e = entity_table[x.entity_a()];
        /* [expr.const]/5.1: `this` (the one variable of no name), "except
           in a constexpr function that is being evaluated as part of E":
           no invocation of the evaluation has it */
        if (e.kind == entity::Kind::variable && !e.name && !state.potential &&
            !state.frame && !closure_this(e))
            return CONST_NOT_CONSTANT_NOTE(rule_note::use_of_this);
        if (e.kind != entity::Kind::variable || !e.name)
            return CONST_UNKNOWN;
        if (e.wide_value) {
            v = constant_value();
            v.kind = constant_value::Kind::integer;
            v.integer = wide_variable_value(x.entity_a());
            return constness::constant;
        }
        if (e.usable == constness::unknown)
            return CONST_UNKNOWN_HELD(e);
        /* [impl.clang] a fold reads a const integral variable's
           initializer as it is now, though it was not a constant expression
           where it appeared (recurse2 = recurse1 defined later: "variable
           length array folded to constant array") */
        if (state.folding && e.usable == constness::not_constant &&
            !e.gnu_flags.has(GnuFlag::weak) && !e.automatic && e.definition &&
            e.type.cv().has(cv_const) && !e.type.cv().has(cv_volatile) &&
            is_integral(e.type)) {
            auto object = static_cast<uint32_t>(state.objects.size());
            constant_evaluation::object o;
            append_object(state, o);
            uint32_t outer_reading = state.reading;
            state.reading = 0;
            constness read = evaluate_initialization(
                state, e.type, e.definition, false, object);
            state.reading = outer_reading;
            if (read != constness::constant)
                return read;
            v = state.objects[object].value;
            if (!is_value(v))
                return CONST_UNKNOWN;
            return constness::constant;
        }
        if (e.usable == constness::not_constant ||
            e.gnu_flags.has(GnuFlag::weak)) {
            constness refused = unusable_variable_read(e, state.potential);
            if (refused == constness::not_constant)
                return refused;
            if (e.automatic)
                return CONST_NOT_CONSTANT;
            return CONST_UNKNOWN;
        }
        fundamental_type t = evaluated_type(e.type);
        if (t == fundamental_type::none)
            return CONST_UNKNOWN;
        v = value_of(t, e.value);
        return constness::constant;
    }
    /* [expr.const]/5.8: a scalar member of an automatic class object
       whose lifetime did not begin within the evaluation (the enclosing
       function's local or parameter): only a subobject of a constexpr
       object is usable in constant expressions */
    if (scalar && x.kind == semantic_node::Kind::member) {
        uint32_t root = x.a;
        while (semantics[root].kind == semantic_node::Kind::member)
            root = semantics[root].a;
        if (semantics[root].kind == semantic_node::Kind::entity &&
            frame_object(state, semantics[root].entity_a()) ==
                no_frame_object) {
            const entity &e = entity_table[semantics[root].entity_a()];
            if (e.kind == entity::Kind::variable && e.automatic &&
                !e.constexpr_ &&
                type_table[e.type.unqualified()].kind == type::Kind::class_type)
                return CONST_NOT_CONSTANT;
        }
    }
    /* [class.copy.ctor]/14: the copy of an empty class reads nothing, so
       a variable may be its source whether or not it is a constant
       (Highway's MaxLanes(d), V8's constexpr nullrep_t nullrep;;
       expr.const Example 2's monad): an automatic one a closure's only from
       C++17, where a lambda's call operator may be constexpr
       ([expr.prim.lambda.closure]/4), one of static storage duration a
       closure's too ([impl.clang] as clang) */
    if (tk == type::Kind::class_type && x.kind == semantic_node::Kind::entity &&
        x.a && frame_object(state, x.entity_a()) == no_frame_object) {
        const entity &e = entity_table[x.entity_a()];
        entity_index c = type_table[x.type.unqualified()].entity;
        if (e.kind == entity::Kind::variable && empty_class(c) &&
            copy_reads_nothing(c) &&
            (!e.automatic || !entity_table[c].details().lambda ||
             tokens.files.behavior.edition >= standard_edition::cplusplus_17)) {
            v = constant_value();
            v.kind = constant_value::Kind::class_object;
            return constness::constant;
        }
    }
    uint32_t object = 0;
    /* [class.union]/2: a read of a member that is not active; inside the
       read nothing is written (the subscripts' operands) */
    uint32_t outer_writing = state.writing;
    state.writing = 0;
    state.reading++;
    constness c = evaluate_object(state, node, object);
    state.reading--;
    state.writing = outer_writing;
    if (c != constness::constant)
        return c;
    if (!(object & element_place) && state.objects[object].opaque) {
        /* (an empty class's copy reads nothing, as above: the object a
           reference parameter designates) */
        entity_index copied = type_table[x.type.unqualified()].entity;
        if (tk == type::Kind::class_type && empty_class(copied) &&
            copy_reads_nothing(copied) &&
            (!entity_table[copied].details().lambda ||
             tokens.files.behavior.edition >= standard_edition::cplusplus_17)) {
            v = constant_value();
            v.kind = constant_value::Kind::class_object;
            return constness::constant;
        }
        return opaque_access(evaluation_trace, state, state.objects[object]);
    }
    /* [expr.const]/5.8: a variable that is not usable in constant
       expressions, read through a pointer or a reference */
    if (!(object & element_place) && state.objects[object].unusable) {
        entity_index owner = state.objects[object].entity;
        if (owner) {
            constness refused =
                unusable_variable_read(entity_table[owner], state.potential);
            if (refused == constness::not_constant)
                return refused;
        }
        return CONST_NOT_CONSTANT;
    }
    /* [basic.life]: the storage of a deleted object */
    if (!(object & element_place) && state.objects[object].freed)
        return CONST_NOT_CONSTANT;
    v = place_value(state, object);
    /* [expr.const]/5.8: the object's value must be one it was given; an
       indeterminate value is undefined behavior ([basic.indet]/2) */
    if (v.kind == constant_value::Kind::none)
        return undefined_value(evaluation_trace, state);
    /* [class.copy.ctor]/14: the implicit copy of a class object, member
       by member */
    if (is_object_value(v)) {
        /* [expr.const]/5.9 (5.10 in C++23): the copy reads the mutable
           members of an object usable in constant expressions */
        if (!(object & element_place) && state.objects[object].read_only &&
            has_mutable_subobject(x.type))
            return CONST_NOT_CONSTANT;
        v = copy_value(state, v, false);
    }
    return constness::constant;
}

/* [expr.const]/13: a member or base class subobject of an object of static
   storage duration that is not usable in constant expressions is designated,
   none of it read: its address is a constant whatever the object's value.
   Another object, opaque as the whole, stands for it. */
bool semantic_analysis::designate_static_part(constant_evaluation &state,
                                              uint32_t whole, uint32_t &part,
                                              uint32_t address_tree,
                                              entity_index key)
{
    if (state.reading || state.writing || state.member_call_object ||
        (whole & element_place) || whole >= state.objects.size())
        return false;
    const auto &w = state.objects[whole];
    if (!w.opaque)
        return false;
    if (!w.static_part && !w.mutable_temporary &&
        !(w.entity && !entity_table[w.entity].automatic &&
          !entity_table[w.entity].constexpr_ &&
          w.entity != state.initialized_variable &&
          !entity_table[w.entity].nonstatic_member))
        return false;
    for (size_t i = 0; i < state.objects.size(); i++)
        if (state.objects[i].static_part && state.objects[i].part_of == whole &&
            state.objects[i].part_key == key) {
            part = static_cast<uint32_t>(i);
            return true;
        }
    constant_evaluation::object p;
    p.read_only = w.read_only;
    p.opaque = true;
    p.unusable = w.unusable;
    p.outside = w.outside;
    p.static_unusable = w.static_unusable;
    p.mutable_temporary = w.mutable_temporary;
    p.static_part = true;
    p.tree = address_tree;
    p.part_of = whole;
    p.part_key = key;
    part = static_cast<uint32_t>(state.objects.size());
    append_object(state, p);
    return true;
}

/* [expr.const]/13: an element of an array of static storage duration whose
   elements the evaluation does not hold (opaque_array_base: llvm's
   X86MCRegisterClassStorage.Classes[0] of an extern object), designated
   only: an object of its own stands for it, the tree of its address (the
   pointer p, the glvalue node's object) for lowering */
bool semantic_analysis::opaque_element_place(constant_evaluation &state,
                                             uint32_t node,
                                             const constant_value &p,
                                             uint32_t &object)
{
    if (p.kind != constant_value::Kind::pointer || !p.count ||
        p.base < opaque_array_base || p.base >= unknown_bound_base ||
        !p.extent || p.offset >= p.extent)
        return false;
    uint32_t whole = p.base - opaque_array_base;
    if (whole >= state.objects.size() || state.objects[whole].frame)
        return false;
    qualified_type element_pointer =
        qualified_type::make(type_table.pointer_to(qualified_type::make(
                                 semantics[node].type.unqualified(), cv_none)),
                             cv_none);
    uint32_t address =
        pointer_tree(state, element_pointer, p, semantics[node].at);
    if (!address)
        return false;
    entity_index key(opaque_element_key + static_cast<uint32_t>(p.offset));
    return designate_static_part(state, whole, object, address, key);
}

/* whether place is the object evaluate_variable initializes (object 0), a
   variable of static storage duration that an address constant can name */
bool semantic_analysis::initialized_static_object(
    const constant_evaluation &state, uint32_t place) const
{
    if (place != 0 || state.objects.empty() || state.objects[0].frame ||
        !state.initialized_variable)
        return false;
    const entity &variable = entity_table[state.initialized_variable];
    return variable.kind == entity::Kind::variable && !variable.automatic &&
           !variable.nonstatic_member &&
           !variable.gnu_flags.has(GnuFlag::weak) && !variable.c11_thread_local;
}

/* [intro.object]/9: an empty base of the static variable under
   initialization is designated by the variable itself
   (base_subobject_place); initializing it, which leaves no value, goes to
   an object of its own so as not to replace the variable's.  place
   otherwise */
uint32_t semantic_analysis::empty_base_target(constant_evaluation &state,
                                              qualified_type t, uint32_t place)
{
    const struct type &r = type_table[t.unqualified()];
    if (r.kind != type::Kind::class_type || !is_class_entity(r.entity) ||
        !empty_class(r.entity))
        return place;
    /* (an empty base of a class with members, which the object stands for:
       base_subobject_place) */
    const constant_value &held = place_value(state, place);
    bool other_class = held.kind == constant_value::Kind::class_object &&
                       held.designator && held.designator != r.entity;
    if (!other_class) {
        if (!initialized_static_object(state, place))
            return place;
        const struct type &whole =
            type_table[entity_table[state.initialized_variable]
                           .type.unqualified()];
        if (whole.kind != type::Kind::class_type || whole.entity == r.entity)
            return place;
    }
    constant_evaluation::object scratch;
    place = static_cast<uint32_t>(state.objects.size());
    append_object(state, scratch);
    return place;
}

/* [intro.object]/9: whether base is an empty non-virtual base class
   subobject of the class object at place, the static variable under
   initialization (not a subobject of another object) */
bool semantic_analysis::empty_base_of_initialized_variable(
    const constant_evaluation &state, uint32_t place, entity_index base) const
{
    if (!base || !initialized_static_object(state, place))
        return false;
    const entity &b = entity_table[base];
    const struct type &bt = type_table[b.type.unqualified()];
    return !b.virtual_base && bt.kind == type::Kind::class_type &&
           is_class_entity(bt.entity) && empty_class(bt.entity);
}

/* [class.derived]/2: the place of the base class subobject base inside
   the class object at place (the subobjects with data are members of
   the class, base-clause.cpp), or unknown: an empty base has none */
constness semantic_analysis::base_subobject_place(
    constant_evaluation &state, uint32_t place, entity_index base,
    uint32_t &out, qualified_type pointer_type, token_index at)
{
    if (!base)
        return CONST_UNKNOWN;
    /* an inherited member function called on a variable that is no
       constant (Highway's st.LanesPerKey()): its object has no value, and
       nothing of it is read through the base either */
    if (state.member_call_object && !(place & element_place) &&
        place < state.objects.size() && state.objects[place].opaque) {
        out = place;
        return constness::constant;
    }
    /* [intro.object]/9: an empty base at its object's address, the object
       of a member call that reads none of it (Traits().LanesPerKey()) */
    /* (base is the base class subobject's entity: its class is asked) */
    if (state.member_call_object &&
        empty_class(type_table[entity_table[base].type.unqualified()].entity)) {
        out = place;
        return constness::constant;
    }
    /* [intro.object]/9: an empty base subobject is at its object's address
       and has no member to read or write: libc++'s tuple<E> constructs
       its __tuple_leaf, derived from E, through it */
    {
        const constant_value &whole = place_value(state, place);
        if (whole.kind == constant_value::Kind::class_object &&
            whole.designator && empty_class(whole.designator) &&
            empty_class(
                type_table[entity_table[base].type.unqualified()].entity)) {
            out = place;
            return constness::constant;
        }
    }
    /* ([conv.ptr]/3: the pointer to the member converted to the base) */
    uint32_t converted_tree = 0;
    uint32_t source_tree = 0;
    if (!(place & element_place) && place < state.objects.size())
        source_tree = state.objects[place].tree;
    /* (a static variable itself: `&x`) */
    if (!source_tree && !(place & element_place) &&
        place < state.objects.size() && state.objects[place].entity &&
        !state.objects[place].frame && state.objects[place].opaque) {
        const entity &variable = entity_table[state.objects[place].entity];
        if (variable.kind == entity::Kind::variable && !variable.automatic &&
            !variable.nonstatic_member) {
            expression_meaning named;
            named.type = variable.type;
            named.category = value_category::lvalue;
            named.entity = state.objects[place].entity;
            uint32_t node = expression_node(semantic_node::Kind::entity, named,
                                            at, named.entity.index());
            expression_meaning address;
            address.type = qualified_type::make(
                type_table.pointer_to(variable.type), cv_none);
            address.category = value_category::prvalue;
            address.evaluation = constness::unknown;
            source_tree = expression_node(semantic_node::Kind::address, address,
                                          at, node);
        }
    }
    if (source_tree) {
        expression_meaning converted_pointer;
        converted_pointer.type = pointer_type;
        converted_pointer.category = value_category::prvalue;
        converted_pointer.evaluation = constness::unknown;
        converted_tree = expression_node(
            semantic_node::Kind::conversion, converted_pointer, at, source_tree,
            0, static_cast<uint8_t>(conversion_kind::derived_to_base));
        semantics[converted_tree].set_entity_b(base);
    }
    if (designate_static_part(state, place, out, converted_tree, base))
        return constness::constant;
    /* [intro.object]/9: an empty base of the static variable under
       initialization, which has no member for it: its address, &variable
       converted, is a constant (`this` converted to the base in the
       variable's constructor, abseil's btree EmptyNodeType); nothing of it
       is read: the whole designates it, as for an empty whole above, and
       pointer_tree converts &variable to the base */
    if (empty_base_of_initialized_variable(state, place, base)) {
        out = place;
        return constness::constant;
    }
    if (find_base_subobject(state, place, base, out))
        return constness::constant;
    /* [intro.object]/9: an empty base of a class with members has no
       member for it either: the object stands for it (nothing of it is read
       or written; a class with two such bases tells them apart by their
       wholes).  Not through another empty base the object stands for
       already: in D : L, R with L : E and R : E, both E would be D's place,
       while [intro.object]/9 gives them distinct addresses */
    const constant_value &whole = place_value(state, place);
    if (whole.kind == constant_value::Kind::class_object &&
        whole.designator == entity_table[base].enclosing &&
        !entity_table[base].virtual_base &&
        empty_class(type_table[entity_table[base].type.unqualified()].entity)) {
        out = place;
        return constness::constant;
    }
    return CONST_UNKNOWN;
}

/* [class.derived]/2: the place of the base class subobject base in the
   class object at place: one of its members, or one of an intermediate
   base's (a pointer converted from the most derived class to an indirect
   base in one step, as the operand of an overloaded unary operator is) */
bool semantic_analysis::find_base_subobject(constant_evaluation &state,
                                            uint32_t place, entity_index base,
                                            uint32_t &out)
{
    const constant_value o = place_value(state, place);
    if (o.kind != constant_value::Kind::class_object || !o.designator)
        return false;
    const entity &k = entity_table[o.designator];
    for (uint32_t i = 0; i < k.member_count; i++)
        if (class_members[k.first_member + i] == base) {
            out = element_place | (o.first + i);
            return true;
        }
    for (uint32_t i = 0; i < k.member_count; i++) {
        entity_index member = class_members[k.first_member + i];
        if (entity_table[member].base_subobject &&
            find_base_subobject(state, element_place | (o.first + i), base,
                                out))
            return true;
    }
    return false;
}

/* [expr.static.cast]/11: the class object that holds the base subobject at
   place: found among the objects and elements of the evaluation */
constness
semantic_analysis::derived_object_place(const constant_evaluation &state,
                                        uint32_t place, entity_index base,
                                        uint32_t &out) const
{
    if (!base)
        return CONST_UNKNOWN;
    /* [intro.object]/9: an empty base the object of its class stands for
       (base_subobject_place) */
    if (place < state.objects.size() || (place & element_place)) {
        const constant_value &held = place_value(state, place);
        if (held.kind == constant_value::Kind::class_object &&
            held.designator &&
            held.designator == entity_table[base].enclosing &&
            empty_class(
                type_table[entity_table[base].type.unqualified()].entity)) {
            out = place;
            return constness::constant;
        }
    }
    if (!(place & element_place)) {
        /* [expr.static.cast]/11: the object is not a subobject of the class
           it is cast to when it is a complete object of another class: the
           cast has undefined behavior ([expr.const]/5.7, clang: cannot cast
           object of dynamic type to type) */
        if (place >= state.objects.size())
            return CONST_UNKNOWN;
        const constant_evaluation::object &whole = state.objects[place];
        if (whole.opaque || whole.heap ||
            whole.value.kind != constant_value::Kind::class_object ||
            !whole.value.designator)
            return CONST_UNKNOWN;
        const entity &held = entity_table[whole.value.designator];
        for (entity_index member_index : members_of(held))
            if (member_index == base)
                return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT_NOTE(rule_note::cast_dynamic_type);
    }
    uint32_t index = place & ~element_place;
    for (size_t pass = 0; pass < 2; pass++) {
        size_t n = state.objects.size();
        if (pass)
            n = state.elements.size();
        for (size_t i = 0; i < n; i++) {
            const constant_value *v = &state.elements[0];
            if (pass)
                v = &state.elements[i];
            else
                v = &state.objects[i].value;
            if (v->kind != constant_value::Kind::class_object ||
                !v->designator || index < v->first ||
                index >= v->first + v->count)
                continue;
            const entity &k = entity_table[v->designator];
            if (class_members[k.first_member + (index - v->first)] != base)
                continue;
            out = static_cast<uint32_t>(i);
            if (pass)
                out |= element_place;
            return constness::constant;
        }
    }
    return CONST_UNKNOWN;
}

/* [expr.static.cast]/11: a pointer to a base of a variable that is no
   constant (&t converted to its bases, the object's tree) converted back
   to the class of base: t's class is the dynamic type, so a class not
   derived from it holds no such object; one that it is, or is derived
   from, is &t converted to it again */
constness semantic_analysis::downcast_static_base(
    constant_evaluation &state, uint32_t place, entity_index base,
    constant_value &v, qualified_type pointer_type, token_index at)
{
    uint32_t root = state.objects[place].tree;
    while (semantics[root].kind == semantic_node::Kind::conversion &&
           static_cast<conversion_kind>(semantics[root].op) ==
               conversion_kind::derived_to_base)
        root = semantics[root].a;
    if (semantics[root].kind != semantic_node::Kind::address ||
        semantics[semantics[root].a].kind != semantic_node::Kind::entity)
        return CONST_UNKNOWN;
    const entity &variable =
        entity_table[semantics[semantics[root].a].entity_a()];
    const struct type &complete = type_table[variable.type.unqualified()];
    entity_index target = entity_table[base].enclosing;
    if (complete.kind != type::Kind::class_type || !is_class_entity(target))
        return CONST_UNKNOWN;
    owned_array<entity_index> steps;
    if (complete.entity != target &&
        !nonvirtual_path(complete.entity, target, steps)) {
        if (base_subobjects(complete.entity, target))
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT_NOTE(rule_note::cast_dynamic_type);
    }
    uint32_t converted_tree = root;
    for (size_t i = 0; i < steps.size(); i++) {
        expression_meaning converted;
        converted.type = pointer_type;
        if (i + 1 < steps.size())
            converted.type = qualified_type::make(
                type_table.pointer_to(qualified_type::make(
                    entity_table[steps[i]].type.unqualified(),
                    variable.type.cv())),
                cv_none);
        converted.category = value_category::prvalue;
        converted.evaluation = constness::unknown;
        converted_tree = expression_node(
            semantic_node::Kind::conversion, converted, at, converted_tree, 0,
            static_cast<uint8_t>(conversion_kind::derived_to_base));
        semantics[converted_tree].set_entity_b(steps[i]);
    }
    return evaluate_node(state, converted_tree, v);
}

/* [conv.ptr]/3, [expr.static.cast]/11: the pointer p converted to the
   base class subobject (to_base) or back to the class object holding it */
constness semantic_analysis::convert_base_pointer(
    constant_evaluation &state, bool to_base, entity_index base,
    const constant_value &p, constant_value &v, qualified_type pointer_type,
    token_index at)
{
    if (p.kind != constant_value::Kind::pointer)
        return CONST_UNKNOWN;
    v = p;
    if (!p.count)
        return constness::constant;
    uint32_t place = 0;
    constness c = pointed_place(state, p, place);
    if (c != constness::constant)
        return c;
    uint32_t moved = 0;
    if (!to_base && !(place & element_place) && place < state.objects.size() &&
        state.objects[place].opaque && !state.objects[place].heap &&
        state.objects[place].tree)
        return downcast_static_base(state, place, base, v, pointer_type, at);
    if (to_base)
        c = base_subobject_place(state, place, base, moved, pointer_type, at);
    else
        c = derived_object_place(state, place, base, moved);
    if (c != constness::constant)
        return c;
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    v.count = 1;
    v.first = moved;
    if (!(moved & element_place)) {
        v.stamp = state.objects[moved].serial;
        return constness::constant;
    }
    /* [expr.add]/4: the class object an element of an array is a pointer
       to that element, which arithmetic moves within the array (clang
       forgets the array until the pointer is stored: (D *)pb - 1 in one
       expression is not constant there, a variable holding (D *)pb minus
       1 is) */
    uint32_t index = moved & ~element_place;
    for (size_t pass = 0; pass < 2; pass++) {
        size_t n = state.objects.size();
        if (pass)
            n = state.elements.size();
        for (size_t i = 0; i < n; i++) {
            const constant_value *a = &state.elements[0];
            if (pass)
                a = &state.elements[i];
            else
                a = &state.objects[i].value;
            if (a->kind != constant_value::Kind::array || index < a->first ||
                index >= a->first + a->count)
                continue;
            v.base = a->first;
            v.extent = a->count;
            v.offset = index - a->first;
            return constness::constant;
        }
    }
    return constness::constant;
}

/* the most derived class object the subobject at place is part of: the
   enclosing object while the place is a base class subobject of one */
uint32_t semantic_analysis::most_derived_place(const constant_evaluation &state,
                                               uint32_t place,
                                               bool constructed) const
{
    for (size_t guard = 0; guard < 64; guard++) {
        if (constructed)
            for (const auto &running : state.constructing)
                if (running.place == place)
                    return place;
        if (!(place & element_place))
            return place;
        uint32_t index = place & ~element_place;
        bool climbed = false;
        for (size_t pass = 0; pass < 2 && !climbed; pass++) {
            size_t n = state.objects.size();
            if (pass)
                n = state.elements.size();
            for (size_t i = 0; i < n; i++) {
                optional<const constant_value &> candidate;
                if (pass)
                    candidate = state.elements[i];
                else
                    candidate = state.objects[i].value;
                const constant_value &o = candidate.value();
                if (o.kind != constant_value::Kind::class_object ||
                    !o.designator || index < o.first ||
                    index >= o.first + o.count)
                    continue;
                const entity &k = entity_table[o.designator];
                entity_index member =
                    class_members[k.first_member + (index - o.first)];
                if (!entity_table[member].base_subobject)
                    return place;
                auto enclosing = static_cast<uint32_t>(i);
                if (pass)
                    enclosing |= element_place;
                /* (a class under construction whose bases are still being
                   initialized: not its type yet) */
                if (constructed)
                    for (const auto &running : state.constructing)
                        if (running.place == enclosing && !running.typed)
                            return place;
                place = enclosing;
                climbed = true;
                break;
            }
        }
        if (!climbed)
            return place;
    }
    return place;
}

/* the place of the subobject of class target in the class object at place
   (itself, or one of its base class subobjects, depth first) */
bool semantic_analysis::subobject_of_class(const constant_evaluation &state,
                                           uint32_t place, entity_index target,
                                           uint32_t &out) const
{
    const constant_value &o = place_value(state, place);
    if (o.kind != constant_value::Kind::class_object)
        return false;
    if (o.designator == target) {
        out = place;
        return true;
    }
    const entity &k = entity_table[o.designator];
    for (uint32_t i = 0; i < k.member_count; i++) {
        if (!entity_table[class_members[k.first_member + i]].base_subobject)
            continue;
        if (subobject_of_class(state, element_place | (o.first + i), target,
                               out))
            return true;
    }
    return false;
}

/* [class.virtual]/16: for the virtual function f called on the object self
   points to: the final overrider g in the dynamic class of the object, and
   a pointer to the subobject of g's class that is its `this` */
constness semantic_analysis::virtual_target(const constant_evaluation &state,
                                            const constant_value &self,
                                            entity_index f, entity_index &g,
                                            constant_value &adjusted) const
{
    uint32_t place = 0;
    constness c = pointed_place(state, self, place);
    if (c != constness::constant)
        return c;
    uint32_t top = most_derived_place(state, place, true);
    if (!(top & element_place) && top < state.objects.size() &&
        state.objects[top].unknown_referent)
        return CONST_NOT_CONSTANT_NOTE(rule_note::unknown_dynamic_type);
    const constant_value &o = place_value(state, top);
    if (o.kind != constant_value::Kind::class_object || !o.designator)
        return CONST_UNKNOWN;
    const dynamic_class *d = dynamic_of(o.designator);
    if (!d || !d->group_count)
        return CONST_UNKNOWN;
    const vtable_group &first = vtable_groups[d->first_group];
    const vtable_group &last =
        vtable_groups[d->first_group + d->group_count - 1];
    entity_index found = 0;
    for (uint32_t k = first.first_slot; k < last.first_slot + last.slot_count;
         k++) {
        entity_index slot = vtable_slots[k];
        if (slot == f || overrides_function(slot, f)) {
            found = slot;
            break;
        }
    }
    if (!found || entity_table[found].pure ||
        entity_table[found].kind != entity::Kind::function)
        return CONST_UNKNOWN;
    uint32_t sub = 0;
    if (!subobject_of_class(state, top, entity_table[found].enclosing, sub))
        return CONST_UNKNOWN;
    adjusted = constant_value();
    adjusted.kind = constant_value::Kind::pointer;
    adjusted.count = 1;
    adjusted.first = sub;
    if (!(sub & element_place))
        adjusted.stamp = state.objects[sub].serial;
    g = found;
    return constness::constant;
}

/* [expr.sub]/1: the pointer E1[E2] designates, "*((E1)+(E2))": the pointer
   operand (an array converted) moved by the index */
constness semantic_analysis::evaluate_subscript_pointer(
    constant_evaluation &state, uint32_t node, constant_value &moved)
{
    const semantic_node x = semantics[node];
    uint32_t pointer_node = x.a, index_node = x.b;
    if (type_table[semantics[pointer_node].type.unqualified()].kind !=
        type::Kind::pointer) {
        uint32_t held = pointer_node;
        pointer_node = index_node;
        index_node = held;
    }
    /* [expr.sub]/1 (C++17): E1 is sequenced before E2, whichever is the
       pointer (op 1: the analysis put the written E2 first) */
    constant_value p, index;
    uint32_t first_node = pointer_node, second_node = index_node;
    constant_value *first = &p, *second = &index;
    if (x.op == 1) {
        first_node = index_node;
        second_node = pointer_node;
        first = &index;
        second = &p;
    }
    constness c = evaluate_node(state, first_node, *first);
    if (c != constness::constant)
        return c;
    c = evaluate_node(state, second_node, *second);
    if (c != constness::constant)
        return c;
    if (p.kind != constant_value::Kind::pointer ||
        index.kind != constant_value::Kind::integer)
        return CONST_UNKNOWN;
    __int128 n;
    if (!pointer_offset_count(semantics[index_node].type, index, n))
        return CONST_NOT_CONSTANT;
    return offset_pointer(p, n, moved);
}

/* [basic.compound]/3.3, [expr.add]/4: the pointer to an object that is an
   element of an array object is a pointer into that array: the glvalue of
   an element (a reference bound to `a[i]`, an object expression the
   evaluation reached by another way than the subscript) has the array's
   extent, so P + J and P - Q know the array.  The array is the one among
   the evaluation's values whose elements hold the place; an element of no
   array (a member of a class object) is a pointer to one object. */
void semantic_analysis::array_element_pointer(const constant_evaluation &state,
                                              uint32_t place,
                                              constant_value &p) const
{
    const uint32_t index = place & ~element_place;
    for (size_t pass = 0; pass < 2; pass++) {
        size_t n = state.objects.size();
        if (pass)
            n = state.elements.size();
        for (size_t i = 0; i < n; i++) {
            /* the objects, then the elements of arrays: index only the
               table this pass walks */
            optional<const constant_value &> held;
            if (pass)
                held = state.elements[i];
            else
                held = state.objects[i].value;
            const constant_value &a = held.value();
            if (a.kind != constant_value::Kind::array || index < a.first ||
                index >= a.first + a.count)
                continue;
            p.base = a.first;
            p.extent = a.count;
            p.offset = index - a.first;
            return;
        }
    }
}

/* [expr.unary.op]/1: "the result is an lvalue referring to the object to
   which the expression points": the place of that object.  The null
   pointer designates none ([basic.compound]/3), nor does one past the end
   of an array ([expr.add]/4); a place that is gone (an object of a block
   that ended) is not known. */
constness semantic_analysis::pointed_place(const constant_evaluation &state,
                                           const constant_value &p,
                                           uint32_t &place) const
{
    if (p.kind != constant_value::Kind::pointer)
        return CONST_UNKNOWN;
    /* [expr.unary.op]/1, [expr.const]/5.7: the operand of the indirection
       is null: undefined behavior (past the end: not decided, a member
       that is static does not read the object) */
    if (!p.count)
        return CONST_NOT_CONSTANT_RULE;
    if (p.extent && p.offset >= p.extent) {
        /* [expr.const]/5.8: the read of the (hypothetical) element one
           past the end of an array designates no object (a pointer to one
           object is not followed: it may be an element the evaluation
           models as an object) */
        if (state.reading && !state.potential && p.base != single_object_base)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_past_the_end);
        return CONST_NOT_CONSTANT;
    }
    uint32_t index = p.first;
    if (index & element_place) {
        if ((index & ~element_place) >= state.elements.size()) {
            /* [expr.const]/5.8: an element of an array the evaluation does
               not hold, of a variable that is not constexpr: no array is
               usable in constant expressions without it ([expr.const]/4) */
            if (state.reading && !state.potential &&
                p.base >= opaque_array_base && p.base < unknown_bound_base &&
                p.base - opaque_array_base < state.objects.size()) {
                const constant_evaluation::object &o =
                    state.objects[p.base - opaque_array_base];
                const entity &e = entity_table[o.entity];
                /* (a variable whose declaration analysis did not finish:
                   whether it is constexpr is not known) */
                if (o.entity && !declaration_well_formed(e.holder))
                    return CONST_UNKNOWN_HELD(e);
                if (!o.static_part && o.entity &&
                    e.kind == entity::Kind::variable && !e.constexpr_ &&
                    !e.automatic && o.entity != state.initialized_variable &&
                    type_table[e.type.unqualified()].kind ==
                        type::Kind::array) {
                    if (type_table[e.type.unqualified()].operand.cv().has(
                            cv_const)) {
                        if (state.reads_const)
                            return CONST_UNKNOWN;
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::read_non_constexpr_variable);
                    }
                    return CONST_NOT_CONSTANT_NOTE(
                        rule_note::read_non_const_variable);
                }
            }
            return CONST_UNKNOWN;
        }
    } else if (index >= state.objects.size() ||
               (p.stamp && state.objects[index].serial != p.stamp)) {
        /* (a place that is gone, or another object's now) */
        if (state.reading && !state.potential && p.stamp)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_outside_lifetime);
        if (state.writing && !state.potential && p.stamp)
            return CONST_NOT_CONSTANT_NOTE(rule_note::modify_outside_lifetime);
        return CONST_UNKNOWN;
    }
    place = index;
    return constness::constant;
}

/* [class.bit]/1: a bit-field holds the value modulo 2^width ([conv.integral],
   as the type of the field when it is signed: the width's sign bit); the
   value v stored to the member the node target names */
constant_value semantic_analysis::bit_field_stored(uint32_t target,
                                                   constant_value v) const
{
    if (semantics[target].kind != semantic_node::Kind::member)
        return v;
    return bit_field_member_stored(semantics[target].entity_b(), v);
}

constant_value
semantic_analysis::bit_field_member_stored(entity_index member,
                                           constant_value v) const
{
    const entity &m = entity_table[member];
    if (!m.bit_field || !m.details().bit_width || m.details().bit_width >= 64 ||
        v.kind != constant_value::Kind::integer)
        return v;
    fundamental_type t = evaluated_type(m.type);
    if (t == fundamental_type::none || fundamental_type_is_floating(t))
        return v;
    unsigned __int128 mask =
        (static_cast<unsigned __int128>(1) << m.details().bit_width) - 1;
    unsigned __int128 kept = v.integer & mask;
    if (t != fundamental_type::bool_ &&
        fundamental_type_is_signed(tokens.files.behavior, t) &&
        (kept >> (m.details().bit_width - 1)) & 1)
        kept |= ~mask;
    v.integer = kept;
    return v;
}

/* the integer operand of pointer arithmetic as a signed count; a value an
   unsigned type holds above what a signed count does is no index of any
   array ([expr.add]/4) */
bool semantic_analysis::pointer_offset_count(qualified_type type,
                                             const constant_value &i,
                                             __int128 &n) const
{
    fundamental_type t = evaluated_type(type);
    n = static_cast<__int128>(i.integer);
    if (t == fundamental_type::none ||
        fundamental_type_is_signed(tokens.files.behavior, t))
        return true;
    return i.integer <= static_cast<unsigned __int128>(INT64_MAX);
}

/* [expr.add]/4: "If P points to an element x[i] of an array object x with n
   elements, the expressions P + J and J + P (where J has the value j) point
   to the (possibly hypothetical) element x[i + j] if 0 <= i + j <= n;
   otherwise, the behavior is undefined."  The null pointer plus 0 is null
   (/4.1).  A pointer to an object that is not an element is not moved
   (unknown) except by 0. */
constness semantic_analysis::offset_pointer(const constant_value &p, __int128 n,
                                            constant_value &moved) const
{
    if (p.kind != constant_value::Kind::pointer)
        return CONST_UNKNOWN;
    moved = p;
    if (n == 0)
        return constness::constant;
    if (!p.count)
        return CONST_NOT_CONSTANT;
    /* an array of unknown bound: any other element is not known to exist
       (the wording of CWG direction, clang's note) */
    if (p.base == unknown_bound_base)
        return CONST_NOT_CONSTANT_NOTE(rule_note::index_unknown_bound);
    if (!p.extent || p.base == single_object_base) {
        /* [expr.add]/4.2 ([basic.compound]/3.3): "an object that is not an
           array element is considered to belong to an array with one
           element of that type": the pointer to it moved by 0 or 1 */
        __int128 j = n;
        if (p.extent)
            j += static_cast<__int128>(p.offset);
        if (j < 0 || j > 1)
            return CONST_NOT_CONSTANT;
        moved.offset = static_cast<uint64_t>(j);
        moved.extent = 0;
        moved.base = 0;
        if (j) {
            moved.extent = 1;
            moved.base = single_object_base;
        }
        return constness::constant;
    }
    __int128 i = static_cast<__int128>(p.offset) + n;
    /* [expr.add]/4.2, [expr.const]/5.7: undefined behavior */
    if (i < 0 || i > static_cast<__int128>(p.extent))
        return CONST_NOT_CONSTANT_RULE;
    moved.offset = static_cast<uint64_t>(i);
    moved.first = element_place | (p.base + static_cast<uint32_t>(i));
    return constness::constant;
}

/* [conv.array]/1: "An lvalue or rvalue of type 'array of N T' ... can be
   converted to a prvalue of type 'pointer to T'.  The result is a pointer
   to the first element of the array." */
/* [lex.string]/9: a string literal object of the text's chars and the
   terminating zero, read-only */
uint32_t semantic_analysis::text_object(constant_evaluation &state,
                                        const char *text, size_t size)
{
    uint32_t count = static_cast<uint32_t>(size) + 1;
    constant_value a;
    a.kind = constant_value::Kind::array;
    a.first = static_cast<uint32_t>(state.elements.size());
    a.count = count;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t u = 0;
        if (i < size)
            u = static_cast<uint8_t>(text[i]);
        state.elements.append(value_of(fundamental_type::char_, u));
        state.element_read_only.append(1);
    }
    constant_evaluation::object o;
    o.read_only = true;
    o.literal = true;
    o.value = a;
    auto object = static_cast<uint32_t>(state.objects.size());
    append_object(state, o);
    pin_objects(state);
    return object;
}

/* [ext:clang_source_location] the place is the call's inside a default
   argument, else where the builtin is written (as the lowering's) */
constness semantic_analysis::evaluate_source_location(
    constant_evaluation &state, const semantic_node &x, constant_value &v)
{
    token_index at = x.at;
    entity_index function = x.entity_b();
    auto which = static_cast<source_location_builtin>(x.op);
    if (which == source_location_builtin::placed_object)
        return source_location_object(state, at, function, x.type, v);
    if (state.call_site_at) {
        at = state.call_site_at;
        function = state.call_site_function;
    }
    source_position p = tokens.position(at);
    if (which == source_location_builtin::line ||
        which == source_location_builtin::column) {
        fundamental_type t = evaluated_type(x.type);
        if (t == fundamental_type::none)
            return CONST_UNKNOWN;
        uint64_t n = p.column;
        if (which == source_location_builtin::line)
            n = p.line;
        v = value_of(t, n);
        return constness::constant;
    }
    owned_buffer text;
    if (which == source_location_builtin::function) {
        if (function && entity_table[function].name) {
            size_t length = 0;
            const char *name = tokens.pp.identifier_spelling(
                entity_table[function].name - 1, &length);
            common::buffer_append(text.get(), name, length);
        }
    } else if (which == source_location_builtin::object) {
        return source_location_object(state, at, function, x.type, v);
    } else {
        const char *name = "";
        if (p.file_name)
            name = p.file_name;
        const char *slash = strrchr(name, '/');
        if (which == source_location_builtin::file_name && slash)
            name = slash + 1;
        common::buffer_string_append(text.get(), name);
    }
    if (text.size() + 1 > constant_full_expression_limit)
        return CONST_UNKNOWN;
    return first_element_pointer(
        state, text_object(state, text.data(), text.size()), v);
}

/* [ext:clang_source_location] __builtin_source_location(): the address
   of a read-only std::source_location::__impl holding the file name, the
   function's name as __PRETTY_FUNCTION__ has it, the line and the column,
   its members found by their names (the ones clang requires) */
constness semantic_analysis::source_location_object(constant_evaluation &state,
                                                    token_index at,
                                                    entity_index function,
                                                    qualified_type pointer,
                                                    constant_value &v)
{
    qualified_type impl_type = type_table[pointer.unqualified()].operand;
    const struct type &impl = type_table[impl_type.unqualified()];
    if (impl.kind != type::Kind::class_type)
        return CONST_UNKNOWN;
    const entity &k = entity_table[impl.entity];
    owned_buffer function_text;
    if (function && (!keep_pretty_function(function) ||
                     !predefined_name_text(function, PredefinedNameForm::pretty,
                                           function_text, at)))
        return CONST_UNKNOWN;
    source_position p = tokens.position(at);
    const char *file = "";
    if (p.file_name)
        file = p.file_name;
    constant_value o;
    o.kind = constant_value::Kind::class_object;
    o.designator = impl.entity;
    o.count = k.member_count;
    std::array<constant_value, 4> made;
    std::array<bool, 4> found = {};
    static const std::array<const char *, 4> names = {
        "_M_file_name", "_M_function_name", "_M_line", "_M_column"};
    std::array<uint32_t, 4> slot = {};
    for (uint32_t i = 0; i < k.member_count; i++) {
        const entity &m = entity_table[class_members[k.first_member + i]];
        size_t length = 0;
        const char *name = "";
        if (m.name)
            name = tokens.pp.identifier_spelling(m.name - 1, &length);
        for (size_t n = 0; n < names.size(); n++)
            if (length == strlen(names[n]) && !memcmp(name, names[n], length)) {
                found[n] = true;
                slot[n] = i;
            }
    }
    for (bool f : found)
        if (!f)
            return CONST_UNKNOWN;
    constness c = first_element_pointer(
        state, text_object(state, file, strlen(file)), made[0]);
    if (c != constness::constant)
        return c;
    c = first_element_pointer(
        state, text_object(state, function_text.data(), function_text.size()),
        made[1]);
    if (c != constness::constant)
        return c;
    /* (in the members' own types: clang's signed char _M_line wraps) */
    auto member_type = [&](size_t n) {
        return fundamental_of(
            entity_table[class_members[k.first_member + slot[n]]].type);
    };
    auto member_value = [&](size_t n, uint32_t number) {
        fundamental_type t = member_type(n);
        return value_of(t, static_cast<uint64_t>(
                               integer_wrap(tokens.files.behavior, t, number)));
    };
    made[2] = member_value(2, p.line);
    made[3] = member_value(3, p.column);
    /* [impl.clang] one object per content: the same file, function, line
       and column (as the members hold them) give the same address */
    for (uint32_t i = 0; i < state.objects.size(); i++) {
        const constant_evaluation::object &seen = state.objects[i];
        if (!seen.source_location || !seen.tree ||
            semantics[seen.tree].entity_b() != function ||
            semantics[seen.tree].type.unqualified() != pointer.unqualified())
            continue;
        const char *seen_file =
            tokens.position(semantics[seen.tree].at).file_name;
        if (!seen_file)
            seen_file = "";
        if (strcmp(seen_file, file) ||
            state.elements[seen.value.first + slot[2]].integer !=
                made[2].integer ||
            state.elements[seen.value.first + slot[3]].integer !=
                made[3].integer)
            continue;
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.count = 1;
        v.first = i;
        v.stamp = seen.serial;
        return constness::constant;
    }
    o.first = static_cast<uint32_t>(state.elements.size());
    for (uint32_t i = 0; i < k.member_count; i++) {
        state.elements.append(constant_value());
        state.element_read_only.append(1);
    }
    for (size_t n = 0; n < made.size(); n++)
        state.elements[o.first + slot[n]] = made[n];
    constant_evaluation::object object;
    object.read_only = true;
    object.source_location = true;
    object.value = o;
    /* (its address as the lowering emits it, data of its own) */
    expression_meaning m;
    m.type = qualified_type::make(pointer.unqualified(), cv_none);
    m.category = value_category::prvalue;
    object.tree = expression_node(
        semantic_node::Kind::source_location, m, at, 0, function.index(),
        static_cast<uint8_t>(source_location_builtin::placed_object));
    auto place = static_cast<uint32_t>(state.objects.size());
    append_object(state, object);
    pin_objects(state);
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    v.count = 1;
    v.first = place;
    v.stamp = state.objects[place].serial;
    return constness::constant;
}

constness semantic_analysis::evaluate_array_pointer(constant_evaluation &state,
                                                    uint32_t node,
                                                    constant_value &v)
{
    uint32_t array = 0;
    constness c = evaluate_object(state, node, array);
    if (c != constness::constant)
        return c;
    /* (the decay of an array the evaluation has no value for: its address
       is not read, [expr.const]/5.8 does not apply) */
    if (!(array & element_place) && state.objects[array].opaque) {
        /* a declared array of unknown bound (`extern int a[];`): its first
           element's address ([conv.array]/1) */
        const entity_index owner = state.objects[array].entity;
        /* ... or an array member of such a variable, designated only
           ([expr.const]/13: llvm's `constexpr const TargetRegisterClass &R
           = X86MCRegisterClassStorage.Classes[0]` of an extern object) */
        bool static_member = state.objects[array].static_part &&
                             semantics[node].type.unqualified();
        if (static_member ||
            (owner && entity_table[owner].kind == entity::Kind::variable &&
             !entity_table[owner].automatic)) {
            qualified_type array_type = semantics[node].type;
            if (!static_member)
                array_type = entity_table[owner].type;
            const struct type &t = type_table[array_type.unqualified()];
            if (t.kind == type::Kind::array && !t.bound_known) {
                v = constant_value();
                v.kind = constant_value::Kind::pointer;
                v.count = 1;
                v.base = unknown_bound_base;
                v.first = array;
                v.stamp = state.objects[array].serial;
                return constness::constant;
            }
            /* an array of known bound whose elements the evaluation does not
               hold (not constexpr, or declared only): the pointer has its
               extent, so [expr.add]/4's bounds apply; its elements are never
               read (the place is no element of the evaluation) */
            if (t.kind == type::Kind::array && t.bound_known && t.bound &&
                t.bound < opaque_array_limit) {
                v = constant_value();
                v.kind = constant_value::Kind::pointer;
                v.count = 1;
                v.base = opaque_array_base + array;
                v.extent = static_cast<uint32_t>(t.bound);
                v.offset = 0;
                v.first = element_place | v.base;
                return constness::constant;
            }
        }
        return CONST_UNKNOWN;
    }
    return first_element_pointer(state, array, v);
}

/* [conv.array]: the pointer to the first element of the array object */
constness semantic_analysis::first_element_pointer(constant_evaluation &state,
                                                   uint32_t array,
                                                   constant_value &v)
{
    const constant_value a = place_value(state, array);
    /* [basic.life]/7: an element of the variable named in its own
       initializer before the initialization made it (an array the
       evaluation made has a value from the start: one with none is a part
       of the variable not initialized yet) */
    if (state.initialized_variable && a.kind == constant_value::Kind::none &&
        state.reading && !state.potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_outside_lifetime);
    if (a.kind != constant_value::Kind::array || !a.count)
        return CONST_UNKNOWN;
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    v.count = 1;
    v.base = a.first;
    v.extent = a.count;
    v.offset = 0;
    v.first = element_place | a.first;
    v.literal = !(array & element_place) && state.objects[array].literal;
    /* each evaluation of a string literal is its own for a comparison
       ([lex.string]/9: whether they are one object is unspecified): the
       pointers made from it share the version.  Outside any invocation
       the literal is evaluated once, as the initializer of the variable
       that holds the pointer, whose value is the same each time it is
       read (clang: string == also_string): the literal's version */
    if (v.literal) {
        v.stamp = ++state.serials;
        if (!state.frame)
            for (const auto &made : state.literals)
                if (made.object == array)
                    v.stamp = literal_version | made.at.index();
    }
    return constness::constant;
}

/* [class.temporary]/2: object, made from objects_before on, is a
   temporary of the type referred (a reference's, or a pointer's: the
   object it points to), with the objects made on the way, which only it
   reaches; one an inner binding or cast materialized keeps its type
   ((A &)(const A &)A{1}, [expr.static.cast]/4) */
void semantic_analysis::mark_temporaries(constant_evaluation &state,
                                         size_t objects_before, uint32_t object,
                                         qualified_type referred) const
{
    if ((object & element_place) || object < objects_before ||
        object >= state.objects.size())
        return;
    const struct type &rt = type_table[referred.unqualified()];
    if (rt.kind == type::Kind::lvalue_reference ||
        rt.kind == type::Kind::rvalue_reference ||
        rt.kind == type::Kind::pointer)
        referred = rt.operand;
    Qualifiers cv = cv_of(type_table, referred);
    for (size_t i = objects_before; i < state.objects.size(); i++) {
        constant_evaluation::object &t = state.objects[i];
        if (t.entity || t.literal || t.heap || t.frame != state.frame ||
            t.temporary)
            continue;
        t.temporary = true;
        t.const_temporary = cv.has(cv_const) && !cv.has(cv_volatile);
    }
}

/* [dcl.init.ref]/5.1: a reference bound to a glvalue refers to its object;
   to a prvalue ([dcl.init.ref]/5.2, a temporary) is not modelled */
constness semantic_analysis::evaluate_binding(constant_evaluation &state,
                                              uint32_t node, constant_value &v)
{
    uint32_t bound = semantics[node].a;
    /* [dcl.init.ref]/5.4.2: a prvalue of class type is materialized as a
       temporary the reference is bound to ([class.temporary]/2): outside
       a function's invocation (a call's arguments and returns have their
       own lifetimes, not modelled) */
    uint32_t object = 0;
    constness c;
    size_t objects_before = state.objects.size();
    if (semantics[bound].category == value_category::prvalue &&
        !evaluated_class(semantics[bound].type) &&
        type_table[semantics[bound].type.unqualified()].kind !=
            type::Kind::array) {
        /* a scalar prvalue: the temporary holds its value */
        type::Kind bk = type_table[semantics[bound].type.unqualified()].kind;
        /* (a pointer to member too: llvm::invoke(&C::m, ...)'s FnT &&) */
        if (bk != type::Kind::pointer && bk != type::Kind::pointer_to_member &&
            !is_vector_kind(bk) &&
            evaluated_type(semantics[bound].type) == fundamental_type::none)
            return CONST_UNKNOWN;
        constant_value u;
        c = evaluate_node(state, bound, u);
        if (c != constness::constant)
            return c;
        constant_evaluation::object o;
        o.frame = state.frame;
        o.value = u;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        pin_objects(state);
    } else {
        c = evaluate_object(state, bound, object);
    }
    if (c != constness::constant)
        return c;
    /* [class.temporary]/2: the object the binding materialized; its type
       is the reference's, cv-qualified as it is ([dcl.init.ref]/5) */
    mark_temporaries(state, objects_before, object, semantics[node].type);
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    v.count = 1;
    v.first = object;
    if (!(object & element_place))
        v.stamp = state.objects[object].serial;
    return constness::constant;
}

/* the object of the evaluation a place is in (an element place: the
   object whose value holds it, through the class values holding it) and
   its byte offset there; false where that is not known (an element of an
   array of scalars, a virtual base, a value held in two places) */
bool semantic_analysis::place_in_object(const constant_evaluation &state,
                                        uint32_t place, uint32_t &root,
                                        uint64_t &offset) const
{
    offset = 0;
    for (uint32_t steps = 0; steps < 64; steps++) {
        if (!(place & element_place)) {
            root = place;
            return place < state.objects.size();
        }
        uint32_t element = place & ~element_place;
        uint32_t containers = 0, parent = 0;
        constant_value held;
        auto consider = [&](const constant_value &v, uint32_t at) {
            if ((v.kind == constant_value::Kind::class_object ||
                 v.kind == constant_value::Kind::union_object ||
                 v.kind == constant_value::Kind::array) &&
                v.first <= element && element - v.first < v.count) {
                containers++;
                parent = at;
                held = v;
            }
        };
        for (uint32_t i = 0; i < state.objects.size(); i++)
            consider(state.objects[i].value, i);
        for (uint32_t i = 0; i < state.elements.size(); i++)
            consider(state.elements[i], element_place | i);
        if (containers != 1)
            return false;
        if (held.kind == constant_value::Kind::array) {
            /* an element of an array of class objects is at the element's
               index times the class's size (an array of scalars: the width
               of the element is not known here) */
            const constant_value &first_element = state.elements[held.first];
            if (first_element.kind != constant_value::Kind::class_object)
                return false;
            offset += static_cast<uint64_t>(element - held.first) *
                      entity_table[first_element.designator].details().size;
            place = parent;
            continue;
        }
        if (held.kind == constant_value::Kind::class_object) {
            const entity &k = entity_table[held.designator];
            const entity &m =
                entity_table[class_members[k.first_member +
                                           (element - held.first)]];
            if (m.virtual_base || m.bit_field)
                return false;
            offset += m.details().offset;
        }
        place = parent;
    }
    return false;
}

/* [ext:gnu_attributes] a pointer to a weak function or variable, whose
   address is null when no definition is linked */
bool semantic_analysis::weak_address(const constant_evaluation &state,
                                     const constant_value &pointer) const
{
    if (pointer.kind != constant_value::Kind::pointer || !pointer.count ||
        (pointer.first & element_place) ||
        pointer.first >= state.objects.size())
        return false;
    entity_index named = state.objects[pointer.first].entity;
    return named && entity_table[named].gnu_flags.has(GnuFlag::weak);
}

/* whether the declaration at node was analysed and is well-formed (one
   whose analysis has not ended, or not found: false) */
bool semantic_analysis::declaration_well_formed(SyntaxRef node) const
{
    for (size_t i = declarations.size(); node && i-- > 0;)
        if (declarations[i].node == node)
            return declarations[i].result == analysis_result::well_formed;
    return false;
}

/* [ext:clang_builtin_functions] the variable the pointer p points into,
   as clang's alignment and object size builtins see it: the byte offset
   in it and the size of the elements p steps over (the variable's own
   size for a pointer to it).  0 for any other object (a temporary, a
   literal, an array that is a member) */
entity_index
semantic_analysis::pointed_variable(const constant_evaluation &state,
                                    const constant_value &p, uint64_t &offset,
                                    uint64_t &step) const
{
    if (p.kind != constant_value::Kind::pointer || !p.count || p.literal)
        return {};
    uint32_t root = p.first;
    bool element = p.extent && p.base != single_object_base;
    if (element && p.base >= opaque_array_base && p.base < unknown_bound_base) {
        root = p.base - opaque_array_base;
    } else if (element) {
        root = UINT32_MAX;
        for (uint32_t i = 0; i < state.objects.size(); i++) {
            const constant_value &a = state.objects[i].value;
            if (a.kind == constant_value::Kind::array && a.first == p.base)
                root = i;
        }
    }
    if (root >= state.objects.size())
        return {};
    entity_index e = state.objects[root].entity;
    if (!e || entity_table[e].kind != entity::Kind::variable)
        return {};
    qualified_type stepped = entity_table[e].type;
    if (element) {
        if (type_table[stepped.unqualified()].kind != type::Kind::array)
            return {};
        stepped = type_table[stepped.unqualified()].operand;
    }
    step = size_of_type(stepped);
    offset = p.offset * step;
    if (!step)
        return {};
    return e;
}

/*
 * [expr.add]/4, /5, [expr.rel]/4 and [expr.eq]/3 on pointers into one
 * array (or null): P + J, J + P, P - J, P - Q and the comparisons.  Pointers
 * to different objects compare unequal only where neither can be one past
 * the end of the other's array, and the relational operators of unrelated
 * pointers are unspecified: unknown.
 */
constness semantic_analysis::evaluate_pointer_binary(constant_evaluation &state,
                                                     uint32_t node,
                                                     constant_value &v)
{
    const semantic_node x = semantics[node];
    auto op = static_cast<preprocessing_op_or_punc>(x.op);
    bool left_pointer = type_table[semantics[x.a].type.unqualified()].kind ==
                        type::Kind::pointer;
    bool right_pointer = type_table[semantics[x.b].type.unqualified()].kind ==
                         type::Kind::pointer;
    constant_value p, q;
    constness c = evaluate_node(state, x.a, p);
    if (c != constness::constant)
        return c;
    c = evaluate_node(state, x.b, q);
    if (c != constness::constant)
        return c;
    fundamental_type result = evaluated_type(x.type);
    if (op == preprocessing_op_or_punc::PLUS ||
        op == preprocessing_op_or_punc::MINUS) {
        if (left_pointer && right_pointer) {
            if (op != preprocessing_op_or_punc::MINUS ||
                p.kind != constant_value::Kind::pointer ||
                q.kind != constant_value::Kind::pointer ||
                result == fundamental_type::none)
                return CONST_UNKNOWN;
            if (!p.count && !q.count) {
                v = value_of(result, 0);
                return constness::constant;
            }
            /* [lex.string]/9: two evaluations of a literal may be two
               objects: the difference of their addresses is unspecified */
            if (p.count && q.count && p.literal && q.literal &&
                p.stamp != q.stamp) {
                /* (a function that does it is not "never constant": the
                   objects depend on the evaluation, [impl.clang] as clang's
                   check) */
                if (state.potential)
                    return CONST_UNKNOWN;
                return CONST_NOT_CONSTANT;
            }
            /* [expr.add]/5.3: elements of two arrays the evaluation holds
               (rows of one multidimensional array, &a[2][0] - &a[1][0]):
               undefined, not constant ("subtracted pointers are not
               elements of the same array") */
            if (p.count && q.count && p.extent && q.extent &&
                p.base != q.base && p.base < opaque_array_base &&
                q.base < opaque_array_base && !state.potential)
                return CONST_NOT_CONSTANT_RULE;
            /* [expr.add]/5.2: both point to elements of the same array */
            if (!p.count || !q.count || !p.extent || p.extent != q.extent ||
                p.base != q.base ||
                (p.base == single_object_base && p.first != q.first))
                return CONST_UNKNOWN;
            __int128 d = static_cast<__int128>(p.offset) -
                         static_cast<__int128>(q.offset);
            v = constant_value();
            v.kind = constant_value::Kind::integer;
            v.integer = static_cast<unsigned __int128>(d);
            return constness::constant;
        }
        const constant_value *pointer_operand = &q, *integer_operand = &p;
        if (left_pointer) {
            pointer_operand = &p;
            integer_operand = &q;
        }
        const constant_value &pointer = *pointer_operand;
        const constant_value &integer = *integer_operand;
        if (integer.kind != constant_value::Kind::integer ||
            (!left_pointer && op == preprocessing_op_or_punc::MINUS))
            return CONST_UNKNOWN;
        uint32_t integer_node = x.a;
        if (left_pointer)
            integer_node = x.b;
        __int128 n;
        if (!pointer_offset_count(semantics[integer_node].type, integer, n))
            return CONST_NOT_CONSTANT;
        if (op == preprocessing_op_or_punc::MINUS)
            n = -n;
        return offset_pointer(pointer, n, v);
    }
    bool equality = op == preprocessing_op_or_punc::EQUAL_EQUAL ||
                    op == preprocessing_op_or_punc::EXCLAMATION_EQUAL;
    bool relational = op == preprocessing_op_or_punc::LESS ||
                      op == preprocessing_op_or_punc::GREATER ||
                      op == preprocessing_op_or_punc::LESS_EQUAL ||
                      op == preprocessing_op_or_punc::GREATER_EQUAL;
    if ((!equality && !relational) || !left_pointer || !right_pointer ||
        p.kind != constant_value::Kind::pointer ||
        q.kind != constant_value::Kind::pointer ||
        result == fundamental_type::none)
        return CONST_UNKNOWN;
    int order = 0;
    /* [expr.eq]/3.1: whether two distinct string literals share an object
       is unspecified */
    if (p.count && q.count && (p.literal || q.literal) &&
        !(p.literal && q.literal && p.stamp == q.stamp && p.base == q.base)) {
        if (state.potential)
            return CONST_UNKNOWN;
        /* [impl.clang] a literal's address and an object's (inside it, not
           past its end) are not equal */
        if (equality && p.literal != q.literal) {
            const constant_value *object = &p;
            if (p.literal)
                object = &q;
            if (object->extent && object->offset >= object->extent)
                return CONST_UNKNOWN;
            v = value_of(result,
                         op == preprocessing_op_or_punc::EXCLAMATION_EQUAL);
            return constness::constant;
        }
        /* [lex.string]/9: two literals whose characters differ somewhere
           in what both still have cannot overlap, so their addresses
           differ ([expr.eq]/3.1: the others are unspecified) */
        if (equality && p.literal && q.literal && p.extent && q.extent &&
            p.offset <= p.extent && q.offset <= q.extent &&
            tokens.files.behavior.has(language_feature::rvalue_references)) {
            /* (equal addresses lay the second literal over the first at
               the difference of the offsets: the bytes both have there
               must be equal) */
            const constant_value *a = &p, *b = &q;
            if (q.offset > p.offset) {
                a = &q;
                b = &p;
            }
            uint64_t shift = a->offset - b->offset;
            uint64_t common = b->extent;
            if (shift > a->extent)
                common = 0;
            else if (a->extent - shift < common)
                common = a->extent - shift;
            for (uint64_t i = 0; i < common; i++) {
                if (a->base + shift + i >= state.elements.size() ||
                    b->base + i >= state.elements.size())
                    return CONST_NOT_CONSTANT;
                if (state.elements[a->base + shift + i].integer !=
                    state.elements[b->base + i].integer) {
                    v = value_of(
                        result,
                        op == preprocessing_op_or_punc::EXCLAMATION_EQUAL);
                    return constness::constant;
                }
            }
            /* (equal bytes where both have them: the literals may
               overlap, clang: "comparison of addresses of potentially
               overlapping literals has unspecified value") */
            return CONST_NOT_CONSTANT_NOTE(rule_note::overlapping_literals);
        }
        return CONST_NOT_CONSTANT;
    }
    /* a designated member of a static object (designate_static_part) has
       no address of its own here: its place among the object's others (an
       element of an opaque array of it: the array's, unless one past it,
       which may be the next object's address) */
    auto part_place = [](const constant_value &pointer) {
        if (pointer.extent && pointer.base >= opaque_array_base &&
            pointer.base < unknown_bound_base)
            return pointer.base - opaque_array_base;
        return pointer.first;
    };
    bool parts = false;
    uint32_t pa = part_place(p), qa = part_place(q);
    /* [impl.clang] the address of a weak declaration, which may be null,
       compared with another address: "comparison against address of weak
       declaration ... can only be performed at runtime" */
    if ((weak_address(state, p) || weak_address(state, q)) &&
        (pa != qa || !p.count || !q.count))
        return CONST_NOT_CONSTANT;
    /* [expr.eq]/3 (P2280R4): the object a reference of unknown origin
       designates may be any object: compared with another address, the
       result is unspecified */
    auto unknown_referent = [&](uint32_t place) {
        return !(place & element_place) && place < state.objects.size() &&
               state.objects[place].unknown_referent;
    };
    if (p.count && q.count && pa != qa &&
        (unknown_referent(pa) || unknown_referent(qa)))
        return CONST_NOT_CONSTANT_NOTE(rule_note::compare_unrelated_pointers);
    if (p.count && q.count && pa != qa) {
        std::array<uint32_t, 2> places = {pa, qa};
        for (uint32_t place : places)
            if (!(place & element_place) && place < state.objects.size() &&
                state.objects[place].static_part)
                parts = true;
    }
    if (parts) {
        if ((pa & element_place) || (qa & element_place) ||
            (p.extent &&
             (p.base == single_object_base || p.offset >= p.extent) &&
             p.offset) ||
            (q.extent &&
             (q.base == single_object_base || q.offset >= q.extent) &&
             q.offset))
            return CONST_UNKNOWN;
        constness placed = static_part_order(state, pa, qa, relational, order);
        if (placed != constness::constant)
            return placed;
    } else if (!p.count || !q.count) {
        /* [expr.eq]/3: null pointers compare equal; a pointer to an object
           is not null */
        if (relational) {
            /* [expr.rel]/4: a pointer and a null pointer: "neither pointer
               is required to compare greater than the other", whose
               result is unspecified ([expr.const]/5.24 of n4861) */
            if (p.count != q.count && !state.potential)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::compare_unrelated_pointers);
            /* [expr.rel]/4: two null pointers compare equal */
            if (!p.count && !q.count) {
                bool truth = op == preprocessing_op_or_punc::LESS_EQUAL ||
                             op == preprocessing_op_or_punc::GREATER_EQUAL;
                v = value_of(result, truth);
                return constness::constant;
            }
            return CONST_UNKNOWN;
        }
        order = 0;
        if (p.count != q.count)
            order = 1;
    } else if ((!p.extent || p.base == single_object_base) &&
               (!q.extent || q.base == single_object_base) &&
               p.first == q.first) {
        /* the same place; of the same object unless one of them is gone */
        if (p.stamp != q.stamp)
            return CONST_UNKNOWN;
        /* the same object, as a one-element array: [expr.add]/4.2 */
        uint64_t i = 0, j = 0;
        if (p.extent)
            i = p.offset;
        if (q.extent)
            j = q.offset;
        if (i < j)
            order = -1;
        else if (i > j)
            order = 1;
    } else if (p.extent && p.extent == q.extent && p.base == q.base &&
               p.base != single_object_base) {
        if (p.offset < q.offset)
            order = -1;
        else if (p.offset > q.offset)
            order = 1;
    } else if (!p.extent && !q.extent && equality) {
        /* [expr.eq]/3.3: a subobject of an object of the evaluation (a
           base class subobject, a member) is at the object's address
           plus its offset, which another subobject or the object itself
           may share */
        if (p.first != q.first) {
            order = 1;
            if ((p.first & element_place) || (q.first & element_place)) {
                std::array<uint32_t, 2> roots = {};
                std::array<uint64_t, 2> offsets = {};
                if (!place_in_object(state, p.first, roots[0], offsets[0]) ||
                    !place_in_object(state, q.first, roots[1], offsets[1]))
                    return CONST_UNKNOWN;
                if (roots[0] == roots[1] && offsets[0] == offsets[1])
                    order = 0;
            }
        }
    } else if (relational && !p.extent && !q.extent &&
               !(p.first & element_place) && !(q.first & element_place) &&
               p.first != q.first && !state.potential) {
        /* [expr.rel]/4: pointers to different complete objects that are
           not members of one array or class: the result is unspecified,
           which [expr.const]/5.24 (n4861) makes not a constant */
        return CONST_NOT_CONSTANT_NOTE(rule_note::compare_unrelated_pointers);
    } else if (equality && !state.potential &&
               ((p.extent && p.offset == p.extent) ||
                (q.extent && q.offset == q.extent)) &&
               complete_object_of(state, p) && complete_object_of(state, q) &&
               complete_object_of(state, p) != complete_object_of(state, q)) {
        /* [expr.eq]/3.1: a pointer past the end of one complete object and
           one to another: the result is unspecified, not a constant
           ([expr.const]/5.24, n4861) */
        return CONST_NOT_CONSTANT_NOTE(rule_note::compare_past_the_end);
    } else {
        return CONST_UNKNOWN;
    }
    bool truth = false;
    switch (op) {
    case preprocessing_op_or_punc::EQUAL_EQUAL:
        truth = order == 0;
        break;
    case preprocessing_op_or_punc::EXCLAMATION_EQUAL:
        truth = order != 0;
        break;
    case preprocessing_op_or_punc::LESS:
        truth = order < 0;
        break;
    case preprocessing_op_or_punc::GREATER:
        truth = order > 0;
        break;
    case preprocessing_op_or_punc::LESS_EQUAL:
        truth = order <= 0;
        break;
    default:
        truth = order >= 0;
        break;
    }
    v = value_of(result, truth);
    return constness::constant;
}

bool semantic_analysis::not_constant_by_variable_read() const
{
    return evaluation_trace.rule_note == rule_note::read_non_const_variable ||
           evaluation_trace.rule_note ==
               rule_note::read_non_constexpr_variable ||
           evaluation_trace.rule_note == rule_note::weak_variable_initializer;
}

constness semantic_analysis::static_part_order(const constant_evaluation &state,
                                               uint32_t a, uint32_t b,
                                               bool relational, int &order)
{
    /* each place's chain of objects up to the whole it is part of */
    std::array<owned_array<uint32_t>, 2> chains;
    std::array<uint32_t, 2> places = {a, b};
    for (size_t i = 0; i < 2; i++) {
        uint32_t place = places[i];
        for (;;) {
            if (place >= state.objects.size() || chains[i].size() > 64)
                return CONST_UNKNOWN;
            chains[i].append(place);
            if (!state.objects[place].static_part)
                break;
            place = state.objects[place].part_of;
        }
    }
    size_t i = chains[0].size(), j = chains[1].size();
    if (chains[0][i - 1] != chains[1][j - 1])
        return CONST_UNKNOWN;
    while (i > 1 && j > 1 && chains[0][i - 2] == chains[1][j - 2]) {
        i--;
        j--;
    }
    /* [expr.eq]/3.3: two pointers to subobjects of one object compare
       equal when they represent the same address: [impl.clang] the
       offsets of the subobjects in the object they share, as its layout
       has them (an array element's or a virtual base's: not known) */
    if (!relational) {
        std::array<uint64_t, 2> offsets = {};
        std::array<size_t, 2> depths = {i, j};
        for (size_t c = 0; c < 2; c++)
            for (size_t k = 0; k + 1 < depths[c]; k++) {
                uint32_t key = state.objects[chains[c][k]].part_key.index();
                if (key >= opaque_element_key)
                    return CONST_UNKNOWN;
                const entity &m = entity_table[entity_index(key)];
                if (m.bit_field || m.virtual_base)
                    return CONST_UNKNOWN;
                offsets[c] += m.details().offset;
            }
        order = 0;
        if (offsets[0] != offsets[1])
            order = 1;
        return constness::constant;
    }
    /* (one a part of the other: the same address or not, as the layout
       says) */
    if (i == 1 || j == 1)
        return CONST_UNKNOWN;
    uint32_t ka = state.objects[chains[0][i - 2]].part_key.index();
    uint32_t kb = state.objects[chains[1][j - 2]].part_key.index();
    /* elements of one array: in the order of their subscripts */
    if (ka >= opaque_element_key && kb >= opaque_element_key) {
        order = 1;
        if (ka < kb)
            order = -1;
        return constness::constant;
    }
    if (ka >= opaque_element_key || kb >= opaque_element_key)
        return CONST_UNKNOWN;
    const entity &ma = entity_table[entity_index(ka)];
    const entity &mb = entity_table[entity_index(kb)];
    /* [expr.rel]/4.2: "If two pointers point to different non-static data
       members of the same object, or to subobjects of such members,
       recursively, the pointer to the later declared member is required to
       compare greater provided neither member is a subobject of zero
       size"; members of a union are at one address */
    if (!ma.base_subobject && !mb.base_subobject && ma.nonstatic_member &&
        mb.nonstatic_member && ma.enclosing == mb.enclosing && !ma.bit_field &&
        !mb.bit_field && is_class_entity(ma.enclosing) &&
        !entity_table[ma.enclosing].union_) {
        for (entity_index m : members_of(ma.enclosing)) {
            if (m == entity_index(ka)) {
                order = -1;
                return constness::constant;
            }
            if (m == entity_index(kb)) {
                order = 1;
                return constness::constant;
            }
        }
        return CONST_UNKNOWN;
    }
    /* [expr.rel]/4.3: a base class subobject and another subobject: the
       result is unspecified, no constant ([expr.const]/5.24 of n4861) */
    if (relational && !state.potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::compare_unrelated_pointers);
    return CONST_UNKNOWN;
}

/* count lanes made of the values */
constant_value
semantic_analysis::vector_value(constant_evaluation &state,
                                const owned_array<constant_value> &values)
{
    constant_value v;
    v.kind = constant_value::Kind::array;
    v.first = static_cast<uint32_t>(state.elements.size());
    v.count = static_cast<uint32_t>(values.size());
    for (const constant_value &lane : values) {
        state.elements.append(lane);
        state.element_read_only.append(false);
    }
    return v;
}

/* [ext:clang_ext_vector_type] a scalar in every lane (splat_call_value
   asks for the one value alone) */
constness semantic_analysis::evaluate_vector_splat(constant_evaluation &state,
                                                   const semantic_node &x,
                                                   constant_value &v)
{
    constness c = evaluate_node(state, x.a, v);
    if (c != constness::constant)
        return c;
    if (!is_value(v))
        return CONST_UNKNOWN;
    if (state.splats) {
        v.splat = true;
        return c;
    }
    const struct type &to = type_table[x.type.unqualified()];
    if (!is_vector_kind(to.kind) || to.bound > constant_full_expression_limit)
        return CONST_UNKNOWN;
    owned_array<constant_value> values;
    for (uint32_t i = 0; i < to.bound; i++)
        values.append(v);
    v = vector_value(state, values);
    return c;
}

/* [ext:gnu_vector_size] a vector's bits as another vector type: followed
   when the lanes are of one type */
constness semantic_analysis::evaluate_vector_cast(constant_evaluation &state,
                                                  const semantic_node &x,
                                                  constant_value &v)
{
    const struct type &to = type_table[x.type.unqualified()];
    const struct type &from = type_table[semantics[x.a].type.unqualified()];
    if (!is_vector_kind(to.kind) || !is_vector_kind(from.kind) ||
        to.bound != from.bound ||
        evaluated_type(to.operand) != evaluated_type(from.operand))
        return CONST_UNKNOWN;
    return evaluate_node(state, x.a, v);
}

/* [ext:gnu_vector_size] - and ~ of an integer vector, lane by lane */
constness semantic_analysis::evaluate_vector_unary(constant_evaluation &state,
                                                   const semantic_node &x,
                                                   constant_value &v)
{
    auto op = static_cast<preprocessing_op_or_punc>(x.op);
    const struct type &result = type_table[x.type.unqualified()];
    fundamental_type t = evaluated_type(result.operand);
    /* (a lane of bool is one bit, which ~ negates: not followed) */
    if (!fundamental_type_is_integral(t) || wide_integer(t) ||
        t == fundamental_type::bool_ ||
        (op != preprocessing_op_or_punc::MINUS &&
         op != preprocessing_op_or_punc::TILDE))
        return CONST_UNKNOWN;
    constant_value operand;
    constness c = evaluate_node(state, x.a, operand);
    if (c != constness::constant)
        return c;
    if (operand.kind != constant_value::Kind::array ||
        operand.count != result.bound)
        return CONST_UNKNOWN;
    owned_array<constant_value> values;
    for (uint32_t i = 0; i < operand.count; i++) {
        constant_value lane = state.elements[operand.first + i];
        if (lane.kind != constant_value::Kind::integer)
            return CONST_UNKNOWN;
        unsigned __int128 bits = ~lane.integer;
        if (op == preprocessing_op_or_punc::MINUS)
            bits++;
        values.append(value_of(t, static_cast<uint64_t>(bits)));
    }
    v = vector_value(state, values);
    return constness::constant;
}

/* [expr.ass] to a vector: = copies the lanes, op= is the operator lane
   by lane */
constness semantic_analysis::evaluate_vector_assignment(
    constant_evaluation &state, const semantic_node &x, qualified_type assigned,
    uint32_t target, const constant_value &y)
{
    if (!(target & element_place) && state.objects[target].opaque)
        return CONST_UNKNOWN;
    const struct type &to = type_table[assigned.unqualified()];
    auto count = static_cast<uint32_t>(to.bound);
    auto o = static_cast<preprocessing_op_or_punc>(x.op);
    constant_value result = y;
    if (o != preprocessing_op_or_punc::EQUAL) {
        preprocessing_op_or_punc binary = compound_assignment_operator(o);
        qualified_type right = semantics[x.b].type;
        const struct type &from = type_table[right.unqualified()];
        constant_value whole[2] = {place_value(state, target), y};
        bool vector[2] = {true, is_vector_kind(from.kind)};
        if (vector[1])
            right = from.operand;
        fundamental_type lane[2] = {evaluated_type(to.operand),
                                    evaluated_type(right)};
        if (binary == preprocessing_op_or_punc::count ||
            lane[0] == fundamental_type::none || lane[1] != lane[0] ||
            whole[0].kind != constant_value::Kind::array ||
            whole[0].count != count ||
            (vector[1] &&
             (y.kind != constant_value::Kind::array || y.count != count)))
            return CONST_UNKNOWN;
        constness c = evaluate_vector_lanes(state, binary, whole, vector, lane,
                                            count, lane[0], result);
        if (c != constness::constant)
            return c;
    }
    if (result.kind != constant_value::Kind::array || result.count != count ||
        place_value(state, target).kind != constant_value::Kind::array)
        return CONST_UNKNOWN;
    assign_value(state, target, result);
    return constness::constant;
}

/* [ext:gnu_vector_size] a binary operator lane by lane, a scalar operand
   in every lane; a comparison's lane is -1 or 0 */
constness semantic_analysis::evaluate_vector_binary(constant_evaluation &state,
                                                    const semantic_node &x,
                                                    constant_value &v)
{
    const struct type &result = type_table[x.type.unqualified()];
    /* (a logical operator's nodes are marked not constant: clang's
       evaluator gives its lanes 1, not -1) */
    if (!is_vector_kind(result.kind) || x.evaluation != constness::unknown ||
        result.bound > constant_full_expression_limit)
        return CONST_UNKNOWN;
    auto count = static_cast<uint32_t>(result.bound);
    std::array<uint32_t, 2> operand = {x.a, x.b};
    constant_value whole[2];
    fundamental_type lane[2];
    bool vector[2];
    for (int k = 0; k < 2; k++) {
        qualified_type t = semantics[operand[static_cast<size_t>(k)]].type;
        const struct type &record = type_table[t.unqualified()];
        vector[static_cast<size_t>(k)] = is_vector_kind(record.kind);
        if (vector[static_cast<size_t>(k)])
            t = record.operand;
        lane[static_cast<size_t>(k)] = evaluated_type(t);
        if (lane[static_cast<size_t>(k)] == fundamental_type::none)
            return CONST_UNKNOWN;
        constness c = evaluate_node(state, operand[static_cast<size_t>(k)],
                                    whole[static_cast<size_t>(k)]);
        if (c != constness::constant)
            return c;
        if (vector[static_cast<size_t>(k)] &&
            (whole[static_cast<size_t>(k)].kind !=
                 constant_value::Kind::array ||
             whole[static_cast<size_t>(k)].count != count))
            return CONST_UNKNOWN;
    }
    return evaluate_vector_lanes(
        state, static_cast<preprocessing_op_or_punc>(x.op), whole, vector, lane,
        count, evaluated_type(result.operand), v);
}

/* [expr.pre] and [ext:gnu_vector_size]: the operator lane by lane on two
   operands, each a vector or a scalar */
constness semantic_analysis::evaluate_vector_lanes(
    constant_evaluation &state, preprocessing_op_or_punc op,
    const constant_value (&whole)[2], const bool (&vector)[2],
    const fundamental_type (&lane)[2], uint32_t count, fundamental_type out,
    constant_value &v)
{
    bool compare = op == preprocessing_op_or_punc::LESS ||
                   op == preprocessing_op_or_punc::GREATER ||
                   op == preprocessing_op_or_punc::LESS_EQUAL ||
                   op == preprocessing_op_or_punc::GREATER_EQUAL ||
                   op == preprocessing_op_or_punc::EQUAL_EQUAL ||
                   op == preprocessing_op_or_punc::EXCLAMATION_EQUAL;
    if (out == fundamental_type::none)
        return CONST_UNKNOWN;
    /* (the operation in the lanes' own type: no promotion, so a result
       that needs one is left to the checks of the lane's type) */
    fundamental_type computed = out;
    if (compare)
        computed = fundamental_type::bool_;
    owned_array<constant_value> values;
    for (uint32_t i = 0; i < count; i++) {
        constant_value p = whole[0], q = whole[1], r;
        if (vector[0])
            p = state.elements[whole[0].first + i];
        if (vector[1])
            q = state.elements[whole[1].first + i];
        constness c = evaluate_binary(static_cast<uint8_t>(op), lane[0],
                                      lane[1], computed, p, q, r);
        /* (a lane wraps where the scalar operation would not be
           constant: not followed) */
        if (c != constness::constant)
            return CONST_UNKNOWN;
        if (compare) {
            unsigned __int128 all = 0;
            if (r.integer)
                all = ~static_cast<unsigned __int128>(0);
            r = value_of(out, static_cast<uint64_t>(all));
        }
        values.append(r);
    }
    v = vector_value(state, values);
    return constness::constant;
}

constness semantic_analysis::evaluate_node(constant_evaluation &state,
                                           uint32_t node, constant_value &v)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const semantic_node x = semantics[node];
    constness c;
    if (x.kind == semantic_node::Kind::bind_reference)
        return evaluate_binding(state, node, v);
    if (x.evaluation == constness::constant &&
        x.category == value_category::prvalue) {
        /* [basic.fundamental]: an integer or a double analysis folded;
           an object of class type (`E{}`) is made by the cases below */
        fundamental_type f = evaluated_type(x.type);
        if (f != fundamental_type::none) {
            v = value_of(f, x.value);
            return constness::constant;
        }
        /* [basic.fundamental]/15: "A value of type std::nullptr_t is a
           null pointer constant": nullptr, or a nullptr_t parameter's
           argument, is the null pointer value */
        if (fundamental_of(x.type) == fundamental_type::std_nullptr_t) {
            v = constant_value();
            v.kind = constant_value::Kind::pointer;
            return constness::constant;
        }
        /* (a null pointer or void conversion is made by the conversion below;
           an array a mem-initializer's `a{}` or `a()` initializes, by the
           initialization's cases) */
        type::Kind k = type_table[x.type.unqualified()].kind;
        if (k != type::Kind::class_type && k != type::Kind::pointer &&
            k != type::Kind::complex && k != type::Kind::array &&
            k != type::Kind::pointer_to_member && !is_vector_kind(k) &&
            fundamental_of(x.type) != fundamental_type::void_) {
            /* [basic.fundamental]/10: nullptr, the null pointer value */
            if (fundamental_of(x.type) == fundamental_type::std_nullptr_t) {
                v = constant_value();
                v.kind = constant_value::Kind::pointer;
                return constness::constant;
            }
            return CONST_UNKNOWN;
        }
    }
    if (x.category != value_category::prvalue &&
        x.kind != semantic_node::Kind::increment) {
        /* a glvalue whose value is discarded: its evaluation */
        uint32_t object = 0;
        c = evaluate_object(state, node, object);
        v = constant_value();
        v.kind = constant_value::Kind::lvalue;
        return c;
    }
    /* [ext:gnu_vector_size] a lane read as a value */
    if (x.kind == semantic_node::Kind::subscript &&
        is_vector_kind(type_table[semantics[x.a].type.unqualified()].kind)) {
        uint32_t object = 0;
        c = evaluate_object(state, node, object);
        if (c == constness::constant)
            v = place_value(state, object);
        return c;
    }
    switch (x.kind) {
    case semantic_node::Kind::call:
        return evaluate_call(state, node, v);
    /* [expr.unary.op]/3.1: &C::m designates the member m */
    case semantic_node::Kind::member_pointer:
        v = constant_value();
        v.kind = constant_value::Kind::member_pointer;
        v.designator = x.entity_a();
        return constness::constant;
    case semantic_node::Kind::conversion: {
        auto k = static_cast<conversion_kind>(x.op);
        /* [ext:clang_ext_vector_type] the scalar in every lane */
        if (k == conversion_kind::vector_splat && state.splats) {
            c = evaluate_node(state, x.a, v);
            if (c == constness::constant && !is_value(v))
                return CONST_UNKNOWN;
            v.splat = true;
            return c;
        }
        if (k == conversion_kind::vector_splat)
            return evaluate_vector_splat(state, x, v);
        if (k == conversion_kind::vector_cast)
            return evaluate_vector_cast(state, x, v);
        /* (the pointer of a std::initializer_list's backing array: its
           conversion is marked as a read, which an array has none) */
        if (k == conversion_kind::lvalue_to_rvalue &&
            semantics[x.a].kind == semantic_node::Kind::compound_literal) {
            if (!is_vector_kind(type_table[x.type.unqualified()].kind))
                return evaluate_array_pointer(state, x.a, v);
            uint32_t object = 0;
            c = evaluate_object(state, x.a, object);
            if (c == constness::constant)
                v = place_value(state, object);
            return c;
        }
        if (k == conversion_kind::lvalue_to_rvalue &&
            is_vector_kind(type_table[x.type.unqualified()].kind) &&
            !semantics[x.a].type.cv().has(cv_volatile)) {
            uint32_t object = 0;
            c = evaluate_object(state, x.a, object);
            if (c != constness::constant)
                return c;
            if (!(object & element_place) && state.objects[object].opaque)
                return CONST_UNKNOWN;
            const constant_value held = place_value(state, object);
            if (held.kind != constant_value::Kind::array)
                return CONST_UNKNOWN;
            /* the value's own lanes: the object may be assigned after */
            v = copy_value(state, held, false);
            return constness::constant;
        }
        if (k == conversion_kind::lvalue_to_rvalue)
            return evaluate_read(state, x.a, v);
        if (k == conversion_kind::to_void) {
            c = evaluate_discarded(state, x.a);
            v = constant_value();
            return c;
        }
        if (k == conversion_kind::array_to_pointer) {
            /* [impl.clang] the array of a variable length array type, or
               a member without a known bound (a flexible array member),
               has no elements the evaluator knows: "array-to-pointer decay
               of array member without known bound is not supported",
               "indexing of array without known bound" */
            const struct type &array =
                type_table[semantics[x.a].type.unqualified()];
            if (array.kind == type::Kind::array &&
                (array.variable_bound ||
                 (!array.bound_known &&
                  semantics[x.a].kind == semantic_node::Kind::member)))
                return CONST_NOT_CONSTANT_RULE;
            return evaluate_array_pointer(state, x.a, v);
        }
        /* [conv.mem]/1: the null member pointer value; [conv.qual]: the
           same member.  A conversion between a base's and a derived
           class's ([conv.mem]/2) is not followed */
        if (k == conversion_kind::null_member_pointer) {
            v = constant_value();
            v.kind = constant_value::Kind::member_pointer;
            return constness::constant;
        }
        /* [conv.mem]/2, [expr.static.cast]/12: a pointer to a member of a
           base as one of the derived class (or back) points to the same
           member; a null one stays null (member_class_place finds the
           member's subobject when it is applied) */
        if (k == conversion_kind::member_pointer_to_derived ||
            k == conversion_kind::member_pointer_to_base) {
            c = evaluate_node(state, x.a, v);
            if (c != constness::constant)
                return c;
            if (v.kind != constant_value::Kind::member_pointer)
                return CONST_UNKNOWN;
            if (!v.designator)
                return constness::constant;
            return converted_member_class(
                type_table[x.type.unqualified()].entity,
                entity_table[v.designator].enclosing);
        }
        if (k == conversion_kind::member_pointer_qualification) {
            c = evaluate_node(state, x.a, v);
            if (c == constness::constant &&
                v.kind != constant_value::Kind::member_pointer)
                return CONST_UNKNOWN;
            return c;
        }
        /* [conv.bool]/1 of a pointer to member */
        if (k == conversion_kind::boolean &&
            type_table[semantics[x.a].type.unqualified()].kind ==
                type::Kind::pointer_to_member) {
            c = evaluate_node(state, x.a, v);
            if (c != constness::constant)
                return c;
            if (v.kind != constant_value::Kind::member_pointer ||
                fundamental_of(x.type) != fundamental_type::bool_)
                return CONST_UNKNOWN;
            v = value_of(fundamental_type::bool_, v.designator != 0);
            return constness::constant;
        }
        /* [conv.func]/1: a function lvalue becomes a pointer to the
           function, the address of its object ([expr.unary.op]/3) */
        if (k == conversion_kind::function_to_pointer) {
            uint32_t function = 0;
            c = evaluate_object(state, x.a, function);
            if (c != constness::constant)
                return c;
            v = constant_value();
            v.kind = constant_value::Kind::pointer;
            v.first = function;
            v.count = 1;
            if (!(function & element_place))
                v.stamp = state.objects[function].serial;
            return constness::constant;
        }
        /* [conv.ptr]/1: "A null pointer constant of integral type can be
           converted to a pointer type" */
        if (k == conversion_kind::null_pointer) {
            /* ([conv.ptr]/1: a null pointer constant is also "a prvalue of
               type std::nullptr_t", which need not be folded: a
               parameter's read, a call; its evaluation must be constant) */
            if (fundamental_of(semantics[x.a].type) ==
                fundamental_type::std_nullptr_t) {
                c = evaluate_node(state, x.a, v);
                if (c != constness::constant)
                    return c;
                v = constant_value();
                v.kind = constant_value::Kind::pointer;
                return constness::constant;
            }
            /* (a null pointer constant has no side effects, and it is a
               constant: analysis folded it) */
            if (semantics[x.a].evaluation != constness::constant ||
                semantics[x.a].category != value_category::prvalue)
                return CONST_UNKNOWN;
            v = constant_value();
            v.kind = constant_value::Kind::pointer;
            return constness::constant;
        }
        /* [expr.const]/5.15 (before C++26): "a conversion from type
           cv void* to a pointer-to-object type" is not a constant
           expression", except the result of an allocation function called
           by std::allocator<T>::allocate */
        if (k == conversion_kind::pointer_cast &&
            !tokens.files.behavior.has(
                language_feature::constant_cast_from_void_pointer)) {
            const struct type from =
                type_table[semantics[x.a].type.unqualified()];
            const struct type to = type_table[x.type.unqualified()];
            if (from.kind == type::Kind::pointer &&
                to.kind == type::Kind::pointer &&
                fundamental_of(from.operand) == fundamental_type::void_ &&
                type_table[to.operand.unqualified()].kind !=
                    type::Kind::function &&
                fundamental_of(to.operand) != fundamental_type::void_) {
                /* (the operand is evaluated first: an allocation function's
                   result, which the evaluator has no rules for, is the
                   exception) */
                c = evaluate_node(state, x.a, v);
                if (c != constness::constant)
                    return c;
                return cast_allocation(state, to.operand, v);
            }
        }
        /* [conv.qual]: the same address, the pointed-to type differing
           in cv-qualification only, at any level ([conv.qual]/1: similar
           types) */
        if (k == conversion_kind::pointer ||
            k == conversion_kind::qualification_cast) {
            const struct type from =
                type_table[semantics[x.a].type.unqualified()];
            const struct type to = type_table[x.type.unqualified()];
            /* ([conv.ptr]/2: to cv void *, the same address, which nothing
               here reads through; [conv.fctptr]/1: dropping noexcept from a
               function pointer preserves the pointer value) */
            bool fn_ptr = type_table[from.operand.unqualified()].kind ==
                              type::Kind::function &&
                          type_table[to.operand.unqualified()].kind ==
                              type::Kind::function;
            if (from.kind != type::Kind::pointer ||
                to.kind != type::Kind::pointer ||
                (!fn_ptr && !similar(from.operand, to.operand) &&
                 fundamental_of(to.operand) != fundamental_type::void_))
                return CONST_UNKNOWN;
            c = evaluate_node(state, x.a, v);
            if (c == constness::constant &&
                v.kind != constant_value::Kind::pointer)
                return CONST_UNKNOWN;
            return c;
        }
        /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
           pointer, or pointer-to-member type can be converted to a prvalue
           of type bool": a pointer is false when null */
        if (k == conversion_kind::boolean &&
            type_table[semantics[x.a].type.unqualified()].kind ==
                type::Kind::pointer) {
            c = evaluate_node(state, x.a, v);
            if (c != constness::constant)
                return c;
            if (v.kind != constant_value::Kind::pointer ||
                fundamental_of(x.type) != fundamental_type::bool_)
                return CONST_UNKNOWN;
            bool truth = v.count != 0;
            if (weak_address(state, v))
                return CONST_NOT_CONSTANT;
            v = value_of(fundamental_type::bool_, truth);
            return constness::constant;
        }
        if (k == conversion_kind::bit_cast) {
            /* [bit.cast]/2: a class's or array's, or a 128-bit integer's,
               object representation byte by byte */
            const qualified_type sides[] = {x.type, semantics[x.a].type};
            bool bytewise = false;
            for (qualified_type side : sides) {
                const struct type &st = type_table[side.unqualified()];
                if (st.kind == type::Kind::class_type ||
                    st.kind == type::Kind::array || is_vector_kind(st.kind) ||
                    wide_integer(evaluated_type(side)) ||
                    evaluated_type(side) == fundamental_type::long_double ||
                    fundamental_of(side) == fundamental_type::float128)
                    bytewise = true;
            }
            if (bytewise) {
                uint64_t size = size_of_type(x.type);
                if (size != size_of_type(semantics[x.a].type) || !size ||
                    size > constant_full_expression_limit)
                    return CONST_UNKNOWN;
                constant_value from;
                if (type_table[semantics[x.a].type.unqualified()].kind ==
                        type::Kind::class_type ||
                    type_table[semantics[x.a].type.unqualified()].kind ==
                        type::Kind::array) {
                    uint32_t object = 0;
                    c = evaluate_object(state, x.a, object);
                    if (c != constness::constant)
                        return c;
                    from = place_value(state, object);
                } else {
                    c = evaluate_node(state, x.a, from);
                    if (c != constness::constant)
                        return c;
                }
                owned_array<uint8_t> bytes, set;
                bytes.resize(size);
                set.resize(size);
                for (uint64_t i = 0; i < size; i++) {
                    bytes[i] = 0;
                    set[i] = 0;
                }
                if (!bit_cast_store(state, semantics[x.a].type, from,
                                    bytes.data(), set.data()) ||
                    !bit_cast_load(state, x.type, bytes.data(), set.data(), v))
                    return CONST_UNKNOWN;
                /* (an indeterminate scalar result: whether its use is
                   permitted is not followed; a member of the result is
                   checked where it is read) */
                if (v.kind == constant_value::Kind::none)
                    return CONST_UNKNOWN;
                return constness::constant;
            }
            c = evaluate_node(state, x.a, v);
            if (c != constness::constant)
                return c;
            fundamental_type from = evaluated_type(semantics[x.a].type);
            fundamental_type to = evaluated_type(x.type);
            uint64_t value = 0;
            if (wide_integer(from) || wide_integer(to))
                return CONST_UNKNOWN;
            if (!bit_cast_kept(tokens.files.behavior, from, to,
                               kept_of(from, v), value))
                return CONST_UNKNOWN;
            v = value_of(to, value);
            return c;
        }
        if (k == conversion_kind::derived_to_base ||
            k == conversion_kind::base_to_derived) {
            constant_value p;
            c = evaluate_node(state, x.a, p);
            if (c != constness::constant)
                return c;
            return convert_base_pointer(state,
                                        k == conversion_kind::derived_to_base,
                                        x.entity_b(), p, v, x.type, x.at);
        }
        /* [ext:clang_vla] folded: a null pointer converted to an integer
           ([expr.reinterpret.cast]/4) is 0 */
        if (state.folding && k == conversion_kind::pointer_to_integral &&
            evaluated_type(x.type) != fundamental_type::none) {
            constant_value p;
            c = evaluate_node(state, x.a, p);
            if (c != constness::constant)
                return c;
            if (p.kind != constant_value::Kind::pointer)
                return CONST_UNKNOWN;
            v = value_of(evaluated_type(x.type), 0);
            /* (another address folds to itself: an integer only
               __builtin_constant_p asks of, clang's lvalue in an integer) */
            if (p.count)
                v = p;
            return constness::constant;
        }
        /* (and an integer converted to a pointer to the integer: a
           pointer with no object, which __builtin_constant_p takes for a
           constant, int_to_ptr(123)) */
        if (state.folding && k == conversion_kind::integral_to_pointer) {
            c = evaluate_node(state, x.a, v);
            if (c == constness::constant &&
                v.kind != constant_value::Kind::integer)
                return CONST_UNKNOWN;
            /* (0 is the null pointer, which compares as one) */
            if (c == constness::constant && !v.integer) {
                v = constant_value();
                v.kind = constant_value::Kind::pointer;
            }
            return c;
        }
        /* [expr.const]/5.15 (n4861 numbering): "a reinterpret_cast"; an
           integer converted to a pointer is its conversion ([expr.reinterpret.cast]/5),
           whatever the value */
        if (k == conversion_kind::integral_to_pointer)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reinterpret_cast_);
        /* ... and a pointer converted to an integer ([expr.reinterpret.cast]/4),
           which only a fold (__builtin_constant_p's) may keep */
        if (k == conversion_kind::pointer_to_integral && !state.folding &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reinterpret_cast_);
        if (k != conversion_kind::integral && k != conversion_kind::floating &&
            k != conversion_kind::floating_integral &&
            k != conversion_kind::boolean)
            return CONST_UNKNOWN;
        c = evaluate_node(state, x.a, v);
        if (c != constness::constant)
            return c;
        fundamental_type to = evaluated_type(x.type);
        /* an integral conversion to bool, a cast's to an enumeration whose
           underlying type is bool (cast-expression.cpp): the truncated value of
           [conv.fpint]/1 "cannot be represented in the destination type"
           unless it is 0 or 1 */
        if (k == conversion_kind::integral && to == fundamental_type::bool_ &&
            v.kind == constant_value::Kind::integer && v.integer > 1)
            return CONST_NOT_CONSTANT_RULE;
        /* [expr.static.cast]/10: a cast's integral value outside the
           range of an enumeration without a fixed underlying type
           ([dcl.enum]/8) is undefined behavior, no core constant
           expression ([expr.const]/5); a floating operand converted to the
           underlying type first is not checked (cast-expression.cpp) */
        if (k == conversion_kind::integral &&
            v.kind == constant_value::Kind::integer &&
            type_table[x.type.unqualified()].kind == type::Kind::enumeration) {
            auto enumeration = enumeration_of(x.type);
            fundamental_type from = evaluated_type(semantics[x.a].type);
            const semantic_node &operand = semantics[x.a];
            bool from_floating =
                operand.kind == semantic_node::Kind::conversion &&
                static_cast<conversion_kind>(operand.op) ==
                    conversion_kind::floating_integral;
            if (enumeration && !from_floating &&
                fundamental_type_is_integral(from) &&
                !enumeration->holds(integer_value(tokens.files.behavior, from,
                                                  kept_of(from, v))))
                return CONST_NOT_CONSTANT;
        }
        return evaluate_conversion(v, evaluated_type(semantics[x.a].type), to);
    }
    case semantic_node::Kind::unary: {
        if (is_vector_kind(type_table[x.type.unqualified()].kind))
            return evaluate_vector_unary(state, x, v);
        /* [expr.unary.op]/7: unary + on a pointer returns its value. */
        if (static_cast<preprocessing_op_or_punc>(x.op) ==
                preprocessing_op_or_punc::PLUS &&
            type_table[x.type.unqualified()].kind == type::Kind::pointer)
            return evaluate_node(state, x.a, v);
        fundamental_type t = evaluated_type(x.type);
        if (t == fundamental_type::none)
            return CONST_UNKNOWN;
        c = evaluate_node(state, x.a, v);
        if (c != constness::constant)
            return c;
        /* the operand is promoted to t, or a bool for ! */
        fundamental_type operand = evaluated_type(semantics[x.a].type);
        if (wide_integer(operand)) {
            auto op = static_cast<preprocessing_op_or_punc>(x.op);
            if (v.kind != constant_value::Kind::integer)
                return CONST_UNKNOWN;
            if (op == preprocessing_op_or_punc::EXCLAMATION) {
                v = value_of(t, v.integer == 0);
                return constness::constant;
            }
            if (op == preprocessing_op_or_punc::PLUS)
                return constness::constant;
            if (op == preprocessing_op_or_punc::TILDE) {
                v.integer = ~v.integer;
                return constness::constant;
            }
            if (op == preprocessing_op_or_punc::MINUS) {
                if (t == fundamental_type::int128 &&
                    v.integer == (static_cast<unsigned __int128>(1) << 127))
                    return CONST_NOT_CONSTANT;
                v.integer = 0 - v.integer;
                return constness::constant;
            }
            return CONST_UNKNOWN;
        }
        uint64_t value = 0;
        c = fold_unary(tokens.files.behavior,
                       static_cast<preprocessing_op_or_punc>(x.op), operand,
                       kept_of(operand, v), value);
        if (c == constness::constant)
            v = value_of(t, value);
        if (c == constness::unknown)
            return CONST_UNKNOWN;
        return c;
    }
    case semantic_node::Kind::binary: {
        if (x.op == static_cast<uint8_t>(preprocessing_op_or_punc::SPACESHIP) &&
            type_table[x.type.unqualified()].kind == type::Kind::class_type) {
            fundamental_type operands = evaluated_type(semantics[x.a].type);
            if (operands == fundamental_type::none ||
                evaluated_type(semantics[x.b].type) != operands)
                return CONST_UNKNOWN;
            constant_value p, q;
            c = evaluate_node(state, x.a, p);
            if (c != constness::constant)
                return c;
            c = evaluate_node(state, x.b, q);
            if (c != constness::constant)
                return c;
            return evaluate_spaceship(state, x, operands, p, q, v);
        }
        if (type_table[semantics[x.a].type.unqualified()].kind ==
                type::Kind::pointer ||
            type_table[semantics[x.b].type.unqualified()].kind ==
                type::Kind::pointer)
            return evaluate_pointer_binary(state, node, v);
        /* [expr.eq]/5: "Two operands of type std::nullptr_t or one operand
           of type std::nullptr_t and the other a null pointer constant
           compare equal" */
        auto op = static_cast<preprocessing_op_or_punc>(x.op);
        if ((op == preprocessing_op_or_punc::EQUAL_EQUAL ||
             op == preprocessing_op_or_punc::EXCLAMATION_EQUAL) &&
            fundamental_of(semantics[x.a].type) ==
                fundamental_type::std_nullptr_t &&
            fundamental_of(semantics[x.b].type) ==
                fundamental_type::std_nullptr_t &&
            evaluated_type(x.type) != fundamental_type::none) {
            constant_value p, q;
            c = evaluate_node(state, x.a, p);
            if (c != constness::constant)
                return c;
            c = evaluate_node(state, x.b, q);
            if (c != constness::constant)
                return c;
            v = value_of(evaluated_type(x.type),
                         op == preprocessing_op_or_punc::EQUAL_EQUAL);
            return constness::constant;
        }
        /* [expr.eq]/4: two pointer-to-member values compare equal iff both are
           null or both refer to the same non-virtual member. */
        if ((op == preprocessing_op_or_punc::EQUAL_EQUAL ||
             op == preprocessing_op_or_punc::EXCLAMATION_EQUAL) &&
            is_member_pointer(semantics[x.a].type) &&
            is_member_pointer(semantics[x.b].type)) {
            constant_value p, q;
            c = evaluate_node(state, x.a, p);
            if (c != constness::constant)
                return c;
            c = evaluate_node(state, x.b, q);
            if (c != constness::constant)
                return c;
            if (p.kind != constant_value::Kind::member_pointer ||
                q.kind != constant_value::Kind::member_pointer)
                return CONST_UNKNOWN;
            /* ([expr.eq]/4.2: unspecified only when both are non-null; a
               null one compares unequal to any other, virtual or not) */
            if (p.designator && q.designator &&
                (entity_table[p.designator].virtual_ ||
                 entity_table[q.designator].virtual_)) {
                if (state.potential)
                    return CONST_UNKNOWN;
                return CONST_NOT_CONSTANT_RULE;
            }
            bool equal = p.designator == q.designator;
            v = value_of(evaluated_type(x.type),
                         (op == preprocessing_op_or_punc::EQUAL_EQUAL) ==
                             equal);
            return constness::constant;
        }
        if (is_vector_kind(
                type_table[semantics[x.a].type.unqualified()].kind) ||
            is_vector_kind(type_table[semantics[x.b].type.unqualified()].kind))
            return evaluate_vector_binary(state, x, v);
        fundamental_type t = evaluated_type(semantics[x.a].type);
        fundamental_type right = evaluated_type(semantics[x.b].type);
        if (t == fundamental_type::none || right == fundamental_type::none ||
            evaluated_type(x.type) == fundamental_type::none)
            return CONST_UNKNOWN;
        constant_value p, q;
        c = evaluate_node(state, x.a, p);
        if (c == constness::unknown && state.potential &&
            evaluate_node(state, x.b, q) == constness::not_constant)
            return CONST_NOT_CONSTANT;
        if (c != constness::constant)
            return c;
        c = evaluate_node(state, x.b, q);
        if (c != constness::constant)
            return c;
        return evaluate_binary(x.op, t, right, evaluated_type(x.type), p, q, v);
    }
    /* [expr.log.and]/1: "the second operand is not evaluated if the first
       operand is false"; [expr.log.or]/1: "if the first operand evaluates
       to true" */
    case semantic_node::Kind::logical_and:
    case semantic_node::Kind::logical_or: {
        c = evaluate_node(state, x.a, v);
        if (c != constness::constant)
            return c;
        bool first = v.integer != 0;
        if (first == (x.kind == semantic_node::Kind::logical_or))
            return constness::constant;
        return evaluate_node(state, x.b, v);
    }
    /* [expr.cond]/1: "only one of the second and third expressions is
       evaluated" */
    case semantic_node::Kind::conditional: {
        /* [ext:gnu_conditional_omitted] a ? : c has no b: the first
           operand's value (d) is the result when a is true */
        uint32_t second = x.b;
        if (!second)
            second = x.d;
        c = evaluate_node(state, x.a, v);
        if (c == constness::unknown && state.potential) {
            constant_value arm;
            /* (a __builtin_constant_p condition is always a potential
               constant: clang folds the arm it chooses, below) */
            if (constant_p_call(x.a))
                return c;
            if (evaluate_node(state, second, arm) == constness::not_constant &&
                evaluate_node(state, x.c, arm) == constness::not_constant)
                return CONST_NOT_CONSTANT;
            return c;
        }
        if (c != constness::constant)
            return c;
        uint32_t chosen = x.c;
        if (v.integer != 0)
            chosen = second;
        /* [impl.clang] the arm a __builtin_constant_p condition chooses is
           folded, as GCC does (`__builtin_constant_p(x) ? x : x` of a
           reinterpret_cast's value is a constant there) */
        auto outer_folding = state.folding;
        if (constant_p_call(x.a))
            state.folding = true;
        c = evaluate_node(state, chosen, v);
        state.folding = outer_folding;
        if (c == constness::not_constant && constant_p_call(x.a))
            return CONST_UNKNOWN;
        return c;
    }
    case semantic_node::Kind::comma: {
        if (!discarded_indirection(state, x.a, c))
            c = evaluate_discarded(state, x.a);
        if (c != constness::constant)
            return c;
        return evaluate_node(state, x.b, v);
    }
    case semantic_node::Kind::statement_expression: {
        /* [ext:gnu_statement_expressions] clang evaluates ({ ... }) in a
           constant expression: its statements, then its last expression
           statement for the value (none: void); its variables end after
           that */
        const semantic_node block = semantics[x.a];
        if (block.kind != semantic_node::Kind::block)
            return CONST_UNKNOWN;
        size_t objects = state.objects.size();
        size_t elements = state.elements.size();
        checked_span<const uint32_t> items = semantics.items(block.first);
        bool returned = false;
        constant_value ignored;
        c = constness::constant;
        for (uint32_t i = 0; i < block.count && c == constness::constant; i++) {
            c = evaluate_statement(state, items[i], returned, ignored);
            if (returned || state.jump != jump_none)
                c = CONST_UNKNOWN;
        }
        v = constant_value();
        if (c == constness::constant && x.b)
            c = evaluate_node(state, x.b, v);
        bool keep = true;
        return leave_scope(state, objects, elements, keep, v, c);
    }
    case semantic_node::Kind::complex_value: {
        constant_value re, im;
        c = evaluate_node(state, x.a, re);
        if (c != constness::constant)
            return c;
        c = evaluate_node(state, x.b, im);
        if (c != constness::constant)
            return c;
        v = constant_value();
        v.kind = constant_value::Kind::array;
        v.first = static_cast<uint32_t>(state.elements.size());
        v.count = 2;
        state.elements.append(re);
        state.elements.append(im);
        state.element_read_only.append(0);
        state.element_read_only.append(0);
        return constness::constant;
    }
    case semantic_node::Kind::complex_part: {
        constant_value cv;
        if (semantics[x.a].category != value_category::prvalue) {
            uint32_t obj = 0;
            c = evaluate_object(state, x.a, obj);
            if (c != constness::constant)
                return c;
            cv = place_value(state, obj);
        } else {
            c = evaluate_node(state, x.a, cv);
            if (c != constness::constant)
                return c;
        }
        if (cv.kind != constant_value::Kind::array || cv.count != 2)
            return CONST_UNKNOWN;
        if (x.op == 0) {
            v = state.elements[cv.first];
            return constness::constant;
        }
        if (x.op == 1) {
            v = state.elements[cv.first + 1];
            return constness::constant;
        }
        return CONST_UNKNOWN;
    }
    /* [expr.post.incr]/1: "The value of the operand object is modified
       ... by adding 1 to it"; a postfix one's value is the old one
       ([expr.pre.incr] the same for the prefix ones).  The prefix ones are
       lvalues, read as evaluate_object's */
    case semantic_node::Kind::increment: {
        const semantic_node operand = semantics[x.a];
        fundamental_type t = evaluated_type(operand.type);
        bool pointer =
            type_table[operand.type.unqualified()].kind == type::Kind::pointer;
        if ((t == fundamental_type::none && !pointer) ||
            t == fundamental_type::bool_)
            return CONST_UNKNOWN;
        uint32_t object = 0;
        c = evaluate_object(state, x.a, object);
        if (c != constness::constant)
            return c;
        /* [expr.const]/5.16: as an assignment's */
        if (place_unmodifiable(state, object)) {
            if (state.potential)
                return CONST_NOT_CONSTANT;
            return CONST_NOT_CONSTANT_NOTE(rule_note::modify_outside_object);
        }
        if (!(object & element_place) && state.objects[object].opaque)
            return opaque_access(evaluation_trace, state,
                                 state.objects[object]);
        constant_value old = place_value(state, object);
        if (old.kind == constant_value::Kind::none)
            return undefined_value(evaluation_trace, state);
        state.incremented = object;
        auto k = static_cast<increment_kind>(x.op);
        if (pointer) {
            /* [expr.pre.incr]/1: the pointer moved by one element
               ([expr.add]/4) */
            if (old.kind != constant_value::Kind::pointer)
                return CONST_UNKNOWN;
            constant_value moved;
            __int128 step = 1;
            if (k == increment_kind::pre_decrement ||
                k == increment_kind::post_decrement)
                step = -1;
            c = offset_pointer(old, step, moved);
            if (c != constness::constant)
                return c;
            place_value(state, object) = moved;
            v = old;
            if (k == increment_kind::pre_increment ||
                k == increment_kind::pre_decrement)
                v = moved;
            return constness::constant;
        }
        bool up = k == increment_kind::pre_increment ||
                  k == increment_kind::post_increment;
        /* [expr.pre.incr]/1: "The expression ++x is equivalent to x+=1":
           computed in the promoted type, converted back */
        fundamental_type promoted = promotion_of(t);
        constant_value updated = old;
        c = evaluate_conversion(updated, t, promoted);
        if (c != constness::constant)
            return c;
        preprocessing_op_or_punc o = preprocessing_op_or_punc::MINUS;
        if (up)
            o = preprocessing_op_or_punc::PLUS;
        uint64_t one = 1;
        if (fundamental_type_is_floating(promoted))
            one = floating_kept(1);
        c = evaluate_binary(static_cast<uint8_t>(o), promoted, promoted,
                            promoted, updated, value_of(promoted, one),
                            updated);
        if (c != constness::constant)
            return c;
        c = evaluate_conversion(updated, promoted, t);
        if (c != constness::constant)
            return c;
        place_value(state, object) = bit_field_stored(x.a, updated);
        v = old;
        if (k == increment_kind::pre_increment ||
            k == increment_kind::pre_decrement)
            v = updated;
        return constness::constant;
    }
    case semantic_node::Kind::zero: {
        /* [dcl.init]/6: to zero-initialize a scalar, "the object is
           initialized to the value obtained by converting the integer
           literal 0 (zero) to T" (0 kept is 0 in every type) */
        fundamental_type t = evaluated_type(x.type);
        if (t != fundamental_type::none) {
            v = value_of(t, 0);
            return constness::constant;
        }
    }
        /* fall through: a class's or an array's, a temporary */
        [[fallthrough]];
    /* [class.temporary]/2: a prvalue of class type initializes a
       temporary object (or the object a's for a constructor called on
       one) */
    case semantic_node::Kind::initializer_list:
    case semantic_node::Kind::construct: {
        uint32_t object = 0;
        if (x.kind == semantic_node::Kind::construct && x.a) {
            c = evaluate_object(state, node, object);
            v = constant_value();
            v.kind = constant_value::Kind::lvalue;
            return c;
        }
        constant_evaluation::object o;
        o.frame = state.frame;
        object = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        c = evaluate_initialization(state, x.type, node, false, object);
        if (c == constness::constant)
            v = state.objects[object].value;
        return c;
    }
    /* [expr.unary.op]/3: "The result of the unary & operator is a pointer
       to its operand" */
    case semantic_node::Kind::address: {
        uint32_t object = 0;
        /* the address of an array element is a pointer into its array */
        if (semantics[x.a].kind == semantic_node::Kind::subscript) {
            c = evaluate_subscript_pointer(state, x.a, v);
            if (c != constness::constant)
                return c;
            /* (one past the end is a pointer, not an object) */
            uint32_t place = 0;
            /* (an element of an array the evaluation holds no values of,
               opaque: its address is a pointer, no element is read) */
            bool opaque_element =
                v.base >= opaque_array_base && v.base < unknown_bound_base;
            if (v.count && !(v.extent && v.offset >= v.extent) &&
                !opaque_element)
                c = pointed_place(state, v, place);
            return c;
        }
        /* [impl.clang] clang does not diagnose `&*(p + n)` of a pointer one
           past the end of an array it holds no values of (CWG2823): not
           decided here */
        if (semantics[x.a].kind == semantic_node::Kind::indirection) {
            constant_value operand;
            c = evaluate_node(state, semantics[x.a].a, operand);
            if (c != constness::constant)
                return c;
            if (operand.kind == constant_value::Kind::pointer &&
                operand.extent && operand.offset >= operand.extent &&
                operand.base >= opaque_array_base &&
                operand.base < unknown_bound_base)
                return CONST_UNKNOWN;
        }
        size_t objects_before = state.objects.size();
        c = evaluate_object(state, x.a, object);
        if (c != constness::constant)
            return c;
        /* (a prvalue's: the temporary a cast to a reference materialized,
           [expr.static.cast]/4) */
        if (semantics[x.a].category == value_category::prvalue)
            mark_temporaries(state, objects_before, object, x.type);
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.first = object;
        v.count = 1;
        if (!(object & element_place))
            v.stamp = state.objects[object].serial;
        else
            array_element_pointer(state, object, v);
        return constness::constant;
    }
    /* pointers and objects: [expr.const]/11's permitted results */
    case semantic_node::Kind::entity:
    case semantic_node::Kind::indirection:
    case semantic_node::Kind::subscript:
    case semantic_node::Kind::member:
    case semantic_node::Kind::string_literal:
    case semantic_node::Kind::bound_member_function:
    case semantic_node::Kind::assignment:
    /* [expr.new]/10, [expr.const]/5.18 (C++20): a new-expression is
       constant when its storage is deallocated within the evaluation: the
       allocation function is not called, the object is a heap one that
       stays until a delete frees it (the allocated nodes of the
       initialization are its place) */
    case semantic_node::Kind::new_object: {
        const struct type pointer = type_table[x.type.unqualified()];
        if (pointer.kind != type::Kind::pointer || x.d)
            return CONST_UNKNOWN;
        /* [expr.new]/10: the placement arguments are evaluated (the
           size, the first argument, is the allocation function's own) */
        if (x.a && semantics[x.a].kind == semantic_node::Kind::call) {
            const semantic_node call = semantics[x.a];
            checked_span<const uint32_t> arguments =
                semantics.items(call.first);
            for (uint32_t i = 1; i < call.count; i++) {
                constant_value placed;
                c = evaluate_node(state, arguments[i], placed);
                if (c != constness::constant)
                    return c;
            }
        }
        /* [new.delete.placement]/2: the reserved placement form makes no
           call, the pointer is the allocation and the object constructed
           is the one it designates: it begins the lifetime of an element
           of an allocation's array (std::construct_at) */
        if (x.a && semantics[x.a].kind != semantic_node::Kind::call) {
            constant_value where;
            c = evaluate_node(state, x.a, where);
            if (c != constness::constant)
                return c;
            uint32_t place = 0;
            if (where.kind != constant_value::Kind::pointer)
                return CONST_UNKNOWN;
            if (allocation_owner(state, where) == ~0u ||
                !(where.first & element_place)) {
                c = placement_target(state, where, x.a, pointer.operand);
                if (c != constness::constant)
                    return c;
            }
            c = pointed_place(state, where, place);
            if (c != constness::constant)
                return c;
            /* [expr.const]/5.16: as an assignment's, the storage of an
               object whose lifetime did not begin within the evaluation is
               not reused */
            if (place_unmodifiable(state, place)) {
                if (state.potential)
                    return CONST_NOT_CONSTANT;
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::modify_outside_object);
            }
            /* [basic.life]/1.5: the object there ends as the storage is
               reused, before the new one's initialization.  A class or
               array keeps its elements' places, whose values the
               initialization clears: [basic.life]/8, a pointer to a
               subobject of the old object designates the new one's */
            constant_value &ended = place_value(state, place);
            if (ended.kind != constant_value::Kind::class_object &&
                ended.kind != constant_value::Kind::array)
                ended = constant_value();
            bool outer_reusing = state.reusing_storage;
            state.reusing_storage = true;
            c = evaluate_initialization(state, pointer.operand, 0, false,
                                        place);
            if (c == constness::constant && x.b) {
                state.allocations.append(place);
                if (semantics[x.b].kind == semantic_node::Kind::construct) {
                    constant_value stored;
                    c = evaluate_node(state, x.b, stored);
                } else {
                    c = evaluate_initialization(state, pointer.operand, x.b,
                                                false, place);
                }
                state.allocations.resize(state.allocations.size() - 1);
            }
            state.reusing_storage = outer_reusing;
            if (c != constness::constant)
                return c;
            v = where;
            return constness::constant;
        }
        constant_evaluation::object o;
        o.heap = true;
        auto place = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        pin_objects(state);
        state.heap_live++;
        c = evaluate_initialization(state, pointer.operand, 0, false, place);
        if (c != constness::constant)
            return c;
        if (x.b) {
            state.allocations.append(place);
            if (semantics[x.b].kind == semantic_node::Kind::construct) {
                /* the constructor, called on the object */
                constant_value stored;
                c = evaluate_node(state, x.b, stored);
            } else {
                /* the value the object is initialized with */
                c = evaluate_initialization(state, pointer.operand, x.b, false,
                                            place);
            }
            state.allocations.resize(state.allocations.size() - 1);
            if (c != constness::constant)
                return c;
        }
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.count = 1;
        v.first = place;
        v.stamp = state.objects[place].serial;
        return constness::constant;
    }
    case semantic_node::Kind::array_index:
        if (state.array_indexes.empty())
            return CONST_UNKNOWN;
        v = value_of(fundamental_type::long_int,
                     state.array_indexes[state.array_indexes.size() - 1]);
        return constness::constant;
    case semantic_node::Kind::allocated: {
        if (state.allocations.empty())
            return CONST_UNKNOWN;
        uint32_t place = state.allocations[state.allocations.size() - 1];
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.count = 1;
        v.first = place;
        if (!(place & element_place))
            v.stamp = state.objects[place].serial;
        return constness::constant;
    }
    /* [expr.delete]/9: the destructor, then the storage is gone; the
       operand shall point to an object a new-expression made */
    case semantic_node::Kind::delete_object: {
        constant_value p;
        c = evaluate_node(state, x.a, p);
        if (c != constness::constant)
            return c;
        v = constant_value();
        if (p.kind != constant_value::Kind::pointer)
            return CONST_UNKNOWN;
        if (!p.count)
            return constness::constant;
        if (x.d || x.value)
            return CONST_UNKNOWN;
        uint32_t place = 0;
        c = pointed_place(state, p, place);
        if (c != constness::constant)
            return c;
        if ((place & element_place) || !state.objects[place].heap ||
            state.objects[place].raw || state.objects[place].freed)
            return CONST_NOT_CONSTANT;
        if (x.b) {
            state.allocations.append(place);
            constant_value discarded;
            c = evaluate_node(state, x.b, discarded);
            state.allocations.resize(state.allocations.size() - 1);
            if (c != constness::constant)
                return c;
        }
        state.objects[place].freed = true;
        state.heap_live--;
        return constness::constant;
    }
    /* [class.cdtor]/4: the virtual table pointer a constructor stores is
       the object's dynamic type, which the evaluator finds from the class
       of the object itself */
    case semantic_node::Kind::vtable_pointer_store:
        if (!state.constructing.empty())
            state.constructing[state.constructing.size() - 1].typed = true;
        v = constant_value();
        return constness::constant;
    /* [class.dtor]/13: the destructor called on the object (a
       subobject's, after the body of a destructor; an explicit call) */
    case semantic_node::Kind::destroy: {
        uint32_t place = 0;
        c = evaluate_object(state, x.a, place);
        if (c != constness::constant)
            return c;
        v = constant_value();
        c = destroy_object(state, place, semantics[x.a].type);
        /* [basic.life]/1: the object's lifetime has ended: no value until
           another is constructed there */
        qualified_type element;
        if (c == constness::constant &&
            element_destructor(semantics[x.a].type, element))
            place_value(state, place) = constant_value();
        return c;
    }
    /* [dcl.fct.default]/5: the argument's builtins are those of the call
       (the outermost one's, as the lowering's) */
    case semantic_node::Kind::default_argument: {
        token_index outer_at = state.call_site_at;
        entity_index outer_function = state.call_site_function;
        if (!outer_at) {
            state.call_site_at = x.at;
            state.call_site_function = x.entity_b();
        }
        constness argument = evaluate_node(state, x.a, v);
        state.call_site_at = outer_at;
        state.call_site_function = outer_function;
        return argument;
    }
    case semantic_node::Kind::source_location:
        return evaluate_source_location(state, x, v);
    case semantic_node::Kind::constant:
        /* [expr.type.conv]/2: void() has no value */
        if (fundamental_of(x.type) == fundamental_type::void_) {
            v = constant_value();
            return constness::constant;
        }
        /* A null pointer constant of pointer type (e.g. a function pointer
           non-type template parameter defaulted to a null pointer). */
        if (type_table[x.type.unqualified()].kind == type::Kind::pointer &&
            x.value == 0) {
            v = constant_value();
            v.kind = constant_value::Kind::pointer;
            return constness::constant;
        }
        return CONST_UNKNOWN;
    /* [expr.const]/5.25 (C++23): a throw-expression is not a core constant
       expression (clang's "subexpression not valid"); the check of a body
       for a potential constant expression does not count it */
    case semantic_node::Kind::throw_exception:
        if (state.potential)
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT_RULE;
    /* initialization: [dcl.init], [class.dtor] */
    case semantic_node::Kind::bind_reference:
    default:
        return CONST_UNKNOWN;
    }
}

/* a call of __builtin_constant_p (converted to bool or not) */
bool semantic_analysis::constant_p_call(uint32_t node) const
{
    while (node && semantics[node].kind == semantic_node::Kind::conversion)
        node = semantics[node].a;
    if (!node || semantics[node].kind != semantic_node::Kind::call)
        return false;
    uint32_t callee = semantics[node].a;
    if (semantics[callee].kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(semantics[callee].op) ==
            conversion_kind::function_to_pointer)
        callee = semantics[callee].a;
    if (semantics[callee].kind != semantic_node::Kind::entity)
        return false;
    uint16_t row =
        entity_table[semantics[callee].entity_a()].details().gnu_builtin_row;
    return row && gnu_builtin_at(row).fold == builtin_fold::constant_p;
}

/* [impl.clang] a call of std::move, std::move_if_noexcept, std::forward,
   std::forward_like or std::as_const (in std or an inline namespace of it,
   libc++'s std::__1), which clang treats as builtins that return their
   argument: that argument's node, else 0 */
uint32_t semantic_analysis::std_identity_argument(uint32_t node) const
{
    const semantic_node &x = semantics[node];
    if (x.count != 1 || x.b)
        return 0;
    uint32_t callee = x.a;
    if (semantics[callee].kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(semantics[callee].op) ==
            conversion_kind::function_to_pointer)
        callee = semantics[callee].a;
    if (semantics[callee].kind != semantic_node::Kind::entity)
        return 0;
    entity_index f = semantics[callee].entity_a();
    /* (a declaration that is not constexpr stays a call of a function
       that is not constexpr, [expr.const]/5.3; [impl.clang] as clang has it) */
    if (entity_table[f].kind != entity::Kind::function ||
        !entity_table[f].instantiation || !entity_table[f].constexpr_)
        return 0;
    static const auto names = std::to_array<const char *const>(
        {"move", "move_if_noexcept", "forward", "forward_like", "as_const"});
    bool found = false;
    for (const char *name : names)
        if (named(f, name))
            found = true;
    if (!found)
        return 0;
    entity_index scope = entity_table[f].enclosing;
    while (scope &&
           entity_table[scope].kind == entity::Kind::namespace_entity &&
           entity_table[scope].inline_)
        scope = entity_table[scope].enclosing;
    if (!std_namespace(scope))
        return 0;
    return semantics.items(x.first)[0];
}

/*
 * [expr.call]/7 with [dcl.constexpr]: the invocation of a constexpr
 * function.  [expr.const]/5.2: "an invocation of a non-constexpr function"
 * is not a core constant expression; /5.3 "an invocation of an undefined
 * constexpr function" neither (one analysis has no body for, or whose body
 * comes after the expression evaluated, is not known to be undefined:
 * unknown).  The evaluation binds the parameters to the arguments' values
 * in a frame of state.objects and runs the body's statements;
 * [implimits]/2 bounds the depth.
 */
constness semantic_analysis::evaluate_call(constant_evaluation &state,
                                           uint32_t node, constant_value &v)
{
    const semantic_node x = semantics[node];
    uint32_t callee = x.a;
    if (semantics[callee].kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(semantics[callee].op) ==
            conversion_kind::function_to_pointer)
        callee = semantics[callee].a;
    /* [expr.ref]/6.3.1: a static member function named through an object
       expression, `e.f`: the comma of e and f; "the postfix expression
       before the dot or arrow is evaluated" (a glvalue designates its
       object, nothing is read) */
    if (semantics[callee].kind == semantic_node::Kind::comma &&
        semantics[semantics[callee].b].kind == semantic_node::Kind::entity &&
        entity_table[semantics[semantics[callee].b].entity_a()].kind ==
            entity::Kind::function) {
        uint32_t object_expression = semantics[callee].a;
        /* (an unqualified static member's call in a member function names
           *this, whose value is not known there: nothing of it is read,
           and no `this` is used, [expr.const]/5.1) */
        uint32_t of = object_expression;
        while (semantics[of].kind == semantic_node::Kind::indirection ||
               semantics[of].kind == semantic_node::Kind::conversion)
            of = semantics[of].a;
        bool implicit_this =
            of != object_expression &&
            semantics[of].kind == semantic_node::Kind::entity &&
            semantics[of].a &&
            entity_table[semantics[of].entity_a()].kind ==
                entity::Kind::variable &&
            !entity_table[semantics[of].entity_a()].name;
        constness c = constness::constant;
        if (implicit_this) {
        } else if (discarded_indirection(state, object_expression, c)) {
        } else if (semantics[object_expression].category ==
                   value_category::prvalue) {
            constant_value ignored;
            c = evaluate_node(state, object_expression, ignored);
        } else {
            uint32_t object = 0;
            uint32_t outer_reading = state.reading;
            bool outer_call_object = state.member_call_object;
            state.reading = 0;
            state.member_call_object = true;
            c = evaluate_object(state, object_expression, object);
            state.member_call_object = outer_call_object;
            state.reading = outer_reading;
        }
        if (c != constness::constant)
            return c;
        callee = semantics[callee].b;
    }
    entity_index called = 0;
    /* [class.this]/1: the object's address (the call's object expression
       or a .* operand's) */
    uint32_t self_node = x.b;
    if (semantics[callee].kind == semantic_node::Kind::entity) {
        called = semantics[callee].entity_a();
    } else if (semantics[callee].kind ==
               semantic_node::Kind::member_pointer_access) {
        /* [expr.mptr.oper]/6: (E1.*E2)(args) calls the member function E2
           points to on E1's object */
        constness mc = accessed_member(state, callee, called);
        if (mc != constness::constant)
            return mc;
        /* (an immediate function's: [expr.prim.id]/3 on the &C::f it
           came from is not analysed, which clang rejects there
           [impl.clang]) */
        if (entity_table[called].kind != entity::Kind::function ||
            entity_table[called].immediate)
            return CONST_UNKNOWN;
        self_node = semantics[callee].a;
    } else {
        /* [expr.call]/1 through a pointer to function: the function it
           points to; one that is a null pointer value designates none, an
           undefined operation ([expr.const]/5.8; clang's "evaluates to a
           null function pointer") */
        uint32_t pointer = 0;
        if (semantics[callee].kind == semantic_node::Kind::indirection)
            pointer = semantics[callee].a;
        else if (type_table[semantics[x.a].type.unqualified()].kind ==
                 type::Kind::pointer)
            pointer = x.a;
        if (!pointer)
            return CONST_UNKNOWN;
        constant_value p;
        constness pc = evaluate_node(state, pointer, p);
        if (pc != constness::constant)
            return pc;
        if (p.kind != constant_value::Kind::pointer || p.offset)
            return CONST_UNKNOWN;
        if (!p.designator && !p.count && !p.literal)
            return CONST_NOT_CONSTANT_RULE;
        /* a function's address is that of its object */
        if (p.count != 1 || (p.first & element_place) ||
            p.first >= state.objects.size())
            return CONST_UNKNOWN;
        called = state.objects[p.first].entity;
        if (!called || entity_table[called].kind != entity::Kind::function)
            return CONST_UNKNOWN;
    }
    /* [meta.const.eval]/1: true within a manifestly constant-evaluated
       expression ([expr.const]/14), which this evaluation is unless it is
       potential_constant's or the claims' */
    if (entity_table[called].gnu_flags.has(GnuFlag::is_constant_evaluated)) {
        if (state.potential || state.any_expression)
            return CONST_UNKNOWN;
        v = constant_value();
        v.kind = constant_value::Kind::integer;
        v.integer = 1;
        if (state.not_manifest)
            v.integer = 0;
        return constness::constant;
    }
    /* [ext:gnu_library_builtins] clang evaluates the bit counts */
    if (uint16_t row = entity_table[called].details().gnu_builtin_row) {
        const gnu_builtin &b = gnu_builtin_at(row);
        /* the fold table says whether it is evaluated at all */
        if (b.fold != builtin_fold::none && !gnu_builtin_folds(b))
            return CONST_NOT_CONSTANT;
        switch (b.fold) {
        case builtin_fold::bit_count:
            return evaluate_bit_count(state, b.which, x, v);
        case builtin_fold::constant_p:
        case builtin_fold::lock_free:
            return evaluate_query_builtin(state, b.which, x, v);
        case builtin_fold::floating_constant:
            return evaluate_floating_builtin(state, called, x, v);
        case builtin_fold::identity:
            return evaluate_node(state, semantics.items(x.first)[0], v);
        case builtin_fold::assume:
            /* [ext:gnu_library_builtins] a constant expression whatever the
               condition says: clang does not evaluate the argument */
            v = constant_value();
            return constness::constant;
        case builtin_fold::bswap:
            return evaluate_bswap(state, x, v);
        case builtin_fold::stdc_bits:
            return evaluate_stdc_bits(state, b.which, x, v);
        case builtin_fold::align: {
            constness c = evaluate_align(state, b.which, x, v);
            /* (an alignment clang's evaluation refuses: a rule it applies) */
            if (c == constness::not_constant)
                return CONST_NOT_CONSTANT_RULE;
            return c;
        }
        default:
            return evaluate_builtin_fold(state, b, x, v);
        }
    }
    /* __builtin_assume_aligned (p, alignment [, offset]): p, which clang
       also checks against the asserted alignment (not done here: the call
       is a constant expression, whose pointer is the first argument) */
    if (!x.b && x.count >= 2) {
        static const char assume_aligned[] = "__builtin_assume_aligned";
        const entity &callee_entity = entity_table[called];
        if (callee_entity.name &&
            callee_entity.name ==
                tokens.pp.identifier(assume_aligned,
                                     sizeof assume_aligned - 1) +
                    1)
            return evaluate_node(state, semantics.items(x.first)[0], v);
    }
    /* [impl.clang] __builtin_memmove and __builtin_memcpy, which libc++'s
       char_traits and __constexpr_memmove call in constant evaluation */
    if (!x.b && x.count == 3 && entity_table[called].c_language_linkage &&
        (named(called, "memmove") || named(called, "memcpy")))
        return evaluate_memory_copy(state, x, v);
    /* [ext.clang] a C++ library builtin (std::move, std::addressof, ...)
       is evaluated as clang's builtin, without its definition: the result
       refers or points to the argument's object.  std::addressof and
       std::__addressof are constexpr, the others when declared so */
    if (!x.b && x.count == 1 && cxx_library_builtin(called)) {
        entity_index t = specialized_template(called);
        if (!entity_table[called].constexpr_ && !named(t, "addressof") &&
            !named(t, "__addressof"))
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::call_non_constexpr_function);
        uint32_t object = 0;
        constness c =
            evaluate_object(state, semantics.items(x.first)[0], object);
        if (c != constness::constant)
            return c;
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.first = object;
        v.count = 1;
        if (!(object & element_place))
            v.stamp = state.objects[object].serial;
        return constness::constant;
    }
    {
        bool handled = false;
        constness allocation =
            evaluate_allocation_call(state, called, x, v, handled);
        if (handled)
            return allocation;
    }
    /* [class.this]/1: a non-static member function's this, the address
       of the object expression */
    constant_value self;
    /* [expr.ass]/1, [over.match.oper]/2 (C++17): `a = b`, `a @= b` by an
       operator function evaluate b first (x.d) */
    bool right_first =
        x.d == 1 && x.c != 1 &&
        tokens.files.behavior.edition >= standard_edition::cplusplus_17;
    if (right_first && self_node) {
        state.deferred_self = self_node;
        self_node = 0;
    } else if (right_first) {
        state.reversed_operands = true;
    }
    if (self_node) {
        bool outer_call_object = state.member_call_object;
        state.member_call_object = true;
        constness c = evaluate_node(state, self_node, self);
        state.member_call_object = outer_call_object;
        if (c != constness::constant)
            return c;
        if (self.kind != constant_value::Kind::pointer)
            return CONST_UNKNOWN;
        /* [expr.ref]/2: the object expression is `*(this)`: a null pointer
           or one past the end designates no object */
        if (!self.count || (self.extent && self.offset >= self.extent)) {
            if (state.potential)
                return CONST_NOT_CONSTANT;
            if (!self.count)
                return CONST_NOT_CONSTANT_NOTE(rule_note::member_call_on_null);
            return CONST_NOT_CONSTANT_NOTE(rule_note::member_call_past_the_end);
        }
        if (semantics[callee].kind ==
            semantic_node::Kind::member_pointer_access) {
            /* (an element of a static array whose value is not loaded) */
            bool element_is_self = false;
            if (self.base >= opaque_array_base &&
                self.base < unknown_bound_base &&
                self.base - opaque_array_base < state.objects.size()) {
                const entity &array =
                    entity_table[state.objects[self.base - opaque_array_base]
                                     .entity];
                qualified_type element =
                    type_table[array.type.unqualified()].operand;
                c = complete_object_has_member(element,
                                               entity_table[called].enclosing);
                if (c != constness::constant)
                    return c;
                /* (a member of the element's own class: `this` is the
                   element's pointer, which has no place to follow) */
                const struct type &element_record =
                    type_table[element.unqualified()];
                element_is_self =
                    element_record.kind == type::Kind::class_type &&
                    element_record.entity == entity_table[called].enclosing;
            }
            uint32_t place = 0;
            if (element_is_self)
                c = constness::constant;
            else
                c = pointed_place(state, self, place);
            if (c != constness::constant)
                return c;
            if (!element_is_self) {
                c = member_class_place(state, place, called, place);
                if (c != constness::constant)
                    return c;
                self = constant_value();
                self.kind = constant_value::Kind::pointer;
                self.count = 1;
                self.first = place;
                if (!(place & element_place))
                    self.stamp = state.objects[place].serial;
            }
        }
    }
    entity_index function = called;
    /* [expr.const]/5.4 (C++20 allowed it): an invocation of a virtual
       function, called through its dynamic type or not */
    if (entity_table[function].virtual_ &&
        tokens.files.behavior.edition < standard_edition::cplusplus_20)
        return CONST_NOT_CONSTANT;
    if (x.c == 1 && x.b) {
        /* [class.virtual]/16: the final overrider in the object's dynamic
           class, called on its own subobject */
        constness c = virtual_target(state, self, function, function, self);
        if (c != constness::constant)
            return c;
    }
    bool returned = false;
    constant_value result;
    constness c = evaluate_invocation(state, function, self, x.first, x.count,
                                      returned, result);
    if (c != constness::constant)
        return c;
    /* [basic.life]/1: an explicit destructor call ends the lifetime, as
       semantic_node::Kind::destroy does */
    if (entity_table[function].special == entity::SpecialMember::destructor &&
        self.kind == constant_value::Kind::pointer && self.count == 1)
        place_value(state, self.first) = constant_value();
    if (fundamental_of(x.type) == fundamental_type::void_) {
        v = result;
        return constness::constant;
    }
    /* [stmt.return]/2: "flowing off the end of a function other than main
       ... results in undefined behavior" for one that returns a value */
    if (!returned)
        return CONST_NOT_CONSTANT;
    /* a pointer to what the call made is gone with it: its stamp tells */
    /* (an array is what a function returning a vector returns) */
    if (!is_value(result) && !is_object_value(result) &&
        result.kind != constant_value::Kind::pointer &&
        result.kind != constant_value::Kind::array)
        return CONST_UNKNOWN;
    v = result;
    return constness::constant;
}

/*
 * [temp.inst]/4, [temp.point]/7: the body of a member function of a class
 * template's specialization that waits for the end of the translation
 * unit (postponed_bodies) is analysed now, where a constant evaluation
 * needs it ([expr.const]/11: the function is "needed for constant
 * evaluation"), unless a class is being defined, whose completeness the
 * wait was for.
 */
entity_index semantic_analysis::postponed_body_key(const postponed_body &b)
{
    if (b.function)
        return b.function;
    if (b.member_definition || b.implicit)
        return b.c;
    return {};
}

/* the indexes of the postponed bodies from index from on that may be f's
   (postponed_body_key f, f's enclosing class or none), in order */
void semantic_analysis::postponed_body_candidates(entity_index f, size_t from,
                                                  owned_array<uint32_t> &out)
{
    out.clear();
    postponed_bodies_by_key.update(postponed_bodies, postponed_body_key);
    entity_index keys[3] = {f, entity_table[f].enclosing, {}};
    for (size_t k = 0; k < 3; k++) {
        if (k == 1 && keys[1] == keys[0])
            continue;
        for (uint32_t i = postponed_bodies_by_key.first(keys[k]); i;
             i = postponed_bodies_by_key.after(i))
            if (i - 1 >= from && postponed_bodies[i - 1].c)
                out.append(i - 1);
    }
    std::sort(out.begin(), out.begin() + out.size(),
              [](uint32_t a, uint32_t b) { return a < b; });
}

void semantic_analysis::analyse_postponed_body(entity_index f)
{
    if (entity_table[f].definition)
        return;
    /* [class.mem]/7: a member function's body is a complete-class context,
       analysed once its class is complete; [temp.inst]/11, [impl.clang]: a
       static member function of a class template's specialization being
       instantiated is defined on demand from the template's definition
       (Highway's using LargerD = CappedTag<LargerT, MaxUnitLanes()>) */
    entity_index of = entity_table[f].enclosing;
    bool on_demand = !entity_table[f].nonstatic_member &&
                     entity_table[of].kind == entity::Kind::class_type &&
                     entity_table[of].instantiation;
    for (entity_index d = defining_class; d && !on_demand;
         d = entity_table[d].enclosing)
        if (d == entity_table[f].enclosing)
            return;
    /* (its body still among the class's, taken out and analysed now, as a
       placeholder return type's is) */
    if (on_demand && defining_bodies && of == defining_bodies_class) {
        deduce_member_body_now(f);
        /* (a specialization of a member function template has its
           definition from the template's, below) */
        if (!entity_table[f].instantiation)
            return;
    }
    /* a function template's specialization whose definition was not
       needed where it was named (an unevaluated operand, instantiate): a
       constant evaluation needs it ([temp.inst]/5, [expr.const]/11) */
    /* (by the index of instantiations by specialization: a scan of all
       of them for every body was 3% of a V8 TU's analysis) */
    owned_array<uint32_t> specializing;
    instantiations_specializing(f, specializing);
    for (uint32_t i : specializing) {
        const instantiation_record &x = instantiations.at_index(i);
        if (x.defined || x.defining)
            continue;
        /* [temp.point]/7, [impl.clang]: one an evaluated use queued for the
           end of the translation unit (its template had no definition
           there) is not instantiated by a constant evaluation: undefined
           until then */
        if (x.pending)
            return;
        const function_template &ft =
            function_templates[entity_table[x.template_entity].template_record];
        if (ft.definition)
            /* the outcome is kept on the instantiation record */
            (void)instantiate_definition(ft.declaration,
                                         static_cast<uint32_t>(i));
        return;
    }
    /* (C++26's later points of instantiation are not followed) */
    bool later_points =
        tokens.files.behavior.edition < standard_edition::cplusplus_26;
    owned_array<uint32_t> candidates;
    size_t next = 0;
    if (later_points)
        postponed_body_candidates(f, 0, candidates);
    for (size_t k = 0; k < candidates.size() && !entity_table[f].definition;
         k++) {
        /* a member's definition outside its class template, waiting for a
           use: by name, until f has its body */
        size_t i = candidates[k];
        next = i + 1;
        const postponed_body m = postponed_bodies[i];
        if (!m.c || !m.member_definition)
            continue;
        if (m.function) {
            if (m.function != f)
                continue;
        } else {
            const template_member_definition o =
                template_member_definitions[m.member_definition - 1];
            if (instantiations.at_index(m.instantiation).specialization !=
                    entity_table[f].enclosing ||
                o.definition.is(syntax_kind::simple_declaration) || o.inner ||
                o.member_class)
                continue;
            token_index name = member_definition_name(o);
            /* (a conversion function's has no name to compare) */
            uint32_t id = 0;
            if (name)
                id = member_definition_lookup_id(o, name);
            if (id && id != entity_table[f].name)
                continue;
        }
        entity_table[f].member_definition_needed = true;
        postponed_bodies[i].c = 0;
        /* the outcome is kept on the member and its refusals */
        (void)define_template_member(m.member_definition - 1, m.instantiation,
                                     true);
        /* (the definition may have left its body to wait for the use:
           the candidates after this one, again) */
        postponed_body_candidates(f, next, candidates);
        k = SIZE_MAX;
    }
    if (entity_table[f].definition)
        return;
    postponed_body_candidates(f, 0, candidates);
    for (uint32_t i : candidates) {
        postponed_body &b = postponed_bodies[i];
        if (!b.c || b.member_definition)
            continue;
        if (b.implicit) {
            if (b.c != entity_table[f].enclosing || !entity_table[f].implicit)
                continue;
            const postponed_body taken = b;
            b.c = {};
            instantiation_context context;
            enter_instantiation(context, taken.scope, taken.declaration);
            (void)implicit_definitions(taken.c, taken.body);
            leave_instantiation(context);
            return;
        }
        if (b.function) {
            if (b.function != f)
                continue;
        } else if (!declared_by(f, b.body.function_definition())) {
            continue;
        }
        bool still_defining = false;
        for (entity_index d = defining_class; d && !on_demand;
             d = entity_table[d].enclosing)
            if (d == b.c)
                still_defining = true;
        if (still_defining)
            continue;
        const postponed_body taken = b;
        b.c = 0;
        if (taken.function)
            entity_table[taken.function].member_body_deferred = false;
        instantiation_context context;
        enter_instantiation(context, taken.scope, taken.declaration);
        /* the outcome is kept on the member (defined, unsupported_body) */
        (void)instantiated_member_body(taken.c, taken.body);
        leave_instantiation(context);
        return;
    }
}

/*
 * [expr.const]/5.18 (C++26): a placement new-expression is a constant
 * expression when "the placement argument ... points to ... an object
 * whose type is similar to T" (P2747); [impl.clang] before C++26 only in
 * a function of namespace std (std::construct_at's), and clang's note for
 * another type.  The object is a variable or a member the pointer
 * designates, or one a new-expression made.
 */
constness semantic_analysis::placement_target(const constant_evaluation &state,
                                              const constant_value &where,
                                              uint32_t argument,
                                              qualified_type made) const
{
    entity_index scope = state.function;
    while (scope && entity_table[scope].kind != entity::Kind::namespace_entity)
        scope = entity_table[scope].enclosing;
    while (scope && entity_table[scope].inline_)
        scope = entity_table[scope].enclosing;
    if (tokens.files.behavior.edition < standard_edition::cplusplus_26 &&
        !std_namespace(scope))
        return CONST_NOT_CONSTANT_NOTE(rule_note::placement_new_before_cxx26);
    if (!where.count)
        return CONST_NOT_CONSTANT_RULE;
    /* the object's type: the pointer's before its conversions to void *
       (static_cast<void *>(&i)) or of its cv-qualifiers ((int *)&a) */
    while (semantics[argument].kind == semantic_node::Kind::conversion &&
           semantics[argument].a) {
        const struct type &to =
            type_table[semantics[argument].type.unqualified()];
        const struct type &from =
            type_table[semantics[semantics[argument].a].type.unqualified()];
        if (to.kind != type::Kind::pointer ||
            from.kind != type::Kind::pointer ||
            (fundamental_of(to.operand) != fundamental_type::void_ &&
             to.operand.unqualified() != from.operand.unqualified()))
            break;
        argument = semantics[argument].a;
    }
    const struct type &pointer =
        type_table[semantics[argument].type.unqualified()];
    if (pointer.kind != type::Kind::pointer ||
        fundamental_of(pointer.operand) == fundamental_type::void_)
        return CONST_UNKNOWN;
    if (pointer.operand.unqualified() != made.unqualified())
        return CONST_NOT_CONSTANT_NOTE(rule_note::placement_new_changes_type);
    /* [expr.const]/5.16: a const object is not modified (a mutable member
       of one is not const) */
    if (cv_of(type_table, pointer.operand).has(cv_const))
        return CONST_NOT_CONSTANT_NOTE(rule_note::modify_const_object);
    return constness::constant;
}

uint32_t semantic_analysis::allocation_owner(const constant_evaluation &state,
                                             const constant_value &p) const
{
    if (p.kind != constant_value::Kind::pointer || !p.count)
        return ~0u;
    if (!(p.first & element_place)) {
        if (p.first < state.objects.size() && state.objects[p.first].raw)
            return p.first;
        return ~0u;
    }
    for (size_t i = 0; i < state.objects.size(); i++) {
        const auto &o = state.objects[i];
        if (o.raw && o.value.kind == constant_value::Kind::array &&
            o.value.first == p.base && p.extent)
            return static_cast<uint32_t>(i);
    }
    return ~0u;
}

/*
 * [expr.const]/5.18 (C++20), [allocator.members]/6: "::operator new(n)"
 * called in a constant evaluation (by std::allocator<T>::allocate) makes
 * storage of n bytes, whose cast to T* ([expr.static.cast]/13) is the
 * array of n / sizeof(T) elements of T it provides, none alive until a
 * construct_at (placement new) starts its lifetime; "::operator delete(p)"
 * ends it, p the pointer allocate gave.  An allocation not deallocated by
 * the end of the evaluation is not a constant expression (heap_live).
 */
constness semantic_analysis::evaluate_allocation_call(
    constant_evaluation &state, entity_index called, const semantic_node &call,
    constant_value &v, bool &handled)
{
    handled = false;
    const entity &e = entity_table[called];
    if (e.kind != entity::Kind::function || e.enclosing || !e.operator_function)
        return constness::unknown;
    const allocation_function kind = e.details().allocation;
    if ((kind != allocation_function::new_ &&
         kind != allocation_function::delete_) ||
        call.b || call.count != 1)
        return constness::unknown;
    /* [expr.const]/5.18 (clang: "cannot allocate untyped memory in a
       constant expression"): only std::allocator<T>::allocate may call the
       allocation function, ::deallocate the deallocation function */
    {
        const entity &caller = entity_table[state.function];
        const char *wanted = "allocate";
        if (kind == allocation_function::delete_)
            wanted = "deallocate";
        if (!state.function || !named(state.function, wanted) ||
            !caller.enclosing ||
            !named(specialized_template(caller.enclosing), "allocator")) {
            /* (a potential evaluation of a constexpr function's body does
               not decide it) */
            if (state.potential)
                return constness::unknown;
            handled = true;
            return CONST_NOT_CONSTANT_RULE;
        }
    }
    handled = true;
    constant_value argument;
    constness c =
        evaluate_node(state, semantics.items(call.first)[0], argument);
    if (c != constness::constant)
        return c;
    if (kind == allocation_function::new_) {
        if (argument.kind != constant_value::Kind::integer ||
            argument.integer > (1u << 24))
            return CONST_UNKNOWN;
        constant_evaluation::object o;
        o.heap = true;
        o.raw = true;
        o.raw_bytes = static_cast<uint64_t>(argument.integer);
        auto place = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        pin_objects(state);
        state.heap_live++;
        v = constant_value();
        v.kind = constant_value::Kind::pointer;
        v.count = 1;
        v.first = place;
        v.stamp = state.objects[place].serial;
        return constness::constant;
    }
    /* delete: the null pointer is no operation ([expr.delete]/7) */
    v = constant_value();
    if (argument.kind != constant_value::Kind::pointer)
        return CONST_UNKNOWN;
    /* [allocator.members]/6: clang's "used to delete a null pointer" */
    if (!argument.count)
        return CONST_NOT_CONSTANT_RULE;
    /* [new.delete.single]/12: a pointer an allocation function returned,
       the whole storage, not yet deallocated */
    uint32_t owner = allocation_owner(state, argument);
    if (owner == ~0u || argument.offset || state.objects[owner].freed)
        return CONST_NOT_CONSTANT_RULE;
    state.objects[owner].freed = true;
    state.heap_live--;
    return constness::constant;
}

constness semantic_analysis::cast_allocation(constant_evaluation &state,
                                             qualified_type to,
                                             constant_value &v)
{
    if (v.kind != constant_value::Kind::pointer || !v.count)
        return CONST_NOT_CONSTANT_RULE;
    uint32_t owner = allocation_owner(state, v);
    if (owner == ~0u)
        return CONST_NOT_CONSTANT_RULE;
    constant_evaluation::object &o = state.objects[owner];
    /* (the pointer to an element, cast back from void*: the same one) */
    if (o.value.kind == constant_value::Kind::array ||
        (v.first & element_place))
        return constness::constant;
    const uint64_t size = size_of_type(to);
    if (!size || o.raw_bytes % size)
        return CONST_NOT_CONSTANT_RULE;
    const auto n = static_cast<uint32_t>(o.raw_bytes / size);
    constant_value array;
    array.kind = constant_value::Kind::array;
    array.first = static_cast<uint32_t>(state.elements.size());
    array.count = n;
    for (uint32_t i = 0; i < n; i++) {
        state.elements.append(constant_value());
        state.element_read_only.append(0);
    }
    pin_objects(state);
    state.objects[owner].value = array;
    v = constant_value();
    v.kind = constant_value::Kind::pointer;
    v.count = 1;
    v.base = array.first;
    v.extent = n;
    v.offset = 0;
    v.first = element_place | array.first;
    return constness::constant;
}

/* [impl.clang] clang's __builtin_memmove and __builtin_memcpy
   (Builtins.td, constexpr): "copy n bytes" from the objects the second
   pointer designates to those of the first, in a constant evaluation when
   the pointers designate elements of arrays of one scalar type and n is a
   whole number of them ([expr.const]/5.7: otherwise the bytes are not those
   of the elements, not decided here).  An element read must have a value
   and an element written must be modifiable ([expr.const]/5.16).  The
   result is the first pointer. */
constness semantic_analysis::evaluate_memory_copy(constant_evaluation &state,
                                                  const semantic_node &call,
                                                  constant_value &v)
{
    checked_span<const uint32_t> items = semantics.items(call.first);
    /* the argument types before their conversion to void * */
    uint32_t operand[2] = {items[0], items[1]};
    for (uint32_t &n : operand)
        while (semantics[n].kind == semantic_node::Kind::conversion &&
               type_table[semantics[n].type.unqualified()].kind ==
                   type::Kind::pointer &&
               fundamental_of(
                   type_table[semantics[n].type.unqualified()].operand) ==
                   fundamental_type::void_)
            n = semantics[n].a;
    const struct type to = type_table[semantics[operand[0]].type.unqualified()];
    const struct type from =
        type_table[semantics[operand[1]].type.unqualified()];
    if (to.kind != type::Kind::pointer || from.kind != type::Kind::pointer ||
        to.operand.unqualified() != from.operand.unqualified() ||
        evaluated_type(to.operand) == fundamental_type::none)
        return CONST_UNKNOWN;
    const uint64_t size = size_of_type(to.operand);
    constant_value d, s, bytes;
    constness c = evaluate_node(state, items[0], d);
    if (c != constness::constant)
        return c;
    c = evaluate_node(state, items[1], s);
    if (c != constness::constant)
        return c;
    c = evaluate_node(state, items[2], bytes);
    if (c != constness::constant)
        return c;
    if (!size || d.kind != constant_value::Kind::pointer ||
        s.kind != constant_value::Kind::pointer ||
        bytes.kind != constant_value::Kind::integer ||
        bytes.integer % size != 0 || bytes.integer / size > 1u << 20)
        return CONST_UNKNOWN;
    const auto n = static_cast<uint32_t>(bytes.integer / size);
    /* (copied through a buffer: the ranges may overlap, memmove) */
    owned_array<constant_value> held;
    for (uint32_t i = 0; i < n; i++) {
        constant_value at;
        uint32_t place = 0;
        c = offset_pointer(s, i, at);
        if (c == constness::constant)
            c = pointed_place(state, at, place);
        if (c != constness::constant)
            return c;
        const constant_value &e = place_value(state, place);
        if (e.kind == constant_value::Kind::none ||
            e.kind == constant_value::Kind::array ||
            e.kind == constant_value::Kind::class_object ||
            e.kind == constant_value::Kind::union_object)
            return CONST_UNKNOWN;
        held.append(e);
    }
    for (uint32_t i = 0; i < n; i++) {
        constant_value at;
        uint32_t place = 0;
        c = offset_pointer(d, i, at);
        if (c == constness::constant)
            c = pointed_place(state, at, place);
        if (c != constness::constant)
            return c;
        if (place_unmodifiable(state, place))
            return CONST_NOT_CONSTANT_RULE;
        assign_value(state, place, held[i]);
    }
    v = d;
    return constness::constant;
}

constness semantic_analysis::evaluate_invocation(
    constant_evaluation &state, entity_index f, const constant_value &self,
    uint32_t first, uint32_t count, bool &returned, constant_value &result)
{
    if (state.depth >= constexpr_invocation_limit)
        return CONST_UNKNOWN;
    const entity &e = entity_table[f];
    if (e.kind != entity::Kind::function)
        return CONST_UNKNOWN;
    /* [expr.prim.lambda.closure]/4: a closure's function call operator
       (a generic lambda's specialization of it too) is a constexpr
       function "if it satisfies the requirements for a constexpr
       function": evaluated, and not a constant expression where its body
       is not one */
    bool call_operator = false;
    if (e.enclosing && entity_table[e.enclosing].details().lambda) {
        entity_index declared =
            entity_table[e.enclosing].details().call_operator;
        /* (before C++17 no lambda's is constexpr) */
        call_operator =
            (declared == f ||
             (e.instantiation &&
              instantiations[e.instantiation].template_entity == declared)) &&
            tokens.files.behavior.edition >= standard_edition::cplusplus_17;
    }
    /* [expr.prim.lambda.closure]/7, /10: the function F whose address
       the conversion function returns (__invoke, the closure's static
       member function) "is a constexpr function if the function call
       operator is": its body, the call operator's call, is evaluated and
       is not a constant expression where the call operator's is not */
    bool invoker =
        e.enclosing && entity_table[e.enclosing].details().lambda &&
        !call_operator && !e.nonstatic_member && !e.implicit &&
        tokens.files.behavior.edition >= standard_edition::cplusplus_17;
    bool implicit_constexpr =
        call_operator || invoker || (e.implicit && e.definition);
    if (!e.constexpr_ && !implicit_constexpr) {
        /* (a library builtin, declared with C language linkage, may be
           one the evaluator does not know clang evaluates) */
        if (state.potential && e.c_language_linkage)
            return CONST_UNKNOWN;
        /* [impl.clang] __builtin_memmove, __builtin_memcpy and the like
           (libc++'s char_traits) are evaluated by clang on the objects of
           the evaluation, which the evaluator has no rules for yet */
        if (e.c_language_linkage && e.details().gnu_builtin_row)
            return CONST_UNKNOWN;
        /* an implicitly declared special member is constexpr when its
           definition would satisfy [dcl.constexpr]'s rules
           ([class.copy.ctor]/12): its synthesized definition is run, and
           one that calls what is not constexpr is no constant expression
           itself, the same answer; one with no definition (not analysed)
           is not known */
        if (e.implicit)
            return CONST_UNKNOWN;
        /* [class.compare.default]/3: a defaulted comparison of a class
           template's specialization, whose body waits for its use, is
           constexpr if it is constexpr-compatible, not decided yet */
        if (!e.definition && e.operator_function && declared_defaulted(f) &&
            (e.name == operator_name(preprocessing_op_or_punc::EQUAL_EQUAL) ||
             e.name == operator_name(preprocessing_op_or_punc::SPACESHIP)))
            return CONST_UNKNOWN;
        /* [expr.prim.lambda.closure]/4: a closure's function call operator
           is constexpr if it satisfies those rules, not decided yet; its
           conversion function and the function it returns (/11) too */
        if (e.enclosing && entity_table[e.enclosing].details().lambda)
            return CONST_UNKNOWN;
        /* [impl.clang] in a body checked for a potential constant
           expression, the arguments come first: one that needs a
           parameter's value ends the evaluation before the call is
           reached (/6 of [dcl.constexpr] is then not diagnosed) */
        if (state.potential) {
            size_t objects = state.objects.size();
            size_t elements = state.elements.size();
            constness evaluated = constness::constant;
            for (uint32_t i = 0; i < count && evaluated == constness::constant;
                 i++) {
                constant_value value;
                evaluated =
                    evaluate_node(state, semantics.items(first)[i], value);
            }
            restore(state, objects,
                    kept_elements(state, elements, returned, result));
            if (evaluated != constness::constant)
                return evaluated;
        }
        /* [expr.const]/5.2: a call of a function that is not constexpr */
        return CONST_NOT_CONSTANT_NOTE(rule_note::call_non_constexpr_function);
    }
    /* [dcl.constexpr]/7: a specialization that fails the requirements of
       a constexpr function (a parameter or return type that is not a
       literal type, until C++23) is constexpr, and no call of it is a
       constant expression (clang: "non-literal type ... cannot be used in
       a constant expression") */
    if (!tokens.files.behavior.has(
            language_feature::constexpr_without_constant_result)) {
        type_index ft = e.type.unqualified();
        checked_span<const qualified_type> parameters =
            type_table.parameters(ft);
        bool literal =
            literal_type(type_table[ft].operand) != constness::not_constant;
        for (uint32_t i = 0; i < type_table[ft].parameter_count; i++)
            if (literal_type(parameters[i]) == constness::not_constant)
                literal = false;
        if (!literal)
            return CONST_NOT_CONSTANT_RULE;
    }
    /* a defaulted constructor's default member initializers with a
       location builtin were folded at the wrong place */
    if (e.implicit && e.enclosing) {
        const entity &k = entity_table[e.enclosing];
        for (entity_index member_index : members_of(k))
            if (entity_table[member_index].initializer_located)
                return CONST_UNKNOWN;
    }
    /* analysing a postponed body makes entities, which moves entity_table:
       `e` is not read after it */
    bool nonnull = e.gnu_flags.has(GnuFlag::nonnull);
    analyse_postponed_body(f);
    uint32_t body = entity_table[f].definition;
    /* ... which until C++23 it does not where its body defines a variable
       of non-literal type, executed or not ([dcl.constexpr]/3.5.3) */
    if (call_operator && !entity_table[f].constexpr_ && body &&
        semantics[body].kind == semantic_node::Kind::function_body &&
        !tokens.files.behavior.has(
            language_feature::non_literal_constexpr_variables) &&
        non_literal_variable(semantics[body].a))
        return CONST_NOT_CONSTANT_NOTE(rule_note::call_non_constexpr_function);
    uint32_t with_this = 0;
    uint32_t deferred_self = state.deferred_self;
    bool reversed = state.reversed_operands;
    state.deferred_self = 0;
    state.reversed_operands = false;
    if (self.kind == constant_value::Kind::pointer || deferred_self)
        with_this = 1;
    /* [expr.call]/12: the arguments of an ellipsis are evaluated and bind no
       parameter */
    const struct type &called = type_table[entity_table[f].type.unqualified()];
    uint32_t bound = count;
    if (called.kind == type::Kind::function && called.variadic &&
        count > called.parameter_count)
        bound = called.parameter_count;
    if (!body || semantics[body].kind != semantic_node::Kind::function_body ||
        semantics[body].evaluation == constness::not_constant ||
        semantics[body].count != bound + with_this ||
        (state.defined_before && semantics[body].at > state.defined_before)) {
        if (entity_table[f].details().held_because)
            evaluation_cause = entity_table[f].details().held_because;
        if (!evaluation_failed_body)
            evaluation_failed_body = entity_table[f].details().unsupported_body;
        /* [temp.inst]/1, [expr.const]/5.3: a specialization whose
           definition is ill-formed for its arguments (diagnosed where it
           was instantiated) is invalid: its invocation is not a constant
           expression */
        if (!state.potential && entity_table[f].instantiation &&
            instantiations[entity_table[f].instantiation].body_ill_formed) {
            invalid_specialization_called = true;
            return CONST_NOT_CONSTANT_RULE;
        }
        /* ... and a specialization whose definition waits for the end of
           the translation unit (its template had none where it was used,
           [temp.point]/7): undefined until then, [impl.clang] */
        if (!body && !state.potential && entity_table[f].instantiation &&
            !definition_refused_seen) {
            const instantiation_record &made =
                instantiations[entity_table[f].instantiation];
            /* (a template declared constexpr: a lambda's call operator,
               constexpr when it can be, is instantiated at its use by
               clang, which vcc does not do yet) */
            if (made.pending && !made.defined && !made.defining &&
                entity_table[made.template_entity].constexpr_)
                return CONST_NOT_CONSTANT_NOTE(rule_note::undefined_function);
        }
        /* [expr.const]/5.3: "an invocation of an undefined constexpr
           function": declared, with no definition anywhere yet (not a
           template's specialization, not one whose body failed analysis) */
        if (!body && !state.potential && !entity_table[f].defined &&
            !entity_table[f].definition && !entity_table[f].implicit &&
            !entity_table[f].instantiation &&
            !entity_table[f].details().held_because &&
            !entity_table[f].immediate && !entity_table[f].gnu_flags)
            return CONST_NOT_CONSTANT;
        return CONST_UNKNOWN;
    }
    /* [expr.call]/8: "The initialization of a parameter ... is
       indeterminately sequenced with respect to that of any other
       parameter": in order, as none of them can see another.  The
       arguments are evaluated in the caller's frame and kept as the
       parameters of the new one. */
    size_t before_arguments = state.objects.size();
    size_t before_argument_elements = state.elements.size();
    uint32_t frame = state.frames + 1;
    /* (read at each use: evaluating may analyse a body, which moves the
       tree's lists) */
    auto items = [&](uint32_t i) { return semantics.items(first)[i]; };
    uint32_t parameter_list = semantics[body].first;
    auto parameters = [&](uint32_t i) {
        return semantics.items(parameter_list)[i];
    };
    /* the arguments first: a temporary one materializes (bound to a
       reference parameter) is the caller's, and lives until the end of
       the full-expression containing the call ([class.temporary]/6.9), so
       a reference the call returns to it can be read there */
    owned_array<constant_value> values;
    values.resize(count);
    constness arguments = constness::constant;
    for (uint32_t k = 0; k < count; k++) {
        uint32_t i = k;
        if (reversed)
            i = count - 1 - k;
        constant_value value;
        constness c = evaluate_node(state, items(i), value);
        if (c == constness::unknown && state.potential)
            arguments = c;
        else if (c != constness::constant) {
            restore(state, before_arguments,
                    kept_elements(state, before_argument_elements, returned,
                                  result));
            return c;
        }
        /* clang: "null passed to a callee that requires a non-null
           argument" is not a constant expression; which argument the
           attribute names is not modelled */
        else if (nonnull && value.kind == constant_value::Kind::pointer &&
                 !value.count) {
            restore(state, before_arguments,
                    kept_elements(state, before_argument_elements, returned,
                                  result));
            return CONST_UNKNOWN;
        }
        values[i] = value;
    }
    /* (the object expression after the argument: [class.this]/1's this) */
    constant_value self_value = self;
    if (deferred_self) {
        bool outer_call_object = state.member_call_object;
        state.member_call_object = true;
        constness c = evaluate_node(state, deferred_self, self_value);
        state.member_call_object = outer_call_object;
        if (c == constness::constant &&
            (self_value.kind != constant_value::Kind::pointer ||
             !self_value.count ||
             (self_value.extent && self_value.offset >= self_value.extent)))
            c = CONST_UNKNOWN;
        if (c != constness::constant) {
            restore(state, before_arguments,
                    kept_elements(state, before_argument_elements, returned,
                                  result));
            return c;
        }
    }
    size_t saved = state.objects.size();
    size_t saved_elements = state.elements.size();
    if (with_this) {
        constant_evaluation::object o;
        o.entity = entity_index_in(parameters(0));
        o.frame = frame;
        o.value = self_value;
        append_object(state, o);
    }
    for (uint32_t i = 0; i < bound && arguments == constness::constant; i++) {
        constant_evaluation::object o;
        o.value = values[i];
        o.entity = entity_index_in(parameters(i + with_this));
        o.frame = frame;
        append_object(state, o);
        /* [expr.call]/8: a parameter of a class type with a destructor is
           destroyed when the function returns (the order of the
           parameters' destruction is reverse of their making) */
        qualified_type destroyed;
        qualified_type declared =
            type_table.parameters(entity_table[f].type.unqualified())[i];
        if (element_destructor(declared, destroyed))
            add_destroyed(state, declared);
    }
    if (arguments != constness::constant) {
        restore(
            state, before_arguments,
            kept_elements(state, before_argument_elements, returned, result));
        return arguments;
    }
    uint32_t caller = state.frame;
    /* the callee's statements end their own full-expressions */
    uint32_t caller_temporaries = state.temporaries_ok;
    uint32_t caller_writing = state.writing, caller_reading = state.reading;
    state.temporaries_ok = 0;
    state.writing = 0;
    state.reading = 0;
    state.frames = frame;
    state.frame = frame;
    state.depth++;
    entity_index caller_function = state.function;
    state.function = f;
    /* (the body's own default arguments have their own call sites) */
    token_index caller_call_site = state.call_site_at;
    entity_index caller_call_site_function = state.call_site_function;
    state.call_site_at = {};
    state.call_site_function = {};
    /* [class.cdtor]/4: the object whose constructor or destructor runs */
    bool constructs = false;
    if ((entity_table[f].special == entity::SpecialMember::constructor ||
         entity_table[f].special == entity::SpecialMember::destructor) &&
        self_value.kind == constant_value::Kind::pointer && self_value.count) {
        uint32_t running = 0;
        if (pointed_place(state, self_value, running) == constness::constant) {
            constant_evaluation::construction made;
            made.place = running;
            /* (a destructor's object is of its class from the start) */
            made.typed =
                entity_table[f].special == entity::SpecialMember::destructor;
            state.constructing.append(made);
            constructs = true;
        }
    }
    /* [class.base.init]/13: a constructor's member initializations, then
       its compound-statement */
    constness c = constness::constant;
    if (semantics[body].b)
        c = evaluate_statement(state, semantics[body].b, returned, result);
    if (c == constness::constant)
        c = evaluate_statement(state, semantics[body].a, returned, result);
    /* [class.dtor]/9: after a destructor's body, the destructors of its
       members and bases (the body's list of them) */
    if (c == constness::constant && semantics[body].c) {
        bool destructions_returned = false;
        constant_value discarded;
        c = evaluate_statement(state, semantics[body].c, destructions_returned,
                               discarded);
    }
    if (constructs)
        state.constructing.resize(state.constructing.size() - 1);
    state.depth--;
    state.function = caller_function;
    state.call_site_at = caller_call_site;
    state.call_site_function = caller_call_site_function;
    state.frame = caller;
    state.temporaries_ok = caller_temporaries;
    state.writing = caller_writing;
    state.reading = caller_reading;
    /* a class object or a vector returned keeps its elements */
    if (is_object_value(result) || result.kind == constant_value::Kind::array)
        saved_elements = state.elements.size();
    return leave_scope(state, saved, saved_elements, returned, result, c);
}

/* [class.default.ctor]/4, for a class c without members: whether
   default-initializing its base class subobjects does nothing a constant
   initialization would have to show.  A user-declared default constructor
   does only if it is a constexpr one of an empty class */
bool semantic_analysis::bases_construct_nothing(entity_index c) const
{
    owned_array<entity_index> classes;
    subobject_classes(c, classes);
    for (entity_index k : classes) {
        const entity &x = entity_table[k];
        if (x.details().constructor_template ||
            x.details().constructor_templates)
            return false;
        for (entity_index member : members_of(x))
            if (entity_table[member].details().default_initializer)
                return false;
        bool provided = false;
        for (entity_index f : constructors_of(x)) {
            const entity &constructor = entity_table[f];
            const struct type &t = type_table[constructor.type.unqualified()];
            if (constructor.implicit ||
                t.parameter_count != constructor.details().default_arguments)
                continue;
            if (!constructor.constexpr_ || !empty_class(k))
                return false;
            provided = true;
        }
        if (!provided && !bases_construct_nothing(k))
            return false;
    }
    return true;
}

/*
 * [class.ctor]/2 for the construct node on the object at place: the
 * implicit default constructor of a class with no member initializers
 * leaves the members indeterminate; the implicit copy and move
 * constructors copy each member ([class.copy.ctor]/14); another
 * constructor is invoked with this pointing to the object.
 */
constness semantic_analysis::evaluate_construct(constant_evaluation &state,
                                                uint32_t node, uint32_t place)
{
    const semantic_node x = semantics[node];
    const entity &k = entity_table[x.entity_b()];
    entity_index c_entity = evaluated_class(entity_table[k.enclosing].type);
    if (c_entity)
        place = empty_base_target(state, entity_table[c_entity].type, place);
    /* (an inheriting constructor has its own definition, invoked as any;
       one defined only when odr-used, not yet, is defined now: a class
       template's member class's, Exponent(int) from using UP::UP in
       llvm-libc's FPStorage<T>) */
    if (k.implicit && k.details().inherited_constructor && !k.definition)
        analyse_postponed_body(x.entity_b());
    if (k.implicit && !k.details().inherited_constructor) {
        /* [class.default.ctor]/4: the implicit default constructor of a
           class with no members does nothing where its bases' do; one with a
           synthesized definition (default member initializers) is evaluated
           below ([class.default.ctor]/4) */
        if (!x.count) {
            if (c_entity && !entity_table[c_entity].member_count &&
                bases_construct_nothing(c_entity))
                return constness::constant;
            if (!k.definition && c_entity)
                analyse_postponed_body(x.entity_b());
            if (!entity_table[x.entity_b()].definition || !c_entity)
                return CONST_UNKNOWN;
        } else {
            if (x.count != 1 || !c_entity ||
                !copy_or_move_constructor(c_entity, x.entity_b()))
                return CONST_UNKNOWN;
            uint32_t argument = semantics.items(x.first)[0];
            if (semantics[argument].kind != semantic_node::Kind::bind_reference)
                return CONST_UNKNOWN;
            uint32_t from = 0;
            constness c = evaluate_object(state, semantics[argument].a, from);
            if (c != constness::constant)
                return c;
            constant_value v = place_value(state, from);
            if (!is_object_value(v))
                return CONST_UNKNOWN;
            if (!(from & element_place) && state.objects[from].read_only &&
                has_mutable_subobject(semantics[argument].type))
                return CONST_NOT_CONSTANT;
            constant_value copied = copy_value(state, v, false);
            place_value(state, place) = copied;
            return constness::constant;
        }
    }
    constant_value self;
    self.kind = constant_value::Kind::pointer;
    self.first = place;
    self.count = 1;
    bool returned = false;
    constant_value result;
    /* [dcl.init]/8.2: the zeros of a value-initialization are kept by the
       implicit constructor's base and member constructions, not by a
       user-provided constructor's */
    bool saved = state.zeroed;
    if (x.op)
        state.zeroed = true;
    else if (!entity_table[x.entity_b()].implicit)
        state.zeroed = false;
    constness c = evaluate_invocation(state, x.entity_b(), self, x.first,
                                      x.count, returned, result);
    state.zeroed = saved;
    return c;
}

const semantic_analysis::ordering_category *
semantic_analysis::ordering_category_values(entity_index category) const
{
    for (uint32_t i = 0; i < ordering_categories.size(); i++)
        if (ordering_categories[i].category == category)
            return &ordering_categories[i];
    return nullptr;
}

const semantic_analysis::ordering_category &
semantic_analysis::ordering_values(entity_index category)
{
    const ordering_category *known = ordering_category_values(category);
    if (known)
        return *known;
    ordering_category record;
    record.category = category;
    record.known = ordering_values_evaluated(category, record.values);
    ordering_categories.append(record);
    return ordering_categories[ordering_categories.size() - 1];
}

bool semantic_analysis::ordering_values_evaluated(entity_index category,
                                                  int8_t (&values)[4])
{
    static std::array<const char *const, 4> names = {"less", "equivalent",
                                                     "greater", "unordered"};
    const entity &c = entity_table[category];
    if (c.member_count != 1 ||
        evaluated_type(entity_table[class_members[c.first_member]].type) ==
            fundamental_type::none)
        return false;
    for (int i = 0; i < 4; i++) {
        lookup_result found = lookup_qualified(
            category,
            tokens.pp.identifier(
                names[static_cast<size_t>(i)],
                static_cast<uint32_t>(strlen(names[static_cast<size_t>(i)]))) +
                1,
            lookup_filter::any);
        /* (a strong ordering has no unordered) */
        if (!found.entity && i == 3)
            continue;
        if (!found.entity || found.ambiguous)
            return false;
        const entity &e = entity_table[found.entity];
        if (e.kind != entity::Kind::variable || !e.constexpr_ || !e.definition)
            return false;
        constant_evaluation state;
        constant_evaluation::object o;
        append_object(state, o);
        constness k =
            evaluate_initialization(state, e.type, e.definition, false, 0);
        const constant_value &v = state.objects[0].value;
        if (k != constness::constant ||
            v.kind != constant_value::Kind::class_object || v.count != 1 ||
            state.elements[v.first].kind != constant_value::Kind::integer)
            return false;
        auto value = static_cast<__int128>(state.elements[v.first].integer);
        if (value < -128 || value > 127)
            return false;
        values[i] = static_cast<int8_t>(value);
    }
    return true;
}

/*
 * [expr.spaceship]/4-7: "the result is of type std::strong_ordering ...
 * partial_ordering": p <=> q of the converted arithmetic operands is the
 * category's less, equivalent or greater by p < q, p == q, p > q, and for
 * a floating type with a NaN, partial_ordering::unordered ([cmp.partialord]).
 */
constness semantic_analysis::evaluate_spaceship(
    constant_evaluation &state, const semantic_node &x, fundamental_type t,
    const constant_value &p, const constant_value &q, constant_value &v)
{
    if (type_table[x.type.unqualified()].kind != type::Kind::class_type)
        return CONST_UNKNOWN;
    entity_index category = type_table[x.type.unqualified()].entity;
    const ordering_category &known = ordering_values(category);
    if (!known.known)
        return CONST_UNKNOWN;
    std::array<int64_t, 4> values;
    for (int i = 0; i < 4; i++)
        values[static_cast<size_t>(i)] = known.values[static_cast<size_t>(i)];
    static std::array<const preprocessing_op_or_punc, 3> ops = {
        preprocessing_op_or_punc::LESS, preprocessing_op_or_punc::EQUAL_EQUAL,
        preprocessing_op_or_punc::GREATER};
    int64_t chosen = values[3];
    for (int i = 2; i >= 0; i--) {
        constant_value r;
        constness c =
            evaluate_binary(static_cast<uint8_t>(ops[static_cast<size_t>(i)]),
                            t, t, fundamental_type::int_, p, q, r);
        if (c != constness::constant)
            return c;
        if (r.integer != 0)
            chosen = values[static_cast<size_t>(i)];
    }
    const entity &k = entity_table[category];
    fundamental_type member =
        evaluated_type(entity_table[class_members[k.first_member]].type);
    v = constant_value();
    v.kind = constant_value::Kind::class_object;
    v.designator = category;
    v.first = static_cast<uint32_t>(state.elements.size());
    v.count = 1;
    state.elements.append(value_of(member, static_cast<uint64_t>(chosen)));
    state.element_read_only.append(0);
    return constness::constant;
}

constness semantic_analysis::evaluate_variable(qualified_type t, uint32_t init,
                                               token_index at, uint32_t &value,
                                               entity_index variable)
{
    value = 0;
    constant_evaluation state;
    state.initialized_variable = variable;
    constant_evaluation::object o;
    append_object(state, o);
    constness c = evaluate_initialization(state, t, init, false, 0);
    if (c == constness::constant && state.heap_live)
        c = constness::not_constant;
    /* (a reference variable's own binding to a temporary extends the
       temporary's lifetime to the static variable's) */
    type::Kind variable_kind = type_table[t.unqualified()].kind;
    if (c == constness::constant &&
        variable_kind != type::Kind::lvalue_reference &&
        variable_kind != type::Kind::rvalue_reference)
        c = permitted_result(state, state.objects[0].value);
    /* [expr.const]/11.2 (n4861 /11): a constant expression's value has no
       indeterminate part: a scalar member a constructor left uninitialized
       ([class.base.init]/9) */
    if (c == constness::constant &&
        has_indeterminate_member(state, state.objects[0].value))
        c = constness::not_constant;
    if (c == constness::constant &&
        (variable_kind == type::Kind::lvalue_reference ||
         variable_kind == type::Kind::rvalue_reference) &&
        state.objects[0].value.kind == constant_value::Kind::pointer &&
        state.objects[0].value.count) {
        value = reference_tree(state, t, state.objects[0].value, at);
    } else if (c == constness::constant)
        value = value_tree(state, t, state.objects[0].value, at);
    /* a member of a static object designated, and no data for it: lowering
       would have none either */
    if (c == constness::constant && !value)
        for (const auto &made : state.objects)
            if (made.static_part)
                return CONST_UNKNOWN;
    return c;
}

/* [expr.const]/13: a reference (a variable or a member) bound to an object
   of static storage duration, the pointer v: the binding to the object its
   address names */
uint32_t semantic_analysis::reference_tree(const constant_evaluation &state,
                                           qualified_type t,
                                           const constant_value &v,
                                           token_index at)
{
    qualified_type referent = type_table[t.unqualified()].operand;
    qualified_type address_type =
        qualified_type::make(type_table.pointer_to(referent), cv_none);
    uint32_t address = pointer_tree(state, address_type, v, at);
    if (!address)
        return 0;
    expression_meaning lm;
    lm.type = referent;
    lm.category = value_category::lvalue;
    uint32_t object =
        expression_node(semantic_node::Kind::indirection, lm, at, address);
    uint32_t binding =
        expression_node(semantic_node::Kind::bind_reference, lm, at, object);
    semantics[binding].type = t;
    return binding;
}

/* whether the class object v has a named scalar non-static data member
   (or one of a member or base subobject) that holds no value */
bool semantic_analysis::has_indeterminate_member(
    const constant_evaluation &state, const constant_value &v) const
{
    if (v.kind != constant_value::Kind::class_object || !v.designator ||
        !is_class_entity(v.designator))
        return false;
    const entity &k = entity_table[v.designator];
    for (uint32_t i = 0; i < v.count && i < k.member_count; i++) {
        if (v.first + i >= state.elements.size())
            return false;
        const constant_value &e = state.elements[v.first + i];
        const entity &m = entity_table[class_members[k.first_member + i]];
        if (e.kind == constant_value::Kind::class_object) {
            if (has_indeterminate_member(state, e))
                return true;
            continue;
        }
        /* C++11's [dcl.constexpr]/4: a union-like class's constructor
           initializes one variant member of each anonymous union; an
           inherited constructor that does not leaves no constant (clang:
           a derived class's member not initialized).  C++14 (P0136R1's
           inheriting constructors) has no such rule for it */
        if (e.kind == constant_value::Kind::union_object && !e.member &&
            e.designator && is_class_entity(e.designator) &&
            entity_table[e.designator].member_count &&
            !tokens.files.behavior.has(language_feature::relaxed_constexpr))
            return true;
        if (e.kind != constant_value::Kind::none || !m.name ||
            m.base_subobject || m.bit_field)
            continue;
        type::Kind mk = type_table[m.type.unqualified()].kind;
        if (mk == type::Kind::fundamental || mk == type::Kind::pointer ||
            mk == type::Kind::enumeration)
            return true;
    }
    return false;
}

/* [expr.const]/13 (/11 before C++23): "A constant expression is ... an
   expression whose result ... if it is a pointer, it points to an object
   with static storage duration, one past it, a function or is null": a
   pointer into this evaluation's own temporaries and locals is not one.
   Every other value is. */
constness semantic_analysis::permitted_result(const constant_evaluation &state,
                                              const constant_value &v,
                                              bool reference) const
{
    if (v.kind == constant_value::Kind::array || is_object_value(v)) {
        for (uint32_t i = 0; i < v.count; i++) {
            bool member_reference = false, extended = false;
            /* (a class with a constructor: a reference member of an
               aggregate bound to a temporary extends its lifetime to the
               object's, static for a variable, [class.temporary]/6) */
            if (v.kind == constant_value::Kind::class_object && v.designator &&
                i < entity_table[v.designator].member_count) {
                type::Kind mk =
                    type_table
                        [entity_table[class_members[entity_table[v.designator]
                                                        .first_member +
                                                    i]]
                             .type.unqualified()]
                            .kind;
                member_reference = mk == type::Kind::lvalue_reference ||
                                   mk == type::Kind::rvalue_reference;
                extended = member_reference && is_aggregate(v.designator);
            }
            /* (the temporary it extends is part of the result: its value
               a permitted result too, [expr.const]/13) */
            if (extended) {
                const constant_value &bound = state.elements[v.first + i];
                if (bound.kind == constant_value::Kind::pointer &&
                    bound.count && !(bound.first & element_place) &&
                    bound.first < state.objects.size() &&
                    state.objects[bound.first].temporary) {
                    constness c = permitted_result(
                        state, state.objects[bound.first].value, false);
                    if (c != constness::constant)
                        return c;
                }
                continue;
            }
            constness c = permitted_result(state, state.elements[v.first + i],
                                           member_reference);
            if (c != constness::constant)
                return c;
        }
        return constness::constant;
    }
    if (v.kind != constant_value::Kind::pointer || !v.count)
        return constness::constant;
    uint32_t place = v.first;
    if (place & element_place) {
        /* an element: of an array that is a variable or a string literal
           of this evaluation, none of which is a local (the invocations
           are over: frame 0) */
        uint32_t index = place & ~element_place;
        /* an element of an array whose values the evaluation does not hold
           (opaque: declared only, or not constexpr): the address of an
           object of static storage duration, [expr.const]/13.1; a local's
           is not */
        if (v.base >= opaque_array_base && v.base < unknown_bound_base) {
            const constant_evaluation::object &owner =
                state.objects[v.base - opaque_array_base];
            if (owner.frame ||
                (owner.entity && entity_table[owner.entity].automatic))
                return CONST_NOT_CONSTANT;
            return constness::constant;
        }
        /* (one past the last element is a permitted result too) */
        bool one_past =
            v.extent && v.offset == v.extent && v.base != UINT32_MAX;
        if (index >= state.elements.size() && !one_past)
            return CONST_UNKNOWN;
        /* an element of a local constexpr array ([expr.const]/13.1: "the
           address of an object with ... automatic storage duration") */
        for (size_t i = 0; i < state.objects.size(); i++) {
            const constant_evaluation::object &o = state.objects[i];
            if (o.entity && entity_table[o.entity].automatic &&
                o.value.kind == constant_value::Kind::array &&
                index >= o.value.first && index < o.value.first + o.value.count)
                return CONST_NOT_CONSTANT;
        }
        return constness::constant;
    }
    if (place >= state.objects.size() || state.objects[place].frame)
        return CONST_UNKNOWN;
    /* a designated member of a static object that has no tree of its
       address: lowering has no data for it */
    if (state.objects[place].static_part && !state.objects[place].tree)
        return CONST_UNKNOWN;
    /* [expr.const]/13.1 (/11.1 before C++23): a temporary the evaluation made
       is an object of automatic storage duration, whose address (a reference
       is one) a constant expression's result is not */
    /* [expr.const]/13: the variable under initialization itself (`this`
       in its constructor), of static storage duration */
    if (initialized_static_object(state, place))
        return constness::constant;
    /* (the object a prvalue's value initializes, `this` of an immediate
       constructor: the variable it is stored into is not known here) */
    if (place == 0 && !state.initialized_variable)
        return CONST_UNKNOWN;
    /* [ext:clang_source_location] __builtin_source_location()'s object
       is of static storage duration */
    if (state.objects[place].source_location ||
        (state.objects[place].extended_static && state.objects[place].tree))
        return constness::constant;
    if (!state.objects[place].entity && !state.objects[place].literal &&
        !state.objects[place].heap && !state.objects[place].opaque) {
        if (reference)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reference_to_temporary);
        return CONST_NOT_CONSTANT_NOTE(rule_note::pointer_to_temporary);
    }
    /* [expr.const]/13.? : storage a new-expression made has to be freed */
    if (state.objects[place].heap)
        return CONST_NOT_CONSTANT;
    /* [expr.const]/11: "the address of a non-immediate function" */
    if (immediate_function_address(state, v))
        return CONST_NOT_CONSTANT_RULE;
    /* a local constexpr variable: its address differs per invocation */
    if (state.objects[place].entity &&
        entity_table[state.objects[place].entity].automatic)
        return CONST_NOT_CONSTANT;
    /* [expr.const]/13: an object of static storage duration, not of thread
       storage duration */
    if (state.objects[place].entity &&
        entity_table[state.objects[place].entity].c11_thread_local)
        return CONST_NOT_CONSTANT_RULE;
    return constness::constant;
}

/* [intro.object]/9: the address of an empty base class subobject of a
   static variable, which the evaluation designates by the variable itself:
   &variable converted along the one non-virtual path of bases to t's
   pointee class; 0 when there is none or the base is not empty */
uint32_t semantic_analysis::empty_base_pointer_tree(qualified_type t,
                                                    entity_index variable,
                                                    uint32_t variable_node,
                                                    token_index at)
{
    const entity &x = entity_table[variable];
    const struct type &pointer = type_table[t.unqualified()];
    const struct type &target = type_table[pointer.operand.unqualified()];
    const struct type &whole = type_table[x.type.unqualified()];
    if (target.kind != type::Kind::class_type ||
        whole.kind != type::Kind::class_type || !empty_class(target.entity))
        return 0;
    /* the base entities from the variable's class down to the target,
       found depth first; a second path makes it ambiguous */
    owned_array<entity_index> path, found;
    int paths = 0;
    auto search = [&](auto &self, entity_index c) -> void {
        if (paths > 1)
            return;
        const entity &k = entity_table[c];
        for (entity_index b : bases_of(k)) {
            entity_index bc =
                type_table[entity_table[b].type.unqualified()].entity;
            path.append(b);
            if (bc == target.entity) {
                paths++;
                if (!entity_table[b].virtual_base && paths == 1) {
                    found.resize(0);
                    for (entity_index step : path)
                        found.append(step);
                }
            } else if (is_class_entity(bc)) {
                self(self, bc);
            }
            path.resize(path.size() - 1);
        }
    };
    search(search, whole.entity);
    if (paths != 1 || found.empty())
        return 0;
    for (entity_index step : found)
        if (entity_table[step].virtual_base)
            return 0;
    expression_meaning am;
    am.type = qualified_type::make(type_table.pointer_to(x.type), cv_none);
    am.category = value_category::prvalue;
    am.evaluation = constness::unknown;
    uint32_t node =
        expression_node(semantic_node::Kind::address, am, at, variable_node);
    for (size_t i = 0; i < found.size(); i++) {
        if (i + 1 == found.size())
            am.type = t;
        else
            am.type = qualified_type::make(
                type_table.pointer_to(qualified_type::make(
                    entity_table[found[i]].type.unqualified(),
                    pointer.operand.cv())),
                cv_none);
        node = expression_node(
            semantic_node::Kind::conversion, am, at, node, 0,
            static_cast<uint8_t>(conversion_kind::derived_to_base));
        semantics[node].set_entity_b(found[i]);
    }
    return node;
}

/*
 * [expr.const]/13: a constant pointer as a tree: the address of an object
 * of static storage duration as the analysis writes it (`&x`, `a + i`, a
 * string literal's array decayed, null), which lowering emits as data.
 * 0: a pointer no such tree names (into a local, past the end, of another
 * type than the object's).
 */
uint32_t semantic_analysis::pointer_tree(const constant_evaluation &state,
                                         qualified_type t,
                                         const constant_value &v,
                                         token_index at)
{
    expression_meaning m;
    m.type = qualified_type::make(t.unqualified(), cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::unknown;
    const struct type pointer = type_table[t.unqualified()];
    if (pointer.kind != type::Kind::pointer)
        return 0;
    if (!v.count)
        return expression_node(semantic_node::Kind::zero, m, at);
    if (v.extent && v.base == UINT32_MAX)
        return 0;
    qualified_type pointee = pointer.operand;
    const struct type pointee_record = type_table[pointee.unqualified()];
    bool void_pointer = pointee_record.kind == type::Kind::fundamental &&
                        pointee_record.fundamental == fundamental_type::void_;
    auto entity_object = [&](entity_index e, qualified_type &type) -> uint32_t {
        const entity &x = entity_table[e];
        if (x.kind != entity::Kind::variable || x.automatic ||
            x.nonstatic_member || x.gnu_flags.has(GnuFlag::weak) ||
            x.c11_thread_local)
            return 0;
        type = x.type;
        expression_meaning em;
        em.type = x.type;
        em.category = value_category::lvalue;
        em.entity = e;
        return expression_node(semantic_node::Kind::entity, em, at, e.index());
    };
    uint32_t base_node = 0;
    qualified_type base_type;
    uint32_t index = 0;
    if (!(v.first & element_place)) {
        /* a single object: the variable itself */
        if (v.first >= state.objects.size() || v.extent)
            return 0;
        const constant_evaluation::object &o = state.objects[v.first];
        /* a designated member of a static object: the tree of its address
           when it is a pointer of the type asked for, or converted to
           cv void* ([conv.ptr]/2) */
        if (o.static_part && o.tree) {
            if (semantics[o.tree].type.unqualified() == t.unqualified())
                return o.tree;
            /* [conv.qual]: the same pointee type, more cv-qualified (the
               designated member's address was made for the glvalue without
               its cv-qualification) */
            {
                const struct type &held =
                    type_table[semantics[o.tree].type.unqualified()];
                if (held.kind == type::Kind::pointer &&
                    held.operand.unqualified() == pointee.unqualified())
                    return expression_node(
                        semantic_node::Kind::conversion, m, at, o.tree, 0,
                        static_cast<uint8_t>(conversion_kind::pointer));
            }
            if (void_pointer)
                return expression_node(
                    semantic_node::Kind::conversion, m, at, o.tree, 0,
                    static_cast<uint8_t>(conversion_kind::pointer));
        }
        /* [ext:clang_source_location] __builtin_source_location()'s
           object */
        if ((o.source_location || o.extended_static) && o.tree &&
            semantics[o.tree].type.unqualified() == t.unqualified())
            return o.tree;
        /* the variable under initialization: `this` in its constructor */
        if (initialized_static_object(state, v.first)) {
            base_node = entity_object(state.initialized_variable, base_type);
            if (!base_node)
                return 0;
            if (base_type.unqualified() != pointee.unqualified())
                return empty_base_pointer_tree(t, state.initialized_variable,
                                               base_node, at);
            return expression_node(semantic_node::Kind::address, m, at,
                                   base_node);
        }
        if (!o.entity || o.frame)
            return 0;
        /* [conv.func]/1: a function's address (a lambda's __invoke, which
           no expression of the initializer names) */
        const entity &named = entity_table[o.entity];
        if (named.kind == entity::Kind::function) {
            if (named.nonstatic_member ||
                named.type.unqualified() != pointee.unqualified())
                return 0;
            expression_meaning fm;
            fm.type = named.type;
            fm.category = value_category::lvalue;
            fm.entity = o.entity;
            uint32_t function = expression_node(semantic_node::Kind::entity, fm,
                                                at, o.entity.index());
            return expression_node(
                semantic_node::Kind::conversion, m, at, function, 0,
                static_cast<uint8_t>(conversion_kind::function_to_pointer));
        }
        base_node = entity_object(o.entity, base_type);
        if (!base_node)
            return 0;
        if (base_type.unqualified() == pointee.unqualified()) {
            expression_meaning am = m;
            return expression_node(semantic_node::Kind::address, am, at,
                                   base_node);
        }
        /* [conv.ptr]/2: a pointer to an object type converted to cv void* */
        if (void_pointer) {
            expression_meaning am = m;
            am.type =
                qualified_type::make(type_table.pointer_to(base_type), cv_none);
            uint32_t addr = expression_node(semantic_node::Kind::address, am,
                                            at, base_node);
            return expression_node(
                semantic_node::Kind::conversion, m, at, addr, 0,
                static_cast<uint8_t>(conversion_kind::pointer));
        }
        return 0;
    }
    /* [expr.const]/13: a member (or a member's member) of a variable of
       static storage duration, its value known (a constexpr variable's
       VectorOf(kFields) through a constructor's parameter) */
    if (!v.extent) {
        qualified_type found;
        uint32_t lvalue = static_subobject_tree(state, v.first & ~element_place,
                                                UINT32_MAX, 0, found, at);
        if (!lvalue)
            return 0;
        expression_meaning am = m;
        am.type = qualified_type::make(type_table.pointer_to(found), cv_none);
        uint32_t addr =
            expression_node(semantic_node::Kind::address, am, at, lvalue);
        if (found.unqualified() == pointee.unqualified())
            return addr;
        /* [conv.ptr]/2: converted to cv void* */
        if (void_pointer)
            return expression_node(
                semantic_node::Kind::conversion, m, at, addr, 0,
                static_cast<uint8_t>(conversion_kind::pointer));
        return 0;
    }
    /* an element of the array a variable is or a string literal makes */
    index = static_cast<uint32_t>(v.offset);
    /* ... of an array whose elements the evaluation does not hold: a
       declared or non-constexpr variable, or a designated array member of
       one (the tree of its address), [expr.const]/13 */
    if (v.base >= opaque_array_base && v.base < unknown_bound_base) {
        const constant_evaluation::object &o =
            state.objects[v.base - opaque_array_base];
        qualified_type array_type;
        if (o.frame)
            return 0;
        if (o.static_part && o.tree) {
            const struct type &held =
                type_table[semantics[o.tree].type.unqualified()];
            if (held.kind != type::Kind::pointer)
                return 0;
            array_type = held.operand;
            expression_meaning lm;
            lm.type = array_type;
            lm.category = value_category::lvalue;
            base_node = expression_node(semantic_node::Kind::indirection, lm,
                                        at, o.tree);
        } else if (o.entity) {
            base_node = entity_object(o.entity, array_type);
        }
        if (!base_node ||
            type_table[array_type.unqualified()].kind != type::Kind::array ||
            type_table[array_type.unqualified()].operand.unqualified() !=
                pointee.unqualified())
            return 0;
        return array_element_pointer(m, base_node, index, at);
    }
    for (size_t i = 0; i < state.objects.size(); i++) {
        const constant_evaluation::object &o = state.objects[i];
        if (o.frame || o.value.kind != constant_value::Kind::array ||
            o.value.first != v.base || o.value.count != v.extent)
            continue;
        qualified_type array_type;
        if (o.literal) {
            token_index literal_at = 0;
            for (size_t j = 0; j < state.literals.size(); j++)
                if (state.literals[j].object == i)
                    literal_at = state.literals[j].at;
            if (!literal_at)
                return 0;
            array_type = qualified_type::make(
                type_table.array_of(pointee, v.extent), cv_none);
            expression_meaning lm;
            lm.type = array_type;
            lm.category = value_category::lvalue;
            base_node = expression_node(semantic_node::Kind::string_literal, lm,
                                        literal_at);
        } else if (o.entity) {
            base_node = entity_object(o.entity, array_type);
            if (!base_node ||
                type_table[array_type.unqualified()].kind !=
                    type::Kind::array ||
                type_table[array_type.unqualified()].operand.unqualified() !=
                    pointee.unqualified())
                return 0;
        } else {
            return 0;
        }
        return array_element_pointer(m, base_node, index, at);
    }
    /* ... or an array member of one (std::array's elements, its data()) */
    qualified_type array_type;
    base_node = static_subobject_tree(state, UINT32_MAX, v.base, v.extent,
                                      array_type, at);
    if (!base_node ||
        type_table[array_type.unqualified()].kind != type::Kind::array ||
        type_table[array_type.unqualified()].operand.unqualified() !=
            pointee.unqualified())
        return 0;
    return array_element_pointer(m, base_node, index, at);
}

/* the pointer of meaning m to element index of the array lvalue array:
   the array decayed, plus the index */
uint32_t semantic_analysis::array_element_pointer(const expression_meaning &m,
                                                  uint32_t array,
                                                  uint32_t index,
                                                  token_index at)
{
    expression_meaning dm = m;
    uint32_t decayed = expression_node(
        semantic_node::Kind::conversion, dm, at, array, 0,
        static_cast<uint8_t>(conversion_kind::array_to_pointer));
    if (!index)
        return decayed;
    expression_meaning cm;
    cm.type = qualified_type::make(
        type_table.fundamental(fundamental_type::long_int), cv_none);
    cm.category = value_category::prvalue;
    cm.evaluation = constness::constant;
    cm.value = index;
    uint32_t offset = expression_node(semantic_node::Kind::constant, cm, at);
    return expression_node(
        semantic_node::Kind::binary, m, at, decayed, offset,
        static_cast<uint8_t>(preprocessing_op_or_punc::PLUS));
}

/* [expr.const]/13: the lvalue tree of a subobject of a variable of static
   storage duration whose value the evaluation holds: the member at
   elements[element], or (element UINT32_MAX) the array member whose
   elements are elements[array_first .. + array_count); its type in type.
   0 if no such variable has it */
uint32_t semantic_analysis::static_subobject_tree(
    const constant_evaluation &state, uint32_t element, uint32_t array_first,
    uint64_t array_count, qualified_type &type, token_index at)
{
    for (size_t i = 0; i < state.objects.size(); i++) {
        const constant_evaluation::object &o = state.objects[i];
        /* (the variable under initialization is the first object: a
           member referring to another member of it) */
        entity_index named = o.entity;
        if (!named && i == 0)
            named = state.initialized_variable;
        if (o.frame || !named)
            continue;
        const entity &x = entity_table[named];
        if (x.kind != entity::Kind::variable || x.automatic ||
            x.nonstatic_member || x.gnu_flags.has(GnuFlag::weak) ||
            x.c11_thread_local)
            continue;
        /* a class variable, or an array of classes, element by element (an
           element evaluated by itself has no name here) */
        const struct type whole = type_table[x.type.unqualified()];
        bool elements = whole.kind == type::Kind::array &&
                        o.value.kind == constant_value::Kind::array;
        if (!elements && (whole.kind != type::Kind::class_type ||
                          o.value.kind != constant_value::Kind::class_object))
            continue;
        expression_meaning em;
        em.type = x.type;
        em.category = value_category::lvalue;
        em.entity = named;
        uint32_t variable =
            expression_node(semantic_node::Kind::entity, em, at, named.index());
        /* whether the value has the part sought, asked before any node is
           made: an element that has not makes none */
        auto has = [&](auto &self, const constant_value &value,
                       uint32_t depth) -> bool {
            if (element == UINT32_MAX &&
                value.kind == constant_value::Kind::array &&
                value.first == array_first && value.count == array_count)
                return true;
            if (depth > 64 ||
                (value.kind != constant_value::Kind::array &&
                 value.kind != constant_value::Kind::class_object))
                return false;
            if (element >= value.first && element - value.first < value.count)
                return true;
            for (uint32_t k = 0;
                 k < value.count && value.first + k < state.elements.size();
                 k++)
                if (self(self, state.elements[value.first + k], depth + 1))
                    return true;
            return false;
        };
        /* (arrays of arrays: each element's lvalue in turn) */
        auto search = [&](auto &self, const constant_value &value,
                          qualified_type t, uint32_t object) -> uint32_t {
            const struct type record = type_table[t.unqualified()];
            if (record.kind != type::Kind::array)
                return subobject_tree(state, value, t, object, element,
                                      array_first, array_count, type, at, 0);
            for (uint32_t k = 0;
                 k < value.count && value.first + k < state.elements.size();
                 k++) {
                if (!has(has, state.elements[value.first + k], 0))
                    continue;
                expression_meaning pm;
                pm.type = qualified_type::make(
                    type_table.pointer_to(record.operand), cv_none);
                pm.category = value_category::prvalue;
                pm.evaluation = constness::unknown;
                uint32_t pointer = array_element_pointer(pm, object, k, at);
                expression_meaning lm;
                lm.type = record.operand;
                lm.category = value_category::lvalue;
                uint32_t one = expression_node(semantic_node::Kind::indirection,
                                               lm, at, pointer);
                if (uint32_t found = self(self, state.elements[value.first + k],
                                          record.operand, one))
                    return found;
            }
            return 0;
        };
        uint32_t found = search(search, o.value, x.type, variable);
        if (found)
            return found;
    }
    return 0;
}

/* static_subobject_tree's search in the class value whole of type t, which
   the lvalue tree object designates */
uint32_t semantic_analysis::subobject_tree(
    const constant_evaluation &state, const constant_value &whole,
    qualified_type t, uint32_t object, uint32_t element, uint32_t array_first,
    uint64_t array_count, qualified_type &type, token_index at, uint32_t depth)
{
    if (depth > 64 || whole.kind != constant_value::Kind::class_object)
        return 0;
    const entity &k = entity_table[whole.designator];
    for (uint32_t i = 0; i < k.member_count && i < whole.count; i++) {
        entity_index member = class_members[k.first_member + i];
        const entity &me = entity_table[member];
        type::Kind mk = type_table[me.type.unqualified()].kind;
        /* (a reference designates another object; an empty base has no
           member to name) */
        if (mk == type::Kind::lvalue_reference ||
            mk == type::Kind::rvalue_reference || me.field == UINT32_MAX)
            continue;
        uint32_t place = whole.first + i;
        if (place >= state.elements.size())
            return 0;
        const constant_value &value = state.elements[place];
        bool here = place == element;
        bool array_here = element == UINT32_MAX &&
                          value.kind == constant_value::Kind::array &&
                          value.first == array_first &&
                          value.count == array_count;
        bool inside = value.kind == constant_value::Kind::class_object;
        if (!here && !array_here && !inside)
            continue;
        expression_meaning mm;
        mm.type = add_cv(me.type, t.cv());
        mm.category = value_category::lvalue;
        mm.evaluation = constness::unknown;
        uint32_t member_tree = expression_node(semantic_node::Kind::member, mm,
                                               at, object, member.index());
        if (here || array_here) {
            type = mm.type;
            return member_tree;
        }
        uint32_t found =
            subobject_tree(state, value, mm.type, member_tree, element,
                           array_first, array_count, type, at, depth + 1);
        if (found)
            return found;
    }
    return 0;
}

/* [dcl.init]/7.2: the initializer list of array type t whose every element
   is the constant element, 0 if too long to write out */
uint32_t semantic_analysis::repeated_value(qualified_type t, uint32_t element,
                                           token_index at)
{
    constexpr uint64_t longest = 4096;
    const struct type array = type_table[t.unqualified()];
    if (array.kind != type::Kind::array)
        return element;
    if (array.bound > longest)
        return 0;
    uint32_t one = repeated_value(array.operand, element, at);
    if (!one)
        return 0;
    owned_array<uint32_t> elements;
    for (uint64_t i = 0; i < array.bound; i++)
        elements.append(one);
    expression_meaning m;
    m.type = qualified_type::make(t.unqualified(), cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::constant;
    uint32_t node =
        expression_node(semantic_node::Kind::initializer_list, m, at);
    semantics.set_list(node, {elements.data(), elements.size()});
    return node;
}

uint32_t semantic_analysis::value_tree(const constant_evaluation &state,
                                       qualified_type t,
                                       const constant_value &v, token_index at)
{
    /* [ext:clang_atomic] _Atomic(T) holds a T's value */
    if (type_table[t.unqualified()].kind == type::Kind::atomic)
        return value_tree(state, type_table[t.unqualified()].operand, v, at);
    expression_meaning m;
    m.type = qualified_type::make(t.unqualified(), cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::constant;
    /* [ext:clang_atomic] an _Atomic(T) object holds its T value as data */
    if (type_table[t.unqualified()].kind == type::Kind::atomic)
        return value_tree(state, type_table[t.unqualified()].operand, v, at);
    if (is_value(v)) {
        fundamental_type f = evaluated_type(t);
        if (f == fundamental_type::none)
            return 0;
        /* [basic.start.static]/2: a 128-bit integer value that 64 bits do
           not hold, built as ((unsigned __int128)high << 64) | low so
           constant_initializer and C fold it as data */
        if (!value_kept_exactly(t, v)) {
            if (v.kind != constant_value::Kind::integer || !wide_integer(f))
                return 0;
            qualified_type u128 = qualified_type::make(
                type_table.fundamental(fundamental_type::unsigned_int128),
                cv_none);
            qualified_type ull = qualified_type::make(
                type_table.fundamental(
                    fundamental_type::unsigned_long_long_int),
                cv_none);
            qualified_type int_t = qualified_type::make(
                type_table.fundamental(fundamental_type::int_), cv_none);
            auto int_node = [&](qualified_type nt, uint64_t bits) {
                expression_meaning nm = m;
                nm.type = nt;
                nm.value = bits;
                return expression_node(semantic_node::Kind::constant, nm, at);
            };
            auto cast_node = [&](qualified_type nt, uint32_t operand) {
                expression_meaning nm = m;
                nm.type = nt;
                return expression_node(
                    semantic_node::Kind::conversion, nm, at, operand, 0,
                    static_cast<uint8_t>(conversion_kind::integral));
            };
            auto bin_node = [&](uint32_t lhs, uint32_t rhs,
                                preprocessing_op_or_punc op) {
                expression_meaning nm = m;
                nm.type = u128;
                return expression_node(semantic_node::Kind::binary, nm, at, lhs,
                                       rhs, static_cast<uint8_t>(op));
            };
            uint32_t high = cast_node(
                u128, int_node(ull, static_cast<uint64_t>(v.integer >> 64)));
            uint32_t shifted = bin_node(high, int_node(int_t, 64),
                                        preprocessing_op_or_punc::LESS_LESS);
            uint32_t low = cast_node(
                u128, int_node(ull, static_cast<uint64_t>(v.integer)));
            uint32_t combined =
                bin_node(shifted, low, preprocessing_op_or_punc::BAR);
            if (m.type.unqualified() == u128.unqualified())
                return combined;
            return cast_node(m.type, combined);
        }
        m.value = kept_of(f, v);
        return expression_node(semantic_node::Kind::constant, m, at);
    }
    if (v.kind == constant_value::Kind::pointer) {
        type::Kind tk = type_table[t.unqualified()].kind;
        if (tk == type::Kind::lvalue_reference ||
            tk == type::Kind::rvalue_reference) {
            if (!v.count)
                return 0;
            return reference_tree(state, t, v, at);
        }
        return pointer_tree(state, t, v, at);
    }
    /* &C::m as written (the null member pointer value has no such tree:
       the initializer as written is lowered) */
    if (v.kind == constant_value::Kind::member_pointer) {
        if (!v.designator)
            return 0;
        entity_index target = type_table[t.unqualified()].entity;
        entity_index owner = entity_table[v.designator].enclosing;
        if (target == owner)
            return expression_node(semantic_node::Kind::member_pointer, m, at,
                                   v.designator.index());
        /* [conv.mem]/2, [expr.static.cast]/12: one converted to a base's
           or derived class's member pointer, &M::m converted along the
           path ([abi:data-member-pointers]: the offsets of its steps) */
        if (!target)
            return 0;
        bool to_base = base_subobjects(owner, target) == 1;
        entity_index derived = owner, base = target;
        if (!to_base) {
            if (base_subobjects(target, owner) != 1)
                return 0;
            derived = target;
            base = owner;
        }
        owned_array<entity_index> steps;
        if (accessible_path(at, derived, base, false, "conv.mem", steps) !=
            analysis_result::well_formed)
            return 0;
        uint64_t offset = 0;
        for (entity_index step : steps)
            offset += entity_table[step].details().offset;
        expression_meaning written = m;
        written.type = qualified_type::make(
            type_table.pointer_to_member(owner,
                                         type_table[t.unqualified()].operand),
            cv_none);
        uint32_t member = expression_node(semantic_node::Kind::member_pointer,
                                          written, at, v.designator.index());
        conversion_kind kind = conversion_kind::member_pointer_to_derived;
        if (to_base)
            kind = conversion_kind::member_pointer_to_base;
        uint32_t converted_node =
            expression_node(semantic_node::Kind::conversion, m, at, member, 0,
                            static_cast<uint8_t>(kind));
        semantics[converted_node].value = offset;
        return converted_node;
    }
    /* [class.union]/2: the active member's value, in a list that names the
       member; none active: zero ([basic.start.static]/2) */
    if (v.kind == constant_value::Kind::union_object) {
        if (!v.member)
            return expression_node(semantic_node::Kind::zero, m, at);
        uint32_t held = value_tree(state, entity_table[v.member].type,
                                   state.elements[v.first], at);
        if (!held)
            return 0;
        uint32_t list = expression_node(semantic_node::Kind::initializer_list,
                                        m, at, v.member.index());
        semantics.set_list(list, {&held, 1});
        return list;
    }
    if (v.kind != constant_value::Kind::array &&
        v.kind != constant_value::Kind::class_object)
        return 0;
    const struct type record = type_table[t.unqualified()];
    owned_array<uint32_t> elements;
    for (uint32_t i = 0; i < v.count; i++) {
        qualified_type et = record.operand;
        if (v.kind == constant_value::Kind::class_object) {
            const entity &x = entity_table[v.designator];
            et = entity_table[class_members[x.first_member + i]].type;
        }
        uint32_t e = value_tree(state, et, state.elements[v.first + i], at);
        if (!e)
            return 0;
        elements.append(e);
    }
    if (record.kind == type::Kind::complex && elements.size() == 2)
        return expression_node(semantic_node::Kind::complex_value, m, at,
                               elements[0], elements[1]);
    uint32_t node =
        expression_node(semantic_node::Kind::initializer_list, m, at);
    semantics.set_list(node, {elements.data(), elements.size()});
    return node;
}

/* a condition ([stmt.pre]/1): an expression or a declaration whose
   variable's value is converted to bool, or a switch's promoted type */
constness semantic_analysis::evaluate_condition(constant_evaluation &state,
                                                uint32_t node,
                                                constant_value &v)
{
    constness c;
    if (semantics[node].kind == semantic_node::Kind::condition_declaration) {
        bool returned = false;
        c = evaluate_statement(state, semantics[node].a, returned, v);
        if (c != constness::constant)
            return c;
        node = semantics[node].b;
    }
    c = evaluate_node(state, node, v);
    if (c != constness::constant)
        return c;
    if (v.kind != constant_value::Kind::integer)
        return CONST_UNKNOWN;
    return constness::constant;
}

uint32_t semantic_analysis::switch_target(uint32_t node, uint64_t value,
                                          bool &found) const
{
    if (!node)
        return 0;
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const semantic_node x = semantics[node];
    uint32_t target = 0, other = 0;
    switch (x.kind) {
    case semantic_node::Kind::block:
    case semantic_node::Kind::declarations: {
        checked_span<const uint32_t> items = semantics.items(x.first);
        for (uint32_t i = 0; i < x.count && !found; i++) {
            other = switch_target(items[i], value, found);
            if (other && (found || !target))
                target = other;
        }
        return target;
    }
    case semantic_node::Kind::case_label:
        if (x.value == value) {
            found = true;
            return node;
        }
        return switch_target(x.a, value, found);
    case semantic_node::Kind::default_label:
        target = switch_target(x.a, value, found);
        if (found)
            return target;
        return node;
    case semantic_node::Kind::identifier_label:
    case semantic_node::Kind::do_statement:
        return switch_target(x.a, value, found);
    case semantic_node::Kind::while_statement:
        return switch_target(x.b, value, found);
    case semantic_node::Kind::for_statement:
        return switch_target(x.d, value, found);
    case semantic_node::Kind::if_statement:
        target = switch_target(x.b, value, found);
        if (found)
            return target;
        other = switch_target(x.c, value, found);
        if (other && (found || !target))
            target = other;
        return target;
    /* a nested switch statement's labels are its own */
    default:
        return 0;
    }
}

/*
 * [stmt.stmt] as the evaluation runs a constexpr function's body:
 * returned is set by a return statement ([stmt.return]/2), with its value
 * in result.  [dcl.constexpr]/3.5 lists what the body may not contain; the
 * rest runs as the abstract machine does.  Objects declared in a block or
 * a statement's condition end with it ([basic.stc.auto]/1).
 */
constness semantic_analysis::evaluate_statement(constant_evaluation &state,
                                                uint32_t node, bool &returned,
                                                constant_value &result)
{
    returned = false;
    if (++state.full_expressions > constant_full_expression_limit)
        return CONST_UNKNOWN;
    const semantic_node x = semantics[node];
    constness c = constness::constant;
    size_t saved = state.objects.size();
    size_t saved_elements = state.elements.size();
    /* [stmt.switch]/5: control passes to the label: the statements before
       it are not executed; the declarations among them still declare
       their variables ([stmt.dcl]/2 rules out jumping past an
       initialization) */
    if (state.seek) {
        switch (x.kind) {
        case semantic_node::Kind::block:
        case semantic_node::Kind::declarations:
        case semantic_node::Kind::declaration_statement:
            break;
        case semantic_node::Kind::case_label:
        case semantic_node::Kind::default_label:
        case semantic_node::Kind::identifier_label:
            if (node == state.seek)
                state.seek = 0;
            return evaluate_statement(state, x.a, returned, result);
        /* [stmt.switch]/5: a label inside a selection or iteration
           statement (Duff's device): the statement entered at its
           substatement, below */
        case semantic_node::Kind::if_statement:
        case semantic_node::Kind::while_statement:
        case semantic_node::Kind::do_statement:
        case semantic_node::Kind::for_statement:
            break;
        default:
            return c;
        }
    }
    switch (x.kind) {
    case semantic_node::Kind::null_statement:
        return c;
    case semantic_node::Kind::assume_statement: {
        /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/2): "If the converted expression would evaluate
           to false at the point where the assume-attribute appears, the
           behavior is undefined": not a constant expression
           ([expr.const]/5.8).  An expression the evaluation cannot follow
           is an assumption not checked (code never evaluates it) */
        if (tokens.files.behavior.microsoft_compatibility)
            /* [impl.clang] clang does not check assumptions in
               -fms-compatibility mode (MSVC's __assume does not) */
            return constness::constant;
        constant_value value;
        c = evaluate_condition(state, x.a, value);
        if (c == constness::constant && value.integer == 0)
            return CONST_NOT_CONSTANT_NOTE(rule_note::assumption_false);
        return constness::constant;
    }
    case semantic_node::Kind::block:
    case semantic_node::Kind::declarations: {
        checked_span<const uint32_t> items = semantics.items(x.first);
        for (uint32_t i = 0; i < x.count; i++) {
            c = evaluate_statement(state, items[i], returned, result);
            if (c != constness::constant || returned || state.jump != jump_none)
                break;
        }
        /* a declarations node's variables are in the enclosing block */
        if (x.kind == semantic_node::Kind::block)
            return leave_scope(state, saved, saved_elements, returned, result,
                               c);
        return c;
    }
    case semantic_node::Kind::expression_statement: {
        constant_value discarded;
        /* [class.temporary]/4: a discarded prvalue of a class type with a
           destructor is a temporary destroyed at once: not run yet */
        qualified_type destroyed;
        bool in_place = semantics[x.a].kind == semantic_node::Kind::construct &&
                        semantics[x.a].a;
        size_t mark = state.destructions.size();
        state.temporaries_ok++;
        if (!in_place && semantics[x.a].category == value_category::prvalue &&
            element_destructor(semantics[x.a].type, destroyed)) {
            /* the temporary is made, then destroyed at the semicolon */
            c = evaluate_node(state, x.a, discarded);
            if (c == constness::constant && is_object_value(discarded)) {
                constant_evaluation::object o;
                o.frame = state.frame;
                o.value = discarded;
                append_object(state, o);
                add_destroyed(state, semantics[x.a].type);
            } else if (c == constness::constant) {
                c = CONST_UNKNOWN;
            }
        } else {
            c = evaluate_node(state, x.a, discarded);
        }
        state.temporaries_ok--;
        return end_full_expression(state, mark, c, result);
    }
    case semantic_node::Kind::declaration_statement: {
        const entity &e = entity_table[x.entity_a()];
        /* [dcl.constexpr]/3.5.3: "a definition of a variable of non-literal
           type or of static or thread storage duration" may not be in the
           body; references and objects of other types: not modelled */
        /* [expr.const]/5.2 (C++23): "control flow that passes through a
           declaration of a block variable with static or thread storage
           duration, unless that variable is usable in constant
           expressions" */
        /* (closure.7's `static int s;` in a generic lambda's call
           operator: no specialization of it is constexpr, its call is
           none, [expr.prim.lambda.closure]/4, [expr.const]/5.2) */
        if (!e.automatic) {
            /* (usable: its value is read as any such variable's; a
               constexpr variable's declaration is ill-formed otherwise) */
            if ((e.usable == constness::constant || e.constexpr_) &&
                !e.unusable_initializer)
                return constness::constant;
            if (state.potential)
                return CONST_NOT_CONSTANT;
            if (e.usable == constness::not_constant || e.unusable_initializer) {
                if (e.c11_thread_local)
                    return CONST_NOT_CONSTANT_NOTE(
                        rule_note::thread_local_definition);
                return CONST_NOT_CONSTANT_NOTE(rule_note::static_definition);
            }
            return CONST_UNKNOWN;
        }
        /* [basic.scope.pdecl]/1: the variable is in scope in its own
           initializer */
        constant_evaluation::object o;
        o.entity = x.entity_a();
        o.frame = state.frame;
        auto index = static_cast<uint32_t>(state.objects.size());
        append_object(state, o);
        uint32_t init = x.b;
        if (state.seek)
            init = 0;
        size_t mark = state.destructions.size();
        state.temporaries_ok++;
        c = evaluate_initialization(state, e.type, init, false, index);
        state.temporaries_ok--;
        c = end_full_expression(state, mark, c, result);
        /* [stmt.dcl]/2: "Variables with automatic storage duration are
           destroyed when the block is left, in reverse order of their
           declaration" */
        qualified_type destroyed;
        if (c == constness::constant && !state.seek &&
            element_destructor(e.type, destroyed))
            add_destroyed(state, e.type, index);
        return c;
    }
    case semantic_node::Kind::if_statement: {
        /* entered at a label in one of its substatements: the condition
           is not evaluated, the init-statement only declares its
           variables (the seek runs it as such) */
        if (state.seek) {
            if (x.d)
                c = evaluate_statement(state, x.d, returned, result);
            if (c == constness::constant)
                c = evaluate_statement(state, x.b, returned, result);
            if (c == constness::constant && state.seek && x.c)
                c = evaluate_statement(state, x.c, returned, result);
            return leave_scope(state, saved, saved_elements, returned, result,
                               c);
        }
        if (x.d) {
            c = evaluate_statement(state, x.d, returned, result);
            if (c != constness::constant)
                return c;
        }
        constant_value value;
        if (x.op == 2) {
            /* if consteval: as __builtin_is_constant_evaluated() */
            if (state.potential || state.any_expression)
                return CONST_UNKNOWN;
            c = constness::constant;
            value.kind = constant_value::Kind::integer;
            value.integer = 1;
            if (state.not_manifest)
                value.integer = 0;
        } else {
            c = evaluate_condition(state, x.a, value);
        }
        if (c == constness::constant) {
            if (value.integer != 0 && x.b)
                c = evaluate_statement(state, x.b, returned, result);
            else if (value.integer == 0 && x.c)
                c = evaluate_statement(state, x.c, returned, result);
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    case semantic_node::Kind::while_statement:
    case semantic_node::Kind::do_statement:
    case semantic_node::Kind::for_statement: {
        uint32_t condition = x.a, body = x.b, expression = 0;
        /* [stmt.do]/2: "The test takes place after each execution of the
           statement." */
        bool skip_test = false;
        /* entered at a label in its body: the first test (and a for
           statement's init-statement) is passed over */
        bool entered = state.seek != 0;
        if (x.kind == semantic_node::Kind::do_statement) {
            condition = x.b;
            body = x.a;
            skip_test = true;
        } else if (x.kind == semantic_node::Kind::for_statement) {
            condition = x.b;
            body = x.d;
            expression = x.c;
            /* (entered: it only declares, in the seek) */
            if (x.a) {
                c = evaluate_statement(state, x.a, returned, result);
                if (c != constness::constant)
                    return c;
            }
        }
        if (entered)
            skip_test = true;
        size_t iteration = state.objects.size();
        size_t iteration_elements = state.elements.size();
        for (;;) {
            if (condition && !skip_test) {
                constant_value value;
                c = evaluate_condition(state, condition, value);
                if (c != constness::constant || value.integer == 0)
                    break;
            }
            skip_test = false;
            c = evaluate_statement(state, body, returned, result);
            c = leave_scope(state, iteration, iteration_elements, returned,
                            result, c);
            /* (the label is not in this body: the switch's seek goes on) */
            if (c != constness::constant || returned || state.seek)
                break;
            uint8_t jump = state.jump;
            state.jump = jump_none;
            if (jump == jump_break)
                break;
            if (expression) {
                constant_value discarded;
                c = evaluate_node(state, expression, discarded);
                if (c != constness::constant)
                    break;
            }
            if (++state.full_expressions > constant_full_expression_limit) {
                c = CONST_UNKNOWN;
                break;
            }
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    case semantic_node::Kind::array_loop:
        for (uint64_t i = 0; i < x.value; i++) {
            uint64_t index = i;
            if (x.b)
                index = x.value - 1 - i;
            state.array_indexes.append(index);
            c = evaluate_statement(state, x.a, returned, result);
            state.array_indexes.resize(state.array_indexes.size() - 1);
            if (c != constness::constant || returned || state.jump != jump_none)
                break;
            if (++state.full_expressions > constant_full_expression_limit) {
                c = CONST_UNKNOWN;
                break;
            }
        }
        return c;
    case semantic_node::Kind::break_statement:
        state.jump = jump_break;
        return c;
    case semantic_node::Kind::continue_statement:
        state.jump = jump_continue;
        return c;
    case semantic_node::Kind::return_statement:
        result = constant_value();
        if (x.a) {
            size_t mark = state.destructions.size();
            state.temporaries_ok++;
            c = evaluate_node(state, x.a, result);
            state.temporaries_ok--;
            c = end_full_expression(state, mark, c, result);
        }
        returned = true;
        return c;
    case semantic_node::Kind::identifier_label:
    case semantic_node::Kind::case_label:
    case semantic_node::Kind::default_label:
        return evaluate_statement(state, x.a, returned, result);
    case semantic_node::Kind::switch_statement: {
        if (x.d) {
            c = evaluate_statement(state, x.d, returned, result);
            if (c != constness::constant)
                return c;
        }
        constant_value value;
        c = evaluate_condition(state, x.a, value);
        uint32_t condition = x.a;
        if (semantics[condition].kind ==
            semantic_node::Kind::condition_declaration)
            condition = semantics[condition].b;
        fundamental_type t = evaluated_type(semantics[condition].type);
        if (c == constness::constant &&
            (t == fundamental_type::none || wide_integer(t)))
            c = constness::unknown;
        if (c == constness::constant) {
            /* [stmt.switch]/5: "If one of the case constants has the same
               value as the condition, control is passed to the statement
               following the matched case label.  If no case constant
               matches the condition, and if there is a default label,
               control passes to the statement labeled by the default
               label.  If no case matches and if there is no default then
               none of the statements in the switch is executed." */
            bool found = false;
            state.seek = switch_target(x.b, kept_of(t, value), found);
            if (state.seek)
                c = evaluate_statement(state, x.b, returned, result);
            /* a label inside a statement the seek passed over */
            if (state.seek)
                c = CONST_UNKNOWN;
            state.seek = 0;
            /* [stmt.break]/1: the break ends the switch */
            if (state.jump == jump_break)
                state.jump = jump_none;
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    /* [stmt.goto]: clang's evaluator has no goto: "subexpression not valid
       in a constant expression", whatever the language version; the check
       of a body for a potential constant expression does not count it */
    case semantic_node::Kind::goto_statement:
        if (state.potential)
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT;
    default:
        return CONST_UNKNOWN;
    }
}

constness semantic_analysis::potential_constant(uint32_t body)
{
    const semantic_node b = semantics[body];
    if (b.kind != semantic_node::Kind::function_body || b.b || b.c)
        return CONST_UNKNOWN;
    constant_evaluation state;
    state.potential = true;
    /* (the function whose body it is, while its definition is analysed) */
    if (function_state.active)
        state.function = function_state.function;
    state.frame = state.frames = 1;
    state.depth = 1;
    checked_span<const uint32_t> parameters = semantics.items(b.first);
    for (uint32_t i = 0; i < b.count; i++) {
        constant_evaluation::object o;
        o.entity = entity_index_in(parameters[i]);
        o.frame = state.frame;
        o.opaque = true;
        append_object(state, o);
    }
    bool returned = false;
    constant_value result;
    return evaluate_statement(state, b.a, returned, result);
}

/*
 * [impl.clang] diagnose_if's condition: the converted arguments evaluated in
 * the caller's frame and bound to the parameters (entities, 0 for one the
 * declaration did not name) of a frame of their own, as an invocation does
 * ([expr.call]/8), and the condition evaluated there.  Answers whether it
 * is a constant expression whose value is true; anything else (not constant,
 * not decided) is not "true", as clang's rule is ("a diagnose_if condition
 * that is not a constant expression is not diagnosed").
 */
semantic_analysis::ConditionAnswer semantic_analysis::condition_with_arguments(
    uint32_t condition, const entity_index *parameters, size_t parameter_count,
    const uint32_t *arguments)
{
    constant_evaluation state;
    state.reads_const = true;
    evaluation_trace.forget_refusal();
    owned_array<constant_value> values;
    owned_array<uint8_t> known;
    owned_array<uint8_t> not_constant;
    for (size_t i = 0; i < parameter_count; i++) {
        constant_value value;
        /* (an argument that is not constant is a parameter whose value the
           condition may not need: a read of it is not decided) */
        constness argument = constness::unknown;
        if (parameters[i])
            argument = evaluate_node(state, arguments[i], value);
        known.append(argument == constness::constant);
        /* [ext:gnu_attributes] a condition that cannot be constant
           evaluated with the call's arguments is not met: reading an
           argument that is not constant is */
        not_constant.append(argument == constness::not_constant);
        values.append(value);
    }
    uint32_t frame = state.frames + 1;
    for (size_t i = 0; i < parameter_count; i++) {
        if (!parameters[i])
            continue;
        constant_evaluation::object o;
        o.value = values[i];
        o.entity = parameters[i];
        o.frame = frame;
        o.opaque = !known[i];
        o.outside = not_constant[i] != 0;
        append_object(state, o);
    }
    state.frames = frame;
    state.frame = frame;
    /* (analysis folded the condition as not constant: it read parameters) */
    constness folded = semantics[condition].evaluation;
    semantics[condition].evaluation = constness::unknown;
    constant_value v;
    constness c = evaluate_node(state, condition, v);
    semantics[condition].evaluation = folded;
    /* [ext:gnu_attributes] a condition that needs the value of an argument
       that is no constant "cannot be constant evaluated": not satisfied */
    bool runtime_argument = false;
    for (uint8_t n : not_constant)
        runtime_argument = runtime_argument || n != 0;
    if (c == constness::unknown && !runtime_argument)
        return ConditionAnswer::unknown;
    if (c == constness::constant && v.kind == constant_value::Kind::integer &&
        v.integer != 0)
        return ConditionAnswer::holds;
    return ConditionAnswer::fails;
}

} // namespace cplusplus
