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
 * What it models: values of the integer types up to 128 bits, bool, the
 * unscoped and scoped enumerations, float, double and long double (a value
 * a double holds is a double; x87's and binary128's others are binary128
 * bits rounded to the format, Kind::LongDouble, computed with softfloat.h:
 * + - * /, comparisons, unary -, conversions); objects of those
 * types that are local variables and parameters of the invocations
 * (state.objects, one frame per invocation), and variables usable in
 * constant expressions (entity::usable); arrays, classes, references
 * (the pointer to the object they are bound to) and pointers into one
 * array (null, an element or one past the last: P + J, P - Q, comparisons,
 * ++, [], *), pointers to single objects (a one-element array,
 * [basic.compound]/3.3), to variables of static storage duration and to
 * string literals (one object each, which stays: [lex.string]/9), pointer
 * assignment and `p += n`.  Every other kind of node, type or statement
 * answers unsupported ([expr.const]): a reference to a temporary,
 * __float128.
 *
 * Inside an evaluation analysis's not_constant does not decide: it says an
 * assignment or a read of a local is not a constant expression on its own,
 * while [expr.const]/5.8 and /5.16 allow both for an object "whose
 * lifetime began within the evaluation of E".  Only the outermost node's
 * not_constant is taken as it is.
 */
#include "common/int128.h"
#include <array>
#include <bit>
#include <algorithm>
#include <math.h>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/sema/enum.h"
#include "common/span.h"
#include <math.h>
#include "common/checked-arithmetic.h"

namespace cplusplus
{

namespace
{

enum : uint8_t { JumpNone, JumpBreak, JumpContinue };

/* [expr.const]/3, /4: a reference bound to a variable of static storage
   duration is constant-initialized and potentially-constant, so usable in
   constant expressions (C++11 on; C++03's [expr.const]/1 has only const
   integral variables): the variable it designates, else none */
Optional<sema::Declared> usable_referent(const ImplementationDefinedBehavior &b,
                                         const Entity &e)
{
    if (e.kind != Entity::Kind::Variable ||
        !b.has(LanguageFeature::GeneralizedConstantExpressions))
        return {};
    return sema::current_analysis().declared_or_none(
        e.details().constant_referent);
}

/* [expr.const]/3: from C++11 a reference of static storage duration is
   potentially-constant whether constexpr or not, usable when its
   initializer is a constant expression (a member of a class template's
   specialization is left out: its initializer is instantiated later) */
bool potentially_constant_reference(const ImplementationDefinedBehavior &b,
                                    const Entity &e, const Entity &enclosing)
{
    return e.kind == Entity::Kind::Variable && !e.automatic && !e.constexpr_ &&
           b.has(LanguageFeature::GeneralizedConstantExpressions) &&
           !(enclosing.kind == Entity::Kind::ClassType &&
             enclosing.instantiation);
}

#define CONST_NOT_CONSTANT                                                     \
    (evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = false, Constness::NotConstant)
/* the same for a rule of [expr.const]/5 that clang applies as it is: the
   declaration that needs a constant expression is ill-formed (not one the
   analysis merely cannot follow) */
#define CONST_NOT_CONSTANT_RULE                                                \
    (evaluation_trace.rule_note = "",                                          \
     evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = true, Constness::NotConstant)
/* ... with the text of clang's note for it (the diagnostic of a static
   assertion that is not constant says which rule) */
#define CONST_NOT_CONSTANT_NOTE(text)                                          \
    (evaluation_trace.rule_note = text,                                        \
     evaluation_trace.not_constant_line = __LINE__,                            \
     evaluation_trace.not_constant_certain = true, Constness::NotConstant)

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
constexpr const char *read_reference_variable =
    "read of a variable of reference type is not allowed in an integral "
    "constant expression";
} // namespace rule_note

/* CONST_UNKNOWN for a read of the entity E whose value is unknown because
   of its own declaration: the refusal names that declaration */
#define CONST_UNKNOWN_HELD(e)                                                  \
    (CONST_UNKNOWN, evaluation_trace.unknown_holder = (e).holder.index(),      \
     Constness::Unknown)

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
     evaluation_trace.unknown_holder = NodeIndex(), Constness::Unknown)

/* a class or union object (not an array): the values whose members are
   elements of the evaluation */
bool is_object_value(const ConstantValue &v)
{
    return v.kind == ConstantValue::Kind::ClassObject ||
           v.kind == ConstantValue::Kind::UnionObject;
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
Constness opaque_access(Trace &evaluation_trace, const State &state,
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

bool is_value(const ConstantValue &v)
{
    return v.kind == ConstantValue::Kind::Integer ||
           v.kind == ConstantValue::Kind::Floating ||
           v.kind == ConstantValue::Kind::LongDouble;
}

/* the end of a scope ([basic.stc.auto]/1): its objects and their elements
   go */
/* evaluate_initialization's init for an element no initializer list
   gives: zero-initialized */
constexpr SemanticIndex zero_initializer{UINT32_MAX};

/* the same for an object that is zero-initialized whatever its
   constructors ([dcl.init]/6: each member, not a constructor's call),
   before a constructor runs on it ([dcl.init]/8.2, construct.op) */
constexpr SemanticIndex zero_fill{UINT32_MAX - 1};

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
constexpr uint64_t opaque_array_limit = 0xf0000000u;

/* the entity a part key numbers, none for an opaque element's key */
Optional<sema::Declared> part_entity(uint32_t key)
{
    if (key >= opaque_element_key)
        return {};
    return sema::current_analysis().declared_numbered(key);
}

/* ... which is a data member (or none) */
Optional<sema::Field> part_field(uint32_t key)
{
    Optional<sema::Declared> d = part_entity(key);
    if (!d)
        return {};
    return sema::current_analysis().as_field(d.value());
}

/* a read of an indeterminate value ([basic.indet]/2) or of a volatile
   object ([expr.const]/5.8): not constant, but the check of a body for a
   potential constant expression does not count it, [impl.clang] as clang does
   not */
template <class Trace, class state_type>
Constness undefined_value(Trace &evaluation_trace, const state_type &state)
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
                     const ConstantValue &result)
{
    if (returned &&
        (is_object_value(result) || result.kind == ConstantValue::Kind::Array))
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
    auto holds = [&](const ConstantValue &v) {
        if (v.kind != ConstantValue::Kind::Array &&
            v.kind != ConstantValue::Kind::ClassObject &&
            v.kind != ConstantValue::Kind::UnionObject)
            return;
        size_t end = static_cast<size_t>(v.first) + v.count;
        /* (a union holds the slots of all its members) */
        if (v.kind == ConstantValue::Kind::UnionObject)
            end = static_cast<size_t>(v.base) + v.extent;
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
    state.truncate_objects(objects);
    state.elements.resize(elements);
    state.element_read_only.resize(elements);
}

/* an integer type of 128 bits: expression_meaning keeps 64 bits, the
   evaluator's value all of them */
bool wide_integer(FundamentalType t)
{
    return t == FundamentalType::Int128 || t == FundamentalType::UnsignedInt128;
}

/* [basic.fundamental]/12: long double in a target whose format holds more
   than a double does (x87's 80 bits, binary128): its values are binary128
   bits rounded to the format's precision (ConstantValue::Kind::LongDouble)
   unless a double holds the value exactly (Kind::Floating) */
bool wide_long_double(const ImplementationDefinedBehavior &b, FundamentalType t)
{
    return t == FundamentalType::LongDouble &&
           b.long_double_fraction_bits != 52;
}

/* the exact value of a long double, as binary128 bits */
common::UInt128 long_double_bits_of(const ConstantValue &v)
{
    if (v.kind == ConstantValue::Kind::LongDouble)
        return v.integer;
    return floating_value_bits(v.floating);
}

/* a value of long double from its binary128 bits: Floating when a double
   holds it, the other kind (the analysis keeps 64 bits) when not */
ConstantValue long_double_value(common::UInt128 bits)
{
    ConstantValue r;
    r.floating = common::softfloat_to_double(bits);
    if (common::softfloat_of_double(r.floating) == bits) {
        r.kind = ConstantValue::Kind::Floating;
        return r;
    }
    r.kind = ConstantValue::Kind::LongDouble;
    r.integer = bits;
    return r;
}

/* [basic.fundamental]/12: long double's value bytes and their bits for the
   double d (the evaluator's long double), in the target's format by its
   fraction bits: 63 x87's 80-bit extended (10 bytes), 112 binary128, 52
   binary64; false: no such format */
bool long_double_encode(uint8_t fraction_bits, double d, common::UInt128 &bits,
                        uint32_t &value_bytes)
{
    auto b = std::bit_cast<uint64_t>(d);
    if (fraction_bits == 52) {
        bits = b;
        value_bytes = 8;
        return true;
    }
    if (fraction_bits != 63 && fraction_bits != 112)
        return false;
    common::UInt128 sign = b >> 63;
    uint64_t exponent = b >> 52 & 0x7ff;
    uint64_t fraction = b & ((UINT64_C(1) << 52) - 1);
    uint64_t e = 0;
    common::UInt128 f = 0;
    if (exponent == 0x7ff) {
        e = 0x7fff;
        f = static_cast<common::UInt128>(fraction) << (fraction_bits - 52);
    } else if (exponent) {
        e = exponent - 1023 + 16383;
        f = static_cast<common::UInt128>(fraction) << (fraction_bits - 52);
    } else if (fraction) {
        /* a subnormal double is a normal number in the wider format */
        int top = 63 - std::countl_zero(fraction);
        e = static_cast<uint64_t>(top - 1074 + 16383);
        f = (static_cast<common::UInt128>(fraction) << (fraction_bits - top)) &
            ((static_cast<common::UInt128>(1) << fraction_bits) - 1);
    }
    /* x87's explicit integer bit: set for a normal number, infinity and
       NaN */
    common::UInt128 integer_bit = 0;
    if (fraction_bits == 63 && (exponent || fraction))
        integer_bit = static_cast<common::UInt128>(1) << 63;
    bits = sign << (fraction_bits + 15 + (fraction_bits == 63)) |
           static_cast<common::UInt128>(e)
               << (fraction_bits + (fraction_bits == 63)) |
           integer_bit | f;
    value_bytes = 16;
    if (fraction_bits == 63)
        value_bytes = 10;
    return true;
}

/* [basic.fundamental]/12: ... and the double whose encoding bits are;
   false: none is (a value a double does not hold, a pseudo-denormal) */
bool long_double_decode(uint8_t fraction_bits, common::UInt128 bits, double &d)
{
    if (fraction_bits == 52) {
        d = std::bit_cast<double>(static_cast<uint64_t>(bits));
        return true;
    }
    if (fraction_bits != 63 && fraction_bits != 112)
        return false;
    unsigned shift = fraction_bits + (fraction_bits == 63);
    bool negative = static_cast<bool>((bits >> (shift + 15)) & 1);
    int e = static_cast<int>(bits >> shift & 0x7fff);
    common::UInt128 f =
        bits & ((static_cast<common::UInt128>(1) << fraction_bits) - 1);
    double candidate = 0;
    if (e == 0x7fff) {
        auto top = static_cast<uint64_t>(f >> (fraction_bits - 52));
        candidate = std::bit_cast<double>(UINT64_C(0x7ff0000000000000) | top);
    } else {
        /* the significand, the implicit bit of binary128's normal numbers
           added, as two doubles' worth of bits */
        common::UInt128 significand = f;
        if (fraction_bits == 112 && e)
            significand |= static_cast<common::UInt128>(1) << 112;
        /* (x87's integer bit is explicit, bit 63) */
        if (fraction_bits == 63)
            significand = bits & ((static_cast<common::UInt128>(1) << 64) - 1);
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
    common::UInt128 again = 0;
    uint32_t value_bytes = 0;
    if (!long_double_encode(fraction_bits, candidate, again, value_bytes) ||
        again != bits)
        return false;
    d = candidate;
    return true;
}

/* [impl.clang] a fold's read of a variable's initializer, for as long as
   it runs; held is false where that variable's initializer is already being
   read, which clang's fold finds not constant */
struct FoldingRead {
    OwnedArray<sema::Declared> &reads;
    bool held = false;
    FoldingRead(OwnedArray<sema::Declared> &in_progress,
                sema::Declared variable)
        : reads(in_progress)
    {
        for (sema::Declared read : reads)
            if (read == variable)
                return;
        reads.append(variable);
        held = true;
    }
    FoldingRead(const FoldingRead &) = delete;
    FoldingRead &operator=(const FoldingRead &) = delete;
    ~FoldingRead()
    {
        if (held)
            reads.resize(reads.size() - 1);
    }
};

} // namespace

FundamentalType SemanticAnalysis::evaluated_type(QualifiedType t) const
{
    if (type_table[t.unqualified()].kind == Type::Kind::Atomic)
        t = type_table[t.unqualified()].operand;
    FundamentalType f = fundamental_of(t);
    if (f == FundamentalType::None) {
        auto enumeration = enumeration_of(t);
        if (!enumeration)
            return FundamentalType::None;
        f = enumeration->underlying();
    }
    if (f == FundamentalType::Float || f == FundamentalType::Double ||
        f == FundamentalType::LongDouble || f == FundamentalType::Float16 ||
        f == FundamentalType::Bfloat16)
        return f;
    if (!fundamental_type_is_integral(f) ||
        f == FundamentalType::BitPreciseInt ||
        f == FundamentalType::UnsignedBitPreciseInt)
        return FundamentalType::None;
    return f;
}

uint64_t SemanticAnalysis::kept_of(FundamentalType t,
                                   const ConstantValue &v) const
{
    if (v.kind == ConstantValue::Kind::Floating)
        return floating_kept(v.floating);
    return integer_wrap(tokens.files.behavior, t, v.integer);
}

ConstantValue SemanticAnalysis::value_of(FundamentalType t, uint64_t kept) const
{
    ConstantValue r;
    /* (__bf16, which no arithmetic takes, is kept as a floating value too) */
    if (fundamental_type_is_floating(t) || t == FundamentalType::Bfloat16) {
        r.kind = ConstantValue::Kind::Floating;
        r.floating = floating_value(kept);
        return r;
    }
    r.kind = ConstantValue::Kind::Integer;
    r.integer = static_cast<common::UInt128>(
        integer_value(tokens.files.behavior, t, kept));
    return r;
}

FundamentalType SemanticAnalysis::unsigned_of_size(uint64_t size) const
{
    const auto candidates = std::to_array<const FundamentalType>(
        {FundamentalType::UnsignedChar, FundamentalType::UnsignedShortInt,
         FundamentalType::UnsignedInt, FundamentalType::UnsignedLongLongInt,
         FundamentalType::UnsignedInt128});
    for (FundamentalType f : candidates)
        if (fundamental_type_width(tokens.files.behavior, f) == size * 8)
            return f;
    return FundamentalType::None;
}

bool SemanticAnalysis::bit_cast_store(const ConstantEvaluation &state,
                                      QualifiedType t, const ConstantValue &v,
                                      uint8_t *bytes, uint8_t *set,
                                      bool &forbidden) const
{
    const struct Type &x = type_table[t.unqualified()];
    if (x.kind == Type::Kind::Pointer ||
        x.kind == Type::Kind::PointerToMember ||
        x.kind == Type::Kind::LvalueReference ||
        x.kind == Type::Kind::RvalueReference ||
        cv_of(type_table, t).has(cv_volatile)) {
        forbidden = true;
        return false;
    }
    uint64_t size = size_of_type(t);
    /* [ext:gnu_vector_size] a vector is its lanes, as an array of them */
    if (x.kind == Type::Kind::Array || is_vector_kind(x.kind)) {
        if ((x.kind == Type::Kind::Array && !x.bound_known) ||
            v.kind != ConstantValue::Kind::Array || v.count != x.bound)
            return false;
        /* (a bool vector holds one bit a lane, packed LSB-first) */
        if (is_vector_kind(x.kind) &&
            fundamental_of(x.operand) == FundamentalType::Bool) {
            if (v.count % 8 != 0 || v.count / 8 != size)
                return false;
            for (auto [i, element] :
                 enumerate(state.elements.run(v.first, v.count))) {
                const ConstantValue &lane = element;
                if (lane.kind != ConstantValue::Kind::Integer)
                    return false;
                if (lane.integer)
                    bytes[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
                set[i / 8] = 1;
            }
            return true;
        }
        uint64_t element = size_of_type(x.operand);
        for (uint32_t i = 0; i < v.count; i++)
            if (!bit_cast_store(state, x.operand, state.elements[v.first + i],
                                bytes + i * element, set + i * element,
                                forbidden))
                return false;
        return true;
    }
    if (x.kind == Type::Kind::ClassType) {
        const Entity &c = entity_table[x.entity];
        if (c.kind == Entity::Kind::ClassType &&
            entity_table[x.entity].union_) {
            forbidden = true;
            return false;
        }
        if (c.kind != Entity::Kind::ClassType ||
            entity_table[x.entity].details().virtual_base_count ||
            v.kind != ConstantValue::Kind::ClassObject ||
            v.count != c.member_count)
            return false;
        for (uint32_t i = 0; i < c.member_count; i++) {
            const Entity &m = entity_table[class_members[c.first_member + i]];
            if (m.bit_field || m.details().offset + size_of_type(m.type) > size)
                return false;
            if (!bit_cast_store(state, m.type, state.elements[v.first + i],
                                bytes + m.details().offset,
                                set + m.details().offset, forbidden))
                return false;
        }
        return true;
    }
    FundamentalType f = evaluated_type(t);
    /* ([ext:gnu_float128] binary128, its value a double's here) */
    uint8_t fraction_bits = tokens.files.behavior.long_double_fraction_bits;
    if (fundamental_of(t) == FundamentalType::Float128) {
        f = FundamentalType::LongDouble;
        fraction_bits = 112;
    }
    if (f == FundamentalType::None)
        return false;
    /* an indeterminate value ([basic.indet]) gives no bytes */
    if (v.kind == ConstantValue::Kind::None)
        return true;
    common::UInt128 bits = 0;
    if (f == FundamentalType::LongDouble &&
        v.kind == ConstantValue::Kind::LongDouble &&
        fundamental_of(t) != FundamentalType::Float128 &&
        (fraction_bits == 63 || fraction_bits == 112)) {
        /* a value no double holds: x87's 10 bytes, or binary128's 16 */
        std::array<uint8_t, 16> image = {};
        uint32_t value_bytes = 16;
        if (fraction_bits == 63) {
            common::softfloat_to_x87(v.integer, image.data());
            value_bytes = 10;
        } else {
            for (uint32_t i = 0; i < 16; i++)
                image[i] = static_cast<uint8_t>(v.integer >> (8 * i));
        }
        if (value_bytes > size)
            return false;
        for (uint32_t i = 0; i < value_bytes; i++) {
            bytes[i] = image[i];
            set[i] = 1;
        }
        return true;
    }
    if (f == FundamentalType::LongDouble) {
        /* (x87's padding bytes, past its 10, give no value) */
        uint32_t value_bytes = 0;
        if (v.kind != ConstantValue::Kind::Floating ||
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
        if (v.kind != ConstantValue::Kind::Integer)
            return false;
        bits = v.integer;
    } else {
        FundamentalType u = unsigned_of_size(size);
        uint64_t kept = 0;
        if (u == FundamentalType::None ||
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

bool SemanticAnalysis::bit_cast_load(ConstantEvaluation &state, QualifiedType t,
                                     const uint8_t *bytes, const uint8_t *set,
                                     ConstantValue &out, bool &indeterminate)
{
    const struct Type &x = type_table[t.unqualified()];
    if (x.kind == Type::Kind::Pointer ||
        x.kind == Type::Kind::PointerToMember ||
        x.kind == Type::Kind::LvalueReference ||
        x.kind == Type::Kind::RvalueReference ||
        cv_of(type_table, t).has(cv_volatile)) {
        indeterminate = true;
        return false;
    }
    uint64_t size = size_of_type(t);
    if (x.kind == Type::Kind::Array || is_vector_kind(x.kind) ||
        x.kind == Type::Kind::ClassType) {
        if (is_vector_kind(x.kind) &&
            fundamental_of(x.operand) == FundamentalType::Bool) {
            if (x.bound % 8 != 0 || x.bound / 8 != size ||
                x.bound > constant_full_expression_limit)
                return false;
            auto count = static_cast<uint32_t>(x.bound);
            auto first = state.elements.size();
            for (uint32_t i = 0; i < count; i++) {
                if (!set[i / 8]) {
                    indeterminate = true;
                    return false;
                }
                uint64_t bit = (bytes[i / 8] >> (i % 8)) & 1u;
                state.elements.append(value_of(FundamentalType::Bool, bit));
                state.element_read_only.append(0);
            }
            out = ConstantValue();
            out.kind = ConstantValue::Kind::Array;
            out.first = first;
            out.count = count;
            return true;
        }
        uint32_t count = 0;
        if (x.kind == Type::Kind::ClassType) {
            const Entity &c = entity_table[x.entity];
            if (c.kind == Entity::Kind::ClassType &&
                entity_table[x.entity].union_) {
                indeterminate = true;
                return false;
            }
            if (c.kind != Entity::Kind::ClassType ||
                entity_table[x.entity].details().virtual_base_count)
                return false;
            count = c.member_count;
        } else {
            if ((x.kind == Type::Kind::Array && !x.bound_known) ||
                x.bound > constant_full_expression_limit ||
                (is_vector_kind(x.kind) &&
                 fundamental_of(x.operand) == FundamentalType::Bool))
                return false;
            count = static_cast<uint32_t>(x.bound);
        }
        auto first = state.elements.size();
        for (uint32_t i = 0; i < count; i++) {
            state.elements.append(ConstantValue());
            state.element_read_only.append(0);
        }
        for (uint32_t i = 0; i < count; i++) {
            QualifiedType et = x.operand;
            uint64_t at = 0;
            if (x.kind != Type::Kind::ClassType) {
                at = i * size_of_type(x.operand);
            } else {
                const Entity &m = entity_table
                    [class_members[entity_table[x.entity].first_member + i]];
                if (m.bit_field ||
                    m.details().offset + size_of_type(m.type) > size)
                    return false;
                et = m.type;
                at = m.details().offset;
            }
            ConstantValue element;
            if (!bit_cast_load(state, et, bytes + at, set + at, element,
                               indeterminate))
                return false;
            state.elements[first + i] = element;
        }
        out = ConstantValue();
        out.kind = ConstantValue::Kind::Array;
        if (x.kind == Type::Kind::ClassType) {
            out.kind = ConstantValue::Kind::ClassObject;
            out.designator = declared_of(x.entity);
        }
        out.first = first;
        out.count = count;
        return true;
    }
    FundamentalType f = evaluated_type(t);
    uint8_t fraction_bits = tokens.files.behavior.long_double_fraction_bits;
    if (fundamental_of(t) == FundamentalType::Float128) {
        f = FundamentalType::LongDouble;
        fraction_bits = 112;
    }
    if (f == FundamentalType::None)
        return false;
    common::UInt128 bits = 0;
    if (f == FundamentalType::LongDouble) {
        uint64_t value_bytes = size;
        if (fraction_bits == 63)
            value_bytes = 10;
        for (uint64_t i = 0; i < value_bytes && i < 16; i++) {
            if (!set[i]) {
                indeterminate = true;
                return false;
            }
            bits |= static_cast<common::UInt128>(bytes[i]) << (8 * i);
        }
        if (fundamental_of(t) != FundamentalType::Float128 &&
            (fraction_bits == 63 || fraction_bits == 112)) {
            /* binary128 bits of the value; x87's explicit integer bit must
               agree with its exponent (no pseudo-denormal or unnormal) */
            common::UInt128 wide = bits;
            if (fraction_bits == 63) {
                auto significand = static_cast<uint64_t>(bits);
                auto sign_exponent = static_cast<unsigned>(bits >> 64) & 0xffff;
                unsigned exponent = sign_exponent & 0x7fff;
                if ((exponent != 0) != static_cast<bool>(significand >> 63))
                    return false;
                wide = static_cast<common::UInt128>(sign_exponent >> 15)
                           << 127 |
                       static_cast<common::UInt128>(exponent) << 112 |
                       static_cast<common::UInt128>(significand &
                                                    ((UINT64_C(1) << 63) - 1))
                           << 49;
            }
            out = long_double_value(wide);
            return true;
        }
        double d = 0;
        if (!long_double_decode(fraction_bits, bits, d))
            return false;
        out = ConstantValue();
        out.kind = ConstantValue::Kind::Floating;
        out.floating = d;
        return true;
    }
    /* [bit.cast]/2: an unsigned char of padding is indeterminate, which
       is a value only a read of it rejects */
    if (size == 1 && !set[0] &&
        fundamental_of(t) == FundamentalType::UnsignedChar) {
        out = ConstantValue();
        return true;
    }
    for (uint64_t i = 0; i < size; i++) {
        /* [bit.cast]/2: a byte no value gave is indeterminate: not a
           constant ([impl.clang] clang refuses it) */
        if (!set[i]) {
            indeterminate = true;
            return false;
        }
        bits |= static_cast<common::UInt128>(bytes[i]) << (8 * i);
    }
    if (wide_integer(f)) {
        out = ConstantValue();
        out.kind = ConstantValue::Kind::Integer;
        out.integer = bits;
        return true;
    }
    FundamentalType u = unsigned_of_size(size);
    uint64_t kept = 0;
    if (u == FundamentalType::None ||
        !bit_cast_kept(tokens.files.behavior, u, f, static_cast<uint64_t>(bits),
                       kept))
        return false;
    out = value_of(f, kept);
    return true;
}

void SemanticAnalysis::evaluated_meaning(ExpressionMeaning &m,
                                         const ConstantValue &v)
{
    m.evaluation = Constness::Constant;
    m.value = kept_of(evaluated_type(m.type), v);
}

bool SemanticAnalysis::value_kept_exactly(QualifiedType t,
                                          const ConstantValue &v) const
{
    FundamentalType f = evaluated_type(t);
    /* a long double no double holds */
    if (v.kind == ConstantValue::Kind::LongDouble)
        return false;
    if (!wide_integer(f))
        return true;
    return v.kind == ConstantValue::Kind::Integer &&
           integer_kept_exactly(tokens.files.behavior, f, v.integer);
}

/* [conv.integral], [conv.double], [conv.fpint], [conv.bool]: the rules
   analysis folds with, on a value */
Constness SemanticAnalysis::evaluate_conversion(ConstantValue &v,
                                                FundamentalType from,
                                                FundamentalType to)
{
    if (from == FundamentalType::None || to == FundamentalType::None)
        return CONST_UNKNOWN;
    if (wide_long_double(tokens.files.behavior, from) ||
        wide_long_double(tokens.files.behavior, to))
        return evaluate_long_double_conversion(v, from, to);
    if (wide_integer(from) || wide_integer(to)) {
        /* [conv.integral]/2, /3: the value modulo 2^N; /1 for bool (a
           floating operand is not evaluated) */
        if (fundamental_type_is_floating(from) ||
            fundamental_type_is_floating(to) ||
            v.kind != ConstantValue::Kind::Integer)
            return CONST_UNKNOWN;
        if (!wide_integer(to))
            v = value_of(to,
                         integer_wrap(tokens.files.behavior, to, v.integer));
        return Constness::Constant;
    }
    /* __bf16 converts to nothing but itself here */
    if (from != to &&
        (from == FundamentalType::Bfloat16 || to == FundamentalType::Bfloat16))
        return CONST_UNKNOWN;
    ExpressionMeaning m;
    m.type = QualifiedType::make(type_table.fundamental(from), cv_none);
    m.evaluation = Constness::Constant;
    m.value = kept_of(from, v);
    arithmetic_value(m, to);
    if (m.evaluation == Constness::Constant)
        v = value_of(to, m.value);
    if (m.evaluation == Constness::NotConstant) {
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
Constness SemanticAnalysis::evaluate_binary(uint8_t op, FundamentalType t,
                                            FundamentalType right,
                                            FundamentalType result,
                                            const ConstantValue &x,
                                            const ConstantValue &y,
                                            ConstantValue &out)
{
    if (wide_integer(t))
        return evaluate_wide_binary(op, t, right, result, x, y, out);
    if (wide_long_double(tokens.files.behavior, t))
        return evaluate_long_double_binary(op, result, x, y, out);
    uint64_t value = 0;
    Constness c = fold_binary(tokens.files.behavior, floating_pragma_here(),
                              static_cast<PreprocessingOpOrPunc>(op), t, right,
                              kept_of(t, x), kept_of(right, y), value);
    if (c == Constness::Constant)
        out = value_of(result, value);
    /* [expr.const]/5.7: an integer operation whose result is undefined
       (division by zero, an overflow, a shift out of range); a floating
       one is not decided */
    if (c == Constness::NotConstant && !fundamental_type_is_floating(t))
        return CONST_NOT_CONSTANT_RULE;
    if (c == Constness::Unknown)
        return CONST_UNKNOWN;
    return c;
}

/*
 * [conv.double], [conv.fpint], [conv.integral] and [conv.bool] from or to a
 * long double wider than a double: through binary128 bits, rounded once to
 * the destination's format.
 */
Constness SemanticAnalysis::evaluate_long_double_conversion(
    ConstantValue &v, FundamentalType from, FundamentalType to)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    int fraction_bits = b.long_double_fraction_bits;
    bool from_floating =
        from == FundamentalType::Float || from == FundamentalType::Double ||
        from == FundamentalType::LongDouble || from == FundamentalType::Float16;
    if (wide_long_double(b, to)) {
        common::UInt128 bits = 0;
        if (from_floating) {
            if (v.kind != ConstantValue::Kind::Floating &&
                v.kind != ConstantValue::Kind::LongDouble)
                return CONST_UNKNOWN;
            bits = common::softfloat_to_precision(long_double_bits_of(v),
                                                  fraction_bits);
            /* a conversion quiets a signaling NaN, keeping the payload */
            if (common::softfloat_is_nan(bits))
                bits |= static_cast<common::UInt128>(1) << 111;
        } else if (fundamental_type_is_integral(from)) {
            if (v.kind != ConstantValue::Kind::Integer)
                return CONST_UNKNOWN;
            bits = common::softfloat_of_integer_with_precision(
                static_cast<common::Int128>(v.integer),
                fundamental_type_is_signed(b, from), fraction_bits);
        } else {
            return CONST_UNKNOWN;
        }
        v = long_double_value(bits);
        return Constness::Constant;
    }
    if (v.kind != ConstantValue::Kind::Floating &&
        v.kind != ConstantValue::Kind::LongDouble)
        return CONST_UNKNOWN;
    common::UInt128 bits = long_double_bits_of(v);
    if (common::softfloat_is_nan(bits) && to != FundamentalType::Bool)
        bits |= static_cast<common::UInt128>(1) << 111;
    if (to == FundamentalType::Bool) {
        v = value_of(to, common::softfloat_is_nonzero(bits) ||
                             common::softfloat_is_nan(bits));
        return Constness::Constant;
    }
    if (to == FundamentalType::Double || to == FundamentalType::Float) {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Floating;
        v.floating = common::softfloat_to_double(bits);
        if (to == FundamentalType::Float)
            v.floating = static_cast<double>(common::softfloat_to_float(bits));
        return Constness::Constant;
    }
    if (to == FundamentalType::Float16) {
        /* ([conv.double]: as the narrower formats', through the double) */
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Floating;
        v.floating = half_rounded(common::softfloat_to_double(bits));
        return Constness::Constant;
    }
    if (!fundamental_type_is_integral(to))
        return CONST_UNKNOWN;
    /* [conv.fpint]/1: the value truncated toward zero; one that cannot be
       represented in the integer type is undefined ([expr.const]/5.7) */
    unsigned width = fundamental_type_width(b, to);
    bool is_signed = fundamental_type_is_signed(b, to);
    int sign = 0, exponent = 0;
    common::UInt128 significand = 0;
    common::softfloat_unpack(bits, &sign, &exponent, &significand);
    if (common::softfloat_is_nan(bits) || common::softfloat_is_infinity(bits))
        return CONST_NOT_CONSTANT_RULE;
    exponent -= 16383;
    bool fits = true;
    if (exponent >= 0) {
        if (is_signed) {
            fits = exponent < static_cast<int>(width) - 1;
            /* the type's minimum, -2^(width-1), is one */
            /* (or one that truncates to it: -2147483648.5 for a 32-bit
               int, whose fraction bits after the integer part are the
               truncated away ones) */
            if (!fits && sign && exponent == static_cast<int>(width) - 1) {
                common::UInt128 fraction =
                    bits & ((static_cast<common::UInt128>(1) << 112) - 1);
                int shift = 0;
                if (exponent < 112)
                    shift = 112 - exponent;
                fits = (fraction >> shift) == 0;
            }
        } else {
            fits = !sign && exponent < static_cast<int>(width);
        }
    }
    if (!fits)
        return CONST_NOT_CONSTANT_RULE;
    common::Int128 r = common::softfloat_to_integer_saturating(bits, 128, true);
    if (width == 128 && !is_signed)
        r = static_cast<common::Int128>(
            common::softfloat_to_integer_saturating(bits, 128, false));
    if (width < 128)
        v = value_of(to, static_cast<uint64_t>(r));
    else {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = static_cast<common::UInt128>(r);
    }
    return Constness::Constant;
}

/*
 * [expr.mul], [expr.add], [expr.rel] and [expr.eq] on long double operands of
 * a format wider than a double: softfloat's x87 or binary128 arithmetic, as
 * folding.cpp's rules for the narrower formats.
 */
Constness SemanticAnalysis::evaluate_long_double_binary(uint8_t op,
                                                        FundamentalType result,
                                                        const ConstantValue &x,
                                                        const ConstantValue &y,
                                                        ConstantValue &out)
{
    if ((x.kind != ConstantValue::Kind::Floating &&
         x.kind != ConstantValue::Kind::LongDouble) ||
        (y.kind != ConstantValue::Kind::Floating &&
         y.kind != ConstantValue::Kind::LongDouble))
        return CONST_UNKNOWN;
    common::UInt128 bits = 0;
    bool boolean = false;
    Constness c = fold_long_double_binary(
        tokens.files.behavior, floating_pragma_here(),
        static_cast<PreprocessingOpOrPunc>(op), long_double_bits_of(x),
        long_double_bits_of(y), bits, boolean);
    if (c != Constness::Constant) {
        if (c == Constness::NotConstant)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_UNKNOWN;
    }
    if (boolean)
        out = value_of(result, static_cast<uint64_t>(bits));
    else
        out = long_double_value(bits);
    return Constness::Constant;
}

/*
 * [expr.mul], [expr.add], [expr.shift], [expr.rel], [expr.eq], [expr.bit.and],
 * [expr.xor] and [expr.or] on operands of a 128-bit integer type (folding.cpp's
 * rules at 128 bits, on the evaluator's values).
 */
Constness SemanticAnalysis::evaluate_wide_binary(uint8_t op, FundamentalType t,
                                                 FundamentalType right,
                                                 FundamentalType result,
                                                 const ConstantValue &x,
                                                 const ConstantValue &y,
                                                 ConstantValue &out)
{
    if (x.kind != ConstantValue::Kind::Integer ||
        y.kind != ConstantValue::Kind::Integer)
        return CONST_UNKNOWN;
    auto o = static_cast<PreprocessingOpOrPunc>(op);
    common::IntegerType type = {.bits = 128,
                                .is_signed = t == FundamentalType::Int128};
    auto a = static_cast<common::Int128>(x.integer),
         b = static_cast<common::Int128>(y.integer);
    if (o == PreprocessingOpOrPunc::LessLess ||
        o == PreprocessingOpOrPunc::GreaterGreater) {
        if (wide_integer(right) || fundamental_type_is_floating(right))
            return CONST_UNKNOWN;
        b = integer_value(tokens.files.behavior, right, kept_of(right, y));
    }
    common::Int128 r = 0;
    Constness c = fold_integer(tokens.files.behavior, o, type, a, b, r);
    if (c == Constness::NotConstant)
        return CONST_NOT_CONSTANT;
    if (c != Constness::Constant)
        return CONST_UNKNOWN;
    /* a comparison's result is a bool */
    if (result != t) {
        out = value_of(result, static_cast<uint64_t>(r));
        return Constness::Constant;
    }
    out = ConstantValue();
    out.kind = ConstantValue::Kind::Integer;
    out.integer = static_cast<common::UInt128>(r);
    return Constness::Constant;
}

void SemanticAnalysis::evaluate_analysed_expressions()
{
    /* (expressions are recorded in the order of their declarations, as
       dump_type_claims walks them) */
    size_t j = 0;
    /* (evaluating a lambda's body analyses it, which records more
       expressions and moves this array: a copy of each, and its meaning
       written back by index; those recorded now are not visited) */
    const size_t recorded = expressions.size();
    for (size_t i = 0; i < recorded; i++) {
        const AnalysedExpression x = expressions[i];
        while (j < declarations.size() && declarations[j].node != x.declaration)
            j++;
        if (j == declarations.size())
            break;
        const ExpressionMeaning &m = x.meaning;
        if (m.category != ValueCategory::Prvalue ||
            m.evaluation != Constness::Unknown || !m.node ||
            evaluated_type(m.type) == FundamentalType::None)
            continue;
        /* the evaluation of an expression of a declaration analysis did
           not finish may run a tree in part */
        if (declarations[j].result != AnalysisResult::WellFormed)
            continue;
        ConstantEvaluation state;
        state.any_expression = true;
        /* a function defined after the expression is undefined at its
           point ([expr.const]/5.3) */
        if (x.at.is_token())
            state.defined_before = x.at.token();
        else
            state.defined_before = x.at.first_token();
        ConstantValue v;
        if (evaluate_node(state, m.node, v) == Constness::Constant &&
            is_value(v) && value_kept_exactly(m.type, v))
            evaluated_meaning(expressions[i].meaning, v);
    }
}

/* the last refusal recorded: where the evaluator last answered "no
   rules" (its source line), for a constant expression refused outside
   evaluate_constant */
void SemanticAnalysis::evaluator_stop_detail()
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
        evaluation_trace.unknown_holder != NodeIndex())
        unsupported[unsupported.size() - 1].holder =
            SyntaxRef(evaluation_trace.unknown_holder);
}

void SemanticAnalysis::evaluation_detail(SemanticIndex node, bool gave_up,
                                         const ConstantValue &v)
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
    if (gave_up && evaluation_trace.unknown_holder != NodeIndex())
        unsupported[unsupported.size() - 1].holder =
            SyntaxRef(evaluation_trace.unknown_holder);
}

/* [expr.const]/5.8: the read of a variable that is not usable in constant
   expressions: not_constant when it is a rule clang applies as it is (the
   note says which), unknown when the variable may be one analysis could not
   classify (a later definition, a template's) */
Constness SemanticAnalysis::unusable_variable_read(const Entity &e,
                                                   bool potential) const
{
    /* [dcl.constexpr]/10: a constexpr variable whose initializer is no
       constant expression is not usable */
    if (e.unusable_initializer && !potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::variable_initializer);
    /* [impl.clang] a weak variable's initializer, which another
       definition may replace ([ext:gnu_attributes]) */
    if (e.kind == Entity::Kind::Variable && e.gnu_flags.has(GnuFlag::Weak) &&
        !potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::weak_variable_initializer);
    /* [expr.const]/4: only a const or constexpr object may be usable;
       another variable (a reference, a const one) may be one analysis could
       not classify */
    /* C++03 [expr.const]/1: only const variables of integral or
       enumeration type are read in an integral constant expression; a
       reference is not one (C++11's /3 made it potentially-constant) */
    if (e.kind == Entity::Kind::Variable && !potential &&
        type_table[e.type.unqualified()].kind == Type::Kind::LvalueReference &&
        !tokens.files.behavior.has(
            LanguageFeature::GeneralizedConstantExpressions))
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_reference_variable);
    if (e.kind == Entity::Kind::Variable && !e.automatic && !e.constexpr_ &&
        !e.type.cv().has(cv_const) &&
        evaluated_type(e.type) != FundamentalType::None) {
        if (potential)
            return CONST_NOT_CONSTANT;
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_non_const_variable);
    }
    return Constness::Unknown;
}

bool SemanticAnalysis::evaluation_rule_applied() const
{
    return evaluation_trace.not_constant_certain;
}

const char *SemanticAnalysis::evaluation_rule_note() const
{
    return evaluation_trace.rule_note;
}

bool SemanticAnalysis::evaluation_read_inactive_member() const
{
    return evaluation_trace.rule_note == rule_note::read_inactive_union_member;
}

/* the node the analysis folded as not constant without saying by which
   rule: the evaluator applies [expr.const]/5 to the tree itself (not
   taking the fold's word), and whether a rule of it holds as clang applies
   it [impl.clang] */
bool SemanticAnalysis::refuted_by_rule(SemanticIndex node)
{
    ConstantValue v;
    Constness c = evaluate_value(node, v, true, true);
    return c == Constness::NotConstant && evaluation_rule_applied();
}

bool SemanticAnalysis::splat_call_value(SyntaxRef at, SemanticIndex node,
                                        QualifiedType type, InitializedValue &m)
{
    const struct Type to = type_table[type.unqualified()];
    if (to.kind != Type::Kind::ExtVector || !node ||
        semantics[node].kind != SemanticNode::Kind::Call)
        return false;
    ConstantEvaluation state;
    state.splats = true;
    evaluation_trace.forget_refusal();
    ConstantValue v;
    if (evaluate_node(state, node, v) != Constness::Constant ||
        state.heap_live || !v.splat || !is_value(v) ||
        !value_kept_exactly(to.operand, v))
        return false;
    splat_constant(at, type, to.operand, v, m);
    return true;
}

/* [expr.const]/11: a pointer to an immediate function, which no constant
   expression's result is */
bool SemanticAnalysis::immediate_function_address(
    const ConstantEvaluation &state, const ConstantValue &v) const
{
    if (v.kind != ConstantValue::Kind::Pointer || !v.count ||
        (v.first & element_place) || v.first >= state.objects.size())
        return false;
    Optional<sema::Declared> e = state.objects[v.first].entity;
    return e && entity_table[e].kind == Entity::Kind::Function &&
           entity_table[e].immediate;
}

bool SemanticAnalysis::integer_constant(SemanticIndex n, uint64_t &value,
                                        bool manifest)
{
    ConstantValue v;
    if (evaluate_value(n, v, manifest) != Constness::Constant ||
        v.kind != ConstantValue::Kind::Integer)
        return false;
    value = static_cast<uint64_t>(v.integer);
    return true;
}

bool SemanticAnalysis::wide_integer_constant(SemanticIndex n, uint8_t *bytes,
                                             bool manifest)
{
    /* (evaluate_value answers "unknown" for a 128-bit value the node's 64
       bits do not hold: this asks for all of it) */
    ConstantEvaluation state;
    state.not_manifest = !manifest;
    evaluation_trace.forget_refusal();
    ConstantValue v;
    if (evaluate_node(state, n, v) != Constness::Constant || state.heap_live ||
        v.kind != ConstantValue::Kind::Integer)
        return false;
    for (uint32_t i = 0; i < 16; i++)
        bytes[i] = static_cast<uint8_t>(v.integer >> (8 * i));
    return true;
}

Constness SemanticAnalysis::constant_tree(QualifiedType t, SemanticIndex init,
                                          sema::Variable variable,
                                          SemanticIndex &result)
{
    return evaluate_variable(t, init, semantics[init].at, result, variable);
}

bool SemanticAnalysis::floating_constant(SemanticIndex n, uint64_t &bits,
                                         bool manifest)
{
    ConstantValue v;
    if (evaluate_value(n, v, manifest) != Constness::Constant ||
        v.kind != ConstantValue::Kind::Floating)
        return false;
    bits = std::bit_cast<uint64_t>(v.floating);
    return true;
}

Constness SemanticAnalysis::evaluate_value(SemanticIndex node, ConstantValue &v,
                                           bool manifestly_constant_evaluated,
                                           bool refold)
{
    if (!refold && semantics[node].evaluation == Constness::NotConstant)
        return CONST_NOT_CONSTANT;
    ConstantEvaluation state;
    if (refold)
        state.unfolded = node;
    state.not_manifest = !manifestly_constant_evaluated;
    evaluation_trace.forget_refusal();
    /* [class.temporary]/4: the temporaries of the full-expression are
       destroyed at its end, after its value is computed */
    state.temporaries_ok++;
    Constness c = evaluate_node(state, node, v);
    state.temporaries_ok--;
    if (c == Constness::Constant &&
        (is_value(v) ||
         fundamental_of(semantics[node].type) == FundamentalType::StdNullptrT))
        c = end_full_expression(state, 0, c, v);
    /* [expr.const]/5.18: an allocation not deallocated in the evaluation:
       whether this expression is the whole of the constant expression is
       not known here (`f(alloc())` has f delete what the consteval alloc
       made), so it is not decided */
    if (c == Constness::Constant && state.heap_live) {
        c = Constness::Unknown;
        /* (a result that is, or holds, a pointer may be what an enclosing
           immediate invocation deallocates) */
        if (whole_constant_expression && is_value(v))
            c = CONST_NOT_CONSTANT_RULE;
    }
    /* [expr.const]/11: a constant expression's result is not the address
       of an immediate function (expr.const Example 5's
       constexpr auto e = g()) */
    if (c == Constness::Constant && whole_constant_expression &&
        immediate_function_address(state, v))
        c = CONST_NOT_CONSTANT_RULE;
    /* [expr.const]/13: a reference or pointer to an object of unknown
       origin (P2280R4) is not a permitted result of a constant expression */
    if (c == Constness::Constant && whole_constant_expression &&
        v.kind == ConstantValue::Kind::Pointer && v.count &&
        !(v.first & element_place) && v.first < state.objects.size() &&
        state.objects[v.first].unknown_referent)
        c = CONST_NOT_CONSTANT_RULE;
    /* (an immediate invocation of a function returning void has none;
       a prvalue of type std::nullptr_t has only the null pointer value) */
    if (c == Constness::Constant && !is_value(v) &&
        v.kind != ConstantValue::Kind::LongDouble &&
        fundamental_of(semantics[node].type) != FundamentalType::Void &&
        fundamental_of(semantics[node].type) != FundamentalType::StdNullptrT)
        c = Constness::Unknown;
    /* a 128-bit value that expression_meaning's 64 bits do not hold */
    if (c == Constness::Constant && v.kind != ConstantValue::Kind::LongDouble &&
        !value_kept_exactly(semantics[node].type, v))
        c = Constness::Unknown;
    return c;
}

/* [ext:clang_vla] a fold of the address of a non-static data member
   reached through a null pointer, &((S *)0)->m (node a pointer) or
   ((S *)0)->m (lvalue: node an lvalue): clang folds it to the member's
   offset from the null address; false for anything else */
bool SemanticAnalysis::null_based_address(ConstantEvaluation &state,
                                          SemanticIndex node, uint64_t &offset,
                                          bool lvalue)
{
    const SemanticNode &x = semantics[node];
    if (x.kind == SemanticNode::Kind::Conversion) {
        auto conversion_node = x.as<SemanticNode::Kind::Conversion>();
        ConversionKind k = x.conversion();
        if (!lvalue &&
            (k == ConversionKind::Pointer || k == ConversionKind::PointerCast ||
             k == ConversionKind::QualificationCast))
            return null_based_address(state, conversion_node.operand(), offset,
                                      false);
        if (!lvalue && k == ConversionKind::ArrayToPointer)
            return null_based_address(state, conversion_node.operand(), offset,
                                      true);
        if (!lvalue && (k == ConversionKind::NullPointer ||
                        k == ConversionKind::IntegralToPointer)) {
            ConstantValue z;
            if (evaluate_node(state, conversion_node.operand(), z) !=
                    Constness::Constant ||
                z.kind != ConstantValue::Kind::Integer || z.integer)
                return false;
            offset = 0;
            return true;
        }
        return false;
    }
    if (!lvalue && x.kind == SemanticNode::Kind::Address)
        return null_based_address(
            state, x.as<SemanticNode::Kind::Address>().operand(), offset, true);
    if (lvalue && x.kind == SemanticNode::Kind::Indirection)
        return null_based_address(
            state, x.as<SemanticNode::Kind::Indirection>().operand(), offset,
            false);
    if (lvalue && x.kind == SemanticNode::Kind::Member) {
        auto member_node = x.as<SemanticNode::Kind::Member>();
        Optional<sema::Declared> m = declared_or_none(member_node.member());
        if (!m || !entity_table[m.value()].nonstatic_member ||
            entity_table[m.value()].bit_field ||
            entity_table[m.value()].kind != Entity::Kind::Variable ||
            !null_based_address(state, member_node.object(), offset, true))
            return false;
        offset += entity_table[m.value()].details().offset;
        return true;
    }
    /* (an element of such an array member, at a constant index) */
    if (lvalue && x.kind == SemanticNode::Kind::Subscript) {
        SemanticIndex pointer = x.children()[0], index = x.children()[1];
        if (!is_integral(semantics[index].type)) {
            pointer = x.children()[1];
            index = x.children()[0];
        }
        ConstantValue i;
        uint64_t element = size_of_type(x.type);
        if (!element || !is_integral(semantics[index].type) ||
            evaluate_node(state, index, i) != Constness::Constant ||
            i.kind != ConstantValue::Kind::Integer ||
            !null_based_address(state, pointer, offset, false))
            return false;
        offset += static_cast<uint64_t>(i.integer) * element;
        return true;
    }
    return false;
}

Constness SemanticAnalysis::fold_constant(SemanticIndex node, ConstantValue &v,
                                          bool manifest)
{
    ConstantEvaluation state;
    state.folding = true;
    state.not_manifest = !manifest;
    evaluation_trace.forget_refusal();
    Constness c = evaluate_node(state, node, v);
    if (c == Constness::Constant &&
        (state.heap_live || !is_value(v) ||
         !value_kept_exactly(semantics[node].type, v)))
        c = Constness::Unknown;
    return c;
}

Constness SemanticAnalysis::evaluate_effects(SemanticIndex node)
{
    if (semantics[node].evaluation == Constness::NotConstant)
        return CONST_NOT_CONSTANT;
    ConstantEvaluation state;
    evaluation_trace.forget_refusal();
    ConstantValue v;
    Constness c = evaluate_node(state, node, v);
    /* [expr.const]/5.18: an allocation not deallocated */
    if (c == Constness::Constant && state.heap_live)
        c = CONST_NOT_CONSTANT_RULE;
    return c;
}

Constness SemanticAnalysis::evaluate_object_initializer(
    ConstantEvaluation &state, QualifiedType t, SemanticIndex init)
{
    ConstantEvaluation::Object o;
    append_object(state, o);
    evaluation_trace.forget_refusal();
    return evaluate_initialization(state, t, init, false, 0);
}

common::UInt128 SemanticAnalysis::wide_variable_value(sema::Variable e) const
{
    for (const WideVariable &w : wide_variables)
        if (w.entity == e)
            return w.value;
    return 0;
}

bool SemanticAnalysis::keep_wide_value(sema::Variable e, SemanticIndex node)
{
    if (!node || !wide_integer(evaluated_type(entity_table[e].type)))
        return false;
    ConstantEvaluation state;
    evaluation_trace.forget_refusal();
    ConstantValue v;
    if (evaluate_node(state, node, v) != Constness::Constant ||
        state.heap_live || v.kind != ConstantValue::Kind::Integer ||
        value_kept_exactly(entity_table[e].type, v))
        return false;
    WideVariable w;
    w.entity = e;
    w.value = v.integer;
    wide_variables.append(w);
    entity_table[e].wide_value = true;
    entity_table[e].usable = Constness::Unknown;
    return true;
}

/* [expr.const]/4: a long double variable usable in constant expressions
   whose value no double holds (the analysis keeps 64 bits): the evaluator's
   value, binary128 bits, kept apart (usable stays as the analysis left it) */
void SemanticAnalysis::keep_long_double_value(sema::Variable e,
                                              const ConstantValue &v)
{
    if (v.kind != ConstantValue::Kind::LongDouble ||
        !wide_long_double(tokens.files.behavior,
                          evaluated_type(entity_table[e].type)))
        return;
    WideVariable w;
    w.entity = e;
    w.value = v.integer;
    wide_variables.append(w);
    entity_table[e].long_double_value = true;
}

/* the value variable e's own initializer gives the object: it reads nothing
   for the expression that names e, and of static storage duration or
   constexpr it is manifestly constant-evaluated ([expr.const]/14) */
Constness SemanticAnalysis::evaluate_own_initializer(ConstantEvaluation &state,
                                                     const Entity &e,
                                                     uint32_t object)
{
    ScopedValue<uint32_t> reading(state.reading, 0);
    ScopedValue<bool> mode(state.not_manifest, e.automatic && !e.constexpr_);
    return evaluate_initialization(state, e.type, e.definition, false, object);
}

Constness SemanticAnalysis::evaluate_reference_binding(
    SemanticIndex node, bool automatic,
    Optional<sema::Variable> variable_handle)
{
    if (semantics[node].kind != SemanticNode::Kind::BindReference)
        return Constness::Unknown;
    SemanticIndex root =
        semantics[node].as<SemanticNode::Kind::BindReference>().operand();
    if (!root)
        return Constness::Unknown;
    auto evaluate_bound = [&](Optional<sema::Declared> init_var,
                              bool check_heap) -> Constness {
        ConstantEvaluation state;
        state.initialized_variable = init_var;
        evaluation_trace.forget_refusal();
        ConstantValue v;
        Constness c = evaluate_node(state, node, v);
        if (c != Constness::Constant)
            return c;
        /* [expr.const]/5.18: an allocation not deallocated (the temporary
           holds new int(1)) */
        if (check_heap && state.heap_live)
            return CONST_NOT_CONSTANT_RULE;
        if (v.kind != ConstantValue::Kind::Pointer || !v.count)
            return Constness::Unknown;
        return Constness::Constant;
    };
    auto evaluate_temporary = [&](SemanticIndex temp_root) -> Constness {
        if (automatic)
            return CONST_NOT_CONSTANT_RULE;
        /* [impl.clang] a lifetime-extended temporary with a non-trivial
           destructor is not a constant expression */
        QualifiedType destroyed;
        if (element_destructor(semantics[temp_root].type, destroyed))
            return CONST_NOT_CONSTANT_RULE;
        return evaluate_bound({}, true);
    };
    /* [class.temporary]/6: a temporary the binding materializes lives as
       long as the reference: one of static storage duration is a permitted
       result ([expr.const]/13), one of an automatic reference is not */
    if (semantics[root].category == ValueCategory::Prvalue)
        return evaluate_temporary(root);
    /* the entity itself, of static storage duration (a variable, a
       function): [expr.const]/4 */
    /* [basic.life]/1: the reference bound to itself is bound to nothing
       (constexpr int &r = r;) */
    if (variable_handle && semantics[root].kind == SemanticNode::Kind::Entity &&
        declared_or_none(
            semantics[root].as<SemanticNode::Kind::Entity>().entity()) ==
            as_declared(variable_handle))
        return CONST_NOT_CONSTANT_NOTE(rule_note::reference_outside_lifetime);
    /* (not a reference, whose binding may be dynamic: int &x = ff();) */
    if (semantics[root].kind == SemanticNode::Kind::Entity &&
        semantics[root].as<SemanticNode::Kind::Entity>().entity() &&
        !semantics[root].declared_a().entity().automatic &&
        type_table[semantics[root].declared_a().entity().type.unqualified()]
                .kind != Type::Kind::LvalueReference &&
        type_table[semantics[root].declared_a().entity().type.unqualified()]
                .kind != Type::Kind::RvalueReference)
        return Constness::Constant;
    /* the object the reference is bound to: a variable, a subobject of one
       (a base class, a member, an array element) */
    /* an element through a pointer: the object is the pointee, not the
       variable the pointer is read from; the evaluation decides */
    bool through_pointer = false;
    for (;;) {
        const SemanticNode &r = semantics[root];
        /* (a comma designates its right operand's object, the left one
           evaluated by the evaluation below) */
        if (r.kind == SemanticNode::Kind::Comma &&
            r.category != ValueCategory::Prvalue) {
            root = r.as<SemanticNode::Kind::Comma>().right();
            through_pointer = true;
        } else if (r.kind == SemanticNode::Kind::Member ||
                   /* [ext:gnu_complex] __real and __imag of a glvalue
                      designate a part of the complex object */
                   (r.kind == SemanticNode::Kind::ComplexPart &&
                    semantics[r.as<SemanticNode::Kind::ComplexPart>().operand()]
                            .category != ValueCategory::Prvalue) ||
                   (r.kind == SemanticNode::Kind::Conversion &&
                    (r.conversion() == ConversionKind::DerivedToBase ||
                     r.conversion() == ConversionKind::ArrayToPointer))) {
            if (r.kind == SemanticNode::Kind::Member)
                root = r.as<SemanticNode::Kind::Member>().object();
            else if (r.kind == SemanticNode::Kind::ComplexPart)
                root = r.as<SemanticNode::Kind::ComplexPart>().operand();
            else
                root = r.as<SemanticNode::Kind::Conversion>().operand();
        } else if (r.kind == SemanticNode::Kind::Subscript) {
            /* an element of an array object: the operand of array type;
               through a pointer the object is whatever it points to, which
               the evaluation decides */
            if (type_table
                    [semantics[r.as<SemanticNode::Kind::Subscript>().base()]
                         .type.unqualified()]
                        .kind == Type::Kind::Array)
                root = r.as<SemanticNode::Kind::Subscript>().base();
            else if (type_table[semantics[r.as<SemanticNode::Kind::Subscript>()
                                              .index()]
                                    .type.unqualified()]
                         .kind == Type::Kind::Array)
                root = r.as<SemanticNode::Kind::Subscript>().index();
            else {
                through_pointer = true;
                break;
            }
        } else if (r.kind == SemanticNode::Kind::Indirection) {
            /* a cast to a reference type ([expr.cast]/4), *(T *)&x: the
               object x, or its base subobject; through another pointer
               the evaluation decides */
            SemanticIndex q = r.as<SemanticNode::Kind::Indirection>().operand();
            while (
                q && semantics[q].kind == SemanticNode::Kind::Conversion &&
                (semantics[q].conversion() == ConversionKind::DerivedToBase ||
                 semantics[q].conversion() ==
                     ConversionKind::QualificationCast))
                q = semantics[q].as<SemanticNode::Kind::Conversion>().operand();
            if (!q || semantics[q].kind != SemanticNode::Kind::Address) {
                through_pointer = true;
                break;
            }
            root = semantics[q].as<SemanticNode::Kind::Address>().operand();
        } else if (r.kind == SemanticNode::Kind::Call &&
                   r.category != ValueCategory::Prvalue) {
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
            return Constness::Unknown;
    }
    /* [class.temporary]/6: a subobject of the temporary the binding
       materializes extends its life as the whole does (LitType{}.value) */
    if (!through_pointer &&
        semantics[root].category == ValueCategory::Prvalue &&
        root !=
            semantics[node].as<SemanticNode::Kind::BindReference>().operand())
        return evaluate_temporary(root);
    const SemanticNode &r = semantics[root];
    if (!through_pointer &&
        (r.kind != SemanticNode::Kind::Entity ||
         !r.as<SemanticNode::Kind::Entity>().entity() ||
         r.declared_a().entity().kind != Entity::Kind::Variable ||
         type_table[r.declared_a().entity().type.unqualified()].kind ==
             Type::Kind::LvalueReference ||
         type_table[r.declared_a().entity().type.unqualified()].kind ==
             Type::Kind::RvalueReference))
        return Constness::Unknown;
    /* [expr.const]/13.1 (/11 before C++23): a constant expression's result
       does not refer to an object of automatic storage duration (a local
       variable, a parameter; whose address differs per invocation) */
    if (!through_pointer && r.declared_a().entity().automatic)
        return CONST_NOT_CONSTANT_RULE;
    /* the evaluation: a glvalue designating an object of static storage
       duration, a constant ([expr.const]/13) */
    return evaluate_bound(as_declared(variable_handle), false);
}

AnalysisResult SemanticAnalysis::evaluate_constant(SyntaxRef at,
                                                   SemanticIndex node,
                                                   ConstantValue &v,
                                                   bool &constant)
{
    constant = false;
    evaluation_trace.unknown_line = 0;
    evaluation_failed_body = 0;
    whole_constant_expression = true;
    static_member_read = {};
    Constness c = evaluate_value(node, v);
    while (static_member_read) {
        const sema::Declared member = static_member_read.value();
        VTRY(defined, define_static_member(member));
        static_member_read = {};
        whole_constant_expression = true;
        c = evaluate_value(node, v);
    }
    whole_constant_expression = false;
    if (c == Constness::Unknown) {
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
        AnalysisResult refused = not_supported(at, reason);
        evaluation_detail(node, evaluation_trace.unknown_line != 0, v);
        return refused;
    }
    constant = c == Constness::Constant;
    if (c == Constness::NotConstant && evaluation_trace.not_constant_certain)
        constant_stop = 3;
    return AnalysisResult::WellFormed;
}

/* [class.mem]/9: whether the class (or an array of it) has a mutable
   non-static data member, in a member or a base subobject */
bool SemanticAnalysis::has_mutable_subobject(QualifiedType type) const
{
    QualifiedType object = type;
    object = element_type(object);
    Optional<sema::Class> cls = as_class(object);
    if (!cls)
        return false;
    for (sema::Field member_index : cls->members()) {
        const Entity &m = entity_table[member_index];
        /* (one whose copy reads nothing is not read, [class.copy.ctor]/14:
           of empty classes and unions of no member [impl.clang]; a union's
           copy reads its member) */
        const struct Type &t = type_table[m.type.unqualified()];
        if (!cls->is_union() && t.kind == Type::Kind::ClassType &&
            copy_reads_nothing(class_of(m.type), true))
            continue;
        if (m.mutable_member || has_mutable_subobject(m.type))
            return true;
    }
    return false;
}

/* [dcl.init]/8: whether value-initializing an object of class c is more
   than zero-initializing it: a member or base with a default member
   initializer is initialized by it after the zeros ([class.mem]/10) */
bool SemanticAnalysis::has_default_member_initializer(sema::Class c) const
{
    for (sema::Field member_index : c.members()) {
        const Entity &m = entity_table[member_index];
        if (m.details().default_initializer)
            return true;
        const struct Type *t = &type_table[m.type.unqualified()];
        while (t->kind == Type::Kind::Array)
            t = &type_table[t->operand.unqualified()];
        if (t->kind == Type::Kind::ClassType && t->entity != c &&
            has_default_member_initializer(class_of(t->entity)))
            return true;
    }
    return false;
}

/* whether every default member initializer of class c, and of the classes
   of its members, has only literals and operators (initializer_names_nothing):
   none reads a member, or anything, before its lifetime */
bool SemanticAnalysis::default_initializers_name_nothing(sema::Class c) const
{
    for (sema::Field member_index : c.members()) {
        const Entity &m = entity_table[member_index];
        if (m.details().default_initializer &&
            !initializer_names_nothing(m.details().default_initializer))
            return false;
        const struct Type *t = &type_table[m.type.unqualified()];
        while (t->kind == Type::Kind::Array)
            t = &type_table[t->operand.unqualified()];
        if (t->kind == Type::Kind::ClassType && t->entity != c &&
            !default_initializers_name_nothing(class_of(t->entity)))
            return false;
    }
    return true;
}

/* [dcl.init.aggr]/4: whether an element of an initializer list is the
   member's: all but an unnamed bit-field ([class.bit]/2) */
bool SemanticAnalysis::initializer_member(sema::Field member) const
{
    const Entity &m = entity_table[member];
    return !(m.bit_field && !m.name);
}

Optional<sema::Function>
SemanticAnalysis::element_destructor(QualifiedType type,
                                     QualifiedType &element) const
{
    element = type;
    element = element_type(element);
    if (type_table[element.unqualified()].kind != Type::Kind::ClassType)
        return {};
    return function_or_none(
        entity_table[type_table[element.unqualified()].entity]
            .details()
            .destructor);
}

Optional<sema::Function>
SemanticAnalysis::emitted_destructor(QualifiedType type,
                                     QualifiedType &element) const
{
    Optional<sema::Function> d = element_destructor(type, element);
    if (d && elided_destructor(d.value()))
        return {};
    return d;
}

/* [stmt.dcl]/2, [expr.call]/8: the object just made (the last of the
   evaluation's objects) of this type is destroyed when its scope ends */
void SemanticAnalysis::add_destroyed(ConstantEvaluation &state,
                                     QualifiedType type, uint32_t object)
{
    ConstantEvaluation::Destruction d;
    d.object = object;
    if (object == last_object)
        d.object = (state.objects.size() - 1);
    d.type = type;
    state.destructions.append(d);
}

/* [class.dtor]: the destructor of the object of the type at place, of each
   element of an array from the last ([dcl.init.aggr]/?, [class.dtor]/13:
   reverse order of the construction) */
Constness SemanticAnalysis::destroy_object(ConstantEvaluation &state,
                                           uint32_t place, QualifiedType type)
{
    QualifiedType element;
    const Optional<sema::Function> destructor =
        element_destructor(type, element);
    if (!destructor)
        return Constness::Constant;
    const struct Type record = type_table[type.unqualified()];
    if (record.kind == Type::Kind::Array) {
        const ConstantValue array = place_value(state, place);
        if (array.kind != ConstantValue::Kind::Array)
            return CONST_UNKNOWN;
        for (uint32_t i = array.count; i-- > 0;) {
            Constness c = destroy_object(
                state, element_place | (array.first + i), record.operand);
            if (c != Constness::Constant)
                return c;
        }
        return Constness::Constant;
    }
    ConstantValue self;
    self.kind = ConstantValue::Kind::Pointer;
    self.first = place;
    self.count = 1;
    if (!(place & element_place))
        self.stamp = state.objects[place].serial;
    bool returned = false;
    ConstantValue result;
    return evaluate_invocation(state, destructor.value(), self, 0, 0, returned,
                               result);
}

/* [intro.execution]/5: the end of a full-expression: the temporaries it
   made are destroyed, last first (the destructions past keep) */
Constness SemanticAnalysis::end_full_expression(ConstantEvaluation &state,
                                                size_t keep, Constness c,
                                                ConstantValue &result)
{
    while (state.destructions.size() > keep) {
        ConstantEvaluation::Destruction d =
            state.destructions[state.destructions.size() - 1];
        state.destructions.resize(state.destructions.size() - 1);
        if (c != Constness::Constant)
            continue;
        /* (a temporary bound to a reference member by a default member
           initializer is gone with the initialization's objects: clang 23
           runs no destructor for it [impl.clang]) */
        if (!(d.object & element_place) && d.object >= state.objects.size())
            continue;
        ScopedValue returned_value(result);
        uint32_t jump = state.jump;
        state.jump = JumpNone;
        c = destroy_object(state, d.object, d.type);
        state.jump = static_cast<uint8_t>(jump);
    }
    return c;
}

/* the end of a scope ([basic.stc.auto]/1): the objects declared since
   objects (and their elements) are destroyed, last first, then go.  Only
   an evaluation that is going on has destructors to run. */
Constness SemanticAnalysis::leave_scope(ConstantEvaluation &state,
                                        size_t objects, size_t elements,
                                        bool &returned, ConstantValue &result,
                                        Constness c)
{
    while (!state.destructions.empty() &&
           state.destructions[state.destructions.size() - 1].object >=
               objects) {
        ConstantEvaluation::Destruction d =
            state.destructions[state.destructions.size() - 1];
        state.destructions.resize(state.destructions.size() - 1);
        if (c != Constness::Constant)
            continue;
        /* the value a return statement gave stays while they run */
        bool destroyed_returned = false;
        ScopedValue returned_value(result);
        uint32_t jump = state.jump;
        state.jump = JumpNone;
        c = destroy_object(state, d.object, d.type);
        state.jump = static_cast<uint8_t>(jump);
        (void)destroyed_returned;
    }
    /* [class.temporary]/6: a temporary bound to a reference declared in
       the scope (int &&c = 4;) ends with it; one pinned above the floor
       stays in place, so a pointer kept to it is made stale */
    for (size_t i = objects; i < state.objects.size(); i++) {
        ConstantEvaluation::Object &o = state.objects[i];
        if (o.temporary && o.frame == state.frame && !o.literal && !o.heap &&
            !o.extended_static)
            o.serial = ++state.serials;
    }
    restore(state, objects, kept_elements(state, elements, returned, result));
    return c;
}

/* the objects and elements made so far stay to the end of the evaluation:
   a variable of static storage duration made on its first use inside an
   invocation outlives it (a pointer to it may be the invocation's result) */
void SemanticAnalysis::pin_objects(ConstantEvaluation &state) const
{
    state.object_floor = state.objects.size();
    state.element_floor = state.elements.size();
}

/* the object of entity e in the invocation being evaluated, or none */
uint32_t SemanticAnalysis::frame_object(const ConstantEvaluation &state,
                                        sema::Declared e) const
{
    if (!state.frame)
        return no_frame_object;
    for (size_t i = state.objects.size(); i-- > 0;)
        if (state.objects[i].entity == e &&
            state.objects[i].frame == state.frame)
            return static_cast<uint32_t>(i);
    return no_frame_object;
}

ConstantValue &SemanticAnalysis::place_value(ConstantEvaluation &state,
                                             uint32_t place)
{
    if (place & element_place)
        return state.elements[place & ~element_place];
    return state.objects[place].value;
}

const ConstantValue &
SemanticAnalysis::place_value(const ConstantEvaluation &state,
                              uint32_t place) const
{
    if (place & element_place)
        return state.elements[place & ~element_place];
    return state.objects[place].value;
}

bool SemanticAnalysis::place_read_only(const ConstantEvaluation &state,
                                       uint32_t place) const
{
    if (place & element_place)
        return state.element_read_only[place & ~element_place] != 0;
    return state.objects[place].read_only;
}

/* [expr.const]/5.16: a place the evaluation may not modify; a speculative
   evaluation (__builtin_constant_p's operand) modifies only what it made */
bool SemanticAnalysis::place_unmodifiable(const ConstantEvaluation &state,
                                          uint32_t place) const
{
    if (place & element_place)
        return (place & ~element_place) < state.speculative_elements ||
               place_read_only(state, place);
    return place < state.speculative_objects || place_read_only(state, place);
}

bool SemanticAnalysis::evaluation_modified_outside_object() const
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
Constness SemanticAnalysis::evaluate_initialization(ConstantEvaluation &state,
                                                    QualifiedType t,
                                                    SemanticIndex init,
                                                    bool read_only,
                                                    uint32_t place)
{
    /* a compacted array's zeros (repeated_value) */
    if (init && init != zero_initializer && init != zero_fill &&
        semantics[init].kind == SemanticNode::Kind::Zero &&
        semantics[init].value)
        init = zero_fill;
    bool zero = init == zero_initializer || init == zero_fill ||
                (init && semantics[init].kind == SemanticNode::Kind::Zero);
    const struct Type record = type_table[t.unqualified()];
    place = empty_base_target(state, t, place);
    /* [ext:clang_atomic] _Atomic(T) (std::atomic's member) is initialized
       as T is; no constant expression reads it (its loads are not
       constexpr) */
    if (record.kind == Type::Kind::Atomic)
        return evaluate_initialization(state, record.operand, init, read_only,
                                       place);
    if (record.kind == Type::Kind::LvalueReference ||
        record.kind == Type::Kind::RvalueReference) {
        /* [dcl.init.ref]: the reference is the pointer to the object it
           is bound to */
        /* (a member the constructor's mem-initializer binds later: no
           binding yet, as an indeterminate value, [basic.indet]/1;
           [dcl.init]/6: zero-initialization of a reference performs no
           initialization) */
        if (!init || zero) {
            place_value(state, place) = ConstantValue();
            return Constness::Constant;
        }
        ConstantValue v;
        Constness c = evaluate_node(state, init, v);
        if (c != Constness::Constant)
            return c;
        if (v.kind != ConstantValue::Kind::Pointer || !v.count)
            return CONST_UNKNOWN;
        place_value(state, place) = v;
        return c;
    }
    if (record.kind == Type::Kind::Complex) {
        ConstantValue v;
        if (zero) {
            FundamentalType f = evaluated_type(record.operand);
            if (f == FundamentalType::None)
                return CONST_UNKNOWN;
            ConstantValue z;
            z.kind = ConstantValue::Kind::Floating;
            z.floating = 0.0;
            v.kind = ConstantValue::Kind::Array;
            v.first = state.elements.size();
            v.count = 2;
            state.elements.append(z);
            state.elements.append(z);
            state.element_read_only.append(read_only);
            state.element_read_only.append(read_only);
        } else {
            Constness c = evaluate_node(state, init, v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::Array || v.count != 2)
                return CONST_UNKNOWN;
        }
        place_value(state, place) = v;
        return Constness::Constant;
    }
    bool lanes = is_vector_kind(record.kind);
    if (record.kind != Type::Kind::Array &&
        record.kind != Type::Kind::ClassType && !lanes) {
        ConstantValue v;
        Constness c = Constness::Constant;
        bool pointer = record.kind == Type::Kind::Pointer;
        bool to_member = record.kind == Type::Kind::PointerToMember;
        FundamentalType f = evaluated_type(t);
        if (f == FundamentalType::None && !pointer && !to_member)
            return CONST_UNKNOWN;
        /* a null pointer's zero ([conv.ptr]/1) */
        if (zero && pointer)
            v.kind = ConstantValue::Kind::Pointer;
        else if (zero && to_member)
            v.kind = ConstantValue::Kind::MemberPointer;
        else if (zero)
            v = value_of(f, 0);
        else if (init)
            c = evaluate_node(state, init, v);
        if (c == Constness::Constant)
            place_value(state, place) = v;
        return c;
    }
    uint32_t given = 0;
    NodeList items;
    uint32_t count = 0;
    Optional<sema::Class> c_class;
    if (lanes) {
        /* [ext:gnu_vector_size] the lanes as an array's elements */
        if (record.bound > constant_full_expression_limit)
            return CONST_UNKNOWN;
        count = static_cast<uint32_t>(record.bound);
    } else if (record.kind == Type::Kind::Array) {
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
        c_class = evaluated_class(t);
        if (!c_class)
            return CONST_UNKNOWN;
        const Entity &c = entity_table[*c_class];
        count = c.member_count;
        /* [dcl.init]/6: to zero-initialize an object of class type is to
           zero-initialize each non-static data member and each base class
           subobject, whatever its constructors (a base with data is a
           member of the list: base-clause.cpp; an empty one has no
           element).  A `zero` that stands for value-initialization of a
           class with a constructor ([dcl.init]/8) runs that constructor,
           which is not this */
        if (zero && init != zero_fill &&
            ((c_class->has_constructors() && !c_class->constructs_nothing()) ||
             has_default_member_initializer(*c_class)))
            return CONST_UNKNOWN;
    }
    if (init && !zero) {
        SemanticNode::Kind k = semantics[init].kind;
        if (k == SemanticNode::Kind::Construct && c_class &&
            !semantics[init].as<SemanticNode::Kind::Construct>().object()) {
            /* the object is made first, its members indeterminate (zero
               when the construct says so, [dcl.init]/8.2), then the
               constructor runs on it */
            SemanticIndex first = {};
            if (semantics[init].op || state.zeroed)
                first = zero_fill;
            Constness c =
                evaluate_initialization(state, t, first, read_only, place);
            if (c != Constness::Constant)
                return c;
            return evaluate_construct(state, init, place);
        }
        /* [dcl.init]/7: each element of an array of class type is
           default-initialized, by the one construct node */
        if (k == SemanticNode::Kind::Construct && !c_class &&
            !semantics[init].as<SemanticNode::Kind::Construct>().object() &&
            record.kind == Type::Kind::Array) {
            auto first = state.elements.size();
            for (uint32_t i = 0; i < count; i++) {
                state.elements.append(ConstantValue());
                state.element_read_only.append(read_only);
            }
            ConstantValue whole;
            whole.kind = ConstantValue::Kind::Array;
            whole.first = first;
            whole.count = count;
            place_value(state, place) = whole;
            for (uint32_t i = 0; i < count; i++) {
                Constness c = evaluate_initialization(
                    state, record.operand, init, read_only,
                    element_place | (first + i));
                if (c != Constness::Constant)
                    return c;
            }
            return Constness::Constant;
        }
        if (k == SemanticNode::Kind::StringLiteral && !c_class) {
            /* [dcl.init.string]/1: "An array of ordinary character type
               ... may be initialized by an ordinary string-literal":
               "successive characters of the string-literal initialize the
               elements of the array", the elements the literal does not
               reach are zero-initialized (/3) */
            FundamentalType unit = evaluated_type(record.operand);
            if (unit == FundamentalType::None)
                return CONST_UNKNOWN;
            uint32_t object = 0;
            Constness c = evaluate_object(state, init, object);
            if (c != Constness::Constant)
                return c;
            const ConstantValue literal = state.objects[object].value;
            if (literal.kind != ConstantValue::Kind::Array ||
                literal.first + literal.count > state.elements.size())
                return CONST_UNKNOWN;
            auto first = state.elements.size();
            for (uint32_t i = 0; i < count; i++) {
                ConstantValue element = value_of(unit, 0);
                if (i < literal.count)
                    element = state.elements[literal.first + i];
                state.elements.append(element);
                state.element_read_only.append(read_only);
            }
            ConstantValue whole;
            whole.kind = ConstantValue::Kind::Array;
            whole.first = first;
            whole.count = count;
            place_value(state, place) = whole;
            return Constness::Constant;
        }
        if (k != SemanticNode::Kind::InitializerList && lanes) {
            /* a vector computed: its lanes' own copy */
            ConstantValue v;
            Constness c = evaluate_node(state, init, v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::Array || v.count != count)
                return CONST_UNKNOWN;
            place_value(state, place) = copy_value(state, v, read_only);
            return Constness::Constant;
        }
        if (k != SemanticNode::Kind::InitializerList) {
            /* a copy of a class object ([class.copy.ctor]/14) or a value
               a call returned */
            if (!c_class)
                return CONST_UNKNOWN;
            ConstantValue v;
            Constness c = evaluate_node(state, init, v);
            if (c != Constness::Constant)
                return c;
            if (!is_object_value(v)) {
                if (semantics[init].kind == SemanticNode::Kind::Entity &&
                    c_class && !empty_class(*c_class) && !state.potential) {
                    const sema::Declared ie_handle =
                        semantics[init].declared_a();
                    const Entity &ie = ie_handle.entity();
                    if (ie.kind == Entity::Kind::Variable && !ie.constexpr_)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::read_non_constexpr_variable);
                }
                return CONST_UNKNOWN;
            }
            place_value(state, place) = copy_value(state, v, read_only);
            return Constness::Constant;
        }
        given = semantics[init]
                    .as<SemanticNode::Kind::InitializerList>()
                    .elements_count();
        items = semantics.nodes(semantics[init]
                                    .as<SemanticNode::Kind::InitializerList>()
                                    .elements_first());
    }
    /* [dcl.init.aggr]/4: the elements the list covers: an unnamed
       bit-field has no initializer and is zero */
    if (c_class && entity_table[*c_class].union_)
        return evaluate_union_initialization(state, init, zero, given, items,
                                             read_only, place, c_class);
    uint32_t listed = count;
    if (c_class) {
        listed = 0;
        for (sema::Field member : c_class->members())
            if (initializer_member(field_of(member)))
                listed++;
    }
    /* a list that has an item for each member, the unnamed bit-fields
       too (a constructor's, one per member in order) */
    bool all_members = c_class && init && listed != count && given == count;
    if (!all_members &&
        (given > listed || (c_class && init && !zero && given != listed)))
        return CONST_UNKNOWN;
    /* an object made again at its place (a constructor's initialization of
       a member the object's own allocation made) keeps the elements it
       has: those made now would be above the invocation's and go with it
       ([basic.stc.auto]/1) while the object holds them */
    const ConstantValue held = place_value(state, place);
    auto first = state.elements.size();
    ConstantValue::Kind shape = ConstantValue::Kind::Array;
    if (c_class)
        shape = ConstantValue::Kind::ClassObject;
    if (held.kind == shape && held.count == count &&
        (!c_class || held.designator == as_declared(c_class)) &&
        held.first + count <= state.elements.size()) {
        first = held.first;
        /* (a member that is itself a class keeps its elements for its own
           initialization to find, which clears them: new ones would go
           with the invocation too.  Not one with a destructor, whose
           lifetime the evaluation does not follow through this) */
        for (uint32_t i = 0; i < count; i++) {
            const ConstantValue kept = state.elements[first + i];
            bool kept_class = kept.kind == ConstantValue::Kind::ClassObject &&
                              kept.designator &&
                              !destroys(class_of(kept.designator.value()));
            bool kept_array = kept.kind == ConstantValue::Kind::Array &&
                              state.reusing_storage;
            if ((init && !state.reusing_storage) ||
                (!kept_class && !kept_array))
                state.elements[first + i] = ConstantValue();
            state.element_read_only[first + i] = read_only;
        }
    } else {
        for (uint32_t i = 0; i < count; i++) {
            state.elements.append(ConstantValue());
            state.element_read_only.append(read_only);
        }
    }
    ConstantValue v;
    v.kind = ConstantValue::Kind::Array;
    if (c_class) {
        v.kind = ConstantValue::Kind::ClassObject;
        v.designator = *c_class;
    }
    v.first = first;
    v.count = count;
    place_value(state, place) = v;
    uint32_t item = 0;
    for (uint32_t i = 0; i < count; i++) {
        SemanticIndex element = {};
        bool listed_member = true;
        if (c_class)
            listed_member = initializer_member(field_of(
                class_members[entity_table[*c_class].first_member + i]));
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
        QualifiedType et = record.operand;
        if (c_class) {
            const Entity &x = entity_table[*c_class];
            et = entity_table[class_members[x.first_member + i]].type;
        }
        Constness c{};
        if (c_class && element != zero_initializer && element != zero_fill &&
            semantics[element].kind ==
                SemanticNode::Kind::DefaultMemberInitializer) {
            /* [dcl.init.aggr]/5.1, [class.mem]/6: the default member
               initializer's `this` is the aggregate, whose earlier elements
               are stored; evaluated in a frame of its own */
            const SemanticNode wrapper = semantics[element];
            ConstantEvaluation::Object self;
            self.entity = declared_or_none(
                wrapper.as<SemanticNode::Kind::DefaultMemberInitializer>()
                    .this_object());
            self.frame = state.frames + 1;
            self.value.kind = ConstantValue::Kind::Pointer;
            self.value.first = place;
            self.value.count = 1;
            if (!(place & element_place))
                self.value.stamp = state.objects[place].serial;
            size_t saved_objects = state.objects.size();
            uint32_t caller = state.frame, caller_frames = state.frames;
            state.frames = state.frames + 1;
            state.frame = state.frames;
            append_object(state, self);
            c = evaluate_initialization(
                state, et,
                wrapper.as<SemanticNode::Kind::DefaultMemberInitializer>()
                    .initializer(),
                read_only, element_place | (first + i));
            if (state.objects.size() > saved_objects)
                state.truncate_objects(saved_objects);
            state.frame = caller;
            state.frames = caller_frames;
        } else {
            c = evaluate_initialization(state, et, element, read_only,
                                        element_place | (first + i));
        }
        if (c != Constness::Constant)
            return c;
        /* [class.bit]/1: a bit-field initialized holds the value modulo
           2^width as one assigned does */
        if (c_class) {
            const sema::Field member =
                class_members[entity_table[*c_class].first_member + i];
            if (entity_table[member].bit_field)
                place_value(state, element_place | (first + i)) =
                    bit_field_member_stored(
                        member,
                        place_value(state, element_place | (first + i)));
        }
    }
    return Constness::Constant;
}

/* count new elements, the slots of a union's members, none active */
template <class State>
uint32_t inactive_slots(State &state, uint32_t count, bool read_only)
{
    const auto base = state.elements.size();
    ConstantValue slot;
    slot.inactive = true;
    for (uint32_t i = 0; i < count; i++) {
        state.elements.append(slot);
        state.element_read_only.append(read_only);
    }
    return base;
}

/*
 * [class.union]/2, [dcl.init.aggr]/5.2, [dcl.init]/6: the union object at
 * place has one slot, its active member's value: none while no member is
 * active (the object made, a constructor to follow); zero-initialized, the
 * first member is; a list gives the first member or the designated one
 * (the list node's a) its one initializer.
 */
Constness SemanticAnalysis::evaluate_union_initialization(
    ConstantEvaluation &state, SemanticIndex init, bool zero, uint32_t given,
    NodeList items, bool read_only, uint32_t place,
    Optional<sema::Class> c_entity_class)
{
    const Entity &u = entity_table[c_entity_class];
    const ConstantValue held = place_value(state, place);
    ConstantValue v;
    v.kind = ConstantValue::Kind::UnionObject;
    v.designator = as_declared(c_entity_class);
    v.count = 1;
    if (held.kind == ConstantValue::Kind::UnionObject &&
        held.designator == as_declared(c_entity_class) &&
        held.first < state.elements.size()) {
        v.base = held.base;
        v.extent = held.extent;
        retire_element(state, held.first);
    } else {
        /* (a union of no member has a slot too, which holds nothing) */
        v.extent = u.member_count;
        if (!v.extent)
            v.extent = 1;
        v.base = inactive_slots(state, v.extent, read_only);
    }
    v.first = v.base;
    place_value(state, place) = v;
    if (!init)
        return Constness::Constant;
    Optional<sema::Field> member = {};
    SemanticIndex value = zero_initializer;
    if (!zero) {
        if (semantics[init].kind != SemanticNode::Kind::InitializerList ||
            given > 1)
            return CONST_UNKNOWN;
        member = field_or_none(semantics[init]
                                   .as<SemanticNode::Kind::InitializerList>()
                                   .union_member());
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
        return Constness::Constant;
    activate_union_member(state, place, member.value());
    const uint32_t slot = place_value(state, place).first;
    state.element_read_only[slot] = read_only;
    return evaluate_initialization(state, entity_table[member].type, value,
                                   read_only, element_place | slot);
}

/* [class.union]/2: the lifetime of the object in the element and of its
   subobjects has ended with another member's becoming active */
void SemanticAnalysis::retire_element(ConstantEvaluation &state,
                                      uint32_t element)
{
    const ConstantValue v = state.elements[element];
    if (v.kind == ConstantValue::Kind::Array || is_object_value(v))
        for (uint32_t i = 0; i < v.count; i++)
            retire_element(state, v.first + i);
    ConstantValue retired;
    retired.inactive = true;
    state.elements[element] = retired;
}

uint32_t SemanticAnalysis::union_member_slot(sema::Class union_class,
                                             sema::Field member) const
{
    const Entity &u = entity_table[union_class];
    for (uint32_t i = 0; i < u.member_count; i++)
        if (class_members[u.first_member + i] == member)
            return i;
    return 0;
}

/* makes member the active one of the union at place, its slot holding no
   value yet; each member keeps its slot, so that a pointer to it designates
   the member again once it is active again ([basic.life]/8) */
void SemanticAnalysis::activate_union_member(ConstantEvaluation &state,
                                             uint32_t place, sema::Field member)
{
    const ConstantValue held = place_value(state, place);
    const uint32_t slot =
        held.base +
        union_member_slot(class_of(held.designator.value()), member);
    retire_element(state, held.first);
    state.elements[slot] = ConstantValue();
    ConstantValue &v = place_value(state, place);
    v.first = slot;
    v.member = member;
}

Optional<sema::Class> SemanticAnalysis::evaluated_class(QualifiedType t) const
{
    const struct Type &record = type_table[t.unqualified()];
    if (record.kind != Type::Kind::ClassType)
        return {};
    const Entity &x = entity_table[record.entity];
    if (!x.defined || entity_table[record.entity].details().virtual_base_count)
        return {};
    return class_or_none(t);
}

/* the value v of a class or array stored in the object at place: the
   elements one by one into those the object has, when it has them (a
   store is not a new object, whose elements would be above the
   invocation's and go with it), else v as it is */
void SemanticAnalysis::assign_value(ConstantEvaluation &state, uint32_t place,
                                    const ConstantValue &v)
{
    const ConstantValue held = place_value(state, place);
    if (v.kind == ConstantValue::Kind::UnionObject &&
        held.kind == ConstantValue::Kind::UnionObject &&
        held.designator == v.designator && held.first != v.first &&
        held.count == v.count) {
        /* [class.copy.assign]/10: a union is copied as its object
           representation: the active member of the source becomes the
           target's; a source with none (a union object whose constructor
           started no member's lifetime) leaves the target with none */
        if (!v.member) {
            if (held.member) {
                retire_element(state, held.first);
                place_value(state, place).member = {};
            }
            return;
        }
        const ConstantValue e = state.elements[v.first];
        activate_union_member(state, place, v.member.value());
        const uint32_t slot = place_value(state, place).first;
        if (is_object_value(e) || e.kind == ConstantValue::Kind::Array)
            state.elements[slot] = copy_value(state, e, false);
        else
            state.elements[slot] = e;
        return;
    }
    if ((v.kind != ConstantValue::Kind::Array &&
         v.kind != ConstantValue::Kind::ClassObject) ||
        held.kind != v.kind || held.count != v.count ||
        held.designator != v.designator || held.first == v.first) {
        place_value(state, place) = v;
        return;
    }
    for (auto [i, element] : enumerate(state.elements.run(v.first, v.count))) {
        const ConstantValue e = element;
        assign_value(state, element_place | (held.first + i), e);
    }
}

ConstantValue SemanticAnalysis::copy_value(ConstantEvaluation &state,
                                           const ConstantValue &v,
                                           bool read_only)
{
    if (v.kind != ConstantValue::Kind::Array &&
        v.kind != ConstantValue::Kind::ClassObject &&
        v.kind != ConstantValue::Kind::UnionObject)
        return v;
    ConstantValue r = v;
    if (v.kind == ConstantValue::Kind::UnionObject) {
        r.base = inactive_slots(state, v.extent, read_only);
        r.first = r.base + (v.first - v.base);
        const ConstantValue e = state.elements[v.first];
        const ConstantValue copied = copy_value(state, e, read_only);
        state.elements[r.first] = copied;
        return r;
    }
    r.first = state.elements.size();
    for (uint32_t i = 0; i < v.count; i++) {
        state.elements.append(ConstantValue());
        state.element_read_only.append(read_only);
    }
    for (uint32_t i = 0; i < v.count; i++) {
        ConstantValue e = state.elements[v.first + i];
        ConstantValue copied = copy_value(state, e, read_only);
        state.elements[r.first + i] = copied;
    }
    return r;
}

bool SemanticAnalysis::function_pointer_type(QualifiedType t) const
{
    const struct Type &p = type_table[t.unqualified()];
    return p.kind == Type::Kind::Pointer &&
           type_table[p.operand.unqualified()].kind == Type::Kind::Function;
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
Constness SemanticAnalysis::accessed_member(ConstantEvaluation &state,
                                            SemanticIndex node,
                                            Optional<sema::Declared> &member)
{
    const SemanticNode x = semantics[node];
    ConstantValue p;
    uint32_t outer_reading = state.reading;
    state.reading = 0;
    Constness c = evaluate_node(
        state, x.as<SemanticNode::Kind::MemberPointerAccess>().pointer(), p);
    state.reading = outer_reading;
    if (c != Constness::Constant)
        return c;
    if (p.kind != ConstantValue::Kind::MemberPointer)
        return CONST_UNKNOWN;
    if (!p.designator)
        return CONST_NOT_CONSTANT;
    const struct Type &pointer = type_table
        [semantics[x.as<SemanticNode::Kind::MemberPointerAccess>().object()]
             .type.unqualified()];
    if (pointer.kind != Type::Kind::Pointer)
        return CONST_UNKNOWN;
    const struct Type &object = type_table[pointer.operand.unqualified()];
    /* (a variant member of an anonymous union: its object's member,
       which the object's value does not list) */
    const sema::Scope holder = scope_at(entity_table[p.designator].enclosing);
    if (object.kind != Type::Kind::ClassType ||
        entity_table[p.designator].virtual_ ||
        (entity_table[holder].kind == Entity::Kind::ClassType &&
         entity_table[holder].details().anonymous_object))
        return CONST_UNKNOWN;
    member = p.designator;
    return Constness::Constant;
}

/* [expr.static.cast]/12: a member pointer converted to one of class
   target "points to the original member" when target is, or is a base or
   derived class of, the member's class; otherwise the behavior is
   undefined.  (A member of a base target has more than one subobject of
   would need the conversion's path: not followed) */
Constness
SemanticAnalysis::converted_member_class(Optional<sema::Class> target,
                                         sema::Class member_class) const
{
    if (!target || target == member_class)
        return Constness::Constant;
    uint32_t below = base_subobjects(target->to_class(), member_class);
    if (below > 1)
        return CONST_UNKNOWN;
    if (below || base_subobjects(member_class, target->to_class()))
        return Constness::Constant;
    return CONST_NOT_CONSTANT_RULE;
}

/* the object of unknown origin the reference e designates
   ([expr.const]/5.12): one per reference, named twice the same */
uint32_t SemanticAnalysis::unknown_referent_object(ConstantEvaluation &state,
                                                   sema::Declared e)
{
    for (size_t i = 0; i < state.objects.size(); i++)
        if (state.objects[i].unknown_referent && state.objects[i].entity == e)
            return static_cast<uint32_t>(i);
    ConstantEvaluation::Object o;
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
    auto object = state.objects.size();
    append_object(state, o);
    return object;
}

/* whether the member node is a lambda's capture by reference, of class
   type, named through a `this` no invocation of the evaluation has (the
   closure object is not known) */
bool SemanticAnalysis::captured_reference_outside(
    const ConstantEvaluation &state, SemanticIndex node) const
{
    const SemanticNode x = semantics[node];
    /* (a captured reference's referent is of unknown origin, which
       C++23's P2280R4 allows; a captured object is the object) */
    if (!x.declared_b().entity().captures_object &&
        !tokens.files.behavior.has(
            LanguageFeature::UnknownReferencesInConstantExpressions))
        return false;
    if (semantics[x.as<SemanticNode::Kind::Member>().object()].kind !=
        SemanticNode::Kind::Indirection)
        return false;
    SemanticIndex of = semantics[x.as<SemanticNode::Kind::Member>().object()]
                           .as<SemanticNode::Kind::Indirection>()
                           .operand();
    while (semantics[of].kind == SemanticNode::Kind::Conversion)
        of = semantics[of].as<SemanticNode::Kind::Conversion>().operand();
    if (semantics[of].kind != SemanticNode::Kind::Entity ||
        !semantics[of].as<SemanticNode::Kind::Entity>().entity())
        return false;
    const sema::Declared self_handle = semantics[of].declared_a();
    const Entity &self = self_handle.entity();
    if (self.kind != Entity::Kind::Variable || self.name ||
        !closure_this(self) ||
        frame_object(state, semantics[of].declared_a()) != no_frame_object)
        return false;
    const struct Type &member =
        type_table[x.declared_b().entity().type.unqualified()];
    return member.kind == Type::Kind::LvalueReference ||
           member.kind == Type::Kind::RvalueReference;
}

/* whether `this` (the variable e) is a lambda's call operator's: its
   captures are named through it ([expr.prim.lambda.capture]/11), which
   [expr.const]/5.1 does not count as a use of `this` */
bool SemanticAnalysis::closure_this(const Entity &e) const
{
    sema::Scope scope = e.enclosing;
    while (!scope.is_global() &&
           entity_table[scope].kind != Entity::Kind::ClassType)
        scope = scope.parent();
    return !scope.is_global() && entity_table[scope].details().lambda;
}

/* the complete object the pointer p points into or past, as a key: an
   array object's elements (its base) or an object; 0 when it is a
   subobject or not known */
uint64_t SemanticAnalysis::complete_object_of(const ConstantEvaluation &state,
                                              const ConstantValue &p) const
{
    if (p.extent && p.base != single_object_base) {
        if (p.base >= opaque_array_base && p.base < unknown_bound_base)
            return (uint64_t{2} << 32) | p.base;
        for (const auto &o : state.objects)
            if (o.value.kind == ConstantValue::Kind::Array &&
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
Constness SemanticAnalysis::complete_object_has_member(QualifiedType t,
                                                       sema::Class target) const
{
    /* (an array's element: a complete object too) */
    t = element_type(t);
    const struct Type &whole = type_table[t.unqualified()];
    if (whole.kind != Type::Kind::ClassType || !whole.entity)
        return CONST_UNKNOWN;
    if (whole.entity == target)
        return Constness::Constant;
    uint32_t bases = base_subobjects(class_of(t), target);
    if (!bases)
        return CONST_NOT_CONSTANT_RULE;
    if (bases == 1 && empty_class(class_of(t)))
        return Constness::Constant;
    return CONST_UNKNOWN;
}

/* [expr.mptr.oper]/4: "If the dynamic type of E1 does not contain the
   member to which E2 refers, the behavior is undefined": the subobject of
   the member's class in the object at place, a base class subobject of it
   or the most derived object it is part of */
Constness SemanticAnalysis::member_class_place(const ConstantEvaluation &state,
                                               uint32_t place,
                                               sema::FieldOrFunction member,
                                               uint32_t &out) const
{
    sema::Scope target = entity_table[member].enclosing;
    /* (a static object whose value is not loaded: its declared class) */
    if (!(place & element_place) && state.objects[place].opaque &&
        state.objects[place].entity) {
        out = place;
        return complete_object_has_member(
            entity_table[state.objects[place].entity.value()].type,
            target.to_class());
    }
    /* (a base subobject of such a variable: the member is in the complete
       object, [expr.mptr.oper]/4's dynamic type) */
    if (!(place & element_place) && state.objects[place].static_part) {
        uint32_t root = place;
        /* (up through base class links only: a data member is an object
           of its own, with its own offset in the whole) */
        while (state.objects[root].static_part &&
               part_entity(state.objects[root].part_key) &&
               entity_table[part_entity(state.objects[root].part_key).value()]
                   .base_subobject)
            root = state.objects[root].part_of;
        Optional<sema::Declared> variable = state.objects[root].entity;
        if (variable) {
            const struct Type &k =
                type_table[entity_table[variable].type.unqualified()];
            if (k.kind == Type::Kind::ClassType &&
                (k.entity == target ||
                 base_subobjects(class_of(k.entity),
                                 declared_or_none(target)) == 1)) {
                out = root;
                return Constness::Constant;
            }
        }
    }
    /* (a base of such an object, &t converted: the class of the pointer
       its tree makes) */
    if (!(place & element_place) && state.objects[place].opaque &&
        !state.objects[place].heap && state.objects[place].tree) {
        const struct Type &pointer =
            type_table[semantics[state.objects[place].tree].type.unqualified()];
        if (pointer.kind != Type::Kind::Pointer)
            return CONST_UNKNOWN;
        const struct Type &k = type_table[pointer.operand.unqualified()];
        if (k.kind != Type::Kind::ClassType)
            return CONST_UNKNOWN;
        if (k.entity != target &&
            base_subobjects(class_of(pointer.operand),
                            declared_or_none(target)) == 0) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_UNKNOWN;
        }
        if (k.entity != target &&
            base_subobjects(class_of(pointer.operand),
                            declared_or_none(target)) != 1)
            return CONST_UNKNOWN;
        out = place;
        return Constness::Constant;
    }
    /* (a class with more than one subobject of the member's class: which
       one is the conversions' path, not followed) */
    auto unique = [&](uint32_t at) {
        const ConstantValue &k = place_value(state, at);
        return k.kind == ConstantValue::Kind::ClassObject &&
               (k.designator == declared_or_none(target) ||
                base_subobjects(class_of(k.designator.value()),
                                declared_or_none(target)) == 1);
    };
    if (unique(place) &&
        subobject_of_class(state, place, target.to_class(), out))
        return Constness::Constant;
    if (unique(place) && empty_class(target.to_class())) {
        out = place;
        return Constness::Constant;
    }
    uint32_t whole = most_derived_place(state, place, true);
    if (whole != place && unique(whole) &&
        subobject_of_class(state, whole, target.to_class(), out))
        return Constness::Constant;
    if (whole != place &&
        place_value(state, whole).kind == ConstantValue::Kind::ClassObject &&
        base_subobjects(class_of(place_value(state, whole).designator.value()),
                        declared_or_none(target)))
        return CONST_UNKNOWN;
    const ConstantValue &o = place_value(state, place);
    if (o.kind == ConstantValue::Kind::ClassObject && o.designator &&
        o.designator != declared_or_none(target) &&
        !base_subobjects(class_of(o.designator.value()),
                         declared_or_none(target)))
        return CONST_NOT_CONSTANT_RULE;
    return CONST_UNKNOWN;
}

/* [expr.context]/2: a discarded-value expression, evaluated for its
   effects; a class prvalue whose class has a destructor is a temporary
   destroyed at the end of the full-expression ([class.temporary]/4) */
Constness SemanticAnalysis::evaluate_discarded(ConstantEvaluation &state,
                                               SemanticIndex node)
{
    QualifiedType destroyed;
    if (semantics[node].category == ValueCategory::Prvalue &&
        evaluated_class(semantics[node].type) &&
        element_destructor(semantics[node].type, destroyed)) {
        uint32_t temporary = 0;
        return evaluate_object(state, node, temporary);
    }
    /* [impl.clang] with P2280R4 (C++23) a static reference named,
       discarded, in its own initializer is no use of it ((rr, y); a local
       one's is, int &x = (x, y)) */
    if (tokens.files.behavior.has(
            LanguageFeature::UnknownReferencesInConstantExpressions) &&
        semantics[node].kind == SemanticNode::Kind::Entity &&
        semantics[node].as<SemanticNode::Kind::Entity>().entity() &&
        semantics[node].category != ValueCategory::Prvalue) {
        Optional<sema::Declared> named = semantics[node].declared_or_none_a();
        if (state.initialized_variable && named == state.initialized_variable)
            return Constness::Constant;
        /* (or its initializer evaluated again where it is read) */
        for (const auto &o : state.objects)
            if (o.entity == named && !o.frame &&
                o.value.kind == ConstantValue::Kind::None && !o.opaque)
                return Constness::Constant;
    }
    /* (a fold discards a pointer converted to an integer as the pointer:
       its value is not needed, ((void)(intptr_t)&t, t)) */
    if (state.folding &&
        semantics[node].kind == SemanticNode::Kind::Conversion &&
        semantics[node].conversion() == ConversionKind::PointerToIntegral)
        node = semantics[node].as<SemanticNode::Kind::Conversion>().operand();
    ConstantValue discarded;
    return evaluate_node(state, node, discarded);
}

/* [expr.context]/2: *E as a discarded-value expression (the object
   expression of a static member, [expr.ref]/6.1) reads nothing: E's value
   is evaluated, and a pointer to an object whose lifetime ended designates
   it as well as any (clang: out_of_lifetime({})->k).  False for another
   node, or a pointer that is not to an object */
bool SemanticAnalysis::discarded_indirection(ConstantEvaluation &state,
                                             SemanticIndex node, Constness &c)
{
    ConstantValue p;
    Constness pc = Constness::Unknown;
    uint32_t outer_reading = state.reading;
    state.reading = 0;
    /* (E1[E2] is *(E1 + E2), [expr.sub]/2) */
    if (semantics[node].kind == SemanticNode::Kind::Indirection)
        pc = evaluate_node(
            state,
            semantics[node].as<SemanticNode::Kind::Indirection>().operand(), p);
    else if (semantics[node].kind == SemanticNode::Kind::Subscript &&
             !is_vector_kind(
                 type_table[semantics[semantics[node]
                                          .as<SemanticNode::Kind::Subscript>()
                                          .base()]
                                .type.unqualified()]
                     .kind))
        pc = evaluate_subscript_pointer(state, node, p);
    state.reading = outer_reading;
    if (semantics[node].kind != SemanticNode::Kind::Indirection &&
        semantics[node].kind != SemanticNode::Kind::Subscript)
        return false;
    /* (or one past the end of an array, a single object's too: it
       designates no object, and none is read, (&s)[1].k) */
    bool past_the_end = p.extent && p.offset == p.extent;
    if (pc != Constness::Constant || p.kind != ConstantValue::Kind::Pointer ||
        !p.count || (!p.stamp && !past_the_end))
        return false;
    c = Constness::Constant;
    return true;
}

/* the object the evaluation has for the variable or function, one whose
   lifetime did not begin within it */
bool SemanticAnalysis::object_of_variable(const ConstantEvaluation &state,
                                          EntityIndex variable,
                                          uint32_t &object) const
{
    for (uint32_t i = 0; i < state.objects.size(); i++)
        if (index_of(state.objects[i].entity) == variable &&
            !state.objects[i].frame) {
            object = i;
            return true;
        }
    return false;
}

Constness SemanticAnalysis::evaluate_object(ConstantEvaluation &state,
                                            SemanticIndex node,
                                            uint32_t &object)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const SemanticNode x = semantics[node];
    ScopedValue<TokenIndex> operation_at(floating_at, x.at);
    Constness c{};
    if (node == state.evaluated_node && node) {
        state.evaluated_node = {};
        object = state.evaluated_object;
        return Constness::Constant;
    }
    switch (x.kind) {
    /* [expr.mptr.oper]/2: E1.*E2 to a data member is (*E1).m, m the
       member E2 points to; /4 (C++17): E1 is sequenced before E2 */
    case SemanticNode::Kind::MemberPointerAccess: {
        auto member_pointer_access_node =
            x.as<SemanticNode::Kind::MemberPointerAccess>();
        const struct Type &pointer =
            type_table[semantics[member_pointer_access_node.object()]
                           .type.unqualified()];
        ExpressionMeaning whole;
        whole.type = pointer.operand;
        whole.category = ValueCategory::Lvalue;
        whole.evaluation = Constness::Unknown;
        SemanticIndex whole_tree =
            expression_node(SemanticNode::Kind::Indirection, whole, x.at,
                            member_pointer_access_node.object());
        uint32_t whole_object = 0;
        c = evaluate_object(state, whole_tree, whole_object);
        if (c != Constness::Constant)
            return c;
        Optional<sema::Declared> member;
        c = accessed_member(state, node, member);
        if (c != Constness::Constant)
            return c;
        if (entity_table[member].kind == Entity::Kind::Function)
            return CONST_UNKNOWN;
        c = member_class_place(state, whole_object,
                               field_or_function_of(index_of(member)),
                               whole_object);
        if (c != Constness::Constant)
            return c;
        state.evaluated_node = whole_tree;
        state.evaluated_object = whole_object;
        ExpressionMeaning part;
        part.type = x.type;
        part.category = x.category;
        part.evaluation = Constness::Unknown;
        SemanticIndex part_tree =
            expression_node(SemanticNode::Kind::Member, part, x.at, whole_tree,
                            index_of(member).index());
        c = evaluate_object(state, part_tree, object);
        state.evaluated_node = {};
        return c;
    }
    /* [dcl.init.list]/5: the array of a std::initializer_list's backing
       ([ext:clang_initializer_list], analysis makes it a compound literal of
       the array type): a temporary of the evaluation */
    case SemanticNode::Kind::CompoundLiteral: {
        auto compound_literal_node =
            x.as<SemanticNode::Kind::CompoundLiteral>();
        ConstantEvaluation::Object o;
        o.frame = state.frame;
        object = state.objects.size();
        append_object(state, o);
        return evaluate_initialization(
            state, x.type, compound_literal_node.initializer(), false, object);
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = x.as<SemanticNode::Kind::ComplexPart>();
        if (x.op != 0 && x.op != 1)
            return CONST_UNKNOWN;
        uint32_t base = 0;
        c = evaluate_object(state, complex_part_node.operand(), base);
        if (c != Constness::Constant)
            return c;
        const ConstantValue &cv = place_value(state, base);
        if (cv.kind != ConstantValue::Kind::Array || cv.count != 2)
            return CONST_UNKNOWN;
        object = (cv.first + x.op) | element_place;
        return Constness::Constant;
    }
    case SemanticNode::Kind::Entity: {
        auto entity_node = x.as<SemanticNode::Kind::Entity>();
        object = frame_object(state, declared_of(entity_node.entity()));
        if (object != no_frame_object) {
            Type::Kind rk = type_table[entity_table[entity_node.entity()]
                                           .type.unqualified()]
                                .kind;
            if (rk != Type::Kind::LvalueReference &&
                rk != Type::Kind::RvalueReference)
                return Constness::Constant;
            /* [expr.type]/1: a reference designates the object
               it is bound to */
            const ConstantEvaluation::Object &r = state.objects[object];
            /* [basic.life]/1: a reference named in its own initializer
               is bound to nothing yet (int &x = x;) */
            if (!r.opaque && r.value.kind == ConstantValue::Kind::None &&
                !state.potential)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::reference_outside_lifetime);
            if (r.opaque || r.value.kind != ConstantValue::Kind::Pointer ||
                !r.value.count)
                return CONST_UNKNOWN;
            if (opaque_element_place(state, node, r.value, object))
                return Constness::Constant;
            return pointed_place(state, r.value, object);
        }
        const Entity &e = entity_table[entity_node.entity()];
        /* a reference usable in constant expressions designates the
           variable it is bound to ([expr.type]/1) */
        if (Optional<sema::Declared> referent =
                usable_referent(tokens.files.behavior, e)) {
            ExpressionMeaning named;
            named.category = ValueCategory::Lvalue;
            named.type = entity_table[referent.value()].type;
            named.evaluation = Constness::Unknown;
            SemanticIndex referent_tree =
                expression_node(SemanticNode::Kind::Entity, named, x.at,
                                referent->index().index());
            return evaluate_object(state, referent_tree, object);
        }
        Type::Kind tk = type_table[e.type.unqualified()].kind;
        bool scalar_variable = tk == Type::Kind::Pointer ||
                               tk == Type::Kind::PointerToMember ||
                               evaluated_type(e.type) != FundamentalType::None;
        /* a variable of static storage duration of scalar type: its address
           is a permitted result ([expr.const]/11), its value is read only
           when the variable is usable in constant expressions
           ([expr.const]/5.8) */
        /* [expr.const]/13, [expr.eq]/3: a function's address is a permitted
           result, one object per function whose value is not known: equal
           for the same function, unequal for different ones (a weak
           function's address may be null: weak_address) */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Function && e.name) {
            /* [impl.clang] a specialization's linkage is the weakest of its
               arguments': the address of one made with a member of an
               unnamed class computes the class's linkage, before a typedef
               name may give it one (clang's error): not modelled */
            if (e.instantiation) {
                const InstantiationRecord &made =
                    instantiations[e.instantiation];
                for (const TemplateArgument &a : template_arguments.run(
                         made.first_argument, made.argument_count)) {
                    if (a.kind != TemplateArgument::KindT::Type)
                        continue;
                    const struct Type &t = type_table[a.type.unqualified()];
                    if (t.kind != Type::Kind::ClassType &&
                        t.kind != Type::Kind::Enumeration)
                        continue;
                    for (sema::Scope c2 = declaring_scope(t.entity);
                         !c2.is_global(); c2 = c2.parent())
                        if (entity_table[c2].kind == Entity::Kind::ClassType &&
                            !entity_table[c2].name &&
                            !entity_table[c2].details().lambda &&
                            !entity_table[c2].defined)
                            return CONST_UNKNOWN;
                }
            }
            if (object_of_variable(state, entity_node.entity(), object))
                return Constness::Constant;
            ConstantEvaluation::Object o;
            o.entity = declared_or_none(entity_node.entity());
            o.opaque = true;
            object = state.objects.size();
            append_object(state, o);
            pin_objects(state);
            return Constness::Constant;
        }
        if (e.initializer_deferred)
            static_member_read = declared_or_none(entity_node.entity());
        /* a weak variable's address may be null (weak_address; a
           thread-local one's is compared like another's, but is no result:
           permitted_result), and [impl.clang] its initializer, which
           another definition may replace, is not read ("initializer of
           weak variable ... is not considered constant"): a scalar one's
           below, another's is not modelled */
        bool weak =
            e.kind == Entity::Kind::Variable && e.gnu_flags.has(GnuFlag::Weak);
        if (weak && !scalar_variable)
            return CONST_UNKNOWN;
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Variable && e.name && !e.automatic &&
            scalar_variable && !(e.constexpr_ && e.definition && !weak)) {
            if (object_of_variable(state, entity_node.entity(), object))
                return Constness::Constant;
            ConstantEvaluation::Object o;
            o.entity = declared_or_none(entity_node.entity());
            o.read_only = true;
            /* (a variable not classified yet, as one named in its own
               initializer: its address is a permitted result, a read of
               it is not decided) */
            if (e.usable == Constness::Unknown && !weak)
                o.opaque = true;
            else if (e.usable == Constness::Constant && !weak &&
                     tk != Type::Kind::Pointer && !e.type.cv().has(cv_volatile))
                o.value = value_of(evaluated_type(e.type), e.value);
            else if (state.folding && !weak && e.definition &&
                     e.usable == Constness::NotConstant &&
                     e.type.cv().has(cv_const) &&
                     !e.type.cv().has(cv_volatile) && is_integral(e.type)) {
                /* [impl.clang] a fold reads a const integral variable's
                   initializer as it is now, though it was not a constant
                   expression where it appeared (recurse2 = recurse1, defined
                   later: "variable length array folded to constant array") */
                FoldingRead folding_read(state.folding_reads,
                                         declared_of(entity_node.entity()));
                if (!folding_read.held)
                    return CONST_NOT_CONSTANT;
                object = state.objects.size();
                append_object(state, o);
                state.objects[object].read_only = false;
                Constness read = evaluate_own_initializer(state, e, object);
                state.objects[object].read_only = true;
                if (read == Constness::Constant)
                    pin_objects(state);
                return read;
            } else
                o.unusable = true;
            object = state.objects.size();
            append_object(state, o);
            pin_objects(state);
            return Constness::Constant;
        }
        /* [expr.const]/4: a constexpr reference (one of static storage
           duration or a local one read outside its function's
           evaluation) is usable in constant expressions: it designates
           the glvalue its initializer bound it to ([expr.type]/1) */
        bool static_reference = potentially_constant_reference(
            tokens.files.behavior, e, entity_table[e.enclosing]);
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Variable &&
            (e.constexpr_ || static_reference) && e.definition &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference)) {
            uint32_t reference = no_frame_object;
            for (size_t i = 0; i < state.objects.size(); i++)
                if (index_of(state.objects[i].entity) == entity_node.entity() &&
                    !state.objects[i].frame)
                    reference = static_cast<uint32_t>(i);
            if (reference == no_frame_object) {
                ConstantEvaluation::Object o;
                o.entity = declared_or_none(entity_node.entity());
                reference = state.objects.size();
                append_object(state, o);
                /* (another variable's initializer reads nothing of the
                   object the expression reads: its members designated
                   only are designated, designate_static_part) */
                size_t elements_before = state.elements.size();
                c = evaluate_own_initializer(state, e, reference);
                /* [expr.const]/2: one whose initializer is not a constant
                   expression is not constant-initialized, so not usable
                   (a constexpr one's declaration was ill-formed) */
                if (c == Constness::NotConstant) {
                    if ((evaluation_trace.not_constant_certain ||
                         !e.constexpr_) &&
                        !state.potential)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::variable_initializer);
                    if (!e.constexpr_)
                        return CONST_NOT_CONSTANT;
                }
                if (c != Constness::Constant)
                    return CONST_UNKNOWN;
                /* [expr.const]/4: a temporary it extends is usable only when
                   of const-qualified type; another is designated only (its
                   address is a constant, a read of it is not, /5.8).  An
                   object the binding did not mark is not followed */
                for (size_t i = reference + 1; i < state.objects.size(); i++) {
                    ConstantEvaluation::Object &t = state.objects[i];
                    if (t.entity || t.literal || t.frame != state.frame)
                        continue;
                    /* (the one the reference is bound to: its address is
                       &r) */
                    const ConstantValue &bound = state.objects[reference].value;
                    if (t.temporary && !e.automatic && e.definition &&
                        semantics[e.definition].kind ==
                            SemanticNode::Kind::BindReference &&
                        semantics[semantics[e.definition]
                                      .as<SemanticNode::Kind::BindReference>()
                                      .operand()]
                                .category == ValueCategory::Prvalue &&
                        bound.kind == ConstantValue::Kind::Pointer &&
                        bound.count && bound.first == i) {
                        ExpressionMeaning named;
                        named.type = e.type;
                        named.category = ValueCategory::Lvalue;
                        named.entity = declared_or_none(entity_node.entity());
                        SemanticIndex name =
                            expression_node(SemanticNode::Kind::Entity, named,
                                            x.at, entity_node.entity().index());
                        ExpressionMeaning address;
                        address.type = QualifiedType::make(
                            type_table.pointer_to(
                                type_table[e.type.unqualified()].operand),
                            cv_none);
                        address.category = ValueCategory::Prvalue;
                        address.evaluation = Constness::Unknown;
                        t.tree = expression_node(SemanticNode::Kind::Address,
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
                        t.value = ConstantValue();
                    } else if (!e.constexpr_) {
                        return CONST_UNKNOWN;
                    }
                }
                pin_objects(state);
            }
            const ConstantEvaluation::Object &r = state.objects[reference];
            if (r.value.kind == ConstantValue::Kind::None && !state.potential)
                return CONST_NOT_CONSTANT_NOTE(rule_note::variable_initializer);
            if (r.opaque || r.value.kind != ConstantValue::Kind::Pointer ||
                !r.value.count)
                return CONST_UNKNOWN;
            if (opaque_element_place(state, node, r.value, object))
                return Constness::Constant;
            return pointed_place(state, r.value, object);
        }
        /* [expr.const]/5.12 (before P2280R4): a reference with no preceding
           initialization (extern, defined later) is not usable (a
           specialization's may be instantiated later: not known) */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Variable && static_reference &&
            !e.defined && !e.instantiation &&
            !tokens.files.behavior.has(
                LanguageFeature::UnknownReferencesInConstantExpressions) &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference)) {
            if (state.potential)
                return CONST_NOT_CONSTANT;
            return CONST_NOT_CONSTANT_NOTE(rule_note::unknown_initializer);
        }
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Variable &&
            (!e.automatic || e.constexpr_) &&
            (tk == Type::Kind::Array || tk == Type::Kind::ClassType ||
             tk == Type::Kind::Complex || scalar_variable ||
             is_vector_kind(tk))) {
            /* [expr.const]/4: a constexpr array (a local one too, read
               outside its function's evaluation) is usable in constant
               expressions, its elements read as the evaluation needs
               them; another is not ([expr.const]/5.8) */
            /* [basic.life]/7: the variable named in its own initializer
               is the object being initialized */
            if (state.initialized_variable &&
                declared_or_none(entity_node.entity()) ==
                    state.initialized_variable &&
                (tk == Type::Kind::Array ||
                 (tk == Type::Kind::ClassType &&
                  is_aggregate(class_of(e.type)) &&
                  state.objects[0].value.kind != ConstantValue::Kind::None))) {
                /* (an aggregate its initializer list builds: its members
                   so far; one a constructor makes is not followed) */
                object = 0;
                return Constness::Constant;
            }
            if (object_of_variable(state, entity_node.entity(), object))
                return Constness::Constant;
            ConstantEvaluation::Object o;
            o.entity = declared_or_none(entity_node.entity());
            o.read_only = true;
            /* [expr.const]/5.8: a volatile object is never read */
            o.unusable = e.type.cv().has(cv_volatile);
            object = state.objects.size();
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
                o.static_unusable = !e.constexpr_ &&
                                    e.usable == Constness::NotConstant &&
                                    (tk != Type::Kind::ClassType ||
                                     !copy_reads_nothing(class_of(e.type)));
                o.outside = o.static_unusable;
                append_object(state, o);
                /* (named first inside an invocation, it outlives it: a
                   reference to it may be the invocation's result,
                   IEEEdouble() { return semIEEEdouble; }) */
                if (state.frame)
                    pin_objects(state);
                return Constness::Constant;
            }
            append_object(state, o);
            /* (its constructor runs on it as on a temporary: a constexpr
               object's members are modified only during its
               construction, [expr.const]/5.16) */
            state.objects[object].read_only = false;
            size_t elements = state.elements.size();
            c = evaluate_own_initializer(state, e, object);
            state.objects[object].read_only = true;
            for (size_t i = elements; i < state.elements.size(); i++)
                state.element_read_only[i] = 1;
            /* [expr.const]/4: a temporary its reference member extends is
               usable only when of const-qualified type; another is
               designated only, a read or a modification of it not constant
               (/5.8, /5.16: "read of temporary ... outside the expression
               that created the temporary") */
            if (c == Constness::Constant)
                for (size_t i = object + 1; i < state.objects.size(); i++) {
                    ConstantEvaluation::Object &t = state.objects[i];
                    if (t.entity || t.literal || t.frame != state.frame ||
                        !t.temporary)
                        continue;
                    if (t.const_temporary) {
                        t.read_only = true;
                    } else {
                        t.opaque = true;
                        t.outside = true;
                        t.mutable_temporary = true;
                        t.value = ConstantValue();
                    }
                }
            /* (an initializer that is not a constant expression made the
               constexpr variable's declaration ill-formed, diagnosed
               there; one the analysis left unsupported is not known) */
            if (c == Constness::NotConstant)
                return CONST_UNKNOWN;
            if (c == Constness::Constant)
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
                LanguageFeature::UnknownReferencesInConstantExpressions) &&
            e.automatic_variable() &&
            entity_table[e.enclosing].parameter_scope &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference))
            return CONST_NOT_CONSTANT;
        /* an automatic variable whose lifetime did not begin within the
           evaluation: [expr.const]/5.8 forbids an lvalue-to-rvalue
           conversion of it, not designating it (the object expression of
           a member call that reads nothing, [impl.clang] as clang accepts), which the
           evaluation has no object for; a variable of static storage
           duration may not be modified (/5.16): the object of a class or
           array type is designated, opaque and outside */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.automatic_variable() && !e.constexpr_ &&
            (tk == Type::Kind::Array || tk == Type::Kind::ClassType)) {
            /* (an empty class's too: bound to a reference parameter or
               copied, which reads no value ([class.copy.ctor]/14), a
               lambda passed to a constexpr function template) */
            /* [expr.eq]/3.2: named twice, one object */
            if (object_of_variable(state, entity_node.entity(), object))
                return Constness::Constant;
            ConstantEvaluation::Object o;
            o.entity = declared_or_none(entity_node.entity());
            o.opaque = true;
            o.outside = true;
            object = state.objects.size();
            append_object(state, o);
            return Constness::Constant;
        }
        /* [expr.const]/5.8: the same for a scalar one not usable in
           constant expressions (expr.const Example 3's incr(k), a
           parameter of the enclosing function named in a constexpr
           variable's initializer): designated, and a read or a write of it
           ([expr.const]/5.16) is not constant */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.automatic_variable() && scalar_variable &&
            ((!e.constexpr_ && e.usable == Constness::NotConstant) ||
             !state.reading)) {
            /* [expr.eq]/3.2: named twice, one object */
            if (object_of_variable(state, entity_node.entity(), object))
                return Constness::Constant;
            ConstantEvaluation::Object o;
            o.entity = declared_or_none(entity_node.entity());
            o.opaque = true;
            o.outside = true;
            object = state.objects.size();
            append_object(state, o);
            return Constness::Constant;
        }
        /* [expr.const]/5.12 (P2280R4): a reference of a function parameter
           (or an extern one with no definition) whose lifetime did not
           begin within the evaluation designates an object of unknown
           origin: named, its address taken, a member function called that
           reads nothing; a read, a virtual call or typeid of it is not
           constant (/5.8, [expr.const]/5.27) */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.kind == Entity::Kind::Variable &&
            tokens.files.behavior.has(
                LanguageFeature::UnknownReferencesInConstantExpressions) &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference) &&
            ((e.automatic && !e.constexpr_) ||
             (!e.automatic && !e.defined && !e.definition &&
              !e.instantiation))) {
            object = unknown_referent_object(state,
                                             declared_of(entity_node.entity()));
            return Constness::Constant;
        }
        /* [basic.life]/1: the reference variable named in its own
           initializer is bound to nothing yet (constexpr int &r = r;) */
        if (state.initialized_variable &&
            declared_or_none(entity_node.entity()) ==
                state.initialized_variable &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference) &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::reference_outside_lifetime);
        /* [expr.const]/5.8: reading an automatic reference variable whose
           lifetime did not begin within the evaluation */
        if (x.as<SemanticNode::Kind::Entity>().entity() &&
            e.automatic_variable() &&
            (tk == Type::Kind::LvalueReference ||
             tk == Type::Kind::RvalueReference) &&
            state.reading && !state.potential)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_UNKNOWN;
    }
    /* [expr.unary.op]/1: "the result is an lvalue referring to the object
       ... to which the expression points" */
    case SemanticNode::Kind::Indirection: {
        auto indirection_node = x.as<SemanticNode::Kind::Indirection>();
        ConstantValue p;
        c = evaluate_node(state, indirection_node.operand(), p);
        if (c != Constness::Constant)
            return c;
        /* [basic.lval]/7, [class.temporary]/2: a class prvalue bound to a
           reference (an empty base of a temporary, to_base's *&object):
           the temporary materialized, its object designated */
        if (p.kind == ConstantValue::Kind::ClassObject &&
            type_table[semantics[indirection_node.operand()].type.unqualified()]
                    .kind != Type::Kind::Pointer) {
            ConstantEvaluation::Object o;
            o.frame = state.frame;
            o.value = p;
            object = state.objects.size();
            append_object(state, o);
            return Constness::Constant;
        }
        if (p.kind != ConstantValue::Kind::Pointer)
            return CONST_UNKNOWN;
        if (opaque_element_place(state, node, p, object))
            return Constness::Constant;
        return pointed_place(state, p, object);
    }
    /* [expr.call]/14: a call of a function that returns a reference is a
       glvalue, the object its result refers to ([dcl.ref]/5) */
    case SemanticNode::Kind::BindReference: {
        /* a glvalue reached through a reference binding: its object */
        ConstantValue bound;
        Constness held = evaluate_binding(state, node, bound);
        if (held != Constness::Constant)
            return held;
        if (bound.base >= opaque_array_base &&
            bound.base < unknown_bound_base) {
            /* an element of an opaque array: its place is no object's */
            if (opaque_element_place(state, node, bound, object))
                return Constness::Constant;
            return CONST_UNKNOWN;
        }
        object = bound.first;
        return Constness::Constant;
    }
    case SemanticNode::Kind::Call: {
        auto call_node = x.as<SemanticNode::Kind::Call>();
        if (x.category == ValueCategory::Prvalue)
            break;
        /* clang's builtins std::move, std::move_if_noexcept,
           std::forward, std::forward_like and std::as_const: the call
           designates its argument's object, whatever the body */
        if (SemanticIndex argument = std_identity_argument(node))
            return evaluate_object(state, argument, object);
        ConstantValue p;
        c = evaluate_call(state, node, p);
        if (c != Constness::Constant)
            return c;
        if (p.kind != ConstantValue::Kind::Pointer || !p.count)
            return CONST_UNKNOWN;
        c = pointed_place(state, p, object);
        /* [class.temporary]/6.9: a temporary an argument materialized
           lives to the end of the caller's full-expression, which the
           evaluation does not model (the call's frame held it) */
        if (c != Constness::Constant) {
            TypeIndex ft = semantics[call_node.callee()].type.unqualified();
            if (type_table[ft].kind == Type::Kind::Pointer)
                ft = type_table[ft].operand.unqualified();
            bool has_ft = !call_node.object() &&
                          semantics[call_node.callee()].kind !=
                              SemanticNode::Kind::BoundMemberFunction &&
                          type_table[ft].kind == Type::Kind::Function;
            for (uint32_t i = 0; i < call_node.arguments_count(); i++) {
                if (semantics[semantics.nodes(call_node.arguments_first())[i]]
                        .category != ValueCategory::Prvalue)
                    continue;
                if (has_ft && i < type_table[ft].parameter_count) {
                    Type::Kind pk =
                        type_table[type_table.parameters(ft)[i].unqualified()]
                            .kind;
                    if (pk != Type::Kind::LvalueReference &&
                        pk != Type::Kind::RvalueReference)
                        continue;
                }
                return CONST_UNKNOWN;
            }
        }
        return c;
    }
    /* [expr.cond]/5: a glvalue conditional designates the object of the
       operand it selects ([ext:gnu_conditional_omitted]: d, the first
       operand, when b is none) */
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = x.as<SemanticNode::Kind::Conditional>();
        ConstantValue condition;
        c = evaluate_node(state, conditional_node.condition(), condition);
        if (c != Constness::Constant)
            return c;
        SemanticIndex second = conditional_node.when_true();
        if (!second)
            second = conditional_node.omitted_operand();
        if (condition.integer != 0)
            return evaluate_object(state, second, object);
        return evaluate_object(state, conditional_node.when_false(), object);
    }
    /* [expr.ref]/6.2: "If E2 is a non-static data member ... E1.E2
       designates the corresponding member subobject" */
    case SemanticNode::Kind::Member: {
        auto member_node = x.as<SemanticNode::Kind::Member>();
        uint32_t whole = 0;
        /* [expr.prim.lambda.capture]/11, [expr.const]/5.12 (P2280R4): an
           entity a lambda captures by reference, named in its body while no
           invocation of the evaluation has the closure object: the
           captured reference designates an object of unknown origin, as a
           reference parameter's does */
        if (captured_reference_outside(state, node)) {
            object = unknown_referent_object(state,
                                             declared_of(member_node.member()));
            return Constness::Constant;
        }
        /* (a static member reads nothing of the object expression) */
        uint32_t outer_reading = state.reading;
        if (!entity_table[member_node.member()].nonstatic_member)
            state.reading = 0;
        c = evaluate_object(state, member_node.object(), whole);
        state.reading = outer_reading;
        if (c != Constness::Constant)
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
                return Constness::Constant;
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
            Type::Kind member_kind =
                type_table[entity_table[member_node.member()]
                               .type.unqualified()]
                    .kind;
            if (member_kind == Type::Kind::LvalueReference ||
                member_kind == Type::Kind::RvalueReference) {
                if (!state.potential && w.mutable_temporary)
                    return CONST_NOT_CONSTANT_NOTE(rule_note::read_temporary);
                return CONST_UNKNOWN;
            }
            /* [expr.const]/13: the address of a member of a static object */
            ExpressionMeaning address;
            address.type =
                QualifiedType::make(type_table.pointer_to(x.type), cv_none);
            address.category = ValueCategory::Prvalue;
            address.evaluation = Constness::Unknown;
            /* (a reference parameter bound to the static object, or a call returning
               a reference to it (std::forward), names it
               in the tree, which the lowering does not have: the object's
               own name stands in its place) */
            SemanticIndex part_node = node;
            /* (the static object the whole is, or the part of: a base of a
               base is a part of a part, each named by its member) */
            OwnedArray<uint32_t> keys;
            uint32_t root_place = whole;
            while (!(root_place & element_place) &&
                   root_place < state.objects.size() &&
                   state.objects[root_place].static_part &&
                   state.objects[root_place].part_key) {
                keys.append(state.objects[root_place].part_key);
                root_place = state.objects[root_place].part_of;
            }
            Optional<sema::Declared> root_entity;
            if (!(root_place & element_place) &&
                root_place < state.objects.size())
                root_entity = state.objects[root_place].entity;
            SemanticIndex named_object = member_node.object();
            /* (each key the member the tree names too: an element of an
               array is a part keyed by its subscript, which no member
               names) */
            size_t named_keys = 0;
            while (named_keys < keys.size() &&
                   semantics[named_object].kind == SemanticNode::Kind::Member &&
                   semantics[named_object]
                           .as<SemanticNode::Kind::Member>()
                           .member()
                           .index() == keys[named_keys]) {
                named_object = semantics[named_object]
                                   .as<SemanticNode::Kind::Member>()
                                   .object();
                named_keys++;
            }
            if (named_keys != keys.size())
                root_entity = {};
            if (root_entity && !state.objects[root_place].frame &&
                !entity_table[root_entity.value()].automatic &&
                !entity_table[root_entity.value()].nonstatic_member &&
                !(semantics[named_object].kind == SemanticNode::Kind::Entity &&
                  semantics[named_object].entity_a() ==
                      index_of(root_entity))) {
                ExpressionMeaning named;
                named.type = entity_table[root_entity.value()].type;
                named.category = ValueCategory::Lvalue;
                named.entity = root_entity;
                SemanticIndex named_tree =
                    expression_node(SemanticNode::Kind::Entity, named, x.at,
                                    root_entity->index().index());
                for (size_t i = keys.size(); i-- > 0;) {
                    ExpressionMeaning step;
                    step.type = entity_table[part_entity(keys[i]).value()].type;
                    step.category = ValueCategory::Lvalue;
                    step.evaluation = Constness::Unknown;
                    named_tree =
                        expression_node(SemanticNode::Kind::Member, step, x.at,
                                        named_tree, keys[i]);
                }
                ExpressionMeaning part;
                part.type = x.type;
                part.category = x.category;
                part.evaluation = Constness::Unknown;
                part_node =
                    expression_node(SemanticNode::Kind::Member, part, x.at,
                                    named_tree, member_node.member().index());
            }
            SemanticIndex address_tree = expression_node(
                SemanticNode::Kind::Address, address, x.at, part_node);
            if (designate_static_part(state, whole, object, address_tree,
                                      member_node.member().index()))
                return Constness::Constant;
            /* [expr.const]/5.16: modifying a member of an object whose
               lifetime began outside the evaluation is not a constant
               expression */
            if (state.writing && !state.potential && (w.outside || w.unusable))
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::modify_outside_object);
            /* (a variable's own declaration, which left its value unknown,
               is the reason; a temporary has none) */
            if (w.entity && entity_table[w.entity].holder)
                return CONST_UNKNOWN_HELD(entity_table[w.entity]);
            return CONST_UNKNOWN;
        }
        if (!(whole & element_place) && whole < state.objects.size() &&
            state.objects[whole].inactive_union) {
            if (state.reading)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::read_inactive_union_member);
            if (!state.writing) {
                for (size_t i = 0; i < state.objects.size(); i++)
                    if (state.objects[i].inactive_union &&
                        state.objects[i].part_of == whole &&
                        state.objects[i].part_key ==
                            member_node.member().index()) {
                        object = static_cast<uint32_t>(i);
                        return Constness::Constant;
                    }
                ConstantEvaluation::Object p;
                p.inactive_union = true;
                p.part_of = whole;
                p.part_key = member_node.member().index();
                p.frame = state.objects[whole].frame;
                p.read_only = state.objects[whole].read_only;
                object = state.objects.size();
                append_object(state, p);
                if (!p.frame)
                    state.object_floor = state.objects.size();
                return Constness::Constant;
            }
            return CONST_UNKNOWN;
        }
        ConstantValue o = place_value(state, whole);
        if (o.kind == ConstantValue::Kind::UnionObject) {
            /* [class.union]/2: only the active member holds a value; an
               assignment to another one makes it active ([class.union]/6) */
            const Entity &m = entity_table[member_node.member()];
            Type::Kind mk = type_table[m.type.unqualified()].kind;
            if (m.mutable_member || mk == Type::Kind::LvalueReference ||
                mk == Type::Kind::RvalueReference)
                return CONST_UNKNOWN;
            if (o.member != field_or_none(member_node.member())) {
                if (!state.writing) {
                    if (state.reading ||
                        (state.member_call_object && !state.potential))
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::read_inactive_union_member);
                    if (state.designating) {
                        object = element_place |
                                 (o.base + union_member_slot(
                                               class_of(o.designator.value()),
                                               field_of(member_node.member())));
                        return Constness::Constant;
                    }
                    /* [expr.const]/5.9: designating an inactive union member
                       (e.g. &u.b) is allowed; reading or constructing a
                       subobject of it is not */
                    for (size_t i = 0; i < state.objects.size(); i++)
                        if (state.objects[i].inactive_union &&
                            state.objects[i].part_of == whole &&
                            state.objects[i].part_key ==
                                member_node.member().index()) {
                            object = static_cast<uint32_t>(i);
                            return Constness::Constant;
                        }
                    ConstantEvaluation::Object p;
                    p.inactive_union = true;
                    p.part_of = whole;
                    p.part_key = member_node.member().index();
                    if (!(whole & element_place) &&
                        whole < state.objects.size()) {
                        p.frame = state.objects[whole].frame;
                        p.read_only = state.objects[whole].read_only;
                    } else {
                        p.frame = state.frame;
                    }
                    if (!p.frame) {
                        ExpressionMeaning address;
                        address.type = QualifiedType::make(
                            type_table.pointer_to(x.type), cv_none);
                        address.category = ValueCategory::Prvalue;
                        address.evaluation = Constness::Unknown;
                        p.tree = expression_node(SemanticNode::Kind::Address,
                                                 address, x.at, node);
                    }
                    object = state.objects.size();
                    append_object(state, p);
                    if (!p.frame)
                        state.object_floor = state.objects.size();
                    return Constness::Constant;
                }
                activate_union_member(state, whole,
                                      field_of(member_node.member()));
                o = place_value(state, whole);
                if (mk == Type::Kind::ClassType || mk == Type::Kind::Array) {
                    QualifiedType member_type = m.type;
                    c = evaluate_initialization(state, member_type, {}, false,
                                                element_place | o.first);
                    if (c != Constness::Constant)
                        return c;
                    /* the member's elements are the union's, which may be
                       older than the scope that makes them active: they
                       stay (as a string literal's do) */
                    state.element_floor = state.elements.size();
                }
            }
            object = element_place | o.first;
            return Constness::Constant;
        }
        /* [intro.object]/9: an empty base of the static variable under
           initialization has no member and no value: its construction (in
           the variable's constructor, abseil's btree EmptyNodeType) goes
           to an object of its own, which nothing reads, so as not to
           replace the variable's value; its address is the variable's
           (base_subobject_place) */
        if (entity_table[member_node.member()].base_subobject &&
            empty_base_of_initialized_variable(
                state, whole, field_or_none(member_node.member()))) {
            ConstantEvaluation::Object scratch;
            object = state.objects.size();
            append_object(state, scratch);
            return Constness::Constant;
        }
        if (o.kind != ConstantValue::Kind::ClassObject) {
            if (o.kind == ConstantValue::Kind::None &&
                (state.reading || state.writing) && !state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_UNKNOWN;
        }
        const Entity &k = entity_table[o.designator];
        /* [expr.const]/5.9: reading a mutable subobject of an object that
           is usable in constant expressions is not constant; one of an
           object the evaluation is making (its constructor's
           initialization of the member) is any other member.  Not one of
           a class with a destructor: constant destruction
           ([expr.const]/6) is not checked, where the member is read */
        if (entity_table[member_node.member()].mutable_member &&
            (place_read_only(state, whole) ||
             destroys(class_of(o.designator.value())))) {
            /* a read of it in an object that began its life outside the
               evaluation ([expr.const]/5.9) is not constant; which other
               access this is is not modelled */
            if (state.reading && !state.potential &&
                place_read_only(state, whole))
                return CONST_NOT_CONSTANT_NOTE(rule_note::read_mutable_member);
            return CONST_UNKNOWN;
        }
        for (uint32_t i = 0; i < k.member_count; i++)
            if (class_members[k.first_member + i] == member_node.member()) {
                object = element_place | (o.first + i);
                Type::Kind mk = type_table[entity_table[member_node.member()]
                                               .type.unqualified()]
                                    .kind;
                if (mk != Type::Kind::LvalueReference &&
                    mk != Type::Kind::RvalueReference)
                    return Constness::Constant;
                /* [expr.type]/1: a member of reference type designates
                   the object it is bound to */
                const ConstantValue r = place_value(state, object);
                /* (not bound yet: the mem-initializer binds it) */
                if (r.kind == ConstantValue::Kind::None && state.writing)
                    return Constness::Constant;
                if (r.kind != ConstantValue::Kind::Pointer || !r.count)
                    return CONST_UNKNOWN;
                return pointed_place(state, r, object);
            }
        /* [class.derived]/2: a member of a base class subobject, the object
           designated as the derived class (a pointer converted to an
           indirect base in one step) */
        {
            uint32_t inherited = 0;
            Type::Kind mk = type_table[entity_table[member_node.member()]
                                           .type.unqualified()]
                                .kind;
            if (find_base_subobject(
                    state, whole, field_of(member_node.member()), inherited)) {
                object = inherited;
                if (mk != Type::Kind::LvalueReference &&
                    mk != Type::Kind::RvalueReference)
                    return Constness::Constant;
                /* (a reference member designates what it is bound to) */
                const ConstantValue r = place_value(state, object);
                if (r.kind != ConstantValue::Kind::Pointer || !r.count)
                    return CONST_UNKNOWN;
                return pointed_place(state, r, object);
            }
        }
        return CONST_UNKNOWN;
    }
    /* [conv.ptr]/3's and [expr.static.cast]/2's glvalue forms: the base
       class subobject of the object, or the object it is the base of */
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = x.as<SemanticNode::Kind::Conversion>();
        auto k = x.conversion();
        if (k != ConversionKind::DerivedToBase &&
            k != ConversionKind::BaseToDerived)
            break;
        uint32_t from = 0;
        c = evaluate_object(state, conversion_node.operand(), from);
        if (c != Constness::Constant)
            return c;
        if (k == ConversionKind::DerivedToBase)
            return base_subobject_place(
                state, from, field_or_none(conversion_node.base_subobject()),
                object,
                QualifiedType::make(type_table.pointer_to(x.type), cv_none),
                x.at);
        return derived_object_place(
            state, from, field_or_none(conversion_node.base_subobject()),
            object);
    }
    case SemanticNode::Kind::Construct: {
        auto construct_node = x.as<SemanticNode::Kind::Construct>();
        if (!construct_node.object())
            break;
        state.writing++;
        c = evaluate_object(state, construct_node.object(), object);
        state.writing--;
        if (c != Constness::Constant)
            return c;
        object = empty_base_target(
            state, semantics[construct_node.object()].type, object);
        SemanticIndex first = {};
        if (state.zeroed)
            first = zero_fill;
        c = evaluate_initialization(state,
                                    semantics[construct_node.object()].type,
                                    first, false, object);
        if (c != Constness::Constant)
            return c;
        return evaluate_construct(state, node, object);
    }
    /* [expr.sub]/1: "The expression E1[E2] is identical (by definition) to
       *((E1)+(E2))": the pointer operand (an array converted) moved by
       the index */
    case SemanticNode::Kind::Subscript: {
        auto subscript_node = x.as<SemanticNode::Kind::Subscript>();
        /* [ext:gnu_vector_size] a lane: an element of the vector object */
        if (is_vector_kind(
                type_table[semantics[subscript_node.base()].type.unqualified()]
                    .kind)) {
            uint32_t whole = 0;
            if (semantics[subscript_node.base()].category ==
                ValueCategory::Prvalue) {
                ConstantValue made;
                c = evaluate_node(state, subscript_node.base(), made);
                if (c != Constness::Constant)
                    return c;
                ConstantEvaluation::Object o;
                o.frame = state.frame;
                o.value = made;
                whole = state.objects.size();
                append_object(state, o);
            } else {
                c = evaluate_object(state, subscript_node.base(), whole);
                if (c != Constness::Constant)
                    return c;
            }
            ConstantValue index;
            c = evaluate_node(state, subscript_node.index(), index);
            if (c != Constness::Constant)
                return c;
            const ConstantValue &lanes = place_value(state, whole);
            FundamentalType f =
                evaluated_type(semantics[subscript_node.index()].type);
            if (lanes.kind != ConstantValue::Kind::Array ||
                f == FundamentalType::None ||
                index.kind != ConstantValue::Kind::Integer)
                return CONST_UNKNOWN;
            /* [ext:gnu_vector_size] a lane outside the vector is no object */
            if (index.integer >= lanes.count) {
                if (state.potential)
                    return CONST_UNKNOWN;
                return CONST_NOT_CONSTANT_RULE;
            }
            object = (lanes.first + static_cast<uint32_t>(index.integer)) |
                     element_place;
            return Constness::Constant;
        }
        ConstantValue moved;
        c = evaluate_subscript_pointer(state, node, moved);
        if (c != Constness::Constant)
            return c;
        if (opaque_element_place(state, node, moved, object))
            return Constness::Constant;
        return pointed_place(state, moved, object);
    }
    case SemanticNode::Kind::Assignment: {
        auto assignment_node = x.as<SemanticNode::Kind::Assignment>();
        /* [dcl.init.string]: an array member initialized by a string
           literal (a mem-initializer or a default member initializer) */
        if (assignment_node.member_store() &&
            semantics[assignment_node.right()].kind ==
                SemanticNode::Kind::StringLiteral &&
            type_table[semantics[assignment_node.left()].type.unqualified()]
                    .kind == Type::Kind::Array) {
            state.writing++;
            c = evaluate_object(state, assignment_node.left(), object);
            state.writing--;
            if (c != Constness::Constant)
                return c;
            if (!(object & element_place) && state.objects[object].opaque)
                return CONST_UNKNOWN;
            return evaluate_initialization(
                state, semantics[assignment_node.left()].type,
                assignment_node.right(), false, object);
        }
        /* [expr.ass]/1 (C++17): the right operand is sequenced before the
           left (not an initialization the analysis wrote as one, assignment_node.member_store()) */
        ConstantValue y;
        bool right_first =
            !assignment_node.member_store() &&
            tokens.files.behavior.edition >= StandardEdition::Cplusplus17;
        if (right_first) {
            c = evaluate_node(state, assignment_node.right(), y);
            if (c != Constness::Constant)
                return c;
        }
        /* [class.union]/6: `u.m = v` makes m active */
        if (x.operator_token() == PreprocessingOpOrPunc::Equal)
            state.writing++;
        c = evaluate_object(state, assignment_node.left(), object);
        if (x.operator_token() == PreprocessingOpOrPunc::Equal)
            state.writing--;
        if (c != Constness::Constant)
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
            tokens.files.behavior.edition < StandardEdition::Cplusplus20;
        for (auto item :
             common::vspan(state.initializing, state.initializing_count))
            if (before_lifetime && item == target &&
                !assignment_node.member_store()) {
                if (state.potential)
                    return CONST_NOT_CONSTANT;
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::modify_outside_lifetime);
            }
        bool tracked = assignment_node.member_store() &&
                       state.initializing_count < state.initializing_limit;
        if (tracked)
            state.initializing[state.initializing_count++] = target;
        if (!right_first)
            c = evaluate_node(state, assignment_node.right(), y);
        if (tracked)
            state.initializing_count--;
        if (c != Constness::Constant)
            return c;
        /* [dcl.init.ref]: a mem-initializer binds a reference member that has
           no binding yet (it is the pointer to the object) */
        if (assignment_node.left() &&
            semantics[assignment_node.left()].kind ==
                SemanticNode::Kind::Member &&
            y.kind == ConstantValue::Kind::Pointer && y.count &&
            place_value(state, target).kind == ConstantValue::Kind::None) {
            Type::Kind mk = type_table[semantics[assignment_node.left()]
                                           .declared_b()
                                           .entity()
                                           .type.unqualified()]
                                .kind;
            if (mk == Type::Kind::LvalueReference ||
                mk == Type::Kind::RvalueReference) {
                place_value(state, target) = y;
                object = target;
                return Constness::Constant;
            }
        }
        /* [ext:clang_atomic] an _Atomic(T) member is assigned as T is (a
           mem-initializer of std::atomic's storage) */
        QualifiedType assigned = semantics[assignment_node.left()].type;
        if (type_table[assigned.unqualified()].kind == Type::Kind::Atomic)
            assigned = type_table[assigned.unqualified()].operand;
        FundamentalType t = evaluated_type(assigned);
        if (is_vector_kind(type_table[assigned.unqualified()].kind)) {
            c = evaluate_vector_assignment(state, x, assigned, target, y);
            object = target;
            return c;
        }
        if (t == FundamentalType::None &&
            type_table[assigned.unqualified()].kind == Type::Kind::Pointer) {
            /* [expr.ass]/2 on a pointer: the pointer assigned; [expr.add]/4
               for `p += n` and `p -= n` ("E1 = E1 op E2") */
            auto op = x.operator_token();
            if (y.kind == ConstantValue::Kind::Pointer &&
                op == PreprocessingOpOrPunc::Equal) {
                place_value(state, target) = y;
                object = target;
                return Constness::Constant;
            }
            if (y.kind != ConstantValue::Kind::Integer ||
                (op != PreprocessingOpOrPunc::PlusEqual &&
                 op != PreprocessingOpOrPunc::MinusEqual))
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return CONST_UNKNOWN;
            const ConstantValue old = place_value(state, target);
            if (old.kind != ConstantValue::Kind::Pointer)
                return undefined_value(evaluation_trace, state);
            common::Int128 n = 0;
            if (!pointer_offset_count(semantics[assignment_node.right()].type,
                                      y, n))
                return CONST_NOT_CONSTANT;
            if (op == PreprocessingOpOrPunc::MinusEqual)
                n = -n;
            ConstantValue moved;
            c = offset_pointer(old, n, moved);
            if (c != Constness::Constant)
                return c;
            place_value(state, target) = moved;
            object = target;
            return Constness::Constant;
        }
        if (t == FundamentalType::None) {
            /* [class.copy.assign]/10: the implicit copy and move
               assignment of a class assigns its members, an array's
               elements, one by one */
            Type::Kind tk = type_table[assigned.unqualified()].kind;
            if (x.operator_token() == PreprocessingOpOrPunc::Equal &&
                tk == Type::Kind::PointerToMember &&
                y.kind == ConstantValue::Kind::MemberPointer) {
                if (!(target & element_place) && state.objects[target].opaque)
                    return CONST_UNKNOWN;
                assign_value(state, target, y);
                object = target;
                return Constness::Constant;
            }
            if (x.operator_token() != PreprocessingOpOrPunc::Equal ||
                (tk != Type::Kind::ClassType && tk != Type::Kind::Array) ||
                (!is_object_value(y) && y.kind != ConstantValue::Kind::Array))
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return CONST_UNKNOWN;
            assign_value(state, target, y);
            object = target;
            return Constness::Constant;
        }
        auto o = x.operator_token();
        if (o != PreprocessingOpOrPunc::Equal) {
            /* [expr.ass]/6: "The behavior of an expression of the form E1 op=
               E2 is equivalent to E1 = E1 op E2 except that E1 is evaluated
               only once" */
            PreprocessingOpOrPunc binary = compound_assignment_operator(o);
            FundamentalType computation =
                evaluated_type(assignment_node.computation());
            FundamentalType right =
                evaluated_type(semantics[assignment_node.right()].type);
            if (binary == PreprocessingOpOrPunc::Count ||
                computation == FundamentalType::None ||
                right == FundamentalType::None)
                return CONST_UNKNOWN;
            if (!(target & element_place) && state.objects[target].opaque)
                return opaque_access(evaluation_trace, state,
                                     state.objects[target]);
            ConstantValue old = place_value(state, target);
            if (old.kind == ConstantValue::Kind::None)
                return undefined_value(evaluation_trace, state);
            c = evaluate_conversion(old, t, computation);
            if (c != Constness::Constant)
                return c;
            if (binary != PreprocessingOpOrPunc::LessLess &&
                binary != PreprocessingOpOrPunc::GreaterGreater &&
                right != computation) {
                c = evaluate_conversion(y, right, computation);
                if (c != Constness::Constant)
                    return c;
                right = computation;
            }
            ConstantValue result;
            c = evaluate_binary(static_cast<uint8_t>(binary), computation,
                                right, computation, old, y, result);
            if (c != Constness::Constant)
                return c;
            c = evaluate_conversion(result, computation, t);
            if (c != Constness::Constant)
                return c;
            y = result;
        }
        place_value(state, target) =
            bit_field_stored(assignment_node.left(), y);
        object = target;
        return Constness::Constant;
    }
    case SemanticNode::Kind::Increment: {
        auto k = x.increment();
        if (k != IncrementKind::PreIncrement &&
            k != IncrementKind::PreDecrement)
            return CONST_UNKNOWN;
        /* [expr.pre.incr]/1: the result is the updated operand, the lvalue
           the increment's evaluation wrote */
        ConstantValue updated;
        c = evaluate_node(state, node, updated);
        if (c != Constness::Constant)
            return c;
        object = state.incremented;
        return Constness::Constant;
    }
    case SemanticNode::Kind::Comma: {
        auto comma_node = x.as<SemanticNode::Kind::Comma>();
        /* [expr.ref]/6.1: the object expression of a static data member's
           name is evaluated, not read ([expr.context]/2: a discarded-value
           expression applies no lvalue-to-rvalue conversion to a glvalue),
           so a member of an inactive union member breaks no rule
           ([class.union]/2, [expr.const]/5.9) */
        if (discarded_indirection(state, comma_node.left(), c)) {
        } else if (semantics[comma_node.left()].kind ==
                   SemanticNode::Kind::Member) {
            uint32_t outer_reading = state.reading;
            uint32_t discarded_object = 0;
            state.reading = 0;
            state.designating++;
            c = evaluate_object(state, comma_node.left(), discarded_object);
            state.designating--;
            state.reading = outer_reading;
        } else if (semantics[comma_node.left()].category !=
                       ValueCategory::Prvalue &&
                   type_table[semantics[comma_node.left()].type.unqualified()]
                           .kind == Type::Kind::ClassType) {
            /* (a variable of class type, an empty parameter's static
               member func.kBench8: designated as a member call's object
               is, nothing of it read) */
            uint32_t outer_reading = state.reading;
            bool outer_call_object = state.member_call_object;
            uint32_t discarded_object = 0;
            state.reading = 0;
            state.member_call_object = true;
            c = evaluate_object(state, comma_node.left(), discarded_object);
            state.member_call_object = outer_call_object;
            state.reading = outer_reading;
        } else {
            /* (a discarded operand is not part of the read) */
            uint32_t outer_reading = state.reading;
            state.reading = 0;
            c = evaluate_discarded(state, comma_node.left());
            state.reading = outer_reading;
        }
        if (c != Constness::Constant)
            return c;
        return evaluate_object(state, comma_node.right(), object);
    }
    /* [lex.string]/9: "Evaluating a string-literal results in a string
       literal object with static storage duration, initialized from the
       given characters", the code units and the terminating zero; "it is
       unspecified whether distinct string-literals are distinct objects"
       (each evaluation makes one) */
    case SemanticNode::Kind::PredefinedName: {
        auto predefined_name_node = x.as<SemanticNode::Kind::PredefinedName>();
        /* [dcl.fct.def.general]/8: __func__ is a function-local static
           array of char (and clang's __FUNCTION__ and __PRETTY_FUNCTION__
           like it), the text the lowering emits: read-only elements, so
           that a constant expression reads them (cppgc's GetTypename
           compares __PRETTY_FUNCTION__ with __builtin_strncmp) */
        OwnedBuffer text;
        if (!predefined_name_text(
                function_or_none(predefined_name_node.function()),
                static_cast<PredefinedNameForm>(x.op), text, x.at) ||
            text.size() + 1 > constant_full_expression_limit)
            return CONST_UNKNOWN;
        object = text_object(state, text.data(), text.size());
        return Constness::Constant;
    }
    case SemanticNode::Kind::StringLiteral: {
        /* the same literal evaluated again is the same object */
        for (size_t i = 0;
             x.at <= state.last_literal_at && i < state.literals.size(); i++)
            if (state.literals[i].at == x.at) {
                object = state.literals[i].object;
                return Constness::Constant;
            }
        const struct Type &array = type_table[x.type.unqualified()];
        FundamentalType f = evaluated_type(array.operand);
        if (array.kind != Type::Kind::Array || !array.bound_known ||
            array.bound > constant_full_expression_limit ||
            f == FundamentalType::None)
            return CONST_UNKNOWN;
        const uint32_t *units = tokens.files.phase7().string_code_units();
        const LiteralValue &lit = tokens.files.value_of(tokens[x.at]);
        auto count = static_cast<uint32_t>(array.bound);
        ConstantValue a;
        a.kind = ConstantValue::Kind::Array;
        a.first = state.elements.size();
        a.count = count;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t u = 0;
            if (i < lit.string_length)
                u = units[lit.string_offset + i];
            state.elements.append(value_of(f, u));
            state.element_read_only.append(1);
        }
        ConstantEvaluation::Object o;
        o.read_only = true;
        o.literal = true;
        o.value = a;
        object = state.objects.size();
        append_object(state, o);
        ConstantEvaluation::LiteralObject entry;
        entry.at = x.at;
        entry.object = object;
        state.literals.append(entry);
        if (state.last_literal_at < x.at)
            state.last_literal_at = x.at;
        pin_objects(state);
        return Constness::Constant;
    }
    default:
        break;
    }
    /* [class.temporary]/2: a scalar prvalue where an object is needed
       holds its value */
    if (x.category == ValueCategory::Prvalue && function_pointer_type(x.type)) {
        ConstantValue u;
        Constness held = evaluate_node(state, node, u);
        if (held != Constness::Constant)
            return held;
        ConstantEvaluation::Object o;
        o.frame = state.frame;
        o.value = u;
        object = state.objects.size();
        append_object(state, o);
        pin_objects(state);
        return Constness::Constant;
    }
    /* [class.temporary]: an array's list temporary */
    if (x.category == ValueCategory::Prvalue &&
        type_table[x.type.unqualified()].kind == Type::Kind::Array) {
        ConstantEvaluation::Object o;
        o.frame = state.frame;
        object = state.objects.size();
        append_object(state, o);
        return evaluate_initialization(state, x.type, node, false, object);
    }
    /* [conv.rval]: a prvalue of class type where an object is needed
       (the object expression of a member access or call) materializes a
       temporary */
    if (x.category != ValueCategory::Prvalue)
        return CONST_UNKNOWN;
    /* [class.temporary]/4: the temporary's destructor runs at the end of
       the full-expression, which a statement that makes its own ends
       (temporaries_ok) does */
    QualifiedType destroyed;
    bool destructor = element_destructor(x.type, destroyed).has_value();
    if (destructor && !state.temporaries_ok)
        return CONST_UNKNOWN;
    ConstantValue v;
    c = evaluate_node(state, node, v);
    if (c != Constness::Constant)
        return c;
    if (!is_object_value(v) && !is_value(v))
        return CONST_UNKNOWN;
    ConstantEvaluation::Object o;
    o.frame = state.frame;
    o.value = v;
    object = state.objects.size();
    append_object(state, o);
    if (destructor)
        add_destroyed(state, x.type);
    return Constness::Constant;
}

/* [conv.lval]/3.4: "the object indicated by the glvalue is read" */
Constness SemanticAnalysis::evaluate_read(ConstantEvaluation &state,
                                          SemanticIndex node, ConstantValue &v)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const SemanticNode x = semantics[node];
    /* [conv.lval]/3.1: "If T is cv std::nullptr_t, the result is a null
       pointer constant": the object is not accessed (volatile or not) */
    if (fundamental_of(x.type) == FundamentalType::StdNullptrT) {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        return Constness::Constant;
    }
    if (x.type.cv().has(cv_volatile))
        /* [expr.const]/5.8: "a non-volatile glvalue" */
        return undefined_value(evaluation_trace, state);
    /* (a member of a volatile object is volatile, [basic.type.qualifier]/5:
       `r.i` for a reference r to a volatile class) */
    SemanticIndex chain = node;
    /* (a const_cast of it, which does not make the object non-volatile:
       the cast to a reference is `*const_cast<T *>(&e)`, whose object is
       e's) */
    for (;;) {
        const SemanticNode &c = semantics[chain];
        if (c.kind != SemanticNode::Kind::Indirection ||
            !c.as<SemanticNode::Kind::Indirection>().operand() ||
            semantics[c.as<SemanticNode::Kind::Indirection>().operand()].kind !=
                SemanticNode::Kind::Conversion ||
            semantics[c.as<SemanticNode::Kind::Indirection>().operand()]
                    .conversion() != ConversionKind::QualificationCast)
            break;
        SemanticIndex inner =
            semantics[c.as<SemanticNode::Kind::Indirection>().operand()]
                .as<SemanticNode::Kind::Conversion>()
                .operand();
        if (!inner || semantics[inner].kind != SemanticNode::Kind::Address)
            break;
        chain = semantics[inner].as<SemanticNode::Kind::Address>().operand();
    }
    for (SemanticIndex m = chain;
         semantics[m].kind == SemanticNode::Kind::Member;) {
        m = semantics[m].as<SemanticNode::Kind::Member>().object();
        /* [expr.const]/5.8: a member of a volatile object variable */
        if (semantics[m].kind == SemanticNode::Kind::Entity &&
            semantics[m].as<SemanticNode::Kind::Entity>().entity() &&
            semantics[m].declared_a().entity().kind == Entity::Kind::Variable &&
            semantics[m].declared_a().entity().type.cv().has(cv_volatile) &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_volatile_object);
        if (semantics[m].type.cv().has(cv_volatile))
            return undefined_value(evaluation_trace, state);
        if (semantics[m].kind == SemanticNode::Kind::Entity &&
            semantics[m].as<SemanticNode::Kind::Entity>().entity()) {
            const struct Type &rt = type_table
                [semantics[m].declared_a().entity().type.unqualified()];
            if ((rt.kind == Type::Kind::LvalueReference ||
                 rt.kind == Type::Kind::RvalueReference) &&
                rt.operand.cv().has(cv_volatile))
                return undefined_value(evaluation_trace, state);
        }
    }
    Type::Kind tk = type_table[x.type.unqualified()].kind;
    bool scalar = evaluated_type(x.type) != FundamentalType::None;
    if (!scalar && tk != Type::Kind::Pointer && tk != Type::Kind::ClassType &&
        tk != Type::Kind::PointerToMember)
        return CONST_UNKNOWN;
    bool lazy_pointer = tk == Type::Kind::Pointer &&
                        x.kind == SemanticNode::Kind::Entity &&
                        x.as<SemanticNode::Kind::Entity>().entity() &&
                        x.declared_a().entity().constexpr_ &&
                        x.declared_a().entity().definition &&
                        frame_object(state, x.declared_a()) == no_frame_object;
    /* a constexpr reference designates the object it is bound to: the read
       is of that object ([expr.const]/4) */
    bool bound_reference = false;
    if (x.kind == SemanticNode::Kind::Entity &&
        x.as<SemanticNode::Kind::Entity>().entity()) {
        Type::Kind rk =
            type_table[x.declared_a().entity().type.unqualified()].kind;
        bound_reference =
            x.declared_a().entity().kind == Entity::Kind::Variable &&
            (((x.declared_a().entity().constexpr_ ||
               potentially_constant_reference(
                   tokens.files.behavior, x.declared_a().entity(),
                   entity_table[x.declared_a().entity().enclosing])) &&
              x.declared_a().entity().definition) ||
             usable_referent(tokens.files.behavior, x.declared_a().entity())) &&
            (rk == Type::Kind::LvalueReference ||
             rk == Type::Kind::RvalueReference);
    }
    if ((scalar || tk == Type::Kind::Pointer) && !lazy_pointer &&
        !bound_reference && x.kind == SemanticNode::Kind::Entity &&
        frame_object(state, x.declared_a()) == no_frame_object) {
        /* [expr.const]/5.8.1: "a non-volatile glvalue that refers to an
           object that is usable in constant expressions" (a pointer
           variable of the enclosing function, a parameter or a local, is
           one only when constexpr, whose value analysis does not keep:
           unknown) */
        const sema::Declared e_handle = x.declared_a();
        const Entity &e = e_handle.entity();
        /* [expr.const]/5.1: `this` (the one variable of no name), "except
           in a constexpr function that is being evaluated as part of E":
           no invocation of the evaluation has it */
        if (e.kind == Entity::Kind::Variable && !e.name && !state.potential &&
            !state.frame && !closure_this(e))
            return CONST_NOT_CONSTANT_NOTE(rule_note::use_of_this);
        if (e.kind != Entity::Kind::Variable || !e.name)
            return CONST_UNKNOWN;
        /* ([expr.const]/4: the bits are the variable's initialization, which a
           constant expression reads only where the variable is usable:
           not a mutable constinit variable or a weak one) */
        if (e.long_double_value && e.usable != Constness::NotConstant &&
            !e.gnu_flags.has(GnuFlag::Weak)) {
            v = long_double_value(wide_variable_value(x.variable_a()));
            return Constness::Constant;
        }
        if (e.wide_value) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Integer;
            v.integer = wide_variable_value(x.variable_a());
            return Constness::Constant;
        }
        /* [basic.life]/7, [expr.const]/5.8: reading a variable during its
           own initialization (CWG2026: static const int e = e + 1) */
        if (x.entity_a() == index_of(initializing_variable) && !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_outside_lifetime);
        if (e.initializer_deferred)
            static_member_read = e_handle;
        if (e.usable == Constness::Unknown)
            return CONST_UNKNOWN_HELD(e);
        /* [impl.clang] a fold reads a const integral variable's
           initializer as it is now, though it was not a constant expression
           where it appeared (recurse2 = recurse1 defined later: "variable
           length array folded to constant array") */
        if (state.folding && e.usable == Constness::NotConstant &&
            !e.gnu_flags.has(GnuFlag::Weak) && !e.automatic && e.definition &&
            e.type.cv().has(cv_const) && !e.type.cv().has(cv_volatile) &&
            is_integral(e.type)) {
            FoldingRead folding_read(state.folding_reads, x.declared_a());
            if (!folding_read.held)
                return CONST_NOT_CONSTANT;
            auto object = state.objects.size();
            ConstantEvaluation::Object o;
            append_object(state, o);
            Constness read = evaluate_own_initializer(state, e, object);
            if (read != Constness::Constant)
                return read;
            v = state.objects[object].value;
            if (!is_value(v))
                return CONST_UNKNOWN;
            return Constness::Constant;
        }
        if (e.usable == Constness::NotConstant ||
            e.gnu_flags.has(GnuFlag::Weak)) {
            if (state.folding && !e.gnu_flags.has(GnuFlag::Weak) &&
                e.type.cv().has(cv_const) && is_floating(e.type) &&
                e.definition) {
                FoldingRead folding_read(state.folding_reads, x.declared_a());
                if (!folding_read.held)
                    return CONST_NOT_CONSTANT;
                ConstantValue folded;
                bool saved_not_manifest = state.not_manifest;
                if (e.automatic)
                    state.not_manifest = true;
                Constness read = evaluate_node(state, e.definition, folded);
                state.not_manifest = saved_not_manifest;
                if (read == Constness::Constant && is_value(folded)) {
                    v = folded;
                    return Constness::Constant;
                }
                if (read == Constness::NotConstant)
                    return read;
            }
            Constness refused = unusable_variable_read(e, state.potential);
            if (refused == Constness::NotConstant)
                return refused;
            if (e.automatic && !state.folding) {
                if (!state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_NOT_CONSTANT;
            }
            /* [expr.const]/5.12: reading an extern variable or reference
               with no definition */
            /* [impl.clang] -fms-compatibility does not read the pointer of
               p->static_member, so no verdict is given there */
            if (!e.defined && !e.definition && !state.potential &&
                !tokens.files.behavior.microsoft_compatibility)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::read_non_constexpr_variable);
            return CONST_UNKNOWN;
        }
        FundamentalType t = evaluated_type(e.type);
        if (t == FundamentalType::None)
            return CONST_UNKNOWN;
        v = value_of(t, e.value);
        return Constness::Constant;
    }
    /* [expr.const]/5.8: reading (copying) a non-empty automatic class object
       whose lifetime did not begin within the evaluation */
    if (!scalar && x.kind == SemanticNode::Kind::Entity && !state.potential &&
        frame_object(state, x.declared_a()) == no_frame_object) {
        const sema::Declared e_handle = x.declared_a();
        const Entity &e = e_handle.entity();
        QualifiedType et = e.type;
        et = referenced_type(et);
        if (e.automatic_variable() && !e.constexpr_ &&
            !usable_referent(tokens.files.behavior, e) &&
            type_table[et.unqualified()].kind == Type::Kind::ClassType &&
            !empty_class(class_of(et)))
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::read_non_constexpr_variable);
    }
    /* [expr.const]/5.8: a scalar member of an automatic class object
       whose lifetime did not begin within the evaluation (the enclosing
       function's local or parameter): only a subobject of a constexpr
       object is usable in constant expressions */
    if (scalar && x.kind == SemanticNode::Kind::Member) {
        SemanticIndex root = x.as<SemanticNode::Kind::Member>().object();
        while (semantics[root].kind == SemanticNode::Kind::Member)
            root = semantics[root].as<SemanticNode::Kind::Member>().object();
        if (semantics[root].kind == SemanticNode::Kind::Entity &&
            frame_object(state, semantics[root].declared_a()) ==
                no_frame_object) {
            const sema::Declared e_handle = semantics[root].declared_a();
            const Entity &e = e_handle.entity();
            if (e.automatic_variable() && !e.constexpr_ &&
                type_table[e.type.unqualified()].kind == Type::Kind::ClassType)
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
    if (tk == Type::Kind::ClassType && x.kind == SemanticNode::Kind::Entity &&
        x.as<SemanticNode::Kind::Entity>().entity() &&
        frame_object(state, x.declared_a()) == no_frame_object) {
        const sema::Declared e_handle = x.declared_a();
        const Entity &e = e_handle.entity();
        const sema::Class c = class_of(x.type);
        if (e.kind == Entity::Kind::Variable && empty_class(c) &&
            copy_reads_nothing(c) &&
            (!e.automatic || !c.is_lambda() ||
             tokens.files.behavior.edition >= StandardEdition::Cplusplus17)) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::ClassObject;
            return Constness::Constant;
        }
    }
    uint32_t object = 0;
    /* [class.union]/2: a read of a member that is not active; inside the
       read nothing is written (the subscripts' operands) */
    uint32_t outer_writing = state.writing;
    state.writing = 0;
    state.reading++;
    Constness c = evaluate_object(state, node, object);
    state.reading--;
    state.writing = outer_writing;
    if (c != Constness::Constant)
        return c;
    if (!(object & element_place) && state.objects[object].opaque) {
        /* (an empty class's copy reads nothing, as above: the object a
           reference parameter designates) */
        const Optional<sema::Class> copied_class =
            as_class(type_table[x.type.unqualified()].entity);
        if (tk == Type::Kind::ClassType && copied_class &&
            copy_reads_nothing(copied_class.value()) &&
            (!entity_table[copied_class.value()].details().lambda ||
             tokens.files.behavior.edition >= StandardEdition::Cplusplus17)) {
            const sema::Class copied = copied_class.value();
            if (empty_class(copied) && !entity_table[copied].member_count) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::ClassObject;
                return Constness::Constant;
            }
            ConstantEvaluation::Object temp;
            temp.frame = state.frame;
            auto place = state.objects.size();
            append_object(state, temp);
            Constness made =
                evaluate_initialization(state, x.type, {}, false, place);
            if (made == Constness::Constant) {
                v = state.objects[place].value;
                return Constness::Constant;
            }
        }
        return opaque_access(evaluation_trace, state, state.objects[object]);
    }
    /* [expr.const]/5.8: a variable that is not usable in constant
       expressions, read through a pointer or a reference */
    if (!(object & element_place) && state.objects[object].unusable) {
        Optional<sema::Declared> owner = state.objects[object].entity;
        if (owner) {
            Constness refused =
                unusable_variable_read(entity_table[owner], state.potential);
            if (refused == Constness::NotConstant)
                return refused;
        }
        if (!state.potential)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_NOT_CONSTANT;
    }
    /* [basic.life]: the storage of a deleted object */
    if (!(object & element_place) && state.objects[object].freed)
        return CONST_NOT_CONSTANT_RULE;
    v = place_value(state, object);
    /* [expr.const]/5.8: the object's value must be one it was given; an
       indeterminate value is undefined behavior ([basic.indet]/2) */
    if (v.kind == ConstantValue::Kind::None)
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
    return Constness::Constant;
}

/* [expr.const]/13: a member or base class subobject of an object of static
   storage duration that is not usable in constant expressions is designated,
   none of it read: its address is a constant whatever the object's value.
   Another object, opaque as the whole, stands for it. */
bool SemanticAnalysis::designate_static_part(ConstantEvaluation &state,
                                             uint32_t whole, uint32_t &part,
                                             SemanticIndex address_tree,
                                             uint32_t key)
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
    ConstantEvaluation::Object p;
    p.read_only = w.read_only;
    p.opaque = true;
    p.unusable = w.unusable;
    p.outside = w.outside;
    p.static_unusable = w.static_unusable;
    p.mutable_temporary = w.mutable_temporary;
    p.unknown_referent = w.unknown_referent;
    p.static_part = true;
    p.tree = address_tree;
    p.part_of = whole;
    p.part_key = key;
    part = state.objects.size();
    /* (w dangles once the objects grow) */
    append_object(state, p);
    /* [basic.stc.static]/1: a subobject of a static-duration object outlives
       any constexpr call frame that first designates it */
    if (!p.mutable_temporary)
        state.object_floor = state.objects.size();
    return true;
}

/* [expr.const]/13: an element of an array of static storage duration whose
   elements the evaluation does not hold (opaque_array_base: llvm's
   X86MCRegisterClassStorage.Classes[0] of an extern object), designated
   only: an object of its own stands for it, the tree of its address (the
   pointer p, the glvalue node's object) for lowering */
bool SemanticAnalysis::opaque_element_place(ConstantEvaluation &state,
                                            SemanticIndex node,
                                            const ConstantValue &p,
                                            uint32_t &object)
{
    if (p.kind != ConstantValue::Kind::Pointer || !p.count ||
        p.base < opaque_array_base || p.base >= unknown_bound_base ||
        !p.extent || p.offset >= p.extent)
        return false;
    uint32_t whole = p.base - opaque_array_base;
    if (whole >= state.objects.size() || state.objects[whole].frame)
        return false;
    QualifiedType element_pointer =
        QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                semantics[node].type.unqualified(), cv_none)),
                            cv_none);
    SemanticIndex address =
        pointer_tree(state, element_pointer, p, semantics[node].at);
    if (!address)
        return false;
    /* an element past the key range would wrap into the numbers of entities */
    if (p.offset >= opaque_array_limit - opaque_element_key)
        return false;
    uint32_t key = opaque_element_key + static_cast<uint32_t>(p.offset);
    return designate_static_part(state, whole, object, address, key);
}

/* whether place is the object evaluate_variable initializes (object 0), a
   variable of static storage duration that an address constant can name */
bool SemanticAnalysis::initialized_static_object(
    const ConstantEvaluation &state, uint32_t place) const
{
    if (place != 0 || state.objects.empty() || state.objects[0].frame ||
        !state.initialized_variable)
        return false;
    const Entity &variable = entity_table[state.initialized_variable.value()];
    return variable.kind == Entity::Kind::Variable && !variable.automatic &&
           !variable.nonstatic_member &&
           !variable.gnu_flags.has(GnuFlag::Weak) && !variable.c11_thread_local;
}

/* [intro.object]/9: an empty base of the static variable under
   initialization is designated by the variable itself
   (base_subobject_place); initializing it, which leaves no value, goes to
   an object of its own so as not to replace the variable's.  place
   otherwise */
uint32_t SemanticAnalysis::empty_base_target(ConstantEvaluation &state,
                                             QualifiedType t, uint32_t place)
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind != Type::Kind::ClassType || !is_class_entity(r.entity) ||
        !empty_class(class_of(t)))
        return place;
    /* (an empty base of a class with members, which the object stands for:
       base_subobject_place) */
    const ConstantValue &held = place_value(state, place);
    bool other_class = held.kind == ConstantValue::Kind::ClassObject &&
                       held.designator &&
                       held.designator != declared_or_none(r.entity);
    if (!other_class) {
        if (!initialized_static_object(state, place))
            return place;
        const struct Type &whole =
            type_table[entity_table[state.initialized_variable.value()]
                           .type.unqualified()];
        if (whole.kind != Type::Kind::ClassType || whole.entity == r.entity)
            return place;
    }
    ConstantEvaluation::Object scratch;
    place = state.objects.size();
    append_object(state, scratch);
    return place;
}

/* [intro.object]/9: whether base is an empty non-virtual base class
   subobject of the class object at place, the static variable under
   initialization (not a subobject of another object) */
bool SemanticAnalysis::empty_base_of_initialized_variable(
    const ConstantEvaluation &state, uint32_t place,
    Optional<sema::Field> base) const
{
    if (!base || !initialized_static_object(state, place))
        return false;
    const sema::Declared b_handle = base.value();
    const Entity &b = b_handle.entity();
    const struct Type &bt = type_table[b.type.unqualified()];
    return !b.virtual_base && bt.kind == Type::Kind::ClassType &&
           is_class_entity(bt.entity) && empty_class(class_of(b.type));
}

/* [class.derived]/2: the place of the base class subobject base inside
   the class object at place (the subobjects with data are members of
   the class, base-clause.cpp), or unknown: an empty base has none */
Constness SemanticAnalysis::base_subobject_place(
    ConstantEvaluation &state, uint32_t place, Optional<sema::Field> base_field,
    uint32_t &out, QualifiedType pointer_type, TokenIndex at)
{
    if (!base_field)
        return CONST_UNKNOWN;
    const sema::Field base = base_field.value();
    /* an inherited member function called on a variable that is no
       constant (Highway's st.LanesPerKey()): its object has no value, and
       nothing of it is read through the base either */
    if (state.member_call_object && !(place & element_place) &&
        place < state.objects.size() && state.objects[place].opaque) {
        out = place;
        return Constness::Constant;
    }
    /* [intro.object]/9: an empty base at its object's address, the object
       of a member call that reads none of it (Traits().LanesPerKey()) */
    /* (base is the base class subobject's entity: its class is asked) */
    if (state.member_call_object && empty_class(base_class_of(base))) {
        out = place;
        return Constness::Constant;
    }
    /* [intro.object]/9: an empty base subobject is at its object's address
       and has no member to read or write: libc++'s tuple<E> constructs
       its __tuple_leaf, derived from E, through it */
    {
        const ConstantValue &whole = place_value(state, place);
        if (whole.kind == ConstantValue::Kind::ClassObject &&
            whole.designator &&
            empty_class(class_of(whole.designator.value())) &&
            empty_class(base_class_of(base))) {
            out = place;
            return Constness::Constant;
        }
    }
    /* ([conv.ptr]/3: the pointer to the member converted to the base) */
    SemanticIndex converted_tree = {};
    SemanticIndex source_tree = {};
    if (!(place & element_place) && place < state.objects.size())
        source_tree = state.objects[place].tree;
    /* (a static variable itself: `&x`) */
    if (!source_tree && !(place & element_place) &&
        place < state.objects.size() && state.objects[place].entity &&
        !state.objects[place].frame && state.objects[place].opaque) {
        const Entity &variable =
            entity_table[state.objects[place].entity.value()];
        if (variable.kind == Entity::Kind::Variable && !variable.automatic &&
            !variable.nonstatic_member) {
            ExpressionMeaning named;
            named.type = variable.type;
            named.category = ValueCategory::Lvalue;
            named.entity = state.objects[place].entity;
            SemanticIndex node =
                expression_node(SemanticNode::Kind::Entity, named, at,
                                index_of(named.entity).index());
            ExpressionMeaning address;
            address.type = QualifiedType::make(
                type_table.pointer_to(variable.type), cv_none);
            address.category = ValueCategory::Prvalue;
            address.evaluation = Constness::Unknown;
            source_tree =
                expression_node(SemanticNode::Kind::Address, address, at, node);
        }
    }
    if (source_tree) {
        ExpressionMeaning converted_pointer;
        converted_pointer.type = pointer_type;
        converted_pointer.category = ValueCategory::Prvalue;
        converted_pointer.evaluation = Constness::Unknown;
        converted_tree = expression_node(
            SemanticNode::Kind::Conversion, converted_pointer, at, source_tree,
            base.index(), ConversionKind::DerivedToBase);
    }
    if (designate_static_part(state, place, out, converted_tree,
                              base.index().index()))
        return Constness::Constant;
    /* [intro.object]/9: an empty base of the static variable under
       initialization, which has no member for it: its address, &variable
       converted, is a constant (`this` converted to the base in the
       variable's constructor, abseil's btree EmptyNodeType); nothing of it
       is read: the whole designates it, as for an empty whole above, and
       pointer_tree converts &variable to the base */
    if (empty_base_of_initialized_variable(state, place, field_or_none(base))) {
        out = place;
        return Constness::Constant;
    }
    if (find_base_subobject(state, place, field_of(base), out))
        return Constness::Constant;
    /* [intro.object]/9: an empty base of a class with members has no
       member for it either: the object stands for it (nothing of it is read
       or written; a class with two such bases tells them apart by their
       wholes).  Not through another empty base the object stands for
       already: in D : L, R with L : E and R : E, both E would be D's place,
       while [intro.object]/9 gives them distinct addresses */
    const ConstantValue &whole = place_value(state, place);
    if (whole.kind == ConstantValue::Kind::ClassObject &&
        whole.designator == declared_or_none(entity_table[base].enclosing) &&
        !entity_table[base].virtual_base && empty_class(base_class_of(base))) {
        out = place;
        return Constness::Constant;
    }
    return CONST_UNKNOWN;
}

/* [class.derived]/2: the place of the base class subobject base in the
   class object at place: one of its members, or one of an intermediate
   base's (a pointer converted from the most derived class to an indirect
   base in one step, as the operand of an overloaded unary operator is) */
bool SemanticAnalysis::find_base_subobject(ConstantEvaluation &state,
                                           uint32_t place, sema::Field base,
                                           uint32_t &out)
{
    const ConstantValue o = place_value(state, place);
    if (o.kind != ConstantValue::Kind::ClassObject || !o.designator)
        return false;
    const Entity &k = entity_table[o.designator];
    for (auto [i, member] :
         enumerate(class_members.run(k.first_member, k.member_count)))
        if (member == base) {
            out = element_place | (o.first + i);
            return true;
        }
    for (uint32_t i = 0; i < k.member_count; i++) {
        sema::Field member = class_members[k.first_member + i];
        if (entity_table[member].base_subobject &&
            find_base_subobject(state, element_place | (o.first + i), base,
                                out))
            return true;
    }
    return false;
}

/* [expr.static.cast]/11: the class object that holds the base subobject at
   place: found among the objects and elements of the evaluation */
Constness SemanticAnalysis::derived_object_place(
    const ConstantEvaluation &state, uint32_t place,
    Optional<sema::Field> base_field, uint32_t &out) const
{
    if (!base_field)
        return CONST_UNKNOWN;
    const sema::Field base = base_field.value();
    /* [intro.object]/9: an empty base the object of its class stands for
       (base_subobject_place) */
    if (place < state.objects.size() || (place & element_place)) {
        const ConstantValue &held = place_value(state, place);
        if (held.kind == ConstantValue::Kind::ClassObject && held.designator &&
            held.designator == declared_or_none(entity_table[base].enclosing) &&
            empty_class(base_class_of(base))) {
            out = place;
            return Constness::Constant;
        }
    }
    if (!(place & element_place)) {
        /* [expr.static.cast]/11: the object is not a subobject of the class
           it is cast to when it is a complete object of another class: the
           cast has undefined behavior ([expr.const]/5.7, clang: cannot cast
           object of dynamic type to type) */
        if (place >= state.objects.size())
            return CONST_UNKNOWN;
        const ConstantEvaluation::Object &whole = state.objects[place];
        if (whole.unknown_referent && !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::cast_dynamic_type);
        if (whole.opaque || whole.heap ||
            whole.value.kind != ConstantValue::Kind::ClassObject ||
            !whole.value.designator)
            return CONST_UNKNOWN;
        const sema::Class held_class = class_of(whole.value.designator.value());
        for (sema::Field member_index : held_class.members())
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
            const ConstantValue *v = &state.elements[0];
            if (pass)
                v = &state.elements[i];
            else
                v = &state.objects[i].value;
            if (v->kind != ConstantValue::Kind::ClassObject || !v->designator ||
                index < v->first || index >= v->first + v->count)
                continue;
            const Entity &k = entity_table[v->designator];
            if (class_members[k.first_member + (index - v->first)] != base) {
                if (!state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_UNKNOWN;
            }
            out = static_cast<uint32_t>(i);
            if (pass)
                out |= element_place;
            return Constness::Constant;
        }
    }
    return CONST_UNKNOWN;
}

/* [expr.static.cast]/11: a pointer to a base of a variable that is no
   constant (&t converted to its bases, the object's tree) converted back
   to the class of base: t's class is the dynamic type, so a class not
   derived from it holds no such object; one that it is, or is derived
   from, is &t converted to it again */
Constness SemanticAnalysis::downcast_static_base(
    ConstantEvaluation &state, uint32_t place, sema::Field base,
    ConstantValue &v, QualifiedType pointer_type, TokenIndex at)
{
    SemanticIndex root = state.objects[place].tree;
    while (semantics[root].kind == SemanticNode::Kind::Conversion &&
           semantics[root].conversion() == ConversionKind::DerivedToBase)
        root = semantics[root].as<SemanticNode::Kind::Conversion>().operand();
    if (semantics[root].kind != SemanticNode::Kind::Address ||
        semantics[semantics[root].as<SemanticNode::Kind::Address>().operand()]
                .kind != SemanticNode::Kind::Entity)
        return CONST_UNKNOWN;
    const Entity &variable = entity_table
        [semantics[semantics[root].as<SemanticNode::Kind::Address>().operand()]
             .entity_a()];
    QualifiedType var_type = variable.type;
    var_type = referenced_type(var_type);
    const sema::Scope target = entity_table[base].enclosing;
    Optional<sema::Class> dynamic = as_class(var_type), to = target.as_class();
    if (!dynamic || !to)
        return CONST_UNKNOWN;
    OwnedArray<sema::Field> steps;
    if (!nonvirtual_path(dynamic.value(), to.value(), steps)) {
        if (base_subobjects(dynamic.value(), to.value()))
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT_NOTE(rule_note::cast_dynamic_type);
    }
    SemanticIndex converted_tree = root;
    for (size_t i = 0; i < steps.size(); i++) {
        ExpressionMeaning converted;
        converted.type = pointer_type;
        if (i + 1 < steps.size())
            converted.type = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    entity_table[steps[i]].type.unqualified(),
                    variable.type.cv())),
                cv_none);
        converted.category = ValueCategory::Prvalue;
        converted.evaluation = Constness::Unknown;
        converted_tree = expression_node(
            SemanticNode::Kind::Conversion, converted, at, converted_tree,
            steps[i].index(), ConversionKind::DerivedToBase);
    }
    return evaluate_node(state, converted_tree, v);
}

/* [expr.add]/4: the pointer v to the element at index of an array the
   evaluation holds gets that array's base, extent and offset, so that
   arithmetic moves within it; no array holds it: v stays a pointer to one
   object */
void SemanticAnalysis::locate_element_array(const ConstantEvaluation &state,
                                            uint32_t index,
                                            ConstantValue &v) const
{
    for (size_t pass = 0; pass < 2; pass++) {
        size_t n = state.objects.size();
        if (pass)
            n = state.elements.size();
        for (size_t i = 0; i < n; i++) {
            ConstantValue a;
            if (pass)
                a = state.elements[i];
            else
                a = state.objects[i].value;
            if (a.kind != ConstantValue::Kind::Array || index < a.first ||
                index >= a.first + a.count)
                continue;
            v.base = a.first;
            v.extent = a.count;
            v.offset = index - a.first;
            return;
        }
    }
}

/* [conv.ptr]/3, [expr.static.cast]/11: the pointer p converted to the
   base class subobject (to_base) or back to the class object holding it */
Constness SemanticAnalysis::convert_base_pointer(ConstantEvaluation &state,
                                                 bool to_base, sema::Field base,
                                                 const ConstantValue &p,
                                                 ConstantValue &v,
                                                 QualifiedType pointer_type,
                                                 TokenIndex at)
{
    if (p.kind != ConstantValue::Kind::Pointer)
        return CONST_UNKNOWN;
    v = p;
    if (!p.count)
        return Constness::Constant;
    uint32_t place = 0;
    Constness c = pointed_place(state, p, place);
    if (c != Constness::Constant)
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
    if (c != Constness::Constant)
        return c;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
    v.count = 1;
    v.first = moved;
    if (!(moved & element_place)) {
        v.stamp = state.objects[moved].serial;
        return Constness::Constant;
    }
    /* [expr.add]/4: the class object an element of an array is a pointer
       to that element, which arithmetic moves within the array (clang
       forgets the array until the pointer is stored: (D *)pb - 1 in one
       expression is not constant there, a variable holding (D *)pb minus
       1 is) */
    locate_element_array(state, moved & ~element_place, v);
    return Constness::Constant;
}

/* the most derived class object the subobject at place is part of: the
   enclosing object while the place is a base class subobject of one */
uint32_t SemanticAnalysis::most_derived_place(const ConstantEvaluation &state,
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
                Optional<const ConstantValue &> candidate;
                if (pass)
                    candidate = state.elements[i];
                else
                    candidate = state.objects[i].value;
                const ConstantValue &o = candidate.value();
                if (o.kind != ConstantValue::Kind::ClassObject ||
                    !o.designator || index < o.first ||
                    index >= o.first + o.count)
                    continue;
                const Entity &k = entity_table[o.designator];
                const sema::Field member =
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
bool SemanticAnalysis::subobject_of_class(const ConstantEvaluation &state,
                                          uint32_t place, sema::Class target,
                                          uint32_t &out) const
{
    const ConstantValue &o = place_value(state, place);
    if (o.kind != ConstantValue::Kind::ClassObject)
        return false;
    if (o.designator == target) {
        out = place;
        return true;
    }
    const Entity &k = entity_table[o.designator];
    for (auto [i, member] :
         enumerate(class_members.run(k.first_member, k.member_count))) {
        if (!entity_table[member].base_subobject)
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
Constness SemanticAnalysis::virtual_target(const ConstantEvaluation &state,
                                           const ConstantValue &self,
                                           sema::Function f,
                                           Optional<sema::Declared> &g,
                                           ConstantValue &adjusted) const
{
    uint32_t place = 0;
    Constness c = pointed_place(state, self, place);
    if (c != Constness::Constant)
        return c;
    uint32_t top = most_derived_place(state, place, true);
    if (!(top & element_place) && top < state.objects.size() &&
        (state.objects[top].unknown_referent ||
         (state.objects[top].opaque && state.objects[top].entity &&
          !entity_table[state.objects[top].entity.value()].constexpr_)))
        return CONST_NOT_CONSTANT_NOTE(rule_note::unknown_dynamic_type);
    const ConstantValue &o = place_value(state, top);
    if (o.kind != ConstantValue::Kind::ClassObject || !o.designator)
        return CONST_UNKNOWN;
    Optional<const DynamicClass &> d =
        dynamic_of(class_of(o.designator.value()));
    if (!d || !d->group_count)
        return CONST_UNKNOWN;
    const VtableGroup &first = vtable_groups[d->first_group];
    const VtableGroup &last =
        vtable_groups[d->first_group + d->group_count - 1];
    Optional<sema::Function> found;
    for (uint32_t k = first.first_slot; k < last.first_slot + last.slot_count;
         k++) {
        sema::Function slot = vtable_slots[k];
        if (slot == f || overrides_function(slot, f)) {
            found = slot;
            break;
        }
    }
    if (!found || entity_table[found.value()].pure ||
        entity_table[found.value()].kind != Entity::Kind::Function)
        return CONST_UNKNOWN;
    uint32_t sub = 0;
    if (!subobject_of_class(
            state, top, entity_table[found.value()].enclosing.to_class(), sub))
        return CONST_UNKNOWN;
    adjusted = ConstantValue();
    adjusted.kind = ConstantValue::Kind::Pointer;
    adjusted.count = 1;
    adjusted.first = sub;
    if (!(sub & element_place))
        adjusted.stamp = state.objects[sub].serial;
    g = as_declared(found);
    return Constness::Constant;
}

/* [expr.sub]/1: the pointer E1[E2] designates, "*((E1)+(E2))": the pointer
   operand (an array converted) moved by the index */
Constness SemanticAnalysis::evaluate_subscript_pointer(
    ConstantEvaluation &state, SemanticIndex node, ConstantValue &moved)
{
    const SemanticNode x = semantics[node];
    SemanticIndex pointer_node = x.as<SemanticNode::Kind::Subscript>().base(),
                  index_node = x.as<SemanticNode::Kind::Subscript>().index();
    if (type_table[semantics[pointer_node].type.unqualified()].kind !=
        Type::Kind::Pointer) {
        SemanticIndex held = pointer_node;
        pointer_node = index_node;
        index_node = held;
    }
    /* [expr.sub]/1 (C++17): E1 is sequenced before E2, whichever is the
       pointer (op 1: the analysis put the written E2 first) */
    ConstantValue p, index;
    SemanticIndex first_node = pointer_node, second_node = index_node;
    ConstantValue *first = &p, *second = &index;
    if (x.op == 1) {
        first_node = index_node;
        second_node = pointer_node;
        first = &index;
        second = &p;
    }
    Constness c = evaluate_node(state, first_node, *first);
    if (c != Constness::Constant)
        return c;
    c = evaluate_node(state, second_node, *second);
    if (c != Constness::Constant)
        return c;
    if (p.kind != ConstantValue::Kind::Pointer ||
        index.kind != ConstantValue::Kind::Integer)
        return CONST_UNKNOWN;
    common::Int128 n = 0;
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
void SemanticAnalysis::array_element_pointer(const ConstantEvaluation &state,
                                             uint32_t place,
                                             ConstantValue &p) const
{
    const uint32_t index = place & ~element_place;
    for (size_t pass = 0; pass < 2; pass++) {
        size_t n = state.objects.size();
        if (pass)
            n = state.elements.size();
        for (size_t i = 0; i < n; i++) {
            /* the objects, then the elements of arrays: index only the
               table this pass walks */
            Optional<const ConstantValue &> held;
            if (pass)
                held = state.elements[i];
            else
                held = state.objects[i].value;
            const ConstantValue &a = held.value();
            if (a.kind != ConstantValue::Kind::Array || index < a.first ||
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
Constness SemanticAnalysis::pointed_place(const ConstantEvaluation &state,
                                          const ConstantValue &p,
                                          uint32_t &place) const
{
    if (p.kind != ConstantValue::Kind::Pointer)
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
        if (state.reading && !state.potential &&
            (p.base != single_object_base ||
             ((p.first & element_place) &&
              (p.first & ~element_place) < state.elements.size() &&
              state.elements[p.first & ~element_place].kind !=
                  ConstantValue::Kind::None &&
              state.elements[p.first & ~element_place].kind !=
                  ConstantValue::Kind::Array) ||
             (!(p.first & element_place) && p.first < state.objects.size() &&
              state.objects[p.first].entity &&
              type_table[entity_table[state.objects[p.first].entity.value()]
                             .type.unqualified()]
                      .kind != Type::Kind::Array)))
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_past_the_end);
        if (!state.potential && p.base != single_object_base)
            return CONST_NOT_CONSTANT_RULE;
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
                const ConstantEvaluation::Object &o =
                    state.objects[p.base - opaque_array_base];
                const Entity &e = entity_table[index_of(o.entity)];
                /* (a variable whose declaration analysis did not finish:
                   whether it is constexpr is not known) */
                if (o.entity && !declaration_well_formed(e.holder))
                    return CONST_UNKNOWN_HELD(e);
                if (!o.static_part && o.entity &&
                    e.kind == Entity::Kind::Variable && !e.constexpr_ &&
                    !e.automatic && o.entity != state.initialized_variable &&
                    type_table[e.type.unqualified()].kind ==
                        Type::Kind::Array) {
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
        /* [basic.life]/4: an element of an array delete[] ended */
        if (state.freed_heap_arrays && p.base != single_object_base)
            for (const ConstantEvaluation::Object &o : state.objects)
                if (o.heap_array && o.freed &&
                    o.value.kind == ConstantValue::Kind::Array &&
                    o.value.count && o.value.first == p.base) {
                    if (state.reading && !state.potential)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::read_outside_lifetime);
                    if (state.writing && !state.potential)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::modify_outside_lifetime);
                    if (!state.potential)
                        return CONST_NOT_CONSTANT_RULE;
                    return CONST_NOT_CONSTANT;
                }
        /* [class.union]/2: a member that is no longer the active one */
        if (state.elements[index & ~element_place].inactive) {
            if (state.reading && !state.potential)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::read_inactive_union_member);
            if (state.writing) {
                if (!state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_UNKNOWN;
            }
        }
    } else if (index >= state.objects.size() ||
               (p.stamp && state.objects[index].serial != p.stamp)) {
        /* (a place that is gone, or another object's now) */
        if (state.reading && !state.potential && p.stamp)
            return CONST_NOT_CONSTANT_NOTE(rule_note::read_outside_lifetime);
        if (state.writing && !state.potential && p.stamp)
            return CONST_NOT_CONSTANT_NOTE(rule_note::modify_outside_lifetime);
        if (!state.potential && p.stamp)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_UNKNOWN;
    } else if (state.objects[index].inactive_union) {
        /* [class.union]/2: if the union member has since become active,
           resolve the chain to its live subobject place */
        std::array<uint32_t, 16> chain = {};
        uint32_t depth = 0;
        uint32_t cur = index;
        while (!(cur & element_place) && cur < state.objects.size() &&
               state.objects[cur].inactive_union && depth < 16) {
            chain[depth++] = cur;
            cur = state.objects[cur].part_of;
        }
        if (depth > 0 &&
            place_value(state, cur).kind == ConstantValue::Kind::UnionObject &&
            place_value(state, cur).member ==
                part_field(state.objects[chain[depth - 1]].part_key)) {
            uint32_t live = element_place | place_value(state, cur).first;
            bool ok = true;
            for (uint32_t i = depth - 1; i-- > 0;) {
                const ConstantValue &cv = place_value(state, live);
                if (cv.kind != ConstantValue::Kind::ClassObject) {
                    ok = false;
                    break;
                }
                const Entity &k = entity_table[cv.designator];
                const sema::Field m =
                    part_field(state.objects[chain[i]].part_key).value();
                uint32_t found = ~0u;
                for (uint32_t j = 0; j < k.member_count; j++)
                    if (class_members[k.first_member + j] == m) {
                        found = j;
                        break;
                    }
                if (found == ~0u) {
                    ok = false;
                    break;
                }
                live = element_place | (cv.first + found);
            }
            if (ok) {
                place = live;
                return Constness::Constant;
            }
        }
        if (state.reading && !state.potential)
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::read_inactive_union_member);
        /* the placeholder holds no value: nothing is stored in it */
        if (state.writing) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_UNKNOWN;
        }
    }
    place = index;
    return Constness::Constant;
}

/* [class.bit]/1: a bit-field holds the value modulo 2^width ([conv.integral],
   as the type of the field when it is signed: the width's sign bit); the
   value v stored to the member the node target names */
ConstantValue SemanticAnalysis::bit_field_stored(SemanticIndex target,
                                                 ConstantValue v) const
{
    if (semantics[target].kind != SemanticNode::Kind::Member)
        return v;
    return bit_field_member_stored(field_of(semantics[target].entity_b()), v);
}

ConstantValue SemanticAnalysis::bit_field_member_stored(sema::Field member,
                                                        ConstantValue v) const
{
    const Entity &m = entity_table[member];
    if (!m.bit_field || !m.details().bit_width || m.details().bit_width >= 64 ||
        v.kind != ConstantValue::Kind::Integer)
        return v;
    FundamentalType t = evaluated_type(m.type);
    if (t == FundamentalType::None || fundamental_type_is_floating(t))
        return v;
    common::UInt128 mask =
        (static_cast<common::UInt128>(1) << m.details().bit_width) - 1;
    common::UInt128 kept = v.integer & mask;
    if (t != FundamentalType::Bool &&
        fundamental_type_is_signed(tokens.files.behavior, t) &&
        (kept >> (m.details().bit_width - 1)) & 1)
        kept |= ~mask;
    v.integer = kept;
    return v;
}

/* the integer operand of pointer arithmetic as a signed count; a value an
   unsigned type holds above what a signed count does is no index of any
   array ([expr.add]/4) */
bool SemanticAnalysis::pointer_offset_count(QualifiedType type,
                                            const ConstantValue &i,
                                            common::Int128 &n) const
{
    FundamentalType t = evaluated_type(type);
    n = static_cast<common::Int128>(i.integer);
    if (t == FundamentalType::None ||
        fundamental_type_is_signed(tokens.files.behavior, t))
        return true;
    return i.integer <= static_cast<common::UInt128>(INT64_MAX);
}

/* [expr.add]/4: "If P points to an element x[i] of an array object x with n
   elements, the expressions P + J and J + P (where J has the value j) point
   to the (possibly hypothetical) element x[i + j] if 0 <= i + j <= n;
   otherwise, the behavior is undefined."  The null pointer plus 0 is null
   (/4.1).  A pointer to an object that is not an element is not moved
   (unknown) except by 0. */
Constness SemanticAnalysis::offset_pointer(const ConstantValue &p,
                                           common::Int128 n,
                                           ConstantValue &moved) const
{
    if (p.kind != ConstantValue::Kind::Pointer)
        return CONST_UNKNOWN;
    moved = p;
    if (n == 0)
        return Constness::Constant;
    if (!p.count)
        return CONST_NOT_CONSTANT_RULE;
    /* an array of unknown bound: any other element is not known to exist
       (the wording of CWG direction, clang's note) */
    if (p.base == unknown_bound_base)
        return CONST_NOT_CONSTANT_NOTE(rule_note::index_unknown_bound);
    if (!p.extent || p.base == single_object_base) {
        /* [expr.add]/4.2 ([basic.compound]/3.3): "an object that is not an
           array element is considered to belong to an array with one
           element of that type": the pointer to it moved by 0 or 1 */
        common::Int128 j = n;
        if (p.extent)
            j += static_cast<common::Int128>(p.offset);
        if (j < 0 || j > 1)
            return CONST_NOT_CONSTANT_RULE;
        moved.offset = static_cast<uint64_t>(j);
        moved.extent = 0;
        moved.base = 0;
        if (j) {
            moved.extent = 1;
            moved.base = single_object_base;
        }
        return Constness::Constant;
    }
    common::Int128 i = static_cast<common::Int128>(p.offset) + n;
    /* [expr.add]/4.2, [expr.const]/5.7: undefined behavior */
    if (i < 0 || i > static_cast<common::Int128>(p.extent))
        return CONST_NOT_CONSTANT_RULE;
    moved.offset = static_cast<uint64_t>(i);
    moved.first = element_place | (p.base + static_cast<uint32_t>(i));
    return Constness::Constant;
}

/* [conv.array]/1: "An lvalue or rvalue of type 'array of N T' ... can be
   converted to a prvalue of type 'pointer to T'.  The result is a pointer
   to the first element of the array." */
/* [lex.string]/9: a string literal object of the text's chars and the
   terminating zero, read-only */
uint32_t SemanticAnalysis::text_object(ConstantEvaluation &state,
                                       const char *text, size_t size)
{
    uint32_t count = static_cast<uint32_t>(size) + 1;
    ConstantValue a;
    a.kind = ConstantValue::Kind::Array;
    a.first = state.elements.size();
    a.count = count;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t u = 0;
        if (i < size)
            u = static_cast<uint8_t>(text[i]);
        state.elements.append(value_of(FundamentalType::Char, u));
        state.element_read_only.append(1);
    }
    ConstantEvaluation::Object o;
    o.read_only = true;
    o.literal = true;
    o.value = a;
    auto object = state.objects.size();
    append_object(state, o);
    pin_objects(state);
    return object;
}

/* [ext:clang_source_location] the place is the call's inside a default
   argument, else where the builtin is written (as the lowering's) */
Constness SemanticAnalysis::evaluate_source_location(ConstantEvaluation &state,
                                                     const SemanticNode &x,
                                                     ConstantValue &v)
{
    TokenIndex at = x.at;
    Optional<sema::Function> function = x.function_or_none_b();
    auto which = static_cast<SourceLocationBuiltin>(x.op);
    if (which == SourceLocationBuiltin::PlacedObject)
        return source_location_object(state, at, function, x.type, v);
    if (state.call_site_at) {
        at = state.call_site_at;
        function = {};
        if (state.call_site_function)
            function = as_function(state.call_site_function.value());
    }
    SourcePosition p = tokens.position(at);
    if (which == SourceLocationBuiltin::Line ||
        which == SourceLocationBuiltin::Column) {
        FundamentalType t = evaluated_type(x.type);
        if (t == FundamentalType::None)
            return CONST_UNKNOWN;
        uint64_t n = p.column;
        if (which == SourceLocationBuiltin::Line)
            n = p.line;
        v = value_of(t, n);
        return Constness::Constant;
    }
    OwnedBuffer text;
    if (which == SourceLocationBuiltin::Function) {
        if (function && entity_table[function.value()].name) {
            size_t length = 0;
            const char *name = tokens.files.identifiers.spelling(
                entity_table[function.value()].name - 1, &length);
            common::buffer_append(text.get(), name, length);
        }
    } else if (which == SourceLocationBuiltin::Object) {
        return source_location_object(state, at, function, x.type, v);
    } else {
        const char *name = "";
        if (p.file_name)
            name = p.file_name;
        const char *slash = strrchr(name, '/');
        if (which == SourceLocationBuiltin::FileName && slash)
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
Constness SemanticAnalysis::source_location_object(
    ConstantEvaluation &state, TokenIndex at, Optional<sema::Function> function,
    QualifiedType pointer, ConstantValue &v)
{
    QualifiedType impl_type = type_table[pointer.unqualified()].operand;
    const struct Type &impl = type_table[impl_type.unqualified()];
    if (impl.kind != Type::Kind::ClassType)
        return CONST_UNKNOWN;
    const Entity &k = entity_table[impl.entity];
    OwnedBuffer function_text;
    if (function && (!keep_pretty_function(function_of(index_of(function))) ||
                     !predefined_name_text(function, PredefinedNameForm::Pretty,
                                           function_text, at)))
        return CONST_UNKNOWN;
    SourcePosition p = tokens.position(at);
    const char *file = "";
    if (p.file_name)
        file = p.file_name;
    ConstantValue o;
    o.kind = ConstantValue::Kind::ClassObject;
    o.designator = declared_of(impl.entity);
    o.count = k.member_count;
    std::array<ConstantValue, 4> made;
    std::array<bool, 4> found = {};
    static const std::array<const char *, 4> names = {
        "_M_file_name", "_M_function_name", "_M_line", "_M_column"};
    std::array<uint32_t, 4> slot = {};
    for (auto [i, member] :
         enumerate(class_members.run(k.first_member, k.member_count))) {
        const Entity &m = entity_table[member];
        size_t length = 0;
        const char *name = "";
        if (m.name)
            name = tokens.files.identifiers.spelling(m.name - 1, &length);
        for (size_t n = 0; n < names.size(); n++)
            if (length == strlen(names[n]) && !memcmp(name, names[n], length)) {
                found[n] = true;
                slot[n] = i;
            }
    }
    for (bool f : found)
        if (!f)
            return CONST_UNKNOWN;
    Constness c = first_element_pointer(
        state, text_object(state, file, strlen(file)), made[0]);
    if (c != Constness::Constant)
        return c;
    c = first_element_pointer(
        state, text_object(state, function_text.data(), function_text.size()),
        made[1]);
    if (c != Constness::Constant)
        return c;
    /* (in the members' own types: clang's signed char _M_line wraps) */
    auto member_type = [&](size_t n) {
        return fundamental_of(
            entity_table[class_members[k.first_member + slot[n]]].type);
    };
    auto member_value = [&](size_t n, uint32_t number) {
        FundamentalType t = member_type(n);
        return value_of(t, integer_wrap(tokens.files.behavior, t, number));
    };
    made[2] = member_value(2, p.line);
    made[3] = member_value(3, p.column);
    /* [impl.clang] one object per content: the same file, function, line
       and column (as the members hold them) give the same address */
    for (uint32_t i = 0; i < state.objects.size(); i++) {
        const ConstantEvaluation::Object &seen = state.objects[i];
        if (!seen.source_location || !seen.tree ||
            semantics[seen.tree].entity_b() != index_of(function) ||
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
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.count = 1;
        v.first = i;
        v.stamp = seen.serial;
        return Constness::Constant;
    }
    o.first = state.elements.size();
    for (uint32_t i = 0; i < k.member_count; i++) {
        state.elements.append(ConstantValue());
        state.element_read_only.append(1);
    }
    for (size_t n = 0; n < made.size(); n++)
        state.elements[o.first + slot[n]] = made[n];
    ConstantEvaluation::Object object;
    object.read_only = true;
    object.source_location = true;
    object.value = o;
    /* (its address as the lowering emits it, data of its own) */
    ExpressionMeaning m;
    m.type = QualifiedType::make(pointer.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    object.tree = expression_node(
        SemanticNode::Kind::SourceLocation, m, at, 0, index_of(function),
        static_cast<uint8_t>(SourceLocationBuiltin::PlacedObject));
    auto place = state.objects.size();
    append_object(state, object);
    pin_objects(state);
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
    v.count = 1;
    v.first = place;
    v.stamp = state.objects[place].serial;
    return Constness::Constant;
}

Constness SemanticAnalysis::evaluate_array_pointer(ConstantEvaluation &state,
                                                   SemanticIndex node,
                                                   ConstantValue &v)
{
    uint32_t array = 0;
    Constness c = evaluate_object(state, node, array);
    if (c != Constness::Constant)
        return c;
    /* (the decay of an array the evaluation has no value for: its address
       is not read, [expr.const]/5.8 does not apply) */
    if (!(array & element_place) && state.objects[array].opaque) {
        /* a declared array of unknown bound (`extern int a[];`): its first
           element's address ([conv.array]/1) */
        const Optional<sema::Declared> owner = state.objects[array].entity;
        /* ... or an array member of such a variable, designated only
           ([expr.const]/13: llvm's `constexpr const TargetRegisterClass &R
           = X86MCRegisterClassStorage.Classes[0]` of an extern object) */
        bool static_member = state.objects[array].static_part &&
                             semantics[node].type.unqualified();
        bool ref_var =
            owner && entity_table[owner].kind == Entity::Kind::Variable &&
            (type_table[entity_table[owner].type.unqualified()].kind ==
                 Type::Kind::LvalueReference ||
             type_table[entity_table[owner].type.unqualified()].kind ==
                 Type::Kind::RvalueReference);
        if (static_member || ref_var ||
            (owner && entity_table[owner].kind == Entity::Kind::Variable &&
             !entity_table[owner].automatic)) {
            QualifiedType array_type = semantics[node].type;
            if (!static_member && !ref_var)
                array_type = entity_table[owner].type;
            else if (ref_var)
                array_type = signature(owner.value()).result();
            const struct Type &t = type_table[array_type.unqualified()];
            if (t.kind == Type::Kind::Array && !t.bound_known) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                v.count = 1;
                v.base = unknown_bound_base;
                v.first = array;
                v.stamp = state.objects[array].serial;
                return Constness::Constant;
            }
            /* an array of known bound whose elements the evaluation does not
               hold (not constexpr, or declared only): the pointer has its
               extent, so [expr.add]/4's bounds apply; its elements are never
               read (the place is no element of the evaluation) */
            if (t.kind == Type::Kind::Array && t.bound_known && t.bound &&
                t.bound < opaque_array_limit) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                v.count = 1;
                v.base = opaque_array_base + array;
                v.extent = static_cast<uint32_t>(t.bound);
                v.offset = 0;
                v.first = element_place | v.base;
                return Constness::Constant;
            }
        }
        return CONST_UNKNOWN;
    }
    return first_element_pointer(state, array, v);
}

/* [conv.array]: the pointer to the first element of the array object */
Constness SemanticAnalysis::first_element_pointer(ConstantEvaluation &state,
                                                  uint32_t array,
                                                  ConstantValue &v)
{
    const ConstantValue a = place_value(state, array);
    /* [basic.life]/7: an element of the variable named in its own
       initializer before the initialization made it (an array the
       evaluation made has a value from the start: one with none is a part
       of the variable not initialized yet) */
    if (state.initialized_variable && a.kind == ConstantValue::Kind::None &&
        state.reading && !state.potential)
        return CONST_NOT_CONSTANT_NOTE(rule_note::read_outside_lifetime);
    if (a.kind != ConstantValue::Kind::Array || !a.count)
        return CONST_UNKNOWN;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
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
        /* (the object of the evaluation: a reference to it decays to the
           same pointer each time, as fmt's consteval format string reads) */
        v.stamp = state.objects[array].serial;
        if (!state.frame) {
            const TokenIndex made_at = state.literal_token(array);
            if (made_at)
                v.stamp = literal_version | made_at.index();
        }
    }
    return Constness::Constant;
}

/* [class.temporary]/2: object, made from objects_before on, is a
   temporary of the type referred (a reference's, or a pointer's: the
   object it points to), with the objects made on the way, which only it
   reaches; one an inner binding or cast materialized keeps its type
   ((A &)(const A &)A{1}, [expr.static.cast]/4) */
void SemanticAnalysis::mark_temporaries(ConstantEvaluation &state,
                                        size_t objects_before, uint32_t object,
                                        QualifiedType referred) const
{
    if ((object & element_place) || object < objects_before ||
        object >= state.objects.size())
        return;
    const struct Type &rt = type_table[referred.unqualified()];
    if (rt.kind == Type::Kind::LvalueReference ||
        rt.kind == Type::Kind::RvalueReference ||
        rt.kind == Type::Kind::Pointer)
        referred = rt.operand;
    Qualifiers cv = cv_of(type_table, referred);
    for (size_t i = objects_before; i < state.objects.size(); i++) {
        ConstantEvaluation::Object &t = state.objects[i];
        if (t.entity || t.literal || t.heap || t.frame != state.frame ||
            t.temporary)
            continue;
        t.temporary = true;
        t.const_temporary = cv.has(cv_const) && !cv.has(cv_volatile);
    }
}

/* [dcl.init.ref]/5.1: a reference bound to a glvalue refers to its object;
   to a prvalue ([dcl.init.ref]/5.2, a temporary) is not modelled */
Constness SemanticAnalysis::evaluate_binding(ConstantEvaluation &state,
                                             SemanticIndex node,
                                             ConstantValue &v)
{
    SemanticIndex bound =
        semantics[node].as<SemanticNode::Kind::BindReference>().operand();
    /* [dcl.init.ref]/5: binding a reference to an element of an opaque array
       keeps the array pointer so address-of and pointer subtraction see the
       same array */
    size_t objects_before = state.objects.size();
    bool subscript =
        semantics[bound].kind == SemanticNode::Kind::Subscript &&
        !is_vector_kind(
            type_table[semantics[semantics[bound]
                                     .as<SemanticNode::Kind::Subscript>()
                                     .base()]
                           .type.unqualified()]
                .kind);
    ConstantValue element;
    if (subscript) {
        /* (once: the operands may have side effects) */
        Constness sc = evaluate_subscript_pointer(state, bound, element);
        if (sc != Constness::Constant)
            return sc;
        if (element.kind == ConstantValue::Kind::Pointer && element.count &&
            !(element.extent && element.offset >= element.extent) &&
            element.base >= opaque_array_base &&
            element.base < unknown_bound_base) {
            v = element;
            return Constness::Constant;
        }
    }
    /* [dcl.init.ref]/5.4.2: a prvalue of class type is materialized as a
       temporary the reference is bound to ([class.temporary]/2): outside
       a function's invocation (a call's arguments and returns have their
       own lifetimes, not modelled) */
    uint32_t object = 0;
    Constness c = Constness::Constant;
    if (subscript) {
        if (!opaque_element_place(state, bound, element, object))
            c = pointed_place(state, element, object);
    } else if (semantics[bound].category == ValueCategory::Prvalue &&
               !evaluated_class(semantics[bound].type) &&
               type_table[semantics[bound].type.unqualified()].kind !=
                   Type::Kind::Array) {
        /* a scalar prvalue: the temporary holds its value */
        Type::Kind bk = type_table[semantics[bound].type.unqualified()].kind;
        /* (a pointer to member too: llvm::invoke(&C::m, ...)'s FnT &&) */
        if (bk != Type::Kind::Pointer && bk != Type::Kind::PointerToMember &&
            !is_vector_kind(bk) &&
            fundamental_of(semantics[bound].type) !=
                FundamentalType::StdNullptrT &&
            evaluated_type(semantics[bound].type) == FundamentalType::None)
            return CONST_UNKNOWN;
        ConstantValue u;
        c = evaluate_node(state, bound, u);
        if (c != Constness::Constant)
            return c;
        ConstantEvaluation::Object o;
        o.frame = state.frame;
        o.value = u;
        object = state.objects.size();
        append_object(state, o);
        pin_objects(state);
    } else {
        c = evaluate_object(state, bound, object);
    }
    if (c != Constness::Constant)
        return c;
    /* [class.temporary]/2: the object the binding materialized; its type
       is the reference's, cv-qualified as it is ([dcl.init.ref]/5) */
    mark_temporaries(state, objects_before, object, semantics[node].type);
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
    v.count = 1;
    v.first = object;
    if (!(object & element_place))
        v.stamp = state.objects[object].serial;
    return Constness::Constant;
}

/* the object of the evaluation a place is in (an element place: the
   object whose value holds it, through the class values holding it) and
   its byte offset there; false where that is not known (an element of an
   array of scalars, a virtual base, a value held in two places) */
bool SemanticAnalysis::place_in_object(const ConstantEvaluation &state,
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
        uint32_t parent = 0;
        ConstantValue held;
        if (!place_container(state, place, parent, held))
            return false;
        if (held.kind == ConstantValue::Kind::Array) {
            /* an element of an array of class objects is at the element's
               index times the class's size (an array of scalars: the width
               of the element is not known here) */
            const ConstantValue &first_element = state.elements[held.first];
            if (first_element.kind != ConstantValue::Kind::ClassObject)
                return false;
            offset += static_cast<uint64_t>(element - held.first) *
                      entity_table[first_element.designator].details().size;
            place = parent;
            continue;
        }
        if (held.kind == ConstantValue::Kind::ClassObject) {
            const Entity &k = entity_table[held.designator];
            const Entity &m =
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

bool SemanticAnalysis::place_container(const ConstantEvaluation &state,
                                       uint32_t place, uint32_t &parent,
                                       ConstantValue &held) const
{
    uint32_t element = place & ~element_place;
    uint32_t containers = 0;
    auto consider = [&](const ConstantValue &v, uint32_t at) {
        if ((v.kind == ConstantValue::Kind::ClassObject ||
             v.kind == ConstantValue::Kind::UnionObject ||
             v.kind == ConstantValue::Kind::Array) &&
            v.first <= element && element - v.first < v.count) {
            if (containers > 0 && held.kind == v.kind &&
                held.first == v.first && held.count == v.count)
                return;
            containers++;
            parent = at;
            held = v;
        }
    };
    for (uint32_t i = 0; i < state.objects.size(); i++)
        consider(state.objects[i].value, i);
    for (uint32_t i = 0; i < state.elements.size(); i++)
        consider(state.elements[i], element_place | i);
    return containers == 1;
}

bool SemanticAnalysis::base_link_parent(const ConstantEvaluation &state,
                                        uint32_t place, uint32_t &parent) const
{
    if (!(place & element_place))
        return false;
    ConstantValue held;
    if (!place_container(state, place, parent, held) ||
        held.kind != ConstantValue::Kind::ClassObject)
        return false;
    const Entity &k = entity_table[held.designator];
    return entity_table[class_members[k.first_member +
                                      ((place & ~element_place) - held.first)]]
        .base_subobject;
}

/* [ext:gnu_attributes] a pointer to a weak function or variable, whose
   address is null when no definition is linked */
bool SemanticAnalysis::weak_address(const ConstantEvaluation &state,
                                    const ConstantValue &pointer) const
{
    if (pointer.kind != ConstantValue::Kind::Pointer || !pointer.count ||
        (pointer.first & element_place) ||
        pointer.first >= state.objects.size())
        return false;
    Optional<sema::Declared> named = state.objects[pointer.first].entity;
    if (!named)
        return false;
    const Entity &x = entity_table[named];
    return x.gnu_flags.has(GnuFlag::Weak) ||
           (x.gnu_flags.has(GnuFlag::WeakImport) && !x.defined);
}

/* whether the declaration at node was analysed and is well-formed (one
   whose analysis has not ended, or not found: false) */
bool SemanticAnalysis::declaration_well_formed(SyntaxRef node) const
{
    for (size_t i = declarations.size(); node && i-- > 0;)
        if (declarations[i].node == node)
            return declarations[i].result == AnalysisResult::WellFormed;
    return false;
}

/* [ext:clang_builtin_functions] the variable the pointer p points into,
   as clang's alignment and object size builtins see it: the byte offset
   in it and the size of the elements p steps over (the variable's own
   size for a pointer to it).  0 for any other object (a temporary, a
   literal, an array that is a member) */
Optional<sema::Variable>
SemanticAnalysis::pointed_variable(const ConstantEvaluation &state,
                                   const ConstantValue &p, uint64_t &offset,
                                   uint64_t &step) const
{
    if (p.kind != ConstantValue::Kind::Pointer || !p.count || p.literal)
        return {};
    uint32_t root = p.first;
    bool element = p.extent && p.base != single_object_base;
    if (element && p.base >= opaque_array_base && p.base < unknown_bound_base) {
        root = p.base - opaque_array_base;
    } else if (element) {
        root = UINT32_MAX;
        for (uint32_t i = 0; i < state.objects.size(); i++) {
            const ConstantValue &a = state.objects[i].value;
            if (a.kind == ConstantValue::Kind::Array && a.first == p.base)
                root = i;
        }
    }
    if (root >= state.objects.size())
        return {};
    Optional<sema::Declared> e = state.objects[root].entity;
    if (!e || entity_table[e].kind != Entity::Kind::Variable)
        return {};
    QualifiedType stepped = entity_table[e].type;
    if (element) {
        if (type_table[stepped.unqualified()].kind != Type::Kind::Array)
            return {};
        stepped = type_table[stepped.unqualified()].operand;
    }
    step = size_of_type(stepped);
    offset = p.offset * step;
    if (!step)
        return {};
    return variable_of(e.value());
}

/* a pointer operand, the conversions that keep its address taken off */
SemanticIndex SemanticAnalysis::without_address_casts(SemanticIndex node) const
{
    auto peeled = [this](SemanticIndex n) {
        while (semantics[n].kind == SemanticNode::Kind::Conversion) {
            ConversionKind k = semantics[n].conversion();
            if (k != ConversionKind::PointerCast &&
                k != ConversionKind::Pointer &&
                k != ConversionKind::PointerToIntegral &&
                k != ConversionKind::IntegralToPointer &&
                k != ConversionKind::QualificationCast)
                break;
            n = semantics[n].as<SemanticNode::Kind::Conversion>().operand();
        }
        return n;
    };
    node = peeled(node);
    /* &(U &)*p, a reference cast of an indirection: p */
    if (semantics[node].kind == SemanticNode::Kind::Address) {
        SemanticIndex object =
            peeled(semantics[node].as<SemanticNode::Kind::Address>().operand());
        if (semantics[object].kind == SemanticNode::Kind::Indirection)
            return peeled(semantics[object]
                              .as<SemanticNode::Kind::Indirection>()
                              .operand());
    }
    return node;
}

/*
 * [expr.add]/4, /5, [expr.rel]/4 and [expr.eq]/3 on pointers into one
 * array (or null): P + J, J + P, P - J, P - Q and the comparisons.  Pointers
 * to different objects compare unequal only where neither can be one past
 * the end of the other's array, and the relational operators of unrelated
 * pointers are unspecified: unknown.
 */
Constness SemanticAnalysis::evaluate_pointer_binary(ConstantEvaluation &state,
                                                    SemanticIndex node,
                                                    ConstantValue &v)
{
    const SemanticNode x = semantics[node];
    auto op = x.operator_token();
    bool left_pointer =
        type_table[semantics[x.as<SemanticNode::Kind::Binary>().left()]
                       .type.unqualified()]
            .kind == Type::Kind::Pointer;
    bool right_pointer =
        type_table[semantics[x.as<SemanticNode::Kind::Binary>().right()]
                       .type.unqualified()]
            .kind == Type::Kind::Pointer;
    SemanticIndex left = x.as<SemanticNode::Kind::Binary>().left();
    SemanticIndex right = x.as<SemanticNode::Kind::Binary>().right();
    /* [ext:clang_vla] folded: whether two addresses are equal is not
       changed by the casts around them, so an operand whose casts do not
       fold is compared without them */
    bool folded_equality = state.folding &&
                           (op == PreprocessingOpOrPunc::EqualEqual ||
                            op == PreprocessingOpOrPunc::ExclamationEqual) &&
                           left_pointer && right_pointer;
    ConstantValue p, q;
    bool outer_member_call = state.member_call_object;
    state.member_call_object = false;
    Constness c = evaluate_node(state, left, p);
    if (folded_equality && c != Constness::Constant)
        c = evaluate_node(state, without_address_casts(left), p);
    if (c != Constness::Constant) {
        state.member_call_object = outer_member_call;
        return c;
    }
    c = evaluate_node(state, right, q);
    if (folded_equality && c != Constness::Constant)
        c = evaluate_node(state, without_address_casts(right), q);
    state.member_call_object = outer_member_call;
    if (c != Constness::Constant)
        return c;
    FundamentalType result = evaluated_type(x.type);
    /* (integers converted to pointers) */
    if (folded_equality && p.kind == ConstantValue::Kind::Integer &&
        q.kind == ConstantValue::Kind::Integer) {
        v = value_of(result, (p.integer == q.integer) ==
                                 (op == PreprocessingOpOrPunc::EqualEqual));
        return Constness::Constant;
    }
    if (op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus) {
        if (left_pointer && right_pointer) {
            if (op != PreprocessingOpOrPunc::Minus ||
                p.kind != ConstantValue::Kind::Pointer ||
                q.kind != ConstantValue::Kind::Pointer ||
                result == FundamentalType::None)
                return CONST_UNKNOWN;
            if (!p.count && !q.count) {
                v = value_of(result, 0);
                return Constness::Constant;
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
                return CONST_NOT_CONSTANT_RULE;
            }
            /* [expr.add]/5.1: one null and one non-null pointer */
            if ((p.count != 0) != (q.count != 0) && !state.potential)
                return CONST_NOT_CONSTANT_RULE;
            /* [expr.add]/5.2: pointers to the same non-array object (or one
               past its end, single_object_base) */
            if (p.count && q.count &&
                (!p.extent || p.base == single_object_base) &&
                (!q.extent || q.base == single_object_base) &&
                p.first == q.first) {
                common::Int128 po = 0, qo = 0;
                if (p.extent)
                    po = static_cast<common::Int128>(p.offset);
                if (q.extent)
                    qo = static_cast<common::Int128>(q.offset);
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Integer;
                v.integer = static_cast<common::UInt128>(po - qo);
                return Constness::Constant;
            }
            /* [expr.add]/5.3: pointers to different complete objects */
            if (p.count && q.count && !state.potential &&
                complete_object_of(state, p) && complete_object_of(state, q) &&
                complete_object_of(state, p) != complete_object_of(state, q))
                return CONST_NOT_CONSTANT_RULE;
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
            common::Int128 d = static_cast<common::Int128>(p.offset) -
                               static_cast<common::Int128>(q.offset);
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Integer;
            v.integer = static_cast<common::UInt128>(d);
            return Constness::Constant;
        }
        const ConstantValue *pointer_operand = &q, *integer_operand = &p;
        if (left_pointer) {
            pointer_operand = &p;
            integer_operand = &q;
        }
        const ConstantValue &pointer = *pointer_operand;
        const ConstantValue &integer = *integer_operand;
        if (integer.kind != ConstantValue::Kind::Integer ||
            (!left_pointer && op == PreprocessingOpOrPunc::Minus))
            return CONST_UNKNOWN;
        SemanticIndex integer_node = x.as<SemanticNode::Kind::Binary>().left();
        if (left_pointer)
            integer_node = x.as<SemanticNode::Kind::Binary>().right();
        common::Int128 n = 0;
        if (!pointer_offset_count(semantics[integer_node].type, integer, n))
            return CONST_NOT_CONSTANT;
        if (op == PreprocessingOpOrPunc::Minus)
            n = -n;
        return offset_pointer(pointer, n, v);
    }
    bool equality = op == PreprocessingOpOrPunc::EqualEqual ||
                    op == PreprocessingOpOrPunc::ExclamationEqual;
    bool relational = op == PreprocessingOpOrPunc::Less ||
                      op == PreprocessingOpOrPunc::Greater ||
                      op == PreprocessingOpOrPunc::LessEqual ||
                      op == PreprocessingOpOrPunc::GreaterEqual ||
                      op == PreprocessingOpOrPunc::Spaceship;
    if ((!equality && !relational) || !left_pointer || !right_pointer ||
        p.kind != ConstantValue::Kind::Pointer ||
        q.kind != ConstantValue::Kind::Pointer ||
        (op != PreprocessingOpOrPunc::Spaceship &&
         result == FundamentalType::None))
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
            const ConstantValue *object = &p;
            if (p.literal)
                object = &q;
            if (object->extent && object->offset >= object->extent)
                return CONST_UNKNOWN;
            v = value_of(result, op == PreprocessingOpOrPunc::ExclamationEqual);
            return Constness::Constant;
        }
        /* [lex.string]/9: two literals whose characters differ somewhere
           in what both still have cannot overlap, so their addresses
           differ ([expr.eq]/3.1: the others are unspecified) */
        if (equality && p.literal && q.literal && p.extent && q.extent &&
            p.offset <= p.extent && q.offset <= q.extent &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
            /* (equal addresses lay the second literal over the first at
               the difference of the offsets: the bytes both have there
               must be equal) */
            const ConstantValue *a = &p, *b = &q;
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
                    v = value_of(result,
                                 op == PreprocessingOpOrPunc::ExclamationEqual);
                    return Constness::Constant;
                }
            }
            /* (equal bytes where both have them: the literals may
               overlap, clang: "comparison of addresses of potentially
               overlapping literals has unspecified value") */
            return CONST_NOT_CONSTANT_NOTE(rule_note::overlapping_literals);
        }
        return CONST_NOT_CONSTANT_RULE;
    }
    /* a designated member of a static object (designate_static_part) has
       no address of its own here: its place among the object's others (an
       element of an opaque array of it: the array's, unless one past it,
       which may be the next object's address) */
    auto part_place = [](const ConstantValue &pointer) {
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
        Constness placed = static_part_order(state, pa, qa, relational, order);
        if (placed != Constness::Constant)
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
                bool truth = op == PreprocessingOpOrPunc::LessEqual ||
                             op == PreprocessingOpOrPunc::GreaterEqual;
                v = value_of(result, truth);
                return Constness::Constant;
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
        if (p.stamp != q.stamp) {
            if (!equality)
                return CONST_UNKNOWN;
            order = 1;
        } else {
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
        }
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
    } else if (relational && !state.potential &&
               ((!p.extent && !q.extent && !(p.first & element_place) &&
                 !(q.first & element_place) && p.first != q.first) ||
                (complete_object_of(state, p) && complete_object_of(state, q) &&
                 complete_object_of(state, p) !=
                     complete_object_of(state, q)))) {
        /* [expr.rel]/4: pointers to different complete objects that are
           not members of one array or class: the result is unspecified,
           which [expr.const]/5.24 (n4861) makes not a constant */
        return CONST_NOT_CONSTANT_NOTE(rule_note::compare_unrelated_pointers);
    } else if (relational && !state.potential &&
               (!p.extent || (p.base == single_object_base && p.offset == 0)) &&
               (!q.extent || (q.base == single_object_base && q.offset == 0)) &&
               ((p.first & element_place) || (q.first & element_place))) {
        /* [expr.rel]/4.3: relational comparison of subobjects of the same
           complete object (or different complete objects) */
        struct Step {
            uint32_t container;
            uint32_t index;
            ConstantValue held;
        };
        auto trace = [&](uint32_t place, OwnedArray<Step> &path,
                         uint32_t &root) -> bool {
            for (uint32_t steps = 0; steps < 64; steps++) {
                if (!(place & element_place)) {
                    root = place;
                    return place < state.objects.size();
                }
                uint32_t element = place & ~element_place;
                uint32_t containers = 0, parent = 0;
                ConstantValue held;
                auto consider = [&](const ConstantValue &cv, uint32_t at) {
                    if ((cv.kind == ConstantValue::Kind::ClassObject ||
                         cv.kind == ConstantValue::Kind::UnionObject ||
                         cv.kind == ConstantValue::Kind::Array) &&
                        cv.first <= element && element - cv.first < cv.count) {
                        if (containers > 0 && held.kind == cv.kind &&
                            held.first == cv.first && held.count == cv.count)
                            return;
                        containers++;
                        parent = at;
                        held = cv;
                    }
                };
                for (uint32_t i = 0; i < state.objects.size(); i++)
                    consider(state.objects[i].value, i);
                for (uint32_t i = 0; i < state.elements.size(); i++)
                    consider(state.elements[i], element_place | i);
                if (containers != 1)
                    return false;
                path.append(Step{.container = parent,
                                 .index = element - held.first,
                                 .held = held});
                place = parent;
            }
            return false;
        };
        OwnedArray<Step> path_a, path_b;
        uint32_t ra = 0, rb = 0;
        if (!trace(p.first, path_a, ra) || !trace(q.first, path_b, rb))
            return CONST_UNKNOWN;
        if (ra != rb)
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::compare_unrelated_pointers);
        size_t ia = path_a.size(), ib = path_b.size();
        while (ia > 0 && ib > 0 &&
               path_a[ia - 1].container == path_b[ib - 1].container &&
               path_a[ia - 1].index == path_b[ib - 1].index) {
            ia--;
            ib--;
        }
        if (ia == 0 || ib == 0)
            return CONST_UNKNOWN;
        const Step &sa = path_a[ia - 1];
        const Step &sb = path_b[ib - 1];
        if (sa.held.kind == ConstantValue::Kind::Array) {
            if (sa.index < sb.index)
                order = -1;
            else
                order = 1;
        } else if (sa.held.kind == ConstantValue::Kind::ClassObject) {
            const Entity &k = entity_table[sa.held.designator];
            const Entity &ma =
                entity_table[class_members[k.first_member + sa.index]];
            const Entity &mb =
                entity_table[class_members[k.first_member + sb.index]];
            if (ma.base_subobject || mb.base_subobject ||
                ma.access != mb.access)
                return CONST_NOT_CONSTANT_NOTE(
                    rule_note::compare_unrelated_pointers);
            if (sa.index < sb.index)
                order = -1;
            else
                order = 1;
        } else {
            return CONST_UNKNOWN;
        }
    } else if (equality && (!p.extent || p.offset < p.extent) &&
               (!q.extent || q.offset < q.extent) &&
               complete_object_of(state, p) && complete_object_of(state, q) &&
               complete_object_of(state, p) != complete_object_of(state, q)) {
        /* [expr.eq]/3.3: pointers to distinct complete objects (neither
           past the end, and not string literals) compare unequal */
        order = 1;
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
    if (op == PreprocessingOpOrPunc::Spaceship) {
        if (type_table[x.type.unqualified()].kind != Type::Kind::ClassType)
            return CONST_UNKNOWN;
        const sema::Class category = class_of(x.type);
        const OrderingCategory &known = ordering_values(category);
        if (!known.known)
            return CONST_UNKNOWN;
        int64_t chosen = known.values[1];
        if (order < 0)
            chosen = known.values[0];
        else if (order > 0)
            chosen = known.values[2];
        const Entity &k = entity_table[category];
        FundamentalType member =
            evaluated_type(entity_table[class_members[k.first_member]].type);
        v = ConstantValue();
        v.kind = ConstantValue::Kind::ClassObject;
        v.designator = category;
        v.first = state.elements.size();
        v.count = 1;
        state.elements.append(value_of(member, static_cast<uint64_t>(chosen)));
        state.element_read_only.append(0);
        return Constness::Constant;
    }
    bool truth = false;
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        truth = order == 0;
        break;
    case PreprocessingOpOrPunc::ExclamationEqual:
        truth = order != 0;
        break;
    case PreprocessingOpOrPunc::Less:
        truth = order < 0;
        break;
    case PreprocessingOpOrPunc::Greater:
        truth = order > 0;
        break;
    case PreprocessingOpOrPunc::LessEqual:
        truth = order <= 0;
        break;
    default:
        truth = order >= 0;
        break;
    }
    v = value_of(result, truth);
    return Constness::Constant;
}

bool SemanticAnalysis::not_constant_by_variable_read() const
{
    return evaluation_trace.rule_note !=
               rule_note::call_non_constexpr_function &&
           evaluation_trace.rule_note != rule_note::reinterpret_cast_;
}

Constness SemanticAnalysis::static_part_order(const ConstantEvaluation &state,
                                              uint32_t a, uint32_t b,
                                              bool relational, int &order)
{
    /* each place's chain of objects up to the whole it is part of */
    std::array<OwnedArray<uint32_t>, 2> chains;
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
    if (chains[0][i - 1] != chains[1][j - 1]) {
        const auto &ra = state.objects[chains[0][i - 1]];
        const auto &rb = state.objects[chains[1][j - 1]];
        if (!relational && ra.entity && rb.entity && ra.entity != rb.entity &&
            !ra.unknown_referent && !rb.unknown_referent &&
            !entity_table[ra.entity].gnu_flags.has(GnuFlag::Weak) &&
            !entity_table[rb.entity].gnu_flags.has(GnuFlag::Weak)) {
            order = 1;
            return Constness::Constant;
        }
        return CONST_UNKNOWN;
    }
    while (i > 1 && j > 1 && chains[0][i - 2] == chains[1][j - 2]) {
        i--;
        j--;
    }
    /* [expr.eq]/3.3: two pointers to subobjects of one object compare
       equal when they represent the same address: [impl.clang] the
       offsets of the subobjects in the object they share, as its layout
       has them (an array element's: not known; a virtual base's: its
       offset in the complete object when that dynamic type is known) */
    if (!relational) {
        uint32_t root = chains[0][chains[0].size() - 1];
        bool has_vbase = false;
        for (size_t c = 0; c < 2 && !has_vbase; c++)
            for (size_t k = 0; k + 1 < chains[c].size(); k++) {
                uint32_t key = state.objects[chains[c][k]].part_key;
                Optional<sema::Declared> part = part_entity(key);
                if (part && entity_table[part.value()].virtual_base) {
                    has_vbase = true;
                    break;
                }
            }
        Optional<sema::Class> root_class;
        if (has_vbase) {
            if (state.objects[root].unknown_referent ||
                !state.objects[root].entity)
                return CONST_UNKNOWN;
            TypeIndex rt = entity_table[state.objects[root].entity.value()]
                               .type.unqualified();
            if (type_table[rt].kind != Type::Kind::ClassType ||
                !type_table[rt].entity)
                return CONST_UNKNOWN;
            root_class = as_class(type_table[rt].entity);
        }
        std::array<uint64_t, 2> offsets = {};
        std::array<size_t, 2> depths = {i, j};
        if (has_vbase) {
            depths[0] = chains[0].size();
            depths[1] = chains[1].size();
        }
        for (size_t c = 0; c < 2; c++)
            for (size_t k = 0; k + 1 < depths[c]; k++) {
                uint32_t key = state.objects[chains[c][k]].part_key;
                Optional<sema::Declared> part = part_entity(key);
                if (!part)
                    return CONST_UNKNOWN;
                const Entity &m = entity_table[part.value()];
                if (m.bit_field)
                    return CONST_UNKNOWN;
                if (m.virtual_base) {
                    bool found = false;
                    TypeIndex vt = m.type.unqualified();
                    const auto walked_class = root_class.value();
                    for (sema::Base vbi : walked_class.virtual_bases()) {
                        const Entity &vb = entity_table[vbi];
                        if (vb.type.unqualified() == vt) {
                            offsets[c] += vb.details().offset;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                        return CONST_UNKNOWN;
                    break;
                }
                offsets[c] += m.details().offset;
            }
        order = 0;
        if (offsets[0] != offsets[1])
            order = 1;
        return Constness::Constant;
    }
    /* (one a part of the other: the same address or not, as the layout
       says) */
    if (i == 1 || j == 1)
        return CONST_UNKNOWN;
    uint32_t ka = state.objects[chains[0][i - 2]].part_key;
    uint32_t kb = state.objects[chains[1][j - 2]].part_key;
    /* elements of one array: in the order of their subscripts */
    if (ka >= opaque_element_key && kb >= opaque_element_key) {
        order = 1;
        if (ka < kb)
            order = -1;
        return Constness::Constant;
    }
    if (ka >= opaque_element_key || kb >= opaque_element_key)
        return CONST_UNKNOWN;
    Optional<sema::Declared> part_a = part_entity(ka);
    Optional<sema::Declared> part_b = part_entity(kb);
    if (!part_a || !part_b) {
        if (relational && !state.potential)
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::compare_unrelated_pointers);
        return CONST_UNKNOWN;
    }
    const sema::Declared da = part_a.value();
    const sema::Declared db = part_b.value();
    const Entity &ma = entity_table[da];
    const Entity &mb = entity_table[db];
    /* [expr.rel]/4.2: "If two pointers point to different non-static data
       members of the same object, or to subobjects of such members,
       recursively, the pointer to the later declared member is required to
       compare greater provided neither member is a subobject of zero
       size"; members of a union are at one address */
    if (!ma.base_subobject && !mb.base_subobject && ma.nonstatic_member &&
        mb.nonstatic_member && ma.enclosing == mb.enclosing && !ma.bit_field &&
        !mb.bit_field && is_class_entity(ma.enclosing) &&
        !entity_table[ma.enclosing].union_) {
        const sema::Class held_class = ma.enclosing.to_class();
        for (sema::Field m : held_class.members()) {
            if (m == da) {
                order = -1;
                return Constness::Constant;
            }
            if (m == db) {
                order = 1;
                return Constness::Constant;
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
ConstantValue
SemanticAnalysis::vector_value(ConstantEvaluation &state,
                               const OwnedArray<ConstantValue> &values)
{
    ConstantValue v;
    v.kind = ConstantValue::Kind::Array;
    v.first = state.elements.size();
    v.count = values.size();
    for (const ConstantValue &lane : values) {
        state.elements.append(lane);
        state.element_read_only.append(false);
    }
    return v;
}

/* [ext:clang_ext_vector_type] a scalar in every lane (splat_call_value
   asks for the one value alone) */
Constness SemanticAnalysis::evaluate_vector_splat(ConstantEvaluation &state,
                                                  const SemanticNode &x,
                                                  ConstantValue &v)
{
    Constness c = evaluate_node(
        state, x.as<SemanticNode::Kind::Conversion>().operand(), v);
    if (c != Constness::Constant)
        return c;
    if (!is_value(v))
        return CONST_UNKNOWN;
    if (state.splats) {
        v.splat = true;
        return c;
    }
    const struct Type &to = type_table[x.type.unqualified()];
    if (!is_vector_kind(to.kind) || to.bound > constant_full_expression_limit)
        return CONST_UNKNOWN;
    OwnedArray<ConstantValue> values;
    for (uint32_t i = 0; i < to.bound; i++)
        values.append(v);
    v = vector_value(state, values);
    return c;
}

/* [ext:gnu_vector_size] a vector's bits as another vector type: followed
   when the lanes are of one type */
Constness SemanticAnalysis::evaluate_vector_cast(ConstantEvaluation &state,
                                                 const SemanticNode &x,
                                                 ConstantValue &v)
{
    const struct Type &to = type_table[x.type.unqualified()];
    const struct Type &from =
        type_table[semantics[x.as<SemanticNode::Kind::Conversion>().operand()]
                       .type.unqualified()];
    if (!is_vector_kind(to.kind) || !is_vector_kind(from.kind) ||
        to.bound != from.bound ||
        evaluated_type(to.operand) != evaluated_type(from.operand))
        return CONST_UNKNOWN;
    return evaluate_node(state,
                         x.as<SemanticNode::Kind::Conversion>().operand(), v);
}

/* [ext:gnu_vector_size] - and ~ of an integer vector, lane by lane */
Constness SemanticAnalysis::evaluate_vector_unary(ConstantEvaluation &state,
                                                  const SemanticNode &x,
                                                  ConstantValue &v)
{
    auto op = x.operator_token();
    const struct Type &result = type_table[x.type.unqualified()];
    FundamentalType t = evaluated_type(result.operand);
    /* (a lane of bool is one bit, which ~ negates: not followed) */
    bool fp_neg =
        fundamental_type_is_floating(t) && op == PreprocessingOpOrPunc::Minus;
    if (!fp_neg && (!fundamental_type_is_integral(t) || wide_integer(t) ||
                    t == FundamentalType::Bool ||
                    (op != PreprocessingOpOrPunc::Minus &&
                     op != PreprocessingOpOrPunc::Tilde)))
        return CONST_UNKNOWN;
    ConstantValue operand;
    Constness c = evaluate_node(
        state, x.as<SemanticNode::Kind::Unary>().operand(), operand);
    if (c != Constness::Constant)
        return c;
    if (operand.kind != ConstantValue::Kind::Array ||
        operand.count != result.bound)
        return CONST_UNKNOWN;
    OwnedArray<ConstantValue> values;
    for (const auto &element :
         state.elements.run(operand.first, operand.count)) {
        ConstantValue lane = element;
        if (fp_neg) {
            if (lane.kind != ConstantValue::Kind::Floating)
                return CONST_UNKNOWN;
            lane.floating = -lane.floating;
            values.append(lane);
            continue;
        }
        if (lane.kind != ConstantValue::Kind::Integer)
            return CONST_UNKNOWN;
        common::UInt128 bits = ~lane.integer;
        if (op == PreprocessingOpOrPunc::Minus)
            bits++;
        values.append(value_of(t, static_cast<uint64_t>(bits)));
    }
    v = vector_value(state, values);
    return Constness::Constant;
}

/* [expr.ass] to a vector: = copies the lanes, op= is the operator lane
   by lane */
Constness SemanticAnalysis::evaluate_vector_assignment(
    ConstantEvaluation &state, const SemanticNode &x, QualifiedType assigned,
    uint32_t target, const ConstantValue &y)
{
    if (!(target & element_place) && state.objects[target].opaque)
        return CONST_UNKNOWN;
    const struct Type &to = type_table[assigned.unqualified()];
    auto count = static_cast<uint32_t>(to.bound);
    auto o = x.operator_token();
    ConstantValue result = y;
    if (o != PreprocessingOpOrPunc::Equal) {
        PreprocessingOpOrPunc binary = compound_assignment_operator(o);
        QualifiedType right =
            semantics[x.as<SemanticNode::Kind::Assignment>().right()].type;
        const struct Type &from = type_table[right.unqualified()];
        ConstantValue whole[2] = {place_value(state, target), y};
        bool vector[2] = {true, is_vector_kind(from.kind)};
        if (vector[1])
            right = from.operand;
        FundamentalType lane[2] = {evaluated_type(to.operand),
                                   evaluated_type(right)};
        if (binary == PreprocessingOpOrPunc::Count ||
            lane[0] == FundamentalType::None || lane[1] != lane[0] ||
            whole[0].kind != ConstantValue::Kind::Array ||
            whole[0].count != count ||
            (vector[1] &&
             (y.kind != ConstantValue::Kind::Array || y.count != count)))
            return CONST_UNKNOWN;
        Constness c = evaluate_vector_lanes(state, binary, whole, vector, lane,
                                            count, lane[0], result);
        if (c != Constness::Constant)
            return c;
    }
    if (result.kind != ConstantValue::Kind::Array || result.count != count ||
        place_value(state, target).kind != ConstantValue::Kind::Array)
        return CONST_UNKNOWN;
    assign_value(state, target, result);
    return Constness::Constant;
}

/* [ext:gnu_vector_size] a binary operator lane by lane, a scalar operand
   in every lane; a comparison's lane is -1 or 0 */
Constness SemanticAnalysis::evaluate_vector_binary(ConstantEvaluation &state,
                                                   const SemanticNode &x,
                                                   ConstantValue &v)
{
    const struct Type &result = type_table[x.type.unqualified()];
    bool logical = x.evaluation == Constness::NotConstant;
    if (!is_vector_kind(result.kind) ||
        (!logical && x.evaluation != Constness::Unknown) ||
        result.bound > constant_full_expression_limit)
        return CONST_UNKNOWN;
    auto count = static_cast<uint32_t>(result.bound);
    std::array<SemanticIndex, 2> operand = {
        x.as<SemanticNode::Kind::Binary>().left(),
        x.as<SemanticNode::Kind::Binary>().right()};
    ConstantValue whole[2];
    FundamentalType lane[2];
    bool vector[2];
    for (size_t k = 0; k < 2; k++) {
        QualifiedType t = semantics[operand[k]].type;
        const struct Type &record = type_table[t.unqualified()];
        vector[k] = is_vector_kind(record.kind);
        if (vector[k])
            t = record.operand;
        lane[k] = evaluated_type(t);
        if (lane[k] == FundamentalType::None)
            return CONST_UNKNOWN;
        Constness c = evaluate_node(state, operand[k], whole[k]);
        if (c != Constness::Constant)
            return c;
        if (vector[k] && (whole[k].kind != ConstantValue::Kind::Array ||
                          whole[k].count != count))
            return CONST_UNKNOWN;
    }
    Constness res =
        evaluate_vector_lanes(state, x.operator_token(), whole, vector, lane,
                              count, evaluated_type(result.operand), v);
    if (res == Constness::Constant && logical &&
        v.kind == ConstantValue::Kind::Array) {
        FundamentalType out = evaluated_type(result.operand);
        for (ConstantValue &elem : state.elements.run(v.first, v.count)) {
            elem = value_of(out, static_cast<uint64_t>(elem.integer != 0));
        }
    }
    return res;
}

/* [expr.pre] and [ext:gnu_vector_size]: the operator lane by lane on two
   operands, each a vector or a scalar */
Constness SemanticAnalysis::evaluate_vector_lanes(
    ConstantEvaluation &state, PreprocessingOpOrPunc op,
    const ConstantValue (&whole)[2], const bool (&vector)[2],
    const FundamentalType (&lane)[2], uint32_t count, FundamentalType out,
    ConstantValue &v)
{
    bool compare = op == PreprocessingOpOrPunc::Less ||
                   op == PreprocessingOpOrPunc::Greater ||
                   op == PreprocessingOpOrPunc::LessEqual ||
                   op == PreprocessingOpOrPunc::GreaterEqual ||
                   op == PreprocessingOpOrPunc::EqualEqual ||
                   op == PreprocessingOpOrPunc::ExclamationEqual;
    if (out == FundamentalType::None)
        return CONST_UNKNOWN;
    /* (the operation in the lanes' own type: no promotion, so a result
       that needs one is left to the checks of the lane's type) */
    FundamentalType computed = out;
    if (compare)
        computed = FundamentalType::Bool;
    OwnedArray<ConstantValue> values;
    for (uint32_t i = 0; i < count; i++) {
        ConstantValue p = whole[0], q = whole[1], r;
        if (vector[0])
            p = state.elements[whole[0].first + i];
        if (vector[1])
            q = state.elements[whole[1].first + i];
        Constness c = evaluate_binary(static_cast<uint8_t>(op), lane[0],
                                      lane[1], computed, p, q, r);
        /* (a lane wraps where the scalar operation would not be
           constant: not followed) */
        if (c != Constness::Constant)
            return CONST_UNKNOWN;
        if (compare) {
            common::UInt128 all = 0;
            if (r.integer)
                all = ~static_cast<common::UInt128>(0);
            r = value_of(out, static_cast<uint64_t>(all));
        }
        values.append(r);
    }
    v = vector_value(state, values);
    return Constness::Constant;
}

Constness SemanticAnalysis::evaluate_node(ConstantEvaluation &state,
                                          SemanticIndex node, ConstantValue &v)
{
    /* a copy: evaluating can analyse more code, which appends to the tree */
    SemanticNode x = semantics[node];
    if (node == state.unfolded)
        x.evaluation = Constness::Unknown;
    /* the pragmas in effect are those where the operation is written */
    ScopedValue<TokenIndex> operation_at(floating_at, x.at);
    Constness c{};
    if (x.kind == SemanticNode::Kind::BindReference)
        return evaluate_binding(state, node, v);
    if (x.evaluation == Constness::Constant &&
        x.category == ValueCategory::Prvalue) {
        /* [basic.fundamental]: an integer or a double analysis folded;
           an object of class type (`E{}`) is made by the cases below */
        FundamentalType f = evaluated_type(x.type);
        /* ([ext:gnu_float128] binary128, its value a double's here, as
           bit_cast_store has it) */
        if (f == FundamentalType::None &&
            fundamental_of(x.type) == FundamentalType::Float128 &&
            x.kind == SemanticNode::Kind::Constant)
            f = FundamentalType::Double;
        if (f != FundamentalType::None) {
            v = value_of(f, x.value);
            return Constness::Constant;
        }
        /* [basic.fundamental]/15: "A value of type std::nullptr_t is a
           null pointer constant": nullptr, or a nullptr_t parameter's
           argument, is the null pointer value */
        if (fundamental_of(x.type) == FundamentalType::StdNullptrT) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            return Constness::Constant;
        }
        /* (a null pointer or void conversion is made by the conversion below;
           an array a mem-initializer's `a{}` or `a()` initializes, by the
           initialization's cases) */
        Type::Kind k = type_table[x.type.unqualified()].kind;
        if (k != Type::Kind::ClassType && k != Type::Kind::Pointer &&
            k != Type::Kind::Complex && k != Type::Kind::Array &&
            k != Type::Kind::PointerToMember && !is_vector_kind(k) &&
            fundamental_of(x.type) != FundamentalType::Void) {
            /* [basic.fundamental]/10: nullptr, the null pointer value */
            if (fundamental_of(x.type) == FundamentalType::StdNullptrT) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                return Constness::Constant;
            }
            return CONST_UNKNOWN;
        }
    }
    if (x.category != ValueCategory::Prvalue &&
        x.kind != SemanticNode::Kind::Increment) {
        /* a glvalue whose value is discarded: its evaluation */
        uint32_t object = 0;
        c = evaluate_object(state, node, object);
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Lvalue;
        return c;
    }
    /* [ext:gnu_vector_size] a lane read as a value */
    if (x.kind == SemanticNode::Kind::Subscript &&
        is_vector_kind(
            type_table[semantics[x.as<SemanticNode::Kind::Subscript>().base()]
                           .type.unqualified()]
                .kind)) {
        uint32_t object = 0;
        c = evaluate_object(state, node, object);
        if (c == Constness::Constant)
            v = place_value(state, object);
        return c;
    }
    switch (x.kind) {
    case SemanticNode::Kind::Call:
        return evaluate_call(state, node, v);
    /* [expr.unary.op]/3.1: &C::m designates the member m */
    case SemanticNode::Kind::MemberPointer: {
        auto member_pointer_node = x.as<SemanticNode::Kind::MemberPointer>();
        v = ConstantValue();
        v.kind = ConstantValue::Kind::MemberPointer;
        v.designator = declared_or_none(member_pointer_node.member());
        return Constness::Constant;
    }
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = x.as<SemanticNode::Kind::Conversion>();
        auto k = x.conversion();
        /* [ext:clang_ext_vector_type] the scalar in every lane */
        if (k == ConversionKind::VectorSplat && state.splats) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c == Constness::Constant && !is_value(v))
                return CONST_UNKNOWN;
            v.splat = true;
            return c;
        }
        if (k == ConversionKind::VectorSplat)
            return evaluate_vector_splat(state, x, v);
        if (k == ConversionKind::VectorCast)
            return evaluate_vector_cast(state, x, v);
        /* (the pointer of a std::initializer_list's backing array: its
           conversion is marked as a read, which an array has none) */
        if (k == ConversionKind::LvalueToRvalue &&
            semantics[conversion_node.operand()].kind ==
                SemanticNode::Kind::CompoundLiteral) {
            if (!is_vector_kind(type_table[x.type.unqualified()].kind))
                return evaluate_array_pointer(state, conversion_node.operand(),
                                              v);
            uint32_t object = 0;
            c = evaluate_object(state, conversion_node.operand(), object);
            if (c == Constness::Constant)
                v = place_value(state, object);
            return c;
        }
        if (k == ConversionKind::LvalueToRvalue &&
            is_vector_kind(type_table[x.type.unqualified()].kind) &&
            !semantics[conversion_node.operand()].type.cv().has(cv_volatile)) {
            uint32_t object = 0;
            c = evaluate_object(state, conversion_node.operand(), object);
            if (c != Constness::Constant)
                return c;
            if (!(object & element_place) && state.objects[object].opaque)
                return CONST_UNKNOWN;
            const ConstantValue held = place_value(state, object);
            if (held.kind != ConstantValue::Kind::Array)
                return CONST_UNKNOWN;
            /* the value's own lanes: the object may be assigned after */
            v = copy_value(state, held, false);
            return Constness::Constant;
        }
        if (k == ConversionKind::LvalueToRvalue)
            return evaluate_read(state, conversion_node.operand(), v);
        if (k == ConversionKind::ToVoid) {
            c = evaluate_discarded(state, conversion_node.operand());
            v = ConstantValue();
            return c;
        }
        if (k == ConversionKind::ArrayToPointer) {
            /* [impl.clang] the array of a variable length array type, or
               a member without a known bound (a flexible array member),
               has no elements the evaluator knows: "array-to-pointer decay
               of array member without known bound is not supported",
               "indexing of array without known bound" */
            const struct Type &array =
                type_table[semantics[conversion_node.operand()]
                               .type.unqualified()];
            if (array.kind == Type::Kind::Array &&
                (array.variable_bound ||
                 (!array.bound_known &&
                  semantics[conversion_node.operand()].kind ==
                      SemanticNode::Kind::Member)))
                return CONST_NOT_CONSTANT_RULE;
            return evaluate_array_pointer(state, conversion_node.operand(), v);
        }
        /* [conv.mem]/1: the null member pointer value; [conv.qual]: the
           same member.  A conversion between a base's and a derived
           class's ([conv.mem]/2) is not followed */
        if (k == ConversionKind::NullMemberPointer) {
            /* (a prvalue of type std::nullptr_t is evaluated, as below) */
            if (fundamental_of(semantics[conversion_node.operand()].type) ==
                FundamentalType::StdNullptrT) {
                c = evaluate_node(state, conversion_node.operand(), v);
                if (c != Constness::Constant)
                    return c;
            }
            v = ConstantValue();
            v.kind = ConstantValue::Kind::MemberPointer;
            return Constness::Constant;
        }
        /* [conv.mem]/2, [expr.static.cast]/12: a pointer to a member of a
           base as one of the derived class (or back) points to the same
           member; a null one stays null (member_class_place finds the
           member's subobject when it is applied) */
        if (k == ConversionKind::MemberPointerToDerived ||
            k == ConversionKind::MemberPointerToBase) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::MemberPointer)
                return CONST_UNKNOWN;
            if (!v.designator)
                return Constness::Constant;
            return converted_member_class(
                class_or_none(type_table[x.type.unqualified()].entity),
                entity_table[v.designator].enclosing.to_class());
        }
        if (k == ConversionKind::MemberPointerQualification) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c == Constness::Constant &&
                v.kind != ConstantValue::Kind::MemberPointer)
                return CONST_UNKNOWN;
            return c;
        }
        /* [conv.bool]/1 of a pointer to member */
        if (k == ConversionKind::Boolean &&
            type_table[semantics[conversion_node.operand()].type.unqualified()]
                    .kind == Type::Kind::PointerToMember) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::MemberPointer ||
                fundamental_of(x.type) != FundamentalType::Bool)
                return CONST_UNKNOWN;
            v = value_of(FundamentalType::Bool, v.designator.has_value());
            return Constness::Constant;
        }
        /* [conv.func]/1: a function lvalue becomes a pointer to the
           function, the address of its object ([expr.unary.op]/3) */
        if (k == ConversionKind::FunctionToPointer) {
            uint32_t function = 0;
            c = evaluate_object(state, conversion_node.operand(), function);
            if (c != Constness::Constant)
                return c;
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            v.first = function;
            v.count = 1;
            if (!(function & element_place))
                v.stamp = state.objects[function].serial;
            return Constness::Constant;
        }
        /* [conv.ptr]/1: "A null pointer constant of integral type can be
           converted to a pointer type" */
        if (k == ConversionKind::NullPointer) {
            /* ([conv.ptr]/1: a null pointer constant is also "a prvalue of
               type std::nullptr_t", which need not be folded: a
               parameter's read, a call; its evaluation must be constant) */
            if (fundamental_of(semantics[conversion_node.operand()].type) ==
                FundamentalType::StdNullptrT) {
                c = evaluate_node(state, conversion_node.operand(), v);
                if (c != Constness::Constant)
                    return c;
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                return Constness::Constant;
            }
            /* (a null pointer constant has no side effects, and it is a
               constant: analysis folded it) */
            if (semantics[conversion_node.operand()].evaluation !=
                    Constness::Constant ||
                semantics[conversion_node.operand()].category !=
                    ValueCategory::Prvalue)
                return CONST_UNKNOWN;
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            return Constness::Constant;
        }
        /* [expr.const]/5.15 (before C++26): "a conversion from type
           cv void* to a pointer-to-object type" is not a constant
           expression, except the result of an allocation function called
           by std::allocator<T>::allocate.  In C++26 (P2738R1, CWG2819),
           a null pointer or a pointer to an object of type similar to T
           is also a constant expression. */
        if (k == ConversionKind::PointerCast) {
            const struct Type from =
                type_table[semantics[conversion_node.operand()]
                               .type.unqualified()];
            const struct Type to = type_table[x.type.unqualified()];
            if (from.kind == Type::Kind::Pointer &&
                to.kind == Type::Kind::Pointer &&
                fundamental_of(from.operand) == FundamentalType::Void &&
                type_table[to.operand.unqualified()].kind !=
                    Type::Kind::Function &&
                fundamental_of(to.operand) != FundamentalType::Void) {
                /* (the operand is evaluated first: an allocation function's
                   result, which the evaluator has no rules for, is the
                   exception) */
                c = evaluate_node(state, conversion_node.operand(), v);
                if (c != Constness::Constant)
                    return c;
                if (!tokens.files.behavior.has(
                        LanguageFeature::ConstantCastFromVoidPointer))
                    return cast_allocation(state, to.operand, v);
                if (v.kind != ConstantValue::Kind::Pointer)
                    return CONST_UNKNOWN;
                if (!v.count)
                    return Constness::Constant;
                if (allocation_owner(state, v) != ~0u)
                    return cast_allocation(state, to.operand, v);
                if (uint32_t owner = heap_array_owner(state, v); owner != ~0u) {
                    if (similar(state.objects[owner].allocated_type,
                                to.operand))
                        return Constness::Constant;
                    return CONST_NOT_CONSTANT_RULE;
                }
                if (!(v.first & element_place) &&
                    v.first < state.objects.size() &&
                    !state.objects[v.first].raw &&
                    (state.objects[v.first].entity ||
                     state.objects[v.first].allocated_type.unqualified())) {
                    QualifiedType obj_type;
                    if (state.objects[v.first].entity)
                        obj_type =
                            entity_table[state.objects[v.first].entity.value()]
                                .type;
                    else
                        obj_type = state.objects[v.first].allocated_type;
                    obj_type = referenced_type(obj_type);
                    if (similar(obj_type, to.operand))
                        return Constness::Constant;
                    return CONST_NOT_CONSTANT_RULE;
                }
                return CONST_UNKNOWN;
            }
        }
        /* [conv.qual]: the same address, the pointed-to type differing
           in cv-qualification only, at any level ([conv.qual]/1: similar
           types) */
        if (k == ConversionKind::Pointer ||
            k == ConversionKind::QualificationCast) {
            const struct Type from =
                type_table[semantics[conversion_node.operand()]
                               .type.unqualified()];
            const struct Type to = type_table[x.type.unqualified()];
            /* ([conv.ptr]/2: to cv void *, the same address, which nothing
               here reads through; [conv.fctptr]/1: dropping noexcept from a
               function pointer preserves the pointer value) */
            bool fn_ptr = type_table[from.operand.unqualified()].kind ==
                              Type::Kind::Function &&
                          type_table[to.operand.unqualified()].kind ==
                              Type::Kind::Function;
            if (from.kind != Type::Kind::Pointer ||
                to.kind != Type::Kind::Pointer ||
                (!fn_ptr && !similar(from.operand, to.operand) &&
                 fundamental_of(to.operand) != FundamentalType::Void))
                return CONST_UNKNOWN;
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c == Constness::Constant &&
                v.kind != ConstantValue::Kind::Pointer)
                return CONST_UNKNOWN;
            return c;
        }
        /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
           pointer, or pointer-to-member type can be converted to a prvalue
           of type bool": a pointer is false when null */
        if (k == ConversionKind::Boolean &&
            type_table[semantics[conversion_node.operand()].type.unqualified()]
                    .kind == Type::Kind::Pointer) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::Pointer ||
                fundamental_of(x.type) != FundamentalType::Bool)
                return CONST_UNKNOWN;
            bool truth = v.count != 0;
            if (weak_address(state, v))
                return CONST_NOT_CONSTANT;
            v = value_of(FundamentalType::Bool, truth);
            return Constness::Constant;
        }
        if (k == ConversionKind::BitCast) {
            /* [bit.cast]/2: a class's or array's, or a 128-bit integer's,
               object representation byte by byte */
            const QualifiedType sides[] = {
                x.type, semantics[conversion_node.operand()].type};
            bool bytewise = false;
            for (QualifiedType side : sides) {
                const struct Type &st = type_table[side.unqualified()];
                if (is_vector_kind(st.kind) &&
                    fundamental_of(st.operand) == FundamentalType::Bool &&
                    st.bound % 8 != 0 && !state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                if (st.kind == Type::Kind::ClassType ||
                    st.kind == Type::Kind::Array || is_vector_kind(st.kind) ||
                    wide_integer(evaluated_type(side)) ||
                    evaluated_type(side) == FundamentalType::LongDouble ||
                    fundamental_of(side) == FundamentalType::Float128)
                    bytewise = true;
            }
            if (bytewise) {
                uint64_t size = size_of_type(x.type);
                if (size != size_of_type(
                                semantics[conversion_node.operand()].type) ||
                    !size || size > constant_full_expression_limit)
                    return CONST_UNKNOWN;
                ConstantValue from;
                if (type_table[semantics[conversion_node.operand()]
                                   .type.unqualified()]
                            .kind == Type::Kind::ClassType ||
                    type_table[semantics[conversion_node.operand()]
                                   .type.unqualified()]
                            .kind == Type::Kind::Array) {
                    uint32_t object = 0;
                    c = evaluate_object(state, conversion_node.operand(),
                                        object);
                    if (c != Constness::Constant)
                        return c;
                    from = place_value(state, object);
                } else {
                    c = evaluate_node(state, conversion_node.operand(), from);
                    if (c != Constness::Constant)
                        return c;
                }
                OwnedArray<uint8_t> bytes, set;
                bytes.resize(size);
                set.resize(size);
                for (uint64_t i = 0; i < size; i++) {
                    bytes[i] = 0;
                    set[i] = 0;
                }
                bool indeterminate = false;
                if (!bit_cast_store(
                        state, semantics[conversion_node.operand()].type, from,
                        bytes.data(), set.data(), indeterminate) ||
                    !bit_cast_load(state, x.type, bytes.data(), set.data(), v,
                                   indeterminate)) {
                    if (indeterminate && !state.potential)
                        return CONST_NOT_CONSTANT_RULE;
                    return CONST_UNKNOWN;
                }
                /* (an indeterminate scalar result: whether its use is
                   permitted is not followed; a member of the result is
                   checked where it is read) */
                if (v.kind == ConstantValue::Kind::None)
                    return CONST_UNKNOWN;
                return Constness::Constant;
            }
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            FundamentalType from =
                evaluated_type(semantics[conversion_node.operand()].type);
            FundamentalType to = evaluated_type(x.type);
            uint64_t value = 0;
            if (wide_integer(from) || wide_integer(to))
                return CONST_UNKNOWN;
            if (!bit_cast_kept(tokens.files.behavior, from, to,
                               kept_of(from, v), value)) {
                if (to == FundamentalType::Bool && !state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_UNKNOWN;
            }
            v = value_of(to, value);
            return c;
        }
        if (k == ConversionKind::DerivedToBase ||
            k == ConversionKind::BaseToDerived) {
            ConstantValue p;
            c = evaluate_node(state, conversion_node.operand(), p);
            if (c != Constness::Constant)
                return c;
            return convert_base_pointer(
                state, k == ConversionKind::DerivedToBase,
                field_of(conversion_node.base_subobject()), p, v, x.type, x.at);
        }
        /* [ext:clang_vla] folded: a null pointer converted to an integer
           ([expr.reinterpret.cast]/4) is 0 */
        if (state.folding && k == ConversionKind::PointerToIntegral &&
            evaluated_type(x.type) != FundamentalType::None) {
            /* (and the address of a member reached through a null pointer,
               the old offsetof, (size_t)&((S *)0)->m: its offset) */
            uint64_t offset = 0;
            if (null_based_address(state, conversion_node.operand(), offset,
                                   false)) {
                v = value_of(evaluated_type(x.type), offset);
                return Constness::Constant;
            }
            ConstantValue p;
            c = evaluate_node(state, conversion_node.operand(), p);
            if (c != Constness::Constant)
                return c;
            if (p.kind == ConstantValue::Kind::Integer) {
                v = value_of(evaluated_type(x.type),
                             static_cast<uint64_t>(p.integer));
                return Constness::Constant;
            }
            if (p.kind != ConstantValue::Kind::Pointer)
                return CONST_UNKNOWN;
            v = value_of(evaluated_type(x.type), 0);
            /* (another address folds to itself: an integer only
               __builtin_constant_p asks of, clang's lvalue in an integer) */
            if (p.count)
                v = p;
            return Constness::Constant;
        }
        /* (and an integer converted to a pointer to the integer: a
           pointer with no object, which __builtin_constant_p takes for a
           constant, int_to_ptr(123)) */
        if (state.folding && k == ConversionKind::IntegralToPointer) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c == Constness::Constant &&
                v.kind != ConstantValue::Kind::Integer)
                return CONST_UNKNOWN;
            /* (0 is the null pointer, which compares as one) */
            if (c == Constness::Constant && !v.integer) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
            }
            return c;
        }
        /* [expr.const]/5.15 (n4861 numbering): "a reinterpret_cast"; an
           integer converted to a pointer is its conversion ([expr.reinterpret.cast]/5),
           whatever the value */
        if (k == ConversionKind::IntegralToPointer)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reinterpret_cast_);
        /* ... and a pointer converted to an integer ([expr.reinterpret.cast]/4),
           which only a fold (__builtin_constant_p's) may keep */
        if (k == ConversionKind::PointerToIntegral && !state.folding &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reinterpret_cast_);
        /* [expr.const]/5.14: dynamic_cast in C++20+ */
        if (k == ConversionKind::DynamicCast ||
            k == ConversionKind::DynamicCastReference) {
            if (tokens.files.behavior.edition < StandardEdition::Cplusplus20) {
                if (!state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_NOT_CONSTANT;
            }
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            if (v.kind != ConstantValue::Kind::Pointer)
                return CONST_UNKNOWN;
            if (!v.count) {
                if (k == ConversionKind::DynamicCast)
                    return Constness::Constant;
                if (!state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_NOT_CONSTANT;
            }
            /* [expr.dynamic.cast]/7, [class.cdtor]/5: the most derived object
               (or the object currently under construction/destruction whose
               vtable pointer has been installed), up through base class
               subobjects only ([intro.object]/6) */
            uint32_t root = v.first;
            uint32_t parent = 0;
            while (base_link_parent(state, root, parent)) {
                bool stop = false;
                for (const auto &running : state.constructing)
                    if (running.place == root ||
                        (running.place == parent && !running.typed)) {
                        stop = true;
                        break;
                    }
                if (stop)
                    break;
                root = parent;
            }
            if (!(root & element_place) && root >= state.objects.size())
                return CONST_UNKNOWN;
            if ((root & element_place) &&
                (root & ~element_place) >= state.elements.size())
                return CONST_UNKNOWN;
            uint32_t stamp = v.stamp;
            if (!(root & element_place))
                stamp = state.objects[root].serial;
            const ConstantValue &most_derived = place_value(state, root);
            Optional<sema::Class> dyn_class = {};
            if (most_derived.kind == ConstantValue::Kind::ClassObject &&
                most_derived.designator)
                dyn_class = as_class(most_derived.designator.value());
            else if (!(root & element_place) && state.objects[root].entity) {
                const auto &ro = state.objects[root];
                QualifiedType rt = entity_table[ro.entity.value()].type;
                rt = referenced_type(rt);
                if (type_table[rt.unqualified()].kind == Type::Kind::ClassType)
                    dyn_class = as_class(type_table[rt.unqualified()].entity);
            }
            if (!dyn_class)
                return CONST_UNKNOWN;
            QualifiedType to_ptr = x.type;
            if (type_table[to_ptr.unqualified()].kind != Type::Kind::Pointer)
                return CONST_UNKNOWN;
            QualifiedType to_obj = type_table[to_ptr.unqualified()].operand;
            auto make_root_ptr = [&]() {
                ConstantValue r;
                r.kind = ConstantValue::Kind::Pointer;
                r.first = root;
                r.base = single_object_base;
                r.extent = 1;
                r.count = 1;
                r.stamp = stamp;
                return r;
            };
            if (fundamental_of(to_obj) == FundamentalType::Void) {
                v = make_root_ptr();
                return Constness::Constant;
            }
            if (type_table[to_obj.unqualified()].kind != Type::Kind::ClassType)
                return CONST_UNKNOWN;
            const sema::Class dst = class_of(to_obj);
            /* [expr.dynamic.cast]/9.1: the one dst object derived from the
               subobject v points to, via public bases only, found from v
               itself before the whole object is asked */
            bool public_to_root = true;
            for (uint32_t from = v.first;;) {
                const ConstantValue &up = place_value(state, from);
                if (up.kind == ConstantValue::Kind::ClassObject &&
                    up.designator == dst) {
                    uint32_t source_stamp = v.stamp;
                    v = make_root_ptr();
                    v.first = from;
                    if (from & element_place)
                        v.stamp = source_stamp;
                    return Constness::Constant;
                }
                if (from == root)
                    break;
                if (!base_link_parent(state, from, parent))
                    break;
                ConstantValue held;
                if (place_container(state, from, parent, held) &&
                    held.kind == ConstantValue::Kind::ClassObject) {
                    const Entity &hk = entity_table[held.designator];
                    const sema::Field bm =
                        class_members[hk.first_member +
                                      ((from & ~element_place) - held.first)];
                    if (entity_table[bm].access != Access::Public) {
                        public_to_root = false;
                        break;
                    }
                }
                from = parent;
            }
            if (public_to_root && dyn_class.value() == dst) {
                v = make_root_ptr();
                return Constness::Constant;
            }
            if (public_to_root &&
                base_subobjects(dyn_class.value(), dst) == 1) {
                Optional<sema::Field> base_member = {};
                auto find_member = [&](auto &self,
                                       sema::Class walked_class) -> void {
                    /* (bases(): the members leave the empty ones out) */
                    for (sema::Base m : walked_class.bases()) {
                        if (base_member)
                            return;
                        if (m.access() != Access::Public)
                            continue;
                        const Optional<sema::Class> bc_ent =
                            as_class(type_table[m.type().unqualified()].entity);
                        if (bc_ent && bc_ent.value() == dst) {
                            base_member = field_or_none(m);
                            return;
                        }
                        if (bc_ent)
                            self(self, bc_ent.value());
                    }
                };
                find_member(find_member, dyn_class.value());
                /* an empty base has no place of its own here */
                if (base_member && empty_class(dst))
                    return CONST_UNKNOWN;
                if (base_member) {
                    uint32_t sub = 0;
                    Constness bc = base_subobject_place(
                        state, root, base_member, sub, to_ptr, x.at);
                    if (bc != Constness::Constant)
                        return bc;
                    v = ConstantValue();
                    v.kind = ConstantValue::Kind::Pointer;
                    v.first = sub;
                    v.base = single_object_base;
                    v.extent = 1;
                    v.count = 1;
                    v.stamp = stamp;
                    return Constness::Constant;
                }
            }
            if (k == ConversionKind::DynamicCast) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                return Constness::Constant;
            }
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_NOT_CONSTANT;
        }
        /* [expr.const]/5.15: a reinterpret_cast between unrelated pointer
           types (not from void*, handled above) */
        if (k == ConversionKind::PointerCast && state.folding) {
            c = evaluate_node(state, conversion_node.operand(), v);
            if (c != Constness::Constant)
                return c;
            if (v.kind == ConstantValue::Kind::Pointer && v.literal &&
                v.extent && v.base + v.extent <= state.elements.size() &&
                type_table[semantics[conversion_node.operand()]
                               .type.unqualified()]
                        .kind == Type::Kind::Pointer &&
                type_table[x.type.unqualified()].kind == Type::Kind::Pointer) {
                uint64_t from_sz =
                    size_of_type(type_table[semantics[conversion_node.operand()]
                                                .type.unqualified()]
                                     .operand);
                uint64_t to_sz =
                    size_of_type(type_table[x.type.unqualified()].operand);
                if (to_sz == 1 && from_sz == 1)
                    return Constness::Constant;
                if (to_sz == 1 && (from_sz == 2 || from_sz == 4) &&
                    v.extent <= 4096) {
                    auto new_base = state.elements.size();
                    for (uint64_t i = 0; i < v.extent; i++) {
                        auto ch = static_cast<uint64_t>(
                            state.elements[v.base + i].integer);
                        for (uint64_t b = 0; b < from_sz; b++) {
                            ConstantValue byte_v;
                            byte_v.kind = ConstantValue::Kind::Integer;
                            byte_v.integer = (ch >> (b * 8)) & 0xffu;
                            state.elements.append(byte_v);
                            state.element_read_only.append(1);
                        }
                    }
                    v.base = new_base;
                    v.extent = static_cast<uint32_t>(v.extent * from_sz);
                    v.offset = v.offset * from_sz;
                    v.first = element_place |
                              static_cast<uint32_t>(new_base + v.offset);
                    return Constness::Constant;
                }
            }
            if (v.kind == ConstantValue::Kind::Pointer &&
                type_table[semantics[conversion_node.operand()]
                               .type.unqualified()]
                        .kind == Type::Kind::Pointer &&
                type_table[x.type.unqualified()].kind == Type::Kind::Pointer &&
                type_table[type_table[semantics[conversion_node.operand()]
                                          .type.unqualified()]
                               .operand.unqualified()]
                        .kind == Type::Kind::Function &&
                type_table[type_table[x.type.unqualified()]
                               .operand.unqualified()]
                        .kind == Type::Kind::Function)
                return Constness::Constant;
            return CONST_UNKNOWN;
        }
        if (k == ConversionKind::PointerCast && !state.folding &&
            !state.potential)
            return CONST_NOT_CONSTANT_NOTE(rule_note::reinterpret_cast_);
        if (k != ConversionKind::Integral && k != ConversionKind::Floating &&
            k != ConversionKind::FloatingIntegral &&
            k != ConversionKind::Boolean)
            return CONST_UNKNOWN;
        /* [conv.double]/1: a long double literal no double holds, converted
           to float or double: the lexer rounded its value to those */
        if (k == ConversionKind::Floating) {
            const SemanticNode &operand = semantics[conversion_node.operand()];
            FundamentalType target = evaluated_type(x.type);
            const Token &literal = tokens[operand.at];
            if (operand.kind == SemanticNode::Kind::Constant &&
                literal.literal == LiteralKind::FloatingPointLiteral &&
                literal.value_known &&
                (literal.type() == FundamentalType::LongDouble ||
                 literal.type() == FundamentalType::Float128) &&
                (evaluated_type(operand.type) == FundamentalType::LongDouble ||
                 fundamental_of(operand.type) == FundamentalType::Float128) &&
                (target == FundamentalType::Double ||
                 target == FundamentalType::Float)) {
                const LiteralValue &lit = tokens.files.value_of(literal);
                if (!lit.long_double_in_double) {
                    v = ConstantValue();
                    v.kind = ConstantValue::Kind::Floating;
                    if (target == FundamentalType::Double)
                        v.floating = std::bit_cast<double>(
                            lit.long_double_to_double_bits);
                    else
                        v.floating = static_cast<double>(std::bit_cast<float>(
                            lit.long_double_to_float_bits));
                    return evaluate_conversion(v, FundamentalType::LongDouble,
                                               target);
                }
            }
        }
        c = evaluate_node(state, conversion_node.operand(), v);
        if (c != Constness::Constant)
            return c;
        FundamentalType to = evaluated_type(x.type);
        if (k == ConversionKind::Integral &&
            v.kind == ConstantValue::Kind::Integer &&
            type_table[x.type.unqualified()].kind == Type::Kind::BitInt) {
            const struct Type &bi = type_table[x.type.unqualified()];
            if (bi.bound > 0 && bi.bound <= 128) {
                common::UInt128 mask = ~static_cast<common::UInt128>(0);
                if (bi.bound < 128)
                    mask = (static_cast<common::UInt128>(1) << bi.bound) - 1;
                common::UInt128 bits = v.integer & mask;
                bool is_signed = bi.fundamental != FundamentalType::UnsignedInt;
                if (is_signed && bi.bound < 128 &&
                    (bits &
                     (static_cast<common::UInt128>(1) << (bi.bound - 1))))
                    bits |= ~mask;
                v.integer = bits;
                return Constness::Constant;
            }
        }
        /* an integral conversion to bool, a cast's to an enumeration whose
           underlying type is bool (cast-expression.cpp): the truncated value of
           [conv.fpint]/1 "cannot be represented in the destination type"
           unless it is 0 or 1 */
        if (k == ConversionKind::Integral && to == FundamentalType::Bool &&
            v.kind == ConstantValue::Kind::Integer && v.integer > 1)
            return CONST_NOT_CONSTANT_RULE;
        /* [expr.static.cast]/10: a cast's integral value outside the
           range of an enumeration without a fixed underlying type
           ([dcl.enum]/8) is undefined behavior, no core constant
           expression ([expr.const]/5); a floating operand converted to the
           underlying type first is not checked (cast-expression.cpp) */
        if (k == ConversionKind::Integral &&
            v.kind == ConstantValue::Kind::Integer &&
            type_table[x.type.unqualified()].kind == Type::Kind::Enumeration) {
            auto enumeration = enumeration_of(x.type);
            FundamentalType from =
                evaluated_type(semantics[conversion_node.operand()].type);
            const SemanticNode &operand = semantics[conversion_node.operand()];
            bool from_floating =
                operand.kind == SemanticNode::Kind::Conversion &&
                operand.conversion() == ConversionKind::FloatingIntegral;
            if (enumeration && !from_floating &&
                fundamental_type_is_integral(from) &&
                !enumeration->holds(integer_value(tokens.files.behavior, from,
                                                  kept_of(from, v))))
                return CONST_NOT_CONSTANT_RULE;
        }
        return evaluate_conversion(
            v, evaluated_type(semantics[conversion_node.operand()].type), to);
    }
    case SemanticNode::Kind::Unary: {
        auto unary_node = x.as<SemanticNode::Kind::Unary>();
        if (is_vector_kind(type_table[x.type.unqualified()].kind))
            return evaluate_vector_unary(state, x, v);
        /* [expr.unary.op]/7: unary + on a pointer returns its value. */
        if (x.operator_token() == PreprocessingOpOrPunc::Plus &&
            type_table[x.type.unqualified()].kind == Type::Kind::Pointer)
            return evaluate_node(state, unary_node.operand(), v);
        FundamentalType t = evaluated_type(x.type);
        if (t == FundamentalType::None)
            return CONST_UNKNOWN;
        c = evaluate_node(state, unary_node.operand(), v);
        if (c != Constness::Constant)
            return c;
        /* the operand is promoted to t, or a bool for ! */
        FundamentalType operand =
            evaluated_type(semantics[unary_node.operand()].type);
        if (wide_integer(operand)) {
            auto op = x.operator_token();
            if (v.kind != ConstantValue::Kind::Integer)
                return CONST_UNKNOWN;
            if (op == PreprocessingOpOrPunc::Exclamation) {
                v = value_of(t, v.integer == 0);
                return Constness::Constant;
            }
            if (op == PreprocessingOpOrPunc::Plus)
                return Constness::Constant;
            if (op != PreprocessingOpOrPunc::Tilde &&
                op != PreprocessingOpOrPunc::Minus)
                return CONST_UNKNOWN;
            common::IntegerType type = {
                .bits = 128, .is_signed = operand == FundamentalType::Int128};
            common::Int128 p = static_cast<common::Int128>(v.integer), q = 0,
                           r = 0;
            if (op == PreprocessingOpOrPunc::Minus)
                q = p, p = 0;
            if (fold_integer(tokens.files.behavior, op, type, p, q, r) !=
                Constness::Constant)
                return CONST_NOT_CONSTANT;
            v.integer = static_cast<common::UInt128>(r);
            return Constness::Constant;
        }
        if (wide_long_double(tokens.files.behavior, operand)) {
            /* [expr.unary.op]/7, /8: + keeps the value, - flips its sign
               (a NaN's too) */
            if (v.kind != ConstantValue::Kind::Floating &&
                v.kind != ConstantValue::Kind::LongDouble)
                return CONST_UNKNOWN;
            if (x.operator_token() == PreprocessingOpOrPunc::Plus)
                return Constness::Constant;
            if (x.operator_token() != PreprocessingOpOrPunc::Minus)
                return CONST_UNKNOWN;
            /* (a double's NaN keeps its payload through the double's own
               negation) */
            if (v.kind == ConstantValue::Kind::Floating) {
                v.floating = -v.floating;
                return Constness::Constant;
            }
            v = long_double_value(long_double_bits_of(v) ^
                                  (static_cast<common::UInt128>(1) << 127));
            return Constness::Constant;
        }
        uint64_t value = 0;
        c = fold_unary(tokens.files.behavior, x.operator_token(), operand,
                       kept_of(operand, v), value);
        if (c == Constness::Constant)
            v = value_of(t, value);
        if (c == Constness::Unknown)
            return CONST_UNKNOWN;
        return c;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = x.as<SemanticNode::Kind::Binary>();
        /* [ext:clang_vla] folded: the distance between two members reached
           through a null pointer, the old offsetof's */
        if (state.folding &&
            x.operator_token() == PreprocessingOpOrPunc::Minus &&
            evaluated_type(x.type) != FundamentalType::None) {
            const Type &l =
                type_table[semantics[binary_node.left()].type.unqualified()];
            uint64_t from = 0, to = 0;
            if (l.kind == Type::Kind::Pointer &&
                null_based_address(state, binary_node.left(), from, false) &&
                null_based_address(state, binary_node.right(), to, false)) {
                uint64_t element = size_of_type(l.operand);
                if (!element)
                    return CONST_UNKNOWN;
                int64_t distance = static_cast<int64_t>(from - to) /
                                   static_cast<int64_t>(element);
                v = value_of(evaluated_type(x.type),
                             static_cast<uint64_t>(distance));
                return Constness::Constant;
            }
        }
        if (x.operator_token() == PreprocessingOpOrPunc::Spaceship &&
            type_table[x.type.unqualified()].kind == Type::Kind::ClassType) {
            if (type_table[semantics[binary_node.left()].type.unqualified()]
                        .kind == Type::Kind::Pointer &&
                type_table[semantics[binary_node.right()].type.unqualified()]
                        .kind == Type::Kind::Pointer)
                return evaluate_pointer_binary(state, node, v);
            FundamentalType operands =
                evaluated_type(semantics[binary_node.left()].type);
            if (operands == FundamentalType::None ||
                evaluated_type(semantics[binary_node.right()].type) != operands)
                return CONST_UNKNOWN;
            ConstantValue p, q;
            c = evaluate_node(state, binary_node.left(), p);
            if (c != Constness::Constant)
                return c;
            c = evaluate_node(state, binary_node.right(), q);
            if (c != Constness::Constant)
                return c;
            return evaluate_spaceship(state, x, operands, p, q, v);
        }
        if (type_table[semantics[binary_node.left()].type.unqualified()].kind ==
                Type::Kind::Pointer ||
            type_table[semantics[binary_node.right()].type.unqualified()]
                    .kind == Type::Kind::Pointer)
            return evaluate_pointer_binary(state, node, v);
        /* [expr.eq]/5: "Two operands of type std::nullptr_t or one operand
           of type std::nullptr_t and the other a null pointer constant
           compare equal" */
        auto op = x.operator_token();
        if ((op == PreprocessingOpOrPunc::EqualEqual ||
             op == PreprocessingOpOrPunc::ExclamationEqual) &&
            fundamental_of(semantics[binary_node.left()].type) ==
                FundamentalType::StdNullptrT &&
            fundamental_of(semantics[binary_node.right()].type) ==
                FundamentalType::StdNullptrT &&
            evaluated_type(x.type) != FundamentalType::None) {
            ConstantValue p, q;
            c = evaluate_node(state, binary_node.left(), p);
            if (c != Constness::Constant)
                return c;
            c = evaluate_node(state, binary_node.right(), q);
            if (c != Constness::Constant)
                return c;
            v = value_of(evaluated_type(x.type),
                         op == PreprocessingOpOrPunc::EqualEqual);
            return Constness::Constant;
        }
        /* [expr.eq]/4: two pointer-to-member values compare equal iff both are
           null or both refer to the same non-virtual member. */
        if ((op == PreprocessingOpOrPunc::EqualEqual ||
             op == PreprocessingOpOrPunc::ExclamationEqual) &&
            is_member_pointer(semantics[binary_node.left()].type) &&
            is_member_pointer(semantics[binary_node.right()].type)) {
            ConstantValue p, q;
            c = evaluate_node(state, binary_node.left(), p);
            if (c != Constness::Constant)
                return c;
            c = evaluate_node(state, binary_node.right(), q);
            if (c != Constness::Constant)
                return c;
            if (p.kind != ConstantValue::Kind::MemberPointer ||
                q.kind != ConstantValue::Kind::MemberPointer)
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
                         (op == PreprocessingOpOrPunc::EqualEqual) == equal);
            return Constness::Constant;
        }
        if (is_vector_kind(
                type_table[semantics[binary_node.left()].type.unqualified()]
                    .kind) ||
            is_vector_kind(
                type_table[semantics[binary_node.right()].type.unqualified()]
                    .kind))
            return evaluate_vector_binary(state, x, v);
        FundamentalType t = evaluated_type(semantics[binary_node.left()].type);
        FundamentalType right =
            evaluated_type(semantics[binary_node.right()].type);
        if (t == FundamentalType::None || right == FundamentalType::None ||
            evaluated_type(x.type) == FundamentalType::None)
            return CONST_UNKNOWN;
        ConstantValue p, q;
        c = evaluate_node(state, binary_node.left(), p);
        if (c == Constness::Unknown && state.potential &&
            evaluate_node(state, binary_node.right(), q) ==
                Constness::NotConstant)
            return CONST_NOT_CONSTANT;
        if (c != Constness::Constant)
            return c;
        c = evaluate_node(state, binary_node.right(), q);
        if (c != Constness::Constant)
            return c;
        return evaluate_binary(x.op, t, right, evaluated_type(x.type), p, q, v);
    }
    /* [expr.log.and]/1: "the second operand is not evaluated if the first
       operand is false"; [expr.log.or]/1: "if the first operand evaluates
       to true" */
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr: {
        SemanticIndex left = {}, right = {};
        if (x.kind == SemanticNode::Kind::LogicalAnd) {
            left = x.as<SemanticNode::Kind::LogicalAnd>().left();
            right = x.as<SemanticNode::Kind::LogicalAnd>().right();
        } else {
            left = x.as<SemanticNode::Kind::LogicalOr>().left();
            right = x.as<SemanticNode::Kind::LogicalOr>().right();
        }
        c = evaluate_node(state, left, v);
        if (c != Constness::Constant)
            return c;
        bool first = v.integer != 0;
        if (first == (x.kind == SemanticNode::Kind::LogicalOr))
            return Constness::Constant;
        return evaluate_node(state, right, v);
    }
    /* [expr.cond]/1: "only one of the second and third expressions is
       evaluated" */
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = x.as<SemanticNode::Kind::Conditional>();
        /* [ext:gnu_conditional_omitted] a ? : c has no b: the first
           operand's value (d) is the result when a is true; evaluate it
           once rather than re-evaluating through both a and d */
        if (!conditional_node.when_true() &&
            conditional_node.omitted_operand() &&
            (conditional_node.condition() ==
                 conditional_node.omitted_operand() ||
             (semantics[conditional_node.condition()].kind ==
                  SemanticNode::Kind::Conversion &&
              semantics[conditional_node.condition()]
                      .as<SemanticNode::Kind::Conversion>()
                      .operand() == conditional_node.omitted_operand() &&
              semantics[conditional_node.condition()].conversion() ==
                  ConversionKind::Boolean)) &&
            semantics[conditional_node.omitted_operand()].type.unqualified() ==
                x.type.unqualified()) {
            c = evaluate_node(state, conditional_node.omitted_operand(), v);
            if (c != Constness::Constant)
                return c;
            bool truth = false;
            if (v.kind == ConstantValue::Kind::Integer)
                truth = v.integer != 0;
            else if (v.kind == ConstantValue::Kind::Floating)
                truth = v.floating != 0.0;
            else if (v.kind == ConstantValue::Kind::Pointer) {
                if (weak_address(state, v)) {
                    if (state.potential)
                        return CONST_UNKNOWN;
                    return CONST_NOT_CONSTANT;
                }
                truth = v.count != 0;
            } else if (v.kind == ConstantValue::Kind::MemberPointer)
                truth = static_cast<bool>(v.designator);
            else
                return CONST_UNKNOWN;
            if (truth)
                return Constness::Constant;
            return evaluate_node(state, conditional_node.when_false(), v);
        }
        SemanticIndex second = conditional_node.when_true();
        if (!second)
            second = conditional_node.omitted_operand();
        c = evaluate_node(state, conditional_node.condition(), v);
        if (c == Constness::Unknown && state.potential) {
            ConstantValue arm;
            /* (a __builtin_constant_p condition is always a potential
               constant: clang folds the arm it chooses, below) */
            if (constant_p_call(conditional_node.condition()))
                return c;
            if (evaluate_node(state, second, arm) == Constness::NotConstant &&
                evaluate_node(state, conditional_node.when_false(), arm) ==
                    Constness::NotConstant)
                return CONST_NOT_CONSTANT;
            return c;
        }
        if (c != Constness::Constant)
            return c;
        SemanticIndex chosen = conditional_node.when_false();
        if (v.integer != 0)
            chosen = second;
        /* [impl.clang] the arm a __builtin_constant_p condition chooses is
           folded, as GCC does (`__builtin_constant_p(x) ? x : x` of a
           reinterpret_cast's value is a constant there) */
        auto outer_folding = state.folding;
        if (constant_p_call(conditional_node.condition()))
            state.folding = true;
        c = evaluate_node(state, chosen, v);
        state.folding = outer_folding;
        if (c == Constness::NotConstant &&
            constant_p_call(conditional_node.condition()) &&
            !evaluation_trace.not_constant_certain)
            return CONST_UNKNOWN;
        return c;
    }
    case SemanticNode::Kind::Comma: {
        auto comma_node = x.as<SemanticNode::Kind::Comma>();
        if (!discarded_indirection(state, comma_node.left(), c))
            c = evaluate_discarded(state, comma_node.left());
        if (c != Constness::Constant)
            return c;
        return evaluate_node(state, comma_node.right(), v);
    }
    case SemanticNode::Kind::StatementExpression: {
        auto statement_expression_node =
            x.as<SemanticNode::Kind::StatementExpression>();
        /* [ext:gnu_statement_expressions] clang evaluates ({ ... }) in a
           constant expression: its statements, then its last expression
           statement for the value (none: void); its variables end after
           that */
        const SemanticNode block =
            semantics[statement_expression_node.substatement()];
        if (block.kind != SemanticNode::Kind::Block)
            return CONST_UNKNOWN;
        size_t objects = state.objects.size();
        size_t elements = state.elements.size();
        NodeList items = semantics.nodes(
            block.as<SemanticNode::Kind::Block>().statements_first());
        bool returned = false;
        ConstantValue ignored;
        c = Constness::Constant;
        for (uint32_t i = 0;
             i < block.as<SemanticNode::Kind::Block>().statements_count() &&
             c == Constness::Constant;
             i++) {
            c = evaluate_statement(state, items[i], returned, ignored);
            if (returned || state.jump != JumpNone)
                c = CONST_UNKNOWN;
        }
        v = ConstantValue();
        if (c == Constness::Constant &&
            x.as<SemanticNode::Kind::StatementExpression>().result())
            c = evaluate_node(
                state, x.as<SemanticNode::Kind::StatementExpression>().result(),
                v);
        bool keep = true;
        return leave_scope(state, objects, elements, keep, v, c);
    }
    case SemanticNode::Kind::ComplexValue: {
        auto complex_value_node = x.as<SemanticNode::Kind::ComplexValue>();
        ConstantValue re, im;
        c = evaluate_node(state, complex_value_node.real(), re);
        if (c != Constness::Constant)
            return c;
        c = evaluate_node(state, complex_value_node.imaginary(), im);
        if (c != Constness::Constant)
            return c;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Array;
        v.first = state.elements.size();
        v.count = 2;
        state.elements.append(re);
        state.elements.append(im);
        state.element_read_only.append(0);
        state.element_read_only.append(0);
        return Constness::Constant;
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = x.as<SemanticNode::Kind::ComplexPart>();
        ConstantValue cv;
        if (semantics[complex_part_node.operand()].category !=
            ValueCategory::Prvalue) {
            uint32_t obj = 0;
            c = evaluate_object(state, complex_part_node.operand(), obj);
            if (c != Constness::Constant)
                return c;
            cv = place_value(state, obj);
        } else {
            c = evaluate_node(state, complex_part_node.operand(), cv);
            if (c != Constness::Constant)
                return c;
        }
        if (cv.kind != ConstantValue::Kind::Array || cv.count != 2)
            return CONST_UNKNOWN;
        if (x.op == 0) {
            v = state.elements[cv.first];
            return Constness::Constant;
        }
        if (x.op == 1) {
            v = state.elements[cv.first + 1];
            return Constness::Constant;
        }
        return CONST_UNKNOWN;
    }
    /* [expr.post.incr]/1: "The value of the operand object is modified
       ... by adding 1 to it"; a postfix one's value is the old one
       ([expr.pre.incr] the same for the prefix ones).  The prefix ones are
       lvalues, read as evaluate_object's */
    case SemanticNode::Kind::Increment: {
        auto increment_node = x.as<SemanticNode::Kind::Increment>();
        const SemanticNode operand = semantics[increment_node.operand()];
        FundamentalType t = evaluated_type(operand.type);
        bool pointer =
            type_table[operand.type.unqualified()].kind == Type::Kind::Pointer;
        if (t == FundamentalType::None && !pointer)
            return CONST_UNKNOWN;
        uint32_t object = 0;
        c = evaluate_object(state, increment_node.operand(), object);
        if (c != Constness::Constant)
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
        ConstantValue old = place_value(state, object);
        if (old.kind == ConstantValue::Kind::None)
            return undefined_value(evaluation_trace, state);
        state.incremented = object;
        auto k = x.increment();
        if (t == FundamentalType::Bool) {
            ConstantValue next = value_of(FundamentalType::Bool, 1);
            place_value(state, object) = next;
            v = old;
            if (k == IncrementKind::PreIncrement)
                v = next;
            return Constness::Constant;
        }
        if (pointer) {
            /* [expr.pre.incr]/1: the pointer moved by one element
               ([expr.add]/4) */
            if (old.kind != ConstantValue::Kind::Pointer)
                return CONST_UNKNOWN;
            ConstantValue moved;
            common::Int128 step = 1;
            if (k == IncrementKind::PreDecrement ||
                k == IncrementKind::PostDecrement)
                step = -1;
            c = offset_pointer(old, step, moved);
            if (c != Constness::Constant)
                return c;
            place_value(state, object) = moved;
            v = old;
            if (k == IncrementKind::PreIncrement ||
                k == IncrementKind::PreDecrement)
                v = moved;
            return Constness::Constant;
        }
        bool up = k == IncrementKind::PreIncrement ||
                  k == IncrementKind::PostIncrement;
        /* [expr.pre.incr]/1: "The expression ++x is equivalent to x+=1":
           computed in the promoted type, converted back */
        FundamentalType promoted = promotion_of(t);
        ConstantValue updated = old;
        c = evaluate_conversion(updated, t, promoted);
        if (c != Constness::Constant)
            return c;
        PreprocessingOpOrPunc o = PreprocessingOpOrPunc::Minus;
        if (up)
            o = PreprocessingOpOrPunc::Plus;
        uint64_t one = 1;
        if (fundamental_type_is_floating(promoted))
            one = floating_kept(1);
        c = evaluate_binary(static_cast<uint8_t>(o), promoted, promoted,
                            promoted, updated, value_of(promoted, one),
                            updated);
        if (c != Constness::Constant)
            return c;
        c = evaluate_conversion(updated, promoted, t);
        if (c != Constness::Constant)
            return c;
        place_value(state, object) =
            bit_field_stored(increment_node.operand(), updated);
        v = old;
        if (k == IncrementKind::PreIncrement ||
            k == IncrementKind::PreDecrement)
            v = updated;
        return Constness::Constant;
    }
    case SemanticNode::Kind::Zero: {
        /* [dcl.init]/6: to zero-initialize a scalar, "the object is
           initialized to the value obtained by converting the integer
           literal 0 (zero) to T" (0 kept is 0 in every type) */
        FundamentalType t = evaluated_type(x.type);
        if (t != FundamentalType::None) {
            v = value_of(t, 0);
            return Constness::Constant;
        }
    }
        /* fall through: a class's or an array's, a temporary */
        [[fallthrough]];
    /* [class.temporary]/2: a prvalue of class type initializes a
       temporary object (or the object a's for a constructor called on
       one) */
    case SemanticNode::Kind::InitializerList:
    case SemanticNode::Kind::Construct: {
        uint32_t object = 0;
        if (x.kind == SemanticNode::Kind::Construct &&
            x.as<SemanticNode::Kind::Construct>().object()) {
            c = evaluate_object(state, node, object);
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Lvalue;
            return c;
        }
        ConstantEvaluation::Object o;
        o.frame = state.frame;
        object = state.objects.size();
        append_object(state, o);
        c = evaluate_initialization(state, x.type, node, false, object);
        if (c == Constness::Constant)
            v = state.objects[object].value;
        return c;
    }
    /* [expr.unary.op]/3: "The result of the unary & operator is a pointer
       to its operand" */
    case SemanticNode::Kind::Address: {
        auto address_node = x.as<SemanticNode::Kind::Address>();
        uint32_t object = 0;
        /* the address of an array element is a pointer into its array */
        if (semantics[address_node.operand()].kind ==
            SemanticNode::Kind::Subscript) {
            c = evaluate_subscript_pointer(state, address_node.operand(), v);
            if (c != Constness::Constant)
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
        if (semantics[address_node.operand()].kind ==
            SemanticNode::Kind::Indirection) {
            ConstantValue operand;
            c = evaluate_node(state,
                              semantics[address_node.operand()]
                                  .as<SemanticNode::Kind::Indirection>()
                                  .operand(),
                              operand);
            if (c != Constness::Constant)
                return c;
            if (operand.kind == ConstantValue::Kind::Pointer &&
                operand.extent && operand.offset == operand.extent &&
                operand.base >= opaque_array_base &&
                operand.base < unknown_bound_base) {
                v = operand;
                return Constness::Constant;
            }
            if (operand.kind == ConstantValue::Kind::Pointer &&
                operand.extent && operand.offset >= operand.extent &&
                operand.base >= opaque_array_base &&
                operand.base < unknown_bound_base)
                return CONST_UNKNOWN;
        }
        /* [expr.unary.op]/3: the address of a reference returned by a call
           into an opaque array is that pointer directly (no element is read) */
        if (semantics[address_node.operand()].kind ==
                SemanticNode::Kind::Call &&
            semantics[address_node.operand()].category !=
                ValueCategory::Prvalue &&
            !std_identity_argument(address_node.operand())) {
            ConstantValue p;
            c = evaluate_call(state, address_node.operand(), p);
            if (c != Constness::Constant)
                return c;
            if (p.kind != ConstantValue::Kind::Pointer || !p.count)
                return CONST_UNKNOWN;
            if (p.base >= opaque_array_base && p.base < unknown_bound_base) {
                v = p;
                return Constness::Constant;
            }
            c = pointed_place(state, p, object);
            if (c != Constness::Constant)
                return c;
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            v.first = object;
            v.count = 1;
            if (!(object & element_place))
                v.stamp = state.objects[object].serial;
            else
                array_element_pointer(state, object, v);
            return Constness::Constant;
        }
        size_t objects_before = state.objects.size();
        c = evaluate_object(state, address_node.operand(), object);
        if (c != Constness::Constant)
            return c;
        /* (a prvalue's: the temporary a cast to a reference materialized,
           [expr.static.cast]/4) */
        if (semantics[address_node.operand()].category ==
            ValueCategory::Prvalue)
            mark_temporaries(state, objects_before, object, x.type);
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.first = object;
        v.count = 1;
        if (!(object & element_place))
            v.stamp = state.objects[object].serial;
        else
            array_element_pointer(state, object, v);
        return Constness::Constant;
    }
    /* pointers and objects: [expr.const]/11's permitted results */
    case SemanticNode::Kind::Entity:
    case SemanticNode::Kind::Indirection:
    case SemanticNode::Kind::Subscript:
    case SemanticNode::Kind::Member:
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::BoundMemberFunction:
    case SemanticNode::Kind::Assignment:
    /* [expr.new]/10, [expr.const]/5.18 (C++20): a new-expression is
       constant when its storage is deallocated within the evaluation: the
       allocation function is not called, the object is a heap one that
       stays until a delete frees it (the allocated nodes of the
       initialization are its place) */
    case SemanticNode::Kind::NewObject: {
        /* [expr.const]/2.18 (C++17): a new-expression or delete-expression
           is no core constant expression before C++20 */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
            !state.folding) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_NOT_CONSTANT;
        }
        /* the kinds sharing this case have none of a new-expression's
           operands: nothing is known of them here */
        if (x.kind != SemanticNode::Kind::NewObject)
            return CONST_UNKNOWN;
        auto new_object_node = x.as<SemanticNode::Kind::NewObject>();
        const Optional<sema::PointerType> pointer = as_pointer_type(x.type);
        if (!pointer)
            return CONST_UNKNOWN;
        /* ([new.delete.placement]: a pointer after the size; the
           replaceable nothrow form's std::nothrow_t and an alignment are
           no placement, [expr.const]/5.19) */
        bool placement = new_object_node.allocation() &&
                         semantics[new_object_node.allocation()].kind ==
                             SemanticNode::Kind::Call &&
                         semantics[new_object_node.allocation()]
                                 .as<SemanticNode::Kind::Call>()
                                 .arguments_count() > 1;
        if (placement) {
            SemanticIndex second =
                semantics.nodes(semantics[new_object_node.allocation()]
                                    .as<SemanticNode::Kind::Call>()
                                    .arguments_first())[1];
            placement = type_table[semantics[second].type.unqualified()].kind ==
                        Type::Kind::Pointer;
        }
        /* [new.delete.single]/5, [new.delete.array]: the nothrow form
           (an argument of class type, std::nothrow_t, after the size): its
           arguments are evaluated, and where the bound is erroneous
           ([expr.new]/8) the new-expression's value is the null pointer
           instead of an exception (clang) */
        bool nothrow = false;
        if (new_object_node.allocation() && !placement &&
            semantics[new_object_node.allocation()].kind ==
                SemanticNode::Kind::Call) {
            auto call = semantics[new_object_node.allocation()]
                            .as<SemanticNode::Kind::Call>();
            for (uint32_t k = 1; k < call.arguments_count(); k++) {
                SemanticIndex a = semantics.nodes(call.arguments_first())[k];
                struct Type t = type_table[semantics[a].type.unqualified()];
                if (t.kind == Type::Kind::LvalueReference)
                    t = type_table[t.operand.unqualified()];
                if (t.kind == Type::Kind::ClassType)
                    nothrow = true;
                ConstantValue ignored;
                c = evaluate_node(state, a, ignored);
                if (c != Constness::Constant)
                    return c;
            }
        }
        auto erroneous_bound = [&]() -> Constness {
            if (nothrow) {
                v = ConstantValue();
                v.kind = ConstantValue::Kind::Pointer;
                return Constness::Constant;
            }
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_UNKNOWN;
        };
        if (new_object_node.element_count() || (x.op == 1 && !placement)) {
            ConstantValue bound;
            if (new_object_node.element_count()) {
                c = evaluate_node(state, new_object_node.element_count(),
                                  bound);
                if (c != Constness::Constant)
                    return c;
                if (bound.kind != ConstantValue::Kind::Integer)
                    return CONST_UNKNOWN;
                if (bound.integer > 16777216 && (nothrow || !state.potential))
                    return erroneous_bound();
                if (placement) {
                    if (new_object_node.allocation() &&
                        semantics[new_object_node.allocation()].kind ==
                            SemanticNode::Kind::Call &&
                        semantics[new_object_node.allocation()]
                                .as<SemanticNode::Kind::Call>()
                                .arguments_count() >= 2) {
                        SemanticIndex arg = semantics.nodes(
                            semantics[new_object_node.allocation()]
                                .as<SemanticNode::Kind::Call>()
                                .arguments_first())[1];
                        ConstantValue where;
                        c = evaluate_node(state, arg, where);
                        if (c != Constness::Constant)
                            return c;
                        if (where.kind == ConstantValue::Kind::Pointer) {
                            QualifiedType made_array = QualifiedType::make(
                                type_table.array_of(
                                    pointer->pointee(),
                                    static_cast<uint64_t>(bound.integer)),
                                cv_none);
                            c = placement_target(state, where, arg, made_array);
                            if (c != Constness::Constant)
                                return c;
                        }
                    }
                    return CONST_UNKNOWN;
                }
            } else {
                if (!new_object_node.allocation() ||
                    semantics[new_object_node.allocation()].kind !=
                        SemanticNode::Kind::Call)
                    return CONST_UNKNOWN;
                const SemanticNode call =
                    semantics[new_object_node.allocation()];
                /* (the size; a nothrow form's std::nothrow_t or an
                   alignment after it change nothing here) */
                if (call.as<SemanticNode::Kind::Call>().arguments_count() < 1)
                    return CONST_UNKNOWN;
                uint64_t elem_sz = size_of_type(pointer->pointee());
                if (!elem_sz)
                    return CONST_UNKNOWN;
                SemanticIndex size = semantics.nodes(
                    call.as<SemanticNode::Kind::Call>().arguments_first())[0];
                /* a bound known only at evaluation: the size is
                   ArraySize(count), whose operand is the count itself
                   (held in an ArrayCount when there are initializers) */
                if (semantics[size].kind == SemanticNode::Kind::ArraySize) {
                    SemanticIndex counted =
                        semantics[size]
                            .as<SemanticNode::Kind::ArraySize>()
                            .elements();
                    if (semantics[counted].kind ==
                        SemanticNode::Kind::ArrayCount)
                        counted = semantics[counted].children()[0];
                    c = evaluate_node(state, counted, bound);
                    if (c != Constness::Constant)
                        return c;
                    if (bound.kind != ConstantValue::Kind::Integer)
                        return CONST_UNKNOWN;
                    if (bound.integer > 16777216 &&
                        (nothrow || !state.potential))
                        return erroneous_bound();
                } else {
                    c = evaluate_node(state, size, bound);
                    if (c != Constness::Constant)
                        return c;
                    if (bound.kind != ConstantValue::Kind::Integer)
                        return CONST_UNKNOWN;
                    if (bound.integer > 16777216 * elem_sz && !state.potential)
                        return CONST_NOT_CONSTANT_RULE;
                    bound.integer = bound.integer / elem_sz;
                }
            }
            if (bound.integer > 65536 ||
                (new_object_node.allocation() &&
                 semantics[new_object_node.allocation()].kind !=
                     SemanticNode::Kind::Call))
                return CONST_UNKNOWN;
            if (new_object_node.initialization()) {
                SemanticNode::Kind bk =
                    semantics[new_object_node.initialization()].kind;
                if (bk != SemanticNode::Kind::Construct &&
                    bk != SemanticNode::Kind::Zero &&
                    bk != SemanticNode::Kind::InitializerList)
                    return CONST_UNKNOWN;
                if (bk == SemanticNode::Kind::InitializerList &&
                    semantics[new_object_node.initialization()]
                            .as<SemanticNode::Kind::InitializerList>()
                            .elements_count() >
                        static_cast<uint64_t>(bound.integer)) {
                    if (!state.potential)
                        return CONST_NOT_CONSTANT_RULE;
                    return CONST_NOT_CONSTANT;
                }
            }
            const auto n = static_cast<uint32_t>(bound.integer);
            ConstantEvaluation::Object o;
            o.heap = true;
            o.heap_array = true;
            o.allocated_type = pointer->pointee();
            auto place = state.objects.size();
            append_object(state, o);
            pin_objects(state);
            state.heap_live++;
            auto elem_base = state.elements.size();
            for (uint32_t i = 0; i < n; i++) {
                state.elements.append(ConstantValue());
                state.element_read_only.append(0);
            }
            state.element_floor = state.elements.size();
            state.objects[place].value.kind = ConstantValue::Kind::Array;
            state.objects[place].value.first = elem_base;
            state.objects[place].value.count = n;
            Type::Kind ek = type_table[pointer->pointee().unqualified()].kind;
            if (new_object_node.initialization() &&
                semantics[new_object_node.initialization()].kind ==
                    SemanticNode::Kind::InitializerList) {
                uint32_t init_count =
                    semantics[new_object_node.initialization()]
                        .as<SemanticNode::Kind::InitializerList>()
                        .elements_count();
                SemanticIndex zero_node = {};
                if (init_count < n) {
                    ExpressionMeaning zm;
                    zm.type = pointer->pointee();
                    zm.category = ValueCategory::Prvalue;
                    zm.evaluation = Constness::Constant;
                    zero_node =
                        expression_node(SemanticNode::Kind::Zero, zm, x.at);
                }
                for (uint32_t i = 0; i < n; i++) {
                    SemanticIndex item = zero_node;
                    if (i < init_count)
                        item = semantics.nodes(
                            semantics[new_object_node.initialization()]
                                .as<SemanticNode::Kind::InitializerList>()
                                .elements_first())[i];
                    c = evaluate_initialization(
                        state, pointer->pointee(), item, false,
                        element_place | (elem_base + i));
                    if (c != Constness::Constant)
                        return c;
                }
            } else if (new_object_node.initialization() ||
                       ek == Type::Kind::ClassType) {
                for (uint32_t i = 0; i < n; i++) {
                    uint32_t elem_place = element_place | (elem_base + i);
                    if (new_object_node.initialization() &&
                        semantics[new_object_node.initialization()].kind ==
                            SemanticNode::Kind::Construct) {
                        c = evaluate_initialization(state, pointer->pointee(),
                                                    {}, false, elem_place);
                        if (c != Constness::Constant)
                            return c;
                        state.allocations.append(elem_place);
                        ConstantValue stored;
                        c = evaluate_node(
                            state, new_object_node.initialization(), stored);
                        state.allocations.resize(state.allocations.size() - 1);
                    } else {
                        c = evaluate_initialization(
                            state, pointer->pointee(),
                            new_object_node.initialization(), false,
                            elem_place);
                    }
                    if (c != Constness::Constant)
                        return c;
                }
            }
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            v.count = 1;
            if (n) {
                v.first = element_place | elem_base;
                v.base = elem_base;
                v.extent = n;
            } else {
                v.first = place;
                v.base = single_object_base;
                v.extent = 0;
            }
            v.stamp = state.objects[place].serial;
            return Constness::Constant;
        }
        /* [expr.new]/10: the placement arguments are evaluated (the
           size, the first argument, is the allocation function's own) */
        if (new_object_node.allocation() &&
            semantics[new_object_node.allocation()].kind ==
                SemanticNode::Kind::Call) {
            const SemanticNode call = semantics[new_object_node.allocation()];
            NodeList arguments = semantics.nodes(
                call.as<SemanticNode::Kind::Call>().arguments_first());
            for (uint32_t i = 1;
                 i < call.as<SemanticNode::Kind::Call>().arguments_count();
                 i++) {
                ConstantValue placed;
                c = evaluate_node(state, arguments[i], placed);
                if (c != Constness::Constant)
                    return c;
            }
        }
        /* [new.delete.placement]/2: the reserved placement form makes no
           call, the pointer is the allocation and the object constructed
           is the one it designates: it begins the lifetime of an element
           of an allocation's array (std::construct_at) */
        if (new_object_node.allocation() &&
            semantics[new_object_node.allocation()].kind !=
                SemanticNode::Kind::Call) {
            ConstantValue where;
            c = evaluate_node(state, new_object_node.allocation(), where);
            if (c != Constness::Constant)
                return c;
            uint32_t place = 0;
            if (where.kind != ConstantValue::Kind::Pointer)
                return CONST_UNKNOWN;
            if (allocation_owner(state, where) == ~0u ||
                !(where.first & element_place)) {
                c = placement_target(state, where, new_object_node.allocation(),
                                     pointer->pointee());
                if (c != Constness::Constant)
                    return c;
            }
            /* [class.union]/5, [expr.const]/5: placement new / std::construct_at
               on an inactive direct union member activates that member */
            if (!(where.first & element_place) &&
                where.first < state.objects.size() &&
                state.objects[where.first].inactive_union &&
                state.objects[where.first].part_key) {
                uint32_t u_place = state.objects[where.first].part_of;
                const sema::Field m =
                    part_field(state.objects[where.first].part_key).value();
                if (place_value(state, u_place).kind ==
                        ConstantValue::Kind::UnionObject &&
                    place_value(state, u_place).member != m) {
                    if (place_unmodifiable(state, u_place)) {
                        if (state.potential)
                            return CONST_NOT_CONSTANT;
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::modify_outside_object);
                    }
                    /* [basic.life]/8: in the union's one slot, as an
                       assignment's, so a pointer to the member designates
                       its replacement */
                    activate_union_member(state, u_place, m);
                }
            }
            c = pointed_place(state, where, place);
            if (c != Constness::Constant)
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
            ConstantValue &ended = place_value(state, place);
            if (ended.kind != ConstantValue::Kind::ClassObject &&
                ended.kind != ConstantValue::Kind::Array)
                ended = ConstantValue();
            bool outer_reusing = state.reusing_storage;
            state.reusing_storage = true;
            c = evaluate_initialization(state, pointer->pointee(), {}, false,
                                        place);
            if (c == Constness::Constant && new_object_node.initialization()) {
                state.allocations.append(place);
                if (semantics[new_object_node.initialization()].kind ==
                    SemanticNode::Kind::Construct) {
                    ConstantValue stored;
                    c = evaluate_node(state, new_object_node.initialization(),
                                      stored);
                } else {
                    c = evaluate_initialization(
                        state, pointer->pointee(),
                        new_object_node.initialization(), false, place);
                }
                state.allocations.resize(state.allocations.size() - 1);
            }
            state.reusing_storage = outer_reusing;
            if (c != Constness::Constant)
                return c;
            v = where;
            return Constness::Constant;
        }
        ConstantEvaluation::Object o;
        o.heap = true;
        o.allocated_type = pointer->pointee();
        auto place = state.objects.size();
        append_object(state, o);
        pin_objects(state);
        state.heap_live++;
        c = evaluate_initialization(state, pointer->pointee(), {}, false,
                                    place);
        if (c != Constness::Constant)
            return c;
        if (new_object_node.initialization()) {
            state.allocations.append(place);
            if (semantics[new_object_node.initialization()].kind ==
                SemanticNode::Kind::Construct) {
                /* the constructor, called on the object */
                ConstantValue stored;
                c = evaluate_node(state, new_object_node.initialization(),
                                  stored);
            } else {
                /* the value the object is initialized with */
                c = evaluate_initialization(state, pointer->pointee(),
                                            new_object_node.initialization(),
                                            false, place);
            }
            state.allocations.resize(state.allocations.size() - 1);
            if (c != Constness::Constant)
                return c;
        }
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.count = 1;
        v.first = place;
        v.stamp = state.objects[place].serial;
        return Constness::Constant;
    }
    case SemanticNode::Kind::ArrayIndex:
        if (state.array_indexes.empty())
            return CONST_UNKNOWN;
        v = value_of(FundamentalType::LongInt,
                     state.array_indexes[state.array_indexes.size() - 1]);
        return Constness::Constant;
    case SemanticNode::Kind::Allocated: {
        if (state.allocations.empty())
            return CONST_UNKNOWN;
        uint32_t place = state.allocations[state.allocations.size() - 1];
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.count = 1;
        v.first = place;
        if (!(place & element_place))
            v.stamp = state.objects[place].serial;
        return Constness::Constant;
    }
    /* [expr.delete]/9: the destructor, then the storage is gone; the
       operand shall point to an object a new-expression made */
    case SemanticNode::Kind::DeleteObject: {
        auto delete_object_node = x.as<SemanticNode::Kind::DeleteObject>();
        /* [expr.const]/2.18 (C++17): a new-expression or delete-expression
           is no core constant expression before C++20 */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
            !state.folding) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_NOT_CONSTANT;
        }
        ConstantValue p;
        c = evaluate_node(state, delete_object_node.operand(), p);
        if (c != Constness::Constant)
            return c;
        v = ConstantValue();
        if (p.kind != ConstantValue::Kind::Pointer)
            return CONST_UNKNOWN;
        if (!p.count)
            return Constness::Constant;
        if (delete_object_node.virtual_destructor())
            return CONST_UNKNOWN;
        if (x.op == 1) {
            uint32_t owner = heap_array_owner(state, p);
            if (owner == ~0u || state.objects[owner].freed)
                return CONST_NOT_CONSTANT_RULE;
            QualifiedType elem_type = state.objects[owner].allocated_type;
            QualifiedType destroyed_elem;
            if (element_destructor(elem_type, destroyed_elem)) {
                uint32_t elem_base = state.objects[owner].value.first;
                uint32_t n = state.objects[owner].value.count;
                for (uint32_t i = n; i > 0; i--) {
                    c = destroy_object(
                        state, element_place | (elem_base + i - 1), elem_type);
                    if (c != Constness::Constant)
                        return c;
                }
            }
            state.objects[owner].freed = true;
            state.freed_heap_arrays++;
            state.heap_live--;
            return Constness::Constant;
        }
        if (delete_object_node.cookie())
            return CONST_UNKNOWN;
        /* [expr.delete]/2, [expr.const]/5.18: a non-zero offset (such as
           one past the end of `new T`) does not point to the allocated
           object */
        if (p.offset) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_NOT_CONSTANT;
        }
        uint32_t place = 0;
        c = pointed_place(state, p, place);
        if (c != Constness::Constant)
            return c;
        if ((place & element_place) || !state.objects[place].heap ||
            state.objects[place].raw || state.objects[place].freed)
            return CONST_NOT_CONSTANT_RULE;
        if (delete_object_node.destruction()) {
            state.allocations.append(place);
            ConstantValue discarded;
            c = evaluate_node(state, delete_object_node.destruction(),
                              discarded);
            state.allocations.resize(state.allocations.size() - 1);
            if (c != Constness::Constant)
                return c;
        }
        state.objects[place].freed = true;
        state.heap_live--;
        return Constness::Constant;
    }
    /* [class.cdtor]/4: the virtual table pointer a constructor stores is
       the object's dynamic type, which the evaluator finds from the class
       of the object itself */
    case SemanticNode::Kind::VtablePointerStore:
        if (!state.constructing.empty())
            state.constructing[state.constructing.size() - 1].typed = true;
        v = ConstantValue();
        return Constness::Constant;
    /* [class.dtor]/13: the destructor called on the object (a
       subobject's, after the body of a destructor; an explicit call) */
    case SemanticNode::Kind::Destroy: {
        auto destroy_node = x.as<SemanticNode::Kind::Destroy>();
        uint32_t place = 0;
        c = evaluate_object(state, destroy_node.object(), place);
        if (c != Constness::Constant)
            return c;
        v = ConstantValue();
        c = destroy_object(state, place, semantics[destroy_node.object()].type);
        /* [basic.life]/1: the object's lifetime has ended: no value until
           another is constructed there */
        QualifiedType element;
        if (c == Constness::Constant &&
            element_destructor(semantics[destroy_node.object()].type, element))
            place_value(state, place) = ConstantValue();
        return c;
    }
    /* [dcl.fct.default]/5: the argument's builtins are those of the call
       (the outermost one's, as the lowering's) */
    case SemanticNode::Kind::DefaultArgument: {
        auto default_argument_node =
            x.as<SemanticNode::Kind::DefaultArgument>();
        TokenIndex outer_at = state.call_site_at;
        Optional<sema::Declared> outer_function = state.call_site_function;
        if (!outer_at) {
            state.call_site_at = x.at;
            state.call_site_function =
                declared_or_none(default_argument_node.function());
        }
        Constness argument =
            evaluate_node(state, default_argument_node.initializer(), v);
        state.call_site_at = outer_at;
        state.call_site_function = outer_function;
        return argument;
    }
    case SemanticNode::Kind::SourceLocation:
        return evaluate_source_location(state, x, v);
    case SemanticNode::Kind::Constant: {
        auto constant_node = x.as<SemanticNode::Kind::Constant>();
        /* [expr.type.conv]/2: void() has no value */
        if (fundamental_of(x.type) == FundamentalType::Void) {
            v = ConstantValue();
            return Constness::Constant;
        }
        /* A null pointer constant of pointer type (e.g. a function pointer
           non-type template parameter defaulted to a null pointer). */
        if (type_table[x.type.unqualified()].kind == Type::Kind::Pointer &&
            constant_node.constant() == 0) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Pointer;
            return Constness::Constant;
        }
        /* A null pointer-to-member constant (e.g. (int X::*)()). */
        if (type_table[x.type.unqualified()].kind ==
                Type::Kind::PointerToMember &&
            constant_node.constant() == 0) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::MemberPointer;
            return Constness::Constant;
        }
        /* [lex.fcon]: a long double or __float128 literal that a double
           does not hold (3.14159265358979323846L): the analysis keeps no
           value, the evaluator no arithmetic on one; the value is only
           copied (a constexpr variable's initialization), and anything
           that reads it answers unknown */
        FundamentalType wide = fundamental_of(x.type);
        if (wide == FundamentalType::LongDouble ||
            wide == FundamentalType::Float128) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::LongDouble;
            /* a long double's exact value, as the lexer rounded it to the
               target's format */
            const Token &literal = tokens[x.at];
            if (wide == FundamentalType::LongDouble &&
                literal.literal == LiteralKind::FloatingPointLiteral &&
                literal.value_known) {
                const LiteralValue &lit = tokens.files.value_of(literal);
                if (!lit.long_double_in_double)
                    v = long_double_value(
                        static_cast<common::UInt128>(lit.wide_bits_high) << 64 |
                        lit.wide_bits_low);
            }
            return Constness::Constant;
        }
        return CONST_UNKNOWN;
    }
    /* [expr.const]/5.25 (C++23): a throw-expression is not a core constant
       expression (clang's "subexpression not valid"); the check of a body
       for a potential constant expression does not count it */
    case SemanticNode::Kind::ThrowException:
        if (state.potential)
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT_RULE;
    /* initialization: [dcl.init], [class.dtor] */
    case SemanticNode::Kind::BindReference:
    default:
        return CONST_UNKNOWN;
    }
}

/* a call of __builtin_constant_p (converted to bool or not) */
bool SemanticAnalysis::constant_p_call(SemanticIndex node) const
{
    while (node && semantics[node].kind == SemanticNode::Kind::Conversion)
        node = semantics[node].as<SemanticNode::Kind::Conversion>().operand();
    if (!node || semantics[node].kind != SemanticNode::Kind::Call)
        return false;
    SemanticIndex callee =
        semantics[node].as<SemanticNode::Kind::Call>().callee();
    if (semantics[callee].kind == SemanticNode::Kind::Conversion &&
        semantics[callee].conversion() == ConversionKind::FunctionToPointer)
        callee =
            semantics[callee].as<SemanticNode::Kind::Conversion>().operand();
    if (semantics[callee].kind != SemanticNode::Kind::Entity)
        return false;
    uint16_t row =
        semantics[callee].declared_a().entity().details().gnu_builtin_row;
    return row && gnu_builtin_at(row).fold == BuiltinFold::ConstantP;
}

/* [impl.clang] a call of std::move, std::move_if_noexcept, std::forward,
   std::forward_like or std::as_const (in std or an inline namespace of it,
   libc++'s std::__1), which clang treats as builtins that return their
   argument: that argument's node, else 0 */
SemanticIndex SemanticAnalysis::std_identity_argument(SemanticIndex node) const
{
    const SemanticNode &x = semantics[node];
    if (x.kind != SemanticNode::Kind::Call ||
        x.as<SemanticNode::Kind::Call>().arguments_count() != 1 ||
        x.as<SemanticNode::Kind::Call>().object())
        return {};
    SemanticIndex callee = x.as<SemanticNode::Kind::Call>().callee();
    if (semantics[callee].kind == SemanticNode::Kind::Conversion &&
        semantics[callee].conversion() == ConversionKind::FunctionToPointer)
        callee =
            semantics[callee].as<SemanticNode::Kind::Conversion>().operand();
    if (semantics[callee].kind != SemanticNode::Kind::Entity)
        return {};
    const Optional<sema::Function> callee_function =
        as_function(semantics[callee].entity_a());
    /* (a declaration that is not constexpr stays a call of a function
       that is not constexpr, [expr.const]/5.3; [impl.clang] as clang has it) */
    if (!callee_function ||
        !entity_table[callee_function.value()].instantiation ||
        !entity_table[callee_function.value()].constexpr_)
        return {};
    const sema::Function f = callee_function.value();
    static const auto names = std::to_array<const char *const>(
        {"move", "move_if_noexcept", "forward", "forward_like", "as_const"});
    bool found = false;
    for (const char *name : names)
        if (named(f, name))
            found = true;
    if (!found)
        return {};
    const sema::Scope scope = declaring_scope(f).outside_inline_namespaces();
    if (!scope.std_namespace())
        return {};
    return semantics.nodes(
        x.as<SemanticNode::Kind::Call>().arguments_first())[0];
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
Constness SemanticAnalysis::evaluate_call(ConstantEvaluation &state,
                                          SemanticIndex node, ConstantValue &v)
{
    const SemanticNode x = semantics[node];
    SemanticIndex callee = x.as<SemanticNode::Kind::Call>().callee();
    if (semantics[callee].kind == SemanticNode::Kind::Conversion &&
        semantics[callee].conversion() == ConversionKind::FunctionToPointer)
        callee =
            semantics[callee].as<SemanticNode::Kind::Conversion>().operand();
    /* [expr.ref]/6.3.1: a static member function named through an object
       expression, `e.f`: the comma of e and f; "the postfix expression
       before the dot or arrow is evaluated" (a glvalue designates its
       object, nothing is read) */
    if (semantics[callee].kind == SemanticNode::Kind::Comma &&
        semantics[semantics[callee].as<SemanticNode::Kind::Comma>().right()]
                .kind == SemanticNode::Kind::Entity &&
        entity_table[semantics[semantics[callee]
                                   .as<SemanticNode::Kind::Comma>()
                                   .right()]
                         .as<SemanticNode::Kind::Entity>()
                         .entity()]
                .kind == Entity::Kind::Function) {
        SemanticIndex object_expression =
            semantics[callee].as<SemanticNode::Kind::Comma>().left();
        /* (an unqualified static member's call in a member function names
           *this, whose value is not known there: nothing of it is read,
           and no `this` is used, [expr.const]/5.1) */
        SemanticIndex of = object_expression;
        while (semantics[of].kind == SemanticNode::Kind::Indirection ||
               semantics[of].kind == SemanticNode::Kind::Conversion) {
            if (semantics[of].kind == SemanticNode::Kind::Indirection)
                of = semantics[of]
                         .as<SemanticNode::Kind::Indirection>()
                         .operand();
            else
                of = semantics[of]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        }
        bool implicit_this =
            of != object_expression &&
            semantics[of].kind == SemanticNode::Kind::Entity &&
            semantics[of].as<SemanticNode::Kind::Entity>().entity() &&
            semantics[of].declared_a().entity().kind ==
                Entity::Kind::Variable &&
            !semantics[of].declared_a().entity().name;
        Constness c = Constness::Constant;
        if (implicit_this) {
        } else if (discarded_indirection(state, object_expression, c)) {
        } else if (semantics[object_expression].category ==
                   ValueCategory::Prvalue) {
            ConstantValue ignored;
            c = evaluate_node(state, object_expression, ignored);
        } else {
            uint32_t object = 0;
            uint32_t outer_reading = state.reading;
            state.reading = 0;
            state.designating++;
            c = evaluate_object(state, object_expression, object);
            state.designating--;
            state.reading = outer_reading;
        }
        if (c != Constness::Constant)
            return c;
        callee = semantics[callee].as<SemanticNode::Kind::Comma>().right();
    }
    Optional<sema::Declared> called;
    /* [class.this]/1: the object's address (the call's object expression
       or a .* operand's) */
    SemanticIndex self_node = x.as<SemanticNode::Kind::Call>().object();
    if (semantics[callee].kind == SemanticNode::Kind::Entity) {
        called = semantics[callee].declared_or_none_a();
    } else if (semantics[callee].kind ==
               SemanticNode::Kind::MemberPointerAccess) {
        /* [expr.mptr.oper]/6: (E1.*E2)(args) calls the member function E2
           points to on E1's object */
        Constness mc = accessed_member(state, callee, called);
        if (mc != Constness::Constant)
            return mc;
        /* (an immediate function's: [expr.prim.id]/3 on the &C::f it
           came from is not analysed, which clang rejects there
           [impl.clang]) */
        if (entity_table[called].kind != Entity::Kind::Function ||
            entity_table[called].immediate)
            return CONST_UNKNOWN;
        self_node = semantics[callee]
                        .as<SemanticNode::Kind::MemberPointerAccess>()
                        .object();
    } else {
        /* [expr.call]/1 through a pointer to function: the function it
           points to; one that is a null pointer value designates none, an
           undefined operation ([expr.const]/5.8; clang's "evaluates to a
           null function pointer") */
        SemanticIndex pointer = {};
        if (semantics[callee].kind == SemanticNode::Kind::Indirection)
            pointer = semantics[callee]
                          .as<SemanticNode::Kind::Indirection>()
                          .operand();
        else if (type_table[semantics[x.as<SemanticNode::Kind::Call>().callee()]
                                .type.unqualified()]
                     .kind == Type::Kind::Pointer)
            pointer = x.as<SemanticNode::Kind::Call>().callee();
        else if (type_table[semantics[callee].type.unqualified()].kind ==
                 Type::Kind::Pointer)
            pointer = callee;
        if (!pointer && !state.potential &&
            type_table[semantics[callee].type.unqualified()].kind ==
                Type::Kind::Function) {
            uint32_t obj = 0;
            Constness oc = evaluate_object(state, callee, obj);
            if (oc != Constness::Constant)
                return oc;
            if ((obj & element_place) || obj >= state.objects.size())
                return CONST_UNKNOWN;
            called = state.objects[obj].entity;
            if (!called || entity_table[called].kind != Entity::Kind::Function)
                return CONST_UNKNOWN;
        } else {
            if (!pointer)
                return CONST_UNKNOWN;
            ConstantValue p;
            Constness pc = evaluate_node(state, pointer, p);
            if (pc != Constness::Constant)
                return pc;
            if (p.kind != ConstantValue::Kind::Pointer || p.offset)
                return CONST_UNKNOWN;
            if (!p.designator && !p.count && !p.literal)
                return CONST_NOT_CONSTANT_RULE;
            /* a function's address is that of its object */
            if (p.count != 1 || (p.first & element_place) ||
                p.first >= state.objects.size())
                return CONST_UNKNOWN;
            called = state.objects[p.first].entity;
            if (!called || entity_table[called].kind != Entity::Kind::Function)
                return CONST_UNKNOWN;
            TypeIndex pt = type_table[semantics[pointer].type.unqualified()]
                               .operand.unqualified();
            TypeIndex ct = entity_table[called].type.unqualified();
            if (pt != ct) {
                const struct Type &pf = type_table[pt];
                const struct Type &cf = type_table[ct];
                bool compatible = pf.kind == Type::Kind::Function &&
                                  cf.kind == Type::Kind::Function &&
                                  pf.operand == cf.operand &&
                                  pf.parameter_count == cf.parameter_count &&
                                  pf.variadic == cf.variadic;
                if (compatible) {
                    CheckedSpan<const QualifiedType> pp =
                        type_table.parameters(pt);
                    CheckedSpan<const QualifiedType> cp =
                        type_table.parameters(ct);
                    for (uint32_t i = 0; i < pf.parameter_count; i++)
                        if (pp[i] != cp[i])
                            compatible = false;
                }
                if (!compatible)
                    return CONST_NOT_CONSTANT_RULE;
            }
        }
    }
    /* [meta.const.eval]/1: true within a manifestly constant-evaluated
       expression ([expr.const]/14), which this evaluation is unless it is
       potential_constant's or the claims' */
    if (entity_table[called].gnu_flags.has(GnuFlag::IsConstantEvaluated)) {
        if (state.potential || state.any_expression)
            return CONST_UNKNOWN;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = 1;
        evaluation_trace.asked_constant_evaluated = true;
        if (state.not_manifest)
            v.integer = 0;
        return Constness::Constant;
    }
    /* __builtin_assume_aligned (p, alignment [, offset]): p, which clang
       also checks against the asserted alignment.  Only a null p with no
       offset is answered: the evaluator does not know an object's
       alignment */
    if (!x.as<SemanticNode::Kind::Call>().object() &&
        x.as<SemanticNode::Kind::Call>().arguments_count() >= 2 &&
        named(called.value(), "__builtin_assume_aligned")) {
        auto call = x.as<SemanticNode::Kind::Call>();
        if (call.arguments_count() > 3)
            return CONST_NOT_CONSTANT_RULE;
        ConstantValue alignment, offset;
        Constness c = evaluate_node(
            state, semantics.nodes(call.arguments_first())[1], alignment);
        if (c != Constness::Constant)
            return c;
        /* (clang refuses an alignment that is no power of 2) */
        if (alignment.kind != ConstantValue::Kind::Integer ||
            !alignment.integer || (alignment.integer & (alignment.integer - 1)))
            return CONST_NOT_CONSTANT_RULE;
        uint64_t distance = 0;
        if (call.arguments_count() == 3) {
            c = evaluate_node(state, semantics.nodes(call.arguments_first())[2],
                              offset);
            if (c != Constness::Constant)
                return c;
            distance = static_cast<uint64_t>(offset.integer);
            /* (the offset is a size_t: a floating one truncates) */
            if (offset.kind == ConstantValue::Kind::Floating)
                distance = static_cast<uint64_t>(
                    static_cast<int64_t>(offset.floating));
        }
        c = evaluate_node(state, semantics.nodes(call.arguments_first())[0], v);
        if (c != Constness::Constant)
            return c;
        if (v.kind != ConstantValue::Kind::Pointer || v.count)
            return CONST_UNKNOWN;
        /* (null less the offset is to be aligned) */
        if (distance & (static_cast<uint64_t>(alignment.integer) - 1))
            return CONST_NOT_CONSTANT_RULE;
        return Constness::Constant;
    }
    /* [ext:gnu_library_builtins] clang evaluates the bit counts */
    if (uint16_t row = entity_table[called].details().gnu_builtin_row) {
        const GnuBuiltin &b = gnu_builtin_at(row);
        /* the fold table says whether it is evaluated at all */
        if (b.fold != BuiltinFold::None && !gnu_builtin_folds(b))
            return CONST_NOT_CONSTANT;
        switch (b.fold) {
        case BuiltinFold::BitCount:
            return evaluate_bit_count(state, b.which, x, v);
        case BuiltinFold::ConstantP:
        case BuiltinFold::LockFree:
            return evaluate_query_builtin(state, b.which, x, v);
        case BuiltinFold::FloatingConstant:
            return evaluate_floating_builtin(
                state, function_of(index_of(called)), x, v);
        case BuiltinFold::Identity:
            return evaluate_node(
                state,
                semantics.nodes(
                    x.as<SemanticNode::Kind::Call>().arguments_first())[0],
                v);
        case BuiltinFold::Assume:
            /* [ext:gnu_library_builtins] a constant expression whatever the
               condition says: clang does not evaluate the argument */
            v = ConstantValue();
            return Constness::Constant;
        case BuiltinFold::Bswap:
            return evaluate_bswap(state, x, v);
        case BuiltinFold::StdcBits:
            return evaluate_stdc_bits(state, b.which, x, v);
        case BuiltinFold::Align: {
            Constness c = evaluate_align(state, b.which, x, v);
            /* (an alignment clang's evaluation refuses: a rule it applies) */
            if (c == Constness::NotConstant)
                return CONST_NOT_CONSTANT_RULE;
            return c;
        }
        case BuiltinFold::String: {
            Constness c = evaluate_builtin_fold(state, b, x, v);
            /* ([expr.const]/5.8, 5.9: a read through a null or
               one-past-the-end pointer, or of an object not usable in
               constant expressions: a rule) */
            if (c == Constness::NotConstant)
                return CONST_NOT_CONSTANT_RULE;
            return c;
        }
        default:
            return evaluate_builtin_fold(state, b, x, v);
        }
    }
    /* [impl.clang] __builtin_memmove and __builtin_memcpy, which libc++'s
       char_traits and __constexpr_memmove call in constant evaluation */
    if (!x.as<SemanticNode::Kind::Call>().object() &&
        x.as<SemanticNode::Kind::Call>().arguments_count() == 3 &&
        entity_table[called].c_language_linkage &&
        (named(called.value(), "memmove") || named(called.value(), "memcpy")))
        return evaluate_memory_copy(state, x, v);
    /* [ext.clang] a C++ library builtin (std::move, std::addressof, ...)
       is evaluated as clang's builtin, without its definition: the result
       refers or points to the argument's object.  std::addressof and
       std::__addressof are constexpr, the others when declared so */
    if (!x.as<SemanticNode::Kind::Call>().object() &&
        x.as<SemanticNode::Kind::Call>().arguments_count() == 1 &&
        cxx_library_builtin(function_or_variable_of(index_of(called)))) {
        Optional<sema::Declared> t = specialized_template(index_of(called));
        if (!entity_table[called].constexpr_ &&
            !named(t.value(), "addressof") && !named(t.value(), "__addressof"))
            return CONST_NOT_CONSTANT_NOTE(
                rule_note::call_non_constexpr_function);
        uint32_t object = 0;
        Constness c = evaluate_object(
            state,
            semantics.nodes(
                x.as<SemanticNode::Kind::Call>().arguments_first())[0],
            object);
        if (c != Constness::Constant)
            return c;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.first = object;
        v.count = 1;
        if (object & element_place)
            locate_element_array(state, object & ~element_place, v);
        else
            v.stamp = state.objects[object].serial;
        return Constness::Constant;
    }
    {
        bool handled = false;
        Constness allocation = evaluate_allocation_call(
            state, function_or_variable_of(index_of(called)), x, v, handled);
        if (handled)
            return allocation;
    }
    /* [class.this]/1: a non-static member function's this, the address
       of the object expression */
    ConstantValue self;
    /* [expr.ass]/1, [over.match.oper]/2 (C++17): `a = b`, `a @= b` by an
       operator function evaluate b first (x.d) */
    bool right_first =
        x.as<SemanticNode::Kind::Call>().right_first() &&
        !x.as<SemanticNode::Kind::Call>().virtual_call() &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17;
    if (right_first && self_node) {
        state.deferred_self = self_node;
        self_node = {};
    } else if (right_first) {
        state.reversed_operands = true;
    }
    if (self_node) {
        bool outer_call_object = state.member_call_object;
        state.member_call_object = true;
        Constness c = evaluate_node(state, self_node, self);
        state.member_call_object = outer_call_object;
        if (c != Constness::Constant)
            return c;
        if (self.kind != ConstantValue::Kind::Pointer)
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
        if (semantics[callee].kind == SemanticNode::Kind::MemberPointerAccess) {
            /* (an element of a static array whose value is not loaded) */
            bool element_is_self = false;
            if (self.base >= opaque_array_base &&
                self.base < unknown_bound_base &&
                self.base - opaque_array_base < state.objects.size()) {
                const Entity &array =
                    entity_table[state.objects[self.base - opaque_array_base]
                                     .entity];
                QualifiedType element =
                    type_table[array.type.unqualified()].operand;
                c = complete_object_has_member(
                    element, entity_table[called].enclosing.to_class());
                if (c != Constness::Constant)
                    return c;
                /* (a member of the element's own class: `this` is the
                   element's pointer, which has no place to follow) */
                const struct Type &element_record =
                    type_table[element.unqualified()];
                element_is_self =
                    element_record.kind == Type::Kind::ClassType &&
                    element_record.entity == entity_table[called].enclosing;
            }
            uint32_t place = 0;
            if (element_is_self)
                c = Constness::Constant;
            else
                c = pointed_place(state, self, place);
            if (c != Constness::Constant)
                return c;
            if (!element_is_self) {
                c = member_class_place(state, place,
                                       field_or_function_of(index_of(called)),
                                       place);
                if (c != Constness::Constant)
                    return c;
                self = ConstantValue();
                self.kind = ConstantValue::Kind::Pointer;
                self.count = 1;
                self.first = place;
                if (!(place & element_place))
                    self.stamp = state.objects[place].serial;
            }
        }
    }
    Optional<sema::Declared> function = called;
    /* [expr.const]/5.4 (C++20 allowed it): an invocation of a virtual
       function, called through its dynamic type or not */
    if (entity_table[function].virtual_ &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus20)
        return CONST_NOT_CONSTANT_RULE;
    if (x.as<SemanticNode::Kind::Call>().virtual_call() &&
        x.as<SemanticNode::Kind::Call>().object()) {
        /* [class.virtual]/16: the final overrider in the object's dynamic
           class, called on its own subobject */
        Constness c = virtual_target(state, self, function_of(index_of(called)),
                                     function, self);
        if (c != Constness::Constant)
            return c;
    }
    bool returned = false;
    ConstantValue result;
    Constness c = evaluate_invocation(
        state, function.value(), self,
        x.as<SemanticNode::Kind::Call>().arguments_first(),
        x.as<SemanticNode::Kind::Call>().arguments_count(), returned, result);
    if (c != Constness::Constant)
        return c;
    /* [basic.life]/1: an explicit destructor call ends the lifetime, as
       semantic_node::Kind::Destroy does */
    if (entity_table[function].special == Entity::SpecialMember::Destructor &&
        self.kind == ConstantValue::Kind::Pointer && self.count == 1)
        place_value(state, self.first) = ConstantValue();
    if (fundamental_of(x.type) == FundamentalType::Void) {
        v = result;
        return Constness::Constant;
    }
    /* [stmt.return]/2: "flowing off the end of a function other than main
       ... results in undefined behavior" for one that returns a value */
    if (!returned)
        return CONST_NOT_CONSTANT_RULE;
    /* a pointer to what the call made is gone with it: its stamp tells */
    /* (an array is what a function returning a vector returns) */
    if (!is_value(result) && !is_object_value(result) &&
        result.kind != ConstantValue::Kind::Pointer &&
        result.kind != ConstantValue::Kind::Array)
        return CONST_UNKNOWN;
    /* [class.virtual]/8: a covariant overrider's result converted to the
       class the function called returns */
    Optional<sema::Class> expected =
        returned_class(function_of(index_of(called)));
    Optional<sema::Class> got = returned_class(function_of(index_of(function)));
    if (index_of(function) != index_of(called) && expected && got &&
        got.value() != expected.value() &&
        result.kind == ConstantValue::Kind::Pointer) {
        /* a class two overrides up may be twice in the final overrider's:
           converted as the thunk does, by way of the class its slot
           expects */
        sema::Class through = expected.value();
        Optional<const DynamicClass &> d =
            dynamic_of(entity_table[function].enclosing.as_class().value());
        if (d && !single_nonvirtual_path(got.value(), expected.value()))
            for (uint32_t k = 0; k < d->slot_count; k++) {
                uint32_t slot = d->first_slot + k;
                Optional<sema::Class> held = vtable_returns[slot];
                if (vtable_slots[slot] == index_of(function) && held &&
                    single_nonvirtual_path(got.value(), held.value()) &&
                    held->derives_from(expected.value()))
                    through = held.value();
            }
        OwnedArray<sema::Field> steps, rest;
        if (!nonvirtual_path(got.value(), through, steps) ||
            !nonvirtual_path(through, expected.value(), rest))
            return CONST_UNKNOWN;
        for (sema::Field step : rest)
            steps.append(step);
        /* (a covariant reference is carried as an address) */
        QualifiedType pointer = x.type;
        if (!steps.empty() && !is_pointer(pointer))
            pointer =
                QualifiedType::make(type_table.pointer_to(x.type), cv_none);
        for (sema::Field step : steps) {
            ConstantValue base;
            c = convert_base_pointer(state, true, step, result, base, pointer,
                                     x.at);
            if (c != Constness::Constant)
                return c;
            result = base;
        }
    }
    v = result;
    return Constness::Constant;
}

/*
 * [temp.inst]/4, [temp.point]/7: the body of a member function of a class
 * template's specialization that waits for the end of the translation
 * unit (postponed_bodies) is analysed now, where a constant evaluation
 * needs it ([expr.const]/11: the function is "needed for constant
 * evaluation"), unless a class is being defined, whose completeness the
 * wait was for.
 */
uint32_t SemanticAnalysis::postponed_body_key(const PostponedBody &b)
{
    if (b.function)
        return index_of(b.function).index();
    if (b.member_definition || b.implicit)
        return index_of(b.c).index();
    return 0;
}

/* the indexes of the postponed bodies from index from on that may be f's
   (postponed_body_key f, f's enclosing class or none), in order */
void SemanticAnalysis::postponed_body_candidates(sema::Function f, size_t from,
                                                 OwnedArray<uint32_t> &out)
{
    out.clear();
    postponed_bodies_by_key.update(postponed_bodies, postponed_body_key);
    /* (a friend's defaulted comparison waits with its class's bodies) */
    uint32_t owner = 0;
    if (entity_table[entity_table[f].enclosing].kind !=
            Entity::Kind::ClassType &&
        function_of(f).defaulted_as_declared())
        owner = scope_of(defaulted_comparison_class(f)).index().index();
    uint32_t keys[4] = {f.index().index(),
                        entity_table[f].enclosing.index().index(), owner, 0};
    for (size_t k = 0; k < 4; k++) {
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

void SemanticAnalysis::analyse_postponed_body(sema::Function f)
{
    if (entity_table[f].definition)
        return;
    /* [class.mem]/7: a member function's body is a complete-class context,
       analysed once its class is complete; [temp.inst]/11, [impl.clang]: a
       static member function of a class template's specialization being
       instantiated is defined on demand from the template's definition
       (Highway's using LargerD = CappedTag<LargerT, MaxUnitLanes()>) */
    sema::Scope of = entity_table[f].enclosing;
    bool on_demand = !entity_table[f].nonstatic_member &&
                     entity_table[of].kind == Entity::Kind::ClassType &&
                     entity_table[of].instantiation;
    /* (a class's: a function of a namespace the class is in is no member
       of a class being defined) */
    for (sema::Scope d = scope_of(defining_class);
         !d.is_global() && !on_demand &&
         is_class_entity(entity_table[f].enclosing);
         d = entity_table[d].enclosing)
        if (d == entity_table[f].enclosing)
            return;
    /* (its body still among the class's, taken out and analysed now, as a
       placeholder return type's is) */
    if (on_demand && defining_bodies && defining_bodies_class &&
        of == defining_bodies_class.value()) {
        deduce_member_body_now(function_of(f));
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
    OwnedArray<uint32_t> specializing;
    instantiations_specializing(f, specializing);
    for (uint32_t i : specializing) {
        const InstantiationRecord &x = instantiations.at_index(i);
        if (x.defined || x.defining)
            continue;
        /* [temp.point]/7, [impl.clang]: one an evaluated use queued for the
           end of the translation unit (its template had no definition
           there) is not instantiated by a constant evaluation: undefined
           until then (a generic lambda's call operator is: clang
           instantiates a constexpr call operator at its use) */
        if (x.pending && !entity_table[of].details().lambda)
            return;
        const FunctionTemplate &ft =
            function_templates[entity_table[x.template_entity].template_record];
        if (ft.definition)
            /* the outcome is kept on the instantiation record */
            (void)instantiate_definition(ft.declaration, i);
        return;
    }
    /* (C++26's later points of instantiation are not followed) */
    bool later_points =
        tokens.files.behavior.edition < StandardEdition::Cplusplus26;
    OwnedArray<uint32_t> candidates;
    size_t next = 0;
    if (later_points)
        postponed_body_candidates(f, 0, candidates);
    for (size_t k = 0; k < candidates.size() && !entity_table[f].definition;
         k++) {
        /* a member's definition outside its class template, waiting for a
           use: by name, until f has its body */
        size_t i = candidates[k];
        next = i + 1;
        const PostponedBody m = postponed_bodies[i];
        if (!m.c || !m.member_definition)
            continue;
        if (m.function) {
            if (m.function != f)
                continue;
        } else {
            const TemplateMemberDefinition o =
                template_member_definitions[m.member_definition - 1];
            if (instantiations.at_index(m.instantiation).specialization !=
                    entity_table[f].enclosing ||
                o.definition.is(SyntaxKind::SimpleDeclaration) || o.inner ||
                o.member_class)
                continue;
            TokenIndex name = member_definition_name(o);
            /* (a conversion function's has no name to compare) */
            uint32_t id = 0;
            if (name)
                id = member_definition_lookup_id(o, name);
            if (id && id != entity_table[f].name)
                continue;
        }
        entity_table[f].member_definition_needed = true;
        postponed_bodies[i].c = {};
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
        PostponedBody &b = postponed_bodies[i];
        if (!b.c || b.member_definition)
            continue;
        if (b.implicit) {
            /* (a friend's defaulted comparison is of the class that names
               it, not of the namespace it is in) */
            sema::Scope owner = entity_table[f].enclosing;
            if (entity_table[owner].kind != Entity::Kind::ClassType &&
                function_of(f).defaulted_as_declared())
                owner = scope_of(defaulted_comparison_class(f));
            if (index_of(b.c) != owner ||
                !(entity_table[f].implicit ||
                  function_of(f).defaulted_as_declared()))
                continue;
            const PostponedBody taken = b;
            b.c = {};
            InstantiationContext context;
            enter_instantiation(context, taken.scope.value(),
                                taken.declaration);
            (void)implicit_definitions(class_of(index_of(taken.c)), taken.body);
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
        for (sema::Scope d = scope_of(defining_class);
             !d.is_global() && !on_demand; d = entity_table[d].enclosing)
            if (d == index_of(b.c))
                still_defining = true;
        if (still_defining)
            continue;
        const PostponedBody taken = b;
        b.c = {};
        if (taken.function)
            entity_table[taken.function].member_body_deferred = false;
        InstantiationContext context;
        enter_instantiation(context, taken.scope.value(), taken.declaration);
        /* the outcome is kept on the member (defined, unsupported_body) */
        (void)instantiated_member_body(class_of(index_of(taken.c)), taken.body);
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
Constness SemanticAnalysis::placement_target(const ConstantEvaluation &state,
                                             const ConstantValue &where,
                                             SemanticIndex argument,
                                             QualifiedType made) const
{
    const sema::Scope scope = scope_at(index_of(state.function))
                                  .innermost_namespace()
                                  .outside_inline_namespaces();
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus26 &&
        !scope.std_namespace())
        return CONST_NOT_CONSTANT_NOTE(rule_note::placement_new_before_cxx26);
    if (!where.count)
        return CONST_NOT_CONSTANT_RULE;
    if (!state.potential) {
        uint32_t root = where.first;
        uint64_t offset = 0;
        bool has_root = !(where.first & element_place) &&
                        where.first < state.objects.size();
        if (!has_root && (where.first & element_place))
            has_root = place_in_object(state, where.first, root, offset) &&
                       root < state.objects.size();
        if (has_root &&
            (state.objects[root].freed || state.objects[root].outside ||
             state.objects[root].mutable_temporary ||
             state.objects[root].const_temporary ||
             (state.objects[root].inactive_union &&
              !(state.objects[root].part_of & element_place) &&
              state.objects[root].part_of < state.objects.size() &&
              state.objects[state.objects[root].part_of].inactive_union)))
            return CONST_NOT_CONSTANT_RULE;
    }
    /* the object's type: the pointer's before its conversions to void *
       (static_cast<void *>(&i)) or of its cv-qualifiers ((int *)&a) */
    while (semantics[argument].kind == SemanticNode::Kind::Conversion &&
           semantics[argument].as<SemanticNode::Kind::Conversion>().operand()) {
        const struct Type &to =
            type_table[semantics[argument].type.unqualified()];
        const struct Type &from =
            type_table[semantics[semantics[argument]
                                     .as<SemanticNode::Kind::Conversion>()
                                     .operand()]
                           .type.unqualified()];
        if (to.kind != Type::Kind::Pointer ||
            from.kind != Type::Kind::Pointer ||
            (fundamental_of(to.operand) != FundamentalType::Void &&
             to.operand.unqualified() != from.operand.unqualified()))
            break;
        argument =
            semantics[argument].as<SemanticNode::Kind::Conversion>().operand();
    }
    const struct Type &pointer =
        type_table[semantics[argument].type.unqualified()];
    QualifiedType target;
    bool target_const = false;
    if (pointer.kind == Type::Kind::Pointer &&
        fundamental_of(pointer.operand) != FundamentalType::Void) {
        target = pointer.operand;
        target_const = cv_of(type_table, target).has(cv_const);
    } else if (!state.potential && !(where.first & element_place) &&
               where.first < state.objects.size() &&
               !state.objects[where.first].raw &&
               (state.objects[where.first].entity ||
                state.objects[where.first].allocated_type.unqualified() ||
                (state.objects[where.first].inactive_union &&
                 state.objects[where.first].part_key))) {
        const auto &o = state.objects[where.first];
        if (o.entity)
            target = entity_table[o.entity.value()].type;
        else if (o.inactive_union && o.part_key)
            target = entity_table[part_entity(o.part_key).value()].type;
        else
            target = o.allocated_type;
        target = referenced_type(target);
        target_const = o.read_only || cv_of(type_table, target).has(cv_const);
    } else if (!state.potential && (where.first & element_place) &&
               !where.offset) {
        uint32_t parent = 0;
        ConstantValue held;
        if (!place_container(state, where.first, parent, held) ||
            held.kind != ConstantValue::Kind::UnionObject || !held.member)
            return CONST_UNKNOWN;
        const sema::Field member = held.member.value();
        target = entity_table[member].type;
        target_const = place_read_only(state, where.first) ||
                       cv_of(type_table, target).has(cv_const);
    } else {
        return CONST_UNKNOWN;
    }
    if (target.unqualified() != made.unqualified())
        return CONST_NOT_CONSTANT_NOTE(rule_note::placement_new_changes_type);
    /* [expr.const]/5.16: a const object is not modified (a mutable member
       of one is not const) */
    if (target_const)
        return CONST_NOT_CONSTANT_NOTE(rule_note::modify_const_object);
    return Constness::Constant;
}

uint32_t SemanticAnalysis::heap_array_owner(const ConstantEvaluation &state,
                                            const ConstantValue &p) const
{
    if (p.kind != ConstantValue::Kind::Pointer || !p.count || p.offset)
        return ~0u;
    if (!(p.first & element_place)) {
        if (p.first < state.objects.size() && state.objects[p.first].heap &&
            state.objects[p.first].heap_array)
            return p.first;
        return ~0u;
    }
    /* [expr.delete]/2: the pointer to the first element new gave, not
       another element place whose base happens to be the same */
    if ((p.first & ~element_place) != p.base)
        return ~0u;
    for (size_t i = 0; i < state.objects.size(); i++) {
        const auto &o = state.objects[i];
        if (o.heap && o.heap_array &&
            o.value.kind == ConstantValue::Kind::Array &&
            o.value.first == p.base && o.value.count)
            return static_cast<uint32_t>(i);
    }
    return ~0u;
}

uint32_t SemanticAnalysis::allocation_owner(const ConstantEvaluation &state,
                                            const ConstantValue &p) const
{
    if (p.kind != ConstantValue::Kind::Pointer || !p.count)
        return ~0u;
    if (!(p.first & element_place)) {
        if (p.first < state.objects.size() && state.objects[p.first].raw)
            return p.first;
        return ~0u;
    }
    for (size_t i = 0; i < state.objects.size(); i++) {
        const auto &o = state.objects[i];
        if (o.raw && o.value.kind == ConstantValue::Kind::Array &&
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
Constness SemanticAnalysis::evaluate_allocation_call(
    ConstantEvaluation &state, sema::FunctionOrVariable called,
    const SemanticNode &call, ConstantValue &v, bool &handled)
{
    handled = false;
    const Entity &e = entity_table[called];
    if (e.kind != Entity::Kind::Function || !e.enclosing.is_global() ||
        !e.operator_function)
        return Constness::Unknown;
    const AllocationFunction kind = e.details().allocation;
    if ((kind != AllocationFunction::New &&
         kind != AllocationFunction::Delete) ||
        call.as<SemanticNode::Kind::Call>().object() ||
        call.as<SemanticNode::Kind::Call>().arguments_count() != 1)
        return Constness::Unknown;
    /* [expr.const]/5.18 (clang: "cannot allocate untyped memory in a
       constant expression"): only std::allocator<T>::allocate may call the
       allocation function, ::deallocate the deallocation function */
    {
        const Entity &caller = entity_table[state.function];
        const char *wanted = "allocate";
        if (kind == AllocationFunction::Delete)
            wanted = "deallocate";
        if (!state.function || !named(state.function.value(), wanted) ||
            caller.enclosing.is_global() ||
            !named(specialized_template(caller.enclosing).value(),
                   "allocator")) {
            /* (a potential evaluation of a constexpr function's body does
               not decide it) */
            if (state.potential)
                return Constness::Unknown;
            handled = true;
            return CONST_NOT_CONSTANT_RULE;
        }
    }
    handled = true;
    ConstantValue argument;
    Constness c = evaluate_node(
        state,
        semantics.nodes(
            call.as<SemanticNode::Kind::Call>().arguments_first())[0],
        argument);
    if (c != Constness::Constant)
        return c;
    if (kind == AllocationFunction::New) {
        if (argument.kind != ConstantValue::Kind::Integer)
            return CONST_UNKNOWN;
        if (argument.integer > (1u << 24)) {
            if (!state.potential)
                return CONST_NOT_CONSTANT_RULE;
            return CONST_UNKNOWN;
        }
        ConstantEvaluation::Object o;
        o.heap = true;
        o.raw = true;
        o.raw_bytes = static_cast<uint64_t>(argument.integer);
        auto place = state.objects.size();
        append_object(state, o);
        pin_objects(state);
        state.heap_live++;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        v.count = 1;
        v.first = place;
        v.stamp = state.objects[place].serial;
        return Constness::Constant;
    }
    /* delete: the null pointer is no operation ([expr.delete]/7) */
    v = ConstantValue();
    if (argument.kind != ConstantValue::Kind::Pointer)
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
    return Constness::Constant;
}

Constness SemanticAnalysis::cast_allocation(ConstantEvaluation &state,
                                            QualifiedType to, ConstantValue &v)
{
    if (v.kind != ConstantValue::Kind::Pointer || !v.count)
        return CONST_NOT_CONSTANT_RULE;
    uint32_t owner = allocation_owner(state, v);
    if (owner == ~0u)
        return CONST_NOT_CONSTANT_RULE;
    ConstantEvaluation::Object &o = state.objects[owner];
    /* (the pointer to an element, cast back from void*: the same one) */
    if (o.value.kind == ConstantValue::Kind::Array || (v.first & element_place))
        return Constness::Constant;
    const uint64_t size = size_of_type(to);
    if (!size || o.raw_bytes % size)
        return CONST_NOT_CONSTANT_RULE;
    const auto n = static_cast<uint32_t>(o.raw_bytes / size);
    ConstantValue array;
    array.kind = ConstantValue::Kind::Array;
    array.first = state.elements.size();
    array.count = n;
    for (uint32_t i = 0; i < n; i++) {
        state.elements.append(ConstantValue());
        state.element_read_only.append(0);
    }
    pin_objects(state);
    state.objects[owner].value = array;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
    v.count = 1;
    v.base = array.first;
    v.extent = n;
    v.offset = 0;
    v.first = element_place | array.first;
    return Constness::Constant;
}

/* [impl.clang] clang's __builtin_memmove and __builtin_memcpy
   (Builtins.td, constexpr): "copy n bytes" from the objects the second
   pointer designates to those of the first, in a constant evaluation when
   the pointers designate elements of arrays of one scalar type and n is a
   whole number of them ([expr.const]/5.7: otherwise the bytes are not those
   of the elements, not decided here).  An element read must have a value
   and an element written must be modifiable ([expr.const]/5.16).  The
   result is the first pointer. */
Constness SemanticAnalysis::evaluate_memory_copy(ConstantEvaluation &state,
                                                 const SemanticNode &call,
                                                 ConstantValue &v)
{
    NodeList items =
        semantics.nodes(call.as<SemanticNode::Kind::Call>().arguments_first());
    /* the argument types before their conversion to void * */
    SemanticIndex operand[2] = {items[0], items[1]};
    for (SemanticIndex &n : operand)
        while (semantics[n].kind == SemanticNode::Kind::Conversion &&
               type_table[semantics[n].type.unqualified()].kind ==
                   Type::Kind::Pointer &&
               fundamental_of(
                   type_table[semantics[n].type.unqualified()].operand) ==
                   FundamentalType::Void)
            n = semantics[n].as<SemanticNode::Kind::Conversion>().operand();
    const struct Type to = type_table[semantics[operand[0]].type.unqualified()];
    const struct Type from =
        type_table[semantics[operand[1]].type.unqualified()];
    if (to.kind != Type::Kind::Pointer || from.kind != Type::Kind::Pointer ||
        to.operand.unqualified() != from.operand.unqualified() ||
        evaluated_type(to.operand) == FundamentalType::None)
        return CONST_UNKNOWN;
    const uint64_t size = size_of_type(to.operand);
    ConstantValue d, s, bytes;
    Constness c = evaluate_node(state, items[0], d);
    if (c != Constness::Constant)
        return c;
    c = evaluate_node(state, items[1], s);
    if (c != Constness::Constant)
        return c;
    c = evaluate_node(state, items[2], bytes);
    if (c != Constness::Constant)
        return c;
    if (!size || d.kind != ConstantValue::Kind::Pointer ||
        s.kind != ConstantValue::Kind::Pointer ||
        bytes.kind != ConstantValue::Kind::Integer ||
        bytes.integer % size != 0 || bytes.integer / size > 1u << 20)
        return CONST_UNKNOWN;
    const auto n = static_cast<uint32_t>(bytes.integer / size);
    /* (copied through a buffer: the ranges may overlap, memmove) */
    OwnedArray<ConstantValue> held;
    for (uint32_t i = 0; i < n; i++) {
        ConstantValue at;
        uint32_t place = 0;
        c = offset_pointer(s, i, at);
        if (c == Constness::Constant)
            c = pointed_place(state, at, place);
        if (c != Constness::Constant)
            return c;
        const ConstantValue &e = place_value(state, place);
        if (e.kind == ConstantValue::Kind::None ||
            e.kind == ConstantValue::Kind::Array ||
            e.kind == ConstantValue::Kind::ClassObject ||
            e.kind == ConstantValue::Kind::UnionObject)
            return CONST_UNKNOWN;
        held.append(e);
    }
    for (uint32_t i = 0; i < n; i++) {
        ConstantValue at;
        uint32_t place = 0;
        c = offset_pointer(d, i, at);
        if (c == Constness::Constant)
            c = pointed_place(state, at, place);
        if (c != Constness::Constant)
            return c;
        if (place_unmodifiable(state, place))
            return CONST_NOT_CONSTANT_RULE;
        assign_value(state, place, held[i]);
    }
    v = d;
    return Constness::Constant;
}

Constness SemanticAnalysis::evaluate_invocation(
    ConstantEvaluation &state, sema::Declared f, const ConstantValue &self,
    uint32_t first, uint32_t count, bool &returned, ConstantValue &result)
{
    if (state.depth >= constexpr_invocation_limit) {
        if (!state.potential)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_UNKNOWN;
    }
    /* [class.compare.default]/3: a defaulted comparison of a class
       template's specialization has its body made when it is used: now,
       before it is read (the analysis moves the entities) */
    if (!entity_table[f].definition && entity_table[f].operator_function &&
        function_of(f).defaulted_as_declared())
        analyse_postponed_body(function_of(f));
    /* [class.dtor]/7, [class.copy.ctor]/12: an implicitly declared special
       member of a class template's specialization is defined when it is
       odr-used, here by the evaluation (a vector's layout destroyed) */
    if (!entity_table[f].definition && entity_table[f].implicit)
        analyse_postponed_body(function_of(f));
    const Entity &e = entity_table[f];
    if (e.kind != Entity::Kind::Function)
        return CONST_UNKNOWN;
    /* [expr.prim.lambda.closure]/4: a closure's function call operator
       (a generic lambda's specialization of it too) is a constexpr
       function "if it satisfies the requirements for a constexpr
       function": evaluated, and not a constant expression where its body
       is not one */
    bool call_operator = false;
    if (!e.enclosing.is_global() &&
        entity_table[e.enclosing].details().lambda) {
        Optional<sema::Declared> declared =
            declared_or_none(entity_table[e.enclosing].details().call_operator);
        /* (before C++17 no lambda's is constexpr) */
        call_operator =
            (declared == sema::Declared(f) ||
             (e.instantiation &&
              as_declared(instantiations[e.instantiation].template_entity) ==
                  declared)) &&
            tokens.files.behavior.edition >= StandardEdition::Cplusplus17;
    }
    /* [expr.prim.lambda.closure]/7, /10: the function F whose address
       the conversion function returns (__invoke, the closure's static
       member function) "is a constexpr function if the function call
       operator is": its body, the call operator's call, is evaluated and
       is not a constant expression where the call operator's is not */
    bool invoker =
        !e.enclosing.is_global() &&
        entity_table[e.enclosing].details().lambda && !call_operator &&
        !e.nonstatic_member && !e.implicit &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17;
    bool implicit_constexpr =
        call_operator || invoker ||
        (e.implicit && e.definition &&
         tokens.files.behavior.edition >= StandardEdition::Cplusplus11);
    if (!state.potential && entity_table[f].details().invalid_body) {
        invalid_specialization_called = true;
        return CONST_NOT_CONSTANT_RULE;
    }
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
        /* [impl.clang] before C++11 there is no constexpr: no implicitly
           declared special member is one */
        if (e.implicit &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus11)
            return CONST_NOT_CONSTANT_RULE;
        if (e.implicit)
            return CONST_UNKNOWN;
        /* [class.compare.default]/3: a defaulted comparison of a class
           template's specialization, whose body waits for its use, is
           constexpr if it is constexpr-compatible, not decided yet */
        if (!e.definition && e.operator_function &&
            function_of(f).defaulted_as_declared() &&
            (e.name == operator_name(PreprocessingOpOrPunc::EqualEqual) ||
             e.name == operator_name(PreprocessingOpOrPunc::Spaceship)))
            return CONST_UNKNOWN;
        /* [expr.prim.lambda.closure]/4: a closure's function call operator
           is constexpr if it satisfies those rules, not decided yet; its
           conversion function and the function it returns (/11) too */
        if (!e.enclosing.is_global() &&
            entity_table[e.enclosing].details().lambda &&
            tokens.files.behavior.edition >= StandardEdition::Cplusplus17)
            return CONST_UNKNOWN;
        /* [impl.clang] in a body checked for a potential constant
           expression, the arguments come first: one that needs a
           parameter's value ends the evaluation before the call is
           reached (/6 of [dcl.constexpr] is then not diagnosed) */
        if (state.potential) {
            size_t objects = state.objects.size();
            size_t elements = state.elements.size();
            Constness evaluated = Constness::Constant;
            for (uint32_t i = 0; i < count && evaluated == Constness::Constant;
                 i++) {
                ConstantValue value;
                evaluated =
                    evaluate_node(state, semantics.nodes(first)[i], value);
            }
            restore(state, objects,
                    kept_elements(state, elements, returned, result));
            if (evaluated != Constness::Constant)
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
            LanguageFeature::ConstexprWithoutConstantResult)) {
        TypeIndex ft = e.type.unqualified();
        CheckedSpan<const QualifiedType> parameters = type_table.parameters(ft);
        bool literal =
            literal_type(type_table[ft].operand) != Constness::NotConstant;
        for (uint32_t i = 0; i < type_table[ft].parameter_count; i++)
            if (literal_type(parameters[i]) == Constness::NotConstant)
                literal = false;
        if (!literal)
            return CONST_NOT_CONSTANT_RULE;
    }
    /* an implicitly-declared default constructor's default member initializers
       with a location builtin were folded at the wrong place; an explicitly
       defaulted one (S() = default;) is folded at its declaration */
    Optional<sema::Class> owner = e.enclosing.as_class();
    if (e.implicit && !e.defaulted && owner) {
        for (sema::Field member_index : owner->members())
            if (entity_table[member_index].initializer_located)
                return CONST_UNKNOWN;
    }
    /* analysing a postponed body makes entities, which moves entity_table:
       `e` is not read after it */
    bool nonnull_all = e.gnu_flags.has(GnuFlag::NonnullAll);
    bool nonnull = nonnull_all || e.gnu_flags.has(GnuFlag::Nonnull);
    uint64_t nonnull_mask = e.details().nonnull_mask;
    uint32_t nonnull_offset = 0;
    if (self.kind == ConstantValue::Kind::Pointer || state.deferred_self)
        nonnull_offset = 1;
    analyse_postponed_body(function_of(f));
    SemanticIndex body = entity_table[f].definition;
    /* ... which until C++23 it does not where its body defines a variable
       of non-literal type, executed or not ([dcl.constexpr]/3.5.3) */
    if (call_operator && !entity_table[f].constexpr_ && body &&
        semantics[body].kind == SemanticNode::Kind::FunctionBody &&
        !tokens.files.behavior.has(
            LanguageFeature::NonLiteralConstexprVariables) &&
        non_literal_variable(
            semantics[body].as<SemanticNode::Kind::FunctionBody>().block()))
        return CONST_NOT_CONSTANT_NOTE(rule_note::call_non_constexpr_function);
    uint32_t with_this = 0;
    SemanticIndex deferred_self = state.deferred_self;
    bool reversed = state.reversed_operands;
    state.deferred_self = {};
    state.reversed_operands = false;
    if (self.kind == ConstantValue::Kind::Pointer || deferred_self)
        with_this = 1;
    /* [expr.call]/12: the arguments of an ellipsis are evaluated and bind no
       parameter */
    const struct Type &called = type_table[entity_table[f].type.unqualified()];
    uint32_t bound = count;
    if (called.kind == Type::Kind::Function && called.variadic &&
        count > called.parameter_count)
        bound = called.parameter_count;
    if (!body || semantics[body].kind != SemanticNode::Kind::FunctionBody ||
        semantics[body].evaluation == Constness::NotConstant ||
        semantics[body]
                .as<SemanticNode::Kind::FunctionBody>()
                .parameters_count() != bound + with_this ||
        (state.defined_before && semantics[body].at > state.defined_before)) {
        if (entity_table[f].details().held_because[0])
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
            const InstantiationRecord &made =
                instantiations[entity_table[f].instantiation];
            /* (a template declared constexpr: a lambda's call operator,
               constexpr when it can be, is instantiated at its use by
               clang, which vcc does not do yet) */
            if (made.pending && !made.defined && !made.defining &&
                entity_table[made.template_entity].constexpr_)
                return CONST_NOT_CONSTANT_NOTE(rule_note::undefined_function);
        }
        /* [expr.const]/5.3: a member function defined in-class whose class is
           still being defined has its body postponed, so it is undefined here */
        if (!body && !state.potential && !entity_table[f].definition &&
            !entity_table[f].details().held_because[0] &&
            is_class_entity(entity_table[f].enclosing)) {
            for (sema::Scope d = scope_of(defining_class); !d.is_global();
                 d = entity_table[d].enclosing)
                if (d == entity_table[f].enclosing)
                    return CONST_NOT_CONSTANT_NOTE(
                        rule_note::undefined_function);
        }
        /* [expr.const]/5.3: "an invocation of an undefined constexpr
           function": declared, with no definition anywhere yet (not a
           template's specialization, not one whose body failed analysis) */
        if (!body && !state.potential && !entity_table[f].defined &&
            !entity_table[f].definition && !entity_table[f].implicit &&
            !entity_table[f].instantiation &&
            !entity_table[f].details().held_because[0] &&
            !entity_table[f].gnu_flags)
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
    auto items = [&](uint32_t i) { return semantics.nodes(first)[i]; };
    uint32_t parameter_list = semantics[body]
                                  .as<SemanticNode::Kind::FunctionBody>()
                                  .parameters_first();
    auto parameters = [&](uint32_t i) {
        return semantics.items(parameter_list)[i];
    };
    /* the arguments first: a temporary one materializes (bound to a
       reference parameter) is the caller's, and lives until the end of
       the full-expression containing the call ([class.temporary]/6.9), so
       a reference the call returns to it can be read there */
    OwnedArray<ConstantValue> values;
    values.resize(count);
    Constness arguments = Constness::Constant;
    for (uint32_t k = 0; k < count; k++) {
        uint32_t i = k;
        if (reversed)
            i = count - 1 - k;
        ConstantValue value;
        Constness c = evaluate_node(state, items(i), value);
        if (c == Constness::Unknown && state.potential)
            arguments = c;
        else if (c != Constness::Constant) {
            restore(state, before_arguments,
                    kept_elements(state, before_argument_elements, returned,
                                  result));
            return c;
        }
        /* clang: "null passed to a callee that requires a non-null
           argument" is not a constant expression; which argument the
           attribute names is not modelled */
        else if (nonnull && value.kind == ConstantValue::Kind::Pointer &&
                 !value.count) {
            bool required = nonnull_all;
            if (!required && nonnull_mask) {
                uint32_t pos = i + nonnull_offset;
                if (pos < 64 && (nonnull_mask & (uint64_t{1} << pos)))
                    required = true;
            }
            if (required || !nonnull_mask) {
                restore(state, before_arguments,
                        kept_elements(state, before_argument_elements, returned,
                                      result));
                if (required && !state.potential)
                    return CONST_NOT_CONSTANT_RULE;
                return CONST_UNKNOWN;
            }
        }
        values[i] = value;
    }
    /* (the object expression after the argument: [class.this]/1's this) */
    ConstantValue self_value = self;
    if (deferred_self) {
        bool outer_call_object = state.member_call_object;
        state.member_call_object = true;
        Constness c = evaluate_node(state, deferred_self, self_value);
        state.member_call_object = outer_call_object;
        if (c == Constness::Constant &&
            (self_value.kind != ConstantValue::Kind::Pointer ||
             !self_value.count ||
             (self_value.extent && self_value.offset >= self_value.extent)))
            c = CONST_UNKNOWN;
        if (c != Constness::Constant) {
            restore(state, before_arguments,
                    kept_elements(state, before_argument_elements, returned,
                                  result));
            return c;
        }
    }
    size_t saved = state.objects.size();
    size_t saved_elements = state.elements.size();
    if (with_this) {
        ConstantEvaluation::Object o;
        o.entity = declared_in_field(parameters(0));
        o.frame = frame;
        o.value = self_value;
        append_object(state, o);
    }
    for (uint32_t i = 0; i < bound && arguments == Constness::Constant; i++) {
        ConstantEvaluation::Object o;
        o.value = values[i];
        o.entity = declared_in_field(parameters(i + with_this));
        o.frame = frame;
        append_object(state, o);
        /* [expr.call]/8: a parameter of a class type with a destructor is
           destroyed when the function returns (the order of the
           parameters' destruction is reverse of their making) */
        QualifiedType destroyed;
        QualifiedType declared = signature(f).parameters()[i];
        if (element_destructor(declared, destroyed))
            add_destroyed(state, declared);
    }
    if (arguments != Constness::Constant) {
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
    Optional<sema::Function> caller_function = state.function;
    state.function = function_or_none(f);
    /* (the body's own default arguments have their own call sites) */
    TokenIndex caller_call_site = state.call_site_at;
    Optional<sema::Declared> caller_call_site_function =
        state.call_site_function;
    state.call_site_at = {};
    state.call_site_function = {};
    /* [class.cdtor]/4: the object whose constructor or destructor runs */
    bool constructs = false;
    if ((entity_table[f].special == Entity::SpecialMember::Constructor ||
         entity_table[f].special == Entity::SpecialMember::Destructor) &&
        self_value.kind == ConstantValue::Kind::Pointer && self_value.count) {
        uint32_t running = 0;
        if (pointed_place(state, self_value, running) == Constness::Constant) {
            ConstantEvaluation::Construction made;
            made.place = running;
            /* (a destructor's object is of its class from the start) */
            made.typed =
                entity_table[f].special == Entity::SpecialMember::Destructor;
            state.constructing.append(made);
            constructs = true;
        }
    }
    /* [class.base.init]/13: a constructor's member initializations, then
       its compound-statement */
    Constness c = Constness::Constant;
    if (semantics[body]
            .as<SemanticNode::Kind::FunctionBody>()
            .member_initializers())
        c = evaluate_statement(state,
                               semantics[body]
                                   .as<SemanticNode::Kind::FunctionBody>()
                                   .member_initializers(),
                               returned, result);
    if (c == Constness::Constant)
        c = evaluate_statement(
            state,
            semantics[body].as<SemanticNode::Kind::FunctionBody>().block(),
            returned, result);
    /* [class.dtor]/9: after a destructor's body, the destructors of its
       members and bases (the body's list of them) */
    if (c == Constness::Constant &&
        semantics[body].as<SemanticNode::Kind::FunctionBody>().destructions()) {
        bool destructions_returned = false;
        ConstantValue discarded;
        c = evaluate_statement(state,
                               semantics[body]
                                   .as<SemanticNode::Kind::FunctionBody>()
                                   .destructions(),
                               destructions_returned, discarded);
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
    if (is_object_value(result) || result.kind == ConstantValue::Kind::Array)
        saved_elements = state.elements.size();
    return leave_scope(state, saved, saved_elements, returned, result, c);
}

/* [class.default.ctor]/4, for a class c without members: whether
   default-initializing its base class subobjects does nothing a constant
   initialization would have to show.  A user-declared default constructor
   does only if it is a constexpr one of an empty class */
bool SemanticAnalysis::bases_construct_nothing(sema::Class c) const
{
    OwnedArray<sema::Class> classes;
    subobject_classes(c, classes);
    for (sema::Class k : classes) {
        const Entity &x = entity_table[k];
        if (x.details().constructor_template ||
            x.details().constructor_templates)
            return false;
        for (sema::Field member : k.members())
            if (entity_table[member].details().default_initializer)
                return false;
        bool provided = false;
        for (sema::Function f : constructors_of(x)) {
            const Entity &constructor = entity_table[f];
            const struct Type &t = type_table[constructor.type.unqualified()];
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
Constness SemanticAnalysis::evaluate_construct(ConstantEvaluation &state,
                                               SemanticIndex node,
                                               uint32_t place)
{
    const SemanticNode x = semantics[node];
    const sema::Declared k_handle = x.declared_b();
    const Entity &k = k_handle.entity();
    Optional<sema::Class> c_entity =
        evaluated_class(entity_table[k.enclosing].type);
    if (c_entity)
        place = empty_base_target(state, entity_table[c_entity.value()].type,
                                  place);
    /* (an inheriting constructor has its own definition, invoked as any;
       one defined only when odr-used, not yet, is defined now: a class
       template's member class's, Exponent(int) from using UP::UP in
       llvm-libc's FPStorage<T>) */
    if (k.implicit && k.details().inherited_constructor && !k.definition)
        analyse_postponed_body(x.function_b());
    if (k.implicit && !k.details().inherited_constructor) {
        /* [class.default.ctor]/4: the implicit default constructor of a
           class with no members does nothing where its bases' do; one with a
           synthesized definition (default member initializers) is evaluated
           below ([class.default.ctor]/4) */
        if (!x.as<SemanticNode::Kind::Construct>().arguments_count()) {
            if (c_entity && !entity_table[c_entity.value()].member_count &&
                bases_construct_nothing(c_entity.value()))
                return Constness::Constant;
            if (!k.definition && c_entity)
                analyse_postponed_body(x.function_b());
            if (!x.declared_b().entity().definition || !c_entity) {
                /* [expr.const]/5.3: an implicit default constructor of a class
                   still being defined is undefined here */
                if (!state.potential && !x.declared_b().entity().definition &&
                    !x.declared_b().entity().details().held_because[0]) {
                    const sema::Class ctor_class =
                        x.declared_b().entity().enclosing.to_class();
                    if (initialized_member &&
                        entity_table[initialized_member].enclosing ==
                            ctor_class)
                        return CONST_NOT_CONSTANT_NOTE(
                            rule_note::undefined_function);
                    for (sema::Scope d = scope_of(defining_class);
                         !d.is_global(); d = entity_table[d].enclosing)
                        if (d == ctor_class)
                            return CONST_NOT_CONSTANT_NOTE(
                                rule_note::undefined_function);
                }
                return CONST_UNKNOWN;
            }
        } else {
            if (x.as<SemanticNode::Kind::Construct>().arguments_count() != 1 ||
                !c_entity ||
                !copy_or_move_constructor(c_entity.value(), x.function_b()))
                return CONST_UNKNOWN;
            SemanticIndex argument = semantics.nodes(
                x.as<SemanticNode::Kind::Construct>().arguments_first())[0];
            if (semantics[argument].kind != SemanticNode::Kind::BindReference)
                return CONST_UNKNOWN;
            uint32_t from = 0;
            Constness c =
                evaluate_object(state,
                                semantics[argument]
                                    .as<SemanticNode::Kind::BindReference>()
                                    .operand(),
                                from);
            if (c != Constness::Constant)
                return c;
            ConstantValue v = place_value(state, from);
            if (!is_object_value(v)) {
                /* [expr.const]/5.8, [class.copy.ctor]/14: copying a non-empty
                   class object whose lifetime began outside the evaluation
                   reads its non-static data members */
                if (!(from & element_place) && from < state.objects.size() &&
                    state.objects[from].opaque &&
                    (state.objects[from].outside ||
                     state.objects[from].unusable) &&
                    !empty_class(c_entity.value()) && !state.potential)
                    return CONST_NOT_CONSTANT_NOTE(
                        rule_note::read_non_constexpr_variable);
                return CONST_UNKNOWN;
            }
            if (!(from & element_place) && state.objects[from].read_only &&
                has_mutable_subobject(semantics[argument].type))
                return CONST_NOT_CONSTANT;
            ConstantValue copied = copy_value(state, v, false);
            place_value(state, place) = copied;
            return Constness::Constant;
        }
    }
    ConstantValue self;
    self.kind = ConstantValue::Kind::Pointer;
    self.first = place;
    self.count = 1;
    bool returned = false;
    ConstantValue result;
    /* [dcl.init]/8.2: the zeros of a value-initialization are kept by the
       implicit constructor's base and member constructions, not by a
       user-provided constructor's */
    bool saved = state.zeroed;
    if (x.as<SemanticNode::Kind::Construct>().zeroes_first())
        state.zeroed = true;
    else if (!x.declared_b().entity().implicit)
        state.zeroed = false;
    Constness c = evaluate_invocation(
        state, x.declared_b(), self,
        x.as<SemanticNode::Kind::Construct>().arguments_first(),
        x.as<SemanticNode::Kind::Construct>().arguments_count(), returned,
        result);
    state.zeroed = saved;
    return c;
}

Optional<const SemanticAnalysis::OrderingCategory &>
SemanticAnalysis::ordering_category_values(sema::Class category) const
{
    for (const auto &ordering_categorie : ordering_categories)
        if (ordering_categorie.category == category)
            return ordering_categorie;
    return none_value;
}

const SemanticAnalysis::OrderingCategory &
SemanticAnalysis::ordering_values(sema::Class category)
{
    Optional<const OrderingCategory &> known =
        ordering_category_values(category);
    if (known)
        return *known;
    OrderingCategory record;
    record.category = category;
    record.known = ordering_values_evaluated(category, record.values);
    ordering_categories.append(record);
    return ordering_categories[ordering_categories.size() - 1];
}

bool SemanticAnalysis::ordering_values_evaluated(sema::Class category,
                                                 int8_t (&values)[4])
{
    static std::array<const char *const, 4> names = {"less", "equivalent",
                                                     "greater", "unordered"};
    const Entity &c = entity_table[category];
    if (c.member_count != 1 ||
        evaluated_type(entity_table[class_members[c.first_member]].type) ==
            FundamentalType::None)
        return false;
    for (size_t i = 0; i < 4; i++) {
        LookupResult found = lookup_qualified(
            category,
            tokens.files.identifiers.intern(
                names[i], static_cast<uint32_t>(strlen(names[i]))) +
                1,
            LookupFilter::Any);
        /* (strong_ordering may define equal without equivalent) */
        if (!found.entity && i == 1)
            found = lookup_qualified(
                category, tokens.files.identifiers.intern("equal", 5) + 1,
                LookupFilter::Any);
        /* (a strong ordering has no unordered) */
        if (!found.entity && i == 3)
            continue;
        if (!found.entity || found.ambiguous)
            return false;
        const Entity &e = entity_table[found.entity];
        if (e.kind != Entity::Kind::Variable || !e.constexpr_ || !e.definition)
            return false;
        ConstantEvaluation state;
        ConstantEvaluation::Object o;
        append_object(state, o);
        Constness k =
            evaluate_initialization(state, e.type, e.definition, false, 0);
        const ConstantValue &v = state.objects[0].value;
        if (k != Constness::Constant ||
            v.kind != ConstantValue::Kind::ClassObject || v.count != 1 ||
            state.elements[v.first].kind != ConstantValue::Kind::Integer)
            return false;
        auto value =
            static_cast<common::Int128>(state.elements[v.first].integer);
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
Constness SemanticAnalysis::evaluate_spaceship(
    ConstantEvaluation &state, const SemanticNode &x, FundamentalType t,
    const ConstantValue &p, const ConstantValue &q, ConstantValue &v)
{
    if (type_table[x.type.unqualified()].kind != Type::Kind::ClassType)
        return CONST_UNKNOWN;
    const sema::Class category = class_of(x.type);
    const OrderingCategory &known = ordering_values(category);
    if (!known.known)
        return CONST_UNKNOWN;
    std::array<int64_t, 4> values;
    for (size_t i = 0; i < 4; i++)
        values[i] = known.values[i];
    static std::array<const PreprocessingOpOrPunc, 3> ops = {
        PreprocessingOpOrPunc::Less, PreprocessingOpOrPunc::EqualEqual,
        PreprocessingOpOrPunc::Greater};
    int64_t chosen = values[3];
    for (int i = 2; i >= 0; i--) {
        ConstantValue r;
        Constness c =
            evaluate_binary(static_cast<uint8_t>(ops[static_cast<size_t>(i)]),
                            t, t, FundamentalType::Int, p, q, r);
        if (c != Constness::Constant)
            return c;
        if (r.integer != 0)
            chosen = values[static_cast<size_t>(i)];
    }
    const Entity &k = entity_table[category];
    FundamentalType member =
        evaluated_type(entity_table[class_members[k.first_member]].type);
    v = ConstantValue();
    v.kind = ConstantValue::Kind::ClassObject;
    v.designator = category;
    v.first = state.elements.size();
    v.count = 1;
    state.elements.append(value_of(member, static_cast<uint64_t>(chosen)));
    state.element_read_only.append(0);
    return Constness::Constant;
}

Constness
SemanticAnalysis::evaluate_variable(QualifiedType t, SemanticIndex init,
                                    TokenIndex at, SemanticIndex &value,
                                    Optional<sema::Variable> variable_handle)
{
    value = {};
    ConstantEvaluation state;
    state.initialized_variable = as_declared(variable_handle);
    ConstantEvaluation::Object o;
    append_object(state, o);
    Constness c = evaluate_initialization(state, t, init, false, 0);
    if (c == Constness::Constant && state.heap_live)
        c = Constness::NotConstant;
    /* (a reference variable's own binding to a temporary extends the
       temporary's lifetime to the static variable's) */
    Type::Kind variable_kind = type_table[t.unqualified()].kind;
    if (c == Constness::Constant &&
        variable_kind != Type::Kind::LvalueReference &&
        variable_kind != Type::Kind::RvalueReference)
        c = permitted_result(state, state.objects[0].value);
    /* [expr.const]/11.2 (n4861 /11): a constant expression's value has no
       indeterminate part: a scalar member a constructor left uninitialized
       ([class.base.init]/9) */
    if (c == Constness::Constant &&
        has_indeterminate_member(state, state.objects[0].value))
        c = Constness::NotConstant;
    if (c == Constness::Constant &&
        (variable_kind == Type::Kind::LvalueReference ||
         variable_kind == Type::Kind::RvalueReference) &&
        state.objects[0].value.kind == ConstantValue::Kind::Pointer &&
        state.objects[0].value.count) {
        value = reference_tree(state, t, state.objects[0].value, at);
    } else if (c == Constness::Constant)
        value = value_tree(state, t, state.objects[0].value, at);
    /* [expr.const]/13.1: nor is a reference to an automatic object, or to
       a subobject of one (obj.*&C::i of a local obj) */
    if (c == Constness::Constant &&
        (variable_kind == Type::Kind::LvalueReference ||
         variable_kind == Type::Kind::RvalueReference) &&
        state.objects[0].value.kind == ConstantValue::Kind::Pointer &&
        state.objects[0].value.count) {
        uint32_t root = state.objects[0].value.first;
        uint64_t offset = 0;
        bool found = !(root & element_place);
        if (!found)
            found = place_in_object(state, root, root, offset);
        if (found && root < state.objects.size() &&
            state.objects[root].entity &&
            entity_table[state.objects[root].entity.value()].automatic)
            c = CONST_NOT_CONSTANT_RULE;
    }
    /* a member of a static object designated, and no data for it: lowering
       would have none either */
    if (c == Constness::Constant && !value)
        for (const auto &made : state.objects)
            if (made.static_part)
                return CONST_UNKNOWN;
    return c;
}

/* [expr.const]/13: a reference (a variable or a member) bound to an object
   of static storage duration, the pointer v: the binding to the object its
   address names */
SemanticIndex SemanticAnalysis::reference_tree(const ConstantEvaluation &state,
                                               QualifiedType t,
                                               const ConstantValue &v,
                                               TokenIndex at)
{
    QualifiedType referent = type_table[t.unqualified()].operand;
    QualifiedType address_type =
        QualifiedType::make(type_table.pointer_to(referent), cv_none);
    SemanticIndex address = pointer_tree(state, address_type, v, at);
    if (!address)
        return {};
    ExpressionMeaning lm;
    lm.type = referent;
    lm.category = ValueCategory::Lvalue;
    SemanticIndex object =
        expression_node(SemanticNode::Kind::Indirection, lm, at, address);
    SemanticIndex binding =
        expression_node(SemanticNode::Kind::BindReference, lm, at, object);
    binding = semantics.with(binding,
                             [&](SemanticNode &changed) { changed.type = t; });
    return binding;
}

/* whether the class object v has a named scalar non-static data member
   (or one of a member or base subobject) that holds no value */
bool SemanticAnalysis::has_indeterminate_member(const ConstantEvaluation &state,
                                                const ConstantValue &v) const
{
    if (v.kind != ConstantValue::Kind::ClassObject || !v.designator ||
        !is_class_entity(v.designator.value()))
        return false;
    const Entity &k = entity_table[v.designator.value()];
    for (uint32_t i = 0; i < v.count && i < k.member_count; i++) {
        if (v.first + i >= state.elements.size())
            return false;
        const ConstantValue &e = state.elements[v.first + i];
        const Entity &m = entity_table[class_members[k.first_member + i]];
        if (e.kind == ConstantValue::Kind::ClassObject) {
            if (has_indeterminate_member(state, e))
                return true;
            continue;
        }
        /* C++11's [dcl.constexpr]/4: a union-like class's constructor
           initializes one variant member of each anonymous union; an
           inherited constructor that does not leaves no constant (clang:
           a derived class's member not initialized).  C++14 (P0136R1's
           inheriting constructors) has no such rule for it */
        if (e.kind == ConstantValue::Kind::UnionObject && !e.member &&
            e.designator && is_class_entity(e.designator.value()) &&
            entity_table[e.designator.value()].member_count &&
            !tokens.files.behavior.has(LanguageFeature::RelaxedConstexpr))
            return true;
        if (e.kind != ConstantValue::Kind::None || !m.name ||
            m.base_subobject || m.bit_field)
            continue;
        Type::Kind mk = type_table[m.type.unqualified()].kind;
        if (mk == Type::Kind::Fundamental || mk == Type::Kind::Pointer ||
            mk == Type::Kind::Enumeration)
            return true;
    }
    return false;
}

/* [expr.const]/13 (/11 before C++23): "A constant expression is ... an
   expression whose result ... if it is a pointer, it points to an object
   with static storage duration, one past it, a function or is null": a
   pointer into this evaluation's own temporaries and locals is not one.
   Every other value is. */
Constness SemanticAnalysis::permitted_result(const ConstantEvaluation &state,
                                             const ConstantValue &v,
                                             bool reference) const
{
    if (v.kind == ConstantValue::Kind::Array || is_object_value(v)) {
        for (auto [i, element] :
             enumerate(state.elements.run(v.first, v.count))) {
            bool member_reference = false, extended = false;
            /* (a class with a constructor: a reference member of an
               aggregate bound to a temporary extends its lifetime to the
               object's, static for a variable, [class.temporary]/6) */
            if (v.kind == ConstantValue::Kind::ClassObject && v.designator &&
                i < entity_table[v.designator].member_count) {
                Type::Kind mk =
                    type_table
                        [entity_table[class_members[entity_table[v.designator]
                                                        .first_member +
                                                    i]]
                             .type.unqualified()]
                            .kind;
                member_reference = mk == Type::Kind::LvalueReference ||
                                   mk == Type::Kind::RvalueReference;
                extended = member_reference &&
                           is_aggregate(class_of(v.designator.value()));
            }
            /* (the temporary it extends is part of the result: its value
               a permitted result too, [expr.const]/13) */
            if (extended) {
                const ConstantValue &bound = element;
                if (bound.kind == ConstantValue::Kind::Pointer && bound.count &&
                    !(bound.first & element_place) &&
                    bound.first < state.objects.size() &&
                    state.objects[bound.first].temporary) {
                    Constness c = permitted_result(
                        state, state.objects[bound.first].value, false);
                    if (c != Constness::Constant)
                        return c;
                }
                continue;
            }
            Constness c = permitted_result(state, element, member_reference);
            if (c != Constness::Constant)
                return c;
        }
        return Constness::Constant;
    }
    if (v.kind != ConstantValue::Kind::Pointer || !v.count)
        return Constness::Constant;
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
            const ConstantEvaluation::Object &owner =
                state.objects[v.base - opaque_array_base];
            if (owner.frame ||
                (owner.entity && entity_table[owner.entity.value()].automatic))
                return CONST_NOT_CONSTANT;
            return Constness::Constant;
        }
        /* (one past the last element is a permitted result too) */
        bool one_past =
            v.extent && v.offset == v.extent && v.base != UINT32_MAX;
        if (index >= state.elements.size() && !one_past)
            return CONST_UNKNOWN;
        /* an element of a local constexpr array ([expr.const]/13.1: "the
           address of an object with ... automatic storage duration") */
        if (!state.local_arrays_gathered) {
            state.local_arrays_gathered = true;
            for (const ConstantEvaluation::Object &o : state.objects)
                if (o.entity && entity_table[o.entity.value()].automatic &&
                    o.value.kind == ConstantValue::Kind::Array)
                    state.local_arrays.append(
                        {.first = o.value.first, .count = o.value.count});
        }
        for (const ConstantEvaluation::ElementRun &r : state.local_arrays)
            if (index >= r.first && index < r.first + r.count)
                return CONST_NOT_CONSTANT_RULE;
        return Constness::Constant;
    }
    if (place >= state.objects.size()) {
        if (v.stamp)
            return CONST_NOT_CONSTANT_RULE;
        return CONST_UNKNOWN;
    }
    if (state.objects[place].frame || state.objects[place].unknown_referent)
        return CONST_NOT_CONSTANT_RULE;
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
        return Constness::Constant;
    /* (the object a prvalue's value initializes, `this` of an immediate
       constructor: the variable it is stored into is not known here) */
    if (place == 0 && !state.initialized_variable)
        return CONST_UNKNOWN;
    /* [ext:clang_source_location] __builtin_source_location()'s object
       is of static storage duration */
    if (state.objects[place].source_location ||
        (state.objects[place].extended_static && state.objects[place].tree) ||
        (state.objects[place].inactive_union && state.objects[place].tree))
        return Constness::Constant;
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
        entity_table[state.objects[place].entity.value()].automatic)
        return CONST_NOT_CONSTANT;
    /* [expr.const]/13: an object of static storage duration, not of thread
       storage duration */
    if (state.objects[place].entity &&
        entity_table[state.objects[place].entity.value()].c11_thread_local)
        return CONST_NOT_CONSTANT_RULE;
    return Constness::Constant;
}

/* [intro.object]/9: the address of an empty base class subobject of a
   static variable, which the evaluation designates by the variable itself:
   &variable converted along the one non-virtual path of bases to t's
   pointee class; 0 when there is none or the base is not empty */
SemanticIndex SemanticAnalysis::empty_base_pointer_tree(
    QualifiedType t, sema::Variable variable, SemanticIndex variable_node,
    TokenIndex at)
{
    const Entity &x = entity_table[variable];
    const struct Type &pointer = type_table[t.unqualified()];
    const struct Type &target = type_table[pointer.operand.unqualified()];
    const struct Type &whole = type_table[x.type.unqualified()];
    if (target.kind != Type::Kind::ClassType ||
        whole.kind != Type::Kind::ClassType ||
        !empty_class(class_of(pointer.operand)))
        return {};
    /* the base entities from the variable's class down to the target,
       found depth first; a second path makes it ambiguous */
    OwnedArray<sema::Base> path, found;
    int paths = 0;
    auto search = [&](auto &self, sema::Class walked_class) -> void {
        if (paths > 1)
            return;
        for (sema::Base b : walked_class.bases()) {
            sema::Scope bc = scope_at(b.cls());
            path.append(b);
            if (bc == target.entity) {
                paths++;
                if (!b.is_virtual() && paths == 1) {
                    found.resize(0);
                    for (sema::Base step : path)
                        found.append(step);
                }
            } else if (is_class_entity(bc)) {
                self(self, bc.to_class());
            }
            path.resize(path.size() - 1);
        }
    };
    search(search, class_of(whole.entity));
    if (paths != 1 || found.empty())
        return {};
    for (sema::Base step : found)
        if (entity_table[step].virtual_base)
            return {};
    ExpressionMeaning am;
    am.type = QualifiedType::make(type_table.pointer_to(x.type), cv_none);
    am.category = ValueCategory::Prvalue;
    am.evaluation = Constness::Unknown;
    SemanticIndex node =
        expression_node(SemanticNode::Kind::Address, am, at, variable_node);
    for (size_t i = 0; i < found.size(); i++) {
        if (i + 1 == found.size())
            am.type = t;
        else
            am.type = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    entity_table[found[i]].type.unqualified(),
                    pointer.operand.cv())),
                cv_none);
        node =
            expression_node(SemanticNode::Kind::Conversion, am, at, node,
                            found[i].number(), ConversionKind::DerivedToBase);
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
SemanticIndex SemanticAnalysis::pointer_tree(const ConstantEvaluation &state,
                                             QualifiedType t,
                                             const ConstantValue &v,
                                             TokenIndex at)
{
    ExpressionMeaning m;
    m.type = QualifiedType::make(t.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    const Optional<sema::PointerType> pointer = as_pointer_type(t);
    if (!pointer)
        return {};
    if (!v.count)
        return expression_node(SemanticNode::Kind::Zero, m, at);
    if (v.extent && v.base == UINT32_MAX)
        return {};
    QualifiedType pointee = pointer->pointee();
    const struct Type pointee_record = type_table[pointee.unqualified()];
    bool void_pointer = pointee_record.kind == Type::Kind::Fundamental &&
                        pointee_record.fundamental == FundamentalType::Void;
    auto entity_object = [&](sema::Declared e,
                             QualifiedType &type) -> SemanticIndex {
        const Entity &x = entity_table[e];
        if (x.kind != Entity::Kind::Variable || x.automatic ||
            x.nonstatic_member || x.gnu_flags.has(GnuFlag::Weak) ||
            x.c11_thread_local)
            return {};
        type = x.type;
        ExpressionMeaning em;
        em.type = x.type;
        em.category = ValueCategory::Lvalue;
        em.entity = e;
        return expression_node(SemanticNode::Kind::Entity, em, at,
                               e.index().index());
    };
    SemanticIndex base_node = {};
    QualifiedType base_type;
    uint32_t index = 0;
    if (!(v.first & element_place)) {
        /* a single object: the variable itself */
        if (v.first >= state.objects.size() || v.extent)
            return {};
        const ConstantEvaluation::Object &o = state.objects[v.first];
        /* a designated member of a static object: the tree of its address
           when it is a pointer of the type asked for, or converted to
           cv void* ([conv.ptr]/2) */
        if ((o.static_part || o.inactive_union) && o.tree) {
            if (semantics[o.tree].type.unqualified() == t.unqualified())
                return o.tree;
            /* [conv.qual]: the same pointee type, more cv-qualified (the
               designated member's address was made for the glvalue without
               its cv-qualification) */
            {
                const struct Type &held =
                    type_table[semantics[o.tree].type.unqualified()];
                if (held.kind == Type::Kind::Pointer &&
                    held.operand.unqualified() == pointee.unqualified())
                    return expression_node(SemanticNode::Kind::Conversion, m,
                                           at, o.tree, 0,
                                           ConversionKind::Pointer);
            }
            if (void_pointer)
                return expression_node(SemanticNode::Kind::Conversion, m, at,
                                       o.tree, 0, ConversionKind::Pointer);
        }
        /* [ext:clang_source_location] __builtin_source_location()'s
           object */
        if ((o.source_location || o.extended_static) && o.tree &&
            semantics[o.tree].type.unqualified() == t.unqualified())
            return o.tree;
        /* the variable under initialization: `this` in its constructor */
        if (initialized_static_object(state, v.first)) {
            base_node =
                entity_object(state.initialized_variable.value(), base_type);
            if (!base_node)
                return {};
            if (base_type.unqualified() != pointee.unqualified())
                return empty_base_pointer_tree(
                    t, variable_of(state.initialized_variable.value()),
                    base_node, at);
            return expression_node(SemanticNode::Kind::Address, m, at,
                                   base_node);
        }
        if (!o.entity || o.frame)
            return {};
        /* [conv.func]/1: a function's address (a lambda's __invoke, which
           no expression of the initializer names) */
        const Entity &named = entity_table[o.entity.value()];
        if (named.kind == Entity::Kind::Function) {
            /* [conv.fctptr]/1: a pointer to a noexcept function held as
               a pointer to function: the same address, converted */
            bool dropped_noexcept =
                named.type.unqualified() != pointee.unqualified() &&
                noexcept_function_pair(named.type, pointee);
            if (named.nonstatic_member ||
                (named.type.unqualified() != pointee.unqualified() &&
                 !dropped_noexcept))
                return {};
            ExpressionMeaning fm;
            fm.type = named.type;
            fm.category = ValueCategory::Lvalue;
            fm.entity = o.entity;
            SemanticIndex function = expression_node(
                SemanticNode::Kind::Entity, fm, at, o.entity->index().index());
            ExpressionMeaning pm = m;
            if (dropped_noexcept)
                pm.type = QualifiedType::make(type_table.pointer_to(named.type),
                                              cv_none);
            SemanticIndex address =
                expression_node(SemanticNode::Kind::Conversion, pm, at,
                                function, 0, ConversionKind::FunctionToPointer);
            if (!dropped_noexcept)
                return address;
            return expression_node(SemanticNode::Kind::Conversion, m, at,
                                   address, 0, ConversionKind::Pointer);
        }
        base_node = entity_object(o.entity.value(), base_type);
        if (!base_node)
            return {};
        if (base_type.unqualified() == pointee.unqualified()) {
            ExpressionMeaning am = m;
            return expression_node(SemanticNode::Kind::Address, am, at,
                                   base_node);
        }
        /* [conv.ptr]/2: a pointer to an object type converted to cv void* */
        if (void_pointer) {
            ExpressionMeaning am = m;
            am.type =
                QualifiedType::make(type_table.pointer_to(base_type), cv_none);
            SemanticIndex addr =
                expression_node(SemanticNode::Kind::Address, am, at, base_node);
            return expression_node(SemanticNode::Kind::Conversion, m, at, addr,
                                   0, ConversionKind::Pointer);
        }
        return {};
    }
    /* [expr.const]/13: a member (or a member's member) of a variable of
       static storage duration, its value known (a constexpr variable's
       VectorOf(kFields) through a constructor's parameter) */
    if (!v.extent) {
        QualifiedType found;
        SemanticIndex lvalue = static_subobject_tree(
            state, v.first & ~element_place, UINT32_MAX, 0, found, at);
        if (!lvalue)
            return {};
        ExpressionMeaning am = m;
        am.type = QualifiedType::make(type_table.pointer_to(found), cv_none);
        SemanticIndex addr =
            expression_node(SemanticNode::Kind::Address, am, at, lvalue);
        if (found.unqualified() == pointee.unqualified())
            return addr;
        /* [conv.ptr]/2: converted to cv void* */
        if (void_pointer)
            return expression_node(SemanticNode::Kind::Conversion, m, at, addr,
                                   0, ConversionKind::Pointer);
        return {};
    }
    /* an element of the array a variable is or a string literal makes */
    index = static_cast<uint32_t>(v.offset);
    /* ... of an array whose elements the evaluation does not hold: a
       declared or non-constexpr variable, or a designated array member of
       one (the tree of its address), [expr.const]/13 */
    if (v.base >= opaque_array_base && v.base < unknown_bound_base) {
        const ConstantEvaluation::Object &o =
            state.objects[v.base - opaque_array_base];
        QualifiedType array_type;
        if (o.frame)
            return {};
        if ((o.static_part || o.inactive_union) && o.tree) {
            const struct Type &held =
                type_table[semantics[o.tree].type.unqualified()];
            if (held.kind != Type::Kind::Pointer)
                return {};
            array_type = held.operand;
            ExpressionMeaning lm;
            lm.type = array_type;
            lm.category = ValueCategory::Lvalue;
            base_node = expression_node(SemanticNode::Kind::Indirection, lm, at,
                                        o.tree);
        } else if (o.entity) {
            base_node = entity_object(o.entity.value(), array_type);
        }
        if (!base_node ||
            type_table[array_type.unqualified()].kind != Type::Kind::Array ||
            type_table[array_type.unqualified()].operand.unqualified() !=
                pointee.unqualified())
            return {};
        return array_element_pointer(m, base_node, index, at);
    }
    for (size_t k = 0; k < state.objects.size(); k++) {
        const size_t i = (state.array_cursor + k) % state.objects.size();
        const ConstantEvaluation::Object &o = state.objects[i];
        if (o.frame || o.value.kind != ConstantValue::Kind::Array ||
            o.value.first != v.base || o.value.count != v.extent)
            continue;
        state.array_cursor = i;
        QualifiedType array_type;
        if (o.literal) {
            const TokenIndex literal_at =
                state.literal_token(static_cast<uint32_t>(i));
            if (!literal_at)
                return {};
            array_type = QualifiedType::make(
                type_table.array_of(pointee, v.extent), cv_none);
            ExpressionMeaning lm;
            lm.type = array_type;
            lm.category = ValueCategory::Lvalue;
            base_node = expression_node(SemanticNode::Kind::StringLiteral, lm,
                                        literal_at);
        } else if (o.entity) {
            base_node = entity_object(o.entity.value(), array_type);
            if (!base_node ||
                type_table[array_type.unqualified()].kind !=
                    Type::Kind::Array ||
                type_table[array_type.unqualified()].operand.unqualified() !=
                    pointee.unqualified())
                return {};
        } else {
            return {};
        }
        return array_element_pointer(m, base_node, index, at);
    }
    /* ... or an array member of one (std::array's elements, its data()) */
    QualifiedType array_type;
    base_node = static_subobject_tree(state, UINT32_MAX, v.base, v.extent,
                                      array_type, at);
    if (!base_node ||
        type_table[array_type.unqualified()].kind != Type::Kind::Array)
        return {};
    const QualifiedType element_type_found =
        type_table[array_type.unqualified()].operand;
    if (element_type_found.unqualified() == pointee.unqualified())
        return array_element_pointer(m, base_node, index, at);
    /* [conv.ptr]/2: an element's address converted to cv void* (a member
       of the object under initialization pointing into its own array) */
    if (!void_pointer)
        return {};
    ExpressionMeaning em = m;
    em.type =
        QualifiedType::make(type_table.pointer_to(element_type_found), cv_none);
    SemanticIndex element_address =
        array_element_pointer(em, base_node, index, at);
    return expression_node(SemanticNode::Kind::Conversion, m, at,
                           element_address, 0, ConversionKind::Pointer);
}

/* the pointer of meaning m to element index of the array lvalue array:
   the array decayed, plus the index */
SemanticIndex
SemanticAnalysis::array_element_pointer(const ExpressionMeaning &m,
                                        SemanticIndex array, uint32_t index,
                                        TokenIndex at)
{
    ExpressionMeaning dm = m;
    SemanticIndex decayed =
        expression_node(SemanticNode::Kind::Conversion, dm, at, array, 0,
                        ConversionKind::ArrayToPointer);
    if (!index)
        return decayed;
    ExpressionMeaning cm;
    cm.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::LongInt), cv_none);
    cm.category = ValueCategory::Prvalue;
    cm.evaluation = Constness::Constant;
    cm.value = index;
    SemanticIndex offset =
        expression_node(SemanticNode::Kind::Constant, cm, at);
    return expression_node(SemanticNode::Kind::Binary, m, at, decayed, offset,
                           PreprocessingOpOrPunc::Plus);
}

/* [expr.const]/13: the lvalue tree of a subobject of a variable of static
   storage duration whose value the evaluation holds: the member at
   elements[element], or (element UINT32_MAX) the array member whose
   elements are elements[array_first .. + array_count); its type in type.
   0 if no such variable has it */
SemanticIndex SemanticAnalysis::static_subobject_tree(
    const ConstantEvaluation &state, uint32_t element, uint32_t array_first,
    uint64_t array_count, QualifiedType &type, TokenIndex at)
{
    for (size_t i = 0; i < state.objects.size(); i++) {
        const ConstantEvaluation::Object &o = state.objects[i];
        /* (the variable under initialization is the first object: a
           member referring to another member of it) */
        Optional<sema::Declared> named = o.entity;
        if (!named && i == 0)
            named = state.initialized_variable;
        if (o.frame || !named)
            continue;
        const Entity &x = entity_table[named.value()];
        if (x.kind != Entity::Kind::Variable || x.automatic ||
            x.nonstatic_member || x.gnu_flags.has(GnuFlag::Weak) ||
            x.c11_thread_local)
            continue;
        /* a class variable, or an array of classes, element by element (an
           element evaluated by itself has no name here) */
        const struct Type whole = type_table[x.type.unqualified()];
        bool elements = whole.kind == Type::Kind::Array &&
                        o.value.kind == ConstantValue::Kind::Array;
        if (!elements && (whole.kind != Type::Kind::ClassType ||
                          o.value.kind != ConstantValue::Kind::ClassObject))
            continue;
        ExpressionMeaning em;
        em.type = x.type;
        em.category = ValueCategory::Lvalue;
        em.entity = named;
        SemanticIndex variable = expression_node(SemanticNode::Kind::Entity, em,
                                                 at, named->index().index());
        /* whether the value has the part sought, asked before any node is
           made: an element that has not makes none */
        auto has = [&](auto &self, const ConstantValue &value,
                       uint32_t depth) -> bool {
            if (element == UINT32_MAX &&
                value.kind == ConstantValue::Kind::Array &&
                value.first == array_first && value.count == array_count)
                return true;
            if (depth > 64 || (value.kind != ConstantValue::Kind::Array &&
                               value.kind != ConstantValue::Kind::ClassObject))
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
        auto search = [&](auto &self, const ConstantValue &value,
                          QualifiedType t,
                          SemanticIndex object) -> SemanticIndex {
            const Optional<sema::ArrayType> record = as_array_type(t);
            if (!record)
                return subobject_tree(state, value, t, object, element,
                                      array_first, array_count, type, at, 0);
            for (uint32_t k = 0;
                 k < value.count && value.first + k < state.elements.size();
                 k++) {
                if (!has(has, state.elements[value.first + k], 0))
                    continue;
                ExpressionMeaning pm;
                pm.type = QualifiedType::make(
                    type_table.pointer_to(record->element()), cv_none);
                pm.category = ValueCategory::Prvalue;
                pm.evaluation = Constness::Unknown;
                SemanticIndex pointer =
                    array_element_pointer(pm, object, k, at);
                ExpressionMeaning lm;
                lm.type = record->element();
                lm.category = ValueCategory::Lvalue;
                SemanticIndex one = expression_node(
                    SemanticNode::Kind::Indirection, lm, at, pointer);
                if (SemanticIndex found =
                        self(self, state.elements[value.first + k],
                             record->element(), one))
                    return found;
            }
            return {};
        };
        SemanticIndex found = search(search, o.value, x.type, variable);
        if (found)
            return found;
    }
    return {};
}

/* static_subobject_tree's search in the class value whole of type t, which
   the lvalue tree object designates */
SemanticIndex SemanticAnalysis::subobject_tree(
    const ConstantEvaluation &state, const ConstantValue &whole,
    QualifiedType t, SemanticIndex object, uint32_t element,
    uint32_t array_first, uint64_t array_count, QualifiedType &type,
    TokenIndex at, uint32_t depth)
{
    if (depth > 64 || whole.kind != ConstantValue::Kind::ClassObject)
        return {};
    const Entity &k = entity_table[whole.designator];
    for (uint32_t i = 0; i < k.member_count && i < whole.count; i++) {
        sema::Field member = class_members[k.first_member + i];
        const Entity &me = entity_table[member];
        Type::Kind mk = type_table[me.type.unqualified()].kind;
        /* (a reference designates another object; an empty base has no
           member to name) */
        if (mk == Type::Kind::LvalueReference ||
            mk == Type::Kind::RvalueReference || me.field == UINT32_MAX)
            continue;
        uint32_t place = whole.first + i;
        if (place >= state.elements.size())
            return {};
        const ConstantValue &value = state.elements[place];
        bool here = place == element;
        bool array_here =
            element == UINT32_MAX && value.kind == ConstantValue::Kind::Array &&
            value.first == array_first && value.count == array_count;
        bool inside = value.kind == ConstantValue::Kind::ClassObject;
        if (!here && !array_here && !inside)
            continue;
        ExpressionMeaning mm;
        mm.type = add_cv(me.type, t.cv());
        mm.category = ValueCategory::Lvalue;
        mm.evaluation = Constness::Unknown;
        SemanticIndex member_tree = expression_node(
            SemanticNode::Kind::Member, mm, at, object, member.index());
        if (here || array_here) {
            type = mm.type;
            return member_tree;
        }
        SemanticIndex found =
            subobject_tree(state, value, mm.type, member_tree, element,
                           array_first, array_count, type, at, depth + 1);
        if (found)
            return found;
    }
    return {};
}

/* whether the constant data at node is all there is to its object and that
   is zero bytes */
bool SemanticAnalysis::zero_data(SemanticIndex node) const
{
    const SemanticNode &n = semantics[node];
    QualifiedType t = n.type;
    t = element_type(t);
    /* a dynamic class's vptr is no element of its list: lowering adds it */
    if (Optional<sema::Class> c = evaluated_class(t);
        c && entity_table[c.value()].details().dynamic)
        return false;
    if (n.kind == SemanticNode::Kind::Zero)
        return true;
    if (n.kind == SemanticNode::Kind::Constant)
        return !n.value;
    if (n.kind != SemanticNode::Kind::InitializerList)
        return false;
    return std::ranges::all_of(
        semantics.nodes(n.list_first()),
        [&](SemanticIndex item) { return zero_data(item); });
}

/* [dcl.init]/7.2: the initializer list of array type t whose every element
   is the constant element, 0 if too long to write out */
SemanticIndex SemanticAnalysis::repeated_value(QualifiedType t,
                                               SemanticIndex element,
                                               TokenIndex at)
{
    constexpr uint64_t longest = 4096;
    const struct Type array = type_table[t.unqualified()];
    if (array.kind != Type::Kind::Array)
        return element;
    /* an array of zeros is one node, however long */
    if (array.bound > longest) {
        if (!zero_data(element))
            return {};
        ExpressionMeaning zero;
        zero.type = QualifiedType::make(t.unqualified(), cv_none);
        zero.category = ValueCategory::Prvalue;
        zero.evaluation = Constness::Constant;
        /* these zeros are the elements' values, not a zero-initialization:
           a read of one runs no constructor */
        zero.value = 1;
        return expression_node(SemanticNode::Kind::Zero, zero, at);
    }
    SemanticIndex one = repeated_value(array.operand, element, at);
    if (!one)
        return {};
    OwnedArray<SemanticIndex> elements;
    for (uint64_t i = 0; i < array.bound; i++)
        elements.append(one);
    ExpressionMeaning m;
    m.type = QualifiedType::make(t.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Constant;
    SemanticIndex node =
        expression_node(SemanticNode::Kind::InitializerList, m, at);
    semantics.set_list(node, {elements.data(), elements.size()});
    return node;
}

SemanticIndex SemanticAnalysis::value_tree(const ConstantEvaluation &state,
                                           QualifiedType t,
                                           const ConstantValue &v,
                                           TokenIndex at)
{
    /* [ext:clang_atomic] _Atomic(T) holds a T's value */
    if (type_table[t.unqualified()].kind == Type::Kind::Atomic)
        return value_tree(state, type_table[t.unqualified()].operand, v, at);
    ExpressionMeaning m;
    m.type = QualifiedType::make(t.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Constant;
    /* [ext:clang_atomic] an _Atomic(T) object holds its T value as data */
    if (type_table[t.unqualified()].kind == Type::Kind::Atomic)
        return value_tree(state, type_table[t.unqualified()].operand, v, at);
    if (is_value(v)) {
        FundamentalType f = evaluated_type(t);
        if (f == FundamentalType::None)
            return {};
        /* [basic.start.static]/2: a 128-bit integer value that 64 bits do
           not hold, built as ((unsigned __int128)high << 64) | low so
           constant_initializer and C fold it as data */
        if (!value_kept_exactly(t, v)) {
            if (v.kind != ConstantValue::Kind::Integer || !wide_integer(f))
                return {};
            QualifiedType uint128 = QualifiedType::make(
                type_table.fundamental(FundamentalType::UnsignedInt128),
                cv_none);
            QualifiedType ull = QualifiedType::make(
                type_table.fundamental(FundamentalType::UnsignedLongLongInt),
                cv_none);
            QualifiedType int_t = QualifiedType::make(
                type_table.fundamental(FundamentalType::Int), cv_none);
            auto int_node = [&](QualifiedType nt, uint64_t bits) {
                ExpressionMeaning nm = m;
                nm.type = nt;
                nm.value = bits;
                return expression_node(SemanticNode::Kind::Constant, nm, at);
            };
            auto cast_node = [&](QualifiedType nt, SemanticIndex operand) {
                ExpressionMeaning nm = m;
                nm.type = nt;
                nm.evaluation = Constness::Unknown;
                return expression_node(SemanticNode::Kind::Conversion, nm, at,
                                       operand, 0, ConversionKind::Integral);
            };
            auto bin_node = [&](SemanticIndex lhs, SemanticIndex rhs,
                                PreprocessingOpOrPunc op) {
                ExpressionMeaning nm = m;
                nm.type = uint128;
                nm.evaluation = Constness::Unknown;
                return expression_node(SemanticNode::Kind::Binary, nm, at, lhs,
                                       rhs, static_cast<uint8_t>(op));
            };
            SemanticIndex high = cast_node(
                uint128, int_node(ull, static_cast<uint64_t>(v.integer >> 64)));
            SemanticIndex shifted = bin_node(high, int_node(int_t, 64),
                                             PreprocessingOpOrPunc::LessLess);
            SemanticIndex low = cast_node(
                uint128, int_node(ull, static_cast<uint64_t>(v.integer)));
            SemanticIndex combined =
                bin_node(shifted, low, PreprocessingOpOrPunc::Bar);
            if (m.type.unqualified() == uint128.unqualified())
                return combined;
            return cast_node(m.type, combined);
        }
        m.value = kept_of(f, v);
        return expression_node(SemanticNode::Kind::Constant, m, at);
    }
    if (v.kind == ConstantValue::Kind::Pointer) {
        Type::Kind tk = type_table[t.unqualified()].kind;
        if (tk == Type::Kind::LvalueReference ||
            tk == Type::Kind::RvalueReference) {
            if (!v.count)
                return {};
            return reference_tree(state, t, v, at);
        }
        return pointer_tree(state, t, v, at);
    }
    /* &C::m as written (the null member pointer value has no such tree:
       the initializer as written is lowered) */
    if (v.kind == ConstantValue::Kind::MemberPointer) {
        if (!v.designator)
            return {};
        const Optional<sema::Class> target =
            as_class(type_table[t.unqualified()].entity);
        const sema::Class owner =
            entity_table[v.designator.value()].enclosing.to_class();
        if (target && target.value() == owner)
            return expression_node(SemanticNode::Kind::MemberPointer, m, at,
                                   v.designator.value().index());
        /* [conv.mem]/2, [expr.static.cast]/12: one converted to a base's
           or derived class's member pointer, &M::m converted along the
           path ([abi:data-member-pointers]: the offsets of its steps) */
        if (!target)
            return {};
        bool to_base = base_subobjects(owner, target.value()) == 1;
        sema::Class derived = owner, base = target.value();
        if (!to_base) {
            if (base_subobjects(target.value(), owner) != 1)
                return {};
            derived = target.value();
            base = owner;
        }
        OwnedArray<sema::Field> steps;
        if (accessible_path(at, derived, base, false, "conv.mem", steps) !=
            AnalysisResult::WellFormed)
            return {};
        uint64_t offset = 0;
        for (sema::Field step : steps)
            offset += entity_table[step].details().offset;
        ExpressionMeaning written = m;
        written.type =
            QualifiedType::make(type_table.pointer_to_member(
                                    owner, type_table[t.unqualified()].operand),
                                cv_none);
        SemanticIndex member =
            expression_node(SemanticNode::Kind::MemberPointer, written, at,
                            v.designator.value().index());
        ConversionKind kind = ConversionKind::MemberPointerToDerived;
        if (to_base)
            kind = ConversionKind::MemberPointerToBase;
        /* (the conversion node's value is the offset) */
        ExpressionMeaning shifted = m;
        shifted.value = offset;
        return expression_node(SemanticNode::Kind::Conversion, shifted, at,
                               member, 0, static_cast<uint8_t>(kind));
    }
    /* [class.union]/2: the active member's value, in a list that names the
       member; none active: zero ([basic.start.static]/2) */
    if (v.kind == ConstantValue::Kind::UnionObject) {
        if (!v.member)
            return expression_node(SemanticNode::Kind::Zero, m, at);
        SemanticIndex held = value_tree(state, entity_table[v.member].type,
                                        state.elements[v.first], at);
        if (!held)
            return {};
        SemanticIndex list =
            expression_node(SemanticNode::Kind::InitializerList, m, at,
                            index_of(v.member).index());
        semantics.set_list(list, {&held, 1});
        return list;
    }
    if (v.kind != ConstantValue::Kind::Array &&
        v.kind != ConstantValue::Kind::ClassObject)
        return {};
    const struct Type record = type_table[t.unqualified()];
    OwnedArray<SemanticIndex> elements;
    for (uint32_t i = 0; i < v.count; i++) {
        QualifiedType et = record.operand;
        if (v.kind == ConstantValue::Kind::ClassObject) {
            const Entity &x = entity_table[v.designator];
            sema::Field member = class_members[x.first_member + i];
            /* (an unnamed bit-field has no element of the list) */
            if (!initializer_member(field_of(member)))
                continue;
            et = entity_table[member].type;
        }
        SemanticIndex e =
            value_tree(state, et, state.elements[v.first + i], at);
        if (!e)
            return {};
        elements.append(e);
    }
    if (record.kind == Type::Kind::Complex && elements.size() == 2)
        return expression_node(SemanticNode::Kind::ComplexValue, m, at,
                               elements[0], elements[1]);
    SemanticIndex node =
        expression_node(SemanticNode::Kind::InitializerList, m, at);
    semantics.set_list(node, {elements.data(), elements.size()});
    return node;
}

/* a condition ([stmt.pre]/1): an expression or a declaration whose
   variable's value is converted to bool, or a switch's promoted type */
Constness SemanticAnalysis::evaluate_condition(ConstantEvaluation &state,
                                               SemanticIndex node,
                                               ConstantValue &v)
{
    Constness c{};
    if (semantics[node].kind == SemanticNode::Kind::ConditionDeclaration) {
        bool returned = false;
        c = evaluate_statement(
            state,
            semantics[node]
                .as<SemanticNode::Kind::ConditionDeclaration>()
                .declaration(),
            returned, v);
        if (c != Constness::Constant)
            return c;
        node = semantics[node]
                   .as<SemanticNode::Kind::ConditionDeclaration>()
                   .condition();
    }
    c = evaluate_node(state, node, v);
    if (c != Constness::Constant)
        return c;
    if (v.kind != ConstantValue::Kind::Integer)
        return CONST_UNKNOWN;
    return Constness::Constant;
}

SemanticIndex SemanticAnalysis::switch_target(SemanticIndex node,
                                              uint64_t value, bool &found) const
{
    if (!node)
        return {};
    /* a copy: evaluating can analyse more code, which appends to the tree */
    const SemanticNode x = semantics[node];
    SemanticIndex target = {}, other = {};
    switch (x.kind) {
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        uint32_t first = 0, count = 0;
        if (x.kind == SemanticNode::Kind::Block) {
            auto block = x.as<SemanticNode::Kind::Block>();
            first = block.statements_first();
            count = block.statements_count();
        } else {
            auto list = x.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = semantics.nodes(first);
        for (uint32_t i = 0; i < count && !found; i++) {
            other = switch_target(items[i], value, found);
            if (other && (found || !target))
                target = other;
        }
        return target;
    }
    case SemanticNode::Kind::CaseLabel: {
        auto label = x.as<SemanticNode::Kind::CaseLabel>();
        if (label.low() == value) {
            found = true;
            return node;
        }
        return switch_target(label.substatement(), value, found);
    }
    case SemanticNode::Kind::DefaultLabel:
        target = switch_target(
            x.as<SemanticNode::Kind::DefaultLabel>().substatement(), value,
            found);
        if (found)
            return target;
        return node;
    case SemanticNode::Kind::IdentifierLabel:
        return switch_target(
            x.as<SemanticNode::Kind::IdentifierLabel>().substatement(), value,
            found);
    case SemanticNode::Kind::DoStatement:
        return switch_target(
            x.as<SemanticNode::Kind::DoStatement>().substatement(), value,
            found);
    case SemanticNode::Kind::WhileStatement:
        return switch_target(
            x.as<SemanticNode::Kind::WhileStatement>().substatement(), value,
            found);
    case SemanticNode::Kind::ForStatement:
        return switch_target(
            x.as<SemanticNode::Kind::ForStatement>().substatement(), value,
            found);
    case SemanticNode::Kind::IfStatement: {
        auto chosen = x.as<SemanticNode::Kind::IfStatement>();
        target = switch_target(chosen.substatement(), value, found);
        if (found)
            return target;
        other = switch_target(chosen.otherwise(), value, found);
        if (other && (found || !target))
            target = other;
        return target;
    }
    /* a nested switch statement's labels are its own */
    default:
        return {};
    }
}

/*
 * [stmt.stmt] as the evaluation runs a constexpr function's body:
 * returned is set by a return statement ([stmt.return]/2), with its value
 * in result.  [dcl.constexpr]/3.5 lists what the body may not contain; the
 * rest runs as the abstract machine does.  Objects declared in a block or
 * a statement's condition end with it ([basic.stc.auto]/1).
 */
Constness SemanticAnalysis::evaluate_statement(ConstantEvaluation &state,
                                               SemanticIndex node,
                                               bool &returned,
                                               ConstantValue &result)
{
    returned = false;
    if (++state.full_expressions > constant_full_expression_limit)
        return CONST_UNKNOWN;
    const SemanticNode x = semantics[node];
    Constness c = Constness::Constant;
    size_t saved = state.objects.size();
    size_t saved_elements = state.elements.size();
    /* [stmt.switch]/5: control passes to the label: the statements before
       it are not executed; the declarations among them still declare
       their variables ([stmt.dcl]/2 rules out jumping past an
       initialization) */
    if (state.seek) {
        switch (x.kind) {
        case SemanticNode::Kind::Block:
        case SemanticNode::Kind::Declarations:
        case SemanticNode::Kind::DeclarationStatement:
            break;
        case SemanticNode::Kind::CaseLabel:
        case SemanticNode::Kind::DefaultLabel:
        case SemanticNode::Kind::IdentifierLabel:
            if (node == state.seek)
                state.seek = {};
            return evaluate_statement(state, x.children()[0], returned, result);
        /* [stmt.switch]/5: a label inside a selection or iteration
           statement (Duff's device): the statement entered at its
           substatement, below */
        case SemanticNode::Kind::IfStatement:
        case SemanticNode::Kind::WhileStatement:
        case SemanticNode::Kind::DoStatement:
        case SemanticNode::Kind::ForStatement:
            break;
        default:
            return c;
        }
    }
    switch (x.kind) {
    case SemanticNode::Kind::NullStatement:
        return c;
    case SemanticNode::Kind::AssumeStatement: {
        /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/2): "If the converted expression would evaluate
           to false at the point where the assume-attribute appears, the
           behavior is undefined": not a constant expression
           ([expr.const]/5.8).  An expression the evaluation cannot follow
           is an assumption not checked (code never evaluates it) */
        if (tokens.files.behavior.microsoft_compatibility)
            /* [impl.clang] clang does not check assumptions in
               -fms-compatibility mode (MSVC's __assume does not) */
            return Constness::Constant;
        ConstantValue value;
        c = evaluate_condition(
            state, x.as<SemanticNode::Kind::AssumeStatement>().condition(),
            value);
        if (c == Constness::Constant && value.integer == 0)
            return CONST_NOT_CONSTANT_NOTE(rule_note::assumption_false);
        return Constness::Constant;
    }
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        uint32_t first = 0, count = 0;
        if (x.kind == SemanticNode::Kind::Block) {
            auto block = x.as<SemanticNode::Kind::Block>();
            first = block.statements_first();
            count = block.statements_count();
        } else {
            auto list = x.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++) {
            c = evaluate_statement(state, items[i], returned, result);
            if (c != Constness::Constant || returned || state.jump != JumpNone)
                break;
        }
        /* a declarations node's variables are in the enclosing block */
        if (x.kind == SemanticNode::Kind::Block)
            return leave_scope(state, saved, saved_elements, returned, result,
                               c);
        return c;
    }
    case SemanticNode::Kind::ExpressionStatement: {
        SemanticIndex expression =
            x.as<SemanticNode::Kind::ExpressionStatement>().expression();
        ConstantValue discarded;
        /* [class.temporary]/4: a discarded prvalue of a class type with a
           destructor is a temporary destroyed at once: not run yet */
        QualifiedType destroyed;
        bool in_place =
            semantics[expression].kind == SemanticNode::Kind::Construct &&
            semantics[expression].as<SemanticNode::Kind::Construct>().object();
        size_t mark = state.destructions.size();
        state.temporaries_ok++;
        if (!in_place &&
            semantics[expression].category == ValueCategory::Prvalue &&
            element_destructor(semantics[expression].type, destroyed)) {
            /* the temporary is made, then destroyed at the semicolon */
            c = evaluate_node(state, expression, discarded);
            if (c == Constness::Constant && is_object_value(discarded)) {
                ConstantEvaluation::Object o;
                o.frame = state.frame;
                o.value = discarded;
                append_object(state, o);
                add_destroyed(state, semantics[expression].type);
            } else if (c == Constness::Constant) {
                c = CONST_UNKNOWN;
            }
        } else {
            c = evaluate_node(state, expression, discarded);
        }
        state.temporaries_ok--;
        return end_full_expression(state, mark, c, result);
    }
    case SemanticNode::Kind::DeclarationStatement: {
        auto declared = x.as<SemanticNode::Kind::DeclarationStatement>();
        const Entity &e = entity_table[declared.variable()];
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
            if ((e.usable == Constness::Constant || e.constexpr_) &&
                !e.unusable_initializer)
                return Constness::Constant;
            if (state.potential)
                return CONST_NOT_CONSTANT;
            if (e.usable == Constness::NotConstant || e.unusable_initializer) {
                if (e.c11_thread_local)
                    return CONST_NOT_CONSTANT_NOTE(
                        rule_note::thread_local_definition);
                return CONST_NOT_CONSTANT_NOTE(rule_note::static_definition);
            }
            return CONST_UNKNOWN;
        }
        /* [basic.scope.pdecl]/1: the variable is in scope in its own
           initializer */
        ConstantEvaluation::Object o;
        o.entity = declared_or_none(declared.variable());
        o.frame = state.frame;
        auto index = state.objects.size();
        append_object(state, o);
        SemanticIndex init = declared.initializer();
        if (state.seek)
            init = {};
        size_t mark = state.destructions.size();
        state.temporaries_ok++;
        c = evaluate_initialization(state, e.type, init, false, index);
        state.temporaries_ok--;
        c = end_full_expression(state, mark, c, result);
        /* [stmt.dcl]/2: "Variables with automatic storage duration are
           destroyed when the block is left, in reverse order of their
           declaration" */
        QualifiedType destroyed;
        if (c == Constness::Constant && !state.seek &&
            element_destructor(e.type, destroyed))
            add_destroyed(state, e.type, index);
        return c;
    }
    case SemanticNode::Kind::IfStatement: {
        auto chosen = x.as<SemanticNode::Kind::IfStatement>();
        /* entered at a label in one of its substatements: the condition
           is not evaluated, the init-statement only declares its
           variables (the seek runs it as such) */
        if (state.seek) {
            if (chosen.init())
                c = evaluate_statement(state, chosen.init(), returned, result);
            if (c == Constness::Constant)
                c = evaluate_statement(state, chosen.substatement(), returned,
                                       result);
            if (c == Constness::Constant && state.seek && chosen.otherwise())
                c = evaluate_statement(state, chosen.otherwise(), returned,
                                       result);
            return leave_scope(state, saved, saved_elements, returned, result,
                               c);
        }
        if (chosen.init()) {
            c = evaluate_statement(state, chosen.init(), returned, result);
            if (c != Constness::Constant)
                return c;
        }
        ConstantValue value;
        if (chosen.mode() == 2) {
            /* if consteval: as __builtin_is_constant_evaluated() */
            if (state.potential || state.any_expression)
                return CONST_UNKNOWN;
            c = Constness::Constant;
            value.kind = ConstantValue::Kind::Integer;
            value.integer = 1;
            evaluation_trace.asked_constant_evaluated = true;
            if (state.not_manifest)
                value.integer = 0;
        } else {
            c = evaluate_condition(state, chosen.condition(), value);
        }
        if (c == Constness::Constant) {
            if (value.integer != 0 && chosen.substatement())
                c = evaluate_statement(state, chosen.substatement(), returned,
                                       result);
            else if (value.integer == 0 && chosen.otherwise())
                c = evaluate_statement(state, chosen.otherwise(), returned,
                                       result);
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    case SemanticNode::Kind::WhileStatement:
    case SemanticNode::Kind::DoStatement:
    case SemanticNode::Kind::ForStatement: {
        SemanticIndex condition = {}, body = {}, expression = {};
        /* [stmt.do]/2: "The test takes place after each execution of the
           statement." */
        bool skip_test = false;
        /* entered at a label in its body: the first test (and a for
           statement's init-statement) is passed over */
        bool entered(state.seek);
        if (x.kind == SemanticNode::Kind::WhileStatement) {
            auto loop = x.as<SemanticNode::Kind::WhileStatement>();
            condition = loop.condition();
            body = loop.substatement();
        } else if (x.kind == SemanticNode::Kind::DoStatement) {
            auto loop = x.as<SemanticNode::Kind::DoStatement>();
            condition = loop.condition();
            body = loop.substatement();
            skip_test = true;
        } else {
            auto loop = x.as<SemanticNode::Kind::ForStatement>();
            condition = loop.condition();
            body = loop.substatement();
            expression = loop.step();
            /* (entered: it only declares, in the seek) */
            if (loop.init()) {
                c = evaluate_statement(state, loop.init(), returned, result);
                if (c != Constness::Constant)
                    return c;
            }
        }
        if (entered)
            skip_test = true;
        size_t iteration = state.objects.size();
        size_t iteration_elements = state.elements.size();
        for (;;) {
            if (condition && !skip_test) {
                ConstantValue value;
                c = evaluate_condition(state, condition, value);
                if (c != Constness::Constant || value.integer == 0)
                    break;
            }
            skip_test = false;
            c = evaluate_statement(state, body, returned, result);
            c = leave_scope(state, iteration, iteration_elements, returned,
                            result, c);
            /* (the label is not in this body: the switch's seek goes on) */
            if (c != Constness::Constant || returned || state.seek)
                break;
            uint8_t jump = state.jump;
            state.jump = JumpNone;
            if (jump == JumpBreak)
                break;
            if (expression) {
                ConstantValue discarded;
                c = evaluate_node(state, expression, discarded);
                if (c != Constness::Constant)
                    break;
            }
            if (++state.full_expressions > constant_full_expression_limit) {
                c = CONST_UNKNOWN;
                break;
            }
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    case SemanticNode::Kind::ArrayLoop: {
        auto loop = x.as<SemanticNode::Kind::ArrayLoop>();
        for (uint64_t i = 0; i < loop.elements(); i++) {
            uint64_t index = i;
            if (loop.backwards())
                index = loop.elements() - 1 - i;
            state.array_indexes.append(index);
            c = evaluate_statement(state, loop.substatement(), returned,
                                   result);
            state.array_indexes.resize(state.array_indexes.size() - 1);
            if (c != Constness::Constant || returned || state.jump != JumpNone)
                break;
            if (++state.full_expressions > constant_full_expression_limit) {
                c = CONST_UNKNOWN;
                break;
            }
        }
        return c;
    }
    case SemanticNode::Kind::BreakStatement:
        state.jump = JumpBreak;
        return c;
    case SemanticNode::Kind::ContinueStatement:
        state.jump = JumpContinue;
        return c;
    case SemanticNode::Kind::ReturnStatement: {
        SemanticIndex operand =
            x.as<SemanticNode::Kind::ReturnStatement>().operand();
        result = ConstantValue();
        if (operand) {
            size_t mark = state.destructions.size();
            state.temporaries_ok++;
            c = evaluate_node(state, operand, result);
            state.temporaries_ok--;
            c = end_full_expression(state, mark, c, result);
        }
        returned = true;
        return c;
    }
    case SemanticNode::Kind::IdentifierLabel:
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel:
        return evaluate_statement(state, x.children()[0], returned, result);
    case SemanticNode::Kind::SwitchStatement: {
        auto selection = x.as<SemanticNode::Kind::SwitchStatement>();
        if (selection.init()) {
            c = evaluate_statement(state, selection.init(), returned, result);
            if (c != Constness::Constant)
                return c;
        }
        ConstantValue value;
        c = evaluate_condition(state, selection.condition(), value);
        SemanticIndex condition = selection.condition();
        if (semantics[condition].kind ==
            SemanticNode::Kind::ConditionDeclaration)
            condition = semantics[condition]
                            .as<SemanticNode::Kind::ConditionDeclaration>()
                            .condition();
        FundamentalType t = evaluated_type(semantics[condition].type);
        if (c == Constness::Constant &&
            (t == FundamentalType::None || wide_integer(t)))
            c = Constness::Unknown;
        if (c == Constness::Constant) {
            /* [stmt.switch]/5: "If one of the case constants has the same
               value as the condition, control is passed to the statement
               following the matched case label.  If no case constant
               matches the condition, and if there is a default label,
               control passes to the statement labeled by the default
               label.  If no case matches and if there is no default then
               none of the statements in the switch is executed." */
            bool found = false;
            SemanticIndex body = selection.substatement();
            state.seek = switch_target(body, kept_of(t, value), found);
            if (state.seek)
                c = evaluate_statement(state, body, returned, result);
            /* a label inside a statement the seek passed over */
            if (state.seek)
                c = CONST_UNKNOWN;
            state.seek = {};
            /* [stmt.break]/1: the break ends the switch */
            if (state.jump == JumpBreak)
                state.jump = JumpNone;
        }
        return leave_scope(state, saved, saved_elements, returned, result, c);
    }
    /* [stmt.goto]: clang's evaluator has no goto: "subexpression not valid
       in a constant expression", whatever the language version; the check
       of a body for a potential constant expression does not count it */
    case SemanticNode::Kind::GotoStatement:
        if (state.potential)
            return CONST_UNKNOWN;
        return CONST_NOT_CONSTANT;
    case SemanticNode::Kind::TryStatement:
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus20) {
            if (state.potential)
                return CONST_UNKNOWN;
            return CONST_NOT_CONSTANT_RULE;
        }
        return evaluate_statement(
            state, x.as<SemanticNode::Kind::TryStatement>().block(), returned,
            result);
    default:
        return CONST_UNKNOWN;
    }
}

Constness SemanticAnalysis::potential_constant(SemanticIndex body)
{
    const SemanticNode b = semantics[body];
    if (b.kind != SemanticNode::Kind::FunctionBody ||
        b.as<SemanticNode::Kind::FunctionBody>().member_initializers() ||
        b.as<SemanticNode::Kind::FunctionBody>().destructions())
        return CONST_UNKNOWN;
    ConstantEvaluation state;
    state.potential = true;
    /* (the function whose body it is, while its definition is analysed) */
    if (function_state.active)
        state.function = function_state.function;
    state.frame = state.frames = 1;
    state.depth = 1;
    CheckedSpan<const uint32_t> parameters = semantics.items(
        b.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    for (uint32_t i = 0;
         i < b.as<SemanticNode::Kind::FunctionBody>().parameters_count(); i++) {
        ConstantEvaluation::Object o;
        o.entity = declared_in_field(parameters[i]);
        o.frame = state.frame;
        o.opaque = true;
        append_object(state, o);
    }
    bool returned = false;
    ConstantValue result;
    return evaluate_statement(state,
                              b.as<SemanticNode::Kind::FunctionBody>().block(),
                              returned, result);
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
SemanticAnalysis::ConditionAnswer SemanticAnalysis::condition_with_arguments(
    SemanticIndex condition, const Optional<sema::Declared> *parameters,
    size_t parameter_count, const SemanticIndex *arguments)
{
    ConstantEvaluation state;
    state.reads_const = true;
    evaluation_trace.forget_refusal();
    OwnedArray<ConstantValue> values;
    OwnedArray<uint8_t> known;
    OwnedArray<uint8_t> not_constant;
    for (size_t i = 0; i < parameter_count; i++) {
        ConstantValue value;
        /* (an argument that is not constant is a parameter whose value the
           condition may not need: a read of it is not decided) */
        Constness argument = Constness::Unknown;
        if (parameters[i])
            argument = evaluate_node(state, arguments[i], value);
        known.append(argument == Constness::Constant);
        /* [ext:gnu_attributes] a condition that cannot be constant
           evaluated with the call's arguments is not met: reading an
           argument that is not constant is */
        not_constant.append(argument == Constness::NotConstant);
        values.append(value);
    }
    uint32_t frame = state.frames + 1;
    for (size_t i = 0; i < parameter_count; i++) {
        if (!parameters[i])
            continue;
        ConstantEvaluation::Object o;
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
    state.unfolded = condition;
    ConstantValue v;
    /* [class.temporary]/4: its temporaries are destroyed at its end, by
       constexpr destructors if it is to be constant */
    state.temporaries_ok++;
    Constness c = evaluate_node(state, condition, v);
    state.temporaries_ok--;
    if (c == Constness::Constant)
        c = end_full_expression(state, 0, c, v);
    /* [ext:gnu_attributes] a condition that needs the value of an argument
       that is no constant "cannot be constant evaluated": not satisfied */
    bool runtime_argument = false;
    for (uint8_t n : not_constant)
        runtime_argument = runtime_argument || n != 0;
    if (c == Constness::Unknown && !runtime_argument)
        return ConditionAnswer::Unknown;
    if (c == Constness::Constant && v.kind == ConstantValue::Kind::Integer &&
        v.integer != 0)
        return ConditionAnswer::Holds;
    return ConditionAnswer::Fails;
}

} // namespace cplusplus
